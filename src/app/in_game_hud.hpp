#pragma once
// DOMINION 2026 — In-Game HUD Overlay & World Markers (Ticket T0.8 / VS-07)
// Extracted from dominion_main.cpp Section 7a-7m: world-space overlays/markers
// and in-game HUD chrome (top bar, selection card, tactical bar, command card, alerts).

#include "app/app_state.hpp"
#include "app/hud_catalog.hpp"
#include "app/ui_modals.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/sim_bridge.hpp"
#include "render/height_sampler.hpp"
#include "render/hud_renderer.hpp"
#include "render/minimap_renderer.hpp"
#include "render/rmath.hpp"

namespace ron::app {

struct InGameHudContext {
    const bridge::RenderSnapshot& snap;
    const bridge::RtsHudController& hud;
    const bridge::CommandCardSlot* cmd_slots;
    const render::HeightSampler& sampler;
    const render::Mat4& vp;
    const render::Mat4& inv_vp;
    const render::Vec3& eye;
    const TopBarLayout& top_lay;
    const render::PxRect& minimap_rect;
    const AppUiState& ui_state;
    const OrderMarker& order_marker;
    const HudToast& toast;
    const TacticalAlertFeed& alert_feed;
    FormationType current_formation{FormationType::Line};
    int player_nation{0};
    int win_w{1280};
    int win_h{720};
    float mouse_x{0.0f};
    float mouse_y{0.0f};
    float time_sec{0.0f};
    bool fog_enabled{true};
    bool marks_ready{false};
    bool any_modal_open{false};
    bool lmb_down{false};
    float drag_start_x{0.0f};
    float drag_start_y{0.0f};
    bool rmb_drag_active{false};
    float rmb_drag_wx{0.0f};
    float rmb_drag_wz{0.0f};
};

// World-space 2D markers (implemented in in_game_hud_world.cpp)
void draw_world_hud_markers(render::HudRenderer& hud_gfx, const InGameHudContext& ctx);
void draw_rmb_formation_preview(render::HudRenderer& hud_gfx, const InGameHudContext& ctx);

// In-game HUD chrome (implemented in in_game_hud_chrome.cpp)
void draw_in_game_hud_chrome(render::HudRenderer& hud_gfx, const InGameHudContext& ctx);

} // namespace ron::app
