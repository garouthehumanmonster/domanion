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

    // Verify military context command card + stop order while infantry is selected
    RON_EXPECT_EQ(hud.issue_stop_order(world, 0u), 1u);
    bridge::CommandCardSlot slots[bridge::HUD_COMMAND_CARD_SLOTS]{};
    hud.build_command_card(br.front(), 0u, slots);
    RON_EXPECT_EQ(static_cast<u32>(slots[0].action), static_cast<u32>(bridge::CommandCardAction::StanceAggressive));

    // Clear selection for No-Selection fallback card & verify build mode active highlight
    hud.selection().clear();
    hud.start_build_mode(BuildingType::Barracks);
    RON_EXPECT_TRUE(hud.has_pending_build());
    hud.build_command_card(br.front(), 0u, slots);
    RON_EXPECT_TRUE(slots[4].active);  // Barracks active
    RON_EXPECT_TRUE(slots[8].enabled); // Citizen enabled (Food >= 50 & pop headroom)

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

    // Verify owner() bit-packing: enemy unit (player 1) cannot be selected by player 0, and right-click issues AttackTarget
    SpawnParams sp_enemy{};
    sp_enemy.player_id    = 1u;
    sp_enemy.archetype_id = 0u;
    sp_enemy.domain       = MovementDomain::Land_Infantry;
    sp_enemy.pos          = Vec3fx::from_xz({ fx32::from_int(1260), fx32::from_int(1200) }, fx32::zero());
    sp_enemy.radius       = fx32::one();
    sp_enemy.max_hp       = 100;
    auto h_enemy = world.entities().spawn(sp_enemy);
    RON_CHECK(h_enemy.is_ok());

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

    // Enemy must NOT be selectable by player 0
    RON_EXPECT_TRUE(!hud.select_at_world(br.front(), 1260.0f, 1200.0f, 10.0f, 0u, false));
    RON_EXPECT_EQ(hud.box_select(br.front(), 1250.0f, 1190.0f, 1270.0f, 1210.0f, 0u), 0u);

    // Friendly infantry right-clicking enemy position must issue AttackTarget
    RON_EXPECT_TRUE(hud.select_at_world(
        br.front(),
        bridge::fx32_to_f32(world.state().resource_nodes.pos_xz[ruins_idx].x),
        bridge::fx32_to_f32(world.state().resource_nodes.pos_xz[ruins_idx].z),
        10.0f, 0u, false));
    RON_EXPECT_EQ(hud.issue_right_click_order(world, br.front(), 1260.0f, 1200.0f, 0u, false), 1u);
    world.step_tick(js);
    const u32 d_inf = world.entities().resolve_dense(h_inf.value);
    RON_EXPECT_EQ(world.entities().current_order[d_inf], static_cast<u8>(OrderType::AttackTarget));

    hud.selection().clear();
    const u32 gar_out = hud.issue_toggle_garrison(world, 0u);
    RON_EXPECT_EQ(gar_out, 1u);
    RON_EXPECT_EQ(world.state().buildings.garrison_count[0], 0u);

    js.shutdown();
    mem.shutdown_all();
}


RON_TEST(Game_Step1_FormationSeparationCityCaptureAndGarrisonFire) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 3401ull).is_ok());
    bridge::SimBridge br;
    RON_CHECK(br.init(mem.match).is_ok());

    // Place P0 Barracks and P1 CityCenter
    RON_CHECK(building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        0u, BuildingType::Barracks, { fx32::from_int(1000), fx32::from_int(1000) }, true).is_ok());
    RON_CHECK(building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        1u, BuildingType::CityCenter, { fx32::from_int(1300), fx32::from_int(1000) }, true).is_ok());

    // Spawn 4 P0 Infantry at the exact same spot to test box_select exclusion, grid formation, and separation
    EntityHandle inf[4]{};
    for (int i = 0; i < 4; ++i) {
        SpawnParams sp{};
        sp.player_id    = 0u;
        sp.archetype_id = 0u;
        sp.domain       = MovementDomain::Land_Infantry;
        sp.pos          = Vec3fx::from_xz({ fx32::from_int(1030), fx32::from_int(1000) }, fx32::zero());
        sp.move_speed   = fx32::from_int(8);
        sp.radius       = fx32::one();
        sp.max_hp       = 100;
        auto h = world.entities().spawn(sp);
        RON_CHECK(h.is_ok());
        inf[i] = h.value;
    }

    world.spatial_grid().build(world.entities());
    br.extract_and_publish(world.state(), nullptr, world.compute_state_hash());

    // 1. Box-select over both Barracks and 4 Infantry must select ONLY the 4 mobile units
    bridge::RtsHudController hud;
    RON_EXPECT_EQ(hud.box_select(br.front(), 980.0f, 980.0f, 1050.0f, 1020.0f, 0u), 4u);

    // 2. Right-click Move assigns distinct grid formation slots
    RON_EXPECT_EQ(hud.issue_right_click_order(world, br.front(), 1100.0f, 1000.0f, 0u, false), 4u);
    world.step_tick(js);
    const u32 d0 = world.entities().resolve_dense(inf[0]);
    const u32 d1 = world.entities().resolve_dense(inf[1]);
    RON_EXPECT_TRUE(world.entities().target_pos_xz[d0].x.raw != world.entities().target_pos_xz[d1].x.raw ||
                    world.entities().target_pos_xz[d0].z.raw != world.entities().target_pos_xz[d1].z.raw);

    // 3. Unit separation pushes overlapping units apart
    step_unit_separation_tick(world.entities(), world.spatial_grid(), world.state().buildings);
    RON_EXPECT_TRUE(world.entities().curr_pos[d0].x.raw != world.entities().curr_pos[d1].x.raw ||
                    world.entities().curr_pos[d0].z.raw != world.entities().curr_pos[d1].z.raw);

    // 4. Selecting P0 Barracks and right-clicking sets its rally point
    hud.selection().clear();
    hud.selection().add(world.state().buildings.mirror_entity[0]);
    RON_EXPECT_EQ(hud.issue_right_click_order(world, br.front(), 1080.0f, 1060.0f, 0u, false), 1u);
    RON_EXPECT_EQ(world.state().buildings.rally_point_xz[0].x.raw >> 16, 1080);

    // 5. Garrison defensive fire + Rise of Nations City Capture
    // Move one P0 infantry within 20 m of P1 CityCenter (index 1)
    world.entities().curr_pos[d0] = Vec3fx::from_xz({ fx32::from_int(1285), fx32::from_int(1000) }, fx32::zero());
    world.spatial_grid().build(world.entities());
    CombatTickStats cstats{};
    // First, at full HP, P1 CityCenter fires defensive volley at P0 infantry
    (void)step_city_capture_and_garrison_tick(
        world.state().buildings, world.entities(), world.state().projectiles,
        world.spatial_grid(), 20u, cstats);
    RON_EXPECT_TRUE(cstats.shots_fired >= 1u);

    // Next, weaken P1 CityCenter to 15% HP -> P0 infantry captures it!
    world.state().buildings.hp[1] = world.state().buildings.max_hp[1] / 10;
    const CityCaptureResult cap = step_city_capture_and_garrison_tick(
        world.state().buildings, world.entities(), world.state().projectiles,
        world.spatial_grid(), 21u, cstats);
    RON_EXPECT_EQ(cap.captured_count, 1u);
    RON_EXPECT_EQ(cap.last_new_owner, 0u);
    RON_EXPECT_EQ(world.state().buildings.player_id[1], 0u);
    RON_EXPECT_EQ(world.state().buildings.territory_dirty, 1u);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Game_Steps2to4_TechTreeAndCitizenAutoGather) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1u).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1u, &mem).is_ok());
    SimWorld world;
    RON_CHECK(world.init(mem.match, 2026999ull).is_ok());
    bridge::SimBridge br;
    RON_CHECK(br.init(mem.match).is_ok());

    // Give P0 plenty of resources to research Military I via HUD controller
    world.state().players[0].stockpile = ResourceBundle::from_units(2000, 2000, 2000, 2000, 2000, 2000);
    bridge::RtsHudController hud;
    RON_CHECK(hud.issue_research_tech(world, 0u, TechBit::Military1).is_ok());
    world.step_tick(js);
    br.extract_and_publish(world.state(), nullptr, world.compute_state_hash());
    RON_EXPECT_TRUE((br.front().player_tech_mask[0] & (1ull << TechBit::Military1)) != 0ull);

    // Populate a Timber node within 80 m of an idle Citizen and verify auto-gather dispatches it
    Vec2fx caps[2] = {
        { fx32::from_int(1000), fx32::from_int(1000) },
        { fx32::from_int(2500), fx32::from_int(2500) }
    };
    resource_nodes_populate(world.state().resource_nodes, 42ull, caps, 2u);
    // Guarantee node 0 is an active Timber node at (1050, 1000)
    world.state().resource_nodes.pos_xz[0]           = { fx32::from_int(1050), fx32::from_int(1000) };
    world.state().resource_nodes.kind[0]             = 0u;
    world.state().resource_nodes.amount_remaining[0] = 500u;

    SpawnParams sp{};
    sp.player_id    = 0u;
    sp.archetype_id = ARCHETYPE_CITIZEN;
    sp.domain       = MovementDomain::Land_Infantry;
    sp.pos          = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    sp.move_speed   = fx32::from_int(8);
    sp.radius       = fx32::one();
    sp.max_hp       = 60;
    auto ch = world.entities().spawn(sp);
    RON_CHECK(ch.is_ok());
    const u32 cd = world.entities().resolve_dense(ch.value);
    RON_EXPECT_EQ(world.entities().current_order[cd], 0u);

    const u32 dispatched = step_citizen_auto_gather_tick(world.entities(), world.state().resource_nodes);
    RON_EXPECT_TRUE(dispatched >= 1u);
    RON_EXPECT_EQ(world.entities().current_order[cd], 1u);
    RON_EXPECT_EQ(world.entities().target_pos_xz[cd].x.raw >> 16, 1050);

    js.shutdown();
    mem.shutdown_all();
}

} // namespace ron

RON_TEST(Game_Step2_BorderAttritionAndSupplyWagonLogistics) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 202602ull).is_ok());
    econ_init_player(world.state().players[0], true);
    econ_init_player(world.state().players[1], true);

    // Paint P0 territory centered at (1000, 1000), radius 200 m
    TerritoryAnchor anc{ Vec2fx{ fx32::from_int(1000), fx32::from_int(1000) }, fx32::from_int(200), 1u, {} };
    territory_rasterize_fixed(&anc, 1u, nullptr, world.state().territory_owner, world.state().players);
    world.state().players[0].attrition_level = 6u;

    // Spawn P1 infantry inside P0 hostile border -> takes 6 HP attrition when unescorted
    SpawnParams sp_inf{};
    sp_inf.player_id = 1u;
    sp_inf.archetype_id = 0u;
    sp_inf.pos = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    sp_inf.max_hp = 100;
    auto h_inf = world.entities().spawn(sp_inf);
    RON_CHECK(h_inf.is_ok());

    const u32 drained_unescorted = apply_hostile_territory_attrition(
        world.entities(), world.state().territory_owner, world.state().players);
    RON_EXPECT_EQ(drained_unescorted, 6u);
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_inf.value)], 94);

    // Spawn friendly P1 Supply Wagon 30 m away (within 48 m aura) -> negates attrition & heals +4 HP
    SpawnParams sp_sup{};
    sp_sup.player_id = 1u;
    sp_sup.archetype_id = ARCHETYPE_SUPPLY_WAGON;
    sp_sup.pos = Vec3fx::from_xz({ fx32::from_int(1030), fx32::from_int(1000) }, fx32::zero());
    sp_sup.max_hp = 180;
    auto h_sup = world.entities().spawn(sp_sup);
    RON_CHECK(h_sup.is_ok());

    const u32 drained_escorted = apply_hostile_territory_attrition(
        world.entities(), world.state().territory_owner, world.state().players);
    RON_EXPECT_EQ(drained_escorted, 0u);
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_inf.value)], 94);
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_sup.value)], 180);

    const u32 healed = step_supply_wagon_resupply_tick(world.entities());
    RON_EXPECT_EQ(healed, 4u);
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_inf.value)], 98);

    // Move Supply Wagon out of 48 m range -> attrition resumes
    const u32 wd = world.entities().resolve_dense(h_sup.value);
    world.entities().curr_pos[wd] = Vec3fx::from_xz({ fx32::from_int(1080), fx32::from_int(1000) }, fx32::zero());
    const u32 drained_far = apply_hostile_territory_attrition(
        world.entities(), world.state().territory_owner, world.state().players);
    RON_EXPECT_EQ(drained_far, 6u);
    RON_EXPECT_EQ(world.entities().hp[world.entities().resolve_dense(h_inf.value)], 92);

    mem.shutdown_all();
}

RON_TEST(Game_Step3_TradeCaravansAndCommerceCap) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 202603ull).is_ok());
    econ_init_player(world.state().players[0], true);
    world.state().players[0].stockpile = ResourceBundle::from_units(500, 500, 200, 0, 200, 100);

    // Place City Center + Market for P0
    RON_CHECK(building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        0u, BuildingType::CityCenter, { fx32::from_int(1000), fx32::from_int(1000) }, true).is_ok());
    RON_CHECK(building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        0u, BuildingType::Market, { fx32::from_int(1120), fx32::from_int(1000) }, true).is_ok());

    // Building step raises Commerce Cap from 150 to 175 via completed Market
    (void)buildings_step_tick(world.state().buildings, world.entities(),
                              world.state().players, world.state().techs,
                              world.state().territory_owner, nullptr);
    RON_EXPECT_TRUE(world.state().players[0].commerce_cap_per_min.milli[4] >= 175LL * ECON_MILLI_UNIT);

    // First caravan tick spawns 1 autonomous Trade Caravan at the Market heading to City Center
    const CaravanTickResult r1 = step_trade_caravans_tick(
        world.entities(), world.state().buildings, world.state().players, world.state().techs);
    RON_EXPECT_EQ(r1.spawned, 1u);

    // Move Caravan to City Center and tick -> triggers trade delivery (+35 Wealth, +15 Food)
    u32 cd = INVALID_DENSE_IDX;
    for (u32 d = 0u; d < world.entities().active_count; ++d) {
        if (world.entities().archetype_id[d] == ARCHETYPE_CARAVAN) { cd = d; break; }
    }
    RON_CHECK(cd != INVALID_DENSE_IDX);
    const i64 wealth_before = world.state().players[0].stockpile.milli[4];
    world.entities().curr_pos[cd] = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    const CaravanTickResult r2 = step_trade_caravans_tick(
        world.entities(), world.state().buildings, world.state().players, world.state().techs);
    RON_EXPECT_EQ(r2.deliveries, 1u);
    RON_EXPECT_EQ(r2.wealth_earned, 35u);
    RON_EXPECT_EQ(world.state().players[0].stockpile.milli[4], wealth_before + 35LL * ECON_MILLI_UNIT);

    mem.shutdown_all();
}

RON_TEST(Game_RoN_SixCombatStances) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1u).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1u, &mem).is_ok());
    SimWorld world;
    RON_CHECK(world.init(mem.match, 202610ull).is_ok());
    econ_init_player(world.state().players[0], true);
    econ_init_player(world.state().players[1], true);

    // P0 Shooter Infantry at (1000, 1000)
    SpawnParams sp_sh{};
    sp_sh.player_id    = 0u;
    sp_sh.archetype_id = 0u;
    sp_sh.domain       = MovementDomain::Land_Infantry;
    sp_sh.pos          = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    sp_sh.move_speed   = fx32::from_int(8);
    sp_sh.radius       = fx32::one();
    sp_sh.max_hp       = 100;
    auto h_sh = world.entities().spawn(sp_sh);
    RON_CHECK(h_sh.is_ok());

    // P1 Infantry (closer: 20 m), P1 Citizen (30 m), P1 Building (35 m)
    SpawnParams sp_e = sp_sh;
    sp_e.player_id = 1u;
    sp_e.pos = Vec3fx::from_xz({ fx32::from_int(1020), fx32::from_int(1000) }, fx32::zero());
    auto h_einf = world.entities().spawn(sp_e);
    RON_CHECK(h_einf.is_ok());

    SpawnParams sp_ecit = sp_e;
    sp_ecit.archetype_id = ARCHETYPE_CITIZEN;
    sp_ecit.pos = Vec3fx::from_xz({ fx32::from_int(1030), fx32::from_int(1000) }, fx32::zero());
    auto h_ecit = world.entities().spawn(sp_ecit);
    RON_CHECK(h_ecit.is_ok());

    SpawnParams sp_ebld = sp_e;
    sp_ebld.archetype_id = 107u; // Barracks
    sp_ebld.domain = MovementDomain::Static_Building;
    sp_ebld.pos = Vec3fx::from_xz({ fx32::from_int(1035), fx32::from_int(1000) }, fx32::zero());
    sp_ebld.max_hp = 1000;
    auto h_ebld = world.entities().spawn(sp_ebld);
    RON_CHECK(h_ebld.is_ok());

    // Put P1 dummy targets on HoldFire so they do not fire back during P0 stance assertions
    world.entities().stance[world.entities().resolve_dense(h_einf.value)] = static_cast<u8>(StanceType::HoldFire);
    world.entities().stance[world.entities().resolve_dense(h_ecit.value)] = static_cast<u8>(StanceType::HoldFire);

    world.spatial_grid().build(world.entities());
    bridge::RtsHudController hud;
    hud.selection().add(h_sh.value);
    const u32 sd = world.entities().resolve_dense(h_sh.value);

    // 1. HoldFire suppresses all firing
    RON_EXPECT_EQ(hud.issue_set_stance(world, 0u, StanceType::HoldFire), 1u);
    world.step_tick(js);
    RON_EXPECT_EQ(world.entities().stance[sd], static_cast<u8>(StanceType::HoldFire));
    CombatTickStats st_hf{};
    step_unit_weapons_tick(world.state().projectiles, world.entities(), world.spatial_grid(), st_hf);
    RON_EXPECT_EQ(st_hf.shots_fired, 0u);

    // 2. Raid prioritizes P1 Citizen over closer P1 Infantry
    world.entities().weapon_cooldown_ticks[sd] = 0u;
    RON_EXPECT_EQ(hud.issue_set_stance(world, 0u, StanceType::Raid), 1u);
    world.step_tick(js);
    world.state().projectiles.init();
    CombatTickStats st_raid{};
    step_unit_weapons_tick(world.state().projectiles, world.entities(), world.spatial_grid(), st_raid);
    RON_EXPECT_TRUE(st_raid.shots_fired >= 1u);
    bool hit_cit = false;
    for (u32 i = 0u; i < world.state().projectiles.active_count; ++i) {
        if (world.state().projectiles.owner[i] == h_sh.value &&
            world.state().projectiles.target[i] == h_ecit.value) {
            hit_cit = true;
        }
    }
    RON_EXPECT_TRUE(hit_cit);

    // 3. Raze prioritizes P1 Building over closer P1 Infantry/Citizen
    world.entities().weapon_cooldown_ticks[sd] = 0u;
    RON_EXPECT_EQ(hud.issue_set_stance(world, 0u, StanceType::Raze), 1u);
    world.step_tick(js);
    world.state().projectiles.init();
    CombatTickStats st_raze{};
    step_unit_weapons_tick(world.state().projectiles, world.entities(), world.spatial_grid(), st_raze);
    bool hit_bld = false;
    for (u32 i = 0u; i < world.state().projectiles.active_count; ++i) {
        if (world.state().projectiles.owner[i] == h_sh.value &&
            world.state().projectiles.target[i] == h_ebld.value) {
            hit_bld = true;
        }
    }
    RON_EXPECT_TRUE(hit_bld);

    // 4. HoldGround roots unit in place (does not chase AttackTarget)
    RON_EXPECT_EQ(hud.issue_set_stance(world, 0u, StanceType::HoldGround), 1u);
    world.step_tick(js);
    world.entities().current_order[sd] = static_cast<u8>(OrderType::AttackTarget);
    world.entities().target_entity[sd] = h_einf.value;
    const i32 x_before = world.entities().curr_pos[sd].x.raw;
    world.step_tick(js);
    RON_EXPECT_EQ(world.entities().curr_pos[sd].x.raw, x_before);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Game_RoN_GeneralAuraCraftAndForcedMarch) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1u).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1u, &mem).is_ok());
    SimWorld world;
    RON_CHECK(world.init(mem.match, 202611ull).is_ok());
    econ_init_player(world.state().players[0], true);
    world.state().players[0].stockpile = ResourceBundle::from_units(1000, 1000, 500, 0, 1000, 500);

    // Place P0 CityCenter and verify training ARCHETYPE_GENERAL via HUD controller
    RON_CHECK(building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        0u, BuildingType::CityCenter, { fx32::from_int(1000), fx32::from_int(1000) }, true).is_ok());

    bridge::RtsHudController hud;
    RON_CHECK(hud.issue_train(world, 0u, ARCHETYPE_GENERAL).is_ok());
    for (int t = 0; t < 65; ++t) world.step_tick(js);

    // Locate newly trained General
    u32 gen_d = INVALID_DENSE_IDX;
    for (u32 d = 0u; d < world.entities().active_count; ++d) {
        if (world.entities().archetype_id[d] == ARCHETYPE_GENERAL) { gen_d = d; break; }
    }
    RON_CHECK(gen_d != INVALID_DENSE_IDX);
    RON_EXPECT_EQ(world.entities().capacitor_energy[gen_d], GENERAL_MAX_CRAFT);

    // Spawn damaged friendly Infantry 25 m away (inside 38 m golden command aura)
    SpawnParams sp{};
    sp.player_id    = 0u;
    sp.archetype_id = 0u;
    sp.domain       = MovementDomain::Land_Infantry;
    sp.pos          = Vec3fx::from_xz({ world.entities().curr_pos[gen_d].x + fx32::from_int(25),
                                        world.entities().curr_pos[gen_d].z }, fx32::zero());
    sp.move_speed   = fx32::from_int(8);
    sp.radius       = fx32::one();
    sp.max_hp       = 100;
    auto h_inf = world.entities().spawn(sp);
    RON_CHECK(h_inf.is_ok());
    const u32 inf_d = world.entities().resolve_dense(h_inf.value);
    world.entities().hp[inf_d] = 80;

    RON_EXPECT_TRUE(is_unit_in_general_aura(world.entities(), inf_d));

    // Activate Forced March -> spends 40 Craft (100 -> 60), sets ForcedMarch flag & timer
    RON_CHECK(hud.issue_forced_march(world, 0u).is_ok());
    world.step_tick(js);
    RON_EXPECT_EQ(world.entities().capacitor_energy[gen_d], GENERAL_MAX_CRAFT - GENERAL_FORCED_MARCH_COST);
    RON_EXPECT_TRUE(world.state().players[0].forced_march_ticks > 0u);
    RON_EXPECT_TRUE((world.entities().flags[inf_d] & EntityFlags::ForcedMarch) != 0u);

    // 1 Hz General Craft regen (+5/s) and aura vigor (+2 HP/s)
    const u32 healed = step_general_craft_and_aura_tick(world.entities());
    RON_EXPECT_TRUE(healed >= 1u);
    RON_EXPECT_EQ(world.entities().capacitor_energy[gen_d], GENERAL_MAX_CRAFT - GENERAL_FORCED_MARCH_COST + 5);
    RON_EXPECT_EQ(world.entities().hp[inf_d], 82);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Game_RoN_GuardVipAndMarketExchange) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1u).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1u, &mem).is_ok());
    SimWorld world;
    RON_CHECK(world.init(mem.match, 202612ull).is_ok());
    econ_init_player(world.state().players[0], true);
    world.state().players[0].stockpile = ResourceBundle::from_units(500, 500, 500, 0, 500, 100);

    // 1. Live Market Commodity Exchange: Buy 100 Food @ 100 Wealth -> price rises to 110; Sell 100 Food -> price drops to 100
    bridge::RtsHudController hud;
    const i64 fd0 = world.state().players[0].stockpile.whole_units(ResourceType::Food);
    const i64 wl0 = world.state().players[0].stockpile.whole_units(ResourceType::Wealth);
    RON_CHECK(hud.issue_market_trade(world, 0u, ResourceType::Food, true).is_ok());
    world.step_tick(js);
    RON_EXPECT_EQ(world.state().players[0].market_price[0], 110);
    RON_EXPECT_TRUE(world.state().players[0].stockpile.whole_units(ResourceType::Food) >= fd0 + 100);
    RON_EXPECT_TRUE(world.state().players[0].stockpile.whole_units(ResourceType::Wealth) <= wl0 - 95);

    RON_CHECK(hud.issue_market_trade(world, 0u, ResourceType::Food, false).is_ok());
    world.step_tick(js);
    RON_EXPECT_EQ(world.state().players[0].market_price[0], 100);

    // 2. Guard VIP: Selected Infantry guards friendly General 40 m away and closes within 14 m escort distance
    SpawnParams sp_g{};
    sp_g.player_id    = 0u;
    sp_g.archetype_id = ARCHETYPE_GENERAL;
    sp_g.domain       = MovementDomain::Land_Infantry;
    sp_g.pos          = Vec3fx::from_xz({ fx32::from_int(1100), fx32::from_int(1000) }, fx32::zero());
    sp_g.move_speed   = fx32::from_int(10);
    sp_g.radius       = fx32::one();
    sp_g.max_hp       = 220;
    auto h_gen = world.entities().spawn(sp_g);
    RON_CHECK(h_gen.is_ok());

    SpawnParams sp_esc = sp_g;
    sp_esc.archetype_id = 0u;
    sp_esc.pos = Vec3fx::from_xz({ fx32::from_int(1050), fx32::from_int(1000) }, fx32::zero());
    sp_esc.move_speed = fx32::from_int(10);
    sp_esc.max_hp = 100;
    auto h_esc = world.entities().spawn(sp_esc);
    RON_CHECK(h_esc.is_ok());

    hud.selection().clear();
    hud.selection().add(h_esc.value);
    RON_EXPECT_EQ(hud.issue_guard_vip(world, 0u), 1u);
    for (int t = 0; t < 80; ++t) world.step_tick(js);

    const u32 ed = world.entities().resolve_dense(h_esc.value);
    const u32 gd = world.entities().resolve_dense(h_gen.value);
    RON_EXPECT_EQ(world.entities().current_order[ed], static_cast<u8>(OrderType::Guard));
    const i32 dist_m = (world.entities().curr_pos[gd].x.raw - world.entities().curr_pos[ed].x.raw) >> 16;
    RON_EXPECT_TRUE(dist_m >= 0 && dist_m <= 15);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Game_RoN_CityCapture15Pct42m) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1u).is_ok());
    SimWorld world;
    RON_CHECK(world.init(mem.match, 202613ull).is_ok());
    econ_init_player(world.state().players[0], true);
    econ_init_player(world.state().players[1], true);

    RON_CHECK(building_place(
        world.state().buildings, world.entities(),
        world.state().players, world.state().techs, world.state().territory_owner,
        1u, BuildingType::CityCenter, { fx32::from_int(1200), fx32::from_int(1000) }, true).is_ok());

    // Place P0 infantry at 40 m (within 42 m capture radius)
    SpawnParams sp{};
    sp.player_id    = 0u;
    sp.archetype_id = 0u;
    sp.domain       = MovementDomain::Land_Infantry;
    sp.pos          = Vec3fx::from_xz({ fx32::from_int(1160), fx32::from_int(1000) }, fx32::zero());
    sp.max_hp       = 100;
    RON_CHECK(world.entities().spawn(sp).is_ok());
    world.spatial_grid().build(world.entities());

    CombatTickStats cstats{};
    // At 18% HP (450 / 2500), city must NOT capture yet
    world.state().buildings.hp[0] = 450;
    const CityCaptureResult r_no = step_city_capture_and_garrison_tick(
        world.state().buildings, world.entities(), world.state().projectiles,
        world.spatial_grid(), 1u, cstats);
    RON_EXPECT_EQ(r_no.captured_count, 0u);
    RON_EXPECT_EQ(world.state().buildings.player_id[0], 1u);

    // At 15% HP (375 / 2500) with enemy unit at 40 m (<= 42 m), city captures & marks borders dirty
    world.state().buildings.hp[0] = 375;
    world.state().buildings.territory_dirty = 0u;
    const CityCaptureResult r_yes = step_city_capture_and_garrison_tick(
        world.state().buildings, world.entities(), world.state().projectiles,
        world.spatial_grid(), 2u, cstats);
    RON_EXPECT_EQ(r_yes.captured_count, 1u);
    RON_EXPECT_EQ(world.state().buildings.player_id[0], 0u);
    RON_EXPECT_EQ(world.state().buildings.territory_dirty, 1u);

    mem.shutdown_all();
}

RON_TEST(Game_RoN2026_CounterTriangle_And_Auras) {
    using namespace ron;
    // Verify Combined-Arms Counter Triangle multipliers
    RON_EXPECT_EQ(apply_counter_triangle(100, ARCHETYPE_INFANTRY, ARCHETYPE_CAVALRY, MovementDomain::Land_Heavy), 135);
    RON_EXPECT_EQ(apply_counter_triangle(100, ARCHETYPE_CAVALRY, ARCHETYPE_INFANTRY, MovementDomain::Land_Infantry), 130);
    RON_EXPECT_EQ(apply_counter_triangle(100, ARCHETYPE_SHORAD, ARCHETYPE_FIGHTER, MovementDomain::Air_High_Sortie), 180);
    RON_EXPECT_EQ(apply_counter_triangle(100, ARCHETYPE_SUBMARINE, ARCHETYPE_WARSHIP, MovementDomain::Naval_Deep), 165);
    RON_EXPECT_EQ(apply_counter_triangle(100, ARCHETYPE_MBT, ARCHETYPE_INFANTRY, MovementDomain::Land_Infantry), 140);
}

RON_TEST(Game_RoN2026_Empire_Senate_Wonder_TownAlarm) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1u).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1u, &mem).is_ok());
    SimWorld world;
    RON_CHECK(world.init(mem.match, 202655ull).is_ok());
    econ_init_player(world.state().players[0], true);
    econ_init_player(world.state().players[1], true);
    world.state().players[0].stockpile = ResourceBundle::from_units(5000, 5000, 5000, 5000, 5000, 5000);
    world.state().players[1].stockpile = ResourceBundle::from_units(5000, 5000, 5000, 5000, 5000, 5000);

    // Place capitals for P0 and P1
    RON_CHECK(building_place(world.state().buildings, world.entities(), world.state().players, world.state().techs,
        world.state().territory_owner, 0u, BuildingType::CityCenter, { fx32::from_int(800), fx32::from_int(800) }, true).is_ok());
    RON_CHECK(building_place(world.state().buildings, world.entities(), world.state().players, world.state().techs,
        world.state().territory_owner, 1u, BuildingType::CityCenter, { fx32::from_int(3200), fx32::from_int(3200) }, true).is_ok());
    world.step_tick(js);

    // Escalating duplicate cost: 1st Farm = 50 Timber, 2nd Farm = 55 Timber (+10%)
    const ResourceBundle c1 = compute_escalated_building_cost(world.state().buildings, 0u, BuildingType::Farm);
    RON_EXPECT_EQ(c1.whole_units(ResourceType::Timber), 50LL);
    RON_CHECK(building_place(world.state().buildings, world.entities(), world.state().players, world.state().techs,
        world.state().territory_owner, 0u, BuildingType::Farm, { fx32::from_int(840), fx32::from_int(800) }, true).is_ok());
    const ResourceBundle c2 = compute_escalated_building_cost(world.state().buildings, 0u, BuildingType::Farm);
    RON_EXPECT_EQ(c2.whole_units(ResourceType::Timber), 55LL);

    // Advance Age I -> II -> III -> IV and verify automatic global HP upgrade
    SpawnParams sp{};
    sp.player_id = 0u; sp.archetype_id = ARCHETYPE_CITIZEN; sp.domain = MovementDomain::Land_Infantry;
    sp.pos = Vec3fx::from_xz({ fx32::from_int(825), fx32::from_int(800) }, fx32::zero());
    sp.move_speed = fx32::from_int(8); sp.radius = fx32::one(); sp.max_hp = 60;
    auto h_cit = world.entities().spawn(sp);
    RON_CHECK(h_cit.is_ok());
    const i32 hp_before = world.entities().max_hp[world.entities().resolve_dense(h_cit.value)];
    RON_CHECK(tech_try_advance_age(world.state().players[0], world.state().techs[0], world.state().buildings, &world.entities()).is_ok());
    RON_EXPECT_TRUE(world.entities().max_hp[world.entities().resolve_dense(h_cit.value)] > hp_before);

    // Town Alarm Bell garrisons nearby Citizen & All-Clear ungarrisons
    const u32 gar = trigger_town_alarm(world.state().buildings, world.entities(), world.state().players, 0u, 1u);
    RON_EXPECT_EQ(gar, 1u);
    RON_EXPECT_EQ(world.state().players[0].town_alarm_active, 1u);
    const u32 ungar = trigger_town_alarm(world.state().buildings, world.entities(), world.state().players, 0u, 0u);
    RON_EXPECT_EQ(ungar, 1u);
    RON_EXPECT_EQ(world.state().players[0].town_alarm_active, 0u);

    // Senate + Choose Government spawns Patriot hero
    RON_CHECK(building_place(world.state().buildings, world.entities(), world.state().players, world.state().techs,
        world.state().territory_owner, 0u, BuildingType::Senate, { fx32::from_int(840), fx32::from_int(840) }, true).is_ok());
    RON_CHECK(senate_choose_government(world.state().players, world.state().buildings, world.entities(), 0u, GovernmentType::Republic).is_ok());
    RON_EXPECT_EQ(world.state().players[0].government_type, static_cast<u8>(GovernmentType::Republic));
    RON_EXPECT_EQ(world.state().players[0].patriot_alive, 1u);

    // Advance to Age IV and build National Wonder -> starts Wonder Victory countdown
    for (int a = 0; a < 2; ++a) {
        RON_CHECK(tech_try_advance_age(world.state().players[0], world.state().techs[0], world.state().buildings, &world.entities()).is_ok());
    }
    RON_CHECK(building_place(world.state().buildings, world.entities(), world.state().players, world.state().techs,
        world.state().territory_owner, 0u, BuildingType::Wonder, { fx32::from_int(760), fx32::from_int(840) }, true).is_ok());
    world.step_tick(js);
    strategic_evaluate_victory(world.state().strategic, world.entities(), world.state().buildings, world.state().players);
    RON_EXPECT_EQ(world.state().players[0].wonder_count, 1u);
    RON_EXPECT_EQ(world.state().strategic.wonder_victory_player, 0u);
    RON_EXPECT_TRUE(world.state().strategic.wonder_countdown_ticks > 0u);
}

RON_TEST(Game_RoN2026_Diplomacy_Spy_General_Air_Formation) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1u).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1u, &mem).is_ok());
    SimWorld world;
    RON_CHECK(world.init(mem.match, 202656ull).is_ok());
    econ_init_player(world.state().players[0], true);
    econ_init_player(world.state().players[1], true);
    world.state().players[0].stockpile = ResourceBundle::from_units(1000, 1000, 1000, 1000, 1000, 1000);

    // 1. Diplomacy Tribute upgrades War -> Peace and suppresses auto-fire
    RON_EXPECT_TRUE(world.state().strategic.are_hostile(0u, 1u));
    RON_CHECK(strategic_send_tribute(world.state().strategic, world.state().players, 0u, 1u, ResourceType::Wealth));
    RON_EXPECT_TRUE(!world.state().strategic.are_hostile(0u, 1u));

    // 2. Spy Bribe converts enemy Infantry to player 0
    SpawnParams sp_spy{};
    sp_spy.player_id = 0u; sp_spy.archetype_id = ARCHETYPE_SPY; sp_spy.domain = MovementDomain::Land_Infantry;
    sp_spy.pos = Vec3fx::from_xz({ fx32::from_int(1000), fx32::from_int(1000) }, fx32::zero());
    sp_spy.move_speed = fx32::from_int(11); sp_spy.radius = fx32::one(); sp_spy.max_hp = 90; sp_spy.max_capacitor = 100;
    auto h_spy = world.entities().spawn(sp_spy);
    RON_CHECK(h_spy.is_ok());

    SpawnParams sp_e{};
    sp_e.player_id = 1u; sp_e.archetype_id = ARCHETYPE_INFANTRY; sp_e.domain = MovementDomain::Land_Infantry;
    sp_e.pos = Vec3fx::from_xz({ fx32::from_int(1020), fx32::from_int(1000) }, fx32::zero());
    sp_e.move_speed = fx32::from_int(7); sp_e.radius = fx32::one(); sp_e.max_hp = 100;
    auto h_enemy = world.entities().spawn(sp_e);
    RON_CHECK(h_enemy.is_ok());

    RON_CHECK(trigger_spy_ability(world.entities(), world.state().players, 0u, 1u, h_spy.value, h_enemy.value));
    const u32 ed = world.entities().resolve_dense(h_enemy.value);
    RON_EXPECT_EQ(world.entities().player_id[ed], 0u);
    RON_EXPECT_TRUE((world.entities().flags[ed] & EntityFlags::Bribed) != 0u);

    // 3. General Entrench sets Entrenched flag
    SpawnParams sp_gen{};
    sp_gen.player_id = 0u; sp_gen.archetype_id = ARCHETYPE_GENERAL; sp_gen.domain = MovementDomain::Land_Infantry;
    sp_gen.pos = Vec3fx::from_xz({ fx32::from_int(1010), fx32::from_int(1000) }, fx32::zero());
    sp_gen.move_speed = fx32::from_int(10); sp_gen.radius = fx32::one(); sp_gen.max_hp = 220; sp_gen.max_capacitor = 100;
    auto h_gen = world.entities().spawn(sp_gen);
    RON_CHECK(h_gen.is_ok());
    RON_CHECK(trigger_general_ability(world.entities(), world.state().players, 0u, 1u, h_gen.value));
    RON_EXPECT_TRUE((world.entities().flags[ed] & EntityFlags::Entrenched) != 0u);

    // 4. Hold-RMB Formation Drag dispatches Line formation move commands
    bridge::RtsHudController hud;
    hud.selection().add(h_spy.value);
    hud.selection().add(h_enemy.value);
    hud.selection().add(h_gen.value);
    const u32 fcnt = hud.issue_formation_move(world, 1100.0f, 1000.0f, 1140.0f, 1000.0f, FormationType::Line, 0u, false);
    RON_EXPECT_EQ(fcnt, 3u);
    world.step_tick(js);
    RON_EXPECT_TRUE((world.entities().flags[ed] & EntityFlags::Moving) != 0u);
}

// -------------------------------------------------------------------------
// Sprint 1: Age-Up Player Filtering, Garrison Archetype/HP Preservation,
//           Coastal Dock Placement, Flowfield/ORCA Water-Channel Navigation
//           and 200-Tick 1v4v8 Worker Determinism
// -------------------------------------------------------------------------
RON_TEST(Sprint1_AgeUpIsolation_And_GarrisonPreservation) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1u).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1u, &mem).is_ok());
    SimWorld world;
    RON_CHECK(world.init(mem.match, 0x51A9E1ULL).is_ok());

    econ_init_player(world.state().players[0], true);
    econ_init_player(world.state().players[1], true);
    world.state().players[0].stockpile = ResourceBundle::from_units(5000, 5000, 5000, 5000, 5000, 5000);
    world.state().players[1].stockpile = ResourceBundle::from_units(5000, 5000, 5000, 5000, 5000, 5000);

    auto b0 = building_place(world.state().buildings, world.entities(), world.state().players, world.state().techs,
        world.state().territory_owner, 0u, BuildingType::CityCenter, { fx32::from_int(800), fx32::from_int(800) }, true);
    auto b1 = building_place(world.state().buildings, world.entities(), world.state().players, world.state().techs,
        world.state().territory_owner, 1u, BuildingType::CityCenter, { fx32::from_int(2400), fx32::from_int(2400) }, true);
    RON_CHECK(b0.is_ok());
    RON_CHECK(b1.is_ok());

    SpawnParams sp0{};
    sp0.player_id = 0u; sp0.archetype_id = ARCHETYPE_INFANTRY; sp0.domain = MovementDomain::Land_Infantry;
    sp0.pos = Vec3fx::from_xz({ fx32::from_int(840), fx32::from_int(800) }, fx32::zero());
    sp0.move_speed = fx32::from_int(7); sp0.radius = fx32::one(); sp0.max_hp = 100;
    auto u0 = world.entities().spawn(sp0);
    RON_CHECK(u0.is_ok());

    SpawnParams sp1 = sp0;
    sp1.player_id = 1u;
    sp1.pos = Vec3fx::from_xz({ fx32::from_int(2440), fx32::from_int(2400) }, fx32::zero());
    auto u1 = world.entities().spawn(sp1);
    RON_CHECK(u1.is_ok());

    const u32 b0_idx = world.state().buildings.find_by_uid(b0.value);
    const u32 b1_idx = world.state().buildings.find_by_uid(b1.value);
    const i32 b0_hp_before = world.state().buildings.max_hp[b0_idx];
    const i32 b1_hp_before = world.state().buildings.max_hp[b1_idx];
    const i32 u0_hp_before = world.entities().max_hp[world.entities().resolve_dense(u0.value)];
    const i32 u1_hp_before = world.entities().max_hp[world.entities().resolve_dense(u1.value)];

    // (a) P0 Age-up must buff P0 buildings (+10%) and units (+12%), never P1
    RON_CHECK(tech_try_advance_age(
        world.state().players[0], world.state().techs[0], world.state().buildings, &world.entities(), 0u).is_ok());

    RON_EXPECT_EQ(world.state().buildings.max_hp[b0_idx], b0_hp_before + (b0_hp_before / 10));
    RON_EXPECT_EQ(world.state().buildings.max_hp[b1_idx], b1_hp_before);
    RON_EXPECT_EQ(world.entities().max_hp[world.entities().resolve_dense(u0.value)], u0_hp_before + (u0_hp_before * 12) / 100);
    RON_EXPECT_EQ(world.entities().max_hp[world.entities().resolve_dense(u1.value)], u1_hp_before);

    // (b) Garrison Cavalry, Citizen, General with distinct HPs -> ungarrison returns exact archetype_id & hp
    SpawnParams sp_cav{};
    sp_cav.player_id = 0u; sp_cav.archetype_id = ARCHETYPE_CAVALRY; sp_cav.domain = MovementDomain::Land_Heavy;
    sp_cav.pos = Vec3fx::from_xz({ fx32::from_int(820), fx32::from_int(810) }, fx32::zero());
    sp_cav.move_speed = fx32::from_int(12); sp_cav.radius = fx32::from_int(2); sp_cav.max_hp = 150;
    auto h_cav = world.entities().spawn(sp_cav);
    RON_CHECK(h_cav.is_ok());
    world.entities().hp[world.entities().resolve_dense(h_cav.value)] = 97;

    SpawnParams sp_cit{};
    sp_cit.player_id = 0u; sp_cit.archetype_id = ARCHETYPE_CITIZEN; sp_cit.domain = MovementDomain::Land_Infantry;
    sp_cit.pos = Vec3fx::from_xz({ fx32::from_int(822), fx32::from_int(810) }, fx32::zero());
    sp_cit.move_speed = fx32::from_int(8); sp_cit.radius = fx32::one(); sp_cit.max_hp = 60;
    auto h_cit = world.entities().spawn(sp_cit);
    RON_CHECK(h_cit.is_ok());
    world.entities().hp[world.entities().resolve_dense(h_cit.value)] = 43;

    SpawnParams sp_gen{};
    sp_gen.player_id = 0u; sp_gen.archetype_id = ARCHETYPE_GENERAL; sp_gen.domain = MovementDomain::Land_Infantry;
    sp_gen.pos = Vec3fx::from_xz({ fx32::from_int(824), fx32::from_int(810) }, fx32::zero());
    sp_gen.move_speed = fx32::from_int(10); sp_gen.radius = fx32::one(); sp_gen.max_hp = 220; sp_gen.max_capacitor = GENERAL_MAX_CRAFT;
    auto h_gen = world.entities().spawn(sp_gen);
    RON_CHECK(h_gen.is_ok());
    world.entities().hp[world.entities().resolve_dense(h_gen.value)] = 185;

    RON_EXPECT_TRUE(building_garrison_unit(world.state().buildings, world.entities(), b0_idx, h_cav.value));
    RON_EXPECT_TRUE(building_garrison_unit(world.state().buildings, world.entities(), b0_idx, h_cit.value));
    RON_EXPECT_TRUE(building_garrison_unit(world.state().buildings, world.entities(), b0_idx, h_gen.value));
    RON_EXPECT_EQ(world.state().buildings.garrison_count[b0_idx], 3u);

    world.entities().sweep_pending_destroys();

    const u32 ungar = building_ungarrison_all(world.state().buildings, world.entities(), b0_idx);
    RON_EXPECT_EQ(ungar, 3u);
    RON_EXPECT_EQ(world.state().buildings.garrison_count[b0_idx], 0u);

    bool found_cav = false, found_cit = false, found_gen = false;
    for (u32 d = 0u; d < world.entities().active_count; ++d) {
        if ((world.entities().flags[d] & EntityFlags::Alive) == 0u) continue;
        if (world.entities().player_id[d] != 0u) continue;
        if (world.entities().archetype_id[d] == ARCHETYPE_CAVALRY && world.entities().hp[d] == 97) found_cav = true;
        if (world.entities().archetype_id[d] == ARCHETYPE_CITIZEN && world.entities().hp[d] == 43) found_cit = true;
        if (world.entities().archetype_id[d] == ARCHETYPE_GENERAL && world.entities().hp[d] == 185) found_gen = true;
    }
    RON_EXPECT_TRUE(found_cav);
    RON_EXPECT_TRUE(found_cit);
    RON_EXPECT_TRUE(found_gen);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Sprint1_FlowfieldWaterChannel_NavalDomain_And_CoastalDock) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1u).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1u, &mem).is_ok());
    SimWorld world;
    RON_CHECK(world.init(mem.match, 0x51F100ULL).is_ok());

    u8* surf = mem.match.alloc<u8>(FLOW_CELL_COUNT);
    RON_CHECK(surf != nullptr);
    std::memset(surf, FLOW_SURF_LAND, FLOW_CELL_COUNT);

    // Carve a vertical water channel along cx in [98..102], cz in [0..108] (leaving a land bridge at cz >= 109)
    for (u32 cz = 0u; cz <= 108u; ++cz) {
        for (u32 cx = 98u; cx <= 102u; ++cx) {
            surf[flow_cell_index(cx, cz)] = FLOW_SURF_DEEP_WATER;
        }
    }
    world.set_surface_grid(surf, FLOW_CELL_COUNT);

    // (e) Dock placement fails inland and succeeds on coastline (<= 24 m from water)
    econ_init_player(world.state().players[0], true);
    world.state().players[0].stockpile = ResourceBundle::from_units(5000, 5000, 5000, 5000, 5000, 5000);
    // Inland: cx = 50 -> x = 404 m (far from channel at cx = 98 -> x = 784 m)
    auto dock_inland = building_place(
        world.state().buildings, world.entities(), world.state().players, world.state().techs,
        world.state().territory_owner, 0u, BuildingType::Dock,
        { fx32::from_int(404), fx32::from_int(404) }, true, surf);
    RON_EXPECT_TRUE(dock_inland.is_err());

    // Coastline: cx = 97 -> x = 780 m (adjacent to water cell cx = 98 -> center 788 m, dist 8 m <= 24 m)
    auto dock_coast = building_place(
        world.state().buildings, world.entities(), world.state().players, world.state().techs,
        world.state().territory_owner, 0u, BuildingType::Dock,
        { fx32::from_int(780), fx32::from_int(404) }, true, surf);
    RON_EXPECT_TRUE(dock_coast.is_ok());

    // (c) Land unit starts on west bank (cx=94, cz=100 -> x=756, z=804), ordered to east bank (cx=106, cz=100 -> x=852, z=804)
    SpawnParams sp_land{};
    sp_land.player_id = 0u; sp_land.archetype_id = ARCHETYPE_INFANTRY; sp_land.domain = MovementDomain::Land_Infantry;
    sp_land.pos = Vec3fx::from_xz({ fx32::from_int(756), fx32::from_int(804) }, fx32::zero());
    sp_land.move_speed = fx32::from_int(12); sp_land.radius = fx32::one(); sp_land.max_hp = 100;
    auto h_land = world.entities().spawn(sp_land);
    RON_CHECK(h_land.is_ok());

    SimCommand cmd_land{};
    cmd_land.execute_tick = 0u;
    cmd_land.sequence_id = 1u;
    cmd_land.subject = h_land.value;
    cmd_land.type = CommandType::Move;
    cmd_land.target_xz = { fx32::from_int(852), fx32::from_int(804) };
    RON_CHECK(world.command_bus().enqueue(cmd_land).is_ok());

    // (d) Naval unit starts in water channel (cx=100, cz=50 -> x=804, z=404), ordered onto land (x=404, z=404)
    SpawnParams sp_ship{};
    sp_ship.player_id = 0u; sp_ship.archetype_id = ARCHETYPE_WARSHIP; sp_ship.domain = MovementDomain::Naval_Deep;
    sp_ship.pos = Vec3fx::from_xz({ fx32::from_int(804), fx32::from_int(404) }, fx32::zero());
    sp_ship.move_speed = fx32::from_int(10); sp_ship.radius = fx32::from_int(3); sp_ship.max_hp = 380;
    auto h_ship = world.entities().spawn(sp_ship);
    RON_CHECK(h_ship.is_ok());

    SimCommand cmd_ship{};
    cmd_ship.execute_tick = 0u;
    cmd_ship.sequence_id = 2u;
    cmd_ship.subject = h_ship.value;
    cmd_ship.type = CommandType::Move;
    cmd_ship.target_xz = { fx32::from_int(404), fx32::from_int(404) };
    RON_CHECK(world.command_bus().enqueue(cmd_ship).is_ok());

    bool land_ever_touched_water = false;
    bool ship_ever_touched_land  = false;
    bool land_routed_south       = false;

    for (u32 t = 0u; t < 600u; ++t) {
        world.step_tick(js);
        const u32 ld = world.entities().resolve_dense(h_land.value);
        const u32 sd = world.entities().resolve_dense(h_ship.value);
        RON_CHECK(ld != INVALID_DENSE_IDX && sd != INVALID_DENSE_IDX);

        const u32 lcx = flow_coord(world.entities().curr_pos[ld].x);
        const u32 lcz = flow_coord(world.entities().curr_pos[ld].z);
        if (surf[flow_cell_index(lcx, lcz)] == FLOW_SURF_DEEP_WATER) {
            land_ever_touched_water = true;
        }
        if (lcz >= 109u) {
            land_routed_south = true;
        }

        const u32 scx = flow_coord(world.entities().curr_pos[sd].x);
        const u32 scz = flow_coord(world.entities().curr_pos[sd].z);
        if (surf[flow_cell_index(scx, scz)] != FLOW_SURF_DEEP_WATER) {
            ship_ever_touched_land = true;
        }
    }

    const u32 ld_end = world.entities().resolve_dense(h_land.value);
    RON_EXPECT_TRUE(!land_ever_touched_water);
    RON_EXPECT_TRUE(land_routed_south);
    RON_EXPECT_TRUE(flow_coord(world.entities().curr_pos[ld_end].x) >= 103u);
    RON_EXPECT_TRUE(!ship_ever_touched_land);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Sprint1_FlowfieldOrca_200Tick_Determinism_1v4v8) {
    using namespace ron;
    constexpr u32 UNIT_COUNT = 64u;
    constexpr u32 TICKS = 200u;
    constexpr u64 SEED = 0x51D37E01ULL;

    auto run_sim = [](u32 workers) -> u64 {
        EngineMemory mem;
        RON_ALWAYS_ASSERT(mem.init_all(workers).is_ok(), "mem.init_all");
        JobSystem js;
        RON_ALWAYS_ASSERT(js.init(workers, &mem).is_ok(), "js.init");
        SimWorld world;
        RON_ALWAYS_ASSERT(world.init(mem.match, SEED).is_ok(), "world.init");

        u8* surf = mem.match.alloc<u8>(FLOW_CELL_COUNT);
        RON_ALWAYS_ASSERT(surf != nullptr, "alloc surf");
        std::memset(surf, FLOW_SURF_LAND, FLOW_CELL_COUNT);
        for (u32 cz = 60u; cz <= 140u; ++cz) {
            for (u32 cx = 120u; cx <= 126u; ++cx) {
                surf[flow_cell_index(cx, cz)] = FLOW_SURF_DEEP_WATER;
            }
        }
        world.set_surface_grid(surf, FLOW_CELL_COUNT);

        u32 seq = 1u;
        for (u32 i = 0u; i < UNIT_COUNT; ++i) {
            const bool west = (i < UNIT_COUNT / 2u);
            SpawnParams sp{};
            sp.player_id = west ? 0u : 1u;
            sp.archetype_id = (i % 2u == 0u) ? ARCHETYPE_INFANTRY : ARCHETYPE_CAVALRY;
            sp.domain = (i % 2u == 0u) ? MovementDomain::Land_Infantry : MovementDomain::Land_Heavy;
            const i32 sx = west ? (840 + static_cast<i32>((i % 8u) * 8u)) : (1080 + static_cast<i32>((i % 8u) * 8u));
            const i32 sz = 720 + static_cast<i32>((i / 8u) * 10u);
            sp.pos = Vec3fx::from_xz({ fx32::from_int(sx), fx32::from_int(sz) }, fx32::zero());
            sp.move_speed = fx32::from_int(10);
            sp.radius = fx32::one();
            sp.max_hp = 120;
            auto h = world.entities().spawn(sp);
            RON_ALWAYS_ASSERT(h.is_ok(), "spawn unit");

            SimCommand cmd{};
            cmd.execute_tick = 0u;
            cmd.sequence_id = seq++;
            cmd.subject = h.value;
            cmd.type = CommandType::Move;
            cmd.target_xz = west ? Vec2fx{ fx32::from_int(1120), fx32::from_int(800) }
                                 : Vec2fx{ fx32::from_int(820),  fx32::from_int(800) };
            RON_ALWAYS_ASSERT(world.command_bus().enqueue(cmd).is_ok(), "enqueue move");
        }

        {
            ron::test::ScopedNoHeapAlloc no_alloc_guard;
            const u64 allocs_before = ron::test::heap_alloc_count();
            for (u32 t = 0u; t < TICKS; ++t) {
                world.step_tick(js);
            }
            RON_ALWAYS_ASSERT(ron::test::heap_alloc_count() == allocs_before,
                              "Heap allocation occurred during Flowfield+ORCA step_tick");
        }

        const u64 h = world.compute_state_hash();
        js.shutdown();
        mem.shutdown_all();
        return h;
    };

    const u64 h1 = run_sim(1u);
    const u64 h4 = run_sim(4u);
    const u64 h8 = run_sim(8u);
    RON_EXPECT_EQ(h1, h4);
    RON_EXPECT_EQ(h1, h8);
}


// ============================================================================
// Sprint 2: Context-Sensitive Command Card, Tooltips, Future Techs, & Modals
// ============================================================================
RON_TEST(Sprint2_ContextSensitiveCommandCardSwitching) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 5101ull).is_ok());
    bridge::SimBridge br;
    RON_CHECK(br.init(mem.match).is_ok());

    econ_init_player(world.state().players[0], true);
    auto& p0 = world.state().players[0];
    p0.current_age = 7u; // Age VIII so all buildings/units are unlocked
    world.state().techs[0].current_age = 7u;
    for (u32 r = 0u; r < 6u; ++r) p0.stockpile.milli[r] = 5000LL * ECON_MILLI_UNIT;

    auto place_b = [&](BuildingType bt, i32 x, i32 z) -> EntityHandle {
        auto r = building_place(world.state().buildings, world.entities(),
                                world.state().players, world.state().techs,
                                world.state().territory_owner, 0u, bt,
                                { fx32::from_int(x), fx32::from_int(z) }, true);
        RON_ALWAYS_ASSERT(r.is_ok(), "place building");
        const u32 idx = world.state().buildings.find_by_uid(r.value);
        RON_ALWAYS_ASSERT(idx != INVALID_DENSE_IDX, "find building uid");
        return world.state().buildings.mirror_entity[idx];
    };
    auto spawn_u = [&](u16 arch, i32 x, i32 z) -> EntityHandle {
        SpawnParams sp{};
        sp.player_id = 0u; sp.archetype_id = arch; sp.domain = MovementDomain::Land_Infantry;
        sp.pos = Vec3fx::from_xz({ fx32::from_int(x), fx32::from_int(z) }, fx32::zero());
        sp.move_speed = fx32::from_int(8); sp.radius = fx32::one(); sp.max_hp = 100;
        auto h = world.entities().spawn(sp);
        RON_ALWAYS_ASSERT(h.is_ok(), "spawn unit");
        return h.value;
    };

    const EntityHandle h_city  = place_b(BuildingType::CityCenter,   1000, 1000);
    world.step_tick(js);
    const EntityHandle h_bks   = place_b(BuildingType::Barracks,     1060, 1000);
    const EntityHandle h_armor = place_b(BuildingType::ArmorFactory, 1000, 1060);
    const EntityHandle h_dock  = place_b(BuildingType::Dock,          940, 1000);
    const EntityHandle h_air   = place_b(BuildingType::Airbase,      1000,  940);
    const EntityHandle h_mkt   = place_b(BuildingType::Market,       1060, 1060);

    const EntityHandle h_cit   = spawn_u(ARCHETYPE_CITIZEN,  960, 1000);
    const EntityHandle h_inf   = spawn_u(ARCHETYPE_INFANTRY, 940, 1000);
    const EntityHandle h_gen   = spawn_u(ARCHETYPE_GENERAL,  920, 1000);
    const EntityHandle h_spy   = spawn_u(ARCHETYPE_SPY,      900, 1000);

    bridge::RtsHudController hud;
    br.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());

    using Act = bridge::CommandCardAction;
    using Ctx = bridge::SelectionContext;
    bridge::CommandCardSlot slots[bridge::HUD_COMMAND_CARD_SLOTS]{};

    auto check_select = [&](EntityHandle h, Ctx expected_ctx) {
        hud.selection().clear();
        if (h != EntityHandle::null()) hud.selection().add(h);
        RON_EXPECT_EQ(static_cast<u32>(hud.primary_selection_context(br.front(), 0u)), static_cast<u32>(expected_ctx));
        hud.build_command_card(br.front(), 0u, slots);
    };

    // 1. No Selection fallback (card is never dead)
    check_select(EntityHandle::null(), Ctx::None);
    RON_EXPECT_EQ(static_cast<u32>(slots[0].action), static_cast<u32>(Act::SelectIdleCitizen));
    RON_EXPECT_EQ(static_cast<u32>(slots[1].action), static_cast<u32>(Act::SelectCapital));

    // 2. Citizen Page 1 (Economy/Civic) & Page 2 (Military)
    hud.set_citizen_build_page(0u);
    check_select(h_cit, Ctx::Citizen);
    RON_EXPECT_EQ(static_cast<u32>(slots[0].action),  static_cast<u32>(Act::BuildCity));
    RON_EXPECT_EQ(static_cast<u32>(slots[1].action),  static_cast<u32>(Act::BuildFarm));
    RON_EXPECT_EQ(static_cast<u32>(slots[4].action),  static_cast<u32>(Act::BuildOilWell));
    RON_EXPECT_EQ(static_cast<u32>(slots[7].action),  static_cast<u32>(Act::BuildSenate));
    RON_EXPECT_EQ(static_cast<u32>(slots[8].action),  static_cast<u32>(Act::BuildDock));
    RON_EXPECT_EQ(static_cast<u32>(slots[9].action),  static_cast<u32>(Act::BuildWonder));
    RON_EXPECT_EQ(static_cast<u32>(slots[10].action), static_cast<u32>(Act::ToggleCitizenPage));
    RON_EXPECT_EQ(static_cast<u32>(slots[11].action), static_cast<u32>(Act::RepairBuilding));

    hud.toggle_citizen_build_page();
    hud.build_command_card(br.front(), 0u, slots);
    RON_EXPECT_EQ(static_cast<u32>(slots[0].action),  static_cast<u32>(Act::BuildBarracks));
    RON_EXPECT_EQ(static_cast<u32>(slots[1].action),  static_cast<u32>(Act::BuildArmorFactory));
    RON_EXPECT_EQ(static_cast<u32>(slots[2].action),  static_cast<u32>(Act::BuildAirbase));
    RON_EXPECT_EQ(static_cast<u32>(slots[3].action),  static_cast<u32>(Act::BuildFort));
    RON_EXPECT_EQ(static_cast<u32>(slots[4].action),  static_cast<u32>(Act::BuildSilo));
    RON_EXPECT_EQ(static_cast<u32>(slots[11].action), static_cast<u32>(Act::ToggleCitizenPage));

    // 3. CityCenter
    check_select(h_city, Ctx::CityCenter);
    RON_EXPECT_EQ(static_cast<u32>(slots[0].action), static_cast<u32>(Act::TrainCitizen));
    RON_EXPECT_EQ(static_cast<u32>(slots[1].action), static_cast<u32>(Act::AdvanceAge));
    RON_EXPECT_EQ(static_cast<u32>(slots[2].action), static_cast<u32>(Act::TownAlarm));
    RON_EXPECT_EQ(static_cast<u32>(slots[3].action), static_cast<u32>(Act::UpgradeCity));
    RON_EXPECT_EQ(static_cast<u32>(slots[4].action), static_cast<u32>(Act::SetRallyPoint));
    RON_EXPECT_EQ(static_cast<u32>(slots[5].action), static_cast<u32>(Act::Ungarrison));

    // 4. Barracks
    check_select(h_bks, Ctx::Barracks);
    RON_EXPECT_EQ(static_cast<u32>(slots[0].action), static_cast<u32>(Act::TrainInfantry));
    RON_EXPECT_EQ(static_cast<u32>(slots[1].action), static_cast<u32>(Act::TrainLightInf));
    RON_EXPECT_EQ(static_cast<u32>(slots[2].action), static_cast<u32>(Act::TrainScout));
    RON_EXPECT_EQ(static_cast<u32>(slots[3].action), static_cast<u32>(Act::TrainGeneral));
    RON_EXPECT_EQ(static_cast<u32>(slots[4].action), static_cast<u32>(Act::TrainSpy));

    // 5. ArmorFactory
    check_select(h_armor, Ctx::ArmorFactory);
    RON_EXPECT_EQ(static_cast<u32>(slots[0].action), static_cast<u32>(Act::TrainCavalry));
    RON_EXPECT_EQ(static_cast<u32>(slots[1].action), static_cast<u32>(Act::TrainLightArmor));
    RON_EXPECT_EQ(static_cast<u32>(slots[2].action), static_cast<u32>(Act::TrainArtillery));
    RON_EXPECT_EQ(static_cast<u32>(slots[3].action), static_cast<u32>(Act::TrainSupplyWagon));
    RON_EXPECT_EQ(static_cast<u32>(slots[4].action), static_cast<u32>(Act::TrainShorad));

    // 6. Dock
    check_select(h_dock, Ctx::Dock);
    RON_EXPECT_EQ(static_cast<u32>(slots[0].action), static_cast<u32>(Act::TrainFishingBoat));
    RON_EXPECT_EQ(static_cast<u32>(slots[1].action), static_cast<u32>(Act::TrainTransport));
    RON_EXPECT_EQ(static_cast<u32>(slots[2].action), static_cast<u32>(Act::TrainWarship));
    RON_EXPECT_EQ(static_cast<u32>(slots[3].action), static_cast<u32>(Act::TrainSubmarine));

    // 7. Airbase
    check_select(h_air, Ctx::Airbase);
    RON_EXPECT_EQ(static_cast<u32>(slots[0].action), static_cast<u32>(Act::TrainFighter));
    RON_EXPECT_EQ(static_cast<u32>(slots[1].action), static_cast<u32>(Act::TrainBomber));
    RON_EXPECT_EQ(static_cast<u32>(slots[2].action), static_cast<u32>(Act::TrainHelo));
    RON_EXPECT_EQ(static_cast<u32>(slots[3].action), static_cast<u32>(Act::TrainUcav));
    RON_EXPECT_EQ(static_cast<u32>(slots[4].action), static_cast<u32>(Act::TrainFpvSwarm));

    // 8. Market
    check_select(h_mkt, Ctx::Market);
    RON_EXPECT_EQ(static_cast<u32>(slots[0].action), static_cast<u32>(Act::TrainCaravan));
    RON_EXPECT_EQ(static_cast<u32>(slots[1].action), static_cast<u32>(Act::TrainMerchant));
    RON_EXPECT_EQ(static_cast<u32>(slots[2].action), static_cast<u32>(Act::MarketBuyFood));
    RON_EXPECT_EQ(static_cast<u32>(slots[3].action), static_cast<u32>(Act::MarketSellFood));
    RON_EXPECT_EQ(static_cast<u32>(slots[8].action), static_cast<u32>(Act::MarketBuyOil));
    RON_EXPECT_EQ(static_cast<u32>(slots[9].action), static_cast<u32>(Act::MarketSellOil));

    // 9. Military, General, Spy (all share Ctx::MilitaryUnit with archetype-specific ability slots)
    check_select(h_inf, Ctx::MilitaryUnit);
    RON_EXPECT_EQ(static_cast<u32>(slots[0].action), static_cast<u32>(Act::StanceAggressive));
    RON_EXPECT_EQ(static_cast<u32>(slots[5].action), static_cast<u32>(Act::StanceRaze));
    RON_EXPECT_EQ(static_cast<u32>(slots[6].action), static_cast<u32>(Act::CycleFormation));
    RON_EXPECT_EQ(static_cast<u32>(slots[7].action), static_cast<u32>(Act::GuardVip));
    RON_EXPECT_EQ(static_cast<u32>(slots[8].action), static_cast<u32>(Act::AttackMoveMode));

    check_select(h_gen, Ctx::MilitaryUnit);
    RON_EXPECT_EQ(static_cast<u32>(slots[9].action),  static_cast<u32>(Act::GeneralForcedMarch));
    RON_EXPECT_EQ(static_cast<u32>(slots[10].action), static_cast<u32>(Act::GeneralEntrench));
    RON_EXPECT_EQ(static_cast<u32>(slots[11].action), static_cast<u32>(Act::GeneralAmbush));

    check_select(h_spy, Ctx::MilitaryUnit);
    RON_EXPECT_EQ(static_cast<u32>(slots[9].action),  static_cast<u32>(Act::SpyBribe));
    RON_EXPECT_EQ(static_cast<u32>(slots[10].action), static_cast<u32>(Act::SpyInformer));
    RON_EXPECT_EQ(static_cast<u32>(slots[11].action), static_cast<u32>(Act::SpySabotage));

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Sprint2_CommandCardTooltipCostsAndDisabledReasons) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 5102ull).is_ok());
    bridge::SimBridge br;
    RON_CHECK(br.init(mem.match).is_ok());

    econ_init_player(world.state().players[0], true);
    auto& p0 = world.state().players[0];
    p0.current_age = 0u; // Age I
    p0.stockpile.milli[0] = 500LL * ECON_MILLI_UNIT;
    p0.stockpile.milli[1] = 10LL  * ECON_MILLI_UNIT; // 10 Timber (Farm needs 50 Timber -> NEED 40 TIMBER)
    p0.stockpile.milli[2] = 0LL;
    p0.stockpile.milli[3] = 0LL;
    p0.stockpile.milli[4] = 0LL;
    p0.stockpile.milli[5] = 0LL;

    bridge::RtsHudController hud;
    br.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());

    // 1. Farm: exact Timber cost & explicit deficit reason "NEED 40 TIMBER"
    bridge::CommandCardTooltip farm_tip{};
    hud.build_command_tooltip(br.front(), 0u, bridge::CommandCardAction::BuildFarm, farm_tip);
    const auto& farm_spec = get_building_spec(BuildingType::Farm);
    RON_EXPECT_EQ(farm_tip.cost[1], farm_spec.cost.milli[1] / ECON_MILLI_UNIT);
    RON_EXPECT_TRUE(!farm_tip.enabled);
    RON_EXPECT_TRUE(std::strstr(farm_tip.disabled_reason, "NEED") != nullptr);
    RON_EXPECT_TRUE(std::strstr(farm_tip.disabled_reason, "TIMBER") != nullptr);

    // 2. Airbase in Age I -> explicit Age requirement disabled reason "REQUIRES AGE ..."
    bridge::CommandCardTooltip air_tip{};
    hud.build_command_tooltip(br.front(), 0u, bridge::CommandCardAction::BuildAirbase, air_tip);
    RON_EXPECT_TRUE(!air_tip.enabled);
    RON_EXPECT_TRUE(air_tip.min_age >= 5u);
    RON_EXPECT_TRUE(std::strstr(air_tip.disabled_reason, "REQUIRES AGE") != nullptr);

    // 3. Spy in Age I -> requires Age II
    bridge::CommandCardTooltip spy_tip{};
    hud.build_command_tooltip(br.front(), 0u, bridge::CommandCardAction::TrainSpy, spy_tip);
    RON_EXPECT_TRUE(!spy_tip.enabled);
    RON_EXPECT_TRUE(std::strstr(spy_tip.disabled_reason, "REQUIRES AGE II") != nullptr);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Sprint2_FutureTech16To19ResearchTriggers) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 5103ull).is_ok());
    bridge::SimBridge br;
    RON_CHECK(br.init(mem.match).is_ok());

    econ_init_player(world.state().players[0], true);
    auto& p0 = world.state().players[0];
    p0.current_age = 7u; // Age VIII (Information Age)
    world.state().techs[0].current_age = 7u;
    world.state().techs[0].unlocked_mask = 0xFFFFull; // Tier 1..4 prereqs complete
    for (u32 r = 0u; r < 6u; ++r) p0.stockpile.milli[r] = 20000LL * ECON_MILLI_UNIT;

    bridge::RtsHudController hud;
    for (u8 tid = 16u; tid <= 19u; ++tid) {
        RON_EXPECT_TRUE(hud.issue_research_tech(world, 0u, tid).is_ok());
    }
    world.step_tick(js);
    br.extract_and_publish(world.state(), &hud.selection(), world.compute_state_hash());

    for (u8 tid = 16u; tid <= 19u; ++tid) {
        const u64 bit = 1ull << tid;
        RON_EXPECT_TRUE((world.state().techs[0].unlocked_mask & bit) != 0ull);
        RON_EXPECT_TRUE((br.front().player_tech_mask[0] & bit) != 0ull);
    }

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Sprint2_InteractiveModalsDiplomacySenateAndLobby) {
    using namespace ron;
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_CHECK(world.init(mem.match, 5104ull).is_ok());
    bridge::SimBridge br;
    RON_CHECK(br.init(mem.match).is_ok());

    econ_init_player(world.state().players[0], true);
    econ_init_player(world.state().players[1], true);
    auto& p0 = world.state().players[0];
    p0.current_age = 1u;
    world.state().techs[0].current_age = 1u;
    for (u32 r = 0u; r < 6u; ++r) p0.stockpile.milli[r] = 5000LL * ECON_MILLI_UNIT;
    RON_CHECK(building_place(world.state().buildings, world.entities(),
                             world.state().players, world.state().techs,
                             world.state().territory_owner, 0u, BuildingType::CityCenter,
                             { fx32::from_int(1000), fx32::from_int(1000) }, true).is_ok());
    world.step_tick(js);
    RON_CHECK(building_place(world.state().buildings, world.entities(),
                             world.state().players, world.state().techs,
                             world.state().territory_owner, 0u, BuildingType::Senate,
                             { fx32::from_int(1040), fx32::from_int(1000) }, true).is_ok());

    bridge::RtsHudController hud;

    // 1. Interactive Diplomacy: Ally -> Peace -> War + Tribute (+100 Wealth)
    RON_EXPECT_TRUE(hud.issue_diplomacy_set(world, 0u, 1u, DiplomacyStatus::Alliance).is_ok());
    world.step_tick(js);
    RON_EXPECT_EQ(static_cast<u32>(world.state().strategic.get_diplomacy(0u, 1u)), static_cast<u32>(DiplomacyStatus::Alliance));

    RON_EXPECT_TRUE(hud.issue_diplomacy_set(world, 0u, 1u, DiplomacyStatus::Peace).is_ok());
    world.step_tick(js);
    RON_EXPECT_EQ(static_cast<u32>(world.state().strategic.get_diplomacy(0u, 1u)), static_cast<u32>(DiplomacyStatus::Peace));

    const i64 p1_wl_before = world.state().players[1].stockpile.milli[4];
    RON_EXPECT_TRUE(hud.issue_send_tribute(world, 0u, 1u, ResourceType::Wealth).is_ok());
    world.step_tick(js);
    RON_EXPECT_TRUE(world.state().players[1].stockpile.milli[4] > p1_wl_before);

    RON_EXPECT_TRUE(hud.issue_diplomacy_set(world, 0u, 1u, DiplomacyStatus::War).is_ok());
    world.step_tick(js);
    RON_EXPECT_EQ(static_cast<u32>(world.state().strategic.get_diplomacy(0u, 1u)), static_cast<u32>(DiplomacyStatus::War));

    // 2. Interactive Senate Government Modal: choose Republic -> Democracy, verify Patriot spawned
    RON_EXPECT_TRUE(hud.issue_choose_government(world, 0u, GovernmentType::Republic).is_ok());
    world.step_tick(js);
    RON_EXPECT_EQ(static_cast<u32>(world.state().players[0].government_type), static_cast<u32>(GovernmentType::Republic));
    bool found_patriot = false;
    for (u32 d = 0u; d < world.entities().active_count; ++d) {
        if ((world.entities().flags[d] & EntityFlags::Alive) != 0u &&
            world.entities().player_id[d] == 0u &&
            world.entities().archetype_id[d] == ARCHETYPE_PATRIOT) {
            found_patriot = true;
            break;
        }
    }
    RON_EXPECT_TRUE(found_patriot);

    RON_EXPECT_TRUE(hud.issue_choose_government(world, 0u, GovernmentType::Democracy).is_ok());
    world.step_tick(js);
    RON_EXPECT_EQ(static_cast<u32>(world.state().players[0].government_type), static_cast<u32>(GovernmentType::Democracy));

    // 3. Interactive Skirmish Lobby reset config dispatch
    bridge::SkirmishLobbyConfig cfg{};
    cfg.map_seed = 9999ull;
    cfg.player_count = 3u;
    cfg.player_nation = 2u; // Americans
    cfg.ai_difficulty = 3u; // Tougher
    cfg.starting_age = 3u;  // Age IV
    cfg.victory_rules = 1u; // ConquestOnly
    bridge::apply_skirmish_lobby_config(world, cfg, 3u);
    RON_EXPECT_EQ(static_cast<u32>(world.state().players[0].current_age), 3u);
    RON_EXPECT_EQ(static_cast<u32>(world.state().players[0].nation_id), 2u);
    RON_EXPECT_EQ(static_cast<u32>(world.state().players[1].ai_difficulty), static_cast<u32>(AiDifficulty::Hard));
    RON_EXPECT_TRUE(world.state().players[1].stockpile.whole_units(ResourceType::Food) >= 200LL);
    RON_EXPECT_EQ(static_cast<u32>(world.state().players[3].alive), 0u);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Game_SfxMixer64All12EventsAndPanning) {
    using namespace ron;
    // Every single non-None SimEventType (all 13 active types, including the 6 newly wired ones)
    // must trigger a voice and produce non-zero, finite, clamped stereo PCM output.
    const bridge::SimEventType all_types[] = {
        bridge::SimEventType::UnitSpawned,
        bridge::SimEventType::UnitDestroyed,
        bridge::SimEventType::WeaponFired,
        bridge::SimEventType::Explosion,
        bridge::SimEventType::HitImpact,
        bridge::SimEventType::OrderAck,
        bridge::SimEventType::CraterCreated,
        bridge::SimEventType::AgeAdvanced,
        bridge::SimEventType::AlertUnderAttack,
        bridge::SimEventType::TownAlarm,
        bridge::SimEventType::WonderBuilt,
        bridge::SimEventType::DiplomacyChanged,
        bridge::SimEventType::SpyAction,
    };

    for (const bridge::SimEventType t : all_types) {
        bridge::SfxMixer64 mixer;
        bridge::SimEventRing ring{};
        bridge::SimEvent ev{};
        ev.tick      = 42u;
        ev.pos[0]    = 1000.0f;
        ev.pos[1]    = 5.0f;
        ev.pos[2]    = 1000.0f;
        ev.type      = t;
        ev.player_id = 0u;
        ev.magnitude = 1.5f;
        RON_EXPECT_TRUE(ring.push(ev));

        RON_EXPECT_EQ(mixer.consume_events(ring, 1000.0f, 1000.0f), 1u);
        RON_EXPECT_EQ(mixer.active_voice_count(), 1u);

        float stereo[512 * 2]{};
        mixer.mix_stereo_f32(stereo, 512u, 48000u);

        float peak = 0.0f;
        bool valid = true;
        for (u32 i = 0u; i < 512u * 2u; ++i) {
            if (!std::isfinite(stereo[i]) || stereo[i] < -1.0f || stereo[i] > 1.0f) valid = false;
            peak = std::max(peak, std::fabs(stereo[i]));
        }
        RON_EXPECT_TRUE(valid);
        RON_EXPECT_TRUE(peak > 0.01f);
    }

    // Spatial stereo panning check: left-side explosion louder in L, right-side louder in R
    auto measure_lr = [](float dx) {
        bridge::SfxMixer64 m;
        bridge::SimEventRing r{};
        bridge::SimEvent e{};
        e.tick = 10u; e.pos[0] = 1000.0f + dx; e.pos[2] = 1000.0f;
        e.type = bridge::SimEventType::UnitDestroyed; e.magnitude = 1.2f;
        r.push(e);
        m.consume_events(r, 1000.0f, 1000.0f);
        float buf[512 * 2]{};
        m.mix_stereo_f32(buf, 512u, 48000u);
        float sum_l = 0.0f, sum_r = 0.0f;
        for (u32 i = 0u; i < 512u; ++i) {
            sum_l += std::fabs(buf[i * 2u + 0u]);
            sum_r += std::fabs(buf[i * 2u + 1u]);
        }
        return std::pair<float, float>{sum_l, sum_r};
    };

    const auto [ll, lr] = measure_lr(-240.0f);
    const auto [rl, rr] = measure_lr(+240.0f);
    RON_EXPECT_TRUE(ll > lr * 2.0f);
    RON_EXPECT_TRUE(rr > rl * 2.0f);
}
