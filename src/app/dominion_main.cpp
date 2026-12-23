#include "render/gpu_preference.hpp"
#include "render/gl_context.hpp"
#include "render/gl_state.hpp"
#include "render/vram_ledger.hpp"
#include "render/shader_library.hpp"
#include "render/render_target.hpp"
#include "render/persistent_ring.hpp"
#include "render/frame_uniforms.hpp"
#include "render/frame_fill.hpp"
#include "render/gpu_timer.hpp"
#include "render/gl_bindings.hpp"
#include "render/camera_rts.hpp"
#include "render/height_sampler.hpp"
#include "render/terrain_quadtree.hpp"
#include "render/terrain_source.hpp"
#include "render/terrain_renderer.hpp"
#include "render/world_overlays.hpp"
#include "render/minimap_renderer.hpp"
#include "render/territory_map.hpp"
#include "render/overlay_types.hpp"
#include "render/minimap_cpu.hpp"
#include "render/entity_assets.hpp"
#include "render/entity_renderer.hpp"
#include "render/lighting_system.hpp"
#include "render/particle_system.hpp"
#include "render/postfx_system.hpp"
#include "render/hud_renderer.hpp"
#include "render/ui_source.hpp"
#include "render/ui_atlas.hpp"
#include "render/marks_renderer.hpp"

#include "assets/theatre_data.hpp"
#include "assets/texture_data.hpp"

#include "sim/sim_world.hpp"
#include "sim/strategic_ai.hpp"
#include "sim/warfare_fow.hpp"
#include "bridge/sim_bridge.hpp"
#include "bridge/step_accumulator.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/replay_save.hpp"
#include "bridge/campaign_ctw.hpp"

#include "core/arena.hpp"
#include "core/job_system.hpp"
#include "core/assert_log.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

RON_EXPORT_GPU_PREFERENCE()

using namespace ron;
using namespace ron::render;

#ifndef RON_SOURCE_DIR
#define RON_SOURCE_DIR "."
#endif

static const char* find_asset_path(const char* rel_path) {
    static char buf[512];
    const char* prefixes[] = { RON_SOURCE_DIR "/", "", "../", "../../" };
    for (const char* p : prefixes) {
        std::snprintf(buf, sizeof(buf), "%s%s", p, rel_path);
        FILE* f = std::fopen(buf, "rb");
        if (f) { std::fclose(f); return buf; }
    }
    std::snprintf(buf, sizeof(buf), "%s/%s", RON_SOURCE_DIR, rel_path);
    return buf;
}

static bool raycast_terrain(
    const Mat4& inv_vp,
    const Vec3& eye,
    const HeightSampler& sampler,
    float mouse_x, float mouse_y,
    int win_w, int win_h,
    float& out_x, float& out_z)
{
    if (win_w <= 0 || win_h <= 0) return false;
    const float ndc_x = (2.0f * mouse_x / static_cast<float>(win_w)) - 1.0f;
    const float ndc_y = 1.0f - (2.0f * mouse_y / static_cast<float>(win_h));

    auto unproj = [&](float z_ndc) -> Vec3 {
        const float x = inv_vp.m[0] * ndc_x + inv_vp.m[4] * ndc_y + inv_vp.m[8]  * z_ndc + inv_vp.m[12];
        const float y = inv_vp.m[1] * ndc_x + inv_vp.m[5] * ndc_y + inv_vp.m[9]  * z_ndc + inv_vp.m[13];
        const float z = inv_vp.m[2] * ndc_x + inv_vp.m[6] * ndc_y + inv_vp.m[10] * z_ndc + inv_vp.m[14];
        const float w = inv_vp.m[3] * ndc_x + inv_vp.m[7] * ndc_y + inv_vp.m[11] * z_ndc + inv_vp.m[15];
        const float inv_w = (std::fabs(w) > 1e-6f) ? (1.0f / w) : 1.0f;
        return Vec3{ x * inv_w, y * inv_w, z * inv_w };
    };

    const Vec3 p_far = unproj(0.01f);
    Vec3 dir{ p_far.x - eye.x, p_far.y - eye.y, p_far.z - eye.z };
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

static bool project_world_to_screen(
    const Mat4& vp, float wx, float wy, float wz,
    int win_w, int win_h, float& out_sx, float& out_sy)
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

static bool pt_in_rect(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= (x + w) && py >= y && py <= (y + h);
}

static const char* building_short_name(BuildingType bt) {
    switch (bt) {
        case BuildingType::CityCenter:   return "CITY CENTER";
        case BuildingType::Farm:         return "FARM";
        case BuildingType::LumberCamp:   return "LUMBER CAMP";
        case BuildingType::Mine:         return "MINE";
        case BuildingType::OilWell:      return "OIL WELL";
        case BuildingType::Market:       return "MARKET";
        case BuildingType::University:   return "UNIVERSITY";
        case BuildingType::Barracks:     return "BARRACKS";
        case BuildingType::ArmorFactory: return "ARMOR FACTORY";
        case BuildingType::Airbase:      return "AIRBASE";
        case BuildingType::Fort:         return "FORT";
        case BuildingType::MissileSilo:  return "MISSILE SILO";
        case BuildingType::Senate:       return "SENATE";
        case BuildingType::Wonder:       return "WONDER";
        case BuildingType::Dock:         return "DOCK";
        case BuildingType::Granary:      return "GRANARY";
        case BuildingType::LumberMill:   return "LUMBER MILL";
        case BuildingType::Smelter:      return "SMELTER";
        case BuildingType::Temple:       return "TEMPLE";
        case BuildingType::Refinery:     return "REFINERY";
        case BuildingType::Count:        return "BUILDING";
    }
    return "BUILDING";
}

struct HudToast {
    char  text[128]{};
    float ttl_sec{0.0f};
    Vec4  color{0.95f, 0.96f, 0.98f, 1.0f};

    void show(const char* msg, Vec4 col = Vec4{0.40f, 0.95f, 0.55f, 1.0f}, float dur = 2.6f) {
        std::snprintf(text, sizeof(text), "%s", msg ? msg : "");
        color = col;
        ttl_sec = dur;
    }
};

struct OrderMarker {
    float wx{0.0f};
    float wz{0.0f};
    float ttl_sec{0.0f};
    bool  attack{false};
};

static void draw_text_shadow(HudRenderer& g, float x, float y, float scale, Vec4 col, const char* s) {
    g.text(x + 1.5f, y + 1.5f, scale, Vec4{0.02f, 0.03f, 0.05f, col.w * 0.85f}, s);
    g.text(x, y, scale, col, s);
}

// Atmospheric Elevation Design Tokens (#08090e obsidian canvas, 1px hairline borders, WCAG AA >= 4.5:1)
namespace ui_theme {
    inline constexpr Vec4 CANVAS      {0.031f, 0.035f, 0.055f, 0.96f}; // #08090e
    inline constexpr Vec4 SURFACE     {0.051f, 0.063f, 0.094f, 0.96f}; // #0d1018
    inline constexpr Vec4 ELEVATED    {0.078f, 0.098f, 0.145f, 0.95f}; // #141925
    inline constexpr Vec4 HOVER       {0.110f, 0.137f, 0.204f, 0.98f}; // #1c2334
    inline constexpr Vec4 BORDER      {1.000f, 1.000f, 1.000f, 0.12f}; // 1px subtle hairline
    inline constexpr Vec4 BORDER_HI   {1.000f, 1.000f, 1.000f, 0.22f};
    inline constexpr Vec4 ACCENT      {0.878f, 0.722f, 0.329f, 1.00f}; // #e0b854 restrained brass
    inline constexpr Vec4 ACCENT_DIM  {0.878f, 0.722f, 0.329f, 0.42f};
    inline constexpr Vec4 TEXT_PRI    {0.949f, 0.961f, 0.984f, 1.00f}; // #f2f5fb (>14:1 on #08090e)
    inline constexpr Vec4 TEXT_SEC    {0.706f, 0.749f, 0.824f, 1.00f}; // #b4bfd2 (>8:1)
    inline constexpr Vec4 TEXT_MUTED  {0.525f, 0.569f, 0.651f, 1.00f}; // #8691a6 (>5:1)
    inline constexpr Vec4 EMERALD     {0.204f, 0.827f, 0.478f, 1.00f}; // #34d37a
    inline constexpr Vec4 CYAN        {0.320f, 0.840f, 0.960f, 1.00f}; // #52d6f5
    inline constexpr Vec4 AMBER       {0.961f, 0.722f, 0.239f, 1.00f}; // #f5b83d
    inline constexpr Vec4 CRIMSON     {0.937f, 0.302f, 0.275f, 1.00f}; // #ef4d46
    inline constexpr Vec4 SCRIM       {0.015f, 0.020f, 0.035f, 0.68f};
}

static void draw_aoe_panel(HudRenderer& g, float x, float y, float w, float h,
                           Vec4 accent = ui_theme::ACCENT_DIM,
                           Vec4 bg     = ui_theme::SURFACE) {
    // Atmospheric Elevation layered panel: obsidian surface + 1px structural hairline + subtle top accent
    g.rect(x, y, w, h, bg);
    g.rect(x + 1.0f, y + 1.0f, std::max(0.0f, w - 2.0f), 1.0f, accent);
    g.rect_outline(x, y, w, h, 1.0f, ui_theme::BORDER);
}

static void draw_close_x_btn(HudRenderer& g, float x, float y, float mx, float my) {
    const bool hov = HudRenderer::hit_test(mx, my, x, y, 26.0f, 24.0f);
    g.rect(x, y, 26.0f, 24.0f, hov ? Vec4{0.52f, 0.14f, 0.14f, 0.98f} : Vec4{0.18f, 0.08f, 0.10f, 0.92f});
    g.rect_outline(x, y, 26.0f, 24.0f, 1.0f, hov ? ui_theme::CRIMSON : Vec4{0.937f, 0.302f, 0.275f, 0.55f});
    draw_text_shadow(g, x + 8.0f, y + 5.0f, 1.30f, ui_theme::TEXT_PRI, "X");
}

static const char* unit_counter_hint(u16 arch) noexcept {
    switch (arch) {
        case 0u:                        return "COUNTERS: CAVALRY & BUILDINGS  |  WEAK TO: ARMOR";
        case 1u:                        return "COUNTERS: ARCHERS & SIEGE  |  WEAK TO: INFANTRY";
        case 2u:                        return "HEAVY ARMOR  |  COUNTERS: INFANTRY & SIEGE";
        case 3u:                        return "AIR DEFENSE  |  COUNTERS: FIGHTERS, BOMBERS & DRONES";
        case 4u:                        return "STRIKE UCAV  |  COUNTERS: ARMOR  |  WEAK TO: SHORAD";
        case 5u:                        return "FPV SWARM  |  COUNTERS: ARMOR  |  WEAK TO: EW & SHORAD";
        case ARCHETYPE_SUPPLY_WAGON:    return "HEALS ALLIES & NEGATES HOSTILE TERRITORY ATTRITION";
        case 7u:                        return "AIR SUPERIORITY  |  INTERCEPTS BOMBERS & UCAVS";
        case ARCHETYPE_CITIZEN:         return "GATHERS RESOURCES & CONSTRUCTS BUILDINGS";
        case ARCHETYPE_CARAVAN:         return "TRADE ROUTE WEALTH BETWEEN FRIENDLY CITIES";
        case ARCHETYPE_GENERAL:         return "COMMAND AURA: +ARMOR & FORCED MARCH";
        case ARCHETYPE_PATRIOT:         return "SENATE HERO: +15% NATION COMBAT AURA";
        case ARCHETYPE_SPY:             return "STEALTH BRIBE & SABOTAGE";
        case ARCHETYPE_SCOUT:           return "FAST RECON, STEALTH DETECT & RUINS";
        case ARCHETYPE_WARSHIP:         return "CAPITAL WARSHIP  |  BOMBARDMENT & SEA CONTROL";
        case ARCHETYPE_SUBMARINE:       return "STEALTH ANTI-CAPITAL  |  WEAK TO: WARSHIPS";
        case ARCHETYPE_BOMBER:          return "HEAVY AIRSTRIKE  |  WEAK TO: FIGHTERS & SHORAD";
        case ARCHETYPE_UNIQUE:          return "ELITE NATIONAL UNIT  |  SHIFT+E/G/H: STANCE";
        case ARCHETYPE_MERCHANT:        return "CAPTURES RARE RESOURCES (+INCOME & BONUS)";
        case ARCHETYPE_FISHING_BOAT:    return "GATHERS FOOD FROM OCEAN FISH SHOALS";
        case ARCHETYPE_NAVAL_TRANSPORT: return "EMBARKS & LANDS UP TO 8 GROUND UNITS";
        case ARCHETYPE_SCHOLAR:         return "UNIVERSITY SCHOLAR: +KNOWLEDGE GENERATION";
        default:                        return "COMBINED ARMS UNIT  |  SHIFT+E/G/H: STANCE";
    }
}

static void draw_resource_icon(HudRenderer& g, u32 r, float x, float y) {
    // TEX_MSDF resource icon indices: 14=food, 15=timber, 16=metal, 19=oil, 17=wealth, 18=knowledge
    static constexpr u32  K_RES_MSDF[6] = { 14u, 15u, 16u, 19u, 17u, 18u };
    static const Vec4     K_RES_TINT[6] = {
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

static const char* unit_archetype_name(u16 arch) noexcept {
    switch (arch) {
        case 0u:                    return "INFANTRY";
        case 1u:                    return "CAVALRY";
        case 2u:                    return "ARMOR / MBT";
        case 3u:                    return "SHORAD";
        case 4u:                    return "UCAV DRONE";
        case 5u:                    return "FPV SWARM";
        case ARCHETYPE_SUPPLY_WAGON:return "SUPPLY WGN";
        case 7u:                    return "FIGHTER";
        case ARCHETYPE_CITIZEN:     return "CITIZEN";
        case ARCHETYPE_CARAVAN:     return "CARAVAN";
        case ARCHETYPE_GENERAL:     return "GENERAL";
        case ARCHETYPE_PATRIOT:     return "PATRIOT";
        case ARCHETYPE_SPY:         return "SPY";
        case ARCHETYPE_SCOUT:       return "SCOUT";
        case ARCHETYPE_WARSHIP:     return "WARSHIP";
        case ARCHETYPE_SUBMARINE:   return "SUBMARINE";
        case ARCHETYPE_BOMBER:      return "BOMBER";
        case ARCHETYPE_UNIQUE:      return "UNIQUE UNIT";
        case ARCHETYPE_MERCHANT:    return "MERCHANT";
        case ARCHETYPE_FISHING_BOAT:return "FISHING BOAT";
        case ARCHETYPE_NAVAL_TRANSPORT: return "TRANSPORT";
        case ARCHETYPE_SCHOLAR:     return "SCHOLAR";
        default:                    return "UNIT";
    }
}

static u32 unit_archetype_icon(u16 arch) noexcept {
    switch (arch) {
        case 0u:                    return 4u;
        case 1u:                    return 5u;
        case 2u:                    return 5u;
        case 3u:                    return 6u;
        case 4u:                    return 8u;
        case 5u:                    return 9u;
        case ARCHETYPE_SUPPLY_WAGON:return 12u;
        case 7u:                    return 8u;
        case ARCHETYPE_CITIZEN:     return 11u;
        case ARCHETYPE_CARAVAN:     return 17u;
        case ARCHETYPE_GENERAL:     return 28u;
        case ARCHETYPE_PATRIOT:     return 28u;
        case ARCHETYPE_SPY:         return 13u;
        case ARCHETYPE_SCOUT:       return 7u;
        case ARCHETYPE_WARSHIP:     return 29u;
        case ARCHETYPE_SUBMARINE:   return 10u;
        case ARCHETYPE_BOMBER:      return 8u;
        case ARCHETYPE_UNIQUE:          return 28u;
        case ARCHETYPE_MERCHANT:        return 17u;
        case ARCHETYPE_FISHING_BOAT:    return 14u;
        case ARCHETYPE_NAVAL_TRANSPORT: return 29u;
        case ARCHETYPE_SCHOLAR:         return 18u;
        default:                        return 4u;
    }
}

static const char* selection_context_header(bridge::SelectionContext ctx, u8 build_page) noexcept {
    switch (ctx) {
        case bridge::SelectionContext::Citizen:      return (build_page == 0u) ? "CITIZEN  [ECON 1/2]" : "CITIZEN  [MIL 2/2]";
        case bridge::SelectionContext::CityCenter:   return "CITY CENTER";
        case bridge::SelectionContext::Barracks:     return "BARRACKS";
        case bridge::SelectionContext::ArmorFactory: return "ARMOR FACTORY";
        case bridge::SelectionContext::Dock:         return "NAVAL DOCK";
        case bridge::SelectionContext::Airbase:      return "AIRBASE";
        case bridge::SelectionContext::Market:       return "MARKET";
        case bridge::SelectionContext::MilitaryUnit: return "MILITARY ORDERS";
        case bridge::SelectionContext::OtherBuilding: return "BUILDING";
        case bridge::SelectionContext::None:         return "EMPIRE COMMAND";
    }
    return "COMMAND";
}

static u32 command_action_art_cell(bridge::CommandCardAction act) noexcept {
    using A = bridge::CommandCardAction;
    namespace C = render::HudArtCell;
    switch (act) {
        case A::BuildFarm:
        case A::BuildGranary:
        case A::MarketBuyFood:
        case A::MarketSellFood:     return C::ResFood;
        case A::BuildLumber:
        case A::BuildLumberMill:
        case A::MarketBuyTimber:
        case A::MarketSellTimber:   return C::ResTimber;
        case A::BuildMine:
        case A::BuildSmelter:
        case A::MarketBuyMetal:
        case A::MarketSellMetal:    return C::ResMetal;
        case A::BuildOilWell:
        case A::BuildRefinery:
        case A::MarketBuyOil:
        case A::MarketSellOil:      return C::ResOil;
        case A::BuildMarket:
        case A::TrainCaravan:
        case A::TrainMerchant:      return C::ResWealth;
        case A::BuildUniversity:
        case A::TrainScholar:
        case A::OpenTechTree:       return C::ResKnowledge;
        case A::TownAlarm:          return C::TacTownAlarm;
        case A::AdvanceAge:         return C::AgeAdvance;
        case A::LaunchNuke:         return C::CtwStrategicNuke;
        case A::BuildSenate:
        case A::OpenSenateModal:    return C::GovDespotism;
        case A::OpenDiplomacy:      return C::DiploAlliance;
        case A::BuildWonder:
        case A::OpenWondersModal:   return C::WonderPyramids;
        case A::AttackMoveMode:     return C::CmdAttackMove;
        case A::StanceHoldGround:   return C::CmdHoldGround;
        case A::GeneralForcedMarch: return C::CmdForcedMarch;
        case A::GeneralEntrench:    return C::TacEntrenched;
        case A::GeneralAmbush:      return C::CmdAmbush;
        case A::SpyBribe:           return C::CmdSpyBribe;
        case A::SpySabotage:        return C::CtwSpySabotage;
        case A::SpyToggleCloak:
        case A::TrainSpy:           return C::TacSpyEspionage;
        case A::TrainGeneral:       return C::TacGeneralCmd;
        case A::TrainSupplyWagon:   return C::SupplyLogistics;
        case A::TrainInfantry:
        case A::TrainLightInf:      return C::UnitLegionary;
        case A::TrainFighter:
        case A::TrainBomber:
        case A::TrainHelo:          return C::TacCarrierAir;
        case A::StanceRaze:         return C::CtwRaze;
        default:                    return 0xFFFFFFFFu;
    }
}

static float sample_building_ground_y(const HeightSampler& sampler, float wx, float wz, float half_r, float plinth_sink) {
    float h = sampler.height_m(wx, wz);
    h = std::max(h, sampler.height_m(std::clamp(wx + half_r, 0.0f, 4095.0f), wz));
    h = std::max(h, sampler.height_m(std::clamp(wx - half_r, 0.0f, 4095.0f), wz));
    h = std::max(h, sampler.height_m(wx, std::clamp(wz + half_r, 0.0f, 4095.0f)));
    h = std::max(h, sampler.height_m(wx, std::clamp(wz - half_r, 0.0f, 4095.0f)));
    return h - plinth_sink;
}

struct NationSpec {
    const char* name;
    const char* tag;
    const char* bonus_desc;
};

static constexpr int K_NUM_NATIONS = 12;
static const NationSpec K_NATIONS[K_NUM_NATIONS] = {
    { "ROMANS",    "ROM", "+150 FD/TM, +1 INF" },
    { "GERMANS",   "GER", "+200 MT, +150 TM, +2 INF" },
    { "AMERICANS", "USA", "+250 WL, +150 KN, +1 CIT" },
    { "JAPANESE",  "JPN", "+200 FD, +150 KN, MIL-I" },
    { "GREEKS",    "GRK", "+250 KN, +120 WL, +1 CIT" },
    { "EGYPTIANS", "EGY", "+260 FD, +160 TM, +1 CIT" },
    { "CHINESE",   "CHN", "+220 FD, +150 KN, +2 CIT" },
    { "BRITISH",   "BRI", "+260 WL, +180 TM, +1 SHIP" },
    { "FRENCH",    "FRA", "+200 TM, +180 WL, +1 SUP" },
    { "RUSSIANS",  "RUS", "+220 FD, +220 MT, +2 INF" },
    { "OTTOMANS",  "OTT", "+200 FD, +180 MT, +1 INF" },
    { "INDIANS",   "IND", "+250 WL, +200 FD, +1 CIT" },
};

static const char* K_NATION_POWERS[K_NUM_NATIONS] = {
    "POWER OF CAESAR: +10% INFANTRY COST/SPEED & FORTIFIED BORDERS",
    "POWER OF INDUSTRY: +20% GATHERING & CITY ENHANCEMENT BONUS",
    "POWER OF INNOVATION: FREE WONDER BONUS & +10% COMMERCE CAP",
    "POWER OF HONOR: +10% BARRACKS UNIT DAMAGE & CHEAPER SHIPS",
    "POWER OF PHILOSOPHY: -10% UNIVERSITY & LIBRARY TECH COST",
    "POWER OF THE NILE: 7 FARMS/CITY (+2 CAP) & +10% FOOD OUTPUT",
    "POWER OF CULTURE: INSTANT CITIZENS & +20% LARGE CITY BONUS",
    "POWER OF EMPIRE: +25% COMMERCE CAP & +10% NAVAL/AIR SPEED",
    "POWER OF LEADERSHIP: FASTER SUPPLY HEAL & +10% TIMBER/WEALTH",
    "POWER OF THE MOTHERLAND: +50% HOSTILE ATTRITION & +20% OIL",
    "POWER OF ARTILLERY: +20% SIEGE DAMAGE & FASTER ASSIMILATION",
    "POWER OF MAJESTY: -15% BUILDING COST & +15% CITY RADIUS",
};

static const char* tech_display_name(u8 tech_id) {
    static const char* K_NAMES[NUM_TECHS] = {
        "CITY STATE",       "EMPIRE",            "FEDERALISM",     "WORLD GOV",
        "ART OF WAR",       "MERCENARIES",       "STANDING ARMY",  "GLOBAL CMD",
        "BARTER",           "COINAGE",           "BANKING",        "GLOBAL TRADE",
        "WRITING",          "PRINTING",          "SCIENTIFIC",     "COMPUTING",
        "ARTIFICIAL INTEL", "GLOBAL PROSPERITY", "MISSILE SHIELD", "WORLD GOVERNMENT",
        "CROP ROTATION",    "SAWMILL",           "BLAST FURNACE",  "CRACKING TOWER",
    };
    return (tech_id < NUM_TECHS) ? K_NAMES[tech_id] : "TECH";
}

struct WorldProp {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
    float scale{1.0f};
    float yaw{0.0f};
    u32   model_id{54u};
};

static void populate_world_props(
    std::vector<WorldProp>& out_props,
    const HeightSampler& sampler,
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

    // 1. Lush framing groves, bushes (58) & boulders (57) right around each capital (34..82 m, h >= 2.2 m)
    for (int p = 0; p < active_players; ++p) {
        const float cx = bridge::fx32_to_f32(capitals[p].x);
        const float cz = bridge::fx32_to_f32(capitals[p].z);
        for (int k = 0; k < 88; ++k) {
            const float ang = (static_cast<float>(k) / 88.0f) * 6.28318f + (rand_f() - 0.5f) * 0.16f;
            const float rad = 34.0f + rand_f() * 48.0f;
            const float tx = std::clamp(cx + std::cos(ang) * rad, 64.0f, 4030.0f);
            const float tz = std::clamp(cz + std::sin(ang) * rad, 64.0f, 4030.0f);
            const float th = sampler.height_m(tx, tz);
            if (th < 2.2f || th > 205.0f) continue;
            WorldProp wp{};
            wp.x = tx; wp.y = th; wp.z = tz;
            wp.scale = 1.25f + rand_f() * 0.50f;
            wp.yaw = rand_f() * 6.28318f;
            wp.model_id = (th > 105.0f || (next_u32() % 3u) == 0u) ? 55u : 54u;
            out_props.push_back(wp);
        }
        // Undergrowth bushes (model 58: res_berry_bush) tucked around capital meadows
        for (int b = 0; b < 44; ++b) {
            const float ang = rand_f() * 6.28318f;
            const float rad = 30.0f + rand_f() * 54.0f;
            const float bx = std::clamp(cx + std::cos(ang) * rad, 64.0f, 4030.0f);
            const float bz = std::clamp(cz + std::sin(ang) * rad, 64.0f, 4030.0f);
            const float bh = sampler.height_m(bx, bz);
            if (bh < 2.2f || bh > 195.0f) continue;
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
            if (rh < 2.2f || rh > 215.0f) continue;
            WorldProp rp{};
            rp.x = rx; rp.y = rh; rp.z = rz;
            rp.scale = 0.95f + rand_f() * 0.70f;
            rp.yaw = rand_f() * 6.28318f;
            rp.model_id = 57u;
            out_props.push_back(rp);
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
            if (th < 2.4f || th > 218.0f || !far_from_capitals(tx, tz, 44.0f)) continue;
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
            if (bh < 2.4f || bh > 205.0f || !far_from_capitals(bx, bz, 40.0f)) continue;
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
        if (ph < 1.2f || ph > 11.5f || !far_from_capitals(px, pz, 45.0f)) continue;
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

static void stamp_world_decals(WorldOverlays& overlays, const BuildingStore& bs, const ResourceNodeStore& rns) {
    // Cobblestone plazas under CityCenters/Markets, golden furrowed wheat fields under Farms,
    // packed-dirt trade/approach roads to mines/camps/resource nodes, and dark oil seep pads
    for (u32 b = 0u; b < bs.active_count; ++b) {
        const float bx = bridge::fx32_to_f32(bs.pos[b].x);
        const float bz = bridge::fx32_to_f32(bs.pos[b].z);
        const auto bt = static_cast<BuildingType>(bs.type_id[b]);
        if (bt == BuildingType::CityCenter) {
            overlays.stamp_city_plaza(bx, bz, 30.0f, 0.94f);
        } else if (bt == BuildingType::Market) {
            overlays.stamp_city_plaza(bx, bz, 18.0f, 0.88f);
        } else if (bt == BuildingType::Farm) {
            overlays.stamp_farm_plot(bx, bz, 18.0f, 0.94f);
        } else if (bt == BuildingType::Barracks || bt == BuildingType::Fort) {
            overlays.stamp_city_plaza(bx, bz, 14.0f, 0.80f);
        } else if (bt == BuildingType::Mine || bt == BuildingType::LumberCamp || bt == BuildingType::OilWell) {
            overlays.stamp_city_plaza(bx, bz, 10.5f, 0.52f);
        }
    }
    // Dark bubbling oil seep basins & industrial pads under OilField nodes
    u32 oil_seq = 9000u;
    for (u32 r = 0u; r < rns.active_count; ++r) {
        if (rns.amount_remaining[r] == 0u) continue;
        if (rns.kind[r] == static_cast<u8>(ResourceNodeKind::OilField)) {
            const float rx = bridge::fx32_to_f32(rns.pos_xz[r].x);
            const float rz = bridge::fx32_to_f32(rns.pos_xz[r].z);
            overlays.stamp_city_plaza(rx, rz, 10.5f, 0.44f);
            (void)overlays.craters().enqueue(CraterSplat{
                rx, rz, 8.0f, 0.35f, 0.92f, 1.10f, oil_seq++, 0u });
        }
    }
    // Connect each player's CityCenters to Markets/Barracks/Universities (cobble) and Mines/Camps/nearby nodes (worn dirt)
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        float cx = 0.0f, cz = 0.0f;
        bool has_city = false;
        for (u32 b = 0u; b < bs.active_count; ++b) {
            if (bs.player_id[b] == pid && static_cast<BuildingType>(bs.type_id[b]) == BuildingType::CityCenter) {
                cx = bridge::fx32_to_f32(bs.pos[b].x);
                cz = bridge::fx32_to_f32(bs.pos[b].z);
                has_city = true;
                break;
            }
        }
        if (!has_city) continue;
        for (u32 b = 0u; b < bs.active_count; ++b) {
            if (bs.player_id[b] != pid) continue;
            const auto bt = static_cast<BuildingType>(bs.type_id[b]);
            const float bx = bridge::fx32_to_f32(bs.pos[b].x);
            const float bz = bridge::fx32_to_f32(bs.pos[b].z);
            if (bt == BuildingType::Market || bt == BuildingType::Barracks || bt == BuildingType::University) {
                overlays.stamp_road_segment(cx, cz, bx, bz, 6.5f, 0.84f);
            } else if (bt == BuildingType::Mine || bt == BuildingType::LumberCamp || bt == BuildingType::OilWell) {
                overlays.stamp_road_segment(cx, cz, bx, bz, 5.2f, 0.54f);
            }
        }
        for (u32 r = 0u; r < rns.active_count; ++r) {
            if (rns.amount_remaining[r] == 0u) continue;
            const float rx = bridge::fx32_to_f32(rns.pos_xz[r].x);
            const float rz = bridge::fx32_to_f32(rns.pos_xz[r].z);
            const float dx = rx - cx;
            const float dz = rz - cz;
            if (dx * dx + dz * dz <= 185.0f * 185.0f) {
                overlays.stamp_road_segment(cx, cz, rx, rz, 4.8f, 0.52f);
            }
        }
    }
}

static void reveal_initial_capital(WorldOverlays& overlays, float cx, float cz) {
    // Generous T=0:00 scouting reveal around Player 0's Capital so minimap is immediately readable on frame 1
    overlays.fog().begin_frame();
    overlays.fog().reveal_circle(cx, cz, 460.0f);
    overlays.fog().commit();
    overlays.fog_gpu().snap();
}

static void format_bundle_cost(const ResourceBundle& b, char* buf, size_t cap) {
    char tmp[128]{};
    size_t pos = 0u;
    auto add = [&](const char* lbl, i64 v) {
        if (v <= 0 || pos + 16u >= sizeof(tmp)) return;
        const int n = std::snprintf(tmp + pos, sizeof(tmp) - pos, "%s%s:%lld",
                                    (pos > 0u) ? " " : "", lbl, static_cast<long long>(v));
        if (n > 0) pos += static_cast<size_t>(n);
    };
    add("FD", b.milli[0] / ECON_MILLI_UNIT); add("TM", b.milli[1] / ECON_MILLI_UNIT); add("MT", b.milli[2] / ECON_MILLI_UNIT);
    add("OL", b.milli[3] / ECON_MILLI_UNIT); add("WL", b.milli[4] / ECON_MILLI_UNIT); add("KN", b.milli[5] / ECON_MILLI_UNIT);
    if (pos == 0u) std::snprintf(buf, cap, "FREE");
    else std::snprintf(buf, cap, "%s", tmp);
}

static void map_archetype_to_visual(u32 arch, u8 player_age, u32& out_model, float& out_scale, u8 wonder_variant = 0u) noexcept {
    const bridge::VisualModelMapping m = bridge::map_archetype_era_visual(arch, player_age, wonder_variant);
    out_model = m.model_id;
    out_scale = m.scale;
}

static void rasterize_surface_grid(const HeightSampler& sampler, std::vector<u8>& out_grid) {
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

static bool setup_skirmish_match(
    SimWorld& world,
    bridge::SimBridge& sim_bridge,
    bridge::RtsHudController& hud,
    JobSystem& job_sys,
    MemoryArena& match_arena,
    const HeightSampler& sampler,
    std::span<const u8> surface_grid,
    const db::GameDb* game_db,
    int num_players,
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
    if (!sim_bridge.init(match_arena).is_ok()) return false;

    Site sites[8]{};
    const int site_count = pick_land_sites(sampler, num_players, 500.0f, sites);
    out_active_players = (site_count >= 2) ? site_count : 2;
    for (int p = out_active_players; p < static_cast<int>(MAX_PLAYERS); ++p) {
        world.state().players[p].alive = 0u;
    }

    Vec2fx capitals[8]{};
    for (int p = 0; p < out_active_players; ++p) {
        const float sx = (site_count >= 2) ? sites[p].x : (1400.0f + static_cast<float>(p) * 800.0f);
        const float sz = (site_count >= 2) ? sites[p].z : 2048.0f;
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

    out_p0_x = (site_count >= 2) ? sites[0].x : 1400.0f;
    out_p0_z = (site_count >= 2) ? sites[0].z : 2048.0f;
    sim_bridge.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
    return true;
}

struct CommandExecContext {
    bridge::RtsHudController& hud;
    SimWorld&                 world;
    bridge::SimBridge&        sim_bridge;
    u8                        local_pid;
    HudToast&                 toast;
    FormationType&            current_formation;
    CameraRts&                cam;
    u32&                      idle_cit_cursor;
    bool&                     tech_modal_open;
    bool&                     diplo_modal_open;
    bool&                     senate_modal_open;
    bool&                     lobby_modal_open;
    bool&                     wonders_modal_open;
};

struct TacticalAlertItem {
    char  text[56]{};
    float world_x{2048.0f};
    float world_z{2048.0f};
    Vec4  color{1.0f, 0.85f, 0.35f, 1.0f};
    float ttl{0.0f};
};

struct TacticalAlertFeed {
    static constexpr u32 CAP = 5u;
    TacticalAlertItem items[CAP]{};
    u32 count{0u};

    void push(const char* msg, float wx, float wz, Vec4 col, float ttl_sec = 12.0f) noexcept {
        if (!msg) return;
        const u32 shift = (count < CAP) ? count : (CAP - 1u);
        for (u32 i = shift; i > 0u; --i) items[i] = items[i - 1u];
        std::snprintf(items[0].text, sizeof(items[0].text), "%s", msg);
        items[0].world_x = wx;
        items[0].world_z = wz;
        items[0].color   = col;
        items[0].ttl     = ttl_sec;
        if (count < CAP) ++count;
    }

    void update(float dt) noexcept {
        u32 write = 0u;
        for (u32 i = 0u; i < count; ++i) {
            items[i].ttl -= dt;
            if (items[i].ttl > 0.0f) {
                if (write != i) items[write] = items[i];
                ++write;
            }
        }
        count = write;
    }
};

static const char* wonder_bonus_short(WonderType wt) noexcept {
    switch (wt) {
        case WonderType::Pyramids:        return "+20% Food, +1 City Limit";
        case WonderType::Colossus:        return "+50 Pop Cap, +30% Wealth";
        case WonderType::HangingGardens:  return "+50 Know/m, -20% Tech";
        case WonderType::TerraCottaArmy:  return "Free Light Inf every 30s";
        case WonderType::PorcelainTower:  return "+200% Rare Res Income";
        case WonderType::Versailles:      return "2x Wagon Heal, -50% Tech";
        case WonderType::AngkorWat:       return "+50% Metal, -25% Mil Cost";
        case WonderType::TajMahal:        return "+100% Bldg HP & Wealth";
        case WonderType::StatueOfLiberty: return "Free Upgrades, 0 Attrition";
        case WonderType::EiffelTower:     return "+200% Oil, +48m Borders";
        case WonderType::Kremlin:         return "+200% Enemy Attr, Free Spy";
        case WonderType::Pentagon:        return "+33% Build Speed, +20% Arm";
        case WonderType::SpaceProgram:    return "Reveals Map, +50% Air Dmg";
        case WonderType::SuperCollider:   return "Instant Tech, -50% Mkt";
        default:                          return "National Wonder";
    }
}

static Vec4 era_accent_color(u8 age) noexcept {
    // Atmospheric Elevation era-adaptive accent (WCAG AA >= 4.5:1 on #08090e obsidian)
    if (age >= 6u) return Vec4{0.34f, 0.86f, 0.96f, 1.0f}; // Modern / Information: Tactical Cyan-Steel
    if (age >= 4u) return Vec4{0.94f, 0.72f, 0.30f, 1.0f}; // Enlightenment / Industrial: Industrial Amber
    if (age >= 2u) return Vec4{0.88f, 0.72f, 0.33f, 1.0f}; // Medieval / Gunpowder: Burnished Brass
    return Vec4{0.84f, 0.62f, 0.38f, 1.0f};                // Ancient / Classical: Warm Bronze
}

static void execute_command_action(bridge::CommandCardAction act, CommandExecContext& ex) {
    using Act = bridge::CommandCardAction;
    auto start_bld = [&](BuildingType bt, const char* msg) {
        ex.hud.start_build_mode(bt);
        ex.toast.show(msg, Vec4{0.46f, 0.96f, 0.56f, 1.0f}, 1.8f);
    };
    auto train_unit = [&](u16 arch, const char* ok_msg, const char* err_msg) {
        if (ex.hud.issue_train(ex.world, ex.local_pid, arch).is_ok()) {
            ex.toast.show(ok_msg, Vec4{0.52f, 0.96f, 0.62f, 1.0f}, 1.8f);
        } else {
            ex.toast.show(err_msg, Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.0f);
        }
    };
    auto set_stance = [&](StanceType st, const char* msg, Vec4 col) {
        if (ex.hud.issue_set_stance(ex.world, ex.local_pid, st) > 0u) {
            ex.toast.show(msg, col, 1.8f);
        }
    };
    auto trade_mkt = [&](ResourceType rt, bool is_buy, const char* name) {
        const i32 price = ex.world.state().players[ex.local_pid].market_price[static_cast<u32>(rt)];
        if (ex.hud.issue_market_trade(ex.world, ex.local_pid, rt, is_buy).is_ok()) {
            char mb[80]{};
            std::snprintf(mb, sizeof(mb), "MARKET %s 100 %s @ %d WL",
                          is_buy ? "BUY" : "SELL", name, is_buy ? price : (price * 80) / 100);
            ex.toast.show(mb, is_buy ? Vec4{0.45f, 0.95f, 0.55f, 1.0f} : Vec4{1.0f, 0.84f, 0.30f, 1.0f}, 1.8f);
        } else {
            ex.toast.show("MARKET TRADE FAILED (NEED MARKET OR RESOURCES)", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.0f);
        }
    };

    switch (act) {
        case Act::BuildCity:         start_bld(BuildingType::CityCenter,   "PLACE CITY CENTER [LMB]"); break;
        case Act::BuildFarm:         start_bld(BuildingType::Farm,         "PLACE FARM [LMB]"); break;
        case Act::BuildLumber:       start_bld(BuildingType::LumberCamp,   "PLACE LUMBER CAMP [LMB]"); break;
        case Act::BuildMine:         start_bld(BuildingType::Mine,         "PLACE MINE [LMB]"); break;
        case Act::BuildOilWell:      start_bld(BuildingType::OilWell,      "PLACE OIL WELL [LMB]"); break;
        case Act::BuildMarket:       start_bld(BuildingType::Market,       "PLACE MARKET [LMB]"); break;
        case Act::BuildUniversity:   start_bld(BuildingType::University,   "PLACE UNIVERSITY [LMB]"); break;
        case Act::BuildSenate:       start_bld(BuildingType::Senate,       "PLACE SENATE [LMB]"); break;
        case Act::BuildDock:         start_bld(BuildingType::Dock,         "PLACE DOCK [LMB]"); break;
        case Act::BuildGranary:      start_bld(BuildingType::Granary,      "PLACE GRANARY (+20% FOOD) [LMB]"); break;
        case Act::BuildLumberMill:   start_bld(BuildingType::LumberMill,   "PLACE LUMBER MILL (+20% TIMBER) [LMB]"); break;
        case Act::BuildSmelter:      start_bld(BuildingType::Smelter,      "PLACE SMELTER (+20% METAL) [LMB]"); break;
        case Act::BuildTemple:       start_bld(BuildingType::Temple,       "PLACE TEMPLE (BORDERS + TAX) [LMB]"); break;
        case Act::BuildRefinery:     start_bld(BuildingType::Refinery,     "PLACE REFINERY (+33% OIL) [LMB]"); break;
        case Act::TrainScholar:      train_unit(ARCHETYPE_SCHOLAR,         "TRAINING SCHOLAR (+10 KNOW/MIN)", "UNIVERSITY FULL (7/7) OR LOW RES"); break;
        case Act::BuildWonder:
        case Act::OpenWondersModal:
            ex.wonders_modal_open = !ex.wonders_modal_open;
            if (ex.wonders_modal_open) { ex.tech_modal_open = false; ex.diplo_modal_open = false; ex.senate_modal_open = false; ex.lobby_modal_open = false; }
            break;
        case Act::BuildBarracks:     start_bld(BuildingType::Barracks,     "PLACE BARRACKS [LMB]"); break;
        case Act::BuildArmorFactory: start_bld(BuildingType::ArmorFactory, "PLACE ARMOR FACTORY [LMB]"); break;
        case Act::BuildAirbase:      start_bld(BuildingType::Airbase,      "PLACE AIRBASE [LMB]"); break;
        case Act::BuildFort:         start_bld(BuildingType::Fort,         "PLACE FORT / TOWER [LMB]"); break;
        case Act::BuildSilo:         start_bld(BuildingType::MissileSilo,  "PLACE MISSILE SILO [LMB]"); break;
        case Act::ToggleCitizenPage:
            ex.hud.toggle_citizen_build_page();
            ex.toast.show(ex.hud.citizen_build_page() == 0u ? "CITIZEN PAGE 1: ECONOMY / CIVIC" : "CITIZEN PAGE 2: MILITARY",
                          Vec4{0.45f, 0.92f, 1.0f, 1.0f}, 1.4f);
            break;
        case Act::RepairBuilding:
            if (ex.hud.issue_repair_nearest(ex.world, ex.local_pid) > 0u) {
                ex.toast.show("CITIZENS DISPATCHED TO REPAIR DAMAGED BUILDING", Vec4{0.45f, 0.96f, 0.62f, 1.0f}, 2.0f);
            } else {
                ex.toast.show("NO DAMAGED FRIENDLY BUILDINGS TO REPAIR", Vec4{0.92f, 0.78f, 0.35f, 1.0f}, 1.8f);
            }
            break;
        case Act::AdvanceAge:
            if (ex.hud.issue_advance_age(ex.world, ex.local_pid).is_ok()) {
                ex.toast.show("ADVANCING TO NEXT AGE!", Vec4{0.98f, 0.85f, 0.30f, 1.0f}, 2.6f);
            } else {
                ex.toast.show("INSUFFICIENT RESOURCES OR MAX AGE REACHED", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.0f);
            }
            break;
        case Act::TownAlarm:
            if (ex.hud.issue_town_alarm(ex.world, ex.local_pid, 2u).is_ok()) {
                const bool ringing = (ex.sim_bridge.front().player_town_alarm[ex.local_pid] == 0u);
                bridge::SimEvent aev{};
                aev.tick = ex.world.state().current_tick;
                aev.pos[0] = ex.cam.x; aev.pos[1] = 10.0f; aev.pos[2] = ex.cam.z;
                aev.type = bridge::SimEventType::TownAlarm;
                aev.player_id = ex.local_pid;
                aev.magnitude = ringing ? 1.5f : 0.8f;
                ex.sim_bridge.emit_event(aev);
                ex.toast.show(ringing ? "TOWN ALARM BELL! CITIZENS GARRISONING" : "ALL CLEAR! CITIZENS RETURNING TO WORK",
                              ringing ? Vec4{1.0f, 0.40f, 0.25f, 1.0f} : Vec4{0.42f, 0.95f, 0.50f, 1.0f}, 2.2f);
            }
            break;
        case Act::UpgradeCity:
            if (ex.hud.issue_upgrade_city(ex.world, ex.local_pid).is_ok()) {
                ex.toast.show("UPGRADING CIVIC INFRASTRUCTURE!", Vec4{0.48f, 0.94f, 1.0f, 1.0f}, 2.2f);
            } else {
                ex.toast.show("CIVIC UPGRADE LOCKED OR INSUFFICIENT RESOURCES", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.0f);
            }
            break;
        case Act::SetRallyPoint:
            ex.hud.start_rally_mode();
            ex.toast.show("CLICK TERRAIN TO SET RALLY POINT [LMB]", Vec4{0.35f, 0.92f, 1.0f, 1.0f}, 2.0f);
            break;
        case Act::Ungarrison:
            if (ex.hud.issue_ungarrison_selected(ex.world, ex.local_pid) > 0u) {
                ex.toast.show("GARRISON DEPLOYED!", Vec4{0.45f, 0.94f, 1.0f, 1.0f}, 1.8f);
            } else {
                ex.toast.show("NO GARRISONED UNITS TO DEPLOY", Vec4{0.90f, 0.78f, 0.35f, 1.0f}, 1.6f);
            }
            break;

        case Act::TrainCitizen:     train_unit(ARCHETYPE_CITIZEN,      "TRAINING CITIZEN",        "NEED CITY + RESOURCES FOR CITIZEN"); break;
        case Act::TrainInfantry:    train_unit(0u,                     "TRAINING HEAVY INFANTRY", "NEED BARRACKS + RESOURCES"); break;
        case Act::TrainLightInf:    train_unit(0u,                     "TRAINING LIGHT INFANTRY", "NEED BARRACKS + RESOURCES"); break;
        case Act::TrainScout:       train_unit(ARCHETYPE_SCOUT,        "TRAINING SCOUT",          "NEED BARRACKS + RESOURCES FOR SCOUT"); break;
        case Act::TrainGeneral:     train_unit(ARCHETYPE_GENERAL,      "TRAINING GENERAL",        "NEED FORT/BARRACKS + RESOURCES FOR GENERAL"); break;
        case Act::TrainSpy:         train_unit(ARCHETYPE_SPY,          "TRAINING SPY",            "NEED AGE II + FORT/BARRACKS FOR SPY"); break;
        case Act::TrainCavalry:     train_unit(1u,                     "TRAINING CAVALRY / MBT",  "NEED ARMOR FACTORY/BARRACKS + RESOURCES"); break;
        case Act::TrainLightArmor:  train_unit(1u,                     "TRAINING LIGHT ARMOR",    "NEED ARMOR FACTORY/BARRACKS + RESOURCES"); break;
        case Act::TrainMbt:
        case Act::TrainArtillery:   train_unit(2u,                     "TRAINING ARTILLERY / MBT","NEED ARMOR FACTORY/BARRACKS + RESOURCES"); break;
        case Act::TrainSupplyWagon:      train_unit(ARCHETYPE_SUPPLY_WAGON, "TRAINING SUPPLY WAGON",   "NEED FACTORY/BARRACKS + RESOURCES"); break;
        case Act::TrainShorad:      train_unit(3u,                     "TRAINING SHORAD SAM",     "NEED AGE VI + ARMOR FACTORY + RESOURCES"); break;
        case Act::TrainFishingBoat: train_unit(ARCHETYPE_WARSHIP,      "TRAINING FISHING VESSEL", "NEED DOCK + RESOURCES"); break;
        case Act::TrainTransport:   train_unit(ARCHETYPE_WARSHIP,      "TRAINING TRANSPORT",      "NEED DOCK + RESOURCES"); break;
        case Act::TrainWarship:     train_unit(ARCHETYPE_WARSHIP,      "TRAINING WARSHIP",        "NEED DOCK + RESOURCES FOR WARSHIP"); break;
        case Act::TrainSubmarine:   train_unit(ARCHETYPE_SUBMARINE,    "TRAINING SUBMARINE",      "NEED AGE VI + DOCK + RESOURCES"); break;
        case Act::TrainFighter:     train_unit(7u,                     "TRAINING FIGHTER",        "NEED AGE VI + AIRBASE + RESOURCES"); break;
        case Act::TrainBomber:      train_unit(ARCHETYPE_BOMBER,       "TRAINING BOMBER",         "NEED AGE VI + AIRBASE + RESOURCES"); break;
        case Act::TrainHelo:        train_unit(4u,                     "TRAINING HELO / GUNSHIP", "NEED AGE VI + AIRBASE + RESOURCES"); break;
        case Act::TrainUcav:        train_unit(4u,                     "TRAINING UCAV DRONE",     "NEED AGE VII + AIRBASE + RESOURCES"); break;
        case Act::TrainFpvSwarm:         train_unit(5u,                     "TRAINING FPV SWARM",      "NEED AGE VII + AIRBASE + RESOURCES"); break;
        case Act::TrainCaravan:     train_unit(ARCHETYPE_CARAVAN,      "TRAINING CARAVAN",        "NEED MARKET + RESOURCES FOR CARAVAN"); break;
        case Act::TrainMerchant:    train_unit(ARCHETYPE_CARAVAN,      "TRAINING MERCHANT",       "NEED MARKET + RESOURCES FOR MERCHANT"); break;

        case Act::MarketBuyFood:    trade_mkt(ResourceType::Food,   true,  "FOOD"); break;
        case Act::MarketSellFood:   trade_mkt(ResourceType::Food,   false, "FOOD"); break;
        case Act::MarketBuyTimber:  trade_mkt(ResourceType::Timber, true,  "TIMBER"); break;
        case Act::MarketSellTimber: trade_mkt(ResourceType::Timber, false, "TIMBER"); break;
        case Act::MarketBuyMetal:   trade_mkt(ResourceType::Metal,  true,  "METAL"); break;
        case Act::MarketSellMetal:  trade_mkt(ResourceType::Metal,  false, "METAL"); break;
        case Act::MarketBuyOil:     trade_mkt(ResourceType::Oil,    true,  "OIL"); break;
        case Act::MarketSellOil:    trade_mkt(ResourceType::Oil,    false, "OIL"); break;

        case Act::StanceAggressive: set_stance(StanceType::Aggressive, "STANCE: AGGRESSIVE", Vec4{1.0f, 0.35f, 0.28f, 1.0f}); break;
        case Act::StanceDefensive:  set_stance(StanceType::Defensive,  "STANCE: DEFENSIVE",  Vec4{0.45f, 0.90f, 1.0f, 1.0f}); break;
        case Act::StanceHoldGround: set_stance(StanceType::HoldGround, "STANCE: HOLD GROUND",Vec4{0.96f, 0.84f, 0.32f, 1.0f}); break;
        case Act::StanceHoldFire:   set_stance(StanceType::HoldFire,   "STANCE: HOLD FIRE",  Vec4{0.70f, 0.85f, 1.0f, 1.0f}); break;
        case Act::StanceRaid:       set_stance(StanceType::Raid,       "STANCE: RAID ECON",  Vec4{1.0f, 0.72f, 0.25f, 1.0f}); break;
        case Act::StanceRaze:       set_stance(StanceType::Raze,       "STANCE: RAZE",       Vec4{1.0f, 0.42f, 0.24f, 1.0f}); break;
        case Act::CycleFormation: {
            ex.current_formation = static_cast<FormationType>((static_cast<u8>(ex.current_formation) + 1u) % 4u);
            static const char* K_FMT_NAMES[4] = { "LINE", "WEDGE", "BOX", "COLUMN" };
            char fbuf[48]{};
            std::snprintf(fbuf, sizeof(fbuf), "FORMATION: %s", K_FMT_NAMES[static_cast<u8>(ex.current_formation)]);
            ex.toast.show(fbuf, Vec4{0.95f, 0.85f, 0.36f, 1.0f}, 1.8f);
            break;
        }
        case Act::GuardVip:
            if (ex.hud.issue_guard_vip(ex.world, ex.local_pid) > 0u) {
                ex.toast.show("ESCORTING FRIENDLY VIP!", Vec4{0.42f, 0.96f, 0.65f, 1.0f}, 1.8f);
            } else {
                ex.toast.show("NO FRIENDLY VIP TO ESCORT", Vec4{0.92f, 0.78f, 0.35f, 1.0f}, 1.8f);
            }
            break;
        case Act::AttackMoveMode:
            ex.hud.start_attack_move_mode();
            ex.toast.show("CLICK TARGET FOR ATTACK-MOVE [LMB]", Vec4{1.0f, 0.46f, 0.32f, 1.0f}, 1.8f);
            break;
        case Act::StopUnits:
            (void)ex.hud.issue_stop_order(ex.world, ex.local_pid);
            ex.toast.show("UNITS STOPPED", Vec4{0.82f, 0.88f, 0.96f, 1.0f}, 1.2f);
            break;
        case Act::LaunchNuke:
            ex.hud.start_nuke_mode();
            ex.toast.show("NUCLEAR TARGETING ACTIVE [LMB]", Vec4{1.0f, 0.32f, 0.24f, 1.0f}, 2.2f);
            break;

        case Act::GeneralEntrench:
            if (ex.hud.issue_general_ability(ex.world, ex.local_pid, 1u).is_ok())
                ex.toast.show("GENERAL ENTRENCH! (-30% DMG TAKEN)", Vec4{0.95f, 0.85f, 0.35f, 1.0f}, 2.2f);
            break;
        case Act::GeneralAmbush:
            if (ex.hud.issue_general_ability(ex.world, ex.local_pid, 2u).is_ok())
                ex.toast.show("GENERAL AMBUSH! (CLOAK ACTIVATED)", Vec4{0.68f, 0.56f, 1.0f, 1.0f}, 2.2f);
            break;
        case Act::GeneralForcedMarch:
            if (ex.hud.issue_forced_march(ex.world, ex.local_pid).is_ok())
                ex.toast.show("FORCED MARCH ACTIVATED (+35% SPEED)", Vec4{1.0f, 0.86f, 0.30f, 1.0f}, 2.2f);
            else
                ex.toast.show("NEED LIVING GENERAL WITH 40 CRAFT", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.0f);
            break;
        case Act::GeneralDecoy:
            if (ex.hud.issue_general_ability(ex.world, ex.local_pid, 3u).is_ok())
                ex.toast.show("GENERAL DECOY DEPLOYED!", Vec4{0.55f, 0.88f, 1.0f, 1.0f}, 2.0f);
            break;
        case Act::SpyBribe:
            if (ex.hud.issue_spy_ability(ex.world, ex.local_pid, 1u, EntityHandle::null()).is_ok()) {
                bridge::SimEvent sev{}; sev.tick = ex.world.state().current_tick;
                sev.pos[0] = ex.cam.x; sev.pos[1] = 10.0f; sev.pos[2] = ex.cam.z;
                sev.type = bridge::SimEventType::SpyAction; sev.player_id = ex.local_pid; sev.magnitude = 1.0f;
                ex.sim_bridge.emit_event(sev);
                ex.toast.show("SPY BRIBE INITIATED!", Vec4{0.98f, 0.82f, 0.30f, 1.0f}, 2.0f);
            }
            break;
        case Act::SpyInformer:
            if (ex.hud.issue_spy_ability(ex.world, ex.local_pid, 2u, EntityHandle::null()).is_ok()) {
                bridge::SimEvent sev{}; sev.tick = ex.world.state().current_tick;
                sev.pos[0] = ex.cam.x; sev.pos[1] = 10.0f; sev.pos[2] = ex.cam.z;
                sev.type = bridge::SimEventType::SpyAction; sev.player_id = ex.local_pid; sev.magnitude = 1.0f;
                ex.sim_bridge.emit_event(sev);
                ex.toast.show("SPY INFORMER PLANTED!", Vec4{0.55f, 0.88f, 1.0f, 1.0f}, 2.0f);
            }
            break;
        case Act::SpySabotage:
            if (ex.hud.issue_spy_ability(ex.world, ex.local_pid, 3u, EntityHandle::null()).is_ok()) {
                bridge::SimEvent sev{}; sev.tick = ex.world.state().current_tick;
                sev.pos[0] = ex.cam.x; sev.pos[1] = 10.0f; sev.pos[2] = ex.cam.z;
                sev.type = bridge::SimEventType::SpyAction; sev.player_id = ex.local_pid; sev.magnitude = 1.2f;
                ex.sim_bridge.emit_event(sev);
                ex.toast.show("SPY SABOTAGE EXECUTED!", Vec4{1.0f, 0.42f, 0.28f, 1.0f}, 2.0f);
            }
            break;
        case Act::SpyToggleCloak:
            if (ex.hud.issue_general_ability(ex.world, ex.local_pid, 1u).is_ok())
                ex.toast.show("PATRIOT INSPIRE! (+15% COMBAT AURA)", Vec4{1.0f, 0.86f, 0.32f, 1.0f}, 2.2f);
            break;

        case Act::SelectIdleCitizen: {
            const auto& es = ex.world.entities();
            const u32 n_e = es.active_count;
            if (n_e > 0u) {
                for (u32 step = 0u; step < n_e; ++step) {
                    const u32 d = (ex.idle_cit_cursor + step) % n_e;
                    if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
                    if (es.player_id[d] != ex.local_pid || es.archetype_id[d] != ARCHETYPE_CITIZEN) continue;
                    ex.idle_cit_cursor = (d + 1u) % n_e;
                    ex.hud.selection().clear();
                    ex.hud.selection().add(es.handle[d]);
                    ex.cam.target_x = bridge::fx32_to_f32(es.curr_pos[d].x);
                    ex.cam.target_z = bridge::fx32_to_f32(es.curr_pos[d].z);
                    ex.toast.show("CITIZEN SELECTED", Vec4{0.45f, 0.95f, 0.55f, 1.0f}, 1.4f);
                    break;
                }
            }
            break;
        }
        case Act::SelectCapital: {
            float cx = 0.0f, cz = 0.0f;
            if (ex.hud.select_capital(ex.sim_bridge.front(), ex.local_pid, cx, cz)) {
                ex.cam.target_x = cx;
                ex.cam.target_z = cz;
                ex.toast.show("CAPITAL SELECTED", Vec4{0.96f, 0.86f, 0.38f, 1.0f}, 1.4f);
            }
            break;
        }
        case Act::OpenTechTree:
            ex.tech_modal_open = !ex.tech_modal_open;
            if (ex.tech_modal_open) { ex.diplo_modal_open = false; ex.senate_modal_open = false; ex.lobby_modal_open = false; }
            break;
        case Act::OpenDiplomacy:
            ex.diplo_modal_open = !ex.diplo_modal_open;
            if (ex.diplo_modal_open) { ex.tech_modal_open = false; ex.senate_modal_open = false; ex.lobby_modal_open = false; }
            break;
        case Act::OpenSenateModal:
            ex.senate_modal_open = !ex.senate_modal_open;
            if (ex.senate_modal_open) { ex.tech_modal_open = false; ex.diplo_modal_open = false; ex.lobby_modal_open = false; }
            break;

        case Act::None:
            break;
    }
}

static bool match_slot_scancode(SDL_Scancode sc, bool shift_held, const char* hk) noexcept {
    if (!hk || hk[0] == '\0') return false;
    // Plain WASD is reserved for camera panning; Shift+W/A/S/D triggers WASD context slots cleanly.
    const bool is_wasd = (sc == SDL_SCANCODE_W || sc == SDL_SCANCODE_A || sc == SDL_SCANCODE_S || sc == SDL_SCANCODE_D);
    if (is_wasd && !shift_held) return false;

    if (std::strcmp(hk, "Sh+B") == 0) return shift_held && sc == SDL_SCANCODE_B;
    if (std::strcmp(hk, "Sh+E") == 0) return shift_held && sc == SDL_SCANCODE_E;
    if (std::strcmp(hk, "Sh+G") == 0) return shift_held && sc == SDL_SCANCODE_G;
    if (std::strcmp(hk, "Sh+H") == 0) return shift_held && sc == SDL_SCANCODE_H;
    if (std::strcmp(hk, "Sh+F") == 0) return shift_held && sc == SDL_SCANCODE_F;
    if (std::strcmp(hk, "Sh+R") == 0) return shift_held && sc == SDL_SCANCODE_R;
    if (std::strcmp(hk, "Sh+Z") == 0) return shift_held && sc == SDL_SCANCODE_Z;
    if (std::strcmp(hk, "Sh+V") == 0) return shift_held && sc == SDL_SCANCODE_V;
    if (std::strcmp(hk, "Tab") == 0)  return sc == SDL_SCANCODE_TAB;
    if (std::strcmp(hk, "F2") == 0)   return sc == SDL_SCANCODE_F2;
    if (std::strcmp(hk, "F4") == 0)   return sc == SDL_SCANCODE_F4;
    if (std::strcmp(hk, "F10") == 0)  return sc == SDL_SCANCODE_F10;
    if (std::strcmp(hk, ".") == 0)    return sc == SDL_SCANCODE_PERIOD;
    if (std::strcmp(hk, "Home") == 0) return sc == SDL_SCANCODE_HOME;

    if (hk[1] == '\0') {
        const char ch = hk[0];
        if (ch >= 'A' && ch <= 'Z') {
            const SDL_Scancode target = static_cast<SDL_Scancode>(SDL_SCANCODE_A + (ch - 'A'));
            if (sc != target) return false;
            return is_wasd ? shift_held : !shift_held;
        }
    }
    return false;
}

int main(int argc, char** argv) {
    u32 width = 1280u, height = 720u;
    int num_players = 4;
    int player_nation = 0;
    bool autoplay_flag = false;
    u64 seed = 2026001ull;
    bool fullscreen = false;
    u64 frames_limit = 0u;
    std::string record_replay_path;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--players" && i + 1 < argc) num_players = std::clamp(std::atoi(argv[++i]), 2, 8);
        else if (arg == "--nation" && i + 1 < argc) player_nation = std::clamp(std::atoi(argv[++i]), 0, K_NUM_NATIONS - 1);
        else if (arg == "--autoplay") autoplay_flag = true;
        else if (arg == "--seed" && i + 1 < argc) seed = static_cast<u64>(std::strtoull(argv[++i], nullptr, 10));
        else if (arg == "--fullscreen") fullscreen = true;
        else if (arg == "--frames" && i + 1 < argc) frames_limit = static_cast<u64>(std::strtoull(argv[++i], nullptr, 10));
        else if (arg == "--record-replay" && i + 1 < argc) record_replay_path = argv[++i];
    }

    EngineMemory engine_mem;
    if (!engine_mem.init_all(4).is_ok()) {
        RON_LOG_ERROR("Failed to initialize EngineMemory");
        return 1;
    }
    JobSystem job_sys;
    if (!job_sys.init(4, &engine_mem).is_ok()) {
        RON_LOG_ERROR("Failed to initialize JobSystem");
        engine_mem.shutdown_all();
        return 1;
    }

    GlContextDesc desc{};
    desc.width = static_cast<int>(width);
    desc.height = static_cast<int>(height);
    desc.title = "DOMINION 2026";
    desc.fullscreen_borderless = fullscreen;
    desc.swap_interval = 1;
#if defined(RON_DEBUG) && RON_DEBUG
    desc.debug = true;
#endif
    GlContext ctx;
    if (!ctx.create(desc)) {
        RON_LOG_ERROR("Failed to initialize GlContext");
        job_sys.shutdown();
        engine_mem.shutdown_all();
        return 2;
    }
    gl_state_init();

    VramLedger ledger;
    ShaderLibrary shader_lib;
    std::string shader_log;
    const std::string shaders_dir = find_asset_path("assets/shaders");
    if (!shader_lib.init(disk_file_reader, const_cast<char*>(shaders_dir.c_str()), shader_log)) {
        RON_LOG_ERROR("ShaderLibrary init failed:\n%s", shader_log.c_str());
        return 3;
    }

    MemoryArena arena_thtr, arena_tex;
    if (!arena_thtr.init(MiB(32), MiB(1), "game_thtr").is_ok() ||
        !arena_tex.init(MiB(96), MiB(1), "game_tex").is_ok()) {
        RON_LOG_ERROR("Failed to init asset arenas");
        return 4;
    }

    assets::TheatreData theatre;
    const std::string thtr_path = find_asset_path("assets/compiled/theatres/continent_2026.thtr");
    if (!theatre.load_file(thtr_path.c_str(), arena_thtr).is_ok() || !theatre.is_valid()) {
        RON_LOG_ERROR("Failed to load theatre: %s", thtr_path.c_str());
        return 4;
    }
    assets::TextureData tex26;
    const std::string tex_path = find_asset_path("assets/compiled/textures/textures_2026.tex26");
    if (tex26.load_file(tex_path.c_str(), arena_tex) != assets::TextureError::Ok || !tex26.is_valid()) {
        RON_LOG_ERROR("Failed to load textures: %s", tex_path.c_str());
        return 4;
    }
    const std::string mod_path = find_asset_path("assets/compiled/models/models_2026.mdbin");

    TerrainSource tsource;
    if (!terrain_source_from(theatre, tsource)) return 5;
    HeightSampler sampler;
    sampler.init(tsource.height, tsource.height_n);
    TerrainQuadtree quadtree;
    if (!quadtree.build(sampler)) return 5;

    TerrainRenderer terrain_renderer;
    if (!terrain_renderer.init(ledger, tsource, tex26, sampler, quadtree)) return 5;
    terrain_renderer.set_shaders(&shader_lib);

    WorldOverlays overlays;
    if (!overlays.init(ledger, {}, &shader_lib)) return 5;
    overlays.ubo().fog_unexplored = 1.0f; // Live atmospheric unexplored fog (tests leave 0.0)
    terrain_renderer.set_overlays(&overlays);

    MinimapRenderer minimap;
    if (!minimap.init(ledger, overlays, &shader_lib)) return 5;
    minimap.bake_base(sampler);

    EntityAssets entity_assets;
    EntityRenderer entity_renderer;
    if (!entity_assets.init(ledger, mod_path.c_str(), tex_path.c_str())) return 5;
    if (!entity_renderer.init(ledger, entity_assets, &shader_lib)) return 5;
    entity_renderer.set_overlays(&overlays);
    entity_renderer.set_frustum_margin(ENTITY_FRUSTUM_MARGIN);

    LightingSystem lighting;
    if (!lighting.init(ledger, shader_lib)) return 5;
    terrain_renderer.set_lighting(&lighting);
    entity_renderer.set_lighting(&lighting);

    RenderTarget hdr_target;
    if (!hdr_target.create(ledger, VramCat::HdrTargets, VramCat::DepthTargets,
                           "scene_hdr", width, height, TexFmt::RGBA16F, true)) return 5;

    GLint ssbo_align = 0, ubo_align = 0;
    glGetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &ssbo_align);
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &ubo_align);

    assets::TextureData vfx_tex26;
    const assets::TextureData* vfx_tex26_ptr = nullptr;
    if (vfx_tex26.load_file(tex_path.c_str(), engine_mem.permanent) == assets::TextureError::Ok && vfx_tex26.is_valid()) {
        vfx_tex26_ptr = &vfx_tex26;
    }

    ParticleSystem particles;
    if (!particles.init(ledger, static_cast<u32>(ssbo_align), static_cast<u32>(ubo_align), vfx_tex26_ptr)) return 5;

    PostFxSystem postfx;
    if (!postfx.init(ledger, width, height)) return 5;
    postfx.set_params(1.06f, 0.18f, 1.0f, 0.5f, 1.0f,
                      TONEMAP_FLAG_BLOOM | TONEMAP_FLAG_ACES | TONEMAP_FLAG_DITHER | TONEMAP_FLAG_FXAA, 1.0f);

    UiSource ui_source;
    UiAtlas ui_atlas;
    MarksRenderer marks_renderer;
    bool marks_ready = false;
    HudRenderer hud_gfx;
    if (!hud_gfx.init(ledger)) return 5;
    if (ui_source.init(tex_path.c_str()) && ui_atlas.init(ledger, ui_source)) {
        hud_gfx.set_msdf_atlas(ui_atlas.texture_id());
        const std::string ui_icons_ppm = find_asset_path("assets/source/ui_icons_2026.ppm");
        const std::string title_art_ppm = find_asset_path("assets/source/title_art_2026.ppm");
        (void)hud_gfx.load_art_textures(ledger, ui_icons_ppm.c_str(), title_art_ppm.c_str());
        marks_ready = marks_renderer.init(ledger, shader_lib, ui_source, entity_assets.source());
    }

    PersistentRing frame_ring;
    if (!frame_ring.create(ledger, VramCat::Staging, "frame_uniforms_ring",
                           sizeof(FrameUniforms), ssbo_align, ubo_align)) return 5;
    ledger.freeze();

    std::vector<u8> surface_grid;
    rasterize_surface_grid(sampler, surface_grid);

    db::GameDb game_db;
    const std::string db_path = find_asset_path("assets/compiled/game.dbbin");
    const db::GameDb* game_db_ptr = nullptr;
    if (game_db.load_file(db_path.c_str(), engine_mem.permanent).is_ok() && game_db.is_valid()) {
        game_db_ptr = &game_db;
    }

    SimWorld world;
    bridge::SimBridge sim_bridge;
    bridge::StepAccumulator step_acc;
    bridge::RtsHudController hud;
    bridge::SfxMixer64 sfx_mixer;
    float setting_master_vol = 0.85f;
    float setting_sfx_vol    = 0.90f;
    float setting_music_vol  = 0.55f;
    float setting_cam_speed  = 1.00f;
    bool  setting_edge_scroll = true;
    sfx_mixer.set_volumes(setting_master_vol, setting_sfx_vol, setting_music_vol);
    sfx_mixer.set_music_enabled(true);
    int active_players = 2;
    float p0_x = 1400.0f, p0_z = 2048.0f;
    std::vector<WorldProp> world_props;

    if (!setup_skirmish_match(world, sim_bridge, hud, job_sys, engine_mem.match,
                              sampler, surface_grid, game_db_ptr, num_players, seed, player_nation, world_props,
                              active_players, p0_x, p0_z)) {
        return 6;
    }

    stamp_world_decals(overlays, world.state().buildings, world.state().resource_nodes);
    reveal_initial_capital(overlays, p0_x, p0_z);

    CameraRts cam;
    camera_init(cam, p0_x, p0_z, 0.42f, 68.0f); // Tight 3/4 golden-hour hero opening vista
    camera_snap(cam, &sampler);

    std::vector<Blip> blips;
    blips.reserve(1200);
    std::vector<ParticleSpawn> vfx_spawns;
    vfx_spawns.reserve(1024);

    // Optional Replay checkpoint recording (--record-replay <path>)
    std::vector<std::pair<u32, u64>> replay_checkpoints;
    if (!record_replay_path.empty()) replay_checkpoints.reserve(256);

    SDL_AudioStream* audio_stream = nullptr;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_AudioSpec aspec{ SDL_AUDIO_F32, 2, 48000 };
        audio_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &aspec, nullptr, nullptr);
        if (audio_stream) SDL_ResumeAudioStreamDevice(audio_stream);
    }

    std::printf("DOMINION 2026 Live Skirmish Started (%d players, seed=%llu)\n",
                active_players, static_cast<unsigned long long>(seed));
    std::printf("Controls: WASD/Scroll=Camera | LMB/Drag=Select | RMB=Move/Attack | Ctrl+1..9=Groups | Minimap LMB/RMB\n");
    std::printf("Hotkeys:  F=Farm L=Lumber M=Mine P=Market C=City B=Barracks O=Fort U=Univ X=Silo | K=Cit T=Inf I=Cav J=Supply Y=Siege/MBT | SPACE=Pause .=IdleCit ,=AllMil | TAB=Tech G=AgeUp N=Nuke\n");
    std::printf("Nation:   %s (%s)  [override with --nation 0..11]\n", K_NATIONS[player_nation].name, K_NATIONS[player_nation].bonus_desc);

    HudToast toast{};
    {
        char welcome[128]{};
        std::snprintf(welcome, sizeof(welcome), "%s (%s) - PRESS [TAB] FOR TECH TREE!",
                      K_NATIONS[player_nation].name, K_NATIONS[player_nation].bonus_desc);
        toast.show(welcome, Vec4{0.45f, 0.92f, 1.0f, 1.0f}, 4.0f);
    }
    OrderMarker order_marker{};

    Mat4 last_vp{};
    Mat4 last_inv_vp{};
    Uint64 perf_freq = SDL_GetPerformanceFrequency();
    Uint64 last_time = SDL_GetPerformanceCounter();
    Uint64 start_time = last_time;
    Uint64 last_title_t = last_time;
    Uint64 last_group_tap_t = 0u;
    u32    last_group_tap_idx = 0u;
    u64 frame_count = 0u;
    u64 last_vfx_tick = ~0ull;
    u32 crater_seq = 1u;
    bool quit = false;
    bool fog_enabled = true;
    bool territory_enabled = true;
    u32  market_commodity = 0u; // 0=Food, 1=Timber, 2=Metal, 3=Oil
    u32  last_decal_bldg_count = world.state().buildings.active_count;
    bool tech_modal_open = false;
    bool diplo_modal_open = false;
    bool senate_modal_open = false;
    bool lobby_modal_open = false;
    bool main_menu_open = (!autoplay_flag && frames_limit == 0u);
    bool settings_modal_open = false;
    bool saveload_modal_open = false;
    bool wonders_modal_open  = false;
    bool ctw_modal_open      = false;
    bool in_ctw_battle       = false;
    bool ctw_battle_resolved = false;
    bridge::CtwCampaignState ctw_state{};
    bridge::ctw_init(ctw_state, static_cast<u8>(player_nation));
    u8 ctw_selected_terr = 0xFFu;
    bool ctw_raze_mode = false;
    TacticalAlertFeed alert_feed{};
    bool pause_menu_open = false;
    static constexpr const char* K_SAVE_SLOTS[6] = {
        "quicksave.dn26", "save_slot_1.dn26", "save_slot_2.dn26",
        "save_slot_3.dn26", "save_slot_4.dn26", "save_slot_5.dn26"
    };
    FormationType current_formation = FormationType::Line;
    bool rmb_drag_active = false;
    float rmb_drag_wx = 0.0f, rmb_drag_wz = 0.0f;
    bridge::SkirmishLobbyConfig lobby_cfg{};
    lobby_cfg.map_seed = seed;
    lobby_cfg.player_count = static_cast<u8>(std::clamp(num_players, 2, 4));
    lobby_cfg.player_nation = static_cast<u8>(std::clamp(player_nation, 0, K_NUM_NATIONS - 1));
    lobby_cfg.ai_difficulty = 1u;
    lobby_cfg.starting_age = 0u;
    lobby_cfg.victory_rules = 0u;
    lobby_cfg.map_type = 0u;
    u8 last_p0_age = 0u;
    u8 last_p0_wonders = 0u;
    u32 last_p0_attack_tick = 0u;
    bool paused = false;
    u8   last_player0_age = 0u;
    u32  idle_cit_cursor = 0u;
    float mouse_x = 0.0f, mouse_y = 0.0f;
    bool lmb_down = false;
    bool dragging_minimap = false;
    bool mmb_panning = false;
    float drag_start_x = 0.0f, drag_start_y = 0.0f;

    while (!quit) {
        const Uint64 now = SDL_GetPerformanceCounter();
        const double frame_dt = std::clamp(static_cast<double>(now - last_time) / static_cast<double>(perf_freq), 0.001, 0.1);
        last_time = now;
        const float time_sec = static_cast<float>(now - start_time) / static_cast<float>(perf_freq);

        if (toast.ttl_sec > 0.0f) toast.ttl_sec = std::max(0.0f, toast.ttl_sec - static_cast<float>(frame_dt));
        if (order_marker.ttl_sec > 0.0f) order_marker.ttl_sec = std::max(0.0f, order_marker.ttl_sec - static_cast<float>(frame_dt));

        int win_w = static_cast<int>(width), win_h = static_cast<int>(height);
        SDL_GetWindowSizeInPixels(ctx.window(), &win_w, &win_h);

        constexpr float TOP_BAR_H = 40.0f;
        const PxRect minimap_rect{ 8.0f, static_cast<float>(win_h) - 8.0f - 256.0f, 256.0f, 256.0f };
        constexpr float CARD_W = 340.0f;
        constexpr float CARD_H = 192.0f;
        const float card_x = static_cast<float>(win_w) - CARD_W - 8.0f;
        const float card_y = static_cast<float>(win_h) - CARD_H - 8.0f;
        const float top_btn_y    = 7.0f;
        const float menu_btn_w   = 48.0f, menu_btn_h   = 26.0f;
        const float menu_btn_x   = static_cast<float>(win_w) - 214.0f, menu_btn_y   = top_btn_y;
        const float age_btn_w    = 106.0f, age_btn_h   = 26.0f;
        const float age_btn_x    = menu_btn_x - age_btn_w - 4.0f,      age_btn_y    = top_btn_y;
        const float tech_btn_w   = 90.0f, tech_btn_h   = 26.0f;
        const float tech_btn_x   = age_btn_x - tech_btn_w - 4.0f,      tech_btn_y   = top_btn_y;
        const float diplo_btn_w  = 38.0f, diplo_btn_h  = 26.0f;
        const float diplo_btn_x  = tech_btn_x - diplo_btn_w - 4.0f,    diplo_btn_y  = top_btn_y;
        const float senate_btn_w = 38.0f, senate_btn_h = 26.0f;
        const float senate_btn_x = diplo_btn_x - senate_btn_w - 4.0f,  senate_btn_y = top_btn_y;
        const float wnd_btn_w    = 44.0f, wnd_btn_h    = 26.0f;
        const float wnd_btn_x    = senate_btn_x - wnd_btn_w - 4.0f,    wnd_btn_y    = top_btn_y;

        // Library Tech Tree modal geometry (4 tracks x 4 tiers + Row 5 Age VIII Future Techs 16..19)
        const float tmod_w = 740.0f, tmod_h = 592.0f;
        const float tmod_x = (static_cast<float>(win_w) - tmod_w) * 0.5f;
        const float tmod_y = (static_cast<float>(win_h) - tmod_h) * 0.5f;

        // F2 Diplomacy modal geometry
        const float dmod_w = 740.0f, dmod_h = 340.0f;
        const float dmod_x = (static_cast<float>(win_w) - dmod_w) * 0.5f;
        const float dmod_y = (static_cast<float>(win_h) - dmod_h) * 0.5f;

        // F4 Senate Government modal geometry
        const float smod_w = 680.0f, smod_h = 390.0f;
        const float smod_x = (static_cast<float>(win_w) - smod_w) * 0.5f;
        const float smod_y = (static_cast<float>(win_h) - smod_h) * 0.5f;

        // F10 Skirmish Lobby modal geometry (12 Nations 2x6 grid + live Nation Power preview)
        const float lmod_w = 620.0f, lmod_h = 460.0f;
        const float lmod_x = (static_cast<float>(win_w) - lmod_w) * 0.5f;
        const float lmod_y = (static_cast<float>(win_h) - lmod_h) * 0.5f;

        // Victory/Defeat Post-Match Scoreboard modal geometry
        const float modal_w = 580.0f, modal_h = 390.0f;
        const float modal_x = (static_cast<float>(win_w) - modal_w) * 0.5f;
        const float modal_y = (static_cast<float>(win_h) - modal_h) * 0.5f;
        const float play_btn_x  = modal_x + 24.0f,  play_btn_y  = modal_y + modal_h - 54.0f, play_btn_w  = 170.0f, play_btn_h  = 36.0f;
        const float setup_btn_x = modal_x + 205.0f, setup_btn_y = modal_y + modal_h - 54.0f, setup_btn_w = 170.0f, setup_btn_h = 36.0f;
        const float quit_btn_x  = modal_x + 386.0f, quit_btn_y  = modal_y + modal_h - 54.0f, quit_btn_w  = 170.0f, quit_btn_h  = 36.0f;

        bridge::CommandCardSlot cmd_slots[bridge::HUD_COMMAND_CARD_SLOTS]{};
        hud.build_command_card(sim_bridge.front(), 0u, cmd_slots);

        CommandExecContext exec_ctx{
            hud, world, sim_bridge, 0u, toast, current_formation, cam, idle_cit_cursor,
            tech_modal_open, diplo_modal_open, senate_modal_open, lobby_modal_open, wonders_modal_open
        };

        auto launch_configured_match = [&](bool bump_seed) {
            if (bump_seed) lobby_cfg.map_seed++;
            seed = lobby_cfg.map_seed;
            num_players = static_cast<int>(std::clamp<u8>(lobby_cfg.player_count, 2u, 4u));
            player_nation = static_cast<int>(lobby_cfg.player_nation % K_NUM_NATIONS);
            tech_modal_open = false;
            diplo_modal_open = false;
            senate_modal_open = false;
            lobby_modal_open = false;
            wonders_modal_open = false;
            ctw_modal_open = false;
            ctw_battle_resolved = false;
            overlays.craters().clear();
            overlays.fog().reset();
            rasterize_surface_grid(sampler, surface_grid);
            if (setup_skirmish_match(world, sim_bridge, hud, job_sys, engine_mem.match,
                                     sampler, surface_grid, game_db_ptr, num_players, seed, player_nation, world_props,
                                     active_players, p0_x, p0_z)) {
                bridge::apply_skirmish_lobby_config(world, lobby_cfg, static_cast<u32>(num_players));
                if (in_ctw_battle && ctw_state.active_target_territory < bridge::CTW_NUM_TERRITORIES) {
                    bridge::ctw_apply_battle_bonuses(ctw_state, ctw_state.active_target_territory, world);
                }
                overlays.set_territory_owner(world.state().territory_owner);
                stamp_world_decals(overlays, world.state().buildings, world.state().resource_nodes);
                reveal_initial_capital(overlays, p0_x, p0_z);
                sim_bridge.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
                camera_init(cam, p0_x, p0_z, 0.42f, 68.0f);
                camera_snap(cam, &sampler);
                last_vfx_tick = ~0ull;
                last_decal_bldg_count = world.state().buildings.active_count;
                crater_seq = 1u;
                last_p0_age = world.state().players[0].current_age;
                last_player0_age = last_p0_age;
                toast.show("NEW SKIRMISH LAUNCHED!", Vec4{0.40f, 0.95f, 0.55f, 1.0f}, 2.6f);
            }
        };
        auto restart_match = [&]() { launch_configured_match(true); };

        CameraInput cam_in{};
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                quit = true;
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                mouse_x = ev.motion.x;
                mouse_y = ev.motion.y;
                if (mmb_panning) {
                    const float pan_scale = std::max(0.25f, cam.dist * 0.0022f);
                    const float sy = std::sin(cam.yaw), cy = std::cos(cam.yaw);
                    cam.target_x = std::clamp(cam.target_x - (ev.motion.xrel * cy - ev.motion.yrel * sy) * pan_scale, 0.0f, 4095.99f);
                    cam.target_z = std::clamp(cam.target_z - (ev.motion.xrel * sy + ev.motion.yrel * cy) * pan_scale, 0.0f, 4095.99f);
                }
                if (dragging_minimap) {
                    float mm_wx = 0.0f, mm_wz = 0.0f;
                    if (minimap_pick(mouse_x, mouse_y, minimap_rect, &mm_wx, &mm_wz)) {
                        cam.target_x = mm_wx;
                        cam.target_z = mm_wz;
                    }
                }
            } else if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
                cam_in.zoom_steps += ev.wheel.y;
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                const float mx = ev.button.x;
                const float my = ev.button.y;

                // Phase E: Modal overlay click handling when match is over
                if (sim_bridge.front().match_over != 0u) {
                    if (ev.button.button == SDL_BUTTON_MIDDLE) {
                    mmb_panning = true;
                } else if (ev.button.button == SDL_BUTTON_LEFT) {
                        if (pt_in_rect(mx, my, play_btn_x, play_btn_y, play_btn_w, play_btn_h)) {
                            if (in_ctw_battle) {
                                in_ctw_battle = false;
                                ctw_modal_open = true;
                            } else {
                                restart_match();
                            }
                        } else if (pt_in_rect(mx, my, setup_btn_x, setup_btn_y, setup_btn_w, setup_btn_h)) {
                            restart_match();
                            lobby_modal_open = true;
                        } else if (pt_in_rect(mx, my, quit_btn_x, quit_btn_y, quit_btn_w, quit_btn_h)) {
                            quit = true;
                        }
                    }
                    continue;
                }

                const SDL_Keymod mods = SDL_GetModState();
                const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;

                if (tech_modal_open) {
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        if (!HudRenderer::hit_test(mx, my, tmod_x, tmod_y, tmod_w, tmod_h) ||
                            HudRenderer::hit_test(mx, my, tmod_x + tmod_w - 34.0f, tmod_y + 8.0f, 26.0f, 24.0f)) {
                            tech_modal_open = false;
                        } else {
                            const float col_w = (tmod_w - 40.0f) / 4.0f;
                            const float row_h = 70.0f;
                            auto try_click_tech = [&](u8 tid) {
                                const TechSpec& ts = get_tech_spec(tid);
                                const u64 pmask = sim_bridge.front().player_tech_mask[0];
                                const bool already = ((pmask & (1ull << tid)) != 0ull);
                                const bool can_do = !already &&
                                    ((pmask & ts.prereq_mask) == ts.prereq_mask) &&
                                    (sim_bridge.front().player_age[0] >= ts.min_age) &&
                                    econ_can_afford(world.state().players[0], ts.cost);
                                if (can_do && hud.issue_research_tech(world, 0u, tid).is_ok()) {
                                    char tmsg[96]{};
                                    std::snprintf(tmsg, sizeof(tmsg), "RESEARCHED %s!", tech_display_name(tid));
                                    toast.show(tmsg, Vec4{0.40f, 0.95f, 0.55f, 1.0f}, 2.8f);
                                } else if (already) {
                                    toast.show("ALREADY RESEARCHED", Vec4{0.55f, 0.85f, 1.0f, 1.0f}, 1.8f);
                                } else {
                                    toast.show("TECH LOCKED OR INSUFFICIENT RESOURCES", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.0f);
                                }
                            };
                            for (u32 tr = 0u; tr < 4u; ++tr) {
                                for (u32 tier = 0u; tier < 4u; ++tier) {
                                    const float cx = tmod_x + 16.0f + static_cast<float>(tr) * (col_w + 4.0f);
                                    const float cy = tmod_y + 76.0f + static_cast<float>(tier) * (row_h + 7.0f);
                                    if (HudRenderer::hit_test(mx, my, cx, cy, col_w - 6.0f, row_h)) {
                                        try_click_tech(static_cast<u8>(tr * 4u + tier));
                                    }
                                }
                                // Row 5: Age VIII Future Techs (16..19)
                                const float fx = tmod_x + 16.0f + static_cast<float>(tr) * (col_w + 4.0f);
                                const float fy = tmod_y + 412.0f;
                                if (HudRenderer::hit_test(mx, my, fx, fy, col_w - 6.0f, row_h)) {
                                    try_click_tech(static_cast<u8>(16u + tr));
                                }
                                // Row 6: Building Internal Economic Upgrades (20..23)
                                const float by_int = tmod_y + 506.0f;
                                if (HudRenderer::hit_test(mx, my, fx, by_int, col_w - 6.0f, row_h)) {
                                    try_click_tech(static_cast<u8>(20u + tr));
                                }
                            }
                        }
                    } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                        tech_modal_open = false;
                    }
                    continue;
                }

                if (diplo_modal_open) {
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        if (!HudRenderer::hit_test(mx, my, dmod_x, dmod_y, dmod_w, dmod_h) ||
                            HudRenderer::hit_test(mx, my, dmod_x + dmod_w - 34.0f, dmod_y + 8.0f, 26.0f, 24.0f)) {
                            diplo_modal_open = false;
                        } else {
                            for (u32 p = 1u; p < static_cast<u32>(active_players) && p < MAX_PLAYERS; ++p) {
                                const float ry = dmod_y + 60.0f + static_cast<float>(p) * 52.0f;
                                const float btn_y = ry + 4.0f;
                                const float btn_h = 26.0f;
                                const float x_ally  = dmod_x + 412.0f;
                                const float x_peace = dmod_x + 474.0f;
                                const float x_war   = dmod_x + 542.0f;
                                const float x_trib  = dmod_x + 604.0f;
                                auto emit_diplo_sfx = [&]() {
                                    bridge::SimEvent dev{};
                                    dev.tick = world.state().current_tick;
                                    dev.pos[0] = cam.x; dev.pos[1] = 10.0f; dev.pos[2] = cam.z;
                                    dev.type = bridge::SimEventType::DiplomacyChanged;
                                    sim_bridge.emit_event(dev);
                                };
                                if (HudRenderer::hit_test(mx, my, x_ally, btn_y, 56.0f, btn_h)) {
                                    if (hud.issue_diplomacy_set(world, 0u, static_cast<u8>(p), DiplomacyStatus::Alliance).is_ok()) {
                                        emit_diplo_sfx();
                                        char dm[64]{};
                                        std::snprintf(dm, sizeof(dm), "ALLIANCE FORMED WITH P%u!", p + 1u);
                                        toast.show(dm, Vec4{0.42f, 0.96f, 0.56f, 1.0f}, 2.2f);
                                    }
                                } else if (HudRenderer::hit_test(mx, my, x_peace, btn_y, 62.0f, btn_h)) {
                                    if (hud.issue_diplomacy_set(world, 0u, static_cast<u8>(p), DiplomacyStatus::Peace).is_ok()) {
                                        emit_diplo_sfx();
                                        char dm[64]{};
                                        std::snprintf(dm, sizeof(dm), "PEACE TREATY SIGNED WITH P%u!", p + 1u);
                                        toast.show(dm, Vec4{0.55f, 0.88f, 1.0f, 1.0f}, 2.2f);
                                    }
                                } else if (HudRenderer::hit_test(mx, my, x_war, btn_y, 56.0f, btn_h)) {
                                    if (hud.issue_diplomacy_set(world, 0u, static_cast<u8>(p), DiplomacyStatus::War).is_ok()) {
                                        emit_diplo_sfx();
                                        char dm[64]{};
                                        std::snprintf(dm, sizeof(dm), "DECLARED WAR ON P%u!", p + 1u);
                                        toast.show(dm, Vec4{1.0f, 0.36f, 0.28f, 1.0f}, 2.4f);
                                    }
                                } else if (HudRenderer::hit_test(mx, my, x_trib, btn_y, 118.0f, btn_h)) {
                                    if (hud.issue_send_tribute(world, 0u, static_cast<u8>(p), ResourceType::Wealth).is_ok()) {
                                        emit_diplo_sfx();
                                        char dm[64]{};
                                        std::snprintf(dm, sizeof(dm), "SENT 100 WEALTH TRIBUTE TO P%u!", p + 1u);
                                        toast.show(dm, Vec4{0.98f, 0.86f, 0.32f, 1.0f}, 2.2f);
                                    } else {
                                        toast.show("NEED 100 WEALTH TO SEND TRIBUTE", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.0f);
                                    }
                                }
                            }
                        }
                    } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                        diplo_modal_open = false;
                    }
                    continue;
                }

                if (senate_modal_open) {
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        if (!HudRenderer::hit_test(mx, my, smod_x, smod_y, smod_w, smod_h) ||
                            HudRenderer::hit_test(mx, my, smod_x + smod_w - 34.0f, smod_y + 8.0f, 26.0f, 24.0f)) {
                            senate_modal_open = false;
                        } else if (HudRenderer::hit_test(mx, my, smod_x + smod_w - 180.0f, smod_y + smod_h - 44.0f, 160.0f, 28.0f)) {
                            senate_modal_open = false;
                            hud.start_build_mode(BuildingType::Senate);
                            toast.show("PLACE SENATE [LMB]", Vec4{0.96f, 0.84f, 0.36f, 1.0f}, 2.0f);
                        } else {
                            static const GovernmentType K_GOV_PAIRS[3][2] = {
                                { GovernmentType::Despotism, GovernmentType::Republic   },
                                { GovernmentType::Monarchy,  GovernmentType::Democracy  },
                                { GovernmentType::Socialism, GovernmentType::Capitalism },
                            };
                            static const char* K_GOV_LABELS[7] = {
                                "NONE", "DESPOTISM", "REPUBLIC", "MONARCHY", "DEMOCRACY", "SOCIALISM", "CAPITALISM"
                            };
                            const float col_w = (smod_w - 52.0f) * 0.5f;
                            const float row_h = 74.0f;
                            for (u32 era = 0u; era < 3u; ++era) {
                                for (u32 side = 0u; side < 2u; ++side) {
                                    const float gx = smod_x + 18.0f + static_cast<float>(side) * (col_w + 16.0f);
                                    const float gy = smod_y + 74.0f + static_cast<float>(era) * (row_h + 10.0f);
                                    if (HudRenderer::hit_test(mx, my, gx, gy, col_w, row_h)) {
                                        const GovernmentType gov = K_GOV_PAIRS[era][side];
                                        if (hud.issue_choose_government(world, 0u, gov).is_ok()) {
                                            char gm[80]{};
                                            std::snprintf(gm, sizeof(gm), "GOVERNMENT ENACTED: %s (+PATRIOT)",
                                                          K_GOV_LABELS[static_cast<u8>(gov)]);
                                            toast.show(gm, Vec4{0.98f, 0.86f, 0.34f, 1.0f}, 2.6f);
                                        }
                                    }
                                }
                            }
                        }
                    } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                        senate_modal_open = false;
                    }
                    continue;
                }

                if (main_menu_open) {
                    const float mw = 430.0f, mh = 438.0f;
                    const float mx0 = (static_cast<float>(win_w) - mw) * 0.5f;
                    const float my0 = (static_cast<float>(win_h) - mh) * 0.5f;
                    const float bx = mx0 + 48.0f, bw = mw - 96.0f, bh = 40.0f;
                    if (HudRenderer::hit_test(mx, my, bx, my0 + 102.0f, bw, bh)) {
                        main_menu_open = false; ctw_modal_open = true;
                    } else if (HudRenderer::hit_test(mx, my, bx, my0 + 150.0f, bw, bh)) {
                        main_menu_open = false; in_ctw_battle = false;
                        toast.show("RISE OF NATIONS 2026 - MATCH STARTED", Vec4{0.96f, 0.84f, 0.42f, 1.0f});
                    } else if (HudRenderer::hit_test(mx, my, bx, my0 + 198.0f, bw, bh)) {
                        main_menu_open = false; in_ctw_battle = false; lobby_modal_open = true;
                    } else if (HudRenderer::hit_test(mx, my, bx, my0 + 246.0f, bw, bh)) {
                        main_menu_open = false; saveload_modal_open = true;
                    } else if (HudRenderer::hit_test(mx, my, bx, my0 + 294.0f, bw, bh)) {
                        main_menu_open = false; settings_modal_open = true;
                    } else if (HudRenderer::hit_test(mx, my, bx, my0 + 342.0f, bw, bh)) {
                        quit = true;
                    }
                    continue;
                }
                if (ctw_modal_open) {
                    const float cw = 840.0f, ch = 560.0f;
                    const float cx0 = (static_cast<float>(win_w) - cw) * 0.5f;
                    const float cy0 = (static_cast<float>(win_h) - ch) * 0.5f;
                    if (ev.button.button == SDL_BUTTON_RIGHT ||
                        HudRenderer::hit_test(mx, my, cx0 + cw - 34.0f, cy0 + 10.0f, 24.0f, 24.0f)) {
                        ctw_modal_open = false; main_menu_open = true;
                        continue;
                    }
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        const float map_x = cx0 + 20.0f, map_y = cy0 + 62.0f, map_w = cw - 40.0f, map_h = 336.0f;
                        for (u8 ti = 0u; ti < bridge::CTW_NUM_TERRITORIES; ++ti) {
                            const auto& ts = bridge::ctw_territory_spec(ti);
                            const float nx = map_x + ts.map_x * map_w;
                            const float ny = map_y + ts.map_y * map_h;
                            if (HudRenderer::hit_test(mx, my, nx - 52.0f, ny - 18.0f, 104.0f, 36.0f)) {
                                ctw_selected_terr = ti;
                            }
                        }
                        if (ctw_state.turn_number == 1u && ctw_state.battles_won == 0u && ctw_state.battles_lost == 0u) {
                            if (HudRenderer::hit_test(mx, my, cx0 + 20.0f, cy0 + ch - 46.0f, 150.0f, 30.0f)) {
                                bridge::ctw_init(ctw_state, static_cast<u8>((ctw_state.player_nation + 1u) % bridge::CTW_NUM_TERRITORIES));
                                ctw_selected_terr = 0xFFu;
                            }
                        }
                        if (HudRenderer::hit_test(mx, my, cx0 + 180.0f, cy0 + ch - 46.0f, 110.0f, 30.0f)) {
                            if (bridge::ctw_save_atomic(ctw_state, "ctw_campaign.dat").is_ok())
                                toast.show("CAMPAIGN SAVED (ctw_campaign.dat)", ui_theme::EMERALD, 2.2f);
                        } else if (HudRenderer::hit_test(mx, my, cx0 + 298.0f, cy0 + ch - 46.0f, 110.0f, 30.0f)) {
                            if (bridge::ctw_load_atomic(ctw_state, "ctw_campaign.dat").is_ok())
                                toast.show("CAMPAIGN LOADED!", ui_theme::CYAN, 2.2f);
                            else
                                toast.show("NO SAVED CAMPAIGN FOUND", ui_theme::CRIMSON, 2.2f);
                        } else if (HudRenderer::hit_test(mx, my, cx0 + 416.0f, cy0 + ch - 46.0f, 120.0f, 30.0f)) {
                            bridge::ctw_init(ctw_state, ctw_state.player_nation, ctw_state.rng_state + 17ull);
                            ctw_selected_terr = 0xFFu;
                            toast.show("NEW CAMPAIGN STARTED", ui_theme::ACCENT, 2.0f);
                        } else if (ctw_selected_terr < bridge::CTW_NUM_TERRITORIES &&
                                   HudRenderer::hit_test(mx, my, map_x + map_w - 310.0f, map_y + map_h + 18.0f, 96.0f, 28.0f)) {
                            if (bridge::ctw_spy_sabotage(ctw_state, ctw_selected_terr)) {
                                toast.show("SPY SABOTAGE: ENEMY GARRISON WEAKENED!", ui_theme::AMBER, 2.5f);
                            } else {
                                toast.show("CANNOT SABOTAGE (ENEMY STRENGTH MUST BE > 1)", ui_theme::CRIMSON, 2.2f);
                            }
                        } else if (ctw_selected_terr < bridge::CTW_NUM_TERRITORIES &&
                                   HudRenderer::hit_test(mx, my, map_x + map_w - 208.0f, map_y + map_h + 18.0f, 100.0f, 28.0f)) {
                            if (bridge::ctw_strategic_nuke(ctw_state, ctw_selected_terr)) {
                                toast.show("STRATEGIC NUKE LAUNCHED! GARRISON DECIMATED", ui_theme::CRIMSON, 3.0f);
                            } else {
                                toast.show("NUKE LOCKED (REQ TURN >= 4, NO COOLDOWN, ENEMY)", ui_theme::CRIMSON, 2.2f);
                            }
                        } else if (HudRenderer::hit_test(mx, my, map_x + map_w - 102.0f, map_y + map_h + 18.0f, 92.0f, 28.0f)) {
                            ctw_raze_mode = !ctw_raze_mode;
                            toast.show(ctw_raze_mode ? "CONQUEST MODE: RAZE TERRITORY" : "CONQUEST MODE: ANNEX TERRITORY", ui_theme::ACCENT, 2.0f);
                        } else if (HudRenderer::hit_test(mx, my, cx0 + cw - 230.0f, cy0 + ch - 48.0f, 210.0f, 34.0f)) {
                            if (ctw_selected_terr < bridge::CTW_NUM_TERRITORIES && bridge::ctw_can_invade(ctw_state, ctw_selected_terr)) {
                                ctw_state.active_target_territory = ctw_selected_terr;
                                bridge::ctw_prepare_battle_config(ctw_state, ctw_selected_terr, lobby_cfg);
                                in_ctw_battle = true;
                                launch_configured_match(false);
                                char inv_msg[80]{};
                                std::snprintf(inv_msg, sizeof(inv_msg), "INVADING %s!", bridge::ctw_territory_spec(ctw_selected_terr).name);
                                toast.show(inv_msg, ui_theme::ACCENT, 3.2f);
                            } else {
                                toast.show("SELECT AN ADJACENT ENEMY TERRITORY TO INVADE", ui_theme::CRIMSON, 2.2f);
                            }
                        }
                    }
                    continue;
                }
                if (wonders_modal_open) {
                    const float ww = 760.0f, wh = 530.0f;
                    const float wx0 = (static_cast<float>(win_w) - ww) * 0.5f;
                    const float wy0 = (static_cast<float>(win_h) - wh) * 0.5f;
                    if (ev.button.button == SDL_BUTTON_RIGHT ||
                        HudRenderer::hit_test(mx, my, wx0 + ww - 34.0f, wy0 + 10.0f, 24.0f, 24.0f)) {
                        wonders_modal_open = false;
                        continue;
                    }
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        const auto& sn = sim_bridge.front();
                        const float col_w = (ww - 48.0f) * 0.5f;
                        const float row_h = 60.0f;
                        for (u32 wi = 1u; wi <= NUM_WONDER_TYPES; ++wi) {
                            const u32 idx0 = wi - 1u;
                            const u32 col = idx0 % 2u;
                            const u32 row = idx0 / 2u;
                            const float bx = wx0 + 18.0f + static_cast<float>(col) * (col_w + 12.0f);
                            const float by = wy0 + 60.0f + static_cast<float>(row) * (row_h + 6.0f);
                            if (HudRenderer::hit_test(mx, my, bx, by, col_w, row_h)) {
                                const auto wt = static_cast<WonderType>(wi);
                                const auto& ws = get_wonder_spec(wt);
                                const bool taken = (sn.wonder_owner[wi] != 0xFFu);
                                const bool age_ok = (sn.player_age[0] >= ws.min_age);
                                if (!taken && age_ok) {
                                    hud.start_wonder_build_mode(wt);
                                    wonders_modal_open = false;
                                    char wmsg[80]{};
                                    std::snprintf(wmsg, sizeof(wmsg), "PLACE %s (+%u WP) [LMB]", ws.name, static_cast<unsigned>(ws.wonder_points));
                                    toast.show(wmsg, ui_theme::ACCENT, 3.0f);
                                } else if (taken) {
                                    toast.show("WONDER ALREADY CLAIMED", ui_theme::CRIMSON, 2.0f);
                                } else {
                                    char lmsg[64]{};
                                    std::snprintf(lmsg, sizeof(lmsg), "REQUIRES AGE %u", static_cast<unsigned>(ws.min_age + 1u));
                                    toast.show(lmsg, ui_theme::CRIMSON, 2.0f);
                                }
                                break;
                            }
                        }
                    }
                    continue;
                }
                if (pause_menu_open) {
                    const float pw = 360.0f, ph = 370.0f;
                    const float px0 = (static_cast<float>(win_w) - pw) * 0.5f;
                    const float py0 = (static_cast<float>(win_h) - ph) * 0.5f;
                    const float bx = px0 + 40.0f, bw = pw - 80.0f, bh = 38.0f;
                    if (HudRenderer::hit_test(mx, my, bx, py0 + 74.0f, bw, bh)) {
                        pause_menu_open = false;
                    } else if (HudRenderer::hit_test(mx, my, bx, py0 + 120.0f, bw, bh)) {
                        pause_menu_open = false; saveload_modal_open = true;
                    } else if (HudRenderer::hit_test(mx, my, bx, py0 + 166.0f, bw, bh)) {
                        pause_menu_open = false; settings_modal_open = true;
                    } else if (HudRenderer::hit_test(mx, my, bx, py0 + 212.0f, bw, bh)) {
                        pause_menu_open = false; lobby_modal_open = true;
                    } else if (HudRenderer::hit_test(mx, my, bx, py0 + 258.0f, bw, bh)) {
                        pause_menu_open = false; main_menu_open = true;
                    } else if (HudRenderer::hit_test(mx, my, bx, py0 + 304.0f, bw, bh)) {
                        quit = true;
                    }
                    continue;
                }
        if (settings_modal_open) {
                    const float sw = 480.0f, sh = 340.0f;
                    const float sx0 = (static_cast<float>(win_w) - sw) * 0.5f;
                    const float sy0 = (static_cast<float>(win_h) - sh) * 0.5f;
                    const float vx = sx0 + 230.0f;
                    if (HudRenderer::hit_test(mx, my, sx0 + sw - 36.0f, sy0 + 10.0f, 26.0f, 24.0f) ||
                        HudRenderer::hit_test(mx, my, sx0 + 150.0f, sy0 + sh - 50.0f, 180.0f, 34.0f)) {
                        settings_modal_open = false;
                    } else if (HudRenderer::hit_test(mx, my, vx, sy0 + 70.0f, 36.0f, 26.0f)) {
                        setting_master_vol = std::max(0.0f, setting_master_vol - 0.1f);
                        sfx_mixer.set_volumes(setting_master_vol, setting_sfx_vol, setting_music_vol);
                    } else if (HudRenderer::hit_test(mx, my, vx + 140.0f, sy0 + 70.0f, 36.0f, 26.0f)) {
                        setting_master_vol = std::min(1.0f, setting_master_vol + 0.1f);
                        sfx_mixer.set_volumes(setting_master_vol, setting_sfx_vol, setting_music_vol);
                    } else if (HudRenderer::hit_test(mx, my, vx, sy0 + 114.0f, 36.0f, 26.0f)) {
                        setting_music_vol = std::max(0.0f, setting_music_vol - 0.1f);
                        sfx_mixer.set_volumes(setting_master_vol, setting_sfx_vol, setting_music_vol);
                    } else if (HudRenderer::hit_test(mx, my, vx + 140.0f, sy0 + 114.0f, 36.0f, 26.0f)) {
                        setting_music_vol = std::min(1.0f, setting_music_vol + 0.1f);
                        sfx_mixer.set_volumes(setting_master_vol, setting_sfx_vol, setting_music_vol);
                    } else if (HudRenderer::hit_test(mx, my, vx, sy0 + 158.0f, 36.0f, 26.0f)) {
                        setting_sfx_vol = std::max(0.0f, setting_sfx_vol - 0.1f);
                        sfx_mixer.set_volumes(setting_master_vol, setting_sfx_vol, setting_music_vol);
                    } else if (HudRenderer::hit_test(mx, my, vx + 140.0f, sy0 + 158.0f, 36.0f, 26.0f)) {
                        setting_sfx_vol = std::min(1.0f, setting_sfx_vol + 0.1f);
                        sfx_mixer.set_volumes(setting_master_vol, setting_sfx_vol, setting_music_vol);
                    } else if (HudRenderer::hit_test(mx, my, vx, sy0 + 202.0f, 176.0f, 26.0f)) {
                        setting_edge_scroll = !setting_edge_scroll;
                    } else if (HudRenderer::hit_test(mx, my, vx, sy0 + 246.0f, 176.0f, 26.0f)) {
                        setting_cam_speed = (setting_cam_speed >= 1.5f) ? 0.75f : (setting_cam_speed + 0.25f);
                    }
                    continue;
                }
                if (saveload_modal_open) {
                    const float sw = 520.0f, sh = 380.0f;
                    const float sx0 = (static_cast<float>(win_w) - sw) * 0.5f;
                    const float sy0 = (static_cast<float>(win_h) - sh) * 0.5f;
                    if (HudRenderer::hit_test(mx, my, sx0 + sw - 36.0f, sy0 + 10.0f, 26.0f, 24.0f) ||
                        HudRenderer::hit_test(mx, my, sx0 + 170.0f, sy0 + sh - 46.0f, 180.0f, 32.0f)) {
                        saveload_modal_open = false;
                    } else {
                        for (u32 si = 0u; si < 6u; ++si) {
                            const float ry = sy0 + 66.0f + static_cast<float>(si) * 42.0f;
                            if (HudRenderer::hit_test(mx, my, sx0 + 300.0f, ry, 92.0f, 28.0f)) {
                                if (bridge::save_match_atomic(world, K_SAVE_SLOTS[si], engine_mem.match).is_ok()) {
                                    toast.show("MATCH SAVED TO SLOT", Vec4{0.48f, 0.94f, 0.62f, 1.0f});
                                }
                            } else if (HudRenderer::hit_test(mx, my, sx0 + 402.0f, ry, 92.0f, 28.0f)) {
                                if (bridge::load_match_atomic(world, K_SAVE_SLOTS[si], engine_mem.match).is_ok()) {
                                    sim_bridge.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
                                    saveload_modal_open = false;
                                    toast.show("MATCH LOADED FROM SLOT", Vec4{0.48f, 0.94f, 0.62f, 1.0f});
                                }
                            }
                        }
                    }
                    continue;
                }
                if (lobby_modal_open) {
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        if (!HudRenderer::hit_test(mx, my, lmod_x, lmod_y, lmod_w, lmod_h) ||
                            HudRenderer::hit_test(mx, my, lmod_x + lmod_w - 34.0f, lmod_y + 8.0f, 26.0f, 24.0f)) {
                            lobby_modal_open = false;
                        } else {
                            const float vx = lmod_x + 190.0f;
                            // Row 0: Map Seed & Map Type
                            if (HudRenderer::hit_test(mx, my, vx, lmod_y + 56.0f, 36.0f, 26.0f)) {
                                if (lobby_cfg.map_seed > 1ull) lobby_cfg.map_seed--;
                            } else if (HudRenderer::hit_test(mx, my, vx + 150.0f, lmod_y + 56.0f, 36.0f, 26.0f)) {
                                lobby_cfg.map_seed++;
                            } else if (HudRenderer::hit_test(mx, my, vx + 196.0f, lmod_y + 56.0f, 190.0f, 26.0f)) {
                                lobby_cfg.map_type = static_cast<u8>((lobby_cfg.map_type + 1u) % 4u);
                            }
                            // Row 1: Player Count (2..4)
                            for (u32 pc = 2u; pc <= 4u; ++pc) {
                                const float px = vx + static_cast<float>(pc - 2u) * 70.0f;
                                if (HudRenderer::hit_test(mx, my, px, lmod_y + 96.0f, 62.0f, 26.0f)) {
                                    lobby_cfg.player_count = static_cast<u8>(pc);
                                }
                            }
                            // Row 2: 12 Nations (2 rows x 6 cols)
                            for (u32 ni = 0u; ni < static_cast<u32>(K_NUM_NATIONS); ++ni) {
                                const float nx = vx + static_cast<float>(ni % 6u) * 66.0f;
                                const float ny = lmod_y + 134.0f + static_cast<float>(ni / 6u) * 30.0f;
                                if (HudRenderer::hit_test(mx, my, nx, ny, 60.0f, 24.0f)) {
                                    lobby_cfg.player_nation = static_cast<u8>(ni);
                                }
                            }
                            // Row 3: AI Difficulty (Easy/Moderate/Tough/Tougher)
                            for (u32 di = 0u; di < 4u; ++di) {
                                const float dx = vx + static_cast<float>(di) * 98.0f;
                                if (HudRenderer::hit_test(mx, my, dx, lmod_y + 242.0f, 92.0f, 26.0f)) {
                                    lobby_cfg.ai_difficulty = static_cast<u8>(di);
                                }
                            }
                            // Row 4: Starting Age (I..VIII)
                            if (HudRenderer::hit_test(mx, my, vx, lmod_y + 282.0f, 40.0f, 26.0f)) {
                                lobby_cfg.starting_age = (lobby_cfg.starting_age > 0u) ? static_cast<u8>(lobby_cfg.starting_age - 1u) : 7u;
                            } else if (HudRenderer::hit_test(mx, my, vx + 220.0f, lmod_y + 282.0f, 40.0f, 26.0f)) {
                                lobby_cfg.starting_age = static_cast<u8>((lobby_cfg.starting_age + 1u) % 8u);
                            }
                            // Row 5: Victory Rules
                            for (u32 vi = 0u; vi < 3u; ++vi) {
                                const float vrx = vx + static_cast<float>(vi) * 130.0f;
                                if (HudRenderer::hit_test(mx, my, vrx, lmod_y + 322.0f, 124.0f, 26.0f)) {
                                    lobby_cfg.victory_rules = static_cast<u8>(vi);
                                }
                            }
                            // Launch New Match button
                            if (HudRenderer::hit_test(mx, my, lmod_x + 170.0f, lmod_y + lmod_h - 54.0f, 260.0f, 38.0f)) {
                                launch_configured_match(false);
                            }
                        }
                    } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                        lobby_modal_open = false;
                    }
                    continue;
                }

                if (my <= TOP_BAR_H) {
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        if (pt_in_rect(mx, my, wnd_btn_x, wnd_btn_y, wnd_btn_w, wnd_btn_h)) {
                            wonders_modal_open = !wonders_modal_open;
                            if (wonders_modal_open) { tech_modal_open = false; diplo_modal_open = false; senate_modal_open = false; lobby_modal_open = false; }
                        } else if (pt_in_rect(mx, my, senate_btn_x, senate_btn_y, senate_btn_w, senate_btn_h)) {
                            senate_modal_open = !senate_modal_open;
                            if (senate_modal_open) { tech_modal_open = false; diplo_modal_open = false; lobby_modal_open = false; }
                        } else if (pt_in_rect(mx, my, diplo_btn_x, diplo_btn_y, diplo_btn_w, diplo_btn_h)) {
                            diplo_modal_open = !diplo_modal_open;
                            if (diplo_modal_open) { tech_modal_open = false; senate_modal_open = false; lobby_modal_open = false; }
                        } else if (pt_in_rect(mx, my, tech_btn_x, tech_btn_y, tech_btn_w, tech_btn_h)) {
                            tech_modal_open = !tech_modal_open;
                            if (tech_modal_open) { diplo_modal_open = false; senate_modal_open = false; lobby_modal_open = false; }
                        } else if (pt_in_rect(mx, my, age_btn_x, age_btn_y, age_btn_w, age_btn_h)) {
                            execute_command_action(bridge::CommandCardAction::AdvanceAge, exec_ctx);
                        } else if (pt_in_rect(mx, my, menu_btn_x, menu_btn_y, menu_btn_w, menu_btn_h)) {
                            pause_menu_open = !pause_menu_open;
                        }
                    }
                    continue;
                }

                // Bottom-Center Tactical Bar click handling (Control Groups [1..9] & Formation pills)
                {
                    const float tbar_w = 436.0f;
                    const float tbar_x = (static_cast<float>(win_w) - tbar_w) * 0.5f;
                    const float tbar_y = static_cast<float>(win_h) - 62.0f - 8.0f - 28.0f;
                    if (ev.button.button == SDL_BUTTON_LEFT && pt_in_rect(mx, my, tbar_x, tbar_y, tbar_w, 24.0f)) {
                        bool handled_tbar = false;
                        float gx_pill = tbar_x;
                        for (u32 grp = 1u; grp <= 9u; ++grp) {
                            if (hud.control_group_size(grp) == 0u) continue;
                            if (pt_in_rect(mx, my, gx_pill, tbar_y, 44.0f, 22.0f)) {
                                (void)hud.recall_control_group(grp, sim_bridge.front());
                                float cx_g = 0.0f, cz_g = 0.0f;
                                if (hud.control_group_centroid(grp, sim_bridge.front(), cx_g, cz_g)) {
                                    cam.target_x = cx_g;
                                    cam.target_z = cz_g;
                                }
                                handled_tbar = true;
                                break;
                            }
                            gx_pill += 48.0f;
                        }
                        if (!handled_tbar && hud.selection().count > 1u) {
                            static constexpr FormationType K_FORMS[4] = {
                                FormationType::Line, FormationType::Wedge, FormationType::Box, FormationType::Column
                            };
                            const float fstart_x = tbar_x + tbar_w - 4.0f * 46.0f;
                            for (u32 fi = 0u; fi < 4u; ++fi) {
                                if (pt_in_rect(mx, my, fstart_x + static_cast<float>(fi) * 46.0f, tbar_y, 42.0f, 22.0f)) {
                                    current_formation = K_FORMS[fi];
                                    handled_tbar = true;
                                    break;
                                }
                            }
                        }
                        if (handled_tbar) continue;
                    }
                }

                if (pt_in_rect(mx, my, card_x, card_y, CARD_W, CARD_H)) {
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        const float pad = 6.0f;
                        const float hdr_h = 18.0f;
                        const float cell_w = (CARD_W - pad * 5.0f) / 4.0f;
                        const float cell_h = (CARD_H - hdr_h - pad * 4.0f) / 3.0f;
                        for (u32 idx = 0u; idx < bridge::HUD_COMMAND_CARD_SLOTS; ++idx) {
                            const u32 col = idx % 4u;
                            const u32 row = idx / 4u;
                            const float bx = card_x + pad + static_cast<float>(col) * (cell_w + pad);
                            const float by = card_y + hdr_h + pad + static_cast<float>(row) * (cell_h + pad);
                            if (HudRenderer::hit_test(mx, my, bx, by, cell_w, cell_h)) {
                                execute_command_action(cmd_slots[idx].action, exec_ctx);
                                break;
                            }
                        }
                    }
                    continue;
                }

                float mm_wx = 0.0f, mm_wz = 0.0f;
                // Click-to-Jump Tactical Alert Feed (above minimap)
                if (ev.button.button == SDL_BUTTON_LEFT && alert_feed.count > 0u) {
                    bool alert_hit = false;
                    for (u32 ai = 0u; ai < alert_feed.count; ++ai) {
                        const float ax = 8.0f;
                        const float ay = minimap_rect.y - 34.0f - static_cast<float>(ai) * 28.0f;
                        if (HudRenderer::hit_test(mx, my, ax, ay, 256.0f, 24.0f)) {
                            camera_init(cam, alert_feed.items[ai].world_x, alert_feed.items[ai].world_z, cam.yaw, cam.dist);
                            alert_hit = true;
                            break;
                        }
                    }
                    if (alert_hit) continue;
                }

                if (minimap_pick(mx, my, minimap_rect, &mm_wx, &mm_wz)) {
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        dragging_minimap = true;
                        cam.target_x = mm_wx;
                        cam.target_z = mm_wz;
                    } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                        if (hud.has_pending_build() || hud.is_nuke_mode()) {
                            hud.cancel_all_modes();
                        } else if (hud.issue_right_click_order(world, sim_bridge.front(), mm_wx, mm_wz, 0u, shift_held) > 0u) {
                            order_marker = OrderMarker{ mm_wx, mm_wz, 0.9f, shift_held };
                            bridge::SimEvent ack{};
                            ack.tick = world.state().current_tick;
                            ack.pos[0] = mm_wx;
                            ack.pos[1] = sampler.height_m(mm_wx, mm_wz) + 1.0f;
                            ack.pos[2] = mm_wz;
                            ack.type = bridge::SimEventType::OrderAck;
                            sim_bridge.emit_event(ack);
                        }
                    }
                    continue;
                }

                if (ev.button.button == SDL_BUTTON_LEFT) {
                    if (hud.has_pending_build()) {
                        float wx = cam.x, wz = cam.z;
                        if (raycast_terrain(last_inv_vp, camera_eye(cam, &sampler), sampler, mx, my, win_w, win_h, wx, wz)) {
                            if (sampler.height_m(wx, wz) >= 0.5f) {
                                (void)hud.issue_build(world, 0u, hud.pending_build(), wx, wz, hud.pending_wonder());
                                if (!shift_held) hud.cancel_build_mode();
                            }
                        }
                    } else if (hud.is_nuke_mode()) {
                        float wx = cam.x, wz = cam.z;
                        if (raycast_terrain(last_inv_vp, camera_eye(cam, &sampler), sampler, mx, my, win_w, win_h, wx, wz)) {
                            if (hud.issue_launch_nuke(world, 0u, wx, wz).is_ok()) {
                                toast.show("NUCLEAR LAUNCH DETECTED!", Vec4{1.0f, 0.30f, 0.22f, 1.0f}, 3.5f);
                            }
                            hud.cancel_nuke_mode();
                        }
                    } else if (hud.is_rally_mode()) {
                        float wx = cam.x, wz = cam.z;
                        if (raycast_terrain(last_inv_vp, camera_eye(cam, &sampler), sampler, mx, my, win_w, win_h, wx, wz)) {
                            if (hud.issue_set_rally_point(world, 0u, wx, wz).is_ok()) {
                                order_marker = OrderMarker{ wx, wz, 1.1f, false };
                                toast.show("RALLY POINT UPDATED!", Vec4{0.35f, 0.92f, 1.0f, 1.0f}, 1.8f);
                            }
                            hud.cancel_rally_mode();
                        }
                    } else if (hud.is_attack_move_mode()) {
                        float wx = cam.x, wz = cam.z;
                        if (raycast_terrain(last_inv_vp, camera_eye(cam, &sampler), sampler, mx, my, win_w, win_h, wx, wz)) {
                            if (hud.issue_right_click_order(world, sim_bridge.front(), wx, wz, 0u, true) > 0u) {
                                order_marker = OrderMarker{ wx, wz, 1.0f, true };
                                toast.show("ATTACK-MOVE ORDERED!", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 1.6f);
                            }
                            hud.cancel_attack_move_mode();
                        }
                    } else {
                        lmb_down = true;
                        drag_start_x = mx;
                        drag_start_y = my;
                    }
                } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                    if (hud.has_pending_build() || hud.is_nuke_mode() || hud.is_rally_mode() || hud.is_attack_move_mode()) {
                        hud.cancel_all_modes();
                    } else if (diplo_modal_open || senate_modal_open || lobby_modal_open) {
                        diplo_modal_open = false;
                        senate_modal_open = false;
                        lobby_modal_open = false;
                    } else {
                        float wx = cam.x, wz = cam.z;
                        const Vec3 eye_now = camera_eye(cam, &sampler);
                        if (raycast_terrain(last_inv_vp, eye_now, sampler, mx, my, win_w, win_h, wx, wz)) {
                            rmb_drag_active = true;
                            rmb_drag_wx = wx;
                            rmb_drag_wz = wz;
                        }
                    }
                }
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_RIGHT) {
                if (rmb_drag_active) {
                    rmb_drag_active = false;
                    const SDL_Keymod mods = SDL_GetModState();
                    const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;
                    float wx = rmb_drag_wx, wz = rmb_drag_wz;
                    const Vec3 eye_now = camera_eye(cam, &sampler);
                    (void)raycast_terrain(last_inv_vp, eye_now, sampler, ev.button.x, ev.button.y, win_w, win_h, wx, wz);
                    const float ddx = wx - rmb_drag_wx;
                    const float ddz = wz - rmb_drag_wz;
                    u32 issued = 0u;
                    if (ddx * ddx + ddz * ddz >= 36.0f && hud.selection().count > 1u) {
                        issued = hud.issue_formation_move(world, rmb_drag_wx, rmb_drag_wz, wx, wz, current_formation, 0u, shift_held);
                    } else {
                        issued = hud.issue_right_click_order(world, sim_bridge.front(), wx, wz, 0u, shift_held);
                    }
                    if (issued > 0u) {
                        order_marker = OrderMarker{ wx, wz, 0.9f, shift_held };
                        bridge::SimEvent ack{};
                        ack.tick = world.state().current_tick;
                        ack.pos[0] = wx;
                        ack.pos[1] = sampler.height_m(wx, wz) + 1.0f;
                        ack.pos[2] = wz;
                        ack.type = bridge::SimEventType::OrderAck;
                        sim_bridge.emit_event(ack);
                    }
                }
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_MIDDLE) {
                mmb_panning = false;
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) {
                if (dragging_minimap) {
                    dragging_minimap = false;
                } else if (lmb_down) {
                    lmb_down = false;
                    const SDL_Keymod mods = SDL_GetModState();
                    const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;
                    const float dx = ev.button.x - drag_start_x;
                    const float dy = ev.button.y - drag_start_y;
                    const Vec3 eye_now = camera_eye(cam, &sampler);
                    if (dx * dx + dy * dy >= 64.0f) {
                        float wx0 = 0.0f, wz0 = 0.0f, wx1 = 0.0f, wz1 = 0.0f;
                        if (raycast_terrain(last_inv_vp, eye_now, sampler, drag_start_x, drag_start_y, win_w, win_h, wx0, wz0) &&
                            raycast_terrain(last_inv_vp, eye_now, sampler, ev.button.x, ev.button.y, win_w, win_h, wx1, wz1)) {
                            (void)hud.box_select(sim_bridge.front(),
                                                 std::min(wx0, wx1), std::min(wz0, wz1),
                                                 std::max(wx0, wx1), std::max(wz0, wz1), 0u);
                        }
                    } else {
                        float wx = cam.x, wz = cam.z;
                        if (raycast_terrain(last_inv_vp, eye_now, sampler, ev.button.x, ev.button.y, win_w, win_h, wx, wz)) {
                            if (hud.select_at_world(sim_bridge.front(), wx, wz, 16.0f, 0u, shift_held) &&
                                ev.button.clicks >= 2 && hud.selection().count > 0u) {
                                const EntityHandle h0 = hud.selection().handles[0];
                                const u32 d0 = world.entities().resolve_dense(h0);
                                if (d0 != INVALID_DENSE_IDX) {
                                    const u16 a0 = world.entities().archetype_id[d0];
                                    const u32 cnt = hud.select_same_type_in_radius(sim_bridge.front(), wx, wz, 140.0f, 0u, a0);
                                    if (cnt > 1u) {
                                        char dbuf[48]{};
                                        std::snprintf(dbuf, sizeof(dbuf), "SELECTED %u MATCHING UNITS", cnt);
                                        toast.show(dbuf, Vec4{0.42f, 0.92f, 1.0f, 1.0f}, 1.5f);
                                    }
                                }
                            }
                        }
                    }
                }
            } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                if (sim_bridge.front().match_over != 0u) {
                    if (ev.key.scancode == SDL_SCANCODE_R) restart_match();
                    else if (ev.key.scancode == SDL_SCANCODE_ESCAPE) quit = true;
                    continue;
                }

                const SDL_Keymod mods = SDL_GetModState();
                const bool ctrl_held  = (mods & SDL_KMOD_CTRL) != 0;
                const bool shift_held = (mods & SDL_KMOD_SHIFT) != 0;

                if (senate_modal_open && ev.key.scancode >= SDL_SCANCODE_1 && ev.key.scancode <= SDL_SCANCODE_6) {
                    const u8 gov_id = static_cast<u8>((ev.key.scancode - SDL_SCANCODE_1) + 1);
                    if (hud.issue_choose_government(world, 0u, static_cast<GovernmentType>(gov_id)).is_ok()) {
                        toast.show("SENATE GOVERNMENT ENACTED!", Vec4{0.98f, 0.86f, 0.34f, 1.0f}, 2.4f);
                    }
                    continue;
                }

                if (ev.key.scancode >= SDL_SCANCODE_1 && ev.key.scancode <= SDL_SCANCODE_9) {
                    const u32 grp = static_cast<u32>(ev.key.scancode - SDL_SCANCODE_1) + 1u;
                    if (ctrl_held) {
                        hud.assign_control_group(grp);
                    } else {
                        (void)hud.recall_control_group(grp, sim_bridge.front());
                        const double tap_dt = static_cast<double>(now - last_group_tap_t) / static_cast<double>(perf_freq);
                        if (last_group_tap_idx == grp && tap_dt < 0.35) {
                            float gx = 0.0f, gz = 0.0f;
                            if (hud.control_group_centroid(grp, sim_bridge.front(), gx, gz)) {
                                cam.target_x = gx;
                                cam.target_z = gz;
                            }
                        }
                        last_group_tap_t = now;
                        last_group_tap_idx = grp;
                    }
                    continue;
                }

                // Context-sensitive Command Card hotkey dispatch (never steals plain WASD camera pan or modals)
                if (!tech_modal_open && !diplo_modal_open && !senate_modal_open && !lobby_modal_open && !ctrl_held &&
                    ev.key.scancode != SDL_SCANCODE_TAB && ev.key.scancode != SDL_SCANCODE_F2 &&
                    ev.key.scancode != SDL_SCANCODE_F4 && ev.key.scancode != SDL_SCANCODE_F10) {
                    bool handled_ctx = false;
                    for (u32 idx = 0u; idx < bridge::HUD_COMMAND_CARD_SLOTS; ++idx) {
                        if (cmd_slots[idx].action != bridge::CommandCardAction::None &&
                            match_slot_scancode(ev.key.scancode, shift_held, cmd_slots[idx].hotkey)) {
                            execute_command_action(cmd_slots[idx].action, exec_ctx);
                            handled_ctx = true;
                            break;
                        }
                    }
                    if (handled_ctx) continue;
                }

                switch (ev.key.scancode) {
                    case SDL_SCANCODE_TAB:
                        if (!tech_modal_open &&
                            hud.primary_selection_context(sim_bridge.front(), 0u) == bridge::SelectionContext::Citizen) {
                            hud.toggle_citizen_build_page();
                            toast.show(hud.citizen_build_page() == 0u ? "CITIZEN PAGE 1: ECONOMY / CIVIC" : "CITIZEN PAGE 2: MILITARY",
                                       Vec4{0.45f, 0.92f, 1.0f, 1.0f}, 1.4f);
                        } else if (hud.selection().count > 1u && !tech_modal_open) {
                            const u16 sub = hud.cycle_subgroup(sim_bridge.front());
                            char sbuf[48]{};
                            std::snprintf(sbuf, sizeof(sbuf), "SUBGROUP FOCUS: TYPE #%u [TAB]", static_cast<unsigned>(sub));
                            toast.show(sbuf, Vec4{0.45f, 0.92f, 1.0f, 1.0f}, 1.4f);
                        } else {
                            tech_modal_open = !tech_modal_open;
                            if (tech_modal_open) { diplo_modal_open = false; senate_modal_open = false; lobby_modal_open = false; }
                        }
                        break;
                    case SDL_SCANCODE_F2:
                        diplo_modal_open = !diplo_modal_open;
                        if (diplo_modal_open) { tech_modal_open = false; senate_modal_open = false; lobby_modal_open = false; }
                        break;
                    case SDL_SCANCODE_F3:
                        tech_modal_open = !tech_modal_open;
                        if (tech_modal_open) { diplo_modal_open = false; senate_modal_open = false; lobby_modal_open = false; }
                        break;
                    case SDL_SCANCODE_F4:
                        if (shift_held) {
                            hud.start_build_mode(BuildingType::Senate);
                            toast.show("BUILD SENATE [SHIFT+F4] - UNLOCKS 6 GOVERNMENTS + PATRIOT", Vec4{0.96f, 0.84f, 0.36f, 1.0f}, 2.2f);
                        } else {
                            senate_modal_open = !senate_modal_open;
                            if (senate_modal_open) { tech_modal_open = false; diplo_modal_open = false; lobby_modal_open = false; }
                        }
                        break;
                    case SDL_SCANCODE_F11:
                        hud.start_build_mode(BuildingType::Wonder);
                        toast.show("BUILD NATIONAL WONDER [F11] - WONDER VICTORY", Vec4{1.0f, 0.88f, 0.30f, 1.0f}, 2.4f);
                        break;
                    case SDL_SCANCODE_F6:
                        hud.start_build_mode(BuildingType::Dock);
                        toast.show("BUILD DOCK [F6] - NAVAL WARSHIPS & SUBMARINES", Vec4{0.40f, 0.85f, 1.0f, 1.0f}, 2.2f);
                        break;
                    case SDL_SCANCODE_F7:
                        if (hud.issue_general_ability(world, 0u, 1u).is_ok())
                            toast.show("GENERAL ENTRENCH! (-30% DMG TAKEN)", Vec4{0.95f, 0.85f, 0.35f, 1.0f}, 2.2f);
                        break;
                    case SDL_SCANCODE_F8:
                        if (hud.issue_general_ability(world, 0u, 2u).is_ok())
                            toast.show("GENERAL AMBUSH! (CLOAK ACTIVATED)", Vec4{0.68f, 0.56f, 1.0f, 1.0f}, 2.2f);
                        break;
                    case SDL_SCANCODE_F10:
                        lobby_modal_open = !lobby_modal_open;
                        if (lobby_modal_open) { tech_modal_open = false; diplo_modal_open = false; senate_modal_open = false; wonders_modal_open = false; }
                        break;
                    case SDL_SCANCODE_F12:
                        wonders_modal_open = !wonders_modal_open;
                        if (wonders_modal_open) { tech_modal_open = false; diplo_modal_open = false; senate_modal_open = false; lobby_modal_open = false; }
                        break;
                    case SDL_SCANCODE_BACKSPACE: {
                        const auto& sn = sim_bridge.front();
                        if (sn.player_under_attack_tick[0] > 0u) {
                            cam.x = static_cast<float>(sn.player_under_attack_x[0]);
                            cam.z = static_cast<float>(sn.player_under_attack_z[0]);
                            toast.show("JUMPED TO UNDER-ATTACK ALERT", Vec4{1.0f, 0.35f, 0.25f, 1.0f}, 1.6f);
                        }
                        break;
                    }
                    case SDL_SCANCODE_ESCAPE:
                        if (pause_menu_open || settings_modal_open || saveload_modal_open) {
                            pause_menu_open = false; settings_modal_open = false; saveload_modal_open = false;
                        } else if (tech_modal_open || diplo_modal_open || senate_modal_open || lobby_modal_open || wonders_modal_open || ctw_modal_open) {
                            wonders_modal_open = false; ctw_modal_open = false;
                            tech_modal_open = false;
                            diplo_modal_open = false;
                            senate_modal_open = false;
                            lobby_modal_open = false;
                        }
                        else if (hud.has_pending_build() || hud.is_nuke_mode() || hud.is_rally_mode() || hud.is_attack_move_mode()) hud.cancel_all_modes();
                        else if (!main_menu_open) pause_menu_open = true;
                        else quit = true;
                        break;
                    case SDL_SCANCODE_HOME:  camera_init(cam, p0_x, p0_z, cam.yaw, cam.dist); break;
                    case SDL_SCANCODE_H:
                        if (shift_held) {
                            if (hud.issue_set_stance(world, 0u, StanceType::HoldGround) > 0u)
                                toast.show("STANCE: HOLD GROUND [SHIFT+H]", Vec4{0.96f, 0.84f, 0.32f, 1.0f}, 1.8f);
                        } else {
                            fog_enabled = !fog_enabled;
                        }
                        break;
                    case SDL_SCANCODE_V:
                        if (shift_held) {
                            current_formation = static_cast<FormationType>((static_cast<u8>(current_formation) + 1u) % 4u);
                            static const char* K_FMT_NAMES[4] = { "LINE", "WEDGE", "BOX", "COLUMN" };
                            char fbuf[48]{};
                            std::snprintf(fbuf, sizeof(fbuf), "FORMATION: %s [HOLD RMB DRAG]", K_FMT_NAMES[static_cast<u8>(current_formation)]);
                            toast.show(fbuf, Vec4{0.95f, 0.85f, 0.36f, 1.0f}, 1.8f);
                        } else {
                            territory_enabled = !territory_enabled;
                        }
                        break;
                    case SDL_SCANCODE_B:
                        if (shift_held) {
                            if (hud.issue_town_alarm(world, 0u, 2u).is_ok()) {
                                const bool ringing = (sim_bridge.front().player_town_alarm[0] == 0u);
                                bridge::SimEvent aev{};
                                aev.tick = world.state().current_tick;
                                aev.pos[0] = cam.x; aev.pos[1] = 10.0f; aev.pos[2] = cam.z;
                                aev.type = bridge::SimEventType::TownAlarm;
                                aev.player_id = 0u;
                                aev.magnitude = ringing ? 1.5f : 0.8f;
                                sim_bridge.emit_event(aev);
                                toast.show(ringing ? "TOWN ALARM BELL! CITIZENS GARRISONING" : "ALL CLEAR! CITIZENS RETURNING TO WORK",
                                           ringing ? Vec4{1.0f, 0.40f, 0.25f, 1.0f} : Vec4{0.42f, 0.95f, 0.50f, 1.0f}, 2.4f);
                            }
                        } else {
                            hud.start_build_mode(BuildingType::Barracks);
                        }
                        break;
                    case SDL_SCANCODE_F:
                        if (shift_held) {
                            if (hud.issue_set_stance(world, 0u, StanceType::HoldFire) > 0u)
                                toast.show("STANCE: HOLD FIRE [SHIFT+F]", Vec4{0.70f, 0.85f, 1.0f, 1.0f}, 1.8f);
                        } else {
                            hud.start_build_mode(BuildingType::Farm);
                        }
                        break;
                    case SDL_SCANCODE_L:     hud.start_build_mode(BuildingType::LumberCamp); break;
                    case SDL_SCANCODE_M:     hud.start_build_mode(BuildingType::Mine); break;
                    case SDL_SCANCODE_U:     hud.start_build_mode(BuildingType::University); break;
                    case SDL_SCANCODE_C:     hud.start_build_mode(BuildingType::CityCenter); break;
                    case SDL_SCANCODE_X:     hud.start_build_mode(BuildingType::MissileSilo); break;
                    case SDL_SCANCODE_K:     (void)hud.issue_train(world, 0u, ARCHETYPE_CITIZEN); break;
                    case SDL_SCANCODE_T:     (void)hud.issue_train(world, 0u, 0u); break;
                    case SDL_SCANCODE_Y:     (void)hud.issue_train(world, 0u, 2u); break;
                    case SDL_SCANCODE_J:
                        if (hud.issue_train(world, 0u, ARCHETYPE_SUPPLY_WAGON).is_ok()) {
                            toast.show("TRAINING SUPPLY WAGON (48M ANTI-ATTRITION + HEAL)", Vec4{0.35f, 0.92f, 1.0f, 1.0f}, 2.4f);
                        } else {
                            toast.show("NEED 20 FD 60 TM 20 MT + BARRACKS/CITY FOR SUPPLY WAGON", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.4f);
                        }
                        break;
                    case SDL_SCANCODE_O:     hud.start_build_mode(BuildingType::Fort); break;
                    case SDL_SCANCODE_P:     hud.start_build_mode(BuildingType::Market); break;
                    case SDL_SCANCODE_I:
                        if (hud.issue_train(world, 0u, 1u).is_ok()) {
                            toast.show("TRAINING CAVALRY / ARMOR", Vec4{0.96f, 0.84f, 0.35f, 1.0f}, 2.0f);
                        } else {
                            toast.show("NEED 50 FD 20 TM 20 MT + BARRACKS FOR CAVALRY", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.2f);
                        }
                        break;
                    case SDL_SCANCODE_SPACE:
                        paused = !paused;
                        toast.show(paused ? "GAME PAUSED [SPACE TO RESUME]" : "GAME RESUMED",
                                   Vec4{0.96f, 0.86f, 0.36f, 1.0f}, 1.8f);
                        break;
                    case SDL_SCANCODE_PERIOD: {
                        // Select next idle friendly Citizen and snap camera to them
                        const auto& es = world.entities();
                        const u32 n_e = es.active_count;
                        for (u32 step = 0u; step < n_e; ++step) {
                            const u32 d = (idle_cit_cursor + step) % n_e;
                            if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
                            if (es.player_id[d] != 0u || es.archetype_id[d] != ARCHETYPE_CITIZEN) continue;
                            idle_cit_cursor = (d + 1u) % n_e;
                            hud.selection().clear();
                            hud.selection().add(es.handle[d]);
                            cam.x = bridge::fx32_to_f32(es.curr_pos[d].x);
                            cam.z = bridge::fx32_to_f32(es.curr_pos[d].z);
                            toast.show("CITIZEN SELECTED", Vec4{0.45f, 0.95f, 0.55f, 1.0f}, 1.4f);
                            break;
                        }
                        break;
                    }
                    case SDL_SCANCODE_COMMA: {
                        // Select all friendly mobile military units
                        hud.selection().clear();
                        const auto& es = world.entities();
                        u32 sel_n = 0u;
                        for (u32 d = 0u; d < es.active_count; ++d) {
                            if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
                            if (es.player_id[d] != 0u) continue;
                            const u16 a = es.archetype_id[d];
                            if (a >= 100u || a == ARCHETYPE_CITIZEN || a == ARCHETYPE_CARAVAN) continue;
                            if (hud.selection().add(es.handle[d])) sel_n++;
                        }
                        char mbuf[64]{};
                        std::snprintf(mbuf, sizeof(mbuf), "SELECTED ALL MILITARY (%u UNITS)", sel_n);
                        toast.show(mbuf, Vec4{0.40f, 0.92f, 1.0f, 1.0f}, 1.8f);
                        break;
                    }
                    case SDL_SCANCODE_G:
                        if (shift_held) {
                            if (hud.issue_set_stance(world, 0u, StanceType::Defensive) > 0u)
                                toast.show("STANCE: DEFENSIVE [SHIFT+G]", Vec4{0.45f, 0.90f, 1.0f, 1.0f}, 1.8f);
                        } else {
                            execute_command_action(bridge::CommandCardAction::AdvanceAge, exec_ctx);
                        }
                        break;
                    case SDL_SCANCODE_N:     hud.start_nuke_mode(); break;
                    case SDL_SCANCODE_Z: {
                        if (shift_held) {
                            if (hud.issue_set_stance(world, 0u, StanceType::Raze) > 0u)
                                toast.show("STANCE: RAZE BUILDINGS [SHIFT+Z]", Vec4{1.0f, 0.42f, 0.24f, 1.0f}, 1.8f);
                        } else {
                            const u32 moved = hud.issue_toggle_garrison(world, 0u);
                            if (moved > 0u) {
                                toast.show("GARRISON UPDATED!", Vec4{0.40f, 0.90f, 1.0f, 1.0f}, 2.0f);
                            }
                        }
                        break;
                    }
                    case SDL_SCANCODE_Q:
                        if (hud.issue_train(world, 0u, ARCHETYPE_GENERAL).is_ok()) {
                            toast.show("TRAINING GENERAL [Q] (38M AURA + FORCED MARCH)", Vec4{1.0f, 0.86f, 0.28f, 1.0f}, 2.4f);
                        } else {
                            toast.show("NEED 60 FD 80 WL + FORT/BARRACKS/CITY FOR GENERAL", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.4f);
                        }
                        break;
                    case SDL_SCANCODE_E:
                        if (shift_held) {
                            if (hud.issue_set_stance(world, 0u, StanceType::Aggressive) > 0u)
                                toast.show("STANCE: AGGRESSIVE [SHIFT+E]", Vec4{1.0f, 0.35f, 0.28f, 1.0f}, 1.8f);
                        } else {
                            if (hud.issue_forced_march(world, 0u).is_ok()) {
                                toast.show("FORCED MARCH ACTIVATED (+35% SPEED, 8S)", Vec4{1.0f, 0.86f, 0.30f, 1.0f}, 2.2f);
                            } else {
                                toast.show("NEED LIVING GENERAL WITH 40 CRAFT FOR FORCED MARCH", Vec4{1.0f, 0.45f, 0.30f, 1.0f}, 2.2f);
                            }
                        }
                        break;
                    case SDL_SCANCODE_R:
                        if (shift_held) {
                            if (hud.issue_set_stance(world, 0u, StanceType::Raid) > 0u)
                                toast.show("STANCE: RAID ECONOMY [SHIFT+R]", Vec4{1.0f, 0.72f, 0.25f, 1.0f}, 1.8f);
                        } else {
                            const u32 guarded = hud.issue_guard_vip(world, 0u);
                            if (guarded > 0u) {
                                toast.show("ESCORTING VIP (GENERAL/CARAVAN/SUPPLY) [R]", Vec4{0.42f, 0.96f, 0.65f, 1.0f}, 2.0f);
                            } else {
                                toast.show("SELECT UNITS TO GUARD FRIENDLY VIP [R]", Vec4{0.92f, 0.78f, 0.35f, 1.0f}, 2.0f);
                            }
                        }
                        break;
                    case SDL_SCANCODE_LEFTBRACKET:
                    case SDL_SCANCODE_RIGHTBRACKET: {
                        static const char* K_COMM[4] = { "FOOD", "TIMBER", "METAL", "OIL" };
                        if (shift_held) {
                            market_commodity = (market_commodity + 1u) & 3u;
                            char mb[64]{};
                            std::snprintf(mb, sizeof(mb), "MARKET COMMODITY: %s (PRICE %d WL)",
                                          K_COMM[market_commodity], world.state().players[0].market_price[market_commodity]);
                            toast.show(mb, Vec4{0.98f, 0.84f, 0.30f, 1.0f}, 1.8f);
                        } else {
                            const bool is_buy = (ev.key.scancode == SDL_SCANCODE_RIGHTBRACKET);
                            const i32 price_before = world.state().players[0].market_price[market_commodity];
                            (void)hud.issue_market_trade(world, 0u, static_cast<ResourceType>(market_commodity), is_buy);
                            char mb[80]{};
                            std::snprintf(mb, sizeof(mb), "MARKET %s 100 %s @ %d WL  [SHIFT+[/] CYCLE]",
                                          is_buy ? "BUY" : "SELL", K_COMM[market_commodity],
                                          is_buy ? price_before : (price_before * 80) / 100);
                            toast.show(mb, is_buy ? Vec4{0.45f, 0.95f, 0.55f, 1.0f} : Vec4{1.0f, 0.84f, 0.30f, 1.0f}, 2.0f);
                        }
                        break;
                    }
                    case SDL_SCANCODE_F5:
                        if (bridge::save_match_atomic(world, "quicksave.dn26", engine_mem.match).is_ok()) {
                            RON_LOG_INFO("Saved match to quicksave.dn26");
                            toast.show("SAVED TO QUICKSAVE.DN26", Vec4{0.40f, 0.95f, 0.55f, 1.0f});
                        }
                        break;
                    case SDL_SCANCODE_F9:
                        if (bridge::load_match_atomic(world, "quicksave.dn26", engine_mem.match).is_ok()) {
                            RON_LOG_INFO("Loaded match from quicksave.dn26");
                            toast.show("LOADED QUICKSAVE.DN26", Vec4{0.45f, 0.85f, 1.0f, 1.0f});
                        }
                        break;
                    default: break;
                }
            }
        }

        const bool any_modal_open = main_menu_open || pause_menu_open || settings_modal_open || saveload_modal_open || tech_modal_open || diplo_modal_open || senate_modal_open || lobby_modal_open || wonders_modal_open || ctw_modal_open;
        const bool* keys = SDL_GetKeyboardState(nullptr);
        if (!any_modal_open) {
            if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP])    cam_in.pan_z += 1.0f;
            if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN])  cam_in.pan_z -= 1.0f;
            if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) cam_in.pan_x += 1.0f;
            if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT])  cam_in.pan_x -= 1.0f;
        }
        if (keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT]) {
            if (keys[SDL_SCANCODE_Q]) cam_in.rotate -= 1.0f;
            if (keys[SDL_SCANCODE_E]) cam_in.rotate += 1.0f;
        }
        if (!lmb_down && !dragging_minimap && !mmb_panning) {
            constexpr float EDGE_PX = 10.0f;
            if (mouse_x > 0.0f && mouse_x < EDGE_PX) cam_in.pan_x -= 0.85f;
            else if (mouse_x > static_cast<float>(win_w) - EDGE_PX && mouse_x < static_cast<float>(win_w)) cam_in.pan_x += 0.85f;
            if (mouse_y > 0.0f && mouse_y < EDGE_PX) cam_in.pan_z += 0.85f;
            else if (mouse_y > static_cast<float>(win_h) - EDGE_PX && mouse_y < static_cast<float>(win_h)) cam_in.pan_z -= 0.85f;
        }

        camera_update(cam, cam_in, static_cast<float>(frame_dt), &sampler);

        // 5. Fixed 20 Hz Simulation Tick Loop
        const bridge::StepResult step_res = step_acc.advance(frame_dt);
        const u32 sim_steps = step_res.steps;
        if (main_menu_open) {
            cam.yaw += static_cast<float>(frame_dt) * 0.085f;
        }
        sfx_mixer.set_music_age(sim_bridge.front().player_age[0]);
        if (!paused && !main_menu_open && !pause_menu_open && sim_steps > 0u && sim_bridge.front().match_over == 0u) {
            CombatTickStats cstats{};
            WarfareTickStats wstats{};
            u32 ruins_claimed_batch = 0u;
            for (u32 st = 0u; st < sim_steps; ++st) {
                for (int pid = 1; pid < active_players; ++pid) {
                    (void)ai_step_3tier_readonly(
                        world.state(), static_cast<u8>(pid),
                        world.state().current_tick, world.command_bus());
                }
                step_unit_weapons_tick(world.state().projectiles, world.entities(), world.spatial_grid(), cstats,
                                       &world.state().strategic, world.state().players, world.game_db(), &world.state().battlefield);
                const CityCaptureResult cap_res = step_city_capture_and_garrison_tick(
                    world.state().buildings, world.entities(), world.state().projectiles,
                    world.spatial_grid(), world.state().current_tick, cstats);
                if (cap_res.captured_count > 0u) {
                    if (cap_res.last_new_owner == 0u) {
                        toast.show("CITY CAPTURED! TERRITORY EXPANDED!", Vec4{0.35f, 1.0f, 0.45f, 1.0f}, 3.5f);
                    } else if (cap_res.last_old_owner == 0u) {
                        toast.show("CITY LOST TO ENEMY FORCES!", Vec4{1.0f, 0.28f, 0.22f, 1.0f}, 3.5f);
                    }
                }
                step_modern_warfare_tick(world.entities(), world.state().projectiles, world.spatial_grid(), world.state().current_tick, wstats);
                world.step_tick(job_sys);
                step_unit_separation_tick(world.entities(), world.spatial_grid(), world.state().buildings);

                if ((world.state().current_tick % 20u) == 0u) {
                    (void)apply_hostile_territory_attrition(world.entities(), world.state().territory_owner, world.state().players, &world.state().buildings, &world.state().battlefield);
                    (void)step_supply_wagon_resupply_tick(world.entities());
                    const CaravanTickResult ctr = step_trade_caravans_tick(
                        world.entities(), world.state().buildings, world.state().players, world.state().techs);
                    if (ctr.spawned > 0u) {
                        toast.show("TRADE CARAVAN DEPLOYED (+WEALTH & FOOD PER TRIP)", Vec4{0.98f, 0.84f, 0.30f, 1.0f}, 2.8f);
                    }
                    (void)step_citizen_auto_gather_tick(world.entities(), world.state().resource_nodes);
                    ruins_claimed_batch += step_resource_nodes_tick(world.state().resource_nodes, world.entities(), world.state().players);
                    fow_update_tick(world.state().fow, world.entities(), world.state().buildings);
                    strategic_evaluate_victory(world.state().strategic, world.entities(), world.state().buildings, world.state().players);
                }
                if (!record_replay_path.empty() && (world.state().current_tick % 100u) == 0u) {
                    replay_checkpoints.emplace_back(world.state().current_tick, world.compute_state_hash());
                }
            }

            if (ruins_claimed_batch > 0u) {
                toast.show("ANCIENT RUINS CLAIMED! +150 KNOW +150 WLTH", Vec4{0.98f, 0.85f, 0.25f, 1.0f}, 3.2f);
            }

            for (u32 ei = 0u; ei < cstats.event_count; ++ei) {
                const CombatEventRecord& ce = cstats.events[ei];
                const float ex = bridge::fx32_to_f32(ce.pos.x);
                const float ey = bridge::fx32_to_f32(ce.pos.y);
                const float ez = bridge::fx32_to_f32(ce.pos.z);
                const float ground_y = sampler.height_m(ex, ez);

                bridge::SimEvent sev{};
                sev.tick = world.state().current_tick;
                sev.pos[0] = ex;
                sev.pos[1] = ground_y + ey + 1.0f;
                sev.pos[2] = ez;
                sev.magnitude = std::clamp(static_cast<float>(ce.magnitude_m) * 0.25f, 0.75f, 6.0f);
                sev.player_id = ce.player_id;
                if (ce.kind == 0u) {
                    sev.type = bridge::SimEventType::WeaponFired;
                } else if (ce.kind == 2u) {
                    sev.type = bridge::SimEventType::Explosion;
                    const float radius = std::clamp(static_cast<float>(ce.magnitude_m), 4.0f, 45.0f);
                    const float depth  = std::clamp(radius * 0.12f, 0.4f, 4.5f);
                    (void)overlays.craters().enqueue(CraterSplat{
                        ex, ez, radius, depth, 0.85f, 1.35f, crater_seq++, 0u });
                    bridge::SimEvent cev = sev;
                    cev.type = bridge::SimEventType::CraterCreated;
                    sim_bridge.emit_event(cev);
                } else {
                    sev.type = bridge::SimEventType::HitImpact;
                }
                sim_bridge.emit_event(sev);
            }

            sim_bridge.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
            overlays.set_territory_owner(sim_bridge.front().territory_owner);
            sfx_mixer.consume_events(sim_bridge.front().events, cam.x, cam.z);
        }

        if (audio_stream && SDL_GetAudioStreamQueued(audio_stream) < 4096 * 2 * static_cast<int>(sizeof(float))) {
            float pcm[1024 * 2]{};
            sfx_mixer.mix_stereo_f32(pcm, 1024u, 48000u);
            SDL_PutAudioStreamData(audio_stream, pcm, sizeof(pcm));
        }

        const bridge::RenderSnapshot& snap = sim_bridge.front();
        if (snap.player_age[0] > last_player0_age) {
            last_player0_age = snap.player_age[0];
            char age_msg[96]{};
            std::snprintf(age_msg, sizeof(age_msg), "AGE ADVANCED: %s!", get_age_spec(last_player0_age).name);
            toast.show(age_msg, Vec4{1.0f, 0.88f, 0.30f, 1.0f}, 4.0f);
        }
        const float alpha = step_res.alpha;

        if (fog_enabled) {
            overlays.fog().begin_frame();
            for (u32 i = 0u; i < snap.entity_count; ++i) {
                const u32 owner = snap.entities[i].owner();
                if (owner == 0u) {
                    const u32 arch = snap.entities[i].model();
                    const float vis_r = (arch == 100u) ? 260.0f : ((arch >= 100u) ? 180.0f : 145.0f);
                    overlays.fog().reveal_circle(snap.entities[i].pos_curr[0], snap.entities[i].pos_curr[2], vis_r);
                }
            }
            overlays.fog().commit();
        }
        overlays.set_flags(territory_enabled, fog_enabled, true);
        overlays.update(static_cast<float>(frame_dt), time_sec);

        // 6. Render Frame (Gate 13 Lighting/Shadows + Gate 14 Particles/Bloom/ACES)
        u8* ring_ptr = frame_ring.begin_frame();
        auto* uniforms = reinterpret_cast<FrameUniforms*>(ring_ptr);
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Mat4 view = camera_view(cam, &sampler);
        const Mat4 proj = camera_proj(aspect);
        const Mat4 view_proj = mat4_mul(proj, view);
        last_vp = view_proj;
        mat4_inverse(view_proj, last_inv_vp);
        const Vec3 eye = camera_eye(cam, &sampler);

        if (world.state().buildings.active_count != last_decal_bldg_count) {
            stamp_world_decals(overlays, world.state().buildings, world.state().resource_nodes);
            last_decal_bldg_count = world.state().buildings.active_count;
        }
        {
            const auto wt = static_cast<WeatherType>(snap.weather_type);
            const bool is_night = (snap.day_phase >= 2u);
            Vec3 sky_amb{0.26f, 0.44f, 0.72f};
            float amb_str = 0.44f;
            Vec3 sun_col{1.62f, 1.38f, 1.00f};
            if (wt == WeatherType::Rainstorm) {
                // Soften rain overcast so Day + Rain keeps crisp unit/building readability
                sky_amb = Vec3{0.34f, 0.46f, 0.62f};
                amb_str = 0.50f;
                sun_col = Vec3{1.38f, 1.28f, 1.12f};
            } else if (wt == WeatherType::Blizzard) {
                sky_amb = Vec3{0.44f, 0.54f, 0.68f};
                amb_str = 0.52f;
                sun_col = Vec3{1.32f, 1.36f, 1.44f};
            } else if (wt == WeatherType::Fog) {
                sky_amb = Vec3{0.38f, 0.44f, 0.50f};
                amb_str = 0.48f;
                sun_col = Vec3{1.36f, 1.26f, 1.06f};
            }
            if (is_night) {
                sky_amb = Vec3{0.18f, 0.26f, 0.46f};
                amb_str = 0.36f;
                sun_col = Vec3{0.82f, 0.88f, 1.08f};
            }
            fill_frame_uniforms(*uniforms, view, proj, eye, width, height,
                                time_sec, static_cast<float>(snap.tick), alpha,
                                sky_amb, amb_str, sun_col);
            set_sun(*uniforms, is_night ? 28.0f : 38.0f, 132.0f);
        }
        uniforms->sun_dir[3] = 1.0f;
        glBindBufferRange(GL_UNIFORM_BUFFER, BIND_UBO_FRAME, frame_ring.buffer(),
                          static_cast<GLintptr>(frame_ring.slot_offset()), sizeof(FrameUniforms));

        entity_renderer.begin_frame(static_cast<int>(frame_count));
        entity_renderer.feed().clear();
        blips.clear();
        for (u32 i = 0u; i < snap.entity_count; ++i) {
            EntityInstance inst = snap.entities[i];
            const u32 arch  = inst.model();
            const u32 owner = inst.owner();
            const u32 flg   = inst.flags();
            u32 vis_model = 4u;
            float vis_scale = 1.0f;
            const u8 owner_age = (owner < MAX_PLAYERS) ? snap.player_age[owner] : 0u;
            u8 wonder_var = 0u;
            if (arch == 113u) {
                for (u32 bi = 0u; bi < snap.building_count; ++bi) {
                    if (snap.buildings[bi].mirror_handle == snap.entity_handles[i]) {
                        const u8 wt = snap.buildings[bi].wonder_type;
                        if (wt > 0u && wt < static_cast<u8>(WonderType::Count)) {
                            wonder_var = get_wonder_spec(static_cast<WonderType>(wt)).visual_variant;
                        }
                        break;
                    }
                }
            }
            map_archetype_to_visual(arch, owner_age, vis_model, vis_scale, wonder_var);
            inst.ids   = entity_pack_ids(vis_model, owner, flg);
            inst.scale = vis_scale;
            if (arch >= 100u) {
                const float r_fp = (arch == 100u) ? 11.0f : 8.0f;
                float gy = sample_building_ground_y(sampler, inst.pos_curr[0], inst.pos_curr[2], r_fp, 1.4f);
                // Rising construction silhouette when building is still under construction
                for (u32 bi = 0u; bi < snap.building_count; ++bi) {
                    if (snap.buildings[bi].mirror_handle == snap.entity_handles[i]) {
                        if (snap.buildings[bi].completed == 0u) {
                            const float prog = std::clamp(snap.buildings[bi].progress, 0.10f, 1.0f);
                            gy -= (1.0f - prog) * 3.6f;
                            inst.scale = vis_scale * (0.72f + 0.28f * prog);
                        }
                        break;
                    }
                }
                inst.pos_prev[1] = gy;
                inst.pos_curr[1] = gy;
            } else if (arch == ARCHETYPE_FIGHTER || arch == ARCHETYPE_BOMBER || arch == ARCHETYPE_UCAV || arch == ARCHETYPE_FPV) {
                // True 3D flight altitude above terrain/ocean with smooth aerodynamic bob
                const float g_prev = std::max(0.0f, sampler.height_m(inst.pos_prev[0], inst.pos_prev[2]));
                const float g_curr = std::max(0.0f, sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]));
                const float cruise = (arch == ARCHETYPE_FPV) ? 14.0f : ((arch == ARCHETYPE_BOMBER) ? 26.0f : 21.0f);
                const float bob = std::sin(time_sec * 2.1f + static_cast<float>(i) * 0.73f) * 0.65f;
                inst.pos_prev[1] = g_prev + cruise + bob;
                inst.pos_curr[1] = g_curr + cruise + bob;
            } else if (arch == ARCHETYPE_WARSHIP || arch == ARCHETYPE_SUBMARINE || arch == ARCHETYPE_FISHING_BOAT || arch == ARCHETYPE_NAVAL_TRANSPORT) {
                // Naval buoyancy on ocean surface (submarines ride partially submerged)
                const float w_prev = std::max(0.0f, sampler.height_m(inst.pos_prev[0], inst.pos_prev[2]));
                const float w_curr = std::max(0.0f, sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]));
                const float sub_off = (arch == ARCHETYPE_SUBMARINE) ? -0.35f : 0.18f;
                const float wave = std::sin(time_sec * 1.7f + static_cast<float>(i) * 1.11f) * 0.14f;
                inst.pos_prev[1] = w_prev + sub_off + wave;
                inst.pos_curr[1] = w_curr + sub_off + wave;
            } else {
                inst.pos_prev[1] = sampler.height_m(inst.pos_prev[0], inst.pos_prev[2]);
                inst.pos_curr[1] = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]);
            }
            entity_renderer.feed().add(inst);

            if (blips.size() < 1024u) {
                bool show_blip = (owner == 0u || !fog_enabled);
                if (!show_blip) {
                    const u32 fx_c = static_cast<u32>(std::clamp(static_cast<int>(inst.pos_curr[0] * (512.0f / 4096.0f)), 0, 511));
                    const u32 fz_c = static_cast<u32>(std::clamp(static_cast<int>(inst.pos_curr[2] * (512.0f / 4096.0f)), 0, 511));
                    const u8 fv = snap.fog_vis[fz_c * 512u + fx_c];
                    show_blip = (arch >= 100u) ? (fv >= 128u) : (fv >= 255u);
                }
                if (show_blip) {
                    const Vec4 c = overlay_palette(static_cast<u8>(owner + 1u));
                    const u32 shape_a = (arch == 100u) ? 254u : 255u; // 254 = City star icon, 255 = standard circle
                    const u32 rgba = (shape_a << 24)
                                   | (static_cast<u32>(std::clamp(c.z * 255.0f, 0.0f, 255.0f)) << 16)
                                   | (static_cast<u32>(std::clamp(c.y * 255.0f, 0.0f, 255.0f)) << 8)
                                   |  static_cast<u32>(std::clamp(c.x * 255.0f, 0.0f, 255.0f));
                    const float rad = (arch == 100u) ? 6.5f : ((arch >= 100u) ? 4.0f : 2.2f);
                    blips.push_back(Blip{ inst.pos_curr[0], inst.pos_curr[2], rgba, rad });
                }
            }
        }
        // Sprint 4: Submit dying unit corpses playing full 12-frame Die fall animation
        if (sim_bridge.dying_corpse_count() > 0u) {
            bridge::DyingCorpse corpse_buf[64]{};
            const u32 cn = sim_bridge.copy_dying_corpses(corpse_buf, 64u);
            for (u32 ci = 0u; ci < cn; ++ci) {
                EntityInstance inst = corpse_buf[ci].instance;
                u32 vis_model = 4u;
                float vis_scale = 1.0f;
                const u8 owner_age = (corpse_buf[ci].player_id < MAX_PLAYERS)
                                   ? snap.player_age[corpse_buf[ci].player_id] : 0u;
                map_archetype_to_visual(corpse_buf[ci].archetype_id, owner_age, vis_model, vis_scale);
                inst.ids   = entity_pack_ids(vis_model, corpse_buf[ci].player_id & 0x0Fu, 0u);
                inst.scale = vis_scale;
                const float gy = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]);
                const float sink = std::max(0.0f, inst.anim_t - 0.75f) * 1.4f;
                inst.pos_prev[1] = gy - sink;
                inst.pos_curr[1] = gy - sink;
                entity_renderer.feed().add(inst);
            }
        }

        // Sprint 5: Render rising construction scaffolding around incomplete buildings
        {
            EntityInstance scaff_buf[64]{};
            const u32 sn = bridge::SimBridge::emit_construction_scaffolding(snap, scaff_buf, 64u);
            for (u32 si = 0u; si < sn; ++si) {
                const float gy = sample_building_ground_y(sampler, scaff_buf[si].pos_curr[0], scaff_buf[si].pos_curr[2], 8.0f, 0.8f);
                scaff_buf[si].pos_prev[1] = gy;
                scaff_buf[si].pos_curr[1] = gy;
                entity_renderer.feed().add(scaff_buf[si]);
            }
        }

        // Sprint 3: Rich 3D Resource Clusters & Cartographic Minimap Markers
        auto near_city_plaza = [&](float px, float pz) -> bool {
            for (u32 b = 0u; b < snap.building_count; ++b) {
                if (snap.buildings[b].type_id == 0u) {
                    const float dx = px - snap.buildings[b].x;
                    const float dz = pz - snap.buildings[b].z;
                    if (dx * dx + dz * dz < 28.0f * 28.0f) return true;
                }
            }
            return false;
        };
        for (u32 r = 0u; r < snap.resource_node_count; ++r) {
            const auto& rn = snap.resource_nodes[r];
            if (rn.amount == 0u) continue;
            const float wy = sampler.height_m(rn.x, rn.z);
            const u32 h0 = (r + 1u) * 2654435761u;

            auto push_prop = [&](u32 model_id, float px, float pz, float sc, float yaw) {
                EntityInstance pi{};
                const float py = sampler.height_m(px, pz);
                pi.pos_prev[0] = pi.pos_curr[0] = px;
                pi.pos_prev[1] = pi.pos_curr[1] = py;
                pi.pos_prev[2] = pi.pos_curr[2] = pz;
                pi.yaw_prev = pi.yaw_curr = yaw;
                pi.scale = sc;
                pi.hp = 1.0f;
                pi.ids = entity_pack_ids(model_id, 0u, 0u);
                entity_renderer.feed().add(pi);
            };
            if (rn.kind == 0u) {
                // TIMBER: Dense 12-16 tree harvestable grove with forest-floor undergrowth & stumps
                const u32 tree_count = 12u + (r % 5u);
                for (u32 t = 0u; t < tree_count; ++t) {
                    const u32 ht = h0 ^ (t * 2246822519u);
                    const float ang = static_cast<float>(t) * (6.28318f / static_cast<float>(tree_count))
                                    + static_cast<float>(ht & 255u) * (0.45f / 255.0f);
                    const float ring = (t < 4u) ? (3.5f + static_cast<float>((ht >> 8) & 255u) * (4.5f / 255.0f))
                                                : (9.0f + static_cast<float>((ht >> 8) & 255u) * (9.5f / 255.0f));
                    const float tx = rn.x + std::cos(ang) * ring;
                    const float tz = rn.z + std::sin(ang) * ring;
                    if (near_city_plaza(tx, tz)) continue;
                    const u32 tree_mid = ((ht >> 16) & 1u) ? 55u : 54u; // pine / oak mix
                    const float tsc = 0.78f + static_cast<float>((ht >> 20) & 255u) * (0.44f / 255.0f);
                    const float tyaw = static_cast<float>((ht >> 12) & 255u) * (6.28318f / 255.0f);
                    push_prop(tree_mid, tx, tz, tsc, tyaw);
                }
                // Forest-floor undergrowth bushes & cut-timber stumps
                for (u32 u = 0u; u < 4u; ++u) {
                    const float ang = static_cast<float>(u) * 1.5708f + 0.52f;
                    const float bx = rn.x + std::cos(ang) * (5.5f + static_cast<float>(u) * 1.6f);
                    const float bz = rn.z + std::sin(ang) * (5.5f + static_cast<float>(u) * 1.6f);
                    if (!near_city_plaza(bx, bz)) {
                        push_prop((u < 3u) ? 58u : 57u, bx, bz, (u < 3u) ? 1.05f : 0.60f, ang);
                    }
                }
            } else if (rn.kind == 1u) {
                // METAL: Multi-boulder rocky outcrop with exposed iron & copper/gold ore veins
                push_prop(61u, rn.x,         rn.z,         2.05f, 0.30f);
                push_prop(61u, rn.x - 4.2f,  rn.z + 2.8f,  1.45f, 2.15f);
                push_prop(61u, rn.x + 3.6f,  rn.z - 3.4f,  1.25f, 4.40f);
                push_prop(57u, rn.x + 5.2f,  rn.z + 2.4f,  1.65f, 1.90f);
                push_prop(57u, rn.x - 5.0f,  rn.z - 3.8f,  1.35f, 3.55f);
                push_prop(57u, rn.x + 1.0f,  rn.z + 5.4f,  1.05f, 0.85f);
                push_prop(60u, rn.x + 2.4f,  rn.z + 1.2f,  0.82f, 1.10f);
                push_prop(60u, rn.x - 2.6f,  rn.z - 1.5f,  0.68f, 3.80f);
            } else if (rn.kind == 2u) {
                // OIL: Industrial wellhead derrick + dark bubbling seep containment rocks
                push_prop(62u, rn.x,        rn.z,        1.55f, 0.0f);
                push_prop(57u, rn.x + 5.2f, rn.z + 3.4f, 0.72f, 0.6f);
                push_prop(57u, rn.x - 5.0f, rn.z + 3.8f, 0.68f, 2.2f);
                push_prop(57u, rn.x + 4.4f, rn.z - 4.5f, 0.64f, 3.9f);
                push_prop(57u, rn.x - 4.6f, rn.z - 4.2f, 0.70f, 5.1f);
            } else if (rn.kind == 3u) {
                // ANCIENT RUINS: Weathered temple relic & colonnade stone monolith pillars
                push_prop(64u, rn.x,        rn.z,        2.35f, 0.5f);
                push_prop(64u, rn.x + 5.8f, rn.z - 2.6f, 1.15f, 1.4f);
                push_prop(64u, rn.x - 5.4f, rn.z + 3.2f, 1.08f, 2.8f);
                push_prop(57u, rn.x + 3.6f, rn.z + 5.2f, 1.05f, 0.7f);
                push_prop(57u, rn.x - 4.2f, rn.z - 4.8f, 0.96f, 4.1f);
            } else if (rn.kind == 4u) {
                // RARE SILK: Mulberry grove & golden silk bales
                push_prop(56u, rn.x - 3.5f, rn.z - 2.5f, 0.92f, 0.4f);
                push_prop(58u, rn.x + 3.2f, rn.z + 2.0f, 1.35f, 1.6f);
                push_prop(58u, rn.x - 2.8f, rn.z + 3.4f, 1.20f, 3.1f);
                push_prop(60u, rn.x + 1.2f, rn.z - 1.8f, 1.15f, 0.8f);
            } else if (rn.kind == 5u) {
                // RARE SPICE: Lush aromatic spice bushes & saffron trade chests
                push_prop(58u, rn.x,        rn.z,        1.50f, 0.2f);
                push_prop(58u, rn.x + 4.0f, rn.z - 2.5f, 1.30f, 1.8f);
                push_prop(58u, rn.x - 3.8f, rn.z + 2.8f, 1.25f, 3.4f);
                push_prop(60u, rn.x + 2.2f, rn.z + 3.2f, 1.10f, 2.4f);
                push_prop(60u, rn.x - 2.5f, rn.z - 3.0f, 0.95f, 4.7f);
            } else if (rn.kind == 6u) {
                // RARE URANIUM: Crystalline mineral outcrop & fractured granite
                push_prop(63u, rn.x,        rn.z,        1.85f, 0.5f);
                push_prop(63u, rn.x + 3.6f, rn.z - 2.4f, 1.30f, 2.1f);
                push_prop(63u, rn.x - 3.2f, rn.z + 2.8f, 1.20f, 4.0f);
                push_prop(57u, rn.x + 4.8f, rn.z + 3.0f, 1.15f, 1.1f);
                push_prop(61u, rn.x - 4.4f, rn.z - 2.8f, 1.10f, 3.3f);
            } else {
                // RARE GEMS / DIAMONDS: Sparkling crystal & precious vein cluster
                push_prop(63u, rn.x,        rn.z,        1.90f, 0.9f);
                push_prop(63u, rn.x - 3.4f, rn.z - 2.2f, 1.35f, 2.6f);
                push_prop(60u, rn.x + 3.5f, rn.z + 1.8f, 1.25f, 1.4f);
                push_prop(60u, rn.x - 1.5f, rn.z + 3.6f, 1.05f, 4.2f);
                push_prop(57u, rn.x + 4.2f, rn.z - 3.2f, 1.00f, 5.0f);
            }
            (void)wy;

            if (blips.size() < 1180u) {
                bool show_rn = !fog_enabled;
                if (!show_rn) {
                    const u32 fx_c = static_cast<u32>(std::clamp(static_cast<int>(rn.x * (512.0f / 4096.0f)), 0, 511));
                    const u32 fz_c = static_cast<u32>(std::clamp(static_cast<int>(rn.z * (512.0f / 4096.0f)), 0, 511));
                    show_rn = (snap.fog_vis[fz_c * 512u + fx_c] >= 128u);
                }
                if (show_rn) {
                    u32 rgba = 0xFF40D050u;
                    float rad = 2.6f;
                    if (rn.kind == 1u) { rgba = 0xFFD8D8E8u; rad = 2.8f; }
                    else if (rn.kind == 2u) { rgba = 0xFFE88830u; rad = 2.8f; }
                    else if (rn.kind == 3u) { rgba = 0xFD30E0FFu; rad = 4.2f; } // Diamond marker
                    else if (rn.kind == 4u) { rgba = 0xFDEB8FF5u; rad = 4.6f; } // Rare Silk diamond
                    else if (rn.kind == 5u) { rgba = 0xFD38A4FFu; rad = 4.6f; } // Rare Spice diamond
                    else if (rn.kind == 6u) { rgba = 0xFD52FF7Au; rad = 4.6f; } // Rare Uranium diamond
                    else if (rn.kind >= 7u) { rgba = 0xFDFFF06Bu; rad = 4.6f; } // Rare Diamonds diamond
                    blips.push_back(Blip{ rn.x, rn.z, rgba, rad });
                }
            }
        }

        // Step 3a: Decorative continent forests & highland boulders
        for (const WorldProp& wp : world_props) {
            EntityInstance pi{};
            pi.pos_prev[0] = pi.pos_curr[0] = wp.x;
            pi.pos_prev[1] = pi.pos_curr[1] = wp.y;
            pi.pos_prev[2] = pi.pos_curr[2] = wp.z;
            pi.yaw_prev = pi.yaw_curr = wp.yaw;
            pi.scale = wp.scale;
            pi.hp = 1.0f;
            pi.ids = entity_pack_ids(wp.model_id, 0u, 0u);
            entity_renderer.feed().add(pi);
        }

        // Step 3b: Living City Center suburb houses (grow with player Age)
        for (u32 b = 0u; b < snap.building_count; ++b) {
            const auto& bi = snap.buildings[b];
            if (bi.type_id != 0u || bi.completed == 0u) continue;
            const u32 p_age = (bi.player_id < MAX_PLAYERS) ? static_cast<u32>(snap.player_age[bi.player_id]) : 0u;
            const u32 houses = 2u + std::min(4u, p_age);
            for (u32 h = 0u; h < houses; ++h) {
                const float ang = static_cast<float>(h) * (6.28318f / static_cast<float>(houses)) + 0.45f;
                const float dist = 19.0f + static_cast<float>(h & 1u) * 5.0f;
                const float hx = std::clamp(bi.x + std::cos(ang) * dist, 16.0f, 4080.0f);
                const float hz = std::clamp(bi.z + std::sin(ang) * dist, 16.0f, 4080.0f);
                const float hy = sample_building_ground_y(sampler, hx, hz, 3.5f, 0.9f);
                if (hy < 0.5f) continue;
                EntityInstance hi{};
                hi.pos_prev[0] = hi.pos_curr[0] = hx;
                hi.pos_prev[1] = hi.pos_curr[1] = hy;
                hi.pos_prev[2] = hi.pos_curr[2] = hz;
                hi.yaw_prev = hi.yaw_curr = ang + 1.57f;
                hi.scale = 0.72f;
                hi.hp = 1.0f;
                const u8 h_age = (bi.player_id < MAX_PLAYERS) ? snap.player_age[bi.player_id] : 0u;
                const u32 house_model = (h_age >= 5u) ? 82u : ((h_age >= 3u) ? 81u : 39u);
                hi.ids = entity_pack_ids(house_model, bi.player_id, 0u); // Ancient -> Gunpowder -> Modern house
                entity_renderer.feed().add(hi);
            }
        }

        // Step 3c: 3D visible projectile meshes (arrows/shells/missiles)
        for (u32 pr = 0u; pr < snap.projectile_count; ++pr) {
            const auto& rp = snap.projectiles[pr];
            const float dx = rp.pos_curr[0] - rp.pos_prev[0];
            const float dz = rp.pos_curr[2] - rp.pos_prev[2];
            const float yaw = (dx * dx + dz * dz > 1e-6f) ? std::atan2(dx, dz) : 0.0f;
            u32 pmodel = 65u; float pscale = 2.0f;
            if (rp.kind == 1u || rp.kind == 3u) { pmodel = 66u; pscale = 2.4f; }
            else if (rp.kind == 2u || rp.kind == 4u || rp.kind == 5u) { pmodel = 68u; pscale = 2.6f; }
            const float g0 = sampler.height_m(rp.pos_prev[0], rp.pos_prev[2]);
            const float g1 = sampler.height_m(rp.pos_curr[0], rp.pos_curr[2]);
            EntityInstance pi{};
            pi.pos_prev[0] = rp.pos_prev[0]; pi.pos_prev[1] = g0 + rp.pos_prev[1] + 1.5f; pi.pos_prev[2] = rp.pos_prev[2];
            pi.pos_curr[0] = rp.pos_curr[0]; pi.pos_curr[1] = g1 + rp.pos_curr[1] + 1.5f; pi.pos_curr[2] = rp.pos_curr[2];
            pi.yaw_prev = pi.yaw_curr = yaw;
            pi.scale = pscale;
            pi.hp = 1.0f;
            pi.ids = entity_pack_ids(pmodel, rp.player_id, 0u);
            entity_renderer.feed().add(pi);
        }

        entity_renderer.upload();
        entity_renderer.cull(*uniforms, alpha, time_sec, false);
        if (marks_ready) {
            marks_renderer.update_ubo(*uniforms, 1.0f);
            marks_renderer.cull(entity_renderer, shader_lib);
        }

        lighting.update(*uniforms, cam, LIGHT_FLAG_CSM | LIGHT_FLAG_TERRAIN_SHADOW);
        lighting.render_shadows(entity_renderer, shader_lib);

        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_GREATER);
        const float fog_color[4] = { 0.58f, 0.66f, 0.78f, 1.0f };
        hdr_target.clear(fog_color);
        glBindFramebuffer(GL_FRAMEBUFFER, hdr_target.fbo());
        glViewport(0, 0, width, height);

        terrain_renderer.frame_begin(eye, frustum_from_view_proj(view_proj));
        terrain_renderer.draw_terrain(shader_lib.program(ProgramId::TerrainOvl));
        entity_renderer.draw(*uniforms);
        terrain_renderer.draw_ocean(shader_lib.program(ProgramId::OceanOvl));
        terrain_renderer.frame_end();

        // Gate 14: GPU Particles
        particles.begin_frame();
        vfx_spawns.clear();
        if (snap.tick != last_vfx_tick) {
            ParticleSpawn ev_buf[256]{};
            const u32 ev_n = bridge::SimBridge::translate_events_to_vfx(snap.events, ev_buf, 256u);
            for (u32 i = 0u; i < ev_n; ++i) vfx_spawns.push_back(ev_buf[i]);
            last_vfx_tick = snap.tick;
        }
        if (snap.projectile_count > 0u) {
            ParticleSpawn tr_buf[512]{};
            const u32 tr_n = bridge::SimBridge::emit_projectile_tracers(snap, tr_buf, 512u);
            for (u32 i = 0u; i < tr_n; ++i) {
                tr_buf[i].pos[1] += sampler.height_m(tr_buf[i].pos[0], tr_buf[i].pos[2]) + 1.2f;
                vfx_spawns.push_back(tr_buf[i]);
            }
        }
        // Sprint 4: Living world VFX (construction dust/sparks, damaged building smoke/fire, ship wakes)
        if ((frame_count % 6u) == 0u) {
            ParticleSpawn wl_buf[384]{};
            const u32 wl_n = bridge::SimBridge::emit_world_life_vfx(snap, time_sec, wl_buf, 384u);
            for (u32 i = 0u; i < wl_n && vfx_spawns.size() < 640u; ++i) {
                const u8 pflags = static_cast<u8>((wl_buf[i].packed_meta >> 16u) & 0xFFu);
                if ((pflags & VFX_FLAG_OCEAN_FADE) == 0u) {
                    wl_buf[i].pos[1] += sampler.height_m(wl_buf[i].pos[0], wl_buf[i].pos[2]);
                }
                vfx_spawns.push_back(wl_buf[i]);
            }
        }
        // Audio cues & Click-to-Jump Tactical Event Feed on Age-Up, Wonder Built, Under-Attack, and CTW Resolve
        alert_feed.update(static_cast<float>(frame_dt));
        if (snap.match_over != 0u && in_ctw_battle && !ctw_battle_resolved) {
            ctw_battle_resolved = true;
            if (ctw_state.active_target_territory < bridge::CTW_NUM_TERRITORIES) {
                bridge::ctw_resolve_battle_mode(ctw_state, ctw_state.active_target_territory, snap.winner_player_id == 0u, ctw_raze_mode);
            }
        }
        if (snap.player_age[0] > last_p0_age) {
            last_p0_age = snap.player_age[0];
            bridge::SimEvent sfx_ev{}; sfx_ev.tick = snap.tick; sfx_ev.pos[0] = cam.x; sfx_ev.pos[2] = cam.z;
            sfx_ev.type = bridge::SimEventType::AgeAdvanced; sim_bridge.emit_event(sfx_ev);
            char abuf[56]{};
            std::snprintf(abuf, sizeof(abuf), "AGE ADVANCED: %s", get_age_spec(snap.player_age[0]).name);
            alert_feed.push(abuf, p0_x, p0_z, ui_theme::ACCENT, 14.0f);
        }
        if (snap.player_wonders[0] > last_p0_wonders) {
            last_p0_wonders = snap.player_wonders[0];
            bridge::SimEvent sfx_ev{}; sfx_ev.tick = snap.tick; sfx_ev.pos[0] = cam.x; sfx_ev.pos[2] = cam.z;
            sfx_ev.type = bridge::SimEventType::WonderBuilt; sim_bridge.emit_event(sfx_ev);
            toast.show("NATIONAL WONDER COMPLETED! WONDER VICTORY COUNTDOWN STARTED!", Vec4{1.0f, 0.88f, 0.30f, 1.0f}, 4.0f);
            alert_feed.push("NATIONAL WONDER COMPLETED!", p0_x, p0_z, ui_theme::ACCENT, 16.0f);
        }
        if (snap.player_under_attack_tick[0] > last_p0_attack_tick + 60u) {
            last_p0_attack_tick = snap.player_under_attack_tick[0];
            const float ux = static_cast<float>(snap.player_under_attack_x[0]);
            const float uz = static_cast<float>(snap.player_under_attack_z[0]);
            bridge::SimEvent sfx_ev{}; sfx_ev.tick = snap.tick; sfx_ev.pos[0] = ux; sfx_ev.pos[2] = uz;
            sfx_ev.type = bridge::SimEventType::AlertUnderAttack; sim_bridge.emit_event(sfx_ev);
            alert_feed.push("FORCES UNDER ATTACK! [CLICK]", ux, uz, ui_theme::CRIMSON, 12.0f);
        }
        if (!vfx_spawns.empty()) {
            (void)particles.emit_batch(vfx_spawns.data(), static_cast<u32>(vfx_spawns.size()));
        }
        particles.simulate(static_cast<float>(frame_dt), CAM_NEAR, CAM_FAR, 1.5f, shader_lib,
                           VFX_FLAG_SOFT_DEPTH | VFX_FLAG_OCEAN_FADE, 0.35f, 0.0f, time_sec);
        particles.draw(hdr_target.fbo(), width, height, hdr_target.depth_tex(), shader_lib);
        particles.end_frame();

        postfx.run_bloom(hdr_target.color_tex(), shader_lib);
        postfx.present_aces(hdr_target.color_tex(), 0u,
                            static_cast<u32>(win_w), static_cast<u32>(win_h), shader_lib);
        if (marks_ready) {
            marks_renderer.draw(shader_lib, 0u, static_cast<u32>(win_w), static_cast<u32>(win_h));
        }

        float quad_xz[8]{};
        float cam_pos[3] = { eye.x, eye.y, eye.z };
        camera_ground_quad(last_inv_vp.m, cam_pos, sampler, quad_xz);
        MinimapRenderer::Scene msc{};
        for (int q = 0; q < 8; ++q) msc.quad_xz[q] = quad_xz[q];
        msc.blips = blips.data();
        msc.blip_count = static_cast<int>(blips.size());
        msc.fog_on = fog_enabled;
        minimap.render(msc, time_sec);
        minimap.blit(minimap_rect, win_w, win_h);

        // 7. Phase B+C+D+E: In-Viewport 2D HUD & World Markers
        hud_gfx.begin(win_w, win_h);

        // 7a. Phase C+D: World Resource Node markers — strictly FoW-gated + crisp dark translucent pills
        for (u32 r = 0u; r < snap.resource_node_count; ++r) {
            const auto& rn = snap.resource_nodes[r];
            if (rn.amount == 0u) continue;
            if (fog_enabled) {
                const Vec2fx rn_xz{ fx32::from_raw(static_cast<i32>(rn.x * 65536.0f)),
                                    fx32::from_raw(static_cast<i32>(rn.z * 65536.0f)) };
                if (!world.state().fow.is_explored(0u, rn_xz)) continue;
            }
            const float wy = sampler.height_m(rn.x, rn.z) + 2.5f;
            float sx = 0.0f, sy = 0.0f;
            if (!project_world_to_screen(last_vp, rn.x, wy, rn.z, win_w, win_h, sx, sy)) continue;
            if (sx < -60.0f || sx > win_w + 60.0f || sy < TOP_BAR_H + 14.0f || sy > win_h - 40.0f) continue;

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

        // 7b-00. Step 3: Visual Trade Route Road Dots (between friendly Cities/Markets) & Caravan Badges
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
                            sx >= 0.0f && sx <= win_w && sy >= TOP_BAR_H && sy <= win_h) {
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
                    sx >= 0.0f && sx <= win_w && sy >= TOP_BAR_H && sy <= win_h) {
                    draw_text_shadow(hud_gfx, sx - 16.0f, sy - 22.0f, 0.95f, Vec4{0.98f, 0.84f, 0.28f, 0.92f}, "TRADE");
                }
            }
        }

                // 7b-0. Step 2: Supply Wagon 48 m Logistics Aura Rings & Hostile Border Attrition Badges
        for (u32 i = 0u; i < snap.entity_count; ++i) {
            const auto& inst = snap.entities[i];
            if (inst.owner() != 0u) continue;
            const u32 arch_u = inst.model();
            if (arch_u == ARCHETYPE_GENERAL) {
                const float gx = inst.pos_curr[0];
                const float gz = inst.pos_curr[2];
                const float gy = sampler.height_m(gx, gz) + 0.38f;
                float cx = 0.0f, cy = 0.0f, ex = 0.0f, ey = 0.0f;
                if (project_world_to_screen(last_vp, gx, gy, gz, win_w, win_h, cx, cy)) {
                    const bool is_sel = hud.selection().contains(snap.entity_handles[i]);
                    if (is_sel && project_world_to_screen(last_vp, gx + static_cast<float>(GENERAL_AURA_M), gy, gz, win_w, win_h, ex, ey)) {
                        const float rx = std::clamp(std::fabs(ex - cx), 28.0f, 185.0f);
                        hud_gfx.ring(cx, cy, rx, rx * 0.54f, 1.6f, 0.03f, Vec4{0.98f, 0.84f, 0.28f, 0.44f});
                    } else {
                        hud_gfx.ring(cx, cy, 17.0f, 9.5f, 1.6f, 0.05f, Vec4{0.96f, 0.80f, 0.26f, 0.42f});
                    }
                    draw_text_shadow(hud_gfx, cx - 12.0f, cy - 26.0f, 1.0f, Vec4{1.0f, 0.88f, 0.32f, 0.94f}, "GEN");
                }
            } else if (arch_u == ARCHETYPE_SUPPLY_WAGON) {
                const float gx = inst.pos_curr[0];
                const float gz = inst.pos_curr[2];
                const float gy = sampler.height_m(gx, gz) + 0.35f;
                float cx = 0.0f, cy = 0.0f, ex = 0.0f, ey = 0.0f;
                if (project_world_to_screen(last_vp, gx, gy, gz, win_w, win_h, cx, cy)) {
                    const bool is_sel = hud.selection().contains(snap.entity_handles[i]);
                    if (is_sel && project_world_to_screen(last_vp, gx + static_cast<float>(SUPPLY_WAGON_AURA_M), gy, gz, win_w, win_h, ex, ey)) {
                        const float rx = std::clamp(std::fabs(ex - cx), 30.0f, 195.0f);
                        hud_gfx.ring(cx, cy, rx, rx * 0.54f, 1.5f, 0.025f, Vec4{0.34f, 0.88f, 0.96f, 0.38f});
                    } else {
                        hud_gfx.ring(cx, cy, 16.0f, 9.0f, 1.5f, 0.04f, Vec4{0.32f, 0.84f, 0.94f, 0.36f});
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
                        sx >= 0.0f && sx <= win_w && sy >= TOP_BAR_H && sy <= win_h) {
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

        // 7b. Sprint 4: Crisp grounded selection decals (GPU BarDraw handles world-space HP bars)
        for (u32 i = 0u; i < snap.entity_count; ++i) {
            const bool is_sel = hud.selection().contains(snap.entity_handles[i]);
            const auto& inst = snap.entities[i];
            if (!is_sel && marks_ready) continue;
            const bool is_dmg = (inst.hp > 0.0f && inst.hp < 0.99f);
            if (!is_sel && !is_dmg) continue;

            const float gy_sel = sampler.height_m(inst.pos_curr[0], inst.pos_curr[2]);
            float sx = 0.0f, sy = 0.0f;
            if (!project_world_to_screen(last_vp, inst.pos_curr[0], gy_sel + 0.18f, inst.pos_curr[2], win_w, win_h, sx, sy)) continue;
            if (sx < -60.0f || sx > win_w + 60.0f || sy < TOP_BAR_H || sy > win_h + 40.0f) continue;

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
                const Vec4 shadow_col{0.04f, 0.05f, 0.06f, 0.55f};
                const Vec4 decal_col = friendly ? Vec4{0.92f, 0.80f, 0.36f, 0.82f}
                                                : Vec4{0.92f, 0.30f, 0.22f, 0.82f};
                // Grounded tactical footprint decal with dark contact shadow
                hud_gfx.ring(sx, sy + 1.5f, r + 1.2f, (r + 1.2f) * 0.52f, 2.2f, 0.0f, shadow_col);
                hud_gfx.ring(sx, sy + 0.5f, r, r * 0.52f, 1.5f, 0.08f, decal_col);
            }
            if (!marks_ready) {
                // Fallback CPU HP bar only when GPU MarksRenderer is unavailable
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

        // 7c. Phase D: City Nameplate Banners, Under-Construction Progress & Garrison Badges
        static const char* K_CITY_NAMES[K_NUM_NATIONS] = { "ROME", "BERLIN", "WASHINGTON", "KYOTO", "ATHENS", "THEBES", "BEIJING", "LONDON", "PARIS", "MOSCOW", "ISTANBUL", "DELHI" };
        for (u32 b = 0u; b < snap.building_count; ++b) {
            const auto& bi = snap.buildings[b];
            const bool is_city = (bi.type_id == static_cast<u8>(BuildingType::CityCenter));
            if (bi.completed != 0u && bi.garrison_count == 0u && !is_city) continue;
            const float wy = sampler.height_m(bi.x, bi.z) + (is_city ? 16.0f : 5.0f);
            float sx = 0.0f, sy = 0.0f;
            if (!project_world_to_screen(last_vp, bi.x, wy, bi.z, win_w, win_h, sx, sy)) continue;
            if (sx < -60.0f || sx > win_w + 60.0f || sy < TOP_BAR_H + 14.0f || sy > win_h - 20.0f) continue;

            if (is_city && bi.completed != 0u) {
                const u32 pid = bi.player_id;
                const char* cname = (pid == 0u) ? K_CITY_NAMES[player_nation % K_NUM_NATIONS]
                                                : K_CITY_NAMES[(player_nation + pid) % K_NUM_NATIONS];
                const float tw = HudRenderer::text_width(cname, 1.25f);
                const float bw = tw + 24.0f;
                const float bx = sx - bw * 0.5f;
                const float by = sy - 18.0f;
                const Vec4 pc = overlay_palette(static_cast<u8>(pid + 1u));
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

        // 7d. Order destination marker
        if (order_marker.ttl_sec > 0.0f) {
            const float wy = sampler.height_m(order_marker.wx, order_marker.wz) + 0.5f;
            float sx = 0.0f, sy = 0.0f;
            if (project_world_to_screen(last_vp, order_marker.wx, wy, order_marker.wz, win_w, win_h, sx, sy)) {
                const float s = 10.0f + (0.9f - order_marker.ttl_sec) * 24.0f;
                const float a = std::clamp(order_marker.ttl_sec / 0.9f, 0.0f, 1.0f);
                const Vec4 col = order_marker.attack ? Vec4{1.0f, 0.30f, 0.22f, a} : Vec4{0.32f, 1.0f, 0.48f, a};
                hud_gfx.ring(sx, sy, s, s * 0.56f, 2.5f, 0.12f, col);
                hud_gfx.ring(sx, sy, s * 0.45f, s * 0.25f, 1.8f, 0.25f, col);
            }
        }

        // 7e. Build / Nuke placement ghost under cursor (+ Rise of Nations City Economic Radius Ring)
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
        if (lmb_down) {
            const float dx = mouse_x - drag_start_x;
            const float dy = mouse_y - drag_start_y;
            if (dx * dx + dy * dy >= 64.0f) {
                const float rx = std::min(drag_start_x, mouse_x);
                const float ry = std::min(drag_start_y, mouse_y);
                hud_gfx.rect(rx, ry, std::fabs(dx), std::fabs(dy), Vec4{0.18f, 0.85f, 0.35f, 0.16f});
                hud_gfx.rect_outline(rx, ry, std::fabs(dx), std::fabs(dy), 1.5f, Vec4{0.30f, 1.00f, 0.45f, 0.92f});
            }
        }

        // 7g-0. Atmospheric Elevation Minimap Frame (1px structural hairline + subtle top brass accent)
        hud_gfx.rect_outline(minimap_rect.x - 1.0f, minimap_rect.y - 1.0f,
                             minimap_rect.w + 2.0f, minimap_rect.h + 2.0f, 1.0f, ui_theme::BORDER_HI);
        hud_gfx.rect(minimap_rect.x, minimap_rect.y - 1.0f, minimap_rect.w, 1.0f, ui_theme::ACCENT_DIM);

        // 7g. Atmospheric Elevation Top Bar (#08090e obsidian canvas, 1px hairline border, responsive 98px resource pitch)
        hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), TOP_BAR_H, ui_theme::CANVAS);
        hud_gfx.rect(0.0f, TOP_BAR_H - 1.0f, static_cast<float>(win_w), 1.0f, ui_theme::BORDER);

        static const Vec4  K_RES_COLORS[6] = {
            Vec4{0.98f, 0.75f, 0.38f, 1.0f},
            Vec4{0.58f, 0.88f, 0.48f, 1.0f},
            Vec4{0.82f, 0.88f, 0.96f, 1.0f},
            Vec4{0.50f, 0.78f, 1.00f, 1.0f},
            Vec4{0.98f, 0.86f, 0.34f, 1.0f},
            Vec4{0.78f, 0.68f, 1.00f, 1.0f},
        };
        // Nation Crest Badge
        hud_gfx.rect(6.0f, 7.0f, 42.0f, 26.0f, ui_theme::ELEVATED);
        hud_gfx.rect_outline(6.0f, 7.0f, 42.0f, 26.0f, 1.0f, ui_theme::ACCENT_DIM);
        draw_text_shadow(hud_gfx, 12.0f, 14.0f, 1.28f, ui_theme::ACCENT, K_NATIONS[player_nation % K_NUM_NATIONS].tag);

        // Responsive resource pitch: guaranteed zero overlap with Pop/CIT & WND at both 1280x720 and 1920x1080
        const float pop_block_w = 96.0f;
        const float res_start_x = 54.0f;
        const float res_pitch = std::clamp((wnd_btn_x - res_start_x - pop_block_w - 8.0f) / 6.0f, 84.0f, 118.0f);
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
            if (r != 5u && cap > 0) {
                if (res_pitch >= 104.0f) {
                    std::snprintf(rate_buf, sizeof(rate_buf), "+%lld/%lld[%u]", inc, cap, static_cast<unsigned>(snap.player_gatherers[0][r]));
                } else {
                    std::snprintf(rate_buf, sizeof(rate_buf), "+%lld/%lld", inc, cap);
                }
            } else {
                std::snprintf(rate_buf, sizeof(rate_buf), "+%lld[%u]", inc, static_cast<unsigned>(snap.player_gatherers[0][r]));
            }
            const Vec4 rate_col = capped ? ui_theme::AMBER : ui_theme::TEXT_SEC;
            draw_text_shadow(hud_gfx, rx + 20.0f, 23.0f, 0.96f, rate_col, rate_buf);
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
            tb.hovered = pt_in_rect(mouse_x, mouse_y, bx, by, bw, bh);
            hud_gfx.draw_button(tb);
        };
        draw_top_pill(wnd_btn_x,    wnd_btn_y,    wnd_btn_w,    wnd_btn_h,    "WND", wonders_modal_open, false, ui_theme::ACCENT);
        draw_top_pill(senate_btn_x, senate_btn_y, senate_btn_w, senate_btn_h, "F4", senate_modal_open, false, ui_theme::ACCENT);
        draw_top_pill(diplo_btn_x,  diplo_btn_y,  diplo_btn_w,  diplo_btn_h,  "F2", diplo_modal_open,  false, ui_theme::ACCENT);
        draw_top_pill(tech_btn_x,   tech_btn_y,   tech_btn_w,   tech_btn_h,   "TECH [TAB]", tech_modal_open, false, ui_theme::ACCENT);
        const bool age_ready = cmd_slots[7].enabled;
        {
            char abuf[32]{};
            std::snprintf(abuf, sizeof(abuf), "AGE %u [G]", static_cast<unsigned>(snap.player_age[0]) + 1u);
            draw_top_pill(age_btn_x, age_btn_y, age_btn_w, age_btn_h, abuf, age_ready, age_ready,
                          era_accent_color(snap.player_age[0]),
                          render::HudArtCell::AgeAncient + (snap.player_age[0] & 7u));
        }
        draw_top_pill(menu_btn_x, menu_btn_y, menu_btn_w, menu_btn_h, "MENU", pause_menu_open, false, ui_theme::ACCENT);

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

        // 7h. Phase E: HUD Toast Notification Banner
        if (toast.ttl_sec > 0.0f && toast.text[0] != '\0') {
            const float tw = HudRenderer::text_width(toast.text, 1.5f) + 28.0f;
            const float tx = (static_cast<float>(win_w) - tw) * 0.5f;
            const float ty = TOP_BAR_H + 10.0f;
            const float ta = std::clamp(toast.ttl_sec, 0.0f, 1.0f);
            hud_gfx.rect(tx, ty, tw, 28.0f, Vec4{0.06f, 0.08f, 0.12f, 0.88f * ta});
            hud_gfx.rect_outline(tx, ty, tw, 28.0f, 1.5f, Vec4{toast.color.x, toast.color.y, toast.color.z, 0.90f * ta});
            hud_gfx.text(tx + 14.0f, ty + 8.0f, 1.5f, Vec4{toast.color.x, toast.color.y, toast.color.z, ta}, toast.text);
        }

        // 7i. Bottom-Center Rise of Nations Selection / Placement Card with MSDF Portrait Emblem
        {
            const float sel_w = 436.0f;
            const float sel_h = 62.0f;
            const float sel_x = (static_cast<float>(win_w) - sel_w) * 0.5f;
            const float sel_y = static_cast<float>(win_h) - sel_h - 8.0f;
            draw_aoe_panel(hud_gfx, sel_x, sel_y, sel_w, sel_h);

            // Left portrait emblem medallion
            const float emb_x = sel_x + 10.0f;
            const float emb_y = sel_y + 10.0f;
            const float emb_sz = 42.0f;
            hud_gfx.rect(emb_x, emb_y, emb_sz, emb_sz, Vec4{0.09f, 0.11f, 0.15f, 0.96f});
            hud_gfx.rect_outline(emb_x, emb_y, emb_sz, emb_sz, 1.5f, Vec4{0.74f, 0.60f, 0.30f, 0.90f});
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
                    const float ry = sampler.height_m(sel_b->rally_x, sel_b->rally_z) + 2.0f;
                    float rsx = 0.0f, rsy = 0.0f;
                    if (project_world_to_screen(last_vp, sel_b->rally_x, ry, sel_b->rally_z, win_w, win_h, rsx, rsy)) {
                        hud_gfx.rect_outline(rsx - 7.0f, rsy - 7.0f, 14.0f, 14.0f, 2.0f, Vec4{0.30f, 0.90f, 1.0f, 0.95f});
                        draw_text_shadow(hud_gfx, rsx - 16.0f, rsy - 20.0f, 1.1f, Vec4{0.30f, 0.90f, 1.0f, 1.0f}, "RALLY");
                    }
                    const auto btype = static_cast<BuildingType>(sel_b->type_id);
                    const u32 bicon = (btype == BuildingType::Farm) ? 14u
                                    : (btype == BuildingType::LumberCamp) ? 15u
                                    : (btype == BuildingType::Mine) ? 16u
                                    : (btype == BuildingType::Market) ? 17u
                                    : (btype == BuildingType::University) ? 18u
                                    : (btype == BuildingType::Barracks) ? 4u
                                    : (btype == BuildingType::MissileSilo) ? 10u : 29u;
                    hud_gfx.icon(emb_x + 7.0f, emb_y + 7.0f, 28.0f, bicon, Vec4{0.96f, 0.84f, 0.44f, 1.0f});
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
                    hud_gfx.rect(tx0, sel_y + 26.0f, bar_w, 5.0f, Vec4{0.10f, 0.12f, 0.16f, 0.92f});
                    hud_gfx.rect(tx0 + 1.0f, sel_y + 27.0f, std::max(0.0f, (bar_w - 2.0f) * hp_frac), 3.0f, Vec4{0.28f, 0.90f, 0.42f, 0.96f});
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
                    if (sel_b->train_queue_count > 0u) {
                        char qbuf[80]{};
                        std::snprintf(qbuf, sizeof(qbuf), "TRAIN %s (%u%%) [Q:%u]",
                                      bridge::era_unit_name(sel_b->train_arch, snap.player_age[0]),
                                      static_cast<unsigned>(sel_b->train_progress * 100.0f),
                                      static_cast<unsigned>(sel_b->train_queue_count));
                        draw_text_shadow(hud_gfx, tx0, sel_y + 35.0f, 1.12f, Vec4{0.52f, 0.96f, 0.60f, 1.0f}, qbuf);
                        hud_gfx.rect(tx0, sel_y + 50.0f, bar_w, 5.0f, Vec4{0.10f, 0.12f, 0.16f, 0.92f});
                        hud_gfx.rect(tx0 + 1.0f, sel_y + 51.0f, std::max(0.0f, (bar_w - 2.0f) * sel_b->train_progress), 3.0f, Vec4{0.96f, 0.82f, 0.30f, 0.96f});
                    } else {
                        draw_text_shadow(hud_gfx, tx0, sel_y + 38.0f, 1.12f, Vec4{0.68f, 0.82f, 0.94f, 1.0f},
                                         "RMB: RALLY  USE CONTEXT COMMAND CARD");
                    }
                } else if (hud.selection().count > 0u) {
                    // Authentic RoN Selection Unit Card Grid (icon + count + avg HP bar per unit archetype)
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
                    const u32 sq_icon = unit_archetype_icon(first_arch);
                    hud_gfx.icon(emb_x + 7.0f, emb_y + 7.0f, 28.0f, sq_icon, Vec4{0.48f, 0.96f, 0.56f, 1.0f});
                    if (hud.selection().count == 1u) {
                        const UnitTrainSpec& us = get_unit_train_spec(first_arch);
                        const float hp_pct = (arch_counts[first_arch] > 0u) ? arch_hp_sum[first_arch] : 1.0f;
                        std::snprintf(sbuf, sizeof(sbuf), "%s   HP %d/%d   SPD %d",
                                      bridge::nation_unit_name(first_arch, snap.player_age[0], snap.player_nation[0]),
                                      static_cast<int>(static_cast<float>(us.max_hp) * hp_pct), us.max_hp,
                                      static_cast<int>(us.move_speed.raw >> 16));
                        draw_text_shadow(hud_gfx, tx0, sel_y + 10.0f, 1.24f, Vec4{0.96f, 0.95f, 0.88f, 1.0f}, sbuf);
                        const float bar_w = sel_w - (tx0 - sel_x) - 14.0f;
                        hud_gfx.rect(tx0, sel_y + 28.0f, bar_w, 5.0f, Vec4{0.10f, 0.12f, 0.16f, 0.92f});
                        hud_gfx.rect(tx0 + 1.0f, sel_y + 29.0f, std::max(0.0f, (bar_w - 2.0f) * hp_pct), 3.0f, Vec4{0.28f, 0.92f, 0.42f, 0.96f});
                        // Sprint 18: Live Tactical Status Pips (High Ground / Crater Cover / Entrenched / Militia / Cloaked / Carrier)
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
                            hud_gfx.rect(cx, sel_y + 9.0f, card_w, card_h, Vec4{0.08f, 0.11f, 0.16f, 0.94f});
                            hud_gfx.rect_outline(cx, sel_y + 9.0f, card_w, card_h, 1.2f, Vec4{0.72f, 0.60f, 0.32f, 0.88f});
                            hud_gfx.icon(cx + 5.0f, sel_y + 13.0f, 20.0f, unit_archetype_icon(a), Vec4{0.92f, 0.94f, 0.98f, 1.0f});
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

        // 7i-2. Atmospheric Elevation Tactical Bar (Control Group Pills [1..9] + Formation Selector)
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
                static constexpr const char* K_FORM_LBLS[4] = { "LINE", "WEDG", "BOX", "COL" };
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
                    fb.active = (current_formation == K_FORMS[fi]);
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
                const auto& slot = cmd_slots[idx];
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

                if (hover && slot.action != bridge::CommandCardAction::None) {
                    hovered_slot = static_cast<i32>(idx);
                    hovered_ax = bx + cell_w * 0.5f;
                }
            }
            if (hovered_slot >= 0) {
                const auto& hslot = cmd_slots[static_cast<u32>(hovered_slot)];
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

        // 7j-2. Library Tech Tree Modal ([TAB]) - Atmospheric Elevation Cards + Tier Connectors + Status Badges
        if (tech_modal_open && snap.match_over == 0u) {
            hud_gfx.rect(0.0f, TOP_BAR_H, static_cast<float>(win_w), static_cast<float>(win_h) - TOP_BAR_H, ui_theme::SCRIM);
            draw_aoe_panel(hud_gfx, tmod_x, tmod_y, tmod_w, tmod_h, ui_theme::ACCENT, ui_theme::SURFACE);
            draw_text_shadow(hud_gfx, tmod_x + 18.0f, tmod_y + 14.0f, 1.55f, ui_theme::TEXT_PRI,
                             "LIBRARY TECH TREE  [CLICK TO RESEARCH - TAB/ESC CLOSE]");
            draw_close_x_btn(hud_gfx, tmod_x + tmod_w - 34.0f, tmod_y + 8.0f, mouse_x, mouse_y);

            static const char* K_TRACK_NAMES[4] = { "CIVIC (+BORDERS)", "MILITARY (+POP)", "COMMERCE (+CAP)", "SCIENCE (-COST)" };
            static const Vec4  K_TRACK_COLS[4]  = {
                Vec4{0.48f, 0.86f, 1.00f, 1.0f},
                Vec4{0.96f, 0.48f, 0.44f, 1.0f},
                ui_theme::ACCENT,
                Vec4{0.78f, 0.66f, 1.00f, 1.0f},
            };
            const float col_w = (tmod_w - 40.0f) / 4.0f;
            const float row_h = 70.0f;
            const u64 pmask = snap.player_tech_mask[0];

            auto draw_tech_tile = [&](u8 tid, float cx, float cy, bool is_future) {
                const TechSpec& ts = get_tech_spec(tid);
                const bool unlocked = ((pmask & (1ull << tid)) != 0ull);
                const bool prereq_ok = ((pmask & ts.prereq_mask) == ts.prereq_mask) && (snap.player_age[0] >= ts.min_age);
                const bool hov = HudRenderer::hit_test(mouse_x, mouse_y, cx, cy, col_w - 6.0f, row_h);

                const Vec4 bg = unlocked ? Vec4{0.07f, 0.19f, 0.13f, 0.96f}
                              : (prereq_ok ? (hov ? ui_theme::HOVER : ui_theme::ELEVATED)
                                           : Vec4{0.04f, 0.048f, 0.072f, 0.90f});
                const Vec4 bd = unlocked ? ui_theme::EMERALD
                              : (prereq_ok ? (hov ? ui_theme::ACCENT : ui_theme::BORDER_HI)
                                           : ui_theme::BORDER);
                hud_gfx.rect(cx, cy, col_w - 6.0f, row_h, bg);
                hud_gfx.rect_outline(cx, cy, col_w - 6.0f, row_h, (hov || unlocked) ? 1.5f : 1.0f, bd);

                draw_text_shadow(hud_gfx, cx + 8.0f, cy + 7.0f, 1.12f,
                                 unlocked ? Vec4{0.72f, 1.0f, 0.80f, 1.0f} : (prereq_ok ? ui_theme::TEXT_PRI : ui_theme::TEXT_MUTED),
                                 tech_display_name(tid));

                char cbuf[96]{};
                if (unlocked) std::snprintf(cbuf, sizeof(cbuf), "RESEARCHED");
                else format_bundle_cost(ts.cost, cbuf, sizeof(cbuf));
                draw_text_shadow(hud_gfx, cx + 8.0f, cy + 28.0f, 1.00f,
                                 unlocked ? ui_theme::EMERALD : (prereq_ok ? ui_theme::ACCENT : ui_theme::TEXT_MUTED), cbuf);

                char abuf[32]{};
                std::snprintf(abuf, sizeof(abuf), "AGE %u+", static_cast<unsigned>(ts.min_age) + 1u);
                draw_text_shadow(hud_gfx, cx + 8.0f, cy + 48.0f, 0.94f,
                                 is_future ? Vec4{0.82f, 0.72f, 1.0f, 1.0f} : ui_theme::TEXT_SEC, abuf);

                // Explicit text status badge (no color-only status)
                const char* badge = unlocked ? "DONE" : (prereq_ok ? "READY" : "LOCKED");
                const Vec4 bcol   = unlocked ? ui_theme::EMERALD : (prereq_ok ? ui_theme::ACCENT : ui_theme::TEXT_MUTED);
                const float bw = HudRenderer::text_width(badge, 0.88f);
                draw_text_shadow(hud_gfx, cx + (col_w - 6.0f) - bw - 8.0f, cy + 49.0f, 0.88f, bcol, badge);
            };

            static constexpr u32 K_TRACK_CELLS[4] = {
                render::HudArtCell::TechCivic, render::HudArtCell::TechMilitary,
                render::HudArtCell::TechCommerce, render::HudArtCell::TechScience
            };
            for (u32 tr = 0u; tr < 4u; ++tr) {
                const float hx = tmod_x + 16.0f + static_cast<float>(tr) * (col_w + 4.0f);
                float htx = hx + 4.0f;
                if (hud_gfx.has_art_icons()) {
                    hud_gfx.art_icon(hx + 2.0f, tmod_y + 44.0f, 18.0f, K_TRACK_CELLS[tr]);
                    htx += 22.0f;
                }
                draw_text_shadow(hud_gfx, htx, tmod_y + 48.0f, 1.12f, K_TRACK_COLS[tr], K_TRACK_NAMES[tr]);
                for (u32 tier = 0u; tier < 4u; ++tier) {
                    const float ty = tmod_y + 76.0f + static_cast<float>(tier) * (row_h + 7.0f);
                    if (tier > 0u) {
                        const bool prev_done = ((pmask & (1ull << (tr * 4u + tier - 1u))) != 0ull);
                        hud_gfx.rect(hx + (col_w - 6.0f) * 0.5f, ty - 7.0f, 2.0f, 7.0f,
                                     prev_done ? ui_theme::EMERALD : ui_theme::BORDER_HI);
                    }
                    draw_tech_tile(static_cast<u8>(tr * 4u + tier), hx, ty, false);
                }
            }
            hud_gfx.rect(tmod_x + 16.0f, tmod_y + 382.0f, tmod_w - 32.0f, 1.0f, ui_theme::BORDER);
            draw_text_shadow(hud_gfx, tmod_x + 18.0f, tmod_y + 390.0f, 1.16f, Vec4{0.84f, 0.72f, 1.0f, 1.0f},
                             "AGE VIII FUTURE TECHNOLOGIES (INFORMATION AGE)");
            for (u32 ft = 0u; ft < 4u; ++ft) {
                const float fx = tmod_x + 16.0f + static_cast<float>(ft) * (col_w + 4.0f);
                draw_tech_tile(static_cast<u8>(16u + ft), fx, tmod_y + 412.0f, true);
            }
            draw_text_shadow(hud_gfx, tmod_x + 18.0f, tmod_y + 488.0f, 1.06f, ui_theme::ACCENT,
                             "BUILDING INTERNAL UPGRADES (GRANARY / LUMBER MILL / SMELTER / REFINERY)");
            for (u32 bt = 0u; bt < 4u; ++bt) {
                const float bx_int = tmod_x + 16.0f + static_cast<float>(bt) * (col_w + 4.0f);
                draw_tech_tile(static_cast<u8>(20u + bt), bx_int, tmod_y + 506.0f, false);
            }
        }

        // 7j-9. Capital Countdown Alert Banner (Rise of Nations Capital Victory Timer)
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
        if (paused && snap.match_over == 0u) {
            const float pw = 360.0f, ph = 42.0f;
            const float px = (static_cast<float>(win_w) - pw) * 0.5f;
            const float py = TOP_BAR_H + 18.0f;
            draw_aoe_panel(hud_gfx, px, py, pw, ph, Vec4{0.96f, 0.82f, 0.32f, 0.96f}, Vec4{0.06f, 0.08f, 0.14f, 0.92f});
            draw_text_shadow(hud_gfx, px + 34.0f, py + 13.0f, 1.6f, Vec4{1.0f, 0.90f, 0.38f, 1.0f}, "PAUSED  -  PRESS [SPACE]");
        }

        // 7k. Post-Match Empire Scoreboard Modal (Victory / Defeat / Armageddon)
        if (snap.match_over != 0u) {
            hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
            const bool is_win = (snap.winner_player_id == 0u);
            const bool is_arm = (snap.winner_player_id == 0xFEu);
            const Vec4 title_col = is_win ? ui_theme::EMERALD : (is_arm ? ui_theme::AMBER : ui_theme::CRIMSON);
            const char* title = is_win ? "VICTORY" : (is_arm ? "ARMAGEDDON DRAW" : "DEFEAT");
            draw_aoe_panel(hud_gfx, modal_x, modal_y, modal_w, modal_h, title_col, ui_theme::SURFACE);
            const float tw = HudRenderer::text_width(title, 2.6f);
            draw_text_shadow(hud_gfx, modal_x + (modal_w - tw) * 0.5f, modal_y + 20.0f, 2.6f, title_col, title);

            char meta[96]{};
            const u32 total_sec = snap.tick / 20u;
            std::snprintf(meta, sizeof(meta), "MATCH TIME %02u:%02u   |   ARMAGEDDON CLOCK %u   |   %s",
                          total_sec / 60u, total_sec % 60u,
                          static_cast<unsigned>(snap.armageddon_clock),
                          get_age_spec(snap.player_age[0]).name);
            const float mw_txt = HudRenderer::text_width(meta, 1.08f);
            draw_text_shadow(hud_gfx, modal_x + (modal_w - mw_txt) * 0.5f, modal_y + 62.0f, 1.08f, ui_theme::TEXT_SEC, meta);
            hud_gfx.rect(modal_x + 20.0f, modal_y + 84.0f, modal_w - 40.0f, 1.0f, ui_theme::BORDER);

            draw_text_shadow(hud_gfx, modal_x + 28.0f, modal_y + 96.0f, 1.00f, ui_theme::TEXT_MUTED,
                             "EMPIRE               AGE     SCORE    TERR    CITIES   WP");
            for (u32 p = 0u; p < static_cast<u32>(active_players) && p < MAX_PLAYERS; ++p) {
                const float ry = modal_y + 118.0f + static_cast<float>(p) * 46.0f;
                const bool p_won = (snap.winner_player_id == p);
                hud_gfx.rect(modal_x + 22.0f, ry, modal_w - 44.0f, 38.0f,
                             p_won ? Vec4{0.07f, 0.18f, 0.12f, 0.94f} : ui_theme::ELEVATED);
                hud_gfx.rect_outline(modal_x + 22.0f, ry, modal_w - 44.0f, 38.0f, 1.0f,
                                     p_won ? ui_theme::EMERALD : ui_theme::BORDER);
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
                draw_text_shadow(hud_gfx, modal_x + 30.0f, ry + 12.0f, 1.06f,
                                 p_won ? ui_theme::EMERALD : (p == 0u ? ui_theme::TEXT_PRI : ui_theme::TEXT_SEC), erow);
            }

            auto draw_vbtn = [&](float bx, float by, float bw, float bh, const char* lbl, bool acc, Vec4 acol) {
                HudButtonDesc vb{};
                vb.x = bx; vb.y = by; vb.w = bw; vb.h = bh;
                vb.label = lbl; vb.enabled = true; vb.accent = acc; vb.accent_color = acol;
                vb.hovered = pt_in_rect(mouse_x, mouse_y, bx, by, bw, bh);
                hud_gfx.draw_button(vb);
            };
            draw_vbtn(play_btn_x,  play_btn_y,  play_btn_w,  play_btn_h,  in_ctw_battle ? "WORLD MAP [CTW]" : "[R] PLAY AGAIN", true,  ui_theme::EMERALD);
            draw_vbtn(setup_btn_x, setup_btn_y, setup_btn_w, setup_btn_h, "SKIRMISH SETUP",  false, ui_theme::ACCENT);
            draw_vbtn(quit_btn_x,  quit_btn_y,  quit_btn_w,  quit_btn_h,  "[ESC] QUIT",      true,  ui_theme::CRIMSON);
        }

        // 7l. RoN 2026 v5: Live Hold-RMB Formation Drag Preview Rings
        if (rmb_drag_active && hud.selection().count > 1u) {
            float cur_wx = rmb_drag_wx, cur_wz = rmb_drag_wz;
            if (raycast_terrain(last_inv_vp, eye, sampler, mouse_x, mouse_y, win_w, win_h, cur_wx, cur_wz)) {
                const float ddx = cur_wx - rmb_drag_wx;
                const float ddz = cur_wz - rmb_drag_wz;
                const float dlen = std::sqrt(ddx * ddx + ddz * ddz);
                if (dlen >= 4.0f) {
                    float dir_x = ddx / dlen, dir_z = ddz / dlen;
                    if (current_formation == FormationType::Line) {
                        const float px = -dir_z; const float pz = dir_x;
                        dir_x = px; dir_z = pz;
                    }
                    const float sp = std::clamp(dlen / static_cast<float>(std::min<u32>(hud.selection().count, 10u)), 4.5f, 14.0f);
                    const float cx = 0.5f * (rmb_drag_wx + cur_wx);
                    const float cz = 0.5f * (rmb_drag_wz + cur_wz);
                    const u32 preview_n = std::min<u32>(hud.selection().count, 32u);
                    for (u32 si = 0u; si < preview_n; ++si) {
                        float fx = cx, fz = cz;
                        bridge::RtsHudController::compute_formation_slot(si, preview_n, cx, cz, dir_x, dir_z, sp, current_formation, fx, fz);
                        float psx = 0.0f, psy = 0.0f;
                        if (project_world_to_screen(last_vp, fx, sampler.height_m(fx, fz) + 0.6f, fz, win_w, win_h, psx, psy)) {
                            hud_gfx.ring(psx, psy, 8.0f, 5.5f, 1.8f, 0.25f, Vec4{1.0f, 0.88f, 0.34f, 0.88f});
                        }
                    }
                }
            }
        }

        // 7m. Global Production Queue Strip (top-left below top bar)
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

            // Idle Citizen & Under-Attack Alert Pills (top-right below top bar)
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
            // Wonder / 70% Territory Victory Countdown Banner
            // Wonder Points & Patriot Respawn HUD telemetry pill (Atmospheric Elevation)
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

        // 7n. F2 Interactive Diplomacy & Empire Scoreboard Modal
        if (diplo_modal_open && snap.match_over == 0u) {
            hud_gfx.rect(0.0f, TOP_BAR_H, static_cast<float>(win_w), static_cast<float>(win_h) - TOP_BAR_H, ui_theme::SCRIM);
            draw_aoe_panel(hud_gfx, dmod_x, dmod_y, dmod_w, dmod_h, ui_theme::ACCENT, ui_theme::SURFACE);
            draw_text_shadow(hud_gfx, dmod_x + 18.0f, dmod_y + 14.0f, 1.55f, ui_theme::TEXT_PRI,
                             "DIPLOMACY & EMPIRE SCOREBOARD  [F2 / ESC CLOSE]");
            draw_close_x_btn(hud_gfx, dmod_x + dmod_w - 34.0f, dmod_y + 8.0f, mouse_x, mouse_y);

            static const char* K_GOV_NAMES[7] = { "NONE", "DESPOTISM", "REPUBLIC", "MONARCHY", "DEMOCRACY", "SOCIALISM", "CAPITALISM" };
            static const char* K_DIP_NAMES[3] = { "[WAR]", "[PEACE]", "[ALLY]" };
            const bool can_trib = (snap.player_resources[0][4] >= 100);
            for (u32 p = 0u; p < static_cast<u32>(active_players) && p < MAX_PLAYERS; ++p) {
                const float ry = dmod_y + 60.0f + static_cast<float>(p) * 52.0f;
                const u8 dip = static_cast<u8>((snap.diplomacy_row[0] >> (p * 2u)) & 3u);
                const float tpct = (static_cast<float>(snap.player_territory_cells[p]) / static_cast<float>(bridge::BRIDGE_OVERLAY_CELLS)) * 100.0f;
                hud_gfx.rect(dmod_x + 14.0f, ry - 4.0f, dmod_w - 28.0f, 44.0f, ui_theme::ELEVATED);
                hud_gfx.rect_outline(dmod_x + 14.0f, ry - 4.0f, dmod_w - 28.0f, 44.0f, 1.0f, ui_theme::BORDER);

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
                float dtx = dmod_x + 22.0f;
                if (p > 0u && hud_gfx.has_art_icons()) {
                    const u32 dcell = (dip == 2u) ? render::HudArtCell::DiploAlliance
                                    : (dip == 1u ? render::HudArtCell::DiploPeace : render::HudArtCell::DiploWar);
                    hud_gfx.art_icon(dmod_x + 20.0f, ry + 4.0f, 24.0f, dcell);
                    dtx += 30.0f;
                }
                draw_text_shadow(hud_gfx, dtx, ry + 2.0f, 1.12f, rcol, row1);
                draw_text_shadow(hud_gfx, dmod_x + 22.0f, ry + 20.0f, 1.00f, Vec4{0.76f, 0.82f, 0.90f, 0.95f}, row2);

                if (p > 0u) {
                    const float btn_y = ry + 4.0f;
                    const float btn_h = 26.0f;
                    auto mk_btn = [&](float bx, float bw, const char* lbl, bool active, bool en, bool acc, Vec4 acc_col) {
                        HudButtonDesc b{};
                        b.x = bx; b.y = btn_y; b.w = bw; b.h = btn_h;
                        b.label = lbl; b.enabled = en; b.active = active;
                        b.hovered = HudRenderer::hit_test(mouse_x, mouse_y, bx, btn_y, bw, btn_h);
                        b.accent = acc; b.accent_color = acc_col;
                        hud_gfx.draw_button(b);
                    };
                    mk_btn(dmod_x + 412.0f, 56.0f,  "ALLY",        dip == 2u, true,     false, Vec4{0.35f, 0.92f, 0.52f, 1.0f});
                    mk_btn(dmod_x + 474.0f, 62.0f,  "PEACE",       dip == 1u, true,     false, Vec4{0.45f, 0.84f, 1.0f, 1.0f});
                    mk_btn(dmod_x + 542.0f, 56.0f,  "WAR",         dip == 0u, true,     true,  Vec4{0.92f, 0.34f, 0.28f, 1.0f});
                    mk_btn(dmod_x + 604.0f, 118.0f, "TRIBUTE +100",false,     can_trib, true,  Vec4{0.96f, 0.82f, 0.34f, 1.0f});
                }
            }
            draw_text_shadow(hud_gfx, dmod_x + 18.0f, dmod_y + dmod_h - 28.0f, 1.02f, Vec4{0.78f, 0.84f, 0.94f, 1.0f},
                             "CLICK ALLY / PEACE / WAR / TRIBUTE (+100 WEALTH) TO UPDATE REAL-TIME DIPLOMACY");
        }

        // 7n-2. F4 Interactive Senate Government Modal
        if (senate_modal_open && snap.match_over == 0u) {
            hud_gfx.rect(0.0f, TOP_BAR_H, static_cast<float>(win_w), static_cast<float>(win_h) - TOP_BAR_H, Vec4{0.02f, 0.03f, 0.05f, 0.54f});
            draw_aoe_panel(hud_gfx, smod_x, smod_y, smod_w, smod_h, Vec4{0.85f, 0.72f, 0.36f, 0.96f}, Vec4{0.05f, 0.07f, 0.12f, 0.96f});
            draw_text_shadow(hud_gfx, smod_x + 18.0f, smod_y + 14.0f, 1.6f, Vec4{0.98f, 0.90f, 0.42f, 1.0f},
                             "SENATE GOVERNMENT COUNCIL  [1..6 OR CLICK - F4 CLOSE]");
            hud_gfx.rect(smod_x + smod_w - 34.0f, smod_y + 8.0f, 26.0f, 24.0f, Vec4{0.48f, 0.16f, 0.16f, 0.95f});
            hud_gfx.rect_outline(smod_x + smod_w - 34.0f, smod_y + 8.0f, 26.0f, 24.0f, 1.5f, Vec4{1.0f, 0.42f, 0.38f, 0.95f});
            draw_text_shadow(hud_gfx, smod_x + smod_w - 26.0f, smod_y + 13.0f, 1.4f, Vec4{1.0f, 0.94f, 0.94f, 1.0f}, "X");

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
            const float col_w = (smod_w - 52.0f) * 0.5f;
            const float row_h = 74.0f;
            for (u32 era = 0u; era < 3u; ++era) {
                for (u32 side = 0u; side < 2u; ++side) {
                    const auto& gc = K_GOV_CARDS[era][side];
                    const float gx = smod_x + 18.0f + static_cast<float>(side) * (col_w + 16.0f);
                    const float gy = smod_y + 74.0f + static_cast<float>(era) * (row_h + 10.0f);
                    const bool is_active = (cur_gov == static_cast<u8>(gc.gov));
                    const bool hov = HudRenderer::hit_test(mouse_x, mouse_y, gx, gy, col_w, row_h);

                    HudButtonDesc gb{};
                    gb.x = gx; gb.y = gy; gb.w = col_w; gb.h = row_h;
                    gb.label = ""; gb.hotkey = gc.hk;
                    gb.icon_idx = hud_gfx.has_art_icons() ? 0xFFFFFFFFu : 28u;
                    gb.enabled = true; gb.active = is_active; gb.hovered = hov;
                    hud_gfx.draw_button(gb);
                    if (hud_gfx.has_art_icons()) {
                        hud_gfx.art_icon(gx + 10.0f, gy + 8.0f, 28.0f, render::HudArtCell::GovDespotism + era * 2u + side);
                    }

                    draw_text_shadow(hud_gfx, gx + 44.0f, gy + 10.0f, 1.30f,
                                     is_active ? Vec4{0.58f, 1.0f, 0.68f, 1.0f} : Vec4{0.98f, 0.94f, 0.80f, 1.0f},
                                     gc.name);
                    draw_text_shadow(hud_gfx, gx + 10.0f, gy + 38.0f, 0.96f, Vec4{0.82f, 0.86f, 0.92f, 0.95f}, gc.desc);
                    if (is_active) {
                        draw_text_shadow(hud_gfx, gx + col_w - 92.0f, gy + 12.0f, 1.02f, Vec4{0.44f, 0.98f, 0.56f, 1.0f}, "ACTIVE");
                    }
                }
            }

            // Active Patriot Hero readout
            bool has_patriot = false;
            i32 patriot_hp = 0;
            const auto& es = world.entities();
            for (u32 d = 0u; d < es.active_count; ++d) {
                if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
                if (es.player_id[d] == 0u && es.archetype_id[d] == ARCHETYPE_PATRIOT) {
                    has_patriot = true;
                    patriot_hp = es.hp[d];
                    break;
                }
            }
            char pbuf[96]{};
            if (has_patriot) {
                std::snprintf(pbuf, sizeof(pbuf), "ACTIVE PATRIOT HERO: FIELDED (HP %d)  +15%% NATION AURA", patriot_hp);
            } else {
                std::snprintf(pbuf, sizeof(pbuf), "ACTIVE PATRIOT HERO: NONE - ENACT A GOVERNMENT TO SPAWN PATRIOT");
            }
            draw_text_shadow(hud_gfx, smod_x + 18.0f, smod_y + smod_h - 38.0f, 1.04f,
                             has_patriot ? Vec4{0.48f, 0.96f, 0.60f, 1.0f} : Vec4{0.95f, 0.82f, 0.42f, 1.0f}, pbuf);

            HudButtonDesc bsen{};
            bsen.x = smod_x + smod_w - 180.0f; bsen.y = smod_y + smod_h - 44.0f;
            bsen.w = 160.0f; bsen.h = 28.0f;
            bsen.label = "BUILD SENATE"; bsen.icon_idx = 29u;
            bsen.enabled = true; bsen.accent = true;
            bsen.hovered = HudRenderer::hit_test(mouse_x, mouse_y, bsen.x, bsen.y, bsen.w, bsen.h);
            hud_gfx.draw_button(bsen);
        }

        // 7o. F10 Interactive Skirmish Setup Lobby Modal (12 Nations + Live Nation Power Preview)
        if (lobby_modal_open && snap.match_over == 0u) {
            hud_gfx.rect(0.0f, TOP_BAR_H, static_cast<float>(win_w), static_cast<float>(win_h) - TOP_BAR_H, ui_theme::SCRIM);
            draw_aoe_panel(hud_gfx, lmod_x, lmod_y, lmod_w, lmod_h, ui_theme::ACCENT, ui_theme::SURFACE);
            draw_text_shadow(hud_gfx, lmod_x + 18.0f, lmod_y + 14.0f, 1.55f, ui_theme::TEXT_PRI,
                             "SKIRMISH SETUP LOBBY  [F10 / ESC CLOSE]");
            draw_close_x_btn(hud_gfx, lmod_x + lmod_w - 34.0f, lmod_y + 8.0f, mouse_x, mouse_y);

            static const char* K_MAP_NAMES[4]   = { "CONTINENTS", "PANGEA", "ARCHIPELAGO", "HIGHLANDS" };
            static const char* K_DIFF_NAMES[4]  = { "EASY", "MODERATE", "TOUGH", "TOUGHER" };
            static const char* K_VMODE_NAMES[3] = { "STANDARD", "CONQUEST", "WONDER/70%" };

            const float vx = lmod_x + 190.0f;
            auto draw_lbtn = [&](float bx, float by, float bw, float bh, const char* lbl, bool active, bool accent = false) {
                HudButtonDesc b{};
                b.x = bx; b.y = by; b.w = bw; b.h = bh;
                b.label = lbl; b.enabled = true; b.active = active; b.accent = accent;
                b.hovered = HudRenderer::hit_test(mouse_x, mouse_y, bx, by, bw, bh);
                b.accent_color = ui_theme::EMERALD;
                hud_gfx.draw_button(b);
            };

            // Row 0: Map Seed / Type
            draw_text_shadow(hud_gfx, lmod_x + 22.0f, lmod_y + 62.0f, 1.12f, ui_theme::TEXT_SEC, "MAP SEED / TYPE:");
            draw_lbtn(vx, lmod_y + 56.0f, 36.0f, 26.0f, "-", false);
            char sbuf[32]{};
            std::snprintf(sbuf, sizeof(sbuf), "%llu", static_cast<unsigned long long>(lobby_cfg.map_seed));
            draw_text_shadow(hud_gfx, vx + 46.0f, lmod_y + 62.0f, 1.12f, ui_theme::ACCENT, sbuf);
            draw_lbtn(vx + 150.0f, lmod_y + 56.0f, 36.0f, 26.0f, "+", false);
            draw_lbtn(vx + 196.0f, lmod_y + 56.0f, 190.0f, 26.0f, K_MAP_NAMES[lobby_cfg.map_type % 4u], false);

            // Row 1: Players (2..4)
            draw_text_shadow(hud_gfx, lmod_x + 22.0f, lmod_y + 102.0f, 1.12f, ui_theme::TEXT_SEC, "PLAYERS (2-4):");
            for (u32 pc = 2u; pc <= 4u; ++pc) {
                char plbl[16]{};
                std::snprintf(plbl, sizeof(plbl), "%uP", pc);
                draw_lbtn(vx + static_cast<float>(pc - 2u) * 70.0f, lmod_y + 96.0f, 62.0f, 26.0f, plbl, lobby_cfg.player_count == pc);
            }

            // Row 2: 12 Nations (2 rows x 6 cols) + Live Nation Power Preview
            const u32 sel_nat = static_cast<u32>(lobby_cfg.player_nation % K_NUM_NATIONS);
            draw_text_shadow(hud_gfx, lmod_x + 22.0f, lmod_y + 140.0f, 1.12f, ui_theme::TEXT_SEC, "NATION (12):");
            draw_text_shadow(hud_gfx, lmod_x + 22.0f, lmod_y + 162.0f, 1.10f, ui_theme::ACCENT, K_NATIONS[sel_nat].name);
            for (u32 ni = 0u; ni < static_cast<u32>(K_NUM_NATIONS); ++ni) {
                const float nx = vx + static_cast<float>(ni % 6u) * 66.0f;
                const float ny = lmod_y + 134.0f + static_cast<float>(ni / 6u) * 30.0f;
                draw_lbtn(nx, ny, 60.0f, 24.0f, K_NATIONS[ni].tag, sel_nat == ni);
            }
            // Live Nation Power Preview Card
            hud_gfx.rect(lmod_x + 22.0f, lmod_y + 196.0f, lmod_w - 44.0f, 34.0f, ui_theme::CANVAS);
            hud_gfx.rect_outline(lmod_x + 22.0f, lmod_y + 196.0f, lmod_w - 44.0f, 34.0f, 1.0f, ui_theme::ACCENT_DIM);
            draw_text_shadow(hud_gfx, lmod_x + 32.0f, lmod_y + 201.0f, 0.96f, ui_theme::ACCENT, K_NATION_POWERS[sel_nat]);
            draw_text_shadow(hud_gfx, lmod_x + 32.0f, lmod_y + 216.0f, 0.92f, ui_theme::TEXT_SEC, K_NATIONS[sel_nat].bonus_desc);

            // Row 3: AI Difficulty
            draw_text_shadow(hud_gfx, lmod_x + 22.0f, lmod_y + 248.0f, 1.12f, ui_theme::TEXT_SEC, "AI DIFFICULTY:");
            for (u32 di = 0u; di < 4u; ++di) {
                draw_lbtn(vx + static_cast<float>(di) * 98.0f, lmod_y + 242.0f, 92.0f, 26.0f,
                          K_DIFF_NAMES[di], lobby_cfg.ai_difficulty == di);
            }

            // Row 4: Starting Age
            draw_text_shadow(hud_gfx, lmod_x + 22.0f, lmod_y + 288.0f, 1.12f, ui_theme::TEXT_SEC, "STARTING AGE:");
            draw_lbtn(vx, lmod_y + 282.0f, 40.0f, 26.0f, "<", false);
            draw_text_shadow(hud_gfx, vx + 52.0f, lmod_y + 288.0f, 1.12f, ui_theme::ACCENT,
                             get_age_spec(lobby_cfg.starting_age % NUM_AGES).name);
            draw_lbtn(vx + 220.0f, lmod_y + 282.0f, 40.0f, 26.0f, ">", false);

            // Row 5: Victory Rules
            draw_text_shadow(hud_gfx, lmod_x + 22.0f, lmod_y + 328.0f, 1.12f, ui_theme::TEXT_SEC, "VICTORY RULES:");
            for (u32 vi = 0u; vi < 3u; ++vi) {
                draw_lbtn(vx + static_cast<float>(vi) * 130.0f, lmod_y + 322.0f, 124.0f, 26.0f,
                          K_VMODE_NAMES[vi], lobby_cfg.victory_rules == vi);
            }

            // Launch New Match CTA
            draw_lbtn(lmod_x + 170.0f, lmod_y + lmod_h - 54.0f, 260.0f, 38.0f, "LAUNCH NEW MATCH", false, true);
        }

        if (main_menu_open) {
            if (hud_gfx.has_title_art()) {
                hud_gfx.title_backdrop(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), Vec4{0.92f, 0.90f, 0.88f, 1.0f});
                hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), Vec4{0.02f, 0.025f, 0.045f, 0.42f});
            } else {
                hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
            }
            const float mw = 430.0f, mh = 438.0f;
            const float mx0 = (static_cast<float>(win_w) - mw) * 0.5f;
            const float my0 = (static_cast<float>(win_h) - mh) * 0.5f;
            draw_aoe_panel(hud_gfx, mx0, my0, mw, mh, ui_theme::ACCENT, ui_theme::CANVAS);
            const float title_w = HudRenderer::text_width("DOMINION 2026", 2.1f);
            draw_text_shadow(hud_gfx, mx0 + (mw - title_w) * 0.5f, my0 + 24.0f, 2.1f, ui_theme::ACCENT, "DOMINION 2026");
            const float sub_w = HudRenderer::text_width("RISE OF NATIONS EDITION  |  12 NATIONS  |  8 AGES", 1.00f);
            draw_text_shadow(hud_gfx, mx0 + (mw - sub_w) * 0.5f, my0 + 60.0f, 1.00f, ui_theme::TEXT_SEC,
                             "RISE OF NATIONS EDITION  |  12 NATIONS  |  8 AGES");
            hud_gfx.rect(mx0 + 36.0f, my0 + 82.0f, mw - 72.0f, 1.0f, ui_theme::BORDER);
            static constexpr const char* K_MM_BTNS[6] = {
                "CONQUER THE WORLD", "QUICK SKIRMISH", "SKIRMISH SETUP", "LOAD / SAVE GAME", "SETTINGS", "QUIT TO DESKTOP"
            };
            const float bx = mx0 + 48.0f, bw = mw - 96.0f, bh = 40.0f;
            for (u32 bi = 0u; bi < 6u; ++bi) {
                const float by = my0 + 102.0f + static_cast<float>(bi) * 48.0f;
                const bool hov = HudRenderer::hit_test(mouse_x, mouse_y, bx, by, bw, bh);
                const Vec4 bg = (bi == 0u)
                    ? (hov ? Vec4{0.26f, 0.21f, 0.09f, 0.98f} : Vec4{0.19f, 0.15f, 0.07f, 0.96f})
                    : (hov ? ui_theme::HOVER : ui_theme::ELEVATED);
                const Vec4 bd = (bi == 0u) ? ui_theme::ACCENT : (hov ? ui_theme::ACCENT_DIM : ui_theme::BORDER);
                hud_gfx.panel(bx, by, bw, bh, bg, bd, (bi == 0u || hov) ? 1.5f : 1.0f);
                const float tw = HudRenderer::text_width(K_MM_BTNS[bi], 1.18f);
                draw_text_shadow(hud_gfx, bx + (bw - tw) * 0.5f, by + 12.0f, 1.18f, ui_theme::TEXT_PRI, K_MM_BTNS[bi]);
            }
        }
        // Click-to-Jump Tactical Alert Feed (left HUD edge above minimap)
        if (!any_modal_open && snap.match_over == 0u && alert_feed.count > 0u) {
            for (u32 ai = 0u; ai < alert_feed.count; ++ai) {
                const auto& al = alert_feed.items[ai];
                const float ax = 8.0f;
                const float ay = minimap_rect.y - 34.0f - static_cast<float>(ai) * 28.0f;
                const bool hov = HudRenderer::hit_test(mouse_x, mouse_y, ax, ay, 256.0f, 24.0f);
                hud_gfx.panel(ax, ay, 256.0f, 24.0f, hov ? ui_theme::HOVER : ui_theme::SURFACE,
                              hov ? al.color : ui_theme::BORDER, 1.0f);
                hud_gfx.rect(ax, ay, 3.0f, 24.0f, al.color);
                draw_text_shadow(hud_gfx, ax + 10.0f, ay + 6.0f, 0.92f, ui_theme::TEXT_PRI, al.text);
            }
        }
        // 14-Wonder Gallery Modal (F12 / WND pill / Citizen WONDER button)
        if (wonders_modal_open && snap.match_over == 0u) {
            hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
            const float ww = 760.0f, wh = 530.0f;
            const float wx0 = (static_cast<float>(win_w) - ww) * 0.5f;
            const float wy0 = (static_cast<float>(win_h) - wh) * 0.5f;
            draw_aoe_panel(hud_gfx, wx0, wy0, ww, wh, ui_theme::ACCENT, ui_theme::SURFACE);
            char whdr[96]{};
            std::snprintf(whdr, sizeof(whdr), "NATIONAL WONDERS  |  YOUR POINTS: %u / %u WP",
                          static_cast<unsigned>(snap.player_wonder_points[0]),
                          static_cast<unsigned>(WONDER_VICTORY_POINTS_REQUIRED));
            draw_text_shadow(hud_gfx, wx0 + 20.0f, wy0 + 18.0f, 1.38f, ui_theme::ACCENT, whdr);
            draw_text_shadow(hud_gfx, wx0 + 20.0f, wy0 + 40.0f, 0.92f, ui_theme::TEXT_SEC,
                             "Click any available Wonder to place it on the map. Reach 8 Wonder Points to trigger Wonder Victory.");
            hud_gfx.panel(wx0 + ww - 34.0f, wy0 + 10.0f, 24.0f, 24.0f, ui_theme::ELEVATED, ui_theme::BORDER, 1.0f);
            draw_text_shadow(hud_gfx, wx0 + ww - 26.0f, wy0 + 15.0f, 1.05f, ui_theme::TEXT_PRI, "X");
            const float col_w = (ww - 48.0f) * 0.5f;
            const float row_h = 60.0f;
            for (u32 wi = 1u; wi <= NUM_WONDER_TYPES; ++wi) {
                const auto wt = static_cast<WonderType>(wi);
                const auto& ws = get_wonder_spec(wt);
                const u32 idx0 = wi - 1u;
                const u32 col = idx0 % 2u;
                const u32 row = idx0 / 2u;
                const float bx = wx0 + 18.0f + static_cast<float>(col) * (col_w + 12.0f);
                const float by = wy0 + 60.0f + static_cast<float>(row) * (row_h + 6.0f);
                const u8 owner = snap.wonder_owner[wi];
                const bool built_by_me = (owner == 0u);
                const bool taken_other = (owner != 0xFFu && owner != 0u);
                const bool age_ok = (snap.player_age[0] >= ws.min_age);
                const bool avail = (!built_by_me && !taken_other && age_ok);
                const bool hov = avail && HudRenderer::hit_test(mouse_x, mouse_y, bx, by, col_w, row_h);
                const Vec4 bg = built_by_me ? Vec4{0.09f, 0.19f, 0.14f, 0.96f}
                              : (hov ? ui_theme::HOVER : (avail ? ui_theme::ELEVATED : ui_theme::CANVAS));
                const Vec4 bd = built_by_me ? ui_theme::EMERALD
                              : (hov ? ui_theme::ACCENT : (taken_other ? ui_theme::CRIMSON : ui_theme::BORDER));
                hud_gfx.panel(bx, by, col_w, row_h, bg, bd, (hov || built_by_me) ? 1.5f : 1.0f);
                char wtitle[64]{};
                std::snprintf(wtitle, sizeof(wtitle), "%s  [+%u WP]", ws.name, static_cast<unsigned>(ws.wonder_points));
                draw_text_shadow(hud_gfx, bx + 10.0f, by + 7.0f, 1.02f, avail ? ui_theme::TEXT_PRI : ui_theme::TEXT_SEC, wtitle);
                draw_text_shadow(hud_gfx, bx + 10.0f, by + 25.0f, 0.88f, ui_theme::TEXT_SEC, wonder_bonus_short(wt));
                char wcost[72]{};
                std::snprintf(wcost, sizeof(wcost), "AGE %u  |  F:%lld T:%lld M:%lld W:%lld",
                              static_cast<unsigned>(ws.min_age + 1u),
                              static_cast<long long>(ws.cost.whole_units(ResourceType::Food)),
                              static_cast<long long>(ws.cost.whole_units(ResourceType::Timber)),
                              static_cast<long long>(ws.cost.whole_units(ResourceType::Metal)),
                              static_cast<long long>(ws.cost.whole_units(ResourceType::Wealth)));
                draw_text_shadow(hud_gfx, bx + 10.0f, by + 42.0f, 0.84f, ui_theme::TEXT_MUTED, wcost);
                const char* badge = built_by_me ? "BUILT" : (taken_other ? "TAKEN" : (age_ok ? "READY" : "LOCKED"));
                const Vec4 bcol = built_by_me ? ui_theme::EMERALD : (taken_other ? ui_theme::CRIMSON : (age_ok ? ui_theme::ACCENT : ui_theme::TEXT_MUTED));
                const float bw_txt = HudRenderer::text_width(badge, 0.86f);
                draw_text_shadow(hud_gfx, bx + col_w - bw_txt - 10.0f, by + 8.0f, 0.86f, bcol, badge);
            }
        }
        // Conquer the World (CTW) 12-Nation Strategic World Map Screen
        if (ctw_modal_open) {
            hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
            const float cw = 840.0f, ch = 560.0f;
            const float cx0 = (static_cast<float>(win_w) - cw) * 0.5f;
            const float cy0 = (static_cast<float>(win_h) - ch) * 0.5f;
            draw_aoe_panel(hud_gfx, cx0, cy0, cw, ch, ui_theme::ACCENT, ui_theme::SURFACE);
            char ctw_hdr[112]{};
            const u32 owned_cnt = bridge::ctw_player_territory_count(ctw_state);
            std::snprintf(ctw_hdr, sizeof(ctw_hdr), "CONQUER THE WORLD  |  %s  |  TURN %u  |  TERRITORIES %u / %u",
                          K_NATIONS[ctw_state.player_nation % K_NUM_NATIONS].name,
                          static_cast<unsigned>(ctw_state.turn_number),
                          owned_cnt, bridge::CTW_VICTORY_TERRITORIES);
            draw_text_shadow(hud_gfx, cx0 + 20.0f, cy0 + 18.0f, 1.32f, ui_theme::ACCENT, ctw_hdr);
            draw_text_shadow(hud_gfx, cx0 + 20.0f, cy0 + 40.0f, 0.92f, ui_theme::TEXT_SEC,
                             ctw_state.campaign_over == 1u ? "WORLD DOMINATION VICTORY! YOUR EMPIRE RULES THE GLOBE."
                             : (ctw_state.campaign_over == 2u ? "CAMPAIGN DEFEAT - START A NEW CAMPAIGN BELOW."
                             : "Select an adjacent enemy territory (emerald outline) and click INVADE to launch battle."));
            hud_gfx.panel(cx0 + cw - 34.0f, cy0 + 10.0f, 24.0f, 24.0f, ui_theme::ELEVATED, ui_theme::BORDER, 1.0f);
            draw_text_shadow(hud_gfx, cx0 + cw - 26.0f, cy0 + 15.0f, 1.05f, ui_theme::TEXT_PRI, "X");

            const float map_x = cx0 + 20.0f, map_y = cy0 + 62.0f, map_w = cw - 40.0f, map_h = 336.0f;
            hud_gfx.panel(map_x, map_y, map_w, map_h, ui_theme::CANVAS, ui_theme::BORDER, 1.0f);

            for (u8 a = 0u; a < bridge::CTW_NUM_TERRITORIES; ++a) {
                const auto& sa = bridge::ctw_territory_spec(a);
                const float ax = map_x + sa.map_x * map_w;
                const float ay = map_y + sa.map_y * map_h;
                for (u8 b = static_cast<u8>(a + 1u); b < bridge::CTW_NUM_TERRITORIES; ++b) {
                    if ((sa.adj_mask & static_cast<u16>(1u << b)) == 0u) continue;
                    const auto& sb_t = bridge::ctw_territory_spec(b);
                    const float bx = map_x + sb_t.map_x * map_w;
                    const float by = map_y + sb_t.map_y * map_h;
                    const bool frontier = (ctw_state.owner[a] == ctw_state.player_nation) != (ctw_state.owner[b] == ctw_state.player_nation);
                    hud_gfx.line(ax, ay, bx, by, frontier ? 1.6f : 1.0f, frontier ? ui_theme::ACCENT_DIM : ui_theme::BORDER);
                }
            }
            for (u8 ti = 0u; ti < bridge::CTW_NUM_TERRITORIES; ++ti) {
                const auto& ts = bridge::ctw_territory_spec(ti);
                const float nx = map_x + ts.map_x * map_w;
                const float ny = map_y + ts.map_y * map_h;
                const bool mine = (ctw_state.owner[ti] == ctw_state.player_nation);
                const bool invadable = bridge::ctw_can_invade(ctw_state, ti);
                const bool sel = (ctw_selected_terr == ti);
                const bool hov = HudRenderer::hit_test(mouse_x, mouse_y, nx - 52.0f, ny - 18.0f, 104.0f, 36.0f);
                const Vec4 bg = mine ? Vec4{0.19f, 0.16f, 0.08f, 0.96f}
                              : (sel ? Vec4{0.14f, 0.24f, 0.18f, 0.98f}
                              : (hov ? ui_theme::HOVER : ui_theme::ELEVATED));
                const Vec4 bd = sel ? ui_theme::EMERALD
                              : (mine ? ui_theme::ACCENT : (invadable ? Vec4{0.25f, 0.78f, 0.56f, 0.85f} : ui_theme::BORDER));
                hud_gfx.panel(nx - 52.0f, ny - 18.0f, 104.0f, 36.0f, bg, bd, (sel || mine || invadable) ? 1.6f : 1.0f);
                draw_text_shadow(hud_gfx, nx - 46.0f, ny - 13.0f, 0.82f, ui_theme::TEXT_PRI, ts.name);
                char nsub[32]{};
                std::snprintf(nsub, sizeof(nsub), "%s [S%u]",
                              K_NATIONS[ctw_state.owner[ti] % K_NUM_NATIONS].name,
                              static_cast<unsigned>(ctw_state.strength[ti]));
                draw_text_shadow(hud_gfx, nx - 46.0f, ny + 2.0f, 0.78f, mine ? ui_theme::ACCENT : ui_theme::TEXT_SEC, nsub);
            }

            const float det_y = map_y + map_h + 10.0f;
            hud_gfx.panel(map_x, det_y, map_w, 86.0f, ui_theme::ELEVATED, ui_theme::BORDER, 1.0f);
            if (ctw_selected_terr < bridge::CTW_NUM_TERRITORIES) {
                const auto& ts = bridge::ctw_territory_spec(ctw_selected_terr);
                const bool inv = bridge::ctw_can_invade(ctw_state, ctw_selected_terr);
                char d1[96]{};
                std::snprintf(d1, sizeof(d1), "%s  |  OWNER: %s  |  STRENGTH: %u / 5",
                              ts.name, K_NATIONS[ctw_state.owner[ctw_selected_terr] % K_NUM_NATIONS].name,
                              static_cast<unsigned>(ctw_state.strength[ctw_selected_terr]));
                draw_text_shadow(hud_gfx, map_x + 14.0f, det_y + 12.0f, 1.10f, ui_theme::TEXT_PRI, d1);
                char d2[96]{};
                std::snprintf(d2, sizeof(d2), "BONUS CARD: %s  |  STATUS: %s",
                              ts.bonus_label,
                              ctw_state.owner[ctw_selected_terr] == ctw_state.player_nation ? "CONTROLLED BY YOU"
                              : (inv ? "READY TO INVADE" : "NOT ADJACENT"));
                draw_text_shadow(hud_gfx, map_x + 14.0f, det_y + 36.0f, 0.94f, inv ? ui_theme::EMERALD : ui_theme::TEXT_SEC, d2);
                char d3[112]{};
                std::snprintf(d3, sizeof(d3), "W:%u L:%u  |  SPY OPS:%u  |  NUKE CD:%u  |  TENSION:%u  |  RAZED:%u",
                              static_cast<unsigned>(ctw_state.battles_won),
                              static_cast<unsigned>(ctw_state.battles_lost),
                              static_cast<unsigned>(ctw_state.spy_ops_used),
                              static_cast<unsigned>(ctw_state.nuke_cooldown),
                              static_cast<unsigned>(ctw_state.armageddon_tension),
                              static_cast<unsigned>(ctw_state.raze_count));
                draw_text_shadow(hud_gfx, map_x + 14.0f, det_y + 58.0f, 0.86f, ui_theme::TEXT_MUTED, d3);
                const bool enemy_t = (ctw_state.owner[ctw_selected_terr] != ctw_state.player_nation);
                const bool can_spy = enemy_t && (ctw_state.strength[ctw_selected_terr] > 1u);
                const bool can_nuke = enemy_t && (ctw_state.turn_number >= 4u) && (ctw_state.nuke_cooldown == 0u);
                auto draw_ops_btn = [&](float bx, float by, float bw, float bh, const char* lbl, bool en, Vec4 col) {
                    HudButtonDesc ob{};
                    ob.x = bx; ob.y = by; ob.w = bw; ob.h = bh;
                    ob.label = lbl; ob.enabled = en; ob.accent = en; ob.accent_color = col;
                    ob.hovered = en && HudRenderer::hit_test(mouse_x, mouse_y, bx, by, bw, bh);
                    hud_gfx.draw_button(ob);
                };
                draw_ops_btn(map_x + map_w - 310.0f, det_y + 8.0f, 96.0f,  28.0f, "SPY OPS",  can_spy,  ui_theme::AMBER);
                draw_ops_btn(map_x + map_w - 208.0f, det_y + 8.0f, 100.0f, 28.0f, "NUKE STRK",can_nuke, ui_theme::CRIMSON);
                draw_ops_btn(map_x + map_w - 102.0f, det_y + 8.0f, 92.0f,  28.0f, ctw_raze_mode ? "MODE:RAZE" : "MODE:ANNEX", true, ctw_raze_mode ? ui_theme::CRIMSON : ui_theme::ACCENT);
                if (hud_gfx.has_art_icons()) {
                    hud_gfx.art_icon(map_x + map_w - 306.0f, det_y + 13.0f, 16.0f, render::HudArtCell::CtwSpySabotage);
                    hud_gfx.art_icon(map_x + map_w - 204.0f, det_y + 13.0f, 16.0f, render::HudArtCell::CtwStrategicNuke);
                    hud_gfx.art_icon(map_x + map_w - 98.0f,  det_y + 13.0f, 16.0f, render::HudArtCell::CtwRaze);
                }
            } else {
                draw_text_shadow(hud_gfx, map_x + 14.0f, det_y + 22.0f, 1.05f, ui_theme::TEXT_PRI,
                                 "CLICK ANY TERRITORY ON THE WORLD MAP TO INSPECT ITS GARRISON & BONUS CARD");
                draw_text_shadow(hud_gfx, map_x + 14.0f, det_y + 48.0f, 0.92f, ui_theme::TEXT_SEC,
                                 "Conquer 8 of 12 world regions to achieve World Domination. Each owned territory grants a battle bonus.");
            }

            auto draw_ctw_btn = [&](float bx, float by, float bw, float bh, const char* lbl, bool enabled, bool primary) {
                HudButtonDesc cb{};
                cb.x = bx; cb.y = by; cb.w = bw; cb.h = bh;
                cb.label = lbl; cb.enabled = enabled; cb.accent = primary;
                cb.accent_color = primary ? ui_theme::EMERALD : ui_theme::ACCENT;
                cb.hovered = enabled && HudRenderer::hit_test(mouse_x, mouse_y, bx, by, bw, bh);
                hud_gfx.draw_button(cb);
            };
            const bool can_switch = (ctw_state.turn_number == 1u && ctw_state.battles_won == 0u && ctw_state.battles_lost == 0u);
            draw_ctw_btn(cx0 + 20.0f,  cy0 + ch - 46.0f, 150.0f, 30.0f, "CYCLE NATION", can_switch, false);
            draw_ctw_btn(cx0 + 180.0f, cy0 + ch - 46.0f, 110.0f, 30.0f, "SAVE CTW", true, false);
            draw_ctw_btn(cx0 + 298.0f, cy0 + ch - 46.0f, 110.0f, 30.0f, "LOAD CTW", true, false);
            draw_ctw_btn(cx0 + 416.0f, cy0 + ch - 46.0f, 120.0f, 30.0f, "NEW CAMPAIGN", true, false);
            const bool can_inv_sel = (ctw_selected_terr < bridge::CTW_NUM_TERRITORIES) && bridge::ctw_can_invade(ctw_state, ctw_selected_terr);
            draw_ctw_btn(cx0 + cw - 230.0f, cy0 + ch - 48.0f, 210.0f, 34.0f, "INVADE TERRITORY", can_inv_sel, true);
        }
        if (pause_menu_open) {
            hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
            const float pw = 360.0f, ph = 370.0f;
            const float px0 = (static_cast<float>(win_w) - pw) * 0.5f;
            const float py0 = (static_cast<float>(win_h) - ph) * 0.5f;
            draw_aoe_panel(hud_gfx, px0, py0, pw, ph, ui_theme::ACCENT, ui_theme::SURFACE);
            const float pt_w = HudRenderer::text_width("GAME PAUSED", 1.65f);
            draw_text_shadow(hud_gfx, px0 + (pw - pt_w) * 0.5f, py0 + 20.0f, 1.65f, ui_theme::ACCENT, "GAME PAUSED");
            char psub[64]{};
            const u32 psec = snap.tick / 20u;
            std::snprintf(psub, sizeof(psub), "%s  |  AGE %u  |  %02u:%02u",
                          K_NATIONS[player_nation % K_NUM_NATIONS].name,
                          static_cast<unsigned>(snap.player_age[0] + 1u), psec / 60u, psec % 60u);
            const float psub_w = HudRenderer::text_width(psub, 0.96f);
            draw_text_shadow(hud_gfx, px0 + (pw - psub_w) * 0.5f, py0 + 48.0f, 0.96f, ui_theme::TEXT_SEC, psub);
            static constexpr const char* K_PM_BTNS[6] = {
                "RESUME MATCH", "SAVE / LOAD GAME", "SETTINGS", "SKIRMISH SETUP", "MAIN MENU", "QUIT TO DESKTOP"
            };
            const float bx = px0 + 40.0f, bw = pw - 80.0f, bh = 38.0f;
            for (u32 bi = 0u; bi < 6u; ++bi) {
                const float by = py0 + 74.0f + static_cast<float>(bi) * 46.0f;
                const bool hov = HudRenderer::hit_test(mouse_x, mouse_y, bx, by, bw, bh);
                const Vec4 bg = (bi == 0u)
                    ? (hov ? Vec4{0.26f, 0.21f, 0.09f, 0.98f} : Vec4{0.19f, 0.15f, 0.07f, 0.96f})
                    : (hov ? ui_theme::HOVER : ui_theme::ELEVATED);
                const Vec4 bd = (bi == 0u) ? ui_theme::ACCENT : (hov ? ui_theme::ACCENT_DIM : ui_theme::BORDER);
                hud_gfx.panel(bx, by, bw, bh, bg, bd, (bi == 0u || hov) ? 1.5f : 1.0f);
                const float tw = HudRenderer::text_width(K_PM_BTNS[bi], 1.16f);
                draw_text_shadow(hud_gfx, bx + (bw - tw) * 0.5f, by + 11.0f, 1.16f, ui_theme::TEXT_PRI, K_PM_BTNS[bi]);
            }
        }
        if (settings_modal_open) {
            hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
            const float sw = 480.0f, sh = 340.0f;
            const float sx0 = (static_cast<float>(win_w) - sw) * 0.5f;
            const float sy0 = (static_cast<float>(win_h) - sh) * 0.5f;
            const float vx = sx0 + 230.0f;
            draw_aoe_panel(hud_gfx, sx0, sy0, sw, sh, ui_theme::ACCENT, ui_theme::SURFACE);
            draw_text_shadow(hud_gfx, sx0 + 22.0f, sy0 + 16.0f, 1.5f, ui_theme::TEXT_PRI, "SETTINGS");
            draw_close_x_btn(hud_gfx, sx0 + sw - 36.0f, sy0 + 10.0f, mouse_x, mouse_y);
            auto draw_srow = [&](float ry, const char* lbl, int pct) {
                char buf[32]{};
                std::snprintf(buf, sizeof(buf), "%d%%", pct);
                draw_text_shadow(hud_gfx, sx0 + 24.0f, ry + 6.0f, 1.12f, ui_theme::TEXT_SEC, lbl);
                const bool hm = HudRenderer::hit_test(mouse_x, mouse_y, vx, ry, 36.0f, 26.0f);
                const bool hp = HudRenderer::hit_test(mouse_x, mouse_y, vx + 140.0f, ry, 36.0f, 26.0f);
                hud_gfx.panel(vx, ry, 36.0f, 26.0f, hm ? ui_theme::HOVER : ui_theme::ELEVATED, hm ? ui_theme::ACCENT : ui_theme::BORDER, 1.0f);
                draw_text_shadow(hud_gfx, vx + 13.0f, ry + 6.0f, 1.15f, ui_theme::TEXT_PRI, "-");
                // Visual volume track + numeric readout
                hud_gfx.rect(vx + 44.0f, ry + 18.0f, 88.0f, 4.0f, ui_theme::CANVAS);
                hud_gfx.rect(vx + 44.0f, ry + 18.0f, 88.0f * std::clamp(static_cast<float>(pct) / 100.0f, 0.0f, 1.0f), 4.0f, ui_theme::ACCENT);
                draw_text_shadow(hud_gfx, vx + 68.0f, ry + 2.0f, 1.06f, ui_theme::ACCENT, buf);
                hud_gfx.panel(vx + 140.0f, ry, 36.0f, 26.0f, hp ? ui_theme::HOVER : ui_theme::ELEVATED, hp ? ui_theme::ACCENT : ui_theme::BORDER, 1.0f);
                draw_text_shadow(hud_gfx, vx + 153.0f, ry + 6.0f, 1.15f, ui_theme::TEXT_PRI, "+");
            };
            draw_srow(sy0 + 70.0f,  "MASTER VOLUME:", static_cast<int>(setting_master_vol * 100.0f + 0.5f));
            draw_srow(sy0 + 114.0f, "MUSIC VOLUME:",  static_cast<int>(setting_music_vol  * 100.0f + 0.5f));
            draw_srow(sy0 + 158.0f, "SFX VOLUME:",    static_cast<int>(setting_sfx_vol    * 100.0f + 0.5f));
            draw_text_shadow(hud_gfx, sx0 + 24.0f, sy0 + 208.0f, 1.12f, ui_theme::TEXT_SEC, "EDGE SCROLL:");
            const bool he = HudRenderer::hit_test(mouse_x, mouse_y, vx, sy0 + 202.0f, 176.0f, 26.0f);
            hud_gfx.panel(vx, sy0 + 202.0f, 176.0f, 26.0f, he ? ui_theme::HOVER : ui_theme::ELEVATED,
                          setting_edge_scroll ? ui_theme::EMERALD : ui_theme::BORDER, 1.0f);
            draw_text_shadow(hud_gfx, vx + 58.0f, sy0 + 208.0f, 1.10f,
                             setting_edge_scroll ? ui_theme::EMERALD : ui_theme::TEXT_MUTED, setting_edge_scroll ? "ENABLED" : "DISABLED");
            char csbuf[32]{};
            std::snprintf(csbuf, sizeof(csbuf), "%.2fx", setting_cam_speed);
            draw_text_shadow(hud_gfx, sx0 + 24.0f, sy0 + 252.0f, 1.12f, ui_theme::TEXT_SEC, "CAMERA SPEED:");
            const bool hc = HudRenderer::hit_test(mouse_x, mouse_y, vx, sy0 + 246.0f, 176.0f, 26.0f);
            hud_gfx.panel(vx, sy0 + 246.0f, 176.0f, 26.0f, hc ? ui_theme::HOVER : ui_theme::ELEVATED, hc ? ui_theme::ACCENT : ui_theme::BORDER, 1.0f);
            draw_text_shadow(hud_gfx, vx + 68.0f, sy0 + 252.0f, 1.10f, ui_theme::ACCENT, csbuf);
            const bool hcl = HudRenderer::hit_test(mouse_x, mouse_y, sx0 + 150.0f, sy0 + sh - 50.0f, 180.0f, 34.0f);
            hud_gfx.panel(sx0 + 150.0f, sy0 + sh - 50.0f, 180.0f, 34.0f,
                          hcl ? Vec4{0.26f, 0.21f, 0.09f, 0.98f} : Vec4{0.19f, 0.15f, 0.07f, 0.96f}, ui_theme::ACCENT, 1.5f);
            draw_text_shadow(hud_gfx, sx0 + 210.0f, sy0 + sh - 40.0f, 1.18f, ui_theme::TEXT_PRI, "CLOSE");
        }
        if (saveload_modal_open) {
            hud_gfx.rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h), ui_theme::SCRIM);
            const float sw = 520.0f, sh = 380.0f;
            const float sx0 = (static_cast<float>(win_w) - sw) * 0.5f;
            const float sy0 = (static_cast<float>(win_h) - sh) * 0.5f;
            draw_aoe_panel(hud_gfx, sx0, sy0, sw, sh, ui_theme::ACCENT, ui_theme::SURFACE);
            draw_text_shadow(hud_gfx, sx0 + 22.0f, sy0 + 16.0f, 1.5f, ui_theme::TEXT_PRI, "SAVE / LOAD MATCH (LZ4)");
            draw_close_x_btn(hud_gfx, sx0 + sw - 36.0f, sy0 + 10.0f, mouse_x, mouse_y);
            for (u32 si = 0u; si < 6u; ++si) {
                const float ry = sy0 + 66.0f + static_cast<float>(si) * 42.0f;
                FILE* tf = std::fopen(K_SAVE_SLOTS[si], "rb");
                const bool exists = (tf != nullptr);
                if (tf) std::fclose(tf);
                hud_gfx.rect(sx0 + 18.0f, ry - 2.0f, sw - 36.0f, 32.0f, ui_theme::ELEVATED);
                hud_gfx.rect_outline(sx0 + 18.0f, ry - 2.0f, sw - 36.0f, 32.0f, 1.0f, ui_theme::BORDER);
                char slbl[64]{};
                std::snprintf(slbl, sizeof(slbl), "%s  [%s]", K_SAVE_SLOTS[si], exists ? "SAVED" : "EMPTY");
                draw_text_shadow(hud_gfx, sx0 + 26.0f, ry + 7.0f, 1.06f,
                                 exists ? ui_theme::TEXT_PRI : ui_theme::TEXT_MUTED, slbl);
                const bool hs = HudRenderer::hit_test(mouse_x, mouse_y, sx0 + 300.0f, ry, 92.0f, 28.0f);
                hud_gfx.panel(sx0 + 300.0f, ry, 92.0f, 28.0f,
                              hs ? Vec4{0.10f, 0.25f, 0.17f, 0.98f} : Vec4{0.07f, 0.18f, 0.12f, 0.95f},
                              hs ? ui_theme::EMERALD : Vec4{0.204f, 0.827f, 0.478f, 0.65f}, 1.0f);
                draw_text_shadow(hud_gfx, sx0 + 328.0f, ry + 7.0f, 1.08f, ui_theme::TEXT_PRI, "SAVE");
                const bool hl = exists && HudRenderer::hit_test(mouse_x, mouse_y, sx0 + 402.0f, ry, 92.0f, 28.0f);
                hud_gfx.panel(sx0 + 402.0f, ry, 92.0f, 28.0f,
                              exists ? (hl ? ui_theme::HOVER : ui_theme::SURFACE) : ui_theme::CANVAS,
                              exists ? (hl ? ui_theme::ACCENT : ui_theme::ACCENT_DIM) : ui_theme::BORDER, 1.0f);
                draw_text_shadow(hud_gfx, sx0 + 430.0f, ry + 7.0f, 1.08f,
                                 exists ? ui_theme::TEXT_PRI : ui_theme::TEXT_MUTED, "LOAD");
            }
            const bool hcl = HudRenderer::hit_test(mouse_x, mouse_y, sx0 + 170.0f, sy0 + sh - 46.0f, 180.0f, 32.0f);
            hud_gfx.panel(sx0 + 170.0f, sy0 + sh - 46.0f, 180.0f, 32.0f,
                          hcl ? Vec4{0.26f, 0.21f, 0.09f, 0.98f} : Vec4{0.19f, 0.15f, 0.07f, 0.96f}, ui_theme::ACCENT, 1.5f);
            draw_text_shadow(hud_gfx, sx0 + 230.0f, sy0 + sh - 37.0f, 1.16f, ui_theme::TEXT_PRI, "CLOSE");
        }
        hud_gfx.flush(shader_lib);

        frame_ring.end_frame();
        ctx.swap();
        frame_count++;

        if (now - last_title_t >= perf_freq / 4) {
            char title_buf[256]{};
            hud.format_hud_status(snap, 0u, title_buf, sizeof(title_buf));
            SDL_SetWindowTitle(ctx.window(), title_buf);
            last_title_t = now;
        }
        if (frames_limit > 0u && frame_count >= frames_limit) quit = true;
    }

    if (!record_replay_path.empty()) {
        FILE* rf = std::fopen(record_replay_path.c_str(), "wb");
        if (rf) {
            std::fprintf(rf, "DN26_REPLAY seed=%llu players=%d ticks=%u checkpoints=%llu\n",
                         static_cast<unsigned long long>(seed), active_players,
                         world.state().current_tick, static_cast<unsigned long long>(replay_checkpoints.size()));
            for (const auto& cp : replay_checkpoints) {
                std::fprintf(rf, "tick=%u hash=0x%016llx\n", cp.first, static_cast<unsigned long long>(cp.second));
            }
            std::fclose(rf);
            RON_LOG_INFO("Wrote replay log to %s (%llu checkpoints)", record_replay_path.c_str(), static_cast<unsigned long long>(replay_checkpoints.size()));
        }
    }

    if (audio_stream) SDL_DestroyAudioStream(audio_stream);
    job_sys.shutdown();
    engine_mem.shutdown_all();
    return 0;
}
