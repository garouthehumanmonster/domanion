#include "economy_territory.hpp"
#include <cstring>

namespace ron {

void econ_init_player(PlayerEconState& p, bool active) noexcept {
    p = PlayerEconState{};
    p.alive = active ? 1u : 0u;
    if (!active) return;

    // Standard Age I starting stockpile (Food, Timber, Metal, Oil, Wealth, Knowledge)
    p.stockpile = ResourceBundle::from_units(200, 200, 100, 0, 100, 50);
    // Base civic trickle per minute (so players are never hard-locked)
    p.income_per_min = ResourceBundle::from_units(30, 30, 15, 0, 15, 10);
    p.upkeep_per_min = ResourceBundle{};
    // Age I commerce cap: 150/min per resource (scales up with Ages/Techs)
    p.commerce_cap_per_min = ResourceBundle::from_units(150, 150, 150, 150, 150, 150);

    p.population_used = 0u;
    p.population_cap  = 200u;
    p.territory_cells = 0u;
    p.cities_owned    = 0u;
    p.current_age     = 0u;
    p.attrition_level = 2u; // 2 HP/sec baseline border attrition
}

bool econ_can_afford(const PlayerEconState& p, const ResourceBundle& cost) noexcept {
    if (p.alive == 0u) return false;
    return p.stockpile.has_at_least(cost);
}

bool econ_try_spend(PlayerEconState& p, const ResourceBundle& cost) noexcept {
    if (!econ_can_afford(p, cost)) return false;
    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
        p.stockpile.milli[r] -= cost.milli[r];
    }
    return true;
}

void econ_step_tick(PlayerEconState (&players)[MAX_PLAYERS]) noexcept {
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        PlayerEconState& p = players[pid];
        if (p.alive == 0u) continue;

        for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
            const i64 gross  = p.income_per_min.milli[r];
            const i64 cap    = p.commerce_cap_per_min.milli[r];
            const i64 capped = (gross < cap) ? gross : cap;
            const i64 net_pm = capped - p.upkeep_per_min.milli[r];

            // Integer division towards zero (exact milli-units per 20 Hz tick)
            const i64 delta_tick = net_pm / ECON_TICKS_PER_MIN;
            const i64 next_val   = p.stockpile.milli[r] + delta_tick;
            p.stockpile.milli[r] = (next_val > 0LL) ? next_val : 0LL;
        }
    }
}

void territory_rasterize_fixed(
    const TerritoryAnchor* anchors,
    u32 anchor_count,
    const u8* surface_grid_or_null,
    u8 (&out_owner)[TERRITORY_CELLS],
    PlayerEconState (&players)[MAX_PLAYERS]) noexcept
{
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        players[pid].territory_cells = 0u;
    }

    if (anchors == nullptr || anchor_count == 0u) {
        std::memset(out_owner, 0, sizeof(out_owner));
        return;
    }

    // Precompute integer cell-center constants in Q16.16 meters:
    // cell center = (idx * 8 + 4) meters
    for (u32 j = 0u; j < TERRITORY_DIM; ++j) {
        const i32 cz_raw = static_cast<i32>((j * TERRITORY_CELL_SIZE + 4u) << 16);
        const u32 row_off = j * TERRITORY_DIM;

        for (u32 i = 0u; i < TERRITORY_DIM; ++i) {
            const u32 cell_idx = row_off + i;

            // Optional water mask: 0 = deep/shallow water -> neutral
            if (surface_grid_or_null != nullptr && surface_grid_or_null[cell_idx] == 0u) {
                out_owner[cell_idx] = TERRITORY_NEUTRAL;
                continue;
            }

            const i32 cx_raw = static_cast<i32>((i * TERRITORY_CELL_SIZE + 4u) << 16);

            i64 best_score = -1LL; // Q16.16 in [0, 65536]
            u8  best_owner = TERRITORY_NEUTRAL;
            u32 best_idx   = 0xFFFFFFFFu;

            for (u32 a = 0u; a < anchor_count; ++a) {
                const TerritoryAnchor& anc = anchors[a];
                if (anc.owner_1based == TERRITORY_NEUTRAL || anc.owner_1based > MAX_PLAYERS) {
                    continue;
                }
                if (anc.radius_m.raw <= 0) continue;

                const i64 dx = static_cast<i64>(cx_raw) - static_cast<i64>(anc.pos_xz.x.raw);
                const i64 dz = static_cast<i64>(cz_raw) - static_cast<i64>(anc.pos_xz.z.raw);
                const i64 rad = static_cast<i64>(anc.radius_m.raw);

                // Fast AABB reject before square/sqrt
                if (dx >= rad || dx <= -rad || dz >= rad || dz <= -rad) continue;

                // Distance squared in Q16.16^2 = Q32.32
                const u64 dist_sq = static_cast<u64>(dx * dx) + static_cast<u64>(dz * dz);
                const u64 rad_sq  = static_cast<u64>(rad * rad);
                if (dist_sq >= rad_sq) continue;

                const i64 dist = static_cast<i64>(isqrt_u64(dist_sq));
                // Score = ((rad - dist) << 16) / rad in [1, 65536]
                const i64 score = ((rad - dist) << 16) / rad;

                if (best_idx == 0xFFFFFFFFu || score > best_score ||
                    (score == best_score && (anc.owner_1based < best_owner ||
                     (anc.owner_1based == best_owner && a < best_idx))))
                {
                    best_score = score;
                    best_owner = anc.owner_1based;
                    best_idx   = a;
                }
            }

            out_owner[cell_idx] = best_owner;
            if (best_owner >= 1u && best_owner <= MAX_PLAYERS) {
                players[best_owner - 1u].territory_cells++;
            }
        }
    }
}

u8 territory_owner_at_world(const u8 (&owner_grid)[TERRITORY_CELLS], Vec2fx pos_xz) noexcept {
    i32 gx = pos_xz.x.raw >> 19; // divide by 8 m (8 * 65536 = 2^19)
    i32 gz = pos_xz.z.raw >> 19;
    if (gx < 0) gx = 0;
    if (gx >= static_cast<i32>(TERRITORY_DIM)) gx = static_cast<i32>(TERRITORY_DIM - 1u);
    if (gz < 0) gz = 0;
    if (gz >= static_cast<i32>(TERRITORY_DIM)) gz = static_cast<i32>(TERRITORY_DIM - 1u);
    return owner_grid[static_cast<u32>(gz) * TERRITORY_DIM + static_cast<u32>(gx)];
}

u32 apply_hostile_territory_attrition(
    EntityStore& entities,
    const u8 (&owner_grid)[TERRITORY_CELLS],
    const PlayerEconState (&players)[MAX_PLAYERS]) noexcept
{
    u32 total_drained = 0u;
    const u32 n = entities.active_count;

    for (u32 d = 0u; d < n; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;

        // Air units do not suffer ground border attrition
        const auto dom = static_cast<MovementDomain>(entities.domain[d]);
        if (dom == MovementDomain::Air_Low_Rotary_Swarm || dom == MovementDomain::Air_High_Sortie || dom == MovementDomain::Ballistic_Exo) continue;

        const u8 pid = entities.player_id[d];
        if (pid >= MAX_PLAYERS) continue; // Gaia immune

        const u8 cell_owner = territory_owner_at_world(owner_grid, entities.curr_pos[d].xz());
        if (cell_owner == TERRITORY_NEUTRAL) continue;
        if (cell_owner == static_cast<u8>(pid + 1u)) continue; // Friendly border

        const u8 enemy_pid = static_cast<u8>(cell_owner - 1u);
        if (enemy_pid >= MAX_PLAYERS) continue;

        const i32 dmg = static_cast<i32>(players[enemy_pid].attrition_level);
        if (dmg <= 0) continue;

        if (entities.hp[d] > dmg) {
            entities.hp[d] -= dmg;
            total_drained += static_cast<u32>(dmg);
        } else {
            total_drained += static_cast<u32>(entities.hp[d] > 0 ? entities.hp[d] : 0);
            entities.hp[d] = 0;
            entities.flags[d] |= EntityFlags::PendingDestroy;
        }
    }

    return total_drained;
}

} // namespace ron
