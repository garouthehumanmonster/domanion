// DOMINION 2026 — Automated Playtest Smoke Driver Implementation (Phase 4 / P4.4)

#include "app/smoke_driver.hpp"
#include "app/dev_tools.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace ron::app {

namespace {

void step_sim_ticks(SmokeDriverContext& ctx, u32 ticks) {
    MatchTickConfig cfg{};
    cfg.ruleset = MatchRuleset::Full_RoN2026;
    cfg.active_players = ctx.active_players;
    cfg.enable_ai = true;
    MatchTickOutput out{};
    for (u32 t = 0u; t < ticks; ++t) {
        ctx.world.step_match_tick(ctx.job_sys, cfg, out);
        if (t + 4u >= ticks) {
            for (u32 ei = 0u; ei < out.combat_stats.event_count; ++ei) {
                const CombatEventRecord& ce = out.combat_stats.events[ei];
                const float ex = bridge::fx32_to_f32(ce.pos.x);
                const float ey = bridge::fx32_to_f32(ce.pos.y);
                const float ez = bridge::fx32_to_f32(ce.pos.z);
                bridge::SimEvent sev{};
                sev.tick = ctx.world.state().current_tick;
                sev.pos[0] = ex;
                sev.pos[1] = ctx.sampler.height_m(ex, ez) + ey + 1.0f;
                sev.pos[2] = ez;
                sev.magnitude = std::clamp(static_cast<float>(ce.magnitude_m) * 0.25f, 0.75f, 6.0f);
                sev.player_id = ce.player_id;
                sev.type = (ce.kind == 0u) ? bridge::SimEventType::WeaponFired
                         : (ce.kind == 2u) ? bridge::SimEventType::Explosion
                                           : bridge::SimEventType::HitImpact;
                ctx.sim_bridge.emit_event(sev);
            }
        }
    }
    ctx.sim_bridge.extract_and_publish(ctx.world.state(), &ctx.hud.selection(), ctx.world.compute_state_hash());
}

void capture_ppm(SmokeDriverState& st, render::GlContext& gl_ctx, const char* filename) {
    std::error_code ec;
    std::filesystem::create_directories(st.out_dir, ec);
    const std::string full = st.out_dir + "/" + filename;
    (void)gl_ctx.capture_backbuffer_ppm(full.c_str());
}

bool check_no_nan(const bridge::RenderSnapshot& snap, const render::CameraRts& cam) {
    if (!std::isfinite(cam.x) || !std::isfinite(cam.z) || !std::isfinite(cam.dist)) return false;
    for (u32 i = 0u; i < snap.entity_count; ++i) {
        const auto& e = snap.entities[i];
        if (!std::isfinite(e.pos_curr[0]) || !std::isfinite(e.pos_curr[1]) || !std::isfinite(e.pos_curr[2])) {
            return false;
        }
    }
    return true;
}

i64 total_unit_hp_proxy(const bridge::RenderSnapshot& snap) {
    i64 sum = 0;
    for (u32 i = 0u; i < snap.entity_count; ++i) {
        if (snap.entities[i].model() < 100u) {
            sum += static_cast<i64>(snap.entities[i].hp * 1000.0f);
        }
    }
    return sum;
}

} // namespace

void smoke_driver_init(SmokeDriverState& st, const std::string& out_dir, float p0_x, float p0_z) {
    st = SmokeDriverState{};
    st.enabled = !out_dir.empty();
    st.out_dir = out_dir;
    st.battle_x = p0_x + 90.0f;
    st.battle_z = p0_z + 20.0f;
    st.wait_frames = 4;
    if (st.enabled) {
        std::error_code ec;
        std::filesystem::create_directories(st.out_dir, ec);
    }
}

bool smoke_driver_tick(SmokeDriverState& st, SmokeDriverContext& ctx) {
    if (!st.enabled || st.finished) return false;
    if (st.wait_frames > 0) {
        st.wait_frames--;
        return false;
    }

    const auto& snap = ctx.sim_bridge.front();
    if (!check_no_nan(snap, ctx.cam)) st.chk_no_nan = false;

    switch (st.step_idx) {
        case 0: {
            capture_ppm(st, ctx.gl_ctx, "01_opening.ppm");
            st.report += "[01_opening] captured\n";
            // Setup checkpoint 1: select City Center & queue TrainCitizen + City State tech
            st.initial_food = snap.player_resources[0][0];
            for (u32 b = 0u; b < snap.building_count; ++b) {
                if (snap.buildings[b].player_id == 0u && snap.buildings[b].type_id == static_cast<u8>(BuildingType::CityCenter)) {
                    ctx.hud.selection().clear();
                    ctx.hud.selection().add(snap.buildings[b].mirror_handle);
                    (void)ctx.hud.issue_train(ctx.world, 0u, ARCHETYPE_CITIZEN);
                    break;
                }
            }
            step_sim_ticks(ctx, 8u);
            st.wait_frames = 2;
            break;
        }
        case 1: {
            capture_ppm(st, ctx.gl_ctx, "02_select_train.ppm");
            const i64 food_now = ctx.sim_bridge.front().player_resources[0][0];
            bool has_q = false;
            for (u32 b = 0u; b < ctx.sim_bridge.front().building_count; ++b) {
                if (ctx.sim_bridge.front().buildings[b].player_id == 0u &&
                    ctx.sim_bridge.front().buildings[b].train_queue_count > 0u) {
                    has_q = true;
                    break;
                }
            }
            st.chk_train = has_q || (food_now < st.initial_food);
            st.report += st.chk_train ? "[02_select_train] PASS\n" : "[02_select_train] FAIL (no queue/spend)\n";

            // Setup checkpoint 2: move first player mobile unit 24m east
            for (u32 i = 0u; i < snap.entity_count; ++i) {
                if (snap.entities[i].owner() == 0u && snap.entities[i].model() < 100u) {
                    st.sample_unit_idx = i;
                    st.sample_unit_x0 = snap.entities[i].pos_curr[0];
                    st.sample_unit_z0 = snap.entities[i].pos_curr[2];
                    ctx.hud.selection().clear();
                    ctx.hud.selection().add(snap.entity_handles[i]);
                    SimCommand mv{};
                    mv.execute_tick = ctx.world.state().current_tick + 1u;
                    mv.player_id = 0u;
                    mv.type = CommandType::Move;
                    mv.subject = snap.entity_handles[i];
                    mv.target_xz = Vec2fx{
                        fx32::from_int(static_cast<i32>(st.sample_unit_x0 + 24.0f)),
                        fx32::from_int(static_cast<i32>(st.sample_unit_z0))
                    };
                    (void)ctx.world.command_bus().enqueue(mv);
                    break;
                }
            }
            step_sim_ticks(ctx, 40u);
            st.wait_frames = 2;
            break;
        }
        case 2: {
            capture_ppm(st, ctx.gl_ctx, "03_move_gather.ppm");
            if (st.sample_unit_idx < snap.entity_count) {
                const float dx = snap.entities[st.sample_unit_idx].pos_curr[0] - st.sample_unit_x0;
                const float dz = snap.entities[st.sample_unit_idx].pos_curr[2] - st.sample_unit_z0;
                st.chk_move = (dx * dx + dz * dz > 1.0f);
            }
            st.report += st.chk_move ? "[03_move_gather] PASS\n" : "[03_move_gather] FAIL (unit did not move)\n";
            ctx.ui_state.open_modal(OverlayModal::Tech);
            st.wait_frames = 2;
            break;
        }
        case 3:
            capture_ppm(st, ctx.gl_ctx, "04_modal_tech.ppm");
            ctx.ui_state.open_screen(ScreenState::CtwMap);
            st.wait_frames = 2;
            break;
        case 4:
            capture_ppm(st, ctx.gl_ctx, "04_modal_ctw.ppm");
            ctx.ui_state.open_modal(OverlayModal::Lobby);
            st.wait_frames = 2;
            break;
        case 5:
            capture_ppm(st, ctx.gl_ctx, "04_modal_lobby.ppm");
            ctx.ui_state.open_modal(OverlayModal::Pause);
            st.wait_frames = 2;
            break;
        case 6: {
            capture_ppm(st, ctx.gl_ctx, "04_modal_pause.ppm");
            ctx.ui_state.open_screen(ScreenState::InMatch);
            (void)spawn_skirmish_20v20_scenario(ctx.world, ctx.sim_bridge, ctx.hud, st.battle_x, st.battle_z);
            render::camera_init(ctx.cam, st.battle_x, st.battle_z, 0.42f, 92.0f);
            render::camera_snap(ctx.cam, &ctx.sampler);
            st.initial_hp_sum = total_unit_hp_proxy(ctx.sim_bridge.front());
            st.initial_ent_count = ctx.sim_bridge.front().entity_count;
            step_sim_ticks(ctx, 80u);
            {
                const auto& csnap = ctx.sim_bridge.front();
                ctx.hud.selection().clear();
                for (u32 i = 0u; i < csnap.entity_count && ctx.hud.selection().count < 8u; ++i) {
                    if (csnap.entities[i].owner() != 0u) continue;
                    const u32 arch = csnap.entities[i].model();
                    if (arch == ARCHETYPE_CITIZEN || arch >= ARCHETYPE_COUNT) continue;
                    if ((csnap.entities[i].flags() & render::FLAG_NEUTRAL_PROP) != 0u) continue;
                    ctx.hud.selection().add(csnap.entity_handles[i]);
                }
            }
            st.wait_frames = 2;
            break;
        }
        case 7: {
            capture_ppm(st, ctx.gl_ctx, "05_skirmish_combat.ppm");
            const i64 hp_now = total_unit_hp_proxy(ctx.sim_bridge.front());
            const u32 ent_now = ctx.sim_bridge.front().entity_count;
            st.chk_combat = (hp_now < st.initial_hp_sum) || (ent_now < st.initial_ent_count);
            st.report += st.chk_combat ? "[05_skirmish_combat] PASS\n" : "[05_skirmish_combat] FAIL (no combat delta)\n";
            st.report += st.chk_no_nan ? "[nan_check] PASS\n" : "[nan_check] FAIL\n";
            st.all_passed = st.chk_train && st.chk_move && st.chk_combat && st.chk_no_nan;
            const std::string rp = st.out_dir + "/smoke_report.txt";
            FILE* f = std::fopen(rp.c_str(), "wb");
            if (f) {
                std::fprintf(f, "DOMINION 2026 SMOKE PLAYTEST\nRESULT: %s\n%s",
                             st.all_passed ? "PASS" : "FAIL", st.report.c_str());
                std::fclose(f);
            }
            st.finished = true;
            return true;
        }
        default:
            st.finished = true;
            return true;
    }
    st.step_idx++;
    return false;
}

} // namespace ron::app
