#pragma once

#include "core/types.hpp"
#include "sim/entity_handle.hpp"
#include "render/entity_types.hpp"
#include "render/vfx_types.hpp"
#include <cstddef>
#include <type_traits>

namespace ron::bridge {

inline constexpr u32 BRIDGE_MAX_EVENTS       = 2048u;
inline constexpr u32 BRIDGE_OVERLAY_DIM      = 512u;
inline constexpr u32 BRIDGE_OVERLAY_CELLS    = BRIDGE_OVERLAY_DIM * BRIDGE_OVERLAY_DIM; // 262,144
inline constexpr u32 BRIDGE_MAX_SELECTION    = 256u;
inline constexpr u32 BRIDGE_MAX_PROJECTILES  = 1024u;
inline constexpr double BRIDGE_SIM_TICK_DT_S = 0.05; // 20 Hz
inline constexpr u32 BRIDGE_MAX_STEPS_FRAME  = 4u;

// -------------------------------------------------------------------------
// SimEventType: Render/Audio/VFX event tags emitted by the simulation bridge
// -------------------------------------------------------------------------
enum class SimEventType : u16 {
    None          = 0,
    UnitSpawned   = 1,
    UnitDestroyed = 2,
    WeaponFired   = 3,
    Explosion     = 4,
    HitImpact     = 5,
    OrderAck         = 6,
    CraterCreated    = 7,
    AgeAdvanced      = 8,
    AlertUnderAttack = 9,
    TownAlarm        = 10,
    WonderBuilt      = 11,
    DiplomacyChanged = 12,
    SpyAction        = 13,
};

// -------------------------------------------------------------------------
// SimEvent: 32-Byte POD event consumed by VFX, Audio, and UI layers
// -------------------------------------------------------------------------
struct alignas(8) SimEvent {
    u32          tick{0};          // offset 0
    EntityHandle source{NULL_ENTITY}; // offset 4
    EntityHandle target{NULL_ENTITY}; // offset 8
    float        pos[3]{0.0f, 0.0f, 0.0f}; // offset 12 (world meters)
    SimEventType type{SimEventType::None}; // offset 24
    u8           player_id{0};     // offset 26
    u8           sub_type{0};      // offset 27 (weapon/vfx/sfx variant)
    float        magnitude{0.0f};  // offset 28 (radius/damage/intensity)
};

static_assert(sizeof(SimEvent) == 32);
static_assert(alignof(SimEvent) == 8);
static_assert(std::is_trivially_copyable_v<SimEvent>);
static_assert(offsetof(SimEvent, tick) == 0);
static_assert(offsetof(SimEvent, source) == 4);
static_assert(offsetof(SimEvent, target) == 8);
static_assert(offsetof(SimEvent, pos) == 12);
static_assert(offsetof(SimEvent, type) == 24);
static_assert(offsetof(SimEvent, player_id) == 26);
static_assert(offsetof(SimEvent, sub_type) == 27);
static_assert(offsetof(SimEvent, magnitude) == 28);

// -------------------------------------------------------------------------
// SimEventRing: Fixed-capacity 2048-event POD ring (64 KiB + 8 B)
// -------------------------------------------------------------------------
struct alignas(8) SimEventRing {
    u32      count{0};
    u32      dropped{0};
    SimEvent events[BRIDGE_MAX_EVENTS]{};

    void clear() noexcept {
        count = 0u;
        dropped = 0u;
    }

    bool push(const SimEvent& ev) noexcept {
        if (count >= BRIDGE_MAX_EVENTS) {
            ++dropped;
            return false;
        }
        events[count++] = ev;
        return true;
    }
};

static_assert(std::is_trivially_copyable_v<SimEventRing>);

// -------------------------------------------------------------------------
// SelectionSet: Fixed-capacity player selection handles passed into extract
// -------------------------------------------------------------------------
struct SelectionSet {
    u32          count{0};
    EntityHandle handles[BRIDGE_MAX_SELECTION]{};

    void clear() noexcept { count = 0u; }

    bool add(EntityHandle h) noexcept {
        if (h.is_null() || count >= BRIDGE_MAX_SELECTION) return false;
        for (u32 i = 0; i < count; ++i) {
            if (handles[i] == h) return true;
        }
        handles[count++] = h;
        return true;
    }

    bool contains(EntityHandle h) const noexcept {
        if (h.is_null()) return false;
        for (u32 i = 0; i < count; ++i) {
            if (handles[i] == h) return true;
        }
        return false;
    }
};


// -------------------------------------------------------------------------
// RenderProjectile: 28-Byte POD projectile mirror for visible tracers/arcs
// -------------------------------------------------------------------------
struct alignas(4) RenderProjectile {
    float pos_prev[3]{0.0f, 0.0f, 0.0f};
    float pos_curr[3]{0.0f, 0.0f, 0.0f};
    u8    kind{0u};
    u8    player_id{0u};
    u16   pad{0u};
};
static_assert(sizeof(RenderProjectile) == 28);
static_assert(std::is_trivially_copyable_v<RenderProjectile>);

inline constexpr u32 BRIDGE_MAX_RESOURCE_NODES = 128u;
inline constexpr u32 BRIDGE_MAX_BUILDINGS      = 128u;

struct alignas(4) RenderResourceNode {
    float x{0.0f};
    float z{0.0f};
    u8    kind{0u};
    u8    claimed{0u};
    u16   amount{0u};
};
static_assert(sizeof(RenderResourceNode) == 12);
static_assert(std::is_trivially_copyable_v<RenderResourceNode>);

struct alignas(4) RenderBuildingInfo {
    EntityHandle mirror_handle{NULL_ENTITY};
    float x{0.0f};
    float z{0.0f};
    float rally_x{0.0f};
    float rally_z{0.0f};
    float progress{1.0f};
    float train_progress{0.0f};
    u16   hp{0u};
    u16   max_hp{0u};
    u8    player_id{0u};
    u8    type_id{0u};
    u8    garrison_count{0u};
    u8    completed{1u};
    u8    train_queue_count{0u};
    u8    train_arch{0u};
    u8    wonder_type{0u};
    u8    is_capital{0u};
    u16   assimilation_ticks{0u};
    u8    city_tier{0u};
    u8    scholar_count{0u};
};
static_assert(sizeof(RenderBuildingInfo) == 44);
static_assert(std::is_trivially_copyable_v<RenderBuildingInfo>);

// -------------------------------------------------------------------------
// RenderSnapshot: Double-buffered POD Sim->Render snapshot (~2.69 MiB each)
// -------------------------------------------------------------------------
struct RON_CACHE_ALIGN RenderSnapshot {
    u32 tick{0};
    u32 entity_count{0};
    u32 total_spawned{0};
    u32 total_destroyed{0};
    u64 state_hash{0};
    u32 selected_count{0};
    u32 pad_header[9]{}; // Pad header to 64 B cache line

    // 32,768 * 64 B = 2.00 MiB (render-ready std430 EntityInstance array)
    render::EntityInstance entities[MAX_ENTITIES]{};

    // 32,768 * 4 B = 128 KiB (parallel dense-index -> EntityHandle lookup for UI/picking)
    EntityHandle entity_handles[MAX_ENTITIES]{};

    // 512 x 512 = 256 KiB territory owner mirror (Gate 19 sync)
    u8 territory_owner[BRIDGE_OVERLAY_CELLS]{};

    // 512 x 512 = 256 KiB fog-of-war visibility mirror (Gate 23 sync)
    u8 fog_vis[BRIDGE_OVERLAY_CELLS]{};

    // 2048 * 32 B + 8 B = ~64 KiB SimEvent ring for VFX/SFX/UI consumers
    SimEventRing events{};

    // Gate 19 player economy HUD mirror (8 players x 6 resources in whole units + stats)
    i64 player_resources[8][6]{};
    i64 player_income_pm[8][6]{};
    u64 player_tech_mask[8]{};
    u32 player_pop_used[8]{};
    u32 player_pop_cap[8]{};
    u32 player_territory_cells[8]{};
    u8  player_age[8]{};
    u8  player_alive[8]{};
    u8  armageddon_clock{12u};
    u8  match_over{0u};
    u8  winner_player_id{0xFFu};
    u8  pad_strat[5]{};

    // Phase A: Active ballistic projectiles for tracer VFX rendering
    u32              projectile_count{0u};
    RenderProjectile projectiles[BRIDGE_MAX_PROJECTILES]{};

    // Phase C+D: Map resource nodes & building construction/garrison/rally mirror
    u32                resource_node_count{0u};
    RenderResourceNode resource_nodes[BRIDGE_MAX_RESOURCE_NODES]{};
    u32                building_count{0u};
    RenderBuildingInfo buildings[BRIDGE_MAX_BUILDINGS]{};

    // RoN 2026 v5 Empire / Diplomacy / Victory / Alert mirror
    u8   player_government[8]{};
    u8   player_nation[8]{};
    u8   player_town_alarm[8]{};
    u8   player_wonders[8]{};
    u8   player_rare_mask[8]{};
    u8   player_future_mask[8]{};
    u8   victory_reason{0u};
    u8   wonder_victory_player{0xFFu};
    u8   territory_leader{0xFFu};
    u8   pad_v5{0u};
    u32  wonder_countdown_ticks{0u};
    u32  territory_countdown_ticks{0u};
    u32  player_score[8]{};
    i32  player_market_price[8][4]{};
    u16  diplomacy_row[8]{};
    u32  player_under_attack_tick[8]{};
    i16  player_under_attack_x[8]{};
    i16  player_under_attack_z[8]{};
    u32  player_idle_citizens[8]{};
    u8   player_wonder_points[8]{};
    u8   player_patriot_respawn[8]{};
    u8   player_gov_mask[8]{};
    u8   weather_type{0u};
    u8   day_phase{64u};
    u16  crater_count{0u};
    u8   pad_s6[4]{};
    // Sprint 10: Authentic RoN Commerce Cap, City Limit, Capital Countdown, and Gatherer Counts
    i64  player_commerce_cap_pm[8][6]{};
    u32  player_cities_owned[8]{};
    u32  player_city_limit[8]{};
    u32  player_capital_countdown[8]{};
    u16  player_gatherers[8][6]{};
    u8   wonder_owner[16]{}; // 0xFF = unbuilt, 0..7 = owner player_id

    bool is_fog_explored(float wx, float wz) const noexcept {
        const i32 cx = static_cast<i32>(wx * (static_cast<float>(BRIDGE_OVERLAY_DIM) / 4096.0f));
        const i32 cz = static_cast<i32>(wz * (static_cast<float>(BRIDGE_OVERLAY_DIM) / 4096.0f));
        const u32 ux = (cx < 0) ? 0u : ((cx >= static_cast<i32>(BRIDGE_OVERLAY_DIM)) ? (BRIDGE_OVERLAY_DIM - 1u) : static_cast<u32>(cx));
        const u32 uz = (cz < 0) ? 0u : ((cz >= static_cast<i32>(BRIDGE_OVERLAY_DIM)) ? (BRIDGE_OVERLAY_DIM - 1u) : static_cast<u32>(cz));
        return fog_vis[uz * BRIDGE_OVERLAY_DIM + ux] >= 128u;
    }
};

static_assert(std::is_trivially_copyable_v<RenderSnapshot>);
static_assert(offsetof(RenderSnapshot, entities) == 64);
static_assert(sizeof(RenderSnapshot) >= 2600000u && sizeof(RenderSnapshot) <= 3200000u);

} // namespace ron::bridge
