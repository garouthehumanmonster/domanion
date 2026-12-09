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


void ResourceNodeStore::init() noexcept {
    std::memset(this, 0, sizeof(ResourceNodeStore));
}

void resource_nodes_populate(
    ResourceNodeStore& nodes,
    u64 seed,
    const Vec2fx* capitals,
    u32 num_players) noexcept
{
    nodes.init();
    auto push_node = [&](Vec2fx pos, ResourceNodeKind k, u16 amount) {
        if (nodes.active_count >= MAX_RESOURCE_NODES) return;
        const i32 min_c = fx32::from_int(128).raw;
        const i32 max_c = fx32::from_int(3968).raw;
        if (pos.x.raw < min_c) pos.x.raw = min_c;
        if (pos.x.raw > max_c) pos.x.raw = max_c;
        if (pos.z.raw < min_c) pos.z.raw = min_c;
        if (pos.z.raw > max_c) pos.z.raw = max_c;
        const u32 idx = nodes.active_count++;
        nodes.pos_xz[idx]           = pos;
        nodes.kind[idx]             = static_cast<u8>(k);
        nodes.claimed[idx]          = 0u;
        nodes.amount_remaining[idx] = amount;
    };

    // Place local Timber & Metal near each player's starting capital
    for (u32 p = 0u; p < num_players && capitals != nullptr; ++p) {
        const Vec2fx cap = capitals[p];
        push_node({ cap.x + fx32::from_int(65),  cap.z + fx32::from_int(45)  }, ResourceNodeKind::TimberForest,  5000u);
        push_node({ cap.x - fx32::from_int(70),  cap.z - fx32::from_int(50)  }, ResourceNodeKind::MetalMountain, 4000u);
        push_node({ cap.x + fx32::from_int(110), cap.z - fx32::from_int(90)  }, ResourceNodeKind::OilField,      3500u);
        push_node({ cap.x - fx32::from_int(130), cap.z + fx32::from_int(120) }, ResourceNodeKind::AncientRuins,  1u);
    }

    // Place contested neutral Oil Fields and Ancient Ruins across the continent
    u64 st = (seed ^ 0x9E3779B97F4A7C15ull) | 1ull;
    auto next_u32 = [&]() -> u32 {
        st ^= st << 13;
        st ^= st >> 7;
        st ^= st << 17;
        return static_cast<u32>(st & 0xFFFFFFFFu);
    };
    for (u32 k = 0u; k < 16u; ++k) {
        const i32 rx = 800 + static_cast<i32>(next_u32() % 2496u);
        const i32 rz = 800 + static_cast<i32>(next_u32() % 2496u);
        const ResourceNodeKind nk = (k % 2u == 0u) ? ResourceNodeKind::AncientRuins : ResourceNodeKind::OilField;
        const u16 amt = (nk == ResourceNodeKind::AncientRuins) ? 1u : 4500u;
        push_node({ fx32::from_int(rx), fx32::from_int(rz) }, nk, amt);
    }
}

u32 step_resource_nodes_tick(
    ResourceNodeStore& nodes,
    const EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS]) noexcept
{
    u32 ruins_claimed = 0u;
    const u32 n_ent = entities.active_count;
    constexpr i64 HARVEST_RSQ = 24LL * 24LL; // 24 m gather radius
    constexpr i64 RUINS_RSQ   = 20LL * 20LL; // 20 m ruins claim radius

    for (u32 i = 0u; i < nodes.active_count; ++i) {
        if (nodes.amount_remaining[i] == 0u) continue;
        const auto nk = static_cast<ResourceNodeKind>(nodes.kind[i]);
        if (nk == ResourceNodeKind::AncientRuins && nodes.claimed[i] != 0u) continue;

        const i64 nx = static_cast<i64>(nodes.pos_xz[i].x.raw >> 16);
        const i64 nz = static_cast<i64>(nodes.pos_xz[i].z.raw >> 16);

        for (u32 d = 0u; d < n_ent; ++d) {
            if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
            const u8 pid = entities.player_id[d];
            if (pid >= MAX_PLAYERS || players[pid].alive == 0u) continue;

            const i64 ex = static_cast<i64>(entities.curr_pos[d].x.raw >> 16);
            const i64 ez = static_cast<i64>(entities.curr_pos[d].z.raw >> 16);
            const i64 dx = ex - nx;
            const i64 dz = ez - nz;
            const i64 dsq = dx * dx + dz * dz;

            if (nk == ResourceNodeKind::AncientRuins) {
                if (dsq <= RUINS_RSQ) {
                    nodes.claimed[i] = 1u;
                    nodes.amount_remaining[i] = 0u;
                    players[pid].stockpile.milli[static_cast<u32>(ResourceType::Knowledge)] += 150LL * ECON_MILLI_UNIT;
                    players[pid].stockpile.milli[static_cast<u32>(ResourceType::Wealth)]    += 150LL * ECON_MILLI_UNIT;
                    ruins_claimed++;
                    break;
                }
            } else if (entities.archetype_id[d] == ARCHETYPE_CITIZEN && dsq <= HARVEST_RSQ) {
                const u32 ridx = (nk == ResourceNodeKind::TimberForest)
                    ? static_cast<u32>(ResourceType::Timber)
                    : (nk == ResourceNodeKind::MetalMountain
                        ? static_cast<u32>(ResourceType::Metal)
                        : static_cast<u32>(ResourceType::Oil));
                players[pid].stockpile.milli[ridx] += 3LL * ECON_MILLI_UNIT;
                if (nodes.amount_remaining[i] > 3u) nodes.amount_remaining[i] -= 3u;
                else nodes.amount_remaining[i] = 0u;
                if (nodes.amount_remaining[i] == 0u) break;
            }
        }
    }
    return ruins_claimed;
}

} // namespace ron
