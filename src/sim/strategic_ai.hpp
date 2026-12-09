#pragma once

#include "entity_handle.hpp"
#include "economy_territory.hpp"
#include "buildings_tech.hpp"
#include "combat_projectiles.hpp"
#include "command_bus.hpp"
#include <type_traits>

namespace ron {

struct SimState;

inline constexpr u8 ARMAGEDDON_START_CLOCK = 12u;
inline constexpr u8 WINNER_ONGOING         = 0xFFu;
inline constexpr u8 WINNER_ARMAGEDDON_DRAW = 0xFEu;

// -------------------------------------------------------------------------
// StrategicState: 64-Byte POD in SimState (Armageddon Clock + Victory)
// -------------------------------------------------------------------------
struct RON_CACHE_ALIGN StrategicState {
    u8  armageddon_clock{ARMAGEDDON_START_CLOCK};
    u8  match_over{0u};
    u8  winner_player_id{WINNER_ONGOING};
    u8  pad0{0u};
    u32 last_nuke_tick{0u};
    u32 total_nukes_launched{0u};
    u8  nukes_by_player[MAX_PLAYERS]{};
    u8  pad_tail[44]{};

    void init() noexcept {
        armageddon_clock     = ARMAGEDDON_START_CLOCK;
        match_over           = 0u;
        winner_player_id     = WINNER_ONGOING;
        pad0                 = 0u;
        last_nuke_tick       = 0u;
        total_nukes_launched = 0u;
        for (u32 i = 0u; i < MAX_PLAYERS; ++i) nukes_by_player[i] = 0u;
        for (u32 i = 0u; i < 44u; ++i) pad_tail[i] = 0u;
    }
};

static_assert(sizeof(StrategicState) == 64);
static_assert(std::is_trivially_copyable_v<StrategicState>);
static_assert(std::has_unique_object_representations_v<StrategicState>);

// Launch a nuclear ICBM from a player's ready MissileSilo toward target_xz.
// Decrements armageddon_clock; reaching 0 ends the match in Armageddon Draw.
Result<void> strategic_launch_nuke(
    StrategicState& strategic,
    BuildingStore& buildings,
    ProjectileStore& projectiles,
    u8 player_id,
    Vec2fx target_xz,
    u32 current_tick) noexcept;

// Evaluate conquest / Armageddon victory conditions (sets match_over & winner_player_id).
void strategic_evaluate_victory(
    StrategicState& strategic,
    const EntityStore& entities,
    const BuildingStore& buildings,
    PlayerEconState (&players)[MAX_PLAYERS]) noexcept;

// -------------------------------------------------------------------------
// Gate 24: Read-Only 3-Tier AI Controller
// Reads strictly `const SimState&` and emits deterministic SimCommands into `out_bus`.
// Tier 1: Economy / Macro (Cities, Resource buildings, Age advancement)
// Tier 2: Military / Tactical (Unit training, AttackMove waves)
// Tier 3: Strategic / Nuclear (MissileSilo construction & deterrence strike)
// Returns number of commands enqueued this tick.
// -------------------------------------------------------------------------
u32 ai_step_3tier_readonly(
    const SimState& state,
    u8 ai_player_id,
    u32 execute_tick,
    CommandBus& out_bus) noexcept;

} // namespace ron
