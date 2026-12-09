#include "bridge/replay_save.hpp"
#include "core/arena.hpp"
#include "core/job_system.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv) {
    ron::u32 matches = 4u;
    ron::u32 ticks   = 600u;
    ron::u8  players = 4u;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--matches") == 0 && i + 1 < argc) {
            matches = static_cast<ron::u32>(std::strtoul(argv[++i], nullptr, 10));
        } else if (std::strcmp(argv[i], "--ticks") == 0 && i + 1 < argc) {
            ticks = static_cast<ron::u32>(std::strtoul(argv[++i], nullptr, 10));
        } else if (std::strcmp(argv[i], "--players") == 0 && i + 1 < argc) {
            players = static_cast<ron::u8>(std::strtoul(argv[++i], nullptr, 10));
        }
    }

    std::printf("DOMINION 2026 Headless Soak Runner | matches=%u players=%u ticks=%u\n",
                matches, static_cast<unsigned>(players), ticks);

    ron::EngineMemory mem;
    if (!mem.init_all(1).is_ok()) {
        std::fprintf(stderr, "EngineMemory init failed\n");
        return 1;
    }
    ron::JobSystem js;
    if (!js.init(1, &mem).is_ok()) {
        std::fprintf(stderr, "JobSystem init failed\n");
        mem.shutdown_all();
        return 1;
    }

    for (ron::u32 m = 0u; m < matches; ++m) {
        mem.match.reset();
        const ron::u64 seed = 0x20260000ull + m;
        auto res = ron::bridge::run_headless_skirmish_soak(mem.match, js, seed, players, ticks, nullptr);
        if (!res.is_ok()) {
            std::fprintf(stderr, "[FAIL] Match %u failed\n", m);
            js.shutdown();
            mem.shutdown_all();
            return 2;
        }
        std::printf("[PASS] Match %u (seed=0x%llx): ticks=%u ai_cmds=%u entities=%u buildings=%u hash=0x%016llx\n",
                    m,
                    static_cast<unsigned long long>(seed),
                    res.value.ticks_simulated,
                    res.value.total_ai_commands,
                    res.value.final_entities,
                    res.value.final_buildings,
                    static_cast<unsigned long long>(res.value.final_hashes.full_state_hash));
    }

    js.shutdown();
    mem.shutdown_all();
    return 0;
}
