#include "buildings_tech.hpp"
#include "flowfield.hpp"
#include "game_db.hpp"
#include <cstring>

namespace ron {

namespace {

const AgeSpec K_AGES[NUM_AGES] = {
    { 0u, "Ancient Age",       ResourceBundle::from_units(0,   0,   0,   0,   0,   0),   150,  0u,   fx32::from_int(0)   },
    { 1u, "Classical Age",     ResourceBundle::from_units(150, 150, 50,  0,   50,  40),  250,  25u,  fx32::from_int(20)  },
    { 2u, "Medieval Age",      ResourceBundle::from_units(250, 200, 120, 0,   120, 80),  350,  50u,  fx32::from_int(40)  },
    { 3u, "Gunpowder Age",     ResourceBundle::from_units(350, 250, 200, 0,   200, 140), 500,  75u,  fx32::from_int(60)  },
    { 4u, "Enlightenment Age", ResourceBundle::from_units(450, 300, 250, 0,   300, 220), 650,  100u, fx32::from_int(80)  },
    { 5u, "Industrial Age",    ResourceBundle::from_units(550, 350, 350, 100, 400, 300), 850,  125u, fx32::from_int(100) },
    { 6u, "Modern Age",        ResourceBundle::from_units(650, 400, 450, 250, 550, 420), 1100, 150u, fx32::from_int(120) },
    { 7u, "Information Age",   ResourceBundle::from_units(800, 450, 600, 400, 750, 600), 1500, 200u, fx32::from_int(150) },
};

const BuildingSpec K_BUILDINGS[static_cast<u32>(BuildingType::Count)] = {
    // type, min_age, cost(F,T,M,O,W,K), income_pm(F,T,M,O,W,K), hp, ticks, rad, border_rad, pop_bonus
    { BuildingType::CityCenter,   0u, ResourceBundle::from_units(0, 150, 50, 0, 100, 0),   ResourceBundle::from_units(25, 25, 10, 0, 20, 10), 2500, 160u, fx32::from_int(12), fx32::from_int(220), 50u },
    { BuildingType::Farm,         0u, ResourceBundle::from_units(0, 50,  0,  0, 0,   0),   ResourceBundle::from_units(45, 0,  0,  0, 0,  0),  400,  60u,  fx32::from_int(6),  fx32::zero(),        0u  },
    { BuildingType::LumberCamp,   0u, ResourceBundle::from_units(0, 40,  0,  0, 0,   0),   ResourceBundle::from_units(0,  45, 0,  0, 0,  0),  450,  60u,  fx32::from_int(6),  fx32::zero(),        0u  },
    { BuildingType::Mine,         0u, ResourceBundle::from_units(0, 60,  0,  0, 0,   0),   ResourceBundle::from_units(0,  0,  40, 0, 0,  0),  500,  70u,  fx32::from_int(6),  fx32::zero(),        0u  },
    { BuildingType::OilWell,      5u, ResourceBundle::from_units(0, 80,  80, 0, 50,  0),   ResourceBundle::from_units(0,  0,  0,  45,0,  0),  600,  90u,  fx32::from_int(7),  fx32::zero(),        0u  },
    { BuildingType::Market,       0u, ResourceBundle::from_units(0, 80,  20, 0, 0,   0),   ResourceBundle::from_units(0,  0,  0,  0, 50, 0),  600,  80u,  fx32::from_int(7),  fx32::zero(),        0u  },
    { BuildingType::University,   1u, ResourceBundle::from_units(0, 100, 40, 0, 50,  0),   ResourceBundle::from_units(0,  0,  0,  0, 0,  45), 700,  100u, fx32::from_int(8),  fx32::zero(),        0u  },
    { BuildingType::Barracks,     0u, ResourceBundle::from_units(0, 80,  20, 0, 0,   0),   ResourceBundle{},                                  1000, 80u,  fx32::from_int(8),  fx32::zero(),        10u },
    { BuildingType::ArmorFactory, 5u, ResourceBundle::from_units(0, 100, 120,0, 80,  0),   ResourceBundle{},                                  1400, 110u, fx32::from_int(10), fx32::zero(),        15u },
    { BuildingType::Airbase,      6u, ResourceBundle::from_units(0, 120, 150,50,100, 0),   ResourceBundle{},                                  1500, 120u, fx32::from_int(12), fx32::zero(),        15u },
    { BuildingType::Fort,         2u, ResourceBundle::from_units(0, 120, 100,0, 50,  0),   ResourceBundle{},                                  2000, 120u, fx32::from_int(9),  fx32::from_int(150), 10u },
    { BuildingType::MissileSilo,  6u, ResourceBundle::from_units(0, 150, 300,150,250,100), ResourceBundle{},                                  1800, 180u, fx32::from_int(10), fx32::from_int(80),  0u  },
    { BuildingType::Senate,       1u, ResourceBundle::from_units(0, 140, 60, 0,  80,  0),  ResourceBundle::from_units(0,  0,  0,  0,  25, 25), 1400, 110u, fx32::from_int(9),  fx32::from_int(60),  15u },
    { BuildingType::Wonder,       3u, ResourceBundle::from_units(0, 350, 250,0,  300, 150),ResourceBundle::from_units(30, 30, 30, 0,  60, 60), 3200, 260u, fx32::from_int(13), fx32::from_int(120), 35u },
    { BuildingType::Dock,         0u, ResourceBundle::from_units(0, 90,  20, 0,  20,  0),  ResourceBundle::from_units(35, 0,  0,  0,  20, 0),  900,  85u,  fx32::from_int(9),  fx32::zero(),        10u },
};

// Unit archetypes 0..17: Infantry, Cavalry, MBT, SHORAD, UCAV, FPV, Supply Wagon, Fighter, Citizen, Caravan, General,
// Patriot, Spy, Scout, Warship, Submarine, Bomber, Nation Unique Unit
constexpr u32 K_NUM_UNIT_SPECS = ARCHETYPE_COUNT;
const UnitTrainSpec K_UNITS[K_NUM_UNIT_SPECS] = {
    // 0: Infantry Rifle Squad (Age I)
    { 0u, 0u, 0ull, ResourceBundle::from_units(40, 20, 10, 0,  0,  0), 40u, MovementDomain::Land_Infantry,        100, fx32::from_int(7),  fx32::one(),         0u, 0   },
    // 1: Cavalry / Mechanized Armor (Age I Light Cav -> Heavy Cav -> Early Tank)
    { 1u, 0u, 0ull, ResourceBundle::from_units(50, 20, 20, 0,  0,  0), 50u, MovementDomain::Land_Heavy,           150, fx32::from_int(12), fx32::from_int(2),   0u, 0   },
    // 2: Main Battle Tank w/ Hard-Kill APS (Age VI)
    { 2u, 5u, 0ull, ResourceBundle::from_units(20, 0,  120,40, 60, 0), 80u, MovementDomain::Land_Heavy,           450, fx32::from_int(9),  fx32::from_int(2),   4u, 0   },
    // 3: Laser SHORAD / C-RAM (Age VII)
    { 3u, 6u, 0ull, ResourceBundle::from_units(20, 0,  110,30, 90, 20),80u, MovementDomain::Land_Heavy,           280, fx32::from_int(8),  fx32::from_int(2),   2u, 100 },
    // 4: UCAV Strike Drone (Age VII, capacitor = fuel)
    { 4u, 6u, 0ull, ResourceBundle::from_units(0,  0,  80, 40, 80, 30),70u, MovementDomain::Air_Low_Rotary_Swarm, 140, fx32::from_int(18), fx32::from_int(2),   0u, AIRCRAFT_MAX_FUEL },
    // 5: FPV Loitering Drone (Age VII)
    { 5u, 6u, 0ull, ResourceBundle::from_units(0,  0,  30, 10, 30, 10),30u, MovementDomain::Air_Low_Rotary_Swarm, 40,  fx32::from_int(22), fx32::one(),         0u, AIRCRAFT_MAX_FUEL },
    // 6: Supply Wagon / Supply UGV (Age I logistics escort, 48 m anti-attrition & heal aura)
    { 6u, 0u, 0ull, ResourceBundle::from_units(20, 60, 20, 0,  0,  0), 50u, MovementDomain::Land_Heavy,           180, fx32::from_int(9),  fx32::from_int(2),   0u, 0   },
    // 7: Stealth Air-Superiority Fighter (Age VIII, capacitor = fuel)
    { 7u, 7u, (1ull << TechBit::Science4), ResourceBundle::from_units(0, 0, 180, 80, 160, 80), 100u, MovementDomain::Air_High_Sortie, 320, fx32::from_int(30), fx32::from_int(3), 0u, AIRCRAFT_MAX_FUEL },
    // 8: Citizen Builder / Gatherer (Age I, trained at CityCenter)
    { 8u, 0u, 0ull, ResourceBundle::from_units(50, 0, 0, 0, 0, 0), 35u, MovementDomain::Land_Infantry, 60, fx32::from_int(8), fx32::one(), 0u, 0 },
    // 9: Trade Caravan (Age I, auto-spawned by Market)
    { 9u, 0u, 0ull, ResourceBundle::from_units(30, 40, 0, 0, 0, 0), 40u, MovementDomain::Land_Heavy, 120, fx32::from_int(9), fx32::from_int(2), 0u, 0 },
    // 10: General (Age I command hero: 38 m golden aura + Craft + Forced March/Entrench/Ambush/Decoy)
    { 10u, 0u, 0ull, ResourceBundle::from_units(60, 0, 0, 0, 80, 0), 55u, MovementDomain::Land_Infantry, 220, fx32::from_int(10), fx32::one(), 0u, GENERAL_MAX_CRAFT },
    // 11: Patriot (Senate Government Hero: 44 m morale/damage aura)
    { 11u, 1u, 0ull, ResourceBundle::from_units(80, 0, 0, 0, 100, 0), 60u, MovementDomain::Land_Infantry, 260, fx32::from_int(10), fx32::one(), 0u, GENERAL_MAX_CRAFT },
    // 12: Spy (Age II stealth agent: Cloak, Bribe, Informer, Sabotage)
    { 12u, 1u, 0ull, ResourceBundle::from_units(40, 0, 0, 0, 90, 20), 50u, MovementDomain::Land_Infantry, 90,  fx32::from_int(11), fx32::one(), 0u, GENERAL_MAX_CRAFT },
    // 13: Scout (Age I fast recon & stealth detector)
    { 13u, 0u, 0ull, ResourceBundle::from_units(45, 0, 0, 0, 20, 0),  35u, MovementDomain::Land_Infantry, 85,  fx32::from_int(13), fx32::one(), 0u, 0 },
    // 14: Warship / Frigate (Age I+ naval surface combatant from Dock)
    { 14u, 0u, 0ull, ResourceBundle::from_units(40, 100, 60, 0, 40, 0), 75u, MovementDomain::Naval_Deep, 380, fx32::from_int(10), fx32::from_int(3), 0u, 0 },
    // 15: Submarine (Age VI+ stealth naval hunter from Dock)
    { 15u, 5u, 0ull, ResourceBundle::from_units(30, 0, 120, 50, 80, 0), 85u, MovementDomain::Naval_Deep, 260, fx32::from_int(9), fx32::from_int(2), 0u, 0 },
    // 16: Strategic Bomber (Age VI+ heavy air strike, capacitor = fuel)
    { 16u, 5u, 0ull, ResourceBundle::from_units(0, 0, 140, 70, 120, 40), 95u, MovementDomain::Air_High_Sortie, 280, fx32::from_int(24), fx32::from_int(3), 0u, AIRCRAFT_MAX_FUEL },
    // 17: Nation Unique Unit (Legionary / Panzer / Marine / Samurai)
    { 17u, 1u, 0ull, ResourceBundle::from_units(60, 20, 40, 0, 30, 0), 48u, MovementDomain::Land_Infantry, 185, fx32::from_int(9), fx32::one(), 0u, 0 },
};

const TechSpec K_TECHS[NUM_TECHS] = {
    // Civic track (0..3)
    { TechBit::Civic1,    0u, 0u, 0ull,                         ResourceBundle::from_units(50,  50,  0,   0,  40,  30)  },
    { TechBit::Civic2,    2u, 0u, (1ull << TechBit::Civic1),    ResourceBundle::from_units(100, 100, 40,  0,  80,  60)  },
    { TechBit::Civic3,    4u, 0u, (1ull << TechBit::Civic2),    ResourceBundle::from_units(150, 150, 80,  0,  140, 120) },
    { TechBit::Civic4,    6u, 0u, (1ull << TechBit::Civic3),    ResourceBundle::from_units(200, 200, 150, 50, 220, 200) },
    // Military track (4..7)
    { TechBit::Military1, 0u, 1u, 0ull,                         ResourceBundle::from_units(60,  40,  40,  0,  30,  30)  },
    { TechBit::Military2, 2u, 1u, (1ull << TechBit::Military1), ResourceBundle::from_units(120, 80,  80,  0,  80,  60)  },
    { TechBit::Military3, 4u, 1u, (1ull << TechBit::Military2), ResourceBundle::from_units(180, 100, 140, 40, 140, 120) },
    { TechBit::Military4, 6u, 1u, (1ull << TechBit::Military3), ResourceBundle::from_units(240, 120, 220, 80, 220, 200) },
    // Commerce track (8..11)
    { TechBit::Commerce1, 0u, 2u, 0ull,                         ResourceBundle::from_units(40,  60,  20,  0,  50,  30)  },
    { TechBit::Commerce2, 2u, 2u, (1ull << TechBit::Commerce1), ResourceBundle::from_units(80,  120, 60,  0,  100, 60)  },
    { TechBit::Commerce3, 4u, 2u, (1ull << TechBit::Commerce2), ResourceBundle::from_units(120, 180, 100, 30, 180, 120) },
    { TechBit::Commerce4, 6u, 2u, (1ull << TechBit::Commerce3), ResourceBundle::from_units(160, 240, 160, 60, 260, 200) },
    // Science track (12..15)
    { TechBit::Science1,  0u, 3u, 0ull,                         ResourceBundle::from_units(30,  30,  30,  0,  40,  60)  },
    { TechBit::Science2,  2u, 3u, (1ull << TechBit::Science1),  ResourceBundle::from_units(60,  60,  60,  0,  90,  120) },
    { TechBit::Science3,  4u, 3u, (1ull << TechBit::Science2),  ResourceBundle::from_units(100, 100, 100, 40, 160, 220) },
    { TechBit::Science4,  6u, 3u, (1ull << TechBit::Science3),  ResourceBundle::from_units(150, 150, 160, 80, 260, 360) },
    // Age VIII Future Techs (16..19)
    { TechBit::FutureAI,               7u, 4u, (1ull << TechBit::Military4), ResourceBundle::from_units(200, 200, 300, 150, 400, 500) },
    { TechBit::FutureGlobalProsperity, 7u, 4u, (1ull << TechBit::Commerce4), ResourceBundle::from_units(200, 200, 200, 150, 500, 500) },
    { TechBit::FutureMissileShield,    7u, 4u, (1ull << TechBit::Science4),  ResourceBundle::from_units(150, 150, 350, 200, 400, 550) },
    { TechBit::FutureWorldGovernment,  7u, 4u, (1ull << TechBit::Civic4),    ResourceBundle::from_units(250, 250, 250, 150, 500, 500) },
};

} // namespace

const AgeSpec& get_age_spec(u8 age_index) noexcept {
    return K_AGES[(age_index < NUM_AGES) ? age_index : (NUM_AGES - 1u)];
}

const BuildingSpec& get_building_spec(BuildingType type) noexcept {
    const u32 idx = static_cast<u32>(type);
    return K_BUILDINGS[(idx < static_cast<u32>(BuildingType::Count)) ? idx : 0u];
}

const UnitTrainSpec& get_unit_train_spec(u16 archetype_id) noexcept {
    return K_UNITS[(archetype_id < K_NUM_UNIT_SPECS) ? archetype_id : 0u];
}

const TechSpec& get_tech_spec(u8 tech_id) noexcept {
    return K_TECHS[(tech_id < NUM_TECHS) ? tech_id : 0u];
}

namespace {

ResourceBundle resource_bundle_from_db_cost(const u16 cost[7]) noexcept {
    return ResourceBundle::from_units(
        static_cast<i64>(cost[0]),
        static_cast<i64>(cost[1]),
        static_cast<i64>(cost[2]),
        static_cast<i64>(cost[5]),
        static_cast<i64>(cost[3]),
        static_cast<i64>(cost[4])
    );
}

const char* db_building_id_for_type(BuildingType type) noexcept {
    switch (type) {
        case BuildingType::CityCenter:   return "city_center";
        case BuildingType::Farm:         return "farm";
        case BuildingType::LumberCamp:   return "lumber_camp";
        case BuildingType::Mine:         return "mining_camp";
        case BuildingType::Market:       return "market";
        case BuildingType::University:   return "university";
        case BuildingType::Barracks:     return "barracks";
        case BuildingType::ArmorFactory: return "factory";
        case BuildingType::Airbase:      return "airbase";
        case BuildingType::Fort:         return "fortress";
        case BuildingType::MissileSilo:  return "missile_silo";
        case BuildingType::Dock:         return "port";
        case BuildingType::OilWell:
        case BuildingType::Senate:
        case BuildingType::Wonder:
        case BuildingType::Count:
            return nullptr;
    }
    return nullptr;
}

const char* db_unit_id_for_archetype(u16 archetype_id) noexcept {
    switch (archetype_id) {
        case ARCHETYPE_INFANTRY:     return "hoplite";
        case ARCHETYPE_CAVALRY:      return "scout_horse";
        case ARCHETYPE_MBT:          return "apfsds_mbt_aps";
        case ARCHETYPE_SHORAD:       return "laser_shorad";
        case ARCHETYPE_UCAV:         return "loyal_wingman_ucav";
        case ARCHETYPE_FPV:          return "fpv_swarm";
        case ARCHETYPE_SUPPLY_WAGON: return "supply_wagon";
        case ARCHETYPE_FIGHTER:      return "stealth_fighter_6g";
        case ARCHETYPE_CITIZEN:      return "citizen";
        case ARCHETYPE_CARAVAN:      return "trade_caravan";
        case ARCHETYPE_WARSHIP:      return "trireme";
        case ARCHETYPE_UNIQUE:       return "legionary";
        default:                     return nullptr;
    }
}

const char* db_tech_id_for_bit(u8 tech_id) noexcept {
    switch (tech_id) {
        case TechBit::Civic1:    return "civ_tribal_councils";
        case TechBit::Civic2:    return "civ_written_codex";
        case TechBit::Civic3:    return "civ_feudal_charters";
        case TechBit::Civic4:    return "civ_administrative_state";
        case TechBit::Military1: return "mil_weapons_bronze";
        case TechBit::Military2: return "mil_iron_forging";
        case TechBit::Military3: return "mil_steel_armor";
        case TechBit::Military4: return "mil_gunpowder_arts";
        case TechBit::Commerce1: return "com_barter_routes";
        case TechBit::Commerce2: return "com_currency_mints";
        case TechBit::Commerce3: return "com_merchant_guilds";
        case TechBit::Commerce4: return "com_joint_stock_charters";
        case TechBit::Science1:  return "sci_astronomy_basic";
        case TechBit::Science2:  return "sci_classical_geometry";
        case TechBit::Science3:  return "sci_scholasticism";
        case TechBit::Science4:  return "sci_scientific_method";
        default:                 return nullptr;
    }
}

} // namespace

BuildingSpec resolve_building_spec(BuildingType type, const db::GameDb* game_db_or_null) noexcept {
    BuildingSpec out = get_building_spec(type);
    if (game_db_or_null == nullptr || !game_db_or_null->is_valid()) return out;
    const char* id = db_building_id_for_type(type);
    if (id == nullptr) return out;
    const db::BuildingDef* bd = game_db_or_null->find_building(id);
    if (bd == nullptr) return out;
    out.cost = resource_bundle_from_db_cost(bd->cost);
    if (bd->max_hp > 0) out.max_hp = bd->max_hp;
    if (bd->build_ticks > 0u) out.build_ticks = bd->build_ticks;
    if (bd->pop_cap > 0u) out.pop_cap_bonus = static_cast<u32>(bd->pop_cap);
    if (bd->border_radius.raw > 0) out.border_radius_m = bd->border_radius;
    return out;
}

UnitTrainSpec resolve_unit_train_spec(u16 archetype_id, const db::GameDb* game_db_or_null) noexcept {
    UnitTrainSpec out = get_unit_train_spec(archetype_id);
    if (game_db_or_null == nullptr || !game_db_or_null->is_valid()) return out;
    const char* id = db_unit_id_for_archetype(archetype_id);
    if (id == nullptr) return out;
    const db::UnitDef* ud = game_db_or_null->find_unit(id);
    if (ud == nullptr) return out;
    out.cost = resource_bundle_from_db_cost(ud->cost);
    if (ud->max_hp > 0) out.max_hp = ud->max_hp;
    if (ud->move_speed.raw > 0) out.move_speed = ud->move_speed;
    if (ud->radius.raw > 0) out.radius_m = ud->radius;
    if (ud->train_ticks > 0u) out.train_ticks = ud->train_ticks;
    out.aps_charges = ud->aps_max_charges;
    return out;
}

TechSpec resolve_tech_spec(u8 tech_id, const db::GameDb* game_db_or_null) noexcept {
    TechSpec out = get_tech_spec(tech_id);
    if (game_db_or_null == nullptr || !game_db_or_null->is_valid()) return out;
    const char* id = db_tech_id_for_bit(tech_id);
    if (id == nullptr) return out;
    const db::TechDef* td = game_db_or_null->find_tech(id);
    if (td == nullptr) return out;
    out.cost = resource_bundle_from_db_cost(td->cost);
    return out;
}

void BuildingStore::init() noexcept {
    std::memset(static_cast<void*>(this), 0, sizeof(BuildingStore));
    active_count = 0u;
    next_uid = 1u;
    territory_dirty = 0u;
}

u32 BuildingStore::find_by_uid(u32 building_uid) const noexcept {
    if (building_uid == 0u) return INVALID_DENSE_IDX;
    for (u32 i = 0u; i < active_count; ++i) {
        if (uid[i] == building_uid) return i;
    }
    return INVALID_DENSE_IDX;
}

void BuildingStore::remove_at_dense(u32 idx, EntityStore& entities) noexcept {
    if (idx >= active_count) return;
    if (!mirror_entity[idx].is_null()) {
        entities.mark_for_destroy(mirror_entity[idx]);
    }
    if (territory_radius[idx].raw > 0) {
        territory_dirty = 1u;
    }

    const u32 last = active_count - 1u;
    if (idx != last) {
        uid[idx]                  = uid[last];
        type_id[idx]              = type_id[last];
        player_id[idx]            = player_id[last];
        completed[idx]            = completed[last];
        pos[idx]                  = pos[last];
        radius[idx]               = radius[last];
        territory_radius[idx]     = territory_radius[last];
        hp[idx]                   = hp[last];
        max_hp[idx]               = max_hp[last];
        build_progress_ticks[idx] = build_progress_ticks[last];
        build_total_ticks[idx]    = build_total_ticks[last];
        for (u32 q = 0u; q < BUILDING_QUEUE_CAP; ++q) {
            train_queue[idx][q] = train_queue[last][q];
        }
        train_queue_count[idx]    = train_queue_count[last];
        silo_missiles[idx]        = silo_missiles[last];
        train_ticks_left[idx]     = train_ticks_left[last];
        rally_point_xz[idx]       = rally_point_xz[last];
        mirror_entity[idx]        = mirror_entity[last];
        garrison_count[idx]       = garrison_count[last];
        for (u32 g = 0u; g < MAX_BUILDING_GARRISON; ++g) {
            garrison_archetype[idx][g] = garrison_archetype[last][g];
            garrison_hp[idx][g]        = garrison_hp[last][g];
        }
    }

    uid[last]                  = 0u;
    type_id[last]              = 0u;
    player_id[last]            = 0u;
    completed[last]            = 0u;
    pos[last]                  = {};
    radius[last]               = {};
    territory_radius[last]     = {};
    hp[last]                   = 0;
    max_hp[last]               = 0;
    build_progress_ticks[last] = 0u;
    build_total_ticks[last]    = 0u;
    for (u32 q = 0u; q < BUILDING_QUEUE_CAP; ++q) {
        train_queue[last][q] = 0u;
    }
    train_queue_count[last]    = 0u;
    silo_missiles[last]        = 0u;
    train_ticks_left[last]     = 0u;
    rally_point_xz[last]       = {};
    mirror_entity[last]        = NULL_ENTITY;
    garrison_count[last]       = 0u;
    for (u32 g = 0u; g < MAX_BUILDING_GARRISON; ++g) {
        garrison_archetype[last][g] = 0u;
        garrison_hp[last][g]        = 0u;
    }
    active_count = last;
}


ResourceBundle compute_escalated_building_cost(
    const BuildingStore& buildings,
    u8 player_id,
    BuildingType type,
    const db::GameDb* game_db_or_null) noexcept
{
    const BuildingSpec spec = resolve_building_spec(type, game_db_or_null);
    u32 existing = 0u;
    const u16 tid = static_cast<u16>(type);
    for (u32 i = 0u; i < buildings.active_count; ++i) {
        if (buildings.player_id[i] == player_id && buildings.type_id[i] == tid) {
            existing++;
        }
    }
    if (existing == 0u) return spec.cost;
    // Rise of Nations escalating duplicate cost: +10% per existing building of same type (capped at +200%)
    u32 pct = 100u + existing * 10u;
    if (pct > 300u) pct = 300u;
    ResourceBundle out = spec.cost;
    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
        out.milli[r] = (out.milli[r] * static_cast<i64>(pct)) / 100LL;
    }
    return out;
}

u8 compute_city_tier(
    const BuildingStore& buildings,
    u32 city_idx,
    u8 player_age) noexcept
{
    if (city_idx >= buildings.active_count) return 0u;
    const u8 pid = buildings.player_id[city_idx];
    const i64 cx = static_cast<i64>(buildings.pos[city_idx].x.raw >> 16);
    const i64 cz = static_cast<i64>(buildings.pos[city_idx].z.raw >> 16);
    u32 nearby = 0u;
    for (u32 i = 0u; i < buildings.active_count; ++i) {
        if (i == city_idx || buildings.player_id[i] != pid || buildings.completed[i] == 0u) continue;
        const i64 dx = static_cast<i64>(buildings.pos[i].x.raw >> 16) - cx;
        const i64 dz = static_cast<i64>(buildings.pos[i].z.raw >> 16) - cz;
        if (dx * dx + dz * dz <= 160LL * 160LL) nearby++;
    }
    if (nearby >= 8u || player_age >= 5u) return 2u; // Major City
    if (nearby >= 4u || player_age >= 3u) return 1u; // Large City
    return 0u; // Small City
}

Result<u32> building_place(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS],
    const u8 (&territory_owner)[TERRITORY_CELLS],
    u8 player_id,
    BuildingType type,
    Vec2fx pos_xz,
    bool instant_complete,
    const u8* surface_grid_or_null,
    const db::GameDb* game_db_or_null) noexcept
{
    if (player_id >= MAX_PLAYERS) return Result<u32>::err(ErrorCode::InvalidArgument);
    if (buildings.active_count >= MAX_BUILDINGS) return Result<u32>::err(ErrorCode::OutOfMemory);

    const BuildingSpec spec = resolve_building_spec(type, game_db_or_null);
    const TechState& ts = techs[player_id];
    PlayerEconState& pe = players[player_id];

    if (ts.current_age < spec.min_age) {
        return Result<u32>::err(ErrorCode::InvalidArgument);
    }

    // Enforce coastal water adjacency (<= 24 m) for Dock placement when surface_grid is provided
    if (type == BuildingType::Dock && surface_grid_or_null != nullptr) {
        const i32 cx = static_cast<i32>(flow_coord(pos_xz.x));
        const i32 cz = static_cast<i32>(flow_coord(pos_xz.z));
        const i64 px_m = static_cast<i64>(pos_xz.x.raw >> 16);
        const i64 pz_m = static_cast<i64>(pos_xz.z.raw >> 16);
        bool has_water = false;
        for (i32 dz = -3; dz <= 3 && !has_water; ++dz) {
            const i32 nz = cz + dz;
            if (nz < 0 || nz >= static_cast<i32>(FLOW_GRID_DIM)) continue;
            for (i32 dx = -3; dx <= 3; ++dx) {
                const i32 nx = cx + dx;
                if (nx < 0 || nx >= static_cast<i32>(FLOW_GRID_DIM)) continue;
                const i64 wx_m = static_cast<i64>(nx) * static_cast<i64>(FLOW_CELL_SIZE_M) + 4LL;
                const i64 wz_m = static_cast<i64>(nz) * static_cast<i64>(FLOW_CELL_SIZE_M) + 4LL;
                const i64 ddx = wx_m - px_m;
                const i64 ddz = wz_m - pz_m;
                if (ddx * ddx + ddz * ddz > 24LL * 24LL) continue;
                const u8 surf = surface_grid_or_null[flow_cell_index(static_cast<u32>(nx), static_cast<u32>(nz))];
                if (surf == FLOW_SURF_DEEP_WATER || surf == FLOW_SURF_SHALLOW_WATER) {
                    has_water = true;
                    break;
                }
            }
        }
        if (!has_water) {
            return Result<u32>::err(ErrorCode::InvalidArgument);
        }
    }

    // Non-CityCenter buildings must be placed inside friendly territory (once player owns territory)
    if (type != BuildingType::CityCenter && pe.territory_cells > 0u) {
        const u8 owner = territory_owner_at_world(territory_owner, pos_xz);
        if (owner != static_cast<u8>(player_id + 1u)) {
            return Result<u32>::err(ErrorCode::InvalidArgument);
        }
    }

    if (!instant_complete) {
        const ResourceBundle eff_cost = compute_escalated_building_cost(buildings, player_id, type, game_db_or_null);
        if (!econ_try_spend(pe, eff_cost)) {
            return Result<u32>::err(ErrorCode::InvalidArgument);
        }
    }

    // Spawn static mirror entity for rendering + ORCA static avoidance
    SpawnParams sp{};
    sp.archetype_id = static_cast<u16>(100u + static_cast<u16>(type));
    sp.player_id    = player_id;
    sp.domain       = MovementDomain::Static_Building;
    sp.pos          = Vec3fx::from_xz(pos_xz, fx32::zero());
    sp.move_speed   = fx32::zero();
    sp.radius       = spec.radius_m;
    sp.max_hp       = spec.max_hp;
    auto ent_res = entities.spawn(sp);
    if (!ent_res.is_ok()) {
        return Result<u32>::err(ent_res.error);
    }

    const u32 idx = buildings.active_count++;
    const u32 new_uid = buildings.next_uid++;

    const fx32 border_rad = (type == BuildingType::CityCenter)
        ? (spec.border_radius_m + get_age_spec(ts.current_age).city_border_bonus_m + fx32::from_int(static_cast<i32>(ts.civic_level) * 20))
        : spec.border_radius_m;

    buildings.uid[idx]                  = new_uid;
    buildings.type_id[idx]              = static_cast<u16>(type);
    buildings.player_id[idx]            = player_id;
    buildings.completed[idx]            = instant_complete ? 1u : 0u;
    buildings.pos[idx]                  = Vec3fx::from_xz(pos_xz, fx32::zero());
    buildings.radius[idx]               = spec.radius_m;
    buildings.territory_radius[idx]     = border_rad;
    buildings.max_hp[idx]               = spec.max_hp;
    buildings.hp[idx]                   = instant_complete ? spec.max_hp : (spec.max_hp / 5);
    buildings.build_total_ticks[idx]    = spec.build_ticks;
    buildings.build_progress_ticks[idx] = instant_complete ? spec.build_ticks : 0u;
    buildings.train_queue_count[idx]    = 0u;
    buildings.silo_missiles[idx]        = (type == BuildingType::MissileSilo && instant_complete) ? 1u : 0u;
    buildings.train_ticks_left[idx]     = 0u;
    buildings.rally_point_xz[idx]       = Vec2fx{ pos_xz.x + spec.radius_m + fx32::from_int(6), pos_xz.z };
    buildings.mirror_entity[idx]        = ent_res.value;
    buildings.garrison_count[idx]       = 0u;
    for (u32 g = 0u; g < MAX_BUILDING_GARRISON; ++g) {
        buildings.garrison_archetype[idx][g] = 0u;
        buildings.garrison_hp[idx][g]        = 0u;
    }
    if (!instant_complete) {
        const u32 md = entities.resolve_dense(ent_res.value);
        if (md != INVALID_DENSE_IDX) {
            entities.flags[md] |= EntityFlags::UnderConstruction;
            entities.hp[md] = buildings.hp[idx];
        }
    }

    if (instant_complete && border_rad.raw > 0) {
        buildings.territory_dirty = 1u;
    }

    return Result<u32>::ok(new_uid);
}

Result<void> building_enqueue_train(
    BuildingStore& buildings,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS],
    u32 building_uid,
    u8 player_id,
    u16 unit_archetype_id,
    const db::GameDb* game_db_or_null) noexcept
{
    if (player_id >= MAX_PLAYERS) return Result<void>::err(ErrorCode::InvalidArgument);
    const u32 idx = buildings.find_by_uid(building_uid);
    if (idx == INVALID_DENSE_IDX) return Result<void>::err(ErrorCode::OutOfBounds);
    if (buildings.player_id[idx] != player_id || buildings.completed[idx] == 0u) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    if (buildings.train_queue_count[idx] >= BUILDING_QUEUE_CAP) {
        return Result<void>::err(ErrorCode::OutOfMemory);
    }

    const UnitTrainSpec uspec = resolve_unit_train_spec(unit_archetype_id, game_db_or_null);
    const TechState& ts = techs[player_id];
    PlayerEconState& pe = players[player_id];

    if (ts.current_age < uspec.min_age) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    if ((ts.unlocked_mask & uspec.required_tech_mask) != uspec.required_tech_mask) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    if (pe.population_used >= pe.population_cap) {
        return Result<void>::err(ErrorCode::OutOfMemory);
    }
    ResourceBundle ucost = uspec.cost;
    if (pe.government_type == static_cast<u8>(GovernmentType::Despotism)) {
        for (u32 r = 0u; r < NUM_RESOURCES; ++r) ucost.milli[r] = (ucost.milli[r] * 85LL) / 100LL;
    }
    if (!econ_try_spend(pe, ucost)) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }

    const u8 qpos = buildings.train_queue_count[idx]++;
    buildings.train_queue[idx][qpos] = unit_archetype_id;
    if (qpos == 0u) {
        u16 tt = uspec.train_ticks;
        if (ts.has_tech(TechBit::FutureAI)) tt = static_cast<u16>((tt > 4u) ? (tt / 2u) : 2u);
        else if (pe.government_type == static_cast<u8>(GovernmentType::Socialism) ||
                 pe.nation_id == static_cast<u8>(NationId::Japanese)) {
            tt = static_cast<u16>((tt * 80u) / 100u);
        }
        buildings.train_ticks_left[idx] = (tt > 0u) ? tt : 1u;
    }
    return Result<void>::ok();
}

Result<void> tech_try_research(
    PlayerEconState& player,
    TechState& tech,
    u8 tech_id,
    const db::GameDb* game_db_or_null) noexcept
{
    if (tech_id >= NUM_TECHS) return Result<void>::err(ErrorCode::InvalidArgument);
    if (tech.has_tech(tech_id)) return Result<void>::err(ErrorCode::InvalidArgument);

    const TechSpec spec = resolve_tech_spec(tech_id, game_db_or_null);
    if (tech.current_age < spec.min_age) return Result<void>::err(ErrorCode::InvalidArgument);
    if ((tech.unlocked_mask & spec.prereq_mask) != spec.prereq_mask) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    if (!econ_try_spend(player, spec.cost)) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }

    tech.unlocked_mask |= (1ull << tech_id);
    switch (spec.track) {
        case 0u: tech.civic_level++; break;
        case 1u: tech.military_level++; break;
        case 2u:
            tech.commerce_level++;
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                player.commerce_cap_per_min.milli[r] += 100LL * ECON_MILLI_UNIT;
            }
            break;
        case 3u: tech.science_level++; break;
        case 4u:
            if (tech_id >= TechBit::FutureAI && tech_id <= TechBit::FutureWorldGovernment) {
                player.future_tech_mask |= static_cast<u8>(1u << (tech_id - TechBit::FutureAI));
                if (tech_id == TechBit::FutureGlobalProsperity) {
                    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                        player.commerce_cap_per_min.milli[r] = 9999LL * ECON_MILLI_UNIT;
                    }
                }
            }
            break;
        default: break;
    }
    return Result<void>::ok();
}

Result<void> tech_try_advance_age(
    PlayerEconState& player,
    TechState& tech,
    BuildingStore& buildings,
    EntityStore* entities_or_null,
    u8 player_id,
    const db::GameDb* game_db_or_null) noexcept
{
    if (player_id >= MAX_PLAYERS) return Result<void>::err(ErrorCode::InvalidArgument);
    if (tech.current_age + 1u >= NUM_AGES) return Result<void>::err(ErrorCode::InvalidArgument);
    const u8 next_age = static_cast<u8>(tech.current_age + 1u);
    const AgeSpec& spec = get_age_spec(next_age);

    ResourceBundle adv_cost = spec.advance_cost;
    if (game_db_or_null != nullptr && game_db_or_null->is_valid()) {
        const db::AgeDef* ad = game_db_or_null->get_age(next_age);
        if (ad != nullptr) {
            adv_cost = resource_bundle_from_db_cost(ad->advance_cost);
        }
    }

    if (!econ_try_spend(player, adv_cost)) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }

    tech.current_age   = next_age;
    player.current_age = next_age;

    // Update commerce caps to at least new Age base + commerce tech bonus
    const i64 cap_pm = (spec.base_commerce_cap_pm + static_cast<i64>(tech.commerce_level) * 100LL) * ECON_MILLI_UNIT;
    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
        if (player.commerce_cap_per_min.milli[r] < cap_pm) {
            player.commerce_cap_per_min.milli[r] = cap_pm;
        }
    }

    // Automatic global Era upgrade strictly filtered to advancing player_id
    if (entities_or_null != nullptr) {
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.completed[b] == 0u) continue;
            if (buildings.player_id[b] != player_id) continue;
            const u32 md = buildings.mirror_entity[b].is_null() ? INVALID_DENSE_IDX : entities_or_null->resolve_dense(buildings.mirror_entity[b]);
            if (md != INVALID_DENSE_IDX && entities_or_null->hp[md] > 0) {
                const i32 bonus = buildings.max_hp[b] / 10;
                buildings.max_hp[b] += bonus;
                buildings.hp[b] += bonus;
                entities_or_null->max_hp[md] = buildings.max_hp[b];
                entities_or_null->hp[md] = buildings.hp[b];
            }
        }
        for (u32 d = 0u; d < entities_or_null->active_count; ++d) {
            if ((entities_or_null->flags[d] & EntityFlags::Alive) == 0u) continue;
            if (entities_or_null->player_id[d] != player_id) continue;
            if (entities_or_null->archetype_id[d] >= 100u) continue;
            const i32 bonus = (entities_or_null->max_hp[d] * 12) / 100;
            if (bonus > 0) {
                entities_or_null->max_hp[d] += bonus;
                entities_or_null->hp[d] += bonus;
            }
        }
    }

    buildings.territory_dirty = 1u;
    return Result<void>::ok();
}

Result<void> senate_choose_government(
    PlayerEconState (&players)[MAX_PLAYERS],
    const BuildingStore& buildings,
    EntityStore& entities,
    u8 player_id,
    GovernmentType gov) noexcept
{
    if (player_id >= MAX_PLAYERS || players[player_id].alive == 0u) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    const u8 gval = static_cast<u8>(gov);
    if (gval < 1u || gval > 6u) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    // Require a completed Senate (or Age >= 1 CityCenter fallback for quick-switch)
    Vec2fx spawn_xz{};
    bool found_anchor = false;
    for (u32 b = 0u; b < buildings.active_count; ++b) {
        if (buildings.player_id[b] != player_id || buildings.completed[b] == 0u) continue;
        const auto bt = static_cast<BuildingType>(buildings.type_id[b]);
        if (bt == BuildingType::Senate) {
            spawn_xz = buildings.rally_point_xz[b];
            found_anchor = true;
            break;
        }
        if (bt == BuildingType::CityCenter && !found_anchor) {
            spawn_xz = buildings.rally_point_xz[b];
            found_anchor = true;
        }
    }
    if (!found_anchor) return Result<void>::err(ErrorCode::InvalidArgument);

    players[player_id].government_type = gval;

    // Spawn Patriot hero if player doesn't already have one alive
    bool has_patriot = false;
    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if (entities.player_id[d] == player_id && entities.archetype_id[d] == ARCHETYPE_PATRIOT) {
            has_patriot = true;
            break;
        }
    }
    if (!has_patriot) {
        const UnitTrainSpec& ps = get_unit_train_spec(ARCHETYPE_PATRIOT);
        SpawnParams sp{};
        sp.archetype_id  = ARCHETYPE_PATRIOT;
        sp.player_id     = player_id;
        sp.domain        = ps.domain;
        sp.pos           = Vec3fx::from_xz(spawn_xz, fx32::zero());
        sp.move_speed    = ps.move_speed;
        sp.radius        = ps.radius_m;
        sp.max_hp        = ps.max_hp;
        sp.max_capacitor = ps.max_capacitor;
        if (entities.spawn(sp).is_ok()) {
            players[player_id].patriot_alive = 1u;
        }
    }
    return Result<void>::ok();
}

u32 trigger_town_alarm(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u8 player_id,
    u8 mode) noexcept
{
    if (player_id >= MAX_PLAYERS || players[player_id].alive == 0u) return 0u;
    const bool activate = (mode == 2u) ? (players[player_id].town_alarm_active == 0u) : (mode != 0u);
    players[player_id].town_alarm_active = activate ? 1u : 0u;

    u32 affected = 0u;
    if (activate) {
        // Garrison nearby Citizens (<= 120 m) into friendly CityCenters
        for (u32 d = 0u; d < entities.active_count; ++d) {
            if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if ((entities.flags[d] & EntityFlags::Garrisoned) != 0u) continue;
            if (entities.player_id[d] != player_id || entities.archetype_id[d] != ARCHETYPE_CITIZEN) continue;
            const i64 ux = static_cast<i64>(entities.curr_pos[d].x.raw >> 16);
            const i64 uz = static_cast<i64>(entities.curr_pos[d].z.raw >> 16);
            u32 best_b = INVALID_DENSE_IDX;
            i64 best_dsq = 120LL * 120LL + 1LL;
            for (u32 b = 0u; b < buildings.active_count; ++b) {
                if (buildings.player_id[b] != player_id || buildings.completed[b] == 0u) continue;
                const auto bt = static_cast<BuildingType>(buildings.type_id[b]);
                if (bt != BuildingType::CityCenter && bt != BuildingType::Fort) continue;
                if (buildings.garrison_count[b] >= MAX_BUILDING_GARRISON) continue;
                const i64 dx = static_cast<i64>(buildings.pos[b].x.raw >> 16) - ux;
                const i64 dz = static_cast<i64>(buildings.pos[b].z.raw >> 16) - uz;
                const i64 dsq = dx * dx + dz * dz;
                if (dsq < best_dsq) { best_dsq = dsq; best_b = b; }
            }
            if (best_b != INVALID_DENSE_IDX) {
                if (building_garrison_unit(buildings, entities, best_b, entities.handle[d])) {
                    entities.flags[d] |= EntityFlags::UnderAlarm;
                    affected++;
                }
            }
        }
    } else {
        // All-Clear: ungarrison all friendly CityCenters & Forts
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.player_id[b] != player_id || buildings.completed[b] == 0u) continue;
            if (buildings.garrison_count[b] > 0u) {
                affected += building_ungarrison_all(buildings, entities, b);
            }
        }
        for (u32 d = 0u; d < entities.active_count; ++d) {
            if (entities.player_id[d] == player_id) {
                entities.flags[d] &= ~EntityFlags::UnderAlarm;
            }
        }
    }
    return affected;
}

u32 buildings_step_tick(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS],
    u8 (&territory_owner)[TERRITORY_CELLS],
    const u8* surface_grid_or_null,
    const db::GameDb* game_db_or_null) noexcept
{
    u32 spawned_this_tick = 0u;

    // 1. Reset per-player building income, pop_cap, cities_owned before summing
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        if (players[pid].alive == 0u) continue;
        players[pid].income_per_min = ResourceBundle::from_units(30, 30, 15, 0, 15, 10);
        players[pid].population_cap = 200u + get_age_spec(techs[pid].current_age).pop_cap_bonus
                                           + static_cast<u32>(techs[pid].military_level) * 25u;
        players[pid].cities_owned    = 0u;
        players[pid].wonder_count    = 0u;
        players[pid].patriot_alive   = 0u;
        players[pid].attrition_level = static_cast<u8>(2u + techs[pid].civic_level * 2u);
    }

    // 2. Step construction, training queues, and destroy dead buildings
    u32 i = 0u;
    while (i < buildings.active_count) {
        // Sync HP from mirror entity if alive
        if (!buildings.mirror_entity[i].is_null()) {
            const u32 d = entities.resolve_dense(buildings.mirror_entity[i]);
            if (d == INVALID_DENSE_IDX || entities.hp[d] <= 0) {
                buildings.remove_at_dense(i, entities);
                continue;
            }
            if (buildings.completed[i] != 0u) {
                buildings.hp[i] = entities.hp[d];
            }
        }
        if (buildings.hp[i] <= 0) {
            buildings.remove_at_dense(i, entities);
            continue;
        }

        const u8 pid = buildings.player_id[i];
        const auto btype = static_cast<BuildingType>(buildings.type_id[i]);
        const BuildingSpec bspec = resolve_building_spec(btype, game_db_or_null);

        if (buildings.completed[i] == 0u) {
            buildings.build_progress_ticks[i]++;
            // Linear HP ramp during construction
            const i32 target_hp = (buildings.max_hp[i] * static_cast<i32>(buildings.build_progress_ticks[i]))
                                / (buildings.build_total_ticks[i] > 0u ? static_cast<i32>(buildings.build_total_ticks[i]) : 1);
            if (target_hp > buildings.hp[i]) {
                buildings.hp[i] = target_hp;
                const u32 d = entities.resolve_dense(buildings.mirror_entity[i]);
                if (d != INVALID_DENSE_IDX) entities.hp[d] = target_hp;
            }
            if (buildings.build_progress_ticks[i] >= buildings.build_total_ticks[i]) {
                buildings.completed[i] = 1u;
                buildings.hp[i] = buildings.max_hp[i];
                const u32 d = entities.resolve_dense(buildings.mirror_entity[i]);
                if (d != INVALID_DENSE_IDX) {
                    entities.hp[d] = buildings.max_hp[i];
                    entities.flags[d] &= ~EntityFlags::UnderConstruction;
                }
                if (btype == BuildingType::MissileSilo) {
                    buildings.silo_missiles[i] = 1u;
                }
                if (buildings.territory_radius[i].raw > 0) {
                    buildings.territory_dirty = 1u;
                }
            }
        }
        if (buildings.completed[i] != 0u) {
            // Operational building contributes income + pop cap + city count + Market commerce cap
            if (pid < MAX_PLAYERS && players[pid].alive != 0u) {
                players[pid].income_per_min.add(bspec.income_pm);
                players[pid].population_cap += bspec.pop_cap_bonus;
                if (btype == BuildingType::Market) {
                    const i64 mkt_cap = (get_age_spec(techs[pid].current_age).base_commerce_cap_pm
                                       + static_cast<i64>(techs[pid].commerce_level) * 100LL
                                       + 25LL) * ECON_MILLI_UNIT;
                    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                        if (players[pid].commerce_cap_per_min.milli[r] < mkt_cap) {
                            players[pid].commerce_cap_per_min.milli[r] = mkt_cap;
                        }
                    }
                }
                if (btype == BuildingType::Wonder) {
                    players[pid].wonder_count++;
                }
                if (btype == BuildingType::CityCenter) {
                    players[pid].cities_owned++;
                    const u8 ctier = compute_city_tier(buildings, i, techs[pid].current_age);
                    i32 extra_m = static_cast<i32>(ctier) * 30;
                    if (players[pid].nation_id == static_cast<u8>(NationId::Romans)) extra_m += 30;
                    if (techs[pid].has_tech(TechBit::FutureWorldGovernment)) extra_m += 40;
                    const fx32 target_rad = bspec.border_radius_m
                        + get_age_spec(techs[pid].current_age).city_border_bonus_m
                        + fx32::from_int(static_cast<i32>(techs[pid].civic_level) * 20 + extra_m);
                    if (buildings.territory_radius[i].raw != target_rad.raw) {
                        buildings.territory_radius[i] = target_rad;
                        buildings.territory_dirty = 1u;
                    }
                }
            }

            // Advance training queue
            if (buildings.train_queue_count[i] > 0u) {
                if (buildings.train_ticks_left[i] > 0u) {
                    buildings.train_ticks_left[i]--;
                }
                if (buildings.train_ticks_left[i] == 0u) {
                    const u16 arch = buildings.train_queue[i][0];
                    const UnitTrainSpec uspec = resolve_unit_train_spec(arch, game_db_or_null);
                    SpawnParams sp{};
                    sp.archetype_id    = arch;
                    sp.player_id       = pid;
                    sp.domain          = uspec.domain;
                    sp.pos             = Vec3fx::from_xz(buildings.rally_point_xz[i], fx32::zero());
                    sp.move_speed      = uspec.move_speed;
                    sp.radius          = uspec.radius_m;
                    sp.max_hp          = uspec.max_hp + static_cast<i32>(techs[pid].military_level) * 15;
                    sp.aps_max_charges = uspec.aps_charges;
                    sp.max_capacitor   = uspec.max_capacitor;
                    auto res = entities.spawn(sp);
                    if (res.is_ok()) {
                        spawned_this_tick++;
                    }
                    // Shift queue left
                    for (u8 q = 1u; q < buildings.train_queue_count[i]; ++q) {
                        buildings.train_queue[i][q - 1u] = buildings.train_queue[i][q];
                    }
                    buildings.train_queue_count[i]--;
                    buildings.train_queue[i][buildings.train_queue_count[i]] = 0u;
                    if (buildings.train_queue_count[i] > 0u) {
                        buildings.train_ticks_left[i] = resolve_unit_train_spec(buildings.train_queue[i][0], game_db_or_null).train_ticks;
                    }
                }
            }
        }
        ++i;
    }

    // 2b. Apply Government, Nation, Rare Resource, and Future Tech income modifiers
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        if (players[pid].alive == 0u) continue;
        PlayerEconState& p = players[pid];
        const auto gov = static_cast<GovernmentType>(p.government_type);
        if (gov == GovernmentType::Republic) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] * 115LL) / 100LL;
        } else if (gov == GovernmentType::Monarchy) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Food)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Food)] * 115LL) / 100LL;
        } else if (gov == GovernmentType::Democracy) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Knowledge)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Knowledge)] * 125LL) / 100LL;
        } else if (gov == GovernmentType::Socialism) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Timber)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Timber)] * 120LL) / 100LL;
            p.income_per_min.milli[static_cast<u32>(ResourceType::Metal)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Metal)] * 120LL) / 100LL;
        } else if (gov == GovernmentType::Capitalism) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] * 130LL) / 100LL;
            p.income_per_min.milli[static_cast<u32>(ResourceType::Oil)] += 40LL * ECON_MILLI_UNIT;
        }
        if (p.nation_id == static_cast<u8>(NationId::Americans)) {
            p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] =
                (p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] * 115LL) / 100LL;
        }
        // Rare resource passive bonuses (bits 0..3)
        if ((p.rare_res_mask & 1u) != 0u) p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] += 25LL * ECON_MILLI_UNIT;
        if ((p.rare_res_mask & 2u) != 0u) p.income_per_min.milli[static_cast<u32>(ResourceType::Food)] += 25LL * ECON_MILLI_UNIT;
        if ((p.rare_res_mask & 4u) != 0u) p.income_per_min.milli[static_cast<u32>(ResourceType::Knowledge)] += 25LL * ECON_MILLI_UNIT;
        if ((p.rare_res_mask & 8u) != 0u) p.income_per_min.milli[static_cast<u32>(ResourceType::Wealth)] += 35LL * ECON_MILLI_UNIT;
        if (techs[pid].has_tech(TechBit::FutureGlobalProsperity)) {
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                p.income_per_min.milli[r] = (p.income_per_min.milli[r] * 140LL) / 100LL;
            }
        }
    }

    // 3. Recount population_used from active mobile units
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        players[pid].population_used = 0u;
    }
    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if (static_cast<MovementDomain>(entities.domain[d]) == MovementDomain::Static_Building) continue;
        const u8 pid = entities.player_id[d];
        if (pid < MAX_PLAYERS) {
            players[pid].population_used++;
            if (entities.archetype_id[d] == ARCHETYPE_PATRIOT) {
                players[pid].patriot_alive = 1u;
            }
        }
    }

    // 4. Rebuild 512x512 territory grid if dirty
    if (buildings.territory_dirty != 0u) {
        TerritoryAnchor anchors[MAX_BUILDINGS]{};
        u32 anc_count = 0u;
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.completed[b] == 0u) continue;
            if (buildings.territory_radius[b].raw <= 0) continue;
            anchors[anc_count++] = TerritoryAnchor{
                buildings.pos[b].xz(),
                buildings.territory_radius[b],
                static_cast<u8>(buildings.player_id[b] + 1u),
                {}
            };
        }
        territory_rasterize_fixed(anchors, anc_count, surface_grid_or_null, territory_owner, players);
        buildings.territory_dirty = 0u;
    }

    return spawned_this_tick;
}


bool building_garrison_unit(
    BuildingStore& buildings,
    EntityStore& entities,
    u32 building_idx,
    EntityHandle unit_handle) noexcept
{
    if (building_idx >= buildings.active_count || buildings.completed[building_idx] == 0u) return false;
    const auto bt = static_cast<BuildingType>(buildings.type_id[building_idx]);
    if (bt != BuildingType::CityCenter && bt != BuildingType::Fort) return false;
    if (buildings.garrison_count[building_idx] >= MAX_BUILDING_GARRISON) return false;

    const u32 d = entities.resolve_dense(unit_handle);
    if (d == INVALID_DENSE_IDX) return false;
    if (entities.player_id[d] != buildings.player_id[building_idx]) return false;
    const auto dom = static_cast<MovementDomain>(entities.domain[d]);
    if (dom != MovementDomain::Land_Infantry && dom != MovementDomain::Land_Heavy) return false;

    const u8 slot = buildings.garrison_count[building_idx];
    buildings.garrison_archetype[building_idx][slot] = entities.archetype_id[d];
    const i32 cur_hp = entities.hp[d];
    buildings.garrison_hp[building_idx][slot] = static_cast<u16>(
        cur_hp <= 0 ? 1 : (cur_hp > 65535 ? 65535 : cur_hp));
    entities.mark_for_destroy(unit_handle);
    buildings.garrison_count[building_idx] = static_cast<u8>(slot + 1u);
    return true;
}

u32 building_ungarrison_all(
    BuildingStore& buildings,
    EntityStore& entities,
    u32 building_idx,
    const db::GameDb* game_db_or_null) noexcept
{
    if (building_idx >= buildings.active_count) return 0u;
    const u8 count = buildings.garrison_count[building_idx];
    if (count == 0u) return 0u;

    u32 spawned = 0u;
    for (u8 i = 0u; i < count; ++i) {
        const u16 arch = buildings.garrison_archetype[building_idx][i];
        const i32 saved_hp = static_cast<i32>(buildings.garrison_hp[building_idx][i]);
        const UnitTrainSpec uspec = resolve_unit_train_spec(arch, game_db_or_null);
        SpawnParams sp{};
        sp.player_id       = buildings.player_id[building_idx];
        sp.archetype_id    = arch;
        sp.domain          = uspec.domain;
        sp.pos             = Vec3fx::from_xz({
            buildings.pos[building_idx].x + fx32::from_int(14 + static_cast<i32>(i) * 3),
            buildings.pos[building_idx].z + fx32::from_int(14)
        }, fx32::zero());
        sp.move_speed      = uspec.move_speed;
        sp.radius          = uspec.radius_m;
        sp.max_hp          = (saved_hp > uspec.max_hp) ? saved_hp : uspec.max_hp;
        sp.aps_max_charges = uspec.aps_charges;
        sp.max_capacitor   = uspec.max_capacitor;
        auto res = entities.spawn(sp);
        if (res.is_ok()) {
            const u32 nd = entities.resolve_dense(res.value);
            if (nd != INVALID_DENSE_IDX && saved_hp > 0) {
                entities.hp[nd] = saved_hp;
            }
            spawned++;
        }
        buildings.garrison_archetype[building_idx][i] = 0u;
        buildings.garrison_hp[building_idx][i]        = 0u;
    }
    buildings.garrison_count[building_idx] = 0u;
    return spawned;
}


CityCaptureResult step_city_capture_and_garrison_tick(
    BuildingStore& buildings,
    EntityStore& entities,
    ProjectileStore& projectiles,
    const SpatialGrid& grid,
    u32 current_tick,
    CombatTickStats& out_stats) noexcept
{
    CityCaptureResult res{};
    u32 nearby[32]{};

    for (u32 b = 0u; b < buildings.active_count; ++b) {
        const u8 owner = buildings.player_id[b];
        const auto bt = static_cast<BuildingType>(buildings.type_id[b]);
        const Vec2fx bpos = buildings.pos[b].xz();

        // 1. Citizen Construction Boost: friendly Citizens within 26 m speed up construction by 3x
        if (buildings.completed[b] == 0u) {
            const u32 n = grid.query_radius(entities, bpos, fx32::from_int(26), nearby, 32u);
            u32 builders = 0u;
            for (u32 k = 0u; k < n && builders < 3u; ++k) {
                const u32 d = nearby[k];
                if (entities.player_id[d] == owner && entities.archetype_id[d] == ARCHETYPE_CITIZEN) {
                    builders++;
                }
            }
            if (builders > 0u) {
                buildings.build_progress_ticks[b] = static_cast<u16>(
                    buildings.build_progress_ticks[b] + builders * 2u);
            }
            continue;
        }

        // 2. Rise of Nations City Capture: weakened CityCenter (<= 15% HP) flips to nearby enemy mobile unit within 42 m
        if (bt == BuildingType::CityCenter && buildings.hp[b] > 0 &&
            (static_cast<i64>(buildings.hp[b]) * 100LL) <= (static_cast<i64>(buildings.max_hp[b]) * 15LL))
        {
            const u32 n = grid.query_radius(entities, bpos, fx32::from_int(42), nearby, 32u);
            u8 capturer = 0xFFu;
            for (u32 k = 0u; k < n; ++k) {
                const u32 d = nearby[k];
                if (entities.player_id[d] == owner) continue;
                if (static_cast<MovementDomain>(entities.domain[d]) == MovementDomain::Static_Building) continue;
                if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
                capturer = entities.player_id[d];
                break;
            }
            if (capturer < MAX_PLAYERS) {
                buildings.player_id[b]         = capturer;
                buildings.hp[b]                = buildings.max_hp[b] / 2;
                buildings.garrison_count[b]    = 0u;
                for (u32 g = 0u; g < MAX_BUILDING_GARRISON; ++g) {
                    buildings.garrison_archetype[b][g] = 0u;
                    buildings.garrison_hp[b][g]        = 0u;
                }
                buildings.train_queue_count[b] = 0u;
                buildings.train_ticks_left[b]  = 0u;
                buildings.territory_dirty      = 1u;
                if (!buildings.mirror_entity[b].is_null()) {
                    const u32 md = entities.resolve_dense(buildings.mirror_entity[b]);
                    if (md != INVALID_DENSE_IDX) {
                        entities.player_id[md] = capturer;
                        entities.hp[md]        = buildings.hp[b];
                    }
                }
                res.captured_count++;
                res.last_old_owner = owner;
                res.last_new_owner = capturer;
                continue;
            }
        }

        // 3. Garrison & CityCenter Militia Defensive Fire (1 Hz)
        if ((current_tick % 20u) == 0u &&
            (bt == BuildingType::CityCenter || (bt == BuildingType::Fort && buildings.garrison_count[b] > 0u)))
        {
            const u32 n = grid.query_radius(entities, bpos, fx32::from_int(65), nearby, 32u);
            u32 best_d = INVALID_DENSE_IDX;
            i64 best_dsq = 65LL * 65LL + 1LL;

            for (u32 k = 0u; k < n; ++k) {
                const u32 d = nearby[k];
                if (entities.player_id[d] == owner) continue;
                if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
                if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
                const i64 dx = static_cast<i64>((entities.curr_pos[d].x.raw - bpos.x.raw) >> 16);
                const i64 dz = static_cast<i64>((entities.curr_pos[d].z.raw - bpos.z.raw) >> 16);
                const i64 dsq = dx * dx + dz * dz;
                if (dsq < best_dsq) {
                    best_dsq = dsq;
                    best_d = d;
                }
            }
            if (best_d != INVALID_DENSE_IDX) {
                const Vec3fx start_p{ bpos.x, fx32::from_int(6), bpos.z };
                const Vec3fx target_p = entities.curr_pos[best_d];
                const Vec2fx dir = normalize_safe(Vec2fx{ target_p.x - start_p.x, target_p.z - start_p.z });
                const fx32 spd = fx32::from_int(60);
                const Vec3fx vel{ dir.x * spd, fx32::from_int(2), dir.z * spd };
                const i32 dmg = 18 + static_cast<i32>(buildings.garrison_count[b]) * 12;
                const EntityHandle best_h = entities.handle[best_d];
                if (projectiles.spawn(buildings.mirror_entity[b], best_h, owner, ProjectileKind::Bullet,
                                      start_p, vel, fx32::from_int(-4), dmg, fx32::zero(), 35u, false).is_ok()) {
                    out_stats.shots_fired++;
                    out_stats.push_event(start_p, 0u, owner, 1u);
                }
            }
        }
    }
    return res;
}

void step_unit_separation_tick(
    EntityStore& entities,
    const SpatialGrid& grid,
    const BuildingStore& buildings) noexcept
{
    const u32 count = entities.active_count;
    u32 nearby[16]{};

    for (u32 d = 0u; d < count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (static_cast<MovementDomain>(entities.domain[d]) == MovementDomain::Static_Building) continue;

        const Vec2fx pos = entities.curr_pos[d].xz();
        const fx32 my_r = entities.radius[d];
        i64 push_x = 0;
        i64 push_z = 0;

        // 1. Unit-to-unit soft separation
        const u32 n = grid.query_radius(entities, pos, fx32::from_int(7), nearby, 16u, d);
        for (u32 k = 0u; k < n; ++k) {
            const u32 od = nearby[k];
            if (static_cast<MovementDomain>(entities.domain[od]) == MovementDomain::Static_Building) continue;

            const i64 dx = static_cast<i64>(pos.x.raw) - static_cast<i64>(entities.curr_pos[od].x.raw);
            const i64 dz = static_cast<i64>(pos.z.raw) - static_cast<i64>(entities.curr_pos[od].z.raw);
            const i64 min_sep = static_cast<i64>(my_r.raw) + static_cast<i64>(entities.radius[od].raw) + (1LL << 16);
            const i64 dsq_hi = ((dx >> 8) * (dx >> 8)) + ((dz >> 8) * (dz >> 8));
            const i64 sep_hi = (min_sep >> 8) * (min_sep >> 8);
            if (dsq_hi < sep_hi) {
                if (dx == 0 && dz == 0) {
                    push_x += ((d & 1u) != 0u) ? (1LL << 14) : -(1LL << 14);
                    push_z += ((d & 2u) != 0u) ? (1LL << 14) : -(1LL << 14);
                } else {
                    push_x += (dx >> 2);
                    push_z += (dz >> 2);
                }
            }
        }

        // 2. Push mobile units cleanly outside building footprints
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            const i64 dx = static_cast<i64>(pos.x.raw) - static_cast<i64>(buildings.pos[b].x.raw);
            const i64 dz = static_cast<i64>(pos.z.raw) - static_cast<i64>(buildings.pos[b].z.raw);
            const i64 b_rad = static_cast<i64>(buildings.radius[b].raw) + static_cast<i64>(my_r.raw) + (2LL << 16);
            if (dx > -b_rad && dx < b_rad && dz > -b_rad && dz < b_rad) {
                const i64 dsq_hi = ((dx >> 8) * (dx >> 8)) + ((dz >> 8) * (dz >> 8));
                const i64 rad_hi = (b_rad >> 8) * (b_rad >> 8);
                if (dsq_hi < rad_hi) {
                    if (dx == 0 && dz == 0) {
                        push_x += (1LL << 15);
                    } else {
                        push_x += (dx >> 1);
                        push_z += (dz >> 1);
                    }
                }
            }
        }

        if (push_x != 0 || push_z != 0) {
            constexpr i64 MAX_PUSH = (1LL << 15); // 0.5 m max nudge per tick
            if (push_x >  MAX_PUSH) push_x =  MAX_PUSH;
            if (push_x < -MAX_PUSH) push_x = -MAX_PUSH;
            if (push_z >  MAX_PUSH) push_z =  MAX_PUSH;
            if (push_z < -MAX_PUSH) push_z = -MAX_PUSH;
            entities.curr_pos[d].x = clamp_fx(fx32::from_raw(entities.curr_pos[d].x.raw + static_cast<i32>(push_x)), fx32::zero(), fx32::from_int(4095));
            entities.curr_pos[d].z = clamp_fx(fx32::from_raw(entities.curr_pos[d].z.raw + static_cast<i32>(push_z)), fx32::zero(), fx32::from_int(4095));
        }
    }
}


CaravanTickResult step_trade_caravans_tick(
    EntityStore& entities,
    const BuildingStore& buildings,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS]) noexcept
{
    CaravanTickResult out{};
    constexpr i64 ARRIVE_RSQ = 26LL * 26LL;

    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        if (players[pid].alive == 0u) continue;

        Vec2fx hubs[16]{};
        u32 hub_count = 0u;
        u32 market_count = 0u;
        Vec2fx first_market{};

        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.player_id[b] != pid || buildings.completed[b] == 0u) continue;
            const auto bt = static_cast<BuildingType>(buildings.type_id[b]);
            if (bt == BuildingType::CityCenter && hub_count < 16u) {
                hubs[hub_count++] = buildings.pos[b].xz();
            } else if (bt == BuildingType::Market) {
                if (market_count == 0u) first_market = buildings.pos[b].xz();
                market_count++;
            }
        }
        if (market_count == 0u || hub_count == 0u) continue;
        // If player only has 1 city, shuttle between City Center and Market
        if (hub_count == 1u) {
            hubs[hub_count++] = first_market;
        }

        // Count active caravans for this player and advance their shuttle routes
        u32 caravan_count = 0u;
        const u32 n_ent = entities.active_count;
        for (u32 d = 0u; d < n_ent; ++d) {
            if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
            if (entities.player_id[d] != pid || entities.archetype_id[d] != ARCHETYPE_CARAVAN) continue;
            caravan_count++;

            const i64 cx = entities.curr_pos[d].x.raw >> 16;
            const i64 cz = entities.curr_pos[d].z.raw >> 16;
            const i64 tx = entities.target_pos_xz[d].x.raw >> 16;
            const i64 tz = entities.target_pos_xz[d].z.raw >> 16;
            const i64 dx = cx - tx;
            const i64 dz = cz - tz;

            const bool idle = (entities.current_order[d] == static_cast<u8>(OrderType::Idle));
            const bool arrived = (dx * dx + dz * dz <= ARRIVE_RSQ);
            if (idle || arrived) {
                if (arrived && !idle) {
                    const u32 clvl = techs[pid].commerce_level;
                    const i64 w_gain = 35LL + static_cast<i64>(clvl) * 15LL;
                    const i64 f_gain = 15LL + static_cast<i64>(clvl) * 5LL;
                    players[pid].stockpile.milli[4] += w_gain * ECON_MILLI_UNIT;
                    players[pid].stockpile.milli[0] += f_gain * ECON_MILLI_UNIT;
                    out.deliveries++;
                    out.wealth_earned += static_cast<u32>(w_gain);
                }
                // Pick the farthest hub from current position as next trade destination
                u32 best_h = 0u;
                i64 best_dsq = -1LL;
                for (u32 h = 0u; h < hub_count; ++h) {
                    const i64 hdx = cx - (hubs[h].x.raw >> 16);
                    const i64 hdz = cz - (hubs[h].z.raw >> 16);
                    const i64 dsq = hdx * hdx + hdz * hdz;
                    if (dsq > best_dsq) { best_dsq = dsq; best_h = h; }
                }
                entities.target_pos_xz[d] = hubs[best_h];
                entities.current_order[d] = static_cast<u8>(OrderType::Move);
                entities.flags[d] |= EntityFlags::Moving;
            }
        }

        const u32 desired = (market_count < hub_count) ? market_count : hub_count;
        if (caravan_count < desired) {
            SpawnParams sp{};
            sp.player_id    = static_cast<u8>(pid);
            sp.archetype_id = ARCHETYPE_CARAVAN;
            sp.domain       = MovementDomain::Land_Heavy;
            sp.pos          = Vec3fx::from_xz(first_market, fx32::zero());
            sp.move_speed   = fx32::from_int(10);
            sp.radius       = fx32::from_int(2);
            sp.max_hp       = 90;
            auto res = entities.spawn(sp);
            if (res.is_ok()) {
                const u32 cd = entities.resolve_dense(res.value);
                if (cd != INVALID_DENSE_IDX) {
                    entities.target_pos_xz[cd] = hubs[0];
                    entities.current_order[cd] = static_cast<u8>(OrderType::Move);
                    entities.flags[cd] |= EntityFlags::Moving;
                }
                out.spawned++;
            }
        }
    }
    return out;
}

} // namespace ron
