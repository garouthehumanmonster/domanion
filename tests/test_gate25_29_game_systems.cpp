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

RON_TEST(Game_PhaseA_CombatEventsAndProjectileTracers) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 3101ull).is_ok());
    bridge::SimBridge br;
    RON_CHECK(br.init(mem.match).is_ok());

    SpawnParams sp0{};
    sp0.player_id    = 0u;
    sp0.archetype_id = 2u; // MBT
    sp0.domain       = MovementDomain::Land_Heavy;
    sp0.pos          = Vec3fx::from_xz({ fx32::from_int(1200), fx32::from_int(1200) }, fx32::zero());
    sp0.radius       = fx32::from_int(2);
    sp0.max_hp       = 450;
    auto h0 = world.entities().spawn(sp0);
    RON_CHECK(h0.is_ok());

    SpawnParams sp1{};
    sp1.player_id    = 1u;
    sp1.archetype_id = 0u; // Infantry within firing range
    sp1.domain       = MovementDomain::Land_Infantry;
    sp1.pos          = Vec3fx::from_xz({ fx32::from_int(1224), fx32::from_int(1200) }, fx32::zero());
    sp1.radius       = fx32::one();
    sp1.max_hp       = 100;
    auto h1 = world.entities().spawn(sp1);
    RON_CHECK(h1.is_ok());

    world.spatial_grid().build(world.entities());

    CombatTickStats cstats{};
    step_unit_weapons_tick(world.state().projectiles, world.entities(), world.spatial_grid(), cstats);
    RON_EXPECT_TRUE(cstats.shots_fired >= 1u);
    RON_EXPECT_TRUE(cstats.event_count >= 1u);
    RON_EXPECT_EQ(cstats.events[0].kind, 0u);

    // Extract into RenderSnapshot and verify projectile mirroring + tracer emission
    br.extract_and_publish(world.state(), nullptr, world.compute_state_hash());
    RON_EXPECT_TRUE(br.front().projectile_count >= 1u);

    render::ParticleSpawn tracers[32]{};
    const u32 tn = bridge::SimBridge::emit_projectile_tracers(br.front(), tracers, 32u);
    RON_EXPECT_EQ(tn, br.front().projectile_count);
    RON_EXPECT_TRUE(tracers[0].pos[0] >= 1190.0f && tracers[0].pos[0] <= 1235.0f);
    RON_EXPECT_TRUE(tracers[0].lifetime > 0.0f);

    // Advance projectiles to verify impact/explosion event emission
    bool saw_impact_or_explosion = false;
    for (int t = 0; t < 20; ++t) {
        CombatTickStats pstats{};
        step_projectiles_tick(world.state().projectiles, world.entities(), world.spatial_grid(), pstats);
        for (u32 ei = 0u; ei < pstats.event_count; ++ei) {
            if (pstats.events[ei].kind == 1u || pstats.events[ei].kind == 2u) {
                saw_impact_or_explosion = true;
            }
        }
        if (saw_impact_or_explosion) break;
    }
    RON_EXPECT_TRUE(saw_impact_or_explosion);

    js.shutdown();
    mem.shutdown_all();
}


RON_TEST(Game_PhaseB_ControlGroupsCommandCardAndBuildMode) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 3201ull).is_ok());
    bridge::SimBridge br;
    RON_CHECK(br.init(mem.match).is_ok());

    SpawnParams sp0{};
    sp0.player_id = 0u;
    sp0.pos = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    auto h0 = world.entities().spawn(sp0);
    SpawnParams sp1{};
    sp1.player_id = 0u;
    sp1.pos = Vec3fx::from_xz({ fx32::from_int(1020), fx32::from_int(1000) }, fx32::zero());
    auto h1 = world.entities().spawn(sp1);
    RON_CHECK(h0.is_ok() && h1.is_ok());

    br.extract_and_publish(world.state(), nullptr, world.compute_state_hash());

    bridge::RtsHudController hud;
    RON_EXPECT_EQ(hud.box_select(br.front(), 990.0f, 990.0f, 1030.0f, 1010.0f, 0u), 2u);
    hud.assign_control_group(1u);

    float cx = 0.0f, cz = 0.0f;
    RON_EXPECT_TRUE(hud.control_group_centroid(1u, br.front(), cx, cz));
    RON_EXPECT_TRUE(std::fabs(cx - 1010.0f) < 0.5f && std::fabs(cz - 1000.0f) < 0.5f);

    // Destroy one unit and verify control group recall prunes dead handles cleanly
    world.entities().mark_for_destroy(h1.value); world.entities().sweep_pending_destroys();
    br.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
    hud.selection().clear();
    RON_EXPECT_EQ(hud.recall_control_group(1u, br.front()), 1u);
    RON_EXPECT_TRUE(hud.selection().contains(h0.value));

    // Verify build mode & 3x4 command card slot descriptors
    hud.start_build_mode(BuildingType::Barracks);
    RON_EXPECT_TRUE(hud.has_pending_build());
    bridge::CommandCardSlot slots[bridge::HUD_COMMAND_CARD_SLOTS]{};
    hud.build_command_card(br.front(), 0u, slots);
    RON_EXPECT_TRUE(slots[4].active);  // Barracks active
    RON_EXPECT_TRUE(slots[11].enabled); // Citizen enabled (Food >= 50 & pop headroom)
    RON_EXPECT_EQ(hud.issue_stop_order(world, 0u), 1u);

    hud.cancel_all_modes();
    RON_EXPECT_TRUE(!hud.has_pending_build());

    js.shutdown();
    mem.shutdown_all();
}


RON_TEST(Game_PhaseC_ResourceNodesCitizenAndGarrison) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 3301ull).is_ok());
    bridge::SimBridge br;
    RON_CHECK(br.init(mem.match).is_ok());

    // Place a completed CityCenter for player 0
    const Vec2fx cap_pos = { fx32::from_int(1200), fx32::from_int(1200) };
    RON_CHECK(building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        0u, BuildingType::CityCenter, cap_pos, true).is_ok());

    // Populate deterministic map resource nodes
    const Vec2fx caps[2] = { cap_pos, { fx32::from_int(2800), fx32::from_int(2800) } };
    resource_nodes_populate(world.state().resource_nodes, 3301ull, caps, 2u);
    RON_EXPECT_TRUE(world.state().resource_nodes.active_count >= 16u);

    // Find a Timber node and an Ancient Ruins node
    u32 timber_idx = MAX_RESOURCE_NODES;
    u32 ruins_idx  = MAX_RESOURCE_NODES;
    for (u32 i = 0u; i < world.state().resource_nodes.active_count; ++i) {
        const auto k = static_cast<ResourceNodeKind>(world.state().resource_nodes.kind[i]);
        if (k == ResourceNodeKind::TimberForest && timber_idx == MAX_RESOURCE_NODES) timber_idx = i;
        if (k == ResourceNodeKind::AncientRuins && ruins_idx  == MAX_RESOURCE_NODES) ruins_idx  = i;
    }
    RON_CHECK(timber_idx < world.state().resource_nodes.active_count);
    RON_CHECK(ruins_idx  < world.state().resource_nodes.active_count);

    // Spawn a Citizen right next to the Timber node and an Infantry next to the Ruins node
    SpawnParams sp_cit{};
    sp_cit.player_id    = 0u;
    sp_cit.archetype_id = ARCHETYPE_CITIZEN;
    sp_cit.domain       = MovementDomain::Land_Infantry;
    sp_cit.pos          = Vec3fx::from_xz(world.state().resource_nodes.pos_xz[timber_idx], fx32::zero());
    sp_cit.radius       = fx32::one();
    sp_cit.max_hp       = 60;
    auto h_cit = world.entities().spawn(sp_cit);
    RON_CHECK(h_cit.is_ok());

    SpawnParams sp_inf{};
    sp_inf.player_id    = 0u;
    sp_inf.archetype_id = 0u;
    sp_inf.domain       = MovementDomain::Land_Infantry;
    sp_inf.pos          = Vec3fx::from_xz(world.state().resource_nodes.pos_xz[ruins_idx], fx32::zero());
    sp_inf.radius       = fx32::one();
    sp_inf.max_hp       = 100;
    auto h_inf = world.entities().spawn(sp_inf);
    RON_CHECK(h_inf.is_ok());

    const i64 timber_before = world.state().players[0].stockpile.milli[static_cast<u32>(ResourceType::Timber)];
    const i64 know_before   = world.state().players[0].stockpile.milli[static_cast<u32>(ResourceType::Knowledge)];
    const i64 wealth_before = world.state().players[0].stockpile.milli[static_cast<u32>(ResourceType::Wealth)];

    const u32 claimed = step_resource_nodes_tick(
        world.state().resource_nodes, world.entities(), world.state().players);
    RON_EXPECT_EQ(claimed, 1u);
    RON_EXPECT_TRUE(world.state().players[0].stockpile.milli[static_cast<u32>(ResourceType::Timber)] > timber_before);
    RON_EXPECT_EQ(world.state().players[0].stockpile.milli[static_cast<u32>(ResourceType::Knowledge)], know_before + 150LL * ECON_MILLI_UNIT);
    RON_EXPECT_EQ(world.state().players[0].stockpile.milli[static_cast<u32>(ResourceType::Wealth)],    wealth_before + 150LL * ECON_MILLI_UNIT);
    RON_EXPECT_EQ(world.state().resource_nodes.claimed[ruins_idx], 1u);

    // Train a Citizen via HUD controller at CityCenter
    bridge::RtsHudController hud;
    RON_CHECK(hud.issue_train(world, 0u, ARCHETYPE_CITIZEN).is_ok());

    // Garrison the Citizen into CityCenter, verify RenderSnapshot mirrors buildings & nodes, then ungarrison
    hud.selection().clear();
    hud.selection().add(h_cit.value);
    const u32 gar_in = hud.issue_toggle_garrison(world, 0u);
    RON_EXPECT_EQ(gar_in, 1u);
    RON_EXPECT_EQ(world.state().buildings.garrison_count[0], 1u);

    br.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());
    RON_EXPECT_EQ(br.front().resource_node_count, world.state().resource_nodes.active_count);
    RON_EXPECT_EQ(br.front().building_count, 1u);
    RON_EXPECT_EQ(br.front().buildings[0].garrison_count, 1u);

    const u32 gar_out = hud.issue_toggle_garrison(world, 0u);
    RON_EXPECT_EQ(gar_out, 1u);
    RON_EXPECT_EQ(world.state().buildings.garrison_count[0], 0u);

    js.shutdown();
    mem.shutdown_all();
}

} // namespace ron
