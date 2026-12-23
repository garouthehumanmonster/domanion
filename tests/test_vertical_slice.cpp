// DOMINION 2026 — Vertical Slice Behavioral & Reset Determinism Tests (Ticket T1.2 / VS-11)

#include "test_framework.hpp"
#include "app/app_state.hpp"
#include "core/arena.hpp"
#include "core/job_system.hpp"
#include "sim/sim_world.hpp"

namespace ron {

namespace {

void seed_20v20_clash(SimWorld& world) {
    static constexpr u16 K_SQUAD[20] = {
        0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
        3u, 3u, 3u, 3u,
        1u, 1u, 1u, 1u,
        2u, 2u,
        ARCHETYPE_GENERAL,
        ARCHETYPE_SUPPLY_WAGON
    };
    const fx32 cx = fx32::from_int(1000);
    const fx32 cz = fx32::from_int(1000);
    const fx32 half_sep = fx32::from_int(36);
    for (u8 pid = 0u; pid < 2u; ++pid) {
        const i32 side = (pid == 0u) ? -1 : 1;
        const fx32 base_x = fx32::from_raw(cx.raw + side * half_sep.raw);
        world.state().players[pid].alive = 1u;
        for (u32 i = 0u; i < 20u; ++i) {
            const u16 arch = K_SQUAD[i];
            const UnitTrainSpec& us = get_unit_train_spec(arch);
            const i32 row = static_cast<i32>(i / 5u) - 2;
            const i32 col = static_cast<i32>(i % 5u) - 2;
            SpawnParams sp{};
            sp.archetype_id  = arch;
            sp.player_id     = pid;
            sp.domain        = us.domain;
            sp.pos           = Vec3fx{
                fx32::from_raw(base_x.raw + side * row * fx32::from_int(4).raw),
                fx32::zero(),
                fx32::from_raw(cz.raw + col * fx32::from_int(4).raw)
            };
            sp.move_speed    = us.move_speed;
            sp.radius        = us.radius_m;
            sp.max_hp        = us.max_hp;
            sp.max_capacitor = us.max_capacitor;
            const Result<EntityHandle> res = world.entities().spawn(sp);
            RON_EXPECT_TRUE(res.is_ok());
            if (!res.is_ok()) continue;

            SimCommand cmd{};
            cmd.execute_tick = 1u;
            cmd.player_id    = pid;
            cmd.type         = CommandType::AttackMove;
            cmd.subject      = res.value;
            cmd.target_xz    = Vec2fx{cx, fx32::from_raw(cz.raw + col * fx32::from_int(2).raw)};
            RON_EXPECT_TRUE(world.command_bus().enqueue(cmd).is_ok());
        }
    }
}

u32 count_alive_units(const EntityStore& es) {
    u32 alive = 0u;
    for (u32 d = 0u; d < es.active_count; ++d) {
        if ((es.flags[d] & EntityFlags::Alive) != 0u) alive++;
    }
    return alive;
}

} // namespace

RON_TEST(VS_20v20CombatThroughUnifiedTick) {
    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all(1).is_ok());
    JobSystem js;
    RON_EXPECT_TRUE(js.init(1, &mem).is_ok());

    SimWorld world;
    RON_EXPECT_TRUE(world.init(mem.match, 2026077ull).is_ok());
    seed_20v20_clash(world);
    const u32 initial_alive = count_alive_units(world.entities());
    RON_EXPECT_EQ(initial_alive, 40u);

    MatchTickConfig cfg{};
    cfg.ruleset        = MatchRuleset::VerticalSlice_AncientClassical;
    cfg.active_players = 2u;
    cfg.enable_ai      = false;
    MatchTickOutput out{};

    u32 total_events = 0u;
    for (u32 t = 0u; t < 300u; ++t) {
        out = MatchTickOutput{};
        world.step_match_tick(js, cfg, out);
        total_events += out.combat_stats.event_count;
    }

    const u32 final_alive = count_alive_units(world.entities());
    RON_EXPECT_EQ(world.state().current_tick, 300u);
    RON_EXPECT_TRUE(total_events > 0u);
    RON_EXPECT_TRUE(final_alive < initial_alive);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(VS_ResetDeterminismHashIdentical) {
    EngineMemory mem;
    RON_EXPECT_TRUE(mem.init_all(1).is_ok());
    JobSystem js;
    RON_EXPECT_TRUE(js.init(1, &mem).is_ok());

    MatchTickConfig cfg{};
    cfg.ruleset        = MatchRuleset::VerticalSlice_AncientClassical;
    cfg.active_players = 2u;
    cfg.enable_ai      = false;

    u64 hashes[2]{};
    for (int run = 0; run < 2; ++run) {
        mem.match.reset();
        SimWorld world;
        RON_EXPECT_TRUE(world.init(mem.match, 991234ull).is_ok());
        seed_20v20_clash(world);
        for (u32 t = 0u; t < 120u; ++t) {
            MatchTickOutput out{};
            world.step_match_tick(js, cfg, out);
        }
        hashes[run] = world.compute_state_hash();
    }

    RON_EXPECT_EQ(hashes[0], hashes[1]);

    js.shutdown();
    mem.shutdown_all();
}

RON_TEST(VS_AppUiStateModalMutex) {
    app::AppUiState st{};
    RON_EXPECT_TRUE(st.is_main_menu());
    RON_EXPECT_TRUE(st.has_blocking_ui());
    RON_EXPECT_TRUE(st.sim_paused_by_ui());

    st.screen = app::ScreenState::InMatch;
    st.close_all_overlays();
    RON_EXPECT_TRUE(!st.has_blocking_ui());
    RON_EXPECT_TRUE(!st.sim_paused_by_ui());

    st.open_modal(app::OverlayModal::Pause);
    RON_EXPECT_TRUE(st.is_modal(app::OverlayModal::Pause));
    RON_EXPECT_TRUE(st.has_blocking_ui());
    RON_EXPECT_TRUE(st.sim_paused_by_ui());

    st.toggle_modal(app::OverlayModal::Tech);
    RON_EXPECT_TRUE(!st.is_modal(app::OverlayModal::Pause));
    RON_EXPECT_TRUE(st.is_modal(app::OverlayModal::Tech));
    RON_EXPECT_TRUE(st.has_blocking_ui());

    st.toggle_modal(app::OverlayModal::Tech);
    RON_EXPECT_TRUE(st.modal == app::OverlayModal::None);
    RON_EXPECT_TRUE(!st.has_blocking_ui());

    st.open_modal(app::OverlayModal::Diplomacy);
    st.paused = true;
    st.close_all_overlays();
    RON_EXPECT_TRUE(st.modal == app::OverlayModal::None);
    RON_EXPECT_TRUE(!st.has_blocking_ui());
    RON_EXPECT_TRUE(st.sim_paused_by_ui());
    st.paused = false;
    RON_EXPECT_TRUE(!st.sim_paused_by_ui());
}

} // namespace ron
