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
const char* resource_upper_name(u32 r) noexcept {
    static const char* K_RES[NUM_RESOURCES] = { "FOOD", "TIMBER", "METAL", "OIL", "WEALTH", "KNOWLEDGE" };
    return K_RES[(r < NUM_RESOURCES) ? r : 0u];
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

} // namespace

u32 RtsHudController::action_icon_index(CommandCardAction action) noexcept {
    switch (action) {
        case CommandCardAction::BuildFarm:         return 14u; // res_food
        case CommandCardAction::BuildLumber:       return 15u; // res_timber
        case CommandCardAction::BuildMine:         return 16u; // res_metal
        case CommandCardAction::BuildOilWell:      return 19u; // res_oil
        case CommandCardAction::BuildMarket:       return 17u; // res_wealth
        case CommandCardAction::BuildUniversity:   return 18u; // res_knowledge
        case CommandCardAction::BuildCity:         return 29u; // ui_square_ring
        case CommandCardAction::BuildSenate:       return 28u; // ui_star
        case CommandCardAction::BuildDock:         return 8u;  // sym_naval
        case CommandCardAction::BuildWonder:       return 28u; // ui_star
        case CommandCardAction::BuildBarracks:     return 4u;  // sym_infantry
        case CommandCardAction::BuildArmorFactory: return 5u;  // sym_armor
        case CommandCardAction::BuildAirbase:      return 7u;  // sym_air
        case CommandCardAction::BuildFort:         return 26u; // ui_shield
        case CommandCardAction::BuildSilo:         return 10u; // sym_missile
        case CommandCardAction::ToggleCitizenPage: return 22u; // ui_swap
        case CommandCardAction::RepairBuilding:    return 11u; // sym_engineer
        case CommandCardAction::AdvanceAge:        return 21u; // ui_arrow_up
        case CommandCardAction::TrainCitizen:      return 11u; // sym_engineer
        case CommandCardAction::TownAlarm:         return 27u; // ui_bell/alert
        case CommandCardAction::UpgradeCity:       return 21u; // ui_arrow_up
        case CommandCardAction::SetRallyPoint:     return 25u; // ui_flag/pin
        case CommandCardAction::Ungarrison:        return 23u; // ui_exit
        case CommandCardAction::TrainInfantry:     return 4u;  // sym_infantry
        case CommandCardAction::TrainLightInf:     return 4u;  // sym_infantry
        case CommandCardAction::TrainScout:        return 9u;  // sym_recon
        case CommandCardAction::TrainGeneral:      return 28u; // ui_star
        case CommandCardAction::TrainSpy:          return 9u;  // sym_recon
        case CommandCardAction::TrainCavalry:      return 5u;  // sym_armor
        case CommandCardAction::TrainLightArmor:   return 5u;  // sym_armor
        case CommandCardAction::TrainArtillery:    return 6u;  // sym_artillery
        case CommandCardAction::TrainMbt:          return 5u;  // sym_armor
        case CommandCardAction::TrainSupplyWagon:  return 12u; // sym_supply
        case CommandCardAction::TrainShorad:       return 6u;  // sym_artillery/AA
        case CommandCardAction::TrainFishingBoat:  return 14u; // res_food
        case CommandCardAction::TrainTransport:    return 8u;  // sym_naval
        case CommandCardAction::TrainWarship:      return 8u;  // sym_naval
        case CommandCardAction::TrainSubmarine:    return 8u;  // sym_naval
        case CommandCardAction::TrainFighter:      return 7u;  // sym_air
        case CommandCardAction::TrainBomber:       return 7u;  // sym_air
        case CommandCardAction::TrainHelo:         return 7u;  // sym_air
        case CommandCardAction::TrainUcav:         return 7u;  // sym_air
        case CommandCardAction::TrainFpvSwarm:     return 7u;  // sym_air
        case CommandCardAction::TrainCaravan:      return 17u; // res_wealth
        case CommandCardAction::TrainMerchant:     return 17u; // res_wealth
        case CommandCardAction::MarketBuyFood:
        case CommandCardAction::MarketSellFood:    return 14u;
        case CommandCardAction::MarketBuyTimber:
        case CommandCardAction::MarketSellTimber:  return 15u;
        case CommandCardAction::MarketBuyMetal:
        case CommandCardAction::MarketSellMetal:   return 16u;
        case CommandCardAction::MarketBuyOil:
        case CommandCardAction::MarketSellOil:     return 19u;
        case CommandCardAction::StanceAggressive:  return 20u; // sword/attack
        case CommandCardAction::StanceDefensive:   return 26u; // shield
        case CommandCardAction::StanceHoldGround:  return 29u; // hold
        case CommandCardAction::StanceHoldFire:    return 24u; // cross
        case CommandCardAction::StanceRaid:        return 17u; // raid econ
        case CommandCardAction::StanceRaze:        return 10u; // raze
        case CommandCardAction::CycleFormation:    return 22u;
        case CommandCardAction::GuardVip:          return 26u;
        case CommandCardAction::AttackMoveMode:    return 20u;
        case CommandCardAction::GeneralForcedMarch:return 21u;
        case CommandCardAction::GeneralEntrench:   return 26u;
        case CommandCardAction::GeneralAmbush:     return 9u;
        case CommandCardAction::GeneralDecoy:      return 28u;
        case CommandCardAction::SpyToggleCloak:    return 9u;
        case CommandCardAction::SpyBribe:          return 17u;
        case CommandCardAction::SpyInformer:       return 18u;
        case CommandCardAction::SpySabotage:       return 10u;
        case CommandCardAction::LaunchNuke:        return 10u;
        case CommandCardAction::StopUnits:         return 24u;
        case CommandCardAction::SelectIdleCitizen: return 11u;
        case CommandCardAction::SelectCapital:     return 29u;
        case CommandCardAction::OpenTechTree:      return 18u;
        case CommandCardAction::OpenDiplomacy:     return 28u;
        case CommandCardAction::OpenSenateModal:   return 28u;
        case CommandCardAction::BuildGranary:      return 0u;
        case CommandCardAction::BuildLumberMill:   return 1u;
        case CommandCardAction::BuildSmelter:      return 2u;
        case CommandCardAction::BuildTemple:       return 28u;
        case CommandCardAction::BuildRefinery:     return 3u;
        case CommandCardAction::TrainScholar:      return 5u;
        case CommandCardAction::OpenWondersModal:  return 28u;
        case CommandCardAction::None:              return 31u;
    }
    return 31u;
}

SelectionContext RtsHudController::primary_selection_context(
    const RenderSnapshot& snap,
    u8 local_player_id) const noexcept
{
    if (selection_.count == 0u) return SelectionContext::None;

    const u32 bcount = (snap.building_count <= BRIDGE_MAX_BUILDINGS) ? snap.building_count : BRIDGE_MAX_BUILDINGS;
    const u32 ecount = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;

    // Resolve primary selected handle (respecting subgroup focus if active)
    EntityHandle primary = selection_.handles[0];
    if (active_subgroup_arch_ != 0xFFFFu) {
        for (u32 i = 0u; i < ecount; ++i) {
            if (!selection_.contains(snap.entity_handles[i])) continue;
            if (snap.entities[i].model() == active_subgroup_arch_) {
                primary = snap.entity_handles[i];
                break;
            }
        }
    }

    auto map_building_ctx = [](BuildingType bt) noexcept -> SelectionContext {
        switch (bt) {
            case BuildingType::CityCenter:   return SelectionContext::CityCenter;
            case BuildingType::Barracks:     return SelectionContext::Barracks;
            case BuildingType::ArmorFactory: return SelectionContext::ArmorFactory;
            case BuildingType::Dock:         return SelectionContext::Dock;
            case BuildingType::Airbase:      return SelectionContext::Airbase;
            case BuildingType::Market:       return SelectionContext::Market;
            default:                         return SelectionContext::OtherBuilding;
        }
    };

    for (u32 b = 0u; b < bcount; ++b) {
        if (snap.buildings[b].player_id == local_player_id &&
            snap.buildings[b].mirror_handle == primary) {
            return map_building_ctx(static_cast<BuildingType>(snap.buildings[b].type_id));
        }
    }

    for (u32 i = 0u; i < ecount; ++i) {
        if (snap.entity_handles[i] != primary) continue;
        if (snap.entities[i].owner() != static_cast<u32>(local_player_id)) return SelectionContext::None;
        const u32 arch = snap.entities[i].model();
        if (arch >= 100u && arch < 100u + static_cast<u32>(BuildingType::Count)) {
            return map_building_ctx(static_cast<BuildingType>(arch - 100u));
        }
        if (arch == ARCHETYPE_CITIZEN) return SelectionContext::Citizen;
        return SelectionContext::MilitaryUnit;
    }

    return SelectionContext::None;
}

void RtsHudController::build_command_card(
    const RenderSnapshot& snap,
    u8 local_player_id,
    CommandCardSlot out_slots[HUD_COMMAND_CARD_SLOTS]) const noexcept
{
    for (u32 i = 0u; i < HUD_COMMAND_CARD_SLOTS; ++i) {
        out_slots[i] = CommandCardSlot{};
    }

    const u8 pid   = (local_player_id < MAX_PLAYERS) ? local_player_id : 0u;
    const i64* res = snap.player_resources[pid];
    const u8 age   = snap.player_age[pid];
    const u64 tmask = snap.player_tech_mask[pid];
    const bool pop_ok = (snap.player_pop_used[pid] < snap.player_pop_cap[pid]);

    auto can_afford_bundle = [&](const ResourceBundle& cost) -> bool {
        return check_bundle_afford(res, cost, nullptr, 0u);
    };

    auto can_build = [&](BuildingType bt) -> bool {
        const BuildingSpec& sp = get_building_spec(bt);
        return age >= sp.min_age && can_afford_bundle(sp.cost);
    };

    auto can_train_arch = [&](u16 arch) -> bool {
        const UnitTrainSpec& us = get_unit_train_spec(arch);
        return pop_ok &&
               age >= us.min_age &&
               ((tmask & us.required_tech_mask) == us.required_tech_mask) &&
               can_afford_bundle(us.cost);
    };

    auto set_slot = [&](u32 idx, const char* label, const char* hk, CommandCardAction act, bool en, bool active = false) {
        if (idx >= HUD_COMMAND_CARD_SLOTS) return;
        out_slots[idx] = CommandCardSlot{ label, hk, act, en, active, action_icon_index(act) };
    };

    const bool can_age = (age + 1u < NUM_AGES) &&
                         can_afford_bundle(get_age_spec(static_cast<u8>(age + 1u)).advance_cost);

    const SelectionContext ctx = primary_selection_context(snap, pid);

    switch (ctx) {
        case SelectionContext::Citizen:
            if (citizen_build_page_ == 0u) {
                // Page 1 — Economy / Civic
                set_slot(0,  "CITY",     "C",   CommandCardAction::BuildCity,         can_build(BuildingType::CityCenter),  build_mode_ && pending_build_ == BuildingType::CityCenter);
                set_slot(1,  "FARM",     "F",   CommandCardAction::BuildFarm,         can_build(BuildingType::Farm),        build_mode_ && pending_build_ == BuildingType::Farm);
                set_slot(2,  "LUMBER",   "L",   CommandCardAction::BuildLumber,       can_build(BuildingType::LumberCamp),  build_mode_ && pending_build_ == BuildingType::LumberCamp);
                set_slot(3,  "MINE",     "M",   CommandCardAction::BuildMine,         can_build(BuildingType::Mine),        build_mode_ && pending_build_ == BuildingType::Mine);
                set_slot(4,  "OIL WELL", "O",   CommandCardAction::BuildOilWell,      can_build(BuildingType::OilWell),     build_mode_ && pending_build_ == BuildingType::OilWell);
                set_slot(5,  "MARKET",   "K",   CommandCardAction::BuildMarket,       can_build(BuildingType::Market),      build_mode_ && pending_build_ == BuildingType::Market);
                set_slot(6,  "UNIV",     "U",   CommandCardAction::BuildUniversity,   can_build(BuildingType::University),  build_mode_ && pending_build_ == BuildingType::University);
                set_slot(7,  "SENATE",   "S",   CommandCardAction::BuildSenate,       can_build(BuildingType::Senate),      build_mode_ && pending_build_ == BuildingType::Senate);
                set_slot(8,  "DOCK",     "D",   CommandCardAction::BuildDock,         can_build(BuildingType::Dock),        build_mode_ && pending_build_ == BuildingType::Dock);
                set_slot(9,  "WONDER",   "W",   CommandCardAction::BuildWonder,       can_build(BuildingType::Wonder),      build_mode_ && pending_build_ == BuildingType::Wonder);
                set_slot(10, "MILITARY", "Tab", CommandCardAction::ToggleCitizenPage, true,                                 false);
                set_slot(11, "REPAIR",   "R",   CommandCardAction::RepairBuilding,    true,                                 false);
            } else {
                // Page 2 — Military
                set_slot(0,  "BARRACKS", "B",   CommandCardAction::BuildBarracks,     can_build(BuildingType::Barracks),     build_mode_ && pending_build_ == BuildingType::Barracks);
                set_slot(1,  "ARMOR",    "A",   CommandCardAction::BuildArmorFactory, can_build(BuildingType::ArmorFactory), build_mode_ && pending_build_ == BuildingType::ArmorFactory);
                set_slot(2,  "AIRBASE",  "I",   CommandCardAction::BuildAirbase,      can_build(BuildingType::Airbase),      build_mode_ && pending_build_ == BuildingType::Airbase);
                set_slot(3,  "FORT",     "T",   CommandCardAction::BuildFort,         can_build(BuildingType::Fort),         build_mode_ && pending_build_ == BuildingType::Fort);
                set_slot(4,  "SILO",     "X",   CommandCardAction::BuildSilo,         can_build(BuildingType::MissileSilo),  build_mode_ && pending_build_ == BuildingType::MissileSilo);
                set_slot(5,  "GRANARY",  "N",   CommandCardAction::BuildGranary,      can_build(BuildingType::Granary),      build_mode_ && pending_build_ == BuildingType::Granary);
                set_slot(6,  "LUMB MILL","J",   CommandCardAction::BuildLumberMill,   can_build(BuildingType::LumberMill),   build_mode_ && pending_build_ == BuildingType::LumberMill);
                set_slot(7,  "SMELTER",  "E",   CommandCardAction::BuildSmelter,      can_build(BuildingType::Smelter),      build_mode_ && pending_build_ == BuildingType::Smelter);
                set_slot(8,  "TEMPLE",   "P",   CommandCardAction::BuildTemple,       can_build(BuildingType::Temple),       build_mode_ && pending_build_ == BuildingType::Temple);
                set_slot(9,  "REFINERY", "Y",   CommandCardAction::BuildRefinery,     can_build(BuildingType::Refinery),     build_mode_ && pending_build_ == BuildingType::Refinery);
                set_slot(11, "ECONOMY",  "Tab", CommandCardAction::ToggleCitizenPage, true,                                  false);
            }
            break;

        case SelectionContext::CityCenter: {
            bool can_civic = false;
            static constexpr u8 K_CIVIC_BITS[4] = {
                TechBit::Civic1, TechBit::Civic2, TechBit::Civic3, TechBit::Civic4
            };
            for (u8 cid : K_CIVIC_BITS) {
                if ((tmask & (1ull << cid)) == 0ull) {
                    const TechSpec& ts = get_tech_spec(cid);
                    can_civic = (age >= ts.min_age) &&
                                ((tmask & ts.prereq_mask) == ts.prereq_mask) &&
                                can_afford_bundle(ts.cost);
                    break;
                }
            }
            bool has_gar = false;
            const u32 bc = (snap.building_count <= BRIDGE_MAX_BUILDINGS) ? snap.building_count : BRIDGE_MAX_BUILDINGS;
            for (u32 b = 0u; b < bc; ++b) {
                if (snap.buildings[b].player_id == pid &&
                    selection_.contains(snap.buildings[b].mirror_handle) &&
                    snap.buildings[b].garrison_count > 0u) {
                    has_gar = true;
                    break;
                }
            }
            set_slot(0, "CITIZEN",    "K",       CommandCardAction::TrainCitizen,  can_train_arch(ARCHETYPE_CITIZEN), false);
            set_slot(1, "AGE UP",     "G",       CommandCardAction::AdvanceAge,    can_age,                           false);
            set_slot(2, "ALARM",      "Shift+B", CommandCardAction::TownAlarm,     true,                              snap.player_town_alarm[pid] != 0u);
            set_slot(3, "UPGRADE",    "V",       CommandCardAction::UpgradeCity,   can_civic || can_age,              false);
            set_slot(4, "RALLY",      "Y",       CommandCardAction::SetRallyPoint, true,                              rally_mode_);
            set_slot(5, "UNGARRISON", "U",       CommandCardAction::Ungarrison,    has_gar,                           false);
            break;
        }

        case SelectionContext::Barracks:
            set_slot(0, "HEAVY INF", "Q", CommandCardAction::TrainInfantry, can_train_arch(ARCHETYPE_INFANTRY), false);
            set_slot(1, "LIGHT INF", "W", CommandCardAction::TrainLightInf, can_train_arch(ARCHETYPE_UNIQUE),   false);
            set_slot(2, "SCOUT",     "E", CommandCardAction::TrainScout,    can_train_arch(ARCHETYPE_SCOUT),    false);
            set_slot(3, "GENERAL",   "R", CommandCardAction::TrainGeneral,  can_train_arch(ARCHETYPE_GENERAL),  false);
            set_slot(4, "SPY",       "T", CommandCardAction::TrainSpy,      can_train_arch(ARCHETYPE_SPY),      false);
            set_slot(5, "RALLY",     "Y", CommandCardAction::SetRallyPoint, true,                               rally_mode_);
            break;

        case SelectionContext::ArmorFactory:
            set_slot(0, "CAV / MBT", "Q", CommandCardAction::TrainCavalry,     can_train_arch(archetype_for_train_action(CommandCardAction::TrainCavalry, age)), false);
            set_slot(1, "LT ARMOR",  "W", CommandCardAction::TrainLightArmor,  can_train_arch(ARCHETYPE_CAVALRY),      false);
            set_slot(2, "ARTILLERY", "E", CommandCardAction::TrainArtillery,   can_train_arch(ARCHETYPE_MBT),          false);
            set_slot(3, "SUPPLY",    "R", CommandCardAction::TrainSupplyWagon, can_train_arch(ARCHETYPE_SUPPLY_WAGON), false);
            set_slot(4, "SHORAD",    "T", CommandCardAction::TrainShorad,      can_train_arch(ARCHETYPE_SHORAD),       false);
            set_slot(5, "RALLY",     "Y", CommandCardAction::SetRallyPoint,    true,                                   rally_mode_);
            break;

        case SelectionContext::Dock:
            set_slot(0, "FISH BOAT", "Q", CommandCardAction::TrainFishingBoat, can_train_arch(ARCHETYPE_WARSHIP),   false);
            set_slot(1, "TRANSPORT", "W", CommandCardAction::TrainTransport,   can_train_arch(ARCHETYPE_WARSHIP),   false);
            set_slot(2, "WARSHIP",   "E", CommandCardAction::TrainWarship,     can_train_arch(ARCHETYPE_WARSHIP),   false);
            set_slot(3, "SUBMARINE", "R", CommandCardAction::TrainSubmarine,   can_train_arch(ARCHETYPE_SUBMARINE), false);
            set_slot(4, "RALLY",     "Y", CommandCardAction::SetRallyPoint,    true,                                rally_mode_);
            break;

        case SelectionContext::Airbase:
            set_slot(0, "FIGHTER",   "Q", CommandCardAction::TrainFighter,  can_train_arch(ARCHETYPE_FIGHTER), false);
            set_slot(1, "BOMBER",    "W", CommandCardAction::TrainBomber,   can_train_arch(ARCHETYPE_BOMBER),  false);
            set_slot(2, "HELO",      "E", CommandCardAction::TrainHelo,     can_train_arch(ARCHETYPE_UCAV),    false);
            set_slot(3, "UCAV",      "R", CommandCardAction::TrainUcav,     can_train_arch(ARCHETYPE_UCAV),    false);
            set_slot(4, "FPV SWARM", "T", CommandCardAction::TrainFpvSwarm, can_train_arch(ARCHETYPE_FPV),     false);
            set_slot(5, "RALLY",     "Y", CommandCardAction::SetRallyPoint, true,                              rally_mode_);
            break;

        case SelectionContext::Market: {
            const i64 wealth = res[static_cast<u32>(ResourceType::Wealth)];
            const i32* mp    = snap.player_market_price[pid];
            set_slot(0, "CARAVAN",  "Q", CommandCardAction::TrainCaravan,     can_train_arch(ARCHETYPE_CARAVAN), false);
            set_slot(1, "MERCHANT", "W", CommandCardAction::TrainMerchant,    can_train_arch(ARCHETYPE_CARAVAN), false);
            set_slot(2, "BUY FD",   "",  CommandCardAction::MarketBuyFood,    wealth >= mp[0],                   false);
            set_slot(3, "SELL FD",  "",  CommandCardAction::MarketSellFood,   res[0] >= MARKET_LOT_UNITS,        false);
            set_slot(4, "BUY TM",   "",  CommandCardAction::MarketBuyTimber,  wealth >= mp[1],                   false);
            set_slot(5, "SELL TM",  "",  CommandCardAction::MarketSellTimber, res[1] >= MARKET_LOT_UNITS,        false);
            set_slot(6, "BUY MT",   "",  CommandCardAction::MarketBuyMetal,   wealth >= mp[2],                   false);
            set_slot(7, "SELL MT",  "",  CommandCardAction::MarketSellMetal,  res[2] >= MARKET_LOT_UNITS,        false);
            set_slot(8, "BUY OL",   "",  CommandCardAction::MarketBuyOil,     age >= 5u && wealth >= mp[3],      false);
            set_slot(9, "SELL OL",  "",  CommandCardAction::MarketSellOil,    age >= 5u && res[3] >= MARKET_LOT_UNITS, false);
            break;
        }

        case SelectionContext::MilitaryUnit: {
            bool has_general = false;
            bool has_patriot = false;
            bool has_spy     = false;
            const u32 ecount = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;
            for (u32 i = 0u; i < ecount; ++i) {
                if (!selection_.contains(snap.entity_handles[i])) continue;
                const u32 a = snap.entities[i].model();
                if (a == ARCHETYPE_GENERAL) has_general = true;
                else if (a == ARCHETYPE_PATRIOT) has_patriot = true;
                else if (a == ARCHETYPE_SPY) has_spy = true;
            }

            // 6 Combat Stances + Formation Cycle + Guard VIP + Attack-Move
            set_slot(0, "AGGRESSIVE", "Shift+E", CommandCardAction::StanceAggressive, true, false);
            set_slot(1, "DEFENSIVE",  "Shift+G", CommandCardAction::StanceDefensive,  true, false);
            set_slot(2, "HOLD GRND",  "Shift+H", CommandCardAction::StanceHoldGround, true, false);
            set_slot(3, "HOLD FIRE",  "Shift+F", CommandCardAction::StanceHoldFire,   true, false);
            set_slot(4, "RAID",       "Shift+R", CommandCardAction::StanceRaid,       true, false);
            set_slot(5, "RAZE",       "Shift+Z", CommandCardAction::StanceRaze,       true, false);
            set_slot(6, "FORMATION",  "Shift+V", CommandCardAction::CycleFormation,   true, false);
            set_slot(7, "GUARD VIP",  "R",       CommandCardAction::GuardVip,         true, false);
            set_slot(8, "ATK MOVE",   "A",       CommandCardAction::AttackMoveMode,   true, attack_move_mode_);

            if (has_spy && !has_general && !has_patriot) {
                set_slot(9,  "BRIBE",    "F7", CommandCardAction::SpyBribe,     true, false);
                set_slot(10, "INFORMER", "F8", CommandCardAction::SpyInformer,  true, false);
                set_slot(11, "SABOTAGE", "E",  CommandCardAction::SpySabotage,  true, false);
            } else if (has_general || has_patriot) {
                set_slot(9,  "MARCH",    "E",  CommandCardAction::GeneralForcedMarch, true, false);
                set_slot(10, "ENTRENCH", "F7", CommandCardAction::GeneralEntrench,    true, false);
                set_slot(11, "AMBUSH",   "F8", CommandCardAction::GeneralAmbush,      true, false);
            } else {
                set_slot(9,  "STOP",     "S",  CommandCardAction::StopUnits,  true, false);
                set_slot(10, "DECOY",    "",   CommandCardAction::GeneralDecoy, false, false);
                set_slot(11, "GARRISON", "Z",  CommandCardAction::Ungarrison, true, false);
            }
            break;
        }

        case SelectionContext::OtherBuilding: {
            BuildingType sel_bt = BuildingType::Count;
            const u32 bc = (snap.building_count <= BRIDGE_MAX_BUILDINGS) ? snap.building_count : BRIDGE_MAX_BUILDINGS;
            for (u32 b = 0u; b < bc; ++b) {
                if (snap.buildings[b].player_id == pid && selection_.contains(snap.buildings[b].mirror_handle)) {
                    sel_bt = static_cast<BuildingType>(snap.buildings[b].type_id);
                    break;
                }
            }
            if (sel_bt == BuildingType::MissileSilo) {
                set_slot(0, "NUKE",   "N", CommandCardAction::LaunchNuke,    age >= 6u && snap.armageddon_clock > 0u, nuke_mode_);
                set_slot(1, "RALLY",  "Y", CommandCardAction::SetRallyPoint, true, rally_mode_);
            } else if (sel_bt == BuildingType::Senate) {
                set_slot(0, "GOVRNMT", "F4", CommandCardAction::OpenSenateModal, true, false);
                set_slot(1, "RALLY",   "Y",  CommandCardAction::SetRallyPoint,   true, rally_mode_);
            } else if (sel_bt == BuildingType::University) {
                set_slot(0, "SCHOLAR", "S",   CommandCardAction::TrainScholar, can_train_arch(ARCHETYPE_SCHOLAR), false);
                set_slot(1, "TECHS",   "Tab", CommandCardAction::OpenTechTree, true, false);
                set_slot(2, "AGE UP",  "G",   CommandCardAction::AdvanceAge,   can_age, false);
            } else if (sel_bt == BuildingType::Fort) {
                set_slot(0, "GENERAL",    "R", CommandCardAction::TrainGeneral,  can_train_arch(ARCHETYPE_GENERAL), false);
                set_slot(1, "UNGARRISON", "U", CommandCardAction::Ungarrison,    true, false);
                set_slot(2, "RALLY",      "Y", CommandCardAction::SetRallyPoint, true, rally_mode_);
            } else {
                set_slot(0, "IDLE CIT", ".",   CommandCardAction::SelectIdleCitizen, snap.player_idle_citizens[pid] > 0u, false);
                set_slot(1, "CAPITAL",  "Hm",  CommandCardAction::SelectCapital,     true, false);
                set_slot(2, "AGE UP",   "G",   CommandCardAction::AdvanceAge,        can_age, false);
                set_slot(3, "TECHS",    "Tab", CommandCardAction::OpenTechTree,      true, false);
            }
            break;
        }

        case SelectionContext::None:
            // Helpful quick-select / macro fallback so the card is never dead
            set_slot(0,  "IDLE CIT",  ".",   CommandCardAction::SelectIdleCitizen, snap.player_idle_citizens[pid] > 0u, false);
            set_slot(1,  "CAPITAL",   "Hm",  CommandCardAction::SelectCapital,     true, false);
            set_slot(2,  "CITY",      "C",   CommandCardAction::BuildCity,         can_build(BuildingType::CityCenter), build_mode_ && pending_build_ == BuildingType::CityCenter);
            set_slot(3,  "FARM",      "F",   CommandCardAction::BuildFarm,         can_build(BuildingType::Farm),       build_mode_ && pending_build_ == BuildingType::Farm);
            set_slot(4,  "BARRACKS",  "B",   CommandCardAction::BuildBarracks,     can_build(BuildingType::Barracks),   build_mode_ && pending_build_ == BuildingType::Barracks);
            set_slot(5,  "MARKET",    "P",   CommandCardAction::BuildMarket,       can_build(BuildingType::Market),     build_mode_ && pending_build_ == BuildingType::Market);
            set_slot(6,  "UNIV",      "U",   CommandCardAction::BuildUniversity,   can_build(BuildingType::University), build_mode_ && pending_build_ == BuildingType::University);
            set_slot(7,  "AGE UP",    "G",   CommandCardAction::AdvanceAge,        can_age, false);
            set_slot(8,  "CITIZEN",   "K",   CommandCardAction::TrainCitizen,      can_train_arch(ARCHETYPE_CITIZEN),   false);
            set_slot(9,  "INFANTRY",  "T",   CommandCardAction::TrainInfantry,     can_train_arch(ARCHETYPE_INFANTRY),  false);
            set_slot(10, "TECHS",     "Tab", CommandCardAction::OpenTechTree,      true, false);
            set_slot(11, "DIPLOMACY", "F2",  CommandCardAction::OpenDiplomacy,     true, false);
            break;
    }
}


void RtsHudController::format_hud_status(
    const RenderSnapshot& snap,
    u8 local_player_id,
    char* out_buf,
    usize buf_size) const noexcept
{
    if (!out_buf || buf_size == 0u) return;
    const u8 pid = (local_player_id < MAX_PLAYERS) ? local_player_id : 0u;
    const char* age_name = get_age_spec(snap.player_age[pid]).name;

    if (snap.match_over != 0u) {
        const char* status = (snap.winner_player_id == pid) ? "VICTORY!"
                           : (snap.winner_player_id == 0xFEu ? "ARMAGEDDON DRAW" : "DEFEAT");
        std::snprintf(out_buf, buf_size,
            "DOMINION 2026 | %s | Tick %u | %s | Armageddon %u",
            status, snap.tick, age_name, static_cast<unsigned>(snap.armageddon_clock));
        return;
    }

    std::snprintf(out_buf, buf_size,
        "DOMINION 2026 | %s | %s %s | F:%lld T:%lld M:%lld O:%lld W:%lld K:%lld | Pop %u/%u | Sel %u | NukeClk %u",
        age_name,
        weather_display_name(snap.weather_type),
        day_phase_label(snap.day_phase),
        static_cast<long long>(snap.player_resources[pid][0]),
        static_cast<long long>(snap.player_resources[pid][1]),
        static_cast<long long>(snap.player_resources[pid][2]),
        static_cast<long long>(snap.player_resources[pid][3]),
        static_cast<long long>(snap.player_resources[pid][4]),
        static_cast<long long>(snap.player_resources[pid][5]),
        snap.player_pop_used[pid],
        snap.player_pop_cap[pid],
        selection_.count,
        static_cast<unsigned>(snap.armageddon_clock));
}


} // namespace ron::bridge
