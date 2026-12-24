#include "strategic_ai.hpp"
#include "sim_world.hpp"

namespace ron {

Result<void> strategic_launch_nuke(
    StrategicState& strategic,
    BuildingStore& buildings,
    ProjectileStore& projectiles,
    u8 player_id,
    Vec2fx target_xz,
    u32 current_tick) noexcept
{
    if (player_id >= MAX_PLAYERS) return Result<void>::err(ErrorCode::InvalidArgument);
    if (strategic.match_over != 0u) return Result<void>::err(ErrorCode::InvalidArgument);

    // Find a completed MissileSilo owned by player_id with a loaded missile
    u32 silo_idx = INVALID_DENSE_IDX;
    for (u32 b = 0u; b < buildings.active_count; ++b) {
        if (buildings.player_id[b] == player_id &&
            buildings.completed[b] != 0u &&
            buildings.type_id[b] == static_cast<u16>(BuildingType::MissileSilo) &&
            buildings.silo_missiles[b] > 0u)
        {
            silo_idx = b;
            break;
        }
    }
    if (silo_idx == INVALID_DENSE_IDX) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }

    const Vec2fx launch_xz = buildings.pos[silo_idx].xz();
    const Vec2fx delta = target_xz - launch_xz;
    // 4-second (80 ticks) ballistic flight time
    const fx32 vx = fx32::from_raw(delta.x.raw / 4);
    const fx32 vz = fx32::from_raw(delta.z.raw / 4);
    const Vec3fx start_pos{ launch_xz.x, fx32::from_int(4), launch_xz.z };
    const Vec3fx vel{ vx, fx32::from_int(80), vz };

    auto res = projectiles.spawn(
        buildings.mirror_entity[silo_idx], NULL_ENTITY, player_id,
        ProjectileKind::NuclearIcbm, start_pos, vel,
        fx32::from_int(40), 2000, fx32::from_int(60), 100u, false);
    if (!res.is_ok()) {
        return Result<void>::err(res.error);
    }

    buildings.silo_missiles[silo_idx]--;
    strategic.total_nukes_launched++;
    strategic.nukes_by_player[player_id]++;
    strategic.last_nuke_tick = current_tick;

    if (strategic.armageddon_clock > 0u) {
        strategic.armageddon_clock--;
    }
    if (strategic.armageddon_clock == 0u) {
        strategic.match_over       = 1u;
        strategic.winner_player_id = WINNER_ARMAGEDDON_DRAW;
        strategic.victory_reason   = static_cast<u8>(VictoryReason::ArmageddonDraw);
    }

    return Result<void>::ok();
}

bool strategic_send_tribute(
    StrategicState& strategic,
    PlayerEconState (&players)[MAX_PLAYERS],
    u8 sender_id,
    u8 receiver_id,
    ResourceType res_type) noexcept
{
    if (sender_id >= MAX_PLAYERS || receiver_id >= MAX_PLAYERS || sender_id == receiver_id) return false;
    if (players[sender_id].alive == 0u || players[receiver_id].alive == 0u) return false;
    const u32 ridx = static_cast<u32>(res_type);
    if (ridx >= NUM_RESOURCES) return false;

    const i64 amt = 100LL * ECON_MILLI_UNIT;
    if (players[sender_id].stockpile.milli[ridx] < amt) return false;
    players[sender_id].stockpile.milli[ridx]   -= amt;
    players[receiver_id].stockpile.milli[ridx] += amt;

    // Diplomatic goodwill: sending tribute during War establishes Peace
    if (strategic.get_diplomacy(sender_id, receiver_id) == DiplomacyStatus::War) {
        strategic.set_diplomacy(sender_id, receiver_id, DiplomacyStatus::Peace);
    }
    return true;
}

void strategic_evaluate_victory(
    StrategicState& strategic,
    const EntityStore& entities,
    const BuildingStore& buildings,
    PlayerEconState (&players)[MAX_PLAYERS]) noexcept
{
    if (strategic.match_over != 0u) return;
    if (strategic.armageddon_clock == 0u) {
        strategic.match_over       = 1u;
        strategic.winner_player_id = WINNER_ARMAGEDDON_DRAW;
        strategic.victory_reason   = static_cast<u8>(VictoryReason::ArmageddonDraw);
        return;
    }

    u32 active_players = 0u;
    u8  last_standing  = WINNER_ONGOING;
    u64 total_terr_cells = 0u;

    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        if (players[pid].alive == 0u) continue;
        bool has_assets = false;
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.player_id[b] == pid) { has_assets = true; break; }
        }
        if (!has_assets) {
            for (u32 d = 0u; d < entities.active_count; ++d) {
                if ((entities.flags[d] & EntityFlags::Alive) != 0u &&
                    (entities.flags[d] & EntityFlags::PendingDestroy) == 0u &&
                    entities.player_id[d] == pid) {
                    has_assets = true;
                    break;
                }
            }
        }
        if (has_assets) {
            active_players++;
            last_standing = static_cast<u8>(pid);
            total_terr_cells += players[pid].territory_cells;

            // Compute live Rise of Nations Empire Score
            i64 stock_sum = 0;
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                stock_sum += players[pid].stockpile.milli[r] / ECON_MILLI_UNIT;
            }
            const u32 score = (players[pid].territory_cells / 50u)
                            + (players[pid].cities_owned * 250u)
                            + (static_cast<u32>(players[pid].wonder_count) * 600u)
                            + (static_cast<u32>(players[pid].current_age) * 200u)
                            + (players[pid].population_used * 15u)
                            + static_cast<u32>(stock_sum > 0 ? (stock_sum / 50) : 0);
            players[pid].score_total = score;
        } else {
            players[pid].alive = 0u;
        }
    }

    if (active_players == 1u) {
        strategic.match_over       = 1u;
        strategic.winner_player_id = last_standing;
        strategic.victory_reason   = static_cast<u8>(VictoryReason::Conquest);
        return;
    }

    if (active_players < 2u || strategic.victory_mode == 1u) {
        return; // Conquest-only mode or < 2 active players
    }

    // 1. Wonder Victory countdown: player with >= 1 completed Wonder
    u8 best_wonder_pid = 0xFFu;
    u8 best_wonders = 0u;
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        if (players[pid].alive == 0u) continue;
        const u8 wpts = buildings.player_wonder_points[pid];
        if (wpts >= WONDER_VICTORY_POINTS_REQUIRED || players[pid].wonder_count >= 4u) {
            const u8 metric = (wpts >= WONDER_VICTORY_POINTS_REQUIRED) ? wpts : players[pid].wonder_count;
            if (metric > best_wonders) {
                best_wonders = metric;
                best_wonder_pid = static_cast<u8>(pid);
            }
        }
    }
    if (best_wonder_pid != 0xFFu) {
        if (strategic.wonder_victory_player != best_wonder_pid) {
            strategic.wonder_victory_player  = best_wonder_pid;
            strategic.wonder_countdown_ticks = WONDER_VICTORY_TICKS;
        } else if (strategic.wonder_countdown_ticks > 0u) {
            strategic.wonder_countdown_ticks--;
            if (strategic.wonder_countdown_ticks == 0u) {
                strategic.match_over       = 1u;
                strategic.winner_player_id = best_wonder_pid;
                strategic.victory_reason   = static_cast<u8>(VictoryReason::Wonder);
                return;
            }
        }
    } else {
        strategic.wonder_victory_player  = 0xFFu;
        strategic.wonder_countdown_ticks = 0u;
    }

    // 2. 70% Territory Victory countdown
    if (total_terr_cells >= 2000u) {
        u8 terr_pid = 0xFFu;
        const u64 thresh = static_cast<u64>(strategic.territory_victory_pct > 0u ? strategic.territory_victory_pct : 70u);
        for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
            if (players[pid].alive == 0u) continue;
            if (static_cast<u64>(players[pid].territory_cells) * 100ull >= total_terr_cells * thresh) {
                terr_pid = static_cast<u8>(pid);
                break;
            }
        }
        if (terr_pid != 0xFFu) {
            if (strategic.territory_leader != terr_pid) {
                strategic.territory_leader          = terr_pid;
                strategic.territory_countdown_ticks = TERRITORY_VICTORY_TICKS;
            } else if (strategic.territory_countdown_ticks > 0u) {
                strategic.territory_countdown_ticks--;
                if (strategic.territory_countdown_ticks == 0u) {
                    strategic.match_over       = 1u;
                    strategic.winner_player_id = terr_pid;
                    strategic.victory_reason   = static_cast<u8>(VictoryReason::Territory70);
                    return;
                }
            }
        } else {
            strategic.territory_leader          = 0xFFu;
            strategic.territory_countdown_ticks = 0u;
        }
    }
}

u32 ai_step_3tier_readonly(
    const SimState& state,
    u8 ai_player_id,
    u32 execute_tick,
    CommandBus& out_bus,
    const u8* surface_grid_or_null) noexcept
{
    if (ai_player_id >= MAX_PLAYERS) return 0u;
    if (state.strategic.match_over != 0u) return 0u;
    const PlayerEconState& econ = state.players[ai_player_id];
    const TechState& tech = state.techs[ai_player_id];
    if (econ.alive == 0u) return 0u;

    // Sprint 8: 4 calibrated difficulty tiers (Easy=40t, Moderate=20t, Tough=10t, Tougher=5t)
    const u32 cadence = (econ.ai_difficulty == static_cast<u8>(AiDifficulty::Easy))    ? 40u
                      : (econ.ai_difficulty >= static_cast<u8>(AiDifficulty::Tougher)) ? 5u
                      : (econ.ai_difficulty == static_cast<u8>(AiDifficulty::Tough))   ? 10u : 20u;
    if ((state.current_tick % cadence) != static_cast<u32>(ai_player_id % cadence)) {
        return 0u;
    }

    u32 issued = 0u;

    // Scan own buildings & locate production facilities
    u32 city_count = 0u, farm_count = 0u, lumber_count = 0u, mine_count = 0u, oil_count = 0u;
    u32 market_count = 0u, uni_count = 0u, senate_count = 0u, wonder_count = 0u, fort_count = 0u, dock_count = 0u;
    u32 armor_count = 0u, airbase_count = 0u, silo_count = 0u;
    u32 granary_count = 0u, lmill_count = 0u, smelter_count = 0u, temple_count = 0u, refinery_count = 0u;
    u32 city_uid = 0u, barracks_uid = 0u, armor_uid = 0u, airbase_uid = 0u, market_uid = 0u, dock_uid = 0u, uni_uid = 0u;
    bool has_ready_silo = false;
    Vec2fx capital_xz{ fx32::from_int(500 + static_cast<i32>(ai_player_id) * 400), fx32::from_int(500) };

    for (u32 b = 0u; b < state.buildings.active_count; ++b) {
        if (state.buildings.player_id[b] != ai_player_id) continue;
        const auto bt = static_cast<BuildingType>(state.buildings.type_id[b]);
        const bool done = (state.buildings.completed[b] != 0u);
        if (bt == BuildingType::CityCenter) {
            city_count++;
            if (city_count == 1u) capital_xz = state.buildings.pos[b].xz();
            if (done && city_uid == 0u && state.buildings.train_queue_count[b] < 2u) city_uid = state.buildings.uid[b];
        } else if (bt == BuildingType::Farm)         { farm_count++; }
        else if (bt == BuildingType::LumberCamp)     { lumber_count++; }
        else if (bt == BuildingType::Mine)           { mine_count++; }
        else if (bt == BuildingType::OilWell)        { oil_count++; }
        else if (bt == BuildingType::Fort)           { fort_count++; }
        else if (bt == BuildingType::Dock)           { dock_count++; if (done && dock_uid == 0u && state.buildings.train_queue_count[b] < 2u) dock_uid = state.buildings.uid[b]; }
        else if (bt == BuildingType::Market)         { market_count++; if (done && market_uid == 0u && state.buildings.train_queue_count[b] < 2u) market_uid = state.buildings.uid[b]; }
        else if (bt == BuildingType::University)     { uni_count++; if (done && uni_uid == 0u && state.buildings.scholar_count[b] < 7u && state.buildings.train_queue_count[b] < 2u) uni_uid = state.buildings.uid[b]; }
        else if (bt == BuildingType::Granary)        { granary_count++; }
        else if (bt == BuildingType::LumberMill)     { lmill_count++; }
        else if (bt == BuildingType::Smelter)        { smelter_count++; }
        else if (bt == BuildingType::Temple)         { temple_count++; }
        else if (bt == BuildingType::Refinery)       { refinery_count++; }
        else if (bt == BuildingType::Senate)         { senate_count++; }
        else if (bt == BuildingType::Wonder)         { wonder_count++; }
        else if (bt == BuildingType::Barracks) {
            if (done && barracks_uid == 0u && state.buildings.train_queue_count[b] < 3u) barracks_uid = state.buildings.uid[b];
        } else if (bt == BuildingType::ArmorFactory) {
            armor_count++;
            if (done && armor_uid == 0u && state.buildings.train_queue_count[b] < 3u) armor_uid = state.buildings.uid[b];
        } else if (bt == BuildingType::Airbase) {
            airbase_count++;
            if (done && airbase_uid == 0u && state.buildings.train_queue_count[b] < 2u) airbase_uid = state.buildings.uid[b];
        } else if (bt == BuildingType::MissileSilo) {
            silo_count++;
            if (done && state.buildings.silo_missiles[b] > 0u) has_ready_silo = true;
        }
    }

    // Count own units by role for combined-arms composition
    u32 citizen_cnt = 0u, general_cnt = 0u, wagon_cnt = 0u, cav_cnt = 0u, inf_cnt = 0u;
    u32 scout_cnt = 0u, merchant_cnt = 0u, naval_cnt = 0u;
    EntityHandle idle_scout = NULL_ENTITY;
    EntityHandle idle_merchant = NULL_ENTITY;
    for (u32 d = 0u; d < state.entities.active_count; ++d) {
        if ((state.entities.flags[d] & EntityFlags::Alive) == 0u ||
            (state.entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (state.entities.player_id[d] != ai_player_id) continue;
        const u16 a = state.entities.archetype_id[d];
        const bool is_idle = (state.entities.current_order[d] == static_cast<u8>(OrderType::Idle));
        if (a == ARCHETYPE_CITIZEN) citizen_cnt++;
        else if (a == ARCHETYPE_GENERAL) general_cnt++;
        else if (a == ARCHETYPE_SUPPLY_WAGON) wagon_cnt++;
        else if (a == ARCHETYPE_CAVALRY) cav_cnt++;
        else if (a == ARCHETYPE_INFANTRY) inf_cnt++;
        else if (a == ARCHETYPE_SCOUT) { scout_cnt++; if (is_idle && idle_scout.is_null()) idle_scout = state.entities.handle[d]; }
        else if (a == ARCHETYPE_MERCHANT) { merchant_cnt++; if (is_idle && idle_merchant.is_null()) idle_merchant = state.entities.handle[d]; }
        else if (a == ARCHETYPE_WARSHIP || a == ARCHETYPE_FISHING_BOAT) naval_cnt++;
    }

    // Locate nearest HOSTILE enemy capital / unit (respecting diplomacy!)
    bool found_enemy = false;
    Vec2fx enemy_xz{};
    i64 best_enemy_dsq = 0x7FFFFFFFFFFFFFFFLL;
    for (u32 b = 0u; b < state.buildings.active_count; ++b) {
        const u8 epid = state.buildings.player_id[b];
        if (!state.strategic.are_hostile(ai_player_id, epid)) continue;
        const i64 dsq = (state.buildings.pos[b].xz() - capital_xz).length_sq().raw;
        if (dsq < best_enemy_dsq) {
            best_enemy_dsq = dsq;
            enemy_xz = state.buildings.pos[b].xz();
            found_enemy = true;
        }
    }
    if (!found_enemy) {
        for (u32 d = 0u; d < state.entities.active_count; ++d) {
            if ((state.entities.flags[d] & EntityFlags::Alive) == 0u ||
                (state.entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
            const u8 epid = state.entities.player_id[d];
            if (!state.strategic.are_hostile(ai_player_id, epid)) continue;
            const i64 dsq = (state.entities.curr_pos[d].xz() - capital_xz).length_sq().raw;
            if (dsq < best_enemy_dsq) {
                best_enemy_dsq = dsq;
                enemy_xz = state.entities.curr_pos[d].xz();
                found_enemy = true;
            }
        }
    }

    auto try_build = [&](BuildingType bt, i32 ox, i32 oz) -> bool {
        if (tech.current_age < get_building_spec(bt).min_age) return false;
        const ResourceBundle cost = compute_escalated_building_cost(state.buildings, ai_player_id, bt);
        if (!econ_can_afford(econ, cost)) return false;
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::ConstructBuilding;
        cmd.param_id     = static_cast<u16>(bt);
        cmd.target_xz    = { capital_xz.x + fx32::from_int(ox), capital_xz.z + fx32::from_int(oz) };
        if (out_bus.enqueue(cmd).is_ok()) { issued++; return true; }
        return false;
    };

    auto try_build_at = [&](BuildingType bt, Vec2fx pos_xz, u8 wonder_variant = 0u) -> bool {
        if (tech.current_age < get_building_spec(bt).min_age && bt != BuildingType::Wonder) return false;
        const ResourceBundle cost = (bt == BuildingType::Wonder && wonder_variant > 0u)
            ? get_wonder_spec(static_cast<WonderType>(wonder_variant)).cost
            : compute_escalated_building_cost(state.buildings, ai_player_id, bt);
        if (!econ_can_afford(econ, cost)) return false;
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::ConstructBuilding;
        cmd.param_id     = static_cast<u16>(static_cast<u16>(bt) | (static_cast<u16>(wonder_variant) << 8u));
        cmd.target_xz    = pos_xz;
        if (out_bus.enqueue(cmd).is_ok()) { issued++; return true; }
        return false;
    };

    auto find_nearest_node = [&](ResourceNodeKind want, bool unclaimed_only, Vec2fx& out_xz) -> bool {
        i64 best_dsq = 0x7FFFFFFFFFFFFFFFLL;
        bool found = false;
        for (u32 ni = 0u; ni < state.resource_nodes.active_count; ++ni) {
            if (state.resource_nodes.amount_remaining[ni] == 0u) continue;
            if (static_cast<ResourceNodeKind>(state.resource_nodes.kind[ni]) != want) continue;
            if (unclaimed_only && state.resource_nodes.claimed[ni] != 0u) continue;
            const Vec2fx np = state.resource_nodes.pos_xz[ni];
            const i64 dsq = (np - capital_xz).length_sq().raw;
            if (dsq < best_dsq) { best_dsq = dsq; out_xz = np; found = true; }
        }
        return found;
    };

    // Reactive Town Alarm when under attack near capital
    const bool recently_attacked = (econ.under_attack_tick > 0u && state.current_tick <= econ.under_attack_tick + 100u);
    if (recently_attacked && econ.town_alarm_active == 0u && econ.ai_difficulty >= static_cast<u8>(AiDifficulty::Moderate)) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick; cmd.player_id = ai_player_id;
        cmd.type = CommandType::TownAlarm; cmd.sub_param = 1u;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    } else if (!recently_attacked && econ.town_alarm_active != 0u) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick; cmd.player_id = ai_player_id;
        cmd.type = CommandType::TownAlarm; cmd.sub_param = 0u;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    }

    // --- TIER 1: Terrain- & Resource-Aware RoN Economy / Macro Build Order ---
    const u32 farms_per_city = (econ.ai_difficulty >= static_cast<u8>(AiDifficulty::Tougher)) ? 5u
                             : (econ.ai_difficulty == static_cast<u8>(AiDifficulty::Tough))   ? 4u
                             : (econ.ai_difficulty == static_cast<u8>(AiDifficulty::Moderate))? 3u : 2u;
    const u32 target_farms = (city_count > 0u ? city_count : 1u) * farms_per_city;
    const u8 gov_mask = state.buildings.gov_tier_mask[ai_player_id];
    const bool need_gov_c = (senate_count > 0u && (gov_mask & 0x03u) == 0u);
    const bool need_gov_g = (senate_count > 0u && tech.current_age >= 3u && (gov_mask & 0x0Cu) == 0u);
    const bool need_gov_i = (senate_count > 0u && tech.current_age >= 5u && (gov_mask & 0x30u) == 0u);

    Vec2fx node_xz{};
    if (city_count == 0u) {
        try_build(BuildingType::CityCenter, 0, 0);
    } else if (farm_count < target_farms) {
        static constexpr i32 FARM_OX[5] = { 28, 46, 28, -28, -46 };
        static constexpr i32 FARM_OZ[5] = {  0, 18, -22,  0, -18 };
        const u32 fi = farm_count % 5u;
        try_build(BuildingType::Farm, FARM_OX[fi], FARM_OZ[fi]);
    } else if (lumber_count == 0u) {
        if (find_nearest_node(ResourceNodeKind::TimberForest, false, node_xz) &&
            territory_owner_at_world(state.territory_owner, node_xz) == static_cast<u8>(ai_player_id + 1u)) {
            try_build_at(BuildingType::LumberCamp, Vec2fx{ node_xz.x + fx32::from_int(10), node_xz.z });
        } else {
            try_build(BuildingType::LumberCamp, -32, 18);
        }
    } else if (barracks_uid == 0u) {
        try_build(BuildingType::Barracks, 0, 35);
    } else if (mine_count == 0u) {
        if (find_nearest_node(ResourceNodeKind::MetalMountain, false, node_xz) &&
            territory_owner_at_world(state.territory_owner, node_xz) == static_cast<u8>(ai_player_id + 1u)) {
            try_build_at(BuildingType::Mine, Vec2fx{ node_xz.x + fx32::from_int(10), node_xz.z });
        } else {
            try_build(BuildingType::Mine, -34, -22);
        }
    } else if (market_count == 0u) {
        try_build(BuildingType::Market, 32, -28);
    } else if (tech.current_age >= 1u && uni_count == 0u) {
        try_build(BuildingType::University, -28, 36);
    } else if (farm_count >= 2u && granary_count == 0u) {
        try_build(BuildingType::Granary, -18, -32);
    } else if (lumber_count >= 1u && lmill_count == 0u) {
        try_build(BuildingType::LumberMill, -34, 6);
    } else if (tech.current_age >= 1u && mine_count >= 1u && smelter_count == 0u) {
        try_build(BuildingType::Smelter, -28, -34);
    } else if (tech.current_age >= 1u && temple_count == 0u) {
        try_build(BuildingType::Temple, 28, 28);
    } else if (tech.current_age >= 1u && senate_count == 0u) {
        try_build(BuildingType::Senate, 36, 36);
    } else if (need_gov_c || need_gov_g || need_gov_i) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::ChooseGovernment;
        if (need_gov_c)      cmd.param_id = static_cast<u16>((ai_player_id % 2u == 0u) ? GovernmentType::Despotism : GovernmentType::Republic);
        else if (need_gov_g) cmd.param_id = static_cast<u16>((ai_player_id % 2u == 0u) ? GovernmentType::Monarchy  : GovernmentType::Democracy);
        else                 cmd.param_id = static_cast<u16>((ai_player_id % 2u == 0u) ? GovernmentType::Socialism : GovernmentType::Capitalism);
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    } else if (tech.current_age >= 2u && fort_count == 0u && found_enemy && econ.ai_difficulty >= static_cast<u8>(AiDifficulty::Tough)) {
        // Place Fort on border chokepoint toward enemy capital
        const Vec2fx dir = normalize_safe(enemy_xz - capital_xz);
        const Vec2fx fort_xz{ capital_xz.x + dir.x * fx32::from_int(72), capital_xz.z + dir.z * fx32::from_int(72) };
        if (territory_owner_at_world(state.territory_owner, fort_xz) == static_cast<u8>(ai_player_id + 1u)) {
            try_build_at(BuildingType::Fort, fort_xz);
        } else {
            try_build(BuildingType::Fort, 42, 24);
        }
    } else if (tech.current_age >= 5u && oil_count == 0u) {
        if (find_nearest_node(ResourceNodeKind::OilField, false, node_xz) &&
            territory_owner_at_world(state.territory_owner, node_xz) == static_cast<u8>(ai_player_id + 1u)) {
            try_build_at(BuildingType::OilWell, Vec2fx{ node_xz.x + fx32::from_int(10), node_xz.z });
        } else {
            try_build(BuildingType::OilWell, -40, 28);
        }
    } else if (dock_count == 0u && surface_grid_or_null != nullptr && econ.ai_difficulty >= static_cast<u8>(AiDifficulty::Moderate)) {
        // Scan for coastal cell within friendly territory to place Dock
        const i32 cx0 = static_cast<i32>(flow_coord(capital_xz.x));
        const i32 cz0 = static_cast<i32>(flow_coord(capital_xz.z));
        bool placed_dock = false;
        for (i32 r = 4; r <= 18 && !placed_dock; r += 2) {
            for (i32 oz = -r; oz <= r && !placed_dock; oz += 2) {
                for (i32 ox = -r; ox <= r && !placed_dock; ox += 2) {
                    const i32 nx = cx0 + ox, nz = cz0 + oz;
                    if (nx < 1 || nx >= static_cast<i32>(FLOW_GRID_DIM - 1u) || nz < 1 || nz >= static_cast<i32>(FLOW_GRID_DIM - 1u)) continue;
                    const u8 s = surface_grid_or_null[flow_cell_index(static_cast<u32>(nx), static_cast<u32>(nz))];
                    if (s == FLOW_SURF_DEEP_WATER || s == FLOW_SURF_SHALLOW_WATER) continue;
                    const u8 s_e = surface_grid_or_null[flow_cell_index(static_cast<u32>(nx + 1), static_cast<u32>(nz))];
                    const u8 s_w = surface_grid_or_null[flow_cell_index(static_cast<u32>(nx - 1), static_cast<u32>(nz))];
                    if (s_e == FLOW_SURF_SHALLOW_WATER || s_e == FLOW_SURF_DEEP_WATER || s_w == FLOW_SURF_SHALLOW_WATER || s_w == FLOW_SURF_DEEP_WATER) {
                        const Vec2fx dp{ fx32::from_int(nx * static_cast<i32>(FLOW_CELL_SIZE_M) + 4),
                                         fx32::from_int(nz * static_cast<i32>(FLOW_CELL_SIZE_M) + 4) };
                        if (territory_owner_at_world(state.territory_owner, dp) == static_cast<u8>(ai_player_id + 1u)) {
                            placed_dock = try_build_at(BuildingType::Dock, dp);
                        }
                    }
                }
            }
        }
    } else if (tech.current_age >= 5u && oil_count >= 1u && refinery_count == 0u) {
        try_build(BuildingType::Refinery, -38, 18);
    } else if (tech.current_age >= 5u && armor_count == 0u) {
        try_build(BuildingType::ArmorFactory, 44, -8);
    } else if (tech.current_age >= 6u && airbase_count == 0u) {
        try_build(BuildingType::Airbase, -46, -42);
    } else if (tech.current_age >= 1u && wonder_count < city_count && econ.ai_difficulty >= static_cast<u8>(AiDifficulty::Moderate)) {
        try_build(BuildingType::Wonder, 48, 42);
    } else if (tech.current_age + 1u < NUM_AGES &&
               econ_can_afford(econ, get_age_spec(static_cast<u8>(tech.current_age + 1u)).advance_cost)) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::AdvanceAge;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    } else {
        // Research next affordable Civic/Military/Commerce/Science tech
        for (u8 tid = 0u; tid < NUM_TECHS; ++tid) {
            if (tech.has_tech(tid)) continue;
            const TechSpec& ts = get_tech_spec(tid);
            if (tech.current_age < ts.min_age) continue;
            if ((tech.unlocked_mask & ts.prereq_mask) != ts.prereq_mask) continue;
            if (econ_can_afford(econ, ts.cost)) {
                SimCommand cmd{};
                cmd.execute_tick = execute_tick;
                cmd.player_id    = ai_player_id;
                cmd.type         = CommandType::ResearchTech;
                cmd.param_id     = tid;
                if (out_bus.enqueue(cmd).is_ok()) issued++;
                break;
            }
        }
    }

    // Market rebalancing when AI has large surplus & low Wealth
    if (market_count > 0u && econ.stockpile.whole_units(ResourceType::Wealth) < 120 &&
        econ.stockpile.whole_units(ResourceType::Food) > 450) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::MarketTrade;
        cmd.param_id     = static_cast<u16>(ResourceType::Food);
        cmd.sub_param    = 0u; // Sell
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    }

    // --- TIER 2: Combined-Arms Military Training ---
    // Dispatch idle Scout to unclaimed Ancient Ruins & idle Merchant to unclaimed Rare Resource
    if (!idle_scout.is_null() && find_nearest_node(ResourceNodeKind::AncientRuins, true, node_xz)) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick; cmd.player_id = ai_player_id;
        cmd.type = CommandType::Move; cmd.subject = idle_scout; cmd.target_xz = node_xz;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    }
    if (!idle_merchant.is_null()) {
        static constexpr ResourceNodeKind RARES[4] = {
            ResourceNodeKind::RareSilk, ResourceNodeKind::RareSpice,
            ResourceNodeKind::RareUranium, ResourceNodeKind::RareGems
        };
        for (u32 rk = 0u; rk < 4u; ++rk) {
            if (find_nearest_node(RARES[rk], true, node_xz)) {
                SimCommand cmd{};
                cmd.execute_tick = execute_tick; cmd.player_id = ai_player_id;
                cmd.type = CommandType::Move; cmd.subject = idle_merchant; cmd.target_xz = node_xz;
                if (out_bus.enqueue(cmd).is_ok()) issued++;
                break;
            }
        }
    }
    // Train University Scholars (+10 Knowledge/min each, up to 7 per University)
    if (uni_uid != 0u && econ_can_afford(econ, get_unit_train_spec(ARCHETYPE_SCHOLAR).cost)) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick; cmd.player_id = ai_player_id;
        cmd.type = CommandType::TrainUnit; cmd.subject = EntityHandle{ uni_uid }; cmd.param_id = ARCHETYPE_SCHOLAR;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    }
    // Train Merchant at Market & Fishing Boat/Warship at Dock
    if (market_uid != 0u && merchant_cnt < 2u && econ.population_used < econ.population_cap &&
        econ_can_afford(econ, get_unit_train_spec(ARCHETYPE_MERCHANT).cost)) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick; cmd.player_id = ai_player_id;
        cmd.type = CommandType::TrainUnit; cmd.subject = EntityHandle{ market_uid }; cmd.param_id = ARCHETYPE_MERCHANT;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    }
    if (dock_uid != 0u && naval_cnt < 3u && econ.population_used < econ.population_cap) {
        const u16 nav_arch = (naval_cnt == 0u) ? ARCHETYPE_FISHING_BOAT : ARCHETYPE_WARSHIP;
        if (econ_can_afford(econ, get_unit_train_spec(nav_arch).cost)) {
            SimCommand cmd{};
            cmd.execute_tick = execute_tick; cmd.player_id = ai_player_id;
            cmd.type = CommandType::TrainUnit; cmd.subject = EntityHandle{ dock_uid }; cmd.param_id = nav_arch;
            if (out_bus.enqueue(cmd).is_ok()) issued++;
        }
    }
    if (city_uid != 0u && scout_cnt == 0u && citizen_cnt >= 3u && econ.population_used < econ.population_cap &&
        econ_can_afford(econ, get_unit_train_spec(ARCHETYPE_SCOUT).cost)) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick; cmd.player_id = ai_player_id;
        cmd.type = CommandType::TrainUnit; cmd.subject = EntityHandle{ city_uid }; cmd.param_id = ARCHETYPE_SCOUT;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    }
    if (city_uid != 0u && citizen_cnt < 5u && econ.population_used < econ.population_cap &&
        econ_can_afford(econ, get_unit_train_spec(ARCHETYPE_CITIZEN).cost)) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::TrainUnit;
        cmd.subject      = EntityHandle{ city_uid };
        cmd.param_id     = ARCHETYPE_CITIZEN;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    }

    if (barracks_uid != 0u && econ.population_used < econ.population_cap) {
        // Combined-arms selection: General (1), Supply Wagon (1), Cavalry, Unique Unit, Infantry
        u16 train_arch = ARCHETYPE_INFANTRY;
        if (general_cnt == 0u && inf_cnt >= 2u && econ_can_afford(econ, get_unit_train_spec(ARCHETYPE_GENERAL).cost)) {
            train_arch = ARCHETYPE_GENERAL;
        } else if (wagon_cnt == 0u && inf_cnt >= 3u && econ_can_afford(econ, get_unit_train_spec(ARCHETYPE_SUPPLY_WAGON).cost)) {
            train_arch = ARCHETYPE_SUPPLY_WAGON;
        } else if (tech.current_age >= 1u && cav_cnt < inf_cnt / 2u && econ_can_afford(econ, get_unit_train_spec(ARCHETYPE_CAVALRY).cost)) {
            train_arch = ARCHETYPE_CAVALRY;
        } else if (tech.current_age >= 1u && (state.current_tick % 60u == 0u) && econ_can_afford(econ, get_unit_train_spec(ARCHETYPE_UNIQUE).cost)) {
            train_arch = ARCHETYPE_UNIQUE;
        }
        if (econ_can_afford(econ, get_unit_train_spec(train_arch).cost)) {
            SimCommand cmd{};
            cmd.execute_tick = execute_tick;
            cmd.player_id    = ai_player_id;
            cmd.type         = CommandType::TrainUnit;
            cmd.subject      = EntityHandle{ barracks_uid };
            cmd.param_id     = train_arch;
            if (out_bus.enqueue(cmd).is_ok()) issued++;
        }
    }

    if (armor_uid != 0u && tech.current_age >= 5u && econ.population_used < econ.population_cap &&
        econ_can_afford(econ, get_unit_train_spec(ARCHETYPE_MBT).cost)) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::TrainUnit;
        cmd.subject      = EntityHandle{ armor_uid };
        cmd.param_id     = ARCHETYPE_MBT;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    }

    if (airbase_uid != 0u && tech.current_age >= 5u && econ.population_used < econ.population_cap &&
        econ_can_afford(econ, get_unit_train_spec(ARCHETYPE_BOMBER).cost)) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::TrainUnit;
        cmd.subject      = EntityHandle{ airbase_uid };
        cmd.param_id     = ARCHETYPE_BOMBER;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    }

    if (found_enemy) {
        const u32 wave_limit = (econ.ai_difficulty >= static_cast<u8>(AiDifficulty::Hard)) ? 8u
                             : (econ.ai_difficulty == static_cast<u8>(AiDifficulty::Easy)) ? 2u : 4u;
        u32 ordered = 0u;
        for (u32 d = 0u; d < state.entities.active_count && ordered < wave_limit; ++d) {
            if ((state.entities.flags[d] & EntityFlags::Alive) == 0u ||
                (state.entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
            if (state.entities.player_id[d] != ai_player_id) continue;
            if (static_cast<MovementDomain>(state.entities.domain[d]) == MovementDomain::Static_Building) continue;
            if (state.entities.archetype_id[d] == ARCHETYPE_CITIZEN || state.entities.archetype_id[d] == ARCHETYPE_CARAVAN) continue;
            if (state.entities.current_order[d] != static_cast<u8>(OrderType::Idle)) continue;

            SimCommand cmd{};
            cmd.execute_tick = execute_tick;
            cmd.player_id    = ai_player_id;
            cmd.type         = CommandType::AttackMove;
            cmd.flags        = CommandFlags::TargetSquad;
            cmd.subject      = state.entities.handle[d];
            cmd.target_xz    = enemy_xz;
            if (out_bus.enqueue(cmd).is_ok()) {
                issued++;
                ordered++;
            }
        }
    }

    // --- TIER 3: Strategic / Nuclear Deterrence ---
    if (tech.current_age >= 6u && silo_count == 0u) {
        try_build(BuildingType::MissileSilo, -40, 0);
    } else if (has_ready_silo && found_enemy && state.strategic.armageddon_clock > 2u) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::StrategicPower;
        cmd.param_id     = 1u; // Nuclear ICBM launch
        cmd.target_xz    = enemy_xz;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    }

    return issued;
}

} // namespace ron
