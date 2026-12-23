// DOMINION 2026 — Inner-Loop Dev Tools Implementation (Ticket T1.1 / VS-10)

#include "app/dev_tools.hpp"
#include "app/hud_catalog.hpp"
#include "app/match_setup.hpp"
#include "app/ui_modal_draw.hpp"
#include "core/assert_log.hpp"
#include "render/shader_preproc.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace ron::app {

namespace fs = std::filesystem;
using render::HudRenderer;
using render::Vec4;

namespace {

std::uint64_t hash_shader_dir_mtimes(const std::string& dir) {
    std::uint64_t h = 14695981039346656037ull;
    std::error_code ec;
    if (!fs::exists(dir, ec)) return h;
    for (const auto& entry : fs::recursive_directory_iterator(dir, ec)) {
        if (ec || !entry.is_regular_file(ec)) continue;
        const auto ext = entry.path().extension().string();
        if (ext != ".glsl" && ext != ".vert" && ext != ".frag" && ext != ".comp") continue;
        const auto ftime = entry.last_write_time(ec);
        if (ec) continue;
        const auto ticks = static_cast<std::uint64_t>(ftime.time_since_epoch().count());
        h ^= ticks;
        h *= 1099511628211ull;
    }
    return h;
}

} // namespace

void ShaderHotReloader::init(const std::string& dir) {
    shaders_dir = dir;
    last_stamp = hash_shader_dir_mtimes(dir);
    poll_accum_s = 0.0f;
    reload_count = 0u;
    last_ok = true;
}

bool ShaderHotReloader::poll_and_reload(float dt_s, render::ShaderLibrary& lib, bool force, std::string& out_log) {
    if (shaders_dir.empty()) return false;
    poll_accum_s += dt_s;
    if (!force && poll_accum_s < 0.5f) return false;
    poll_accum_s = 0.0f;

    const std::uint64_t stamp = hash_shader_dir_mtimes(shaders_dir);
    if (!force && stamp == last_stamp) return false;
    last_stamp = stamp;

    out_log.clear();
    last_ok = lib.reload_all(render::disk_file_reader, const_cast<char*>(shaders_dir.c_str()), out_log);
    if (last_ok) {
        reload_count++;
        RON_LOG_INFO("Shader hot-reload succeeded (#%u)", reload_count);
    } else {
        RON_LOG_WARN("Shader hot-reload failed (keeping previous programs):\n%s", out_log.c_str());
    }
    return true;
}

bool spawn_skirmish_20v20_scenario(
    SimWorld& world,
    bridge::SimBridge& sim_bridge,
    const bridge::RtsHudController& hud,
    float center_x,
    float center_z)
{
    static constexpr u16 K_SQUAD[20] = {
        0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,      // 8 heavy infantry
        3u, 3u, 3u, 3u,                      // 4 light infantry / archers
        1u, 1u, 1u, 1u,                      // 4 cavalry
        2u, 2u,                              // 2 siege / artillery
        ARCHETYPE_GENERAL,                   // 1 general
        ARCHETYPE_SUPPLY_WAGON               // 1 supply wagon
    };

    auto& es = world.entities();
    const fx32 half_sep = fx32::from_int(42);
    const fx32 cx = fx32::from_int(static_cast<i32>(std::clamp(center_x, 160.0f, 3930.0f)));
    const fx32 cz = fx32::from_int(static_cast<i32>(std::clamp(center_z, 160.0f, 3930.0f)));

    for (u8 pid = 0u; pid < 2u; ++pid) {
        const i32 side = (pid == 0u) ? -1 : 1;
        const fx32 base_x = fx32::from_raw(cx.raw + side * half_sep.raw);
        for (u32 i = 0u; i < 20u; ++i) {
            const u16 arch = K_SQUAD[i];
            const UnitTrainSpec& us = get_unit_train_spec(arch);
            const i32 row = static_cast<i32>(i / 5u) - 2;
            const i32 col = static_cast<i32>(i % 5u) - 2;
            SpawnParams sp{};
            sp.archetype_id  = arch;
            sp.player_id     = pid;
            sp.domain        = us.domain;
            sp.pos           = Vec3fx{
                fx32::from_raw(base_x.raw + side * row * fx32::from_int(4).raw),
                fx32::zero(),
                fx32::from_raw(cz.raw + col * fx32::from_int(4).raw)
            };
            sp.move_speed    = us.move_speed;
            sp.radius        = us.radius_m;
            sp.max_hp        = us.max_hp;
            sp.max_capacitor = us.max_capacitor;
            const Result<EntityHandle> res = es.spawn(sp);
            if (!res.is_ok()) continue;

            SimCommand cmd{};
            cmd.execute_tick = world.state().current_tick + 1u;
            cmd.player_id    = pid;
            cmd.type         = CommandType::AttackMove;
            cmd.subject      = res.value;
            cmd.target_xz    = Vec2fx{cx, fx32::from_raw(cz.raw + col * fx32::from_int(2).raw)};
            (void)world.command_bus().enqueue(cmd);
        }
    }

    sim_bridge.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
    return true;
}

void draw_debug_overlay(HudRenderer& hud_gfx, const DebugOverlayContext& ctx) {
    const float ms = ctx.frame_dt_s * 1000.0f;
    const float fps = (ctx.frame_dt_s > 0.0001f) ? (1.0f / ctx.frame_dt_s) : 0.0f;

    // Compact top-left telemetry strip below main top bar
    const float px = 12.0f;
    const float py = TOP_BAR_HEIGHT + 124.0f;
    const float pw = 356.0f;
    const float ph = 52.0f;
    draw_aoe_panel(hud_gfx, px, py, pw, ph, ui_theme::CYAN, Vec4{0.03f, 0.05f, 0.09f, 0.90f});

    char l1[96]{};
    std::snprintf(l1, sizeof(l1), "DEV  %.0f FPS (%.1f ms)  T:%u  ENT:%u  SHD:%u%s",
                  fps, ms, ctx.snap.tick, ctx.snap.entity_count, ctx.shader_reloads,
                  ctx.last_shader_ok ? "" : " ERR");
    draw_text_shadow(hud_gfx, px + 8.0f, py + 8.0f, 0.95f, ui_theme::CYAN, l1);
    draw_text_shadow(hud_gfx, px + 8.0f, py + 28.0f, 0.88f, ui_theme::TEXT_SEC,
                     ctx.scenario_active ? "F1 Overlay | Ctrl+Sh+R Shaders | Ctrl+F5 Reset 20v20"
                                         : "F1 Overlay | Ctrl+Sh+R Shaders | Ctrl+F5 Spawn 20v20");

    // Projected per-unit debug rings, facing vectors & archetype/HP tags
    u32 drawn = 0u;
    for (u32 i = 0u; i < ctx.snap.entity_count && drawn < 120u; ++i) {
        const auto& inst = ctx.snap.entities[i];
        const u32 arch = inst.model();
        if (arch >= 100u) continue;
        const float wx = inst.pos_curr[0];
        const float wz = inst.pos_curr[2];
        const float wy = ctx.sampler.height_m(wx, wz) + 0.5f;
        float sx = 0.0f, sy = 0.0f;
        if (!project_world_to_screen(ctx.vp, wx, wy, wz, ctx.win_w, ctx.win_h, sx, sy)) continue;
        if (sx < 0.0f || sx > ctx.win_w || sy < TOP_BAR_HEIGHT || sy > ctx.win_h) continue;
        // Clip out minimap (left bottom 256x256), command card (right bottom 340x192) & selection bar
        if (sx <= 272.0f && sy >= static_cast<float>(ctx.win_h) - 272.0f) continue;
        if (sx >= static_cast<float>(ctx.win_w) - 356.0f && sy >= static_cast<float>(ctx.win_h) - 208.0f) continue;
        if (sy >= static_cast<float>(ctx.win_h) - 76.0f) continue;

        const bool friendly = (inst.owner() == 0u);
        const bool is_sel = ctx.hud.selection().contains(ctx.snap.entity_handles[i]);
        const Vec4 col = friendly ? Vec4{0.25f, 0.95f, 0.55f, 0.72f}
                                  : Vec4{1.00f, 0.34f, 0.28f, 0.72f};
        hud_gfx.ring(sx, sy, is_sel ? 16.0f : 11.0f, is_sel ? 9.0f : 6.0f, 1.3f, 0.0f, col);

        // Facing arrow tip (projected 5 m ahead along yaw_curr)
        const float fx = wx + std::sin(inst.yaw_curr) * 5.0f;
        const float fz = wz + std::cos(inst.yaw_curr) * 5.0f;
        float fsx = 0.0f, fsy = 0.0f;
        if (project_world_to_screen(ctx.vp, fx, wy, fz, ctx.win_w, ctx.win_h, fsx, fsy)) {
            hud_gfx.rect(fsx - 2.0f, fsy - 2.0f, 4.0f, 4.0f, Vec4{1.0f, 0.92f, 0.32f, 0.90f});
        }

        if (is_sel || drawn < 32u) {
            char tag[24]{};
            std::snprintf(tag, sizeof(tag), "A%u %u%%", arch, static_cast<unsigned>(std::clamp(inst.hp, 0.0f, 1.0f) * 100.0f));
            draw_text_shadow(hud_gfx, sx - 16.0f, sy - 20.0f, 0.80f, col, tag);
        }
        drawn++;
    }
}

} // namespace ron::app
