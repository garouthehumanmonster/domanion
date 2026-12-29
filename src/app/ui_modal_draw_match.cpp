// DOMINION 2026 — Match-Phase Modal Drawers (Ticket T0.7 / VS-06)
// Renders Tech Tree, Post-Match Scoreboard, Diplomacy, Senate, and Skirmish Lobby modals.

#include "app/ui_modal_draw.hpp"
#include "render/hud_art_cells.hpp"
#include "sim/buildings_tech.hpp"

#include <cstdio>

namespace ron::app {

using render::HudButtonDesc;
using render::HudRenderer;
using render::Vec4;

void draw_tech_modal(HudRenderer& hud_gfx,
                     const bridge::RenderSnapshot& snap,
                     const TechModalLayout& tech_lay,
                     int win_w, int win_h, float mouse_x, float mouse_y)
{
    hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
    draw_aoe_panel(hud_gfx, tech_lay.panel.x, tech_lay.panel.y, tech_lay.panel.w, tech_lay.panel.h, ui_theme::ACCENT, ui_theme::SURFACE);
    draw_text_shadow(hud_gfx, tech_lay.panel.x + 18.0f, tech_lay.panel.y + 14.0f, 1.55f, ui_theme::TEXT_PRI,
                     "LIBRARY TECH TREE  [CLICK TO RESEARCH - TAB/ESC CLOSE]");
    draw_close_x_btn(hud_gfx, tech_lay.close_x.x, tech_lay.close_x.y, mouse_x, mouse_y);

    static const char* const K_TRACK_NAMES[4] = { "CIVIC (+BORDERS)", "MILITARY (+POP)", "COMMERCE (+CAP)", "SCIENCE (-COST)" };
    static const Vec4 K_TRACK_COLS[4] = {
        Vec4{0.48f, 0.86f, 1.00f, 1.0f},
        Vec4{0.96f, 0.48f, 0.44f, 1.0f},
        ui_theme::ACCENT,
        Vec4{0.78f, 0.66f, 1.00f, 1.0f},
    };
    const u64 pmask = snap.player_tech_mask[0];

    auto format_compact_cost = [](const ResourceBundle& b, char* buf, size_t cap) {
        static const char K_SYM[6] = { 'F', 'T', 'M', 'O', 'W', 'K' };
        size_t pos = 0u;
        for (u32 i = 0u; i < 6u && pos + 10u < cap; ++i) {
            const i64 v = b.milli[i] / ECON_MILLI_UNIT;
            if (v <= 0) continue;
            const int n = std::snprintf(buf + pos, cap - pos, "%s%c%lld",
                                        (pos > 0u) ? " " : "", K_SYM[i], static_cast<long long>(v));
            if (n > 0) pos += static_cast<size_t>(n);
        }
        if (pos == 0u) std::snprintf(buf, cap, "FREE");
    };

    auto draw_tech_tile = [&](u8 tid, const UiRect& r, bool is_future, Vec4 track_col) {
        const TechSpec& ts = get_tech_spec(tid);
        const bool unlocked = ((pmask & (1ull << tid)) != 0ull);
        const bool prereq_ok = ((pmask & ts.prereq_mask) == ts.prereq_mask) && (snap.player_age[0] >= ts.min_age);
        const bool hov = r.contains(mouse_x, mouse_y);

        const Vec4 bg = unlocked ? Vec4{0.07f, 0.19f, 0.13f, 0.96f}
                      : (prereq_ok ? (hov ? ui_theme::HOVER : ui_theme::ELEVATED)
                                   : Vec4{0.04f, 0.048f, 0.072f, 0.90f});
        const Vec4 top_col = unlocked ? ui_theme::EMERALD
                           : (prereq_ok ? (hov ? ui_theme::ACCENT : track_col)
                                        : Vec4{track_col.x, track_col.y, track_col.z, 0.30f});
        hud_gfx.bevel_panel(r.x, r.y, r.w, r.h, bg, 0.032f, 0.08f);
        hud_gfx.rect(r.x + 7.0f, r.y + 2.0f, r.w - 14.0f, (hov || unlocked) ? 3.0f : 2.0f, top_col);

        draw_text_shadow(hud_gfx, r.x + 8.0f, r.y + 8.0f, 0.98f,
                         unlocked ? Vec4{0.72f, 1.0f, 0.80f, 1.0f} : (prereq_ok ? ui_theme::TEXT_PRI : ui_theme::TEXT_MUTED),
                         tech_display_name(tid));

        char cbuf[96]{};
        if (unlocked) std::snprintf(cbuf, sizeof(cbuf), "RESEARCHED");
        else format_compact_cost(ts.cost, cbuf, sizeof(cbuf));
        draw_text_shadow(hud_gfx, r.x + 8.0f, r.y + 29.0f, 0.86f,
                         unlocked ? ui_theme::EMERALD : (prereq_ok ? ui_theme::ACCENT : ui_theme::TEXT_MUTED), cbuf);

        char abuf[32]{};
        std::snprintf(abuf, sizeof(abuf), "AGE %u+", static_cast<unsigned>(ts.min_age) + 1u);
        draw_text_shadow(hud_gfx, r.x + 8.0f, r.y + 49.0f, 0.88f,
                         is_future ? Vec4{0.82f, 0.72f, 1.0f, 1.0f} : ui_theme::TEXT_SEC, abuf);

        const char* badge = unlocked ? "DONE" : (prereq_ok ? "READY" : "LOCKED");
        const Vec4 bcol   = unlocked ? ui_theme::EMERALD : (prereq_ok ? ui_theme::ACCENT : ui_theme::TEXT_MUTED);
        const float bw = HudRenderer::text_width(badge, 0.84f);
        draw_text_shadow(hud_gfx, r.x + r.w - bw - 8.0f, r.y + 49.0f, 0.84f, bcol, badge);
    };

    static constexpr u32 K_TRACK_CELLS[4] = {
        render::HudArtCell::TechCivic, render::HudArtCell::TechMilitary,
        render::HudArtCell::TechCommerce, render::HudArtCell::TechScience
    };
    for (u32 tr = 0u; tr < 4u; ++tr) {
        const float hx = tech_lay.track_cells[tr][0].x;
        float htx = hx + 4.0f;
        if (hud_gfx.has_art_icons()) {
            hud_gfx.art_icon(hx + 2.0f, tech_lay.panel.y + 44.0f, 18.0f, K_TRACK_CELLS[tr]);
            htx += 22.0f;
        }
        draw_text_shadow(hud_gfx, htx, tech_lay.panel.y + 48.0f, 1.12f, K_TRACK_COLS[tr], K_TRACK_NAMES[tr]);
        for (u32 tier = 0u; tier < 4u; ++tier) {
            const UiRect& cr = tech_lay.track_cells[tr][tier];
            if (tier > 0u) {
                const bool prev_done = ((pmask & (1ull << (tr * 4u + tier - 1u))) != 0ull);
                const float cx = cr.x + cr.w * 0.5f - 1.25f;
                hud_gfx.rect(cx, cr.y - 7.0f, 2.5f, 7.0f,
                             prev_done ? ui_theme::EMERALD : ui_theme::BORDER_HI);
                if (prev_done) {
                    hud_gfx.rect(cx + 0.75f, cr.y - 7.0f, 1.0f, 7.0f,
                                 Vec4{ui_theme::ACCENT.x, ui_theme::ACCENT.y, ui_theme::ACCENT.z, 0.55f});
                }
            }
            draw_tech_tile(static_cast<u8>(tr * 4u + tier), cr, false, K_TRACK_COLS[tr]);
        }
    }
    hud_gfx.rect(tech_lay.panel.x + 16.0f, tech_lay.panel.y + 382.0f, tech_lay.panel.w - 32.0f, 1.0f, ui_theme::BORDER);
    const Vec4 future_col{0.84f, 0.72f, 1.0f, 1.0f};
    draw_text_shadow(hud_gfx, tech_lay.panel.x + 18.0f, tech_lay.panel.y + 390.0f, 1.16f, future_col,
                     "AGE VIII FUTURE TECHNOLOGIES (INFORMATION AGE)");
    for (u32 ft = 0u; ft < 4u; ++ft) {
        draw_tech_tile(static_cast<u8>(16u + ft), tech_lay.future_cells[ft], true, future_col);
    }
    hud_gfx.rect(tech_lay.panel.x + 14.0f, tech_lay.panel.y + 482.0f, tech_lay.panel.w - 28.0f, 2.0f, ui_theme::ACCENT_DIM);
    hud_gfx.rect(tech_lay.panel.x + 14.0f, tech_lay.panel.y + 486.0f, tech_lay.panel.w - 28.0f, 24.0f, ui_theme::CANVAS);
    draw_text_shadow(hud_gfx, tech_lay.panel.x + 20.0f, tech_lay.panel.y + 492.0f, 1.12f, ui_theme::ACCENT,
                     "BUILDING INTERNAL UPGRADES (GRANARY / LUMBER MILL / SMELTER / REFINERY)");
    for (u32 bt = 0u; bt < 4u; ++bt) {
        draw_tech_tile(static_cast<u8>(20u + bt), tech_lay.internal_cells[bt], false, ui_theme::ACCENT);
    }
}

void draw_post_match_modal(HudRenderer& hud_gfx,
                           const bridge::RenderSnapshot& snap,
                           const AppUiState& ui_state,
                           const PostMatchLayout& post_lay,
                           int active_players, int win_w, int win_h,
                           float mouse_x, float mouse_y)
{
    hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
    const bool is_win = (snap.winner_player_id == 0u);
    const bool is_arm = (snap.winner_player_id == 0xFEu);
    const Vec4 title_col = is_win ? ui_theme::EMERALD : (is_arm ? ui_theme::AMBER : ui_theme::CRIMSON);
    const char* title = is_win ? "VICTORY" : (is_arm ? "ARMAGEDDON DRAW" : "DEFEAT");
    draw_aoe_panel(hud_gfx, post_lay.panel.x, post_lay.panel.y, post_lay.panel.w, post_lay.panel.h, title_col, ui_theme::SURFACE);
    const float tw = HudRenderer::text_width(title, 2.6f);
    draw_text_shadow(hud_gfx, post_lay.panel.x + (post_lay.panel.w - tw) * 0.5f, post_lay.panel.y + 20.0f, 2.6f, title_col, title);

    char meta[96]{};
    const u32 total_sec = snap.tick / 20u;
    std::snprintf(meta, sizeof(meta), "MATCH TIME %02u:%02u   |   ARMAGEDDON CLOCK %u   |   %s",
                  total_sec / 60u, total_sec % 60u,
                  static_cast<unsigned>(snap.armageddon_clock),
                  get_age_spec(snap.player_age[0]).name);
    const float mw_txt = HudRenderer::text_width(meta, 1.08f);
    draw_text_shadow(hud_gfx, post_lay.panel.x + (post_lay.panel.w - mw_txt) * 0.5f, post_lay.panel.y + 62.0f, 1.08f, ui_theme::TEXT_SEC, meta);
    hud_gfx.rect(post_lay.panel.x + 20.0f, post_lay.panel.y + 84.0f, post_lay.panel.w - 40.0f, 1.0f, ui_theme::BORDER);

    draw_text_shadow(hud_gfx, post_lay.panel.x + 28.0f, post_lay.panel.y + 96.0f, 1.00f, ui_theme::TEXT_MUTED,
                     "EMPIRE               AGE     SCORE    TERR    CITIES   WP");
    for (u32 p = 0u; p < static_cast<u32>(active_players) && p < MAX_PLAYERS; ++p) {
        const float ry = post_lay.panel.y + 118.0f + static_cast<float>(p) * 46.0f;
        const bool p_won = (snap.winner_player_id == p);
        const Vec4 row_bg  = p_won ? Vec4{0.07f, 0.18f, 0.12f, 0.94f} : ui_theme::ELEVATED;
        const Vec4 row_acc = p_won ? ui_theme::EMERALD : (p == 0u ? ui_theme::ACCENT : ui_theme::BORDER_HI);
        hud_gfx.bevel_panel(post_lay.panel.x + 22.0f, ry, post_lay.panel.w - 44.0f, 38.0f, row_bg, 0.025f, 0.06f);
        hud_gfx.rect(post_lay.panel.x + 25.0f, ry + 5.0f, 3.0f, 28.0f, row_acc);
        const float tpct = (static_cast<float>(snap.player_territory_cells[p]) / static_cast<float>(bridge::BRIDGE_OVERLAY_CELLS)) * 100.0f;
        char erow[128]{};
        std::snprintf(erow, sizeof(erow), "P%u %-10s%-5s   %u      %4u    %4.1f%%    %u/%u     %u",
                      p + 1u,
                      K_NATIONS[snap.player_nation[p] % K_NUM_NATIONS].name,
                      (p == 0u) ? "[YOU]" : (p_won ? "[WIN]" : ""),
                      static_cast<unsigned>(snap.player_age[p] + 1u),
                      snap.player_score[p],
                      tpct,
                      static_cast<unsigned>(snap.player_cities_owned[p]),
                      static_cast<unsigned>(snap.player_city_limit[p]),
                      static_cast<unsigned>(snap.player_wonder_points[p]));
        draw_text_shadow(hud_gfx, post_lay.panel.x + 30.0f, ry + 12.0f, 1.06f,
                         p_won ? ui_theme::EMERALD : (p == 0u ? ui_theme::TEXT_PRI : ui_theme::TEXT_SEC), erow);
    }

    auto draw_vbtn = [&](const UiRect& r, const char* lbl, bool acc, Vec4 acol) {
        HudButtonDesc vb{};
        vb.x = r.x; vb.y = r.y; vb.w = r.w; vb.h = r.h;
        vb.label = lbl; vb.enabled = true; vb.accent = acc; vb.accent_color = acol;
        vb.hovered = r.contains(mouse_x, mouse_y);
        hud_gfx.draw_button(vb);
    };
    draw_vbtn(post_lay.play_btn,  ui_state.in_ctw_battle ? "WORLD MAP [CTW]" : "[R] PLAY AGAIN", true,  ui_theme::EMERALD);
    draw_vbtn(post_lay.setup_btn, "SKIRMISH SETUP",  false, ui_theme::ACCENT);
    draw_vbtn(post_lay.quit_btn,  "[ESC] QUIT",      true,  ui_theme::CRIMSON);
}

void draw_diplo_modal(HudRenderer& hud_gfx,
                      const bridge::RenderSnapshot& snap,
                      const DiploModalLayout& diplo_lay,
                      int active_players, int win_w, int win_h,
                      float mouse_x, float mouse_y)
{
    hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
    draw_aoe_panel(hud_gfx, diplo_lay.panel.x, diplo_lay.panel.y, diplo_lay.panel.w, diplo_lay.panel.h, ui_theme::ACCENT, ui_theme::SURFACE);
    draw_text_shadow(hud_gfx, diplo_lay.panel.x + 18.0f, diplo_lay.panel.y + 14.0f, 1.55f, ui_theme::TEXT_PRI,
                     "DIPLOMACY & EMPIRE SCOREBOARD  [F2 / ESC CLOSE]");
    draw_close_x_btn(hud_gfx, diplo_lay.close_x.x, diplo_lay.close_x.y, mouse_x, mouse_y);

    static const char* const K_GOV_NAMES[7] = { "NONE", "DESPOTISM", "REPUBLIC", "MONARCHY", "DEMOCRACY", "SOCIALISM", "CAPITALISM" };
    static const char* const K_DIP_NAMES[3] = { "[WAR]", "[PEACE]", "[ALLY]" };
    const bool can_trib = (snap.player_resources[0][4] >= 100);
    for (u32 p = 0u; p < static_cast<u32>(active_players) && p < MAX_PLAYERS; ++p) {
        const auto& dr = diplo_lay.rows[p];
        const u8 dip = static_cast<u8>((snap.diplomacy_row[0] >> (p * 2u)) & 3u);
        const float tpct = (static_cast<float>(snap.player_territory_cells[p]) / static_cast<float>(bridge::BRIDGE_OVERLAY_CELLS)) * 100.0f;
        const Vec4 dip_acc = (p == 0u) ? ui_theme::EMERALD
                           : (dip == 2u ? ui_theme::EMERALD : (dip == 1u ? Vec4{0.45f, 0.84f, 1.0f, 1.0f} : ui_theme::CRIMSON));
        hud_gfx.bevel_panel(dr.row_bg.x, dr.row_bg.y, dr.row_bg.w, dr.row_bg.h, ui_theme::ELEVATED, 0.025f, 0.06f);
        hud_gfx.rect(dr.row_bg.x + 4.0f, dr.row_bg.y + 5.0f, 3.0f, dr.row_bg.h - 10.0f, dip_acc);

        char row1[96]{}, row2[96]{};
        std::snprintf(row1, sizeof(row1), "P%u %-9s  |  AGE %u  |  SCORE %4u  |  %s",
                      p + 1u, K_NATIONS[snap.player_nation[p] % K_NUM_NATIONS].name,
                      static_cast<unsigned>(snap.player_age[p] + 1u), snap.player_score[p],
                      (p == 0u) ? "[YOU]" : K_DIP_NAMES[dip % 3u]);
        std::snprintf(row2, sizeof(row2), "TERR %4.1f%%  |  CIT %u/%u  |  WP %u  |  GOV: %-10s",
                      tpct, static_cast<unsigned>(snap.player_cities_owned[p]),
                      static_cast<unsigned>(snap.player_city_limit[p]),
                      static_cast<unsigned>(snap.player_wonder_points[p]),
                      K_GOV_NAMES[snap.player_government[p] % 7u]);
        const Vec4 rcol = (p == 0u) ? Vec4{0.48f, 0.95f, 0.56f, 1.0f}
                        : (dip == 0u ? Vec4{1.0f, 0.48f, 0.42f, 1.0f} : Vec4{0.55f, 0.88f, 1.0f, 1.0f});
        float dtx = diplo_lay.panel.x + 28.0f;
        if (p > 0u && hud_gfx.has_art_icons()) {
            const u32 dcell = (dip == 2u) ? render::HudArtCell::DiploAlliance
                            : (dip == 1u ? render::HudArtCell::DiploPeace : render::HudArtCell::DiploWar);
            hud_gfx.art_icon(diplo_lay.panel.x + 24.0f, dr.row_y + 7.0f, 22.0f, dcell);
            dtx = diplo_lay.panel.x + 54.0f;
        }
        draw_text_shadow(hud_gfx, dtx, dr.row_y + 3.0f, 1.12f, rcol, row1);
        draw_text_shadow(hud_gfx, dtx, dr.row_y + 22.0f, 0.98f, Vec4{0.76f, 0.82f, 0.90f, 0.95f}, row2);

        if (p > 0u) {
            auto mk_btn = [&](const UiRect& r, const char* lbl, bool active, bool en, bool acc, Vec4 acc_col) {
                HudButtonDesc b{};
                b.x = r.x; b.y = r.y; b.w = r.w; b.h = r.h;
                b.label = lbl; b.enabled = en; b.active = active;
                b.hovered = r.contains(mouse_x, mouse_y);
                b.accent = acc; b.accent_color = acc_col;
                hud_gfx.draw_button(b);
            };
            mk_btn(dr.ally_btn,    "ALLY",        dip == 2u, true,     false, Vec4{0.35f, 0.92f, 0.52f, 1.0f});
            mk_btn(dr.peace_btn,   "PEACE",       dip == 1u, true,     false, Vec4{0.45f, 0.84f, 1.0f, 1.0f});
            mk_btn(dr.war_btn,     "WAR",         dip == 0u, true,     true,  Vec4{0.92f, 0.34f, 0.28f, 1.0f});
            mk_btn(dr.tribute_btn, "TRIBUTE +100",false,     can_trib, true,  Vec4{0.96f, 0.82f, 0.34f, 1.0f});
        }
    }
    draw_text_shadow(hud_gfx, diplo_lay.panel.x + 18.0f, diplo_lay.panel.y + diplo_lay.panel.h - 28.0f, 1.02f, Vec4{0.78f, 0.84f, 0.94f, 1.0f},
                     "CLICK ALLY / PEACE / WAR / TRIBUTE (+100 WEALTH) TO UPDATE REAL-TIME DIPLOMACY");
}

void draw_senate_modal(HudRenderer& hud_gfx,
                       const bridge::RenderSnapshot& snap,
                       const SenateModalLayout& senate_lay,
                       int win_w, int win_h, float mouse_x, float mouse_y)
{
    hud_gfx.rect(0.0f, TOP_BAR_HEIGHT, static_cast<float>(win_w), static_cast<float>(win_h) - TOP_BAR_HEIGHT, Vec4{0.02f, 0.03f, 0.05f, 0.54f});
    draw_aoe_panel(hud_gfx, senate_lay.panel.x, senate_lay.panel.y, senate_lay.panel.w, senate_lay.panel.h, Vec4{0.85f, 0.72f, 0.36f, 0.96f}, Vec4{0.05f, 0.07f, 0.12f, 0.96f});
    draw_text_shadow(hud_gfx, senate_lay.panel.x + 18.0f, senate_lay.panel.y + 14.0f, 1.6f, Vec4{0.98f, 0.90f, 0.42f, 1.0f},
                     "SENATE GOVERNMENT COUNCIL  [1..6 OR CLICK - F4 / ESC CLOSE]");
    draw_close_x_btn(hud_gfx, senate_lay.close_x.x, senate_lay.close_x.y, mouse_x, mouse_y);

    struct GovCardInfo { GovernmentType gov; const char* name; const char* hk; const char* desc; };
    static const GovCardInfo K_GOV_CARDS[3][2] = {
        { { GovernmentType::Despotism,  "DESPOTISM",  "1", "CLASSICAL: -15% MILITARY COST + DESPOT PATRIOT" },
          { GovernmentType::Republic,   "REPUBLIC",   "2", "CLASSICAL: +20% COMMERCE CAP + SENATOR PATRIOT" } },
        { { GovernmentType::Monarchy,   "MONARCHY",   "3", "GUNPOWDER: +25% CAVALRY/FORT + MONARCH PATRIOT" },
          { GovernmentType::Democracy,  "DEMOCRACY",  "4", "GUNPOWDER: -20% TECH COST + PRESIDENT PATRIOT" } },
        { { GovernmentType::Socialism,  "SOCIALISM",  "5", "MODERN: +25% INDUSTRY/TRAIN + COMRADE PATRIOT" },
          { GovernmentType::Capitalism, "CAPITALISM", "6", "MODERN: +100 OIL/WEALTH + CEO PATRIOT" } },
    };
    const u8 cur_gov = snap.player_government[0];
    for (u32 era = 0u; era < 3u; ++era) {
        for (u32 side = 0u; side < 2u; ++side) {
            const auto& gc = K_GOV_CARDS[era][side];
            const UiRect& cr = senate_lay.gov_cards[era][side];
            const bool is_active = (cur_gov == static_cast<u8>(gc.gov));
            const bool hov = cr.contains(mouse_x, mouse_y);

            HudButtonDesc gb{};
            gb.x = cr.x; gb.y = cr.y; gb.w = cr.w; gb.h = cr.h;
            gb.label = ""; gb.hotkey = gc.hk;
            gb.icon_idx = hud_gfx.has_art_icons() ? 0xFFFFFFFFu : 28u;
            gb.enabled = true; gb.active = is_active; gb.hovered = hov;
            hud_gfx.draw_button(gb);
            hud_gfx.rect(cr.x + 1.0f, cr.y + 2.0f, 3.0f, cr.h - 4.0f,
                         is_active ? ui_theme::EMERALD : (hov ? ui_theme::ACCENT : ui_theme::BORDER_HI));
            if (hud_gfx.has_art_icons()) {
                hud_gfx.art_icon(cr.x + 10.0f, cr.y + 8.0f, 28.0f, render::HudArtCell::GovDespotism + era * 2u + side);
            }

            draw_text_shadow(hud_gfx, cr.x + 44.0f, cr.y + 10.0f, 1.30f,
                             is_active ? Vec4{0.58f, 1.0f, 0.68f, 1.0f} : Vec4{0.98f, 0.94f, 0.80f, 1.0f},
                             gc.name);
            draw_text_shadow(hud_gfx, cr.x + 14.0f, cr.y + 42.0f, 0.94f, Vec4{0.82f, 0.86f, 0.92f, 0.95f}, gc.desc);
            if (is_active) {
                draw_text_shadow(hud_gfx, cr.x + cr.w - 92.0f, cr.y + 12.0f, 1.02f, Vec4{0.44f, 0.98f, 0.56f, 1.0f}, "ACTIVE");
            }
        }
    }

    bool has_patriot = false;
    for (u32 d = 0u; d < snap.entity_count; ++d) {
        const auto& ei = snap.entities[d];
        if (ei.owner() == 0u && ei.model() == bridge::MODEL_ID_PATRIOT) {
            has_patriot = true;
            break;
        }
    }
    char pbuf[96]{};
    if (has_patriot) {
        std::snprintf(pbuf, sizeof(pbuf), "ACTIVE PATRIOT HERO: FIELDED  +15%% NATION AURA");
    } else {
        std::snprintf(pbuf, sizeof(pbuf), "ACTIVE PATRIOT HERO: NONE - ENACT A GOVERNMENT TO SPAWN PATRIOT");
    }
    draw_text_shadow(hud_gfx, senate_lay.panel.x + 18.0f, senate_lay.panel.y + senate_lay.panel.h - 38.0f, 1.04f,
                     has_patriot ? Vec4{0.48f, 0.96f, 0.60f, 1.0f} : Vec4{0.95f, 0.82f, 0.42f, 1.0f}, pbuf);

    HudButtonDesc bsen{};
    bsen.x = senate_lay.build_senate_btn.x; bsen.y = senate_lay.build_senate_btn.y;
    bsen.w = senate_lay.build_senate_btn.w; bsen.h = senate_lay.build_senate_btn.h;
    bsen.label = "BUILD SENATE"; bsen.icon_idx = 0xFFFFFFFFu;
    bsen.enabled = true; bsen.accent = true;
    bsen.hovered = senate_lay.build_senate_btn.contains(mouse_x, mouse_y);
    hud_gfx.draw_button(bsen);
}

void draw_lobby_modal(HudRenderer& hud_gfx,
                      const bridge::SkirmishLobbyConfig& lobby_cfg,
                      const LobbyModalLayout& lobby_lay,
                      int win_w, int win_h, float mouse_x, float mouse_y)
{
    hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
    draw_aoe_panel(hud_gfx, lobby_lay.panel.x, lobby_lay.panel.y, lobby_lay.panel.w, lobby_lay.panel.h, ui_theme::ACCENT, ui_theme::SURFACE);
    draw_text_shadow(hud_gfx, lobby_lay.panel.x + 18.0f, lobby_lay.panel.y + 14.0f, 1.55f, ui_theme::TEXT_PRI,
                     "SKIRMISH SETUP LOBBY  [F10 / ESC CLOSE]");
    draw_close_x_btn(hud_gfx, lobby_lay.close_x.x, lobby_lay.close_x.y, mouse_x, mouse_y);

    static const char* const K_MAP_NAMES[4]   = { "CONTINENTS", "PANGEA", "ARCHIPELAGO", "HIGHLANDS" };
    static const char* const K_DIFF_NAMES[4]  = { "EASY", "MODERATE", "TOUGH", "TOUGHER" };
    static const char* const K_VMODE_NAMES[3] = { "STANDARD", "CONQUEST", "WONDER/70%" };

    auto draw_lbtn = [&](const UiRect& r, const char* lbl, bool active, bool accent = false) {
        HudButtonDesc b{};
        b.x = r.x; b.y = r.y; b.w = r.w; b.h = r.h;
        b.label = lbl; b.enabled = true; b.active = active; b.accent = accent;
        b.center_label = true;
        b.hovered = r.contains(mouse_x, mouse_y);
        b.accent_color = ui_theme::EMERALD;
        hud_gfx.draw_button(b);
    };

    draw_text_shadow(hud_gfx, lobby_lay.panel.x + 22.0f, lobby_lay.panel.y + 62.0f, 1.08f, ui_theme::TEXT_SEC, "MAP SEED / TYPE:");
    draw_lbtn(lobby_lay.seed_minus_btn, "-", false);
    char sbuf[32]{};
    std::snprintf(sbuf, sizeof(sbuf), "%llu", static_cast<unsigned long long>(lobby_cfg.map_seed));
    const float seed_span_x = lobby_lay.seed_minus_btn.x + lobby_lay.seed_minus_btn.w;
    const float seed_span_w = lobby_lay.seed_plus_btn.x - seed_span_x;
    const float seed_tw = HudRenderer::text_width(sbuf, 1.08f);
    draw_text_shadow(hud_gfx, seed_span_x + (seed_span_w - seed_tw) * 0.5f, lobby_lay.panel.y + 63.0f, 1.08f, ui_theme::ACCENT, sbuf);
    draw_lbtn(lobby_lay.seed_plus_btn, "+", false);
    draw_lbtn(lobby_lay.map_type_btn, K_MAP_NAMES[lobby_cfg.map_type % 4u], false);

    draw_text_shadow(hud_gfx, lobby_lay.panel.x + 22.0f, lobby_lay.panel.y + 102.0f, 1.08f, ui_theme::TEXT_SEC, "PLAYERS (2-4):");
    for (u32 i = 0u; i < 3u; ++i) {
        char plbl[16]{};
        std::snprintf(plbl, sizeof(plbl), "%uP", i + 2u);
        draw_lbtn(lobby_lay.player_count_btns[i], plbl, lobby_cfg.player_count == (i + 2u));
    }

    const u32 sel_nat = static_cast<u32>(lobby_cfg.player_nation % K_NUM_NATIONS);
    char nbuf[48]{};
    std::snprintf(nbuf, sizeof(nbuf), "NATION: %s", K_NATIONS[sel_nat].name);
    draw_text_shadow(hud_gfx, lobby_lay.panel.x + 22.0f, lobby_lay.panel.y + 148.0f, 1.04f, ui_theme::ACCENT, nbuf);
    for (u32 ni = 0u; ni < static_cast<u32>(K_NUM_NATIONS); ++ni) {
        draw_lbtn(lobby_lay.nation_btns[ni], K_NATIONS[ni].tag, sel_nat == ni);
    }
    hud_gfx.bevel_panel(lobby_lay.power_preview.x, lobby_lay.power_preview.y, lobby_lay.power_preview.w, lobby_lay.power_preview.h, ui_theme::CANVAS, 0.025f, 0.06f);
    hud_gfx.rect(lobby_lay.power_preview.x + 6.0f, lobby_lay.power_preview.y + 2.0f, lobby_lay.power_preview.w - 12.0f, 2.0f, ui_theme::ACCENT_DIM);
    draw_text_shadow(hud_gfx, lobby_lay.power_preview.x + 10.0f, lobby_lay.power_preview.y + 5.0f, 0.96f, ui_theme::ACCENT, K_NATION_POWERS[sel_nat]);
    draw_text_shadow(hud_gfx, lobby_lay.power_preview.x + 10.0f, lobby_lay.power_preview.y + 20.0f, 0.92f, ui_theme::TEXT_SEC, K_NATIONS[sel_nat].bonus_desc);

    draw_text_shadow(hud_gfx, lobby_lay.panel.x + 22.0f, lobby_lay.panel.y + 248.0f, 1.08f, ui_theme::TEXT_SEC, "AI DIFFICULTY:");
    for (u32 di = 0u; di < 4u; ++di) {
        draw_lbtn(lobby_lay.ai_diff_btns[di], K_DIFF_NAMES[di], lobby_cfg.ai_difficulty == di);
    }

    draw_text_shadow(hud_gfx, lobby_lay.panel.x + 22.0f, lobby_lay.panel.y + 288.0f, 1.08f, ui_theme::TEXT_SEC, "STARTING AGE:");
    draw_lbtn(lobby_lay.age_minus_btn, "<", false);
    const char* age_lbl = get_age_spec(lobby_cfg.starting_age % NUM_AGES).name;
    const float age_span_x = lobby_lay.age_minus_btn.x + lobby_lay.age_minus_btn.w;
    const float age_span_w = lobby_lay.age_plus_btn.x - age_span_x;
    const float age_tw = HudRenderer::text_width(age_lbl, 1.06f);
    draw_text_shadow(hud_gfx, age_span_x + (age_span_w - age_tw) * 0.5f, lobby_lay.panel.y + 289.0f, 1.06f, ui_theme::ACCENT, age_lbl);
    draw_lbtn(lobby_lay.age_plus_btn, ">", false);

    draw_text_shadow(hud_gfx, lobby_lay.panel.x + 22.0f, lobby_lay.panel.y + 328.0f, 1.12f, ui_theme::TEXT_SEC, "VICTORY RULES:");
    for (u32 vi = 0u; vi < 3u; ++vi) {
        draw_lbtn(lobby_lay.victory_btns[vi], K_VMODE_NAMES[vi], lobby_cfg.victory_rules == vi);
    }

    draw_lbtn(lobby_lay.launch_btn, "LAUNCH NEW MATCH", false, true);
}

} // namespace ron::app
