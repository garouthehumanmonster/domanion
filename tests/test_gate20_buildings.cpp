#include "test_framework.hpp"
#include "sim/buildings_tech.hpp"
#include "sim/sim_world.hpp"
#include "core/arena.hpp"
#include "core/job_system.hpp"

namespace ron {

RON_TEST(Building_PodLayoutAndAgeTables) {
    static_assert(sizeof(TechState) == 64);
    static_assert(std::is_trivially_copyable_v<BuildingStore>);
    static_assert(std::has_unique_object_representations_v<BuildingStore>);
    static_assert(sizeof(BuildingStore) % CACHE_LINE_BYTES == 0);
    static_assert(std::is_trivially_copyable_v<SimState>);
    static_assert(std::has_unique_object_representations_v<SimState>);

    // Verify all 8 Ages have strictly increasing commerce caps
    i64 prev_cap = 0;
    for (u8 a = 0u; a < NUM_AGES; ++a) {
        const AgeSpec& spec = get_age_spec(a);
        RON_EXPECT_EQ(spec.age_index, a);
        RON_EXPECT_TRUE(spec.base_commerce_cap_pm > prev_cap);
        prev_cap = spec.base_commerce_cap_pm;
    }
}

RON_TEST(Building_PlacementConstructionAndTerritory) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2001ull).is_ok());

    // Place a CityCenter for player 0 (instant_complete=true for starting capital)
    auto city_res = building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        0u, BuildingType::CityCenter, { fx32::from_int(1000), fx32::from_int(1000) }, true);
    RON_CHECK(city_res.is_ok());

    world.step_tick(js);
    RON_EXPECT_TRUE(world.state().players[0].territory_cells > 1500u);
    RON_EXPECT_EQ(world.state().players[0].cities_owned, 1u);

    // Placing a Farm OUTSIDE friendly territory must be rejected
    auto bad_farm = building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        0u, BuildingType::Farm, { fx32::from_int(3000), fx32::from_int(3000) }, false);
    RON_EXPECT_TRUE(bad_farm.is_err());

    // Placing a Farm INSIDE friendly territory succeeds and completes in 60 ticks
    auto good_farm = building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        0u, BuildingType::Farm, { fx32::from_int(1040), fx32::from_int(1000) }, false);
    RON_CHECK(good_farm.is_ok());

    const u32 fidx = world.state().buildings.find_by_uid(good_farm.value);
    RON_CHECK(fidx != INVALID_DENSE_IDX);
    RON_EXPECT_EQ(world.state().buildings.completed[fidx], 0u);

    for (u32 t = 0u; t < 60u; ++t) world.step_tick(js);
    RON_EXPECT_EQ(world.state().buildings.completed[fidx], 1u);
    // Income should now include base(30) + CityCenter(25) + Farm(45) = 100/min Food
    RON_EXPECT_EQ(world.state().players[0].income_per_min.whole_units(ResourceType::Food), 100LL);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Building_UnitTrainingQueueAndRallySpawn) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2002ull).is_ok());

    auto rax = building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        0u, BuildingType::Barracks, { fx32::from_int(1000), fx32::from_int(1000) }, true);
    RON_CHECK(rax.is_ok());

    // Enqueue 2 Infantry (archetype 0, 40 ticks each)
    RON_CHECK(building_enqueue_train(world.state().buildings, world.state().players, world.state().techs, rax.value, 0u, 0u).is_ok());
    RON_CHECK(building_enqueue_train(world.state().buildings, world.state().players, world.state().techs, rax.value, 0u, 0u).is_ok());

    // Step 85 ticks -> both units should spawn
    for (u32 t = 0u; t < 85u; ++t) world.step_tick(js);

    RON_EXPECT_EQ(world.state().players[0].population_used, 2u);
    // Total entities = 1 static Barracks mirror + 2 Infantry = 3
    RON_EXPECT_EQ(world.entities().active_count, 3u);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Building_TechPrereqsAndAgeProgression) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2003ull).is_ok());

    auto& p = world.state().players[0];
    auto& ts = world.state().techs[0];
    p.stockpile = ResourceBundle::from_units(10000, 10000, 10000, 10000, 10000, 10000);

    // Cannot research Civic2 without Civic1 or Age III
    RON_EXPECT_TRUE(tech_try_research(p, ts, TechBit::Civic2).is_err());

    // Research Commerce1 -> raises commerce cap by +100/min
    const i64 cap_before = p.commerce_cap_per_min.whole_units(ResourceType::Food);
    RON_CHECK(tech_try_research(p, ts, TechBit::Commerce1).is_ok());
    RON_EXPECT_TRUE(ts.has_tech(TechBit::Commerce1));
    RON_EXPECT_EQ(p.commerce_cap_per_min.whole_units(ResourceType::Food), cap_before + 100LL);

    // Advance from Age I (0) all the way to Age VIII (7)
    for (u8 target_age = 1u; target_age < NUM_AGES; ++target_age) {
        RON_CHECK(tech_try_advance_age(p, ts, world.state().buildings).is_ok());
        RON_EXPECT_EQ(ts.current_age, target_age);
        RON_EXPECT_EQ(p.current_age, target_age);
    }
    // Advancing past Age VIII fails
    RON_EXPECT_TRUE(tech_try_advance_age(p, ts, world.state().buildings).is_err());

    mem.shutdown_all();
}

RON_TEST(Building_CommandBusIntegration) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2004ull).is_ok());
    world.state().players[0].stockpile = ResourceBundle::from_units(5000, 5000, 5000, 5000, 5000, 5000);

    // Issue ConstructBuilding(CityCenter) + AdvanceAge via CommandBus
    SimCommand c1{};
    c1.execute_tick = 0u;
    c1.player_id   = 0u;
    c1.type        = CommandType::ConstructBuilding;
    c1.param_id    = static_cast<u16>(BuildingType::CityCenter);
    c1.target_xz   = { fx32::from_int(1500), fx32::from_int(1500) };
    RON_CHECK(world.command_bus().enqueue(c1).is_ok());

    SimCommand c2{};
    c2.execute_tick = 0u;
    c2.player_id   = 0u;
    c2.type        = CommandType::AdvanceAge;
    RON_CHECK(world.command_bus().enqueue(c2).is_ok());

    world.step_tick(js);
    RON_EXPECT_EQ(world.state().buildings.active_count, 1u);
    RON_EXPECT_EQ(world.state().techs[0].current_age, 1u);

    js.shutdown();
    mem.shutdown_all();
}

} // namespace ron
