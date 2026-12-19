#include "warfare_fow.hpp"
#include <cstring>

namespace ron {

void FowGrid::init() noexcept {
    std::memset(explored_mask, 0, sizeof(explored_mask));
    std::memset(visible_mask, 0, sizeof(visible_mask));
}

namespace {

inline u32 world_to_fow_idx(Vec2fx pos_xz) noexcept {
    i32 gx = pos_xz.x.raw >> 19;
    i32 gz = pos_xz.z.raw >> 19;
    if (gx < 0) gx = 0;
    if (gx >= static_cast<i32>(TERRITORY_DIM)) gx = static_cast<i32>(TERRITORY_DIM - 1u);
    if (gz < 0) gz = 0;
    if (gz >= static_cast<i32>(TERRITORY_DIM)) gz = static_cast<i32>(TERRITORY_DIM - 1u);
    return static_cast<u32>(gz) * TERRITORY_DIM + static_cast<u32>(gx);
}

void stamp_vision_disc(FowGrid& fow, u8 player_id, Vec2fx center_xz, i32 radius_m) noexcept {
    if (player_id >= MAX_PLAYERS || radius_m <= 0) return;
    const u8 bit = static_cast<u8>(1u << player_id);

    const i32 cx = center_xz.x.raw >> 19;
    const i32 cz = center_xz.z.raw >> 19;
    const i32 r_cells = (radius_m + static_cast<i32>(TERRITORY_CELL_SIZE) - 1) / static_cast<i32>(TERRITORY_CELL_SIZE);
    const i32 r_sq = r_cells * r_cells;

    const i32 min_z = (cz - r_cells > 0) ? (cz - r_cells) : 0;
    const i32 max_z = (cz + r_cells < static_cast<i32>(TERRITORY_DIM)) ? (cz + r_cells) : static_cast<i32>(TERRITORY_DIM - 1u);
    const i32 min_x = (cx - r_cells > 0) ? (cx - r_cells) : 0;
    const i32 max_x = (cx + r_cells < static_cast<i32>(TERRITORY_DIM)) ? (cx + r_cells) : static_cast<i32>(TERRITORY_DIM - 1u);

    for (i32 gz = min_z; gz <= max_z; ++gz) {
        const i32 dz = gz - cz;
        const i32 dz_sq = dz * dz;
        const u32 row = static_cast<u32>(gz) * TERRITORY_DIM;
        for (i32 gx = min_x; gx <= max_x; ++gx) {
            const i32 dx = gx - cx;
            if (dx * dx + dz_sq <= r_sq) {
                const u32 idx = row + static_cast<u32>(gx);
                fow.visible_mask[idx]  |= bit;
                fow.explored_mask[idx] |= bit;
            }
        }
    }
}

} // namespace

bool FowGrid::is_visible(u8 player_id, Vec2fx world_xz) const noexcept {
    if (player_id >= MAX_PLAYERS) return false;
    return (visible_mask[world_to_fow_idx(world_xz)] & static_cast<u8>(1u << player_id)) != 0u;
}

bool FowGrid::is_explored(u8 player_id, Vec2fx world_xz) const noexcept {
    if (player_id >= MAX_PLAYERS) return false;
    return (explored_mask[world_to_fow_idx(world_xz)] & static_cast<u8>(1u << player_id)) != 0u;
}

bool is_entity_stealth(const EntityStore& entities, u32 d) noexcept {
    const u16 arch = entities.archetype_id[d];
    return (arch == ARCHETYPE_FIGHTER) || (arch == ARCHETYPE_SUBMARINE) || ((entities.flags[d] & EntityFlags::StealthActive) != 0u);
}

bool is_entity_ew_jammer(const EntityStore& entities, u32 d) noexcept {
    return (entities.archetype_id[d] == 3u) || ((entities.flags[d] & EntityFlags::EwJamming) != 0u);
}

bool can_player_detect_entity(
    const EntityStore& entities,
    const SpatialGrid& grid,
    const FowGrid& fow,
    u8 observer_pid,
    u32 target_d) noexcept
{
    if (target_d >= entities.active_count) return false;
    if ((entities.flags[target_d] & EntityFlags::Alive) == 0u) return false;
    if (entities.player_id[target_d] == observer_pid) return true;

    const Vec2fx tpos = entities.curr_pos[target_d].xz();
    if (!fow.is_visible(observer_pid, tpos)) return false;

    if (!is_entity_stealth(entities, target_d)) return true;

    // Stealth unit: only detected if observer has a unit within 60 m (visual)
    // OR an unjammed Radar/SHORAD (archetype 3) within 180 m
    u32 near_obs[64]{};
    const u32 n = grid.query_radius(entities, tpos, fx32::from_int(180), near_obs, 64u);
    for (u32 k = 0u; k < n; ++k) {
        const u32 od = near_obs[k];
        if (entities.player_id[od] != observer_pid) continue;
        if ((entities.flags[od] & EntityFlags::Alive) == 0u) continue;
        const i64 dist_sq_m = (entities.curr_pos[od].xz() - tpos).length_sq().raw >> 32;
        const u16 oarch = entities.archetype_id[od];
        if (entities.archetype_id[target_d] == ARCHETYPE_SUBMARINE) {
            // Sprint 7: Submarines require Destroyer/Warship sonar (110 m), Scout (90 m), or Radar/SHORAD (180 m)
            if (oarch == ARCHETYPE_WARSHIP && dist_sq_m <= 110LL * 110LL) return true;
            if (oarch == ARCHETYPE_SCOUT   && dist_sq_m <= 90LL  * 90LL)  return true;
            if ((oarch == ARCHETYPE_SHORAD || (entities.flags[od] & EntityFlags::RadarActive) != 0u) && dist_sq_m <= 180LL * 180LL) return true;
            continue;
        }
        if (dist_sq_m <= 60LL * 60LL) return true; // Close visual detection
        if (oarch == ARCHETYPE_SHORAD && dist_sq_m <= 180LL * 180LL) {
            return true; // Active radar detection
        }
    }
    return false;
}

void fow_update_tick(
    FowGrid& fow,
    const EntityStore& entities,
    const BuildingStore& buildings) noexcept
{
    std::memset(fow.visible_mask, 0, sizeof(fow.visible_mask));

    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if (static_cast<MovementDomain>(entities.domain[d]) == MovementDomain::Static_Building) continue;
        const u8 pid = entities.player_id[d];
        if (pid >= MAX_PLAYERS) continue;
        const u16 arch = entities.archetype_id[d];
        const i32 sight_m = (arch == 4u || arch == 7u) ? 180 : (arch == 3u ? 160 : 96);
        stamp_vision_disc(fow, pid, entities.curr_pos[d].xz(), sight_m);
    }

    for (u32 b = 0u; b < buildings.active_count; ++b) {
        if (buildings.completed[b] == 0u) continue;
        const u8 pid = buildings.player_id[b];
        if (pid >= MAX_PLAYERS) continue;
        const auto btype = static_cast<BuildingType>(buildings.type_id[b]);
        const i32 sight_m = (btype == BuildingType::CityCenter || btype == BuildingType::Airbase) ? 200 : 120;
        stamp_vision_disc(fow, pid, buildings.pos[b].xz(), sight_m);
    }

    // Sprint 6: Space Program reveals entire map for its owner
    const u8 sp_owner = buildings.wonder_owner[static_cast<u32>(WonderType::SpaceProgram)];
    if (sp_owner < MAX_PLAYERS) {
        const u8 bit = static_cast<u8>(1u << sp_owner);
        for (u32 c = 0u; c < TERRITORY_CELLS; ++c) {
            fow.explored_mask[c] |= bit;
            fow.visible_mask[c]  |= bit;
        }
    }
}

void step_modern_warfare_tick(
    EntityStore& entities,
    ProjectileStore& projectiles,
    const SpatialGrid& grid,
    u32 current_tick,
    WarfareTickStats& stats) noexcept
{
    u32 nearby[64]{};
    const u32 n = entities.active_count;

    for (u32 d = 0u; d < n; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;

        const u16 arch = entities.archetype_id[d];
        const u8  pid  = entities.player_id[d];
        const Vec2fx pos_xz = entities.curr_pos[d].xz();

        // 1. Supply UGV (archetype 6): heal friendlies (+5 HP every 20 ticks) & resupply APS (+1 every 40 ticks)
        if (arch == 6u && (current_tick % 20u == 0u)) {
            const u32 cnt = grid.query_radius(entities, pos_xz, fx32::from_int(60), nearby, 64u);
            const bool do_aps = (current_tick % 40u == 0u);
            for (u32 k = 0u; k < cnt; ++k) {
                const u32 fd = nearby[k];
                if (fd == d || entities.player_id[fd] != pid) continue;
                if ((entities.flags[fd] & EntityFlags::Alive) == 0u) continue;
                if (entities.hp[fd] < entities.max_hp[fd]) {
                    entities.hp[fd] += 5;
                    if (entities.hp[fd] > entities.max_hp[fd]) entities.hp[fd] = entities.max_hp[fd];
                    stats.ugv_heals++;
                }
                if (do_aps && entities.aps_charges[fd] < entities.aps_max_charges[fd]) {
                    entities.aps_charges[fd]++;
                    stats.ugv_aps_resupplies++;
                }
            }
        }

        // 2. FPV Loitering Drone (archetype 5): EW Jamming check & terminal dive-bomb strike
        if (arch == 5u) {
            const u32 cnt = grid.query_radius(entities, pos_xz, fx32::from_int(100), nearby, 64u);
            bool jammed = false;
            u32 strike_target = INVALID_DENSE_IDX;
            for (u32 k = 0u; k < cnt; ++k) {
                const u32 ed = nearby[k];
                if (entities.player_id[ed] == pid) continue;
                if ((entities.flags[ed] & EntityFlags::Alive) == 0u) continue;
                if ((entities.flags[ed] & EntityFlags::PendingDestroy) != 0u) continue;

                const i64 dist_sq_m = (entities.curr_pos[ed].xz() - pos_xz).length_sq().raw >> 32;
                if (is_entity_ew_jammer(entities, ed) && dist_sq_m <= 100LL * 100LL) {
                    jammed = true;
                    break;
                }
                if (dist_sq_m <= 8LL * 8LL && strike_target == INVALID_DENSE_IDX) {
                    strike_target = ed;
                }
            }

            if (jammed) {
                // Lost datalink inside EW bubble -> crashes harmlessly
                entities.hp[d] = 0;
                entities.flags[d] |= EntityFlags::PendingDestroy;
                stats.fpv_jammed++;
            } else if (strike_target != INVALID_DENSE_IDX) {
                // Terminal top-attack warhead detonation
                (void)projectiles.spawn(
                    entities.handle[d], entities.handle[strike_target], pid,
                    ProjectileKind::Atgm,
                    { entities.curr_pos[strike_target].x, fx32::from_int(2), entities.curr_pos[strike_target].z },
                    { fx32::zero(), fx32::from_int(-60), fx32::zero() },
                    fx32::zero(), 120, fx32::from_int(6), 4u, false);
                entities.hp[d] = 0;
                entities.flags[d] |= EntityFlags::PendingDestroy;
                stats.fpv_strikes++;
            }
        }
    }
}

} // namespace ron
