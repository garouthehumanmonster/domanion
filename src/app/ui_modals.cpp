#include "app/ui_modals.hpp"

namespace ron::app {

namespace {
[[nodiscard]] constexpr UiRect centered_panel(int win_w, int win_h, float w, float h) noexcept {
    return UiRect{
        (static_cast<float>(win_w) - w) * 0.5f,
        (static_cast<float>(win_h) - h) * 0.5f,
        w,
        h
    };
}
} // namespace

TopBarLayout compute_top_bar_layout(int win_w, int win_h) noexcept {
    TopBarLayout l{};
    const float fw = static_cast<float>(win_w);
    const float fh = static_cast<float>(win_h);
    l.minimap      = UiRect{ 8.0f, fh - 8.0f - 256.0f, 256.0f, 256.0f };
    l.command_card = UiRect{ fw - 340.0f - 8.0f, fh - 192.0f - 8.0f, 340.0f, 192.0f };

    constexpr float top_y = 7.0f;
    constexpr float btn_h = 26.0f;
    l.menu_btn    = UiRect{ fw - 216.0f,                         top_y, 50.0f,  btn_h };
    l.age_btn     = UiRect{ l.menu_btn.x   - 104.0f - 4.0f,      top_y, 104.0f, btn_h };
    l.tech_btn    = UiRect{ l.age_btn.x    - 86.0f  - 4.0f,      top_y, 86.0f,  btn_h };
    l.diplo_btn   = UiRect{ l.tech_btn.x   - 54.0f  - 4.0f,      top_y, 54.0f,  btn_h };
    l.senate_btn  = UiRect{ l.diplo_btn.x  - 60.0f  - 4.0f,      top_y, 60.0f,  btn_h };
    l.wonders_btn = UiRect{ l.senate_btn.x - 68.0f  - 4.0f,      top_y, 68.0f,  btn_h };
    return l;
}

MainMenuLayout compute_main_menu_layout(int win_w, int win_h) noexcept {
    MainMenuLayout l{};
    l.panel = centered_panel(win_w, win_h, 430.0f, 438.0f);
    const float bx = l.panel.x + 48.0f;
    const float bw = l.panel.w - 96.0f;
    for (u32 i = 0u; i < 6u; ++i) {
        l.buttons[i] = UiRect{ bx, l.panel.y + 102.0f + static_cast<float>(i) * 48.0f, bw, 40.0f };
    }
    return l;
}

PauseMenuLayout compute_pause_menu_layout(int win_w, int win_h) noexcept {
    PauseMenuLayout l{};
    l.panel = centered_panel(win_w, win_h, 360.0f, 370.0f);
    const float bx = l.panel.x + 40.0f;
    const float bw = l.panel.w - 80.0f;
    for (u32 i = 0u; i < 6u; ++i) {
        l.buttons[i] = UiRect{ bx, l.panel.y + 74.0f + static_cast<float>(i) * 46.0f, bw, 38.0f };
    }
    return l;
}

SettingsModalLayout compute_settings_modal_layout(int win_w, int win_h) noexcept {
    SettingsModalLayout l{};
    l.panel     = centered_panel(win_w, win_h, 480.0f, 340.0f);
    l.close_x   = UiRect{ l.panel.x + l.panel.w - 36.0f, l.panel.y + 10.0f, 26.0f, 24.0f };
    l.close_btn = UiRect{ l.panel.x + 150.0f, l.panel.y + l.panel.h - 50.0f, 180.0f, 34.0f };
    l.value_x   = l.panel.x + 230.0f;

    for (u32 i = 0u; i < 3u; ++i) {
        const float ry = l.panel.y + 70.0f + static_cast<float>(i) * 44.0f;
        l.vol_rows[i].row_y     = ry;
        l.vol_rows[i].minus_btn = UiRect{ l.value_x, ry, 36.0f, 26.0f };
        l.vol_rows[i].plus_btn  = UiRect{ l.value_x + 186.0f, ry, 36.0f, 26.0f };
        l.vol_rows[i].track     = UiRect{ l.value_x + 44.0f, ry + 10.0f, 88.0f, 6.0f };
    }
    l.edge_scroll_btn = UiRect{ l.value_x, l.panel.y + 202.0f, 222.0f, 26.0f };
    l.cam_speed_btn   = UiRect{ l.value_x, l.panel.y + 246.0f, 222.0f, 26.0f };
    return l;
}

SaveLoadModalLayout compute_saveload_modal_layout(int win_w, int win_h) noexcept {
    SaveLoadModalLayout l{};
    l.panel     = centered_panel(win_w, win_h, 520.0f, 380.0f);
    l.close_x   = UiRect{ l.panel.x + l.panel.w - 36.0f, l.panel.y + 10.0f, 26.0f, 24.0f };
    l.close_btn = UiRect{ l.panel.x + 170.0f, l.panel.y + l.panel.h - 46.0f, 180.0f, 32.0f };
    for (u32 si = 0u; si < 6u; ++si) {
        const float ry = l.panel.y + 66.0f + static_cast<float>(si) * 42.0f;
        l.slots[si].row_y    = ry;
        l.slots[si].row_bg   = UiRect{ l.panel.x + 18.0f, ry - 2.0f, l.panel.w - 36.0f, 32.0f };
        l.slots[si].save_btn = UiRect{ l.panel.x + 300.0f, ry, 92.0f, 28.0f };
        l.slots[si].load_btn = UiRect{ l.panel.x + 402.0f, ry, 92.0f, 28.0f };
    }
    return l;
}

TechModalLayout compute_tech_modal_layout(int win_w, int win_h) noexcept {
    TechModalLayout l{};
    const float pw = (static_cast<float>(win_w) - 48.0f < 960.0f) ? (static_cast<float>(win_w) - 48.0f) : 960.0f;
    l.panel   = centered_panel(win_w, win_h, pw, 596.0f);
    l.close_x = UiRect{ l.panel.x + l.panel.w - 34.0f, l.panel.y + 8.0f, 26.0f, 24.0f };
    l.col_w   = (l.panel.w - 44.0f) / 4.0f;
    l.row_h   = 70.0f;
    const float cell_w = l.col_w - 6.0f;
    for (u32 tr = 0u; tr < 4u; ++tr) {
        const float cx = l.panel.x + 16.0f + static_cast<float>(tr) * (l.col_w + 4.0f);
        for (u32 tier = 0u; tier < 4u; ++tier) {
            const float cy = l.panel.y + 76.0f + static_cast<float>(tier) * (l.row_h + 7.0f);
            l.track_cells[tr][tier] = UiRect{ cx, cy, cell_w, l.row_h };
        }
        l.future_cells[tr]   = UiRect{ cx, l.panel.y + 412.0f, cell_w, l.row_h };
        l.internal_cells[tr] = UiRect{ cx, l.panel.y + 506.0f, cell_w, l.row_h };
    }
    return l;
}

DiploModalLayout compute_diplo_modal_layout(int win_w, int win_h) noexcept {
    DiploModalLayout l{};
    l.panel   = centered_panel(win_w, win_h, 740.0f, 340.0f);
    l.close_x = UiRect{ l.panel.x + l.panel.w - 34.0f, l.panel.y + 8.0f, 26.0f, 24.0f };
    for (u32 p = 0u; p < MAX_PLAYERS; ++p) {
        const float ry = l.panel.y + 60.0f + static_cast<float>(p) * 52.0f;
        const float by = ry + 4.0f;
        l.rows[p].row_y       = ry;
        l.rows[p].row_bg      = UiRect{ l.panel.x + 14.0f, ry - 4.0f, l.panel.w - 28.0f, 44.0f };
        l.rows[p].ally_btn    = UiRect{ l.panel.x + 412.0f, by, 56.0f,  26.0f };
        l.rows[p].peace_btn   = UiRect{ l.panel.x + 474.0f, by, 62.0f,  26.0f };
        l.rows[p].war_btn     = UiRect{ l.panel.x + 542.0f, by, 56.0f,  26.0f };
        l.rows[p].tribute_btn = UiRect{ l.panel.x + 604.0f, by, 118.0f, 26.0f };
    }
    return l;
}

SenateModalLayout compute_senate_modal_layout(int win_w, int win_h) noexcept {
    SenateModalLayout l{};
    l.panel            = centered_panel(win_w, win_h, 680.0f, 390.0f);
    l.close_x          = UiRect{ l.panel.x + l.panel.w - 34.0f, l.panel.y + 8.0f, 26.0f, 24.0f };
    l.build_senate_btn = UiRect{ l.panel.x + l.panel.w - 180.0f, l.panel.y + l.panel.h - 44.0f, 160.0f, 28.0f };
    l.col_w            = (l.panel.w - 52.0f) * 0.5f;
    l.row_h            = 74.0f;
    for (u32 era = 0u; era < 3u; ++era) {
        for (u32 side = 0u; side < 2u; ++side) {
            const float gx = l.panel.x + 18.0f + static_cast<float>(side) * (l.col_w + 16.0f);
            const float gy = l.panel.y + 74.0f + static_cast<float>(era) * (l.row_h + 10.0f);
            l.gov_cards[era][side] = UiRect{ gx, gy, l.col_w, l.row_h };
        }
    }
    return l;
}

LobbyModalLayout compute_lobby_modal_layout(int win_w, int win_h) noexcept {
    LobbyModalLayout l{};
    l.panel   = centered_panel(win_w, win_h, 620.0f, 460.0f);
    l.close_x = UiRect{ l.panel.x + l.panel.w - 34.0f, l.panel.y + 8.0f, 26.0f, 24.0f };
    l.value_x = l.panel.x + 190.0f;

    l.seed_minus_btn = UiRect{ l.value_x,          l.panel.y + 56.0f, 36.0f,  26.0f };
    l.seed_plus_btn  = UiRect{ l.value_x + 150.0f, l.panel.y + 56.0f, 36.0f,  26.0f };
    l.map_type_btn   = UiRect{ l.value_x + 196.0f, l.panel.y + 56.0f, 190.0f, 26.0f };

    for (u32 i = 0u; i < 3u; ++i) {
        l.player_count_btns[i] = UiRect{ l.value_x + static_cast<float>(i) * 70.0f, l.panel.y + 96.0f, 62.0f, 26.0f };
    }
    for (u32 ni = 0u; ni < 12u; ++ni) {
        l.nation_btns[ni] = UiRect{
            l.value_x + static_cast<float>(ni % 6u) * 66.0f,
            l.panel.y + 134.0f + static_cast<float>(ni / 6u) * 30.0f,
            60.0f,
            24.0f
        };
    }
    l.power_preview = UiRect{ l.panel.x + 22.0f, l.panel.y + 196.0f, l.panel.w - 44.0f, 34.0f };
    for (u32 di = 0u; di < 4u; ++di) {
        l.ai_diff_btns[di] = UiRect{ l.value_x + static_cast<float>(di) * 98.0f, l.panel.y + 242.0f, 92.0f, 26.0f };
    }
    l.age_minus_btn = UiRect{ l.value_x,          l.panel.y + 282.0f, 40.0f, 26.0f };
    l.age_plus_btn  = UiRect{ l.value_x + 220.0f, l.panel.y + 282.0f, 40.0f, 26.0f };
    for (u32 vi = 0u; vi < 3u; ++vi) {
        l.victory_btns[vi] = UiRect{ l.value_x + static_cast<float>(vi) * 130.0f, l.panel.y + 322.0f, 124.0f, 26.0f };
    }
    l.launch_btn = UiRect{ l.panel.x + 170.0f, l.panel.y + l.panel.h - 54.0f, 260.0f, 38.0f };
    return l;
}

WondersModalLayout compute_wonders_modal_layout(int win_w, int win_h) noexcept {
    WondersModalLayout l{};
    l.panel   = centered_panel(win_w, win_h, 760.0f, 530.0f);
    l.close_x = UiRect{ l.panel.x + l.panel.w - 34.0f, l.panel.y + 10.0f, 24.0f, 24.0f };
    l.col_w   = (l.panel.w - 48.0f) * 0.5f;
    l.row_h   = 60.0f;
    for (u32 idx0 = 0u; idx0 < NUM_WONDER_TYPES; ++idx0) {
        const u32 col = idx0 % 2u;
        const u32 row = idx0 / 2u;
        l.cards[idx0] = UiRect{
            l.panel.x + 18.0f + static_cast<float>(col) * (l.col_w + 12.0f),
            l.panel.y + 60.0f + static_cast<float>(row) * (l.row_h + 6.0f),
            l.col_w,
            l.row_h
        };
    }
    return l;
}

CtwModalLayout compute_ctw_modal_layout(int win_w, int win_h) noexcept {
    CtwModalLayout l{};
    l.panel         = centered_panel(win_w, win_h, 840.0f, 560.0f);
    l.close_x       = UiRect{ l.panel.x + l.panel.w - 34.0f, l.panel.y + 10.0f, 24.0f, 24.0f };
    l.map_rect      = UiRect{ l.panel.x + 20.0f, l.panel.y + 62.0f, l.panel.w - 40.0f, 336.0f };
    l.details_panel = UiRect{ l.map_rect.x, l.map_rect.y + l.map_rect.h + 10.0f, l.map_rect.w, 86.0f };

    for (u8 ti = 0u; ti < bridge::CTW_NUM_TERRITORIES; ++ti) {
        const auto& ts = bridge::ctw_territory_spec(ti);
        const float nx = l.map_rect.x + ts.map_x * l.map_rect.w;
        const float ny = l.map_rect.y + ts.map_y * l.map_rect.h;
        l.territory_nodes[ti] = UiRect{ nx - 52.0f, ny - 18.0f, 104.0f, 36.0f };
    }
    const float ops_y = l.details_panel.y + 8.0f;
    l.sabotage_btn     = UiRect{ l.map_rect.x + l.map_rect.w - 310.0f, ops_y, 96.0f,  28.0f };
    l.nuke_btn         = UiRect{ l.map_rect.x + l.map_rect.w - 208.0f, ops_y, 100.0f, 28.0f };
    l.raze_btn         = UiRect{ l.map_rect.x + l.map_rect.w - 102.0f, ops_y, 92.0f,  28.0f };
    l.cycle_nation_btn = UiRect{ l.panel.x + 20.0f,  l.panel.y + l.panel.h - 46.0f, 150.0f, 30.0f };
    l.save_btn         = UiRect{ l.panel.x + 180.0f, l.panel.y + l.panel.h - 46.0f, 110.0f, 30.0f };
    l.load_btn         = UiRect{ l.panel.x + 298.0f, l.panel.y + l.panel.h - 46.0f, 110.0f, 30.0f };
    l.new_campaign_btn = UiRect{ l.panel.x + 416.0f, l.panel.y + l.panel.h - 46.0f, 120.0f, 30.0f };
    l.invade_btn       = UiRect{ l.panel.x + l.panel.w - 230.0f, l.panel.y + l.panel.h - 48.0f, 210.0f, 34.0f };
    return l;
}

PostMatchLayout compute_post_match_layout(int win_w, int win_h) noexcept {
    PostMatchLayout l{};
    l.panel     = centered_panel(win_w, win_h, 580.0f, 390.0f);
    const float by = l.panel.y + l.panel.h - 54.0f;
    l.play_btn  = UiRect{ l.panel.x + 24.0f,  by, 170.0f, 36.0f };
    l.setup_btn = UiRect{ l.panel.x + 205.0f, by, 170.0f, 36.0f };
    l.quit_btn  = UiRect{ l.panel.x + 386.0f, by, 170.0f, 36.0f };
    return l;
}

int hit_test_main_menu(const MainMenuLayout& l, float mx, float my) noexcept {
    for (int i = 0; i < 6; ++i) {
        if (l.buttons[i].contains(mx, my)) return i;
    }
    return -1;
}

int hit_test_pause_menu(const PauseMenuLayout& l, float mx, float my) noexcept {
    for (int i = 0; i < 6; ++i) {
        if (l.buttons[i].contains(mx, my)) return i;
    }
    return -1;
}

int hit_test_tech_modal(const TechModalLayout& l, float mx, float my) noexcept {
    for (u32 tr = 0u; tr < 4u; ++tr) {
        for (u32 tier = 0u; tier < 4u; ++tier) {
            if (l.track_cells[tr][tier].contains(mx, my)) {
                return static_cast<int>(tr * 4u + tier);
            }
        }
        if (l.future_cells[tr].contains(mx, my))   return static_cast<int>(16u + tr);
        if (l.internal_cells[tr].contains(mx, my)) return static_cast<int>(20u + tr);
    }
    return -1;
}

int hit_test_wonders_modal(const WondersModalLayout& l, float mx, float my) noexcept {
    for (u32 i = 0u; i < NUM_WONDER_TYPES; ++i) {
        if (l.cards[i].contains(mx, my)) return static_cast<int>(i + 1u);
    }
    return -1;
}

int hit_test_ctw_territory(const CtwModalLayout& l, float mx, float my) noexcept {
    for (u8 ti = 0u; ti < bridge::CTW_NUM_TERRITORIES; ++ti) {
        if (l.territory_nodes[ti].contains(mx, my)) return static_cast<int>(ti);
    }
    return -1;
}

} // namespace ron::app
