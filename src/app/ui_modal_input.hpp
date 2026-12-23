#pragma once
// DOMINION 2026 — UI Modal & HUD Mouse-Down Input Router (Ticket T0.6 / VS-05)
// GLAD/SDL3-free mouse click dispatcher for PostMatch, all 11 modals/screens,
// TopBar, Tactical Bar (control groups + formations), and the 3x4 Command Card.

#include "app/app_state.hpp"
#include "app/command_executor.hpp"
#include "app/hud_catalog.hpp"
#include "app/ui_modals.hpp"
#include "bridge/campaign_ctw.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/replay_save.hpp"
#include "bridge/sim_bridge.hpp"
#include "core/arena.hpp"
#include "render/camera_rts.hpp"
#include "sim/sim_world.hpp"

namespace ron::app {

inline constexpr const char* K_SAVE_SLOTS[6] = {
    "quicksave.dn26", "save_slot_1.dn26", "save_slot_2.dn26",
    "save_slot_3.dn26", "save_slot_4.dn26", "save_slot_5.dn26"
};

enum class UiClickOutcome : u8 {
    NotHandled            = 0u,
    Consumed              = 1u,
    QuitRequested         = 2u,
    RestartMatch          = 3u,
    RestartMatchToLobby   = 4u,
    LaunchConfiguredMatch = 5u,
    LaunchCtwInvasion     = 6u,
};

struct UiMouseDownContext {
    AppUiState&                  ui_state;
    SimWorld&                    world;
    bridge::SimBridge&           sim_bridge;
    bridge::RtsHudController&    hud;
    bridge::SfxMixer64& sfx_mixer;
    bridge::SkirmishLobbyConfig& lobby_cfg;
    bridge::CtwCampaignState&    ctw_state;
    MemoryArena&                 match_arena;
    HudToast&                    toast;
    render::CameraRts&           cam;
    FormationType&               current_formation;
    CommandExecContext&          exec_ctx;
    const bridge::CommandCardSlot* cmd_slots;
    int                          active_players;
    int                          win_w;
    int                          win_h;
    bool&                        mmb_panning;
    float&                       setting_master_vol;
    float&                       setting_music_vol;
    float&                       setting_sfx_vol;
    bool&                        setting_edge_scroll;
    float&                       setting_cam_speed;

    const TopBarLayout&          top_lay;
    const TechModalLayout&       tech_lay;
    const DiploModalLayout&      diplo_lay;
    const SenateModalLayout&     senate_lay;
    const LobbyModalLayout&      lobby_lay;
    const PostMatchLayout&       post_lay;
    const MainMenuLayout&        main_lay;
    const CtwModalLayout&        ctw_lay;
    const WondersModalLayout&    wonders_lay;
    const PauseMenuLayout&       pause_lay;
    const SettingsModalLayout&   settings_lay;
    const SaveLoadModalLayout&   saveload_lay;
};

[[nodiscard]] UiClickOutcome handle_ui_mouse_down(
    const UiMouseDownContext& ctx,
    float mx,
    float my,
    bool left_btn,
    bool right_btn,
    bool middle_btn);

} // namespace ron::app
