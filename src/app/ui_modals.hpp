#pragma once
// DOMINION 2026 — Single-Source Modal & HUD Layout Geometry (Ticket T0.4 / VS-03)
// Shared by both SDL input hit-testing and HudRenderer drawing so click rects
// and draw rects can never drift out of sync.

#include "app/app_state.hpp"
#include "bridge/campaign_ctw.hpp"
#include "sim/buildings_tech.hpp"

namespace ron::app {

inline constexpr float TOP_BAR_HEIGHT = 40.0f;

struct TopBarLayout {
    UiRect minimap{};
    UiRect command_card{};
    UiRect menu_btn{};
    UiRect age_btn{};
    UiRect tech_btn{};
    UiRect diplo_btn{};
    UiRect senate_btn{};
    UiRect wonders_btn{};
};

struct MainMenuLayout {
    UiRect panel{};
    UiRect buttons[6]{};
};

struct PauseMenuLayout {
    UiRect panel{};
    UiRect buttons[6]{};
};

struct SettingsVolumeRow {
    float  row_y = 0.0f;
    UiRect minus_btn{};
    UiRect plus_btn{};
    UiRect track{};
};

struct SettingsModalLayout {
    UiRect            panel{};
    UiRect            close_x{};
    UiRect            close_btn{};
    SettingsVolumeRow vol_rows[3]{}; // 0=Master, 1=Music, 2=SFX
    UiRect            edge_scroll_btn{};
    UiRect            cam_speed_btn{};
    float             value_x = 0.0f;
};

struct SaveLoadSlotRow {
    float  row_y = 0.0f;
    UiRect row_bg{};
    UiRect save_btn{};
    UiRect load_btn{};
};

struct SaveLoadModalLayout {
    UiRect          panel{};
    UiRect          close_x{};
    UiRect          close_btn{};
    SaveLoadSlotRow slots[6]{};
};

struct TechModalLayout {
    UiRect panel{};
    UiRect close_x{};
    float  col_w = 0.0f;
    float  row_h = 0.0f;
    UiRect track_cells[4][4]{}; // [track][tier] -> tech id tr*4 + tier
    UiRect future_cells[4]{};   // tech id 16 + tr
    UiRect internal_cells[4]{}; // tech id 20 + tr
};

struct DiploPlayerRow {
    float  row_y = 0.0f;
    UiRect row_bg{};
    UiRect ally_btn{};
    UiRect peace_btn{};
    UiRect war_btn{};
    UiRect tribute_btn{};
};

struct DiploModalLayout {
    UiRect         panel{};
    UiRect         close_x{};
    DiploPlayerRow rows[MAX_PLAYERS]{};
};

struct SenateModalLayout {
    UiRect panel{};
    UiRect close_x{};
    UiRect build_senate_btn{};
    float  col_w = 0.0f;
    float  row_h = 0.0f;
    UiRect gov_cards[3][2]{}; // [era][side]
};

struct LobbyModalLayout {
    UiRect panel{};
    UiRect close_x{};
    float  value_x = 0.0f;
    UiRect seed_minus_btn{};
    UiRect seed_plus_btn{};
    UiRect map_type_btn{};
    UiRect player_count_btns[3]{}; // 2P, 3P, 4P
    UiRect nation_btns[12]{};      // 2 rows x 6 cols
    UiRect power_preview{};
    UiRect ai_diff_btns[4]{};
    UiRect age_minus_btn{};
    UiRect age_plus_btn{};
    UiRect victory_btns[3]{};
    UiRect launch_btn{};
};

struct WondersModalLayout {
    UiRect panel{};
    UiRect close_x{};
    float  col_w = 0.0f;
    float  row_h = 0.0f;
    UiRect cards[NUM_WONDER_TYPES]{}; // index 0..NUM_WONDER_TYPES-1 -> WonderType(idx+1)
};

struct CtwModalLayout {
    UiRect panel{};
    UiRect close_x{};
    UiRect map_rect{};
    UiRect details_panel{};
    UiRect territory_nodes[bridge::CTW_NUM_TERRITORIES]{};
    UiRect cycle_nation_btn{};
    UiRect save_btn{};
    UiRect load_btn{};
    UiRect new_campaign_btn{};
    UiRect sabotage_btn{};
    UiRect nuke_btn{};
    UiRect raze_btn{};
    UiRect invade_btn{};
};

struct PostMatchLayout {
    UiRect panel{};
    UiRect play_btn{};
    UiRect setup_btn{};
    UiRect quit_btn{};
};

[[nodiscard]] TopBarLayout        compute_top_bar_layout(int win_w, int win_h) noexcept;
[[nodiscard]] MainMenuLayout      compute_main_menu_layout(int win_w, int win_h) noexcept;
[[nodiscard]] PauseMenuLayout     compute_pause_menu_layout(int win_w, int win_h) noexcept;
[[nodiscard]] SettingsModalLayout compute_settings_modal_layout(int win_w, int win_h) noexcept;
[[nodiscard]] SaveLoadModalLayout compute_saveload_modal_layout(int win_w, int win_h) noexcept;
[[nodiscard]] TechModalLayout     compute_tech_modal_layout(int win_w, int win_h) noexcept;
[[nodiscard]] DiploModalLayout    compute_diplo_modal_layout(int win_w, int win_h) noexcept;
[[nodiscard]] SenateModalLayout   compute_senate_modal_layout(int win_w, int win_h) noexcept;
[[nodiscard]] LobbyModalLayout    compute_lobby_modal_layout(int win_w, int win_h) noexcept;
[[nodiscard]] WondersModalLayout  compute_wonders_modal_layout(int win_w, int win_h) noexcept;
[[nodiscard]] CtwModalLayout      compute_ctw_modal_layout(int win_w, int win_h) noexcept;
[[nodiscard]] PostMatchLayout     compute_post_match_layout(int win_w, int win_h) noexcept;

// Pure hit-test helpers returning -1 on miss
[[nodiscard]] int hit_test_main_menu(const MainMenuLayout& l, float mx, float my) noexcept;
[[nodiscard]] int hit_test_pause_menu(const PauseMenuLayout& l, float mx, float my) noexcept;
[[nodiscard]] int hit_test_tech_modal(const TechModalLayout& l, float mx, float my) noexcept;
[[nodiscard]] int hit_test_wonders_modal(const WondersModalLayout& l, float mx, float my) noexcept;
[[nodiscard]] int hit_test_ctw_territory(const CtwModalLayout& l, float mx, float my) noexcept;

} // namespace ron::app
