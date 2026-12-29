#include "test_framework.hpp"
#include "bridge/sim_bridge.hpp"
#include "bridge/step_accumulator.hpp"
#include "core/arena.hpp"
#include "core/job_system.hpp"
#include "sim/sim_world.hpp"
#include <cmath>
#include <limits>
#include <memory>

namespace {

constexpr double K_PI_D = 3.14159265358979323846;

} // namespace

// -------------------------------------------------------------------------
// Test 1: POD layouts, ~2.8 MiB double-buffered snapshot, zero heap allocs
// -------------------------------------------------------------------------
RON_TEST(Bridge_PodLayoutAndMemory) {
    RON_CHECK_EQ(sizeof(ron::bridge::SimEvent), 32u);
    RON_CHECK(std::is_trivially_copyable_v<ron::bridge::SimEvent>);
    RON_CHECK(std::is_trivially_copyable_v<ron::bridge::SimEventRing>);
    RON_CHECK(std::is_trivially_copyable_v<ron::bridge::RenderSnapshot>);

    // ~2.69 MiB per snapshot (~5.38 MiB double-buffered)
    RON_CHECK(sizeof(ron::bridge::RenderSnapshot) >= (2u << 20));
    RON_CHECK(sizeof(ron::bridge::RenderSnapshot) <= (3u << 20));

    // Arena-backed init & empty extract under ScopedNoHeapAlloc
    ron::MemoryArena bridge_arena;
    RON_CHECK(bridge_arena.init(16u << 20, 16u << 20, "bridge").is_ok());

    ron::MemoryArena sim_arena;
    RON_CHECK(sim_arena.init(64u << 20, 64u << 20, "sim").is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(sim_arena, 0x1515'2026ULL).is_ok());

    ron::bridge::SimBridge bridge;
    {
        ron::test::ScopedNoHeapAlloc no_alloc;
        RON_CHECK(bridge.init(bridge_arena).is_ok());
        RON_CHECK(bridge.is_initialized());
        bridge.extract_and_publish(world.state(), nullptr, world.compute_state_hash());
        RON_CHECK_EQ(bridge.publish_count(), 1u);
        RON_CHECK_EQ(bridge.front().entity_count, 0u);
    }
}

// -------------------------------------------------------------------------
// Test 2: 20 Hz fixed-step accumulator, max 4 steps, NaN/Inf/negative guards
// -------------------------------------------------------------------------
RON_TEST(Bridge_StepAccumulator_20HzAndClamp) {
    ron::bridge::StepAccumulator acc;

    // Half-tick: 0 steps, alpha = 0.5
    auto r1 = acc.advance(0.025);
    RON_CHECK_EQ(r1.steps, 0u);
    RON_CHECK(!r1.clamped);
    RON_CHECK(std::fabs(r1.alpha - 0.5f) < 1e-4f);

    // Another half-tick: 1 step, alpha = 0.0
    auto r2 = acc.advance(0.025);
    RON_CHECK_EQ(r2.steps, 1u);
    RON_CHECK(!r2.clamped);
    RON_CHECK(std::fabs(r2.alpha - 0.0f) < 1e-4f);

    // 2.5 ticks (0.125s): 2 steps, alpha = 0.5
    auto r3 = acc.advance(0.125);
    RON_CHECK_EQ(r3.steps, 2u);
    RON_CHECK(!r3.clamped);
    RON_CHECK(std::fabs(r3.alpha - 0.5f) < 1e-4f);

    // Spiral-of-death spike (1.0s): clamped to max 4 steps, alpha bounded in [0, 1]
    auto r4 = acc.advance(1.0);
    RON_CHECK_EQ(r4.steps, 4u);
    RON_CHECK(r4.clamped);
    RON_CHECK(r4.alpha >= 0.0f && r4.alpha <= 1.0f);
    RON_CHECK_EQ(acc.clamped_frames(), 1u);
    RON_CHECK_EQ(acc.total_steps(), 7u);

    // Negative / NaN / +Inf dt must never advance steps or corrupt alpha
    const double qnan = std::numeric_limits<double>::quiet_NaN();
    const double pinf = std::numeric_limits<double>::infinity();
    auto r_neg = acc.advance(-0.5);
    auto r_nan = acc.advance(qnan);
    auto r_inf = acc.advance(pinf);
    RON_CHECK_EQ(r_neg.steps, 0u);
    RON_CHECK_EQ(r_nan.steps, 0u);
    RON_CHECK_EQ(r_inf.steps, 0u);
    RON_CHECK(std::isfinite(r_neg.alpha) && r_neg.alpha >= 0.0f && r_neg.alpha <= 1.0f);
    RON_CHECK(std::isfinite(r_nan.alpha) && r_nan.alpha >= 0.0f && r_nan.alpha <= 1.0f);
    RON_CHECK(std::isfinite(r_inf.alpha) && r_inf.alpha >= 0.0f && r_inf.alpha <= 1.0f);
    RON_CHECK_EQ(acc.total_steps(), 7u);
}

// -------------------------------------------------------------------------
// Test 3: Read-only SimState invariance, exact fx32/Angle16 conversion, double buffer
// -------------------------------------------------------------------------
RON_TEST(Bridge_ExtractDeterminismAndMapping) {
    ron::MemoryArena sim_arena;
    RON_CHECK(sim_arena.init(64u << 20, 64u << 20, "sim").is_ok());
    ron::MemoryArena bridge_arena;
    RON_CHECK(bridge_arena.init(16u << 20, 16u << 20, "bridge").is_ok());

    ron::EngineMemory em;
    RON_CHECK(em.init_all(2u).is_ok());
    ron::JobSystem js;
    RON_CHECK(js.init(2u, &em).is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(sim_arena, 0xCAFE'BABEULL).is_ok());

    ron::bridge::SimBridge bridge;
    RON_CHECK(bridge.init(bridge_arena).is_ok());

    // Spawn 1,024 diverse entities
    ron::EntityHandle first_h = ron::NULL_ENTITY;
    for (ron::u32 i = 0; i < 1024u; ++i) {
        ron::SpawnParams p{};
        p.archetype_id = static_cast<ron::u16>(i % 16u);
        p.player_id    = static_cast<ron::u8>(i % ron::MAX_PLAYERS);
        p.pos = {
            ron::fx32::from_int(static_cast<ron::i32>(100u + (i % 64u) * 8u)),
            ron::fx32::from_int(12),
            ron::fx32::from_int(static_cast<ron::i32>(200u + (i / 64u) * 8u))
        };
        p.heading    = ron::Angle16{static_cast<ron::u16>((i * 256u) & 0xFFFFu)};
        p.move_speed = ron::fx32::from_int(10);
        p.radius     = ron::fx32::from_int(2);
        p.max_hp     = 200;
        auto spawned = world.entities().spawn(p);
        RON_CHECK(spawned.is_ok());
        if (i == 0u) first_h = spawned.value;
    }

    // Issue a Move command to entity 0 via bridge gateway
    ron::SimCommand mv{};
    mv.execute_tick = 1u;
    mv.type         = ron::CommandType::Move;
    mv.player_id    = 0u;
    mv.subject      = first_h;
    mv.target_xz    = {ron::fx32::from_int(300), ron::fx32::from_int(200)};
    RON_CHECK(ron::bridge::SimBridge::submit_command(world, mv).is_ok());

    // Step 5 ticks, extract snapshot A
    for (int t = 0; t < 5; ++t) {
        world.step_tick(js);
    }
    const ron::u64 hash_before = world.compute_state_hash();

    ron::bridge::SelectionSet sel{};
    RON_CHECK(sel.add(first_h));

    {
        ron::test::ScopedNoHeapAlloc no_alloc;
        bridge.extract_and_publish(world.state(), &sel, hash_before);
    }

    // Extracting MUST NOT mutate SimState
    const ron::u64 hash_after = world.compute_state_hash();
    RON_CHECK_EQ(hash_before, hash_after);

    const auto& snap_a = bridge.front();
    RON_CHECK_EQ(snap_a.tick, 5u);
    RON_CHECK_EQ(snap_a.entity_count, 1024u);
    RON_CHECK_EQ(snap_a.selected_count, 1u);
    RON_CHECK_EQ(snap_a.state_hash, hash_before);

    // Verify entity 0 moved east (+X), has FLAG_SELECTED, clip=Move (1), hp=1.0, scale=2.0
    const auto& e0 = snap_a.entities[0];
    RON_CHECK_EQ(snap_a.entity_handles[0].raw, first_h.raw);
    RON_CHECK(e0.pos_curr[0] > e0.pos_prev[0]);
    RON_CHECK(std::fabs(e0.pos_curr[1] - 12.0f) < 1e-4f);
    RON_CHECK_EQ(e0.model(), 0u);
    RON_CHECK_EQ(e0.owner(), 0u);
    RON_CHECK((e0.flags() & ron::render::FLAG_SELECTED) != 0u);
    RON_CHECK_EQ(e0.clip, 1u);
    RON_CHECK(std::fabs(e0.hp - 1.0f) < 1e-5f);
    RON_CHECK(std::fabs(e0.scale - 2.0f) < 1e-5f);

    // Verify Angle16 -> radians accuracy on entity 64 (raw = 64*256 = 16384 = pi/2)
    const auto& e64 = snap_a.entities[64];
    RON_CHECK(std::fabs(e64.yaw_curr - static_cast<float>(K_PI_D * 0.5)) < 1e-4f);

    // Step 1 more tick and publish snapshot B -> old front becomes back with tick=5 intact
    world.step_tick(js);
    bridge.extract_and_publish(world.state(), &sel, world.compute_state_hash());
    RON_CHECK_EQ(bridge.front().tick, 6u);
    RON_CHECK_EQ(bridge.back().tick, 5u);
    RON_CHECK_EQ(bridge.publish_count(), 2u);

    js.shutdown();
    em.shutdown_all();
}

// -------------------------------------------------------------------------
// Test 4: SimEvent[2048] ring conservation, overflow accounting, VFX translation
// -------------------------------------------------------------------------
RON_TEST(Bridge_EventRingConservationAndOverflow) {
    ron::MemoryArena sim_arena;
    RON_CHECK(sim_arena.init(64u << 20, 64u << 20, "sim").is_ok());
    ron::MemoryArena bridge_arena;
    RON_CHECK(bridge_arena.init(16u << 20, 16u << 20, "bridge").is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(sim_arena, 0x4242ULL).is_ok());
    ron::bridge::SimBridge bridge;
    RON_CHECK(bridge.init(bridge_arena).is_ok());

    // Emit 2048 events (fill exact capacity) + 100 overflow events
    for (ron::u32 i = 0; i < ron::bridge::BRIDGE_MAX_EVENTS + 100u; ++i) {
        ron::bridge::SimEvent ev{};
        ev.tick      = 10u;
        ev.pos[0]    = static_cast<float>(i);
        ev.pos[1]    = 2.0f;
        ev.pos[2]    = 50.0f;
        ev.type      = (i % 3u == 0u) ? ron::bridge::SimEventType::Explosion
                     : (i % 3u == 1u) ? ron::bridge::SimEventType::WeaponFired
                                      : ron::bridge::SimEventType::HitImpact;
        ev.player_id = static_cast<ron::u8>(i % ron::MAX_PLAYERS);
        ev.magnitude = 1.5f;
        const bool pushed = bridge.emit_event(ev);
        if (i < ron::bridge::BRIDGE_MAX_EVENTS) {
            RON_CHECK(pushed);
        } else {
            RON_CHECK(!pushed);
        }
    }

    {
        ron::test::ScopedNoHeapAlloc no_alloc;
        bridge.extract_and_publish(world.state());
    }

    const auto& snap = bridge.front();
    RON_CHECK_EQ(snap.events.count, ron::bridge::BRIDGE_MAX_EVENTS);
    RON_CHECK_EQ(snap.events.dropped, 100u);

    // Translate events into GPU-ready ParticleSpawn records (zero heap alloc)
    auto spawns = std::make_unique<ron::render::ParticleSpawn[]>(ron::render::VFX_MAX_SPAWN_FRAME);
    ron::u32 vfx_written = 0u;
    {
        ron::test::ScopedNoHeapAlloc no_alloc;
        vfx_written = ron::bridge::SimBridge::translate_events_to_vfx(
            snap.events, spawns.get(), ron::render::VFX_MAX_SPAWN_FRAME);
    }
    // 683 Explosions (*2) + 683 WeaponFired (*1) + 682 HitImpact (*1) = 2731 spawns
    RON_CHECK(vfx_written > ron::bridge::BRIDGE_MAX_EVENTS);
    RON_CHECK(vfx_written <= ron::render::VFX_MAX_SPAWN_FRAME);
    for (ron::u32 i = 0; i < vfx_written; ++i) {
        RON_CHECK(std::isfinite(spawns[i].pos[0]));
        RON_CHECK(std::isfinite(spawns[i].pos[1]));
        RON_CHECK(std::isfinite(spawns[i].pos[2]));
        RON_CHECK(spawns[i].lifetime > 0.0f);
    }

    // Next publish with zero new events must yield empty event ring
    bridge.extract_and_publish(world.state());
    RON_CHECK_EQ(bridge.front().events.count, 0u);
    RON_CHECK_EQ(bridge.front().events.dropped, 0u);
}

// -------------------------------------------------------------------------
// Test 5: Command gateway validation (rejects out-of-range player_id)
// -------------------------------------------------------------------------
RON_TEST(Bridge_CommandGatewayValidation) {
    ron::MemoryArena sim_arena;
    RON_CHECK(sim_arena.init(64u << 20, 64u << 20, "sim").is_ok());
    ron::SimWorld world;
    RON_CHECK(world.init(sim_arena, 0x9999ULL).is_ok());

    ron::SimCommand bad_cmd{};
    bad_cmd.execute_tick = 1u;
    bad_cmd.type         = ron::CommandType::Move;
    bad_cmd.player_id    = static_cast<ron::u8>(ron::GAIA_PLAYER_ID + 1u);
    RON_CHECK(!ron::bridge::SimBridge::submit_command(world, bad_cmd).is_ok());

    ron::SimCommand good_cmd{};
    good_cmd.execute_tick = 1u;
    good_cmd.type         = ron::CommandType::Nop;
    good_cmd.player_id    = 0u;
    RON_CHECK(ron::bridge::SimBridge::submit_command(world, good_cmd).is_ok());
    RON_CHECK_EQ(world.command_bus().pending_count(), 1u);
}

// -------------------------------------------------------------------------
// Test 6: 16,384-entity zero-alloc extraction stress test
// -------------------------------------------------------------------------
RON_TEST(Bridge_Perf16kExtract) {
    ron::MemoryArena sim_arena;
    RON_CHECK(sim_arena.init(64u << 20, 64u << 20, "sim").is_ok());
    ron::MemoryArena bridge_arena;
    RON_CHECK(bridge_arena.init(16u << 20, 16u << 20, "bridge").is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(sim_arena, 0x1600'0000ULL).is_ok());
    ron::bridge::SimBridge bridge;
    RON_CHECK(bridge.init(bridge_arena).is_ok());

    for (ron::u32 i = 0; i < 16384u; ++i) {
        ron::SpawnParams p{};
        p.archetype_id = static_cast<ron::u16>(i % 32u);
        p.player_id    = static_cast<ron::u8>(i % ron::MAX_PLAYERS);
        p.pos = {
            ron::fx32::from_int(static_cast<ron::i32>((i % 128u) * 30u)),
            ron::fx32::zero(),
            ron::fx32::from_int(static_cast<ron::i32>((i / 128u) * 30u))
        };
        p.max_hp = 100;
        RON_CHECK(world.entities().spawn(p).is_ok());
    }

    {
        ron::test::ScopedNoHeapAlloc no_alloc;
        bridge.extract_and_publish(world.state());
    }

    const auto& snap = bridge.front();
    RON_CHECK_EQ(snap.entity_count, 16384u);
    RON_CHECK(std::isfinite(snap.entities[0].pos_curr[0]));
    RON_CHECK(std::isfinite(snap.entities[16383].pos_curr[2]));
}

// -------------------------------------------------------------------------
// Test 7 (Sprint 4): VAT clip transition anim_t reset, non-looping Attack/Die,
// dying corpse 12-frame fall, and living-world + nuke mushroom VFX
// -------------------------------------------------------------------------
RON_TEST(Bridge_VatClipTransitionsAndDyingCorpse) {
    // Non-looping Attack (clip 2) and Die (clip 3) descriptors
    RON_CHECK_EQ(ron::render::ENTITY_CLIPS[2].loop, 0u);
    RON_CHECK_EQ(ron::render::ENTITY_CLIPS[3].loop, 0u);
    RON_CHECK_EQ(ron::render::ENTITY_CLIPS[3].count, 12u);

    ron::MemoryArena sim_arena;
    RON_CHECK(sim_arena.init(64u << 20, 64u << 20, "sim").is_ok());
    ron::MemoryArena bridge_arena;
    RON_CHECK(bridge_arena.init(16u << 20, 16u << 20, "bridge").is_ok());

    ron::EngineMemory em;
    RON_CHECK(em.init_all(1u).is_ok());
    ron::JobSystem js;
    RON_CHECK(js.init(1u, &em).is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(sim_arena, 0x5404'2026ULL).is_ok());
    ron::bridge::SimBridge bridge;
    RON_CHECK(bridge.init(bridge_arena).is_ok());

    ron::SpawnParams sp{};
    sp.archetype_id = 0u;
    sp.player_id    = 0u;
    sp.pos          = { ron::fx32::from_int(500), ron::fx32::zero(), ron::fx32::from_int(500) };
    sp.move_speed   = ron::fx32::from_int(10);
    sp.radius       = ron::fx32::from_int(1);
    sp.max_hp       = 100;
    auto spawned = world.entities().spawn(sp);
    RON_CHECK(spawned.is_ok());
    const ron::EntityHandle h = spawned.value;

    // Tick 0: Idle clip starts at anim_t == 0.0f
    bridge.extract_and_publish(world.state());
    RON_CHECK_EQ(bridge.front().entity_count, 1u);
    RON_CHECK_EQ(bridge.front().entities[0].clip, 0u);
    RON_CHECK(std::fabs(bridge.front().entities[0].anim_t) < 1e-5f);

    // Step 2 ticks while still Idle -> anim_t advances to 0.10s
    world.step_tick(js);
    world.step_tick(js);
    bridge.extract_and_publish(world.state());
    RON_CHECK_EQ(bridge.front().entities[0].clip, 0u);
    RON_CHECK(std::fabs(bridge.front().entities[0].anim_t - 0.10f) < 1e-4f);

    // Transition Idle -> Move: anim_t MUST reset cleanly to 0.0f
    const ron::u32 dense0 = world.entities().sparse_to_dense[h.slot()];
    world.entities().flags[dense0] |= ron::EntityFlags::Moving;
    bridge.extract_and_publish(world.state());
    RON_CHECK_EQ(bridge.front().entities[0].clip, 1u);
    RON_CHECK(std::fabs(bridge.front().entities[0].anim_t) < 1e-5f);

    // Step 1 tick while Moving -> anim_t advances to 0.05s
    world.step_tick(js);
    world.entities().flags[world.entities().sparse_to_dense[h.slot()]] |= ron::EntityFlags::Moving;
    bridge.extract_and_publish(world.state());
    RON_CHECK_EQ(bridge.front().entities[0].clip, 1u);
    RON_CHECK(std::fabs(bridge.front().entities[0].anim_t - 0.05f) < 1e-4f);

    // Transition Move -> Attack: anim_t MUST reset cleanly to 0.0f
    world.entities().flags[world.entities().sparse_to_dense[h.slot()]] |= ron::EntityFlags::Attacking;
    bridge.extract_and_publish(world.state());
    RON_CHECK_EQ(bridge.front().entities[0].clip, 2u);
    RON_CHECK(std::fabs(bridge.front().entities[0].anim_t) < 1e-5f);

    // Destroy unit and step tick (sweeps PendingDestroy) -> spawns DyingCorpse playing clip 3 Die + UnitDestroyed event
    world.entities().mark_for_destroy(h);
    world.step_tick(js);
    bridge.extract_and_publish(world.state());
    RON_CHECK_EQ(bridge.front().entity_count, 0u);
    RON_CHECK_EQ(bridge.dying_corpse_count(), 1u);

    ron::bridge::DyingCorpse corpses[4]{};
    RON_CHECK_EQ(bridge.copy_dying_corpses(corpses, 4u), 1u);
    RON_CHECK_EQ(corpses[0].instance.clip, 3u);
    RON_CHECK(std::fabs(corpses[0].instance.anim_t) < 1e-5f);

    bool saw_unit_destroyed = false;
    for (ron::u32 i = 0u; i < bridge.front().events.count; ++i) {
        if (bridge.front().events.events[i].type == ron::bridge::SimEventType::UnitDestroyed) {
            saw_unit_destroyed = true;
            break;
        }
    }
    RON_CHECK(saw_unit_destroyed);

    // Advance 15 ticks (0.75s = 12 frames @ 16 FPS) -> corpse still alive playing end of fall
    for (int t = 0; t < 15; ++t) world.step_tick(js);
    bridge.extract_and_publish(world.state());
    RON_CHECK_EQ(bridge.dying_corpse_count(), 1u);
    RON_CHECK_EQ(bridge.copy_dying_corpses(corpses, 4u), 1u);
    RON_CHECK(std::fabs(corpses[0].instance.anim_t - 0.75f) < 1e-4f);

    // Advance 6 more ticks (past BRIDGE_CORPSE_DURATION_TICKS = 20) -> corpse cleanly expires
    for (int t = 0; t < 6; ++t) world.step_tick(js);
    bridge.extract_and_publish(world.state());
    RON_CHECK_EQ(bridge.dying_corpse_count(), 0u);

    // Verify Age VIII nuclear mushroom cloud + living-world VFX helpers
    ron::bridge::SimEventRing nuke_ring{};
    ron::bridge::SimEvent nev{};
    nev.type = ron::bridge::SimEventType::Explosion;
    nev.pos[0] = 200.0f; nev.pos[1] = 2.0f; nev.pos[2] = 200.0f;
    nev.magnitude = 6.0f;
    RON_CHECK(nuke_ring.push(nev));

    ron::render::ParticleSpawn nuke_spawns[16]{};
    const ron::u32 nuke_n = ron::bridge::SimBridge::translate_events_to_vfx(nuke_ring, nuke_spawns, 16u);
    RON_CHECK(nuke_n >= 4u);
    RON_CHECK_EQ(nuke_spawns[0].packed_meta & 0xFFu, static_cast<ron::u32>(ron::render::VFX_EFF_NUKE_MUSHROOM));

    js.shutdown();
    em.shutdown_all();
}

// -------------------------------------------------------------------------
// Test 8 (Q1): Same-tick slot reuse corpse/UnitDestroyed + selected_bits O(1)
// -------------------------------------------------------------------------
RON_TEST(Bridge_SlotReuseCorpseAndSelectionBitset) {
    ron::MemoryArena sim_arena;
    RON_CHECK(sim_arena.init(64u << 20, 64u << 20, "sim").is_ok());
    ron::MemoryArena bridge_arena;
    RON_CHECK(bridge_arena.init(16u << 20, 16u << 20, "bridge").is_ok());

    ron::SimWorld world;
    RON_CHECK(world.init(sim_arena, 0x5107'2026ULL).is_ok());
    ron::bridge::SimBridge bridge;
    RON_CHECK(bridge.init(bridge_arena).is_ok());

    ron::SpawnParams sp1{};
    sp1.archetype_id = 0u;
    sp1.player_id    = 0u;
    sp1.pos          = { ron::fx32::from_int(300), ron::fx32::zero(), ron::fx32::from_int(300) };
    sp1.radius       = ron::fx32::from_int(1);
    sp1.max_hp       = 100;
    auto r1 = world.entities().spawn(sp1);
    RON_CHECK(r1.is_ok());
    const ron::EntityHandle h1 = r1.value;

    ron::SpawnParams sp2{};
    sp2.archetype_id = 1u;
    sp2.player_id    = 0u;
    sp2.pos          = { ron::fx32::from_int(320), ron::fx32::zero(), ron::fx32::from_int(300) };
    sp2.radius       = ron::fx32::from_int(1);
    sp2.max_hp       = 100;
    auto r2 = world.entities().spawn(sp2);
    RON_CHECK(r2.is_ok());
    const ron::EntityHandle h2 = r2.value;

    ron::bridge::SelectionSet sel{};
    RON_CHECK(sel.add(h1));
    bridge.extract_and_publish(world.state(), &sel);
    RON_CHECK_EQ(bridge.front().entity_count, 2u);
    RON_CHECK_EQ(bridge.front().selected_count, 1u);
    for (ron::u32 i = 0u; i < bridge.front().entity_count; ++i) {
        const bool is_sel = (bridge.front().entities[i].flags() & ron::render::FLAG_SELECTED) != 0u;
        if (bridge.front().entity_handles[i] == h1) RON_CHECK(is_sel);
        if (bridge.front().entity_handles[i] == h2) RON_CHECK(!is_sel);
    }

    // Destroy h1 (gen g1) and immediately reuse slot s for h3 (gen g2) before extract
    RON_CHECK(world.entities().mark_for_destroy(h1));
    RON_CHECK_EQ(world.entities().sweep_pending_destroys(), 1u);

    ron::SpawnParams sp3{};
    sp3.archetype_id = 2u;
    sp3.player_id    = 1u;
    sp3.pos          = { ron::fx32::from_int(400), ron::fx32::zero(), ron::fx32::from_int(400) };
    sp3.radius       = ron::fx32::from_int(2);
    sp3.max_hp       = 150;
    auto r3 = world.entities().spawn(sp3);
    RON_CHECK(r3.is_ok());
    const ron::EntityHandle h3 = r3.value;
    RON_CHECK_EQ(h3.slot(), h1.slot());
    RON_CHECK_NE(h3.generation(), h1.generation());

    // Extract with stale h1 still in sel: must emit corpse + 1 UnitDestroyed for g1, NOT select g2
    bridge.extract_and_publish(world.state(), &sel);
    RON_CHECK_EQ(bridge.dying_corpse_count(), 1u);
    RON_CHECK_EQ(bridge.front().selected_count, 0u);

    ron::bridge::DyingCorpse corpses[4]{};
    RON_CHECK_EQ(bridge.copy_dying_corpses(corpses, 4u), 1u);
    RON_CHECK_EQ(corpses[0].archetype_id, 0u);
    RON_CHECK_EQ(corpses[0].player_id, 0u);
    RON_CHECK_EQ(corpses[0].instance.clip, 3u);
    RON_CHECK(std::fabs(corpses[0].instance.pos_curr[0] - 300.0f) < 1e-4f);

    ron::u32 destroyed_cnt = 0u;
    for (ron::u32 i = 0u; i < bridge.front().events.count; ++i) {
        if (bridge.front().events.events[i].type == ron::bridge::SimEventType::UnitDestroyed) {
            ++destroyed_cnt;
        }
    }
    RON_CHECK_EQ(destroyed_cnt, 1u);

    // Next extract must NOT double-emit UnitDestroyed for g1
    bridge.extract_and_publish(world.state(), &sel);
    ron::u32 destroyed_cnt_next = 0u;
    for (ron::u32 i = 0u; i < bridge.front().events.count; ++i) {
        if (bridge.front().events.events[i].type == ron::bridge::SimEventType::UnitDestroyed) {
            ++destroyed_cnt_next;
        }
    }
    RON_CHECK_EQ(destroyed_cnt_next, 0u);
    RON_CHECK_EQ(bridge.dying_corpse_count(), 1u);

    // Adding h3 (gen g2) selects ONLY h3 accurately
    RON_CHECK(sel.add(h3));
    bridge.extract_and_publish(world.state(), &sel);
    RON_CHECK_EQ(bridge.front().selected_count, 1u);
    for (ron::u32 i = 0u; i < bridge.front().entity_count; ++i) {
        const bool is_sel = (bridge.front().entities[i].flags() & ron::render::FLAG_SELECTED) != 0u;
        RON_CHECK_EQ(is_sel, bridge.front().entity_handles[i] == h3);
    }
}
