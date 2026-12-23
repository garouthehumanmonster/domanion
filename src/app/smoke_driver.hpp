#pragma once
// DOMINION 2026 — Automated Playtest Smoke Driver (Phase 4 / P4.4)
// Steps real SimWorld + HUD selection/train/move/modal/20v20 combat checkpoints
// and dumps verified backbuffer PPM frames + smoke_report.txt.

#include "app/app_state.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/sim_bridge.hpp"
#include "core/job_system.hpp"
#include "render/camera_rts.hpp"
#include "render/gl_context.hpp"
#include "render/height_sampler.hpp"
#include "sim/sim_world.hpp"

#include <string>

namespace ron::app {

struct SmokeDriverState {
    bool        enabled = false;
    bool        finished = false;
    bool        all_passed = true;
    int         step_idx = 0;
    int         wait_frames = 0;
    float       battle_x = 1490.0f;
    float       battle_z = 2068.0f;
    float       sample_unit_x0 = 0.0f;
    float       sample_unit_z0 = 0.0f;
    u32         sample_unit_idx = 0xFFFFFFFFu;
    i64         initial_food = 0;
    i64         initial_hp_sum = 0;
    u32         initial_ent_count = 0;
    bool        chk_train = false;
    bool        chk_move = false;
    bool        chk_combat = false;
    bool        chk_no_nan = true;
    std::string out_dir;
    std::string report;
};

struct SmokeDriverContext {
    SimWorld&                 world;
    JobSystem&                job_sys;
    bridge::SimBridge&        sim_bridge;
    bridge::RtsHudController& hud;
    AppUiState&               ui_state;
    render::CameraRts&        cam;
    const render::HeightSampler& sampler;
    render::GlContext&        gl_ctx;
    bool&                     debug_overlay_enabled;
    u8                        active_players;
    float                     p0_x;
    float                     p0_z;
};

void smoke_driver_init(SmokeDriverState& st, const std::string& out_dir, float p0_x, float p0_z);
bool smoke_driver_tick(SmokeDriverState& st, SmokeDriverContext& ctx);

} // namespace ron::app
