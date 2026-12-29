// DOMINION 2026 — UI Modal & HUD Mouse-Down Input Router Implementation (Ticket T0.6 / VS-05)

#include "app/ui_modal_input.hpp"

#include <algorithm>
#include <cstdio>

namespace ron::app {

UiClickOutcome handle_ui_mouse_down(
    const UiMouseDownContext& ctx,
    float mx,
    float my,
    bool left_btn,
    bool right_btn,
    bool middle_btn)
{
    using render::Vec4;

    auto& ui_state   = ctx.ui_state;
    auto& world      = ctx.world;
    auto& sim_bridge = ctx.sim_bridge;
    auto& hud        = ctx.hud;
    auto& toast      = ctx.toast;
    auto& cam        = ctx.cam;

    // 1. Post-Match modal overlay click handling when match is over
    if (sim_bridge.front().match_over != 0u) {
        if (middle_btn) {
            ctx.mmb_panning = true;
        } else if (left_btn) {
            if (ctx.post_lay.play_btn.contains(mx, my)) {
                if (ui_state.in_ctw_battle) {
                    ui_state.in_ctw_battle = false;
                    ui_state.open_screen(ScreenState::CtwMap);
                } else {
                    return UiClickOutcome::RestartMatch;
                }
            } else if (ctx.post_lay.setup_btn.contains(mx, my)) {
                return UiClickOutcome::RestartMatchToLobby;
            } else if (ctx.post_lay.quit_btn.contains(mx, my)) {
                return UiClickOutcome::QuitRequested;
            }
        }
        return UiClickOutcome::Consumed;
    }

    // 2. Tech Tree modal
    if (ui_state.is_modal(OverlayModal::Tech)) {
        if (left_btn) {
            if (!ctx.tech_lay.panel.contains(mx, my) || ctx.tech_lay.close_x.contains(mx, my)) {
                ui_state.close_modal();
            } else if (const int hit_tid = hit_test_tech_modal(ctx.tech_lay, mx, my); hit_tid >= 0) {
                const u8 tid = static_cast<u8>(hit_tid);
                const TechSpec& ts = get_tech_spec(tid);
                const u64 pmask = sim_bridge.front().player_tech_mask[0];
                const bool already = ((pmask & (1ull << tid)) != 0ull);
                const bool can_do = !already &&
                    ((pmask & ts.prereq_mask) == ts.prereq_mask) &&
                    (sim_bridge.front().player_age[0] >= ts.min_age) &&
                    econ_can_afford(world.state().players[0], ts.cost);
                if (can_do && hud.issue_research_tech(world, 0u, tid).is_ok()) {
                    char tmsg[96]{};
                    std::snprintf(tmsg, sizeof(tmsg), "RESEARCHED %s!", tech_display_name(tid));
                    toast.show(tmsg, Vec4{0.40f, 0.95f, 0.55f, 1.0f}, 2.8f);
                } else if (already) {
                    toast.show("ALREADY RESEARCHED", Vec4{0.55f, 0.85f, 1.0f, 1.0f}, 1.8f);
                } else {
                    toast.show("TECH LOCKED OR INSUFFICIENT RESOURCES", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.0f);
                }
            }
        } else if (right_btn) {
            ui_state.close_modal();
        }
        return UiClickOutcome::Consumed;
    }

    // 3. Diplomacy modal
    if (ui_state.is_modal(OverlayModal::Diplomacy)) {
        if (left_btn) {
            if (!ctx.diplo_lay.panel.contains(mx, my) || ctx.diplo_lay.close_x.contains(mx, my)) {
                ui_state.close_modal();
            } else {
                for (u32 p = 1u; p < static_cast<u32>(ctx.active_players) && p < MAX_PLAYERS; ++p) {
                    const auto& dr = ctx.diplo_lay.rows[p];
                    auto emit_diplo_sfx = [&]() {
                        bridge::SimEvent dev{};
                        dev.tick = world.state().current_tick;
                        dev.pos[0] = cam.x; dev.pos[1] = 10.0f; dev.pos[2] = cam.z;
                        dev.type = bridge::SimEventType::DiplomacyChanged;
                        sim_bridge.emit_event(dev);
                    };
                    if (dr.ally_btn.contains(mx, my)) {
                        if (hud.issue_diplomacy_set(world, 0u, static_cast<u8>(p), DiplomacyStatus::Alliance).is_ok()) {
                            emit_diplo_sfx();
                            char dm[64]{};
                            std::snprintf(dm, sizeof(dm), "ALLIANCE FORMED WITH P%u!", p + 1u);
                            toast.show(dm, Vec4{0.42f, 0.96f, 0.56f, 1.0f}, 2.2f);
                        }
                    } else if (dr.peace_btn.contains(mx, my)) {
                        if (hud.issue_diplomacy_set(world, 0u, static_cast<u8>(p), DiplomacyStatus::Peace).is_ok()) {
                            emit_diplo_sfx();
                            char dm[64]{};
                            std::snprintf(dm, sizeof(dm), "PEACE TREATY SIGNED WITH P%u!", p + 1u);
                            toast.show(dm, Vec4{0.55f, 0.88f, 1.0f, 1.0f}, 2.2f);
                        }
                    } else if (dr.war_btn.contains(mx, my)) {
                        if (hud.issue_diplomacy_set(world, 0u, static_cast<u8>(p), DiplomacyStatus::War).is_ok()) {
                            emit_diplo_sfx();
                            char dm[64]{};
                            std::snprintf(dm, sizeof(dm), "DECLARED WAR ON P%u!", p + 1u);
                            toast.show(dm, Vec4{1.0f, 0.36f, 0.28f, 1.0f}, 2.4f);
                        }
                    } else if (dr.tribute_btn.contains(mx, my)) {
                        if (hud.issue_send_tribute(world, 0u, static_cast<u8>(p), ResourceType::Wealth).is_ok()) {
                            emit_diplo_sfx();
                            char dm[64]{};
                            std::snprintf(dm, sizeof(dm), "SENT 100 WEALTH TRIBUTE TO P%u!", p + 1u);
                            toast.show(dm, Vec4{0.98f, 0.86f, 0.32f, 1.0f}, 2.2f);
                        } else {
                            toast.show("NEED 100 WEALTH TO SEND TRIBUTE", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.0f);
                        }
                    }
                }
            }
        } else if (right_btn) {
            ui_state.close_modal();
        }
        return UiClickOutcome::Consumed;
    }

    // 4. Senate Government modal
    if (ui_state.is_modal(OverlayModal::Senate)) {
        if (left_btn) {
            if (!ctx.senate_lay.panel.contains(mx, my) || ctx.senate_lay.close_x.contains(mx, my)) {
                ui_state.close_modal();
            } else if (ctx.senate_lay.build_senate_btn.contains(mx, my)) {
                ui_state.close_modal();
                hud.start_build_mode(BuildingType::Senate);
                toast.show("PLACE SENATE [LMB]", Vec4{0.96f, 0.84f, 0.36f, 1.0f}, 2.0f);
            } else {
                static const GovernmentType K_GOV_PAIRS[3][2] = {
                    { GovernmentType::Despotism, GovernmentType::Republic   },
                    { GovernmentType::Monarchy,  GovernmentType::Democracy  },
                    { GovernmentType::Socialism, GovernmentType::Capitalism },
                };
                static const char* const K_GOV_LABELS[7] = {
                    "NONE", "DESPOTISM", "REPUBLIC", "MONARCHY", "DEMOCRACY", "SOCIALISM", "CAPITALISM"
                };
                for (u32 era = 0u; era < 3u; ++era) {
                    for (u32 side = 0u; side < 2u; ++side) {
                        if (ctx.senate_lay.gov_cards[era][side].contains(mx, my)) {
                            const GovernmentType gov = K_GOV_PAIRS[era][side];
                            if (hud.issue_choose_government(world, 0u, gov).is_ok()) {
                                char gm[80]{};
                                std::snprintf(gm, sizeof(gm), "GOVERNMENT ENACTED: %s (+PATRIOT)",
                                              K_GOV_LABELS[static_cast<u8>(gov)]);
                                toast.show(gm, Vec4{0.98f, 0.86f, 0.34f, 1.0f}, 2.6f);
                            }
                        }
                    }
                }
            }
        } else if (right_btn) {
            ui_state.close_modal();
        }
        return UiClickOutcome::Consumed;
    }

    // 5. Main Menu screen
    if (ui_state.is_main_menu()) {
        switch (hit_test_main_menu(ctx.main_lay, mx, my)) {
            case 0: ui_state.open_screen(ScreenState::CtwMap); break;
            case 1:
                ui_state.open_screen(ScreenState::InMatch);
                ui_state.in_ctw_battle = false;
                toast.show("RISE OF NATIONS 2026 - MATCH STARTED", Vec4{0.96f, 0.84f, 0.42f, 1.0f});
                break;
            case 2: ui_state.in_ctw_battle = false; ui_state.open_modal(OverlayModal::Lobby); break;
            case 3: ui_state.open_modal(OverlayModal::SaveLoad); break;
            case 4: ui_state.open_modal(OverlayModal::Settings); break;
            case 5: return UiClickOutcome::QuitRequested;
            default: break;
        }
        return UiClickOutcome::Consumed;
    }

    // 6. Conquer the World campaign map screen
    if (ui_state.is_ctw_map()) {
        if (right_btn || ctx.ctw_lay.close_x.contains(mx, my)) {
            ui_state.open_screen(ScreenState::MainMenu);
            return UiClickOutcome::Consumed;
        }
        if (left_btn) {
            auto& ctw_state = ctx.ctw_state;
            if (const int hit_t = hit_test_ctw_territory(ctx.ctw_lay, mx, my); hit_t >= 0) {
                ui_state.ctw_selected_terr = static_cast<u8>(hit_t);
            }
            if (ctw_state.turn_number == 1u && ctw_state.battles_won == 0u && ctw_state.battles_lost == 0u) {
                if (ctx.ctw_lay.cycle_nation_btn.contains(mx, my)) {
                    bridge::ctw_init(ctw_state, static_cast<u8>((ctw_state.player_nation + 1u) % bridge::CTW_NUM_TERRITORIES));
                    ui_state.ctw_selected_terr = 0xFFu;
                }
            }
            if (ctx.ctw_lay.save_btn.contains(mx, my)) {
                if (bridge::ctw_save_atomic(ctw_state, "ctw_campaign.dat").is_ok())
                    toast.show("CAMPAIGN SAVED (ctw_campaign.dat)", ui_theme::EMERALD, 2.2f);
            } else if (ctx.ctw_lay.load_btn.contains(mx, my)) {
                if (bridge::ctw_load_atomic(ctw_state, "ctw_campaign.dat").is_ok())
                    toast.show("CAMPAIGN LOADED!", ui_theme::CYAN, 2.2f);
                else
                    toast.show("NO SAVED CAMPAIGN FOUND", ui_theme::CRIMSON, 2.2f);
            } else if (ctx.ctw_lay.new_campaign_btn.contains(mx, my)) {
                bridge::ctw_init(ctw_state, ctw_state.player_nation, ctw_state.rng_state + 17ull);
                ui_state.ctw_selected_terr = 0xFFu;
                toast.show("NEW CAMPAIGN STARTED", ui_theme::ACCENT, 2.0f);
            } else if (ui_state.ctw_selected_terr < bridge::CTW_NUM_TERRITORIES &&
                       ctx.ctw_lay.sabotage_btn.contains(mx, my)) {
                if (bridge::ctw_spy_sabotage(ctw_state, ui_state.ctw_selected_terr)) {
                    toast.show("SPY SABOTAGE: ENEMY GARRISON WEAKENED!", ui_theme::AMBER, 2.5f);
                } else {
                    toast.show("CANNOT SABOTAGE (ENEMY STRENGTH MUST BE > 1)", ui_theme::CRIMSON, 2.2f);
                }
            } else if (ui_state.ctw_selected_terr < bridge::CTW_NUM_TERRITORIES &&
                       ctx.ctw_lay.nuke_btn.contains(mx, my)) {
                if (bridge::ctw_strategic_nuke(ctw_state, ui_state.ctw_selected_terr)) {
                    toast.show("STRATEGIC NUKE LAUNCHED! GARRISON DECIMATED", ui_theme::CRIMSON, 3.0f);
                } else {
                    toast.show("NUKE LOCKED (REQ TURN >= 4, NO COOLDOWN, ENEMY)", ui_theme::CRIMSON, 2.2f);
                }
            } else if (ctx.ctw_lay.raze_btn.contains(mx, my)) {
                ui_state.ctw_raze_mode = !ui_state.ctw_raze_mode;
                toast.show(ui_state.ctw_raze_mode ? "CONQUEST MODE: RAZE TERRITORY" : "CONQUEST MODE: ANNEX TERRITORY",
                           ui_theme::ACCENT, 2.0f);
            } else if (ctx.ctw_lay.invade_btn.contains(mx, my)) {
                if (ui_state.ctw_selected_terr < bridge::CTW_NUM_TERRITORIES &&
                    bridge::ctw_can_invade(ctw_state, ui_state.ctw_selected_terr)) {
                    ctw_state.active_target_territory = ui_state.ctw_selected_terr;
                    bridge::ctw_prepare_battle_config(ctw_state, ui_state.ctw_selected_terr, ctx.lobby_cfg);
                    ui_state.in_ctw_battle = true;
                    return UiClickOutcome::LaunchCtwInvasion;
                } else {
                    toast.show("SELECT AN ADJACENT ENEMY TERRITORY TO INVADE", ui_theme::CRIMSON, 2.2f);
                }
            }
        }
        return UiClickOutcome::Consumed;
    }

    // 7. Wonders modal
    if (ui_state.is_modal(OverlayModal::Wonders)) {
        if (right_btn || ctx.wonders_lay.close_x.contains(mx, my)) {
            ui_state.close_modal();
            return UiClickOutcome::Consumed;
        }
        if (left_btn) {
            if (const int hit_w = hit_test_wonders_modal(ctx.wonders_lay, mx, my); hit_w > 0) {
                const auto& sn = sim_bridge.front();
                const u32 wi = static_cast<u32>(hit_w);
                const auto wt = static_cast<WonderType>(wi);
                const auto& ws = get_wonder_spec(wt);
                const bool taken = (sn.wonder_owner[wi] != 0xFFu);
                const bool age_ok = (sn.player_age[0] >= ws.min_age);
                if (!taken && age_ok) {
                    hud.start_wonder_build_mode(wt);
                    ui_state.close_modal();
                    char wmsg[80]{};
                    std::snprintf(wmsg, sizeof(wmsg), "PLACE %s (+%u WP) [LMB]", ws.name, static_cast<unsigned>(ws.wonder_points));
                    toast.show(wmsg, ui_theme::ACCENT, 3.0f);
                } else if (taken) {
                    toast.show("WONDER ALREADY CLAIMED", ui_theme::CRIMSON, 2.0f);
                } else {
                    char lmsg[64]{};
                    std::snprintf(lmsg, sizeof(lmsg), "REQUIRES AGE %u", static_cast<unsigned>(ws.min_age + 1u));
                    toast.show(lmsg, ui_theme::CRIMSON, 2.0f);
                }
            }
        }
        return UiClickOutcome::Consumed;
    }

    // 8. Pause menu modal
    if (ui_state.is_modal(OverlayModal::Pause)) {
        switch (hit_test_pause_menu(ctx.pause_lay, mx, my)) {
            case 0: ui_state.close_modal(); break;
            case 1: ui_state.open_modal(OverlayModal::SaveLoad); break;
            case 2: ui_state.open_modal(OverlayModal::Settings); break;
            case 3: ui_state.open_modal(OverlayModal::Lobby); break;
            case 4: ui_state.open_screen(ScreenState::MainMenu); break;
            case 5: return UiClickOutcome::QuitRequested;
            default: break;
        }
        return UiClickOutcome::Consumed;
    }

    // 9. Settings modal
    if (ui_state.is_modal(OverlayModal::Settings)) {
        if (ctx.settings_lay.close_x.contains(mx, my) || ctx.settings_lay.close_btn.contains(mx, my)) {
            ui_state.close_modal();
        } else if (ctx.settings_lay.vol_rows[0].minus_btn.contains(mx, my)) {
            ctx.setting_master_vol = std::max(0.0f, ctx.setting_master_vol - 0.1f);
            ctx.sfx_mixer.set_volumes(ctx.setting_master_vol, ctx.setting_sfx_vol, ctx.setting_music_vol);
        } else if (ctx.settings_lay.vol_rows[0].plus_btn.contains(mx, my)) {
            ctx.setting_master_vol = std::min(1.0f, ctx.setting_master_vol + 0.1f);
            ctx.sfx_mixer.set_volumes(ctx.setting_master_vol, ctx.setting_sfx_vol, ctx.setting_music_vol);
        } else if (ctx.settings_lay.vol_rows[1].minus_btn.contains(mx, my)) {
            ctx.setting_music_vol = std::max(0.0f, ctx.setting_music_vol - 0.1f);
            ctx.sfx_mixer.set_volumes(ctx.setting_master_vol, ctx.setting_sfx_vol, ctx.setting_music_vol);
        } else if (ctx.settings_lay.vol_rows[1].plus_btn.contains(mx, my)) {
            ctx.setting_music_vol = std::min(1.0f, ctx.setting_music_vol + 0.1f);
            ctx.sfx_mixer.set_volumes(ctx.setting_master_vol, ctx.setting_sfx_vol, ctx.setting_music_vol);
        } else if (ctx.settings_lay.vol_rows[2].minus_btn.contains(mx, my)) {
            ctx.setting_sfx_vol = std::max(0.0f, ctx.setting_sfx_vol - 0.1f);
            ctx.sfx_mixer.set_volumes(ctx.setting_master_vol, ctx.setting_sfx_vol, ctx.setting_music_vol);
        } else if (ctx.settings_lay.vol_rows[2].plus_btn.contains(mx, my)) {
            ctx.setting_sfx_vol = std::min(1.0f, ctx.setting_sfx_vol + 0.1f);
            ctx.sfx_mixer.set_volumes(ctx.setting_master_vol, ctx.setting_sfx_vol, ctx.setting_music_vol);
        } else if (ctx.settings_lay.edge_scroll_btn.contains(mx, my)) {
            ctx.setting_edge_scroll = !ctx.setting_edge_scroll;
        } else if (ctx.settings_lay.cam_speed_btn.contains(mx, my)) {
            const auto& csb = ctx.settings_lay.cam_speed_btn;
            if (mx < csb.x + 32.0f) ctx.setting_cam_speed = std::max(0.50f, ctx.setting_cam_speed - 0.25f);
            else if (mx > csb.x + csb.w - 32.0f) ctx.setting_cam_speed = std::min(2.50f, ctx.setting_cam_speed + 0.25f);
        }
        return UiClickOutcome::Consumed;
    }

    // 10. Save/Load modal
    if (ui_state.is_modal(OverlayModal::SaveLoad)) {
        if (ctx.saveload_lay.close_x.contains(mx, my) || ctx.saveload_lay.close_btn.contains(mx, my)) {
            ui_state.close_modal();
        } else {
            for (u32 si = 0u; si < 6u; ++si) {
                if (ctx.saveload_lay.slots[si].save_btn.contains(mx, my)) {
                    if (bridge::save_match_atomic(world, K_SAVE_SLOTS[si], ctx.match_arena).is_ok()) {
                        toast.show("MATCH SAVED TO SLOT", Vec4{0.48f, 0.94f, 0.62f, 1.0f});
                    }
                } else if (ctx.saveload_lay.slots[si].load_btn.contains(mx, my)) {
                    if (bridge::load_match_atomic(world, K_SAVE_SLOTS[si], ctx.match_arena).is_ok()) {
                        sim_bridge.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
                        ui_state.close_modal();
                        toast.show("MATCH LOADED FROM SLOT", Vec4{0.48f, 0.94f, 0.62f, 1.0f});
                    }
                }
            }
        }
        return UiClickOutcome::Consumed;
    }

    // 11. Skirmish Setup Lobby modal
    if (ui_state.is_modal(OverlayModal::Lobby)) {
        if (left_btn) {
            if (!ctx.lobby_lay.panel.contains(mx, my) || ctx.lobby_lay.close_x.contains(mx, my)) {
                ui_state.close_modal();
            } else {
                auto& lobby_cfg = ctx.lobby_cfg;
                if (ctx.lobby_lay.seed_minus_btn.contains(mx, my)) {
                    if (lobby_cfg.map_seed > 1ull) lobby_cfg.map_seed--;
                } else if (ctx.lobby_lay.seed_plus_btn.contains(mx, my)) {
                    lobby_cfg.map_seed++;
                } else if (ctx.lobby_lay.map_type_btn.contains(mx, my)) {
                    lobby_cfg.map_type = static_cast<u8>((lobby_cfg.map_type + 1u) % 4u);
                }
                for (u32 i = 0u; i < 3u; ++i) {
                    if (ctx.lobby_lay.player_count_btns[i].contains(mx, my)) {
                        lobby_cfg.player_count = static_cast<u8>(i + 2u);
                    }
                }
                for (u32 ni = 0u; ni < static_cast<u32>(K_NUM_NATIONS); ++ni) {
                    if (ctx.lobby_lay.nation_btns[ni].contains(mx, my)) {
                        lobby_cfg.player_nation = static_cast<u8>(ni);
                    }
                }
                for (u32 di = 0u; di < 4u; ++di) {
                    if (ctx.lobby_lay.ai_diff_btns[di].contains(mx, my)) {
                        lobby_cfg.ai_difficulty = static_cast<u8>(di);
                    }
                }
                if (ctx.lobby_lay.age_minus_btn.contains(mx, my)) {
                    lobby_cfg.starting_age = (lobby_cfg.starting_age > 0u) ? static_cast<u8>(lobby_cfg.starting_age - 1u) : 7u;
                } else if (ctx.lobby_lay.age_plus_btn.contains(mx, my)) {
                    lobby_cfg.starting_age = static_cast<u8>((lobby_cfg.starting_age + 1u) % 8u);
                }
                for (u32 vi = 0u; vi < 3u; ++vi) {
                    if (ctx.lobby_lay.victory_btns[vi].contains(mx, my)) {
                        lobby_cfg.victory_rules = static_cast<u8>(vi);
                    }
                }
                if (ctx.lobby_lay.launch_btn.contains(mx, my)) {
                    return UiClickOutcome::LaunchConfiguredMatch;
                }
            }
        } else if (right_btn) {
            ui_state.close_modal();
        }
        return UiClickOutcome::Consumed;
    }

    // 12. Top Bar pills
    if (my <= TOP_BAR_HEIGHT) {
        if (left_btn) {
            if (ctx.top_lay.wonders_btn.contains(mx, my)) {
                ui_state.toggle_modal(OverlayModal::Wonders);
            } else if (ctx.top_lay.senate_btn.contains(mx, my)) {
                ui_state.toggle_modal(OverlayModal::Senate);
            } else if (ctx.top_lay.diplo_btn.contains(mx, my)) {
                ui_state.toggle_modal(OverlayModal::Diplomacy);
            } else if (ctx.top_lay.tech_btn.contains(mx, my)) {
                ui_state.toggle_modal(OverlayModal::Tech);
            } else if (ctx.top_lay.age_btn.contains(mx, my)) {
                execute_command_action(bridge::CommandCardAction::AdvanceAge, ctx.exec_ctx);
            } else if (ctx.top_lay.menu_btn.contains(mx, my)) {
                ui_state.toggle_modal(OverlayModal::Pause);
            }
        }
        return UiClickOutcome::Consumed;
    }

    // 13. Bottom-Center Tactical Bar (Control Groups [1..9] & Formation pills)
    {
        const float tbar_w = 436.0f;
        const float tbar_x = (static_cast<float>(ctx.win_w) - tbar_w) * 0.5f;
        const float tbar_y = static_cast<float>(ctx.win_h) - 62.0f - 8.0f - 28.0f;
        if (left_btn && UiRect{tbar_x, tbar_y, tbar_w, 24.0f}.contains(mx, my)) {
            bool handled_tbar = false;
            float gx_pill = tbar_x;
            for (u32 grp = 1u; grp <= 9u; ++grp) {
                if (hud.control_group_size(grp) == 0u) continue;
                if (UiRect{gx_pill, tbar_y, 44.0f, 22.0f}.contains(mx, my)) {
                    (void)hud.recall_control_group(grp, sim_bridge.front());
                    float cx_g = 0.0f, cz_g = 0.0f;
                    if (hud.control_group_centroid(grp, sim_bridge.front(), cx_g, cz_g)) {
                        cam.target_x = cx_g;
                        cam.target_z = cz_g;
                    }
                    handled_tbar = true;
                    break;
                }
                gx_pill += 48.0f;
            }
            if (!handled_tbar && hud.selection().count > 1u) {
                static constexpr FormationType K_FORMS[4] = {
                    FormationType::Line, FormationType::Wedge, FormationType::Box, FormationType::Column
                };
                const float fstart_x = tbar_x + tbar_w - 4.0f * 46.0f;
                for (u32 fi = 0u; fi < 4u; ++fi) {
                    if (UiRect{fstart_x + static_cast<float>(fi) * 46.0f, tbar_y, 42.0f, 22.0f}.contains(mx, my)) {
                        ctx.current_formation = K_FORMS[fi];
                        handled_tbar = true;
                        break;
                    }
                }
            }
            if (handled_tbar) return UiClickOutcome::Consumed;
        }
    }

    // 14. Bottom-Right 3x4 Command Card
    const UiRect& cc = ctx.top_lay.command_card;
    if (cc.contains(mx, my)) {
        if (left_btn && ctx.cmd_slots != nullptr) {
            const float pad = 6.0f;
            const float hdr_h = 18.0f;
            const float cell_w = (cc.w - pad * 5.0f) / 4.0f;
            const float cell_h = (cc.h - hdr_h - pad * 4.0f) / 3.0f;
            for (u32 idx = 0u; idx < bridge::HUD_COMMAND_CARD_SLOTS; ++idx) {
                const u32 col = idx % 4u;
                const u32 row = idx / 4u;
                const float bx = cc.x + pad + static_cast<float>(col) * (cell_w + pad);
                const float by = cc.y + hdr_h + pad + static_cast<float>(row) * (cell_h + pad);
                if (UiRect{bx, by, cell_w, cell_h}.contains(mx, my)) {
                    execute_command_action(ctx.cmd_slots[idx].action, ctx.exec_ctx);
                    break;
                }
            }
        }
        return UiClickOutcome::Consumed;
    }

    return UiClickOutcome::NotHandled;
}

} // namespace ron::app
