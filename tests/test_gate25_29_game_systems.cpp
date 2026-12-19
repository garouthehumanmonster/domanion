#include "test_framework.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/sim_bridge.hpp"
#include "bridge/replay_save.hpp"
#include "sim/sim_world.hpp"
#include "core/arena.hpp"
#include "core/job_system.hpp"
#include "core/clock.hpp"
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


// =========================================================================
// Sprint 5: Era Visual Progression & Construction Scaffolding Tests
// =========================================================================

RON_TEST(Sprint5_EraVisualProgressionMapping) {
    // CityCenter (100): Ancient -> 36, Gunpowder -> 37, Modern -> 38
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(100u, 0u).model_id, 36u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(100u, 3u).model_id, 37u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(100u, 5u).model_id, 38u);

    // Barracks (107): Ancient -> 44, Gunpowder -> 71, Modern -> 72
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(107u, 0u).model_id, 44u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(107u, 3u).model_id, 71u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(107u, 6u).model_id, 72u);

    // Market (105): Ancient -> 43, Gunpowder -> 73, Modern -> 74
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(105u, 1u).model_id, 43u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(105u, 4u).model_id, 73u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(105u, 7u).model_id, 74u);

    // Library / University (106): Ancient -> 48, Gunpowder -> 75, Modern -> 76
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(106u, 0u).model_id, 48u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(106u, 3u).model_id, 75u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(106u, 5u).model_id, 76u);

    // Farm (101), Fort/Tower (110), Dock (114), Senate (112)
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(101u, 3u).model_id, 79u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(101u, 6u).model_id, 80u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(110u, 3u).model_id, 77u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(110u, 6u).model_id, 78u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(114u, 3u).model_id, 83u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(114u, 6u).model_id, 84u);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(112u, 2u).model_id, bridge::MODEL_ID_SENATE);

    // Wonder variants (113, wonder_variant 0..6 -> slots 87..93)
    for (u8 w = 0u; w < 7u; ++w) {
        const auto wm = bridge::map_archetype_era_visual(113u, 2u, w);
        RON_EXPECT_EQ(wm.model_id, bridge::MODEL_ID_WONDER_BASE + static_cast<u32>(w));
        RON_EXPECT_TRUE(wm.model_id < bridge::CATALOG_MODEL_COUNT);
    }

    // All mapped IDs across archetypes 0..120 and Ages 0..7 stay within CATALOG_MODEL_COUNT
    for (u32 arch = 0u; arch <= 120u; ++arch) {
        for (u8 age = 0u; age < 8u; ++age) {
            const auto m = bridge::map_archetype_era_visual(arch, age);
            RON_EXPECT_TRUE(m.model_id < bridge::CATALOG_MODEL_COUNT);
            RON_EXPECT_TRUE(m.scale > 0.1f && m.scale < 5.0f);
        }
    }
}

RON_TEST(Sprint5_ConstructionScaffoldingEmission) {
    MemoryArena snap_arena;
    RON_EXPECT_TRUE(snap_arena.init(sizeof(bridge::RenderSnapshot) + 65536u, sizeof(bridge::RenderSnapshot) + 65536u, "s5_snap").is_ok());
    auto* snap = snap_arena.alloc<bridge::RenderSnapshot>(1u);
    RON_EXPECT_TRUE(snap != nullptr);
    std::memset(static_cast<void*>(snap), 0, sizeof(bridge::RenderSnapshot));

    // Building 0: under construction (progress = 0.50) -> emits scaffold
    snap->building_count = 2u;
    snap->buildings[0].x         = 500.0f;
    snap->buildings[0].z         = 600.0f;
    snap->buildings[0].progress  = 0.50f;
    snap->buildings[0].player_id = 2u;
    snap->buildings[0].type_id   = 7u;
    snap->buildings[0].completed = 0u;

    // Building 1: completed -> should NOT emit scaffold
    snap->buildings[1].x         = 550.0f;
    snap->buildings[1].z         = 600.0f;
    snap->buildings[1].progress  = 1.00f;
    snap->buildings[1].player_id = 2u;
    snap->buildings[1].type_id   = 7u;
    snap->buildings[1].completed = 1u;

    render::EntityInstance scaffolds[8]{};
    const u32 count = bridge::SimBridge::emit_construction_scaffolding(*snap, scaffolds, 8u);
    RON_EXPECT_EQ(count, 1u);
    RON_EXPECT_EQ(scaffolds[0].ids & 0xFFFFu, bridge::MODEL_ID_SCAFFOLD);
    RON_EXPECT_TRUE(scaffolds[0].pos_curr[0] == 500.0f && scaffolds[0].pos_curr[2] == 600.0f);
    RON_EXPECT_TRUE(scaffolds[0].scale > 0.40f && scaffolds[0].scale < 1.15f);
}


// =========================================================================
// Sprint 6: 14 National Wonders, 6 Stacking Governments, Patriots, Merchants & Ruins
// =========================================================================

RON_TEST(Sprint6_FourteenWondersUniquenessRefundBonusesAndVictory) {
    // Verify all 14 authentic Wonder specs exist across Ages II..VIII
    for (u32 w = 1u; w <= NUM_WONDER_TYPES; ++w) {
        const WonderSpec& ws = get_wonder_spec(static_cast<WonderType>(w));
        RON_EXPECT_EQ(static_cast<u32>(ws.type), w);
        RON_EXPECT_TRUE(ws.min_age >= 1u && ws.min_age <= 7u);
        RON_EXPECT_TRUE(ws.wonder_points >= 1u && ws.wonder_points <= 5u);
        RON_EXPECT_TRUE(ws.build_ticks >= 200u);
    }

    MemoryArena arena;
    RON_EXPECT_TRUE(arena.init(64ull * 1024ull * 1024ull, 32ull * 1024ull * 1024ull, "s6_wonders").is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(arena, 6001ull).is_ok());
    SimState& st = world.state();

    for (u32 p = 0u; p < 2u; ++p) {
        econ_init_player(st.players[p]);
        st.players[p].alive = 1u;
        st.players[p].current_age = 7u;
        st.techs[p].current_age = 7u;
        st.players[p].stockpile = ResourceBundle::from_units(20000, 20000, 20000, 20000, 20000, 20000);
    }

    // Place 2 cities for P0 and 2 cities for P1
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   0u, BuildingType::CityCenter, Vec2fx{ fx32::from_int(400), fx32::from_int(400) }, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   0u, BuildingType::CityCenter, Vec2fx{ fx32::from_int(600), fx32::from_int(400) }, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   1u, BuildingType::CityCenter, Vec2fx{ fx32::from_int(1400), fx32::from_int(1400) }, true).is_ok());
    buildings_step_tick(st.buildings, st.entities, st.players, st.techs, st.territory_owner);

    // P1 starts building Pyramids (non-instant -> pays full cost)
    const i64 p1_timber_before = st.players[1].stockpile.milli[static_cast<u32>(ResourceType::Timber)];
    auto p1_pyr = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                 1u, BuildingType::Wonder, Vec2fx{ fx32::from_int(1420), fx32::from_int(1400) },
                                 false, nullptr, nullptr, WonderType::Pyramids);
    RON_EXPECT_TRUE(p1_pyr.is_ok());
    const i64 p1_timber_after_spend = st.players[1].stockpile.milli[static_cast<u32>(ResourceType::Timber)];
    RON_EXPECT_TRUE(p1_timber_after_spend < p1_timber_before);

    // P0 completes Pyramids first -> global uniqueness claims Pyramids for P0, cancels P1's Pyramids & refunds 50%
    auto p0_pyr = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                 0u, BuildingType::Wonder, Vec2fx{ fx32::from_int(420), fx32::from_int(400) },
                                 true, nullptr, nullptr, WonderType::Pyramids);
    RON_EXPECT_TRUE(p0_pyr.is_ok());
    RON_EXPECT_TRUE(player_owns_wonder(st.buildings, 0u, WonderType::Pyramids));
    RON_EXPECT_EQ(st.buildings.find_by_uid(p1_pyr.value), INVALID_DENSE_IDX);
    const i64 expected_refund = get_wonder_spec(WonderType::Pyramids).cost.milli[static_cast<u32>(ResourceType::Timber)] / 2LL;
    RON_EXPECT_EQ(st.players[1].stockpile.milli[static_cast<u32>(ResourceType::Timber)], p1_timber_after_spend + expected_refund);

    // P1 cannot start Pyramids again (globally unique)
    RON_EXPECT_TRUE(!building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                    1u, BuildingType::Wonder, Vec2fx{ fx32::from_int(1430), fx32::from_int(1400) },
                                    false, nullptr, nullptr, WonderType::Pyramids).is_ok());

    // P0 builds Colossus (2nd Wonder for 2nd City -> OK), then 3rd Wonder rejected (max 1 Wonder per City)
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   0u, BuildingType::Wonder, Vec2fx{ fx32::from_int(620), fx32::from_int(400) },
                                   true, nullptr, nullptr, WonderType::Colossus).is_ok());
    RON_EXPECT_TRUE(!building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                    0u, BuildingType::Wonder, Vec2fx{ fx32::from_int(440), fx32::from_int(400) },
                                    true, nullptr, nullptr, WonderType::HangingGardens).is_ok());

    // Add more cities for P0 to test Terra Cotta Army, Space Program, Kremlin, Statue of Liberty & Wonder Victory (>= 8 pts)
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   0u, BuildingType::CityCenter, Vec2fx{ fx32::from_int(800), fx32::from_int(400) }, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   0u, BuildingType::CityCenter, Vec2fx{ fx32::from_int(1000), fx32::from_int(400) }, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   0u, BuildingType::Wonder, Vec2fx{ fx32::from_int(820), fx32::from_int(400) },
                                   true, nullptr, nullptr, WonderType::TerraCottaArmy).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   0u, BuildingType::Wonder, Vec2fx{ fx32::from_int(1020), fx32::from_int(400) },
                                   true, nullptr, nullptr, WonderType::SpaceProgram).is_ok());

    buildings_step_tick(st.buildings, st.entities, st.players, st.techs, st.territory_owner);
    // P0 Wonder Points = Pyramids(1) + Colossus(1) + TerraCotta(2) + SpaceProgram(5) = 9 >= 8
    RON_EXPECT_TRUE(st.buildings.player_wonder_points[0] >= WONDER_VICTORY_POINTS_REQUIRED);

    // Space Program reveals entire map for P0
    fow_update_tick(st.fow, st.entities, st.buildings);
    RON_EXPECT_TRUE(st.fow.is_visible(0u, Vec2fx{ fx32::from_int(3800), fx32::from_int(3800) }));

    // Terra Cotta Army spawns free Light Infantry every 30 s (tick 600)
    const u32 spawned_tc = step_wonders_periodic_1hz(st.buildings, st.entities, st.players, 600u);
    RON_EXPECT_EQ(spawned_tc, 1u);

    // Wonder Victory countdown activates
    strategic_evaluate_victory(st.strategic, st.entities, st.buildings, st.players);
    RON_EXPECT_EQ(st.strategic.wonder_victory_player, 0u);
    RON_EXPECT_TRUE(st.strategic.wonder_countdown_ticks > 0u);
}

RON_TEST(Sprint6_SixStackingGovernmentsAndPatriot45sRespawn) {
    MemoryArena arena;
    RON_EXPECT_TRUE(arena.init(64ull * 1024ull * 1024ull, 32ull * 1024ull * 1024ull, "s6_gov").is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(arena, 6002ull).is_ok());
    SimState& st = world.state();

    econ_init_player(st.players[0]);
    st.players[0].alive = 1u;
    st.players[0].current_age = 6u;
    st.techs[0].current_age = 6u;
    st.players[0].stockpile = ResourceBundle::from_units(10000, 10000, 10000, 100, 10000, 10000);

    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   0u, BuildingType::CityCenter, Vec2fx{ fx32::from_int(500), fx32::from_int(500) }, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   0u, BuildingType::Senate, Vec2fx{ fx32::from_int(525), fx32::from_int(500) }, true).is_ok());

    // Choose 1 government from each of the 3 stacking era pairs: Republic, Democracy, Capitalism
    RON_EXPECT_TRUE(senate_choose_government(st.players, st.buildings, st.entities, 0u, GovernmentType::Republic).is_ok());
    RON_EXPECT_TRUE(senate_choose_government(st.players, st.buildings, st.entities, 0u, GovernmentType::Democracy).is_ok());
    const i64 oil_before = st.players[0].stockpile.milli[static_cast<u32>(ResourceType::Oil)];
    RON_EXPECT_TRUE(senate_choose_government(st.players, st.buildings, st.entities, 0u, GovernmentType::Capitalism).is_ok());
    const i64 oil_after = st.players[0].stockpile.milli[static_cast<u32>(ResourceType::Oil)];
    RON_EXPECT_EQ(oil_after - oil_before, 500LL * ECON_MILLI_UNIT);

    // All 3 era pair choices stack simultaneously
    RON_EXPECT_TRUE(player_has_government(st.buildings, st.players[0], 0u, GovernmentType::Republic));
    RON_EXPECT_TRUE(player_has_government(st.buildings, st.players[0], 0u, GovernmentType::Democracy));
    RON_EXPECT_TRUE(player_has_government(st.buildings, st.players[0], 0u, GovernmentType::Capitalism));
    RON_EXPECT_TRUE(!player_has_government(st.buildings, st.players[0], 0u, GovernmentType::Despotism));

    // Switch Classical pair Republic -> Despotism: clears Republic, keeps Democracy + Capitalism
    RON_EXPECT_TRUE(senate_choose_government(st.players, st.buildings, st.entities, 0u, GovernmentType::Despotism).is_ok());
    RON_EXPECT_TRUE(player_has_government(st.buildings, st.players[0], 0u, GovernmentType::Despotism));
    RON_EXPECT_TRUE(!player_has_government(st.buildings, st.players[0], 0u, GovernmentType::Republic));
    RON_EXPECT_TRUE(player_has_government(st.buildings, st.players[0], 0u, GovernmentType::Democracy));
    RON_EXPECT_TRUE(player_has_government(st.buildings, st.players[0], 0u, GovernmentType::Capitalism));

    // Exactly 1 Patriot should be alive; kill it and verify 45 s auto-respawn at Senate
    u32 patriot_count = 0u;
    for (u32 d = 0u; d < st.entities.active_count; ++d) {
        if ((st.entities.flags[d] & EntityFlags::Alive) != 0u && st.entities.archetype_id[d] == ARCHETYPE_PATRIOT) {
            patriot_count++;
            st.entities.hp[d] = 0;
            st.entities.flags[d] |= EntityFlags::PendingDestroy;
        }
    }
    RON_EXPECT_EQ(patriot_count, 1u);
    st.entities.sweep_pending_destroys();

    // First 1 Hz tick starts 45 s countdown; after 45 more 1 Hz ticks Patriot auto-respawns
    RON_EXPECT_EQ(step_patriot_respawn_and_auras_1hz(st.buildings, st.entities, st.players), 0u);
    RON_EXPECT_EQ(st.buildings.patriot_respawn_sec[0], PATRIOT_RESPAWN_SECONDS);
    u32 total_respawned = 0u;
    for (u32 s = 0u; s < PATRIOT_RESPAWN_SECONDS; ++s) {
        total_respawned += step_patriot_respawn_and_auras_1hz(st.buildings, st.entities, st.players);
    }
    RON_EXPECT_EQ(total_respawned, 1u);
    RON_EXPECT_EQ(st.players[0].patriot_alive, 1u);
}

RON_TEST(Sprint6_MerchantRareTradingPostAndScoutRuinsScaling) {
    MemoryArena arena;
    RON_EXPECT_TRUE(arena.init(64ull * 1024ull * 1024ull, 32ull * 1024ull * 1024ull, "s6_merch").is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(arena, 6003ull).is_ok());
    SimState& st = world.state();

    for (u32 p = 0u; p < 2u; ++p) {
        econ_init_player(st.players[p]);
        st.players[p].alive = 1u;
    }
    st.techs[0].science_level = 0u;
    st.techs[1].science_level = 4u; // 2.0x Ruins bonus scaling!

    st.resource_nodes.init();
    // Node 0: RareSilk at (700, 700)
    st.resource_nodes.active_count = 3u;
    st.resource_nodes.pos_xz[0] = Vec2fx{ fx32::from_int(700), fx32::from_int(700) };
    st.resource_nodes.kind[0]   = static_cast<u8>(ResourceNodeKind::RareSilk);
    st.resource_nodes.amount_remaining[0] = 5000u;
    // Node 1 & 2: Two Ancient Ruins at (900, 900) and (1100, 1100)
    st.resource_nodes.pos_xz[1] = Vec2fx{ fx32::from_int(900), fx32::from_int(900) };
    st.resource_nodes.kind[1]   = static_cast<u8>(ResourceNodeKind::AncientRuins);
    st.resource_nodes.amount_remaining[1] = 1u;
    st.resource_nodes.pos_xz[2] = Vec2fx{ fx32::from_int(1100), fx32::from_int(1100) };
    st.resource_nodes.kind[2]   = static_cast<u8>(ResourceNodeKind::AncientRuins);
    st.resource_nodes.amount_remaining[2] = 1u;

    // 1. Spawn Merchant at RareSilk -> unpacks & claims RareSilk
    SpawnParams msp{};
    msp.archetype_id = ARCHETYPE_MERCHANT;
    msp.player_id    = 0u;
    msp.domain       = MovementDomain::Land_Infantry;
    msp.pos          = Vec3fx::from_xz(Vec2fx{ fx32::from_int(705), fx32::from_int(700) }, fx32::zero());
    msp.max_hp       = 90;
    auto mh = st.entities.spawn(msp);
    RON_EXPECT_TRUE(mh.is_ok());

    step_resource_nodes_tick(st.resource_nodes, st.entities, st.players, st.techs, &st.tick_rng, &st.buildings);
    RON_EXPECT_TRUE((st.players[0].rare_res_mask & 1u) != 0u);
    RON_EXPECT_EQ(st.resource_nodes.claimed[0], 1u);

    // Raid kills Merchant -> next tick immediately interrupts Rare Resource claim!
    const u32 md = st.entities.resolve_dense(mh.value);
    st.entities.hp[md] = 0;
    st.entities.flags[md] |= EntityFlags::PendingDestroy;
    st.entities.sweep_pending_destroys();
    step_resource_nodes_tick(st.resource_nodes, st.entities, st.players, st.techs, &st.tick_rng, &st.buildings);
    RON_EXPECT_EQ(st.players[0].rare_res_mask, 0u);
    RON_EXPECT_EQ(st.resource_nodes.claimed[0], 0u);

    // 2. Infantry standing on Ancient Ruins CANNOT claim it (restricted to Scouts & Citizens)
    SpawnParams isp{};
    isp.archetype_id = ARCHETYPE_INFANTRY;
    isp.player_id    = 0u;
    isp.domain       = MovementDomain::Land_Infantry;
    isp.pos          = Vec3fx::from_xz(Vec2fx{ fx32::from_int(902), fx32::from_int(900) }, fx32::zero());
    isp.max_hp       = 100;
    RON_EXPECT_TRUE(st.entities.spawn(isp).is_ok());
    RON_EXPECT_EQ(step_resource_nodes_tick(st.resource_nodes, st.entities, st.players, st.techs, &st.tick_rng, &st.buildings), 0u);
    RON_EXPECT_EQ(st.resource_nodes.claimed[1], 0u);

    // 3. Scout (P0, Science 0) & Scout (P1, Science 4) claim Ruins -> Science 4 gets ~2x burst
    const i64 p0_k0 = st.players[0].stockpile.milli[static_cast<u32>(ResourceType::Knowledge)];
    const i64 p1_k0 = st.players[1].stockpile.milli[static_cast<u32>(ResourceType::Knowledge)];
    SpawnParams sc0{};
    sc0.archetype_id = ARCHETYPE_SCOUT; sc0.player_id = 0u; sc0.domain = MovementDomain::Land_Infantry;
    sc0.pos = Vec3fx::from_xz(Vec2fx{ fx32::from_int(902), fx32::from_int(900) }, fx32::zero()); sc0.max_hp = 85;
    SpawnParams sc1{};
    sc1.archetype_id = ARCHETYPE_SCOUT; sc1.player_id = 1u; sc1.domain = MovementDomain::Land_Infantry;
    sc1.pos = Vec3fx::from_xz(Vec2fx{ fx32::from_int(1102), fx32::from_int(1100) }, fx32::zero()); sc1.max_hp = 85;
    RON_EXPECT_TRUE(st.entities.spawn(sc0).is_ok());
    RON_EXPECT_TRUE(st.entities.spawn(sc1).is_ok());

    DeterministicRng rng0(9999ull), rng1(9999ull);
    // Step with P0 claiming node 1 and P1 claiming node 2
    const u32 claimed = step_resource_nodes_tick(st.resource_nodes, st.entities, st.players, st.techs, &rng0, &st.buildings);
    RON_EXPECT_EQ(claimed, 2u);
    const i64 p0_gain = st.players[0].stockpile.milli[static_cast<u32>(ResourceType::Knowledge)] - p0_k0;
    const i64 p1_gain = st.players[1].stockpile.milli[static_cast<u32>(ResourceType::Knowledge)] - p1_k0;
    RON_EXPECT_TRUE(p0_gain > 100LL * ECON_MILLI_UNIT);
    RON_EXPECT_TRUE(p1_gain > p0_gain); // Science tier 4 (2.0x) beats Science tier 0 (1.0x)
}


// =========================================================================
// Sprint 7: Naval Warfare, Amphibious Transports, Air Sorties & Counter Matrix
// =========================================================================

RON_TEST(Sprint7_FishingBoatAndAmphibiousTransportCycle) {
    MemoryArena arena;
    RON_EXPECT_TRUE(arena.init(64ull * 1024ull * 1024ull, 32ull * 1024ull * 1024ull, "s7_naval").is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(arena, 7001ull).is_ok());
    SimState& st = world.state();

    econ_init_player(st.players[0]);
    st.players[0].alive = 1u;

    // 1. Fishing Boat gathers Food (+4 Food/s)
    SpawnParams fsp{};
    fsp.archetype_id = ARCHETYPE_FISHING_BOAT;
    fsp.player_id    = 0u;
    fsp.domain       = MovementDomain::Naval_Deep;
    fsp.pos          = Vec3fx::from_xz(Vec2fx{ fx32::from_int(300), fx32::from_int(300) }, fx32::zero());
    fsp.max_hp       = 140;
    RON_EXPECT_TRUE(st.entities.spawn(fsp).is_ok());
    const i64 food_before = st.players[0].stockpile.milli[static_cast<u32>(ResourceType::Food)];
    RON_EXPECT_EQ(step_fishing_boats_1hz(st.entities, st.players, nullptr), 1u);
    RON_EXPECT_EQ(st.players[0].stockpile.milli[static_cast<u32>(ResourceType::Food)], food_before + 4LL * ECON_MILLI_UNIT);

    // 2. Naval Transport: embark up to 8 ground units (9th rejected), cross water, disembark onto beach
    SpawnParams tsp{};
    tsp.archetype_id = ARCHETYPE_NAVAL_TRANSPORT;
    tsp.player_id    = 0u;
    tsp.domain       = MovementDomain::Naval_Deep;
    tsp.pos          = Vec3fx::from_xz(Vec2fx{ fx32::from_int(500), fx32::from_int(500) }, fx32::zero());
    tsp.max_hp       = 260;
    auto th = st.entities.spawn(tsp);
    RON_EXPECT_TRUE(th.is_ok());

    EntityHandle soldiers[9]{};
    for (u32 i = 0u; i < 9u; ++i) {
        SpawnParams usp{};
        usp.archetype_id = (i < 4u) ? ARCHETYPE_INFANTRY : ARCHETYPE_CAVALRY;
        usp.player_id    = 0u;
        usp.domain       = (i < 4u) ? MovementDomain::Land_Infantry : MovementDomain::Land_Heavy;
        usp.pos          = Vec3fx::from_xz(Vec2fx{ fx32::from_int(510 + static_cast<i32>(i)), fx32::from_int(505) }, fx32::zero());
        usp.max_hp       = 120;
        auto uh = st.entities.spawn(usp);
        RON_EXPECT_TRUE(uh.is_ok());
        soldiers[i] = uh.value;
    }

    for (u32 i = 0u; i < 8u; ++i) {
        RON_EXPECT_TRUE(transport_embark_unit(st.transports, st.entities, th.value, soldiers[i]));
    }
    // 9th ground unit must be rejected (max capacity 8)
    RON_EXPECT_TRUE(!transport_embark_unit(st.transports, st.entities, th.value, soldiers[8]));
    RON_EXPECT_EQ(st.transports.cargo_count_for(th.value), 8u);
    st.entities.sweep_pending_destroys();

    // Move transport across water to (1200, 1200) and disembark onto beach (1220, 1200)
    const u32 td = st.entities.resolve_dense(th.value);
    RON_EXPECT_TRUE(td != INVALID_DENSE_IDX);
    st.entities.curr_pos[td] = Vec3fx::from_xz(Vec2fx{ fx32::from_int(1200), fx32::from_int(1200) }, fx32::zero());
    const u32 landed = transport_disembark_all(st.transports, st.entities, th.value, Vec2fx{ fx32::from_int(1220), fx32::from_int(1200) }, nullptr);
    RON_EXPECT_EQ(landed, 8u);
    RON_EXPECT_EQ(st.transports.cargo_count_for(th.value), 0u);
}

RON_TEST(Sprint7_SubmarineStealthFighterInterceptAndCounterMatrix) {
    // 1. Verify full 10x10 Combined-Arms Counter Matrix key matchups
    RON_EXPECT_EQ(get_counter_multiplier_pct(UnitClass::HeavyInf,  UnitClass::Cavalry),     160);
    RON_EXPECT_EQ(get_counter_multiplier_pct(UnitClass::Cavalry,   UnitClass::LightInf),    150);
    RON_EXPECT_EQ(get_counter_multiplier_pct(UnitClass::Cavalry,   UnitClass::Siege),       150);
    RON_EXPECT_EQ(get_counter_multiplier_pct(UnitClass::LightInf,  UnitClass::HeavyInf),    145);
    RON_EXPECT_EQ(get_counter_multiplier_pct(UnitClass::Siege,     UnitClass::Building),    250);
    RON_EXPECT_EQ(get_counter_multiplier_pct(UnitClass::AntiAir,   UnitClass::Air),         220);
    RON_EXPECT_EQ(get_counter_multiplier_pct(UnitClass::Submarine, UnitClass::CapitalShip), 200);

    MemoryArena arena;
    RON_EXPECT_TRUE(arena.init(64ull * 1024ull * 1024ull, 32ull * 1024ull * 1024ull, "s7_combat").is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(arena, 7002ull).is_ok());
    SimState& st = world.state();

    for (u32 p = 0u; p < 2u; ++p) {
        econ_init_player(st.players[p]);
        st.players[p].alive = 1u;
        st.players[p].current_age = 7u;
        st.techs[p].current_age = 7u;
        st.techs[p].unlocked_mask = ~0ull;
        st.players[p].stockpile = ResourceBundle::from_units(10000, 10000, 10000, 10000, 10000, 10000);
    }

    // 2. Submarine stealth vs Infantry (undetected) vs Destroyer/Warship sonar (detected)
    SpawnParams sub_sp{};
    sub_sp.archetype_id = ARCHETYPE_SUBMARINE; sub_sp.player_id = 1u; sub_sp.domain = MovementDomain::Naval_Deep;
    sub_sp.pos = Vec3fx::from_xz(Vec2fx{ fx32::from_int(800), fx32::from_int(800) }, fx32::zero()); sub_sp.max_hp = 260;
    auto sub_h = st.entities.spawn(sub_sp);
    RON_EXPECT_TRUE(sub_h.is_ok());

    SpawnParams inf_sp{};
    inf_sp.archetype_id = ARCHETYPE_INFANTRY; inf_sp.player_id = 0u; inf_sp.domain = MovementDomain::Land_Infantry;
    inf_sp.pos = Vec3fx::from_xz(Vec2fx{ fx32::from_int(830), fx32::from_int(800) }, fx32::zero()); inf_sp.max_hp = 100;
    RON_EXPECT_TRUE(st.entities.spawn(inf_sp).is_ok());

    world.spatial_grid().build(st.entities);
    fow_update_tick(st.fow, st.entities, st.buildings);
    const u32 sub_d = st.entities.resolve_dense(sub_h.value);
    RON_EXPECT_TRUE(is_entity_stealth(st.entities, sub_d));
    RON_EXPECT_TRUE(!can_player_detect_entity(st.entities, world.spatial_grid(), st.fow, 0u, sub_d));

    // Add Destroyer/Warship within 100 m -> sonar detects Submarine!
    SpawnParams dd_sp{};
    dd_sp.archetype_id = ARCHETYPE_WARSHIP; dd_sp.player_id = 0u; dd_sp.domain = MovementDomain::Naval_Deep;
    dd_sp.pos = Vec3fx::from_xz(Vec2fx{ fx32::from_int(880), fx32::from_int(800) }, fx32::zero()); dd_sp.max_hp = 380;
    RON_EXPECT_TRUE(st.entities.spawn(dd_sp).is_ok());
    world.spatial_grid().build(st.entities);
    fow_update_tick(st.fow, st.entities, st.buildings);
    RON_EXPECT_TRUE(can_player_detect_entity(st.entities, world.spatial_grid(), st.fow, 0u, sub_d));

    // 3. Fighter air-superiority intercept aura engages enemy Bomber at 125 m with 1.8x damage & fuel drain
    SpawnParams ftr_sp{};
    ftr_sp.archetype_id = ARCHETYPE_FIGHTER; ftr_sp.player_id = 0u; ftr_sp.domain = MovementDomain::Air_High_Sortie;
    ftr_sp.pos = Vec3fx::from_xz(Vec2fx{ fx32::from_int(2000), fx32::from_int(2000) }, fx32::zero());
    ftr_sp.max_hp = 320; ftr_sp.max_capacitor = AIRCRAFT_MAX_FUEL;
    auto ftr_h = st.entities.spawn(ftr_sp);
    RON_EXPECT_TRUE(ftr_h.is_ok());

    SpawnParams bmb_sp{};
    bmb_sp.archetype_id = ARCHETYPE_BOMBER; bmb_sp.player_id = 1u; bmb_sp.domain = MovementDomain::Air_High_Sortie;
    bmb_sp.pos = Vec3fx::from_xz(Vec2fx{ fx32::from_int(2120), fx32::from_int(2000) }, fx32::zero());
    bmb_sp.max_hp = 280; bmb_sp.max_capacitor = AIRCRAFT_MAX_FUEL;
    auto bmb_h = st.entities.spawn(bmb_sp);
    RON_EXPECT_TRUE(bmb_h.is_ok());

    world.spatial_grid().build(st.entities);
    CombatTickStats cstats{};
    step_unit_weapons_tick(st.projectiles, st.entities, world.spatial_grid(), cstats, &st.strategic, st.players, nullptr);
    RON_EXPECT_TRUE(st.projectiles.active_count >= 1u);
    const u32 ftr_d = st.entities.resolve_dense(ftr_h.value);
    RON_EXPECT_TRUE(st.entities.capacitor_energy[ftr_d] < AIRCRAFT_MAX_FUEL);

    // 4. Airbase hangar capacity (6 aircraft per Airbase)
    auto ab_res = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                 0u, BuildingType::Airbase, Vec2fx{ fx32::from_int(400), fx32::from_int(400) }, true);
    RON_EXPECT_TRUE(ab_res.is_ok());
    for (u32 q = 0u; q < AIRBASE_MAX_AIRCRAFT; ++q) {
        RON_EXPECT_TRUE(building_enqueue_train(st.buildings, st.players, st.techs, ab_res.value, 0u, ARCHETYPE_FIGHTER).is_ok());
    }
    // 7th aircraft rejected by Airbase hangar capacity
    RON_EXPECT_TRUE(!building_enqueue_train(st.buildings, st.players, st.techs, ab_res.value, 0u, ARCHETYPE_FIGHTER).is_ok());
}


// =========================================================================
// Sprint 8: Terrain-Aware 4-Tier AI, 4-Player 20-Min Soak & LZ4 Snapshot
// =========================================================================

RON_TEST(Sprint8_TerrainAwareAi4TiersAndFullRoNMacro) {
    EngineMemory mem;
    RON_CHECK(mem.init_all(1).is_ok());
    JobSystem js;
    RON_CHECK(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, 8001ull).is_ok());
    SimState& st = world.state();

    const u8 diffs[4] = {
        static_cast<u8>(AiDifficulty::Easy),
        static_cast<u8>(AiDifficulty::Moderate),
        static_cast<u8>(AiDifficulty::Tough),
        static_cast<u8>(AiDifficulty::Tougher)
    };
    const Vec2fx caps[4] = {
        Vec2fx{ fx32::from_int(500),  fx32::from_int(500)  },
        Vec2fx{ fx32::from_int(3500), fx32::from_int(500)  },
        Vec2fx{ fx32::from_int(500),  fx32::from_int(3500) },
        Vec2fx{ fx32::from_int(3500), fx32::from_int(3500) }
    };
    for (u32 p = 0u; p < 4u; ++p) {
        econ_init_player(st.players[p]);
        st.players[p].alive = 1u;
        st.players[p].ai_difficulty = diffs[p];
        st.players[p].stockpile = ResourceBundle::from_units(1500, 1500, 1000, 200, 1000, 600);
        RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                       static_cast<u8>(p), BuildingType::CityCenter, caps[p], true).is_ok());
    }
    resource_nodes_populate(st.resource_nodes, 8001ull, caps, 4u);
    buildings_step_tick(st.buildings, st.entities, st.players, st.techs, st.territory_owner);

    u32 total_cmds[4]{};
    for (u32 t = 0u; t < 40u; ++t) {
        for (u8 p = 0u; p < 4u; ++p) {
            total_cmds[p] += ai_step_3tier_readonly(world.state(), p, world.state().current_tick + 1u, world.command_bus(), nullptr);
        }
        world.step_tick(js);
    }
    js.shutdown();

    RON_EXPECT_TRUE(total_cmds[0] >= 1u);
    RON_EXPECT_TRUE(total_cmds[3] >= total_cmds[0]);
}

RON_TEST(Sprint8_FourPlayer20MinDeterminismSoakAndLz4Snapshot) {
    // 4-player headless AI match for 20 minutes (24,000 ticks @ 20 Hz) across two independent runs
    constexpr u32 SOAK_TICKS = 24000u;
    constexpr u64 SOAK_SEED  = 0x20260808ull;

    auto run_soak = [&](u64& out_hash, double& out_lz4_ms, u64& out_reload_hash) {
        EngineMemory mem;
        RON_CHECK(mem.init_all(1).is_ok());
        JobSystem js;
        RON_CHECK(js.init(1, &mem).is_ok());

        SimWorld world;
        RON_EXPECT_TRUE(world.init(mem.match, SOAK_SEED).is_ok());
        SimState& st = world.state();

        const Vec2fx caps[4] = {
            Vec2fx{ fx32::from_int(600),  fx32::from_int(600)  },
            Vec2fx{ fx32::from_int(3400), fx32::from_int(600)  },
            Vec2fx{ fx32::from_int(600),  fx32::from_int(3400) },
            Vec2fx{ fx32::from_int(3400), fx32::from_int(3400) }
        };
        for (u32 p = 0u; p < 4u; ++p) {
            econ_init_player(st.players[p]);
            st.players[p].alive = 1u;
            st.players[p].ai_difficulty = static_cast<u8>(p % 4u);
            st.players[p].nation_id = static_cast<u8>(p % 4u);
            RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                           static_cast<u8>(p), BuildingType::CityCenter, caps[p], true).is_ok());
        }
        resource_nodes_populate(st.resource_nodes, SOAK_SEED, caps, 4u);

        for (u32 t = 0u; t < SOAK_TICKS; ++t) {
            if (world.state().strategic.match_over == 0u) {
                for (u8 p = 0u; p < 4u; ++p) {
                    (void)ai_step_3tier_readonly(world.state(), p, world.state().current_tick + 1u, world.command_bus(), nullptr);
                }
            }
            world.step_tick(js);
        }
        js.shutdown();

        out_hash = world.compute_state_hash();

        MemoryArena snap_arena;
        MemoryArena scratch_arena;
        RON_EXPECT_TRUE(snap_arena.init(16ull * 1024ull * 1024ull, 8ull * 1024ull * 1024ull, "s8_lz4").is_ok());
        RON_EXPECT_TRUE(scratch_arena.init(16ull * 1024ull * 1024ull, 8ull * 1024ull * 1024ull, "s8_scr").is_ok());

        const u64 t0 = clock_now_ns();
        auto saved = world.save_snapshot_lz4(snap_arena);
        RON_EXPECT_TRUE(saved.is_ok());
        auto loaded = world.load_snapshot_lz4(saved.value, scratch_arena);
        RON_EXPECT_TRUE(loaded.is_ok());
        const u64 t1 = clock_now_ns();
        out_lz4_ms = static_cast<double>(t1 - t0) / 1.0e6;
        out_reload_hash = world.compute_state_hash();
    };

    u64 hash_a = 0ull, reload_a = 0ull;
    u64 hash_b = 0ull, reload_b = 0ull;
    double lz4_ms_a = 0.0, lz4_ms_b = 0.0;
    run_soak(hash_a, lz4_ms_a, reload_a);
    run_soak(hash_b, lz4_ms_b, reload_b);

    std::printf("  [SOAK] 4P_24000t = 0x%016llx (LZ4 save+load: %.2f ms)\n",
                static_cast<unsigned long long>(hash_a), lz4_ms_a);
    RON_EXPECT_EQ(hash_a, hash_b);
    RON_EXPECT_EQ(hash_a, reload_a);
    RON_EXPECT_EQ(hash_b, reload_b);
#if defined(NDEBUG)
    RON_EXPECT_TRUE(lz4_ms_a < 25.0);
#endif
}

} // namespace ron
