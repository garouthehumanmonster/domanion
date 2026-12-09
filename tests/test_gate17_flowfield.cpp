#include "test_framework.hpp"
#include "sim/flowfield.hpp"
#include "core/arena.hpp"
#include "core/hash.hpp"

// -------------------------------------------------------------------------
// Test 1: Exact 4.0 MiB cache budget, bitshift coords, zero-alloc init
// -------------------------------------------------------------------------
RON_TEST(Flowfield_MemoryBudgetAndCoords) {
    RON_CHECK_EQ(ron::FLOW_GRID_DIM, 512u);
    RON_CHECK_EQ(ron::FLOW_CELL_COUNT, 262144u);
    RON_CHECK_EQ(ron::FLOW_CACHE_SLOTS, 16u);
    RON_CHECK_EQ(sizeof(ron::FlowfieldSlotData), 262144u);
    RON_CHECK_EQ(sizeof(ron::FlowfieldSlotData) * ron::FLOW_CACHE_SLOTS, 4u << 20);

    // Coordinate boundaries (8m per cell)
    RON_CHECK_EQ(ron::flow_coord(ron::fx32::from_int(-5)), 0u);
    RON_CHECK_EQ(ron::flow_coord(ron::fx32::zero()), 0u);
    RON_CHECK_EQ(ron::flow_coord(ron::fx32::from_raw((8 << 16) - 1)), 0u);
    RON_CHECK_EQ(ron::flow_coord(ron::fx32::from_int(8)), 1u);
    RON_CHECK_EQ(ron::flow_coord(ron::fx32::from_int(4095)), 511u);
    RON_CHECK_EQ(ron::flow_coord(ron::fx32::from_int(5000)), 511u);

    // Sector bits cover 8x8 = 64 distinct bits
    RON_CHECK_EQ(ron::flow_sector_bit(0u, 0u), 1ULL << 0);
    RON_CHECK_EQ(ron::flow_sector_bit(511u, 511u), 1ULL << 63);

    ron::MemoryArena arena;
    RON_CHECK(arena.init(16u << 20, 16u << 20, "ff_mem").is_ok());

    ron::FlowfieldCache cache;
    {
        ron::test::ScopedNoHeapAlloc no_alloc;
        RON_CHECK(cache.init(arena).is_ok());
    }
}

// -------------------------------------------------------------------------
// Test 2: Integer Dijkstra obstacle detour, no corner cutting, unreachable
// -------------------------------------------------------------------------
RON_TEST(Flowfield_IntegerDijkstraObstacleDetour) {
    ron::MemoryArena match_arena;
    RON_CHECK(match_arena.init(16u << 20, 16u << 20, "ff_detour").is_ok());
    ron::MemoryArena scratch;
    RON_CHECK(scratch.init(8u << 20, 8u << 20, "ff_scratch").is_ok());

    ron::FlowfieldCache cache;
    RON_CHECK(cache.init(match_arena).is_ok());
    cache.fill_surface(ron::FLOW_SURF_LAND);

    // Build a vertical wall at x=100, z=0..511 with a narrow gap at z=200..202
    for (ron::u32 z = 0u; z < ron::FLOW_GRID_DIM; ++z) {
        if (z < 200u || z > 202u) {
            cache.set_obstacle(100u, z, true);
        }
    }

    // Build a completely sealed 5x5 box around (300, 300)
    cache.set_obstacle_rect(298u, 298u, 302u, 298u, true);
    cache.set_obstacle_rect(298u, 302u, 302u, 302u, true);
    cache.set_obstacle_rect(298u, 298u, 298u, 302u, true);
    cache.set_obstacle_rect(302u, 298u, 302u, 302u, true);

    const ron::FlowfieldSlotData* slot = nullptr;
    {
        ron::test::ScopedNoHeapAlloc no_alloc;
        slot = cache.acquire(150u, 100u, ron::MovementDomain::Land_Infantry, 1u, scratch);
    }
    RON_CHECK(slot != nullptr);
    RON_CHECK_EQ(slot->dir[ron::flow_cell_index(150u, 100u)], ron::FLOW_DIR_GOAL);

    // Enclosed cell (300, 300) must be unreachable
    RON_CHECK_EQ(slot->dir[ron::flow_cell_index(300u, 300u)], ron::FLOW_DIR_NONE);

    // Walk from (50, 100) following flowfield directions -> must detour through z=200..202 and reach (150, 100)
    constexpr ron::i32 DX[8] = {  1,  1,  0, -1, -1, -1,  0,  1 };
    constexpr ron::i32 DZ[8] = {  0, -1, -1, -1,  0,  1,  1,  1 };

    ron::u32 cx = 50u, cz = 100u;
    bool reached = false;
    bool crossed_gap = false;
    for (int step = 0; step < 1000; ++step) {
        const ron::u8 d = slot->dir[ron::flow_cell_index(cx, cz)];
        if (d == ron::FLOW_DIR_GOAL) {
            reached = true;
            break;
        }
        RON_CHECK(d < 8u);
        RON_CHECK(!cache.is_obstacle(cx, cz));
        if (cx == 100u && cz >= 200u && cz <= 202u) {
            crossed_gap = true;
        }
        cx = static_cast<ron::u32>(static_cast<ron::i32>(cx) + DX[d]);
        cz = static_cast<ron::u32>(static_cast<ron::i32>(cz) + DZ[d]);
    }
    RON_CHECK(reached);
    RON_CHECK(crossed_gap);
    RON_CHECK_EQ(cx, 150u);
    RON_CHECK_EQ(cz, 100u);
}

// -------------------------------------------------------------------------
// Test 3: Domain traversability (Land vs Naval vs Amphibious vs Air)
// -------------------------------------------------------------------------
RON_TEST(Flowfield_DomainTraversability) {
    ron::MemoryArena match_arena;
    RON_CHECK(match_arena.init(16u << 20, 16u << 20, "ff_dom").is_ok());
    ron::MemoryArena scratch;
    RON_CHECK(scratch.init(8u << 20, 8u << 20, "ff_dom_s").is_ok());

    ron::FlowfieldCache cache;
    RON_CHECK(cache.init(match_arena).is_ok());

    // Left half (x < 256) = Land, Right half (x >= 256) = DeepWater
    auto* surf = scratch.alloc<ron::u8>(ron::FLOW_CELL_COUNT);
    RON_CHECK(surf != nullptr);
    for (ron::u32 z = 0u; z < ron::FLOW_GRID_DIM; ++z) {
        for (ron::u32 x = 0u; x < ron::FLOW_GRID_DIM; ++x) {
            surf[ron::flow_cell_index(x, z)] = (x < 256u) ? ron::FLOW_SURF_LAND : ron::FLOW_SURF_DEEP_WATER;
        }
    }
    cache.set_surface_grid({surf, ron::FLOW_CELL_COUNT});
    scratch.reset();

    // Land unit cannot reach land goal from deep water
    const auto* land_ff = cache.acquire(100u, 100u, ron::MovementDomain::Land_Infantry, 1u, scratch);
    RON_CHECK(land_ff != nullptr);
    RON_CHECK(land_ff->dir[ron::flow_cell_index(50u, 100u)] < 8u);
    RON_CHECK_EQ(land_ff->dir[ron::flow_cell_index(300u, 100u)], ron::FLOW_DIR_NONE);

    // Naval unit cannot reach deep-water goal from land
    const auto* naval_ff = cache.acquire(300u, 100u, ron::MovementDomain::Naval_Deep, 2u, scratch);
    RON_CHECK(naval_ff != nullptr);
    RON_CHECK(naval_ff->dir[ron::flow_cell_index(400u, 100u)] < 8u);
    RON_CHECK_EQ(naval_ff->dir[ron::flow_cell_index(100u, 100u)], ron::FLOW_DIR_NONE);

    // Amphibious crosses both Land and DeepWater
    const auto* amph_ff = cache.acquire(100u, 100u, ron::MovementDomain::Amphibious, 3u, scratch);
    RON_CHECK(amph_ff != nullptr);
    RON_CHECK(amph_ff->dir[ron::flow_cell_index(300u, 100u)] < 8u);

    // Air ignores obstacles and water
    cache.set_obstacle_rect(120u, 0u, 125u, 511u, true);
    const auto* air_ff = cache.acquire(100u, 100u, ron::MovementDomain::Air_Low_Rotary_Swarm, 4u, scratch);
    RON_CHECK(air_ff != nullptr);
    RON_CHECK(air_ff->dir[ron::flow_cell_index(300u, 100u)] < 8u);
}

// -------------------------------------------------------------------------
// Test 4: Strict 16-slot LRU eviction & O(1) cache hit reuse
// -------------------------------------------------------------------------
RON_TEST(Flowfield_LruEvictionAndReuse) {
    ron::MemoryArena match_arena;
    RON_CHECK(match_arena.init(16u << 20, 16u << 20, "ff_lru").is_ok());
    ron::MemoryArena scratch;
    RON_CHECK(scratch.init(8u << 20, 8u << 20, "ff_lru_s").is_ok());

    ron::FlowfieldCache cache;
    RON_CHECK(cache.init(match_arena).is_ok());
    cache.fill_surface(ron::FLOW_SURF_LAND);

    // Fill all 16 slots at ticks 1..16
    for (ron::u32 i = 0u; i < ron::FLOW_CACHE_SLOTS; ++i) {
        const auto* s = cache.acquire(10u + i * 20u, 50u, ron::MovementDomain::Land_Infantry, i + 1u, scratch);
        RON_CHECK(s != nullptr);
    }
    RON_CHECK_EQ(cache.cache_misses(), 16u);
    RON_CHECK_EQ(cache.evictions(), 0u);

    // Refresh slot 0 at tick 20 -> slot 1 (last_used_tick=2) is now the LRU victim
    const auto* s0 = cache.acquire(10u, 50u, ron::MovementDomain::Land_Infantry, 20u, scratch);
    RON_CHECK(s0 != nullptr);
    RON_CHECK_EQ(cache.cache_hits(), 1u);

    // Acquire 17th distinct goal -> must evict slot 1, keeping slot 0 intact
    const auto* s17 = cache.acquire(450u, 450u, ron::MovementDomain::Land_Infantry, 21u, scratch);
    RON_CHECK(s17 != nullptr);
    RON_CHECK_EQ(cache.evictions(), 1u);
    RON_CHECK_EQ(cache.slot_meta(1u).goal_cx, 450u);
    RON_CHECK_EQ(cache.slot_meta(0u).goal_cx, 10u);

    // Re-acquiring slot 0 is still an O(1) hit
    const auto* s0_again = cache.acquire(10u, 50u, ron::MovementDomain::Land_Infantry, 22u, scratch);
    RON_CHECK(s0_again == s0);
    RON_CHECK_EQ(cache.cache_hits(), 2u);
}

// -------------------------------------------------------------------------
// Test 5: Dirty sector invalidation & automatic rebuild on obstacle change
// -------------------------------------------------------------------------
RON_TEST(Flowfield_DirtySectorRebuild) {
    ron::MemoryArena match_arena;
    RON_CHECK(match_arena.init(16u << 20, 16u << 20, "ff_dirty").is_ok());
    ron::MemoryArena scratch;
    RON_CHECK(scratch.init(8u << 20, 8u << 20, "ff_dirty_s").is_ok());

    ron::FlowfieldCache cache;
    RON_CHECK(cache.init(match_arena).is_ok());
    cache.fill_surface(ron::FLOW_SURF_LAND);

    const auto* s1 = cache.acquire(200u, 200u, ron::MovementDomain::Land_Infantry, 1u, scratch);
    RON_CHECK(s1 != nullptr);
    RON_CHECK_EQ(cache.slot_meta(0u).dirty_sectors, 0ULL);
    RON_CHECK_EQ(cache.dirty_rebuilds(), 0u);

    // Place a building obstacle at (180, 200) -> marks that 64x64 sector dirty
    cache.set_obstacle_rect(180u, 195u, 185u, 205u, true);
    RON_CHECK((cache.slot_meta(0u).dirty_sectors & ron::flow_sector_bit(180u, 200u)) != 0ULL);

    // Re-acquire same goal -> cache hit triggers automatic dirty rebuild
    const auto* s2 = cache.acquire(200u, 200u, ron::MovementDomain::Land_Infantry, 2u, scratch);
    RON_CHECK(s2 == s1);
    RON_CHECK_EQ(cache.dirty_rebuilds(), 1u);
    RON_CHECK_EQ(cache.slot_meta(0u).dirty_sectors, 0ULL);
    RON_CHECK_EQ(s2->dir[ron::flow_cell_index(182u, 200u)], ron::FLOW_DIR_NONE);
}

// -------------------------------------------------------------------------
// Test 6: Determinism (bit-identical xxh64) & zero-alloc 512x512 rebuild
// -------------------------------------------------------------------------
RON_TEST(Flowfield_DeterminismAndPerf) {
    ron::MemoryArena match_arena;
    RON_CHECK(match_arena.init(16u << 20, 16u << 20, "ff_det").is_ok());
    ron::MemoryArena scratch;
    RON_CHECK(scratch.init(8u << 20, 8u << 20, "ff_det_s").is_ok());

    ron::FlowfieldCache c1, c2;
    RON_CHECK(c1.init(match_arena).is_ok());
    RON_CHECK(c2.init(match_arena).is_ok());
    c1.fill_surface(ron::FLOW_SURF_LAND);
    c2.fill_surface(ron::FLOW_SURF_LAND);
    c1.set_obstacle_rect(250u, 100u, 260u, 400u, true);
    c2.set_obstacle_rect(250u, 100u, 260u, 400u, true);

    const ron::FlowfieldSlotData* f1 = nullptr;
    const ron::FlowfieldSlotData* f2 = nullptr;
    {
        ron::test::ScopedNoHeapAlloc no_alloc;
        f1 = c1.acquire(400u, 256u, ron::MovementDomain::Land_Infantry, 1u, scratch);
        f2 = c2.acquire(400u, 256u, ron::MovementDomain::Land_Infantry, 1u, scratch);
    }
    RON_CHECK(f1 != nullptr && f2 != nullptr);

    const ron::u64 h1 = ron::xxh64(
        std::span<const ron::u8>{f1->dir, ron::FLOW_CELL_COUNT}, 0x17ULL);
    const ron::u64 h2 = ron::xxh64(
        std::span<const ron::u8>{f2->dir, ron::FLOW_CELL_COUNT}, 0x17ULL);
    RON_CHECK_EQ(h1, h2);

    // Verify sample_dir returns non-zero finite Q16.16 steering vector
    const ron::Vec2fx v = ron::FlowfieldCache::sample_dir(*f1, {ron::fx32::from_int(800), ron::fx32::from_int(2048)});
    RON_CHECK(v.x.raw != 0 || v.z.raw != 0);
}
