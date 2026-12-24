// DOMINION 2026 — Fixed 20 Hz Simulation Session Driver Implementation (Ticket T0.6 / VS-05)

#include "app/sim_session.hpp"

#include <algorithm>

namespace ron::app {

SimFrameOutput step_simulation_frame(
    SimWorld& world,
    JobSystem& job_sys,
    bridge::SimBridge& sim_bridge,
    bridge::RtsHudController& hud,
    bridge::SfxMixer64& sfx_mixer,
    const render::HeightSampler& sampler,
    HudToast& toast,
    u32 sim_steps,
    u8 active_players,
    float cam_x,
    float cam_z,
    bool record_replay,
    std::vector<std::pair<u32, u64>>& replay_checkpoints)
{
    using render::Vec4;
    SimFrameOutput out{};
    if (sim_steps == 0u) return out;

    MatchTickConfig tick_cfg{};
    tick_cfg.ruleset = MatchRuleset::Full_RoN2026;
    tick_cfg.active_players = active_players;
    tick_cfg.enable_ai = true;
    MatchTickOutput tick_out{};
    for (u32 st = 0u; st < sim_steps; ++st) {
        world.step_match_tick(job_sys, tick_cfg, tick_out);
        if (record_replay && (world.state().current_tick % 100u) == 0u) {
            replay_checkpoints.emplace_back(world.state().current_tick, world.compute_state_hash());
        }
    }

    if (tick_out.captured_city_count > 0u) {
        if (tick_out.last_city_new_owner == 0u) {
            toast.show("CITY CAPTURED! TERRITORY EXPANDED!", Vec4{0.35f, 1.0f, 0.45f, 1.0f}, 3.5f);
        } else if (tick_out.last_city_old_owner == 0u) {
            toast.show("CITY LOST TO ENEMY FORCES!", Vec4{1.0f, 0.28f, 0.22f, 1.0f}, 3.5f);
        }
    }
    if (tick_out.caravans_spawned > 0u) {
        toast.show("TRADE CARAVAN DEPLOYED (+WEALTH & FOOD PER TRIP)", Vec4{0.98f, 0.84f, 0.30f, 1.0f}, 2.8f);
    }
    if (tick_out.ruins_claimed > 0u) {
        toast.show("ANCIENT RUINS CLAIMED! +150 KNOW +150 WLTH", Vec4{0.98f, 0.85f, 0.25f, 1.0f}, 3.2f);
    }

    const CombatTickStats& cstats = tick_out.combat_stats;
    for (u32 ei = 0u; ei < cstats.event_count; ++ei) {
        const CombatEventRecord& ce = cstats.events[ei];
        const float ex = bridge::fx32_to_f32(ce.pos.x);
        const float ey = bridge::fx32_to_f32(ce.pos.y);
        const float ez = bridge::fx32_to_f32(ce.pos.z);
        const float ground_y = sampler.height_m(ex, ez);

        bridge::SimEvent sev{};
        sev.tick = world.state().current_tick;
        sev.pos[0] = ex;
        sev.pos[1] = ground_y + ey + 1.0f;
        sev.pos[2] = ez;
        sev.magnitude = std::clamp(static_cast<float>(ce.magnitude_m) * 0.25f, 0.75f, 6.0f);
        sev.player_id = ce.player_id;
        if (ce.kind == 0u) {
            sev.type = bridge::SimEventType::WeaponFired;
        } else if (ce.kind == 2u) {
            sev.type = bridge::SimEventType::Explosion;
            const float radius = std::clamp(static_cast<float>(ce.magnitude_m), 4.0f, 45.0f);
            const float depth  = std::clamp(radius * 0.12f, 0.4f, 4.5f);
            if (out.crater_count < SimFrameOutput::MAX_CRATERS) {
                out.craters[out.crater_count++] = PendingCrater{ ex, ez, radius, depth };
            }
            bridge::SimEvent cev = sev;
            cev.type = bridge::SimEventType::CraterCreated;
            sim_bridge.emit_event(cev);
        } else {
            sev.type = bridge::SimEventType::HitImpact;
        }
        sim_bridge.emit_event(sev);
    }

    sim_bridge.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
    const auto& ev_ring = sim_bridge.front().events;
    sfx_mixer.consume_events(ev_ring, cam_x, cam_z);
    const u32 ev_cnt = std::min(ev_ring.count, bridge::BRIDGE_MAX_EVENTS);
    for (u32 i = 0u; i < ev_cnt; ++i) {
        const bridge::SimEvent& ev = ev_ring.events[i];
        if (ev.type != bridge::SimEventType::Explosion) continue;
        const float dx = ev.pos[0] - cam_x, dz = ev.pos[2] - cam_z;
        if (ev.magnitude >= 5.0f) out.pending_shake = 3u;
        else if ((dx * dx + dz * dz) <= 320.0f * 320.0f && out.pending_shake < 1u) out.pending_shake = 1u;
    }
    out.published = true;
    return out;
}

} // namespace ron::app
