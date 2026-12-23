#include "sim_world.hpp"

namespace ron {

Result<void> SimWorld::init(MemoryArena& match_arena, u64 match_seed) noexcept {
    state_ = match_arena.alloc<SimState>(1);
    if (state_ == nullptr) {
        return Result<void>::err(ErrorCode::OutOfMemory);
    }

    state_->magic           = 0x534D3236u; // 'SM26'
    state_->current_tick    = 0;
    state_->match_seed      = match_seed;
    state_->tick_rng        = DeterministicRng(match_seed);
    state_->total_spawned   = 0;
    state_->total_destroyed = 0;
    std::memset(state_->pad_header, 0, sizeof(state_->pad_header));
    state_->entities.init();
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        econ_init_player(state_->players[pid], true);
    }
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        state_->techs[pid] = TechState{};
    }
    state_->buildings.init();
    state_->projectiles.init();
    state_->strategic.init();
    state_->fow.init();
    state_->resource_nodes.init();
    state_->transports.init();
    state_->battlefield.init();
    std::memset(state_->territory_owner, 0, sizeof(state_->territory_owner));

    auto cmd_res = cmd_bus_.init(match_arena);
    if (!cmd_res.is_ok()) {
        return cmd_res;
    }

    spatial_grid_ = match_arena.alloc<SpatialGrid>(1);
    if (spatial_grid_ == nullptr) {
        return Result<void>::err(ErrorCode::OutOfMemory);
    }
    spatial_grid_->clear();

    flowfield_ = match_arena.alloc<FlowfieldCache>(1);
    if (flowfield_ == nullptr) {
        return Result<void>::err(ErrorCode::OutOfMemory);
    }
    auto ff_res = flowfield_->init(match_arena);
    if (!ff_res.is_ok()) {
        return ff_res;
    }

    orca_pref_vels_ = match_arena.alloc<Vec2fx>(MAX_ENTITIES);
    orca_out_vels_ = match_arena.alloc<Vec2fx>(MAX_ENTITIES);
    orca_move_active_ = match_arena.alloc<u8>(MAX_ENTITIES);
    if (orca_pref_vels_ == nullptr || orca_out_vels_ == nullptr || orca_move_active_ == nullptr) {
        return Result<void>::err(ErrorCode::OutOfMemory);
    }

    surface_grid_ = nullptr;
    game_db_ = nullptr;

    tick_graph_.reset();

    // Stage 0: Sim_BeginTick
    auto n0 = tick_graph_.add_node("Sim_BeginTick", this, [](void* user_ctx, JobSystem& js, MemoryArena&) noexcept {
        auto* world = static_cast<SimWorld*>(user_ctx);
        const u32 count = world->state_->entities.active_count;
        if (count == 0) return;

        js.parallel_for_deterministic(count, 256, [world](u32 begin, u32 end, u32, MemoryArena&) noexcept {
            EntityStore& entities = world->state_->entities;
            for (u32 d = begin; d < end; ++d) {
                entities.prev_pos[d] = entities.curr_pos[d];
                entities.prev_velocity_xz[d] = entities.velocity_xz[d];
                entities.prev_heading[d] = entities.curr_heading[d];

                if (entities.weapon_cooldown_ticks[d] > 0) {
                    entities.weapon_cooldown_ticks[d]--;
                }

                if (entities.aps_charges[d] < entities.aps_max_charges[d]) {
                    entities.aps_reload_timer[d]++;
                    if (entities.aps_reload_timer[d] >= entities.aps_reload_period[d]) {
                        entities.aps_charges[d]++;
                        entities.aps_reload_timer[d] = 0;
                    }
                }

                entities.flags[d] &= ~EntityFlags::HitFlash;
                entities.anim_state_ticks[d]++;
            }
        });

        for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
            if (world->state_->players[pid].forced_march_ticks > 0u) {
                world->state_->players[pid].forced_march_ticks--;
                if (world->state_->players[pid].forced_march_ticks == 0u) {
                    EntityStore& entities = world->state_->entities;
                    for (u32 d = 0u; d < entities.active_count; ++d) {
                        if (entities.player_id[d] == pid) {
                            entities.flags[d] &= ~EntityFlags::ForcedMarch;
                        }
                    }
                }
            }
            if (world->state_->players[pid].ambush_ticks_hi > 0u) {
                world->state_->players[pid].ambush_ticks_hi--;
                if (world->state_->players[pid].ambush_ticks_hi == 0u) {
                    EntityStore& entities = world->state_->entities;
                    for (u32 d = 0u; d < entities.active_count; ++d) {
                        if (entities.player_id[d] == pid && entities.archetype_id[d] != ARCHETYPE_SPY) {
                            entities.flags[d] &= ~EntityFlags::StealthActive;
                        }
                    }
                }
            }
        }
    });
    if (!n0.is_ok()) return Result<void>::err(n0.error);

    // Stage 1: Sim_CommandIngest
    auto n1 = tick_graph_.add_node("Sim_CommandIngest", this, [](void* user_ctx, JobSystem&, MemoryArena& scratch) noexcept {
        auto* world = static_cast<SimWorld*>(user_ctx);
        auto cmds = world->cmd_bus_.extract_sorted_for_tick(world->state_->current_tick, scratch);
        EntityStore& entities = world->state_->entities;

        for (const auto& cmd : cmds) {
            switch (cmd.type) {
                case CommandType::SpawnEntity: {
                    SpawnParams p{
                        .archetype_id = cmd.param_id,
                        .player_id = cmd.player_id,
                        .domain = MovementDomain::Land_Infantry,
                        .pos = Vec3fx::from_xz(cmd.target_xz, fx32::zero()),
                        .heading = Angle16{0},
                        .move_speed = fx32::from_int(8),
                        .radius = fx32::one(),
                        .max_hp = 100,
                        .aps_max_charges = cmd.sub_param,
                        .aps_reload_ticks = 200,
                        .max_capacitor = 0
                    };
                    auto res = entities.spawn(p);
                    if (res.is_ok()) {
                        world->state_->total_spawned++;
                    }
                    break;
                }
                case CommandType::DestroyEntity: {
                    entities.mark_for_destroy(cmd.subject);
                    break;
                }
                case CommandType::Move:
                case CommandType::AttackMove: {
                    u32 d = entities.resolve_dense(cmd.subject);
                    if (d != INVALID_DENSE_IDX) {
                        entities.current_order[d] = static_cast<u8>(
                            cmd.type == CommandType::Move ? OrderType::Move : OrderType::AttackMove);
                        entities.target_pos_xz[d] = cmd.target_xz;
                        entities.flags[d] |= EntityFlags::Moving;
                    }
                    break;
                }
                case CommandType::AttackTarget: {
                    u32 d = entities.resolve_dense(cmd.subject);
                    if (d != INVALID_DENSE_IDX) {
                        if (entities.is_alive(cmd.target)) {
                            u32 td = entities.resolve_dense(cmd.target);
                            entities.current_order[d] = static_cast<u8>(OrderType::AttackTarget);
                            entities.target_entity[d] = cmd.target;
                            entities.target_pos_xz[d] = entities.curr_pos[td].xz();
                            entities.flags[d] |= (EntityFlags::Moving | EntityFlags::Attacking);
                        }
                    }
                    break;
                }
                case CommandType::Stop: {
                    u32 d = entities.resolve_dense(cmd.subject);
                    if (d != INVALID_DENSE_IDX) {
                        entities.current_order[d] = static_cast<u8>(OrderType::Idle);
                        entities.velocity_xz[d] = {};
                        entities.flags[d] &= ~(EntityFlags::Moving | EntityFlags::Attacking);
                    }
                    break;
                }
                case CommandType::SetStance: {
                    u32 d = entities.resolve_dense(cmd.subject);
                    if (d != INVALID_DENSE_IDX) {
                        entities.stance[d] = cmd.sub_param;
                    }
                    break;
                }
                case CommandType::ConstructBuilding: {
                    const auto btype = static_cast<BuildingType>(cmd.param_id & 0xFFu);
                    const auto wtype = static_cast<WonderType>((cmd.param_id >> 8u) & 0xFFu);
                    (void)building_place(
                        world->state_->buildings, entities,
                        world->state_->players, world->state_->techs,
                        world->state_->territory_owner,
                        cmd.player_id, btype,
                        cmd.target_xz, false,
                        world->surface_grid_, world->game_db_, wtype);
                    break;
                }
                case CommandType::TrainUnit: {
                    // subject.raw carries building_uid when training from a building
                    (void)building_enqueue_train(
                        world->state_->buildings, world->state_->players,
                        world->state_->techs, cmd.subject.raw,
                        cmd.player_id, cmd.param_id,
                        world->game_db_);
                    break;
                }
                case CommandType::ResearchTech: {
                    if (cmd.player_id < MAX_PLAYERS) {
                        (void)tech_try_research(
                            world->state_->players[cmd.player_id],
                            world->state_->techs[cmd.player_id],
                            static_cast<u8>(cmd.param_id),
                            world->game_db_,
                            &world->state_->buildings,
                            cmd.player_id);
                    }
                    break;
                }
                case CommandType::AdvanceAge: {
                    if (cmd.player_id < MAX_PLAYERS) {
                        (void)tech_try_advance_age(
                            world->state_->players[cmd.player_id],
                            world->state_->techs[cmd.player_id],
                            world->state_->buildings,
                            &entities,
                            cmd.player_id,
                            world->game_db_);
                    }
                    break;
                }
                case CommandType::StrategicPower: {
                    if (cmd.param_id == 1u) {
                        (void)strategic_launch_nuke(
                            world->state_->strategic,
                            world->state_->buildings,
                            world->state_->projectiles,
                            cmd.player_id, cmd.target_xz, world->state_->current_tick);
                    }
                    break;
                }
                case CommandType::GuardTarget: {
                    u32 d = entities.resolve_dense(cmd.subject);
                    if (d != INVALID_DENSE_IDX && entities.is_alive(cmd.target)) {
                        u32 td = entities.resolve_dense(cmd.target);
                        if (td != INVALID_DENSE_IDX && td != d &&
                            entities.player_id[td] == entities.player_id[d]) {
                            entities.current_order[d] = static_cast<u8>(OrderType::Guard);
                            entities.target_entity[d] = cmd.target;
                            entities.target_pos_xz[d] = entities.curr_pos[td].xz();
                            entities.flags[d] |= EntityFlags::Moving;
                        }
                    }
                    break;
                }
                case CommandType::MarketTrade: {
                    if (cmd.player_id < MAX_PLAYERS) {
                        (void)market_exchange_trade(
                            world->state_->players[cmd.player_id],
                            static_cast<ResourceType>(cmd.param_id),
                            cmd.sub_param != 0u);
                    }
                    break;
                }
                case CommandType::ForcedMarch: {
                    (void)trigger_general_forced_march(
                        entities, world->state_->players, cmd.player_id, cmd.subject);
                    break;
                }
                case CommandType::TownAlarm: {
                    (void)trigger_town_alarm(
                        world->state_->buildings, entities, world->state_->players,
                        cmd.player_id, cmd.sub_param);
                    break;
                }
                case CommandType::ChooseGovernment: {
                    (void)senate_choose_government(
                        world->state_->players, world->state_->buildings, entities,
                        cmd.player_id, static_cast<GovernmentType>(cmd.param_id));
                    break;
                }
                case CommandType::DiplomacySet: {
                    const u8 other = static_cast<u8>(cmd.param_id);
                    if (cmd.player_id < MAX_PLAYERS && other < MAX_PLAYERS && cmd.player_id != other) {
                        world->state_->strategic.set_diplomacy(
                            cmd.player_id, other, static_cast<DiplomacyStatus>(cmd.sub_param));
                    }
                    break;
                }
                case CommandType::SendTribute: {
                    const u8 other = static_cast<u8>(cmd.param_id);
                    (void)strategic_send_tribute(
                        world->state_->strategic, world->state_->players,
                        cmd.player_id, other, static_cast<ResourceType>(cmd.sub_param));
                    break;
                }
                case CommandType::GeneralAbility: {
                    (void)trigger_general_ability(
                        entities, world->state_->players, cmd.player_id, cmd.sub_param, cmd.subject);
                    break;
                }
                case CommandType::SpyAbility: {
                    (void)trigger_spy_ability(
                        entities, world->state_->players, cmd.player_id, cmd.sub_param, cmd.subject, cmd.target);
                    break;
                }
                case CommandType::AirOrder: {
                    const u32 d = entities.resolve_dense(cmd.subject);
                    if (d != INVALID_DENSE_IDX && entities.player_id[d] == cmd.player_id) {
                        entities.target_pos_xz[d] = cmd.target_xz;
                        if (cmd.sub_param == 0u) {
                            entities.current_order[d] = static_cast<u8>(OrderType::Patrol);
                        } else if (cmd.sub_param == 2u) {
                            entities.current_order[d] = static_cast<u8>(OrderType::Rebase);
                            entities.flags[d] |= EntityFlags::AirRtb;
                        } else {
                            entities.current_order[d] = static_cast<u8>(OrderType::AttackMove);
                        }
                        entities.flags[d] |= EntityFlags::Moving;
                    }
                    break;
                }
                case CommandType::EmbarkTransport: {
                    (void)transport_embark_unit(
                        world->state_->transports, entities, cmd.target, cmd.subject);
                    break;
                }
                case CommandType::DisembarkTransport: {
                    world->state_->total_spawned += transport_disembark_all(
                        world->state_->transports, entities, cmd.subject, cmd.target_xz, world->surface_grid_);
                    break;
                }
                case CommandType::Nop:
                    break;
            }
        }
    });
    if (!n1.is_ok()) return Result<void>::err(n1.error);

    // Stage 2: Sim_Kinematics
    auto n2 = tick_graph_.add_node("Sim_Kinematics", this, [](void* user_ctx, JobSystem& js, MemoryArena& scratch) noexcept {
        auto* world = static_cast<SimWorld*>(user_ctx);
        const u32 count = world->state_->entities.active_count;
        if (count == 0) return;

        if (world->surface_grid_ != nullptr && world->flowfield_ != nullptr) {
            EntityStore& entities = world->state_->entities;
            const u32 cur_tick = world->state_->current_tick;

            // Phase A: Deterministic FlowfieldCache sampling & preferred velocity computation
            for (u32 d = 0u; d < count; ++d) {
                world->orca_pref_vels_[d] = {};
                world->orca_move_active_[d] = 0u;

                if ((entities.flags[d] & EntityFlags::Alive) == 0u ||
                    (entities.flags[d] & EntityFlags::PendingDestroy) != 0u) {
                    continue;
                }
                const auto dom = static_cast<MovementDomain>(entities.domain[d]);
                if (dom == MovementDomain::Static_Building) continue;

                const u8 order = entities.current_order[d];
                if (order != static_cast<u8>(OrderType::Move) &&
                    order != static_cast<u8>(OrderType::AttackMove) &&
                    order != static_cast<u8>(OrderType::AttackTarget) &&
                    order != static_cast<u8>(OrderType::Guard) &&
                    order != static_cast<u8>(OrderType::Patrol) &&
                    order != static_cast<u8>(OrderType::Rebase)) {
                    continue;
                }

                entities.flags[d] &= ~EntityFlags::Entrenched;

                if (order == static_cast<u8>(OrderType::AttackTarget) &&
                    entities.stance[d] == static_cast<u8>(StanceType::HoldGround)) {
                    entities.velocity_xz[d] = {};
                    entities.flags[d] &= ~EntityFlags::Moving;
                    continue;
                }

                if (order == static_cast<u8>(OrderType::AttackTarget) ||
                    order == static_cast<u8>(OrderType::Guard)) {
                    EntityHandle th = entities.target_entity[d];
                    if (entities.is_alive(th)) {
                        u32 td = entities.resolve_dense(th);
                        entities.target_pos_xz[d] = entities.prev_pos[td].xz();
                    } else if (order == static_cast<u8>(OrderType::Guard)) {
                        entities.current_order[d] = static_cast<u8>(OrderType::Idle);
                        entities.target_entity[d] = NULL_ENTITY;
                        entities.velocity_xz[d] = {};
                        entities.flags[d] &= ~EntityFlags::Moving;
                        continue;
                    }
                }

                const Vec2fx delta = entities.target_pos_xz[d] - entities.curr_pos[d].xz();
                const fx32 dist = delta.length();
                fx32 eff_speed = entities.move_speed[d];
                if ((entities.flags[d] & EntityFlags::ForcedMarch) != 0u) {
                    eff_speed = fx32::from_raw(static_cast<i32>((static_cast<i64>(eff_speed.raw) * 135LL) / 100LL));
                }
                const fx32 step = integrate_dt_20hz(eff_speed);

                if (order == static_cast<u8>(OrderType::Guard) && dist <= fx32::from_int(14)) {
                    entities.velocity_xz[d] = {};
                    entities.flags[d] &= ~EntityFlags::Moving;
                    continue;
                }

                const bool is_air = (dom == MovementDomain::Air_Low_Rotary_Swarm ||
                                     dom == MovementDomain::Air_High_Sortie ||
                                     dom == MovementDomain::Ballistic_Exo);

                if (is_air) {
                    if (dist <= step) {
                        entities.curr_pos[d].x = entities.target_pos_xz[d].x;
                        entities.curr_pos[d].z = entities.target_pos_xz[d].z;
                        entities.velocity_xz[d] = {};
                        entities.flags[d] &= ~EntityFlags::Moving;
                        if (order == static_cast<u8>(OrderType::Move) || order == static_cast<u8>(OrderType::Rebase)) {
                            entities.current_order[d] = static_cast<u8>(OrderType::Idle);
                            entities.flags[d] &= ~EntityFlags::AirRtb;
                        }
                    } else {
                        world->orca_pref_vels_[d] = normalize_safe(delta) * eff_speed;
                        world->orca_move_active_[d] = 1u;
                    }
                } else {
                    const u32 goal_cx = flow_coord(entities.target_pos_xz[d].x);
                    const u32 goal_cz = flow_coord(entities.target_pos_xz[d].z);
                    const u32 cur_cx  = flow_coord(entities.curr_pos[d].x);
                    const u32 cur_cz  = flow_coord(entities.curr_pos[d].z);

                    if (world->flowfield_->cell_cost(flow_cell_index(goal_cx, goal_cz), dom) == 0xFFu) {
                        entities.velocity_xz[d] = {};
                        entities.flags[d] &= ~EntityFlags::Moving;
                        continue;
                    }

                    if (cur_cx == goal_cx && cur_cz == goal_cz) {
                        if (dist <= step) {
                            entities.curr_pos[d].x = entities.target_pos_xz[d].x;
                            entities.curr_pos[d].z = entities.target_pos_xz[d].z;
                            entities.velocity_xz[d] = {};
                            entities.flags[d] &= ~EntityFlags::Moving;
                            if (order == static_cast<u8>(OrderType::Move) || order == static_cast<u8>(OrderType::Rebase)) {
                                entities.current_order[d] = static_cast<u8>(OrderType::Idle);
                                entities.flags[d] &= ~EntityFlags::AirRtb;
                            }
                        } else {
                            world->orca_pref_vels_[d] = normalize_safe(delta) * eff_speed;
                            world->orca_move_active_[d] = 1u;
                        }
                    } else {
                        const FlowfieldSlotData* slot = world->flowfield_->acquire(goal_cx, goal_cz, dom, cur_tick, scratch);
                        const Vec2fx fdir = (slot != nullptr) ? FlowfieldCache::sample_dir(*slot, entities.curr_pos[d].xz()) : Vec2fx{};
                        if (fdir.x.raw != 0 || fdir.z.raw != 0) {
                            world->orca_pref_vels_[d] = fdir * eff_speed;
                            world->orca_move_active_[d] = 1u;
                        } else {
                            entities.velocity_xz[d] = {};
                            entities.flags[d] &= ~EntityFlags::Moving;
                        }
                    }
                }
            }

            // Phase B: Parallel deterministic ORCA local avoidance
            world->spatial_grid_->build(entities);
            OrcaParams orca_params{};
            step_orca_parallel(
                entities,
                *world->spatial_grid_,
                world->orca_pref_vels_,
                world->orca_out_vels_,
                count,
                orca_params,
                js);

            // Phase C: Parallel deterministic position integration with surface-domain guard
            js.parallel_for_deterministic(count, 128, [world](u32 begin, u32 end, u32, MemoryArena&) noexcept {
                EntityStore& ents = world->state_->entities;
                for (u32 d = begin; d < end; ++d) {
                    if (world->orca_move_active_[d] == 0u) continue;
                    Vec2fx vel = world->orca_out_vels_[d];
                    fx32 nx = clamp_fx(ents.curr_pos[d].x + integrate_dt_20hz(vel.x), fx32::zero(), fx32::from_int(4095));
                    fx32 nz = clamp_fx(ents.curr_pos[d].z + integrate_dt_20hz(vel.z), fx32::zero(), fx32::from_int(4095));

                    const auto dom = static_cast<MovementDomain>(ents.domain[d]);
                    const bool is_air = (dom == MovementDomain::Air_Low_Rotary_Swarm ||
                                         dom == MovementDomain::Air_High_Sortie ||
                                         dom == MovementDomain::Ballistic_Exo);
                    if (!is_air) {
                        auto passable = [world, dom](fx32 px, fx32 pz) noexcept -> bool {
                            return world->flowfield_->cell_cost(flow_cell_index(flow_coord(px), flow_coord(pz)), dom) != 0xFFu;
                        };
                        if (!passable(nx, nz)) {
                            const Vec2fx pv = world->orca_pref_vels_[d];
                            const fx32 pnx = clamp_fx(ents.curr_pos[d].x + integrate_dt_20hz(pv.x), fx32::zero(), fx32::from_int(4095));
                            const fx32 pnz = clamp_fx(ents.curr_pos[d].z + integrate_dt_20hz(pv.z), fx32::zero(), fx32::from_int(4095));
                            if (passable(pnx, pnz)) {
                                vel = pv;
                                nx = pnx;
                                nz = pnz;
                            } else if (passable(pnx, ents.curr_pos[d].z)) {
                                vel = Vec2fx{pv.x, fx32::zero()};
                                nx = pnx;
                                nz = ents.curr_pos[d].z;
                            } else if (passable(ents.curr_pos[d].x, pnz)) {
                                vel = Vec2fx{fx32::zero(), pv.z};
                                nx = ents.curr_pos[d].x;
                                nz = pnz;
                            } else {
                                vel = {};
                                nx = ents.curr_pos[d].x;
                                nz = ents.curr_pos[d].z;
                            }
                        }
                    }

                    ents.velocity_xz[d] = vel;
                    ents.curr_pos[d].x = nx;
                    ents.curr_pos[d].z = nz;
                    if (vel.x.raw != 0 || vel.z.raw != 0) {
                        ents.curr_heading[d] = turn_towards_bam(ents.curr_heading[d], Vec2fx::heading_of(vel), 4096u);
                    }
                }
            });
            return;
        }

        js.parallel_for_deterministic(count, 128, [world](u32 begin, u32 end, u32, MemoryArena&) noexcept {
            EntityStore& entities = world->state_->entities;
            for (u32 d = begin; d < end; ++d) {
                const u8 order = entities.current_order[d];
                if (order == static_cast<u8>(OrderType::Move) ||
                    order == static_cast<u8>(OrderType::AttackMove) ||
                    order == static_cast<u8>(OrderType::AttackTarget) ||
                    order == static_cast<u8>(OrderType::Guard) ||
                    order == static_cast<u8>(OrderType::Patrol) ||
                    order == static_cast<u8>(OrderType::Rebase)) {
                    entities.flags[d] &= ~EntityFlags::Entrenched;

                    // HoldGround stance roots unit in place rather than chasing an AttackTarget
                    if (order == static_cast<u8>(OrderType::AttackTarget) &&
                        entities.stance[d] == static_cast<u8>(StanceType::HoldGround)) {
                        entities.velocity_xz[d] = {};
                        entities.flags[d] &= ~EntityFlags::Moving;
                        continue;
                    }

                    if (order == static_cast<u8>(OrderType::AttackTarget) ||
                        order == static_cast<u8>(OrderType::Guard)) {
                        EntityHandle th = entities.target_entity[d];
                        if (entities.is_alive(th)) {
                            u32 td = entities.resolve_dense(th);
                            entities.target_pos_xz[d] = entities.prev_pos[td].xz();
                        } else if (order == static_cast<u8>(OrderType::Guard)) {
                            entities.current_order[d] = static_cast<u8>(OrderType::Idle);
                            entities.target_entity[d] = NULL_ENTITY;
                            entities.velocity_xz[d] = {};
                            entities.flags[d] &= ~EntityFlags::Moving;
                            continue;
                        }
                    }

                    const Vec2fx delta = entities.target_pos_xz[d] - entities.curr_pos[d].xz();
                    const fx32 dist = delta.length();
                    fx32 eff_speed = entities.move_speed[d];
                    if ((entities.flags[d] & EntityFlags::ForcedMarch) != 0u) {
                        eff_speed = fx32::from_raw(static_cast<i32>((static_cast<i64>(eff_speed.raw) * 135LL) / 100LL));
                    }
                    const fx32 step = integrate_dt_20hz(eff_speed);

                    if (dist.raw > 0) {
                        const Angle16 target_heading = Vec2fx::heading_of(delta);
                        entities.curr_heading[d] = turn_towards_bam(entities.curr_heading[d], target_heading, 4096u);
                    }

                    // Guard escort holds formation within 14 m of the VIP
                    if (order == static_cast<u8>(OrderType::Guard) && dist <= fx32::from_int(14)) {
                        entities.velocity_xz[d] = {};
                        entities.flags[d] &= ~EntityFlags::Moving;
                        continue;
                    }

                    if (dist <= step) {
                        entities.curr_pos[d].x = entities.target_pos_xz[d].x;
                        entities.curr_pos[d].z = entities.target_pos_xz[d].z;
                        entities.velocity_xz[d] = {};
                        entities.flags[d] &= ~EntityFlags::Moving;
                        if (order == static_cast<u8>(OrderType::Move) || order == static_cast<u8>(OrderType::Rebase)) {
                            entities.current_order[d] = static_cast<u8>(OrderType::Idle);
                            entities.flags[d] &= ~EntityFlags::AirRtb;
                        }
                    } else {
                        const Vec2fx dir = normalize_safe(delta);
                        entities.velocity_xz[d] = dir * eff_speed;
                        const fx32 move_x = integrate_dt_20hz(entities.velocity_xz[d].x);
                        const fx32 move_z = integrate_dt_20hz(entities.velocity_xz[d].z);
                        entities.curr_pos[d].x = clamp_fx(entities.curr_pos[d].x + move_x, fx32::zero(), fx32::from_int(4095));
                        entities.curr_pos[d].z = clamp_fx(entities.curr_pos[d].z + move_z, fx32::zero(), fx32::from_int(4095));
                    }
                }
            }
        });
    });
    if (!n2.is_ok()) return Result<void>::err(n2.error);

    // Stage 3: Sim_TargetCleanupAndSweep
    auto n3 = tick_graph_.add_node("Sim_TargetCleanupAndSweep", this, [](void* user_ctx, JobSystem& js, MemoryArena&) noexcept {
        auto* world = static_cast<SimWorld*>(user_ctx);
        const u32 count = world->state_->entities.active_count;

        if (count > 0) {
            js.parallel_for_deterministic(count, 256, [world](u32 begin, u32 end, u32, MemoryArena&) noexcept {
                EntityStore& entities = world->state_->entities;
                for (u32 d = begin; d < end; ++d) {
                    EntityHandle th = entities.target_entity[d];
                    if (!th.is_null()) {
                        if (!entities.is_alive(th) || ((entities.flags[entities.resolve_dense(th)] & EntityFlags::PendingDestroy) != 0)) {
                            entities.target_entity[d] = NULL_ENTITY;
                            if (entities.current_order[d] == static_cast<u8>(OrderType::AttackTarget) ||
                                entities.current_order[d] == static_cast<u8>(OrderType::Guard)) {
                                entities.current_order[d] = static_cast<u8>(OrderType::Idle);
                                entities.flags[d] &= ~(EntityFlags::Attacking | EntityFlags::Moving);
                                entities.velocity_xz[d] = {};
                            }
                        }
                    }
                }
            });
        }

        if (world->state_->projectiles.active_count > 0u) {
            CombatTickStats cstats{};
            step_active_defense_intercepts(world->state_->projectiles, world->state_->entities, *world->spatial_grid_, cstats);
            step_projectiles_tick(world->state_->projectiles, world->state_->entities, *world->spatial_grid_, cstats,
                                  world->state_->players, world->state_->current_tick, &world->state_->buildings,
                                  &world->state_->battlefield);
        }
        world->state_->total_destroyed += world->state_->entities.sweep_pending_destroys();
        world->state_->total_spawned += buildings_step_tick(
            world->state_->buildings, world->state_->entities,
            world->state_->players, world->state_->techs,
            world->state_->territory_owner, world->surface_grid_, world->game_db_);
        if ((world->state_->current_tick % 20u) == 0u) {
            (void)step_general_craft_and_aura_tick(world->state_->entities);
            world->state_->total_spawned += step_patriot_respawn_and_auras_1hz(
                world->state_->buildings, world->state_->entities, world->state_->players);
            world->state_->total_spawned += step_wonders_periodic_1hz(
                world->state_->buildings, world->state_->entities, world->state_->players, world->state_->current_tick);
            (void)step_fishing_boats_1hz(world->state_->entities, world->state_->players, world->surface_grid_);
            transport_prune_dead(world->state_->transports, world->state_->entities);
            // Sprint 17: Dynamic Weather, Day/Night, Crater Cover, High-Ground, American Auto-Entrench & Carrier Airbase
            world->state_->battlefield.step_1hz(world->state_->current_tick);
            {
                EntityStore& e_s17 = world->state_->entities;
                u32 carrier_fighters[MAX_PLAYERS]{};
                u32 carrier_count[MAX_PLAYERS]{};
                for (u32 d = 0u; d < e_s17.active_count; ++d) {
                    if ((e_s17.flags[d] & EntityFlags::Alive) == 0u) continue;
                    const u8 ep = e_s17.player_id[d];
                    const u16 ea = e_s17.archetype_id[d];
                    const auto edom = static_cast<MovementDomain>(e_s17.domain[d]);
                    if (edom == MovementDomain::Land_Infantry && world->state_->battlefield.is_in_crater(e_s17.curr_pos[d].xz())) {
                        e_s17.flags[d] |= EntityFlags::CraterCover;
                    } else {
                        e_s17.flags[d] &= ~EntityFlags::CraterCover;
                    }
                    if (edom != MovementDomain::Air_Low_Rotary_Swarm && edom != MovementDomain::Air_High_Sortie &&
                        e_s17.curr_pos[d].y.raw >= 98304) {
                        e_s17.flags[d] |= EntityFlags::HighGround;
                    } else {
                        e_s17.flags[d] &= ~EntityFlags::HighGround;
                    }
                    if (ea == ARCHETYPE_UNIQUE && ep < MAX_PLAYERS &&
                        get_nation_unique_unit_spec(world->state_->players[ep].nation_id).auto_entrench != 0u &&
                        (e_s17.flags[d] & EntityFlags::Moving) == 0u) {
                        e_s17.flags[d] |= EntityFlags::Entrenched;
                    }
                    if (ep < MAX_PLAYERS) {
                        if (ea == ARCHETYPE_FIGHTER) carrier_fighters[ep]++;
                        if (ea == ARCHETYPE_WARSHIP && world->state_->players[ep].current_age >= 7u) carrier_count[ep]++;
                    }
                }
                // Age VIII Aircraft Carrier launches mobile fighter sortie every 15 s (up to 2 fighters per Carrier)
                if ((world->state_->current_tick % 300u) == 0u) {
                    const u32 snap_n = e_s17.active_count;
                    for (u32 d = 0u; d < snap_n; ++d) {
                        if ((e_s17.flags[d] & EntityFlags::Alive) == 0u) continue;
                        const u8 ep = e_s17.player_id[d];
                        if (ep >= MAX_PLAYERS || e_s17.archetype_id[d] != ARCHETYPE_WARSHIP) continue;
                        if (world->state_->players[ep].current_age < 7u) continue;
                        if (carrier_fighters[ep] < carrier_count[ep] * 2u &&
                            world->state_->players[ep].population_used < world->state_->players[ep].population_cap) {
                            const UnitTrainSpec fspec = get_unit_train_spec(ARCHETYPE_FIGHTER);
                            SpawnParams fsp{};
                            fsp.archetype_id = ARCHETYPE_FIGHTER;
                            fsp.player_id = ep;
                            fsp.domain = MovementDomain::Air_High_Sortie;
                            fsp.pos = Vec3fx{ e_s17.curr_pos[d].x, fx32::from_int(14), e_s17.curr_pos[d].z };
                            fsp.move_speed = fspec.move_speed;
                            fsp.radius = fspec.radius_m;
                            fsp.max_hp = fspec.max_hp;
                            fsp.max_capacitor = AIRCRAFT_MAX_FUEL;
                            if (e_s17.spawn(fsp).is_ok()) {
                                carrier_fighters[ep]++;
                                world->state_->total_spawned++;
                            }
                        }
                    }
                }
            }
            // Aircraft fuel (Craft) drain & automatic RTB to nearest friendly Airbase
            EntityStore& ents = world->state_->entities;
            const BuildingStore& bldgs = world->state_->buildings;
            for (u32 d = 0u; d < ents.active_count; ++d) {
                if ((ents.flags[d] & EntityFlags::Alive) == 0u) continue;
                const auto dom = static_cast<MovementDomain>(ents.domain[d]);
                if (dom != MovementDomain::Air_Low_Rotary_Swarm && dom != MovementDomain::Air_High_Sortie) continue;
                const u8 pid = ents.player_id[d];
                const i64 ux = static_cast<i64>(ents.curr_pos[d].x.raw >> 16);
                const i64 uz = static_cast<i64>(ents.curr_pos[d].z.raw >> 16);
                bool near_airbase = false;
                Vec2fx nearest_ab{};
                i64 best_dsq = 0x7FFFFFFFFFFFFFFFLL;
                for (u32 b = 0u; b < bldgs.active_count; ++b) {
                    if (bldgs.player_id[b] != pid || bldgs.completed[b] == 0u) continue;
                    const auto bt = static_cast<BuildingType>(bldgs.type_id[b]);
                    if (bt != BuildingType::Airbase && bt != BuildingType::CityCenter) continue;
                    const i64 dx = static_cast<i64>(bldgs.pos[b].x.raw >> 16) - ux;
                    const i64 dz = static_cast<i64>(bldgs.pos[b].z.raw >> 16) - uz;
                    const i64 dsq = dx * dx + dz * dz;
                    if (dsq <= 40LL * 40LL && bt == BuildingType::Airbase) near_airbase = true;
                    if (bt == BuildingType::Airbase && dsq < best_dsq) { best_dsq = dsq; nearest_ab = bldgs.pos[b].xz(); }
                }
                if (near_airbase) {
                    i32 f = ents.capacitor_energy[d] + 15;
                    if (f > AIRCRAFT_MAX_FUEL) f = AIRCRAFT_MAX_FUEL;
                    ents.capacitor_energy[d] = f;
                    ents.flags[d] &= ~EntityFlags::AirRtb;
                } else if ((ents.flags[d] & EntityFlags::Moving) != 0u) {
                    if (ents.capacitor_energy[d] > 2) ents.capacitor_energy[d] -= 2;
                    else ents.capacitor_energy[d] = 0;
                    if (ents.capacitor_energy[d] <= 20 && best_dsq < 0x7FFFFFFFFFFFFFFFLL) {
                        ents.current_order[d] = static_cast<u8>(OrderType::Rebase);
                        ents.target_pos_xz[d] = nearest_ab;
                        ents.flags[d] |= (EntityFlags::Moving | EntityFlags::AirRtb);
                    }
                }
            }
        }
        econ_step_tick(world->state_->players);
        world->state_->current_tick += 1u;
        world->state_->tick_rng.next_u64();
        world->spatial_grid_->build(world->state_->entities);
    });
    if (!n3.is_ok()) return Result<void>::err(n3.error);

    auto d0 = tick_graph_.add_dependency(n0.value, n1.value);
    if (!d0.is_ok()) return d0;
    auto d1 = tick_graph_.add_dependency(n1.value, n2.value);
    if (!d1.is_ok()) return d1;
    auto d2 = tick_graph_.add_dependency(n2.value, n3.value);
    if (!d2.is_ok()) return d2;

    return tick_graph_.compile();
}

void SimWorld::set_surface_grid(std::span<const u8> grid) noexcept {
    if (grid.empty() || grid.size() < FLOW_CELL_COUNT) {
        surface_grid_ = nullptr;
        return;
    }
    surface_grid_ = grid.data();
    if (flowfield_ != nullptr) {
        flowfield_->set_surface_grid(grid);
    }
    if (state_ != nullptr) {
        state_->buildings.territory_dirty = 1u;
    }
}

void SimWorld::set_surface_grid(const u8* grid, u32 cell_count) noexcept {
    if (grid == nullptr || cell_count < FLOW_CELL_COUNT) {
        surface_grid_ = nullptr;
        return;
    }
    set_surface_grid(std::span<const u8>{grid, cell_count});
}

void SimWorld::step_tick(JobSystem& js, Profiler* profiler) noexcept {
    tick_graph_.execute(js, profiler);
}

u64 SimWorld::compute_state_hash() const noexcept {
    RON_ALWAYS_ASSERT(state_ != nullptr, "SimState not initialized");
    return xxh64(std::span<const u8>{reinterpret_cast<const u8*>(state_), sizeof(SimState)}, state_->match_seed);
}

Result<std::span<u8>> SimWorld::save_snapshot_lz4(MemoryArena& dst_arena) const noexcept {
    RON_ALWAYS_ASSERT(state_ != nullptr, "SimState not initialized");
    return lz4_compress_to_arena(
        std::span<const u8>{reinterpret_cast<const u8*>(state_), sizeof(SimState)},
        dst_arena
    );
}

Result<void> SimWorld::load_snapshot_lz4(std::span<const u8> compressed_snapshot, MemoryArena& scratch) noexcept {
    RON_ALWAYS_ASSERT(state_ != nullptr, "SimState not initialized");
    auto decomp = lz4_decompress_to_arena(compressed_snapshot, scratch);
    if (!decomp.is_ok()) {
        return Result<void>::err(decomp.error);
    }

    if (decomp.value.size() != sizeof(SimState)) {
        return Result<void>::err(ErrorCode::CorruptData);
    }

    const auto* loaded = reinterpret_cast<const SimState*>(decomp.value.data());
    if (loaded->magic != 0x534D3236u) {
        return Result<void>::err(ErrorCode::InvalidMagic);
    }

    std::memcpy(state_, loaded, sizeof(SimState));
    cmd_bus_.reset_for_snapshot();
    if (spatial_grid_ != nullptr) {
        spatial_grid_->build(state_->entities);
    }
    return Result<void>::ok();
}

} // namespace ron
