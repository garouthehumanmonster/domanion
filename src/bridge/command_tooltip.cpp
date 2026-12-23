#include "bridge/hud_audio.hpp"
#include "sim/buildings_tech.hpp"
#include "sim/economy_territory.hpp"
#include "sim/warfare_fow.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ron::bridge {

namespace {
const char* age_roman(u8 age_idx) noexcept {
    static const char* K_ROMAN[NUM_AGES] = { "I", "II", "III", "IV", "V", "VI", "VII", "VIII" };
    return K_ROMAN[(age_idx < NUM_AGES) ? age_idx : (NUM_AGES - 1u)];
}

const char* resource_upper_name(u32 r) noexcept {
    static const char* K_RES[NUM_RESOURCES] = { "FOOD", "TIMBER", "METAL", "OIL", "WEALTH", "KNOWLEDGE" };
    return K_RES[(r < NUM_RESOURCES) ? r : 0u];
}

void copy_str(char* dst, usize cap, const char* src) noexcept {
    if (!dst || cap == 0u) return;
    std::snprintf(dst, cap, "%s", src ? src : "");
}

bool check_bundle_afford(
    const i64 res[NUM_RESOURCES],
    const ResourceBundle& cost,
    char* out_reason,
    usize reason_cap) noexcept
{
    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
        const i64 req = cost.milli[r] / ECON_MILLI_UNIT;
        if (req > 0 && res[r] < req) {
            if (out_reason && reason_cap > 0u) {
                const i64 deficit = req - res[r];
                std::snprintf(out_reason, reason_cap, "NEED %lld %s",
                              static_cast<long long>(deficit), resource_upper_name(r));
            }
            return false;
        }
    }
    return true;
}

void fill_tooltip_costs(CommandCardTooltip& tip, const ResourceBundle& cost) noexcept {
    tip.has_cost = false;
    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
        tip.cost[r] = cost.milli[r] / ECON_MILLI_UNIT;
        if (tip.cost[r] > 0) tip.has_cost = true;
    }
}

u16 archetype_for_train_action(CommandCardAction action, u8 cur_age) noexcept {
    switch (action) {
        case CommandCardAction::TrainCitizen:     return ARCHETYPE_CITIZEN;
        case CommandCardAction::TrainInfantry:    return ARCHETYPE_INFANTRY;
        case CommandCardAction::TrainLightInf:    return ARCHETYPE_UNIQUE;
        case CommandCardAction::TrainScout:       return ARCHETYPE_SCOUT;
        case CommandCardAction::TrainGeneral:     return ARCHETYPE_GENERAL;
        case CommandCardAction::TrainSpy:         return ARCHETYPE_SPY;
        case CommandCardAction::TrainCavalry:     return (cur_age >= 5u) ? ARCHETYPE_MBT : ARCHETYPE_CAVALRY;
        case CommandCardAction::TrainLightArmor:  return ARCHETYPE_CAVALRY;
        case CommandCardAction::TrainArtillery:   return ARCHETYPE_MBT;
        case CommandCardAction::TrainMbt:         return ARCHETYPE_MBT;
        case CommandCardAction::TrainSupplyWagon: return ARCHETYPE_SUPPLY_WAGON;
        case CommandCardAction::TrainShorad:      return ARCHETYPE_SHORAD;
        case CommandCardAction::TrainFishingBoat: return ARCHETYPE_FISHING_BOAT;
        case CommandCardAction::TrainTransport:   return ARCHETYPE_NAVAL_TRANSPORT;
        case CommandCardAction::TrainWarship:     return ARCHETYPE_WARSHIP;
        case CommandCardAction::TrainSubmarine:   return ARCHETYPE_SUBMARINE;
        case CommandCardAction::TrainFighter:     return ARCHETYPE_FIGHTER;
        case CommandCardAction::TrainBomber:      return ARCHETYPE_BOMBER;
        case CommandCardAction::TrainHelo:        return ARCHETYPE_UCAV;
        case CommandCardAction::TrainUcav:        return ARCHETYPE_UCAV;
        case CommandCardAction::TrainFpvSwarm:    return ARCHETYPE_FPV;
        case CommandCardAction::TrainCaravan:     return ARCHETYPE_CARAVAN;
        case CommandCardAction::TrainMerchant:    return ARCHETYPE_MERCHANT;
        case CommandCardAction::TrainScholar:     return ARCHETYPE_SCHOLAR;
        default:                                  return 0xFFFFu;
    }
}

BuildingType building_for_build_action(CommandCardAction action) noexcept {
    switch (action) {
        case CommandCardAction::BuildCity:         return BuildingType::CityCenter;
        case CommandCardAction::BuildFarm:         return BuildingType::Farm;
        case CommandCardAction::BuildLumber:       return BuildingType::LumberCamp;
        case CommandCardAction::BuildMine:         return BuildingType::Mine;
        case CommandCardAction::BuildOilWell:      return BuildingType::OilWell;
        case CommandCardAction::BuildMarket:       return BuildingType::Market;
        case CommandCardAction::BuildUniversity:   return BuildingType::University;
        case CommandCardAction::BuildSenate:       return BuildingType::Senate;
        case CommandCardAction::BuildDock:         return BuildingType::Dock;
        case CommandCardAction::BuildWonder:       return BuildingType::Wonder;
        case CommandCardAction::BuildBarracks:     return BuildingType::Barracks;
        case CommandCardAction::BuildArmorFactory: return BuildingType::ArmorFactory;
        case CommandCardAction::BuildAirbase:      return BuildingType::Airbase;
        case CommandCardAction::BuildFort:         return BuildingType::Fort;
        case CommandCardAction::BuildSilo:         return BuildingType::MissileSilo;
        case CommandCardAction::BuildGranary:      return BuildingType::Granary;
        case CommandCardAction::BuildLumberMill:   return BuildingType::LumberMill;
        case CommandCardAction::BuildSmelter:      return BuildingType::Smelter;
        case CommandCardAction::BuildTemple:       return BuildingType::Temple;
        case CommandCardAction::BuildRefinery:     return BuildingType::Refinery;
        default:                                   return BuildingType::Count;
    }
}

} // namespace

void RtsHudController::build_command_tooltip(
    const RenderSnapshot& snap,
    u8 local_player_id,
    CommandCardAction action,
    CommandCardTooltip& out_tooltip) const noexcept
{
    out_tooltip = CommandCardTooltip{};
    const u8 pid    = (local_player_id < MAX_PLAYERS) ? local_player_id : 0u;
    const i64* res  = snap.player_resources[pid];
    const u8 age    = snap.player_age[pid];
    const u64 tmask = snap.player_tech_mask[pid];
    const bool pop_ok = (snap.player_pop_used[pid] < snap.player_pop_cap[pid]);

    // 1. Building placement actions
    const BuildingType bt = building_for_build_action(action);
    if (bt != BuildingType::Count) {
        const BuildingSpec& sp = get_building_spec(bt);
        out_tooltip.min_age = sp.min_age;
        fill_tooltip_costs(out_tooltip, sp.cost);

        switch (bt) {
            case BuildingType::CityCenter:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "CITY CENTER");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "C");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Expands borders, +50 Pop Cap, trains Citizens");
                break;
            case BuildingType::Farm:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "FARM");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Steady Food income (+45/min)");
                break;
            case BuildingType::LumberCamp:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LUMBER CAMP");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "L");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Harvests Timber (+45/min) near forests");
                break;
            case BuildingType::Mine:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "MINE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "M");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Extracts Metal (+40/min) from ore veins");
                break;
            case BuildingType::OilWell:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "OIL WELL");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "O");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Pumps Oil (+45/min) for Armor & Air");
                break;
            case BuildingType::Market:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "MARKET");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "K");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "+50 Wealth/min, Trade Caravans & Commodity Exchange");
                break;
            case BuildingType::University:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "UNIVERSITY");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "U");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Generates Knowledge (+45/min) for Age & Techs");
                break;
            case BuildingType::Senate:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SENATE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "S");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Unlocks 6 Governments [F4] & Patriot Hero");
                break;
            case BuildingType::Dock:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "DOCK");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "D");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Coastal harbor: Warships, Transports & Submarines");
                break;
            case BuildingType::Wonder:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "NATIONAL WONDER");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "W");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Empire-wide bonus & Wonder Victory countdown");
                break;
            case BuildingType::Barracks:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "BARRACKS");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "B");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Trains Infantry, Scouts, Generals & Spies");
                break;
            case BuildingType::ArmorFactory:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "ARMOR FACTORY");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "A");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Builds MBTs, Light Armor, Artillery, Supply & SHORAD");
                break;
            case BuildingType::Airbase:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "AIRBASE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "I");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Launches Fighters, Bombers, Helos, UCAVs & FPVs");
                break;
            case BuildingType::Fort:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "FORT / TOWER");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "T");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Border stronghold, garrison fire & General training");
                break;
            case BuildingType::MissileSilo:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "MISSILE SILO");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "X");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Arms strategic nuclear ICBMs (-1 Armageddon Clock)");
                break;
            case BuildingType::Granary:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "GRANARY");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "N");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Boosts city Farm Food output by +20% (stacks up to 3)");
                break;
            case BuildingType::LumberMill:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LUMBER MILL");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "J");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Boosts city Timber output by +20% & reinforces structures");
                break;
            case BuildingType::Smelter:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SMELTER");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Boosts city Metal output by +20% (requires Age II)");
                break;
            case BuildingType::Temple:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "TEMPLE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "P");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Pushes borders (+24m) & adds Taxation Wealth from territory %");
                break;
            case BuildingType::Refinery:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "REFINERY");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Y");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Boosts empire-wide Oil output by +33% (requires Age VI)");
                break;
            case BuildingType::Count:
                break;
        }

        if (age < sp.min_age) {
            out_tooltip.enabled = false;
            std::snprintf(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason),
                          "REQUIRES AGE %s", age_roman(sp.min_age));
        } else if (!check_bundle_afford(res, sp.cost, out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason))) {
            out_tooltip.enabled = false;
        } else {
            out_tooltip.enabled = true;
        }
        return;
    }

    // 2. Unit training actions
    const u16 arch = archetype_for_train_action(action, age);
    if (arch != 0xFFFFu) {
        const UnitTrainSpec& us = get_unit_train_spec(arch);
        out_tooltip.min_age = us.min_age;
        fill_tooltip_costs(out_tooltip, us.cost);

        switch (action) {
            case CommandCardAction::TrainCitizen:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "CITIZEN");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "K");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Gathers resources & constructs buildings 3x faster");
                break;
            case CommandCardAction::TrainInfantry:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "HEAVY INFANTRY");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Q");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Counters Cavalry/Armor; captures weakened Cities");
                break;
            case CommandCardAction::TrainLightInf: {
                const NationUniqueUnitSpec& uus = get_nation_unique_unit_spec(snap.player_nation[pid]);
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), uus.name);
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "W");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), uus.perk_label);
                break;
            }
            case CommandCardAction::TrainScout:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SCOUT");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "High speed & LOS; detects stealth & claims Ruins");
                break;
            case CommandCardAction::TrainGeneral:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "GENERAL");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "R");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "38m command aura; Forced March, Entrench & Ambush");
                break;
            case CommandCardAction::TrainSpy:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SPY");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "T");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Stealth agent; Bribe, Informer & Sabotage");
                break;
            case CommandCardAction::TrainCavalry:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), (age >= 5u) ? "MAIN BATTLE TANK" : "CAVALRY / ARMOR");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Q");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Crushes Light Infantry & Siege; weak vs Heavy Inf");
                break;
            case CommandCardAction::TrainLightArmor:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LIGHT ARMOR / RECON");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "W");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Fast flanker & raider against economy & ranged");
                break;
            case CommandCardAction::TrainArtillery:
            case CommandCardAction::TrainMbt:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "ARTILLERY / HEAVY SIEGE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Heavy siege firepower vs Buildings & Forts (2.5x)");
                break;
            case CommandCardAction::TrainSupplyWagon:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SUPPLY WAGON");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "R");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "48m anti-attrition shield & field healing (+4 HP/s)");
                break;
            case CommandCardAction::TrainShorad:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LASER SHORAD / AA");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "T");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Counters Air & jams FPV swarms within 100m");
                break;
            case CommandCardAction::TrainFishingBoat:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "FISHING BOAT");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Q");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Naval coastal vessel; gathers Food on sea shoals");
                break;
            case CommandCardAction::TrainTransport:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "NAVAL TRANSPORT");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "W");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Ferries ground forces across bays & oceans");
                break;
            case CommandCardAction::TrainWarship:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), (age >= 7u) ? "SUPERCARRIER" : "WARSHIP / FRIGATE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint),
                         (age >= 7u) ? "Mobile airbase: auto-launches up to 2 Fighters every 15s"
                                     : "Surface combatant; counters Transports & coastal targets");
                break;
            case CommandCardAction::TrainSubmarine:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SUBMARINE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "R");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Stealth hunter; 2.0x torpedo damage vs Warships");
                break;
            case CommandCardAction::TrainFighter:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STEALTH FIGHTER");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Q");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Air-superiority interceptor; counters Bombers & UCAVs");
                break;
            case CommandCardAction::TrainBomber:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STRATEGIC BOMBER");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "W");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Heavy air strike vs Buildings & Fortifications");
                break;
            case CommandCardAction::TrainHelo:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "ATTACK HELO");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Low-altitude anti-armor gunship; weak vs SHORAD");
                break;
            case CommandCardAction::TrainUcav:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STRIKE UCAV");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "R");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Unmanned precision strike drone");
                break;
            case CommandCardAction::TrainFpvSwarm:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "FPV DRONE SWARM");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "T");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Cheap top-attack loitering swarm; countered by EW");
                break;
            case CommandCardAction::TrainCaravan:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "TRADE CARAVAN");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Q");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Generates continuous Wealth between friendly Cities");
                break;
            case CommandCardAction::TrainMerchant:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "MERCHANT");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "W");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Claims Rare Resources for empire-wide buffs");
                break;
            case CommandCardAction::TrainScholar:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "UNIVERSITY SCHOLAR");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "S");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Garrisons in University (+10 Knowledge/min, max 7)");
                break;
            default:
                break;
        }

        if (age < us.min_age) {
            out_tooltip.enabled = false;
            std::snprintf(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason),
                          "REQUIRES AGE %s", age_roman(us.min_age));
        } else if ((tmask & us.required_tech_mask) != us.required_tech_mask) {
            out_tooltip.enabled = false;
            copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "REQUIRES SCIENCE IV");
        } else if (!pop_ok) {
            out_tooltip.enabled = false;
            copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "POPULATION CAP REACHED");
        } else if (!check_bundle_afford(res, us.cost, out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason))) {
            out_tooltip.enabled = false;
        } else {
            out_tooltip.enabled = true;
        }
        return;
    }

    // 3. Special / Modal / Market / Stance / Hero ability actions
    switch (action) {
        case CommandCardAction::AdvanceAge:
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "G");
            if (age + 1u < NUM_AGES) {
                const AgeSpec& next_a = get_age_spec(static_cast<u8>(age + 1u));
                std::snprintf(out_tooltip.title, sizeof(out_tooltip.title), "ADVANCE TO %s", next_a.name);
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Upgrades units & buildings, expands Pop & Borders");
                out_tooltip.min_age = age;
                fill_tooltip_costs(out_tooltip, next_a.advance_cost);
                out_tooltip.enabled = check_bundle_afford(res, next_a.advance_cost,
                                                          out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason));
            } else {
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "INFORMATION AGE");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Maximum historical age reached");
                copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "MAX AGE REACHED");
                out_tooltip.enabled = false;
            }
            break;

        case CommandCardAction::ToggleCitizenPage:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title),
                     (citizen_build_page_ == 0u) ? "MILITARY BUILDINGS" : "ECONOMY BUILDINGS");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Tab");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Switch Citizen construction page");
            out_tooltip.enabled = true;
            break;

        case CommandCardAction::RepairBuilding:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "REPAIR BUILDING");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "R");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Send selected Citizens to repair nearest damaged structure");
            out_tooltip.enabled = true;
            break;

        case CommandCardAction::TownAlarm:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "TOWN ALARM BELL");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+B");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Garrison nearby Citizens into Cities for defensive fire");
            out_tooltip.enabled = true;
            break;

        case CommandCardAction::UpgradeCity:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "UPGRADE CITY (CIVIC)");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "V");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Researches next Civic tier to expand City borders");
            {
                static constexpr u8 K_CIVIC[4] = { TechBit::Civic1, TechBit::Civic2, TechBit::Civic3, TechBit::Civic4 };
                bool found = false;
                for (u8 cid : K_CIVIC) {
                    if ((tmask & (1ull << cid)) == 0ull) {
                        found = true;
                        const TechSpec& ts = get_tech_spec(cid);
                        out_tooltip.min_age = ts.min_age;
                        fill_tooltip_costs(out_tooltip, ts.cost);
                        if (age < ts.min_age) {
                            std::snprintf(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason),
                                          "REQUIRES AGE %s", age_roman(ts.min_age));
                        } else {
                            out_tooltip.enabled = check_bundle_afford(res, ts.cost,
                                                                      out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason));
                        }
                        break;
                    }
                }
                if (!found) {
                    copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "ALL CIVIC TIERS RESEARCHED");
                }
            }
            break;

        case CommandCardAction::SetRallyPoint:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SET RALLY POINT");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Y");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Click map to direct newly trained units");
            out_tooltip.enabled = true;
            break;

        case CommandCardAction::Ungarrison:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "UNGARRISON ALL");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "U");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Deploy all units garrisoned inside this structure");
            out_tooltip.enabled = true;
            break;

        case CommandCardAction::MarketBuyFood:
        case CommandCardAction::MarketBuyTimber:
        case CommandCardAction::MarketBuyMetal:
        case CommandCardAction::MarketBuyOil: {
            const u32 comm = (action == CommandCardAction::MarketBuyFood) ? 0u
                           : (action == CommandCardAction::MarketBuyTimber ? 1u
                           : (action == CommandCardAction::MarketBuyMetal ? 2u : 3u));
            const i32 price = snap.player_market_price[pid][comm];
            std::snprintf(out_tooltip.title, sizeof(out_tooltip.title), "BUY 100 %s", resource_upper_name(comm));
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Purchase 100 units at live Market Wealth price");
            out_tooltip.cost[static_cast<u32>(ResourceType::Wealth)] = price;
            out_tooltip.has_cost = true;
            out_tooltip.min_age = (comm == 3u) ? 5u : 0u;
            if (comm == 3u && age < 5u) {
                copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "REQUIRES AGE VI");
            } else if (res[static_cast<u32>(ResourceType::Wealth)] < price) {
                std::snprintf(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason),
                              "NEED %lld WEALTH", static_cast<long long>(price - res[static_cast<u32>(ResourceType::Wealth)]));
            } else {
                out_tooltip.enabled = true;
            }
            break;
        }

        case CommandCardAction::MarketSellFood:
        case CommandCardAction::MarketSellTimber:
        case CommandCardAction::MarketSellMetal:
        case CommandCardAction::MarketSellOil: {
            const u32 comm = (action == CommandCardAction::MarketSellFood) ? 0u
                           : (action == CommandCardAction::MarketSellTimber ? 1u
                           : (action == CommandCardAction::MarketSellMetal ? 2u : 3u));
            const i32 sell_wl = (snap.player_market_price[pid][comm] * 80) / 100;
            std::snprintf(out_tooltip.title, sizeof(out_tooltip.title), "SELL 100 %s (+%d WL)", resource_upper_name(comm), sell_wl);
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Liquidate 100 units for immediate Wealth");
            out_tooltip.cost[comm] = MARKET_LOT_UNITS;
            out_tooltip.has_cost = true;
            out_tooltip.min_age = (comm == 3u) ? 5u : 0u;
            if (comm == 3u && age < 5u) {
                copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "REQUIRES AGE VI");
            } else if (res[comm] < MARKET_LOT_UNITS) {
                std::snprintf(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason),
                              "NEED %lld %s", static_cast<long long>(MARKET_LOT_UNITS - res[comm]), resource_upper_name(comm));
            } else {
                out_tooltip.enabled = true;
            }
            break;
        }

        case CommandCardAction::StanceAggressive:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STANCE: AGGRESSIVE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+E");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Pursue and engage all nearby hostiles freely");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::StanceDefensive:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STANCE: DEFENSIVE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+G");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Engage in range with short leash pursuit");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::StanceHoldGround:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STANCE: HOLD GROUND");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+H");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Never chase; hold position and fire in range");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::StanceHoldFire:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STANCE: HOLD FIRE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+F");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Suppress auto-fire for stealth ambushes");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::StanceRaid:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STANCE: RAID");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+R");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Prioritize enemy Citizens, Caravans & Supply Wagons");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::StanceRaze:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STANCE: RAZE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+Z");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Prioritize enemy Cities and Structures");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::CycleFormation:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "CYCLE FORMATION");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+V");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Cycle Line / Wedge / Box / Column for RMB-drag");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::GuardVip:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "GUARD VIP");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "R");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Escort General, Patriot, Caravan or Supply Wagon");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::AttackMoveMode:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "ATTACK-MOVE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "A");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Advance to target engaging all enemies along the way");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::GeneralForcedMarch:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "FORCED MARCH");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "40 Craft: +35% army movement speed for 8 seconds");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::GeneralEntrench:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "ENTRENCH");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F7");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "35 Craft: Fortify nearby infantry (-30% damage taken)");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::GeneralAmbush:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "AMBUSH");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F8");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "45 Craft: Cloak nearby friendly units in stealth");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::GeneralDecoy:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "DECOY SQUAD");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "50 Craft: Deploy 2 decoy units to draw enemy fire");
            out_tooltip.enabled = false;
            copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "REQUIRES SELECTED GENERAL");
            break;
        case CommandCardAction::SpyToggleCloak:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STEALTH CLOAK");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Toggle Spy stealth invisibility");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::SpyBribe:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SPY BRIBE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F7");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "60 Craft: Convert nearby enemy unit to your side");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::SpyInformer:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SPY INFORMER");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F8");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Reveal enemy vision around target");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::SpySabotage:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SPY SABOTAGE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "45 Craft: Heavily damage enemy structure or vehicle");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::LaunchNuke:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LAUNCH NUCLEAR ICBM");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "N");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Devastating blast (-1 Armageddon Clock)");
            out_tooltip.min_age = 6u;
            if (age < 6u) {
                copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "REQUIRES AGE VII");
            } else if (snap.armageddon_clock == 0u) {
                copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "ARMAGEDDON EXHAUSTED");
            } else {
                out_tooltip.enabled = true;
            }
            break;
        case CommandCardAction::StopUnits:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STOP");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "S");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Halt all current orders");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::SelectIdleCitizen:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SELECT IDLE CITIZEN");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), ".");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Cycle & focus next idle Citizen");
            out_tooltip.enabled = (snap.player_idle_citizens[pid] > 0u);
            if (!out_tooltip.enabled) {
                copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "NO IDLE CITIZENS");
            }
            break;
        case CommandCardAction::SelectCapital:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SELECT CAPITAL");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Home");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Select and center camera on your Capital City");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::OpenTechTree:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LIBRARY TECH TREE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Tab");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Research Civic, Military, Commerce, Science & Future Techs");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::OpenDiplomacy:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "DIPLOMACY & SCORE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F2");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Manage Alliances, Peace, War & Send Tribute");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::OpenSenateModal:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SENATE GOVERNMENTS");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F4");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Choose Government pair & deploy Patriot Hero");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::OpenWondersModal:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "NATIONAL WONDERS");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F6");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Browse & build 14 unique Wonders (8 WP wins)");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::BuildGranary:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "GRANARY");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "N");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "+20% Food gather rate & +20% Farm output near city");
            break;
        case CommandCardAction::BuildLumberMill:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LUMBER MILL");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "J");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "+20% Timber gather rate & +15% building durability");
            break;
        case CommandCardAction::BuildSmelter:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SMELTER");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "+20% Metal gather rate & military logistics boost");
            break;
        case CommandCardAction::BuildTemple:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "TEMPLE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "P");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "+12 m border push + Taxation Wealth from territory");
            break;
        case CommandCardAction::BuildRefinery:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "REFINERY");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Y");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Empire-wide +33% Oil gather rate (Age VI+)");
            break;
        case CommandCardAction::TrainScholar:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "UNIVERSITY SCHOLAR");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "S");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Garrisons in University (+10 Knowledge/min, max 7)");
            break;
        default:
            break;
    }
}


} // namespace ron::bridge
