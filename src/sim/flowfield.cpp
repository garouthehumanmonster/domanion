#include "sim/flowfield.hpp"
#include <cstring>

namespace ron {

namespace {

// 8-way neighbor offsets: 0=E, 1=NE, 2=N, 3=NW, 4=W, 5=SW, 6=S, 7=SE
// Note: North is -Z in DOMINION 2026 camera/world coordinates; direction vectors match (dx, dz).
constexpr i32 K_DX[8] = {  1,  1,  0, -1, -1, -1,  0,  1 };
constexpr i32 K_DZ[8] = {  0, -1, -1, -1,  0,  1,  1,  1 };

// Opposite direction index so a cell points back toward the neighbor that gave it minimum distance
constexpr u8 K_OPPOSITE[8] = { 4u, 5u, 6u, 7u, 0u, 1u, 2u, 3u };

// Q16.16 unit vectors: 1.0 = 65536, 1/sqrt(2) = 46341 (exact nearest Q16.16)
constexpr i32 K_DIAG_Q16 = 46341;
constexpr Vec2fx K_DIR_VECS[8] = {
    { fx32::from_raw( 65536),       fx32::from_raw(     0) }, // 0: E  (+1,  0)
    { fx32::from_raw( K_DIAG_Q16),  fx32::from_raw(-K_DIAG_Q16) }, // 1: NE
    { fx32::from_raw(     0),       fx32::from_raw(-65536) }, // 2: N  ( 0, -1)
    { fx32::from_raw(-K_DIAG_Q16),  fx32::from_raw(-K_DIAG_Q16) }, // 3: NW
    { fx32::from_raw(-65536),       fx32::from_raw(     0) }, // 4: W  (-1,  0)
    { fx32::from_raw(-K_DIAG_Q16),  fx32::from_raw( K_DIAG_Q16) }, // 5: SW
    { fx32::from_raw(     0),       fx32::from_raw( 65536) }, // 6: S  ( 0, +1)
    { fx32::from_raw( K_DIAG_Q16),  fx32::from_raw( K_DIAG_Q16) }, // 7: SE
};

inline constexpr u32 K_HEAP_NOT_IN = 0xFFFF'FFFFu;

// Indexed binary min-heap on (dist[cell], cell) for O(log V) decrease-key & deterministic tie-break
struct IndexedMinHeap {
    u32* dist{nullptr};
    u32* cells{nullptr};
    u32* pos{nullptr};
    u32  size{0};

    RON_FORCE_INLINE bool less_at(u32 cell_a, u32 cell_b) const noexcept {
        const u32 da = dist[cell_a];
        const u32 db = dist[cell_b];
        return (da < db) || (da == db && cell_a < cell_b);
    }

    RON_FORCE_INLINE void swap_nodes(u32 i, u32 j) noexcept {
        const u32 ca = cells[i];
        const u32 cb = cells[j];
        cells[i] = cb;
        cells[j] = ca;
        pos[cb] = i;
        pos[ca] = j;
    }

    void sift_up(u32 i) noexcept {
        while (i > 0u) {
            const u32 p = (i - 1u) >> 1;
            if (!less_at(cells[i], cells[p])) break;
            swap_nodes(i, p);
            i = p;
        }
    }

    void sift_down(u32 i) noexcept {
        for (;;) {
            const u32 l = (i << 1) + 1u;
            if (l >= size) break;
            u32 best = l;
            const u32 r = l + 1u;
            if (r < size && less_at(cells[r], cells[l])) {
                best = r;
            }
            if (!less_at(cells[best], cells[i])) break;
            swap_nodes(i, best);
            i = best;
        }
    }

    void push_or_decrease(u32 cell) noexcept {
        const u32 p = pos[cell];
        if (p == K_HEAP_NOT_IN) {
            const u32 idx = size++;
            cells[idx] = cell;
            pos[cell]  = idx;
            sift_up(idx);
        } else {
            sift_up(p);
        }
    }

    u32 pop() noexcept {
        const u32 top = cells[0];
        pos[top] = K_HEAP_NOT_IN;
        --size;
        if (size > 0u) {
            const u32 last = cells[size];
            cells[0] = last;
            pos[last] = 0u;
            sift_down(0u);
        }
        return top;
    }
};

} // namespace

Result<void> FlowfieldCache::init(MemoryArena& match_arena) noexcept {
    slots_         = match_arena.alloc<FlowfieldSlotData>(FLOW_CACHE_SLOTS);
    surface_       = match_arena.alloc<u8>(FLOW_CELL_COUNT);
    obstacle_bits_ = match_arena.alloc<u64>(FLOW_CELL_COUNT / 64u);
    if (!slots_ || !surface_ || !obstacle_bits_) {
        slots_ = nullptr;
        surface_ = nullptr;
        obstacle_bits_ = nullptr;
        return Result<void>::err(ErrorCode::OutOfMemory);
    }

    std::memset(slots_, FLOW_DIR_NONE, sizeof(FlowfieldSlotData) * FLOW_CACHE_SLOTS);
    std::memset(surface_, FLOW_SURF_LAND, FLOW_CELL_COUNT);
    std::memset(obstacle_bits_, 0, (FLOW_CELL_COUNT / 64u) * sizeof(u64));
    for (u32 i = 0u; i < FLOW_CACHE_SLOTS; ++i) {
        meta_[i] = FlowfieldSlotMeta{};
    }
    cache_hits_ = 0u;
    cache_misses_ = 0u;
    evictions_ = 0u;
    dirty_rebuilds_ = 0u;
    return Result<void>::ok();
}

void FlowfieldCache::set_surface_grid(std::span<const u8> surface_512x512) noexcept {
    if (!surface_ || surface_512x512.size() < FLOW_CELL_COUNT) return;
    std::memcpy(surface_, surface_512x512.data(), FLOW_CELL_COUNT);
    for (u32 i = 0u; i < FLOW_CACHE_SLOTS; ++i) {
        if (meta_[i].valid) {
            meta_[i].dirty_sectors = ~0ULL;
        }
    }
}

void FlowfieldCache::fill_surface(u8 surface_code) noexcept {
    if (!surface_) return;
    std::memset(surface_, surface_code, FLOW_CELL_COUNT);
    for (u32 i = 0u; i < FLOW_CACHE_SLOTS; ++i) {
        if (meta_[i].valid) {
            meta_[i].dirty_sectors = ~0ULL;
        }
    }
}

void FlowfieldCache::set_obstacle(u32 cx, u32 cz, bool blocked) noexcept {
    if (!obstacle_bits_ || cx >= FLOW_GRID_DIM || cz >= FLOW_GRID_DIM) return;
    const u32 idx  = flow_cell_index(cx, cz);
    const u32 word = idx >> 6;
    const u64 bit  = 1ULL << (idx & 63u);
    const bool prev = (obstacle_bits_[word] & bit) != 0ULL;
    if (prev == blocked) return;

    if (blocked) {
        obstacle_bits_[word] |= bit;
    } else {
        obstacle_bits_[word] &= ~bit;
    }

    const u64 sbit = flow_sector_bit(cx, cz);
    for (u32 i = 0u; i < FLOW_CACHE_SLOTS; ++i) {
        if (meta_[i].valid) {
            meta_[i].dirty_sectors |= sbit;
        }
    }
}

void FlowfieldCache::set_obstacle_rect(u32 x0, u32 z0, u32 x1, u32 z1, bool blocked) noexcept {
    if (x0 >= FLOW_GRID_DIM || z0 >= FLOW_GRID_DIM) return;
    const u32 ex = (x1 < FLOW_GRID_DIM) ? x1 : (FLOW_GRID_DIM - 1u);
    const u32 ez = (z1 < FLOW_GRID_DIM) ? z1 : (FLOW_GRID_DIM - 1u);
    for (u32 z = z0; z <= ez; ++z) {
        for (u32 x = x0; x <= ex; ++x) {
            set_obstacle(x, z, blocked);
        }
    }
}

bool FlowfieldCache::is_obstacle(u32 cx, u32 cz) const noexcept {
    if (!obstacle_bits_ || cx >= FLOW_GRID_DIM || cz >= FLOW_GRID_DIM) return true;
    const u32 idx = flow_cell_index(cx, cz);
    return (obstacle_bits_[idx >> 6] & (1ULL << (idx & 63u))) != 0ULL;
}

u8 FlowfieldCache::cell_cost(u32 cell_idx, MovementDomain domain) const noexcept {
    // Air & ballistic domains ignore ground surfaces and ground obstacles
    if (domain == MovementDomain::Air_Low_Rotary_Swarm ||
        domain == MovementDomain::Air_High_Sortie ||
        domain == MovementDomain::Ballistic_Exo) {
        return 10u;
    }

    // Dynamic obstacle blocks all non-air domains
    if ((obstacle_bits_[cell_idx >> 6] & (1ULL << (cell_idx & 63u))) != 0ULL) {
        return 0xFFu;
    }

    const u8 s = surface_[cell_idx];
    switch (domain) {
        case MovementDomain::Land_Infantry:
            if (s == FLOW_SURF_LAND || s == FLOW_SURF_BEACH) return 10u;
            if (s == FLOW_SURF_ROUGH) return 14u;
            return 0xFFu;
        case MovementDomain::Land_Heavy:
            if (s == FLOW_SURF_LAND || s == FLOW_SURF_BEACH) return 10u;
            if (s == FLOW_SURF_ROUGH) return 20u;
            return 0xFFu;
        case MovementDomain::Amphibious:
            if (s == FLOW_SURF_LAND || s == FLOW_SURF_BEACH || s == FLOW_SURF_SHALLOW_WATER) return 10u;
            if (s == FLOW_SURF_DEEP_WATER) return 14u;
            if (s == FLOW_SURF_ROUGH) return 16u;
            return 0xFFu;
        case MovementDomain::Naval_Coastal:
            if (s == FLOW_SURF_SHALLOW_WATER || s == FLOW_SURF_DEEP_WATER) return 10u;
            return 0xFFu;
        case MovementDomain::Naval_Deep:
            if (s == FLOW_SURF_DEEP_WATER) return 10u;
            return 0xFFu;
        case MovementDomain::Air_Low_Rotary_Swarm:
        case MovementDomain::Air_High_Sortie:
        case MovementDomain::Ballistic_Exo:
            return 10u;
        case MovementDomain::Static_Building:
            return 0xFFu;
    }
    return 0xFFu;
}

void FlowfieldCache::compute_dijkstra(
    FlowfieldSlotData& dst,
    u32 goal_cx,
    u32 goal_cz,
    MovementDomain domain,
    MemoryArena& scratch) const noexcept
{
    std::memset(dst.dir, FLOW_DIR_NONE, FLOW_CELL_COUNT);
    if (goal_cx >= FLOW_GRID_DIM || goal_cz >= FLOW_GRID_DIM) return;

    const u32 goal_idx = flow_cell_index(goal_cx, goal_cz);
    if (cell_cost(goal_idx, domain) == 0xFFu) return;

    ArenaTempScope temp(scratch);
    u32* dist       = scratch.alloc<u32>(FLOW_CELL_COUNT);
    u32* heap_cells = scratch.alloc<u32>(FLOW_CELL_COUNT);
    u32* heap_pos   = scratch.alloc<u32>(FLOW_CELL_COUNT);
    if (!dist || !heap_cells || !heap_pos) return;

    std::memset(dist, 0xFF, FLOW_CELL_COUNT * sizeof(u32));
    std::memset(heap_pos, 0xFF, FLOW_CELL_COUNT * sizeof(u32));

    IndexedMinHeap heap{dist, heap_cells, heap_pos, 0u};
    dist[goal_idx]    = 0u;
    dst.dir[goal_idx] = FLOW_DIR_GOAL;
    heap.push_or_decrease(goal_idx);

    while (heap.size > 0u) {
        const u32 u  = heap.pop();
        const u32 ux = u & 511u;
        const u32 uz = u >> 9;
        const u32 du = dist[u];

        for (u32 dir = 0u; dir < 8u; ++dir) {
            const i32 nx_i = static_cast<i32>(ux) + K_DX[dir];
            const i32 nz_i = static_cast<i32>(uz) + K_DZ[dir];
            if (nx_i < 0 || nx_i >= static_cast<i32>(FLOW_GRID_DIM) ||
                nz_i < 0 || nz_i >= static_cast<i32>(FLOW_GRID_DIM)) {
                continue;
            }

            const u32 nx = static_cast<u32>(nx_i);
            const u32 nz = static_cast<u32>(nz_i);
            const u32 v  = flow_cell_index(nx, nz);

            const u8 c_v = cell_cost(v, domain);
            if (c_v == 0xFFu) continue;

            // Prevent diagonal corner-cutting through impassable walls
            const bool is_diag = (dir & 1u) != 0u;
            if (is_diag) {
                const u32 c1 = flow_cell_index(nx, uz);
                const u32 c2 = flow_cell_index(ux, nz);
                if (cell_cost(c1, domain) == 0xFFu || cell_cost(c2, domain) == 0xFFu) {
                    continue;
                }
            }

            // Integer step cost: cardinal = c_v, diagonal = (c_v * 14) / 10
            const u32 step = is_diag ? ((static_cast<u32>(c_v) * 14u) / 10u) : static_cast<u32>(c_v);
            const u32 cand = du + step;

            if (cand < dist[v]) {
                dist[v]    = cand;
                dst.dir[v] = K_OPPOSITE[dir]; // From v, move back toward u
                heap.push_or_decrease(v);
            }
        }
    }
}

const FlowfieldSlotData* FlowfieldCache::acquire(
    u32 goal_cx,
    u32 goal_cz,
    MovementDomain domain,
    u32 current_tick,
    MemoryArena& scratch) noexcept
{
    if (!slots_ || goal_cx >= FLOW_GRID_DIM || goal_cz >= FLOW_GRID_DIM) {
        return nullptr;
    }

    const u8 dom = static_cast<u8>(domain);

    // 1. Check cache hit
    for (u32 i = 0u; i < FLOW_CACHE_SLOTS; ++i) {
        if (meta_[i].valid &&
            meta_[i].goal_cx == static_cast<u16>(goal_cx) &&
            meta_[i].goal_cz == static_cast<u16>(goal_cz) &&
            meta_[i].domain == dom) {
            ++cache_hits_;
            meta_[i].last_used_tick = current_tick;
            if (meta_[i].dirty_sectors != 0ULL) {
                compute_dijkstra(slots_[i], goal_cx, goal_cz, domain, scratch);
                meta_[i].dirty_sectors = 0ULL;
                ++meta_[i].rebuild_count;
                ++dirty_rebuilds_;
            }
            return &slots_[i];
        }
    }

    // 2. Cache miss -> pick first invalid slot, or strict LRU (tie-broken by smallest index)
    ++cache_misses_;
    u32 victim = 0u;
    bool found_empty = false;
    for (u32 i = 0u; i < FLOW_CACHE_SLOTS; ++i) {
        if (!meta_[i].valid) {
            victim = i;
            found_empty = true;
            break;
        }
    }
    if (!found_empty) {
        ++evictions_;
        u32 oldest_tick = meta_[0].last_used_tick;
        victim = 0u;
        for (u32 i = 1u; i < FLOW_CACHE_SLOTS; ++i) {
            if (meta_[i].last_used_tick < oldest_tick) {
                oldest_tick = meta_[i].last_used_tick;
                victim = i;
            }
        }
    }

    compute_dijkstra(slots_[victim], goal_cx, goal_cz, domain, scratch);
    meta_[victim].goal_cx        = static_cast<u16>(goal_cx);
    meta_[victim].goal_cz        = static_cast<u16>(goal_cz);
    meta_[victim].domain         = dom;
    meta_[victim].valid          = 1u;
    meta_[victim].last_used_tick = current_tick;
    meta_[victim].rebuild_count  = 1u;
    meta_[victim].dirty_sectors  = 0ULL;
    return &slots_[victim];
}

Vec2fx FlowfieldCache::dir_code_to_vec(u8 dir_code) noexcept {
    if (dir_code < 8u) {
        return K_DIR_VECS[dir_code];
    }
    return Vec2fx{fx32::zero(), fx32::zero()};
}

Vec2fx FlowfieldCache::sample_dir(const FlowfieldSlotData& slot, Vec2fx pos_xz) noexcept {
    const u32 cx = flow_coord(pos_xz.x);
    const u32 cz = flow_coord(pos_xz.z);
    return dir_code_to_vec(slot.dir[flow_cell_index(cx, cz)]);
}

} // namespace ron
