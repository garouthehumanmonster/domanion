#include "sim/sim_world.hpp"

namespace ron {

void SimWorld::step_match_tick(
    JobSystem& js,
    const MatchTickConfig& cfg,
    MatchTickOutput& out,
    Profiler* profiler) noexcept {
    RON_ALWAYS_ASSERT(state_ != nullptr, "SimState not initialized");
    RON_ALWAYS_ASSERT(spatial_grid_ != nullptr, "SpatialGrid not initialized");

    const bool full_rules = (cfg.ruleset == MatchRuleset::Full_RoN2026);
    const u8 max_players = (cfg.active_players <= MAX_PLAYERS) ? cfg.active_players : static_cast<u8>(MAX_PLAYERS);

    if (cfg.enable_ai) {
        for (u8 pid = 1u; pid < max_players; ++pid) {
            (void)ai_step_3tier_readonly(
                *state_, pid, state_->current_tick, cmd_bus_);
        }
    }

    step_unit_weapons_tick(
        state_->projectiles, state_->entities, *spatial_grid_, out.combat_stats,
        &state_->strategic, state_->players, game_db_, &state_->battlefield);

    const CityCaptureResult cap_res = step_city_capture_and_garrison_tick(
        state_->buildings, state_->entities, state_->projectiles,
        *spatial_grid_, state_->current_tick, out.combat_stats);
    if (cap_res.captured_count > 0u) {
        out.captured_city_count += cap_res.captured_count;
        out.last_city_new_owner = cap_res.last_new_owner;
        out.last_city_old_owner = cap_res.last_old_owner;
    }

    if (full_rules) {
        step_modern_warfare_tick(
            state_->entities, state_->projectiles, *spatial_grid_,
            state_->current_tick, out.warfare_stats);
    }

    step_tick(js, profiler);
    step_unit_separation_tick(state_->entities, *spatial_grid_, state_->buildings);

    if ((state_->current_tick % 20u) == 0u) {
        if (full_rules) {
            (void)apply_hostile_territory_attrition(
                state_->entities, state_->territory_owner, state_->players,
                &state_->buildings, &state_->battlefield);
            (void)step_supply_wagon_resupply_tick(state_->entities, &state_->buildings);
            const CaravanTickResult ctr = step_trade_caravans_tick(
                state_->entities, state_->buildings, state_->players, state_->techs);
            out.caravans_spawned += ctr.spawned;
        }
        (void)step_citizen_auto_gather_tick(state_->entities, state_->resource_nodes);
        out.ruins_claimed += step_resource_nodes_tick(
            state_->resource_nodes, state_->entities, state_->players,
            state_->techs, nullptr, &state_->buildings);
        fow_update_tick(state_->fow, state_->entities, state_->buildings);
        strategic_evaluate_victory(
            state_->strategic, state_->entities, state_->buildings, state_->players);
    }
}

} // namespace ron
