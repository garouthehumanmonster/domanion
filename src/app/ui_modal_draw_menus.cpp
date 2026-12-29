// DOMINION 2026 — Menu, Campaign & System Modal Drawers (Ticket T0.7 / VS-06)
// Shared HUD primitives plus MainMenu, Wonders, CTW World Map, Pause, Settings, and Save/Load drawers.

#include "app/ui_modal_draw.hpp"
#include "render/hud_art_cells.hpp"
#include "sim/buildings_tech.hpp"

#include <algorithm>
#include <cstdio>

namespace ron::app {

using render::HudButtonDesc;
using render::HudRenderer;
using render::Vec4;

void draw_text_shadow(HudRenderer& g, float x, float y, float scale, Vec4 col, const char* s) {
    g.text(x + 1.5f, y + 1.5f, scale, Vec4{0.02f, 0.03f, 0.05f, col.w * 0.85f}, s);
    g.text(x, y, scale, col, s);
}

void draw_aoe_panel(HudRenderer& g, float x, float y, float w, float h, Vec4 accent, Vec4 bg) {
    g.rect(x + 2.0f, y + 3.0f, w, h, Vec4{0.015f, 0.020f, 0.035f, bg.w * 0.55f});
    g.bevel_panel(x, y, w, h, bg, 0.025f, 0.05f);
    g.rect(x + 10.0f, y + 1.0f, std::max(0.0f, w - 20.0f), 1.5f, accent);
}

void draw_close_x_btn(HudRenderer& g, float x, float y, float mx, float my) {
    const bool hov = HudRenderer::hit_test(mx, my, x, y, 26.0f, 24.0f);
    g.rect(x, y, 26.0f, 24.0f, hov ? Vec4{0.52f, 0.14f, 0.14f, 0.98f} : Vec4{0.18f, 0.08f, 0.10f, 0.92f});
    g.rect_outline(x, y, 26.0f, 24.0f, 1.0f, hov ? ui_theme::CRIMSON : Vec4{0.937f, 0.302f, 0.275f, 0.55f});
    draw_text_shadow(g, x + 8.0f, y + 5.0f, 1.30f, ui_theme::TEXT_PRI, "X");
}

void draw_resource_icon(HudRenderer& g, u32 r, float x, float y) {
    static constexpr u32 K_RES_MSDF[6] = { 14u, 15u, 16u, 19u, 17u, 18u };
    static const Vec4 K_RES_TINT[6] = {
        Vec4{0.98f, 0.72f, 0.28f, 1.0f},
        Vec4{0.62f, 0.86f, 0.42f, 1.0f},
        Vec4{0.78f, 0.84f, 0.92f, 1.0f},
        Vec4{0.46f, 0.74f, 1.00f, 1.0f},
        Vec4{1.00f, 0.86f, 0.28f, 1.0f},
        Vec4{0.74f, 0.62f, 1.00f, 1.0f},
    };
    const u32 idx = (r < 6u) ? r : 0u;
    static constexpr u32 K_RES_ART_CELL[6] = {
        render::HudArtCell::ResFood, render::HudArtCell::ResTimber, render::HudArtCell::ResMetal,
        render::HudArtCell::ResOil,  render::HudArtCell::ResWealth, render::HudArtCell::ResKnowledge
    };
    if (g.has_art_icons()) {
        g.art_icon(x - 2.0f, y - 3.0f, 20.0f, K_RES_ART_CELL[idx]);
    } else {
        g.rect(x - 1.0f, y - 2.0f, 18.0f, 18.0f, Vec4{0.10f, 0.12f, 0.16f, 0.94f});
        g.rect_outline(x - 1.0f, y - 2.0f, 18.0f, 18.0f, 1.0f, Vec4{0.66f, 0.54f, 0.28f, 0.82f});
        g.icon(x + 1.0f, y, 14.0f, K_RES_MSDF[idx], K_RES_TINT[idx]);
    }
}

void draw_main_menu_screen(HudRenderer& hud_gfx,
                           const MainMenuLayout& main_lay,
                           int win_w, int win_h, float mouse_x, float mouse_y)
{
    if (hud_gfx.has_title_art()) {
        hud_gfx.title_backdrop(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), Vec4{0.92f, 0.90f, 0.88f, 1.0f});
        hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), Vec4{0.02f, 0.025f, 0.045f, 0.42f});
    } else {
        hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
    }
    draw_aoe_panel(hud_gfx, main_lay.panel.x, main_lay.panel.y, main_lay.panel.w, main_lay.panel.h, ui_theme::ACCENT, Vec4{0.035f, 0.042f, 0.068f, 0.72f});
    const float title_w = HudRenderer::text_width("DOMINION 2026", 2.1f);
    draw_text_shadow(hud_gfx, main_lay.panel.x + (main_lay.panel.w - title_w) * 0.5f, main_lay.panel.y + 24.0f, 2.1f, ui_theme::ACCENT, "DOMINION 2026");
    const float sub_w = HudRenderer::text_width("RISE OF NATIONS EDITION  |  12 NATIONS  |  8 AGES", 1.00f);
    draw_text_shadow(hud_gfx, main_lay.panel.x + (main_lay.panel.w - sub_w) * 0.5f, main_lay.panel.y + 60.0f, 1.00f, ui_theme::TEXT_SEC,
                     "RISE OF NATIONS EDITION  |  12 NATIONS  |  8 AGES");
    hud_gfx.rect(main_lay.panel.x + 36.0f, main_lay.panel.y + 82.0f, main_lay.panel.w - 72.0f, 1.0f, ui_theme::BORDER);
    static constexpr const char* K_MM_BTNS[6] = {
        "CONQUER THE WORLD", "QUICK SKIRMISH", "SKIRMISH SETUP", "LOAD / SAVE GAME", "SETTINGS", "QUIT TO DESKTOP"
    };
    for (u32 bi = 0u; bi < 6u; ++bi) {
        const UiRect& br = main_lay.buttons[bi];
        const bool hov = br.contains(mouse_x, mouse_y);
        const Vec4 bg = (bi == 0u)
            ? (hov ? Vec4{0.26f, 0.21f, 0.09f, 0.98f} : Vec4{0.19f, 0.15f, 0.07f, 0.96f})
            : (hov ? ui_theme::HOVER : ui_theme::ELEVATED);
        const Vec4 bd = (bi == 0u) ? ui_theme::ACCENT : (hov ? ui_theme::ACCENT_DIM : ui_theme::BORDER);
        hud_gfx.panel(br.x, br.y, br.w, br.h, bg, bd, (bi == 0u || hov) ? 1.5f : 1.0f);
        const float tw = HudRenderer::text_width(K_MM_BTNS[bi], 1.18f);
        draw_text_shadow(hud_gfx, br.x + (br.w - tw) * 0.5f, br.y + 12.0f, 1.18f, ui_theme::TEXT_PRI, K_MM_BTNS[bi]);
    }
}

void draw_wonders_modal(HudRenderer& hud_gfx,
                        const bridge::RenderSnapshot& snap,
                        const WondersModalLayout& wonders_lay,
                        int win_w, int win_h, float mouse_x, float mouse_y)
{
    hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
    draw_aoe_panel(hud_gfx, wonders_lay.panel.x, wonders_lay.panel.y, wonders_lay.panel.w, wonders_lay.panel.h, ui_theme::ACCENT, ui_theme::SURFACE);
    char whdr[96]{};
    std::snprintf(whdr, sizeof(whdr), "NATIONAL WONDERS  |  YOUR POINTS: %u / %u WP",
                  static_cast<unsigned>(snap.player_wonder_points[0]),
                  static_cast<unsigned>(WONDER_VICTORY_POINTS_REQUIRED));
    draw_text_shadow(hud_gfx, wonders_lay.panel.x + 20.0f, wonders_lay.panel.y + 18.0f, 1.38f, ui_theme::ACCENT, whdr);
    draw_text_shadow(hud_gfx, wonders_lay.panel.x + 20.0f, wonders_lay.panel.y + 40.0f, 0.92f, ui_theme::TEXT_SEC,
                     "Click any available Wonder to place it on the map. Reach 8 Wonder Points for Wonder Victory.  [ESC CLOSE]");
    draw_close_x_btn(hud_gfx, wonders_lay.close_x.x, wonders_lay.close_x.y, mouse_x, mouse_y);
    for (u32 wi = 1u; wi <= NUM_WONDER_TYPES; ++wi) {
        const auto wt = static_cast<WonderType>(wi);
        const auto& ws = get_wonder_spec(wt);
        const UiRect& cr = wonders_lay.cards[wi - 1u];
        const u8 owner = snap.wonder_owner[wi];
        const bool built_by_me = (owner == 0u);
        const bool taken_other = (owner != 0xFFu && owner != 0u);
        const bool age_ok = (snap.player_age[0] >= ws.min_age);
        const bool avail = (!built_by_me && !taken_other && age_ok);
        const bool hov = avail && cr.contains(mouse_x, mouse_y);
        const Vec4 bg = built_by_me ? Vec4{0.09f, 0.19f, 0.14f, 0.96f}
                      : (hov ? ui_theme::HOVER : (avail ? ui_theme::ELEVATED : ui_theme::CANVAS));
        const Vec4 bd = built_by_me ? ui_theme::EMERALD
                      : (hov ? ui_theme::ACCENT : (taken_other ? ui_theme::CRIMSON : ui_theme::BORDER));
        hud_gfx.panel(cr.x, cr.y, cr.w, cr.h, bg, bd, (hov || built_by_me) ? 1.5f : 1.0f);
        char wtitle[64]{};
        std::snprintf(wtitle, sizeof(wtitle), "%s  [+%u WP]", ws.name, static_cast<unsigned>(ws.wonder_points));
        draw_text_shadow(hud_gfx, cr.x + 10.0f, cr.y + 7.0f, 1.02f, avail ? ui_theme::TEXT_PRI : ui_theme::TEXT_SEC, wtitle);
        draw_text_shadow(hud_gfx, cr.x + 10.0f, cr.y + 25.0f, 0.88f, ui_theme::TEXT_SEC, wonder_bonus_short(wt));
        char wcost[72]{};
        std::snprintf(wcost, sizeof(wcost), "AGE %u  |  F:%lld T:%lld M:%lld W:%lld",
                      static_cast<unsigned>(ws.min_age + 1u),
                      static_cast<long long>(ws.cost.whole_units(ResourceType::Food)),
                      static_cast<long long>(ws.cost.whole_units(ResourceType::Timber)),
                      static_cast<long long>(ws.cost.whole_units(ResourceType::Metal)),
                      static_cast<long long>(ws.cost.whole_units(ResourceType::Wealth)));
        draw_text_shadow(hud_gfx, cr.x + 10.0f, cr.y + 42.0f, 0.84f, ui_theme::TEXT_MUTED, wcost);
        const char* badge = built_by_me ? "BUILT" : (taken_other ? "TAKEN" : (age_ok ? "READY" : "LOCKED"));
        const Vec4 bcol = built_by_me ? ui_theme::EMERALD : (taken_other ? ui_theme::CRIMSON : (age_ok ? ui_theme::ACCENT : ui_theme::TEXT_MUTED));
        const float bw_txt = HudRenderer::text_width(badge, 0.86f);
        draw_text_shadow(hud_gfx, cr.x + cr.w - bw_txt - 10.0f, cr.y + 8.0f, 0.86f, bcol, badge);
    }
}

void draw_ctw_map_screen(HudRenderer& hud_gfx,
                         const bridge::CtwCampaignState& ctw_state,
                         const AppUiState& ui_state,
                         const CtwModalLayout& ctw_lay,
                         int win_w, int win_h, float mouse_x, float mouse_y)
{
    hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
    draw_aoe_panel(hud_gfx, ctw_lay.panel.x, ctw_lay.panel.y, ctw_lay.panel.w, ctw_lay.panel.h, ui_theme::ACCENT, ui_theme::SURFACE);
    char ctw_hdr[112]{};
    const u32 owned_cnt = bridge::ctw_player_territory_count(ctw_state);
    std::snprintf(ctw_hdr, sizeof(ctw_hdr), "CONQUER THE WORLD  |  %s  |  TURN %u  |  TERRITORIES %u / %u",
                  K_NATIONS[ctw_state.player_nation % K_NUM_NATIONS].name,
                  static_cast<unsigned>(ctw_state.turn_number),
                  owned_cnt, bridge::CTW_VICTORY_TERRITORIES);
    draw_text_shadow(hud_gfx, ctw_lay.panel.x + 20.0f, ctw_lay.panel.y + 18.0f, 1.32f, ui_theme::ACCENT, ctw_hdr);
    draw_text_shadow(hud_gfx, ctw_lay.panel.x + 20.0f, ctw_lay.panel.y + 40.0f, 0.92f, ui_theme::TEXT_SEC,
                     ctw_state.campaign_over == 1u ? "WORLD DOMINATION VICTORY! YOUR EMPIRE RULES THE GLOBE."
                     : (ctw_state.campaign_over == 2u ? "CAMPAIGN DEFEAT - START A NEW CAMPAIGN BELOW."
                     : "Select an adjacent enemy territory (emerald outline) and click INVADE to launch battle.  [ESC CLOSE]"));
    draw_close_x_btn(hud_gfx, ctw_lay.close_x.x, ctw_lay.close_x.y, mouse_x, mouse_y);

    const float mx0 = ctw_lay.map_rect.x, my0 = ctw_lay.map_rect.y, mw = ctw_lay.map_rect.w, mh = ctw_lay.map_rect.h;
    hud_gfx.rect(mx0, my0, mw, mh, Vec4{0.035f, 0.082f, 0.125f, 0.98f});
    for (int gi = 1; gi < 6; ++gi) {
        const float gx = mx0 + mw * (static_cast<float>(gi) / 6.0f);
        hud_gfx.rect(gx, my0 + 4.0f, 1.0f, mh - 8.0f, Vec4{0.45f, 0.62f, 0.72f, 0.12f});
    }
    for (int gi = 1; gi < 4; ++gi) {
        const float gy = my0 + mh * (static_cast<float>(gi) / 4.0f);
        const bool eq = (gi == 2);
        hud_gfx.rect(mx0 + 4.0f, gy, mw - 8.0f, eq ? 1.5f : 1.0f,
                     eq ? Vec4{0.82f, 0.68f, 0.36f, 0.24f} : Vec4{0.45f, 0.62f, 0.72f, 0.12f});
    }
    // Stepped landmass silhouettes with coastal halo over ocean graticule (0 new textures)
    struct LandRect { float x, y, w, h; };
    static constexpr LandRect K_LANDS[] = {
        { 0.04f, 0.18f, 0.17f, 0.26f }, { 0.08f, 0.42f, 0.10f, 0.14f }, { 0.13f, 0.54f, 0.05f, 0.10f }, // North America
        { 0.28f, 0.15f, 0.09f, 0.13f }, // British Isles
        { 0.30f, 0.28f, 0.24f, 0.21f }, { 0.43f, 0.46f, 0.07f, 0.11f }, { 0.52f, 0.44f, 0.09f, 0.12f }, // Europe
        { 0.34f, 0.60f, 0.23f, 0.22f }, { 0.42f, 0.80f, 0.13f, 0.10f }, // North Africa / Nile
        { 0.54f, 0.14f, 0.28f, 0.22f }, { 0.62f, 0.34f, 0.22f, 0.23f }, { 0.64f, 0.56f, 0.13f, 0.22f }, // Eurasia & India
        { 0.85f, 0.28f, 0.07f, 0.22f }, { 0.88f, 0.22f, 0.04f, 0.08f }, // Japan
    };
    for (const auto& lr : K_LANDS) {
        hud_gfx.rect(mx0 + lr.x * mw - 2.0f, my0 + lr.y * mh - 2.0f, lr.w * mw + 4.0f, lr.h * mh + 4.0f, Vec4{0.15f, 0.28f, 0.34f, 0.52f});
    }
    for (const auto& lr : K_LANDS) {
        hud_gfx.rect(mx0 + lr.x * mw, my0 + lr.y * mh, lr.w * mw, lr.h * mh, Vec4{0.13f, 0.20f, 0.14f, 0.90f});
    }
    // Minimal bottom-left compass rose
    const float crx = mx0 + 34.0f, cry = my0 + mh - 34.0f;
    hud_gfx.ring(crx, cry, 18.0f, 18.0f, 1.5f, 0.16f, Vec4{0.82f, 0.68f, 0.36f, 0.78f});
    hud_gfx.rect(crx - 0.75f, cry - 14.0f, 1.5f, 28.0f, Vec4{0.88f, 0.74f, 0.40f, 0.72f});
    hud_gfx.rect(crx - 14.0f, cry - 0.75f, 28.0f, 1.5f, Vec4{0.88f, 0.74f, 0.40f, 0.55f});
    draw_text_shadow(hud_gfx, crx - 3.5f, cry - 26.0f, 0.80f, ui_theme::ACCENT, "N");
    // Bronze double frame
    hud_gfx.rect_outline(mx0, my0, mw, mh, 1.5f, ui_theme::ACCENT_DIM);
    hud_gfx.rect_outline(mx0 + 4.0f, my0 + 4.0f, mw - 8.0f, mh - 8.0f, 1.0f, Vec4{0.78f, 0.63f, 0.30f, 0.32f});

    for (u8 a = 0u; a < bridge::CTW_NUM_TERRITORIES; ++a) {
        const auto& sa = bridge::ctw_territory_spec(a);
        const float ax = mx0 + sa.map_x * mw;
        const float ay = my0 + sa.map_y * mh;
        for (u8 b = static_cast<u8>(a + 1u); b < bridge::CTW_NUM_TERRITORIES; ++b) {
            if ((sa.adj_mask & static_cast<u16>(1u << b)) == 0u) continue;
            const auto& sb_t = bridge::ctw_territory_spec(b);
            const float bx = mx0 + sb_t.map_x * mw;
            const float by = my0 + sb_t.map_y * mh;
            const bool a_mine = (ctw_state.owner[a] == ctw_state.player_nation);
            const bool b_mine = (ctw_state.owner[b] == ctw_state.player_nation);
            const bool frontier = (a_mine != b_mine);
            const bool active_sel = frontier && (ui_state.ctw_selected_terr == a || ui_state.ctw_selected_terr == b);
            const Vec4 rcol = active_sel ? Vec4{0.94f, 0.30f, 0.24f, 0.94f}
                            : (frontier ? Vec4{0.92f, 0.74f, 0.30f, 0.90f}
                            : (a_mine ? Vec4{0.78f, 0.64f, 0.28f, 0.52f} : Vec4{0.58f, 0.54f, 0.44f, 0.36f}));
            if (a == 0u && b == 5u) {
                const float cx = mx0 + 0.455f * mw, cy = my0 + 0.70f * mh;
                float qpx = ax, qpy = ay;
                for (int seg = 1; seg <= 4; ++seg) {
                    const float t = static_cast<float>(seg) * 0.25f, u = 1.0f - t;
                    const float qx = u * u * ax + 2.0f * u * t * cx + t * t * bx;
                    const float qy = u * u * ay + 2.0f * u * t * cy + t * t * by;
                    hud_gfx.line(qpx, qpy, qx, qy, frontier ? 3.2f : 2.4f, rcol);
                    qpx = qx; qpy = qy;
                }
            } else {
                hud_gfx.line(ax, ay, bx, by, frontier ? 3.2f : 2.4f, rcol);
            }
        }
    }
    for (u8 ti = 0u; ti < bridge::CTW_NUM_TERRITORIES; ++ti) {
        const auto& ts = bridge::ctw_territory_spec(ti);
        const UiRect& nr = ctw_lay.territory_nodes[ti];
        const bool mine = (ctw_state.owner[ti] == ctw_state.player_nation);
        const bool invadable = bridge::ctw_can_invade(ctw_state, ti);
        const bool sel = (ui_state.ctw_selected_terr == ti);
        const bool hov = nr.contains(mouse_x, mouse_y);
        const Vec4 bg = mine ? Vec4{0.20f, 0.16f, 0.08f, 0.96f}
                      : (sel ? Vec4{0.12f, 0.23f, 0.17f, 0.98f}
                      : (hov ? ui_theme::HOVER : Vec4{0.09f, 0.11f, 0.16f, 0.94f}));
        const Vec4 strip = sel ? Vec4{1.0f, 0.88f, 0.36f, 1.0f}
                         : (invadable ? ui_theme::EMERALD : (mine ? ui_theme::ACCENT : Vec4{0.52f, 0.44f, 0.30f, 0.65f}));
        hud_gfx.rect(nr.x + 2.0f, nr.y + 3.0f, nr.w, nr.h, Vec4{0.01f, 0.02f, 0.03f, 0.55f});
        hud_gfx.bevel_panel(nr.x, nr.y, nr.w, nr.h, bg, 0.045f, 0.10f);
        if (invadable || sel) {
            hud_gfx.rect_outline(nr.x, nr.y, nr.w, nr.h, sel ? 2.0f : 1.5f,
                                 sel ? Vec4{1.0f, 0.88f, 0.36f, 1.0f} : ui_theme::EMERALD);
        }
        hud_gfx.rect(nr.x + 4.0f, nr.y + 1.0f, std::max(0.0f, nr.w - 8.0f), 3.0f, strip);
        draw_text_shadow(hud_gfx, nr.x + 6.0f, nr.y + 6.0f, 0.80f, ui_theme::TEXT_PRI, ts.name);
        hud_gfx.rect(nr.x + 6.0f, nr.y + 18.0f, std::max(0.0f, nr.w - 12.0f), 1.0f, Vec4{0.82f, 0.68f, 0.36f, 0.28f});
        char nsub[32]{};
        std::snprintf(nsub, sizeof(nsub), "%s [S%u]",
                      K_NATIONS[ctw_state.owner[ti] % K_NUM_NATIONS].name,
                      static_cast<unsigned>(ctw_state.strength[ti]));
        draw_text_shadow(hud_gfx, nr.x + 6.0f, nr.y + 21.0f, 0.76f, mine ? ui_theme::ACCENT : ui_theme::TEXT_SEC, nsub);
    }

    hud_gfx.panel(ctw_lay.details_panel.x, ctw_lay.details_panel.y, ctw_lay.details_panel.w, ctw_lay.details_panel.h, ui_theme::ELEVATED, ui_theme::BORDER, 1.0f);
    if (ui_state.ctw_selected_terr < bridge::CTW_NUM_TERRITORIES) {
        const auto& ts = bridge::ctw_territory_spec(ui_state.ctw_selected_terr);
        const bool inv = bridge::ctw_can_invade(ctw_state, ui_state.ctw_selected_terr);
        char d1[96]{};
        std::snprintf(d1, sizeof(d1), "%s  |  OWNER: %s  |  STRENGTH: %u / 5",
                      ts.name, K_NATIONS[ctw_state.owner[ui_state.ctw_selected_terr] % K_NUM_NATIONS].name,
                      static_cast<unsigned>(ctw_state.strength[ui_state.ctw_selected_terr]));
        draw_text_shadow(hud_gfx, ctw_lay.details_panel.x + 14.0f, ctw_lay.details_panel.y + 10.0f, 1.10f, ui_theme::TEXT_PRI, d1);
        char d2[96]{};
        std::snprintf(d2, sizeof(d2), "BONUS CARD: %s  |  STATUS: %s",
                      ts.bonus_label,
                      ctw_state.owner[ui_state.ctw_selected_terr] == ctw_state.player_nation ? "CONTROLLED BY YOU"
                      : (inv ? "READY TO INVADE" : "NOT ADJACENT"));
        draw_text_shadow(hud_gfx, ctw_lay.details_panel.x + 14.0f, ctw_lay.details_panel.y + 30.0f, 0.94f, inv ? ui_theme::EMERALD : ui_theme::TEXT_SEC, d2);
        char d3[112]{};
        std::snprintf(d3, sizeof(d3), "W:%u L:%u  |  SPY OPS:%u  |  NUKE CD:%u  |  TENSION:%u  |  RAZED:%u",
                      static_cast<unsigned>(ctw_state.battles_won),
                      static_cast<unsigned>(ctw_state.battles_lost),
                      static_cast<unsigned>(ctw_state.spy_ops_used),
                      static_cast<unsigned>(ctw_state.nuke_cooldown),
                      static_cast<unsigned>(ctw_state.armageddon_tension),
                      static_cast<unsigned>(ctw_state.raze_count));
        draw_text_shadow(hud_gfx, ctw_lay.details_panel.x + 14.0f, ctw_lay.details_panel.y + 50.0f, 0.86f, ui_theme::TEXT_MUTED, d3);
        const bool enemy_t = (ctw_state.owner[ui_state.ctw_selected_terr] != ctw_state.player_nation);
        const bool can_spy = enemy_t && (ctw_state.strength[ui_state.ctw_selected_terr] > 1u);
        const bool can_nuke = enemy_t && (ctw_state.turn_number >= 4u) && (ctw_state.nuke_cooldown == 0u);
        auto draw_ops_btn = [&](const UiRect& r, const char* lbl, bool en, Vec4 col) {
            HudButtonDesc ob{};
            ob.x = r.x; ob.y = r.y; ob.w = r.w; ob.h = r.h;
            ob.label = lbl; ob.enabled = en; ob.accent = en; ob.accent_color = col;
            ob.hovered = en && r.contains(mouse_x, mouse_y);
            hud_gfx.draw_button(ob);
        };
        draw_ops_btn(ctw_lay.sabotage_btn, "SPY OPS",  can_spy,  ui_theme::AMBER);
        draw_ops_btn(ctw_lay.nuke_btn,     "NUKE STRK",can_nuke, ui_theme::CRIMSON);
        draw_ops_btn(ctw_lay.raze_btn,     ui_state.ctw_raze_mode ? "MODE:RAZE" : "MODE:ANNEX", true, ui_state.ctw_raze_mode ? ui_theme::CRIMSON : ui_theme::ACCENT);
        if (hud_gfx.has_art_icons()) {
            hud_gfx.art_icon(ctw_lay.sabotage_btn.x + 4.0f, ctw_lay.sabotage_btn.y + 5.0f, 16.0f, render::HudArtCell::CtwSpySabotage);
            hud_gfx.art_icon(ctw_lay.nuke_btn.x + 4.0f,     ctw_lay.nuke_btn.y + 5.0f,     16.0f, render::HudArtCell::CtwStrategicNuke);
            hud_gfx.art_icon(ctw_lay.raze_btn.x + 4.0f,     ctw_lay.raze_btn.y + 5.0f,     16.0f, render::HudArtCell::CtwRaze);
        }
    } else {
        draw_text_shadow(hud_gfx, ctw_lay.details_panel.x + 14.0f, ctw_lay.details_panel.y + 22.0f, 1.05f, ui_theme::TEXT_PRI,
                         "CLICK ANY TERRITORY ON THE WORLD MAP TO INSPECT ITS GARRISON & BONUS CARD");
        draw_text_shadow(hud_gfx, ctw_lay.details_panel.x + 14.0f, ctw_lay.details_panel.y + 48.0f, 0.92f, ui_theme::TEXT_SEC,
                         "Conquer 8 of 12 world regions to achieve World Domination. Each owned territory grants a battle bonus.");
    }

    auto draw_ctw_btn = [&](const UiRect& r, const char* lbl, bool enabled, bool primary) {
        HudButtonDesc cb{};
        cb.x = r.x; cb.y = r.y; cb.w = r.w; cb.h = r.h;
        cb.label = lbl; cb.enabled = enabled; cb.accent = primary; cb.center_label = true;
        cb.accent_color = primary ? ui_theme::EMERALD : ui_theme::ACCENT;
        cb.hovered = enabled && r.contains(mouse_x, mouse_y);
        hud_gfx.draw_button(cb);
    };
    const bool can_switch = (ctw_state.turn_number == 1u && ctw_state.battles_won == 0u && ctw_state.battles_lost == 0u);
    draw_ctw_btn(ctw_lay.cycle_nation_btn, "CYCLE NATION", can_switch, false);
    draw_ctw_btn(ctw_lay.save_btn,         "SAVE CTW", true, false);
    draw_ctw_btn(ctw_lay.load_btn,         "LOAD CTW", true, false);
    draw_ctw_btn(ctw_lay.new_campaign_btn, "NEW CAMPAIGN", true, false);
    const bool can_inv_sel = (ui_state.ctw_selected_terr < bridge::CTW_NUM_TERRITORIES) && bridge::ctw_can_invade(ctw_state, ui_state.ctw_selected_terr);
    draw_ctw_btn(ctw_lay.invade_btn, "INVADE TERRITORY", can_inv_sel, true);
}

void draw_pause_modal(HudRenderer& hud_gfx,
                      const bridge::RenderSnapshot& snap,
                      const PauseMenuLayout& pause_lay,
                      int player_nation, int win_w, int win_h,
                      float mouse_x, float mouse_y)
{
    hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
    draw_aoe_panel(hud_gfx, pause_lay.panel.x, pause_lay.panel.y, pause_lay.panel.w, pause_lay.panel.h, ui_theme::ACCENT, ui_theme::SURFACE);
    const float pt_w = HudRenderer::text_width("GAME PAUSED", 1.65f);
    draw_text_shadow(hud_gfx, pause_lay.panel.x + (pause_lay.panel.w - pt_w) * 0.5f, pause_lay.panel.y + 20.0f, 1.65f, ui_theme::ACCENT, "GAME PAUSED");
    char psub[64]{};
    const u32 psec = snap.tick / 20u;
    std::snprintf(psub, sizeof(psub), "%s  |  AGE %u  |  %02u:%02u",
                  K_NATIONS[player_nation % K_NUM_NATIONS].name,
                  static_cast<unsigned>(snap.player_age[0] + 1u), psec / 60u, psec % 60u);
    const float psub_w = HudRenderer::text_width(psub, 0.96f);
    draw_text_shadow(hud_gfx, pause_lay.panel.x + (pause_lay.panel.w - psub_w) * 0.5f, pause_lay.panel.y + 48.0f, 0.96f, ui_theme::TEXT_SEC, psub);
    static constexpr const char* K_PM_BTNS[6] = {
        "RESUME MATCH", "SAVE / LOAD GAME", "SETTINGS", "SKIRMISH SETUP", "MAIN MENU", "QUIT TO DESKTOP"
    };
    for (u32 bi = 0u; bi < 6u; ++bi) {
        const UiRect& br = pause_lay.buttons[bi];
        const bool hov = br.contains(mouse_x, mouse_y);
        const Vec4 bg = (bi == 0u)
            ? (hov ? Vec4{0.26f, 0.21f, 0.09f, 0.98f} : Vec4{0.19f, 0.15f, 0.07f, 0.96f})
            : (hov ? ui_theme::HOVER : ui_theme::ELEVATED);
        const Vec4 bd = (bi == 0u) ? ui_theme::ACCENT : (hov ? ui_theme::ACCENT_DIM : ui_theme::BORDER);
        hud_gfx.panel(br.x, br.y, br.w, br.h, bg, bd, (bi == 0u || hov) ? 1.5f : 1.0f);
        const float tw = HudRenderer::text_width(K_PM_BTNS[bi], 1.16f);
        draw_text_shadow(hud_gfx, br.x + (br.w - tw) * 0.5f, br.y + 11.0f, 1.16f, ui_theme::TEXT_PRI, K_PM_BTNS[bi]);
    }
}

void draw_settings_modal(HudRenderer& hud_gfx,
                         const SettingsModalLayout& settings_lay,
                         float setting_master_vol,
                         float setting_music_vol,
                         float setting_sfx_vol,
                         bool setting_edge_scroll,
                         float setting_cam_speed,
                         int win_w, int win_h, float mouse_x, float mouse_y)
{
    hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
    draw_aoe_panel(hud_gfx, settings_lay.panel.x, settings_lay.panel.y, settings_lay.panel.w, settings_lay.panel.h, ui_theme::ACCENT, ui_theme::SURFACE);
    draw_text_shadow(hud_gfx, settings_lay.panel.x + 22.0f, settings_lay.panel.y + 16.0f, 1.5f, ui_theme::TEXT_PRI, "SETTINGS  [ESC CLOSE]");
    draw_close_x_btn(hud_gfx, settings_lay.close_x.x, settings_lay.close_x.y, mouse_x, mouse_y);
    auto draw_srow = [&](const SettingsVolumeRow& sr, const char* lbl, int pct) {
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "%d%%", pct);
        draw_text_shadow(hud_gfx, settings_lay.panel.x + 24.0f, sr.row_y + 6.0f, 1.12f, ui_theme::TEXT_SEC, lbl);
        const bool hm = sr.minus_btn.contains(mouse_x, mouse_y);
        const bool hp = sr.plus_btn.contains(mouse_x, mouse_y);
        hud_gfx.panel(sr.minus_btn.x, sr.minus_btn.y, sr.minus_btn.w, sr.minus_btn.h, hm ? ui_theme::HOVER : ui_theme::ELEVATED, hm ? ui_theme::ACCENT : ui_theme::BORDER, 1.0f);
        draw_text_shadow(hud_gfx, sr.minus_btn.x + 13.0f, sr.minus_btn.y + 6.0f, 1.15f, ui_theme::TEXT_PRI, "-");
        hud_gfx.rect(sr.track.x, sr.track.y, sr.track.w, sr.track.h, Vec4{0.20f, 0.24f, 0.32f, 0.92f});
        hud_gfx.rect_outline(sr.track.x, sr.track.y, sr.track.w, sr.track.h, 1.0f, ui_theme::BORDER);
        hud_gfx.rect(sr.track.x, sr.track.y, sr.track.w * std::clamp(static_cast<float>(pct) / 100.0f, 0.0f, 1.0f), sr.track.h, ui_theme::ACCENT);
        draw_text_shadow(hud_gfx, sr.track.x + sr.track.w + 8.0f, sr.row_y + 7.0f, 1.00f, ui_theme::ACCENT, buf);
        hud_gfx.panel(sr.plus_btn.x, sr.plus_btn.y, sr.plus_btn.w, sr.plus_btn.h, hp ? ui_theme::HOVER : ui_theme::ELEVATED, hp ? ui_theme::ACCENT : ui_theme::BORDER, 1.0f);
        draw_text_shadow(hud_gfx, sr.plus_btn.x + 13.0f, sr.plus_btn.y + 6.0f, 1.15f, ui_theme::TEXT_PRI, "+");
    };
    draw_srow(settings_lay.vol_rows[0], "MASTER VOLUME:", static_cast<int>(setting_master_vol * 100.0f + 0.5f));
    draw_srow(settings_lay.vol_rows[1], "MUSIC VOLUME:",  static_cast<int>(setting_music_vol  * 100.0f + 0.5f));
    draw_srow(settings_lay.vol_rows[2], "SFX VOLUME:",    static_cast<int>(setting_sfx_vol    * 100.0f + 0.5f));
    draw_text_shadow(hud_gfx, settings_lay.panel.x + 24.0f, settings_lay.edge_scroll_btn.y + 6.0f, 1.12f, ui_theme::TEXT_SEC, "EDGE SCROLL:");
    const bool he = settings_lay.edge_scroll_btn.contains(mouse_x, mouse_y);
    hud_gfx.panel(settings_lay.edge_scroll_btn.x, settings_lay.edge_scroll_btn.y, settings_lay.edge_scroll_btn.w, settings_lay.edge_scroll_btn.h, he ? ui_theme::HOVER : ui_theme::ELEVATED,
                  setting_edge_scroll ? ui_theme::EMERALD : ui_theme::BORDER, 1.0f);
    draw_text_shadow(hud_gfx, settings_lay.edge_scroll_btn.x + (settings_lay.edge_scroll_btn.w - HudRenderer::text_width(setting_edge_scroll ? "ENABLED" : "DISABLED", 1.08f)) * 0.5f,
                     settings_lay.edge_scroll_btn.y + 7.0f, 1.08f,
                     setting_edge_scroll ? ui_theme::EMERALD : ui_theme::TEXT_MUTED, setting_edge_scroll ? "ENABLED" : "DISABLED");
    char csbuf[32]{};
    std::snprintf(csbuf, sizeof(csbuf), "%.2fx", setting_cam_speed);
    draw_text_shadow(hud_gfx, settings_lay.panel.x + 24.0f, settings_lay.cam_speed_btn.y + 6.0f, 1.12f, ui_theme::TEXT_SEC, "CAMERA SPEED:");
    const UiRect& csb = settings_lay.cam_speed_btn;
    const bool hcm = HudRenderer::hit_test(mouse_x, mouse_y, csb.x, csb.y, 28.0f, csb.h);
    const bool hcp = HudRenderer::hit_test(mouse_x, mouse_y, csb.x + csb.w - 28.0f, csb.y, 28.0f, csb.h);
    hud_gfx.panel(csb.x, csb.y, 28.0f, csb.h, hcm ? ui_theme::HOVER : ui_theme::ELEVATED, hcm ? ui_theme::ACCENT : ui_theme::BORDER, 1.0f);
    draw_text_shadow(hud_gfx, csb.x + 10.0f, csb.y + 7.0f, 1.12f, ui_theme::TEXT_PRI, "-");
    hud_gfx.panel(csb.x + 32.0f, csb.y, csb.w - 64.0f, csb.h, ui_theme::CANVAS, ui_theme::BORDER, 1.0f);
    draw_text_shadow(hud_gfx, csb.x + (csb.w - HudRenderer::text_width(csbuf, 1.08f)) * 0.5f, csb.y + 7.0f, 1.08f, ui_theme::ACCENT, csbuf);
    hud_gfx.panel(csb.x + csb.w - 28.0f, csb.y, 28.0f, csb.h, hcp ? ui_theme::HOVER : ui_theme::ELEVATED, hcp ? ui_theme::ACCENT : ui_theme::BORDER, 1.0f);
    draw_text_shadow(hud_gfx, csb.x + csb.w - 19.0f, csb.y + 7.0f, 1.12f, ui_theme::TEXT_PRI, "+");
}

void draw_saveload_modal(HudRenderer& hud_gfx,
                         const SaveLoadModalLayout& saveload_lay,
                         int win_w, int win_h, float mouse_x, float mouse_y)
{
    hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
    draw_aoe_panel(hud_gfx, saveload_lay.panel.x, saveload_lay.panel.y, saveload_lay.panel.w, saveload_lay.panel.h, ui_theme::ACCENT, ui_theme::SURFACE);
    draw_text_shadow(hud_gfx, saveload_lay.panel.x + 22.0f, saveload_lay.panel.y + 16.0f, 1.5f, ui_theme::TEXT_PRI, "SAVE / LOAD MATCH (LZ4)");
    draw_close_x_btn(hud_gfx, saveload_lay.close_x.x, saveload_lay.close_x.y, mouse_x, mouse_y);
    for (u32 si = 0u; si < 6u; ++si) {
        const auto& sr = saveload_lay.slots[si];
        FILE* tf = std::fopen(K_SAVE_SLOTS[si], "rb");
        const bool exists = (tf != nullptr);
        if (tf) std::fclose(tf);
        hud_gfx.rect(sr.row_bg.x, sr.row_bg.y, sr.row_bg.w, sr.row_bg.h, ui_theme::ELEVATED);
        hud_gfx.rect_outline(sr.row_bg.x, sr.row_bg.y, sr.row_bg.w, sr.row_bg.h, 1.0f, ui_theme::BORDER);
        char slbl[64]{};
        std::snprintf(slbl, sizeof(slbl), "%s  [%s]", K_SAVE_SLOTS[si], exists ? "SAVED" : "EMPTY");
        draw_text_shadow(hud_gfx, sr.row_bg.x + 8.0f, sr.row_y + 7.0f, 1.06f,
                         exists ? ui_theme::TEXT_PRI : ui_theme::TEXT_MUTED, slbl);
        const bool hs = sr.save_btn.contains(mouse_x, mouse_y);
        hud_gfx.panel(sr.save_btn.x, sr.save_btn.y, sr.save_btn.w, sr.save_btn.h,
                      hs ? Vec4{0.10f, 0.25f, 0.17f, 0.98f} : Vec4{0.07f, 0.18f, 0.12f, 0.95f},
                      hs ? ui_theme::EMERALD : Vec4{0.204f, 0.827f, 0.478f, 0.65f}, 1.0f);
        draw_text_shadow(hud_gfx, sr.save_btn.x + 28.0f, sr.save_btn.y + 7.0f, 1.08f, ui_theme::TEXT_PRI, "SAVE");
        const bool hl = exists && sr.load_btn.contains(mouse_x, mouse_y);
        hud_gfx.panel(sr.load_btn.x, sr.load_btn.y, sr.load_btn.w, sr.load_btn.h,
                      exists ? (hl ? ui_theme::HOVER : ui_theme::SURFACE) : ui_theme::CANVAS,
                      exists ? (hl ? ui_theme::ACCENT : ui_theme::ACCENT_DIM) : ui_theme::BORDER, 1.0f);
        draw_text_shadow(hud_gfx, sr.load_btn.x + 28.0f, sr.load_btn.y + 7.0f, 1.08f,
                         exists ? ui_theme::TEXT_PRI : ui_theme::TEXT_MUTED, "LOAD");
    }
    const bool hcl = saveload_lay.close_btn.contains(mouse_x, mouse_y);
    hud_gfx.panel(saveload_lay.close_btn.x, saveload_lay.close_btn.y, saveload_lay.close_btn.w, saveload_lay.close_btn.h,
                  hcl ? Vec4{0.26f, 0.21f, 0.09f, 0.98f} : Vec4{0.19f, 0.15f, 0.07f, 0.96f}, ui_theme::ACCENT, 1.5f);
    draw_text_shadow(hud_gfx, saveload_lay.close_btn.x + 60.0f, saveload_lay.close_btn.y + 9.0f, 1.16f, ui_theme::TEXT_PRI, "CLOSE");
}

} // namespace ron::app
