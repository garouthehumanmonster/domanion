#include "test_framework.hpp"
#include "sim/spatial_grid.hpp"
#include "sim/sim_world.hpp"
#include "core/arena.hpp"
#include "core/hash.hpp"
#include "core/job_system.hpp"
#include "core/prng.hpp"
#include <algorithm>
#include <vector>

// -------------------------------------------------------------------------
// Test 1: CSR layout (~384 KiB), POD invariants, bitshift coordinate bounds
// -------------------------------------------------------------------------
RON_TEST(Spatial_CsrLayoutAndMemory) {
    RON_CHECK_EQ(ron::SPATIAL_GRID_DIM, 256u);
    RON_CHECK_EQ(ron::SPATIAL_CELL_SIZE_M, 16u);
    RON_CHECK_EQ(ron::SPATIAL_CELL_COUNT, 65536u);
    RON_CHECK(std::is_trivially_copyable_v<ron::SpatialGrid>);
    RON_CHECK(std::has_unique_object_representations_v<ron::SpatialGrid>);
    RON_CHECK_EQ(sizeof(ron::SpatialGrid), (384u * 1024u) + ron::CACHE_LINE_BYTES);

    // Coordinate mapping boundary checks
    RON_CHECK_EQ(ron::spatial_coord(ron::fx32::from_int(-10)), 0u);
    RON_CHECK_EQ(ron::spatial_coord(ron::fx32::zero()), 0u);
    RON_CHECK_EQ(ron::spatial_coord(ron::fx32::from_raw((16 << 16) - 1)), 0u);
    RON_CHECK_EQ(ron::spatial_coord(ron::fx32::from_int(16)), 1u);
    RON_CHECK_EQ(ron::spatial_coord(ron::fx32::from_int(4095)), 255u);
    RON_CHECK_EQ(ron::spatial_coord(ron::fx32::from_int(5000)), 255u);
}

// -------------------------------------------------------------------------
// Test 2: Deterministic dense ordering & bit-identical rebuild hashes
// -------------------------------------------------------------------------
RON_TEST(Spatial_DeterministicDenseOrdering) {
    ron::MemoryArena arena;
    RON_CHECK(arena.init(64u << 20, 64u << 20, "spatial_order").is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(arena, 0x1601ULL).is_ok());
    auto* grid = arena.alloc<ron::SpatialGrid>(1u);
    RON_CHECK(grid != nullptr);

    // Spawn 4,096 entities with heavy cell clustering (32 entities per cell across 128 cells)
    for (ron::u32 i = 0u; i < 4096u; ++i) {
        ron::SpawnParams p{};
        p.player_id = static_cast<ron::u8>(i % ron::MAX_PLAYERS);
        const ron::i32 cx = static_cast<ron::i32>(i % 16u) * 16 + static_cast<ron::i32>(i % 15u);
        const ron::i32 cz = static_cast<ron::i32>((i / 16u) % 8u) * 16 + static_cast<ron::i32>((i / 3u) % 15u);
        p.pos = { ron::fx32::from_int(cx), ron::fx32::zero(), ron::fx32::from_int(cz) };
        RON_CHECK(world.entities().spawn(p).is_ok());
    }

    {
        ron::test::ScopedNoHeapAlloc no_alloc;
        grid->build(world.entities());
    }

    RON_CHECK_EQ(grid->active_count, 4096u);
    RON_CHECK_EQ(grid->cell_offsets[0], 0u);
    RON_CHECK_EQ(grid->cell_offsets[ron::SPATIAL_CELL_COUNT], 4096u);

    ron::u32 total_seen = 0u;
    for (ron::u32 cz = 0u; cz < ron::SPATIAL_GRID_DIM; ++cz) {
        for (ron::u32 cx = 0u; cx < ron::SPATIAL_GRID_DIM; ++cx) {
            auto span = grid->cell_entities(cx, cz);
            total_seen += static_cast<ron::u32>(span.size());
            // Strict ascending dense-index order within every cell
            for (ron::usize k = 1; k < span.size(); ++k) {
                RON_CHECK(span[k - 1] < span[k]);
            }
        }
    }
    RON_CHECK_EQ(total_seen, 4096u);

    const ron::u64 h1 = ron::xxh64(
        std::span<const ron::u8>{reinterpret_cast<const ron::u8*>(grid), sizeof(ron::SpatialGrid)}, 0x16ULL);
    grid->build(world.entities());
    const ron::u64 h2 = ron::xxh64(
        std::span<const ron::u8>{reinterpret_cast<const ron::u8*>(grid), sizeof(ron::SpatialGrid)}, 0x16ULL);
    RON_CHECK_EQ(h1, h2);
}

// -------------------------------------------------------------------------
// Test 3: Radius query exactness vs O(N) brute-force i64 reference
// -------------------------------------------------------------------------
RON_TEST(Spatial_RadiusQueryExactness) {
    ron::MemoryArena arena;
    RON_CHECK(arena.init(64u << 20, 64u << 20, "spatial_rad").is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(arena, 0x1602ULL).is_ok());
    auto* grid = arena.alloc<ron::SpatialGrid>(1u);
    RON_CHECK(grid != nullptr);

    ron::DeterministicRng rng(0xABCD'1616ULL);
    for (ron::u32 i = 0u; i < 2048u; ++i) {
        ron::SpawnParams p{};
        p.player_id = static_cast<ron::u8>(i % ron::MAX_PLAYERS);
        p.pos = {
            ron::fx32::from_raw(static_cast<ron::i32>(rng.next_u32() % (4096u << 16))),
            ron::fx32::zero(),
            ron::fx32::from_raw(static_cast<ron::i32>(rng.next_u32() % (4096u << 16)))
        };
        RON_CHECK(world.entities().spawn(p).is_ok());
    }

    grid->build(world.entities());

    std::vector<ron::u32> got(2048u);
    std::vector<ron::u32> ref;
    ref.reserve(2048u);

    for (int q = 0; q < 20; ++q) {
        const ron::Vec2fx center{
            ron::fx32::from_int(static_cast<ron::i32>(rng.next_u32() % 4096u)),
            ron::fx32::from_int(static_cast<ron::i32>(rng.next_u32() % 4096u))
        };
        const ron::fx32 radius = ron::fx32::from_int(static_cast<ron::i32>(10u + (rng.next_u32() % 180u)));
        const ron::u32 excl = (q % 2 == 0) ? 0u : ron::INVALID_DENSE_IDX;

        ron::u32 got_n = 0u;
        {
            ron::test::ScopedNoHeapAlloc no_alloc;
            got_n = grid->query_radius(world.entities(), center, radius, got.data(), 2048u, excl);
        }

        // Brute-force reference
        ref.clear();
        const ron::i64 r_sq = static_cast<ron::i64>(radius.raw) * static_cast<ron::i64>(radius.raw);
        for (ron::u32 d = 0u; d < 2048u; ++d) {
            if (d == excl) continue;
            const ron::i64 dx = static_cast<ron::i64>(world.entities().curr_pos[d].x.raw) - static_cast<ron::i64>(center.x.raw);
            const ron::i64 dz = static_cast<ron::i64>(world.entities().curr_pos[d].z.raw) - static_cast<ron::i64>(center.z.raw);
            if (dx * dx + dz * dz <= r_sq) {
                ref.push_back(d);
            }
        }

        RON_CHECK_EQ(got_n, static_cast<ron::u32>(ref.size()));
        std::sort(got.begin(), got.begin() + got_n);
        for (ron::u32 i = 0u; i < got_n; ++i) {
            RON_CHECK_EQ(got[i], ref[i]);
        }
    }
}

// -------------------------------------------------------------------------
// Test 4: AABB box-selection query exactness vs brute-force reference
// -------------------------------------------------------------------------
RON_TEST(Spatial_AabbQueryExactness) {
    ron::MemoryArena arena;
    RON_CHECK(arena.init(64u << 20, 64u << 20, "spatial_aabb").is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(arena, 0x1603ULL).is_ok());
    auto* grid = arena.alloc<ron::SpatialGrid>(1u);
    RON_CHECK(grid != nullptr);

    ron::DeterministicRng rng(0x5555'1616ULL);
    for (ron::u32 i = 0u; i < 1024u; ++i) {
        ron::SpawnParams p{};
        p.pos = {
            ron::fx32::from_raw(static_cast<ron::i32>(rng.next_u32() % (4096u << 16))),
            ron::fx32::zero(),
            ron::fx32::from_raw(static_cast<ron::i32>(rng.next_u32() % (4096u << 16)))
        };
        RON_CHECK(world.entities().spawn(p).is_ok());
    }
    grid->build(world.entities());

    std::vector<ron::u32> got(1024u);
    std::vector<ron::u32> ref;

    const ron::Vec2fx bmin{ ron::fx32::from_int(500), ron::fx32::from_int(800) };
    const ron::Vec2fx bmax{ ron::fx32::from_int(1150), ron::fx32::from_int(1420) };

    ron::u32 got_n = 0u;
    {
        ron::test::ScopedNoHeapAlloc no_alloc;
        got_n = grid->query_aabb(world.entities(), bmin, bmax, got.data(), 1024u);
    }

    for (ron::u32 d = 0u; d < 1024u; ++d) {
        const ron::i32 x = world.entities().curr_pos[d].x.raw;
        const ron::i32 z = world.entities().curr_pos[d].z.raw;
        if (x >= bmin.x.raw && x <= bmax.x.raw && z >= bmin.z.raw && z <= bmax.z.raw) {
            ref.push_back(d);
        }
    }

    RON_CHECK_EQ(got_n, static_cast<ron::u32>(ref.size()));
    std::sort(got.begin(), got.begin() + got_n);
    for (ron::u32 i = 0u; i < got_n; ++i) {
        RON_CHECK_EQ(got[i], ref[i]);
    }
}

// -------------------------------------------------------------------------
// Test 5: Deterministic nearest-enemy search & equidistant tie-breaking
// -------------------------------------------------------------------------
RON_TEST(Spatial_FindNearestAndTieBreak) {
    ron::MemoryArena arena;
    RON_CHECK(arena.init(64u << 20, 64u << 20, "spatial_near").is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(arena, 0x1604ULL).is_ok());
    auto* grid = arena.alloc<ron::SpatialGrid>(1u);
    RON_CHECK(grid != nullptr);

    // d=0: ally (player 0) at (100, 100)
    ron::SpawnParams p0{};
    p0.player_id = 0u;
    p0.pos = { ron::fx32::from_int(100), ron::fx32::zero(), ron::fx32::from_int(100) };
    RON_CHECK(world.entities().spawn(p0).is_ok());

    // d=1: enemy (player 1) at (120, 100) -> dist 20m
    ron::SpawnParams p1{};
    p1.player_id = 1u;
    p1.pos = { ron::fx32::from_int(120), ron::fx32::zero(), ron::fx32::from_int(100) };
    RON_CHECK(world.entities().spawn(p1).is_ok());

    // d=2: enemy (player 1) at (80, 100) -> exact equidistant 20m (different cell!)
    ron::SpawnParams p2{};
    p2.player_id = 1u;
    p2.pos = { ron::fx32::from_int(80), ron::fx32::zero(), ron::fx32::from_int(100) };
    RON_CHECK(world.entities().spawn(p2).is_ok());

    grid->build(world.entities());

    // Equidistant tie-break: d=2 is in an earlier cell (cx=5) than d=1 (cx=7),
    // yet deterministic tie-break by smallest dense index MUST pick d=1!
    const ron::u32 nearest = grid->find_nearest(
        world.entities(), {ron::fx32::from_int(100), ron::fx32::from_int(100)},
        ron::fx32::from_int(50), 0u, 0u);
    RON_CHECK_EQ(nearest, 1u);

    // Out-of-range query returns INVALID_DENSE_IDX
    const ron::u32 none = grid->find_nearest(
        world.entities(), {ron::fx32::from_int(100), ron::fx32::from_int(100)},
        ron::fx32::from_int(10), 0u, 0u);
    RON_CHECK_EQ(none, ron::INVALID_DENSE_IDX);
}

// -------------------------------------------------------------------------
// Test 6: SimWorld integration, LZ4 snapshot sync, 16k zero-alloc tick
// -------------------------------------------------------------------------
RON_TEST(Spatial_SimWorldIntegrationAndPerf16k) {
    ron::EngineMemory em;
    RON_CHECK(em.init_all(2u).is_ok());
    ron::JobSystem js;
    RON_CHECK(js.init(2u, &em).is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(em.match, 0x1605ULL).is_ok());

    for (ron::u32 i = 0u; i < 16384u; ++i) {
        ron::SpawnParams p{};
        p.player_id = static_cast<ron::u8>(i % ron::MAX_PLAYERS);
        p.pos = {
            ron::fx32::from_int(static_cast<ron::i32>((i % 128u) * 30u + 10u)),
            ron::fx32::zero(),
            ron::fx32::from_int(static_cast<ron::i32>((i / 128u) * 30u + 10u))
        };
        RON_CHECK(world.entities().spawn(p).is_ok());
    }

    {
        ron::test::ScopedNoHeapAlloc no_alloc;
        world.step_tick(js);
    }

    RON_CHECK_EQ(world.spatial_grid().active_count, 16384u);
    RON_CHECK_EQ(world.spatial_grid().cell_offsets[ron::SPATIAL_CELL_COUNT], 16384u);

    // Save & reload LZ4 snapshot -> spatial_grid must automatically resync
    auto snap = world.save_snapshot_lz4(em.render_staging);
    RON_CHECK(snap.is_ok());
    RON_CHECK(world.load_snapshot_lz4(snap.value, em.worker_scratch[0]).is_ok());
    RON_CHECK_EQ(world.spatial_grid().active_count, 16384u);

    js.shutdown();
    em.shutdown_all();
}
