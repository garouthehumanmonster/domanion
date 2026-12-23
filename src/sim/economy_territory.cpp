#include "economy_territory.hpp"
#include "buildings_tech.hpp"
#include "core/prng.hpp"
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
    p.current_age        = 0u;
    p.attrition_level    = 2u; // 2 HP/sec baseline border attrition
    p.forced_march_ticks = 0u;
    for (u32 i = 0u; i < 4u; ++i) {
        p.market_price[i] = 100;
    }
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

bool is_unit_supplied_by_wagon(const EntityStore& entities, u32 dense_idx) noexcept {
    if (dense_idx >= entities.active_count) return false;
    if ((entities.flags[dense_idx] & EntityFlags::Alive) == 0u) return false;
    const u8 pid = entities.player_id[dense_idx];
    const i64 ux = entities.curr_pos[dense_idx].x.raw >> 16;
    const i64 uz = entities.curr_pos[dense_idx].z.raw >> 16;
    constexpr i64 AURA_RSQ = static_cast<i64>(SUPPLY_WAGON_AURA_M) * static_cast<i64>(SUPPLY_WAGON_AURA_M);

    const u32 n = entities.active_count;
    for (u32 w = 0u; w < n; ++w) {
        if ((entities.flags[w] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[w] & EntityFlags::PendingDestroy) != 0u) continue;
        if (entities.player_id[w] != pid) continue;
        if (entities.archetype_id[w] != ARCHETYPE_SUPPLY_WAGON) continue;
        const i64 dx = ux - (entities.curr_pos[w].x.raw >> 16);
        const i64 dz = uz - (entities.curr_pos[w].z.raw >> 16);
        if (dx * dx + dz * dz <= AURA_RSQ) return true;
    }
    return false;
}

u32 step_supply_wagon_resupply_tick(EntityStore& entities, const BuildingStore* buildings_or_null) noexcept {
    u32 total_healed = 0u;
    const u32 n = entities.active_count;
    constexpr i32 BASE_HEAL_PER_SEC = 4;

    for (u32 d = 0u; d < n; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (entities.archetype_id[d] >= 100u) continue; // Mobile units only
        if (entities.hp[d] <= 0 || entities.hp[d] >= entities.max_hp[d]) continue;
        if (entities.archetype_id[d] == ARCHETYPE_SUPPLY_WAGON) continue; // Wagons don't self-heal

        if (is_unit_supplied_by_wagon(entities, d)) {
            const u8 pid = entities.player_id[d];
            // Sprint 6: Versailles boosts Supply Wagon army healing (2.5x -> 10 HP/s)
            const bool has_versailles = (buildings_or_null != nullptr) &&
                player_owns_wonder(*buildings_or_null, pid, WonderType::Versailles);
            const i32 heal_rate = has_versailles ? 10 : BASE_HEAL_PER_SEC;
            const i32 missing = entities.max_hp[d] - entities.hp[d];
            const i32 heal = (missing < heal_rate) ? missing : heal_rate;
            entities.hp[d] += heal;
            total_healed += static_cast<u32>(heal);
        }
    }
    return total_healed;
}

u32 apply_hostile_territory_attrition(
    EntityStore& entities,
    const u8 (&owner_grid)[TERRITORY_CELLS],
    const PlayerEconState (&players)[MAX_PLAYERS],
    const BuildingStore* buildings_or_null,
    const TacticalBattlefieldState* battlefield_or_null) noexcept
{
    u32 total_drained = 0u;
    const u32 n = entities.active_count;

    for (u32 d = 0u; d < n; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (entities.archetype_id[d] >= 100u) continue; // Buildings immune to border attrition

        // Air units and Supply Wagons do not suffer ground border attrition
        const auto dom = static_cast<MovementDomain>(entities.domain[d]);
        if (dom == MovementDomain::Air_Low_Rotary_Swarm || dom == MovementDomain::Air_High_Sortie || dom == MovementDomain::Ballistic_Exo) continue;
        if (entities.archetype_id[d] == ARCHETYPE_SUPPLY_WAGON) continue;

        const u8 pid = entities.player_id[d];
        if (pid >= MAX_PLAYERS) continue; // Gaia immune
        if (is_unit_supplied_by_wagon(entities, d)) continue; // Shielded by friendly Supply Wagon
        // Sprint 6: Statue of Liberty grants zero attrition; Supply Patriots shield within 44 m
        if (buildings_or_null != nullptr && player_owns_wonder(*buildings_or_null, pid, WonderType::StatueOfLiberty)) continue;
        if (is_unit_in_patriot_aura(entities, d)) {
            const bool supply_patriot = (buildings_or_null != nullptr) &&
                (player_has_government(*buildings_or_null, players[pid], pid, GovernmentType::Despotism) ||
                 player_has_government(*buildings_or_null, players[pid], pid, GovernmentType::Monarchy) ||
                 player_has_government(*buildings_or_null, players[pid], pid, GovernmentType::Socialism));
            if (supply_patriot) continue;
        }

        const u8 cell_owner = territory_owner_at_world(owner_grid, entities.curr_pos[d].xz());
        if (cell_owner == TERRITORY_NEUTRAL) continue;
        if (cell_owner == static_cast<u8>(pid + 1u)) continue; // Friendly border

        const u8 enemy_pid = static_cast<u8>(cell_owner - 1u);
        if (enemy_pid >= MAX_PLAYERS) continue;

        i32 dmg = static_cast<i32>(players[enemy_pid].attrition_level);
        // Sprint 17: Blizzard weather doubles hostile territory attrition (Russians immune)
        if (battlefield_or_null != nullptr &&
            battlefield_or_null->weather == static_cast<u8>(WeatherType::Blizzard) &&
            players[pid].nation_id != static_cast<u8>(NationId::Russians)) {
            dmg *= 2;
        }
        // Sprint 6: Kremlin grants +200% enemy attrition (3x) inside owner's borders
        if (buildings_or_null != nullptr && player_owns_wonder(*buildings_or_null, enemy_pid, WonderType::Kremlin)) {
            dmg *= 3;
        }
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
    std::memset(static_cast<void*>(this), 0, sizeof(ResourceNodeStore));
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
    // Place 4 contested Rare Resources (Silk, Spice, Uranium, Gems) near map center
    const ResourceNodeKind rare_kinds[4] = {
        ResourceNodeKind::RareSilk,
        ResourceNodeKind::RareSpice,
        ResourceNodeKind::RareUranium,
        ResourceNodeKind::RareGems,
    };
    const i32 rare_offsets[4][2] = { {1750, 1750}, {2350, 1750}, {1750, 2350}, {2350, 2350} };
    for (u32 r = 0u; r < 4u; ++r) {
        const i32 jx = static_cast<i32>(next_u32() % 180u) - 90;
        const i32 jz = static_cast<i32>(next_u32() % 180u) - 90;
        push_node({ fx32::from_int(rare_offsets[r][0] + jx), fx32::from_int(rare_offsets[r][1] + jz) }, rare_kinds[r], 9999u);
    }
}

u32 step_resource_nodes_tick(
    ResourceNodeStore& nodes,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState* techs_or_null,
    DeterministicRng* rng_or_null,
    const BuildingStore* buildings_or_null) noexcept
{
    u32 ruins_claimed = 0u;
    const u32 n_ent = entities.active_count;
    constexpr i64 HARVEST_RSQ = 24LL * 24LL; // 24 m gather radius
    constexpr i64 RUINS_RSQ   = 20LL * 20LL; // 20 m ruins claim radius

    // Clear per-second Gathering flag & recompute active rare_res_mask so raided Merchants lose claims immediately
    for (u32 d = 0u; d < n_ent; ++d) {
        entities.flags[d] &= ~EntityFlags::Gathering;
    }
    for (u32 p = 0u; p < MAX_PLAYERS; ++p) {
        players[p].rare_res_mask = 0u;
    }

    for (u32 i = 0u; i < nodes.active_count; ++i) {
        if (nodes.amount_remaining[i] == 0u) continue;
        const auto nk = static_cast<ResourceNodeKind>(nodes.kind[i]);
        if (nk == ResourceNodeKind::AncientRuins && nodes.claimed[i] != 0u) continue;

        const i64 nx = static_cast<i64>(nodes.pos_xz[i].x.raw >> 16);
        const i64 nz = static_cast<i64>(nodes.pos_xz[i].z.raw >> 16);

        const bool is_rare = (static_cast<u8>(nk) >= static_cast<u8>(ResourceNodeKind::RareSilk));
        if (is_rare) {
            nodes.claimed[i] = 0u; // Must be actively worked by a live Merchant/trader
        }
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
                const u16 arch = entities.archetype_id[d];
                const bool sprint6_mode = (techs_or_null != nullptr || rng_or_null != nullptr);
                const bool can_claim = sprint6_mode ? (arch == ARCHETYPE_SCOUT || arch == ARCHETYPE_CITIZEN) : true;
                if (can_claim && dsq <= RUINS_RSQ) {
                    nodes.claimed[i] = 1u;
                    nodes.amount_remaining[i] = 0u;
                    if (sprint6_mode) {
                        const u8 sci_tier = (techs_or_null != nullptr) ? techs_or_null[pid].science_level : 0u;
                        const i64 mult_pct = 100LL + static_cast<i64>(sci_tier) * 25LL;
                        const u64 roll = (rng_or_null != nullptr)
                            ? rng_or_null->next_u64()
                            : (static_cast<u64>(i + 1u) * 6364136223846793005ULL + static_cast<u64>(pid));
                        const i64 base_know = (120LL + static_cast<i64>(roll % 61ULL)) * mult_pct / 100LL;
                        const i64 base_wlth = (120LL + static_cast<i64>((roll >> 8) % 61ULL)) * mult_pct / 100LL;
                        const u32 bonus_res = static_cast<u32>((roll >> 16) % 3ULL);
                        const i64 bonus_amt = (80LL * mult_pct) / 100LL;
                        players[pid].stockpile.milli[static_cast<u32>(ResourceType::Knowledge)] += base_know * ECON_MILLI_UNIT;
                        players[pid].stockpile.milli[static_cast<u32>(ResourceType::Wealth)]    += base_wlth * ECON_MILLI_UNIT;
                        players[pid].stockpile.milli[bonus_res]                                 += bonus_amt * ECON_MILLI_UNIT;
                    } else {
                        players[pid].stockpile.milli[static_cast<u32>(ResourceType::Knowledge)] += 150LL * ECON_MILLI_UNIT;
                        players[pid].stockpile.milli[static_cast<u32>(ResourceType::Wealth)]    += 150LL * ECON_MILLI_UNIT;
                    }
                    ruins_claimed++;
                    break;
                }
            } else if (is_rare) {
                // Sprint 6: Merchants unpack into Trading Posts on Rare Resources (Citizens/Caravans also supported)
                const u16 arch = entities.archetype_id[d];
                if ((arch == ARCHETYPE_MERCHANT || arch == ARCHETYPE_CITIZEN || arch == ARCHETYPE_CARAVAN) && dsq <= HARVEST_RSQ) {
                    const u8 rbit = static_cast<u8>(1u << (static_cast<u8>(nk) - static_cast<u8>(ResourceNodeKind::RareSilk)));
                    players[pid].rare_res_mask |= rbit;
                    nodes.claimed[i] = static_cast<u8>(pid + 1u);
                    entities.flags[d] |= EntityFlags::Gathering;
                    // Porcelain Tower grants +200% (3x) Rare Resource income
                    const i64 rare_mult = (buildings_or_null != nullptr &&
                                           player_owns_wonder(*buildings_or_null, pid, WonderType::PorcelainTower)) ? 3LL : 1LL;
                    players[pid].stockpile.milli[static_cast<u32>(ResourceType::Wealth)] += 2LL * rare_mult * ECON_MILLI_UNIT;
                    if (nk == ResourceNodeKind::RareUranium) {
                        players[pid].stockpile.milli[static_cast<u32>(ResourceType::Knowledge)] += 2LL * rare_mult * ECON_MILLI_UNIT;
                    } else if (nk == ResourceNodeKind::RareSpice) {
                        players[pid].stockpile.milli[static_cast<u32>(ResourceType::Food)] += 2LL * rare_mult * ECON_MILLI_UNIT;
                    }
                    break;
                }
            } else if (entities.archetype_id[d] == ARCHETYPE_CITIZEN && dsq <= HARVEST_RSQ) {
                const u32 ridx = (nk == ResourceNodeKind::TimberForest)
                    ? static_cast<u32>(ResourceType::Timber)
                    : (nk == ResourceNodeKind::MetalMountain
                        ? static_cast<u32>(ResourceType::Metal)
                        : static_cast<u32>(ResourceType::Oil));
                // Germans get +15% industry gather bonus (4 instead of 3 on Timber/Metal)
                const i64 gain = (players[pid].nation_id == static_cast<u8>(NationId::Germans) &&
                                  (nk == ResourceNodeKind::TimberForest || nk == ResourceNodeKind::MetalMountain)) ? 4LL : 3LL;
                players[pid].stockpile.milli[ridx] += gain * ECON_MILLI_UNIT;
                entities.flags[d] |= EntityFlags::Gathering;
                if (nodes.amount_remaining[i] > static_cast<u16>(gain)) nodes.amount_remaining[i] -= static_cast<u16>(gain);
                else nodes.amount_remaining[i] = 0u;
                if (nodes.amount_remaining[i] == 0u) break;
            }
        }
    }
    return ruins_claimed;
}


u32 step_citizen_auto_gather_tick(
    EntityStore& entities,
    const ResourceNodeStore& nodes) noexcept
{
    if (nodes.active_count == 0u) return 0u;
    u32 dispatched = 0u;
    constexpr i64 MAX_SEEK_RSQ = 180LL * 180LL;
    constexpr i64 ALREADY_RSQ  = 18LL * 18LL;

    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (entities.archetype_id[d] != ARCHETYPE_CITIZEN) continue;
        if (entities.current_order[d] != static_cast<u8>(OrderType::Idle)) continue;

        const i64 ex = static_cast<i64>(entities.curr_pos[d].x.raw >> 16);
        const i64 ez = static_cast<i64>(entities.curr_pos[d].z.raw >> 16);

        u32 best_idx = MAX_RESOURCE_NODES;
        i64 best_dsq = MAX_SEEK_RSQ + 1LL;
        for (u32 i = 0u; i < nodes.active_count; ++i) {
            if (nodes.amount_remaining[i] == 0u) continue;
            const auto nk = static_cast<ResourceNodeKind>(nodes.kind[i]);
            if (nk == ResourceNodeKind::AncientRuins) continue;
            const i64 nx = static_cast<i64>(nodes.pos_xz[i].x.raw >> 16);
            const i64 nz = static_cast<i64>(nodes.pos_xz[i].z.raw >> 16);
            const i64 dx = nx - ex;
            const i64 dz = nz - ez;
            const i64 dsq = dx * dx + dz * dz;
            if (dsq < best_dsq) {
                best_dsq = dsq;
                best_idx = i;
            }
        }
        if (best_idx < nodes.active_count && best_dsq > ALREADY_RSQ) {
            entities.current_order[d] = static_cast<u8>(OrderType::Move);
            entities.target_pos_xz[d] = nodes.pos_xz[best_idx];
            entities.flags[d] |= EntityFlags::Moving;
            dispatched++;
        }
    }
    return dispatched;
}


bool is_unit_in_general_aura(const EntityStore& entities, u32 dense_idx) noexcept {
    if (dense_idx >= entities.active_count) return false;
    const u8 pid = entities.player_id[dense_idx];
    if (pid >= MAX_PLAYERS) return false;

    const i64 ux = static_cast<i64>(entities.curr_pos[dense_idx].x.raw >> 16);
    const i64 uz = static_cast<i64>(entities.curr_pos[dense_idx].z.raw >> 16);
    constexpr i64 AURA_RSQ = static_cast<i64>(GENERAL_AURA_M) * static_cast<i64>(GENERAL_AURA_M);

    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (entities.archetype_id[d] != ARCHETYPE_GENERAL) continue;
        if (entities.player_id[d] != pid) continue;

        const i64 gx = static_cast<i64>(entities.curr_pos[d].x.raw >> 16);
        const i64 gz = static_cast<i64>(entities.curr_pos[d].z.raw >> 16);
        const i64 dx = gx - ux;
        const i64 dz = gz - uz;
        if (dx * dx + dz * dz <= AURA_RSQ) {
            return true;
        }
    }
    return false;
}

u32 step_general_craft_and_aura_tick(EntityStore& entities) noexcept {
    u32 buffed_count = 0u;
    constexpr i64 AURA_RSQ = static_cast<i64>(GENERAL_AURA_M) * static_cast<i64>(GENERAL_AURA_M);

    // 1. Regenerate Craft energy (+5/s up to GENERAL_MAX_CRAFT) on Generals, Patriots, and Spies
    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        const u16 a = entities.archetype_id[d];
        if (a != ARCHETYPE_GENERAL && a != ARCHETYPE_SPY && a != ARCHETYPE_PATRIOT) continue;
        i32 craft = entities.capacitor_energy[d];
        craft += 5;
        if (craft > GENERAL_MAX_CRAFT) craft = GENERAL_MAX_CRAFT;
        entities.capacitor_energy[d] = craft;
    }

    // 2. Grant +2 HP/s command vigor to friendly mobile units within 38 m of a living General
    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (entities.archetype_id[d] >= 100u) continue;
        if (entities.hp[d] <= 0 || entities.hp[d] >= entities.max_hp[d]) continue;

        const u8 pid = entities.player_id[d];
        const i64 ux = static_cast<i64>(entities.curr_pos[d].x.raw >> 16);
        const i64 uz = static_cast<i64>(entities.curr_pos[d].z.raw >> 16);

        bool in_aura = false;
        for (u32 g = 0u; g < entities.active_count; ++g) {
            if ((entities.flags[g] & EntityFlags::Alive) == 0u) continue;
            if ((entities.flags[g] & EntityFlags::PendingDestroy) != 0u) continue;
            if (entities.archetype_id[g] != ARCHETYPE_GENERAL) continue;
            if (entities.player_id[g] != pid) continue;
            const i64 gx = static_cast<i64>(entities.curr_pos[g].x.raw >> 16);
            const i64 gz = static_cast<i64>(entities.curr_pos[g].z.raw >> 16);
            const i64 dx = gx - ux;
            const i64 dz = gz - uz;
            if (dx * dx + dz * dz <= AURA_RSQ) {
                in_aura = true;
                break;
            }
        }
        if (in_aura) {
            i32 next_hp = entities.hp[d] + 2;
            if (next_hp > entities.max_hp[d]) next_hp = entities.max_hp[d];
            entities.hp[d] = next_hp;
            buffed_count++;
        }
    }
    return buffed_count;
}

bool trigger_general_forced_march(
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u8 player_id,
    EntityHandle general_or_null) noexcept
{
    if (player_id >= MAX_PLAYERS || players[player_id].alive == 0u) return false;

    u32 gen_dense = INVALID_DENSE_IDX;
    if (!general_or_null.is_null()) {
        const u32 d = entities.resolve_dense(general_or_null);
        if (d != INVALID_DENSE_IDX &&
            (entities.flags[d] & EntityFlags::Alive) != 0u &&
            (entities.flags[d] & EntityFlags::PendingDestroy) == 0u &&
            entities.player_id[d] == player_id &&
            entities.archetype_id[d] == ARCHETYPE_GENERAL &&
            entities.capacitor_energy[d] >= GENERAL_FORCED_MARCH_COST) {
            gen_dense = d;
        }
    }
    if (gen_dense == INVALID_DENSE_IDX) {
        for (u32 d = 0u; d < entities.active_count; ++d) {
            if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
            if (entities.player_id[d] != player_id) continue;
            if (entities.archetype_id[d] != ARCHETYPE_GENERAL) continue;
            if (entities.capacitor_energy[d] >= GENERAL_FORCED_MARCH_COST) {
                gen_dense = d;
                break;
            }
        }
    }
    if (gen_dense == INVALID_DENSE_IDX) return false;

    entities.capacitor_energy[gen_dense] -= GENERAL_FORCED_MARCH_COST;
    players[player_id].forced_march_ticks = GENERAL_FORCED_MARCH_TICKS;

    const i64 gx = static_cast<i64>(entities.curr_pos[gen_dense].x.raw >> 16);
    const i64 gz = static_cast<i64>(entities.curr_pos[gen_dense].z.raw >> 16);
    constexpr i64 MARCH_RSQ = 64LL * 64LL; // 64 m activation radius around General

    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (entities.player_id[d] != player_id) continue;
        if (entities.archetype_id[d] >= 100u) continue;

        const i64 ux = static_cast<i64>(entities.curr_pos[d].x.raw >> 16);
        const i64 uz = static_cast<i64>(entities.curr_pos[d].z.raw >> 16);
        const i64 dx = ux - gx;
        const i64 dz = uz - gz;
        if (dx * dx + dz * dz <= MARCH_RSQ) {
            entities.flags[d] |= EntityFlags::ForcedMarch;
        }
    }
    return true;
}

bool market_exchange_trade(
    PlayerEconState& player,
    ResourceType commodity,
    bool is_buy,
    bool super_collider_discount) noexcept
{
    if (player.alive == 0u) return false;
    const u32 cidx = static_cast<u32>(commodity);
    if (cidx >= 4u) return false; // Only Food(0), Timber(1), Metal(2), Oil(3) are traded for Wealth

    i32& price = player.market_price[cidx];
    if (price < MARKET_MIN_PRICE) price = MARKET_MIN_PRICE;
    if (price > MARKET_MAX_PRICE) price = MARKET_MAX_PRICE;

    const i64 lot_milli = static_cast<i64>(MARKET_LOT_UNITS) * ECON_MILLI_UNIT;
    const u32 widx = static_cast<u32>(ResourceType::Wealth);

    const bool is_cap = (player.government_type == static_cast<u8>(GovernmentType::Capitalism));
    const i32 price_step = super_collider_discount ? 5 : 10;
    if (is_buy) {
        i32 eff_price = is_cap ? ((price * 90) / 100) : price;
        if (super_collider_discount) eff_price = (eff_price * 95) / 100;
        const i64 wealth_cost_milli = static_cast<i64>(eff_price) * ECON_MILLI_UNIT;
        if (player.stockpile.milli[widx] < wealth_cost_milli) return false;
        player.stockpile.milli[widx] -= wealth_cost_milli;
        player.stockpile.milli[cidx] += lot_milli;
        price += price_step;
        if (price > MARKET_MAX_PRICE) price = MARKET_MAX_PRICE;
        return true;
    } else {
        if (player.stockpile.milli[cidx] < lot_milli) return false;
        i32 sell_pct = is_cap ? 95 : 80;
        if (super_collider_discount) sell_pct = sell_pct + (100 - sell_pct) / 2; // -50% spread
        const i32 sell_yield = (price * sell_pct) / 100;
        player.stockpile.milli[cidx] -= lot_milli;
        player.stockpile.milli[widx] += static_cast<i64>(sell_yield) * ECON_MILLI_UNIT;
        price -= price_step;
        if (price < MARKET_MIN_PRICE) price = MARKET_MIN_PRICE;
        return true;
    }
}


bool is_unit_in_patriot_aura(const EntityStore& entities, u32 dense_idx) noexcept {
    if (dense_idx >= entities.active_count) return false;
    const u8 pid = entities.player_id[dense_idx];
    if (pid >= MAX_PLAYERS) return false;
    const i64 ux = static_cast<i64>(entities.curr_pos[dense_idx].x.raw >> 16);
    const i64 uz = static_cast<i64>(entities.curr_pos[dense_idx].z.raw >> 16);
    constexpr i64 AURA_RSQ = static_cast<i64>(PATRIOT_AURA_M) * static_cast<i64>(PATRIOT_AURA_M);

    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (entities.archetype_id[d] != ARCHETYPE_PATRIOT) continue;
        if (entities.player_id[d] != pid) continue;
        const i64 gx = static_cast<i64>(entities.curr_pos[d].x.raw >> 16);
        const i64 gz = static_cast<i64>(entities.curr_pos[d].z.raw >> 16);
        const i64 dx = gx - ux;
        const i64 dz = gz - uz;
        if (dx * dx + dz * dz <= AURA_RSQ) return true;
    }
    return false;
}

bool trigger_general_ability(
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u8 player_id,
    u8 ability_id,
    EntityHandle general_or_null) noexcept
{
    if (ability_id == 0u) {
        return trigger_general_forced_march(entities, players, player_id, general_or_null);
    }
    if (player_id >= MAX_PLAYERS || players[player_id].alive == 0u) return false;

    const i32 craft_cost = (ability_id == 1u) ? GENERAL_ENTRENCH_COST
                         : (ability_id == 2u) ? GENERAL_AMBUSH_COST
                         : GENERAL_DECOY_COST;

    u32 gen_dense = INVALID_DENSE_IDX;
    if (!general_or_null.is_null()) {
        const u32 d = entities.resolve_dense(general_or_null);
        if (d != INVALID_DENSE_IDX &&
            (entities.flags[d] & EntityFlags::Alive) != 0u &&
            (entities.flags[d] & EntityFlags::PendingDestroy) == 0u &&
            entities.player_id[d] == player_id &&
            entities.archetype_id[d] == ARCHETYPE_GENERAL &&
            entities.capacitor_energy[d] >= craft_cost) {
            gen_dense = d;
        }
    }
    if (gen_dense == INVALID_DENSE_IDX) {
        for (u32 d = 0u; d < entities.active_count; ++d) {
            if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
            if (entities.player_id[d] != player_id) continue;
            if (entities.archetype_id[d] != ARCHETYPE_GENERAL) continue;
            if (entities.capacitor_energy[d] >= craft_cost) {
                gen_dense = d;
                break;
            }
        }
    }
    if (gen_dense == INVALID_DENSE_IDX) return false;

    entities.capacitor_energy[gen_dense] -= craft_cost;
    const i64 gx = static_cast<i64>(entities.curr_pos[gen_dense].x.raw >> 16);
    const i64 gz = static_cast<i64>(entities.curr_pos[gen_dense].z.raw >> 16);
    constexpr i64 ABIL_RSQ = 48LL * 48LL;

    if (ability_id == 1u) {
        // Entrench: fortify friendly ground units within 48 m (-30% incoming damage)
        for (u32 d = 0u; d < entities.active_count; ++d) {
            if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if (entities.player_id[d] != player_id || entities.archetype_id[d] >= 100u) continue;
            const i64 dx = static_cast<i64>(entities.curr_pos[d].x.raw >> 16) - gx;
            const i64 dz = static_cast<i64>(entities.curr_pos[d].z.raw >> 16) - gz;
            if (dx * dx + dz * dz <= ABIL_RSQ) {
                entities.flags[d] |= EntityFlags::Entrenched;
            }
        }
        return true;
    } else if (ability_id == 2u) {
        // Ambush: cloak friendly units within 48 m and set ambush timer
        players[player_id].ambush_ticks_hi = 120u; // 6 s
        for (u32 d = 0u; d < entities.active_count; ++d) {
            if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if (entities.player_id[d] != player_id || entities.archetype_id[d] >= 100u) continue;
            const i64 dx = static_cast<i64>(entities.curr_pos[d].x.raw >> 16) - gx;
            const i64 dz = static_cast<i64>(entities.curr_pos[d].z.raw >> 16) - gz;
            if (dx * dx + dz * dz <= ABIL_RSQ) {
                entities.flags[d] |= EntityFlags::StealthActive;
            }
        }
        return true;
    } else if (ability_id == 3u) {
        // Decoy: spawn 2 low-HP decoy infantry beside General
        const Vec3fx base_p = entities.curr_pos[gen_dense];
        for (i32 k = 0; k < 2; ++k) {
            SpawnParams sp{};
            sp.archetype_id = ARCHETYPE_INFANTRY;
            sp.player_id    = player_id;
            sp.domain       = MovementDomain::Land_Infantry;
            sp.pos          = { base_p.x + fx32::from_int(k == 0 ? 5 : -5), base_p.y, base_p.z + fx32::from_int(4) };
            sp.move_speed   = fx32::from_int(8);
            sp.radius       = fx32::one();
            sp.max_hp       = 35;
            (void)entities.spawn(sp);
        }
        return true;
    }
    return false;
}

bool trigger_spy_ability(
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u8 player_id,
    u8 ability_id,
    EntityHandle spy_handle,
    EntityHandle target_handle) noexcept
{
    if (player_id >= MAX_PLAYERS || players[player_id].alive == 0u) return false;

    u32 spy_d = INVALID_DENSE_IDX;
    if (!spy_handle.is_null()) {
        const u32 d = entities.resolve_dense(spy_handle);
        if (d != INVALID_DENSE_IDX &&
            (entities.flags[d] & EntityFlags::Alive) != 0u &&
            entities.player_id[d] == player_id &&
            entities.archetype_id[d] == ARCHETYPE_SPY) {
            spy_d = d;
        }
    }
    if (spy_d == INVALID_DENSE_IDX) {
        for (u32 d = 0u; d < entities.active_count; ++d) {
            if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if (entities.player_id[d] != player_id || entities.archetype_id[d] != ARCHETYPE_SPY) continue;
            spy_d = d;
            break;
        }
    }
    if (spy_d == INVALID_DENSE_IDX) return false;

    if (ability_id == 0u) {
        // Toggle Cloak
        entities.flags[spy_d] ^= EntityFlags::StealthActive;
        return true;
    }

    const u32 td = target_handle.is_null() ? INVALID_DENSE_IDX : entities.resolve_dense(target_handle);
    if (td == INVALID_DENSE_IDX || (entities.flags[td] & EntityFlags::Alive) == 0u) return false;
    if (entities.player_id[td] == player_id) return false;

    const i64 dx = static_cast<i64>(entities.curr_pos[td].x.raw >> 16) - static_cast<i64>(entities.curr_pos[spy_d].x.raw >> 16);
    const i64 dz = static_cast<i64>(entities.curr_pos[td].z.raw >> 16) - static_cast<i64>(entities.curr_pos[spy_d].z.raw >> 16);
    if (dx * dx + dz * dz > 56LL * 56LL) return false;

    if (ability_id == 1u) {
        // Bribe: convert enemy mobile non-hero unit (costs 60 Craft + 120 Wealth)
        if (entities.archetype_id[td] >= 100u ||
            entities.archetype_id[td] == ARCHETYPE_GENERAL ||
            entities.archetype_id[td] == ARCHETYPE_PATRIOT) return false;
        if (entities.capacitor_energy[spy_d] < SPY_BRIBE_COST) return false;
        const ResourceBundle bribe_cost = ResourceBundle::from_units(0, 0, 0, 0, 120, 0);
        if (!econ_try_spend(players[player_id], bribe_cost)) return false;
        entities.capacitor_energy[spy_d] -= SPY_BRIBE_COST;
        entities.player_id[td] = player_id;
        entities.flags[td] |= EntityFlags::Bribed;
        entities.flags[spy_d] &= ~EntityFlags::StealthActive; // Breaks cloak on action
        return true;
    } else if (ability_id == 2u) {
        // Informer: gather intel (+30 Knowledge, reveals target)
        if (entities.capacitor_energy[spy_d] < 25) return false;
        entities.capacitor_energy[spy_d] -= 25;
        players[player_id].stockpile.milli[static_cast<u32>(ResourceType::Knowledge)] += 30LL * ECON_MILLI_UNIT;
        entities.flags[td] &= ~EntityFlags::StealthActive;
        return true;
    } else if (ability_id == 3u) {
        // Sabotage: deal 220 damage to enemy building or heavy unit
        if (entities.capacitor_energy[spy_d] < SPY_SABOTAGE_COST) return false;
        entities.capacitor_energy[spy_d] -= SPY_SABOTAGE_COST;
        if (entities.hp[td] > 220) entities.hp[td] -= 220;
        else {
            entities.hp[td] = 0;
            entities.flags[td] |= EntityFlags::PendingDestroy;
        }
        entities.weapon_cooldown_ticks[td] = 80u;
        entities.flags[spy_d] &= ~EntityFlags::StealthActive;
        return true;
    }
    return false;
}

} // namespace ron
