#include "test_framework.hpp"
#include "sim/combat_projectiles.hpp"
#include "sim/sim_world.hpp"
#include "core/arena.hpp"
#include "core/job_system.hpp"

namespace ron {

RON_TEST(Combat_DirectionalArmorMultipliers) {
    // Target facing East (+X, Angle16 = 0)
    const Angle16 east{0};

    // Shot traveling West (-X) hits target's FRONT -> 50% on Land_Heavy
    const ArmorFacing f_front = classify_armor_facing({ fx32::from_int(-80), fx32::zero(), fx32::zero() }, east);
    RON_EXPECT_EQ(static_cast<u32>(f_front), static_cast<u32>(ArmorFacing::Front));
    RON_EXPECT_EQ(apply_directional_armor(100, MovementDomain::Land_Heavy, f_front), 50);

    // Shot traveling North (+Z) hits target's SIDE -> 100%
    const ArmorFacing f_side = classify_armor_facing({ fx32::zero(), fx32::zero(), fx32::from_int(80) }, east);
    RON_EXPECT_EQ(static_cast<u32>(f_side), static_cast<u32>(ArmorFacing::Side));
    RON_EXPECT_EQ(apply_directional_armor(100, MovementDomain::Land_Heavy, f_side), 100);

    // Shot traveling East (+X) hits target's REAR -> 150%
    const ArmorFacing f_rear = classify_armor_facing({ fx32::from_int(80), fx32::zero(), fx32::zero() }, east);
    RON_EXPECT_EQ(static_cast<u32>(f_rear), static_cast<u32>(ArmorFacing::Rear));
    RON_EXPECT_EQ(apply_directional_armor(100, MovementDomain::Land_Heavy, f_rear), 150);

    // Steep top-attack plunging trajectory -> 175%
    const ArmorFacing f_top = classify_armor_facing({ fx32::from_int(10), fx32::from_int(-50), fx32::zero() }, east);
    RON_EXPECT_EQ(static_cast<u32>(f_top), static_cast<u32>(ArmorFacing::Top));
    RON_EXPECT_EQ(apply_directional_armor(100, MovementDomain::Land_Heavy, f_top), 175);

    // Infantry takes 100% regardless of facing
    RON_EXPECT_EQ(apply_directional_armor(100, MovementDomain::Land_Infantry, f_front), 100);
}

RON_TEST(Combat_ParabolicTrajectoryAndSplashDamage) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2101ull).is_ok());

    // Spawn 2 enemy infantry clustered at (500, 500) and (504, 500)
    SpawnParams p{};
    p.player_id = 1u;
    p.max_hp = 100;
    p.pos = Vec3fx::from_xz({ fx32::from_int(500), fx32::from_int(500) }, fx32::zero());
    auto h1 = world.entities().spawn(p);
    p.pos = Vec3fx::from_xz({ fx32::from_int(504), fx32::from_int(500) }, fx32::zero());
    auto h2 = world.entities().spawn(p);
    RON_CHECK(h1.is_ok() && h2.is_ok());
    world.spatial_grid().build(world.entities());

    // Fire parabolic artillery shell from (480, 10, 500) heading +X=40 m/s, +Y=0, gravity=40 m/s^2 -> lands ~500 in ~14 ticks
    auto pr = world.state().projectiles.spawn(
        NULL_ENTITY, NULL_ENTITY, 0u, ProjectileKind::Artillery,
        { fx32::from_int(480), fx32::from_int(10), fx32::from_int(500) },
        { fx32::from_int(30), fx32::zero(), fx32::zero() },
        fx32::from_int(40), 60, fx32::from_int(10), 40u, true);
    RON_CHECK(pr.is_ok());

    CombatTickStats stats{};
    for (u32 t = 0u; t < 25u; ++t) {
        step_projectiles_tick(world.state().projectiles, world.entities(), world.spatial_grid(), stats);
    }

    RON_EXPECT_EQ(world.state().projectiles.active_count, 0u);
    RON_EXPECT_EQ(world.state().projectiles.total_impacts, 1u);
    // Artillery travels +X hitting default East-facing infantry from Rear (Wave-14: 60 * 130% = 78 dmg -> 22 HP)
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h1.value)], 22);
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h2.value)], 22);

    mem.shutdown_all();
}

RON_TEST(Combat_HardKillApsInterceptsAtgm) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2201ull).is_ok());

    // Spawn MBT with 2 APS charges at (1000, 1000)
    SpawnParams tank{};
    tank.archetype_id = 2u;
    tank.player_id = 1u;
    tank.domain = MovementDomain::Land_Heavy;
    tank.pos = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    tank.max_hp = 450;
    tank.aps_max_charges = 2u;
    auto ht = world.entities().spawn(tank);
    RON_CHECK(ht.is_ok());
    world.spatial_grid().build(world.entities());

    // Launch enemy ATGM 10 m away from the MBT -> APS must intercept and consume 1 charge!
    auto pr = world.state().projectiles.spawn(
        NULL_ENTITY, ht.value, 0u, ProjectileKind::Atgm,
        { fx32::from_int(990), fx32::from_int(2), fx32::from_int(1000) },
        { fx32::from_int(60), fx32::zero(), fx32::zero() },
        fx32::zero(), 200, fx32::zero(), 40u, true);
    RON_CHECK(pr.is_ok());

    CombatTickStats stats{};
    step_active_defense_intercepts(world.state().projectiles, world.entities(), world.spatial_grid(), stats);

    RON_EXPECT_EQ(stats.aps_intercepts, 1u);
    RON_EXPECT_EQ(world.state().projectiles.active_count, 0u);
    const u32 td = world.entities().resolve_dense(ht.value);
    RON_EXPECT_EQ(world.entities().aps_charges[td], 1u);
    RON_EXPECT_EQ(world.entities().hp[td], 450); // Zero damage taken

    mem.shutdown_all();
}

RON_TEST(Combat_LaserShoradAndCramIntercepts) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2202ull).is_ok());

    // Spawn Laser SHORAD (archetype 3, capacitor=50, aps_charges=1) at (1000, 1000)
    SpawnParams shorad{};
    shorad.archetype_id = 3u;
    shorad.player_id = 1u;
    shorad.domain = MovementDomain::Land_Heavy;
    shorad.pos = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    shorad.max_hp = 280;
    shorad.aps_max_charges = 1u;
    shorad.max_capacitor = 25; // Enough for 1 laser shot (+5 recharge -> 30 -> -25 = 5), then C-RAM takes the 2nd!
    auto hs = world.entities().spawn(shorad);
    RON_CHECK(hs.is_ok());
    world.spatial_grid().build(world.entities());

    // Launch 2 Cruise Missiles 40 m away
    RON_CHECK(world.state().projectiles.spawn(
        NULL_ENTITY, hs.value, 0u, ProjectileKind::CruiseMissile,
        { fx32::from_int(960), fx32::from_int(20), fx32::from_int(1000) },
        { fx32::from_int(50), fx32::zero(), fx32::zero() },
        fx32::zero(), 150, fx32::from_int(8), 40u, true).is_ok());
    RON_CHECK(world.state().projectiles.spawn(
        NULL_ENTITY, hs.value, 0u, ProjectileKind::CruiseMissile,
        { fx32::from_int(960), fx32::from_int(22), fx32::from_int(1002) },
        { fx32::from_int(50), fx32::zero(), fx32::zero() },
        fx32::zero(), 150, fx32::from_int(8), 40u, true).is_ok());

    CombatTickStats stats{};
    step_active_defense_intercepts(world.state().projectiles, world.entities(), world.spatial_grid(), stats);

    RON_EXPECT_EQ(stats.laser_intercepts, 1u);
    RON_EXPECT_EQ(stats.cram_intercepts, 1u);
    RON_EXPECT_EQ(world.state().projectiles.active_count, 0u);

    mem.shutdown_all();
}

RON_TEST(Combat_AutoWeaponFireKillsEnemy) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2203ull).is_ok());

    // Friendly infantry at (1000, 1000) vs enemy infantry at (1025, 1000) with 30 HP
    SpawnParams p0{};
    p0.player_id = 0u;
    p0.pos = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    p0.max_hp = 100;
    auto h0 = world.entities().spawn(p0);

    SpawnParams p1 = p0;
    p1.player_id = 1u;
    p1.pos = Vec3fx::from_xz({ fx32::from_int(1025), fx32::from_int(1000) }, fx32::zero());
    p1.max_hp = 30;
    auto h1 = world.entities().spawn(p1);
    RON_CHECK(h0.is_ok() && h1.is_ok());

    // Set enemy to defensive/passive by setting weapon_cooldown high so p0 wins cleanly
    world.entities().stance[world.entities().resolve_dense(h1.value)] = static_cast<u8>(StanceType::HoldGround);
    world.spatial_grid().build(world.entities());

    CombatTickStats stats{};
    for (u32 t = 0u; t < 60u; ++t) {
        step_unit_weapons_tick(world.state().projectiles, world.entities(), world.spatial_grid(), stats);
        world.step_tick(js);
    }

    RON_EXPECT_TRUE(stats.shots_fired >= 2u);
    RON_EXPECT_TRUE(!world.entities().is_alive(h1.value));

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Combat_Wave14FlankingFordAndCohesionShock) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2214ull).is_ok());

    auto spawn_inf = [&](i32 x, i32 z, i32 max_hp, u16 cd = 0u, bool entrenched = false) -> EntityHandle {
        SpawnParams p{};
        p.player_id = 1u;
        p.domain = MovementDomain::Land_Infantry;
        p.max_hp = max_hp;
        p.pos = Vec3fx::from_xz({ fx32::from_int(x), fx32::from_int(z) }, fx32::zero());
        auto h = world.entities().spawn(p);
        RON_CHECK(h.is_ok());
        const u32 d = world.entities().resolve_dense(h.value);
        world.entities().curr_heading[d] = Angle16{0}; // Facing East (+X)
        world.entities().weapon_cooldown_ticks[d] = cd;
        if (entrenched) world.entities().flags[d] |= EntityFlags::Entrenched;
        return h.value;
    };

    auto fire_direct = [&](EntityHandle target, Vec3fx start, Vec3fx vel, i32 dmg, const u8* surf = nullptr) {
        RON_CHECK(world.state().projectiles.spawn(
            NULL_ENTITY, target, 0u, ProjectileKind::Bullet,
            start, vel, fx32::zero(), dmg, fx32::zero(), 20u, false).is_ok());
        CombatTickStats stats{};
        for (u32 t = 0u; t < 10u && world.state().projectiles.active_count > 0u; ++t) {
            step_projectiles_tick(world.state().projectiles, world.entities(), world.spatial_grid(),
                                  stats, nullptr, 100u, nullptr, nullptr, surf);
        }
    };

    // (a) Non-heavy flanking: Front 100%, Side 115%, Rear 130%
    const EntityHandle h_front = spawn_inf(500, 500, 200);
    const EntityHandle h_side  = spawn_inf(700, 500, 200);
    const EntityHandle h_rear  = spawn_inf(900, 500, 200);
    // (b) River-ford shallow water (+25% incoming damage on ground units)
    const EntityHandle h_ford  = spawn_inf(1100, 500, 200);
    // (c) Cohesion shock: rear hit (caps at 60), big front hit (>=35% HP), General aura suppresses
    const EntityHandle h_shock_rear = spawn_inf(1300, 500, 200, 58u, true);
    const EntityHandle h_shock_big  = spawn_inf(1500, 500, 200, 10u, true);
    const EntityHandle h_in_aura    = spawn_inf(1700, 500, 200, 10u, true);
    SpawnParams gen{};
    gen.player_id = 1u;
    gen.archetype_id = ARCHETYPE_GENERAL;
    gen.domain = MovementDomain::Land_Infantry;
    gen.max_hp = 300;
    gen.pos = Vec3fx::from_xz({ fx32::from_int(1700), fx32::from_int(500) }, fx32::zero());
    RON_CHECK(world.entities().spawn(gen).is_ok());

    world.spatial_grid().build(world.entities());

    fire_direct(h_front, { fx32::from_int(505), fx32::zero(), fx32::from_int(500) }, { fx32::from_int(-60), fx32::zero(), fx32::zero() }, 100);
    fire_direct(h_side,  { fx32::from_int(700), fx32::zero(), fx32::from_int(495) }, { fx32::zero(), fx32::zero(), fx32::from_int(60) }, 100);
    fire_direct(h_rear,  { fx32::from_int(895), fx32::zero(), fx32::from_int(500) }, { fx32::from_int(60), fx32::zero(), fx32::zero() }, 100);

    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_front)], 100); // 100%
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_side)],   85); // 115%
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_rear)],   70); // 130%

    u8* surf = mem.match.alloc<u8>(FLOW_CELL_COUNT);
    RON_CHECK(surf != nullptr);
    for (u32 i = 0u; i < FLOW_CELL_COUNT; ++i) surf[i] = FLOW_SURF_LAND;
    surf[flow_cell_index(flow_coord(fx32::from_int(1100)), flow_coord(fx32::from_int(500)))] = FLOW_SURF_SHALLOW_WATER;
    fire_direct(h_ford, { fx32::from_int(1105), fx32::zero(), fx32::from_int(500) }, { fx32::from_int(-60), fx32::zero(), fx32::zero() }, 100, surf);
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_ford)], 75); // 125%

    // Rear hit outside aura: cd 58+8 -> capped at 60, Entrenched stripped
    fire_direct(h_shock_rear, { fx32::from_int(1295), fx32::zero(), fx32::from_int(500) }, { fx32::from_int(60), fx32::zero(), fx32::zero() }, 20);
    const u32 dr = world.entities().resolve_dense(h_shock_rear);
    RON_EXPECT_EQ(world.entities().weapon_cooldown_ticks[dr], 60u);
    RON_EXPECT_TRUE((world.entities().flags[dr] & EntityFlags::Entrenched) == 0u);

    // Big front hit (>=35% max_hp after entrench -30%: 120*0.7=84 >= 70) outside aura: cd 10+8=18, Entrenched stripped
    fire_direct(h_shock_big, { fx32::from_int(1505), fx32::zero(), fx32::from_int(500) }, { fx32::from_int(-60), fx32::zero(), fx32::zero() }, 120);
    const u32 db = world.entities().resolve_dense(h_shock_big);
    RON_EXPECT_EQ(world.entities().weapon_cooldown_ticks[db], 18u);
    RON_EXPECT_TRUE((world.entities().flags[db] & EntityFlags::Entrenched) == 0u);

    // Rear hit inside General aura: shock suppressed (cd stays 10, Entrenched stays set)
    fire_direct(h_in_aura, { fx32::from_int(1695), fx32::zero(), fx32::from_int(500) }, { fx32::from_int(60), fx32::zero(), fx32::zero() }, 20);
    const u32 da = world.entities().resolve_dense(h_in_aura);
    RON_EXPECT_EQ(world.entities().weapon_cooldown_ticks[da], 10u);
    RON_EXPECT_TRUE((world.entities().flags[da] & EntityFlags::Entrenched) != 0u);

    mem.shutdown_all();
}

} // namespace ron
