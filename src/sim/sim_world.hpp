#pragma once

#include "entity_handle.hpp"
#include "entity_soa.hpp"
#include "command_bus.hpp"
#include "spatial_grid.hpp"
#include "flowfield.hpp"
#include "orca_steering.hpp"
#include "game_db.hpp"
#include "economy_territory.hpp"
#include "buildings_tech.hpp"
#include "combat_projectiles.hpp"
#include "warfare_fow.hpp"
#include "strategic_ai.hpp"
#include "core/prng.hpp"
#include "core/task_graph.hpp"
#include "core/job_system.hpp"
#include "core/profiler.hpp"
#include "core/hash.hpp"

namespace ron {

// -------------------------------------------------------------------------
// SimState: Pointer-Free, ASLR-Invariant POD Root State
// -------------------------------------------------------------------------
struct RON_CACHE_ALIGN SimState {
    u32              magic{0x534D3236u}; // 'SM26'
    u32              current_tick{0};
    u64              match_seed{0};
    DeterministicRng tick_rng{1};
    u32              total_spawned{0};
    u32              total_destroyed{0};
    u8               pad_header[24]{};
    EntityStore      entities;
    PlayerEconState  players[MAX_PLAYERS];
    TechState        techs[MAX_PLAYERS];
    BuildingStore    buildings;
    ProjectileStore  projectiles;
    StrategicState   strategic;
    FowGrid          fow;
    ResourceNodeStore resource_nodes;
    TransportCargoStore transports;
    TacticalBattlefieldState battlefield;
    u8               territory_owner[TERRITORY_CELLS];
};

static_assert(std::is_trivially_copyable_v<SimState>);
static_assert(std::has_unique_object_representations_v<SimState>);
static_assert(offsetof(SimState, entities) % CACHE_LINE_BYTES == 0);
static_assert(offsetof(SimState, players) % CACHE_LINE_BYTES == 0);
static_assert(offsetof(SimState, territory_owner) % CACHE_LINE_BYTES == 0);
static_assert(sizeof(SimState) % CACHE_LINE_BYTES == 0);


enum class MatchRuleset : u8 {
    VerticalSlice_AncientClassical = 0u,
    Full_RoN2026                   = 1u,
};

struct MatchTickConfig {
    MatchRuleset ruleset{MatchRuleset::Full_RoN2026};
    u8           active_players{2u};
    bool         enable_ai{true};
};

struct MatchTickOutput {
    CombatTickStats  combat_stats{};
    WarfareTickStats warfare_stats{};
    u32              captured_city_count{0u};
    u8               last_city_new_owner{0xFFu};
    u8               last_city_old_owner{0xFFu};
    u32              caravans_spawned{0u};
    u32              ruins_claimed{0u};
};

// -------------------------------------------------------------------------
// SimWorld: 20 Hz Deterministic Simulation Manager
// -------------------------------------------------------------------------
class SimWorld {
public:
    SimWorld() noexcept = default;

    Result<void> init(MemoryArena& match_arena, u64 match_seed) noexcept;

    void step_tick(JobSystem& js, Profiler* profiler = nullptr) noexcept;
    void step_match_tick(JobSystem& js, const MatchTickConfig& cfg, MatchTickOutput& out, Profiler* profiler = nullptr) noexcept;
    u64 compute_state_hash() const noexcept;

    Result<std::span<u8>> save_snapshot_lz4(MemoryArena& dst_arena) const noexcept;
    Result<void> load_snapshot_lz4(std::span<const u8> compressed_snapshot, MemoryArena& scratch) noexcept;

    SimState& state() noexcept { return *state_; }
    const SimState& state() const noexcept { return *state_; }

    EntityStore& entities() noexcept { return state_->entities; }
    const EntityStore& entities() const noexcept { return state_->entities; }

    CommandBus& command_bus() noexcept { return cmd_bus_; }
    const CommandBus& command_bus() const noexcept { return cmd_bus_; }

    const SpatialGrid& spatial_grid() const noexcept { return *spatial_grid_; }
    SpatialGrid& spatial_grid() noexcept { return *spatial_grid_; }

    void set_surface_grid(std::span<const u8> grid) noexcept;
    void set_surface_grid(const u8* grid, u32 cell_count) noexcept;
    void set_game_db(const db::GameDb* db) noexcept { game_db_ = db; }

    const u8* surface_grid() const noexcept { return surface_grid_; }
    const db::GameDb* game_db() const noexcept { return game_db_; }
    FlowfieldCache* flowfield() noexcept { return flowfield_; }
    const FlowfieldCache* flowfield() const noexcept { return flowfield_; }

private:
    SimState* state_{nullptr};
    SpatialGrid* spatial_grid_{nullptr};
    FlowfieldCache* flowfield_{nullptr};
    const u8* surface_grid_{nullptr};
    const db::GameDb* game_db_{nullptr};
    Vec2fx* orca_pref_vels_{nullptr};
    Vec2fx* orca_out_vels_{nullptr};
    u8* orca_move_active_{nullptr};
    CommandBus cmd_bus_{};
    TaskGraph tick_graph_{};
};

} // namespace ron
