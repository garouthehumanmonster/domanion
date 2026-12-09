#include "test_framework.hpp"
#include "sim/warfare_fow.hpp"
#include "sim/strategic_ai.hpp"
#include "sim/sim_world.hpp"
#include "bridge/sim_bridge.hpp"
#include "core/arena.hpp"
#include "core/job_system.hpp"

namespace ron {

RON_TEST(Warfare_StealthRadarAndFowSync) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2301ull).is_ok());

    // Player 0 infantry observer at (1000, 1000)
    SpawnParams obs{};
    obs.player_id = 0u;
    obs.archetype_id = 0u;
    obs.pos = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    RON_CHECK(world.entities().spawn(obs).is_ok());

    // Player 1 stealth fighter (archetype 7) at (1080, 1000) — inside 96m FoW, outside 60m visual!
    SpawnParams st{};
    st.player_id = 1u;
    st.archetype_id = 7u;
    st.domain = MovementDomain::Air_High_Sortie;
    st.pos = Vec3fx::from_xz({ fx32::from_int(1080), fx32::from_int(1000) }, fx32::from_int(30));
    auto h_st = world.entities().spawn(st);
    RON_CHECK(h_st.is_ok());

    world.spatial_grid().build(world.entities());
    fow_update_tick(world.state().fow, world.entities(), world.state().buildings);

    const u32 st_d = world.entities().resolve_dense(h_st.value);
    // FoW cell is visible, but stealth fighter is NOT detected by infantry at 80 m!
    RON_EXPECT_TRUE(world.state().fow.is_visible(0u, { fx32::from_int(1080), fx32::from_int(1000) }));
    RON_EXPECT_TRUE(!can_player_detect_entity(world.entities(), world.spatial_grid(), world.state().fow, 0u, st_d));

    // Spawn Player 0 Radar/SHORAD (archetype 3) at (1000, 1000) -> NOW detects stealth at 80 m!
    SpawnParams rad = obs;
    rad.archetype_id = 3u;
    RON_CHECK(world.entities().spawn(rad).is_ok());
    world.spatial_grid().build(world.entities());
    RON_EXPECT_TRUE(can_player_detect_entity(world.entities(), world.spatial_grid(), world.state().fow, 0u, st_d));

    // Verify Gate 15 bridge mirrors FoW into RenderSnapshot.fog_vis (255=visible, 0=unexplored)
    bridge::SimBridge br;
    RON_CHECK(br.init(mem.match).is_ok());
    br.extract_and_publish(world.state(), nullptr, world.compute_state_hash());
    RON_EXPECT_EQ(br.front().fog_vis[125u * 512u + 125u], 255u);
    RON_EXPECT_EQ(br.front().fog_vis[450u * 512u + 450u], 0u);

    mem.shutdown_all();
}

RON_TEST(Warfare_EwJamsFpvAndSupplyUgvHeals) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2302ull).is_ok());

    // Friendly wounded MBT (0/4 APS, 200/450 HP) + Supply UGV (arch 6) at (1000, 1000)
    SpawnParams mbt{};
    mbt.player_id = 0u;
    mbt.archetype_id = 2u;
    mbt.max_hp = 450;
    mbt.aps_max_charges = 4u;
    mbt.pos = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    auto h_mbt = world.entities().spawn(mbt);
    RON_CHECK(h_mbt.is_ok());
    const u32 md = world.entities().resolve_dense(h_mbt.value);
    world.entities().hp[md] = 200;
    world.entities().aps_charges[md] = 0u;

    SpawnParams ugv = mbt;
    ugv.archetype_id = 6u;
    ugv.pos = Vec3fx::from_xz({ fx32::from_int(1010), fx32::from_int(1000) }, fx32::zero());
    RON_CHECK(world.entities().spawn(ugv).is_ok());

    // Friendly EW Jammer (arch 3) at (1000, 1020) + Enemy FPV drone (arch 5) at (1040, 1020)
    SpawnParams ew = mbt;
    ew.archetype_id = 3u;
    ew.pos = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1020) }, fx32::zero());
    RON_CHECK(world.entities().spawn(ew).is_ok());

    SpawnParams fpv{};
    fpv.player_id = 1u;
    fpv.archetype_id = 5u;
    fpv.domain = MovementDomain::Air_Low_Rotary_Swarm;
    fpv.max_hp = 40;
    fpv.pos = Vec3fx::from_xz({ fx32::from_int(1040), fx32::from_int(1020) }, fx32::from_int(10));
    auto h_fpv = world.entities().spawn(fpv);
    RON_CHECK(h_fpv.is_ok());

    world.spatial_grid().build(world.entities());
    WarfareTickStats wstats{};
    step_modern_warfare_tick(world.entities(), world.state().projectiles, world.spatial_grid(), 40u, wstats);

    RON_EXPECT_EQ(wstats.ugv_heals, 1u);
    RON_EXPECT_EQ(wstats.ugv_aps_resupplies, 1u);
    RON_EXPECT_EQ(world.entities().hp[md], 205);
    RON_EXPECT_EQ(world.entities().aps_charges[md], 1u);
    RON_EXPECT_EQ(wstats.fpv_jammed, 1u);
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_fpv.value)], 0);

    mem.shutdown_all();
}

RON_TEST(Strategic_ArmageddonClockAndSiloLaunch) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2401ull).is_ok());

    world.state().techs[0].current_age = 6u;
    world.state().players[0].current_age = 6u;
    auto silo = building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        0u, BuildingType::MissileSilo, { fx32::from_int(500), fx32::from_int(500) }, true);
    RON_CHECK(silo.is_ok());

    // Set clock to 1 -> launching 1 nuke hits Armageddon 0!
    world.state().strategic.armageddon_clock = 1u;
    auto res = strategic_launch_nuke(
        world.state().strategic, world.state().buildings, world.state().projectiles,
        0u, { fx32::from_int(1500), fx32::from_int(1500) }, 100u);
    RON_CHECK(res.is_ok());

    RON_EXPECT_EQ(world.state().strategic.armageddon_clock, 0u);
    RON_EXPECT_EQ(world.state().strategic.match_over, 1u);
    RON_EXPECT_EQ(world.state().strategic.winner_player_id, WINNER_ARMAGEDDON_DRAW);
    RON_EXPECT_EQ(world.state().projectiles.active_count, 1u);

    mem.shutdown_all();
}

RON_TEST(Strategic_ReadOnly3TierAiBuildsTrainsAndAttacks) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2402ull).is_ok());

    // Give AI player 1 and enemy player 0 starting capitals & resources
    world.state().players[0].stockpile = ResourceBundle::from_units(1000, 1000, 1000, 0, 500, 500);
    world.state().players[1].stockpile = ResourceBundle::from_units(1000, 1000, 1000, 0, 500, 500);
    RON_CHECK(building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        0u, BuildingType::CityCenter, { fx32::from_int(800), fx32::from_int(800) }, true).is_ok());
    RON_CHECK(building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        1u, BuildingType::CityCenter, { fx32::from_int(1800), fx32::from_int(1800) }, true).is_ok());

    u32 total_ai_cmds = 0u;
    for (u32 t = 0u; t < 260u; ++t) {
        // Strictly read-only `const SimState&` passed to 3-tier AI
        const SimState& ro_state = world.state();
        total_ai_cmds += ai_step_3tier_readonly(ro_state, 1u, ro_state.current_tick, world.command_bus());
        world.step_tick(js);
    }

    RON_EXPECT_TRUE(total_ai_cmds >= 4u);
    // AI player 1 should have constructed Farms/Barracks and trained mobile units
    u32 p1_buildings = 0u;
    for (u32 b = 0u; b < world.state().buildings.active_count; ++b) {
        if (world.state().buildings.player_id[b] == 1u) p1_buildings++;
    }
    RON_EXPECT_TRUE(p1_buildings >= 3u);
    RON_EXPECT_TRUE(world.state().players[1].population_used >= 1u);

    js.shutdown();
    mem.shutdown_all();
}

} // namespace ron
