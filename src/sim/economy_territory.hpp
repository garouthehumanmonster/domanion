#pragma once

#include "entity_handle.hpp"
#include "entity_soa.hpp"
#include "core/fixed_math.hpp"
#include "core/fixed_geom.hpp"
#include <type_traits>

namespace ron {

struct BuildingStore;
struct TechState;
class DeterministicRng;

inline constexpr u32 NUM_RESOURCES        = 6u;
inline constexpr i64 ECON_MILLI_UNIT      = 1000LL;
inline constexpr i64 ECON_TICKS_PER_MIN   = 1200LL; // 20 Hz * 60 s
inline constexpr u32 TERRITORY_DIM        = 512u;
inline constexpr u32 TERRITORY_CELLS      = TERRITORY_DIM * TERRITORY_DIM; // 262,144 = 256 KiB
inline constexpr u32 TERRITORY_CELL_SIZE  = 8u;     // 4096 m / 512 = 8 m
inline constexpr u8  TERRITORY_NEUTRAL    = 0u;     // 0 = neutral/water; 1..8 = player_id + 1

enum class ResourceType : u8 {
    Food      = 0,
    Timber    = 1,
    Metal     = 2,
    Oil       = 3,
    Wealth    = 4,
    Knowledge = 5,
};

// -------------------------------------------------------------------------
// ResourceBundle: 6-Resource POD in milli-units (1 unit = 1000 milli-units)
// -------------------------------------------------------------------------
struct alignas(8) ResourceBundle {
    i64 milli[NUM_RESOURCES]{};

    static constexpr ResourceBundle from_units(
        i64 food, i64 timber, i64 metal, i64 oil, i64 wealth, i64 knowledge) noexcept
    {
        return ResourceBundle{{
            food      * ECON_MILLI_UNIT,
            timber    * ECON_MILLI_UNIT,
            metal     * ECON_MILLI_UNIT,
            oil       * ECON_MILLI_UNIT,
            wealth    * ECON_MILLI_UNIT,
            knowledge * ECON_MILLI_UNIT
        }};
    }

    constexpr i64 get(ResourceType r) const noexcept {
        return milli[static_cast<u32>(r)];
    }

    constexpr i64 whole_units(ResourceType r) const noexcept {
        return milli[static_cast<u32>(r)] / ECON_MILLI_UNIT;
    }

    constexpr void add(const ResourceBundle& other) noexcept {
        for (u32 i = 0u; i < NUM_RESOURCES; ++i) {
            milli[i] += other.milli[i];
        }
    }

    constexpr bool has_at_least(const ResourceBundle& cost) const noexcept {
        for (u32 i = 0u; i < NUM_RESOURCES; ++i) {
            if (milli[i] < cost.milli[i]) return false;
        }
        return true;
    }

    constexpr void subtract_clamped(const ResourceBundle& cost) noexcept {
        for (u32 i = 0u; i < NUM_RESOURCES; ++i) {
            milli[i] = (milli[i] > cost.milli[i]) ? (milli[i] - cost.milli[i]) : 0LL;
        }
    }
};

static_assert(sizeof(ResourceBundle) == 48);
static_assert(std::is_trivially_copyable_v<ResourceBundle>);
static_assert(std::has_unique_object_representations_v<ResourceBundle>);

// -------------------------------------------------------------------------
// PlayerEconState: 256-Byte Cache-Aligned POD per Player (8 Players = 2 KiB)
// -------------------------------------------------------------------------
struct RON_CACHE_ALIGN PlayerEconState {
    ResourceBundle stockpile{};             // Current resources in milli-units (48 B)
    ResourceBundle income_per_min{};        // Gross gather rate per minute in milli-units (48 B)
    ResourceBundle upkeep_per_min{};        // Upkeep drain per minute in milli-units (48 B)
    ResourceBundle commerce_cap_per_min{};  // Rise-of-Nations commerce cap per minute (48 B)

    u32 population_used{0u};
    u32 population_cap{200u};
    u32 territory_cells{0u};
    u32 cities_owned{0u};

    u8  current_age{0u};     // 0 = Age I .. 7 = Age VIII
    u8  alive{0u};           // 1 = active player, 0 = defeated/unused
    u8  attrition_level{1u}; // Attrition damage per second in this player's borders
    u8  nation_id{0u};       // NationId (0=Romans, 1=Germans, 2=Americans, 3=Japanese)

    u32 forced_march_ticks{0u};               // Active General Forced March timer (20 Hz ticks)
    i32 market_price[4]{100, 100, 100, 100};  // Live Market Wealth price per 100 units (Food/Timber/Metal/Oil)

    u8  government_type{0u};    // GovernmentType (0..6)
    u8  ai_difficulty{1u};      // AiDifficulty (0=Easy, 1=Normal, 2=Hard)
    u8  town_alarm_active{0u};  // 1 when Town Alarm Bell is ringing
    u8  wonder_count{0u};       // Completed National Wonders owned

    u8  rare_res_mask{0u};      // Bitmask of controlled Rare Resources (bits 0..3)
    u8  future_tech_mask{0u};   // Bitmask of researched Future Techs (bits 0..3)
    u8  patriot_alive{0u};      // 1 if a living Patriot unit is owned
    u8  ambush_ticks_hi{0u};    // Reserved / General ambush state byte

    u32 capital_countdown_ticks{0u}; // Countdown if player's capital was captured
    u32 score_total{0u};             // Live Rise-of-Nations empire score
    u32 under_attack_tick{0u};       // Last sim tick this player took damage
    i16 under_attack_x{0};           // World X (meters) of last attack alert
    i16 under_attack_z{0};           // World Z (meters) of last attack alert
};

static_assert(sizeof(PlayerEconState) == 256);
static_assert(std::is_trivially_copyable_v<PlayerEconState>);
static_assert(std::has_unique_object_representations_v<PlayerEconState>);

// -------------------------------------------------------------------------
// TerritoryAnchor: City / Fort / Outpost border emitter (fixed-point)
// -------------------------------------------------------------------------
struct TerritoryAnchor {
    Vec2fx pos_xz{};
    fx32   radius_m{fx32::from_int(160)};
    u8     owner_1based{0u}; // 1..8 (player_id + 1)
    u8     pad[3]{};
};

// Initialize a player with standard Age I starting resources and commerce caps.
void econ_init_player(PlayerEconState& p, bool active = true) noexcept;

// Atomic affordability check and spend (returns false with zero mutation if insufficient).
bool econ_can_afford(const PlayerEconState& p, const ResourceBundle& cost) noexcept;
bool econ_try_spend(PlayerEconState& p, const ResourceBundle& cost) noexcept;

// Advance all 8 players by one 20 Hz simulation tick (applies min(income, cap) - upkeep).
void econ_step_tick(PlayerEconState (&players)[MAX_PLAYERS]) noexcept;

// Fixed-point 512x512 territory Voronoi rasterizer.
void territory_rasterize_fixed(
    const TerritoryAnchor* anchors,
    u32 anchor_count,
    const u8* surface_grid_or_null,
    u8 (&out_owner)[TERRITORY_CELLS],
    PlayerEconState (&players)[MAX_PLAYERS]) noexcept;

// Query 1-based owner (0 = neutral, 1..8 = player_id + 1) at world XZ meters.
u8 territory_owner_at_world(const u8 (&owner_grid)[TERRITORY_CELLS], Vec2fx pos_xz) noexcept;

// -------------------------------------------------------------------------
// Sprint 17: Dynamic Weather, Day/Night & Persistent Tactical Crater Field
// -------------------------------------------------------------------------
enum class WeatherType : u8 {
    Clear     = 0,
    Rainstorm = 1, // -10% ranged/air damage & visibility
    Blizzard  = 2, // 2x hostile territory attrition (Russians immune)
    Fog       = 3, // -25% stealth detection radius
};

inline constexpr u32 MAX_TACTICAL_CRATERS = 32u;

struct CraterRecord {
    i16 x_m{0};
    i16 z_m{0};
    u16 radius_m{0u};
    u16 age_ticks{0u};
};
static_assert(sizeof(CraterRecord) == 8);
static_assert(std::is_trivially_copyable_v<CraterRecord>);
static_assert(std::has_unique_object_representations_v<CraterRecord>);

struct RON_CACHE_ALIGN TacticalBattlefieldState {
    u8  weather{0u};                // WeatherType
    u8  day_phase{64u};             // 0..255 (0..159 Day, 160..255 Night)
    u16 crater_count{0u};           // Active craters [0..32]
    u16 crater_write_idx{0u};       // Ring buffer cursor
    u16 weather_ticks_left{1200u};  // Ticks until deterministic weather transition
    u8  pad_hdr[56]{};
    CraterRecord craters[MAX_TACTICAL_CRATERS]{};

    void init() noexcept {
        weather = 0u;
        day_phase = 64u;
        crater_count = 0u;
        crater_write_idx = 0u;
        weather_ticks_left = 1200u;
        for (u32 i = 0u; i < 56u; ++i) pad_hdr[i] = 0u;
        for (u32 i = 0u; i < MAX_TACTICAL_CRATERS; ++i) craters[i] = CraterRecord{};
    }

    bool is_night() const noexcept { return day_phase >= 160u; }

    void record_crater(i16 x_m, i16 z_m, u16 radius_m) noexcept {
        const u16 r = (radius_m < 4u) ? 4u : ((radius_m > 32u) ? 32u : radius_m);
        const u32 slot = crater_write_idx % MAX_TACTICAL_CRATERS;
        craters[slot] = CraterRecord{ x_m, z_m, r, 0u };
        crater_write_idx = static_cast<u16>((crater_write_idx + 1u) % MAX_TACTICAL_CRATERS);
        if (crater_count < MAX_TACTICAL_CRATERS) crater_count++;
    }

    bool is_in_crater(Vec2fx pos_xz) const noexcept {
        const i64 px = static_cast<i64>(pos_xz.x.raw >> 16);
        const i64 pz = static_cast<i64>(pos_xz.z.raw >> 16);
        const u32 cnt = (crater_count < MAX_TACTICAL_CRATERS) ? crater_count : MAX_TACTICAL_CRATERS;
        for (u32 i = 0u; i < cnt; ++i) {
            const i64 dx = px - static_cast<i64>(craters[i].x_m);
            const i64 dz = pz - static_cast<i64>(craters[i].z_m);
            const i64 rr = static_cast<i64>(craters[i].radius_m);
            if (dx * dx + dz * dz <= rr * rr) return true;
        }
        return false;
    }

    void step_1hz(u32 current_tick) noexcept {
        day_phase = static_cast<u8>((day_phase + 1u) & 0xFFu);
        if (weather_ticks_left > 20u) {
            weather_ticks_left = static_cast<u16>(weather_ticks_left - 20u);
        } else {
            weather = static_cast<u8>((weather + 1u + ((current_tick / 1200u) & 1u)) % 4u);
            weather_ticks_left = 1200u;
        }
        const u32 cnt = (crater_count < MAX_TACTICAL_CRATERS) ? crater_count : MAX_TACTICAL_CRATERS;
        for (u32 i = 0u; i < cnt; ++i) {
            if (craters[i].age_ticks < 60000u) craters[i].age_ticks = static_cast<u16>(craters[i].age_ticks + 20u);
        }
    }
};
static_assert(sizeof(TacticalBattlefieldState) == 320);
static_assert(std::is_trivially_copyable_v<TacticalBattlefieldState>);
static_assert(std::has_unique_object_representations_v<TacticalBattlefieldState>);

// Apply hostile-territory attrition once per second (call when current_tick % 20 == 0).
u32 apply_hostile_territory_attrition(
    EntityStore& entities,
    const u8 (&owner_grid)[TERRITORY_CELLS],
    const PlayerEconState (&players)[MAX_PLAYERS],
    const BuildingStore* buildings_or_null = nullptr,
    const TacticalBattlefieldState* battlefield_or_null = nullptr) noexcept;

inline constexpr u32 MAX_RESOURCE_NODES       = 128u;
inline constexpr u16 ARCHETYPE_INFANTRY       = 0u;
inline constexpr u16 ARCHETYPE_CAVALRY        = 1u;
inline constexpr u16 ARCHETYPE_MBT            = 2u;
inline constexpr u16 ARCHETYPE_SHORAD         = 3u;
inline constexpr u16 ARCHETYPE_UCAV           = 4u;
inline constexpr u16 ARCHETYPE_FPV            = 5u;
inline constexpr u16 ARCHETYPE_SUPPLY_WAGON   = 6u;
inline constexpr u16 ARCHETYPE_FIGHTER        = 7u;
inline constexpr u16 ARCHETYPE_CITIZEN        = 8u;
inline constexpr u16 ARCHETYPE_CARAVAN        = 9u;
inline constexpr u16 ARCHETYPE_GENERAL        = 10u;
inline constexpr u16 ARCHETYPE_PATRIOT        = 11u;
inline constexpr u16 ARCHETYPE_SPY            = 12u;
inline constexpr u16 ARCHETYPE_SCOUT          = 13u;
inline constexpr u16 ARCHETYPE_WARSHIP        = 14u;
inline constexpr u16 ARCHETYPE_SUBMARINE      = 15u;
inline constexpr u16 ARCHETYPE_BOMBER         = 16u;
inline constexpr u16 ARCHETYPE_UNIQUE         = 17u;
inline constexpr u16 ARCHETYPE_MERCHANT       = 18u; // Market Rare-Resource trader (Sprint 6)
inline constexpr u16 ARCHETYPE_FISHING_BOAT   = 19u; // Dock coastal Food harvester (Sprint 7)
inline constexpr u16 ARCHETYPE_NAVAL_TRANSPORT= 20u; // Dock amphibious 8-unit transport (Sprint 7)
inline constexpr u16 ARCHETYPE_SCHOLAR        = 21u; // University Scholar (up to 7 per University, +10 Knowledge/min)
inline constexpr u16 ARCHETYPE_COUNT          = 22u;

inline constexpr u8  MAX_UNIVERSITY_SCHOLARS  = 7u;
inline constexpr u16 CITY_ASSIMILATION_TICKS  = 600u;  // 30 s assimilation after city capture
inline constexpr u32 CAPITAL_COUNTDOWN_TICKS  = 1800u; // 90 s capital recapture countdown

inline constexpr i32 SUPPLY_WAGON_AURA_M      = 48;
inline constexpr i32 GENERAL_AURA_M           = 38;
inline constexpr i32 PATRIOT_AURA_M           = 44;
inline constexpr i32 GENERAL_MAX_CRAFT        = 100;
inline constexpr i32 GENERAL_FORCED_MARCH_COST = 40;
inline constexpr i32 GENERAL_ENTRENCH_COST    = 35;
inline constexpr i32 GENERAL_AMBUSH_COST      = 45;
inline constexpr i32 GENERAL_DECOY_COST       = 50;
inline constexpr i32 SPY_BRIBE_COST           = 60;
inline constexpr i32 SPY_SABOTAGE_COST        = 45;
inline constexpr i32 AIRCRAFT_MAX_FUEL        = 100;
inline constexpr u32 GENERAL_FORCED_MARCH_TICKS = 160u; // 8 seconds at 20 Hz
inline constexpr i32 MARKET_LOT_UNITS         = 100;
inline constexpr i32 MARKET_MIN_PRICE         = 25;
inline constexpr i32 MARKET_MAX_PRICE         = 350;

// Returns true if entity at dense_idx is shielded by a living friendly Supply Wagon within 48 m.
bool is_unit_supplied_by_wagon(const EntityStore& entities, u32 dense_idx) noexcept;

// Field resupply once per second: living Supply Wagons heal damaged friendly mobile units within 48 m (+4 HP/s).
u32 step_supply_wagon_resupply_tick(EntityStore& entities, const BuildingStore* buildings_or_null = nullptr) noexcept;

// Returns true if entity at dense_idx is inside a living friendly General's 38 m golden command aura.
bool is_unit_in_general_aura(const EntityStore& entities, u32 dense_idx) noexcept;

// Returns true if entity at dense_idx is inside a living friendly Patriot's 44 m aura.
bool is_unit_in_patriot_aura(const EntityStore& entities, u32 dense_idx) noexcept;

// Regenerate General/Spy Craft (+5/s up to GENERAL_MAX_CRAFT) and grant +2 HP/s aura vigor to nearby friendlies (1 Hz).
u32 step_general_craft_and_aura_tick(EntityStore& entities) noexcept;

// Spend GENERAL_FORCED_MARCH_COST Craft from a living General owned by player_id to activate Forced March (+35% speed).
bool trigger_general_forced_march(
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u8 player_id,
    EntityHandle general_or_null = NULL_ENTITY) noexcept;

// General abilities: 0=ForcedMarch, 1=Entrench (fortify nearby infantry), 2=Ambush (cloak nearby), 3=Decoy (spawn 2 decoys)
bool trigger_general_ability(
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u8 player_id,
    u8 ability_id,
    EntityHandle general_or_null = NULL_ENTITY) noexcept;

// Spy abilities: 0=ToggleCloak, 1=Bribe enemy unit, 2=Informer (reveal enemy), 3=Sabotage enemy building/unit
bool trigger_spy_ability(
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u8 player_id,
    u8 ability_id,
    EntityHandle spy_handle,
    EntityHandle target_handle) noexcept;

// Live Market Commodity Exchange: buy or sell MARKET_LOT_UNITS (100) of Food/Timber/Metal/Oil for Wealth.
bool market_exchange_trade(
    PlayerEconState& player,
    ResourceType commodity,
    bool is_buy,
    bool super_collider_discount = false) noexcept;

enum class ResourceNodeKind : u8 {
    TimberForest  = 0,
    MetalMountain = 1,
    OilField      = 2,
    AncientRuins  = 3,
    RareSilk      = 4, // +25 Wealth/min & +10% commerce cap
    RareSpice     = 5, // +25 Food/min & +15 Wealth/min
    RareUranium   = 6, // +25 Knowledge/min & +15 Metal/min
    RareGems      = 7, // +35 Wealth/min & +10 Knowledge/min
};

// -------------------------------------------------------------------------
// ResourceNodeStore: 128-Max Map Resource Nodes (1600 B, Cache-Aligned POD)
// -------------------------------------------------------------------------
struct RON_CACHE_ALIGN ResourceNodeStore {
    u32    active_count{0u};
    u32    pad_meta[15]{};
    Vec2fx pos_xz[MAX_RESOURCE_NODES]{};
    u16    amount_remaining[MAX_RESOURCE_NODES]{};
    u8     kind[MAX_RESOURCE_NODES]{};
    u8     claimed[MAX_RESOURCE_NODES]{};

    void init() noexcept;
};

static_assert(std::is_trivially_copyable_v<ResourceNodeStore>);
static_assert(std::has_unique_object_representations_v<ResourceNodeStore>);
static_assert(sizeof(ResourceNodeStore) % CACHE_LINE_BYTES == 0);

// Deterministically populate Timber, Metal, Oil, Rare Resources, and Ancient Ruins nodes.
void resource_nodes_populate(
    ResourceNodeStore& nodes,
    u64 seed,
    const Vec2fx* capitals,
    u32 num_players) noexcept;

// Step resource node harvesting (Citizens within 22m gather resources), Rare Resource claiming, and Ruins claiming.
// Call once per second (current_tick % 20 == 0). Returns count of Ancient Ruins claimed this call.
u32 step_resource_nodes_tick(
    ResourceNodeStore& nodes,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState* techs_or_null = nullptr,
    DeterministicRng* rng_or_null = nullptr,
    const BuildingStore* buildings_or_null = nullptr) noexcept;

// Idle Citizens automatically seek the nearest active Timber/Metal/Oil node within 180 m.
u32 step_citizen_auto_gather_tick(
    EntityStore& entities,
    const ResourceNodeStore& nodes) noexcept;

struct BuildingStore;
struct TechState;
class DeterministicRng;
struct TechState;

struct CaravanTickResult {
    u32 spawned{0u};
    u32 deliveries{0u};
    u32 wealth_earned{0u};
};

// Living Trade Caravans (call at 1 Hz)
CaravanTickResult step_trade_caravans_tick(
    EntityStore& entities,
    const BuildingStore& buildings,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS]) noexcept;

} // namespace ron
