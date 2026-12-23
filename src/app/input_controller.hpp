#pragma once
// DOMINION 2026 — SDL3 Input Controller (Ticket T0.9 / VS-08)
// Handles SDL3 event polling, window focus-loss/minimize safety (Alt-Tab stuck-input fix),
// UI/modal/minimap/world mouse & keyboard routing, and camera pan/edge-scroll input.

#include "app/app_state.hpp"
#include "app/command_executor.hpp"
#include "app/hud_catalog.hpp"
#include "app/ui_modals.hpp"
#include "bridge/campaign_ctw.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/sim_bridge.hpp"
#include "core/arena.hpp"
#include "render/camera_rts.hpp"
#include "render/height_sampler.hpp"
#include "render/minimap_renderer.hpp"
#include "render/rmath.hpp"
#include "sim/sim_world.hpp"

#include <SDL3/SDL.h>

namespace ron::app {

enum class InputFrameAction : u8 {
    None = 0u,
    Quit = 1u,
    RestartMatch = 2u,
    RestartMatchToLobby = 3u,
    LaunchConfiguredMatch = 4u,
    LaunchCtwInvasion = 5u,
};

struct InputFrameContext {
    AppUiState& ui_state;
    SimWorld& world;
    bridge::SimBridge& sim_bridge;
    bridge::RtsHudController& hud;
    bridge::SfxMixer64& sfx_mixer;
    bridge::SkirmishLobbyConfig& lobby_cfg;
    bridge::CtwCampaignState& ctw_state;
    MemoryArena& match_arena;
    HudToast& toast;
    OrderMarker& order_marker;
    TacticalAlertFeed& alert_feed;
    render::CameraRts& cam;
    const render::HeightSampler& sampler;
    const render::Mat4& last_inv_vp;
    const render::PxRect& minimap_rect;
    FormationType& current_formation;
    CommandExecContext& exec_ctx;
    const bridge::CommandCardSlot* cmd_slots;
    int active_players{2};
    int win_w{1280};
    int win_h{720};
    float p0_x{0.0f};
    float p0_z{0.0f};
    Uint64 now{0};
    Uint64 perf_freq{1};
    bool& fog_enabled;
    bool& territory_enabled;
    u32& idle_cit_cursor;
    u32& market_commodity;
    Uint64& last_group_tap_t;
    u32& last_group_tap_idx;
    float& mouse_x;
    float& mouse_y;
    bool& lmb_down;
    bool& mmb_panning;
    bool& dragging_minimap;
    bool& rmb_drag_active;
    float& drag_start_x;
    float& drag_start_y;
    float& rmb_drag_wx;
    float& rmb_drag_wz;
    float& setting_master_vol;
    float& setting_music_vol;
    float& setting_sfx_vol;
    bool& setting_edge_scroll;
    float& setting_cam_speed;
    const TopBarLayout& top_lay;
    const TechModalLayout& tech_lay;
    const DiploModalLayout& diplo_lay;
    const SenateModalLayout& senate_lay;
    const LobbyModalLayout& lobby_lay;
    const PostMatchLayout& post_lay;
    const MainMenuLayout& main_lay;
    const CtwModalLayout& ctw_lay;
    const WondersModalLayout& wonders_lay;
    const PauseMenuLayout& pause_lay;
    const SettingsModalLayout& settings_lay;
    const SaveLoadModalLayout& saveload_lay;
};

struct InputFrameResult {
    render::CameraInput cam_in{};
    bool quit{false};
    bool restart_match{false};
    bool restart_to_lobby{false};
    bool launch_configured{false};
    bool launch_ctw_invasion{false};
    bool toggle_debug_overlay{false};
    bool force_shader_reload{false};
    bool reset_scenario{false};
};

InputFrameResult process_input_frame(InputFrameContext& c);

} // namespace ron::app
