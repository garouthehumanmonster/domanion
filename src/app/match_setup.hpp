#pragma once
// DOMINION 2026 — Match Setup, Terrain Math & World Props (Ticket T0.5 / VS-04)
// GLAD/SDL3-free terrain picking/projection, surface grid rasterization, world props, and skirmish bootstrap.

#include "core/arena.hpp"
#include "core/job_system.hpp"
#include "core/types.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/sim_bridge.hpp"
#include "render/height_sampler.hpp"
#include "render/rmath.hpp"
#include "render/territory_map.hpp"
#include "sim/sim_world.hpp"

#include <span>
#include <vector>

namespace ron::app {

struct WorldProp {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
    float scale{1.0f};
    float yaw{0.0f};
    u32   model_id{54u};
};

[[nodiscard]] bool raycast_terrain(
    const render::Mat4& inv_vp,
    const render::Vec3& eye,
    const render::HeightSampler& sampler,
    float mouse_x, float mouse_y,
    int win_w, int win_h,
    float& out_x, float& out_z) noexcept;

[[nodiscard]] bool project_world_to_screen(
    const render::Mat4& vp, float wx, float wy, float wz,
    int win_w, int win_h, float& out_sx, float& out_sy) noexcept;

[[nodiscard]] float sample_building_ground_y(
    const render::HeightSampler& sampler,
    float wx, float wz, float half_r, float plinth_sink) noexcept;

void populate_world_props(
    std::vector<WorldProp>& out_props,
    const render::HeightSampler& sampler,
    u64 seed,
    const Vec2fx* capitals,
    int active_players);

void rasterize_surface_grid(
    const render::HeightSampler& sampler,
    std::vector<u8>& out_grid);

[[nodiscard]] bool setup_skirmish_match(
    SimWorld& world,
    bridge::SimBridge& sim_bridge,
    bridge::RtsHudController& hud,
    JobSystem& job_sys,
    MemoryArena& match_arena,
    const render::HeightSampler& sampler,
    std::span<const render::Site> land_sites,
    std::span<const u8> surface_grid,
    const db::GameDb* game_db,
    u64 seed,
    int player_nation,
    std::vector<WorldProp>& out_world_props,
    int& out_active_players,
    float& out_p0_x,
    float& out_p0_z);

} // namespace ron::app
