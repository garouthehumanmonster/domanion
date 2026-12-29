#include "bridge/replay_save.hpp"
#include "core/arena.hpp"
#include "core/clock.hpp"
#include "core/job_system.hpp"
#include "sim/strategic_ai.hpp"
#include "sim/warfare_fow.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

ron::Result<void> init_skirmish_world(
    ron::SimWorld& world,
    ron::MemoryArena& arena,
    ron::u64 seed,
    ron::u8 players) noexcept
{
    auto init_res = world.init(arena, seed);
    if (!init_res.is_ok()) return init_res;

    for (ron::u32 pid = 0u; pid < ron::MAX_PLAYERS; ++pid) {
        if (pid >= players) {
            world.state().players[pid].alive = 0u;
            continue;
        }
        const ron::i32 angle_bam = static_cast<ron::i32>((pid * 65536u) / players);
        const ron::Vec2fx offset = ron::Vec2fx::from_angle(
            ron::Angle16{ static_cast<ron::u16>(angle_bam) },
            ron::fx32::from_int(700));
        const ron::Vec2fx cap_pos{
            ron::fx32::from_int(2048) + offset.x,
            ron::fx32::from_int(2048) + offset.z
        };
        (void)ron::building_place(
            world.state().buildings, world.entities(),
            world.state().players, world.state().techs, world.state().territory_owner,
            static_cast<ron::u8>(pid), ron::BuildingType::CityCenter, cap_pos, true);
        (void)ron::building_place(
            world.state().buildings, world.entities(),
            world.state().players, world.state().techs, world.state().territory_owner,
            static_cast<ron::u8>(pid), ron::BuildingType::Barracks,
            { cap_pos.x + ron::fx32::from_int(30), cap_pos.z }, true);
    }
    return ron::Result<void>::ok();
}

ron::u32 step_skirmish_tick(
    ron::SimWorld& world,
    ron::JobSystem& js,
    ron::u8 players,
    ron::CombatTickStats& cstats,
    ron::WarfareTickStats& wstats) noexcept
{
    ron::u32 cmds = 0u;
    for (ron::u8 pid = 0u; pid < players; ++pid) {
        cmds += ron::ai_step_3tier_readonly(
            world.state(), pid, world.state().current_tick, world.command_bus());
    }
    ron::step_unit_weapons_tick(world.state().projectiles, world.entities(), world.spatial_grid(), cstats);
    ron::step_modern_warfare_tick(world.entities(), world.state().projectiles, world.spatial_grid(), world.state().current_tick, wstats);
    world.step_tick(js);
    if ((world.state().current_tick % 20u) == 0u) {
        (void)ron::apply_hostile_territory_attrition(world.entities(), world.state().territory_owner, world.state().players);
        ron::fow_update_tick(world.state().fow, world.entities(), world.state().buildings);
        ron::strategic_evaluate_victory(world.state().strategic, world.entities(), world.state().buildings, world.state().players);
    }
    return cmds;
}

ron::f64 percentile_ms(const ron::f64* sorted_samples, ron::usize count, ron::usize pct) noexcept {
    if (!sorted_samples || count == 0u) return 0.0;
    const ron::usize idx = std::min(count - 1u, (count * pct) / 100u);
    return sorted_samples[idx];
}

} // namespace

int main(int argc, char** argv) {
    ron::u32 matches        = 4u;
    ron::u32 ticks          = 600u;
    ron::u8  players        = 4u;
    ron::f64 perf_budget_ms = 10.5;
    bool     parity_mode    = false;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--matches") == 0 && i + 1 < argc) {
            matches = static_cast<ron::u32>(std::strtoul(argv[++i], nullptr, 10));
        } else if (std::strcmp(argv[i], "--ticks") == 0 && i + 1 < argc) {
            ticks = static_cast<ron::u32>(std::strtoul(argv[++i], nullptr, 10));
        } else if (std::strcmp(argv[i], "--players") == 0 && i + 1 < argc) {
            players = static_cast<ron::u8>(std::strtoul(argv[++i], nullptr, 10));
        } else if (std::strcmp(argv[i], "--perf-budget-ms") == 0 && i + 1 < argc) {
            perf_budget_ms = std::strtod(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--parity") == 0) {
            parity_mode = true;
        }
    }

    if (players < 2u || players > ron::MAX_PLAYERS) {
        std::fprintf(stderr, "Invalid --players %u (expected 2..%u)\n",
                     static_cast<unsigned>(players), static_cast<unsigned>(ron::MAX_PLAYERS));
        return 1;
    }

    ron::clock_init();
    std::printf("DOMINION 2026 Headless Soak Runner | matches=%u players=%u ticks=%u budget_ms=%.2f parity=%s\n",
                matches, static_cast<unsigned>(players), ticks, perf_budget_ms, parity_mode ? "ON" : "SKIP");

    ron::EngineMemory mem;
    if (!mem.init_all(1).is_ok()) {
        std::fprintf(stderr, "EngineMemory init failed\n");
        return 1;
    }
    ron::EngineMemory mem_b;
    if (parity_mode && !mem_b.init_all(1).is_ok()) {
        std::fprintf(stderr, "EngineMemory (parity World B) init failed\n");
        mem.shutdown_all();
        return 1;
    }
    ron::JobSystem js;
    if (!js.init(1, &mem).is_ok()) {
        std::fprintf(stderr, "JobSystem init failed\n");
        if (parity_mode) mem_b.shutdown_all();
        mem.shutdown_all();
        return 1;
    }

    const ron::usize sample_cap = static_cast<ron::usize>(matches) * static_cast<ron::usize>(ticks);
    ron::f64* tick_ms_samples = (sample_cap > 0u) ? mem.permanent.alloc<ron::f64>(sample_cap) : nullptr;
    if (sample_cap > 0u && !tick_ms_samples) {
        std::fprintf(stderr, "Failed to allocate %zu tick timing samples\n", sample_cap);
        js.shutdown();
        if (parity_mode) mem_b.shutdown_all();
        mem.shutdown_all();
        return 1;
    }
    ron::usize sample_count = 0u;
    ron::u64   last_hash    = 0ull;
    ron::u32   total_ticks  = 0u;
    int        exit_code    = 0;

    for (ron::u32 m = 0u; m < matches; ++m) {
        mem.match.reset();
        const ron::u64 seed = 0x20260000ull + m;
        ron::SimWorld world_a;
        if (!init_skirmish_world(world_a, mem.match, seed, players).is_ok()) {
            std::fprintf(stderr, "[FAIL] Match %u failed\n", m);
            exit_code = 2;
            break;
        }
        ron::SimWorld world_b;
        if (parity_mode) {
            mem_b.match.reset();
            if (!init_skirmish_world(world_b, mem_b.match, seed, players).is_ok()) {
                std::fprintf(stderr, "[FAIL] Match %u World B init failed\n", m);
                exit_code = 2;
                break;
            }
        }

        ron::CombatTickStats cstats_a{}, cstats_b{};
        ron::WarfareTickStats wstats_a{}, wstats_b{};
        ron::u32 match_cmds  = 0u;
        ron::u32 match_ticks = 0u;

        for (ron::u32 t = 0u; t < ticks; ++t) {
            const ron::u64 t0 = ron::clock_now_ns();
            match_cmds += step_skirmish_tick(world_a, js, players, cstats_a, wstats_a);
            const ron::u64 t1 = ron::clock_now_ns();
            if (sample_count < sample_cap) {
                tick_ms_samples[sample_count++] = ron::clock_ns_to_ms(t1 - t0);
            }
            ++match_ticks;
            ++total_ticks;

            if (parity_mode) {
                (void)step_skirmish_tick(world_b, js, players, cstats_b, wstats_b);
                if (world_a.state().strategic.match_over != world_b.state().strategic.match_over) {
                    std::fprintf(stderr, "[FAIL] Parity match_over divergence match=%u tick=%u\n",
                                 m, world_a.state().current_tick);
                    exit_code = 3;
                    break;
                }
                if ((world_a.state().current_tick % 100u) == 0u) {
                    const auto ha = ron::bridge::compute_subsystem_hashes(world_a.state());
                    const auto hb = ron::bridge::compute_subsystem_hashes(world_b.state());
                    const char* diff = ron::bridge::bisect_subsystem_divergence(ha, hb);
                    if (diff != nullptr) {
                        std::fprintf(stderr, "[FAIL] Parity divergence match=%u tick=%u subsystem=%s\n",
                                     m, world_a.state().current_tick, diff);
                        exit_code = 3;
                        break;
                    }
                }
            }
            if (world_a.state().strategic.match_over != 0u) break;
        }
        if (exit_code == 0 && parity_mode) {
            const auto ha = ron::bridge::compute_subsystem_hashes(world_a.state());
            const auto hb = ron::bridge::compute_subsystem_hashes(world_b.state());
            const char* diff = ron::bridge::bisect_subsystem_divergence(ha, hb);
            if (diff != nullptr) {
                std::fprintf(stderr, "[FAIL] Final parity divergence match=%u tick=%u subsystem=%s\n",
                             m, world_a.state().current_tick, diff);
                exit_code = 3;
            }
        }
        if (exit_code != 0) break;

        const auto final_h = ron::bridge::compute_subsystem_hashes(world_a.state());
        last_hash = final_h.full_state_hash;
        std::printf("[PASS] Match %u (seed=0x%llx): ticks=%u ai_cmds=%u entities=%u buildings=%u hash=0x%016llx\n",
                    m,
                    static_cast<unsigned long long>(seed),
                    match_ticks,
                    match_cmds,
                    world_a.entities().active_count,
                    world_a.state().buildings.active_count,
                    static_cast<unsigned long long>(last_hash));
    }

    if (tick_ms_samples && sample_count > 0u) {
        std::sort(tick_ms_samples, tick_ms_samples + sample_count);
    }
    const ron::f64 p50_ms = percentile_ms(tick_ms_samples, sample_count, 50u);
    const ron::f64 p95_ms = percentile_ms(tick_ms_samples, sample_count, 95u);
    const ron::f64 max_ms = (tick_ms_samples && sample_count > 0u) ? tick_ms_samples[sample_count - 1u] : 0.0;
    const char* parity_str = (!parity_mode) ? "SKIP" : ((exit_code == 3) ? "FAIL" : "PASS");

    std::printf("[SOAK] ticks=%u players=%u hash=0x%016llx p50_ms=%.3f p95_ms=%.3f max_ms=%.3f parity=%s\n",
                total_ticks, static_cast<unsigned>(players),
                static_cast<unsigned long long>(last_hash),
                p50_ms, p95_ms, max_ms, parity_str);

    if (exit_code == 0 && p95_ms > perf_budget_ms) {
        std::fprintf(stderr, "[FAIL] Perf budget exceeded: p95_ms=%.3f > budget_ms=%.3f\n",
                     p95_ms, perf_budget_ms);
        exit_code = 4;
    }

    js.shutdown();
    if (parity_mode) mem_b.shutdown_all();
    mem.shutdown_all();
    return exit_code;
}
