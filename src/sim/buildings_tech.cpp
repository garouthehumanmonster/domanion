#include "buildings_tech.hpp"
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
};

// Unit archetypes 0..7 spanning Infantry, Heavy Armor, APS Tank, SHORAD, UCAV, FPV, Supply UGV, Stealth Fighter
constexpr u32 K_NUM_UNIT_SPECS = 9u;
const UnitTrainSpec K_UNITS[K_NUM_UNIT_SPECS] = {
    // 0: Infantry Rifle Squad (Age I)
    { 0u, 0u, 0ull, ResourceBundle::from_units(40, 20, 10, 0,  0,  0), 40u, MovementDomain::Land_Infantry,        100, fx32::from_int(7),  fx32::one(),         0u, 0   },
    // 1: Cavalry / Mechanized Armor (Age I Light Cav -> Heavy Cav -> Early Tank)
    { 1u, 0u, 0ull, ResourceBundle::from_units(50, 20, 20, 0,  0,  0), 50u, MovementDomain::Land_Heavy,           150, fx32::from_int(12), fx32::from_int(2),   0u, 0   },
    // 2: Main Battle Tank w/ Hard-Kill APS (Age VI)
    { 2u, 5u, 0ull, ResourceBundle::from_units(20, 0,  120,40, 60, 0), 80u, MovementDomain::Land_Heavy,           450, fx32::from_int(9),  fx32::from_int(2),   4u, 0   },
    // 3: Laser SHORAD / C-RAM (Age VII)
    { 3u, 6u, 0ull, ResourceBundle::from_units(20, 0,  110,30, 90, 20),80u, MovementDomain::Land_Heavy,           280, fx32::from_int(8),  fx32::from_int(2),   2u, 100 },
    // 4: UCAV Strike Drone (Age VII)
    { 4u, 6u, 0ull, ResourceBundle::from_units(0,  0,  80, 40, 80, 30),70u, MovementDomain::Air_Low_Rotary_Swarm, 140, fx32::from_int(18), fx32::from_int(2),   0u, 0   },
    // 5: FPV Loitering Drone (Age VII)
    { 5u, 6u, 0ull, ResourceBundle::from_units(0,  0,  30, 10, 30, 10),30u, MovementDomain::Air_Low_Rotary_Swarm, 40,  fx32::from_int(22), fx32::one(),         0u, 0   },
    // 6: Supply Wagon / Supply UGV (Age I logistics escort, 48 m anti-attrition & heal aura)
    { 6u, 0u, 0ull, ResourceBundle::from_units(20, 60, 20, 0,  0,  0), 50u, MovementDomain::Land_Heavy,           180, fx32::from_int(9),  fx32::from_int(2),   0u, 0   },
    // 7: Stealth Air-Superiority Fighter (Age VIII)
    { 7u, 7u, (1ull << TechBit::Science4), ResourceBundle::from_units(0, 0, 180, 80, 160, 80), 100u, MovementDomain::Air_High_Sortie, 320, fx32::from_int(30), fx32::from_int(3), 0u, 0 },
    // 8: Citizen Builder / Gatherer (Age I, trained at CityCenter)
    { 8u, 0u, 0ull, ResourceBundle::from_units(50, 0, 0, 0, 0, 0), 35u, MovementDomain::Land_Infantry, 60, fx32::from_int(8), fx32::one(), 0u, 0 },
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

void BuildingStore::init() noexcept {
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wclass-memaccess"
#endif
    std::memset(this, 0, sizeof(BuildingStore));
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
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
    active_count = last;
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
    bool instant_complete) noexcept
{
    if (player_id >= MAX_PLAYERS) return Result<u32>::err(ErrorCode::InvalidArgument);
    if (buildings.active_count >= MAX_BUILDINGS) return Result<u32>::err(ErrorCode::OutOfMemory);

    const BuildingSpec& spec = get_building_spec(type);
    const TechState& ts = techs[player_id];
    PlayerEconState& pe = players[player_id];

    if (ts.current_age < spec.min_age) {
        return Result<u32>::err(ErrorCode::InvalidArgument);
    }

    // Non-CityCenter buildings must be placed inside friendly territory (once player owns territory)
    if (type != BuildingType::CityCenter && pe.territory_cells > 0u) {
        const u8 owner = territory_owner_at_world(territory_owner, pos_xz);
        if (owner != static_cast<u8>(player_id + 1u)) {
            return Result<u32>::err(ErrorCode::InvalidArgument);
        }
    }

    if (!instant_complete) {
        if (!econ_try_spend(pe, spec.cost)) {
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
    u16 unit_archetype_id) noexcept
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

    const UnitTrainSpec& uspec = get_unit_train_spec(unit_archetype_id);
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
    if (!econ_try_spend(pe, uspec.cost)) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }

    const u8 qpos = buildings.train_queue_count[idx]++;
    buildings.train_queue[idx][qpos] = unit_archetype_id;
    if (qpos == 0u) {
        buildings.train_ticks_left[idx] = uspec.train_ticks;
    }
    return Result<void>::ok();
}

Result<void> tech_try_research(
    PlayerEconState& player,
    TechState& tech,
    u8 tech_id) noexcept
{
    if (tech_id >= NUM_TECHS) return Result<void>::err(ErrorCode::InvalidArgument);
    if (tech.has_tech(tech_id)) return Result<void>::err(ErrorCode::InvalidArgument);

    const TechSpec& spec = get_tech_spec(tech_id);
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
        default: break;
    }
    return Result<void>::ok();
}

Result<void> tech_try_advance_age(
    PlayerEconState& player,
    TechState& tech,
    BuildingStore& buildings) noexcept
{
    if (tech.current_age + 1u >= NUM_AGES) return Result<void>::err(ErrorCode::InvalidArgument);
    const u8 next_age = static_cast<u8>(tech.current_age + 1u);
    const AgeSpec& spec = get_age_spec(next_age);

    if (!econ_try_spend(player, spec.advance_cost)) {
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

    buildings.territory_dirty = 1u;
    return Result<void>::ok();
}

u32 buildings_step_tick(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS],
    u8 (&territory_owner)[TERRITORY_CELLS],
    const u8* surface_grid_or_null) noexcept
{
    u32 spawned_this_tick = 0u;

    // 1. Reset per-player building income, pop_cap, cities_owned before summing
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        if (players[pid].alive == 0u) continue;
        players[pid].income_per_min = ResourceBundle::from_units(30, 30, 15, 0, 15, 10);
        players[pid].population_cap = 200u + get_age_spec(techs[pid].current_age).pop_cap_bonus
                                           + static_cast<u32>(techs[pid].military_level) * 25u;
        players[pid].cities_owned   = 0u;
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
        const BuildingSpec& bspec = get_building_spec(btype);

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
                if (d != INVALID_DENSE_IDX) entities.hp[d] = buildings.max_hp[i];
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
                if (btype == BuildingType::CityCenter) {
                    players[pid].cities_owned++;
                    // Keep border radius synced with current Age & Civic tech
                    buildings.territory_radius[i] = bspec.border_radius_m
                        + get_age_spec(techs[pid].current_age).city_border_bonus_m
                        + fx32::from_int(static_cast<i32>(techs[pid].civic_level) * 20);
                }
            }

            // Advance training queue
            if (buildings.train_queue_count[i] > 0u) {
                if (buildings.train_ticks_left[i] > 0u) {
                    buildings.train_ticks_left[i]--;
                }
                if (buildings.train_ticks_left[i] == 0u) {
                    const u16 arch = buildings.train_queue[i][0];
                    const UnitTrainSpec& uspec = get_unit_train_spec(arch);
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
                        buildings.train_ticks_left[i] = get_unit_train_spec(buildings.train_queue[i][0]).train_ticks;
                    }
                }
            }
        }
        ++i;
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
    if (static_cast<MovementDomain>(entities.domain[d]) != MovementDomain::Land_Infantry) return false;

    entities.mark_for_destroy(unit_handle);
    buildings.garrison_count[building_idx]++;
    return true;
}

u32 building_ungarrison_all(
    BuildingStore& buildings,
    EntityStore& entities,
    u32 building_idx) noexcept
{
    if (building_idx >= buildings.active_count) return 0u;
    const u8 count = buildings.garrison_count[building_idx];
    if (count == 0u) return 0u;

    u32 spawned = 0u;
    for (u8 i = 0u; i < count; ++i) {
        SpawnParams sp{};
        sp.player_id    = buildings.player_id[building_idx];
        sp.archetype_id = 0u; // Infantry defender
        sp.domain       = MovementDomain::Land_Infantry;
        sp.pos          = Vec3fx::from_xz({
            buildings.pos[building_idx].x + fx32::from_int(14 + static_cast<i32>(i) * 3),
            buildings.pos[building_idx].z + fx32::from_int(14)
        }, fx32::zero());
        sp.move_speed   = fx32::from_int(7);
        sp.radius       = fx32::one();
        sp.max_hp       = 100;
        if (entities.spawn(sp).is_ok()) {
            spawned++;
        }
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

        // 2. Rise of Nations City Capture: weakened CityCenter (<= 20% HP) flips to nearby enemy mobile unit
        if (bt == BuildingType::CityCenter && buildings.hp[b] > 0 &&
            buildings.hp[b] <= (buildings.max_hp[b] / 5))
        {
            const u32 n = grid.query_radius(entities, bpos, fx32::from_int(32), nearby, 32u);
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
                hubs[hub_count++] = buildings.pos[b];
            } else if (bt == BuildingType::Market) {
                if (market_count == 0u) first_market = buildings.pos[b];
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
