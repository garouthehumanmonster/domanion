#pragma once

#include "entity_handle.hpp"
#include "entity_soa.hpp"
#include "economy_territory.hpp"
#include "buildings_tech.hpp"
#include "combat_projectiles.hpp"
#include "spatial_grid.hpp"
#include <type_traits>

namespace ron {

// -------------------------------------------------------------------------
// Fog-of-War Bitmask Grid: 2 x 256 KiB = 512 KiB for all 8 players
// Bit (1u << player_id) indicates explored / currently visible.
// -------------------------------------------------------------------------
struct RON_CACHE_ALIGN FowGrid {
    u8 explored_mask[TERRITORY_CELLS];
    u8 visible_mask[TERRITORY_CELLS];

    void init() noexcept;
    bool is_visible(u8 player_id, Vec2fx world_xz) const noexcept;
    bool is_explored(u8 player_id, Vec2fx world_xz) const noexcept;
};

static_assert(sizeof(FowGrid) == 524288u);
static_assert(std::is_trivially_copyable_v<FowGrid>);
static_assert(std::has_unique_object_representations_v<FowGrid>);

// Query whether an entity is stealth-cloaked (archetype 7 or Stealth flag)
bool is_entity_stealth(const EntityStore& entities, u32 d) noexcept;

// Query whether an entity emits an EW jamming bubble (archetype 3 SHORAD/EW)
bool is_entity_ew_jammer(const EntityStore& entities, u32 d) noexcept;

// Query whether observer_pid can detect target_d (respects FoW, Stealth, Radar, and EW jamming)
bool can_player_detect_entity(
    const EntityStore& entities,
    const SpatialGrid& grid,
    const FowGrid& fow,
    u8 observer_pid,
    u32 target_d) noexcept;

// Recompute per-player visible_mask & accumulate explored_mask from alive units & buildings
void fow_update_tick(
    FowGrid& fow,
    const EntityStore& entities,
    const BuildingStore& buildings) noexcept;

// Step Gate 23 modern warfare behaviors:
// - Supply UGVs (arch 6) heal & resupply APS charges of nearby friendlies
// - EW Jammers disrupt enemy FPV drones (arch 5) within 100 m
// - FPV drones dive-bomb enemy targets within 8 m (top-attack splash, self-destruct)
struct WarfareTickStats {
    u32 ugv_heals{0u};
    u32 ugv_aps_resupplies{0u};
    u32 fpv_jammed{0u};
    u32 fpv_strikes{0u};
};

void step_modern_warfare_tick(
    EntityStore& entities,
    ProjectileStore& projectiles,
    const SpatialGrid& grid,
    u32 current_tick,
    WarfareTickStats& stats) noexcept;

} // namespace ron
