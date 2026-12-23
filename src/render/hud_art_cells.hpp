#pragma once

#include "core/types.hpp"

namespace ron::render {

inline constexpr u32 HUD_ART_GRID_N = 8u;
inline constexpr u32 HUD_ART_CELLS  = HUD_ART_GRID_N * HUD_ART_GRID_N; // 64 icons (128x128 each in 1024x1024)

// Sprint 19: Named 8x8 runtime HUD art atlas cells (assets/source/ui_icons_2026.ppm)
namespace HudArtCell {
    inline constexpr u32 ResFood          = 0u;
    inline constexpr u32 ResTimber        = 1u;
    inline constexpr u32 ResMetal         = 2u;
    inline constexpr u32 ResOil           = 3u;
    inline constexpr u32 ResWealth        = 4u;
    inline constexpr u32 ResKnowledge     = 5u;
    inline constexpr u32 TacTownAlarm     = 6u;
    inline constexpr u32 ArmageddonClock  = 7u;
    inline constexpr u32 TacHighGround    = 8u;
    inline constexpr u32 TacCraterCover   = 9u;
    inline constexpr u32 TacEntrenched    = 10u;
    inline constexpr u32 TacGeneralCmd    = 11u;
    inline constexpr u32 TacSpyEspionage  = 12u;
    inline constexpr u32 TacCarrierAir    = 13u;
    inline constexpr u32 WeatherClear     = 14u;
    inline constexpr u32 WeatherRain      = 15u;
    inline constexpr u32 WeatherBlizzard  = 16u;
    inline constexpr u32 WeatherFog       = 17u;
    inline constexpr u32 CmdAttackMove    = 18u;
    inline constexpr u32 CmdHoldGround    = 19u;
    inline constexpr u32 CmdForcedMarch   = 20u;
    inline constexpr u32 CmdAmbush        = 21u;
    inline constexpr u32 CmdSpyBribe      = 22u;
    inline constexpr u32 CmdArmedMilitia  = 23u;
    inline constexpr u32 AgeAncient       = 24u; // 24..31 = Ages I..VIII
    inline constexpr u32 GovDespotism     = 32u; // 32..37 = 6 Senate Ideologies
    inline constexpr u32 AgeAdvance       = 38u;
    inline constexpr u32 SupplyLogistics  = 39u;
    inline constexpr u32 TechMilitary     = 40u;
    inline constexpr u32 TechCivic        = 41u;
    inline constexpr u32 TechCommerce     = 42u;
    inline constexpr u32 TechScience      = 43u;
    inline constexpr u32 DiploAlliance    = 44u;
    inline constexpr u32 DiploWar         = 45u;
    inline constexpr u32 DiploPeace       = 46u;
    inline constexpr u32 CtwSpySabotage   = 47u;
    inline constexpr u32 CtwStrategicNuke = 48u;
    inline constexpr u32 CtwRaze          = 49u;
    inline constexpr u32 WonderPyramids   = 50u; // 50..55 = 6 National Wonders
    inline constexpr u32 UnitLegionary    = 56u; // 56..63 = 8 Signature Units
} // namespace HudArtCell

inline constexpr void hud_art_icon_uv(u32 cell_0_to_63, float& u0, float& v0, float& u1, float& v1) noexcept {
    const u32 c = cell_0_to_63 & 63u;
    const float step = 1.0f / static_cast<float>(HUD_ART_GRID_N);
    u0 = static_cast<float>(c % HUD_ART_GRID_N) * step + 0.002f;
    v0 = static_cast<float>(c / HUD_ART_GRID_N) * step + 0.002f;
    u1 = u0 + step - 0.004f;
    v1 = v0 + step - 0.004f;
}

} // namespace ron::render
