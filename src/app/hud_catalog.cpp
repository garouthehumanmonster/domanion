// DOMINION 2026 — HUD Catalog Implementation (Ticket T0.5 / VS-04)

#include "app/hud_catalog.hpp"
#include "render/hud_art_cells.hpp"

#include <cstdio>

namespace ron::app {

const NationSpec K_NATIONS[K_NUM_NATIONS] = {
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

const char* const K_NATION_POWERS[K_NUM_NATIONS] = {
    "POWER OF CAESAR: -10% INFANTRY COST, +10% SPEED & FORTIFIED BORDERS",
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

const char* building_short_name(BuildingType bt) noexcept {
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

const char* unit_counter_hint(u16 arch) noexcept {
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

const char* unit_archetype_name(u16 arch) noexcept {
    switch (arch) {
        case 0u:                        return "INFANTRY";
        case 1u:                        return "CAVALRY";
        case 2u:                        return "ARMOR / MBT";
        case 3u:                        return "SHORAD";
        case 4u:                        return "UCAV DRONE";
        case 5u:                        return "FPV SWARM";
        case ARCHETYPE_SUPPLY_WAGON:    return "SUPPLY WGN";
        case 7u:                        return "FIGHTER";
        case ARCHETYPE_CITIZEN:         return "CITIZEN";
        case ARCHETYPE_CARAVAN:         return "CARAVAN";
        case ARCHETYPE_GENERAL:         return "GENERAL";
        case ARCHETYPE_PATRIOT:         return "PATRIOT";
        case ARCHETYPE_SPY:             return "SPY";
        case ARCHETYPE_SCOUT:           return "SCOUT";
        case ARCHETYPE_WARSHIP:         return "WARSHIP";
        case ARCHETYPE_SUBMARINE:       return "SUBMARINE";
        case ARCHETYPE_BOMBER:          return "BOMBER";
        case ARCHETYPE_UNIQUE:          return "UNIQUE UNIT";
        case ARCHETYPE_MERCHANT:        return "MERCHANT";
        case ARCHETYPE_FISHING_BOAT:    return "FISHING BOAT";
        case ARCHETYPE_NAVAL_TRANSPORT: return "TRANSPORT";
        case ARCHETYPE_SCHOLAR:         return "SCHOLAR";
        default:                        return "UNIT";
    }
}

u32 unit_archetype_icon(u16 arch) noexcept {
    switch (arch) {
        case 0u:                        return 4u;
        case 1u:                        return 5u;
        case 2u:                        return 5u;
        case 3u:                        return 6u;
        case 4u:                        return 8u;
        case 5u:                        return 9u;
        case ARCHETYPE_SUPPLY_WAGON:    return 12u;
        case 7u:                        return 8u;
        case ARCHETYPE_CITIZEN:         return 11u;
        case ARCHETYPE_CARAVAN:         return 17u;
        case ARCHETYPE_GENERAL:         return 28u;
        case ARCHETYPE_PATRIOT:         return 28u;
        case ARCHETYPE_SPY:             return 13u;
        case ARCHETYPE_SCOUT:           return 7u;
        case ARCHETYPE_WARSHIP:         return 29u;
        case ARCHETYPE_SUBMARINE:       return 10u;
        case ARCHETYPE_BOMBER:          return 8u;
        case ARCHETYPE_UNIQUE:          return 28u;
        case ARCHETYPE_MERCHANT:        return 17u;
        case ARCHETYPE_FISHING_BOAT:    return 14u;
        case ARCHETYPE_NAVAL_TRANSPORT: return 29u;
        case ARCHETYPE_SCHOLAR:         return 18u;
        default:                        return 4u;
    }
}

const char* selection_context_header(bridge::SelectionContext ctx, u8 build_page) noexcept {
    switch (ctx) {
        case bridge::SelectionContext::Citizen:       return (build_page == 0u) ? "CITIZEN  [ECON 1/2]" : "CITIZEN  [MIL 2/2]";
        case bridge::SelectionContext::CityCenter:    return "CITY CENTER";
        case bridge::SelectionContext::Barracks:      return "BARRACKS";
        case bridge::SelectionContext::ArmorFactory:  return "ARMOR FACTORY";
        case bridge::SelectionContext::Dock:          return "NAVAL DOCK";
        case bridge::SelectionContext::Airbase:       return "AIRBASE";
        case bridge::SelectionContext::Market:        return "MARKET";
        case bridge::SelectionContext::MilitaryUnit:  return "MILITARY ORDERS";
        case bridge::SelectionContext::OtherBuilding: return "BUILDING";
        case bridge::SelectionContext::None:          return "EMPIRE COMMAND";
    }
    return "COMMAND";
}

u32 command_action_art_cell(bridge::CommandCardAction act) noexcept {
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
        case A::SelectCapital:      return C::TechCivic;
        case A::BuildCity:          return C::AgeAncient;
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
        case A::SelectIdleCitizen:
        case A::TrainCitizen:
        case A::RepairBuilding:     return C::CmdArmedMilitia;
        case A::BuildBarracks:      return C::TechMilitary;
        case A::UpgradeCity:        return C::TechCivic;
        case A::ToggleCitizenPage:  return C::TechMilitary;
        case A::StanceDefensive:    return C::TacEntrenched;
        case A::CycleFormation:     return C::TacGeneralCmd;
        case A::GuardVip:           return C::CmdHoldGround;
        case A::GeneralDecoy:       return C::CmdAmbush;
        case A::Ungarrison:         return C::SupplyLogistics;
        case A::StanceAggressive:   return C::CmdAttackMove;
        case A::StanceRaid:         return C::CmdForcedMarch;
        case A::StanceHoldFire:     return C::TacHighGround;
        case A::StopUnits:          return C::CmdHoldGround;
        case A::SetRallyPoint:      return C::CmdAttackMove;
        default:                    return 0xFFFFFFFFu;
    }
}

const char* tech_display_name(u8 tech_id) noexcept {
    static const char* const K_NAMES[NUM_TECHS] = {
        "CITY STATE",       "EMPIRE",            "FEDERALISM",     "UNITED NATIONS",
        "ART OF WAR",       "MERCENARIES",       "STANDING ARMY",  "GLOBAL CMD",
        "BARTER",           "COINAGE",           "BANKING",        "GLOBAL TRADE",
        "WRITING",          "PRINTING",          "SCIENTIFIC",     "COMPUTING",
        "ARTIFICIAL INTEL", "GLOBAL PROSPERITY", "MISSILE SHIELD", "WORLD GOVERNMENT",
        "CROP ROTATION",    "SAWMILL",           "BLAST FURNACE",  "CRACKING TOWER",
    };
    return (tech_id < NUM_TECHS) ? K_NAMES[tech_id] : "TECH";
}

void format_bundle_cost(const ResourceBundle& b, char* buf, size_t cap) noexcept {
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

const char* wonder_bonus_short(WonderType wt) noexcept {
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

render::Vec4 era_accent_color(u8 age) noexcept {
    // Atmospheric Elevation era-adaptive accent (WCAG AA >= 4.5:1 on #08090e obsidian)
    if (age >= 6u) return render::Vec4{0.34f, 0.86f, 0.96f, 1.0f}; // Modern / Information: Tactical Cyan-Steel
    if (age >= 4u) return render::Vec4{0.94f, 0.72f, 0.30f, 1.0f}; // Enlightenment / Industrial: Industrial Amber
    if (age >= 2u) return render::Vec4{0.88f, 0.72f, 0.33f, 1.0f}; // Medieval / Gunpowder: Burnished Brass
    return render::Vec4{0.84f, 0.62f, 0.38f, 1.0f};                // Ancient / Classical: Warm Bronze
}

} // namespace ron::app
