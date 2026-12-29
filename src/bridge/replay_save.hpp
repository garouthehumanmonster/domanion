#pragma once

#include "sim/sim_world.hpp"
#include "core/arena.hpp"
#include "core/result.hpp"
#include "core/job_system.hpp"

namespace ron::bridge {

inline constexpr u32 REPLAY_MAGIC_RP26   = 0x36325052u; // 'RP26'
inline constexpr u32 SAVE_MAGIC_DN26     = 0x36324E44u; // 'DN26'
inline constexpr u32 REPLAY_MAX_COMMANDS = 131072u;
inline constexpr u32 REPLAY_MAX_HASHES   = 4096u;

// -------------------------------------------------------------------------
// Gate 27: Per-Subsystem XXH64 Hash Snapshot for 100-Tick Desync Bisector
// -------------------------------------------------------------------------
struct SubsystemHashes {
    u32 tick{0u};
    u32 pad{0u};
    u64 entities_hash{0ull};
    u64 buildings_hash{0ull};
    u64 economy_hash{0ull};
    u64 projectiles_hash{0ull};
    u64 strategic_hash{0ull};
    u64 territory_hash{0ull};
    u64 fow_hash{0ull};
    u64 full_state_hash{0ull};
};

SubsystemHashes compute_subsystem_hashes(const SimState& state) noexcept;

// Returns name of first diverging subsystem ("entities", "buildings", "economy",
// "projectiles", "strategic", "territory", "fow", "full"), or nullptr if identical.
const char* bisect_subsystem_divergence(const SubsystemHashes& a, const SubsystemHashes& b) noexcept;

// -------------------------------------------------------------------------
// Gate 27: Lockstep .rp26 Replay Recorder & Verifier
// -------------------------------------------------------------------------
struct ReplayLog {
    u32             magic{REPLAY_MAGIC_RP26};
    u32             version{1u};
    u64             match_seed{0ull};
    u32             total_ticks{0u};
    u32             command_count{0u};
    u32             checkpoint_count{0u};
    u32             pad{0u};
    SimCommand      commands[REPLAY_MAX_COMMANDS]{};
    SubsystemHashes checkpoints[REPLAY_MAX_HASHES]{};
    u32             dropped_commands{0u};
    u32             dropped_checkpoints{0u};
    u8              commands_truncated{0u};
    u8              hashes_truncated{0u};
    u8              pad_trunc[6]{};

    void init(u64 seed) noexcept;
    bool record_command(const SimCommand& cmd) noexcept;
    bool record_checkpoint(const SimState& state) noexcept;
};

// -------------------------------------------------------------------------
// Gate 29: Atomic Save / Load (.dn26 LZ4-compressed snapshot + XXH64 checksum)
// -------------------------------------------------------------------------
Result<void> save_match_atomic(const SimWorld& world, const char* filepath, MemoryArena& scratch) noexcept;
Result<void> load_match_atomic(SimWorld& world, const char* filepath, MemoryArena& scratch) noexcept;

// -------------------------------------------------------------------------
// Gate 26: Headless Multi-Player AI Skirmish Soak Runner (Zero-Heap Inside Loop)
// -------------------------------------------------------------------------
struct SkirmishSoakResult {
    u32             ticks_simulated{0u};
    u32             total_ai_commands{0u};
    u32             final_entities{0u};
    u32             final_buildings{0u};
    SubsystemHashes final_hashes{};
};

Result<SkirmishSoakResult> run_headless_skirmish_soak(
    MemoryArena& match_arena,
    JobSystem& js,
    u64 match_seed,
    u8 num_players,
    u32 num_ticks,
    ReplayLog* optional_replay = nullptr) noexcept;

} // namespace ron::bridge
