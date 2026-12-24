#pragma once
// DOMINION 2026 — Fixed 20 Hz Simulation Session Driver (Ticket T0.6 / VS-05)
// GLAD/SDL3-free simulation step driver: advances SimWorld, records replay checkpoints,
// translates CombatEventRecords into SimEvents + crater requests, publishes RenderSnapshot,
// and feeds the procedural audio mixer.

#include "app/hud_catalog.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/sim_bridge.hpp"
#include "core/job_system.hpp"
#include "render/height_sampler.hpp"
#include "sim/sim_world.hpp"

#include <utility>
#include <vector>

namespace ron::app {

struct PendingCrater {
    float x{0.0f};
    float z{0.0f};
    float radius{4.0f};
    float depth{0.5f};
};

struct SimFrameOutput {
    static constexpr u32 MAX_CRATERS = 32u;
    PendingCrater craters[MAX_CRATERS]{};
    u32           crater_count{0u};
    u8            pending_shake{0u}; // 0=none, 1=ArtilleryImpact, 3=Nuke
    bool          published{false};
};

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
    std::vector<std::pair<u32, u64>>& replay_checkpoints);

} // namespace ron::app
