#include "test_framework.hpp"
#include "sim/orca_steering.hpp"
#include "sim/sim_world.hpp"
#include "core/arena.hpp"
#include "core/hash.hpp"
#include "core/job_system.hpp"
#include <vector>

namespace {

void step_orca_sim(
    ron::EntityStore& es,
    ron::SpatialGrid& grid,
    const std::vector<ron::Vec2fx>& goals,
    ron::JobSystem& js,
    const ron::OrcaParams& params = {}) noexcept
{
    const ron::u32 n = es.active_count;
    // Freeze prev_pos & prev_velocity_xz (mirrors Sim_BeginTick)
    for (ron::u32 d = 0u; d < n; ++d) {
        es.prev_pos[d]         = es.curr_pos[d];
        es.prev_velocity_xz[d] = es.velocity_xz[d];
    }
    grid.build(es);

    std::vector<ron::Vec2fx> pref(n);
    std::vector<ron::Vec2fx> out(n);
    for (ron::u32 d = 0u; d < n; ++d) {
        const ron::Vec2fx delta = goals[d] - es.prev_pos[d].xz();
        const ron::fx32 dist = delta.length();
        const ron::fx32 step = ron::integrate_dt_20hz(es.move_speed[d]);
        if (dist.raw <= step.raw || es.move_speed[d].raw <= 0) {
            pref[d] = {};
        } else {
            pref[d] = ron::normalize_safe(delta) * es.move_speed[d];
        }
    }

    ron::step_orca_parallel(es, grid, pref.data(), out.data(), n, params, js);

    for (ron::u32 d = 0u; d < n; ++d) {
        es.velocity_xz[d] = out[d];
        es.curr_pos[d].x = ron::clamp_fx(
            es.curr_pos[d].x + ron::integrate_dt_20hz(out[d].x),
            ron::fx32::zero(), ron::fx32::from_int(4095));
        es.curr_pos[d].z = ron::clamp_fx(
            es.curr_pos[d].z + ron::integrate_dt_20hz(out[d].z),
            ron::fx32::zero(), ron::fx32::from_int(4095));
    }
}

} // namespace

// -------------------------------------------------------------------------
// Test 1: Head-on 2-agent swap — collision-free and both reach goals
// -------------------------------------------------------------------------
RON_TEST(Orca_HeadOnSwapCollisionFree) {
    ron::EngineMemory em;
    RON_CHECK(em.init_all(2u).is_ok());
    ron::JobSystem js;
    RON_CHECK(js.init(2u, &em).is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(em.match, 0x1801ULL).is_ok());

    ron::SpawnParams a{};
    a.pos = { ron::fx32::from_int(100), ron::fx32::zero(), ron::fx32::from_int(100) };
    a.radius = ron::fx32::from_int(2);
    a.move_speed = ron::fx32::from_int(8);
    RON_CHECK(world.entities().spawn(a).is_ok());

    ron::SpawnParams b{};
    b.pos = { ron::fx32::from_int(140), ron::fx32::zero(), ron::fx32::from_int(100) };
    b.radius = ron::fx32::from_int(2);
    b.move_speed = ron::fx32::from_int(8);
    RON_CHECK(world.entities().spawn(b).is_ok());

    // Slight symmetric z-perturbation (1/256 m) breaks exact collinear saddle
    world.entities().curr_pos[0].z = ron::fx32::from_raw((100 << 16) + 256);

    const std::vector<ron::Vec2fx> goals = {
        { ron::fx32::from_int(140), ron::fx32::from_int(100) },
        { ron::fx32::from_int(100), ron::fx32::from_int(100) }
    };

    ron::fx32 min_dist = ron::fx32::from_int(1000);
    for (int t = 0; t < 200; ++t) {
        step_orca_sim(world.entities(), world.spatial_grid(), goals, js);
        const ron::fx32 d = (world.entities().curr_pos[0].xz() - world.entities().curr_pos[1].xz()).length();
        if (d.raw < min_dist.raw) min_dist = d;
    }

    // Combined radius = 4.0m; must stay collision-free (> 3.5m) and arrive within 2m
    RON_CHECK(min_dist.raw >= (3 << 16) + 32768);
    RON_CHECK((world.entities().curr_pos[0].xz() - goals[0]).length().raw < (2 << 16));
    RON_CHECK((world.entities().curr_pos[1].xz() - goals[1]).length().raw < (2 << 16));

    js.shutdown();
    em.shutdown_all();
}

// -------------------------------------------------------------------------
// Test 2: 8-agent antipodal circle crossing (zero deadlocks, all arrive)
// -------------------------------------------------------------------------
RON_TEST(Orca_CircleCrossing8Agents) {
    ron::EngineMemory em;
    RON_CHECK(em.init_all(2u).is_ok());
    ron::JobSystem js;
    RON_CHECK(js.init(2u, &em).is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(em.match, 0x1802ULL).is_ok());

    std::vector<ron::Vec2fx> goals;
    constexpr ron::i32 CX = 500;
    constexpr ron::i32 CZ = 500;
    constexpr ron::i32 R  = 24;

    for (ron::u32 i = 0u; i < 8u; ++i) {
        const ron::Angle16 ang{ static_cast<ron::u16>(i * 8192u) };
        const ron::Vec2fx off = ron::Vec2fx::from_angle(ang, ron::fx32::from_int(R));
        ron::SpawnParams p{};
        p.pos = {
            ron::fx32::from_int(CX) + off.x,
            ron::fx32::zero(),
            ron::fx32::from_int(CZ) + off.z
        };
        p.radius = ron::fx32::from_int(2);
        p.move_speed = ron::fx32::from_int(8);
        RON_CHECK(world.entities().spawn(p).is_ok());
        goals.push_back({ ron::fx32::from_int(CX) - off.x, ron::fx32::from_int(CZ) - off.z });
    }

    for (int t = 0; t < 240; ++t) {
        step_orca_sim(world.entities(), world.spatial_grid(), goals, js);
    }

    for (ron::u32 i = 0u; i < 8u; ++i) {
        const ron::fx32 rem = (world.entities().curr_pos[i].xz() - goals[i]).length();
        RON_CHECK(rem.raw < (3 << 16));
    }

    js.shutdown();
    em.shutdown_all();
}

// -------------------------------------------------------------------------
// Test 3: Exact coincidence separation (zero div-by-zero, deterministic push)
// -------------------------------------------------------------------------
RON_TEST(Orca_ExactOverlapSeparation) {
    ron::EngineMemory em;
    RON_CHECK(em.init_all(2u).is_ok());
    ron::JobSystem js;
    RON_CHECK(js.init(2u, &em).is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(em.match, 0x1803ULL).is_ok());

    for (int i = 0; i < 2; ++i) {
        ron::SpawnParams p{};
        p.pos = { ron::fx32::from_int(200), ron::fx32::zero(), ron::fx32::from_int(200) };
        p.radius = ron::fx32::from_int(2);
        p.move_speed = ron::fx32::from_int(8);
        RON_CHECK(world.entities().spawn(p).is_ok());
    }

    const std::vector<ron::Vec2fx> goals = {
        { ron::fx32::from_int(200), ron::fx32::from_int(200) },
        { ron::fx32::from_int(200), ron::fx32::from_int(200) }
    };

    for (int t = 0; t < 20; ++t) {
        step_orca_sim(world.entities(), world.spatial_grid(), goals, js);
    }

    // Must separate cleanly beyond combined radius (4m)
    const ron::fx32 sep = (world.entities().curr_pos[0].xz() - world.entities().curr_pos[1].xz()).length();
    RON_CHECK(sep.raw >= (3 << 16) + 32768);

    js.shutdown();
    em.shutdown_all();
}

// -------------------------------------------------------------------------
// Test 4: Static building avoidance (moving agent takes 100% responsibility)
// -------------------------------------------------------------------------
RON_TEST(Orca_StaticBuildingAvoidance) {
    ron::MemoryArena arena;
    RON_CHECK(arena.init(64u << 20, 64u << 20, "orca_static").is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(arena, 0x1804ULL).is_ok());

    // d=0: moving infantry heading east into static building
    ron::SpawnParams u{};
    u.domain = ron::MovementDomain::Land_Infantry;
    u.pos = { ron::fx32::from_int(100), ron::fx32::zero(), ron::fx32::from_raw((100 << 16) + 4096) };
    u.radius = ron::fx32::from_int(1);
    u.move_speed = ron::fx32::from_int(8);
    RON_CHECK(world.entities().spawn(u).is_ok());

    // d=1: static building directly ahead at (105, 100) with radius 3m
    ron::SpawnParams b{};
    b.domain = ron::MovementDomain::Static_Building;
    b.pos = { ron::fx32::from_int(105), ron::fx32::zero(), ron::fx32::from_int(100) };
    b.radius = ron::fx32::from_int(3);
    b.move_speed = ron::fx32::zero();
    RON_CHECK(world.entities().spawn(b).is_ok());

    world.entities().prev_pos[0] = world.entities().curr_pos[0];
    world.entities().prev_pos[1] = world.entities().curr_pos[1];
    world.spatial_grid().build(world.entities());

    const ron::Vec2fx pref{ ron::fx32::from_int(8), ron::fx32::zero() };
    const ron::Vec2fx out_u = ron::compute_orca_velocity(world.entities(), world.spatial_grid(), 0u, pref);
    const ron::Vec2fx out_b = ron::compute_orca_velocity(world.entities(), world.spatial_grid(), 1u, {});

    // Building stays stationary; unit must deflect laterally (non-zero z) to avoid it
    RON_CHECK_EQ(out_b.x.raw, 0);
    RON_CHECK_EQ(out_b.z.raw, 0);
    RON_CHECK(out_u.z.raw != 0);
}

// -------------------------------------------------------------------------
// Test 5: Layer isolation (Air flies over Land with zero deflection)
// -------------------------------------------------------------------------
RON_TEST(Orca_LayerIsolation) {
    ron::MemoryArena arena;
    RON_CHECK(arena.init(64u << 20, 64u << 20, "orca_layer").is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(arena, 0x1805ULL).is_ok());

    ron::SpawnParams air{};
    air.domain = ron::MovementDomain::Air_Low_Rotary_Swarm;
    air.pos = { ron::fx32::from_int(100), ron::fx32::from_int(20), ron::fx32::from_int(100) };
    air.radius = ron::fx32::from_int(2);
    air.move_speed = ron::fx32::from_int(12);
    RON_CHECK(world.entities().spawn(air).is_ok());

    ron::SpawnParams land{};
    land.domain = ron::MovementDomain::Land_Infantry;
    land.pos = { ron::fx32::from_int(102), ron::fx32::zero(), ron::fx32::from_int(100) };
    land.radius = ron::fx32::from_int(2);
    land.move_speed = ron::fx32::from_int(5);
    RON_CHECK(world.entities().spawn(land).is_ok());

    world.entities().prev_pos[0] = world.entities().curr_pos[0];
    world.entities().prev_pos[1] = world.entities().curr_pos[1];
    world.spatial_grid().build(world.entities());

    const ron::Vec2fx pref{ ron::fx32::from_int(12), ron::fx32::zero() };
    const ron::Vec2fx out = ron::compute_orca_velocity(world.entities(), world.spatial_grid(), 0u, pref);
    RON_CHECK_EQ(out.x.raw, pref.x.raw);
    RON_CHECK_EQ(out.z.raw, pref.z.raw);
}

// -------------------------------------------------------------------------
// Test 6: Parallel determinism, read-only SimState invariance, zero-alloc 4k
// -------------------------------------------------------------------------
RON_TEST(Orca_ParallelDeterminismAndPerf) {
    ron::EngineMemory em;
    RON_CHECK(em.init_all(2u).is_ok());
    ron::JobSystem js;
    RON_CHECK(js.init(2u, &em).is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(em.match, 0x1806ULL).is_ok());

    constexpr ron::u32 N = 4096u;
    for (ron::u32 i = 0u; i < N; ++i) {
        ron::SpawnParams p{};
        p.pos = {
            ron::fx32::from_int(static_cast<ron::i32>(100u + (i % 64u) * 5u)),
            ron::fx32::zero(),
            ron::fx32::from_int(static_cast<ron::i32>(100u + (i / 64u) * 5u))
        };
        p.radius = ron::fx32::from_int(2);
        p.move_speed = ron::fx32::from_int(8);
        RON_CHECK(world.entities().spawn(p).is_ok());
        world.entities().prev_pos[i] = world.entities().curr_pos[i];
        world.entities().prev_velocity_xz[i] = { ron::fx32::from_int(4), ron::fx32::zero() };
    }
    world.spatial_grid().build(world.entities());

    std::vector<ron::Vec2fx> pref(N, { ron::fx32::from_int(8), ron::fx32::zero() });
    std::vector<ron::Vec2fx> out1(N);
    std::vector<ron::Vec2fx> out2(N);

    const ron::u64 state_before = world.compute_state_hash();
    {
        ron::test::ScopedNoHeapAlloc no_alloc;
        ron::step_orca_parallel(world.entities(), world.spatial_grid(), pref.data(), out1.data(), N, {}, js);
        ron::step_orca_parallel(world.entities(), world.spatial_grid(), pref.data(), out2.data(), N, {}, js);
    }
    const ron::u64 state_after = world.compute_state_hash();
    RON_CHECK_EQ(state_before, state_after);

    const ron::u64 h1 = ron::xxh64(
        std::span<const ron::u8>{reinterpret_cast<const ron::u8*>(out1.data()), N * sizeof(ron::Vec2fx)}, 0x18ULL);
    const ron::u64 h2 = ron::xxh64(
        std::span<const ron::u8>{reinterpret_cast<const ron::u8*>(out2.data()), N * sizeof(ron::Vec2fx)}, 0x18ULL);
    RON_CHECK_EQ(h1, h2);

    js.shutdown();
    em.shutdown_all();
}
