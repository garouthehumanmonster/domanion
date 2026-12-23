#pragma once

#include "economy_territory.hpp"
#include "combat_projectiles.hpp"
#include "entity_soa.hpp"
#include "core/result.hpp"
#include <type_traits>

namespace ron {

namespace db { class GameDb; }

inline constexpr u32 MAX_BUILDINGS         = 2048u;
inline constexpr u32 BUILDING_QUEUE_CAP    = 8u;
inline constexpr u8  MAX_BUILDING_GARRISON = 6u;
inline constexpr u8  NUM_AGES              = 8u;
inline constexpr u8  NUM_TECHS             = 24u; // 16 Library + 4 Future + 4 Building Internal Techs

enum class BuildingType : u16 {
    CityCenter   = 0,
    Farm         = 1,
    LumberCamp   = 2,
    Mine         = 3,
    OilWell      = 4,
    Market       = 5,
    University   = 6,
    Barracks     = 7,
    ArmorFactory = 8,
    Airbase      = 9,
    Fort         = 10,
    MissileSilo  = 11,
    Senate       = 12,
    Wonder       = 13,
    Dock         = 14,
    Granary      = 15, // City Farm booster (+20% Food)
    LumberMill   = 16, // City Lumber Camp booster (+20% Timber, +15% building HP)
    Smelter      = 17, // City Mine booster (+20% Metal, logistics)
    Temple       = 18, // Religion (+12m border push + Taxation Wealth from % territory)
    Refinery     = 19, // Empire-wide +33% Oil gather rate
    Count        = 20,
};

// Tech bit indices (0..15 standard across 4 tracks x 4 tiers, 16..19 Future Techs in Age VIII)
namespace TechBit {
    inline constexpr u8 Civic1    = 0u;
    inline constexpr u8 Civic2    = 1u;
    inline constexpr u8 Civic3    = 2u;
    inline constexpr u8 Civic4    = 3u;
    inline constexpr u8 Military1 = 4u;
    inline constexpr u8 Military2 = 5u;
    inline constexpr u8 Military3 = 6u;
    inline constexpr u8 Military4 = 7u;
    inline constexpr u8 Commerce1 = 8u;
    inline constexpr u8 Commerce2 = 9u;
    inline constexpr u8 Commerce3 = 10u;
    inline constexpr u8 Commerce4 = 11u;
    inline constexpr u8 Science1  = 12u;
    inline constexpr u8 Science2  = 13u;
    inline constexpr u8 Science3  = 14u;
    inline constexpr u8 Science4  = 15u;
    // Age VIII Future Techs (Rise of Nations)
    inline constexpr u8 FutureAI               = 16u; // Instant unit training boost & +20% unit HP
    inline constexpr u8 FutureGlobalProsperity = 17u; // Unlimited commerce cap & +40% all income
    inline constexpr u8 FutureMissileShield    = 18u; // Nuclear missile defense shield
    inline constexpr u8 FutureWorldGovernment  = 19u; // Instant city capture & +40 m border expansion
    // Sprint 18: Building Internal Economic Upgrades (Granary / LumberMill / Smelter / Refinery)
    inline constexpr u8 CropRotation           = 20u; // Granary Tier-2: +15% Food gather rate
    inline constexpr u8 Sawmill                = 21u; // LumberMill Tier-2: +15% Timber gather rate
    inline constexpr u8 BlastFurnace           = 22u; // Smelter Tier-2: +15% Metal gather rate
    inline constexpr u8 CrackingTower          = 23u; // Refinery Tier-2: +20% Oil gather rate
} // namespace TechBit


// -------------------------------------------------------------------------
// Sprint 6: 14 Authentic Rise-of-Nations National Wonders (Ages II - VIII)
// -------------------------------------------------------------------------
enum class WonderType : u8 {
    None            = 0,
    Pyramids        = 1,  // Age II:  +20% Food, +1 City Limit, +50 Food/Timber cap
    Colossus        = 2,  // Age II:  +50 Pop Cap, +30% Wealth, +50 Commerce Cap
    HangingGardens  = 3,  // Age II:  +50 Knowledge/min, -20% tech cost
    TerraCottaArmy  = 4,  // Age III: Free Light Inf every 30 s
    PorcelainTower  = 5,  // Age III: +200% Rare Resource income, passive rare buffs in borders
    Versailles      = 6,  // Age IV:  Supply Wagons heal nearby armies (2x), -50% Library tech cost
    AngkorWat       = 7,  // Age IV:  +50% Metal, -25% military unit cost
    TajMahal        = 8,  // Age V:   +100% Building HP, +100% Wealth, border push
    StatueOfLiberty = 9,  // Age VI:  Instant free unit upgrades, zero attrition
    EiffelTower     = 10, // Age VI:  +200% Oil, +6 border radius (+48 m), +50% Fort range
    Kremlin         = 11, // Age VII: +200% enemy attrition, free Spy
    Pentagon        = 12, // Age VII: +33% Air/Ground build speed, +20% combat armor
    SpaceProgram    = 13, // Age VIII: Reveals entire map, +50% Air/Missile damage
    SuperCollider   = 14, // Age VIII: Instant tech research, -50% Market spread
    Count           = 15
};
inline constexpr u32 NUM_WONDER_TYPES = 14u;
inline constexpr u8  WONDER_VICTORY_POINTS_REQUIRED = 8u;
inline constexpr u8  PATRIOT_RESPAWN_SECONDS = 45u;

struct WonderSpec {
    WonderType     type;
    u8             min_age;        // 1..7 (Ages II..VIII)
    u8             wonder_points;  // 1..5 Wonder Points toward Wonder Victory
    u8             visual_variant; // 0..6 mapping into GPU Wonder slots 87..93
    u16            build_ticks;    // At 20 Hz
    u16            pad0;
    ResourceBundle cost;
    const char*    name;
};

const WonderSpec& get_wonder_spec(WonderType type) noexcept;

// -------------------------------------------------------------------------
// Sprint 17: 12 Nation-Specific Unique Unit Profiles & Terraced Unit Costs
// -------------------------------------------------------------------------
struct NationUniqueUnitSpec {
    u8          nation_id;
    u16         hp_pct;
    u16         dmg_pct;
    u16         speed_pct;
    i16         range_bonus_m;
    u8          auto_entrench; // 1 = American Marines auto-entrench when stationary
    const char* name;
    const char* perk_label;
};

const NationUniqueUnitSpec& get_nation_unique_unit_spec(u8 nation_id) noexcept;

// Rise of Nations Terraced ('Ramping') Unit Cost: +5% per existing combat unit of same archetype (max +100%)
ResourceBundle compute_ramping_unit_cost(
    const EntityStore& entities,
    u8 player_id,
    u16 archetype_id,
    const ResourceBundle& base_cost) noexcept;

struct AgeSpec {
    u8             age_index{0u};
    const char*    name{""};
    ResourceBundle advance_cost{};
    i64            base_commerce_cap_pm{150};
    u32            pop_cap_bonus{0u};
    fx32           city_border_bonus_m{};
};

struct BuildingSpec {
    BuildingType   type{BuildingType::CityCenter};
    u8             min_age{0u};
    ResourceBundle cost{};
    ResourceBundle income_pm{};
    i32            max_hp{1000};
    u16            build_ticks{100u};
    fx32           radius_m{fx32::from_int(8)};
    fx32           border_radius_m{};
    u32            pop_cap_bonus{0u};
};

struct UnitTrainSpec {
    u16            archetype_id{0u};
    u8             min_age{0u};
    u64            required_tech_mask{0ull};
    ResourceBundle cost{};
    u16            train_ticks{60u};
    MovementDomain domain{MovementDomain::Land_Infantry};
    i32            max_hp{100};
    fx32           move_speed{fx32::from_int(8)};
    fx32           radius_m{fx32::one()};
    u8             aps_charges{0u};
    i32            max_capacitor{0};
};

struct TechSpec {
    u8             tech_id{0u};
    u8             min_age{0u};
    u8             track{0u}; // 0=Civic, 1=Military, 2=Commerce, 3=Science, 4=Future
    u64            prereq_mask{0ull};
    ResourceBundle cost{};
};

// -------------------------------------------------------------------------
// TechState: 64-Byte POD per Player (8 Players = 512 B)
// -------------------------------------------------------------------------
struct RON_CACHE_ALIGN TechState {
    u64 unlocked_mask{0ull};
    u8  current_age{0u};    // 0 = Age I .. 7 = Age VIII
    u8  civic_level{0u};
    u8  military_level{0u};
    u8  commerce_level{0u};
    u8  science_level{0u};
    u8  pad[51]{};

    bool has_tech(u8 tech_id) const noexcept {
        if (tech_id >= 64u) return false;
        return (unlocked_mask & (1ull << tech_id)) != 0ull;
    }
};

static_assert(sizeof(TechState) == 64);
static_assert(std::is_trivially_copyable_v<TechState>);
static_assert(std::has_unique_object_representations_v<TechState>);

// -------------------------------------------------------------------------
// BuildingStore: 2,048-Max Dense POD SoA inside SimState
// -------------------------------------------------------------------------
struct RON_CACHE_ALIGN BuildingStore {
    u32 active_count{0u};
    u32 next_uid{1u};
    u8  territory_dirty{0u};
    u8  wonder_owner[16]{};                  // 0xFF = unbuilt, 0..7 = owner player_id (global uniqueness)
    u8  player_wonder_points[MAX_PLAYERS]{}; // Accumulated Wonder Points per player
    u8  patriot_respawn_sec[MAX_PLAYERS]{};  // 45 s Patriot auto-respawn timer after death
    u8  gov_tier_mask[MAX_PLAYERS]{};        // 3 stacking era gov pairs (bits 0..5 = Despot..Capitalism)
    u8  pad_meta[15]{};                      // Exact 64-byte header alignment

    u32          uid[MAX_BUILDINGS];
    u16          type_id[MAX_BUILDINGS];
    u8           player_id[MAX_BUILDINGS];
    u8           completed[MAX_BUILDINGS];
    Vec3fx       pos[MAX_BUILDINGS];
    fx32         radius[MAX_BUILDINGS];
    fx32         territory_radius[MAX_BUILDINGS];
    i32          hp[MAX_BUILDINGS];
    i32          max_hp[MAX_BUILDINGS];
    u16          build_progress_ticks[MAX_BUILDINGS];
    u16          build_total_ticks[MAX_BUILDINGS];
    u16          train_queue[MAX_BUILDINGS][BUILDING_QUEUE_CAP];
    u8           train_queue_count[MAX_BUILDINGS];
    u8           silo_missiles[MAX_BUILDINGS];
    u16          train_ticks_left[MAX_BUILDINGS];
    Vec2fx       rally_point_xz[MAX_BUILDINGS];
    EntityHandle mirror_entity[MAX_BUILDINGS];
    u8           garrison_count[MAX_BUILDINGS];
    u16          garrison_archetype[MAX_BUILDINGS][MAX_BUILDING_GARRISON];
    u16          garrison_hp[MAX_BUILDINGS][MAX_BUILDING_GARRISON];
    u8           wonder_type[MAX_BUILDINGS];         // WonderType (1..14) for BuildingType::Wonder (2048 B = 32*64 B)
    u16          assimilation_ticks[MAX_BUILDINGS];  // Remaining assimilation ticks after capture (4096 B = 64*64 B)
    u8           city_tier[MAX_BUILDINGS];           // 0=Small, 1=Large, 2=Major City (2048 B = 32*64 B)
    u8           scholar_count[MAX_BUILDINGS];       // 0..7 Scholars garrisoned in University (2048 B = 32*64 B)
    u8           original_owner[MAX_BUILDINGS];      // Original owner player_id for Capital tracking (2048 B = 32*64 B)
    u8           is_capital[MAX_BUILDINGS];          // 1 if this CityCenter is a nation's Capital (2048 B = 32*64 B)

    void init() noexcept;
    u32 find_by_uid(u32 building_uid) const noexcept;
    void remove_at_dense(u32 idx, EntityStore& entities) noexcept;
};

static_assert(std::is_trivially_copyable_v<BuildingStore>);
static_assert(std::has_unique_object_representations_v<BuildingStore>);
static_assert(sizeof(BuildingStore) % CACHE_LINE_BYTES == 0);

// Static Age I-VIII, Building, Unit, and Tech data tables (zero-heap, ROM-safe)
const AgeSpec&       get_age_spec(u8 age_index) noexcept;
const BuildingSpec&  get_building_spec(BuildingType type) noexcept;
const UnitTrainSpec& get_unit_train_spec(u16 archetype_id) noexcept;
const TechSpec&      get_tech_spec(u8 tech_id) noexcept;

BuildingSpec  resolve_building_spec(BuildingType type, const db::GameDb* game_db_or_null = nullptr) noexcept;
UnitTrainSpec resolve_unit_train_spec(u16 archetype_id, const db::GameDb* game_db_or_null = nullptr) noexcept;
TechSpec      resolve_tech_spec(u8 tech_id, const db::GameDb* game_db_or_null = nullptr) noexcept;

// Rise of Nations City Limit (base 2 + Civic tech + Pyramids) and Economic Radius (96/128/160 m)
u32 compute_city_limit(const BuildingStore& buildings, const TechState& tech, u8 player_id) noexcept;
i32 compute_city_economic_radius_m(u8 city_tier, u8 nation_id) noexcept;
u32 count_city_farms(const BuildingStore& buildings, u32 city_idx) noexcept;

// Escalating duplicate cost (Rise of Nations: +10% per existing building of same type)
ResourceBundle compute_escalated_building_cost(
    const BuildingStore& buildings,
    u8 player_id,
    BuildingType type,
    const db::GameDb* game_db_or_null = nullptr) noexcept;

// City Growth Tier (0 = Small, 1 = Large, 2 = Major) based on nearby player buildings & Age
u8 compute_city_tier(
    const BuildingStore& buildings,
    u32 city_idx,
    u8 player_age) noexcept;

// Place a building (validates Age, resources, territory, coastal Dock check, spawns mirror entity).
Result<u32> building_place(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS],
    const u8 (&territory_owner)[TERRITORY_CELLS],
    u8 player_id,
    BuildingType type,
    Vec2fx pos_xz,
    bool instant_complete = false,
    const u8* surface_grid_or_null = nullptr,
    const db::GameDb* game_db_or_null = nullptr,
    WonderType wonder_type = WonderType::None) noexcept;

// Enqueue a unit for training at a completed building.
Result<void> building_enqueue_train(
    BuildingStore& buildings,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS],
    u32 building_uid,
    u8 player_id,
    u16 unit_archetype_id,
    const db::GameDb* game_db_or_null = nullptr) noexcept;

// Research a tech bit for player_id (checks Age, prereqs, resources, updates bonuses).
Result<void> tech_try_research(
    PlayerEconState& player,
    TechState& tech,
    u8 tech_id,
    const db::GameDb* game_db_or_null = nullptr,
    const BuildingStore* buildings_or_null = nullptr,
    u8 player_id = 0u) noexcept;

// Advance player_id to current_age + 1 (Age I -> Age VIII) with automatic global unit/building upgrade.
Result<void> tech_try_advance_age(
    PlayerEconState& player,
    TechState& tech,
    BuildingStore& buildings,
    EntityStore* entities_or_null = nullptr,
    u8 player_id = 0u,
    const db::GameDb* game_db_or_null = nullptr) noexcept;

// Choose Senate Government (1..6) and spawn/refresh Patriot unit at player's Senate/CityCenter.
Result<void> senate_choose_government(
    PlayerEconState (&players)[MAX_PLAYERS],
    BuildingStore& buildings,
    EntityStore& entities,
    u8 player_id,
    GovernmentType gov) noexcept;

// Sprint 6 helpers: Wonder ownership, stacking Government queries, Patriot 45s respawn/auras, Terra Cotta spawn
bool player_owns_wonder(const BuildingStore& buildings, u8 player_id, WonderType wt) noexcept;
bool player_has_government(const BuildingStore& buildings, const PlayerEconState& p, u8 player_id, GovernmentType gov) noexcept;
u32  step_patriot_respawn_and_auras_1hz(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS]) noexcept;
u32  step_wonders_periodic_1hz(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u32 current_tick) noexcept;

// Town Alarm Bell: toggle nearby Citizens garrisoning into/out of friendly CityCenters.
u32 trigger_town_alarm(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u8 player_id,
    u8 mode = 2u) noexcept; // 0=off, 1=on, 2=toggle

// Step all buildings for one 20 Hz tick.
u32 buildings_step_tick(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS],
    u8 (&territory_owner)[TERRITORY_CELLS],
    const u8* surface_grid_or_null = nullptr,
    const db::GameDb* game_db_or_null = nullptr) noexcept;

// Phase C: CityCenter/Fort Garrisoning (max 6 units per building)
bool building_garrison_unit(
    BuildingStore& buildings,
    EntityStore& entities,
    u32 building_idx,
    EntityHandle unit_handle) noexcept;

u32 building_ungarrison_all(
    BuildingStore& buildings,
    EntityStore& entities,
    u32 building_idx,
    const db::GameDb* game_db_or_null = nullptr) noexcept;

// Step 1 Gameplay Vertical Slice: City Capture, Garrison Fire, Citizen Build Boost, Unit Separation
struct CityCaptureResult {
    u32 captured_count{0u};
    u8  last_new_owner{0xFFu};
    u8  last_old_owner{0xFFu};
};

CityCaptureResult step_city_capture_and_garrison_tick(
    BuildingStore& buildings,
    EntityStore& entities,
    ProjectileStore& projectiles,
    const SpatialGrid& grid,
    u32 current_tick,
    CombatTickStats& out_stats) noexcept;

void step_unit_separation_tick(
    EntityStore& entities,
    const SpatialGrid& grid,
    const BuildingStore& buildings) noexcept;


// -------------------------------------------------------------------------
// Sprint 7: Naval Transport Cargo (8 ground units/ship) & Fishing Boat Gather
// -------------------------------------------------------------------------
inline constexpr u32 MAX_ACTIVE_TRANSPORTS  = 64u;
inline constexpr u32 TRANSPORT_MAX_CARGO    = 8u;
inline constexpr u32 AIRBASE_MAX_AIRCRAFT   = 6u;

struct RON_CACHE_ALIGN TransportCargoStore {
    u32          active_count{0u};
    u32          pad_meta[15]{};
    EntityHandle transport_handle[MAX_ACTIVE_TRANSPORTS];                 // 64 * 4 = 256 B
    u8           cargo_count[MAX_ACTIVE_TRANSPORTS];                      // 64 B
    u8           pad_c[64]{};                                             // 64 B (keeps 64-byte alignment)
    u16          passenger_arch[MAX_ACTIVE_TRANSPORTS][TRANSPORT_MAX_CARGO]; // 1024 B
    i32          passenger_hp[MAX_ACTIVE_TRANSPORTS][TRANSPORT_MAX_CARGO];   // 2048 B
    i32          passenger_max_hp[MAX_ACTIVE_TRANSPORTS][TRANSPORT_MAX_CARGO]; // 2048 B

    void init() noexcept;
    u32  find_slot(EntityHandle transport_h) const noexcept;
    u8   cargo_count_for(EntityHandle transport_h) const noexcept;
};

static_assert(std::is_trivially_copyable_v<TransportCargoStore>);
static_assert(std::has_unique_object_representations_v<TransportCargoStore>);
static_assert(sizeof(TransportCargoStore) % CACHE_LINE_BYTES == 0);

bool transport_embark_unit(
    TransportCargoStore& transports,
    EntityStore& entities,
    EntityHandle transport_h,
    EntityHandle unit_h) noexcept;

u32 transport_disembark_all(
    TransportCargoStore& transports,
    EntityStore& entities,
    EntityHandle transport_h,
    Vec2fx beach_xz,
    const u8* surface_grid_or_null = nullptr) noexcept;

void transport_prune_dead(
    TransportCargoStore& transports,
    const EntityStore& entities) noexcept;

u32 step_fishing_boats_1hz(
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    const u8* surface_grid_or_null = nullptr) noexcept;

} // namespace ron
