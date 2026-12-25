// DOMINION 2026 — SDL3 Input Controller Implementation (Ticket T0.9 / VS-08)

#include "app/input_controller.hpp"
#include "app/match_setup.hpp"
#include "app/ui_modal_input.hpp"
#include "bridge/replay_save.hpp"
#include "core/assert_log.hpp"
#include "render/hud_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ron::app {

using render::CameraInput;
using render::HudRenderer;
using render::Vec3;
using render::Vec4;

namespace {

bool match_slot_scancode(SDL_Scancode sc, bool shift_held, const char* hk) noexcept {
    if (!hk || hk[0] == '\0') return false;
    const bool is_wasd = (sc == SDL_SCANCODE_W || sc == SDL_SCANCODE_A || sc == SDL_SCANCODE_S || sc == SDL_SCANCODE_D);
    if (is_wasd && !shift_held) return false;

    if (std::strcmp(hk, "Sh+B") == 0) return shift_held && sc == SDL_SCANCODE_B;
    if (std::strcmp(hk, "Sh+E") == 0) return shift_held && sc == SDL_SCANCODE_E;
    if (std::strcmp(hk, "Sh+G") == 0) return shift_held && sc == SDL_SCANCODE_G;
    if (std::strcmp(hk, "Sh+H") == 0) return shift_held && sc == SDL_SCANCODE_H;
    if (std::strcmp(hk, "Sh+F") == 0) return shift_held && sc == SDL_SCANCODE_F;
    if (std::strcmp(hk, "Sh+R") == 0) return shift_held && sc == SDL_SCANCODE_R;
    if (std::strcmp(hk, "Sh+Z") == 0) return shift_held && sc == SDL_SCANCODE_Z;
    if (std::strcmp(hk, "Sh+V") == 0) return shift_held && sc == SDL_SCANCODE_V;
    if (std::strcmp(hk, "Tab") == 0)  return sc == SDL_SCANCODE_TAB;
    if (std::strcmp(hk, "F2") == 0)   return sc == SDL_SCANCODE_F2;
    if (std::strcmp(hk, "F4") == 0)   return sc == SDL_SCANCODE_F4;
    if (std::strcmp(hk, "F10") == 0)  return sc == SDL_SCANCODE_F10;
    if (std::strcmp(hk, ".") == 0)    return sc == SDL_SCANCODE_PERIOD;
    if (std::strcmp(hk, "Home") == 0) return sc == SDL_SCANCODE_HOME;

    if (hk[1] == '\0') {
        const char ch = hk[0];
        if (ch >= 'A' && ch <= 'Z') {
            const SDL_Scancode target = static_cast<SDL_Scancode>(SDL_SCANCODE_A + (ch - 'A'));
            if (sc != target) return false;
            return is_wasd ? shift_held : !shift_held;
        }
    }
    return false;
}

void clear_transient_input(InputFrameContext& c, CameraInput& cam_in) noexcept {
    c.lmb_down = false;
    c.mmb_panning = false;
    c.dragging_minimap = false;
    c.rmb_drag_active = false;
    cam_in = CameraInput{};
}

} // namespace

InputFrameResult process_input_frame(InputFrameContext& c) {
    InputFrameResult res{};
    CameraInput& cam_in = res.cam_in;
    bool window_has_focus = true;

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_EVENT_QUIT) {
            res.quit = true;
        } else if (ev.type == SDL_EVENT_WINDOW_FOCUS_LOST || ev.type == SDL_EVENT_WINDOW_MINIMIZED) {
            clear_transient_input(c, cam_in);
            window_has_focus = false;
        } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
            c.mouse_x = ev.motion.x;
            c.mouse_y = ev.motion.y;
            if (c.mmb_panning) {
                const float pan_scale = std::max(0.25f, c.cam.dist * 0.0022f);
                const float sy = std::sin(c.cam.yaw), cy = std::cos(c.cam.yaw);
                c.cam.target_x = std::clamp(c.cam.target_x - (ev.motion.xrel * cy - ev.motion.yrel * sy) * pan_scale, 0.0f, 4095.99f);
                c.cam.target_z = std::clamp(c.cam.target_z - (ev.motion.xrel * sy + ev.motion.yrel * cy) * pan_scale, 0.0f, 4095.99f);
            }
            if (c.dragging_minimap) {
                float mm_wx = 0.0f, mm_wz = 0.0f;
                if (render::minimap_pick(c.mouse_x, c.mouse_y, c.minimap_rect, &mm_wx, &mm_wz)) {
                    c.cam.target_x = mm_wx;
                    c.cam.target_z = mm_wz;
                }
            }
        } else if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
            cam_in.zoom_steps += ev.wheel.y;
        } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            const float mx = ev.button.x;
            const float my = ev.button.y;

            const UiMouseDownContext ui_click_ctx{
                c.ui_state, c.world, c.sim_bridge, c.hud, c.sfx_mixer, c.lobby_cfg, c.ctw_state,
                c.match_arena, c.toast, c.cam, c.current_formation, c.exec_ctx, c.cmd_slots,
                c.active_players, c.win_w, c.win_h, c.mmb_panning,
                c.setting_master_vol, c.setting_music_vol, c.setting_sfx_vol,
                c.setting_edge_scroll, c.setting_cam_speed,
                c.top_lay, c.tech_lay, c.diplo_lay, c.senate_lay, c.lobby_lay, c.post_lay,
                c.main_lay, c.ctw_lay, c.wonders_lay, c.pause_lay, c.settings_lay, c.saveload_lay
            };
            const UiClickOutcome click_out = handle_ui_mouse_down(
                ui_click_ctx, mx, my,
                ev.button.button == SDL_BUTTON_LEFT,
                ev.button.button == SDL_BUTTON_RIGHT,
                ev.button.button == SDL_BUTTON_MIDDLE);
            if (click_out == UiClickOutcome::QuitRequested) { res.quit = true; continue; }
            if (click_out == UiClickOutcome::RestartMatch) { res.restart_match = true; continue; }
            if (click_out == UiClickOutcome::RestartMatchToLobby) { res.restart_to_lobby = true; continue; }
            if (click_out == UiClickOutcome::LaunchConfiguredMatch) { res.launch_configured = true; continue; }
            if (click_out == UiClickOutcome::LaunchCtwInvasion) { res.launch_ctw_invasion = true; continue; }
            if (click_out == UiClickOutcome::Consumed) continue;

            const SDL_Keymod mods = SDL_GetModState();
            const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;

            if (ev.button.button == SDL_BUTTON_LEFT && c.alert_feed.count > 0u) {
                bool alert_hit = false;
                for (u32 ai = 0u; ai < c.alert_feed.count; ++ai) {
                    const float ax = 8.0f;
                    const float ay = c.minimap_rect.y - 34.0f - static_cast<float>(ai) * 28.0f;
                    if (HudRenderer::hit_test(mx, my, ax, ay, 256.0f, 24.0f)) {
                        render::camera_init(c.cam, c.alert_feed.items[ai].world_x, c.alert_feed.items[ai].world_z, c.cam.yaw, c.cam.dist);
                        alert_hit = true;
                        break;
                    }
                }
                if (alert_hit) continue;
            }

            float mm_wx = 0.0f, mm_wz = 0.0f;
            if (render::minimap_pick(mx, my, c.minimap_rect, &mm_wx, &mm_wz)) {
                if (ev.button.button == SDL_BUTTON_LEFT) {
                    c.dragging_minimap = true;
                    c.cam.target_x = mm_wx;
                    c.cam.target_z = mm_wz;
                } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                    if (c.hud.has_pending_build() || c.hud.is_nuke_mode()) {
                        c.hud.cancel_all_modes();
                    } else if (c.hud.issue_right_click_order(c.world, c.sim_bridge.front(), mm_wx, mm_wz, 0u, shift_held) > 0u) {
                        c.order_marker = OrderMarker{ mm_wx, mm_wz, 0.45f, shift_held };
                        bridge::SimEvent ack{};
                        ack.tick = c.world.state().current_tick;
                        ack.pos[0] = mm_wx;
                        ack.pos[1] = c.sampler.height_m(mm_wx, mm_wz) + 1.0f;
                        ack.pos[2] = mm_wz;
                        ack.type = bridge::SimEventType::OrderAck;
                        c.sim_bridge.emit_event(ack);
                    }
                }
                continue;
            }

            if (ev.button.button == SDL_BUTTON_LEFT) {
                if (c.hud.has_pending_build()) {
                    float wx = c.cam.x, wz = c.cam.z;
                    if (raycast_terrain(c.last_inv_vp, render::camera_eye(c.cam, &c.sampler), c.sampler, mx, my, c.win_w, c.win_h, wx, wz)) {
                        if (c.sampler.height_m(wx, wz) >= 0.5f) {
                            (void)c.hud.issue_build(c.world, 0u, c.hud.pending_build(), wx, wz, c.hud.pending_wonder());
                            if (!shift_held) c.hud.cancel_build_mode();
                        }
                    }
                } else if (c.hud.is_nuke_mode()) {
                    float wx = c.cam.x, wz = c.cam.z;
                    if (raycast_terrain(c.last_inv_vp, render::camera_eye(c.cam, &c.sampler), c.sampler, mx, my, c.win_w, c.win_h, wx, wz)) {
                        if (c.hud.issue_launch_nuke(c.world, 0u, wx, wz).is_ok()) {
                            c.toast.show("NUCLEAR LAUNCH DETECTED!", Vec4{1.0f, 0.30f, 0.22f, 1.0f}, 3.5f);
                        }
                        c.hud.cancel_nuke_mode();
                    }
                } else if (c.hud.is_rally_mode()) {
                    float wx = c.cam.x, wz = c.cam.z;
                    if (raycast_terrain(c.last_inv_vp, render::camera_eye(c.cam, &c.sampler), c.sampler, mx, my, c.win_w, c.win_h, wx, wz)) {
                        if (c.hud.issue_set_rally_point(c.world, 0u, wx, wz).is_ok()) {
                            c.order_marker = OrderMarker{ wx, wz, 1.1f, false };
                            c.toast.show("RALLY POINT UPDATED!", Vec4{0.35f, 0.92f, 1.0f, 1.0f}, 1.8f);
                        }
                        c.hud.cancel_rally_mode();
                    }
                } else if (c.hud.is_attack_move_mode()) {
                    float wx = c.cam.x, wz = c.cam.z;
                    if (raycast_terrain(c.last_inv_vp, render::camera_eye(c.cam, &c.sampler), c.sampler, mx, my, c.win_w, c.win_h, wx, wz)) {
                        if (c.hud.issue_right_click_order(c.world, c.sim_bridge.front(), wx, wz, 0u, true) > 0u) {
                            c.order_marker = OrderMarker{ wx, wz, 1.0f, true };
                            c.toast.show("ATTACK-MOVE ORDERED!", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 1.6f);
                        }
                        c.hud.cancel_attack_move_mode();
                    }
                } else {
                    c.lmb_down = true;
                    c.drag_start_x = mx;
                    c.drag_start_y = my;
                }
            } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                if (c.hud.has_pending_build() || c.hud.is_nuke_mode() || c.hud.is_rally_mode() || c.hud.is_attack_move_mode()) {
                    c.hud.cancel_all_modes();
                } else if (c.ui_state.is_modal(OverlayModal::Diplomacy) ||
                           c.ui_state.is_modal(OverlayModal::Senate) ||
                           c.ui_state.is_modal(OverlayModal::Lobby)) {
                    c.ui_state.close_modal();
                } else {
                    float wx = c.cam.x, wz = c.cam.z;
                    const Vec3 eye_now = render::camera_eye(c.cam, &c.sampler);
                    if (raycast_terrain(c.last_inv_vp, eye_now, c.sampler, mx, my, c.win_w, c.win_h, wx, wz)) {
                        c.rmb_drag_active = true;
                        c.rmb_drag_wx = wx;
                        c.rmb_drag_wz = wz;
                    }
                }
            }
        } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_RIGHT) {
            if (c.rmb_drag_active) {
                c.rmb_drag_active = false;
                const SDL_Keymod mods = SDL_GetModState();
                const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;
                float wx = c.rmb_drag_wx, wz = c.rmb_drag_wz;
                const Vec3 eye_now = render::camera_eye(c.cam, &c.sampler);
                (void)raycast_terrain(c.last_inv_vp, eye_now, c.sampler, ev.button.x, ev.button.y, c.win_w, c.win_h, wx, wz);
                const float ddx = wx - c.rmb_drag_wx;
                const float ddz = wz - c.rmb_drag_wz;
                u32 issued = 0u;
                if (ddx * ddx + ddz * ddz >= 36.0f && c.hud.selection().count > 1u) {
                    issued = c.hud.issue_formation_move(c.world, c.rmb_drag_wx, c.rmb_drag_wz, wx, wz, c.current_formation, 0u, shift_held);
                } else {
                    issued = c.hud.issue_right_click_order(c.world, c.sim_bridge.front(), wx, wz, 0u, shift_held);
                }
                if (issued > 0u) {
                    c.order_marker = OrderMarker{ wx, wz, 0.45f, shift_held };
                    bridge::SimEvent ack{};
                    ack.tick = c.world.state().current_tick;
                    ack.pos[0] = wx;
                    ack.pos[1] = c.sampler.height_m(wx, wz) + 1.0f;
                    ack.pos[2] = wz;
                    ack.type = bridge::SimEventType::OrderAck;
                    c.sim_bridge.emit_event(ack);
                }
            }
        } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_MIDDLE) {
            c.mmb_panning = false;
        } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) {
            if (c.dragging_minimap) {
                c.dragging_minimap = false;
            } else if (c.lmb_down) {
                c.lmb_down = false;
                const SDL_Keymod mods = SDL_GetModState();
                const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;
                const float dx = ev.button.x - c.drag_start_x;
                const float dy = ev.button.y - c.drag_start_y;
                const Vec3 eye_now = render::camera_eye(c.cam, &c.sampler);
                if (dx * dx + dy * dy >= 64.0f) {
                    float wx0 = 0.0f, wz0 = 0.0f, wx1 = 0.0f, wz1 = 0.0f;
                    if (raycast_terrain(c.last_inv_vp, eye_now, c.sampler, c.drag_start_x, c.drag_start_y, c.win_w, c.win_h, wx0, wz0) &&
                        raycast_terrain(c.last_inv_vp, eye_now, c.sampler, ev.button.x, ev.button.y, c.win_w, c.win_h, wx1, wz1)) {
                        (void)c.hud.box_select(c.sim_bridge.front(),
                                               std::min(wx0, wx1), std::min(wz0, wz1),
                                               std::max(wx0, wx1), std::max(wz0, wz1), 0u);
                    }
                } else {
                    float wx = c.cam.x, wz = c.cam.z;
                    if (raycast_terrain(c.last_inv_vp, eye_now, c.sampler, ev.button.x, ev.button.y, c.win_w, c.win_h, wx, wz)) {
                        if (c.hud.select_at_world(c.sim_bridge.front(), wx, wz, 16.0f, 0u, shift_held) &&
                            ev.button.clicks >= 2 && c.hud.selection().count > 0u) {
                            const EntityHandle h0 = c.hud.selection().handles[0];
                            const u32 d0 = c.world.entities().resolve_dense(h0);
                            if (d0 != INVALID_DENSE_IDX) {
                                const u16 a0 = c.world.entities().archetype_id[d0];
                                const u32 cnt = c.hud.select_same_type_in_radius(c.sim_bridge.front(), wx, wz, 140.0f, 0u, a0);
                                if (cnt > 1u) {
                                    char dbuf[48]{};
                                    std::snprintf(dbuf, sizeof(dbuf), "SELECTED %u MATCHING UNITS", cnt);
                                    c.toast.show(dbuf, Vec4{0.42f, 0.92f, 1.0f, 1.0f}, 1.5f);
                                }
                            }
                        }
                    }
                }
            }
        } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
            if (c.sim_bridge.front().match_over != 0u) {
                if (ev.key.scancode == SDL_SCANCODE_R) res.restart_match = true;
                else if (ev.key.scancode == SDL_SCANCODE_ESCAPE) res.quit = true;
                continue;
            }

            const SDL_Keymod mods = SDL_GetModState();
            const bool ctrl_held  = (mods & SDL_KMOD_CTRL) != 0;
            const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;

            if (c.ui_state.is_modal(OverlayModal::Senate) && ev.key.scancode >= SDL_SCANCODE_1 && ev.key.scancode <= SDL_SCANCODE_6) {
                const u8 gov_id = static_cast<u8>((ev.key.scancode - SDL_SCANCODE_1) + 1);
                if (c.hud.issue_choose_government(c.world, 0u, static_cast<GovernmentType>(gov_id)).is_ok()) {
                    c.toast.show("SENATE GOVERNMENT ENACTED!", Vec4{0.98f, 0.86f, 0.34f, 1.0f}, 2.4f);
                }
                continue;
            }

            if (ev.key.scancode >= SDL_SCANCODE_1 && ev.key.scancode <= SDL_SCANCODE_9) {
                const u32 grp = static_cast<u32>(ev.key.scancode - SDL_SCANCODE_1) + 1u;
                if (ctrl_held) {
                    c.hud.assign_control_group(grp);
                } else {
                    (void)c.hud.recall_control_group(grp, c.sim_bridge.front());
                    const double tap_dt = static_cast<double>(c.now - c.last_group_tap_t) / static_cast<double>(c.perf_freq);
                    if (c.last_group_tap_idx == grp && tap_dt < 0.35) {
                        float gx = 0.0f, gz = 0.0f;
                        if (c.hud.control_group_centroid(grp, c.sim_bridge.front(), gx, gz)) {
                            c.cam.target_x = gx;
                            c.cam.target_z = gz;
                        }
                    }
                    c.last_group_tap_t = c.now;
                    c.last_group_tap_idx = grp;
                }
                continue;
            }

            if (!c.ui_state.has_blocking_ui() && !ctrl_held &&
                ev.key.scancode != SDL_SCANCODE_TAB && ev.key.scancode != SDL_SCANCODE_F2 &&
                ev.key.scancode != SDL_SCANCODE_F4 && ev.key.scancode != SDL_SCANCODE_F10) {
                bool handled_ctx = false;
                for (u32 idx = 0u; idx < bridge::HUD_COMMAND_CARD_SLOTS; ++idx) {
                    if (c.cmd_slots[idx].action != bridge::CommandCardAction::None &&
                        match_slot_scancode(ev.key.scancode, shift_held, c.cmd_slots[idx].hotkey)) {
                        execute_command_action(c.cmd_slots[idx].action, c.exec_ctx);
                        handled_ctx = true;
                        break;
                    }
                }
                if (handled_ctx) continue;
            }

            switch (ev.key.scancode) {
                case SDL_SCANCODE_F1:
                    res.toggle_debug_overlay = true;
                    break;
                case SDL_SCANCODE_TAB:
                    if (!c.ui_state.is_modal(OverlayModal::Tech) &&
                        c.hud.primary_selection_context(c.sim_bridge.front(), 0u) == bridge::SelectionContext::Citizen) {
                        c.hud.toggle_citizen_build_page();
                        c.toast.show(c.hud.citizen_build_page() == 0u ? "CITIZEN PAGE 1: ECONOMY / CIVIC" : "CITIZEN PAGE 2: MILITARY",
                                     Vec4{0.45f, 0.92f, 1.0f, 1.0f}, 1.4f);
                    } else if (c.hud.selection().count > 1u && !c.ui_state.is_modal(OverlayModal::Tech)) {
                        const u16 sub = c.hud.cycle_subgroup(c.sim_bridge.front());
                        char sbuf[48]{};
                        std::snprintf(sbuf, sizeof(sbuf), "SUBGROUP FOCUS: TYPE #%u [TAB]", static_cast<unsigned>(sub));
                        c.toast.show(sbuf, Vec4{0.45f, 0.92f, 1.0f, 1.0f}, 1.4f);
                    } else {
                        c.ui_state.toggle_modal(OverlayModal::Tech);
                    }
                    break;
                case SDL_SCANCODE_F2: c.ui_state.toggle_modal(OverlayModal::Diplomacy); break;
                case SDL_SCANCODE_F3: c.ui_state.toggle_modal(OverlayModal::Tech); break;
                case SDL_SCANCODE_F4:
                    if (shift_held) {
                        c.hud.start_build_mode(BuildingType::Senate);
                        c.toast.show("BUILD SENATE [SHIFT+F4] - UNLOCKS 6 GOVERNMENTS + PATRIOT", Vec4{0.96f, 0.84f, 0.36f, 1.0f}, 2.2f);
                    } else {
                        c.ui_state.toggle_modal(OverlayModal::Senate);
                    }
                    break;
                case SDL_SCANCODE_F11:
                    c.hud.start_build_mode(BuildingType::Wonder);
                    c.toast.show("BUILD NATIONAL WONDER [F11] - WONDER VICTORY", Vec4{1.0f, 0.88f, 0.30f, 1.0f}, 2.4f);
                    break;
                case SDL_SCANCODE_F6:
                    c.hud.start_build_mode(BuildingType::Dock);
                    c.toast.show("BUILD DOCK [F6] - NAVAL WARSHIPS & SUBMARINES", Vec4{0.40f, 0.85f, 1.0f, 1.0f}, 2.2f);
                    break;
                case SDL_SCANCODE_F7:
                    if (c.hud.issue_general_ability(c.world, 0u, 1u).is_ok())
                        c.toast.show("GENERAL ENTRENCH! (-30% DMG TAKEN)", Vec4{0.95f, 0.85f, 0.35f, 1.0f}, 2.2f);
                    break;
                case SDL_SCANCODE_F8:
                    if (c.hud.issue_general_ability(c.world, 0u, 2u).is_ok())
                        c.toast.show("GENERAL AMBUSH! (CLOAK ACTIVATED)", Vec4{0.68f, 0.56f, 1.0f, 1.0f}, 2.2f);
                    break;
                case SDL_SCANCODE_F10: c.ui_state.toggle_modal(OverlayModal::Lobby); break;
                case SDL_SCANCODE_F12: c.ui_state.toggle_modal(OverlayModal::Wonders); break;
                case SDL_SCANCODE_BACKSPACE: {
                    const auto& sn = c.sim_bridge.front();
                    if (sn.player_under_attack_tick[0] > 0u) {
                        c.cam.x = static_cast<float>(sn.player_under_attack_x[0]);
                        c.cam.z = static_cast<float>(sn.player_under_attack_z[0]);
                        c.toast.show("JUMPED TO UNDER-ATTACK ALERT", Vec4{1.0f, 0.35f, 0.25f, 1.0f}, 1.6f);
                    }
                    break;
                }
                case SDL_SCANCODE_ESCAPE:
                    if (c.ui_state.modal != OverlayModal::None || c.ui_state.is_ctw_map()) {
                        c.ui_state.close_all_overlays();
                    } else if (c.hud.has_pending_build() || c.hud.is_nuke_mode() || c.hud.is_rally_mode() || c.hud.is_attack_move_mode()) {
                        c.hud.cancel_all_modes();
                    } else if (!c.ui_state.is_main_menu()) {
                        c.ui_state.open_modal(OverlayModal::Pause);
                    } else {
                        res.quit = true;
                    }
                    break;
                case SDL_SCANCODE_HOME: render::camera_init(c.cam, c.p0_x, c.p0_z, c.cam.yaw, c.cam.dist); break;
                case SDL_SCANCODE_H:
                    if (shift_held) {
                        if (c.hud.issue_set_stance(c.world, 0u, StanceType::HoldGround) > 0u)
                            c.toast.show("STANCE: HOLD GROUND [SHIFT+H]", Vec4{0.96f, 0.84f, 0.32f, 1.0f}, 1.8f);
                    } else {
                        c.fog_enabled = !c.fog_enabled;
                    }
                    break;
                case SDL_SCANCODE_V:
                    if (shift_held) {
                        c.current_formation = static_cast<FormationType>((static_cast<u8>(c.current_formation) + 1u) % 4u);
                        static const char* K_FMT_NAMES[4] = { "LINE", "WEDGE", "BOX", "COLUMN" };
                        char fbuf[48]{};
                        std::snprintf(fbuf, sizeof(fbuf), "FORMATION: %s [HOLD RMB DRAG]", K_FMT_NAMES[static_cast<u8>(c.current_formation)]);
                        c.toast.show(fbuf, Vec4{0.95f, 0.85f, 0.36f, 1.0f}, 1.8f);
                    } else {
                        c.territory_enabled = !c.territory_enabled;
                    }
                    break;
                case SDL_SCANCODE_B:
                    if (shift_held) {
                        if (c.hud.issue_town_alarm(c.world, 0u, 2u).is_ok()) {
                            const bool ringing = (c.sim_bridge.front().player_town_alarm[0] == 0u);
                            bridge::SimEvent aev{};
                            aev.tick = c.world.state().current_tick;
                            aev.pos[0] = c.cam.x; aev.pos[1] = 10.0f; aev.pos[2] = c.cam.z;
                            aev.type = bridge::SimEventType::TownAlarm;
                            aev.player_id = 0u;
                            aev.magnitude = ringing ? 1.5f : 0.8f;
                            c.sim_bridge.emit_event(aev);
                            c.toast.show(ringing ? "TOWN ALARM BELL! CITIZENS GARRISONING" : "ALL CLEAR! CITIZENS RETURNING TO WORK",
                                         ringing ? Vec4{1.0f, 0.40f, 0.25f, 1.0f} : Vec4{0.42f, 0.95f, 0.50f, 1.0f}, 2.4f);
                        }
                    } else {
                        c.hud.start_build_mode(BuildingType::Barracks);
                    }
                    break;
                case SDL_SCANCODE_F:
                    if (shift_held) {
                        if (c.hud.issue_set_stance(c.world, 0u, StanceType::HoldFire) > 0u)
                            c.toast.show("STANCE: HOLD FIRE [SHIFT+F]", Vec4{0.70f, 0.85f, 1.0f, 1.0f}, 1.8f);
                    } else {
                        c.hud.start_build_mode(BuildingType::Farm);
                    }
                    break;
                case SDL_SCANCODE_L: c.hud.start_build_mode(BuildingType::LumberCamp); break;
                case SDL_SCANCODE_M: c.hud.start_build_mode(BuildingType::Mine); break;
                case SDL_SCANCODE_U: c.hud.start_build_mode(BuildingType::University); break;
                case SDL_SCANCODE_C: c.hud.start_build_mode(BuildingType::CityCenter); break;
                case SDL_SCANCODE_X: c.hud.start_build_mode(BuildingType::MissileSilo); break;
                case SDL_SCANCODE_K: (void)c.hud.issue_train(c.world, 0u, ARCHETYPE_CITIZEN); break;
                case SDL_SCANCODE_T: (void)c.hud.issue_train(c.world, 0u, 0u); break;
                case SDL_SCANCODE_Y: (void)c.hud.issue_train(c.world, 0u, 2u); break;
                case SDL_SCANCODE_J:
                    if (c.hud.issue_train(c.world, 0u, ARCHETYPE_SUPPLY_WAGON).is_ok()) {
                        c.toast.show("TRAINING SUPPLY WAGON (48M ANTI-ATTRITION + HEAL)", Vec4{0.35f, 0.92f, 1.0f, 1.0f}, 2.4f);
                    } else {
                        c.toast.show("NEED 20 FD 60 TM 20 MT + BARRACKS/CITY FOR SUPPLY WAGON", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.4f);
                    }
                    break;
                case SDL_SCANCODE_O: c.hud.start_build_mode(BuildingType::Fort); break;
                case SDL_SCANCODE_P: c.hud.start_build_mode(BuildingType::Market); break;
                case SDL_SCANCODE_I:
                    if (c.hud.issue_train(c.world, 0u, 1u).is_ok()) {
                        c.toast.show("TRAINING CAVALRY / ARMOR", Vec4{0.96f, 0.84f, 0.35f, 1.0f}, 2.0f);
                    } else {
                        c.toast.show("NEED 50 FD 20 TM 20 MT + BARRACKS FOR CAVALRY", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.2f);
                    }
                    break;
                case SDL_SCANCODE_SPACE:
                    c.ui_state.paused = !c.ui_state.paused;
                    c.toast.show(c.ui_state.paused ? "GAME PAUSED [SPACE TO RESUME]" : "GAME RESUMED",
                                 Vec4{0.96f, 0.86f, 0.36f, 1.0f}, 1.8f);
                    break;
                case SDL_SCANCODE_PERIOD: {
                    const auto& es = c.world.entities();
                    const u32 n_e = es.active_count;
                    for (u32 step = 0u; step < n_e; ++step) {
                        const u32 d = (c.idle_cit_cursor + step) % n_e;
                        if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
                        if (es.player_id[d] != 0u || es.archetype_id[d] != ARCHETYPE_CITIZEN) continue;
                        c.idle_cit_cursor = (d + 1u) % n_e;
                        c.hud.selection().clear();
                        c.hud.selection().add(es.handle[d]);
                        c.cam.x = bridge::fx32_to_f32(es.curr_pos[d].x);
                        c.cam.z = bridge::fx32_to_f32(es.curr_pos[d].z);
                        c.toast.show("CITIZEN SELECTED", Vec4{0.45f, 0.95f, 0.55f, 1.0f}, 1.4f);
                        break;
                    }
                    break;
                }
                case SDL_SCANCODE_COMMA: {
                    c.hud.selection().clear();
                    const auto& es = c.world.entities();
                    u32 sel_n = 0u;
                    for (u32 d = 0u; d < es.active_count; ++d) {
                        if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
                        if (es.player_id[d] != 0u) continue;
                        const u16 a = es.archetype_id[d];
                        if (a >= 100u || a == ARCHETYPE_CITIZEN || a == ARCHETYPE_CARAVAN) continue;
                        if (c.hud.selection().add(es.handle[d])) sel_n++;
                    }
                    char mbuf[64]{};
                    std::snprintf(mbuf, sizeof(mbuf), "SELECTED ALL MILITARY (%u UNITS)", sel_n);
                    c.toast.show(mbuf, Vec4{0.40f, 0.92f, 1.0f, 1.0f}, 1.8f);
                    break;
                }
                case SDL_SCANCODE_G:
                    if (shift_held) {
                        if (c.hud.issue_set_stance(c.world, 0u, StanceType::Defensive) > 0u)
                            c.toast.show("STANCE: DEFENSIVE [SHIFT+G]", Vec4{0.45f, 0.90f, 1.0f, 1.0f}, 1.8f);
                    } else {
                        execute_command_action(bridge::CommandCardAction::AdvanceAge, c.exec_ctx);
                    }
                    break;
                case SDL_SCANCODE_N: c.hud.start_nuke_mode(); break;
                case SDL_SCANCODE_Z:
                    if (shift_held) {
                        if (c.hud.issue_set_stance(c.world, 0u, StanceType::Raze) > 0u)
                            c.toast.show("STANCE: RAZE BUILDINGS [SHIFT+Z]", Vec4{1.0f, 0.42f, 0.24f, 1.0f}, 1.8f);
                    } else if (c.hud.issue_toggle_garrison(c.world, 0u) > 0u) {
                        c.toast.show("GARRISON UPDATED!", Vec4{0.40f, 0.90f, 1.0f, 1.0f}, 2.0f);
                    }
                    break;
                case SDL_SCANCODE_Q:
                    if (c.hud.issue_train(c.world, 0u, ARCHETYPE_GENERAL).is_ok()) {
                        c.toast.show("TRAINING GENERAL [Q] (38M AURA + FORCED MARCH)", Vec4{1.0f, 0.86f, 0.28f, 1.0f}, 2.4f);
                    } else {
                        c.toast.show("NEED 60 FD 80 WL + FORT/BARRACKS/CITY FOR GENERAL", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.4f);
                    }
                    break;
                case SDL_SCANCODE_E:
                    if (shift_held) {
                        if (c.hud.issue_set_stance(c.world, 0u, StanceType::Aggressive) > 0u)
                            c.toast.show("STANCE: AGGRESSIVE [SHIFT+E]", Vec4{1.0f, 0.35f, 0.28f, 1.0f}, 1.8f);
                    } else if (c.hud.issue_forced_march(c.world, 0u).is_ok()) {
                        c.toast.show("FORCED MARCH ACTIVATED (+35% SPEED, 8S)", Vec4{1.0f, 0.86f, 0.30f, 1.0f}, 2.2f);
                    } else {
                        c.toast.show("NEED LIVING GENERAL WITH 40 CRAFT FOR FORCED MARCH", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.2f);
                    }
                    break;
                case SDL_SCANCODE_R:
                    if (ctrl_held && shift_held) {
                        res.force_shader_reload = true;
                    } else if (shift_held) {
                        if (c.hud.issue_set_stance(c.world, 0u, StanceType::Raid) > 0u)
                            c.toast.show("STANCE: RAID ECONOMY [SHIFT+R]", Vec4{1.0f, 0.72f, 0.25f, 1.0f}, 1.8f);
                    } else if (c.hud.issue_guard_vip(c.world, 0u) > 0u) {
                        c.toast.show("ESCORTING VIP (GENERAL/CARAVAN/SUPPLY) [R]", Vec4{0.42f, 0.96f, 0.65f, 1.0f}, 2.0f);
                    } else {
                        c.toast.show("SELECT UNITS TO GUARD FRIENDLY VIP [R]", Vec4{0.92f, 0.78f, 0.35f, 1.0f}, 2.0f);
                    }
                    break;
                case SDL_SCANCODE_LEFTBRACKET:
                case SDL_SCANCODE_RIGHTBRACKET: {
                    static const char* K_COMM[4] = { "FOOD", "TIMBER", "METAL", "OIL" };
                    if (shift_held) {
                        c.market_commodity = (c.market_commodity + 1u) & 3u;
                        char mb[64]{};
                        std::snprintf(mb, sizeof(mb), "MARKET COMMODITY: %s (PRICE %d WL)",
                                      K_COMM[c.market_commodity], c.world.state().players[0].market_price[c.market_commodity]);
                        c.toast.show(mb, Vec4{0.98f, 0.84f, 0.30f, 1.0f}, 1.8f);
                    } else {
                        const bool is_buy = (ev.key.scancode == SDL_SCANCODE_RIGHTBRACKET);
                        const i32 price_before = c.world.state().players[0].market_price[c.market_commodity];
                        (void)c.hud.issue_market_trade(c.world, 0u, static_cast<ResourceType>(c.market_commodity), is_buy);
                        char mb[80]{};
                        std::snprintf(mb, sizeof(mb), "MARKET %s 100 %s @ %d WL  [SHIFT+[/] CYCLE]",
                                      is_buy ? "BUY" : "SELL", K_COMM[c.market_commodity],
                                      is_buy ? price_before : (price_before * 80) / 100);
                        c.toast.show(mb, is_buy ? Vec4{0.45f, 0.95f, 0.55f, 1.0f} : Vec4{1.0f, 0.84f, 0.30f, 1.0f}, 2.0f);
                    }
                    break;
                }
                case SDL_SCANCODE_F5:
                    if (ctrl_held) {
                        res.reset_scenario = true;
                    } else if (bridge::save_match_atomic(c.world, "quicksave.dn26", c.match_arena).is_ok()) {
                        RON_LOG_INFO("Saved match to quicksave.dn26");
                        c.toast.show("SAVED TO QUICKSAVE.DN26", Vec4{0.40f, 0.95f, 0.55f, 1.0f});
                    }
                    break;
                case SDL_SCANCODE_F9:
                    if (bridge::load_match_atomic(c.world, "quicksave.dn26", c.match_arena).is_ok()) {
                        RON_LOG_INFO("Loaded match from quicksave.dn26");
                        c.toast.show("LOADED QUICKSAVE.DN26", Vec4{0.45f, 0.85f, 1.0f, 1.0f});
                    }
                    break;
                default: break;
            }
        }
    }

    if (window_has_focus) {
        const bool any_modal_open = c.ui_state.has_blocking_ui();
        const bool* keys = SDL_GetKeyboardState(nullptr);
        if (!any_modal_open) {
            if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP])    cam_in.pan_z += 1.0f;
            if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN])  cam_in.pan_z -= 1.0f;
            if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) cam_in.pan_x += 1.0f;
            if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT])  cam_in.pan_x -= 1.0f;
        }
        if (keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT]) {
            if (keys[SDL_SCANCODE_Q]) cam_in.rotate -= 1.0f;
            if (keys[SDL_SCANCODE_E]) cam_in.rotate += 1.0f;
        }
        if (c.setting_edge_scroll && !c.lmb_down && !c.dragging_minimap && !c.mmb_panning) {
            constexpr float EDGE_PX = 10.0f;
            if (c.mouse_x > 0.0f && c.mouse_x < EDGE_PX) cam_in.pan_x -= 0.85f;
            else if (c.mouse_x > static_cast<float>(c.win_w) - EDGE_PX && c.mouse_x < static_cast<float>(c.win_w)) cam_in.pan_x += 0.85f;
            if (c.mouse_y > 0.0f && c.mouse_y < EDGE_PX) cam_in.pan_z += 0.85f;
            else if (c.mouse_y > static_cast<float>(c.win_h) - EDGE_PX && c.mouse_y < static_cast<float>(c.win_h)) cam_in.pan_z -= 0.85f;
        }
    }

    return res;
}

} // namespace ron::app
