#pragma once

#include "sim/entity_handle.hpp"
#include "core/types.hpp"
#include "core/arena.hpp"
#include "core/fixed_math.hpp"
#include "core/fixed_geom.hpp"
#include "core/result.hpp"
#include <span>
#include <type_traits>

namespace ron {

inline constexpr u32 FLOW_GRID_DIM       = 512u;
inline constexpr u32 FLOW_CELL_COUNT     = FLOW_GRID_DIM * FLOW_GRID_DIM; // 262,144 (256 KiB)
inline constexpr u32 FLOW_CELL_SIZE_M    = 8u;
inline constexpr u32 FLOW_CELL_SHIFT     = 19u; // Q16.16: 8 m = 8 << 16 = 1 << 19
inline constexpr u32 FLOW_CACHE_SLOTS    = 16u; // 16 * 256 KiB = 4.00 MiB exact
inline constexpr u32 FLOW_SECTOR_DIM     = 8u;  // 8x8 = 64 sectors (64x64 cells each)
inline constexpr u32 FLOW_SECTOR_SHIFT   = 6u;  // 64 cells per sector

inline constexpr u8  FLOW_DIR_GOAL       = 254u;
inline constexpr u8  FLOW_DIR_NONE       = 255u;
inline constexpr u32 FLOW_DIST_INF       = 0xFFFF'FFFFu;

// Matches assets::Surface values without coupling sim/ to assets/
inline constexpr u8 FLOW_SURF_DEEP_WATER    = 0u;
inline constexpr u8 FLOW_SURF_SHALLOW_WATER = 1u;
inline constexpr u8 FLOW_SURF_BEACH         = 2u;
inline constexpr u8 FLOW_SURF_LAND          = 3u;
inline constexpr u8 FLOW_SURF_ROUGH         = 4u;
inline constexpr u8 FLOW_SURF_CLIFF         = 5u;

// Exact Q16.16 bitshift coordinate mapping [0, 4096) m -> [0, 511]
RON_FORCE_INLINE constexpr u32 flow_coord(fx32 pos) noexcept {
    if (pos.raw <= 0) return 0u;
    const u32 c = static_cast<u32>(pos.raw) >> FLOW_CELL_SHIFT;
    return (c < FLOW_GRID_DIM) ? c : (FLOW_GRID_DIM - 1u);
}

RON_FORCE_INLINE constexpr u32 flow_cell_index(u32 cx, u32 cz) noexcept {
    return (cz << 9) | cx;
}

RON_FORCE_INLINE constexpr u64 flow_sector_bit(u32 cx, u32 cz) noexcept {
    const u32 sx = cx >> FLOW_SECTOR_SHIFT;
    const u32 sz = cz >> FLOW_SECTOR_SHIFT;
    return 1ULL << ((sz << 3) | sx);
}

// -------------------------------------------------------------------------
// FlowfieldSlotData: Exact 256 KiB direction field (16 slots = 4.00 MiB)
//   0..7: E, NE, N, NW, W, SW, S, SE
//   254:  FLOW_DIR_GOAL
//   255:  FLOW_DIR_NONE (unreachable / impassable)
// -------------------------------------------------------------------------
struct RON_CACHE_ALIGN FlowfieldSlotData {
    u8 dir[FLOW_CELL_COUNT];
};

static_assert(sizeof(FlowfieldSlotData) == 262144u);
static_assert(sizeof(FlowfieldSlotData) * FLOW_CACHE_SLOTS == (4u << 20)); // Exact 4.0 MiB
static_assert(std::is_trivially_copyable_v<FlowfieldSlotData>);

struct FlowfieldSlotMeta {
    u16 goal_cx{0};
    u16 goal_cz{0};
    u8  domain{0};
    u8  valid{0};
    u16 pad0{0};
    u32 last_used_tick{0};
    u32 rebuild_count{0};
    u64 dirty_sectors{0};
};

// -------------------------------------------------------------------------
// FlowfieldCache: 16-Slot LRU Flowfield Cache on 512x512 Surface Grid
//   Zero heap allocations, zero floats, deterministic integer Dijkstra +
//   64-sector dirty invalidation.
// -------------------------------------------------------------------------
class FlowfieldCache {
public:
    FlowfieldCache() noexcept = default;

    // Allocates 16x 256 KiB (4.0 MiB) direction slots + 256 KiB surface grid +
    // 32 KiB obstacle bitset from match_arena.
    Result<void> init(MemoryArena& match_arena) noexcept;

    // Load 512x512 surface_grid (marks all cached slots dirty).
    void set_surface_grid(std::span<const u8> surface_512x512) noexcept;

    // Fill entire surface_grid with a uniform surface code (useful for tests/flat maps).
    void fill_surface(u8 surface_code) noexcept;

    // Dynamic obstacle updates (buildings, craters, bridges) -> marks affected 64x64 sector dirty.
    void set_obstacle(u32 cx, u32 cz, bool blocked) noexcept;
    void set_obstacle_rect(u32 x0, u32 z0, u32 x1, u32 z1, bool blocked) noexcept;
    bool is_obstacle(u32 cx, u32 cz) const noexcept;

    // Acquire cached flowfield for (goal_cx, goal_cz, domain).
    // On hit + clean: O(1) return. On hit + dirty or miss: integer Dijkstra using scratch arena.
    const FlowfieldSlotData* acquire(
        u32 goal_cx,
        u32 goal_cz,
        MovementDomain domain,
        u32 current_tick,
        MemoryArena& scratch) noexcept;

    // Sample unit fixed-point steering direction at world XZ position.
    static Vec2fx sample_dir(const FlowfieldSlotData& slot, Vec2fx pos_xz) noexcept;
    static Vec2fx dir_code_to_vec(u8 dir_code) noexcept;

    // Traversal cost per cell (0xFF = impassable).
    u8 cell_cost(u32 cell_idx, MovementDomain domain) const noexcept;

    u32 cache_hits() const noexcept { return cache_hits_; }
    u32 cache_misses() const noexcept { return cache_misses_; }
    u32 evictions() const noexcept { return evictions_; }
    u32 dirty_rebuilds() const noexcept { return dirty_rebuilds_; }
    const FlowfieldSlotMeta& slot_meta(u32 slot_idx) const noexcept { return meta_[slot_idx]; }

private:
    void compute_dijkstra(
        FlowfieldSlotData& dst,
        u32 goal_cx,
        u32 goal_cz,
        MovementDomain domain,
        MemoryArena& scratch) const noexcept;

    FlowfieldSlotData* slots_{nullptr};       // 16 * 256 KiB = 4.00 MiB
    u8*                surface_{nullptr};     // 512 * 512 = 256 KiB
    u64*               obstacle_bits_{nullptr}; // 4096 * 8 B = 32 KiB
    FlowfieldSlotMeta  meta_[FLOW_CACHE_SLOTS]{};

    u32 cache_hits_{0};
    u32 cache_misses_{0};
    u32 evictions_{0};
    u32 dirty_rebuilds_{0};
};

} // namespace ron
