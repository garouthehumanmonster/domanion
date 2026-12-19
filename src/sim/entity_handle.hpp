#pragma once

#include "core/types.hpp"
#include "core/fixed_math.hpp"
#include "core/fixed_geom.hpp"

namespace ron {

inline constexpr u32 MAX_ENTITIES = 32768;
inline constexpr u32 INVALID_DENSE_IDX = 0xFFFF'FFFFu;
inline constexpr u8 MAX_PLAYERS = 8;
inline constexpr u8 GAIA_PLAYER_ID = 8;
inline constexpr i32 SIM_TICKS_PER_SECOND = 20;

// -------------------------------------------------------------------------
// Exact 20 Hz Odd-Symmetric Velocity/Rate Integrator
// -------------------------------------------------------------------------
constexpr fx32 integrate_dt_20hz(fx32 rate_per_sec) noexcept {
    const i64 r = rate_per_sec.raw;
    const i64 mag = (r < 0) ? -r : r;
    const i64 step = (mag + 10) / 20;
    return fx32::from_raw((r < 0) ? -step : step);
}

// -------------------------------------------------------------------------
// EntityHandle: 32-Bit Generational Handle (20-Bit Slot + 12-Bit Generation)
// -------------------------------------------------------------------------
struct EntityHandle {
    u32 raw{0};

    static constexpr EntityHandle null() noexcept { return EntityHandle{0}; }
    static constexpr EntityHandle pack(u32 slot_idx, u16 gen_12bit) noexcept {
        return EntityHandle{(slot_idx & 0x000F'FFFFu) | (static_cast<u32>(gen_12bit & 0x0FFFu) << 20)};
    }

    constexpr u32 slot() const noexcept { return raw & 0x000F'FFFFu; }
    constexpr u16 generation() const noexcept { return static_cast<u16>(raw >> 20); }
    constexpr bool is_null() const noexcept { return raw == 0; }
    constexpr auto operator<=>(const EntityHandle&) const noexcept = default;
};

inline constexpr EntityHandle NULL_ENTITY = EntityHandle::null();

static_assert(sizeof(EntityHandle) == 4);
static_assert(std::is_trivially_copyable_v<EntityHandle>);
static_assert(std::has_unique_object_representations_v<EntityHandle>);

// -------------------------------------------------------------------------
// Movement Domains
// -------------------------------------------------------------------------
enum class MovementDomain : u8 {
    Land_Infantry           = 0,
    Land_Heavy              = 1,
    Amphibious              = 2,
    Naval_Coastal           = 3,
    Naval_Deep              = 4,
    Air_Low_Rotary_Swarm    = 5,
    Air_High_Sortie         = 6,
    Ballistic_Exo           = 7,
    Static_Building         = 8,
};

// -------------------------------------------------------------------------
// Order Types
// -------------------------------------------------------------------------
enum class OrderType : u8 {
    Idle          = 0,
    Move          = 1,
    AttackMove    = 2,
    AttackTarget  = 3,
    HoldPosition  = 4,
    Construct     = 5,
    Gather        = 6,
    Guard         = 7,
    Patrol        = 8,
    Rebase        = 9,
};

// -------------------------------------------------------------------------
// Stance Types (Rise of Nations 6-Stance Tactical Doctrine)
// -------------------------------------------------------------------------
enum class StanceType : u8 {
    Aggressive = 0, // Pursue & engage all hostiles freely
    Defensive  = 1, // Engage in range, limited leash pursuit
    HoldGround = 2, // Hold position strictly, fire only within weapon range
    HoldFire   = 3, // Suppress auto-fire (stealth/ambush)
    Raid       = 4, // Prioritize enemy Citizens, Caravans, and Supply Wagons
    Raze       = 5, // Prioritize enemy Cities and Buildings
};

// -------------------------------------------------------------------------
// Formation Types (Rise of Nations Hold-RMB Formation Drag)
// -------------------------------------------------------------------------
enum class FormationType : u8 {
    Line   = 0,
    Wedge  = 1,
    Box    = 2,
    Column = 3,
};

// -------------------------------------------------------------------------
// Nation / Government / Diplomacy / AI Difficulty Enums
// -------------------------------------------------------------------------
enum class NationId : u8 {
    Romans    = 0, // +10% Infantry HP, Caesar Legionary Unique Unit, +15% City Border
    Germans   = 1, // +15% Industry/Timber/Metal gather, Panzer Unique Unit
    Americans = 2, // +15% Commerce Cap & Wealth income, Marine Unique Unit
    Japanese  = 3, // +12% Military damage & training speed, Samurai Unique Unit
};

enum class GovernmentType : u8 {
    None       = 0,
    Despotism  = 1, // Military: -15% unit cost, +10% Patriot damage aura
    Republic   = 2, // Commerce: +20% commerce cap, +15% Wealth income
    Monarchy   = 3, // Cavalry/Armor: +15% Cavalry/Armor HP, +15% Food income
    Democracy  = 4, // Science/Build: +25% Knowledge income, faster construction
    Socialism  = 5, // Industry: +20% Timber/Metal/Oil income, faster training
    Capitalism = 6, // Finance: +30% Wealth/Market efficiency, +100 Oil/min
};

enum class DiplomacyStatus : u8 {
    War      = 0,
    Peace    = 1,
    Alliance = 2,
};

enum class AiDifficulty : u8 {
    Easy     = 0,
    Normal   = 1,
    Moderate = 1,
    Hard     = 2,
    Tough    = 2,
    Tougher  = 3,
};

enum class VictoryReason : u8 {
    None           = 0,
    Conquest       = 1,
    ArmageddonDraw = 2,
    Wonder         = 3,
    Territory70    = 4,
    CapitalCapture = 5,
};

// -------------------------------------------------------------------------
// Entity Flags Bitmask
// -------------------------------------------------------------------------
namespace EntityFlags {
    inline constexpr u32 Alive             = 1u << 0;
    inline constexpr u32 PendingDestroy    = 1u << 1;
    inline constexpr u32 Moving            = 1u << 2;
    inline constexpr u32 Attacking         = 1u << 3;
    inline constexpr u32 UnderConstruction = 1u << 4;
    inline constexpr u32 Garrisoned        = 1u << 5;
    inline constexpr u32 StealthActive     = 1u << 6;
    inline constexpr u32 RadarActive       = 1u << 7;
    inline constexpr u32 EwJamming         = 1u << 8;
    inline constexpr u32 ForcedMarch       = 1u << 9;
    inline constexpr u32 Entrenched        = 1u << 10; // General Entrench (-30% dmg taken)
    inline constexpr u32 Bribed            = 1u << 11; // Converted by enemy Spy
    inline constexpr u32 UnderAlarm        = 1u << 12; // Citizen running to garrison on Town Alarm
    inline constexpr u32 AirRtb            = 1u << 13; // Aircraft returning to base for refuel
    inline constexpr u32 Gathering         = 1u << 14; // Citizen actively harvesting
    inline constexpr u32 HitFlash          = 1u << 15; // Recently damaged (render flash pulse)
}

} // namespace ron
