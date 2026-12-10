#pragma once

#include "entity_handle.hpp"
#include "entity_soa.hpp"
#include "core/fixed_math.hpp"
#include "core/fixed_geom.hpp"
#include <type_traits>

namespace ron {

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
    u8  pad_flags{0u};
    u32 pad_tail[11]{};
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
// Optional surface_grid (512x512, 0=water, non-zero=land) masks water cells to 0 (neutral).
// Updates players[0..7].territory_cells deterministically.
void territory_rasterize_fixed(
    const TerritoryAnchor* anchors,
    u32 anchor_count,
    const u8* surface_grid_or_null,
    u8 (&out_owner)[TERRITORY_CELLS],
    PlayerEconState (&players)[MAX_PLAYERS]) noexcept;

// Query 1-based owner (0 = neutral, 1..8 = player_id + 1) at world XZ meters.
u8 territory_owner_at_world(const u8 (&owner_grid)[TERRITORY_CELLS], Vec2fx pos_xz) noexcept;

// Apply hostile-territory attrition once per second (call when current_tick % 20 == 0).
// Returns total HP drained across all affected units.
u32 apply_hostile_territory_attrition(
    EntityStore& entities,
    const u8 (&owner_grid)[TERRITORY_CELLS],
    const PlayerEconState (&players)[MAX_PLAYERS]) noexcept;


inline constexpr u32 MAX_RESOURCE_NODES = 128u;
inline constexpr u16 ARCHETYPE_SUPPLY_WAGON = 6u;
inline constexpr u16 ARCHETYPE_CITIZEN      = 8u;
inline constexpr u16 ARCHETYPE_CARAVAN      = 9u;
inline constexpr i32 SUPPLY_WAGON_AURA_M    = 48;

// Returns true if entity at dense_idx is shielded by a living friendly Supply Wagon within 48 m.
bool is_unit_supplied_by_wagon(const EntityStore& entities, u32 dense_idx) noexcept;

// Field resupply once per second: living Supply Wagons heal damaged friendly mobile units within 48 m (+4 HP/s).
u32 step_supply_wagon_resupply_tick(EntityStore& entities) noexcept;

enum class ResourceNodeKind : u8 {
    TimberForest  = 0,
    MetalMountain = 1,
    OilField      = 2,
    AncientRuins  = 3,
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

// Deterministically populate Timber, Metal, Oil, and Ancient Ruins nodes around capitals & neutral map.
void resource_nodes_populate(
    ResourceNodeStore& nodes,
    u64 seed,
    const Vec2fx* capitals,
    u32 num_players) noexcept;

// Step resource node harvesting (Citizens within 22m gather resources) and Ruins claiming (any unit within 18m).
// Call once per second (current_tick % 20 == 0). Returns count of Ancient Ruins claimed this call.
u32 step_resource_nodes_tick(
    ResourceNodeStore& nodes,
    const EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS]) noexcept;


// Step 4: Idle Citizens automatically seek the nearest active Timber/Metal/Oil node within 180 m.
// Returns number of idle Citizens dispatched.
u32 step_citizen_auto_gather_tick(
    EntityStore& entities,
    const ResourceNodeStore& nodes) noexcept;

struct BuildingStore;
struct TechState;

struct CaravanTickResult {
    u32 spawned{0u};
    u32 deliveries{0u};
    u32 wealth_earned{0u};
};

// Living Trade Caravans (call at 1 Hz): completed Markets spawn & shuttle caravans between
// friendly cities (or Market <-> City), earning Wealth & Food on each completed leg.
CaravanTickResult step_trade_caravans_tick(
    EntityStore& entities,
    const BuildingStore& buildings,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS]) noexcept;

} // namespace ron
