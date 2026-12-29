// DOMINION 2026 — In-Game World-Space 2D Markers (Ticket T0.8 / VS-07)

#include "app/in_game_hud.hpp"
#include "app/match_setup.hpp"
#include "app/ui_modal_draw.hpp"
#include "render/overlay_types.hpp"
#include "sim/sim_world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ron::app {

using render::HudRenderer;
using render::Vec4;

void draw_world_hud_markers(HudRenderer& hud_gfx, const InGameHudContext& ctx) {
    if (ctx.ui_state.is_main_menu() || ctx.ui_state.is_ctw_map() || ctx.any_modal_open) return;
    const auto& snap = ctx.snap;
    const auto& hud = ctx.hud;
    const auto& sampler = ctx.sampler;
    const auto& last_vp = ctx.vp;
    const auto& last_inv_vp = ctx.inv_vp;
    const auto& eye = ctx.eye;
    const int win_w = ctx.win_w;
    const int win_h = ctx.win_h;
    const float mouse_x = ctx.mouse_x;
    const float mouse_y = ctx.mouse_y;
    const float time_sec = ctx.time_sec;
    const bool fog_enabled = ctx.fog_enabled;
    const bool marks_ready = ctx.marks_ready;
    const int player_nation = ctx.player_nation;
    constexpr float TOP_BAR_H = TOP_BAR_HEIGHT;
    const auto& mm = ctx.minimap_rect;
    auto in_minimap = [&](float px, float py, float pad_x = 8.0f) -> bool {
        return px >= mm.x - pad_x && px <= mm.x + mm.w + pad_x &&
               py >= mm.y - 8.0f && py <= mm.y + mm.h + 8.0f;
    };

    // 7a. World Resource Node markers — strictly FoW-gated + crisp dark translucent pills
    for (u32 r = 0u; r < snap.resource_node_count; ++r) {
        const auto& rn = snap.resource_nodes[r];
        if (rn.amount == 0u) continue;
        if (fog_enabled && !snap.is_fog_explored(rn.x, rn.z)) continue;
        const float wy = sampler.height_m(rn.x, rn.z) + 2.5f;
        float sx = 0.0f, sy = 0.0f;
        if (!project_world_to_screen(last_vp, rn.x, wy, rn.z, win_w, win_h, sx, sy)) continue;
        if (sx < -60.0f || sx > win_w + 60.0f || sy < TOP_BAR_H + 14.0f || sy > win_h - 40.0f || in_minimap(sx, sy, 48.0f)) continue;

        const char* lbl = "TIMBER";
        Vec4 col{0.58f, 0.96f, 0.48f, 1.00f};
        u32 rcell = render::HudArtCell::ResTimber;
        if (rn.kind == 1u)      { lbl = "METAL";    col = Vec4{0.88f, 0.92f, 1.00f, 1.00f}; rcell = render::HudArtCell::ResMetal; }
        else if (rn.kind == 2u) { lbl = "OIL";      col = Vec4{0.58f, 0.88f, 1.00f, 1.00f}; rcell = render::HudArtCell::ResOil; }
        else if (rn.kind == 3u) { lbl = "RUINS";    col = Vec4{1.00f, 0.88f, 0.34f, 1.00f}; rcell = render::HudArtCell::WonderPyramids; }
        else if (rn.kind == 4u) { lbl = "SILK";     col = Vec4{0.98f, 0.68f, 0.94f, 1.00f}; rcell = render::HudArtCell::ResWealth; }
        else if (rn.kind == 5u) { lbl = "SPICE";    col = Vec4{1.00f, 0.74f, 0.34f, 1.00f}; rcell = render::HudArtCell::ResWealth; }
        else if (rn.kind == 6u) { lbl = "URANIUM";  col = Vec4{0.56f, 1.00f, 0.44f, 1.00f}; rcell = render::HudArtCell::ResKnowledge; }
        else if (rn.kind == 7u) { lbl = "DIAMONDS"; col = Vec4{0.54f, 0.96f, 1.00f, 1.00f}; rcell = render::HudArtCell::ResWealth; }

        const bool use_art = hud_gfx.has_art_icons();
        const float lbl_scale = 1.08f;
        const float tw = HudRenderer::text_width(lbl, lbl_scale);
        const float icon_pad = use_art ? 18.0f : 12.0f;
        const float pill_w = icon_pad + tw + 10.0f;
        const float pill_h = 18.0f;
        const float pill_x = sx - pill_w * 0.5f;
        const float pill_y = sy - 24.0f;
        hud_gfx.rect(pill_x, pill_y, pill_w, pill_h, Vec4{0.031f, 0.035f, 0.055f, 0.88f});
        hud_gfx.rect_outline(pill_x, pill_y, pill_w, pill_h, 1.0f, Vec4{col.x, col.y, col.z, 0.72f});
        if (use_art) {
            hud_gfx.art_icon(pill_x + 3.0f, pill_y + 2.0f, 14.0f, rcell);
        } else {
            hud_gfx.rect(pill_x + 4.0f, pill_y + 5.0f, 7.0f, 7.0f, col);
        }
        draw_text_shadow(hud_gfx, pill_x + icon_pad + 2.0f, pill_y + 5.0f, lbl_scale, col, lbl);
    }

    // 7b-00. Visual Trade Route Road Dots (between friendly Cities/Markets) & Caravan Badges
    {
        float hx[16]{}, hz[16]{};
        u32 hcnt = 0u;
        bool has_mkt = false;
        float mx0 = 0.0f, mz0 = 0.0f;
        for (u32 b = 0u; b < snap.building_count; ++b) {
            const auto& bi = snap.buildings[b];
            if (bi.player_id != 0u || bi.completed == 0u) continue;
            const auto bt = static_cast<BuildingType>(bi.type_id);
            if (bt == BuildingType::CityCenter && hcnt < 16u) {
                hx[hcnt] = bi.x; hz[hcnt] = bi.z; hcnt++;
            } else if (bt == BuildingType::Market) {
                if (!has_mkt) { mx0 = bi.x; mz0 = bi.z; }
                has_mkt = true;
            }
        }
        if (has_mkt && hcnt > 0u) {
            if (hcnt == 1u) { hx[hcnt] = mx0; hz[hcnt] = mz0; hcnt++; }
            for (u32 h = 0u; h + 1u < hcnt; ++h) {
                constexpr int DOTS = 12;
                for (int k = 1; k < DOTS; ++k) {
                    const float t = static_cast<float>(k) / static_cast<float>(DOTS);
                    const float rx = hx[h] + (hx[h + 1u] - hx[h]) * t;
                    const float rz = hz[h] + (hz[h + 1u] - hz[h]) * t;
                    const float ry = sampler.height_m(rx, rz) + 0.35f;
                    float sx = 0.0f, sy = 0.0f;
                    if (project_world_to_screen(last_vp, rx, ry, rz, win_w, win_h, sx, sy) &&
                        sx >= 0.0f && sx <= win_w && sy >= TOP_BAR_H && sy <= win_h && !in_minimap(sx, sy)) {
                        hud_gfx.ring(sx, sy, 4.5f, 2.6f, 1.5f, 0.45f, Vec4{0.96f, 0.80f, 0.32f, 0.55f});
                    }
                }
            }
        }
        for (u32 i = 0u; i < snap.entity_count; ++i) {
            const auto& inst = snap.entities[i];
            if (inst.owner() != 0u || inst.model() != ARCHETYPE_CARAVAN) continue;
            const float gy = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]) + 3.0f;
            float sx = 0.0f, sy = 0.0f;
            if (project_world_to_screen(last_vp, inst.pos_curr[0], gy, inst.pos_curr[2], win_w, win_h, sx, sy) &&
                sx >= 0.0f && sx <= win_w && sy >= TOP_BAR_H && sy <= win_h && !in_minimap(sx, sy)) {
                draw_text_shadow(hud_gfx, sx - 16.0f, sy - 22.0f, 0.95f, Vec4{0.98f, 0.84f, 0.28f, 0.92f}, "TRADE");
            }
        }
    }

    // 7b-0. Supply Wagon 48 m Logistics Aura Rings, General Aura & Hostile Border Attrition Badges
    for (u32 i = 0u; i < snap.entity_count; ++i) {
        const auto& inst = snap.entities[i];
        if (inst.owner() != 0u) continue;
        const u32 arch_u = inst.model();
        if (arch_u == ARCHETYPE_GENERAL) {
            const float gx = inst.pos_curr[0];
            const float gz = inst.pos_curr[2];
            const float gy = sampler.height_m(gx, gz) + 0.38f;
            float cx = 0.0f, cy = 0.0f, ex = 0.0f, ey = 0.0f;
            if (project_world_to_screen(last_vp, gx, gy, gz, win_w, win_h, cx, cy) && !in_minimap(cx, cy)) {
                const bool is_sel = hud.selection().contains(snap.entity_handles[i]);
                if (is_sel) {
                    if (project_world_to_screen(last_vp, gx + static_cast<float>(GENERAL_AURA_M), gy, gz, win_w, win_h, ex, ey)) {
                        const float rx = std::clamp(std::fabs(ex - cx), 28.0f, 185.0f);
                        hud_gfx.ring(cx, cy, rx, rx * 0.54f, 1.4f, 0.03f, Vec4{0.98f, 0.84f, 0.28f, 0.34f});
                    }
                    draw_text_shadow(hud_gfx, cx - 12.0f, cy - 34.0f, 1.0f, Vec4{1.0f, 0.88f, 0.32f, 0.94f}, "GEN");
                }
            }
        } else if (arch_u == ARCHETYPE_SUPPLY_WAGON) {
            const float gx = inst.pos_curr[0];
            const float gz = inst.pos_curr[2];
            const float gy = sampler.height_m(gx, gz) + 0.35f;
            float cx = 0.0f, cy = 0.0f, ex = 0.0f, ey = 0.0f;
            if (project_world_to_screen(last_vp, gx, gy, gz, win_w, win_h, cx, cy) && !in_minimap(cx, cy)) {
                const bool is_sel = hud.selection().contains(snap.entity_handles[i]);
                if (is_sel && project_world_to_screen(last_vp, gx + static_cast<float>(SUPPLY_WAGON_AURA_M), gy, gz, win_w, win_h, ex, ey)) {
                    const float rx = std::clamp(std::fabs(ex - cx), 30.0f, 195.0f);
                    hud_gfx.ring(cx, cy, rx, rx * 0.54f, 1.1f, 0.008f, Vec4{0.34f, 0.82f, 0.88f, 0.16f});
                } else {
                    hud_gfx.ring(cx, cy, 10.0f, 5.5f, 1.0f, 0.02f, Vec4{0.32f, 0.82f, 0.88f, 0.22f});
                }
            }
        } else if (arch_u < 100u && arch_u != 4u && arch_u != 5u && arch_u != 7u) {
            const int gx_cell = std::clamp(static_cast<int>(inst.pos_curr[0] / 8.0f), 0, 511);
            const int gz_cell = std::clamp(static_cast<int>(inst.pos_curr[2] / 8.0f), 0, 511);
            const u8 cell_owner = snap.territory_owner[gz_cell * 512 + gx_cell];
            if (cell_owner != 0u && cell_owner != 1u) {
                bool supplied = false;
                constexpr float AURA_SQ = static_cast<float>(SUPPLY_WAGON_AURA_M * SUPPLY_WAGON_AURA_M);
                for (u32 w = 0u; w < snap.entity_count; ++w) {
                    if (snap.entities[w].owner() != 0u || snap.entities[w].model() != ARCHETYPE_SUPPLY_WAGON) continue;
                    const float dx = inst.pos_curr[0] - snap.entities[w].pos_curr[0];
                    const float dz = inst.pos_curr[2] - snap.entities[w].pos_curr[2];
                    if (dx * dx + dz * dz <= AURA_SQ) { supplied = true; break; }
                }
                const float gy = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]) + 3.2f;
                float sx = 0.0f, sy = 0.0f;
                if (project_world_to_screen(last_vp, inst.pos_curr[0], gy, inst.pos_curr[2], win_w, win_h, sx, sy) &&
                    sx >= 0.0f && sx <= win_w && sy >= TOP_BAR_H && sy <= win_h && !in_minimap(sx, sy)) {
                    if (supplied) {
                        draw_text_shadow(hud_gfx, sx - 12.0f, sy - 26.0f, 1.0f, Vec4{0.35f, 0.95f, 1.0f, 0.92f}, "SUP");
                    } else {
                        const float pulse = 0.55f + 0.45f * std::sin(time_sec * 8.0f);
                        draw_text_shadow(hud_gfx, sx - 16.0f, sy - 26.0f, 1.05f, Vec4{1.0f, 0.24f, 0.18f, pulse}, "ATTR!");
                    }
                }
            }
        }
    }

    // 7b. Crisp grounded selection decals (GPU BarDraw handles world-space HP bars)
    for (u32 i = 0u; i < snap.entity_count; ++i) {
        const bool is_sel = hud.selection().contains(snap.entity_handles[i]);
        const auto& inst = snap.entities[i];
        if (!is_sel && marks_ready) continue;
        const bool is_dmg = (inst.hp > 0.0f && inst.hp < 0.99f);
        if (!is_sel && !is_dmg) continue;

        const float gy_sel = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]);
        float sx = 0.0f, sy = 0.0f;
        if (!project_world_to_screen(last_vp, inst.pos_curr[0], gy_sel + 0.18f, inst.pos_curr[2], win_w, win_h, sx, sy)) continue;
        if (sx < -60.0f || sx > win_w + 60.0f || sy < TOP_BAR_H || sy > win_h + 40.0f || in_minimap(sx, sy)) continue;

        const u32 arch_ui = inst.model();
        const float world_r = (arch_ui == 100u) ? 7.5f
                            : (arch_ui >= 100u) ? 5.2f
                            : (arch_ui == 1u || arch_ui == 2u || arch_ui == ARCHETYPE_SUPPLY_WAGON || arch_ui == ARCHETYPE_GENERAL) ? 2.6f
                            : 1.7f;
        float ex = sx + 14.0f, ey = sy;
        float r = 14.0f;
        if (project_world_to_screen(last_vp, inst.pos_curr[0] + world_r, gy_sel + 0.18f, inst.pos_curr[2], win_w, win_h, ex, ey)) {
            r = std::clamp(std::fabs(ex - sx), 8.0f, 34.0f);
        }
        if (is_sel) {
            const bool friendly = (inst.owner() == 0u);
            const Vec4 decal_col = friendly ? Vec4{0.94f, 0.80f, 0.34f, 0.90f}
                                            : Vec4{0.92f, 0.30f, 0.22f, 0.90f};
            if (arch_ui >= 100u) {
                // Skip back edges incident to the corner farthest from eye (prevents lines cutting over roof)
                const float br = (arch_ui == 100u) ? 16.0f : 9.8f;
                const float cx_w = inst.pos_curr[0], cz_w = inst.pos_curr[2];
                const float gx_c[4] = { cx_w - br, cx_w + br, cx_w + br, cx_w - br };
                const float gz_c[4] = { cz_w - br, cz_w - br, cz_w + br, cz_w + br };
                int far_idx = 0; float max_d2 = -1.0f;
                float px[4]{}, py[4]{}; bool ok[4]{};
                for (int c = 0; c < 4; ++c) {
                    const float dx = gx_c[c] - eye.x, dz = gz_c[c] - eye.z;
                    if (dx * dx + dz * dz > max_d2) { max_d2 = dx * dx + dz * dz; far_idx = c; }
                    ok[c] = project_world_to_screen(last_vp, gx_c[c], sampler.height_m(gx_c[c], gz_c[c]) + 0.25f, gz_c[c], win_w, win_h, px[c], py[c]);
                }
                for (int e = 0; e < 4; ++e) {
                    const int a = e, b = (e + 1) & 3;
                    if (!ok[a] || !ok[b]) continue;
                    if (a == far_idx || b == far_idx) {
                        const int vis = (a == far_idx) ? b : a;
                        hud_gfx.line(px[vis], py[vis], px[vis] + (px[far_idx] - px[vis]) * 0.22f, py[vis] + (py[far_idx] - py[vis]) * 0.22f, 2.2f, decal_col);
                    } else {
                        hud_gfx.line(px[a], py[a], px[b], py[b], 2.2f, decal_col);
                    }
                }
            } else {
                const Vec4 shadow_col{0.04f, 0.05f, 0.06f, 0.55f};
                hud_gfx.ring(sx, sy + 1.5f, r + 1.2f, (r + 1.2f) * 0.52f, 2.2f, 0.0f, shadow_col);
                hud_gfx.ring(sx, sy + 0.5f, r, r * 0.52f, 1.5f, 0.08f, decal_col);
            }
        }
        if (!marks_ready) {
            const float bw = std::clamp(r * 2.0f, 14.0f, 64.0f);
            const float bh = 4.0f;
            const float bx = sx - bw * 0.5f;
            const float by = sy - r - 8.0f;
            hud_gfx.rect(bx, by, bw, bh, Vec4{0.08f, 0.08f, 0.10f, 0.85f});
            Vec4 hcol = (inst.hp > 0.55f) ? Vec4{0.20f, 0.92f, 0.35f, 0.95f}
                      : (inst.hp > 0.25f ? Vec4{0.96f, 0.82f, 0.20f, 0.95f}
                                         : Vec4{0.96f, 0.22f, 0.20f, 0.95f});
            hud_gfx.rect(bx + 1.0f, by + 1.0f, std::max(0.0f, (bw - 2.0f) * inst.hp), bh - 2.0f, hcol);
        }
    }

    // 7c. City Nameplate Banners, Under-Construction Progress & Garrison Badges
    static const char* K_CITY_NAMES[K_NUM_NATIONS] = { "ROME", "BERLIN", "WASHINGTON", "KYOTO", "ATHENS", "THEBES", "BEIJING", "LONDON", "PARIS", "MOSCOW", "ISTANBUL", "DELHI" };
    for (u32 b = 0u; b < snap.building_count; ++b) {
        const auto& bi = snap.buildings[b];
        const bool is_city = (bi.type_id == static_cast<u8>(BuildingType::CityCenter));
        if (bi.completed != 0u && bi.garrison_count == 0u && !is_city) continue;
        const float wy = sampler.height_m(bi.x, bi.z) + (is_city ? 16.0f : 5.0f);
        float sx = 0.0f, sy = 0.0f;
        if (!project_world_to_screen(last_vp, bi.x, wy, bi.z, win_w, win_h, sx, sy)) continue;
        if (sx < -60.0f || sx > win_w + 60.0f || sy < TOP_BAR_H + 14.0f || sy > win_h - 20.0f || in_minimap(sx, sy)) continue;

        if (is_city && bi.completed != 0u) {
            const u32 pid = bi.player_id;
            const char* cname = (pid == 0u) ? K_CITY_NAMES[player_nation % K_NUM_NATIONS]
                                            : K_CITY_NAMES[(player_nation + pid) % K_NUM_NATIONS];
            const float tw = HudRenderer::text_width(cname, 1.25f);
            const float bw = tw + 24.0f;
            const float bx = sx - bw * 0.5f;
            const float by = sy - 18.0f;
            const Vec4 pc = render::overlay_palette(static_cast<u8>(pid + 1u));
            hud_gfx.rect(bx, by, bw, 16.0f, Vec4{0.05f, 0.07f, 0.12f, 0.84f});
            hud_gfx.rect(bx, by, 5.0f, 16.0f, Vec4{pc.x, pc.y, pc.z, 0.98f});
            hud_gfx.rect_outline(bx, by, bw, 16.0f, 1.0f, Vec4{0.78f, 0.65f, 0.34f, 0.85f});
            draw_text_shadow(hud_gfx, bx + 10.0f, by + 4.0f, 1.25f, Vec4{0.96f, 0.94f, 0.86f, 1.0f}, cname);
        }

        if (bi.completed == 0u) {
            const float bw = 56.0f;
            hud_gfx.rect(sx - bw * 0.5f, sy - 16.0f, bw, 7.0f, Vec4{0.08f, 0.09f, 0.12f, 0.88f});
            hud_gfx.rect(sx - bw * 0.5f + 1.0f, sy - 15.0f, (bw - 2.0f) * bi.progress, 5.0f, Vec4{0.98f, 0.82f, 0.20f, 0.95f});
            char pbuf[24]{};
            std::snprintf(pbuf, sizeof(pbuf), "BLD %u%%", static_cast<unsigned>(bi.progress * 100.0f));
            hud_gfx.text(sx - 24.0f, sy - 28.0f, 1.15f, Vec4{0.98f, 0.88f, 0.35f, 1.0f}, pbuf);
        } else if (bi.garrison_count > 0u) {
            char gbuf[24]{};
            std::snprintf(gbuf, sizeof(gbuf), "GAR:%u", static_cast<unsigned>(bi.garrison_count));
            hud_gfx.rect(sx - 24.0f, sy - 22.0f, 48.0f, 15.0f, Vec4{0.08f, 0.22f, 0.32f, 0.88f});
            hud_gfx.text(sx - 20.0f, sy - 18.0f, 1.15f, Vec4{0.45f, 0.95f, 1.0f, 1.0f}, gbuf);
        }
    }

    // 7d-0. Slim Combat Projectile Motion Tracers
    for (u32 pr = 0u; pr < snap.projectile_count; ++pr) {
        const auto& rp = snap.projectiles[pr];
        const float g0 = sampler.height_m(rp.pos_prev[0], rp.pos_prev[2]);
        const float g1 = sampler.height_m(rp.pos_curr[0], rp.pos_curr[2]);
        float sx0 = 0.0f, sy0 = 0.0f, sx1 = 0.0f, sy1 = 0.0f;
        if (!project_world_to_screen(last_vp, rp.pos_prev[0], g0 + rp.pos_prev[1] + 1.5f, rp.pos_prev[2], win_w, win_h, sx0, sy0)) continue;
        if (!project_world_to_screen(last_vp, rp.pos_curr[0], g1 + rp.pos_curr[1] + 1.5f, rp.pos_curr[2], win_w, win_h, sx1, sy1)) continue;
        const bool heavy = (rp.kind >= 1u);
        const Vec4 tcol = heavy ? Vec4{1.0f, 0.58f, 0.22f, 0.86f} : Vec4{1.0f, 0.90f, 0.62f, 0.72f};
        hud_gfx.line(sx0, sy0, sx1, sy1, heavy ? 2.2f : 1.5f, tcol);
        hud_gfx.rect(sx1 - 1.5f, sy1 - 1.5f, 3.0f, 3.0f, Vec4{1.0f, 0.96f, 0.82f, 0.92f});
    }

    // 7d. Contracting ground-order ping (0.45s decay)
    if (ctx.order_marker.ttl_sec > 0.0f) {
        const float wy = sampler.height_m(ctx.order_marker.wx, ctx.order_marker.wz) + 0.5f;
        float sx = 0.0f, sy = 0.0f;
        if (project_world_to_screen(last_vp, ctx.order_marker.wx, wy, ctx.order_marker.wz, win_w, win_h, sx, sy)) {
            const float u = std::clamp(ctx.order_marker.ttl_sec / 0.45f, 0.0f, 1.0f);
            const float s = 7.0f + u * 26.0f;
            const Vec4 col = ctx.order_marker.attack ? Vec4{1.0f, 0.28f, 0.20f, u} : Vec4{0.26f, 0.96f, 0.48f, u};
            hud_gfx.ring(sx, sy, s, s * 0.56f, 2.4f, 0.14f, col);
            hud_gfx.ring(sx, sy, s * 0.42f, s * 0.24f, 1.6f, 0.28f, col);
        }
    }

    // 7e. Build / Nuke placement ghost under cursor (+ City Economic Radius Ring)
    if (hud.has_pending_build()) {
        for (u32 b = 0u; b < snap.building_count; ++b) {
            const auto& ci = snap.buildings[b];
            if (ci.player_id != 0u || ci.completed == 0u) continue;
            if (static_cast<BuildingType>(ci.type_id) != BuildingType::CityCenter) continue;
            const float cy = sampler.height_m(ci.x, ci.z) + 0.5f;
            const float er_m = static_cast<float>(compute_city_economic_radius_m(ci.city_tier, snap.player_nation[0]));
            float csx = 0.0f, csy = 0.0f, esx = 0.0f, esy = 0.0f;
            if (project_world_to_screen(last_vp, ci.x, cy, ci.z, win_w, win_h, csx, csy) &&
                project_world_to_screen(last_vp, ci.x + er_m, cy, ci.z, win_w, win_h, esx, esy)) {
                const float rx_px = std::clamp(std::fabs(esx - csx), 28.0f, 460.0f);
                hud_gfx.ring(csx, csy, rx_px, rx_px * 0.55f, 2.0f, 0.06f, Vec4{0.96f, 0.84f, 0.36f, 0.55f});
            }
        }
    }
    if (hud.has_pending_build() || hud.is_nuke_mode()) {
        float gx = 0.0f, gz = 0.0f;
        if (raycast_terrain(last_inv_vp, eye, sampler, mouse_x, mouse_y, win_w, win_h, gx, gz)) {
            const float gy = sampler.height_m(gx, gz);
            float sx = 0.0f, sy = 0.0f;
            if (project_world_to_screen(last_vp, gx, gy + 0.5f, gz, win_w, win_h, sx, sy)) {
                if (hud.has_pending_build()) {
                    const bool valid = (gy >= 0.5f);
                    const Vec4 edge = valid ? Vec4{0.30f, 1.00f, 0.48f, 0.95f} : Vec4{1.00f, 0.30f, 0.30f, 0.95f};
                    hud_gfx.ring(sx, sy, 36.0f, 20.0f, 2.6f, 0.24f, edge);
                    const BuildingType pb = hud.pending_build();
                    if (pb == BuildingType::CityCenter || pb == BuildingType::Fort) {
                        const float border_m = (pb == BuildingType::CityCenter) ? 220.0f : 150.0f;
                        float bx = 0.0f, by = 0.0f;
                        if (project_world_to_screen(last_vp, gx + border_m, gy + 0.5f, gz, win_w, win_h, bx, by)) {
                            const float brx = std::clamp(std::fabs(bx - sx), 48.0f, 640.0f);
                            hud_gfx.ring(sx, sy, brx, brx * 0.56f, 2.2f, 0.04f, Vec4{0.40f, 0.86f, 1.0f, 0.72f});
                        }
                        float fx = 0.0f, fy = 0.0f;
                        if (project_world_to_screen(last_vp, gx + 65.0f, gy + 0.5f, gz, win_w, win_h, fx, fy)) {
                            const float frx = std::clamp(std::fabs(fx - sx), 30.0f, 360.0f);
                            hud_gfx.ring(sx, sy, frx, frx * 0.56f, 1.8f, 0.05f, Vec4{1.0f, 0.78f, 0.25f, 0.68f});
                        }
                    }
                    draw_text_shadow(hud_gfx, sx - 28.0f, sy - 34.0f, 1.45f, edge, building_short_name(pb));
                } else {
                    const Vec4 red{1.00f, 0.24f, 0.18f, 0.95f};
                    hud_gfx.ring(sx, sy, 52.0f, 29.0f, 3.0f, 0.20f, red);
                    hud_gfx.ring(sx, sy, 22.0f, 12.0f, 2.0f, 0.15f, Vec4{1.00f, 0.72f, 0.20f, 0.92f});
                    draw_text_shadow(hud_gfx, sx - 36.0f, sy - 46.0f, 1.45f, red, "NUKE TARGET");
                }
            }
        }
    }

    // 7f. LMB Drag-Box Selection Marquee
    if (ctx.lmb_down) {
        const float dx = mouse_x - ctx.drag_start_x;
        const float dy = mouse_y - ctx.drag_start_y;
        if (dx * dx + dy * dy >= 64.0f) {
            const float rx = std::min(ctx.drag_start_x, mouse_x);
            const float ry = std::min(ctx.drag_start_y, mouse_y);
            hud_gfx.rect(rx, ry, std::fabs(dx), std::fabs(dy), Vec4{0.18f, 0.85f, 0.35f, 0.16f});
            hud_gfx.rect_outline(rx, ry, std::fabs(dx), std::fabs(dy), 1.5f, Vec4{0.30f, 1.00f, 0.45f, 0.92f});
        }
    }
}

void draw_rmb_formation_preview(HudRenderer& hud_gfx, const InGameHudContext& ctx) {
    if (!ctx.rmb_drag_active || ctx.hud.selection().count <= 1u) return;
    float cur_wx = ctx.rmb_drag_wx;
    float cur_wz = ctx.rmb_drag_wz;
    if (!raycast_terrain(ctx.inv_vp, ctx.eye, ctx.sampler, ctx.mouse_x, ctx.mouse_y, ctx.win_w, ctx.win_h, cur_wx, cur_wz)) {
        return;
    }
    const float ddx = cur_wx - ctx.rmb_drag_wx;
    const float ddz = cur_wz - ctx.rmb_drag_wz;
    const float dlen = std::sqrt(ddx * ddx + ddz * ddz);
    if (dlen < 4.0f) return;

    float dir_x = ddx / dlen;
    float dir_z = ddz / dlen;
    if (ctx.current_formation == FormationType::Line) {
        const float px = -dir_z;
        const float pz = dir_x;
        dir_x = px;
        dir_z = pz;
    }
    const float sp = std::clamp(dlen / static_cast<float>(std::min<u32>(ctx.hud.selection().count, 10u)), 4.5f, 14.0f);
    const float cx = 0.5f * (ctx.rmb_drag_wx + cur_wx);
    const float cz = 0.5f * (ctx.rmb_drag_wz + cur_wz);
    const u32 preview_n = std::min<u32>(ctx.hud.selection().count, 32u);
    for (u32 si = 0u; si < preview_n; ++si) {
        float fx = cx, fz = cz;
        bridge::RtsHudController::compute_formation_slot(si, preview_n, cx, cz, dir_x, dir_z, sp, ctx.current_formation, fx, fz);
        float psx = 0.0f, psy = 0.0f;
        if (project_world_to_screen(ctx.vp, fx, ctx.sampler.height_m(fx, fz) + 0.6f, fz, ctx.win_w, ctx.win_h, psx, psy)) {
            hud_gfx.ring(psx, psy, 8.0f, 5.5f, 1.8f, 0.25f, Vec4{1.0f, 0.88f, 0.34f, 0.88f});
        }
    }
}

} // namespace ron::app
