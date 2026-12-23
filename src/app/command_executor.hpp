#pragma once
// DOMINION 2026 — Command Card Action Executor (Ticket T0.5 / VS-04)
// Executes CommandCardAction orders against SimWorld, RtsHudController, and AppUiState.

#include "app/app_state.hpp"
#include "app/hud_catalog.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/sim_bridge.hpp"
#include "render/camera_rts.hpp"
#include "sim/sim_world.hpp"

namespace ron::app {

struct CommandExecContext {
    bridge::RtsHudController& hud;
    SimWorld&                 world;
    bridge::SimBridge&        sim_bridge;
    u8                        local_pid;
    HudToast&                 toast;
    FormationType&            current_formation;
    render::CameraRts&        cam;
    u32&                      idle_cit_cursor;
    AppUiState&               ui_state;
};

void execute_command_action(bridge::CommandCardAction act, CommandExecContext& ex);

} // namespace ron::app
