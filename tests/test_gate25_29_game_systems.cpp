#include "test_framework.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/replay_save.hpp"
#include "sim/sim_world.hpp"
#include "core/arena.hpp"
#include "core/job_system.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ron {

RON_TEST(Game_SfxMixer64VoicesAndClipLimit) {
    bridge::SfxMixer64 mixer;
    bridge::SimEventRing ring{};

    // Trigger 70 events (exceeds 64 voices -> tests clean round-robin voice stealing)
    for (u32 i = 0u; i < 70u; ++i) {
        bridge::SimEvent ev{};
        ev.tick      = i + 1u;
        ev.pos[0]    = 1000.0f + static_cast<float>(i % 10) * 5.0f;
        ev.pos[2]    = 1000.0f;
        ev.type      = (i % 2u == 0u) ? bridge::SimEventType::Explosion : bridge::SimEventType::WeaponFired;
        ev.magnitude = 1.0f;
        ring.push(ev);
    }

    const u32 triggered = mixer.consume_events(ring, 1000.0f, 1000.0f);
    RON_EXPECT_EQ(triggered, 70u);
    RON_EXPECT_EQ(mixer.active_voice_count(), bridge::SFX_MAX_VOICES);

    float stereo[512 * 2]{};
    mixer.mix_stereo_f32(stereo, 512u, 48000u);

    bool any_nonzero = false;
    bool all_in_range = true;
    for (u32 i = 0u; i < 512u * 2u; ++i) {
        if (std::fabs(stereo[i]) > 0.001f) any_nonzero = true;
        if (stereo[i] < -1.0f || stereo[i] > 1.0f) all_in_range = false;
    }
    RON_EXPECT_TRUE(any_nonzero);
    RON_EXPECT_TRUE(all_in_range);
}

RON_TEST(Game_HudSelectOrderAndFormat) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 2501ull).is_ok());
    bridge::SimBridge br;
    RON_CHECK(br.init(mem.match).is_ok());

    SpawnParams p0{};
    p0.player_id = 0u;
    p0.pos = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    auto h0 = world.entities().spawn(p0);
    RON_CHECK(h0.is_ok());

    br.extract_and_publish(world.state(), nullptr, world.compute_state_hash());

    bridge::RtsHudController hud;
    RON_EXPECT_TRUE(hud.select_at_world(br.front(), 1001.0f, 1000.0f, 10.0f, 0u, false));
    RON_EXPECT_EQ(hud.selection().count, 1u);

    const u32 sent = hud.issue_right_click_order(world, br.front(), 1200.0f, 1000.0f, 0u, false);
    RON_EXPECT_EQ(sent, 1u);

    world.step_tick(js);
    const u32 d0 = world.entities().resolve_dense(h0.value);
    RON_EXPECT_EQ(world.entities().current_order[d0], static_cast<u8>(OrderType::Move));

    char bar[256]{};
    hud.format_hud_status(br.front(), 0u, bar, sizeof(bar));
    RON_EXPECT_TRUE(std::strstr(bar, "DOMINION 2026") != nullptr);
    RON_EXPECT_TRUE(std::strstr(bar, "Ancient Age") != nullptr);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Game_AtomicSaveLoadRoundTripAndChecksum) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld worldA;
    RON_CHECK(worldA.init(mem.match, 2901ull).is_ok());
    RON_CHECK(building_place(
        worldA.state().buildings, worldA.entities(),
        worldA.state().players, worldA.state().techs, worldA.state().territory_owner,
        0u, BuildingType::CityCenter, { fx32::from_int(1200), fx32::from_int(1200) }, true).is_ok());
    for (u32 t = 0u; t < 25u; ++t) worldA.step_tick(js);

    const u64 hash_saved = worldA.compute_state_hash();
    const char* path = "test_quicksave_g29.dn26";
    RON_CHECK(bridge::save_match_atomic(worldA, path, mem.match).is_ok());

    SimWorld worldB;
    RON_CHECK(worldB.init(mem.match, 9999ull).is_ok());
    RON_CHECK(bridge::load_match_atomic(worldB, path, mem.match).is_ok());

    RON_EXPECT_EQ(worldB.compute_state_hash(), hash_saved);
    RON_EXPECT_EQ(worldB.state().buildings.active_count, 1u);
    RON_EXPECT_EQ(worldB.state().current_tick, 25u);

    std::remove(path);
    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Game_HeadlessSkirmishSoakDeterminismAndBisector) {
    EngineMemory memA, memB;
    RON_CHECK(memA.init_all(1).is_ok());
    RON_CHECK(memB.init_all(1).is_ok());
    JobSystem jsA, jsB;
    RON_CHECK(jsA.init(1, &memA).is_ok());
    RON_CHECK(jsB.init(1, &memB).is_ok());

    auto* replayA = memA.match.alloc<bridge::ReplayLog>(1u);
    auto* replayB = memB.match.alloc<bridge::ReplayLog>(1u);
    RON_CHECK(replayA != nullptr && replayB != nullptr);

    bridge::SkirmishSoakResult resA{};
    bridge::SkirmishSoakResult resB{};
    {
        test::ScopedNoHeapAlloc guard;
        auto rA = bridge::run_headless_skirmish_soak(memA.match, jsA, 2601ull, 4u, 220u, replayA);
        auto rB = bridge::run_headless_skirmish_soak(memB.match, jsB, 2601ull, 4u, 220u, replayB);
        RON_CHECK(rA.is_ok() && rB.is_ok());
        resA = rA.value;
        resB = rB.value;
    }

    RON_EXPECT_EQ(resA.ticks_simulated, 220u);
    RON_EXPECT_TRUE(resA.total_ai_commands >= 12u);
    RON_EXPECT_TRUE(resA.final_buildings >= 8u);
    RON_EXPECT_EQ(resA.final_hashes.full_state_hash, resB.final_hashes.full_state_hash);
    RON_EXPECT_TRUE(bridge::bisect_subsystem_divergence(resA.final_hashes, resB.final_hashes) == nullptr);
    RON_EXPECT_EQ(replayA->checkpoint_count, replayB->checkpoint_count);
    RON_EXPECT_TRUE(replayA->checkpoint_count >= 2u);

    // Verify bisector pinpoints a synthetic economy divergence
    bridge::SubsystemHashes tampered = resB.final_hashes;
    tampered.economy_hash ^= 1ull;
    const char* div = bridge::bisect_subsystem_divergence(resA.final_hashes, tampered);
    RON_CHECK(div != nullptr);
    RON_EXPECT_EQ(std::strcmp(div, "economy"), 0);

    jsA.shutdown();
    jsB.shutdown();
    memA.shutdown_all();
    memB.shutdown_all();
}

} // namespace ron
