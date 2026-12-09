#include "sim/orca_steering.hpp"

namespace ron {

namespace {

// Exact Q16.16 * Q16.16 -> i64 (Q32.32) dot & 2D determinant (zero overflow)
RON_FORCE_INLINE i64 dot_q32(Vec2fx a, Vec2fx b) noexcept {
    return static_cast<i64>(a.x.raw) * static_cast<i64>(b.x.raw)
         + static_cast<i64>(a.z.raw) * static_cast<i64>(b.z.raw);
}

RON_FORCE_INLINE i64 det_q32(Vec2fx a, Vec2fx b) noexcept {
    return static_cast<i64>(a.x.raw) * static_cast<i64>(b.z.raw)
         - static_cast<i64>(a.z.raw) * static_cast<i64>(b.x.raw);
}

RON_FORCE_INLINE fx32 q32_to_fx32(i64 v) noexcept {
    const i64 shifted = v >> 16;
    if (shifted > fx32::RAW_MAX) return fx32::from_raw(fx32::RAW_MAX);
    if (shifted < fx32::RAW_MIN) return fx32::from_raw(fx32::RAW_MIN);
    return fx32::from_raw(static_cast<i32>(shifted));
}

RON_FORCE_INLINE fx32 sqrt_q32_to_fx32(i64 sq_q32) noexcept {
    if (sq_q32 <= 0) return fx32::zero();
    const u64 r = isqrt_u64(static_cast<u64>(sq_q32));
    if (r > static_cast<u64>(fx32::RAW_MAX)) return fx32::from_raw(fx32::RAW_MAX);
    return fx32::from_raw(static_cast<i32>(r));
}

RON_FORCE_INLINE Vec2fx clamp_speed(Vec2fx v, fx32 max_speed) noexcept {
    const i64 len_sq = dot_q32(v, v);
    const i64 max_sq = static_cast<i64>(max_speed.raw) * static_cast<i64>(max_speed.raw);
    if (len_sq <= max_sq || len_sq == 0) return v;
    const fx32 len = sqrt_q32_to_fx32(len_sq);
    if (len.raw <= 0) return {};
    return {
        fx32::from_raw(static_cast<i32>((static_cast<i64>(v.x.raw) * max_speed.raw) / len.raw)),
        fx32::from_raw(static_cast<i32>((static_cast<i64>(v.z.raw) * max_speed.raw) / len.raw))
    };
}

// Solve 1D linear program along lines[line_no] constrained by lines[0..line_no-1] and |v| <= max_speed
bool linear_program_1(
    const OrcaLine* lines,
    u32 line_no,
    fx32 max_speed,
    Vec2fx opt_vel,
    bool dir_opt,
    Vec2fx& result) noexcept
{
    const OrcaLine& cur = lines[line_no];
    const i64 dot_p = dot_q32(cur.point, cur.direction); // Q32.32
    const i64 p_sq  = dot_q32(cur.point, cur.point);     // Q32.32
    const i64 r_sq  = static_cast<i64>(max_speed.raw) * static_cast<i64>(max_speed.raw);

    // Discriminant = (dot(p, d))^2 + r^2 - |p|^2 (computed in Q16.16 squared -> i64 via >> 16 on dot_p)
    const fx32 dot_fx = q32_to_fx32(dot_p);
    const i64 disc = static_cast<i64>(dot_fx.raw) * static_cast<i64>(dot_fx.raw) + r_sq - p_sq;
    if (disc < 0) {
        return false; // Max-speed circle does not intersect this line
    }

    const fx32 sqrt_disc = sqrt_q32_to_fx32(disc);
    fx32 t_left  = fx32::from_raw(-dot_fx.raw - sqrt_disc.raw);
    fx32 t_right = fx32::from_raw(-dot_fx.raw + sqrt_disc.raw);

    for (u32 i = 0u; i < line_no; ++i) {
        const i64 denom = det_q32(cur.direction, lines[i].direction); // Q32.32
        const Vec2fx diff = cur.point - lines[i].point;
        const i64 numer = det_q32(lines[i].direction, diff);          // Q32.32

        if (denom > -64 && denom < 64) {
            // Nearly parallel lines
            if (numer < 0) return false;
            continue;
        }

        // t = (numer / denom) in Q16.16
        const i64 t_q16 = (numer << 16) / denom;
        const fx32 t = fx32::from_raw(
            (t_q16 > fx32::RAW_MAX) ? fx32::RAW_MAX :
            (t_q16 < fx32::RAW_MIN) ? fx32::RAW_MIN : static_cast<i32>(t_q16));

        if (denom >= 0) {
            if (t.raw < t_right.raw) t_right = t;
        } else {
            if (t.raw > t_left.raw) t_left = t;
        }

        if (t_left.raw > t_right.raw) {
            return false;
        }
    }

    if (dir_opt) {
        if (dot_q32(opt_vel, cur.direction) > 0) {
            result = cur.point + cur.direction * t_right;
        } else {
            result = cur.point + cur.direction * t_left;
        }
    } else {
        const fx32 t = q32_to_fx32(dot_q32(cur.direction, opt_vel - cur.point));
        if (t.raw < t_left.raw) {
            result = cur.point + cur.direction * t_left;
        } else if (t.raw > t_right.raw) {
            result = cur.point + cur.direction * t_right;
        } else {
            result = cur.point + cur.direction * t;
        }
    }

    return true;
}

// Incremental 2D LP: returns num_lines on full feasibility, or first failing line index
u32 linear_program_2(
    const OrcaLine* lines,
    u32 num_lines,
    fx32 max_speed,
    Vec2fx opt_vel,
    bool dir_opt,
    Vec2fx& result) noexcept
{
    if (dir_opt) {
        result = opt_vel * max_speed;
    } else {
        result = clamp_speed(opt_vel, max_speed);
    }

    for (u32 i = 0u; i < num_lines; ++i) {
        if (det_q32(lines[i].direction, lines[i].point - result) > 0) {
            const Vec2fx temp = result;
            if (!linear_program_1(lines, i, max_speed, opt_vel, dir_opt, result)) {
                result = temp;
                return i;
            }
        }
    }
    return num_lines;
}

// Fallback 3D-projected LP when 2D constraints are infeasible (minimizes maximum constraint violation)
void linear_program_3(
    const OrcaLine* lines,
    u32 num_lines,
    u32 begin_line,
    fx32 max_speed,
    Vec2fx& result) noexcept
{
    fx32 distance = fx32::zero();
    OrcaLine proj_lines[ORCA_MAX_NEIGHBORS];

    for (u32 i = begin_line; i < num_lines; ++i) {
        const fx32 viol = q32_to_fx32(det_q32(lines[i].direction, lines[i].point - result));
        if (viol.raw > distance.raw) {
            u32 proj_count = 0u;
            for (u32 j = 0u; j < i && proj_count < ORCA_MAX_NEIGHBORS; ++j) {
                OrcaLine line{};
                const i64 denom = det_q32(lines[i].direction, lines[j].direction);
                if (denom > -64 && denom < 64) {
                    if (dot_q32(lines[i].direction, lines[j].direction) > 0) {
                        continue; // Same direction
                    }
                    line.point = {
                        fx32::from_raw((lines[i].point.x.raw + lines[j].point.x.raw) >> 1),
                        fx32::from_raw((lines[i].point.z.raw + lines[j].point.z.raw) >> 1)
                    };
                } else {
                    const i64 num = det_q32(lines[j].direction, lines[i].point - lines[j].point);
                    const i64 t_q16 = (num << 16) / denom;
                    const fx32 t = fx32::from_raw(
                        (t_q16 > fx32::RAW_MAX) ? fx32::RAW_MAX :
                        (t_q16 < fx32::RAW_MIN) ? fx32::RAW_MIN : static_cast<i32>(t_q16));
                    line.point = lines[i].point + lines[i].direction * t;
                }
                line.direction = normalize_safe(lines[j].direction - lines[i].direction);
                if (line.direction.x.raw != 0 || line.direction.z.raw != 0) {
                    proj_lines[proj_count++] = line;
                }
            }

            const Vec2fx temp = result;
            const Vec2fx opt_dir{ -lines[i].direction.z, lines[i].direction.x };
            if (linear_program_2(proj_lines, proj_count, max_speed, opt_dir, true, result) < proj_count) {
                result = temp;
            }
            distance = q32_to_fx32(det_q32(lines[i].direction, lines[i].point - result));
        }
    }
}

} // namespace

Vec2fx compute_orca_velocity(
    const EntityStore& entities,
    const SpatialGrid& grid,
    u32 agent_d,
    Vec2fx pref_vel,
    const OrcaParams& params) noexcept
{
    if (agent_d >= entities.active_count) {
        return {};
    }

    const fx32 max_speed = entities.move_speed[agent_d];
    if (max_speed.raw <= 0 ||
        entities.domain[agent_d] == static_cast<u8>(MovementDomain::Static_Building)) {
        return {};
    }

    const Vec2fx pos_a    = entities.prev_pos[agent_d].xz();
    const Vec2fx vel_a    = entities.prev_velocity_xz[agent_d];
    const fx32   rad_a    = entities.radius[agent_d];
    const u8     dom_a    = entities.domain[agent_d];

    // Query nearby candidate neighbors via SpatialGrid
    u32 candidates[64];
    const u32 cand_n = grid.query_radius(entities, pos_a, params.neighbor_dist, candidates, 64u, agent_d);
    if (cand_n == 0u) {
        return clamp_speed(pref_vel, max_speed);
    }

    const fx32 inv_tau = (params.time_horizon.raw > 0)
        ? (fx32::one() / params.time_horizon)
        : fx32::half();
    const fx32 inv_dt = (params.inv_tick_dt.raw > 0)
        ? params.inv_tick_dt
        : fx32::from_int(SIM_TICKS_PER_SECOND);

    const u32 max_n = (params.max_neighbors <= ORCA_MAX_NEIGHBORS) ? params.max_neighbors : ORCA_MAX_NEIGHBORS;
    OrcaLine lines[ORCA_MAX_NEIGHBORS];
    u32 line_count = 0u;

    for (u32 k = 0u; k < cand_n && line_count < max_n; ++k) {
        const u32 j = candidates[k];
        if ((entities.flags[j] & EntityFlags::PendingDestroy) != 0u) continue;
        if (!orca_domains_collide(dom_a, entities.domain[j])) continue;

        const Vec2fx rel_pos = entities.prev_pos[j].xz() - pos_a;
        const Vec2fx rel_vel = vel_a - entities.prev_velocity_xz[j];
        const i64 dist_sq    = dot_q32(rel_pos, rel_pos);
        const fx32 comb_r    = rad_a + entities.radius[j];
        const i64 comb_r_sq  = static_cast<i64>(comb_r.raw) * static_cast<i64>(comb_r.raw);

        OrcaLine line{};
        Vec2fx u{};

        if (dist_sq > comb_r_sq) {
            // No collision: construct VO cut-off circle or leg half-plane
            const Vec2fx w = rel_vel - (rel_pos * inv_tau);
            const i64 w_len_sq = dot_q32(w, w);
            const i64 dot_wr   = dot_q32(w, rel_pos);

            // Check if projecting onto cut-off circle:
            // dot_wr < 0 && (dot_wr >> 16)^2 > comb_r_sq * (w_len_sq >> 16)
            bool on_cutoff = false;
            if (dot_wr < 0) {
                const i64 d_s = dot_wr >> 16;
                const i64 w_s = w_len_sq >> 16;
                if (w_s == 0 || (static_cast<u128>(d_s * d_s) > static_cast<u128>(comb_r_sq) * static_cast<u128>(w_s))) {
                    on_cutoff = true;
                }
            }

            if (on_cutoff) {
                const fx32 w_len = sqrt_q32_to_fx32(w_len_sq);
                const Vec2fx unit_w = (w_len.raw > 0)
                    ? normalize_safe(w)
                    : normalize_safe(Vec2fx{ -rel_pos.x, -rel_pos.z });
                line.direction = { unit_w.z, -unit_w.x };
                u = unit_w * ((comb_r * inv_tau) - w_len);
            } else {
                // Project onto left or right VO leg
                const fx32 leg = sqrt_q32_to_fx32(dist_sq - comb_r_sq);
                Vec2fx leg_vec{};
                if (det_q32(rel_pos, w) > 0) {
                    // Left leg
                    leg_vec = {
                        q32_to_fx32(static_cast<i64>(rel_pos.x.raw) * leg.raw - static_cast<i64>(rel_pos.z.raw) * comb_r.raw),
                        q32_to_fx32(static_cast<i64>(rel_pos.x.raw) * comb_r.raw + static_cast<i64>(rel_pos.z.raw) * leg.raw)
                    };
                } else {
                    // Right leg
                    leg_vec = {
                        q32_to_fx32(-(static_cast<i64>(rel_pos.x.raw) * leg.raw + static_cast<i64>(rel_pos.z.raw) * comb_r.raw)),
                        q32_to_fx32(static_cast<i64>(rel_pos.x.raw) * comb_r.raw - static_cast<i64>(rel_pos.z.raw) * leg.raw)
                    };
                }
                line.direction = normalize_safe(leg_vec);
                const fx32 dot_vd = q32_to_fx32(dot_q32(rel_vel, line.direction));
                u = (line.direction * dot_vd) - rel_vel;
            }
        } else {
            // Already colliding/overlapping: separate over 1 simulation tick (inv_dt)
            const Vec2fx w = rel_vel - (rel_pos * inv_dt);
            const fx32 w_len = sqrt_q32_to_fx32(dot_q32(w, w));
            Vec2fx unit_w{};
            if (w_len.raw > 0) {
                unit_w = normalize_safe(w);
            } else {
                // Exact coincidence fallback: deterministic separation based on dense index order
                unit_w = (agent_d < j)
                    ? Vec2fx{ fx32::minus_one(), fx32::zero() }
                    : Vec2fx{ fx32::one(), fx32::zero() };
            }
            line.direction = { unit_w.z, -unit_w.x };
            u = unit_w * ((comb_r * inv_dt) - w_len);
        }

        // Static obstacles take 0% responsibility (agent takes 100%); moving agents share 50/50
        const bool j_static = (entities.domain[j] == static_cast<u8>(MovementDomain::Static_Building)) ||
                              (entities.move_speed[j].raw <= 0);
        if (j_static) {
            line.point = vel_a + u;
        } else {
            line.point = vel_a + (u * fx32::half());
        }

        if (line.direction.x.raw != 0 || line.direction.z.raw != 0) {
            lines[line_count++] = line;
        }
    }

    if (line_count == 0u) {
        return clamp_speed(pref_vel, max_speed);
    }

    Vec2fx result{};
    const u32 fail_line = linear_program_2(lines, line_count, max_speed, pref_vel, false, result);
    if (fail_line < line_count) {
        linear_program_3(lines, line_count, fail_line, max_speed, result);
    }

    return clamp_speed(result, max_speed);
}

void step_orca_parallel(
    const EntityStore& entities,
    const SpatialGrid& grid,
    const Vec2fx* pref_vels,
    Vec2fx* out_vels,
    u32 count,
    const OrcaParams& params,
    JobSystem& js) noexcept
{
    if (!pref_vels || !out_vels || count == 0u) return;
    const u32 n = (count <= entities.active_count) ? count : entities.active_count;

    js.parallel_for_deterministic(n, 128u, [&entities, &grid, pref_vels, out_vels, params](
        u32 begin, u32 end, u32, MemoryArena&) noexcept {
        for (u32 d = begin; d < end; ++d) {
            out_vels[d] = compute_orca_velocity(entities, grid, d, pref_vels[d], params);
        }
    });
}

} // namespace ron
