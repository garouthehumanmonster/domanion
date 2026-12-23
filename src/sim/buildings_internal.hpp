#pragma once
// DOMINION 2026 — Internal Buildings/Tech Helper Contract (Ticket T1.0 / VS-09)

#include "sim/buildings_tech.hpp"

namespace ron {

void apply_wonder_completed(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u32 building_idx) noexcept;

ResourceBundle resource_bundle_from_db_cost(const u16 cost[7]) noexcept;

} // namespace ron
