#pragma once
// DOMINION 2026 — Inner-Loop Dev Tools (Ticket T1.1 / VS-10)
// Zero-dependency shader hot-reload (via existing ShaderLibrary::reload_all),
// --scenario skirmish_20v20 instant battle spawner, and projected 2D DebugOverlay.

#include "bridge/hud_audio.hpp"
#include "bridge/sim_bridge.hpp"
#include "render/height_sampler.hpp"
#include "render/hud_renderer.hpp"
#include "render/rmath.hpp"
#include "render/shader_library.hpp"
#include "sim/sim_world.hpp"

#include <cstdint>
#include <string>

namespace ron::app {

struct ShaderHotReloader {
    std::string shaders_dir;
    std::uint64_t last_stamp{0u};
    float poll_accum_s{0.0f};
    u32 reload_count{0u};
    bool last_ok{true};

    void init(const std::string& dir);
    bool poll_and_reload(float dt_s, render::ShaderLibrary& lib, bool force, std::string& out_log);
};

// Spawns a deterministic 20v20 Ancient/Classical clash near (center_x, center_z)
// and issues immediate attack-move orders so combat starts within seconds.
bool spawn_skirmish_20v20_scenario(
    SimWorld& world,
    bridge::SimBridge& sim_bridge,
    const bridge::RtsHudController& hud,
    float center_x,
    float center_z);

struct DebugOverlayContext {
    const bridge::RenderSnapshot& snap;
    const bridge::RtsHudController& hud;
    const render::HeightSampler& sampler;
    const render::Mat4& vp;
    int win_w{1280};
    int win_h{720};
    float frame_dt_s{0.016f};
    u32 shader_reloads{0u};
    bool last_shader_ok{true};
    bool scenario_active{false};
};

void draw_debug_overlay(render::HudRenderer& hud_gfx, const DebugOverlayContext& ctx);

} // namespace ron::app
