#pragma once

#include "entity_handle.hpp"
#include "economy_territory.hpp"
#include "buildings_tech.hpp"
#include "combat_projectiles.hpp"
#include "command_bus.hpp"
#include <type_traits>

namespace ron {

struct SimState;

inline constexpr u8  ARMAGEDDON_START_CLOCK     = 12u;
inline constexpr u8  WINNER_ONGOING             = 0xFFu;
inline constexpr u8  WINNER_ARMAGEDDON_DRAW     = 0xFEu;
inline constexpr u32 WONDER_VICTORY_TICKS       = 2400u; // 120 s countdown at 20 Hz
inline constexpr u32 TERRITORY_VICTORY_TICKS    = 1200u; // 60 s countdown at 20 Hz
inline constexpr u32 CAPITAL_CAPTURE_TICKS      = 1200u; // 60 s countdown at 20 Hz

// -------------------------------------------------------------------------
// StrategicState: 64-Byte POD in SimState
// Holds Armageddon Clock, Victory Reason, Wonder/Territory Countdowns,
// and 8x8 2-bit Diplomacy Matrix (0=War, 1=Peace, 2=Alliance).
// -------------------------------------------------------------------------
struct RON_CACHE_ALIGN StrategicState {
    u8  armageddon_clock{ARMAGEDDON_START_CLOCK};
    u8  match_over{0u};
    u8  winner_player_id{WINNER_ONGOING};
    u8  victory_reason{0u};          // VictoryReason
    u32 last_nuke_tick{0u};
    u32 total_nukes_launched{0u};
    u8  nukes_by_player[MAX_PLAYERS]{};
    u32 wonder_countdown_ticks{0u};  // Active Wonder Victory countdown
    u16 diplomacy_row[MAX_PLAYERS]{}; // 2 bits per target player (0=War, 1=Peace, 2=Alliance)
    u8  wonder_victory_player{0xFFu};
    u8  territory_victory_pct{70u};  // Rise of Nations 70% Territory Victory threshold
    u8  victory_mode{0u};            // 0=Standard (all), 1=Conquest Only, 2=Wonder/Territory
    u8  territory_leader{0xFFu};
    u32 territory_countdown_ticks{0u};
    u8  pad_tail[16]{};

    void init() noexcept {
        armageddon_clock          = ARMAGEDDON_START_CLOCK;
        match_over                = 0u;
        winner_player_id          = WINNER_ONGOING;
        victory_reason            = 0u;
        last_nuke_tick            = 0u;
        total_nukes_launched      = 0u;
        wonder_countdown_ticks    = 0u;
        wonder_victory_player     = 0xFFu;
        territory_victory_pct     = 70u;
        victory_mode              = 0u;
        territory_leader          = 0xFFu;
        territory_countdown_ticks = 0u;
        for (u32 i = 0u; i < MAX_PLAYERS; ++i) {
            nukes_by_player[i] = 0u;
            diplomacy_row[i]   = 0u; // Default: War with all other players; self is Alliance
            set_diplomacy(static_cast<u8>(i), static_cast<u8>(i), DiplomacyStatus::Alliance);
        }
        for (u32 i = 0u; i < 16u; ++i) pad_tail[i] = 0u;
    }

    DiplomacyStatus get_diplomacy(u8 p1, u8 p2) const noexcept {
        if (p1 >= MAX_PLAYERS || p2 >= MAX_PLAYERS) return DiplomacyStatus::War;
        if (p1 == p2) return DiplomacyStatus::Alliance;
        const u32 shift = static_cast<u32>(p2) * 2u;
        return static_cast<DiplomacyStatus>((diplomacy_row[p1] >> shift) & 3u);
    }

    void set_diplomacy(u8 p1, u8 p2, DiplomacyStatus st) noexcept {
        if (p1 >= MAX_PLAYERS || p2 >= MAX_PLAYERS) return;
        const u16 val = static_cast<u16>(static_cast<u8>(st) & 3u);
        const u32 s12 = static_cast<u32>(p2) * 2u;
        diplomacy_row[p1] = static_cast<u16>((diplomacy_row[p1] & ~(3u << s12)) | (val << s12));
        if (p1 != p2) {
            const u32 s21 = static_cast<u32>(p1) * 2u;
            diplomacy_row[p2] = static_cast<u16>((diplomacy_row[p2] & ~(3u << s21)) | (val << s21));
        }
    }

    bool are_hostile(u8 p1, u8 p2) const noexcept {
        if (p1 == p2) return false;
        if (p1 >= MAX_PLAYERS || p2 >= MAX_PLAYERS) return false;
        return get_diplomacy(p1, p2) == DiplomacyStatus::War;
    }
};

static_assert(sizeof(StrategicState) == 64);
static_assert(std::is_trivially_copyable_v<StrategicState>);
static_assert(std::has_unique_object_representations_v<StrategicState>);

// Launch a nuclear ICBM from a player's ready MissileSilo toward target_xz.
Result<void> strategic_launch_nuke(
    StrategicState& strategic,
    BuildingStore& buildings,
    ProjectileStore& projectiles,
    u8 player_id,
    Vec2fx target_xz,
    u32 current_tick) noexcept;

// Send 100-unit Resource Tribute from sender to receiver (improves diplomacy toward Peace).
bool strategic_send_tribute(
    StrategicState& strategic,
    PlayerEconState (&players)[MAX_PLAYERS],
    u8 sender_id,
    u8 receiver_id,
    ResourceType res_type) noexcept;

// Evaluate Conquest, Armageddon, Wonder Victory, 70% Territory Victory, and live Empire Scores.
void strategic_evaluate_victory(
    StrategicState& strategic,
    const EntityStore& entities,
    const BuildingStore& buildings,
    PlayerEconState (&players)[MAX_PLAYERS]) noexcept;

// -------------------------------------------------------------------------
// Gate 24: Read-Only 3-Tier AI Controller (Difficulty-Scaled: Easy/Normal/Hard)
// -------------------------------------------------------------------------
u32 ai_step_3tier_readonly(
    const SimState& state,
    u8 ai_player_id,
    u32 execute_tick,
    CommandBus& out_bus,
    const u8* surface_grid_or_null = nullptr) noexcept;

} // namespace ron
