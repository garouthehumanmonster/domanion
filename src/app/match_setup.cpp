// DOMINION 2026 — Match Setup, Terrain Math & World Props Implementation (Ticket T0.5 / VS-04)

#include "app/match_setup.hpp"
#include "app/hud_catalog.hpp"
#include "sim/warfare_fow.hpp"

#include <algorithm>
#include <cmath>

namespace ron::app {

bool raycast_terrain(
    const render::Mat4& inv_vp,
    const render::Vec3& eye,
    const render::HeightSampler& sampler,
    float mouse_x, float mouse_y,
    int win_w, int win_h,
    float& out_x, float& out_z) noexcept
{
    if (win_w <= 0 || win_h <= 0) return false;
    const float ndc_x = (2.0f * mouse_x / static_cast<float>(win_w)) - 1.0f;
    const float ndc_y = 1.0f - (2.0f * mouse_y / static_cast<float>(win_h));

    auto unproj = [&](float z_ndc) -> render::Vec3 {
        const float x = inv_vp.m[0] * ndc_x + inv_vp.m[4] * ndc_y + inv_vp.m[8]  * z_ndc + inv_vp.m[12];
        const float y = inv_vp.m[1] * ndc_x + inv_vp.m[5] * ndc_y + inv_vp.m[9]  * z_ndc + inv_vp.m[13];
        const float z = inv_vp.m[2] * ndc_x + inv_vp.m[6] * ndc_y + inv_vp.m[10] * z_ndc + inv_vp.m[14];
        const float w = inv_vp.m[3] * ndc_x + inv_vp.m[7] * ndc_y + inv_vp.m[11] * z_ndc + inv_vp.m[15];
        const float inv_w = (std::fabs(w) > 1e-6f) ? (1.0f / w) : 1.0f;
        return render::Vec3{ x * inv_w, y * inv_w, z * inv_w };
    };

    const render::Vec3 p_far = unproj(0.01f);
    render::Vec3 dir{ p_far.x - eye.x, p_far.y - eye.y, p_far.z - eye.z };
    const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (len < 1e-5f) return false;
    dir.x /= len; dir.y /= len; dir.z /= len;

    float t_prev = 0.0f;
    float t = 5.0f;
    for (int step = 0; step < 500; ++step) {
        const float px = eye.x + dir.x * t;
        const float py = eye.y + dir.y * t;
        const float pz = eye.z + dir.z * t;
        if (px >= 0.0f && px <= 4095.0f && pz >= 0.0f && pz <= 4095.0f) {
            const float h = sampler.height_m(px, pz);
            if (py <= h) {
                float lo = t_prev, hi = t;
                for (int b = 0; b < 8; ++b) {
                    const float mid = 0.5f * (lo + hi);
                    const float mx = std::clamp(eye.x + dir.x * mid, 0.0f, 4095.0f);
                    const float my = eye.y + dir.y * mid;
                    const float mz = std::clamp(eye.z + dir.z * mid, 0.0f, 4095.0f);
                    if (my <= sampler.height_m(mx, mz)) hi = mid;
                    else lo = mid;
                }
                out_x = std::clamp(eye.x + dir.x * hi, 0.0f, 4095.0f);
                out_z = std::clamp(eye.z + dir.z * hi, 0.0f, 4095.0f);
                return true;
            }
        }
        t_prev = t;
        t += 8.0f;
    }
    return false;
}

bool project_world_to_screen(
    const render::Mat4& vp, float wx, float wy, float wz,
    int win_w, int win_h, float& out_sx, float& out_sy) noexcept
{
    const float cx = vp.m[0] * wx + vp.m[4] * wy + vp.m[8]  * wz + vp.m[12];
    const float cy = vp.m[1] * wx + vp.m[5] * wy + vp.m[9]  * wz + vp.m[13];
    const float cw = vp.m[3] * wx + vp.m[7] * wy + vp.m[11] * wz + vp.m[15];
    if (cw <= 0.05f) return false;
    const float ndc_x = cx / cw;
    const float ndc_y = cy / cw;
    out_sx = (ndc_x * 0.5f + 0.5f) * static_cast<float>(win_w);
    out_sy = (0.5f - ndc_y * 0.5f) * static_cast<float>(win_h);
    return true;
}

float sample_building_ground_y(
    const render::HeightSampler& sampler,
    float wx, float wz, float half_r, float plinth_sink) noexcept
{
    float h = sampler.height_m(wx, wz);
    h = std::max(h, sampler.height_m(std::clamp(wx + half_r, 0.0f, 4095.0f), wz));
    h = std::max(h, sampler.height_m(std::clamp(wx - half_r, 0.0f, 4095.0f), wz));
    h = std::max(h, sampler.height_m(wx, std::clamp(wz + half_r, 0.0f, 4095.0f)));
    h = std::max(h, sampler.height_m(wx, std::clamp(wz - half_r, 0.0f, 4095.0f)));
    return h - plinth_sink;
}

void populate_world_props(
    std::vector<WorldProp>& out_props,
    const render::HeightSampler& sampler,
    u64 seed,
    const Vec2fx* capitals,
    int active_players)
{
    out_props.clear();
    out_props.reserve(3400u);
    u64 rng = seed ^ 0x9E3779B97F4A7C15ull;
    auto next_u32 = [&]() -> u32 {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<u32>(rng >> 32);
    };
    auto rand_f = [&]() -> float {
        return static_cast<float>(next_u32() & 0xFFFFu) / 65535.0f;
    };
    auto far_from_capitals = [&](float x, float z, float min_d) -> bool {
        const float min_dsq = min_d * min_d;
        for (int p = 0; p < active_players; ++p) {
            const float cx = bridge::fx32_to_f32(capitals[p].x);
            const float cz = bridge::fx32_to_f32(capitals[p].z);
            const float dx = x - cx, dz = z - cz;
            if (dx * dx + dz * dz < min_dsq) return false;
        }
        return true;
    };

    const float sk_x = (active_players > 0) ? (bridge::fx32_to_f32(capitals[0].x) + 90.0f) : 1490.0f;
    const float sk_z = (active_players > 0) ? (bridge::fx32_to_f32(capitals[0].z) + 20.0f) : 2068.0f;
    auto in_skirmish_zone = [&](float x, float z) -> bool {
        const float dx = x - sk_x, dz = z - sk_z;
        return (dx * dx + dz * dz) < (44.0f * 44.0f);
    };

    // 1. Lush framing groves, bushes (58) & boulders (57) right around each capital (20..68 m, h >= 2.2 m)
    for (int p = 0; p < active_players; ++p) {
        const float cx = bridge::fx32_to_f32(capitals[p].x);
        const float cz = bridge::fx32_to_f32(capitals[p].z);
        for (int k = 0; k < 108; ++k) {
            const float ang = (static_cast<float>(k) / 108.0f) * 6.28318f + (rand_f() - 0.5f) * 0.16f;
            const float rad = 20.0f + rand_f() * 48.0f;
            const float tx = std::clamp(cx + std::cos(ang) * rad, 64.0f, 4030.0f);
            const float tz = std::clamp(cz + std::sin(ang) * rad, 64.0f, 4030.0f);
            const float th = sampler.height_m(tx, tz);
            if (th < 2.2f || th > 205.0f || in_skirmish_zone(tx, tz)) continue;
            WorldProp wp{};
            wp.x = tx; wp.y = th; wp.z = tz;
            wp.scale = 1.35f + rand_f() * 0.55f;
            wp.yaw = rand_f() * 6.28318f;
            wp.model_id = (th > 105.0f || (next_u32() % 3u) == 0u) ? 55u : 54u;
            out_props.push_back(wp);
        }
        // Undergrowth bushes (model 58: res_berry_bush) tucked around capital meadows
        for (int b = 0; b < 56; ++b) {
            const float ang = rand_f() * 6.28318f;
            const float rad = 18.0f + rand_f() * 42.0f;
            const float bx = std::clamp(cx + std::cos(ang) * rad, 64.0f, 4030.0f);
            const float bz = std::clamp(cz + std::sin(ang) * rad, 64.0f, 4030.0f);
            const float bh = sampler.height_m(bx, bz);
            if (bh < 2.2f || bh > 195.0f || in_skirmish_zone(bx, bz)) continue;
            WorldProp bp{};
            bp.x = bx; bp.y = bh; bp.z = bz;
            bp.scale = 1.35f + rand_f() * 0.95f;
            bp.yaw = rand_f() * 6.28318f;
            bp.model_id = 58u;
            out_props.push_back(bp);
        }
        // Framing boulders (model 57: prop_rock)
        for (int r = 0; r < 16; ++r) {
            const float ang = rand_f() * 6.28318f;
            const float rad = 36.0f + rand_f() * 48.0f;
            const float rx = std::clamp(cx + std::cos(ang) * rad, 64.0f, 4030.0f);
            const float rz = std::clamp(cz + std::sin(ang) * rad, 64.0f, 4030.0f);
            const float rh = sampler.height_m(rx, rz);
            if (rh < 2.2f || rh > 215.0f || in_skirmish_zone(rx, rz)) continue;
            WorldProp rp{};
            rp.x = rx; rp.y = rh; rp.z = rz;
            rp.scale = 0.95f + rand_f() * 0.70f;
            rp.yaw = rand_f() * 6.28318f;
            rp.model_id = 57u;
            out_props.push_back(rp);
        }
        // Inner-ring city storytelling: bush clusters & paired garden boulders (22..36 m)
        for (int sc = 0; sc < 14; ++sc) {
            const float ang = (static_cast<float>(sc) / 14.0f) * 6.28318f + (rand_f() - 0.5f) * 0.25f;
            const float rad = 22.0f + rand_f() * 14.0f;
            const float sx = std::clamp(cx + std::cos(ang) * rad, 64.0f, 4030.0f);
            const float sz = std::clamp(cz + std::sin(ang) * rad, 64.0f, 4030.0f);
            if (in_skirmish_zone(sx, sz)) continue;
            const float sh = sampler.height_m(sx, sz);
            if (sh < 2.2f || sh > 195.0f) continue;
            WorldProp sp{};
            sp.x = sx; sp.y = sh; sp.z = sz;
            sp.scale = 0.85f + rand_f() * 0.65f;
            sp.yaw = rand_f() * 6.28318f;
            sp.model_id = 58u;
            out_props.push_back(sp);
        }
        for (int rc = 0; rc < 6; ++rc) {
            const float ang = (static_cast<float>(rc) / 6.0f) * 6.28318f + 0.42f + (rand_f() - 0.5f) * 0.30f;
            const float rad = 28.0f + rand_f() * 16.0f;
            const float rx = std::clamp(cx + std::cos(ang) * rad, 64.0f, 4030.0f);
            const float rz = std::clamp(cz + std::sin(ang) * rad, 64.0f, 4030.0f);
            if (in_skirmish_zone(rx, rz)) continue;
            const float rh = sampler.height_m(rx, rz);
            if (rh < 2.2f || rh > 215.0f) continue;
            for (int sub = 0; sub < 3; ++sub) {
                const float ox = (sub == 0) ? 0.0f : ((sub == 1 ? 1.8f : -1.5f) + (rand_f() - 0.5f) * 0.8f);
                const float oz = (sub == 0) ? 0.0f : ((sub == 1 ? 1.2f : -1.6f) + (rand_f() - 0.5f) * 0.8f);
                const float px = std::clamp(rx + ox, 64.0f, 4030.0f);
                const float pz = std::clamp(rz + oz, 64.0f, 4030.0f);
                if (in_skirmish_zone(px, pz)) continue;
                WorldProp rp{};
                rp.x = px; rp.y = sampler.height_m(px, pz); rp.z = pz;
                rp.scale = (sub == 0) ? (0.88f + rand_f() * 0.38f) : (0.42f + rand_f() * 0.30f);
                rp.yaw = rand_f() * 6.28318f;
                rp.model_id = 57u;
                out_props.push_back(rp);
            }
        }
        // Deterministic RoN:EE opening-frame framing vignettes (tight inside 68m camera frustum)
        struct FrameProp { float dx; float dz; float sc; float yaw; u32 mid; };
        static const FrameProp K_CITY_VIGNETTE[] = {
            { -26.0f, -15.5f, 1.04f, 0.4f, 54u },
            { -30.5f, -11.5f, 0.94f, 2.2f, 54u },
            { -33.0f, -16.0f, 0.88f, 4.1f, 55u },
            { -36.5f, -23.0f, 1.05f, 1.2f, 54u },
            { -42.0f, -28.5f, 1.12f, 3.7f, 55u },
            { -45.5f, -22.5f, 0.94f, 5.1f, 54u },
            { -38.5f, -29.5f, 0.95f, 0.8f, 58u },
            { -43.5f, -32.5f, 1.08f, 2.4f, 58u },
            { -35.0f, -27.0f, 0.88f, 4.6f, 57u },
            { -23.0f, -13.0f, 1.08f, 1.3f, 58u },
            { -27.5f, -14.2f, 0.94f, 3.6f, 58u },
            { -15.8f, -15.8f, 0.72f, 0.9f, 57u },
            { -14.2f, -15.0f, 0.44f, 2.7f, 57u },
            {  17.5f, -19.0f, 1.00f, 1.6f, 54u },
            {  24.0f, -16.5f, 0.90f, 4.8f, 54u },
            {  13.5f, -17.5f, 1.04f, 2.9f, 58u },
            {  29.0f,  -3.0f, 0.96f, 0.7f, 54u },
            {  26.0f,  -5.5f, 0.95f, 3.4f, 58u },
            {  27.5f,   1.0f, 0.56f, 1.9f, 57u },
        };
        for (const auto& fp : K_CITY_VIGNETTE) {
            const float px = std::clamp(cx + fp.dx, 64.0f, 4030.0f);
            const float pz = std::clamp(cz + fp.dz, 64.0f, 4030.0f);
            if (in_skirmish_zone(px, pz)) continue;
            const float ph = sampler.height_m(px, pz);
            if (ph < 2.2f || ph > 340.0f) continue;
            WorldProp wp{};
            wp.x = px; wp.y = ph; wp.z = pz;
            wp.scale = fp.sc; wp.yaw = fp.yaw; wp.model_id = fp.mid;
            out_props.push_back(wp);
        }
    }

    // 2. 220 dense oak & pine continent groves (~2,300+ trees & undergrowth bushes)
    int groves = 0;
    for (int tries = 0; tries < 6500 && groves < 220; ++tries) {
        const float gx = 160.0f + rand_f() * 3770.0f;
        const float gz = 160.0f + rand_f() * 3770.0f;
        const float gh = sampler.height_m(gx, gz);
        if (gh < 3.0f || gh > 205.0f || !far_from_capitals(gx, gz, 52.0f)) continue;
        groves++;
        const int count = 9 + static_cast<int>(next_u32() % 4u);
        for (int t = 0; t < count; ++t) {
            const float ang = rand_f() * 6.28318f;
            const float rad = 3.5f + rand_f() * 34.0f;
            const float tx = std::clamp(gx + std::cos(ang) * rad, 64.0f, 4030.0f);
            const float tz = std::clamp(gz + std::sin(ang) * rad, 64.0f, 4030.0f);
            const float th = sampler.height_m(tx, tz);
            if (th < 2.4f || th > 218.0f || !far_from_capitals(tx, tz, 44.0f) || in_skirmish_zone(tx, tz)) continue;
            WorldProp wp{};
            wp.x = tx; wp.y = th; wp.z = tz;
            wp.scale = 1.25f + rand_f() * 0.50f;
            wp.yaw = rand_f() * 6.28318f;
            wp.model_id = (th > 115.0f || (next_u32() & 1u) == 0u) ? 55u : 54u;
            out_props.push_back(wp);
        }
        // 2 undergrowth bushes around grove perimeter
        for (int b = 0; b < 2; ++b) {
            const float ang = rand_f() * 6.28318f;
            const float rad = 16.0f + rand_f() * 22.0f;
            const float bx = std::clamp(gx + std::cos(ang) * rad, 64.0f, 4030.0f);
            const float bz = std::clamp(gz + std::sin(ang) * rad, 64.0f, 4030.0f);
            const float bh = sampler.height_m(bx, bz);
            if (bh < 2.4f || bh > 205.0f || !far_from_capitals(bx, bz, 40.0f) || in_skirmish_zone(bx, bz)) continue;
            WorldProp bp{};
            bp.x = bx; bp.y = bh; bp.z = bz;
            bp.scale = 1.30f + rand_f() * 0.85f;
            bp.yaw = rand_f() * 6.28318f;
            bp.model_id = 58u;
            out_props.push_back(bp);
        }
    }

    // 3. ~180 coastal palm clusters along warm shorelines (1.2..11.5 m)
    int palms = 0;
    for (int tries = 0; tries < 4000 && palms < 180; ++tries) {
        const float px = 140.0f + rand_f() * 3810.0f;
        const float pz = 140.0f + rand_f() * 3810.0f;
        const float ph = sampler.height_m(px, pz);
        if (ph < 1.2f || ph > 11.5f || !far_from_capitals(px, pz, 45.0f) || in_skirmish_zone(px, pz)) continue;
        WorldProp wp{};
        wp.x = px; wp.y = ph; wp.z = pz;
        wp.scale = 1.15f + rand_f() * 0.45f;
        wp.yaw = rand_f() * 6.28318f;
        wp.model_id = 56u;
        out_props.push_back(wp);
        palms++;
    }

    // 4. ~200 highland boulder outcrops (75+ m)
    int rocks = 0;
    for (int tries = 0; tries < 3200 && rocks < 200; ++tries) {
        const float rx = 180.0f + rand_f() * 3730.0f;
        const float rz = 180.0f + rand_f() * 3730.0f;
        const float rh = sampler.height_m(rx, rz);
        if (rh < 75.0f || !far_from_capitals(rx, rz, 50.0f)) continue;
        WorldProp wp{};
        wp.x = rx; wp.y = rh; wp.z = rz;
        wp.scale = 1.10f + rand_f() * 1.10f;
        wp.yaw = rand_f() * 6.28318f;
        wp.model_id = 57u;
        out_props.push_back(wp);
        rocks++;
    }
}

void rasterize_surface_grid(const render::HeightSampler& sampler, std::vector<u8>& out_grid) {
    out_grid.assign(FLOW_CELL_COUNT, FLOW_SURF_LAND);
    constexpr float TAN_38_SQ = 0.7812856265f * 0.7812856265f;
    for (u32 cz = 0u; cz < FLOW_GRID_DIM; ++cz) {
        const float wz = static_cast<float>(cz) * static_cast<float>(FLOW_CELL_SIZE_M) + 4.0f;
        for (u32 cx = 0u; cx < FLOW_GRID_DIM; ++cx) {
            const float wx = static_cast<float>(cx) * static_cast<float>(FLOW_CELL_SIZE_M) + 4.0f;
            const float y = sampler.height_m(wx, wz);
            u8 surf = FLOW_SURF_LAND;
            if (y < 0.5f) {
                surf = FLOW_SURF_DEEP_WATER;
            } else {
                const float hx0 = sampler.height_m(std::max(0.0f, wx - 8.0f), wz);
                const float hx1 = sampler.height_m(std::min(4095.0f, wx + 8.0f), wz);
                const float hz0 = sampler.height_m(wx, std::max(0.0f, wz - 8.0f));
                const float hz1 = sampler.height_m(wx, std::min(4095.0f, wz + 8.0f));
                const float gx = (hx1 - hx0) * (1.0f / 16.0f);
                const float gz = (hz1 - hz0) * (1.0f / 16.0f);
                if (gx * gx + gz * gz > TAN_38_SQ) {
                    surf = FLOW_SURF_CLIFF;
                }
            }
            out_grid[flow_cell_index(cx, cz)] = surf;
        }
    }
}

bool setup_skirmish_match(
    SimWorld& world,
    bridge::SimBridge& sim_bridge,
    bridge::RtsHudController& hud,
    JobSystem& job_sys,
    MemoryArena& match_arena,
    const render::HeightSampler& sampler,
    std::span<const render::Site> land_sites,
    std::span<const u8> surface_grid,
    const db::GameDb* game_db,
    u64 seed,
    int player_nation,
    std::vector<WorldProp>& out_world_props,
    int& out_active_players,
    float& out_p0_x,
    float& out_p0_z)
{
    match_arena.reset(false);
    hud.selection().clear();
    hud.cancel_all_modes();

    if (!world.init(match_arena, seed).is_ok()) return false;
    world.set_surface_grid(surface_grid);
    world.set_game_db(game_db);
    sim_bridge.set_game_db(game_db);
    if (!sim_bridge.init(match_arena).is_ok()) return false;

    const int site_count = static_cast<int>(land_sites.size());
    out_active_players = (site_count >= 2) ? site_count : 2;
    for (int p = out_active_players; p < static_cast<int>(MAX_PLAYERS); ++p) {
        world.state().players[p].alive = 0u;
    }

    Vec2fx capitals[8]{};
    for (int p = 0; p < out_active_players; ++p) {
        const float sx = (site_count >= 2) ? land_sites[static_cast<size_t>(p)].x : (1400.0f + static_cast<float>(p) * 800.0f);
        const float sz = (site_count >= 2) ? land_sites[static_cast<size_t>(p)].z : 2048.0f;
        const Vec2fx cap_xz{ fx32::from_raw(static_cast<i32>(sx * 65536.0f)),
                             fx32::from_raw(static_cast<i32>(sz * 65536.0f)) };
        capitals[p] = cap_xz;

        (void)building_place(
            world.state().buildings, world.entities(),
            world.state().players, world.state().techs, world.state().territory_owner,
            static_cast<u8>(p), BuildingType::CityCenter, cap_xz, true,
            world.surface_grid(), world.game_db());
        (void)building_place(
            world.state().buildings, world.entities(),
            world.state().players, world.state().techs, world.state().territory_owner,
            static_cast<u8>(p), BuildingType::Barracks,
            { cap_xz.x + fx32::from_int(32), cap_xz.z }, true,
            world.surface_grid(), world.game_db());

        // Phase C: 2 starting Citizen gatherers near capital
        for (int c = 0; c < 2; ++c) {
            SpawnParams sp{};
            sp.player_id    = static_cast<u8>(p);
            sp.archetype_id = ARCHETYPE_CITIZEN;
            sp.domain       = MovementDomain::Land_Infantry;
            sp.pos          = Vec3fx::from_xz({ cap_xz.x + fx32::from_int(18 + c * 8), cap_xz.z + fx32::from_int(18) }, fx32::zero());
            sp.move_speed   = fx32::from_int(8);
            sp.radius       = fx32::one();
            sp.max_hp       = 60;
            (void)world.entities().spawn(sp);
        }

        // Starting Age I expeditionary squad: 4 Ancient Spearmen + 1 Supply Wagon
        for (int u = 0; u < 5; ++u) {
            SpawnParams sp{};
            const bool is_supply = (u == 4);
            sp.player_id       = static_cast<u8>(p);
            sp.archetype_id    = is_supply ? ARCHETYPE_SUPPLY_WAGON : 0u;
            sp.domain          = is_supply ? MovementDomain::Land_Heavy : MovementDomain::Land_Infantry;
            sp.pos             = Vec3fx::from_xz({ cap_xz.x - fx32::from_int(25 + u * 8), cap_xz.z + fx32::from_int(20) }, fx32::zero());
            sp.move_speed      = is_supply ? fx32::from_int(9) : fx32::from_int(8);
            sp.radius          = is_supply ? fx32::from_int(2) : fx32::one();
            sp.max_hp          = is_supply ? 180 : 100;
            sp.aps_max_charges = 0u;
            (void)world.entities().spawn(sp);
        }

        // Step 4: Asymmetric Nation starting bonuses
        const int nid = (player_nation + p) % K_NUM_NATIONS;
        auto& econ = world.state().players[p];
        econ.nation_id = static_cast<u8>(nid);
        if (nid == 0) { // ROMANS: +150 FD/TM, +1 Infantry
            econ.stockpile.milli[0] += 150LL * ECON_MILLI_UNIT;
            econ.stockpile.milli[1] += 150LL * ECON_MILLI_UNIT;
            SpawnParams sp{};
            sp.player_id = static_cast<u8>(p); sp.archetype_id = 0u;
            sp.domain = MovementDomain::Land_Infantry;
            sp.pos = Vec3fx::from_xz({ cap_xz.x - fx32::from_int(18), cap_xz.z + fx32::from_int(28) }, fx32::zero());
            sp.move_speed = fx32::from_int(8); sp.radius = fx32::one(); sp.max_hp = 100;
            (void)world.entities().spawn(sp);
        } else if (nid == 1) { // GERMANS: +200 MT, +150 TM, +2 Infantry
            econ.stockpile.milli[2] += 200LL * ECON_MILLI_UNIT;
            econ.stockpile.milli[1] += 150LL * ECON_MILLI_UNIT;
            for (int g = 0; g < 2; ++g) {
                SpawnParams sp{};
                sp.player_id = static_cast<u8>(p); sp.archetype_id = 0u;
                sp.domain = MovementDomain::Land_Infantry;
                sp.pos = Vec3fx::from_xz({ cap_xz.x - fx32::from_int(18 + g * 8), cap_xz.z + fx32::from_int(30) }, fx32::zero());
                sp.move_speed = fx32::from_int(8); sp.radius = fx32::one(); sp.max_hp = 100;
                (void)world.entities().spawn(sp);
            }
        } else if (nid == 2) { // AMERICANS: +250 WL, +150 KN, +1 Citizen
            econ.stockpile.milli[4] += 250LL * ECON_MILLI_UNIT;
            econ.stockpile.milli[5] += 150LL * ECON_MILLI_UNIT;
            SpawnParams sp{};
            sp.player_id = static_cast<u8>(p); sp.archetype_id = ARCHETYPE_CITIZEN;
            sp.domain = MovementDomain::Land_Infantry;
            sp.pos = Vec3fx::from_xz({ cap_xz.x + fx32::from_int(34), cap_xz.z + fx32::from_int(18) }, fx32::zero());
            sp.move_speed = fx32::from_int(8); sp.radius = fx32::one(); sp.max_hp = 60;
            (void)world.entities().spawn(sp);
        } else if (nid == 4) { // GREEKS
            econ.stockpile.milli[5] += 250LL * ECON_MILLI_UNIT;
            econ.stockpile.milli[4] += 120LL * ECON_MILLI_UNIT;
        } else if (nid == 5) { // EGYPTIANS
            econ.stockpile.milli[0] += 260LL * ECON_MILLI_UNIT;
            econ.stockpile.milli[1] += 160LL * ECON_MILLI_UNIT;
        } else if (nid == 6) { // CHINESE
            econ.stockpile.milli[0] += 220LL * ECON_MILLI_UNIT;
            econ.stockpile.milli[5] += 150LL * ECON_MILLI_UNIT;
        } else if (nid == 7) { // BRITISH
            econ.stockpile.milli[4] += 260LL * ECON_MILLI_UNIT;
            econ.stockpile.milli[1] += 180LL * ECON_MILLI_UNIT;
        } else if (nid == 8) { // FRENCH
            econ.stockpile.milli[1] += 200LL * ECON_MILLI_UNIT;
            econ.stockpile.milli[4] += 180LL * ECON_MILLI_UNIT;
        } else if (nid == 9) { // RUSSIANS
            econ.stockpile.milli[0] += 220LL * ECON_MILLI_UNIT;
            econ.stockpile.milli[2] += 220LL * ECON_MILLI_UNIT;
        } else if (nid == 10) { // OTTOMANS
            econ.stockpile.milli[0] += 200LL * ECON_MILLI_UNIT;
            econ.stockpile.milli[2] += 180LL * ECON_MILLI_UNIT;
        } else if (nid == 11) { // INDIANS
            econ.stockpile.milli[4] += 250LL * ECON_MILLI_UNIT;
            econ.stockpile.milli[0] += 200LL * ECON_MILLI_UNIT;
        } else { // JAPANESE: +200 FD, +150 KN, Military I pre-unlocked
            econ.stockpile.milli[0] += 200LL * ECON_MILLI_UNIT;
            econ.stockpile.milli[5] += 150LL * ECON_MILLI_UNIT;
            world.state().techs[p].unlocked_mask |= (1ull << TechBit::Military1);
            world.state().techs[p].military_level = 1u;
        }
    }

    // Phase C + Step 3: Populate deterministic map Resource Nodes & decorative continent forest/rock props
    resource_nodes_populate(world.state().resource_nodes, seed, capitals, static_cast<u32>(out_active_players));
    populate_world_props(out_world_props, sampler, seed, capitals, out_active_players);

    world.step_tick(job_sys);
    fow_update_tick(world.state().fow, world.entities(), world.state().buildings);

    out_p0_x = (site_count >= 2) ? land_sites[0].x : 1400.0f;
    out_p0_z = (site_count >= 2) ? land_sites[0].z : 2048.0f;
    sim_bridge.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
    return true;
}

} // namespace ron::app
