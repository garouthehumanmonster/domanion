#pragma once

#include "sim/entity_handle.hpp"
#include "sim/entity_soa.hpp"
#include "core/types.hpp"
#include "core/fixed_math.hpp"
#include "core/fixed_geom.hpp"
#include <span>
#include <type_traits>

namespace ron {

inline constexpr u32 SPATIAL_GRID_DIM     = 256u;
inline constexpr u32 SPATIAL_CELL_SIZE_M  = 16u;
inline constexpr u32 SPATIAL_CELL_SHIFT   = 20u; // Q16.16: 16 m = 16 << 16 = 1 << 20
inline constexpr u32 SPATIAL_CELL_COUNT   = SPATIAL_GRID_DIM * SPATIAL_GRID_DIM; // 65,536

// Exact bitshift coordinate mapping [0, 4096) m -> [0, 255]
RON_FORCE_INLINE constexpr u32 spatial_coord(fx32 pos) noexcept {
    if (pos.raw <= 0) return 0u;
    const u32 c = static_cast<u32>(pos.raw) >> SPATIAL_CELL_SHIFT;
    return (c < SPATIAL_GRID_DIM) ? c : (SPATIAL_GRID_DIM - 1u);
}

RON_FORCE_INLINE constexpr u32 spatial_cell_index(u32 cx, u32 cz) noexcept {
    return (cz << 8) | cx;
}

// -------------------------------------------------------------------------
// SpatialGrid: 256x256 CSR Spatial Hash Grid (~384 KiB, Deterministic Dense Order)
//   cell_offsets: 65,537 * 4 B = 256 KiB + 4 B
//   dense_indices: 32,768 * 4 B = 128 KiB
//   Zero heap allocations, zero floats, trivially copyable & hash-stable.
// -------------------------------------------------------------------------
struct RON_CACHE_ALIGN SpatialGrid {
    u32 active_count{0};
    u32 pad_header[14]{};
    // cell_offsets[c] .. cell_offsets[c + 1] is the half-open slice in dense_indices for cell c
    u32 cell_offsets[SPATIAL_CELL_COUNT + 1]{};
    u32 dense_indices[MAX_ENTITIES]{};

    void clear() noexcept;

    // 3-pass in-place CSR build from EntityStore::curr_pos[0..active_count).
    // Guarantees strictly ascending dense-index order within every cell.
    void build(const EntityStore& entities) noexcept;

    u32 cell_count(u32 cx, u32 cz) const noexcept {
        const u32 c = spatial_cell_index(cx, cz);
        return cell_offsets[c + 1u] - cell_offsets[c];
    }

    std::span<const u32> cell_entities(u32 cx, u32 cz) const noexcept {
        const u32 c = spatial_cell_index(cx, cz);
        const u32 start = cell_offsets[c];
        const u32 count = cell_offsets[c + 1u] - start;
        return std::span<const u32>{dense_indices + start, count};
    }

    // Exact fixed-point radius query (i64 squared distance in Q16.16 raw units).
    // Returns number of matching dense indices written to out_dense (up to max_out).
    u32 query_radius(
        const EntityStore& entities,
        Vec2fx center_xz,
        fx32 radius,
        u32* out_dense,
        u32 max_out,
        u32 exclude_dense = INVALID_DENSE_IDX) const noexcept;

    // Exact inclusive AABB query in deterministic row-major cell + ascending dense order.
    u32 query_aabb(
        const EntityStore& entities,
        Vec2fx min_xz,
        Vec2fx max_xz,
        u32* out_dense,
        u32 max_out) const noexcept;

    // Deterministic nearest entity search within max_radius (skips exclude_player_id if <= GAIA_PLAYER_ID).
    // Breaks exact equidistant ties deterministically by smallest dense index.
    u32 find_nearest(
        const EntityStore& entities,
        Vec2fx center_xz,
        fx32 max_radius,
        u8 exclude_player_id,
        u32 exclude_dense = INVALID_DENSE_IDX) const noexcept;
};

static_assert(std::is_trivially_copyable_v<SpatialGrid>);
static_assert(std::has_unique_object_representations_v<SpatialGrid>);
static_assert(sizeof(SpatialGrid) % CACHE_LINE_BYTES == 0);
static_assert(sizeof(SpatialGrid) == (384u * 1024u) + CACHE_LINE_BYTES);

} // namespace ron
