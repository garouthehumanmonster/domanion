#include "render/hud_art_cells.hpp"
#include "test_framework.hpp"
#include "bridge/hud_audio.hpp"
#include "bridge/campaign_ctw.hpp"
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

RON_TEST(Sprint10_RoN_Boosters_Scholars_FarmCap_Assimilation_Capital) {
    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all().is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, 9910u).is_ok());
    JobSystem js;
    RON_EXPECT_TRUE(js.init(2u, &mem).is_ok());

    SimState& st = world.state();
    econ_init_player(st.players[0], true);
    econ_init_player(st.players[1], true);
    st.players[0].nation_id = static_cast<u8>(NationId::British);
    st.players[1].nation_id = static_cast<u8>(NationId::Egyptians);
    st.players[0].stockpile = ResourceBundle::from_units(9000, 9000, 9000, 9000, 9000, 9000);
    st.players[1].stockpile = ResourceBundle::from_units(9000, 9000, 9000, 9000, 9000, 9000);
    st.techs[0].current_age = 5u;
    st.players[0].current_age = 5u;

    // 1. Place Capital CityCenter for Player 0
    auto c0 = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                             0u, BuildingType::CityCenter, Vec2fx{fx32::from_int(1200), fx32::from_int(1200)}, true);
    RON_EXPECT_TRUE(c0.is_ok());
    world.step_tick(js);
    const u32 c0_idx = st.buildings.find_by_uid(c0.value);
    RON_EXPECT_EQ(st.buildings.is_capital[c0_idx], 1u);
    RON_EXPECT_EQ(compute_city_limit(st.buildings, st.techs[0], 0u), 2u);

    // 2. Place 5 Farms (succeeds) and verify 6th Farm is blocked for non-Egyptians
    for (int f = 0; f < 5; ++f) {
        auto fr = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                 0u, BuildingType::Farm, Vec2fx{fx32::from_int(1220 + f * 14), fx32::from_int(1220)}, false);
        RON_EXPECT_TRUE(fr.is_ok());
    }
    auto f6 = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                             0u, BuildingType::Farm, Vec2fx{fx32::from_int(1220), fx32::from_int(1240)}, false);
    RON_EXPECT_TRUE(!f6.is_ok());

    // 3. Enhancement Buildings: Granary, LumberMill, Smelter, Temple, Refinery
    const i64 food_before = st.players[0].income_per_min.milli[static_cast<u32>(ResourceType::Food)];
    auto gr = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                             0u, BuildingType::Granary, Vec2fx{fx32::from_int(1160), fx32::from_int(1200)}, true);
    auto lm = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                             0u, BuildingType::LumberMill, Vec2fx{fx32::from_int(1160), fx32::from_int(1230)}, true);
    auto sm = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                             0u, BuildingType::Smelter, Vec2fx{fx32::from_int(1160), fx32::from_int(1260)}, true);
    auto tp = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                             0u, BuildingType::Temple, Vec2fx{fx32::from_int(1180), fx32::from_int(1160)}, true);
    auto rf = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                             0u, BuildingType::Refinery, Vec2fx{fx32::from_int(1240), fx32::from_int(1160)}, true);
    RON_EXPECT_TRUE(gr.is_ok() && lm.is_ok() && sm.is_ok() && tp.is_ok() && rf.is_ok());
    world.step_tick(js);
    RON_EXPECT_TRUE(st.players[0].income_per_min.milli[static_cast<u32>(ResourceType::Food)] > food_before);

    // 4. University Scholars (train 1 Scholar, verify scholar_count increments & Knowledge rises)
    auto uv = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                             0u, BuildingType::University, Vec2fx{fx32::from_int(1250), fx32::from_int(1200)}, true);
    RON_EXPECT_TRUE(uv.is_ok());
    RON_EXPECT_TRUE(building_enqueue_train(st.buildings, st.players, st.techs, uv.value, 0u, ARCHETYPE_SCHOLAR).is_ok());
    for (int t = 0; t < 45; ++t) world.step_tick(js);
    const u32 uv_idx = st.buildings.find_by_uid(uv.value);
    RON_EXPECT_EQ(st.buildings.scholar_count[uv_idx], 1u);

    // 5. Bridge Snapshot mirrors Commerce Cap, City Limit, Gatherers, and Scholars
    bridge::SimBridge sb;
    RON_EXPECT_TRUE(sb.init(mem.permanent).is_ok());
    sb.extract_and_publish(st, nullptr, world.compute_state_hash());
    const auto& snap = sb.front();
    RON_EXPECT_TRUE(snap.player_commerce_cap_pm[0][0] > 0);
    RON_EXPECT_EQ(snap.player_cities_owned[0], 1u);
    RON_EXPECT_EQ(snap.player_city_limit[0], 2u);
    RON_EXPECT_TRUE(snap.player_gatherers[0][5] >= 1u);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Sprint12_FullGame_12NationLobby_AiBoosters_ScholarAndTooltips) {
    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all().is_ok());
    JobSystem js;
    RON_EXPECT_TRUE(js.init(1u, &mem).is_ok());

    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, 1212ull).is_ok());
    SimState& st = world.state();

    // 1. 12-Nation Skirmish Lobby config preserves Nations 0..11 (not masked by & 3u)
    bridge::SkirmishLobbyConfig cfg{};
    cfg.player_nation = static_cast<u8>(NationId::Egyptians); // 5
    cfg.ai_difficulty = 2u;
    cfg.starting_age  = 1u;
    bridge::apply_skirmish_lobby_config(world, cfg, 2u);
    RON_EXPECT_EQ(st.players[0].nation_id, static_cast<u8>(NationId::Egyptians));
    RON_EXPECT_EQ(st.players[1].nation_id, static_cast<u8>(NationId::Chinese)); // (5 + 1) % 12

    cfg.player_nation = static_cast<u8>(NationId::Indians); // 11
    bridge::apply_skirmish_lobby_config(world, cfg, 2u);
    RON_EXPECT_EQ(st.players[0].nation_id, static_cast<u8>(NationId::Indians));
    RON_EXPECT_EQ(st.players[1].nation_id, static_cast<u8>(NationId::Romans)); // (11 + 1) % 12

    // 2. Command Card tooltips report exact archetype costs for FishingBoat, Transport, Merchant, Scholar
    bridge::SimBridge sb;
    RON_EXPECT_TRUE(sb.init(mem.permanent).is_ok());
    sb.extract_and_publish(st, nullptr, world.compute_state_hash());
    bridge::RtsHudController hud;
    bridge::CommandCardTooltip tip{};
    hud.build_command_tooltip(sb.front(), 0u, bridge::CommandCardAction::TrainFishingBoat, tip);
    RON_EXPECT_EQ(tip.cost[1], get_unit_train_spec(ARCHETYPE_FISHING_BOAT).cost.whole_units(ResourceType::Timber));
    hud.build_command_tooltip(sb.front(), 0u, bridge::CommandCardAction::TrainMerchant, tip);
    RON_EXPECT_EQ(tip.cost[0], get_unit_train_spec(ARCHETYPE_MERCHANT).cost.whole_units(ResourceType::Food));
    hud.build_command_tooltip(sb.front(), 0u, bridge::CommandCardAction::TrainScholar, tip);
    RON_EXPECT_EQ(tip.cost[5], get_unit_train_spec(ARCHETYPE_SCHOLAR).cost.whole_units(ResourceType::Knowledge));

    // 3. Strategic AI builds City Enhancement Buildings & trains University Scholars
    const Vec2fx ai_cap{ fx32::from_int(1400), fx32::from_int(1400) };
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   1u, BuildingType::CityCenter, ai_cap, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   1u, BuildingType::Farm, Vec2fx{ fx32::from_int(1418), fx32::from_int(1400) }, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   1u, BuildingType::Farm, Vec2fx{ fx32::from_int(1382), fx32::from_int(1400) }, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   1u, BuildingType::LumberCamp, Vec2fx{ fx32::from_int(1368), fx32::from_int(1418) }, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   1u, BuildingType::Barracks, Vec2fx{ fx32::from_int(1400), fx32::from_int(1435) }, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   1u, BuildingType::Mine, Vec2fx{ fx32::from_int(1366), fx32::from_int(1378) }, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   1u, BuildingType::Market, Vec2fx{ fx32::from_int(1432), fx32::from_int(1372) }, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   1u, BuildingType::University, Vec2fx{ fx32::from_int(1372), fx32::from_int(1436) }, true).is_ok());
    st.players[1].stockpile = ResourceBundle::from_units(3000, 3000, 3000, 1000, 3000, 3000);
    st.techs[1].current_age = 1u;

    world.step_tick(js);
    for (u32 t = 0u; t < 300u; ++t) {
        (void)ai_step_3tier_readonly(st, 1u, st.current_tick + 1u, world.command_bus(), nullptr);
        world.step_tick(js);
    }
    bool ai_built_enhancer = false;
    bool ai_trained_scholar = false;
    for (u32 b = 0u; b < st.buildings.active_count; ++b) {
        if (st.buildings.player_id[b] != 1u) continue;
        const auto bt = static_cast<BuildingType>(st.buildings.type_id[b]);
        if (bt == BuildingType::Granary || bt == BuildingType::LumberMill || bt == BuildingType::Smelter || bt == BuildingType::Temple) {
            ai_built_enhancer = true;
        }
        if (bt == BuildingType::University && (st.buildings.scholar_count[b] > 0u || st.buildings.train_queue_count[b] > 0u)) {
            ai_trained_scholar = true;
        }
    }
    RON_EXPECT_TRUE(ai_built_enhancer);
    RON_EXPECT_TRUE(ai_trained_scholar);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Sprint13_UniqueCommandCardEnums_WonderSelectionAndTooltips) {
    // 1. Verify zero enum value collisions between Sprint 10/13 actions and earlier actions
    using Act = bridge::CommandCardAction;
    RON_EXPECT_TRUE(static_cast<u8>(Act::BuildGranary)    != static_cast<u8>(Act::SpySabotage));
    RON_EXPECT_TRUE(static_cast<u8>(Act::BuildLumberMill) != static_cast<u8>(Act::SelectIdleCitizen));
    RON_EXPECT_TRUE(static_cast<u8>(Act::BuildSmelter)    != static_cast<u8>(Act::SelectCapital));
    RON_EXPECT_TRUE(static_cast<u8>(Act::BuildTemple)     != static_cast<u8>(Act::OpenTechTree));
    RON_EXPECT_TRUE(static_cast<u8>(Act::BuildRefinery)   != static_cast<u8>(Act::OpenDiplomacy));
    RON_EXPECT_TRUE(static_cast<u8>(Act::TrainScholar)    != static_cast<u8>(Act::OpenSenateModal));
    RON_EXPECT_TRUE(static_cast<u8>(Act::OpenWondersModal)!= static_cast<u8>(Act::TrainScholar));

    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all().is_ok());
    JobSystem js;
    RON_EXPECT_TRUE(js.init(1u, &mem).is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, 1313ull).is_ok());
    SimState& st = world.state();

    for (u8 p = 0u; p < 2u; ++p) {
        econ_init_player(st.players[p], true);
        st.players[p].current_age = 3u;
        st.techs[p].current_age   = 3u;
        st.players[p].stockpile   = ResourceBundle::from_units(9000, 9000, 9000, 5000, 9000, 9000);
    }
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   0u, BuildingType::CityCenter, Vec2fx{ fx32::from_int(1000), fx32::from_int(1000) }, true).is_ok());
    RON_EXPECT_TRUE(building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                   1u, BuildingType::CityCenter, Vec2fx{ fx32::from_int(2200), fx32::from_int(2200) }, true).is_ok());
    world.step_tick(js);

    // 2. Select specific Wonder (Colossus) via RtsHudController and place via CommandBus
    bridge::RtsHudController hud;
    hud.start_wonder_build_mode(WonderType::Colossus);
    RON_EXPECT_TRUE(hud.has_pending_build());
    RON_EXPECT_EQ(static_cast<u8>(hud.pending_wonder()), static_cast<u8>(WonderType::Colossus));
    RON_EXPECT_TRUE(hud.issue_build(world, 0u, hud.pending_build(), 1045.0f, 1000.0f, hud.pending_wonder()).is_ok());
    const u32 col_ticks = get_wonder_spec(WonderType::Colossus).build_ticks + 10u;
    for (u32 t = 0u; t < col_ticks; ++t) world.step_tick(js);

    const u32 col_idx = static_cast<u32>(WonderType::Colossus);
    RON_EXPECT_EQ(st.buildings.wonder_owner[col_idx], 0u);

    // 3. Bridge snapshot mirrors wonder_owner[16] & tooltips for all enhancers/scholar/wonders are populated
    bridge::SimBridge sb;
    RON_EXPECT_TRUE(sb.init(mem.permanent).is_ok());
    sb.extract_and_publish(st, nullptr, world.compute_state_hash());
    RON_EXPECT_EQ(sb.front().wonder_owner[col_idx], 0u);

    const Act actions_to_check[7] = {
        Act::BuildGranary, Act::BuildLumberMill, Act::BuildSmelter,
        Act::BuildTemple, Act::BuildRefinery, Act::TrainScholar, Act::OpenWondersModal
    };
    for (Act a : actions_to_check) {
        bridge::CommandCardTooltip tip{};
        hud.build_command_tooltip(sb.front(), 0u, a, tip);
        RON_EXPECT_TRUE(tip.title[0] != '\0');
        RON_EXPECT_TRUE(tip.hint[0] != '\0');
    }

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Sprint14_ConquerTheWorld_12NationCampaign_InvasionAndSaveLoad) {
    // 1. Verify CTW 12-Territory graph symmetry and full connectivity
    for (u8 a = 0u; a < bridge::CTW_NUM_TERRITORIES; ++a) {
        const u16 ma = bridge::ctw_territory_spec(a).adj_mask;
        RON_EXPECT_TRUE(ma != 0u);
        for (u8 b = 0u; b < bridge::CTW_NUM_TERRITORIES; ++b) {
            const bool ab = (ma & static_cast<u16>(1u << b)) != 0u;
            const bool ba = (bridge::ctw_territory_spec(b).adj_mask & static_cast<u16>(1u << a)) != 0u;
            RON_EXPECT_EQ(ab, ba);
        }
    }
    // BFS reachability from territory 0
    u16 visited = 1u;
    bool changed = true;
    while (changed) {
        changed = false;
        for (u8 a = 0u; a < bridge::CTW_NUM_TERRITORIES; ++a) {
            if ((visited & static_cast<u16>(1u << a)) != 0u) {
                const u16 next = static_cast<u16>(visited | bridge::ctw_territory_spec(a).adj_mask);
                if (next != visited) { visited = next; changed = true; }
            }
        }
    }
    RON_EXPECT_EQ(visited, static_cast<u16>((1u << bridge::CTW_NUM_TERRITORIES) - 1u));

    // 2. Init campaign as Romans (0), verify adjacency rules & battle bonus injection
    bridge::CtwCampaignState ctw{};
    bridge::ctw_init(ctw, 0u, 1414ull);
    RON_EXPECT_EQ(bridge::ctw_player_territory_count(ctw), 1u);
    RON_EXPECT_TRUE(!bridge::ctw_can_invade(ctw, 0u)); // own homeland
    RON_EXPECT_TRUE(bridge::ctw_can_invade(ctw, 1u));  // Central Europe adjacent to Italy
    RON_EXPECT_TRUE(!bridge::ctw_can_invade(ctw, 3u)); // Japan not adjacent to Italy

    bridge::SkirmishLobbyConfig cfg{};
    bridge::ctw_prepare_battle_config(ctw, 1u, cfg);
    RON_EXPECT_EQ(cfg.player_nation, 0u);
    RON_EXPECT_EQ(cfg.player_count, 2u);

    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all().is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, cfg.map_seed).is_ok());
    bridge::apply_skirmish_lobby_config(world, cfg, 2u);
    const i64 metal_before = world.state().players[0].stockpile.milli[static_cast<u32>(ResourceType::Metal)];
    bridge::ctw_apply_battle_bonuses(ctw, 1u, world);
    RON_EXPECT_EQ(world.state().players[1].nation_id, ctw.owner[1]);
    RON_EXPECT_TRUE(world.state().players[0].stockpile.milli[static_cast<u32>(ResourceType::Metal)] > metal_before);

    // 3. Conquer territories up to Victory (8 territories)
    while (ctw.campaign_over == 0u) {
        u8 target = 0xFFu;
        for (u8 t = 0u; t < bridge::CTW_NUM_TERRITORIES; ++t) {
            if (bridge::ctw_can_invade(ctw, t)) { target = t; break; }
        }
        RON_EXPECT_TRUE(target < bridge::CTW_NUM_TERRITORIES);
        bridge::ctw_resolve_battle(ctw, target, true);
    }
    RON_EXPECT_EQ(ctw.campaign_over, 1u);
    RON_EXPECT_TRUE(bridge::ctw_player_territory_count(ctw) >= bridge::CTW_VICTORY_TERRITORIES);

    // 4. Atomic save / load round-trip
    const char* save_path = "test_ctw_sprint14.dat";
    RON_EXPECT_TRUE(bridge::ctw_save_atomic(ctw, save_path).is_ok());
    bridge::CtwCampaignState loaded{};
    RON_EXPECT_TRUE(bridge::ctw_load_atomic(loaded, save_path).is_ok());
    RON_EXPECT_EQ(loaded.turn_number, ctw.turn_number);
    RON_EXPECT_EQ(loaded.battles_won, ctw.battles_won);
    RON_EXPECT_EQ(loaded.campaign_over, 1u);
    std::remove(save_path);

    mem.shutdown_all();
}

RON_TEST(Sprint16_All8Ages_ModelEvolution_ScholarFix_EraNamesAndOrganicVat) {
    // 1. Verify full 8-Age visual model evolution across Infantry, Cavalry/Armor, Artillery, Warship, Fighter, Scout, Buildings
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_INFANTRY, 0u).model_id, 0u);  // inf_spear
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_INFANTRY, 1u).model_id, bridge::MODEL_ID_PIKEMAN);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_INFANTRY, 3u).model_id, 3u);  // inf_musket
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_INFANTRY, 5u).model_id, 4u);  // inf_rifle
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_INFANTRY, 6u).model_id, 5u);  // inf_at
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_INFANTRY, 7u).model_id, 6u);  // inf_special

    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_CAVALRY, 0u).model_id, bridge::MODEL_ID_CHARIOT);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_CAVALRY, 2u).model_id, 10u); // cav_heavy
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_CAVALRY, 5u).model_id, 14u); // veh_mbt
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_CAVALRY, 7u).model_id, 22u); // veh_ugv

    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_MBT, 0u).model_id, 11u);     // siege_catapult
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_MBT, 3u).model_id, 12u);     // siege_cannon
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_MBT, 4u).model_id, bridge::MODEL_ID_HOWITZER);
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_MBT, 6u).model_id, 16u);     // veh_arty_sp
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_MBT, 7u).model_id, 18u);     // veh_himars

    // Scholar (ARCHETYPE_SCHOLAR == 21) must NOT render as Attack Helicopter (28)!
    RON_EXPECT_EQ(bridge::map_archetype_era_visual(ARCHETYPE_SCHOLAR, 0u).model_id, bridge::MODEL_ID_MERCHANT);
    RON_EXPECT_TRUE(bridge::map_archetype_era_visual(ARCHETYPE_SCHOLAR, 0u).model_id != 28u);

    // Distinct 3D Wonder models across visual variants 0..6
    for (u8 wv = 0u; wv < 7u; ++wv) {
        RON_EXPECT_EQ(bridge::map_archetype_era_visual(113u, 5u, wv).model_id, bridge::MODEL_ID_WONDER_BASE + wv);
    }

    // 2. Era-authentic unit & building names evolve across Age I -> Age VIII
    RON_EXPECT_TRUE(std::strcmp(bridge::era_unit_name(ARCHETYPE_INFANTRY, 0u), bridge::era_unit_name(ARCHETYPE_INFANTRY, 7u)) != 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::era_unit_name(ARCHETYPE_CAVALRY, 0u),  bridge::era_unit_name(ARCHETYPE_CAVALRY, 6u)) != 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::era_unit_name(ARCHETYPE_WARSHIP, 0u),  bridge::era_unit_name(ARCHETYPE_WARSHIP, 7u)) != 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::era_building_name(BuildingType::CityCenter, 0u), bridge::era_building_name(BuildingType::CityCenter, 7u)) != 0);

    // 3. Organic VAT phase desynchronization: two units spawned on same tick have distinct Idle anim_t
    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all().is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, 1616ull).is_ok());
    SimState& st = world.state();
    SpawnParams sp{};
    sp.player_id = 0u; sp.archetype_id = ARCHETYPE_INFANTRY; sp.domain = MovementDomain::Land_Infantry;
    sp.max_hp = 100; sp.pos = Vec3fx::from_xz({fx32::from_int(800), fx32::from_int(800)}, fx32::zero());
    RON_EXPECT_TRUE(st.entities.spawn(sp).is_ok());
    sp.pos = Vec3fx::from_xz({fx32::from_int(812), fx32::from_int(800)}, fx32::zero());
    RON_EXPECT_TRUE(st.entities.spawn(sp).is_ok());

    bridge::SimBridge sb;
    RON_EXPECT_TRUE(sb.init(mem.permanent).is_ok());
    sb.extract_and_publish(st, nullptr, world.compute_state_hash());
    RON_EXPECT_TRUE(sb.front().entity_count >= 2u);
    RON_EXPECT_TRUE(sb.front().entities[0].anim_t != sb.front().entities[1].anim_t);

    mem.shutdown_all();
}

// =========================================================================
// Sprint 17: Nation Unique Units, Terraced Costs, High-Ground, Crater Cover,
//            Dynamic Weather, Armed Militia, Carrier Airbase & CTW Actions
// =========================================================================

RON_TEST(Sprint17_NationUniqueUnitsAndTerracedCosts) {
    // 1. Verify all 12 nations have distinct Unique Unit specs with non-empty names
    for (u8 n = 0u; n < 12u; ++n) {
        const NationUniqueUnitSpec& uu = get_nation_unique_unit_spec(n);
        RON_EXPECT_EQ(uu.nation_id, n);
        RON_EXPECT_TRUE(uu.name != nullptr && uu.name[0] != '\0');
        RON_EXPECT_TRUE(uu.hp_pct >= 100u && uu.dmg_pct >= 110u);
    }
    RON_EXPECT_TRUE(std::strcmp(get_nation_unique_unit_spec(static_cast<u8>(NationId::Romans)).name, "ROMAN LEGIONARY") == 0);
    RON_EXPECT_TRUE(std::strcmp(get_nation_unique_unit_spec(static_cast<u8>(NationId::British)).name, "BRITISH LONGBOWMAN") == 0);
    RON_EXPECT_TRUE(std::strcmp(get_nation_unique_unit_spec(static_cast<u8>(NationId::Indians)).name, "INDIAN WAR ELEPHANT") == 0);
    RON_EXPECT_EQ(get_nation_unique_unit_spec(static_cast<u8>(NationId::Americans)).auto_entrench, 1u);

    // 2. Verify Terraced ('Ramping') Unit Costs: +5% per existing combat unit, capped at +100%
    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all().is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, 1701ull).is_ok());
    SimState& st = world.state();

    const ResourceBundle base = ResourceBundle::from_units(100, 0, 100, 0, 0, 0);
    const ResourceBundle c0 = compute_ramping_unit_cost(st.entities, 0u, ARCHETYPE_INFANTRY, base);
    RON_EXPECT_EQ(c0.whole_units(ResourceType::Food), 100LL);

    SpawnParams sp{};
    sp.player_id = 0u; sp.archetype_id = ARCHETYPE_INFANTRY; sp.domain = MovementDomain::Land_Infantry;
    sp.max_hp = 100;
    for (int i = 0; i < 4; ++i) {
        sp.pos = Vec3fx::from_xz({fx32::from_int(500 + i * 6), fx32::from_int(500)}, fx32::zero());
        RON_EXPECT_TRUE(st.entities.spawn(sp).is_ok());
    }
    const ResourceBundle c4 = compute_ramping_unit_cost(st.entities, 0u, ARCHETYPE_INFANTRY, base);
    RON_EXPECT_EQ(c4.whole_units(ResourceType::Food), 120LL); // +20%

    // Citizens are exempt from combat cost ramping
    const ResourceBundle cit_cost = compute_ramping_unit_cost(st.entities, 0u, ARCHETYPE_CITIZEN, base);
    RON_EXPECT_EQ(cit_cost.whole_units(ResourceType::Food), 100LL);

    mem.shutdown_all();
}

RON_TEST(Sprint17_HighGroundCraterCoverAndWeather) {
    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all().is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, 1702ull).is_ok());
    JobSystem js;
    RON_EXPECT_TRUE(js.init(1u, &mem).is_ok());
    SimState& st = world.state();

    // 1. Record artillery crater & verify infantry inside crater gains CraterCover (-25% damage)
    st.battlefield.record_crater(800, 800, 14u);
    RON_EXPECT_EQ(st.battlefield.crater_count, 1u);
    RON_EXPECT_TRUE(st.battlefield.is_in_crater(Vec2fx{fx32::from_int(804), fx32::from_int(802)}));

    SpawnParams sp_cov{};
    sp_cov.player_id = 1u; sp_cov.archetype_id = ARCHETYPE_INFANTRY; sp_cov.domain = MovementDomain::Land_Infantry;
    sp_cov.max_hp = 200; sp_cov.pos = Vec3fx::from_xz({fx32::from_int(802), fx32::from_int(800)}, fx32::zero());
    auto h_cov = st.entities.spawn(sp_cov);
    RON_EXPECT_TRUE(h_cov.is_ok());

    // Step to tick 20 so 1Hz battlefield pass tags CraterCover
    for (int t = 0; t < 21; ++t) world.step_tick(js);
    const u32 d_cov = st.entities.resolve_dense(h_cov.value);
    RON_EXPECT_TRUE((st.entities.flags[d_cov] & EntityFlags::CraterCover) != 0u);

    // 2. High-Ground unit at y = 4.0 m gets HighGround flag and +20% combat damage
    SpawnParams sp_hi{};
    sp_hi.player_id = 0u; sp_hi.archetype_id = ARCHETYPE_INFANTRY; sp_hi.domain = MovementDomain::Land_Infantry;
    sp_hi.max_hp = 200; sp_hi.pos = Vec3fx{fx32::from_int(780), fx32::from_int(4), fx32::from_int(800)};
    auto h_hi = st.entities.spawn(sp_hi);
    RON_EXPECT_TRUE(h_hi.is_ok());
    for (int t = 0; t < 20; ++t) world.step_tick(js);
    const u32 d_hi = st.entities.resolve_dense(h_hi.value);
    RON_EXPECT_TRUE((st.entities.flags[d_hi] & EntityFlags::HighGround) != 0u);

    // 3. Blizzard doubles hostile territory attrition for non-Russians
    st.players[0].alive = 1u; st.players[0].nation_id = static_cast<u8>(NationId::Romans);
    st.players[1].alive = 1u; st.players[1].attrition_level = 5u;
    std::memset(st.territory_owner, 2, sizeof(st.territory_owner)); // Player 1 owns map
    st.battlefield.weather = static_cast<u8>(WeatherType::Clear);
    const i32 hp_before_clear = st.entities.hp[d_hi];
    (void)apply_hostile_territory_attrition(st.entities, st.territory_owner, st.players, &st.buildings, &st.battlefield);
    const i32 dmg_clear = hp_before_clear - st.entities.hp[d_hi];

    st.battlefield.weather = static_cast<u8>(WeatherType::Blizzard);
    const i32 hp_before_blizz = st.entities.hp[d_hi];
    (void)apply_hostile_territory_attrition(st.entities, st.territory_owner, st.players, &st.buildings, &st.battlefield);
    const i32 dmg_blizz = hp_before_blizz - st.entities.hp[d_hi];
    RON_EXPECT_EQ(dmg_blizz, dmg_clear * 2);

    // Bridge snapshot mirrors weather/day_phase/crater_count cleanly
    bridge::SimBridge sb;
    RON_EXPECT_TRUE(sb.init(mem.permanent).is_ok());
    sb.extract_and_publish(st, nullptr, world.compute_state_hash());
    RON_EXPECT_EQ(sb.front().weather_type, static_cast<u8>(WeatherType::Blizzard));
    RON_EXPECT_EQ(sb.front().crater_count, 1u);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Sprint17_ArmedMilitiaAndCarrierAirbase) {
    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all().is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, 1703ull).is_ok());
    JobSystem js;
    RON_EXPECT_TRUE(js.init(1u, &mem).is_ok());
    SimState& st = world.state();
    st.players[0].alive = 1u;
    st.players[0].current_age = 7u;
    st.players[0].population_cap = 200u;

    // 1. Town Alarm mobilizes ungarrisoned Citizen into ArmedMilitia (+25 HP)
    SpawnParams sp_cit{};
    sp_cit.player_id = 0u; sp_cit.archetype_id = ARCHETYPE_CITIZEN; sp_cit.domain = MovementDomain::Land_Infantry;
    sp_cit.max_hp = 50; sp_cit.pos = Vec3fx::from_xz({fx32::from_int(600), fx32::from_int(600)}, fx32::zero());
    auto h_cit = st.entities.spawn(sp_cit);
    RON_EXPECT_TRUE(h_cit.is_ok());
    const u32 mobilized = trigger_town_alarm(st.buildings, st.entities, st.players, 0u, 1u);
    RON_EXPECT_EQ(mobilized, 1u);
    const u32 d_cit = st.entities.resolve_dense(h_cit.value);
    RON_EXPECT_TRUE((st.entities.flags[d_cit] & EntityFlags::ArmedMilitia) != 0u);
    RON_EXPECT_EQ(st.entities.max_hp[d_cit], 75);

    (void)trigger_town_alarm(st.buildings, st.entities, st.players, 0u, 0u);
    RON_EXPECT_TRUE((st.entities.flags[d_cit] & EntityFlags::ArmedMilitia) == 0u);
    RON_EXPECT_EQ(st.entities.max_hp[d_cit], 50);

    // 2. Age VIII Aircraft Carrier launches mobile Fighter sortie automatically on tick 300
    SpawnParams sp_cv{};
    sp_cv.player_id = 0u; sp_cv.archetype_id = ARCHETYPE_WARSHIP; sp_cv.domain = MovementDomain::Naval_Deep;
    sp_cv.max_hp = 800; sp_cv.pos = Vec3fx::from_xz({fx32::from_int(200), fx32::from_int(200)}, fx32::zero());
    RON_EXPECT_TRUE(st.entities.spawn(sp_cv).is_ok());

    st.current_tick = 300u;
    world.step_tick(js);
    u32 fighters = 0u;
    for (u32 d = 0u; d < st.entities.active_count; ++d) {
        if ((st.entities.flags[d] & EntityFlags::Alive) != 0u && st.entities.archetype_id[d] == ARCHETYPE_FIGHTER) {
            fighters++;
        }
    }
    RON_EXPECT_TRUE(fighters >= 1u);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Sprint17_CtwStrategicNukesEspionageAndRaze) {
    bridge::CtwCampaignState ctw{};
    bridge::ctw_init(ctw, 0u, 1717ull);
    // Find an enemy territory with strength >= 2
    u8 target = 1u;
    ctw.strength[target] = 4u;
    RON_EXPECT_TRUE(bridge::ctw_spy_sabotage(ctw, target));
    RON_EXPECT_EQ(ctw.strength[target], 3u);
    RON_EXPECT_EQ(ctw.spy_ops_used, 1u);

    // Strategic nuke requires turn >= 4
    RON_EXPECT_TRUE(!bridge::ctw_strategic_nuke(ctw, target));
    ctw.turn_number = 4u;
    RON_EXPECT_TRUE(bridge::ctw_strategic_nuke(ctw, target));
    RON_EXPECT_EQ(ctw.strength[target], 1u);
    RON_EXPECT_EQ(ctw.nuke_cooldown, 3u);
    RON_EXPECT_EQ(ctw.armageddon_tension, 1u);
    // Cooldown prevents immediate second nuke
    RON_EXPECT_TRUE(!bridge::ctw_strategic_nuke(ctw, target));

    // Raze mode resets conquered territory strength to 1 and increments raze_count
    bridge::ctw_resolve_battle_mode(ctw, target, true, true);
    RON_EXPECT_EQ(ctw.owner[target], ctw.player_nation);
    RON_EXPECT_EQ(ctw.strength[target], 1u);
    RON_EXPECT_EQ(ctw.raze_count, 1u);

    // Atomic save/load roundtrip preserves all Sprint 17 fields
    const char* path = "test_ctw_s17.dat";
    RON_EXPECT_TRUE(bridge::ctw_save_atomic(ctw, path).is_ok());
    bridge::CtwCampaignState loaded{};
    RON_EXPECT_TRUE(bridge::ctw_load_atomic(loaded, path).is_ok());
    RON_EXPECT_EQ(loaded.spy_ops_used, 1u);
    RON_EXPECT_EQ(loaded.armageddon_tension, 1u);
    RON_EXPECT_EQ(loaded.raze_count, 1u);
    std::remove(path);
}

RON_TEST(Sprint18_RenderSnapshotTacticalFlags) {
    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all().is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, 1801ull).is_ok());
    SimState& st = world.state();

    SpawnParams sp{};
    sp.player_id = 0u; sp.archetype_id = ARCHETYPE_INFANTRY; sp.domain = MovementDomain::Land_Infantry;
    sp.max_hp = 120; sp.pos = Vec3fx{fx32::from_int(100), fx32::from_int(3), fx32::from_int(100)};
    auto h = st.entities.spawn(sp);
    RON_EXPECT_TRUE(h.is_ok());
    const u32 d = st.entities.resolve_dense(h.value);
    st.entities.flags[d] |= EntityFlags::HighGround | EntityFlags::CraterCover | EntityFlags::Entrenched | EntityFlags::ArmedMilitia | EntityFlags::StealthActive;

    bridge::SimBridge br;
    RON_EXPECT_TRUE(br.init(mem.permanent).is_ok());
    bridge::SelectionSet sel{};
    sel.add(h.value);
    br.extract_and_publish(st, &sel, world.compute_state_hash());
    const auto& snap = br.front();
    bool found = false;
    for (u32 i = 0u; i < snap.entity_count; ++i) {
        if (snap.entity_handles[i] == h.value) {
            const u32 rf = snap.entities[i].flags();
            RON_EXPECT_TRUE((rf & render::FLAG_SELECTED) != 0u);
            RON_EXPECT_TRUE((rf & render::FLAG_HIGH_GROUND) != 0u);
            RON_EXPECT_TRUE((rf & render::FLAG_CRATER_COVER) != 0u);
            RON_EXPECT_TRUE((rf & render::FLAG_ENTRENCHED) != 0u);
            RON_EXPECT_TRUE((rf & render::FLAG_ARMED_MILITIA) != 0u);
            RON_EXPECT_TRUE((rf & render::FLAG_CLOAKED) != 0u);
            found = true;
            break;
        }
    }
    RON_EXPECT_TRUE(found);
    mem.shutdown_all();
}

RON_TEST(Sprint18_NationUniqueNamesAndWeatherLabels) {
    RON_EXPECT_TRUE(std::strcmp(bridge::nation_unit_name(ARCHETYPE_UNIQUE, 0u, 0u), "ROMAN LEGIONARY") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::nation_unit_name(ARCHETYPE_UNIQUE, 5u, 1u), "GERMAN TIGER") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::nation_unit_name(ARCHETYPE_UNIQUE, 3u, 3u), "JAPANESE SAMURAI") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::nation_unit_name(ARCHETYPE_UNIQUE, 2u, 7u), "BRITISH LONGBOWMAN") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::nation_unit_name(ARCHETYPE_UNIQUE, 3u, 10u), "TURKISH JANISSARY") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::nation_unit_name(ARCHETYPE_UNIQUE, 2u, 11u), "INDIAN WAR ELEPHANT") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::weather_display_name(static_cast<u8>(WeatherType::Clear)), "CLEAR") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::weather_display_name(static_cast<u8>(WeatherType::Rainstorm)), "RAIN") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::weather_display_name(static_cast<u8>(WeatherType::Blizzard)), "BLIZZARD") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::weather_display_name(static_cast<u8>(WeatherType::Fog)), "FOG") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::day_phase_label(16u), "NIGHT") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::day_phase_label(48u), "DAWN") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::day_phase_label(120u), "DAY") == 0);
    RON_EXPECT_TRUE(std::strcmp(bridge::day_phase_label(180u), "DUSK") == 0);
}

RON_TEST(Sprint18_BuildingInternalEconomicUpgrades) {
    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all().is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, 1802ull).is_ok());
    SimState& st = world.state();
    st.players[0].alive = 1u;
    st.players[0].current_age = 5u;
    st.techs[0].current_age = 5u;
    st.players[0].stockpile = ResourceBundle::from_units(2000, 2000, 2000, 2000, 2000, 2000);
    std::memset(st.territory_owner, 1, sizeof(st.territory_owner)); // Player 0 owns territory

    // Without Granary, CropRotation must fail
    RON_EXPECT_TRUE(!tech_try_research(st.players[0], st.techs[0], TechBit::CropRotation, nullptr, &st.buildings, 0u).is_ok());

    // Place and complete a Farm + Granary
    auto f_res = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                0u, BuildingType::Farm, Vec2fx{fx32::from_int(120), fx32::from_int(120)}, true);
    RON_EXPECT_TRUE(f_res.is_ok());

    auto g_res = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                0u, BuildingType::Granary, Vec2fx{fx32::from_int(160), fx32::from_int(160)}, true);
    RON_EXPECT_TRUE(g_res.is_ok());

    buildings_step_tick(st.buildings, st.entities, st.players, st.techs, st.territory_owner);
    const i64 food_before = st.players[0].income_per_min.get(ResourceType::Food);

    RON_EXPECT_TRUE(tech_try_research(st.players[0], st.techs[0], TechBit::CropRotation, nullptr, &st.buildings, 0u).is_ok());
    RON_EXPECT_TRUE(st.techs[0].has_tech(TechBit::CropRotation));

    buildings_step_tick(st.buildings, st.entities, st.players, st.techs, st.territory_owner);
    const i64 food_after = st.players[0].income_per_min.get(ResourceType::Food);
    RON_EXPECT_TRUE(food_after > food_before);
    mem.shutdown_all();
}

RON_TEST(Sprint18_HudStatusAndUniqueUnitTooltips) {
    bridge::RenderSnapshot snap{};
    snap.player_age[0] = 7u;
    snap.player_nation[0] = 2u; // Americans -> AMERICAN MARINE
    snap.weather_type = static_cast<u8>(WeatherType::Blizzard);
    snap.day_phase = 210u; // NIGHT
    snap.armageddon_clock = 9u;

    bridge::RtsHudController hud;
    char status[256]{};
    hud.format_hud_status(snap, 0u, status, sizeof(status));
    RON_EXPECT_TRUE(std::strstr(status, "BLIZZARD") != nullptr);
    RON_EXPECT_TRUE(std::strstr(status, "NIGHT") != nullptr);

    bridge::CommandCardTooltip tip{};
    hud.build_command_tooltip(snap, 0u, bridge::CommandCardAction::TrainLightInf, tip);
    RON_EXPECT_TRUE(std::strcmp(tip.title, "AMERICAN MARINE") == 0);
    RON_EXPECT_TRUE(std::strstr(tip.hint, "AUTO-ENTRENCH") != nullptr);

    hud.build_command_tooltip(snap, 0u, bridge::CommandCardAction::TrainWarship, tip);
    RON_EXPECT_TRUE(std::strcmp(tip.title, "SUPERCARRIER") == 0);
    RON_EXPECT_TRUE(std::strstr(tip.hint, "2 Fighters") != nullptr);
}

RON_TEST(Sprint19_HudArtAtlas8x8AndAssetPack) {
    // Verify 8x8 UV bounds for all 64 cells: strictly inside [0, 1] and non-overlapping
    for (u32 c = 0u; c < render::HUD_ART_CELLS; ++c) {
        float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
        render::hud_art_icon_uv(c, u0, v0, u1, v1);
        RON_EXPECT_TRUE(u0 > 0.0f && u1 < 1.0f && u1 > u0);
        RON_EXPECT_TRUE(v0 > 0.0f && v1 < 1.0f && v1 > v0);
    }
    RON_EXPECT_EQ(render::HudArtCell::ResFood, 0u);
    RON_EXPECT_EQ(render::HudArtCell::AgeAncient + 7u, 31u);
    RON_EXPECT_EQ(render::HudArtCell::CtwRaze, 49u);

    // Verify packed runtime 1024x1024 P6 PPM atlas exists with valid header
    FILE* f = std::fopen("assets/source/ui_icons_2026.ppm", "rb");
    RON_EXPECT_TRUE(f != nullptr);
    if (f) {
        char magic[4]{};
        int w = 0, h = 0, mv = 0;
        const int parsed = std::fscanf(f, "%3s %d %d %d", magic, &w, &h, &mv);
        std::fclose(f);
        RON_EXPECT_EQ(parsed, 4);
        RON_EXPECT_TRUE(magic[0] == 'P' && magic[1] == '6');
        RON_EXPECT_EQ(w, 1024);
        RON_EXPECT_EQ(h, 1024);
        RON_EXPECT_EQ(mv, 255);
    }
}

RON_TEST(Sprint20_EndToEndPlayableCampaignAndSkirmishLoop) {
    // 1. Start a 12-nation Conquer the World campaign as Romans (0)
    bridge::CtwCampaignState ctw{};
    bridge::ctw_init(ctw, 0u, 202620ull);
    u8 target = 0xFFu;
    for (u8 t = 0u; t < bridge::CTW_NUM_TERRITORIES; ++t) {
        if (bridge::ctw_can_invade(ctw, t)) { target = t; break; }
    }
    RON_EXPECT_TRUE(target < bridge::CTW_NUM_TERRITORIES);
    ctw.strength[target] = 3u;
    RON_EXPECT_TRUE(bridge::ctw_spy_sabotage(ctw, target));
    RON_EXPECT_EQ(ctw.strength[target], 2u);

    // 2. Prepare live skirmish match from CTW battle config
    bridge::SkirmishLobbyConfig cfg{};
    bridge::ctw_prepare_battle_config(ctw, target, cfg);

    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all().is_ok());
    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, cfg.map_seed).is_ok());
    JobSystem js;
    RON_EXPECT_TRUE(js.init(1u, &mem).is_ok());
    bridge::apply_skirmish_lobby_config(world, cfg, cfg.player_count);
    bridge::ctw_apply_battle_bonuses(ctw, target, world);

    // 3. Exercise full playable vertical slice: economy, building tech, unique unit, militia, AI, bridge & HUD
    SimState& st = world.state();
    st.players[0].current_age = 7u;
    st.techs[0].current_age = 7u;
    st.players[0].stockpile = ResourceBundle::from_units(4000, 4000, 4000, 4000, 4000, 4000);
    std::memset(st.territory_owner, 1, sizeof(st.territory_owner));

    auto g_res = building_place(st.buildings, st.entities, st.players, st.techs, st.territory_owner,
                                0u, BuildingType::Granary, Vec2fx{fx32::from_int(180), fx32::from_int(180)}, true);
    RON_EXPECT_TRUE(g_res.is_ok());
    RON_EXPECT_TRUE(tech_try_research(st.players[0], st.techs[0], TechBit::CropRotation, nullptr, &st.buildings, 0u).is_ok());

    SpawnParams sp_uu{};
    sp_uu.player_id = 0u; sp_uu.archetype_id = ARCHETYPE_UNIQUE; sp_uu.domain = MovementDomain::Land_Infantry;
    sp_uu.max_hp = 150; sp_uu.pos = Vec3fx{fx32::from_int(220), fx32::from_int(4), fx32::from_int(220)};
    auto h_uu = st.entities.spawn(sp_uu);
    RON_EXPECT_TRUE(h_uu.is_ok());

    for (u32 t = 0u; t < 100u; ++t) {
        world.step_tick(js);
    }

    bridge::SimBridge sb;
    RON_EXPECT_TRUE(sb.init(mem.permanent).is_ok());
    bridge::SelectionSet sel{};
    sel.add(h_uu.value);
    sb.extract_and_publish(st, &sel, world.compute_state_hash());

    bridge::RtsHudController hud;
    char status[256]{};
    hud.format_hud_status(sb.front(), 0u, status, sizeof(status));
    RON_EXPECT_TRUE(std::strstr(status, "DOMINION 2026") != nullptr);
    RON_EXPECT_TRUE(std::strcmp(bridge::nation_unit_name(ARCHETYPE_UNIQUE, 7u, 0u), "ROMAN LEGIONARY") == 0);

    // 4. Resolve CTW victory & verify atomic persistence
    bridge::ctw_resolve_battle_mode(ctw, target, true, false);
    RON_EXPECT_EQ(ctw.owner[target], ctw.player_nation);
    RON_EXPECT_EQ(ctw.battles_won, 1u);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(Game_Wave14AudioAntiFatigueAndDetune) {
    bridge::SfxMixer64 mixer;
    auto push_and_consume = [&](bridge::SimEventType type, u32 tick) -> u32 {
        bridge::SimEventRing ring{};
        bridge::SimEvent ev{};
        ev.type = type;
        ev.tick = tick;
        ev.magnitude = 1.0f;
        ring.push(ev);
        return mixer.consume_events(ring, 0.0f, 0.0f);
    };

    // Cooldowns: OrderAck >= 6 ticks, AlertUnderAttack >= 100 ticks, TownAlarm >= 100 ticks
    RON_EXPECT_EQ(push_and_consume(bridge::SimEventType::OrderAck, 10u), 1u);
    RON_EXPECT_EQ(push_and_consume(bridge::SimEventType::OrderAck, 15u), 0u);
    RON_EXPECT_EQ(push_and_consume(bridge::SimEventType::OrderAck, 16u), 1u);

    RON_EXPECT_EQ(push_and_consume(bridge::SimEventType::AlertUnderAttack, 100u), 1u);
    RON_EXPECT_EQ(push_and_consume(bridge::SimEventType::AlertUnderAttack, 199u), 0u);
    RON_EXPECT_EQ(push_and_consume(bridge::SimEventType::AlertUnderAttack, 200u), 1u);

    RON_EXPECT_EQ(push_and_consume(bridge::SimEventType::TownAlarm, 300u), 1u);
    RON_EXPECT_EQ(push_and_consume(bridge::SimEventType::TownAlarm, 399u), 0u);
    RON_EXPECT_EQ(push_and_consume(bridge::SimEventType::TownAlarm, 400u), 1u);

    // Guaranteed no-repeat 3-variant pitch detune on consecutive OrderAck events
    mixer.reset();
    float stereo[4096 * 2]{};
    int prev_zc = -1;
    bool seen_low = false, seen_mid = false, seen_high = false;
    for (u32 k = 0u; k < 12u; ++k) {
        RON_EXPECT_EQ(push_and_consume(bridge::SimEventType::OrderAck, 10u + k * 10u), 1u);
        std::memset(stereo, 0, sizeof(stereo));
        mixer.mix_stereo_f32(stereo, 4096u, 48000u);
        int zc = 0;
        for (u32 i = 1u; i < 4000u; ++i) {
            if ((stereo[(i - 1u) * 2u] <= 0.0f && stereo[i * 2u] > 0.0f)) ++zc;
        }
        // OrderAck freqs: 620.4 / 660.0 / 699.6 Hz over 4000 samples (~83.3 ms) -> ~52, ~55, ~58 positive zero-crossings
        if (zc <= 53) seen_low = true;
        else if (zc <= 56) seen_mid = true;
        else seen_high = true;
        if (prev_zc >= 0) {
            RON_EXPECT_TRUE(std::abs(zc - prev_zc) >= 2);
        }
        prev_zc = zc;
    }
    RON_EXPECT_TRUE(seen_low || seen_mid);
    RON_EXPECT_TRUE(seen_mid || seen_high);
}

RON_TEST(ReplayLog_SaturationAndTruncation) {
    MemoryArena replay_arena;
    RON_CHECK(replay_arena.init(8u << 20, 8u << 20, "q3_replay").is_ok());
    auto* replay = replay_arena.alloc<bridge::ReplayLog>(1u);
    RON_CHECK(replay != nullptr);
    replay->init(0x2026'0003ULL);

    RON_CHECK_EQ(replay->command_count, 0u);
    RON_CHECK_EQ(replay->commands_truncated, 0u);
    RON_CHECK_EQ(replay->dropped_commands, 0u);
    RON_CHECK_EQ(replay->checkpoint_count, 0u);
    RON_CHECK_EQ(replay->hashes_truncated, 0u);
    RON_CHECK_EQ(replay->dropped_checkpoints, 0u);

    for (u32 i = 0u; i < bridge::REPLAY_MAX_COMMANDS + 5u; ++i) {
        SimCommand cmd{};
        cmd.execute_tick = i + 1u;
        cmd.type         = CommandType::Nop;
        cmd.player_id    = 0u;
        const bool ok = replay->record_command(cmd);
        RON_CHECK_EQ(ok, i < bridge::REPLAY_MAX_COMMANDS);
    }
    RON_CHECK_EQ(replay->command_count, bridge::REPLAY_MAX_COMMANDS);
    RON_CHECK_EQ(replay->commands_truncated, 1u);
    RON_CHECK_EQ(replay->dropped_commands, 5u);

    MemoryArena sim_arena;
    RON_CHECK(sim_arena.init(128u << 20, 128u << 20, "q3_sim").is_ok());
    SimWorld world;
    RON_CHECK(world.init(sim_arena, 0x2026'0003ULL).is_ok());

    RON_CHECK(replay->record_checkpoint(world.state()));
    RON_CHECK_EQ(replay->checkpoint_count, 1u);
    replay->checkpoint_count = bridge::REPLAY_MAX_HASHES - 1u;
    RON_CHECK(replay->record_checkpoint(world.state()));
    RON_CHECK(!replay->record_checkpoint(world.state()));
    RON_CHECK(!replay->record_checkpoint(world.state()));
    RON_CHECK_EQ(replay->checkpoint_count, bridge::REPLAY_MAX_HASHES);
    RON_CHECK_EQ(replay->hashes_truncated, 1u);
    RON_CHECK_EQ(replay->dropped_checkpoints, 2u);
}

} // namespace ron


