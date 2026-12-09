#include "test_framework.hpp"
#include "sim/economy_territory.hpp"
#include "sim/sim_world.hpp"
#include "bridge/sim_bridge.hpp"
#include "core/arena.hpp"
#include "core/job_system.hpp"
#include <cstring>

namespace ron {

RON_TEST(Econ_PodLayoutAndZeroHeap) {
    static_assert(sizeof(ResourceBundle) == 48);
    static_assert(sizeof(PlayerEconState) == 256);
    static_assert(TERRITORY_CELLS == 262144u);
    static_assert(std::is_trivially_copyable_v<SimState>);
    static_assert(std::has_unique_object_representations_v<SimState>);

    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    test::ScopedNoHeapAlloc guard;
    SimWorld world;
    RON_CHECK(world.init(mem.match, 1901ull).is_ok());

    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        RON_EXPECT_EQ(world.state().players[pid].alive, 1u);
        RON_EXPECT_EQ(world.state().players[pid].stockpile.whole_units(ResourceType::Food), 200LL);
        RON_EXPECT_EQ(world.state().players[pid].stockpile.whole_units(ResourceType::Timber), 200LL);
        RON_EXPECT_EQ(world.state().players[pid].stockpile.whole_units(ResourceType::Metal), 100LL);
        RON_EXPECT_EQ(world.state().players[pid].stockpile.whole_units(ResourceType::Oil), 0LL);
        RON_EXPECT_EQ(world.state().players[pid].stockpile.whole_units(ResourceType::Wealth), 100LL);
        RON_EXPECT_EQ(world.state().players[pid].stockpile.whole_units(ResourceType::Knowledge), 50LL);
    }

    mem.shutdown_all();
}

RON_TEST(Econ_SixResourceIncomeCapAndUpkeep) {
    PlayerEconState players[MAX_PLAYERS]{};
    econ_init_player(players[0], true);
    for (u32 i = 1u; i < MAX_PLAYERS; ++i) econ_init_player(players[i], false);

    // Set Food income = 240/min, Commerce Cap = 120/min, Upkeep = 60/min
    // Net = min(240, 120) - 60 = +60/min = +60,000 milli / 1200 ticks = +50 milli/tick
    players[0].stockpile = ResourceBundle{};
    players[0].income_per_min = ResourceBundle::from_units(240, 120, 60, 0, 120, 60);
    players[0].commerce_cap_per_min = ResourceBundle::from_units(120, 120, 120, 120, 120, 120);
    players[0].upkeep_per_min = ResourceBundle::from_units(60, 0, 120, 60, 0, 0);

    // Run 1200 ticks (exact 1 minute at 20 Hz)
    for (u32 t = 0u; t < 1200u; ++t) {
        econ_step_tick(players);
    }

    RON_EXPECT_EQ(players[0].stockpile.whole_units(ResourceType::Food), 60LL);
    RON_EXPECT_EQ(players[0].stockpile.whole_units(ResourceType::Timber), 120LL);
    // Metal net is -60/min starting from 0 -> clamped at 0 (never negative)
    RON_EXPECT_EQ(players[0].stockpile.whole_units(ResourceType::Metal), 0LL);
    RON_EXPECT_EQ(players[0].stockpile.whole_units(ResourceType::Oil), 0LL);
    RON_EXPECT_EQ(players[0].stockpile.whole_units(ResourceType::Wealth), 120LL);
    RON_EXPECT_EQ(players[0].stockpile.whole_units(ResourceType::Knowledge), 60LL);
}

RON_TEST(Econ_AtomicSpendAndRejection) {
    PlayerEconState p{};
    econ_init_player(p, true);

    const ResourceBundle affordable = ResourceBundle::from_units(50, 50, 25, 0, 20, 10);
    RON_EXPECT_TRUE(econ_can_afford(p, affordable));
    RON_EXPECT_TRUE(econ_try_spend(p, affordable));
    RON_EXPECT_EQ(p.stockpile.whole_units(ResourceType::Food), 150LL);
    RON_EXPECT_EQ(p.stockpile.whole_units(ResourceType::Knowledge), 40LL);

    // Unaffordable (needs 10 Oil, player has 0) -> must fail atomically with zero mutation
    const ResourceBundle too_costly = ResourceBundle::from_units(10, 10, 10, 10, 10, 10);
    RON_EXPECT_TRUE(!(econ_can_afford(p, too_costly)));
    RON_EXPECT_TRUE(!(econ_try_spend(p, too_costly)));
    RON_EXPECT_EQ(p.stockpile.whole_units(ResourceType::Food), 150LL);
    RON_EXPECT_EQ(p.stockpile.whole_units(ResourceType::Timber), 150LL);
}

RON_TEST(Econ_TerritoryRasterizeVoronoiAndWaterMask) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    auto* grid = mem.match.alloc<u8>(TERRITORY_CELLS);
    auto* surface = mem.match.alloc<u8>(TERRITORY_CELLS);
    RON_CHECK(grid != nullptr && surface != nullptr);
    std::memset(surface, 1, TERRITORY_CELLS); // all land

    // Make left half (i < 16) water
    for (u32 j = 0u; j < TERRITORY_DIM; ++j) {
        for (u32 i = 0u; i < 16u; ++i) {
            surface[j * TERRITORY_DIM + i] = 0u;
        }
    }

    PlayerEconState players[MAX_PLAYERS]{};
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) econ_init_player(players[pid], true);

    TerritoryAnchor anchors[2]{};
    // Player 1 (owner=1) at (1000, 1000), radius 200 m
    anchors[0] = { Vec2fx{ fx32::from_int(1000), fx32::from_int(1000) }, fx32::from_int(200), 1u, {} };
    // Player 2 (owner=2) at (1200, 1000), radius 200 m (equidistant at x=1100 -> lower owner=1 wins tie!)
    anchors[1] = { Vec2fx{ fx32::from_int(1200), fx32::from_int(1000) }, fx32::from_int(200), 2u, {} };

    auto& grid_ref = *reinterpret_cast<u8(*)[TERRITORY_CELLS]>(grid);
    territory_rasterize_fixed(anchors, 2u, surface, grid_ref, players);

    // Center of P1 belongs to 1, center of P2 belongs to 2, far corner is neutral (0)
    RON_EXPECT_EQ(territory_owner_at_world(grid_ref, { fx32::from_int(1000), fx32::from_int(1000) }), 1u);
    RON_EXPECT_EQ(territory_owner_at_world(grid_ref, { fx32::from_int(1200), fx32::from_int(1000) }), 2u);
    RON_EXPECT_EQ(territory_owner_at_world(grid_ref, { fx32::from_int(3500), fx32::from_int(3500) }), 0u);
    RON_EXPECT_TRUE(players[0].territory_cells > 1500u);
    RON_EXPECT_TRUE(players[1].territory_cells > 1500u);

    // Water masking check: anchor inside water zone yields 0 on water cells
    TerritoryAnchor water_anc = { Vec2fx{ fx32::from_int(40), fx32::from_int(40) }, fx32::from_int(200), 3u, {} };
    territory_rasterize_fixed(&water_anc, 1u, surface, grid_ref, players);
    RON_EXPECT_EQ(territory_owner_at_world(grid_ref, { fx32::from_int(40), fx32::from_int(40) }), 0u);
    // Land cell just east of water (x=140, cell i=17) is owned by 3
    RON_EXPECT_EQ(territory_owner_at_world(grid_ref, { fx32::from_int(140), fx32::from_int(40) }), 3u);

    mem.shutdown_all();
}

RON_TEST(Econ_HostileTerritoryAttrition) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 1905ull).is_ok());

    // Paint Player 1 (owner=1) territory at (1000, 1000) radius 200 m
    TerritoryAnchor anc = { Vec2fx{ fx32::from_int(1000), fx32::from_int(1000) }, fx32::from_int(200), 1u, {} };
    world.state().players[0].attrition_level = 5u;
    territory_rasterize_fixed(&anc, 1u, nullptr, world.state().territory_owner, world.state().players);

    // Friendly unit (player_id=0) inside P1 border -> NO attrition
    SpawnParams p_friendly{};
    p_friendly.player_id = 0u;
    p_friendly.pos = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    p_friendly.max_hp = 100;
    auto h_f = world.entities().spawn(p_friendly);
    RON_CHECK(h_f.is_ok());

    // Enemy ground unit (player_id=1) inside P1 border -> TAKES 5 HP attrition
    SpawnParams p_enemy = p_friendly;
    p_enemy.player_id = 1u;
    auto h_e = world.entities().spawn(p_enemy);
    RON_CHECK(h_e.is_ok());

    // Enemy air unit (player_id=1, Air_High) inside P1 border -> IMMUNE to ground attrition
    SpawnParams p_air = p_enemy;
    p_air.domain = MovementDomain::Air_High_Sortie;
    auto h_a = world.entities().spawn(p_air);
    RON_CHECK(h_a.is_ok());

    const u32 drained = apply_hostile_territory_attrition(
        world.entities(), world.state().territory_owner, world.state().players);

    RON_EXPECT_EQ(drained, 5u);
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_f.value)], 100);
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_e.value)], 95);
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_a.value)], 100);

    mem.shutdown_all();
}

RON_TEST(Econ_BridgeTerritoryAndHudSync) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 1906ull).is_ok());

    bridge::SimBridge br;
    RON_CHECK(br.init(mem.match).is_ok());

    TerritoryAnchor anc = { Vec2fx{ fx32::from_int(2048), fx32::from_int(2048) }, fx32::from_int(160), 2u, {} };
    territory_rasterize_fixed(&anc, 1u, nullptr, world.state().territory_owner, world.state().players);
    world.state().players[1].current_age = 3u;
    world.state().players[1].stockpile = ResourceBundle::from_units(777, 666, 555, 444, 333, 222);

    br.extract_and_publish(world.state(), nullptr, world.compute_state_hash());
    const bridge::RenderSnapshot& snap = br.front();

    // Cell (256, 256) corresponds to world (2052, 2052) -> owned by player 2 (value 2)
    RON_EXPECT_EQ(snap.territory_owner[256u * 512u + 256u], 2u);
    RON_EXPECT_EQ(snap.player_resources[1][0], 777LL);
    RON_EXPECT_EQ(snap.player_resources[1][5], 222LL);
    RON_EXPECT_EQ(snap.player_age[1], 3u);
    RON_EXPECT_EQ(snap.player_territory_cells[1], world.state().players[1].territory_cells);

    mem.shutdown_all();
}

} // namespace ron
