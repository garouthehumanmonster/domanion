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
    // Gravity = 40 m/s^2, initial vy = 80 m/s -> lands at t = 4.0 s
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
    }

    return Result<void>::ok();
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
        return;
    }

    u32 active_players = 0u;
    u8  last_standing  = WINNER_ONGOING;

    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        if (players[pid].alive == 0u) continue;
        bool has_assets = false;
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.player_id[b] == pid) { has_assets = true; break; }
        }
        if (!has_assets) {
            for (u32 d = 0u; d < entities.active_count; ++d) {
                if ((entities.flags[d] & EntityFlags::Alive) != 0u && entities.player_id[d] == pid) {
                    has_assets = true;
                    break;
                }
            }
        }
        if (has_assets) {
            active_players++;
            last_standing = static_cast<u8>(pid);
        } else {
            players[pid].alive = 0u;
        }
    }

    if (active_players == 1u) {
        strategic.match_over       = 1u;
        strategic.winner_player_id = last_standing;
    }
}

u32 ai_step_3tier_readonly(
    const SimState& state,
    u8 ai_player_id,
    u32 execute_tick,
    CommandBus& out_bus) noexcept
{
    if (ai_player_id >= MAX_PLAYERS) return 0u;
    if (state.strategic.match_over != 0u) return 0u;
    const PlayerEconState& econ = state.players[ai_player_id];
    const TechState& tech = state.techs[ai_player_id];
    if (econ.alive == 0u) return 0u;

    // Stagger AI cadence deterministically (once per second = every 20 ticks, offset by player_id)
    if ((state.current_tick % 20u) != static_cast<u32>(ai_player_id % 20u)) {
        return 0u;
    }

    u32 issued = 0u;

    // Scan own buildings & locate capital + barracks + silo
    u32 city_count = 0u;
    u32 farm_count = 0u;
    u32 barracks_uid = 0u;
    u32 silo_count = 0u;
    bool has_ready_silo = false;
    Vec2fx capital_xz{ fx32::from_int(500 + static_cast<i32>(ai_player_id) * 400), fx32::from_int(500) };

    for (u32 b = 0u; b < state.buildings.active_count; ++b) {
        if (state.buildings.player_id[b] != ai_player_id) continue;
        const auto bt = static_cast<BuildingType>(state.buildings.type_id[b]);
        if (bt == BuildingType::CityCenter) {
            city_count++;
            capital_xz = state.buildings.pos[b].xz();
        } else if (bt == BuildingType::Farm) {
            farm_count++;
        } else if (bt == BuildingType::Barracks && state.buildings.completed[b] != 0u) {
            if (barracks_uid == 0u && state.buildings.train_queue_count[b] < 3u) {
                barracks_uid = state.buildings.uid[b];
            }
        } else if (bt == BuildingType::MissileSilo) {
            silo_count++;
            if (state.buildings.completed[b] != 0u && state.buildings.silo_missiles[b] > 0u) {
                has_ready_silo = true;
            }
        }
    }

    // Locate nearest enemy capital / unit for tactical & strategic targeting
    bool found_enemy = false;
    Vec2fx enemy_xz{};
    i64 best_enemy_dsq = 0x7FFFFFFFFFFFFFFFLL;
    for (u32 b = 0u; b < state.buildings.active_count; ++b) {
        if (state.buildings.player_id[b] == ai_player_id) continue;
        const i64 dsq = (state.buildings.pos[b].xz() - capital_xz).length_sq().raw;
        if (dsq < best_enemy_dsq) {
            best_enemy_dsq = dsq;
            enemy_xz = state.buildings.pos[b].xz();
            found_enemy = true;
        }
    }
    if (!found_enemy) {
        for (u32 d = 0u; d < state.entities.active_count; ++d) {
            if ((state.entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if (state.entities.player_id[d] == ai_player_id) continue;
            const i64 dsq = (state.entities.curr_pos[d].xz() - capital_xz).length_sq().raw;
            if (dsq < best_enemy_dsq) {
                best_enemy_dsq = dsq;
                enemy_xz = state.entities.curr_pos[d].xz();
                found_enemy = true;
            }
        }
    }

    // --- TIER 1: Economy / Macro ---
    if (city_count == 0u && econ_can_afford(econ, get_building_spec(BuildingType::CityCenter).cost)) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::ConstructBuilding;
        cmd.param_id     = static_cast<u16>(BuildingType::CityCenter);
        cmd.target_xz    = capital_xz;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    } else if (farm_count < 2u && econ_can_afford(econ, get_building_spec(BuildingType::Farm).cost)) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::ConstructBuilding;
        cmd.param_id     = static_cast<u16>(BuildingType::Farm);
        cmd.target_xz    = { capital_xz.x + fx32::from_int(30 + static_cast<i32>(farm_count) * 20), capital_xz.z };
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    } else if (barracks_uid == 0u && econ_can_afford(econ, get_building_spec(BuildingType::Barracks).cost)) {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::ConstructBuilding;
        cmd.param_id     = static_cast<u16>(BuildingType::Barracks);
        cmd.target_xz    = { capital_xz.x, capital_xz.z + fx32::from_int(35) };
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    } else if (tech.current_age + 1u < NUM_AGES &&
               econ_can_afford(econ, get_age_spec(static_cast<u8>(tech.current_age + 1u)).advance_cost))
    {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::AdvanceAge;
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    }

    // --- TIER 2: Military / Tactical ---
    if (barracks_uid != 0u && econ.population_used < econ.population_cap &&
        econ_can_afford(econ, get_unit_train_spec(0u).cost))
    {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::TrainUnit;
        cmd.subject      = EntityHandle{ barracks_uid };
        cmd.param_id     = 0u; // Infantry squad
        if (out_bus.enqueue(cmd).is_ok()) issued++;
    }

    if (found_enemy) {
        // Order up to 4 idle combat units per decision pulse to AttackMove toward enemy
        u32 ordered = 0u;
        for (u32 d = 0u; d < state.entities.active_count && ordered < 4u; ++d) {
            if ((state.entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if (state.entities.player_id[d] != ai_player_id) continue;
            if (static_cast<MovementDomain>(state.entities.domain[d]) == MovementDomain::Static_Building) continue;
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
    if (tech.current_age >= 6u && silo_count == 0u &&
        econ_can_afford(econ, get_building_spec(BuildingType::MissileSilo).cost))
    {
        SimCommand cmd{};
        cmd.execute_tick = execute_tick;
        cmd.player_id    = ai_player_id;
        cmd.type         = CommandType::ConstructBuilding;
        cmd.param_id     = static_cast<u16>(BuildingType::MissileSilo);
        cmd.target_xz    = { capital_xz.x - fx32::from_int(40), capital_xz.z };
        if (out_bus.enqueue(cmd).is_ok()) issued++;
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
