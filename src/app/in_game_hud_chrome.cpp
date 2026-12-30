// DOMINION 2026 — In-Game HUD Chrome (Ticket T0.8 / VS-07)

#include "app/in_game_hud.hpp"
#include "app/match_setup.hpp"
#include "app/ui_modal_draw.hpp"
#include "sim/sim_world.hpp"

#include <algorithm>
#include <cstdio>

namespace ron::app {

using render::HudButtonDesc;
using render::HudQueueItem;
using render::HudRenderer;
using render::HudTooltipDesc;
using render::Vec4;

namespace {

bool pt_in(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= x + w && py >= y && py <= y + h;
}

} // namespace

void draw_in_game_hud_chrome(HudRenderer& hud_gfx, const InGameHudContext& ctx) {
    const auto& ui_state = ctx.ui_state;
    if (ui_state.is_main_menu() || ui_state.is_ctw_map()) return;
    const auto& snap = ctx.snap;
    const auto& hud = ctx.hud;
    const auto& top_lay = ctx.top_lay;
    const auto& minimap_rect = ctx.minimap_rect;
    const int win_w = ctx.win_w;
    const int win_h = ctx.win_h;
    const float mouse_x = ctx.mouse_x;
    const float mouse_y = ctx.mouse_y;
    const int player_nation = ctx.player_nation;
    const bool any_modal_open = ctx.any_modal_open;
    const float CARD_W = top_lay.command_card.w;
    const float CARD_H = top_lay.command_card.h;
    const float card_x = top_lay.command_card.x;
    const float card_y = top_lay.command_card.y;
    constexpr float TOP_BAR_H = TOP_BAR_HEIGHT;

    // 7g-0. Minimap War-Table Frame (brass bezel, faint 4x4 grid, N/E/S/W ticks)
    if (!any_modal_open) {
        hud_gfx.rect_outline(minimap_rect.x - 2.0f, minimap_rect.y - 2.0f,
                             minimap_rect.w + 4.0f, minimap_rect.h + 4.0f, 2.0f, ui_theme::ACCENT_DIM);
        for (int g = 1; g < 4; ++g) {
            const float gx = minimap_rect.x + minimap_rect.w * (static_cast<float>(g) * 0.25f);
            const float gy = minimap_rect.y + minimap_rect.h * (static_cast<float>(g) * 0.25f);
            hud_gfx.rect(gx, minimap_rect.y, 1.0f, minimap_rect.h, Vec4{0.85f, 0.78f, 0.56f, 0.08f});
            hud_gfx.rect(minimap_rect.x, gy, minimap_rect.w, 1.0f, Vec4{0.85f, 0.78f, 0.56f, 0.08f});
        }
        draw_text_shadow(hud_gfx, minimap_rect.x + minimap_rect.w * 0.5f - 3.0f, minimap_rect.y + 3.0f, 0.78f, Vec4{0.88f, 0.76f, 0.42f, 0.78f}, "N");
        draw_text_shadow(hud_gfx, minimap_rect.x + minimap_rect.w * 0.5f - 3.0f, minimap_rect.y + minimap_rect.h - 10.0f, 0.78f, Vec4{0.88f, 0.76f, 0.42f, 0.65f}, "S");
        draw_text_shadow(hud_gfx, minimap_rect.x + 4.0f, minimap_rect.y + minimap_rect.h * 0.5f - 3.0f, 0.78f, Vec4{0.88f, 0.76f, 0.42f, 0.65f}, "W");
        draw_text_shadow(hud_gfx, minimap_rect.x + minimap_rect.w - 10.0f, minimap_rect.y + minimap_rect.h * 0.5f - 3.0f, 0.78f, Vec4{0.88f, 0.76f, 0.42f, 0.65f}, "E");
    }

    // 7g. Top Bar (#08090e obsidian canvas, 1px hairline border, responsive resource pitch)
    hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), TOP_BAR_H, ui_theme::CANVAS);
    hud_gfx.rect(0.0f, TOP_BAR_H - 1.0f, static_cast<float>(win_w), 1.0f, ui_theme::BORDER);

    static const Vec4 K_RES_COLORS[6] = {
        Vec4{0.98f, 0.75f, 0.38f, 1.0f},
        Vec4{0.58f, 0.88f, 0.48f, 1.0f},
        Vec4{0.82f, 0.88f, 0.96f, 1.0f},
        Vec4{0.50f, 0.78f, 1.00f, 1.0f},
        Vec4{0.98f, 0.86f, 0.34f, 1.0f},
        Vec4{0.78f, 0.68f, 1.00f, 1.0f},
    };
    hud_gfx.rect(6.0f, 7.0f, 42.0f, 26.0f, ui_theme::ELEVATED);
    hud_gfx.rect_outline(6.0f, 7.0f, 42.0f, 26.0f, 1.0f, ui_theme::ACCENT_DIM);
    draw_text_shadow(hud_gfx, 12.0f, 14.0f, 1.28f, ui_theme::ACCENT, K_NATIONS[player_nation % K_NUM_NATIONS].tag);

    const float pop_block_w = 96.0f;
    const float res_start_x = 54.0f;
    const float res_pitch = std::clamp((top_lay.wonders_btn.x - res_start_x - pop_block_w - 8.0f) / 6.0f, 84.0f, 118.0f);
    float rx = res_start_x;
    for (u32 r = 0u; r < 6u; ++r) {
        draw_resource_icon(hud_gfx, r, rx, 10.0f);
        const long long stock = static_cast<long long>(snap.player_resources[0][r]);
        const long long inc   = static_cast<long long>(snap.player_income_pm[0][r]);
        const long long cap   = static_cast<long long>(snap.player_commerce_cap_pm[0][r]);
        const bool capped     = (r != 5u && cap > 0 && inc >= cap);
        char rbuf[48]{};
        std::snprintf(rbuf, sizeof(rbuf), "%lld", stock);
        draw_text_shadow(hud_gfx, rx + 20.0f, 6.0f, 1.22f, K_RES_COLORS[r], rbuf);
        char rate_buf[48]{};
        const unsigned g_cnt = static_cast<unsigned>(snap.player_gatherers[0][r]);
        if (r != 5u && cap > 0) {
            if (res_pitch >= 104.0f && g_cnt > 0u) {
                std::snprintf(rate_buf, sizeof(rate_buf), "+%lld/%lld [%u]", inc, cap, g_cnt);
            } else {
                std::snprintf(rate_buf, sizeof(rate_buf), "+%lld/%lld", inc, cap);
            }
        } else {
            if (g_cnt > 0u) std::snprintf(rate_buf, sizeof(rate_buf), "+%lld/M[%u]", inc, g_cnt);
            else            std::snprintf(rate_buf, sizeof(rate_buf), "+%lld/MIN", inc);
        }
        draw_text_shadow(hud_gfx, rx + 20.0f, 23.0f, 0.96f, capped ? ui_theme::AMBER : ui_theme::TEXT_SEC, rate_buf);
        rx += res_pitch;
    }
    {
        const float pop_x = rx + 6.0f;
        hud_gfx.icon(pop_x, 7.0f, 14.0f, 4u, ui_theme::TEXT_SEC);
        char pop_buf[32]{};
        std::snprintf(pop_buf, sizeof(pop_buf), "%u/%u", snap.player_pop_used[0], snap.player_pop_cap[0]);
        draw_text_shadow(hud_gfx, pop_x + 18.0f, 6.0f, 1.18f, ui_theme::TEXT_PRI, pop_buf);
        char city_buf[32]{};
        std::snprintf(city_buf, sizeof(city_buf), "CIT %u/%u", snap.player_cities_owned[0], snap.player_city_limit[0]);
        draw_text_shadow(hud_gfx, pop_x + 18.0f, 23.0f, 0.96f, ui_theme::ACCENT, city_buf);
    }

    auto draw_top_pill = [&](float bx, float by, float bw, float bh, const char* lbl, bool active, bool accent, Vec4 acc_col, u32 art_cell = 0xFFFFFFFFu) {
        HudButtonDesc tb{};
        tb.x = bx; tb.y = by; tb.w = bw; tb.h = bh;
        tb.label = lbl; tb.enabled = true; tb.active = active; tb.accent = accent;
        tb.accent_color = acc_col;
        tb.art_cell = art_cell;
        tb.hovered = pt_in(mouse_x, mouse_y, bx, by, bw, bh);
        hud_gfx.draw_button(tb);
    };
    draw_top_pill(top_lay.wonders_btn.x, top_lay.wonders_btn.y, top_lay.wonders_btn.w, top_lay.wonders_btn.h, "WONDERS", ui_state.is_modal(OverlayModal::Wonders), false, ui_theme::ACCENT);
    draw_top_pill(top_lay.senate_btn.x,  top_lay.senate_btn.y,  top_lay.senate_btn.w,  top_lay.senate_btn.h,  "SENATE",  ui_state.is_modal(OverlayModal::Senate),  false, ui_theme::ACCENT);
    draw_top_pill(top_lay.diplo_btn.x,   top_lay.diplo_btn.y,   top_lay.diplo_btn.w,   top_lay.diplo_btn.h,   "DIPLO",   ui_state.is_modal(OverlayModal::Diplomacy), false, ui_theme::ACCENT);
    draw_top_pill(top_lay.tech_btn.x,    top_lay.tech_btn.y,    top_lay.tech_btn.w,    top_lay.tech_btn.h,    "TECH [TAB]", ui_state.is_modal(OverlayModal::Tech), false, ui_theme::ACCENT);
    const bool age_ready = ctx.cmd_slots[7].enabled;
    {
        char abuf[32]{};
        std::snprintf(abuf, sizeof(abuf), "AGE %u [G]", static_cast<unsigned>(snap.player_age[0]) + 1u);
        draw_top_pill(top_lay.age_btn.x, top_lay.age_btn.y, top_lay.age_btn.w, top_lay.age_btn.h, abuf, age_ready, age_ready,
                      era_accent_color(snap.player_age[0]),
                      render::HudArtCell::AgeAncient + (snap.player_age[0] & 7u));
    }
    draw_top_pill(top_lay.menu_btn.x, top_lay.menu_btn.y, top_lay.menu_btn.w, top_lay.menu_btn.h, "MENU", ui_state.is_modal(OverlayModal::Pause), false, ui_theme::ACCENT);

    {
        const float info_x = static_cast<float>(win_w) - 160.0f;
        const Vec4 arm_col = (snap.armageddon_clock <= 3u) ? ui_theme::CRIMSON : ui_theme::TEXT_PRI;
        char cbuf[48]{};
        const u32 total_sec = snap.tick / 20u;
        std::snprintf(cbuf, sizeof(cbuf), "ARM:%u  %02u:%02u",
                      static_cast<unsigned>(snap.armageddon_clock),
                      total_sec / 60u, total_sec % 60u);
        hud_gfx.text(info_x, 6.0f, 1.22f, arm_col, cbuf);
        const auto wtype = static_cast<WeatherType>(snap.weather_type);
        const Vec4 wcol = (wtype == WeatherType::Blizzard)  ? Vec4{0.62f, 0.86f, 1.00f, 1.0f}
                        : (wtype == WeatherType::Rainstorm) ? ui_theme::CYAN
                        : (wtype == WeatherType::Fog)       ? ui_theme::AMBER
                        : ui_theme::TEXT_SEC;
        const u32 wcell = (wtype == WeatherType::Blizzard)  ? render::HudArtCell::WeatherBlizzard
                        : (wtype == WeatherType::Rainstorm) ? render::HudArtCell::WeatherRain
                        : (wtype == WeatherType::Fog)       ? render::HudArtCell::WeatherFog
                        : render::HudArtCell::WeatherClear;
        float wtext_x = info_x;
        if (hud_gfx.has_art_icons()) {
            hud_gfx.art_icon(info_x, 20.0f, 16.0f, wcell);
            wtext_x = info_x + 20.0f;
        }
        char wbuf[48]{};
        std::snprintf(wbuf, sizeof(wbuf), "%s | %s",
                      bridge::weather_display_name(snap.weather_type),
                      bridge::day_phase_label(snap.day_phase));
        draw_text_shadow(hud_gfx, wtext_x, 23.0f, 0.96f, wcol, wbuf);
    }

    // When a modal is open, keep only the Top Resource Bar visible (zero bleed under Tech/Lobby/Wonders/etc.)
    if (any_modal_open) return;

    // 7h. HUD Toast Notification Banner
    if (ctx.toast.ttl_sec > 0.0f && ctx.toast.text[0] != '\0') {
        const float tw = HudRenderer::text_width(ctx.toast.text, 1.5f) + 28.0f;
        const float tx = (static_cast<float>(win_w) - tw) * 0.5f;
        const float ty = TOP_BAR_H + 10.0f;
        const float ta = std::clamp(ctx.toast.ttl_sec, 0.0f, 1.0f);
        hud_gfx.bevel_panel(tx, ty, tw, 28.0f, Vec4{0.055f, 0.048f, 0.036f, 0.92f * ta}, 0.045f, 0.14f);
        const Vec4 tbar_c{ctx.toast.color.x, ctx.toast.color.y, ctx.toast.color.z, 0.90f * ta};
        hud_gfx.rect(tx + 7.0f, ty + 2.0f, tw - 14.0f, 2.0f, tbar_c);
        hud_gfx.text(tx + 14.0f, ty + 8.0f, 1.5f, Vec4{0.96f, 0.90f, 0.72f, ta}, ctx.toast.text);
    }

    // 7i. Bottom-Center Selection / Placement Card with MSDF Portrait Emblem
    {
        const float sel_w = 436.0f;
        const float sel_h = 62.0f;
        const float sel_x = (static_cast<float>(win_w) - sel_w) * 0.5f;
        const float sel_y = static_cast<float>(win_h) - sel_h - 8.0f;
        draw_aoe_panel(hud_gfx, sel_x, sel_y, sel_w, sel_h);

        const float emb_x = sel_x + 10.0f;
        const float emb_y = sel_y + 10.0f;
        const float emb_sz = 42.0f;
        hud_gfx.bevel_panel(emb_x, emb_y, emb_sz, emb_sz, Vec4{0.09f, 0.11f, 0.15f, 0.96f}, 0.045f, 0.09f);
        const float tx0 = emb_x + emb_sz + 12.0f;

        char sbuf[96]{};
        if (hud.has_pending_build()) {
            hud_gfx.icon(emb_x + 7.0f, emb_y + 7.0f, 28.0f, 25u, Vec4{0.44f, 0.98f, 0.54f, 1.0f});
            std::snprintf(sbuf, sizeof(sbuf), "PLACE %s", building_short_name(hud.pending_build()));
            draw_text_shadow(hud_gfx, tx0, sel_y + 12.0f, 1.40f, Vec4{0.46f, 0.98f, 0.56f, 1.0f}, sbuf);
            draw_text_shadow(hud_gfx, tx0, sel_y + 34.0f, 1.15f, Vec4{0.82f, 0.86f, 0.90f, 1.0f}, "LMB: BUILD   RMB: CANCEL");
        } else if (hud.is_nuke_mode()) {
            hud_gfx.icon(emb_x + 7.0f, emb_y + 7.0f, 28.0f, 10u, Vec4{1.0f, 0.36f, 0.24f, 1.0f});
            draw_text_shadow(hud_gfx, tx0, sel_y + 12.0f, 1.40f, Vec4{1.0f, 0.38f, 0.26f, 1.0f}, "NUCLEAR STRIKE MODE");
            draw_text_shadow(hud_gfx, tx0, sel_y + 34.0f, 1.15f, Vec4{0.92f, 0.80f, 0.76f, 1.0f}, "LMB: DESIGNATE TARGET   RMB: CANCEL");
        } else {
            const bridge::RenderBuildingInfo* sel_b = nullptr;
            if (hud.selection().count == 1u) {
                for (u32 b = 0u; b < snap.building_count; ++b) {
                    if (snap.buildings[b].mirror_handle == hud.selection().handles[0]) {
                        sel_b = &snap.buildings[b];
                        break;
                    }
                }
            }
            if (sel_b != nullptr) {
                const float rdx = sel_b->rally_x - sel_b->x;
                const float rdz = sel_b->rally_z - sel_b->z;
                const float min_r = (static_cast<BuildingType>(sel_b->type_id) == BuildingType::CityCenter) ? 13.0f : 8.5f;
                if (rdx * rdx + rdz * rdz >= min_r * min_r) {
                    const float ry = ctx.sampler.height_m(sel_b->rally_x, sel_b->rally_z) + 0.25f;
                    float rsx = 0.0f, rsy = 0.0f;
                    if (project_world_to_screen(ctx.vp, sel_b->rally_x, ry, sel_b->rally_z, win_w, win_h, rsx, rsy)) {
                        hud_gfx.ring(rsx, rsy, 7.0f, 4.0f, 1.4f, 0.12f, Vec4{0.34f, 0.88f, 1.0f, 0.88f});
                        hud_gfx.line(rsx, rsy, rsx, rsy - 16.0f, 1.6f, Vec4{0.82f, 0.92f, 0.98f, 0.92f});
                        hud_gfx.rect(rsx, rsy - 16.0f, 9.0f, 6.0f, Vec4{0.26f, 0.84f, 1.0f, 0.94f});
                        draw_text_shadow(hud_gfx, rsx - 14.0f, rsy - 28.0f, 0.88f, Vec4{0.46f, 0.92f, 1.0f, 0.96f}, "RALLY");
                    }
                }
                const auto btype = static_cast<BuildingType>(sel_b->type_id);
                const u32 bicon = (btype == BuildingType::Farm) ? 14u
                                : (btype == BuildingType::LumberCamp) ? 15u
                                : (btype == BuildingType::Mine) ? 16u
                                : (btype == BuildingType::Market) ? 17u
                                : (btype == BuildingType::University) ? 18u
                                : (btype == BuildingType::Barracks) ? 4u
                                : (btype == BuildingType::MissileSilo) ? 10u : 29u;
                if (hud_gfx.has_art_icons()) {
                    const u32 bart = (btype == BuildingType::Barracks) ? render::HudArtCell::TechMilitary
                                   : (btype == BuildingType::University) ? render::HudArtCell::ResKnowledge
                                   : (btype == BuildingType::Market) ? render::HudArtCell::ResWealth
                                   : (btype == BuildingType::Farm) ? render::HudArtCell::ResFood
                                   : (btype == BuildingType::LumberCamp) ? render::HudArtCell::ResTimber
                                   : (btype == BuildingType::Mine) ? render::HudArtCell::ResMetal
                                   : (btype == BuildingType::MissileSilo) ? render::HudArtCell::CtwStrategicNuke
                                   : render::HudArtCell::WonderPyramids;
                    hud_gfx.art_icon(emb_x + 5.0f, emb_y + 5.0f, 32.0f, bart);
                } else {
                    hud_gfx.icon(emb_x + 7.0f, emb_y + 7.0f, 28.0f, bicon, Vec4{0.96f, 0.84f, 0.44f, 1.0f});
                }
                if (btype == BuildingType::CityCenter) {
                    const char* tier_str = (sel_b->city_tier >= 2u) ? "MAJOR" : (sel_b->city_tier == 1u ? "LARGE" : "SMALL");
                    if (sel_b->assimilation_ticks > 0u) {
                        std::snprintf(sbuf, sizeof(sbuf), "%s [%s] ASSIM %us",
                                      bridge::era_building_name(btype, snap.player_age[0]), tier_str,
                                      static_cast<unsigned>((sel_b->assimilation_ticks + 19u) / 20u));
                    } else {
                        std::snprintf(sbuf, sizeof(sbuf), "%s [%s%s] HP %u/%u GAR %u/6",
                                      bridge::era_building_name(btype, snap.player_age[0]), tier_str, sel_b->is_capital ? " CAP" : "",
                                      static_cast<unsigned>(sel_b->hp), static_cast<unsigned>(sel_b->max_hp),
                                      static_cast<unsigned>(sel_b->garrison_count));
                    }
                } else if (btype == BuildingType::University) {
                    std::snprintf(sbuf, sizeof(sbuf), "%s  HP %u/%u  SCHOLARS %u/7",
                                  bridge::era_building_name(btype, snap.player_age[0]),
                                  static_cast<unsigned>(sel_b->hp), static_cast<unsigned>(sel_b->max_hp),
                                  static_cast<unsigned>(sel_b->scholar_count));
                } else {
                    std::snprintf(sbuf, sizeof(sbuf), "%s  HP %u/%u  GAR %u/6",
                                  bridge::era_building_name(btype, snap.player_age[0]),
                                  static_cast<unsigned>(sel_b->hp), static_cast<unsigned>(sel_b->max_hp),
                                  static_cast<unsigned>(sel_b->garrison_count));
                }
                draw_text_shadow(hud_gfx, tx0, sel_y + 9.0f, 1.30f, Vec4{0.96f, 0.95f, 0.90f, 1.0f}, sbuf);
                const float hp_frac = (sel_b->max_hp > 0u) ? std::clamp(static_cast<float>(sel_b->hp) / static_cast<float>(sel_b->max_hp), 0.0f, 1.0f) : 1.0f;
                const float bar_w = sel_w - (tx0 - sel_x) - 14.0f;
                draw_text_shadow(hud_gfx, tx0, sel_y + 23.0f, 0.84f, ui_theme::EMERALD, "HP");
                const float hp_bx = tx0 + 22.0f;
                const float hp_bw = std::max(16.0f, bar_w - 22.0f);
                hud_gfx.rect(hp_bx, sel_y + 26.0f, hp_bw, 5.0f, Vec4{0.10f, 0.12f, 0.16f, 0.92f});
                hud_gfx.rect(hp_bx + 1.0f, sel_y + 27.0f, std::max(0.0f, (hp_bw - 2.0f) * hp_frac), 3.0f, Vec4{0.28f, 0.90f, 0.42f, 0.96f});
                const bool is_prod_bldg = (btype == BuildingType::CityCenter || btype == BuildingType::Barracks ||
                                           btype == BuildingType::ArmorFactory || btype == BuildingType::Dock ||
                                           btype == BuildingType::Airbase || btype == BuildingType::University);
                if (is_prod_bldg) {
                    HudQueueItem qitems[5]{};
                    const u32 qcnt = std::min<u32>(sel_b->train_queue_count, 5u);
                    for (u32 qi = 0u; qi < qcnt; ++qi) {
                        qitems[qi].label    = bridge::era_unit_name(sel_b->train_arch, snap.player_age[0]);
                        qitems[qi].icon_idx = unit_archetype_icon(sel_b->train_arch);
                        qitems[qi].progress = (qi == 0u) ? sel_b->train_progress : 0.0f;
                        qitems[qi].count    = 1u;
                    }
                    hud_gfx.draw_production_queue(sel_x, sel_y - 72.0f, sel_w, 68.0f,
                                                  bridge::era_building_name(btype, snap.player_age[0]), qitems, qcnt,
                                                  sel_b->train_progress, sel_b->train_queue_count);
                }
                draw_text_shadow(hud_gfx, tx0, sel_y + 38.0f, 1.06f, Vec4{0.68f, 0.82f, 0.94f, 1.0f},
                                 sel_b->train_queue_count > 0u ? "RMB: SET RALLY POINT  (QUEUE SHOWN ABOVE)" : "RMB: RALLY  USE CONTEXT COMMAND CARD");
            } else if (hud.selection().count > 0u) {
                u32 arch_counts[ARCHETYPE_COUNT]{};
                float arch_hp_sum[ARCHETYPE_COUNT]{};
                u16 first_arch = 0u;
                u32 first_rflags = 0u;
                bool has_first = false;
                for (u32 i = 0u; i < snap.entity_count; ++i) {
                    if (!hud.selection().contains(snap.entity_handles[i])) continue;
                    const u32 a = snap.entities[i].model();
                    if (a < ARCHETYPE_COUNT) {
                        if (!has_first) { first_arch = static_cast<u16>(a); first_rflags = snap.entities[i].flags(); has_first = true; }
                        arch_counts[a]++;
                        arch_hp_sum[a] += std::clamp(snap.entities[i].hp, 0.0f, 1.0f);
                    }
                }
                if (hud_gfx.has_art_icons()) {
                    const u32 uart = (first_arch == ARCHETYPE_SUPPLY_WAGON) ? render::HudArtCell::SupplyLogistics
                                   : (first_arch == ARCHETYPE_CITIZEN) ? render::HudArtCell::CmdArmedMilitia
                                   : render::HudArtCell::UnitLegionary;
                    hud_gfx.art_icon(emb_x + 5.0f, emb_y + 5.0f, 32.0f, uart);
                } else {
                    hud_gfx.icon(emb_x + 7.0f, emb_y + 7.0f, 28.0f, unit_archetype_icon(first_arch), Vec4{0.48f, 0.96f, 0.56f, 1.0f});
                }
                if (hud.selection().count == 1u) {
                    const UnitTrainSpec& us = get_unit_train_spec(first_arch);
                    const float hp_pct = (arch_counts[first_arch] > 0u) ? arch_hp_sum[first_arch] : 1.0f;
                    const int cur_hp = static_cast<int>(static_cast<float>(us.max_hp) * hp_pct);
                    std::snprintf(sbuf, sizeof(sbuf), "%s   SPD %d",
                                  bridge::nation_unit_name(first_arch, snap.player_age[0], snap.player_nation[0]),
                                  static_cast<int>(us.move_speed.raw >> 16));
                    draw_text_shadow(hud_gfx, tx0, sel_y + 9.0f, 1.20f, Vec4{0.96f, 0.95f, 0.88f, 1.0f}, sbuf);
                    const float bar_w = 180.0f;
                    const Vec4 hp_col = (hp_pct > 0.55f) ? ui_theme::EMERALD : (hp_pct > 0.25f ? ui_theme::AMBER : ui_theme::CRIMSON);
                    hud_gfx.rect(tx0, sel_y + 25.0f, bar_w, 8.0f, Vec4{0.08f, 0.10f, 0.14f, 0.94f});
                    hud_gfx.rect(tx0 + 1.0f, sel_y + 26.0f, std::max(0.0f, (bar_w - 2.0f) * hp_pct), 6.0f, hp_col);
                    char hpbuf[32]{};
                    std::snprintf(hpbuf, sizeof(hpbuf), "HP %d/%d", cur_hp, us.max_hp);
                    draw_text_shadow(hud_gfx, tx0 + bar_w + 10.0f, sel_y + 25.0f, 0.92f, ui_theme::TEXT_SEC, hpbuf);
                    const char* tac_pip = nullptr;
                    u32 pip_cell = 0xFFFFFFFFu;
                    Vec4 pip_col = ui_theme::TEXT_SEC;
                    if ((first_rflags & render::FLAG_HIGH_GROUND) != 0u)        { tac_pip = "HIGH GND +20% DMG +15% RNG"; pip_col = ui_theme::EMERALD; pip_cell = render::HudArtCell::TacHighGround; }
                    else if ((first_rflags & render::FLAG_CRATER_COVER) != 0u) { tac_pip = "CRATER COVER -25% DMG";      pip_col = ui_theme::CYAN;    pip_cell = render::HudArtCell::TacCraterCover; }
                    else if ((first_rflags & render::FLAG_ENTRENCHED) != 0u)   { tac_pip = "ENTRENCHED -30% DMG";        pip_col = ui_theme::ACCENT;  pip_cell = render::HudArtCell::TacEntrenched; }
                    else if ((first_rflags & render::FLAG_ARMED_MILITIA) != 0u){ tac_pip = "ARMED MILITIA +25 HP";       pip_col = ui_theme::AMBER;   pip_cell = render::HudArtCell::CmdArmedMilitia; }
                    else if ((first_rflags & render::FLAG_CLOAKED) != 0u)      { tac_pip = "CLOAKED STEALTH";            pip_col = ui_theme::CYAN;    pip_cell = render::HudArtCell::TacSpyEspionage; }
                    else if (first_arch == ARCHETYPE_WARSHIP && snap.player_age[0] >= 7u) { tac_pip = "CARRIER AIR GROUP: 2 FIGHTERS"; pip_col = ui_theme::CYAN; pip_cell = render::HudArtCell::TacCarrierAir; }
                    float pip_tx = tx0;
                    if (pip_cell != 0xFFFFFFFFu && hud_gfx.has_art_icons()) {
                        hud_gfx.art_icon(tx0, sel_y + 36.0f, 16.0f, pip_cell);
                        pip_tx += 20.0f;
                    }
                    draw_text_shadow(hud_gfx, pip_tx, sel_y + 39.0f, 0.94f, pip_col,
                                     tac_pip ? tac_pip : unit_counter_hint(first_arch));
                } else {
                    float cx = tx0;
                    const float card_w = 58.0f, card_h = 44.0f;
                    u32 drawn = 0u;
                    for (u16 a = 0u; a < ARCHETYPE_COUNT && drawn < 6u; ++a) {
                        if (arch_counts[a] == 0u) continue;
                        hud_gfx.bevel_panel(cx, sel_y + 9.0f, card_w, card_h, Vec4{0.08f, 0.11f, 0.16f, 0.94f}, 0.045f, 0.09f);
                        if (hud_gfx.has_art_icons()) {
                            const u32 mart = (a == ARCHETYPE_SUPPLY_WAGON) ? render::HudArtCell::SupplyLogistics
                                           : (a == ARCHETYPE_CITIZEN) ? render::HudArtCell::CmdArmedMilitia
                                           : render::HudArtCell::UnitLegionary;
                            hud_gfx.art_icon(cx + 5.0f, sel_y + 13.0f, 20.0f, mart);
                        } else {
                            hud_gfx.icon(cx + 5.0f, sel_y + 13.0f, 20.0f, unit_archetype_icon(a), Vec4{0.92f, 0.94f, 0.98f, 1.0f});
                        }
                        char cbuf[16]{};
                        std::snprintf(cbuf, sizeof(cbuf), "x%u", arch_counts[a]);
                        draw_text_shadow(hud_gfx, cx + 28.0f, sel_y + 16.0f, 1.15f, Vec4{0.98f, 0.88f, 0.42f, 1.0f}, cbuf);
                        const float avg_hp = arch_hp_sum[a] / static_cast<float>(arch_counts[a]);
                        hud_gfx.rect(cx + 4.0f, sel_y + 45.0f, card_w - 8.0f, 4.0f, Vec4{0.06f, 0.08f, 0.10f, 0.92f});
                        hud_gfx.rect(cx + 4.0f, sel_y + 45.0f, (card_w - 8.0f) * avg_hp, 4.0f, Vec4{0.26f, 0.90f, 0.40f, 0.96f});
                        cx += card_w + 5.0f;
                        drawn++;
                    }
                }
            } else {
                if (hud_gfx.has_art_icons()) {
                    hud_gfx.art_icon(emb_x + 5.0f, emb_y + 5.0f, 32.0f, render::HudArtCell::AgeAncient + (snap.player_age[0] & 7u));
                } else {
                    hud_gfx.icon(emb_x + 7.0f, emb_y + 7.0f, 28.0f, 29u, Vec4{0.94f, 0.80f, 0.40f, 1.0f});
                }
                const char* age_name = get_age_spec(snap.player_age[0]).name;
                std::snprintf(sbuf, sizeof(sbuf), "%s  |  %s", K_NATIONS[player_nation % K_NUM_NATIONS].name, age_name);
                draw_text_shadow(hud_gfx, tx0, sel_y + 11.0f, 1.30f, ui_theme::TEXT_PRI, sbuf);
                draw_text_shadow(hud_gfx, tx0, sel_y + 34.0f, 0.98f, ui_theme::ACCENT,
                                 K_NATIONS[player_nation % K_NUM_NATIONS].bonus_desc);
            }
        }
    }

    // 7i-2. Tactical Bar (Control Group Pills [1..9] + Formation Selector)
    if (snap.match_over == 0u) {
        const float tbar_w = 436.0f;
        const float tbar_x = (static_cast<float>(win_w) - tbar_w) * 0.5f;
        const float tbar_y = static_cast<float>(win_h) - 62.0f - 8.0f - 28.0f;
        float gx_pill = tbar_x;
        for (u32 grp = 1u; grp <= 9u; ++grp) {
            const u32 gsz = hud.control_group_size(grp);
            if (gsz == 0u) continue;
            char glbl[16]{};
            std::snprintf(glbl, sizeof(glbl), "%u:%u", grp, gsz);
            HudButtonDesc gb{};
            gb.x = gx_pill; gb.y = tbar_y; gb.w = 44.0f; gb.h = 22.0f;
            gb.label = glbl; gb.enabled = true;
            gb.hovered = !any_modal_open && HudRenderer::hit_test(mouse_x, mouse_y, gb.x, gb.y, gb.w, gb.h);
            hud_gfx.draw_button(gb);
            gx_pill += 48.0f;
        }
        if (hud.selection().count > 1u) {
            static constexpr const char* K_FORM_LBLS[4] = { "LINE", "WEDGE", "BOX", "COL" };
            static constexpr FormationType K_FORMS[4] = {
                FormationType::Line, FormationType::Wedge, FormationType::Box, FormationType::Column
            };
            const float fstart_x = tbar_x + tbar_w - 4.0f * 46.0f;
            for (u32 fi = 0u; fi < 4u; ++fi) {
                HudButtonDesc fb{};
                fb.x = fstart_x + static_cast<float>(fi) * 46.0f;
                fb.y = tbar_y; fb.w = 42.0f; fb.h = 22.0f;
                fb.label = K_FORM_LBLS[fi];
                fb.enabled = true;
                fb.active = (ctx.current_formation == K_FORMS[fi]);
                fb.hovered = !any_modal_open && HudRenderer::hit_test(mouse_x, mouse_y, fb.x, fb.y, fb.w, fb.h);
                hud_gfx.draw_button(fb);
            }
        }
    }

    // 7j. Bottom-Right 3x4 Context-Sensitive Command Card + Anchored Hover Tooltip
    draw_aoe_panel(hud_gfx, card_x, card_y, CARD_W, CARD_H);
    {
        const bridge::SelectionContext sel_ctx = hud.primary_selection_context(snap, 0u);
        draw_text_shadow(hud_gfx, card_x + 8.0f, card_y + 5.0f, 1.08f, Vec4{0.95f, 0.86f, 0.52f, 1.0f},
                         selection_context_header(sel_ctx, hud.citizen_build_page()));
        const float pad = 6.0f;
        const float hdr_h = 18.0f;
        const float cell_w = (CARD_W - pad * 5.0f) / 4.0f;
        const float cell_h = (CARD_H - hdr_h - pad * 4.0f) / 3.0f;
        i32 hovered_slot = -1;
        float hovered_ax = card_x + CARD_W * 0.5f;
        for (u32 idx = 0u; idx < bridge::HUD_COMMAND_CARD_SLOTS; ++idx) {
            const u32 col = idx % 4u;
            const u32 row = idx / 4u;
            const float bx = card_x + pad + static_cast<float>(col) * (cell_w + pad);
            const float by = card_y + hdr_h + pad + static_cast<float>(row) * (cell_h + pad);
            const auto& slot = ctx.cmd_slots[idx];
            const bool hover = !any_modal_open && HudRenderer::hit_test(mouse_x, mouse_y, bx, by, cell_w, cell_h);

            HudButtonDesc btn{};
            btn.x        = bx;
            btn.y        = by;
            btn.w        = cell_w;
            btn.h        = cell_h;
            btn.label    = slot.label;
            btn.hotkey   = slot.hotkey;
            btn.icon_idx = (slot.action != bridge::CommandCardAction::None)
                               ? bridge::RtsHudController::action_icon_index(slot.action)
                               : 0xFFFFFFFFu;
            btn.art_cell = (slot.action != bridge::CommandCardAction::None)
                               ? command_action_art_cell(slot.action)
                               : 0xFFFFFFFFu;
            btn.enabled  = slot.enabled && (slot.action != bridge::CommandCardAction::None);
            btn.active   = slot.active;
            btn.hovered  = hover;
            btn.accent   = (slot.action == bridge::CommandCardAction::AdvanceAge ||
                            slot.action == bridge::CommandCardAction::LaunchNuke);
            hud_gfx.draw_button(btn);
            if (slot.action == bridge::CommandCardAction::AdvanceAge && hud_gfx.has_art_icons()) {
                const float ax = bx + 4.0f;
                const float ay = by + 2.5f;
                hud_gfx.rect(ax, ay, 22.0f, 22.0f, Vec4{0.035f, 0.043f, 0.068f, 0.94f});
                hud_gfx.rect_outline(ax, ay, 22.0f, 22.0f, 1.0f, Vec4{0.92f, 0.76f, 0.34f, 0.72f});
                hud_gfx.art_icon(ax + 1.0f, ay + 1.0f, 20.0f, render::HudArtCell::AgeAdvance,
                                 btn.enabled ? Vec4{1.0f, 1.0f, 1.0f, 1.0f} : Vec4{0.62f, 0.65f, 0.70f, 0.85f});
            }
            if (slot.action != bridge::CommandCardAction::None && (btn.active || (hover && btn.enabled) || btn.accent)) {
                const Vec4 rim = (btn.active || (hover && btn.enabled)) ? ui_theme::EMERALD : ui_theme::ACCENT;
                hud_gfx.rect(bx + 6.0f, by + 2.0f, cell_w - 12.0f, 2.0f, rim);
            }

            if (hover && slot.action != bridge::CommandCardAction::None) {
                hovered_slot = static_cast<i32>(idx);
                hovered_ax = bx + cell_w * 0.5f;
            }
        }
        if (hovered_slot >= 0) {
            const auto& hslot = ctx.cmd_slots[static_cast<u32>(hovered_slot)];
            bridge::CommandCardTooltip ctip{};
            hud.build_command_tooltip(snap, 0u, hslot.action, ctip);
            HudTooltipDesc tip{};
            tip.title           = ctip.title;
            tip.hotkey          = (ctip.hotkey[0] != '\0') ? ctip.hotkey : hslot.hotkey;
            tip.role_hint       = ctip.hint;
            tip.disabled_reason = ctip.disabled_reason;
            tip.cost_food       = static_cast<i32>(ctip.cost[0]);
            tip.cost_timber     = static_cast<i32>(ctip.cost[1]);
            tip.cost_metal      = static_cast<i32>(ctip.cost[2]);
            tip.cost_oil        = static_cast<i32>(ctip.cost[3]);
            tip.cost_wealth     = static_cast<i32>(ctip.cost[4]);
            tip.cost_knowledge  = static_cast<i32>(ctip.cost[5]);
            tip.min_age         = ctip.min_age;
            tip.enabled         = ctip.enabled;
            tip.affordable      = ctip.enabled;
            hud_gfx.draw_tooltip_card(hovered_ax, card_y, tip);
        }
    }

    // 7j-9. Capital Countdown Alert Banner
    if (snap.match_over == 0u) {
        for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
            if (snap.player_capital_countdown[pid] > 0u) {
                const u32 sec = (snap.player_capital_countdown[pid] + 19u) / 20u;
                char cap_msg[96]{};
                std::snprintf(cap_msg, sizeof(cap_msg), "%s CAPITAL FALLS IN %02u:%02u!",
                              (pid == 0u) ? "YOUR" : "ENEMY", sec / 60u, sec % 60u);
                const float cw = 360.0f, ch = 34.0f;
                const float cx = (static_cast<float>(win_w) - cw) * 0.5f;
                const float cy = TOP_BAR_H + 44.0f;
                draw_aoe_panel(hud_gfx, cx, cy, cw, ch, Vec4{1.0f, 0.30f, 0.24f, 0.96f}, Vec4{0.20f, 0.04f, 0.04f, 0.92f});
                draw_text_shadow(hud_gfx, cx + 28.0f, cy + 10.0f, 1.42f, Vec4{1.0f, 0.86f, 0.36f, 1.0f}, cap_msg);
                break;
            }
        }
    }

    // 7k-0. Pause Banner ([SPACE])
    if (ui_state.paused && snap.match_over == 0u) {
        const float pw = 360.0f, ph = 42.0f;
        const float px = (static_cast<float>(win_w) - pw) * 0.5f;
        const float py = TOP_BAR_H + 18.0f;
        draw_aoe_panel(hud_gfx, px, py, pw, ph, Vec4{0.96f, 0.82f, 0.32f, 0.96f}, Vec4{0.06f, 0.08f, 0.14f, 0.92f});
        draw_text_shadow(hud_gfx, px + 34.0f, py + 13.0f, 1.6f, Vec4{1.0f, 0.90f, 0.38f, 1.0f}, "PAUSED  -  PRESS [SPACE]");
    }

    // 7m. Global Production Queue Strip, Alert Pills & Victory Countdown Banners
    if (snap.match_over == 0u) {
        float qy = TOP_BAR_H + 10.0f;
        u32 qshown = 0u;
        for (u32 bi = 0u; bi < snap.building_count && qshown < 4u; ++bi) {
            const auto& b = snap.buildings[bi];
            if (b.player_id != 0u || b.train_queue_count == 0u) continue;
            const float qx = 12.0f, qw = 205.0f, qh = 26.0f;
            hud_gfx.rect(qx, qy, qw, qh, Vec4{0.05f, 0.08f, 0.13f, 0.86f});
            hud_gfx.rect(qx + 2.0f, qy + qh - 5.0f, (qw - 4.0f) * std::clamp(b.train_progress, 0.0f, 1.0f), 3.0f, Vec4{0.35f, 0.90f, 0.48f, 0.95f});
            hud_gfx.rect_outline(qx, qy, qw, qh, 1.0f, Vec4{0.78f, 0.66f, 0.32f, 0.85f});
            hud_gfx.icon(qx + 5.0f, qy + 4.0f, 14.0f, unit_archetype_icon(b.train_arch), Vec4{0.96f, 0.88f, 0.50f, 1.0f});
            char qbuf[64]{};
            std::snprintf(qbuf, sizeof(qbuf), "%s (%u) %u%%",
                          bridge::era_unit_name(b.train_arch, snap.player_age[0]),
                          static_cast<unsigned>(b.train_queue_count),
                          static_cast<unsigned>(b.train_progress * 100.0f));
            draw_text_shadow(hud_gfx, qx + 22.0f, qy + 5.0f, 1.02f, Vec4{0.92f, 0.96f, 1.0f, 1.0f}, qbuf);
            qy += qh + 5.0f;
            qshown++;
        }

        float ay = TOP_BAR_H + 10.0f;
        const float ax = static_cast<float>(win_w) - 218.0f;
        if (snap.player_idle_citizens[0] > 0u) {
            hud_gfx.rect(ax, ay, 206.0f, 24.0f, Vec4{0.18f, 0.14f, 0.05f, 0.90f});
            hud_gfx.rect_outline(ax, ay, 206.0f, 24.0f, 1.2f, Vec4{0.98f, 0.82f, 0.28f, 0.92f});
            char ibuf[48]{};
            std::snprintf(ibuf, sizeof(ibuf), "IDLE CITIZENS: %u [.]", snap.player_idle_citizens[0]);
            draw_text_shadow(hud_gfx, ax + 8.0f, ay + 5.0f, 1.05f, Vec4{1.0f, 0.90f, 0.42f, 1.0f}, ibuf);
            ay += 28.0f;
        }
        if (snap.player_under_attack_tick[0] > 0u && snap.tick <= snap.player_under_attack_tick[0] + 160u) {
            hud_gfx.rect(ax, ay, 206.0f, 24.0f, Vec4{0.42f, 0.08f, 0.08f, 0.92f});
            hud_gfx.rect_outline(ax, ay, 206.0f, 24.0f, 1.5f, Vec4{1.0f, 0.35f, 0.25f, 0.98f});
            draw_text_shadow(hud_gfx, ax + 8.0f, ay + 5.0f, 1.05f, Vec4{1.0f, 0.88f, 0.84f, 1.0f}, "UNDER ATTACK! [BKSP]");
            ay += 28.0f;
        }
        if (snap.player_wonder_points[0] > 0u || snap.player_patriot_respawn[0] > 0u) {
            char s6_buf[96]{};
            if (snap.player_patriot_respawn[0] > 0u) {
                std::snprintf(s6_buf, sizeof(s6_buf), "WP %u/8  |  PATRIOT %us",
                              static_cast<unsigned>(snap.player_wonder_points[0]),
                              static_cast<unsigned>((snap.player_patriot_respawn[0] + 19u) / 20u));
            } else {
                std::snprintf(s6_buf, sizeof(s6_buf), "WONDER PTS: %u/8",
                              static_cast<unsigned>(snap.player_wonder_points[0]));
            }
            hud_gfx.rect(ax, ay, 206.0f, 24.0f, ui_theme::SURFACE);
            hud_gfx.rect_outline(ax, ay, 206.0f, 24.0f, 1.0f, ui_theme::ACCENT_DIM);
            draw_text_shadow(hud_gfx, ax + 8.0f, ay + 6.0f, 1.00f, ui_theme::ACCENT, s6_buf);
            ay += 28.0f;
        }
        if (snap.wonder_victory_player < MAX_PLAYERS && snap.wonder_countdown_ticks > 0u) {
            char wbuf[64]{};
            std::snprintf(wbuf, sizeof(wbuf), "WONDER VICTORY P%u: %us",
                          static_cast<unsigned>(snap.wonder_victory_player + 1u),
                          static_cast<unsigned>(snap.wonder_countdown_ticks / 20u));
            const float bw = 290.0f, bx = (static_cast<float>(win_w) - bw) * 0.5f;
            draw_aoe_panel(hud_gfx, bx, TOP_BAR_H + 10.0f, bw, 28.0f, Vec4{1.0f, 0.86f, 0.30f, 0.96f}, Vec4{0.10f, 0.08f, 0.04f, 0.92f});
            draw_text_shadow(hud_gfx, bx + 18.0f, TOP_BAR_H + 16.0f, 1.2f, Vec4{1.0f, 0.92f, 0.40f, 1.0f}, wbuf);
        } else if (snap.territory_leader < MAX_PLAYERS && snap.territory_countdown_ticks > 0u) {
            char tbuf[64]{};
            std::snprintf(tbuf, sizeof(tbuf), "70%% TERRITORY P%u: %us",
                          static_cast<unsigned>(snap.territory_leader + 1u),
                          static_cast<unsigned>(snap.territory_countdown_ticks / 20u));
            const float bw = 290.0f, bx = (static_cast<float>(win_w) - bw) * 0.5f;
            draw_aoe_panel(hud_gfx, bx, TOP_BAR_H + 10.0f, bw, 28.0f, Vec4{0.42f, 0.88f, 1.0f, 0.96f}, Vec4{0.05f, 0.09f, 0.15f, 0.92f});
            draw_text_shadow(hud_gfx, bx + 18.0f, TOP_BAR_H + 16.0f, 1.2f, Vec4{0.65f, 0.95f, 1.0f, 1.0f}, tbuf);
        }
    }

    // Compact translucent bottom-right Nations age/score leaderboard (RoN:EE style)
    if (!any_modal_open && snap.match_over == 0u) {
        const float lb_w = 212.0f;
        const float row_h = 18.0f;
        const float lb_h = 20.0f + 4.0f * row_h + 6.0f;
        const float lb_x = static_cast<float>(win_w) - lb_w - 12.0f;
        const float lb_y = card_y - lb_h - 8.0f;
        if (lb_y > TOP_BAR_H + 36.0f) {
            hud_gfx.rect(lb_x, lb_y, lb_w, lb_h, Vec4{0.035f, 0.043f, 0.068f, 0.72f});
            hud_gfx.rect_outline(lb_x, lb_y, lb_w, lb_h, 1.0f, Vec4{0.878f, 0.722f, 0.329f, 0.42f});
            draw_text_shadow(hud_gfx, lb_x + 8.0f, lb_y + 4.0f, 0.95f, ui_theme::ACCENT, "NATIONS       AGE  SCORE");
            static const char* K_ROMAN_AGE[8] = { "I", "II", "III", "IV", "V", "VI", "VII", "VIII" };
            static const Vec4  K_NAT_BAR[4]   = {
                Vec4{0.84f, 0.22f, 0.22f, 0.95f}, Vec4{0.24f, 0.50f, 0.88f, 0.95f},
                Vec4{0.24f, 0.76f, 0.42f, 0.95f}, Vec4{0.88f, 0.68f, 0.20f, 0.95f},
            };
            const u32 bcnt = std::min<u32>(snap.building_count, bridge::BRIDGE_MAX_BUILDINGS);
            for (u32 p = 0u; p < 4u; ++p) {
                u32 pbld = 0u;
                for (u32 b = 0u; b < bcnt; ++b) {
                    if (snap.buildings[b].player_id == p) ++pbld;
                }
                const u8 age_i = (snap.player_age[p] < 8u) ? snap.player_age[p] : 7u;
                u32 tech_cnt = 0u;
                u64 tm = snap.player_tech_mask[p];
                while (tm != 0ull) { tech_cnt += static_cast<u32>(tm & 1ull); tm >>= 1u; }
                const u32 score = static_cast<u32>(age_i + 1u) * 100u + pbld * 15u + snap.player_pop_used[p] * 4u + tech_cnt * 25u;
                const float ry = lb_y + 20.0f + static_cast<float>(p) * row_h;
                hud_gfx.rect(lb_x + 6.0f, ry + 3.0f, 4.0f, row_h - 6.0f, K_NAT_BAR[p]);
                char lbuf[48]{};
                std::snprintf(lbuf, sizeof(lbuf), "%-9s  %3s  %4u",
                              K_NATIONS[snap.player_nation[p] % K_NUM_NATIONS].name, K_ROMAN_AGE[age_i], score);
                draw_text_shadow(hud_gfx, lb_x + 15.0f, ry + 3.0f, 0.95f,
                                 (p == 0u) ? ui_theme::TEXT_PRI : Vec4{0.78f, 0.82f, 0.88f, 0.92f}, lbuf);
            }
        }
    }

    // Click-to-Jump Tactical Alert Feed (left HUD edge above minimap)
    if (!any_modal_open && snap.match_over == 0u && ctx.alert_feed.count > 0u) {
        for (u32 ai = 0u; ai < ctx.alert_feed.count; ++ai) {
            const auto& al = ctx.alert_feed.items[ai];
            const float ax = 8.0f;
            const float ay = minimap_rect.y - 34.0f - static_cast<float>(ai) * 28.0f;
            const bool hov = HudRenderer::hit_test(mouse_x, mouse_y, ax, ay, 256.0f, 24.0f);
            hud_gfx.panel(ax, ay, 256.0f, 24.0f, hov ? ui_theme::HOVER : ui_theme::SURFACE,
                          hov ? al.color : ui_theme::BORDER, 1.0f);
            hud_gfx.rect(ax, ay, 3.0f, 24.0f, al.color);
            draw_text_shadow(hud_gfx, ax + 10.0f, ay + 6.0f, 0.92f, ui_theme::TEXT_PRI, al.text);
        }
    }
}

} // namespace ron::app
