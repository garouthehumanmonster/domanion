// DOMINION 2026 — Command Card Action Executor Implementation (Ticket T0.5 / VS-04)

#include "app/command_executor.hpp"

#include <cstdio>

namespace ron::app {

void execute_command_action(bridge::CommandCardAction act, CommandExecContext& ex) {
    using Act = bridge::CommandCardAction;
    using render::Vec4;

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
            ex.ui_state.toggle_modal(OverlayModal::Wonders);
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
        case Act::TrainSupplyWagon: train_unit(ARCHETYPE_SUPPLY_WAGON, "TRAINING SUPPLY WAGON",   "NEED FACTORY/BARRACKS + RESOURCES"); break;
        case Act::TrainShorad:      train_unit(3u,                     "TRAINING SHORAD SAM",     "NEED AGE VI + ARMOR FACTORY + RESOURCES"); break;
        case Act::TrainFishingBoat: train_unit(ARCHETYPE_WARSHIP,      "TRAINING FISHING VESSEL", "NEED DOCK + RESOURCES"); break;
        case Act::TrainTransport:   train_unit(ARCHETYPE_WARSHIP,      "TRAINING TRANSPORT",      "NEED DOCK + RESOURCES"); break;
        case Act::TrainWarship:     train_unit(ARCHETYPE_WARSHIP,      "TRAINING WARSHIP",        "NEED DOCK + RESOURCES FOR WARSHIP"); break;
        case Act::TrainSubmarine:   train_unit(ARCHETYPE_SUBMARINE,    "TRAINING SUBMARINE",      "NEED AGE VI + DOCK + RESOURCES"); break;
        case Act::TrainFighter:     train_unit(7u,                     "TRAINING FIGHTER",        "NEED AGE VI + AIRBASE + RESOURCES"); break;
        case Act::TrainBomber:      train_unit(ARCHETYPE_BOMBER,       "TRAINING BOMBER",         "NEED AGE VI + AIRBASE + RESOURCES"); break;
        case Act::TrainHelo:        train_unit(4u,                     "TRAINING HELO / GUNSHIP", "NEED AGE VI + AIRBASE + RESOURCES"); break;
        case Act::TrainUcav:        train_unit(4u,                     "TRAINING UCAV DRONE",     "NEED AGE VII + AIRBASE + RESOURCES"); break;
        case Act::TrainFpvSwarm:    train_unit(5u,                     "TRAINING FPV SWARM",      "NEED AGE VII + AIRBASE + RESOURCES"); break;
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

        case Act::StanceAggressive: set_stance(StanceType::Aggressive, "STANCE: AGGRESSIVE",  Vec4{1.0f, 0.35f, 0.28f, 1.0f}); break;
        case Act::StanceDefensive:  set_stance(StanceType::Defensive,  "STANCE: DEFENSIVE",   Vec4{0.45f, 0.90f, 1.0f, 1.0f}); break;
        case Act::StanceHoldGround: set_stance(StanceType::HoldGround, "STANCE: HOLD GROUND", Vec4{0.96f, 0.84f, 0.32f, 1.0f}); break;
        case Act::StanceHoldFire:   set_stance(StanceType::HoldFire,   "STANCE: HOLD FIRE",   Vec4{0.70f, 0.85f, 1.0f, 1.0f}); break;
        case Act::StanceRaid:       set_stance(StanceType::Raid,       "STANCE: RAID ECON",   Vec4{1.0f, 0.72f, 0.25f, 1.0f}); break;
        case Act::StanceRaze:       set_stance(StanceType::Raze,       "STANCE: RAZE",        Vec4{1.0f, 0.42f, 0.24f, 1.0f}); break;
        case Act::CycleFormation: {
            ex.current_formation = static_cast<FormationType>((static_cast<u8>(ex.current_formation) + 1u) % 4u);
            static const char* const K_FMT_NAMES[4] = { "LINE", "WEDGE", "BOX", "COLUMN" };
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
            ex.ui_state.toggle_modal(OverlayModal::Tech);
            break;
        case Act::OpenDiplomacy:
            ex.ui_state.toggle_modal(OverlayModal::Diplomacy);
            break;
        case Act::OpenSenateModal:
            ex.ui_state.toggle_modal(OverlayModal::Senate);
            break;

        case Act::None:
            break;
    }
}

} // namespace ron::app
