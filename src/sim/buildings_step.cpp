#include "buildings_internal.hpp"
#include "flowfield.hpp"
#include "game_db.hpp"
#include <cstring>

namespace ron {

u32 buildings_step_tick(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS],
    u8 (&territory_owner)[TERRITORY_CELLS],
    const u8* surface_grid_or_null,
    const db::GameDb* game_db_or_null) noexcept
{
    u32 spawned_this_tick = 0u;

    // 1. Reset per-player building income, pop_cap, cities_owned before summing
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        if (players[pid].alive == 0u) continue;
        players[pid].income_per_min = ResourceBundle::from_units(30, 30, 15, 0, 15, 10);
        players[pid].population_cap = 200u + get_age_spec(techs[pid].current_age).pop_cap_bonus
                                           + static_cast<u32>(techs[pid].military_level) * 25u;
        players[pid].cities_owned    = 0u;
        players[pid].wonder_count    = 0u;
        players[pid].patriot_alive   = 0u;
        buildings.player_wonder_points[pid] = 0u;
        players[pid].attrition_level = static_cast<u8>(2u + techs[pid].civic_level * 2u);
    }

    // 2. Step construction, training queues, and destroy dead buildings
    u32 i = 0u;
    while (i < buildings.active_count) {
        // Sync HP from mirror entity if alive
        if (!buildings.mirror_entity[i].is_null()) {
            const u32 d = entities.resolve_dense(buildings.mirror_entity[i]);
            if (d == INVALID_DENSE_IDX || entities.hp[d] <= 0) {
                buildings.remove_at_dense(i, entities);
                continue;
            }
            if (buildings.completed[i] != 0u) {
                buildings.hp[i] = entities.hp[d];
            }
        }
        if (buildings.hp[i] <= 0) {
            buildings.remove_at_dense(i, entities);
            continue;
        }

        const u8 pid = buildings.player_id[i];
        const auto btype = static_cast<BuildingType>(buildings.type_id[i]);
        const BuildingSpec bspec = resolve_building_spec(btype, game_db_or_null);

        if (buildings.completed[i] == 0u) {
            buildings.build_progress_ticks[i]++;
            // Linear HP ramp during construction
            const i32 target_hp = (buildings.max_hp[i] * static_cast<i32>(buildings.build_progress_ticks[i]))
                                / (buildings.build_total_ticks[i] > 0u ? static_cast<i32>(buildings.build_total_ticks[i]) : 1);
            if (target_hp > buildings.hp[i]) {
                buildings.hp[i] = target_hp;
                const u32 d = entities.resolve_dense(buildings.mirror_entity[i]);
                if (d != INVALID_DENSE_IDX) entities.hp[d] = target_hp;
            }
            if (buildings.build_progress_ticks[i] >= buildings.build_total_ticks[i]) {
                buildings.completed[i] = 1u;
                buildings.hp[i] = buildings.max_hp[i];
                const u32 d = entities.resolve_dense(buildings.mirror_entity[i]);
                if (d != INVALID_DENSE_IDX) {
                    entities.hp[d] = buildings.max_hp[i];
                    entities.flags[d] &= ~EntityFlags::UnderConstruction;
                }
                if (btype == BuildingType::MissileSilo) {
                    buildings.silo_missiles[i] = 1u;
                }
                if (btype == BuildingType::Wonder) {
                    apply_wonder_completed(buildings, entities, players, i);
                }
                if (buildings.territory_radius[i].raw > 0) {
                    buildings.territory_dirty = 1u;
                }
            }
        }
        if (buildings.completed[i] != 0u) {
            // Tick down post-capture Assimilation timer (city produces no income/training until assimilated)
            if (buildings.assimilation_ticks[i] > 0u) {
                buildings.assimilation_ticks[i]--;
            }
            const bool assimilated = (buildings.assimilation_ticks[i] == 0u);
            // Operational building contributes income + pop cap + city count + Market commerce cap
            if (assimilated && pid < MAX_PLAYERS && players[pid].alive != 0u) {
                players[pid].income_per_min.add(bspec.income_pm);
                players[pid].population_cap += bspec.pop_cap_bonus;
                // University Scholars: +10 Knowledge/min each (+20% per Science tech, +25% for Greeks)
                if (btype == BuildingType::University && buildings.scholar_count[i] > 0u) {
                    i64 per_scholar = 10LL + static_cast<i64>(techs[pid].science_level) * 3LL;
                    if (players[pid].nation_id == static_cast<u8>(NationId::Greeks)) {
                        per_scholar = (per_scholar * 125LL) / 100LL;
                    }
                    players[pid].income_per_min.milli[static_cast<u32>(ResourceType::Knowledge)] +=
                        static_cast<i64>(buildings.scholar_count[i]) * per_scholar * ECON_MILLI_UNIT;
                }
                // Egyptian Power of the Nile: Farms also generate +2 Wealth/min
                if (btype == BuildingType::Farm && players[pid].nation_id == static_cast<u8>(NationId::Egyptians)) {
                    players[pid].income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] += 2LL * ECON_MILLI_UNIT;
                }
                if (btype == BuildingType::Market) {
                    const i64 mkt_cap = (get_age_spec(techs[pid].current_age).base_commerce_cap_pm
                                       + static_cast<i64>(techs[pid].commerce_level) * 100LL
                                       + 25LL) * ECON_MILLI_UNIT;
                    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                        if (players[pid].commerce_cap_per_min.milli[r] < mkt_cap) {
                            players[pid].commerce_cap_per_min.milli[r] = mkt_cap;
                        }
                    }
                }
                if (btype == BuildingType::Wonder) {
                    players[pid].wonder_count++;
                    const u8 wt = buildings.wonder_type[i];
                    if (wt > 0u && wt < static_cast<u8>(WonderType::Count)) {
                        const WonderSpec& ws = get_wonder_spec(static_cast<WonderType>(wt));
                        buildings.player_wonder_points[pid] = static_cast<u8>(
                            buildings.player_wonder_points[pid] + ws.wonder_points);
                    } else {
                        buildings.player_wonder_points[pid]++;
                    }
                }
                if (btype == BuildingType::CityCenter) {
                    players[pid].cities_owned++;
                    const u8 ctier = compute_city_tier(buildings, i, techs[pid].current_age);
                    buildings.city_tier[i] = ctier;
                    // Large (+10) & Major (+20) Cities generate extra base Food/Timber/Wealth
                    if (ctier >= 1u) {
                        const i64 tier_bonus = static_cast<i64>(ctier) * 10LL * ECON_MILLI_UNIT;
                        players[pid].income_per_min.milli[static_cast<u32>(ResourceType::Food)]   += tier_bonus;
                        players[pid].income_per_min.milli[static_cast<u32>(ResourceType::Timber)] += tier_bonus;
                        players[pid].income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] += tier_bonus;
                    }
                    i32 extra_m = static_cast<i32>(ctier) * 30;
                    if (players[pid].nation_id == static_cast<u8>(NationId::Romans)) extra_m += 30;
                    if (techs[pid].has_tech(TechBit::FutureWorldGovernment)) extra_m += 40;
                    if (player_owns_wonder(buildings, pid, WonderType::TajMahal))    extra_m += 40;
                    if (player_owns_wonder(buildings, pid, WonderType::EiffelTower)) extra_m += 48;
                    const fx32 target_rad = bspec.border_radius_m
                        + get_age_spec(techs[pid].current_age).city_border_bonus_m
                        + fx32::from_int(static_cast<i32>(techs[pid].civic_level) * 20 + extra_m);
                    if (buildings.territory_radius[i].raw != target_rad.raw) {
                        buildings.territory_radius[i] = target_rad;
                        buildings.territory_dirty = 1u;
                    }
                }
            }

            // Advance training queue (paused while assimilating)
            if (assimilated && buildings.train_queue_count[i] > 0u) {
                if (buildings.train_ticks_left[i] > 0u) {
                    buildings.train_ticks_left[i]--;
                }
                if (buildings.train_ticks_left[i] == 0u) {
                    const u16 arch = buildings.train_queue[i][0];
                    if (arch == ARCHETYPE_SCHOLAR && btype == BuildingType::University) {
                        if (buildings.scholar_count[i] < MAX_UNIVERSITY_SCHOLARS) {
                            buildings.scholar_count[i]++;
                            spawned_this_tick++;
                        }
                    } else {
                    const UnitTrainSpec uspec = resolve_unit_train_spec(arch, game_db_or_null);
                    SpawnParams sp{};
                    sp.archetype_id    = arch;
                    sp.player_id       = pid;
                    sp.domain          = uspec.domain;
                    sp.pos             = Vec3fx::from_xz(buildings.rally_point_xz[i], fx32::zero());
                    sp.move_speed      = uspec.move_speed;
                    sp.radius          = uspec.radius_m;
                    sp.max_hp          = uspec.max_hp + static_cast<i32>(techs[pid].military_level) * 15;
                    if (arch == ARCHETYPE_UNIQUE) {
                        const NationUniqueUnitSpec& uu = get_nation_unique_unit_spec(players[pid].nation_id);
                        sp.max_hp = (sp.max_hp * static_cast<i32>(uu.hp_pct)) / 100;
                        sp.move_speed = fx32::from_raw(static_cast<i32>((static_cast<i64>(sp.move_speed.raw) * static_cast<i64>(uu.speed_pct)) / 100LL));
                    }
                    sp.aps_max_charges = uspec.aps_charges;
                    sp.max_capacitor   = uspec.max_capacitor;
                    auto res = entities.spawn(sp);
                    if (res.is_ok()) {
                        spawned_this_tick++;
                    }
                    } // end non-scholar spawn
                    // Shift queue left
                    for (u8 q = 1u; q < buildings.train_queue_count[i]; ++q) {
                        buildings.train_queue[i][q - 1u] = buildings.train_queue[i][q];
                    }
                    buildings.train_queue_count[i]--;
                    buildings.train_queue[i][buildings.train_queue_count[i]] = 0u;
                    if (buildings.train_queue_count[i] > 0u) {
                        buildings.train_ticks_left[i] = resolve_unit_train_spec(buildings.train_queue[i][0], game_db_or_null).train_ticks;
                    }
                }
            }
        }
        ++i;
    }

    // 2b. Apply Stacking Governments, 14 National Wonders, Nation, Rare Resource, and Future Tech modifiers
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        if (players[pid].alive == 0u) continue;
        PlayerEconState& p = players[pid];
        const u8 upid = static_cast<u8>(pid);

        if (player_has_government(buildings, p, upid, GovernmentType::Republic)) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] * 115LL) / 100LL;
            const i64 rep_cap = (get_age_spec(techs[pid].current_age).base_commerce_cap_pm
                               + static_cast<i64>(techs[pid].commerce_level) * 100LL + 50LL) * ECON_MILLI_UNIT;
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                if (p.commerce_cap_per_min.milli[r] < rep_cap) p.commerce_cap_per_min.milli[r] = rep_cap;
            }
        }
        if (player_has_government(buildings, p, upid, GovernmentType::Monarchy)) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Food)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Food)] * 115LL) / 100LL;
        }
        if (player_has_government(buildings, p, upid, GovernmentType::Democracy)) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Knowledge)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Knowledge)] * 125LL) / 100LL;
        }
        if (player_has_government(buildings, p, upid, GovernmentType::Socialism)) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Timber)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Timber)] * 120LL) / 100LL;
            p.income_per_min.milli[static_cast<u32>(ResourceType::Metal)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Metal)] * 120LL) / 100LL;
        }
        if (player_has_government(buildings, p, upid, GovernmentType::Capitalism)) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] * 130LL) / 100LL;
            p.income_per_min.milli[static_cast<u32>(ResourceType::Oil)] += 100LL * ECON_MILLI_UNIT;
        }

        if (player_owns_wonder(buildings, upid, WonderType::Pyramids)) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Food)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Food)] * 120LL) / 100LL;
            const i64 pyr_cap = (get_age_spec(techs[pid].current_age).base_commerce_cap_pm
                               + static_cast<i64>(techs[pid].commerce_level) * 100LL + 50LL) * ECON_MILLI_UNIT;
            if (p.commerce_cap_per_min.milli[static_cast<u32>(ResourceType::Food)] < pyr_cap)
                p.commerce_cap_per_min.milli[static_cast<u32>(ResourceType::Food)] = pyr_cap;
            if (p.commerce_cap_per_min.milli[static_cast<u32>(ResourceType::Timber)] < pyr_cap)
                p.commerce_cap_per_min.milli[static_cast<u32>(ResourceType::Timber)] = pyr_cap;
        }
        if (player_owns_wonder(buildings, upid, WonderType::Colossus)) {
            p.population_cap += 50u;
            p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] * 130LL) / 100LL;
            const i64 col_cap = (get_age_spec(techs[pid].current_age).base_commerce_cap_pm
                               + static_cast<i64>(techs[pid].commerce_level) * 100LL + 50LL) * ECON_MILLI_UNIT;
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                if (p.commerce_cap_per_min.milli[r] < col_cap) p.commerce_cap_per_min.milli[r] = col_cap;
            }
        }
        if (player_owns_wonder(buildings, upid, WonderType::HangingGardens)) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Knowledge)] += 50LL * ECON_MILLI_UNIT;
        }
        if (player_owns_wonder(buildings, upid, WonderType::AngkorWat)) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Metal)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Metal)] * 150LL) / 100LL;
        }
        if (player_owns_wonder(buildings, upid, WonderType::TajMahal)) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] *= 2LL;
        }
        if (player_owns_wonder(buildings, upid, WonderType::EiffelTower)) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Oil)] *= 3LL;
        }

        // City Enhancement Buildings (Granary / LumberMill / Smelter / Temple Taxation / Refinery)
        u32 n_granary = 0u, n_lmill = 0u, n_smelter = 0u, n_temple = 0u, n_refinery = 0u;
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.player_id[b] != upid || buildings.completed[b] == 0u) continue;
            switch (static_cast<BuildingType>(buildings.type_id[b])) {
                case BuildingType::Granary:    n_granary++;  break;
                case BuildingType::LumberMill: n_lmill++;    break;
                case BuildingType::Smelter:    n_smelter++;  break;
                case BuildingType::Temple:     n_temple++;   break;
                case BuildingType::Refinery:   n_refinery++; break;
                default: break;
            }
        }
        if (n_granary > 0u) {
            i64 boost = 100LL + static_cast<i64>(n_granary > 3u ? 3u : n_granary) * 20LL;
            if (techs[pid].has_tech(TechBit::CropRotation)) boost += 15LL;
            p.income_per_min.milli[static_cast<u32>(ResourceType::Food)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Food)] * boost) / 100LL;
        }
        if (n_lmill > 0u) {
            i64 boost = 100LL + static_cast<i64>(n_lmill > 3u ? 3u : n_lmill) * 20LL;
            if (techs[pid].has_tech(TechBit::Sawmill)) boost += 15LL;
            p.income_per_min.milli[static_cast<u32>(ResourceType::Timber)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Timber)] * boost) / 100LL;
        }
        if (n_smelter > 0u) {
            i64 boost = 100LL + static_cast<i64>(n_smelter > 3u ? 3u : n_smelter) * 20LL;
            if (techs[pid].has_tech(TechBit::BlastFurnace)) boost += 15LL;
            p.income_per_min.milli[static_cast<u32>(ResourceType::Metal)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Metal)] * boost) / 100LL;
        }
        if (n_refinery > 0u) {
            i64 boost = 100LL + static_cast<i64>(n_refinery > 4u ? 4u : n_refinery) * 33LL;
            if (techs[pid].has_tech(TechBit::CrackingTower)) boost += 20LL;
            p.income_per_min.milli[static_cast<u32>(ResourceType::Oil)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Oil)] * boost) / 100LL;
        }
        if (n_temple > 0u) {
            // Rise of Nations Temple Taxation: Wealth/min scaled by % of world territory controlled
            const i64 terr_pct = (static_cast<i64>(p.territory_cells) * 100LL) / static_cast<i64>(TERRITORY_CELLS);
            i64 tax_wealth = (terr_pct * (2LL + static_cast<i64>(techs[pid].civic_level)));
            if (p.nation_id == static_cast<u8>(NationId::British)) tax_wealth *= 2LL;
            p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] += tax_wealth * ECON_MILLI_UNIT;
        }

        // All 12 Authentic Rise of Nations Asymmetric Nation Powers
        switch (static_cast<NationId>(p.nation_id)) {
            case NationId::Germans:
                p.income_per_min.milli[static_cast<u32>(ResourceType::Timber)] =
                    (p.income_per_min.milli[static_cast<u32>(ResourceType::Timber)] * 120LL) / 100LL;
                p.income_per_min.milli[static_cast<u32>(ResourceType::Metal)] =
                    (p.income_per_min.milli[static_cast<u32>(ResourceType::Metal)] * 120LL) / 100LL;
                break;
            case NationId::Americans:
                p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] =
                    (p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] * 115LL) / 100LL;
                break;
            case NationId::Japanese:
                p.income_per_min.milli[static_cast<u32>(ResourceType::Food)] =
                    (p.income_per_min.milli[static_cast<u32>(ResourceType::Food)] * 125LL) / 100LL;
                break;
            case NationId::Greeks:
                p.income_per_min.milli[static_cast<u32>(ResourceType::Knowledge)] =
                    (p.income_per_min.milli[static_cast<u32>(ResourceType::Knowledge)] * 120LL) / 100LL;
                break;
            case NationId::Egyptians: {
                const i64 ecap = (p.commerce_cap_per_min.milli[static_cast<u32>(ResourceType::Food)] * 110LL) / 100LL;
                if (p.commerce_cap_per_min.milli[static_cast<u32>(ResourceType::Food)] < ecap)
                    p.commerce_cap_per_min.milli[static_cast<u32>(ResourceType::Food)] = ecap;
                break;
            }
            case NationId::Chinese:
                p.income_per_min.milli[static_cast<u32>(ResourceType::Knowledge)] =
                    (p.income_per_min.milli[static_cast<u32>(ResourceType::Knowledge)] * 110LL) / 100LL;
                break;
            case NationId::British: {
                const i64 base_cap = (get_age_spec(techs[pid].current_age).base_commerce_cap_pm
                                    + static_cast<i64>(techs[pid].commerce_level) * 100LL) * ECON_MILLI_UNIT;
                const i64 brit_cap = (base_cap * 125LL) / 100LL;
                for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                    if (p.commerce_cap_per_min.milli[r] < brit_cap) p.commerce_cap_per_min.milli[r] = brit_cap;
                }
                break;
            }
            case NationId::Russians:
                p.attrition_level = static_cast<u8>(p.attrition_level * 2u);
                p.income_per_min.milli[static_cast<u32>(ResourceType::Oil)] =
                    (p.income_per_min.milli[static_cast<u32>(ResourceType::Oil)] * 120LL) / 100LL;
                break;
            default:
                break;
        }

        // Capital Countdown Timer: if this player's Capital is held by an enemy, tick down to defeat
        bool cap_captured = false;
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (static_cast<BuildingType>(buildings.type_id[b]) != BuildingType::CityCenter) continue;
            if (buildings.is_capital[b] != 0u && buildings.original_owner[b] == upid) {
                if (buildings.player_id[b] != upid) {
                    cap_captured = true;
                }
                break;
            }
        }
        if (cap_captured) {
            if (p.capital_countdown_ticks == 0u) {
                p.capital_countdown_ticks = CAPITAL_COUNTDOWN_TICKS;
            } else if (p.capital_countdown_ticks > 1u) {
                p.capital_countdown_ticks--;
            } else {
                p.capital_countdown_ticks = 0u;
                p.alive = 0u; // Capital lost -> player defeated!
            }
        } else {
            p.capital_countdown_ticks = 0u;
        }
        const i64 rare_mult = player_owns_wonder(buildings, upid, WonderType::PorcelainTower) ? 3LL : 1LL;
        if ((p.rare_res_mask & 1u) != 0u) p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)]    += 25LL * rare_mult * ECON_MILLI_UNIT;
        if ((p.rare_res_mask & 2u) != 0u) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Food)] += 25LL * rare_mult * ECON_MILLI_UNIT;
            p.population_cap += (p.population_cap / 10u);
        }
        if ((p.rare_res_mask & 4u) != 0u) p.income_per_min.milli[static_cast<u32>(ResourceType::Knowledge)] += 25LL * rare_mult * ECON_MILLI_UNIT;
        if ((p.rare_res_mask & 8u) != 0u) p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)]    += 35LL * rare_mult * ECON_MILLI_UNIT;
        if (techs[pid].has_tech(TechBit::FutureGlobalProsperity)) {
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                p.income_per_min.milli[r] = (p.income_per_min.milli[r] * 140LL) / 100LL;
            }
        }
    }

    // 3. Recount population_used from active mobile units
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        players[pid].population_used = 0u;
    }
    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if (static_cast<MovementDomain>(entities.domain[d]) == MovementDomain::Static_Building) continue;
        const u8 pid = entities.player_id[d];
        if (pid < MAX_PLAYERS) {
            players[pid].population_used++;
            if (entities.archetype_id[d] == ARCHETYPE_PATRIOT) {
                players[pid].patriot_alive = 1u;
            }
        }
    }

    // 4. Rebuild 512x512 territory grid if dirty
    if (buildings.territory_dirty != 0u) {
        TerritoryAnchor anchors[MAX_BUILDINGS]{};
        u32 anc_count = 0u;
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.completed[b] == 0u) continue;
            if (buildings.territory_radius[b].raw <= 0) continue;
            anchors[anc_count++] = TerritoryAnchor{
                buildings.pos[b].xz(),
                buildings.territory_radius[b],
                static_cast<u8>(buildings.player_id[b] + 1u),
                {}
            };
        }
        territory_rasterize_fixed(anchors, anc_count, surface_grid_or_null, territory_owner, players);
        buildings.territory_dirty = 0u;
    }

    return spawned_this_tick;
}


bool building_garrison_unit(
    BuildingStore& buildings,
    EntityStore& entities,
    u32 building_idx,
    EntityHandle unit_handle) noexcept
{
    if (building_idx >= buildings.active_count || buildings.completed[building_idx] == 0u) return false;
    const auto bt = static_cast<BuildingType>(buildings.type_id[building_idx]);
    if (bt != BuildingType::CityCenter && bt != BuildingType::Fort) return false;
    if (buildings.garrison_count[building_idx] >= MAX_BUILDING_GARRISON) return false;

    const u32 d = entities.resolve_dense(unit_handle);
    if (d == INVALID_DENSE_IDX) return false;
    if (entities.player_id[d] != buildings.player_id[building_idx]) return false;
    const auto dom = static_cast<MovementDomain>(entities.domain[d]);
    if (dom != MovementDomain::Land_Infantry && dom != MovementDomain::Land_Heavy) return false;

    const u8 slot = buildings.garrison_count[building_idx];
    buildings.garrison_archetype[building_idx][slot] = entities.archetype_id[d];
    const i32 cur_hp = entities.hp[d];
    buildings.garrison_hp[building_idx][slot] = static_cast<u16>(
        cur_hp <= 0 ? 1 : (cur_hp > 65535 ? 65535 : cur_hp));
    entities.mark_for_destroy(unit_handle);
    buildings.garrison_count[building_idx] = static_cast<u8>(slot + 1u);
    return true;
}

u32 building_ungarrison_all(
    BuildingStore& buildings,
    EntityStore& entities,
    u32 building_idx,
    const db::GameDb* game_db_or_null) noexcept
{
    if (building_idx >= buildings.active_count) return 0u;
    const u8 count = buildings.garrison_count[building_idx];
    if (count == 0u) return 0u;

    u32 spawned = 0u;
    for (u8 i = 0u; i < count; ++i) {
        const u16 arch = buildings.garrison_archetype[building_idx][i];
        const i32 saved_hp = static_cast<i32>(buildings.garrison_hp[building_idx][i]);
        const UnitTrainSpec uspec = resolve_unit_train_spec(arch, game_db_or_null);
        SpawnParams sp{};
        sp.player_id       = buildings.player_id[building_idx];
        sp.archetype_id    = arch;
        sp.domain          = uspec.domain;
        sp.pos             = Vec3fx::from_xz({
            buildings.pos[building_idx].x + fx32::from_int(14 + static_cast<i32>(i) * 3),
            buildings.pos[building_idx].z + fx32::from_int(14)
        }, fx32::zero());
        sp.move_speed      = uspec.move_speed;
        sp.radius          = uspec.radius_m;
        sp.max_hp          = (saved_hp > uspec.max_hp) ? saved_hp : uspec.max_hp;
        sp.aps_max_charges = uspec.aps_charges;
        sp.max_capacitor   = uspec.max_capacitor;
        auto res = entities.spawn(sp);
        if (res.is_ok()) {
            const u32 nd = entities.resolve_dense(res.value);
            if (nd != INVALID_DENSE_IDX && saved_hp > 0) {
                entities.hp[nd] = saved_hp;
            }
            spawned++;
        }
        buildings.garrison_archetype[building_idx][i] = 0u;
        buildings.garrison_hp[building_idx][i]        = 0u;
    }
    buildings.garrison_count[building_idx] = 0u;
    return spawned;
}


CityCaptureResult step_city_capture_and_garrison_tick(
    BuildingStore& buildings,
    EntityStore& entities,
    ProjectileStore& projectiles,
    const SpatialGrid& grid,
    u32 current_tick,
    CombatTickStats& out_stats) noexcept
{
    CityCaptureResult res{};
    u32 nearby[32]{};

    for (u32 b = 0u; b < buildings.active_count; ++b) {
        const u8 owner = buildings.player_id[b];
        const auto bt = static_cast<BuildingType>(buildings.type_id[b]);
        const Vec2fx bpos = buildings.pos[b].xz();

        // 1. Citizen Construction Boost: friendly Citizens within 26 m speed up construction by 3x
        if (buildings.completed[b] == 0u) {
            const u32 n = grid.query_radius(entities, bpos, fx32::from_int(26), nearby, 32u);
            u32 builders = 0u;
            for (u32 k = 0u; k < n && builders < 3u; ++k) {
                const u32 d = nearby[k];
                if (entities.player_id[d] == owner && entities.archetype_id[d] == ARCHETYPE_CITIZEN) {
                    builders++;
                }
            }
            if (builders > 0u) {
                buildings.build_progress_ticks[b] = static_cast<u16>(
                    buildings.build_progress_ticks[b] + builders * 2u);
            }
            continue;
        }

        // 2. Rise of Nations City Capture: weakened CityCenter (<= 15% HP) flips to nearby enemy mobile unit within 42 m
        if (bt == BuildingType::CityCenter && buildings.hp[b] > 0 &&
            (static_cast<i64>(buildings.hp[b]) * 100LL) <= (static_cast<i64>(buildings.max_hp[b]) * 15LL))
        {
            const u32 n = grid.query_radius(entities, bpos, fx32::from_int(42), nearby, 32u);
            u8 capturer = 0xFFu;
            for (u32 k = 0u; k < n; ++k) {
                const u32 d = nearby[k];
                if (entities.player_id[d] == owner) continue;
                if (static_cast<MovementDomain>(entities.domain[d]) == MovementDomain::Static_Building) continue;
                if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
                capturer = entities.player_id[d];
                break;
            }
            if (capturer < MAX_PLAYERS) {
                buildings.player_id[b]         = capturer;
                buildings.hp[b]                = buildings.max_hp[b] / 2;
                buildings.assimilation_ticks[b]= CITY_ASSIMILATION_TICKS;
                buildings.garrison_count[b]    = 0u;
                for (u32 g = 0u; g < MAX_BUILDING_GARRISON; ++g) {
                    buildings.garrison_archetype[b][g] = 0u;
                    buildings.garrison_hp[b][g]        = 0u;
                }
                buildings.train_queue_count[b] = 0u;
                buildings.train_ticks_left[b]  = 0u;
                buildings.territory_dirty      = 1u;
                if (!buildings.mirror_entity[b].is_null()) {
                    const u32 md = entities.resolve_dense(buildings.mirror_entity[b]);
                    if (md != INVALID_DENSE_IDX) {
                        entities.player_id[md] = capturer;
                        entities.hp[md]        = buildings.hp[b];
                    }
                }
                res.captured_count++;
                res.last_old_owner = owner;
                res.last_new_owner = capturer;
                continue;
            }
        }

        // 3. Garrison & CityCenter Militia Defensive Fire (1 Hz)
        if ((current_tick % 20u) == 0u &&
            (bt == BuildingType::CityCenter || (bt == BuildingType::Fort && buildings.garrison_count[b] > 0u)))
        {
            const u32 n = grid.query_radius(entities, bpos, fx32::from_int(65), nearby, 32u);
            u32 best_d = INVALID_DENSE_IDX;
            i64 best_dsq = 65LL * 65LL + 1LL;

            for (u32 k = 0u; k < n; ++k) {
                const u32 d = nearby[k];
                if (entities.player_id[d] == owner) continue;
                if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
                if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
                const i64 dx = static_cast<i64>((entities.curr_pos[d].x.raw - bpos.x.raw) >> 16);
                const i64 dz = static_cast<i64>((entities.curr_pos[d].z.raw - bpos.z.raw) >> 16);
                const i64 dsq = dx * dx + dz * dz;
                if (dsq < best_dsq) {
                    best_dsq = dsq;
                    best_d = d;
                }
            }
            if (best_d != INVALID_DENSE_IDX) {
                const Vec3fx start_p{ bpos.x, fx32::from_int(6), bpos.z };
                const Vec3fx target_p = entities.curr_pos[best_d];
                const Vec2fx dir = normalize_safe(Vec2fx{ target_p.x - start_p.x, target_p.z - start_p.z });
                const fx32 spd = fx32::from_int(60);
                const Vec3fx vel{ dir.x * spd, fx32::from_int(2), dir.z * spd };
                const i32 dmg = 18 + static_cast<i32>(buildings.garrison_count[b]) * 12;
                const EntityHandle best_h = entities.handle[best_d];
                if (projectiles.spawn(buildings.mirror_entity[b], best_h, owner, ProjectileKind::Bullet,
                                      start_p, vel, fx32::from_int(-4), dmg, fx32::zero(), 35u, false).is_ok()) {
                    out_stats.shots_fired++;
                    out_stats.push_event(start_p, 0u, owner, 1u);
                }
            }
        }
    }
    return res;
}

} // namespace ron
