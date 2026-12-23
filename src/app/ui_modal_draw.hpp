#pragma once
// DOMINION 2026 — UI Modal & Screen Drawers (Ticket T0.7 / VS-06)
// Shared 2D HUD primitives plus all 11 modal/screen renderers driven by single-source ui_modals layouts.

#include "app/app_state.hpp"
#include "app/hud_catalog.hpp"
#include "app/ui_modal_input.hpp"
#include "app/ui_modals.hpp"
#include "bridge/campaign_ctw.hpp"
#include "bridge/replay_save.hpp"
#include "bridge/sim_bridge.hpp"
#include "render/hud_renderer.hpp"

namespace ron::app {

// Shared Atmospheric Elevation HUD drawing primitives
void draw_text_shadow(render::HudRenderer& g, float x, float y, float scale,
                      render::Vec4 col, const char* s);

void draw_aoe_panel(render::HudRenderer& g, float x, float y, float w, float h,
                    render::Vec4 accent = ui_theme::ACCENT_DIM,
                    render::Vec4 bg     = ui_theme::SURFACE);

void draw_close_x_btn(render::HudRenderer& g, float x, float y, float mx, float my);

void draw_resource_icon(render::HudRenderer& g, u32 r, float x, float y);

// Match-phase modals (implemented in ui_modal_draw_match.cpp)
void draw_tech_modal(render::HudRenderer& hud_gfx,
                     const bridge::RenderSnapshot& snap,
                     const TechModalLayout& tech_lay,
                     int win_w, int win_h, float mouse_x, float mouse_y);

void draw_post_match_modal(render::HudRenderer& hud_gfx,
                           const bridge::RenderSnapshot& snap,
                           const AppUiState& ui_state,
                           const PostMatchLayout& post_lay,
                           int active_players, int win_w, int win_h,
                           float mouse_x, float mouse_y);

void draw_diplo_modal(render::HudRenderer& hud_gfx,
                      const bridge::RenderSnapshot& snap,
                      const DiploModalLayout& diplo_lay,
                      int active_players, int win_w, int win_h,
                      float mouse_x, float mouse_y);

void draw_senate_modal(render::HudRenderer& hud_gfx,
                       const bridge::RenderSnapshot& snap,
                       const SenateModalLayout& senate_lay,
                       int win_w, int win_h, float mouse_x, float mouse_y);

void draw_lobby_modal(render::HudRenderer& hud_gfx,
                      const bridge::SkirmishLobbyConfig& lobby_cfg,
                      const LobbyModalLayout& lobby_lay,
                      int win_w, int win_h, float mouse_x, float mouse_y);

// Menu, campaign & system modals (implemented in ui_modal_draw_menus.cpp)
void draw_main_menu_screen(render::HudRenderer& hud_gfx,
                           const MainMenuLayout& main_lay,
                           int win_w, int win_h, float mouse_x, float mouse_y);

void draw_wonders_modal(render::HudRenderer& hud_gfx,
                        const bridge::RenderSnapshot& snap,
                        const WondersModalLayout& wonders_lay,
                        int win_w, int win_h, float mouse_x, float mouse_y);

void draw_ctw_map_screen(render::HudRenderer& hud_gfx,
                         const bridge::CtwCampaignState& ctw_state,
                         const AppUiState& ui_state,
                         const CtwModalLayout& ctw_lay,
                         int win_w, int win_h, float mouse_x, float mouse_y);

void draw_pause_modal(render::HudRenderer& hud_gfx,
                      const bridge::RenderSnapshot& snap,
                      const PauseMenuLayout& pause_lay,
                      int player_nation, int win_w, int win_h,
                      float mouse_x, float mouse_y);

void draw_settings_modal(render::HudRenderer& hud_gfx,
                         const SettingsModalLayout& settings_lay,
                         float setting_master_vol,
                         float setting_music_vol,
                         float setting_sfx_vol,
                         bool setting_edge_scroll,
                         float setting_cam_speed,
                         int win_w, int win_h, float mouse_x, float mouse_y);

void draw_saveload_modal(render::HudRenderer& hud_gfx,
                         const SaveLoadModalLayout& saveload_lay,
                         int win_w, int win_h, float mouse_x, float mouse_y);

} // namespace ron::app
