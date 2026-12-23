#pragma once
// DOMINION 2026 — App Screen & Overlay State Machine (Ticket T0.4 / VS-03)
// Single-source-of-truth state replacing 10 scattered boolean modal flags.

#include "core/types.hpp"

namespace ron::app {

enum class ScreenState : u8 {
    MainMenu = 0u,
    CtwMap   = 1u,
    InMatch  = 2u,
};

enum class OverlayModal : u8 {
    None      = 0u,
    Pause     = 1u,
    Settings  = 2u,
    SaveLoad  = 3u,
    Tech      = 4u,
    Diplomacy = 5u,
    Senate    = 6u,
    Lobby     = 7u,
    Wonders   = 8u,
};

struct UiRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    [[nodiscard]] constexpr bool contains(float px, float py) const noexcept {
        return px >= x && px <= (x + w) && py >= y && py <= (y + h);
    }
};

struct AppUiState {
    ScreenState  screen              = ScreenState::MainMenu;
    OverlayModal modal               = OverlayModal::None;
    bool         paused              = false;
    bool         in_ctw_battle       = false;
    bool         ctw_battle_resolved = false;
    u8           ctw_selected_terr   = 0xFFu;
    bool         ctw_raze_mode       = false;

    [[nodiscard]] constexpr bool is_main_menu() const noexcept {
        return screen == ScreenState::MainMenu;
    }
    [[nodiscard]] constexpr bool is_ctw_map() const noexcept {
        return screen == ScreenState::CtwMap;
    }
    [[nodiscard]] constexpr bool is_in_match() const noexcept {
        return screen == ScreenState::InMatch;
    }
    [[nodiscard]] constexpr bool is_modal(OverlayModal m) const noexcept {
        return modal == m;
    }
    [[nodiscard]] constexpr bool has_blocking_ui() const noexcept {
        return screen != ScreenState::InMatch || modal != OverlayModal::None;
    }
    [[nodiscard]] constexpr bool sim_paused_by_ui() const noexcept {
        return paused || screen == ScreenState::MainMenu || modal == OverlayModal::Pause;
    }

    constexpr void open_screen(ScreenState s) noexcept {
        screen = s;
        modal  = OverlayModal::None;
    }
    constexpr void open_modal(OverlayModal m) noexcept {
        screen = ScreenState::InMatch;
        modal  = m;
    }
    constexpr void toggle_modal(OverlayModal m) noexcept {
        if (modal == m && screen == ScreenState::InMatch) {
            modal = OverlayModal::None;
        } else {
            open_modal(m);
        }
    }
    constexpr void close_modal() noexcept {
        modal = OverlayModal::None;
    }
    constexpr void close_all_overlays() noexcept {
        screen = ScreenState::InMatch;
        modal  = OverlayModal::None;
    }
};

} // namespace ron::app
