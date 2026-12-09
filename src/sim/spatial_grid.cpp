#include "sim/spatial_grid.hpp"
#include <cstring>

namespace ron {

void SpatialGrid::clear() noexcept {
    active_count = 0u;
    std::memset(pad_header, 0, sizeof(pad_header));
    std::memset(cell_offsets, 0, sizeof(cell_offsets));
}

void SpatialGrid::build(const EntityStore& entities) noexcept {
    const u32 count = (entities.active_count <= MAX_ENTITIES) ? entities.active_count : MAX_ENTITIES;
    active_count = count;
    std::memset(pad_header, 0, sizeof(pad_header));
    std::memset(cell_offsets, 0, sizeof(cell_offsets));

    if (count == 0u) {
        return;
    }

    // Pass 1: Count entities per cell into cell_offsets[cell + 1]
    for (u32 d = 0u; d < count; ++d) {
        const u32 cx = spatial_coord(entities.curr_pos[d].x);
        const u32 cz = spatial_coord(entities.curr_pos[d].z);
        ++cell_offsets[spatial_cell_index(cx, cz) + 1u];
    }

    // Pass 2: Exclusive prefix sum -> cell_offsets[c] = start of cell c
    u32 running = 0u;
    for (u32 c = 0u; c < SPATIAL_CELL_COUNT; ++c) {
        const u32 cell_n = cell_offsets[c + 1u];
        cell_offsets[c] = running;
        running += cell_n;
    }
    cell_offsets[SPATIAL_CELL_COUNT] = running;

    // Pass 3: Scatter dense indices in strict ascending order d = 0..count-1
    // cell_offsets[c] advances from start(c) to end(c)
    for (u32 d = 0u; d < count; ++d) {
        const u32 cx = spatial_coord(entities.curr_pos[d].x);
        const u32 cz = spatial_coord(entities.curr_pos[d].z);
        const u32 c  = spatial_cell_index(cx, cz);
        dense_indices[cell_offsets[c]++] = d;
    }

    // Shift cell_offsets right by 1 to restore exact exclusive prefix sums:
    // after Pass 3, cell_offsets[c] == end(c) == start(c + 1)
    std::memmove(cell_offsets + 1u, cell_offsets, SPATIAL_CELL_COUNT * sizeof(u32));
    cell_offsets[0] = 0u;
}

u32 SpatialGrid::query_radius(
    const EntityStore& entities,
    Vec2fx center_xz,
    fx32 radius,
    u32* out_dense,
    u32 max_out,
    u32 exclude_dense) const noexcept
{
    if (!out_dense || max_out == 0u || active_count == 0u || radius.raw < 0) {
        return 0u;
    }

    const i64 min_x_raw = static_cast<i64>(center_xz.x.raw) - static_cast<i64>(radius.raw);
    const i64 max_x_raw = static_cast<i64>(center_xz.x.raw) + static_cast<i64>(radius.raw);
    const i64 min_z_raw = static_cast<i64>(center_xz.z.raw) - static_cast<i64>(radius.raw);
    const i64 max_z_raw = static_cast<i64>(center_xz.z.raw) + static_cast<i64>(radius.raw);

    const u32 cx0 = (min_x_raw <= 0) ? 0u : spatial_coord(fx32::from_raw(
        (min_x_raw > fx32::RAW_MAX) ? fx32::RAW_MAX : static_cast<i32>(min_x_raw)));
    const u32 cx1 = (max_x_raw <= 0) ? 0u : spatial_coord(fx32::from_raw(
        (max_x_raw > fx32::RAW_MAX) ? fx32::RAW_MAX : static_cast<i32>(max_x_raw)));
    const u32 cz0 = (min_z_raw <= 0) ? 0u : spatial_coord(fx32::from_raw(
        (min_z_raw > fx32::RAW_MAX) ? fx32::RAW_MAX : static_cast<i32>(min_z_raw)));
    const u32 cz1 = (max_z_raw <= 0) ? 0u : spatial_coord(fx32::from_raw(
        (max_z_raw > fx32::RAW_MAX) ? fx32::RAW_MAX : static_cast<i32>(max_z_raw)));

    const i64 r_raw = static_cast<i64>(radius.raw);
    const i64 r_sq  = r_raw * r_raw;

    u32 written = 0u;
    for (u32 cz = cz0; cz <= cz1; ++cz) {
        const u32 row = cz << 8;
        for (u32 cx = cx0; cx <= cx1; ++cx) {
            const u32 c     = row | cx;
            const u32 start = cell_offsets[c];
            const u32 end   = cell_offsets[c + 1u];
            for (u32 i = start; i < end; ++i) {
                const u32 d = dense_indices[i];
                if (d == exclude_dense) continue;
                const i64 dx = static_cast<i64>(entities.curr_pos[d].x.raw) - static_cast<i64>(center_xz.x.raw);
                const i64 dz = static_cast<i64>(entities.curr_pos[d].z.raw) - static_cast<i64>(center_xz.z.raw);
                if (dx * dx + dz * dz <= r_sq) {
                    out_dense[written++] = d;
                    if (written == max_out) {
                        return written;
                    }
                }
            }
        }
    }

    return written;
}

u32 SpatialGrid::query_aabb(
    const EntityStore& entities,
    Vec2fx min_xz,
    Vec2fx max_xz,
    u32* out_dense,
    u32 max_out) const noexcept
{
    if (!out_dense || max_out == 0u || active_count == 0u) {
        return 0u;
    }
    if (min_xz.x.raw > max_xz.x.raw || min_xz.z.raw > max_xz.z.raw) {
        return 0u;
    }

    const u32 cx0 = spatial_coord(min_xz.x);
    const u32 cx1 = spatial_coord(max_xz.x);
    const u32 cz0 = spatial_coord(min_xz.z);
    const u32 cz1 = spatial_coord(max_xz.z);

    u32 written = 0u;
    for (u32 cz = cz0; cz <= cz1; ++cz) {
        const u32 row = cz << 8;
        for (u32 cx = cx0; cx <= cx1; ++cx) {
            const u32 c     = row | cx;
            const u32 start = cell_offsets[c];
            const u32 end   = cell_offsets[c + 1u];
            for (u32 i = start; i < end; ++i) {
                const u32 d = dense_indices[i];
                const i32 ex = entities.curr_pos[d].x.raw;
                const i32 ez = entities.curr_pos[d].z.raw;
                if (ex >= min_xz.x.raw && ex <= max_xz.x.raw &&
                    ez >= min_xz.z.raw && ez <= max_xz.z.raw) {
                    out_dense[written++] = d;
                    if (written == max_out) {
                        return written;
                    }
                }
            }
        }
    }

    return written;
}

u32 SpatialGrid::find_nearest(
    const EntityStore& entities,
    Vec2fx center_xz,
    fx32 max_radius,
    u8 exclude_player_id,
    u32 exclude_dense) const noexcept
{
    if (active_count == 0u || max_radius.raw < 0) {
        return INVALID_DENSE_IDX;
    }

    const i64 min_x_raw = static_cast<i64>(center_xz.x.raw) - static_cast<i64>(max_radius.raw);
    const i64 max_x_raw = static_cast<i64>(center_xz.x.raw) + static_cast<i64>(max_radius.raw);
    const i64 min_z_raw = static_cast<i64>(center_xz.z.raw) - static_cast<i64>(max_radius.raw);
    const i64 max_z_raw = static_cast<i64>(center_xz.z.raw) + static_cast<i64>(max_radius.raw);

    const u32 cx0 = (min_x_raw <= 0) ? 0u : spatial_coord(fx32::from_raw(
        (min_x_raw > fx32::RAW_MAX) ? fx32::RAW_MAX : static_cast<i32>(min_x_raw)));
    const u32 cx1 = (max_x_raw <= 0) ? 0u : spatial_coord(fx32::from_raw(
        (max_x_raw > fx32::RAW_MAX) ? fx32::RAW_MAX : static_cast<i32>(max_x_raw)));
    const u32 cz0 = (min_z_raw <= 0) ? 0u : spatial_coord(fx32::from_raw(
        (min_z_raw > fx32::RAW_MAX) ? fx32::RAW_MAX : static_cast<i32>(min_z_raw)));
    const u32 cz1 = (max_z_raw <= 0) ? 0u : spatial_coord(fx32::from_raw(
        (max_z_raw > fx32::RAW_MAX) ? fx32::RAW_MAX : static_cast<i32>(max_z_raw)));

    const i64 r_raw = static_cast<i64>(max_radius.raw);
    i64 best_dist_sq = r_raw * r_raw;
    u32 best_dense = INVALID_DENSE_IDX;

    for (u32 cz = cz0; cz <= cz1; ++cz) {
        const u32 row = cz << 8;
        for (u32 cx = cx0; cx <= cx1; ++cx) {
            const u32 c     = row | cx;
            const u32 start = cell_offsets[c];
            const u32 end   = cell_offsets[c + 1u];
            for (u32 i = start; i < end; ++i) {
                const u32 d = dense_indices[i];
                if (d == exclude_dense) continue;
                if (entities.player_id[d] == exclude_player_id) continue;
                if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;

                const i64 dx = static_cast<i64>(entities.curr_pos[d].x.raw) - static_cast<i64>(center_xz.x.raw);
                const i64 dz = static_cast<i64>(entities.curr_pos[d].z.raw) - static_cast<i64>(center_xz.z.raw);
                const i64 dist_sq = dx * dx + dz * dz;

                if (dist_sq < best_dist_sq ||
                    (dist_sq == best_dist_sq && (best_dense == INVALID_DENSE_IDX || d < best_dense))) {
                    best_dist_sq = dist_sq;
                    best_dense   = d;
                }
            }
        }
    }

    return best_dense;
}

} // namespace ron
