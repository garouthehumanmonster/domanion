#pragma once

#include "sim/entity_handle.hpp"
#include "sim/entity_soa.hpp"
#include "sim/spatial_grid.hpp"
#include "core/job_system.hpp"
#include "core/fixed_math.hpp"
#include "core/fixed_geom.hpp"

namespace ron {

inline constexpr u32 ORCA_MAX_NEIGHBORS = 16u;

struct OrcaLine {
    Vec2fx point{};
    Vec2fx direction{}; // Unit direction; feasible half-plane is det(direction, v - point) >= 0
};

struct OrcaParams {
    fx32 time_horizon{fx32::from_int(2)};                    // 2.0 s lookahead
    fx32 neighbor_dist{fx32::from_int(12)};                  // 12 m SpatialGrid query radius
    fx32 inv_tick_dt{fx32::from_int(SIM_TICKS_PER_SECOND)};  // 20 Hz -> 1/dt = 20
    u32  max_neighbors{ORCA_MAX_NEIGHBORS};
};

// Returns true if two movement domains share the same physical collision layer
constexpr bool orca_domains_collide(u8 dom_a, u8 dom_b) noexcept {
    auto layer = [](u8 d) constexpr noexcept -> u8 {
        switch (static_cast<MovementDomain>(d)) {
            case MovementDomain::Land_Infantry:
            case MovementDomain::Land_Heavy:
            case MovementDomain::Amphibious:
            case MovementDomain::Static_Building:
                return 0u; // Ground layer
            case MovementDomain::Naval_Coastal:
            case MovementDomain::Naval_Deep:
                return 1u; // Naval layer
            case MovementDomain::Air_Low_Rotary_Swarm:
                return 2u; // Low air
            case MovementDomain::Air_High_Sortie:
                return 3u; // High air
            case MovementDomain::Ballistic_Exo:
                return 4u; // Ballistic (non-colliding)
        }
        return 0u;
    };
    const u8 la = layer(dom_a);
    const u8 lb = layer(dom_b);
    return (la == lb) && (la != 4u);
}

// Compute fixed-point ORCA velocity for a single agent dense index `agent_d`.
// Strictly reads ONLY frozen `prev_pos`, `prev_velocity_xz`, `radius`, `move_speed`, `domain`
// (never touches `curr_pos` or `velocity_xz`) -> 100% parallel_for_deterministic-safe.
Vec2fx compute_orca_velocity(
    const EntityStore& entities,
    const SpatialGrid& grid,
    u32 agent_d,
    Vec2fx pref_vel,
    const OrcaParams& params = {}) noexcept;

// Batch deterministic parallel ORCA solve across [0, count) using JobSystem.
// Zero heap allocations; bit-identical regardless of worker count.
void step_orca_parallel(
    const EntityStore& entities,
    const SpatialGrid& grid,
    const Vec2fx* pref_vels,
    Vec2fx* out_vels,
    u32 count,
    const OrcaParams& params,
    JobSystem& js) noexcept;

} // namespace ron
