#pragma once

#include "entity_handle.hpp"
#include "entity_soa.hpp"
#include "spatial_grid.hpp"
#include "core/fixed_math.hpp"
#include "core/fixed_geom.hpp"
#include "core/result.hpp"
#include <type_traits>

namespace ron {

inline constexpr u32 MAX_PROJECTILES = 8192u;

enum class ProjectileKind : u8 {
    Bullet        = 0,
    TankShell     = 1,
    Atgm          = 2,
    Artillery     = 3,
    CruiseMissile = 4,
    NuclearIcbm   = 5,
    LaserBeam     = 6,
};


// -------------------------------------------------------------------------
// Sprint 7: Full 10x10 UnitClass Combined-Arms Counter Matrix (Integer %)
// -------------------------------------------------------------------------
enum class UnitClass : u8 {
    LightInf    = 0, // Rifle/Infantry, Scout, Citizen, Merchant
    HeavyInf    = 1, // Unique/Pikeman/Heavy, General, Patriot
    Cavalry     = 2, // Cavalry, Caravan, Supply Wagon
    Armor       = 3, // Main Battle Tank / Heavy Armor
    Siege       = 4, // Siege / Artillery / Bomber anti-structure
    AntiAir     = 5, // SHORAD / SAM / Flak
    Building    = 6, // Static structures & Wonders
    Air         = 7, // Fighter, UCAV, FPV, Bomber
    CapitalShip = 8, // Warship, Fishing Boat, Naval Transport
    Submarine   = 9, // Stealth torpedo submarine
    Count       = 10
};
inline constexpr u32 UNIT_CLASS_COUNT = 10u;

namespace db { class GameDb; }
UnitClass classify_unit_class(u16 archetype_id, MovementDomain domain = MovementDomain::Land_Infantry) noexcept;
i32 get_counter_multiplier_pct(UnitClass attacker, UnitClass defender, const db::GameDb* db_or_null = nullptr) noexcept;

enum class ArmorFacing : u8 {
    Front = 0, // 50% damage on heavy armor
    Side  = 1, // 100% damage
    Rear  = 2, // 150% damage
    Top   = 3, // 175% damage (steep parabolic / top-attack)
};

// -------------------------------------------------------------------------
// CombatCounters: Deterministic per-tick telemetry (zero-heap, POD)
// -------------------------------------------------------------------------
struct CombatEventRecord {
    Vec3fx pos{};
    u8     kind{0u}; // 0=shot, 1=impact, 2=explosion/splash, 3=aps/laser intercept
    u8     player_id{0u};
    u16    magnitude_m{1u};
};

inline constexpr u32 MAX_COMBAT_TICK_EVENTS = 64u;

struct CombatTickStats {
    u32 shots_fired{0u};
    u32 hits_landed{0u};
    u32 kills{0u};
    u32 aps_intercepts{0u};
    u32 cram_intercepts{0u};
    u32 laser_intercepts{0u};
    u32 event_count{0u};
    CombatEventRecord events[MAX_COMBAT_TICK_EVENTS]{};

    void push_event(Vec3fx p, u8 k, u8 pid, u16 mag_m = 1u) noexcept {
        if (event_count < MAX_COMBAT_TICK_EVENTS) {
            events[event_count++] = CombatEventRecord{ p, k, pid, mag_m };
        }
    }
};

// -------------------------------------------------------------------------
// ProjectileStore: 8,192-Max Dense POD SoA inside SimState
// -------------------------------------------------------------------------
struct RON_CACHE_ALIGN ProjectileStore {
    u32 active_count{0u};
    u32 total_fired{0u};
    u32 total_intercepted{0u};
    u32 total_impacts{0u};
    u8  pad_meta[48]{};

    Vec3fx       pos[MAX_PROJECTILES];
    Vec3fx       vel[MAX_PROJECTILES];
    fx32         gravity[MAX_PROJECTILES];       // m/s^2 downward (positive value)
    fx32         splash_radius[MAX_PROJECTILES]; // meters (0 = direct hit only)
    i32          damage[MAX_PROJECTILES];
    EntityHandle owner[MAX_PROJECTILES];
    EntityHandle target[MAX_PROJECTILES];
    u16          ttl_ticks[MAX_PROJECTILES];
    u8           player_id[MAX_PROJECTILES];
    u8           kind[MAX_PROJECTILES];          // ProjectileKind
    u8           interceptable[MAX_PROJECTILES]; // 1 = can be shot down by APS/C-RAM/Laser
    u8           pad_slot[MAX_PROJECTILES];

    void init() noexcept;

    Result<u32> spawn(
        EntityHandle owner_h,
        EntityHandle target_h,
        u8 pid,
        ProjectileKind pkind,
        Vec3fx start_pos,
        Vec3fx velocity,
        fx32 grav,
        i32 base_damage,
        fx32 splash_m,
        u16 ttl,
        bool can_intercept) noexcept;

    void remove_at_dense(u32 idx) noexcept;
};

static_assert(std::is_trivially_copyable_v<ProjectileStore>);
static_assert(std::has_unique_object_representations_v<ProjectileStore>);
static_assert(sizeof(ProjectileStore) % CACHE_LINE_BYTES == 0);

// Classify directional armor facing from incoming projectile XZ velocity vs target heading.
// Steep downward velocity (vel.y < -|vel_xz|) counts as Top-attack.
ArmorFacing classify_armor_facing(Vec3fx incoming_vel, Angle16 target_heading) noexcept;

namespace db { class GameDb; }
struct StrategicState;
struct BuildingStore;
struct PlayerEconState;
struct TacticalBattlefieldState;

// Compute final damage after directional armor multiplier (Heavy land units only;
// soft infantry/air/buildings take 100% baseline).
i32 apply_directional_armor(i32 base_damage, MovementDomain target_domain, ArmorFacing facing) noexcept;

// Rise of Nations Combined-Arms Counter Triangle multiplier (fixed-point integer percentage).
i32 apply_counter_triangle(
    i32 base_damage,
    u16 attacker_archetype,
    u16 target_archetype,
    MovementDomain target_domain) noexcept;

// Gate 22: Run Hard-Kill APS, C-RAM, and Laser SHORAD interception pass over active projectiles.
void step_active_defense_intercepts(
    ProjectileStore& projectiles,
    EntityStore& entities,
    const SpatialGrid& grid,
    CombatTickStats& stats) noexcept;

// Gate 21: Advance parabolic projectile trajectories, terrain/entity impact, splash & directional armor.
void step_projectiles_tick(
    ProjectileStore& projectiles,
    EntityStore& entities,
    const SpatialGrid& grid,
    CombatTickStats& stats,
    PlayerEconState* players_or_null = nullptr,
    u32 current_tick = 0u,
    const BuildingStore* buildings_or_null = nullptr,
    TacticalBattlefieldState* battlefield_or_null = nullptr,
    const u8* surface_grid_or_null = nullptr) noexcept;

// Auto-fire weapons for alive units that have an enemy in range (AttackTarget / AttackMove / Aggressive).
void step_unit_weapons_tick(
    ProjectileStore& projectiles,
    EntityStore& entities,
    const SpatialGrid& grid,
    CombatTickStats& stats,
    const StrategicState* strategic_or_null = nullptr,
    const PlayerEconState* players_or_null = nullptr,
    const db::GameDb* game_db_or_null = nullptr,
    const TacticalBattlefieldState* battlefield_or_null = nullptr) noexcept;

} // namespace ron
