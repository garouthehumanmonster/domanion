#include "bridge/sim_bridge.hpp"
#include <algorithm>
#include <cstring>

namespace ron::bridge {

namespace {
constexpr float K_TWO_PI_OVER_65536 = 6.28318530717958647692f / 65536.0f;
} // namespace

float angle16_to_rad(Angle16 a) noexcept {
    return static_cast<float>(a.raw) * K_TWO_PI_OVER_65536;
}

Result<void> SimBridge::init(MemoryArena& bridge_arena) noexcept {
    buffers_[0] = bridge_arena.alloc<RenderSnapshot>(1u);
    buffers_[1] = bridge_arena.alloc<RenderSnapshot>(1u);
    if (!buffers_[0] || !buffers_[1]) {
        buffers_[0] = nullptr;
        buffers_[1] = nullptr;
        return Result<void>::err(ErrorCode::OutOfMemory);
    }

    std::memset(static_cast<void*>(buffers_[0]), 0, sizeof(RenderSnapshot));
    std::memset(static_cast<void*>(buffers_[1]), 0, sizeof(RenderSnapshot));
    pending_events_.clear();
    front_idx_.store(0u, std::memory_order_release);
    publish_count_.store(0u, std::memory_order_release);
    return Result<void>::ok();
}

bool SimBridge::emit_event(const SimEvent& ev) noexcept {
    return pending_events_.push(ev);
}

void SimBridge::extract_and_publish(
    const SimState& sim,
    const SelectionSet* selection,
    u64 state_hash) noexcept
{
    if (!is_initialized()) return;

    const u32 cur_front = front_idx_.load(std::memory_order_relaxed);
    const u32 back_idx  = cur_front ^ 1u;
    RenderSnapshot& dst = *buffers_[back_idx];

    const EntityStore& es = sim.entities;
    const u32 count = (es.active_count <= MAX_ENTITIES) ? es.active_count : MAX_ENTITIES;

    dst.tick            = sim.current_tick;
    dst.entity_count    = count;
    dst.total_spawned   = sim.total_spawned;
    dst.total_destroyed = sim.total_destroyed;
    dst.state_hash      = state_hash;

    u32 selected_count = 0u;

    for (u32 d = 0u; d < count; ++d) {
        render::EntityInstance& out = dst.entities[d];
        const EntityHandle h = es.handle[d];
        dst.entity_handles[d] = h;

        // Positions (Q16.16 -> float meters, bridge-exclusive)
        out.pos_prev[0] = fx32_to_f32(es.prev_pos[d].x);
        out.pos_prev[1] = fx32_to_f32(es.prev_pos[d].y);
        out.pos_prev[2] = fx32_to_f32(es.prev_pos[d].z);
        out.yaw_prev    = angle16_to_rad(es.prev_heading[d]);

        out.pos_curr[0] = fx32_to_f32(es.curr_pos[d].x);
        out.pos_curr[1] = fx32_to_f32(es.curr_pos[d].y);
        out.pos_curr[2] = fx32_to_f32(es.curr_pos[d].z);
        out.yaw_curr    = angle16_to_rad(es.curr_heading[d]);

        const u32 eflags = es.flags[d];
        u32 render_flags = 0u;
        if (selection && selection->contains(h)) {
            render_flags |= render::FLAG_SELECTED;
            ++selected_count;
        }
        if ((eflags & EntityFlags::HitFlash) != 0u) {
            render_flags |= render::FLAG_HIT_FLASH;
        }

        const u32 model_id = static_cast<u32>(es.archetype_id[d]) % render::MAX_MODELS;
        const u32 owner_id = static_cast<u32>(es.player_id[d]) & 0x0Fu;
        out.ids = render::entity_pack_ids(model_id, owner_id, render_flags);

        // Map simulation flags to VAT clip index (0=Idle, 1=Move, 2=Attack/Gather, 3=Die)
        if ((eflags & EntityFlags::PendingDestroy) != 0u) {
            out.clip = 3u;
        } else if ((eflags & (EntityFlags::Attacking | EntityFlags::Gathering)) != 0u) {
            out.clip = 2u;
        } else if ((eflags & EntityFlags::Moving) != 0u) {
            out.clip = 1u;
        } else {
            out.clip = 0u;
        }

        out.anim_t = static_cast<float>(es.anim_state_ticks[d]) * static_cast<float>(BRIDGE_SIM_TICK_DT_S);
        const float r_m = fx32_to_f32(es.radius[d]);
        out.scale = (r_m > 0.1f) ? r_m : 1.0f;

        if (es.max_hp[d] > 0) {
            const float ratio = static_cast<float>(es.hp[d]) / static_cast<float>(es.max_hp[d]);
            out.hp = std::clamp(ratio, 0.0f, 1.0f);
        } else {
            out.hp = 0.0f;
        }

        out.tint = 0u;
        out.r0   = 0u;
        out.r1   = 0u;
    }

    dst.selected_count = selected_count;

    // Gate 19: Mirror 512x512 territory_owner grid & 8-player economy HUD stats
    std::memcpy(dst.territory_owner, sim.territory_owner, BRIDGE_OVERLAY_CELLS);
    // Gate 23: Unpack observer player 0 Fog-of-War bitmask into 0/128/255 overlay
    for (u32 c = 0u; c < BRIDGE_OVERLAY_CELLS; ++c) {
        if ((sim.fow.visible_mask[c] & 1u) != 0u) {
            dst.fog_vis[c] = 255u;
        } else if ((sim.fow.explored_mask[c] & 1u) != 0u) {
            dst.fog_vis[c] = 128u;
        } else {
            dst.fog_vis[c] = 0u;
        }
    }
    dst.armageddon_clock = sim.strategic.armageddon_clock;
    dst.match_over       = sim.strategic.match_over;
    dst.winner_player_id = sim.strategic.winner_player_id;

    // Phase A: Mirror active projectiles into RenderSnapshot
    const u32 pcount = (sim.projectiles.active_count <= BRIDGE_MAX_PROJECTILES)
                     ? sim.projectiles.active_count : BRIDGE_MAX_PROJECTILES;
    dst.projectile_count = pcount;
    for (u32 i = 0u; i < pcount; ++i) {
        RenderProjectile& rp = dst.projectiles[i];
        const float cx = fx32_to_f32(sim.projectiles.pos[i].x);
        const float cy = fx32_to_f32(sim.projectiles.pos[i].y);
        const float cz = fx32_to_f32(sim.projectiles.pos[i].z);
        const float vx = fx32_to_f32(sim.projectiles.vel[i].x);
        const float vy = fx32_to_f32(sim.projectiles.vel[i].y);
        const float vz = fx32_to_f32(sim.projectiles.vel[i].z);
        rp.pos_curr[0] = cx; rp.pos_curr[1] = cy; rp.pos_curr[2] = cz;
        rp.pos_prev[0] = cx - vx * 0.05f;
        rp.pos_prev[1] = cy - vy * 0.05f;
        rp.pos_prev[2] = cz - vz * 0.05f;
        rp.kind        = sim.projectiles.kind[i];
        rp.player_id   = sim.projectiles.player_id[i];
        rp.pad         = 0u;
    }

    // Phase C+D: Mirror resource nodes & building status
    const u32 rnc = (sim.resource_nodes.active_count <= BRIDGE_MAX_RESOURCE_NODES)
                  ? sim.resource_nodes.active_count : BRIDGE_MAX_RESOURCE_NODES;
    dst.resource_node_count = rnc;
    for (u32 i = 0u; i < rnc; ++i) {
        RenderResourceNode& rn = dst.resource_nodes[i];
        rn.x       = fx32_to_f32(sim.resource_nodes.pos_xz[i].x);
        rn.z       = fx32_to_f32(sim.resource_nodes.pos_xz[i].z);
        rn.kind    = sim.resource_nodes.kind[i];
        rn.claimed = sim.resource_nodes.claimed[i];
        rn.amount  = sim.resource_nodes.amount_remaining[i];
    }

    const u32 bc = (sim.buildings.active_count <= BRIDGE_MAX_BUILDINGS)
                 ? sim.buildings.active_count : BRIDGE_MAX_BUILDINGS;
    dst.building_count = bc;
    for (u32 i = 0u; i < bc; ++i) {
        RenderBuildingInfo& bi = dst.buildings[i];
        bi.mirror_handle  = sim.buildings.mirror_entity[i];
        bi.x              = fx32_to_f32(sim.buildings.pos[i].x);
        bi.z              = fx32_to_f32(sim.buildings.pos[i].z);
        bi.rally_x        = fx32_to_f32(sim.buildings.rally_point_xz[i].x);
        bi.rally_z        = fx32_to_f32(sim.buildings.rally_point_xz[i].z);
        const u16 tot     = sim.buildings.build_total_ticks[i];
        bi.progress       = (sim.buildings.completed[i] != 0u || tot == 0u)
                          ? 1.0f
                          : std::clamp(static_cast<float>(sim.buildings.build_progress_ticks[i]) / static_cast<float>(tot), 0.0f, 1.0f);
        bi.train_queue_count = sim.buildings.train_queue_count[i];
        bi.train_arch        = (bi.train_queue_count > 0u) ? static_cast<u8>(sim.buildings.train_queue[i][0]) : 0u;
        if (bi.train_queue_count > 0u) {
            const u16 t_tot = get_unit_train_spec(sim.buildings.train_queue[i][0]).train_ticks;
            const u16 t_rem = sim.buildings.train_ticks_left[i];
            bi.train_progress = (t_tot > 0u && t_rem <= t_tot)
                              ? std::clamp(1.0f - static_cast<float>(t_rem) / static_cast<float>(t_tot), 0.0f, 1.0f)
                              : 0.0f;
        } else {
            bi.train_progress = 0.0f;
        }
        bi.hp             = static_cast<u16>(std::clamp(sim.buildings.hp[i], 0, 65535));
        bi.max_hp         = static_cast<u16>(std::clamp(sim.buildings.max_hp[i], 0, 65535));
        bi.player_id      = sim.buildings.player_id[i];
        bi.type_id        = static_cast<u8>(sim.buildings.type_id[i]);
        bi.garrison_count = sim.buildings.garrison_count[i];
        bi.completed      = sim.buildings.completed[i];
        bi.pad_b          = 0u;
    }
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        const PlayerEconState& pe = sim.players[pid];
        for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
            dst.player_resources[pid][r] = pe.stockpile.milli[r] / ECON_MILLI_UNIT;
            dst.player_income_pm[pid][r] = pe.income_per_min.milli[r] / ECON_MILLI_UNIT;
        }
        dst.player_pop_used[pid]        = pe.population_used;
        dst.player_pop_cap[pid]         = pe.population_cap;
        dst.player_territory_cells[pid] = pe.territory_cells;
        dst.player_age[pid]               = pe.current_age;
        dst.player_tech_mask[pid]         = sim.techs[pid].unlocked_mask;
        dst.player_alive[pid]             = pe.alive;
        dst.player_government[pid]        = pe.government_type;
        dst.player_nation[pid]            = pe.nation_id;
        dst.player_town_alarm[pid]        = pe.town_alarm_active;
        dst.player_wonders[pid]           = pe.wonder_count;
        dst.player_rare_mask[pid]         = pe.rare_res_mask;
        dst.player_future_mask[pid]       = pe.future_tech_mask;
        dst.player_score[pid]             = pe.score_total;
        dst.player_under_attack_tick[pid] = pe.under_attack_tick;
        dst.player_under_attack_x[pid]    = pe.under_attack_x;
        dst.player_under_attack_z[pid]    = pe.under_attack_z;
        dst.diplomacy_row[pid]            = sim.strategic.diplomacy_row[pid];
        dst.player_idle_citizens[pid]     = 0u;
        for (u32 m = 0u; m < 4u; ++m) dst.player_market_price[pid][m] = pe.market_price[m];
    }
    dst.victory_reason            = sim.strategic.victory_reason;
    dst.wonder_victory_player     = sim.strategic.wonder_victory_player;
    dst.wonder_countdown_ticks    = sim.strategic.wonder_countdown_ticks;
    dst.territory_leader          = sim.strategic.territory_leader;
    dst.territory_countdown_ticks = sim.strategic.territory_countdown_ticks;
    for (u32 d = 0u; d < es.active_count; ++d) {
        if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
        if (es.archetype_id[d] == ARCHETYPE_CITIZEN &&
            es.current_order[d] == static_cast<u8>(OrderType::Idle) &&
            (es.flags[d] & (EntityFlags::Garrisoned | EntityFlags::Gathering)) == 0u &&
            es.player_id[d] < MAX_PLAYERS) {
            dst.player_idle_citizens[es.player_id[d]]++;
        }
    }

    // Transfer pending events into the published snapshot and reset pending ring
    dst.events.count   = pending_events_.count;
    dst.events.dropped = pending_events_.dropped;
    if (pending_events_.count > 0u) {
        std::memcpy(dst.events.events, pending_events_.events,
                    static_cast<usize>(pending_events_.count) * sizeof(SimEvent));
    }
    pending_events_.clear();

    // Atomic release publish: render thread now sees complete back buffer as front
    front_idx_.store(back_idx, std::memory_order_release);
    publish_count_.fetch_add(1u, std::memory_order_release);
}

Result<void> SimBridge::submit_command(SimWorld& world, const SimCommand& cmd) noexcept {
    if (cmd.player_id > GAIA_PLAYER_ID) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    return world.command_bus().enqueue(cmd);
}

u32 SimBridge::translate_events_to_vfx(
    const SimEventRing& ring,
    render::ParticleSpawn* out_spawns,
    u32 max_out) noexcept
{
    if (!out_spawns || max_out == 0u) return 0u;

    u32 written = 0u;
    const u32 n = (ring.count <= BRIDGE_MAX_EVENTS) ? ring.count : BRIDGE_MAX_EVENTS;

    for (u32 i = 0u; i < n && written < max_out; ++i) {
        const SimEvent& ev = ring.events[i];
        const float mag = (ev.magnitude > 0.1f) ? ev.magnitude : 1.0f;

        switch (ev.type) {
            case SimEventType::Explosion: {
                // Bright additive fireburst core
                out_spawns[written++] = render::make_particle_spawn(
                    ev.pos[0], ev.pos[1] + 0.5f, ev.pos[2],
                    0.0f, 3.0f, 0.0f,
                    0.65f,
                    4.0f * mag, 1.4f * mag, 0.25f * mag, 1.0f,
                    1.2f * mag, 4.0f * mag,
                    -2.0f, 1u, 1u, 0u);
                // Trailing dark smoke plume if room
                if (written < max_out) {
                    out_spawns[written++] = render::make_particle_spawn(
                        ev.pos[0], ev.pos[1] + 1.0f, ev.pos[2],
                        0.0f, 2.2f, 0.0f,
                        1.8f,
                        0.22f, 0.20f, 0.18f, 0.85f,
                        1.5f * mag, 5.5f * mag,
                        0.4f, 0u, 0u, 0u);
                }
                break;
            }
            case SimEventType::WeaponFired: {
                // Muzzle flash (additive)
                out_spawns[written++] = render::make_particle_spawn(
                    ev.pos[0], ev.pos[1], ev.pos[2],
                    0.0f, 0.4f, 0.0f,
                    0.18f,
                    3.2f, 2.1f, 0.6f, 1.0f,
                    0.5f * mag, 1.2f * mag,
                    0.0f, 2u, 1u, 1u);
                break;
            }
            case SimEventType::HitImpact: {
                // Spark burst (additive)
                out_spawns[written++] = render::make_particle_spawn(
                    ev.pos[0], ev.pos[1], ev.pos[2],
                    0.0f, 4.5f, 0.0f,
                    0.35f,
                    3.5f, 2.5f, 0.9f, 1.0f,
                    0.4f * mag, 0.9f * mag,
                    -9.8f, 3u, 1u, 0u);
                break;
            }
            case SimEventType::None:
            case SimEventType::UnitSpawned:
            case SimEventType::UnitDestroyed:
            case SimEventType::OrderAck:
            case SimEventType::CraterCreated:
            case SimEventType::AgeAdvanced:
            case SimEventType::AlertUnderAttack:
            case SimEventType::TownAlarm:
            case SimEventType::WonderBuilt:
            case SimEventType::DiplomacyChanged:
            case SimEventType::SpyAction:
                break;
        }
    }

    return written;
}


u32 SimBridge::emit_projectile_tracers(
    const RenderSnapshot& snap,
    render::ParticleSpawn* out_spawns,
    u32 max_out) noexcept
{
    if (!out_spawns || max_out == 0u) return 0u;
    u32 written = 0u;
    const u32 n = (snap.projectile_count <= BRIDGE_MAX_PROJECTILES) ? snap.projectile_count : BRIDGE_MAX_PROJECTILES;

    for (u32 i = 0u; i < n && written < max_out; ++i) {
        const RenderProjectile& rp = snap.projectiles[i];
        const auto kind = static_cast<ProjectileKind>(rp.kind);
        float r = 3.5f, g = 2.4f, b = 0.7f, sz = 0.6f, life = 0.14f;
        if (kind == ProjectileKind::NuclearIcbm) {
            r = 6.0f; g = 3.0f; b = 0.8f; sz = 3.5f; life = 0.45f;
        } else if (kind == ProjectileKind::Artillery || kind == ProjectileKind::CruiseMissile) {
            r = 4.2f; g = 1.8f; b = 0.4f; sz = 1.4f; life = 0.25f;
        } else if (kind == ProjectileKind::Atgm || kind == ProjectileKind::TankShell) {
            r = 4.0f; g = 2.6f; b = 0.6f; sz = 0.9f; life = 0.16f;
        } else if (kind == ProjectileKind::LaserBeam) {
            r = 0.6f; g = 3.5f; b = 5.0f; sz = 0.7f; life = 0.12f;
        }

        out_spawns[written++] = render::make_particle_spawn(
            rp.pos_curr[0], rp.pos_curr[1], rp.pos_curr[2],
            0.0f, 0.3f, 0.0f,
            life,
            r, g, b, 1.0f,
            sz, sz * 0.4f,
            0.0f, 2u, 1u, 1u);
    }
    return written;
}

} // namespace ron::bridge
