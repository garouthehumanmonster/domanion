#include "combat_projectiles.hpp"
#include "buildings_tech.hpp"
#include "economy_territory.hpp"
#include "flowfield.hpp"
#include "game_db.hpp"
#include "strategic_ai.hpp"
#include <climits>
#include <cstring>

namespace ron {

namespace {
constexpr i32 scale_dmg_pct(i32 dmg, i32 pct) noexcept {
    if (dmg <= 0) return 0;
    const i64 v = (static_cast<i64>(dmg) * static_cast<i64>(pct)) / 100LL;
    if (v < 1LL) return 1;
    if (v > INT32_MAX) return INT32_MAX;
    return static_cast<i32>(v);
}
} // namespace

void ProjectileStore::init() noexcept {
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wclass-memaccess"
#endif
    std::memset(this, 0, sizeof(ProjectileStore));
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
    active_count = 0u;
    total_fired = 0u;
    total_intercepted = 0u;
    total_impacts = 0u;
}

Result<u32> ProjectileStore::spawn(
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
    bool can_intercept) noexcept
{
    if (active_count >= MAX_PROJECTILES) {
        return Result<u32>::err(ErrorCode::OutOfMemory);
    }
    const u32 idx = active_count++;
    pos[idx]           = start_pos;
    vel[idx]           = velocity;
    gravity[idx]       = grav;
    splash_radius[idx] = splash_m;
    damage[idx]        = base_damage;
    owner[idx]         = owner_h;
    target[idx]        = target_h;
    ttl_ticks[idx]     = ttl;
    player_id[idx]     = pid;
    kind[idx]          = static_cast<u8>(pkind);
    interceptable[idx] = can_intercept ? 1u : 0u;
    pad_slot[idx]      = 0u;
    total_fired++;
    return Result<u32>::ok(idx);
}

void ProjectileStore::remove_at_dense(u32 idx) noexcept {
    if (idx >= active_count) return;
    const u32 last = active_count - 1u;
    if (idx != last) {
        pos[idx]           = pos[last];
        vel[idx]           = vel[last];
        gravity[idx]       = gravity[last];
        splash_radius[idx] = splash_radius[last];
        damage[idx]        = damage[last];
        owner[idx]         = owner[last];
        target[idx]        = target[last];
        ttl_ticks[idx]     = ttl_ticks[last];
        player_id[idx]     = player_id[last];
        kind[idx]          = kind[last];
        interceptable[idx] = interceptable[last];
        pad_slot[idx]      = pad_slot[last];
    }
    pos[last]           = {};
    vel[last]           = {};
    gravity[last]       = {};
    splash_radius[last] = {};
    damage[last]        = 0;
    owner[last]         = NULL_ENTITY;
    target[last]        = NULL_ENTITY;
    ttl_ticks[last]     = 0u;
    player_id[last]     = 0u;
    kind[last]          = 0u;
    interceptable[last] = 0u;
    pad_slot[last]      = 0u;
    active_count = last;
}


UnitClass classify_unit_class(u16 archetype_id, MovementDomain domain) noexcept {
    if (domain == MovementDomain::Static_Building || archetype_id >= 100u) return UnitClass::Building;
    switch (archetype_id) {
        case ARCHETYPE_INFANTRY:
        case ARCHETYPE_SCOUT:
        case ARCHETYPE_CITIZEN:
        case ARCHETYPE_MERCHANT:
        case ARCHETYPE_SPY:
            return UnitClass::LightInf;
        case ARCHETYPE_UNIQUE:
        case ARCHETYPE_GENERAL:
        case ARCHETYPE_PATRIOT:
            return UnitClass::HeavyInf;
        case ARCHETYPE_CAVALRY:
        case ARCHETYPE_CARAVAN:
        case ARCHETYPE_SUPPLY_WAGON:
            return UnitClass::Cavalry;
        case ARCHETYPE_MBT:
            return UnitClass::Armor;
        case ARCHETYPE_SHORAD:
            return UnitClass::AntiAir;
        case ARCHETYPE_FIGHTER:
        case ARCHETYPE_UCAV:
        case ARCHETYPE_FPV:
        case ARCHETYPE_BOMBER:
            return UnitClass::Air;
        case ARCHETYPE_WARSHIP:
        case ARCHETYPE_FISHING_BOAT:
        case ARCHETYPE_NAVAL_TRANSPORT:
            return UnitClass::CapitalShip;
        case ARCHETYPE_SUBMARINE:
            return UnitClass::Submarine;
        default:
            return UnitClass::LightInf;
    }
}

// 10x10 Combined-Arms Counter Matrix (percentage: 100 = 1.0x, 160 = 1.6x, 250 = 2.5x)
// Rows = Attacker (LightInf, HeavyInf, Cavalry, Armor, Siege, AntiAir, Building, Air, CapitalShip, Submarine)
// Cols = Defender (LightInf, HeavyInf, Cavalry, Armor, Siege, AntiAir, Building, Air, CapitalShip, Submarine)
static constexpr i32 K_COUNTER_MATRIX[UNIT_CLASS_COUNT][UNIT_CLASS_COUNT] = {
    //               LInf HInf  Cav  Arm  Sge   AA  Bld  Air  Cap  Sub
    /* LightInf */ { 100, 145,  80,  70, 115, 100,  75,  70,  80,  60 },
    /* HeavyInf */ {  85, 100, 160, 125, 120, 110,  90,  75,  85,  60 },
    /* Cavalry  */ { 150,  75, 100,  80, 150, 120,  80,  60,  75,  50 },
    /* Armor    */ { 135, 115, 125, 100, 140, 130, 125,  65,  90,  60 },
    /* Siege    */ {  85,  90,  75, 110, 100, 100, 250,  40, 140,  50 },
    /* AntiAir  */ {  95,  90,  85,  70,  90, 100,  70, 220,  85,  60 },
    /* Building */ { 110, 100, 100,  90,  90, 100, 100, 120, 125,  80 },
    /* Air      */ { 115, 115, 120, 150, 145,  75, 130, 160, 130,  90 },
    /* CapShip  */ { 110, 110, 105, 100, 120, 100, 145,  90, 100, 150 },
    /* Sub      */ {  60,  60,  60,  60,  60,  60,  80,  40, 200, 125 },
};

i32 get_counter_multiplier_pct(UnitClass attacker, UnitClass defender, const db::GameDb* db_or_null) noexcept {
    (void)db_or_null;
    const u32 a = static_cast<u32>(attacker);
    const u32 d = static_cast<u32>(defender);
    if (a >= UNIT_CLASS_COUNT || d >= UNIT_CLASS_COUNT) return 100;
    return K_COUNTER_MATRIX[a][d];
}

ArmorFacing classify_armor_facing(Vec3fx incoming_vel, Angle16 target_heading) noexcept {
    const Vec2fx v_xz{ incoming_vel.x, incoming_vel.z };
    const fx32 horiz_speed = v_xz.length();
    // Steep plunging trajectory (e.g. top-attack ATGM / artillery) -> Top armor
    if (incoming_vel.y.raw < -horiz_speed.raw && horiz_speed.raw >= 0) {
        return ArmorFacing::Top;
    }

    const Vec2fx in_dir = normalize_safe(v_xz);
    const Vec2fx fwd = Vec2fx::from_angle(target_heading, fx32::one());
    // Incoming velocity points INTO the target:
    // Head-on (front hit): dot(in_dir, fwd) < -0.5  (i.e. < -32768 in Q16.16)
    // Rear hit:            dot(in_dir, fwd) > +0.5  (i.e. > +32768 in Q16.16)
    const i64 d_q32 = in_dir.dot_exact(fwd).raw;
    if (d_q32 <= -(1LL << 31)) return ArmorFacing::Front;
    if (d_q32 >=  (1LL << 31)) return ArmorFacing::Rear;
    return ArmorFacing::Side;
}

i32 apply_directional_armor(i32 base_damage, MovementDomain target_domain, ArmorFacing facing) noexcept {
    if (base_damage <= 0) return 0;
    if (target_domain != MovementDomain::Land_Heavy) {
        return base_damage;
    }
    switch (facing) {
        case ArmorFacing::Front: return scale_dmg_pct(base_damage, 50);
        case ArmorFacing::Side:  return base_damage;
        case ArmorFacing::Rear:  return scale_dmg_pct(base_damage, 150);
        case ArmorFacing::Top:   return scale_dmg_pct(base_damage, 175);
    }
    return base_damage;
}


i32 apply_counter_triangle(
    i32 base_damage,
    u16 attacker_archetype,
    u16 target_archetype,
    MovementDomain target_domain) noexcept
{
    if (base_damage <= 0) return 0;
    const bool tgt_air = (target_domain == MovementDomain::Air_Low_Rotary_Swarm ||
                          target_domain == MovementDomain::Air_High_Sortie);
    const bool tgt_bldg = (target_domain == MovementDomain::Static_Building || target_archetype >= 100u);
    const bool tgt_inf = (target_archetype == ARCHETYPE_INFANTRY || target_archetype == ARCHETYPE_CITIZEN ||
                          target_archetype == ARCHETYPE_SPY || target_archetype == ARCHETYPE_UNIQUE);
    const bool tgt_cav = (target_archetype == ARCHETYPE_CAVALRY || target_archetype == ARCHETYPE_SCOUT);
    const bool tgt_armor = (target_archetype == ARCHETYPE_MBT);

    i32 pct = 100;
    if (attacker_archetype == ARCHETYPE_INFANTRY) {
        if (tgt_cav) pct = 135;        // Anti-cavalry pike/AT doctrine
        else if (tgt_armor) pct = 80;
    } else if (attacker_archetype == ARCHETYPE_CAVALRY) {
        if (tgt_inf) pct = 130;        // Cavalry flanks light infantry
    } else if (attacker_archetype == ARCHETYPE_MBT) {
        if (tgt_inf || tgt_bldg) pct = 140;
    } else if (attacker_archetype == ARCHETYPE_SHORAD) {
        if (tgt_air) pct = 180;        // Dedicated SAM/SHORAD anti-air
    } else if (attacker_archetype == ARCHETYPE_UCAV || attacker_archetype == ARCHETYPE_FIGHTER || attacker_archetype == ARCHETYPE_BOMBER) {
        if (tgt_armor || tgt_bldg) pct = 135;
    } else if (attacker_archetype == ARCHETYPE_WARSHIP) {
        if (tgt_bldg || target_archetype == ARCHETYPE_WARSHIP) pct = 135;
    } else if (attacker_archetype == ARCHETYPE_SUBMARINE) {
        if (target_archetype == ARCHETYPE_WARSHIP) pct = 165;
    } else if (attacker_archetype == ARCHETYPE_UNIQUE) {
        if (tgt_inf || tgt_cav) pct = 125;
    }
    return scale_dmg_pct(base_damage, pct);
}

void step_active_defense_intercepts(
    ProjectileStore& projectiles,
    EntityStore& entities,
    const SpatialGrid& grid,
    CombatTickStats& stats) noexcept
{
    // Recharge laser SHORAD capacitors deterministically (+5/tick up to 100)
    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if (entities.archetype_id[d] == 3u && entities.capacitor_energy[d] < 100) {
            entities.capacitor_energy[d] += 5;
            if (entities.capacitor_energy[d] > 100) entities.capacitor_energy[d] = 100;
        }
    }

    u32 defenders[64]{};
    u32 i = 0u;
    while (i < projectiles.active_count) {
        if (projectiles.interceptable[i] == 0u) {
            ++i;
            continue;
        }

        const auto pkind = static_cast<ProjectileKind>(projectiles.kind[i]);
        const u8 shooter_pid = projectiles.player_id[i];
        const Vec2fx p_xz = projectiles.pos[i].xz();

        // Query nearby defenders within 90 m (max Laser SHORAD range)
        const u32 found = grid.query_radius(entities, p_xz, fx32::from_int(90), defenders, 64u);

        bool intercepted = false;
        for (u32 k = 0u; k < found; ++k) {
            const u32 def_d = defenders[k];
            if ((entities.flags[def_d] & EntityFlags::Alive) == 0u) continue;
            if (entities.player_id[def_d] == shooter_pid) continue; // Don't intercept own shots

            const Vec2fx delta = entities.curr_pos[def_d].xz() - p_xz;
            const i64 dist_sq_m = (delta.length_sq().raw >> 32);

            // 1. Laser SHORAD (archetype 3, capacitor >= 25, range <= 90 m)
            if (entities.archetype_id[def_d] == 3u && entities.capacitor_energy[def_d] >= 25 &&
                dist_sq_m <= 90LL * 90LL &&
                (pkind == ProjectileKind::Atgm || pkind == ProjectileKind::Artillery || pkind == ProjectileKind::CruiseMissile))
            {
                entities.capacitor_energy[def_d] -= 25;
                stats.laser_intercepts++;
                stats.push_event(projectiles.pos[i], 3u, entities.player_id[def_d], 2u);
                intercepted = true;
                break;
            }

            // 2. C-RAM (archetype 3, aps_charges > 0, range <= 60 m)
            if (entities.archetype_id[def_d] == 3u && entities.aps_charges[def_d] > 0u &&
                dist_sq_m <= 60LL * 60LL &&
                (pkind == ProjectileKind::Artillery || pkind == ProjectileKind::CruiseMissile))
            {
                entities.aps_charges[def_d]--;
                stats.cram_intercepts++;
                stats.push_event(projectiles.pos[i], 3u, entities.player_id[def_d], 2u);
                intercepted = true;
                break;
            }

            // 3. Hard-Kill APS (any unit with aps_charges > 0, range <= 14 m)
            if (entities.aps_charges[def_d] > 0u && dist_sq_m <= 14LL * 14LL &&
                (pkind == ProjectileKind::Atgm || pkind == ProjectileKind::TankShell))
            {
                entities.aps_charges[def_d]--;
                stats.aps_intercepts++;
                stats.push_event(projectiles.pos[i], 3u, entities.player_id[def_d], 2u);
                intercepted = true;
                break;
            }
        }

        if (intercepted) {
            projectiles.total_intercepted++;
            projectiles.remove_at_dense(i);
        } else {
            ++i;
        }
    }
}

namespace {

i32 compute_hit_damage(
    i32 base_dmg,
    MovementDomain dom,
    ArmorFacing facing,
    Vec2fx target_xz,
    const u8* surface_grid_or_null) noexcept
{
    i32 final_dmg = apply_directional_armor(base_dmg, dom, facing);
    // Wave-12: Non-Land_Heavy facing-angle flanking bonus (Rear 130%, Side 115%, Front/Top 100%)
    if (dom != MovementDomain::Land_Heavy && dom != MovementDomain::Static_Building) {
        if (facing == ArmorFacing::Rear) final_dmg = scale_dmg_pct(final_dmg, 130);
        else if (facing == ArmorFacing::Side) final_dmg = scale_dmg_pct(final_dmg, 115);
    }
    // Wave-12: River-ford vulnerability (125% incoming damage on shallow water for ground units)
    if (surface_grid_or_null != nullptr &&
        (dom == MovementDomain::Land_Infantry ||
         dom == MovementDomain::Land_Heavy))
    {
        if (surface_grid_or_null[flow_cell_index(flow_coord(target_xz.x), flow_coord(target_xz.z))] == FLOW_SURF_SHALLOW_WATER) {
            final_dmg = scale_dmg_pct(final_dmg, 125);
        }
    }
    return final_dmg;
}

void apply_damage_to_entity(
    EntityStore& entities,
    u32 d,
    i32 dmg,
    ArmorFacing facing,
    CombatTickStats& stats,
    PlayerEconState* players_or_null,
    u32 current_tick) noexcept
{
    if (dmg <= 0 || (entities.flags[d] & EntityFlags::PendingDestroy) != 0u) return;
    // General 38 m golden aura grants -20% incoming damage armor bonus
    const bool in_gen_aura = is_unit_in_general_aura(entities, d);
    if (in_gen_aura) {
        dmg = scale_dmg_pct(dmg, 80);
    }
    // General Entrench grants -30% incoming damage while stationary
    if ((entities.flags[d] & EntityFlags::Entrenched) != 0u &&
        (entities.flags[d] & EntityFlags::Moving) == 0u) {
        dmg = scale_dmg_pct(dmg, 70);
    }
    // Sprint 17: Persistent artillery/nuke Crater Cover grants infantry -25% incoming damage
    const auto dom = static_cast<MovementDomain>(entities.domain[d]);
    if ((entities.flags[d] & EntityFlags::CraterCover) != 0u &&
        dom == MovementDomain::Land_Infantry) {
        dmg = scale_dmg_pct(dmg, 75);
    }
    // Wave-12: Cohesion shock on Rear hit or single hit >= 35% max_hp outside General aura
    const bool big_hit = (entities.max_hp[d] > 0) &&
        (static_cast<i64>(dmg) * 100LL >= static_cast<i64>(entities.max_hp[d]) * 35LL);
    if (dom != MovementDomain::Static_Building && !in_gen_aura &&
        (facing == ArmorFacing::Rear || big_hit))
    {
        const u32 shocked_cd = static_cast<u32>(entities.weapon_cooldown_ticks[d]) + 8u;
        entities.weapon_cooldown_ticks[d] = static_cast<u16>(shocked_cd > 60u ? 60u : shocked_cd);
        entities.flags[d] &= ~EntityFlags::Entrenched;
    }
    entities.flags[d] |= EntityFlags::HitFlash;
    if (players_or_null != nullptr) {
        const u8 victim_pid = entities.player_id[d];
        if (victim_pid < MAX_PLAYERS) {
            players_or_null[victim_pid].under_attack_tick = current_tick;
            players_or_null[victim_pid].under_attack_x = static_cast<i16>(entities.curr_pos[d].x.raw >> 16);
            players_or_null[victim_pid].under_attack_z = static_cast<i16>(entities.curr_pos[d].z.raw >> 16);
        }
    }
    if (entities.hp[d] > dmg) {
        entities.hp[d] -= dmg;
    } else {
        entities.hp[d] = 0;
        entities.flags[d] |= EntityFlags::PendingDestroy;
        stats.kills++;
    }
    stats.hits_landed++;
}

} // namespace

void step_projectiles_tick(
    ProjectileStore& projectiles,
    EntityStore& entities,
    const SpatialGrid& grid,
    CombatTickStats& stats,
    PlayerEconState* players_or_null,
    u32 current_tick,
    const BuildingStore* buildings_or_null,
    TacticalBattlefieldState* battlefield_or_null,
    const u8* surface_grid_or_null) noexcept
{
    u32 hits[64]{};
    (void)buildings_or_null;
    u32 i = 0u;
    while (i < projectiles.active_count) {
        // Parabolic integration at 20 Hz (dt = 1/20 s)
        projectiles.vel[i].y = projectiles.vel[i].y - integrate_dt_20hz(projectiles.gravity[i]);
        projectiles.pos[i].x = projectiles.pos[i].x + integrate_dt_20hz(projectiles.vel[i].x);
        projectiles.pos[i].y = projectiles.pos[i].y + integrate_dt_20hz(projectiles.vel[i].y);
        projectiles.pos[i].z = projectiles.pos[i].z + integrate_dt_20hz(projectiles.vel[i].z);

        bool detonated = false;
        u32 direct_hit_d = INVALID_DENSE_IDX;

        // Check direct collision against nearby enemy entities
        const u8 shooter_pid = projectiles.player_id[i];
        const Vec2fx p_xz = projectiles.pos[i].xz();
        const u32 nearby = grid.query_radius(entities, p_xz, fx32::from_int(8), hits, 64u);
        for (u32 k = 0u; k < nearby; ++k) {
            const u32 td = hits[k];
            if ((entities.flags[td] & EntityFlags::Alive) == 0u) continue;
            if ((entities.flags[td] & EntityFlags::PendingDestroy) != 0u) continue;
            if (entities.player_id[td] == shooter_pid) continue;

            const fx32 r = entities.radius[td] + fx32::one();
            const Vec2fx diff = entities.curr_pos[td].xz() - p_xz;
            const i64 dist_sq = diff.length_sq().raw;
            const i64 r_sq = static_cast<i64>(r.raw) * static_cast<i64>(r.raw);
            // Altitude proximity check (within 6 m vertically)
            const i32 dy = projectiles.pos[i].y.raw - entities.curr_pos[td].y.raw;
            if (dist_sq <= r_sq && dy >= -(6 << 16) && dy <= (6 << 16)) {
                direct_hit_d = td;
                detonated = true;
                break;
            }
        }

        // Ground / terrain impact (y <= 0)
        if (!detonated && projectiles.pos[i].y.raw <= 0) {
            projectiles.pos[i].y = fx32::zero();
            detonated = true;
        }

        if (detonated) {
            projectiles.total_impacts++;
            const bool is_splash = (projectiles.splash_radius[i].raw > 0);
            const u16 mag_m = is_splash ? static_cast<u16>((projectiles.splash_radius[i].raw >> 16) > 1 ? (projectiles.splash_radius[i].raw >> 16) : 1) : 1u;
            stats.push_event(projectiles.pos[i], is_splash ? 2u : 1u, shooter_pid, mag_m);
            const fx32 splash = projectiles.splash_radius[i];
            if (splash.raw > 0) {
                if (battlefield_or_null != nullptr) {
                    const auto pk = static_cast<ProjectileKind>(projectiles.kind[i]);
                    if (pk == ProjectileKind::Artillery || pk == ProjectileKind::CruiseMissile || pk == ProjectileKind::NuclearIcbm) {
                        battlefield_or_null->record_crater(
                            static_cast<i16>(projectiles.pos[i].x.raw >> 16),
                            static_cast<i16>(projectiles.pos[i].z.raw >> 16),
                            mag_m);
                    }
                }
                const u32 splash_n = grid.query_radius(entities, p_xz, splash, hits, 64u);
                for (u32 k = 0u; k < splash_n; ++k) {
                    const u32 td = hits[k];
                    if ((entities.flags[td] & EntityFlags::Alive) == 0u) continue;
                    if ((entities.flags[td] & EntityFlags::PendingDestroy) != 0u) continue;
                    if (entities.player_id[td] == shooter_pid) continue;
                    const ArmorFacing facing = classify_armor_facing(projectiles.vel[i], entities.curr_heading[td]);
                    const i32 final_dmg = compute_hit_damage(
                        projectiles.damage[i], static_cast<MovementDomain>(entities.domain[td]),
                        facing, entities.curr_pos[td].xz(), surface_grid_or_null);
                    apply_damage_to_entity(entities, td, final_dmg, facing, stats, players_or_null, current_tick);
                }
            } else if (direct_hit_d != INVALID_DENSE_IDX) {
                const ArmorFacing facing = classify_armor_facing(projectiles.vel[i], entities.curr_heading[direct_hit_d]);
                const i32 final_dmg = compute_hit_damage(
                    projectiles.damage[i], static_cast<MovementDomain>(entities.domain[direct_hit_d]),
                    facing, entities.curr_pos[direct_hit_d].xz(), surface_grid_or_null);
                apply_damage_to_entity(entities, direct_hit_d, final_dmg, facing, stats, players_or_null, current_tick);
            }
            projectiles.remove_at_dense(i);
            continue;
        }

        if (projectiles.ttl_ticks[i] <= 1u) {
            projectiles.remove_at_dense(i);
        } else {
            projectiles.ttl_ticks[i]--;
            ++i;
        }
    }
}

namespace {

const char* combat_db_unit_id(u16 arch) noexcept {
    switch (arch) {
        case ARCHETYPE_INFANTRY:     return "hoplite";
        case ARCHETYPE_CAVALRY:      return "scout_horse";
        case ARCHETYPE_MBT:          return "apfsds_mbt_aps";
        case ARCHETYPE_SHORAD:       return "laser_shorad";
        case ARCHETYPE_UCAV:         return "loyal_wingman_ucav";
        case ARCHETYPE_FPV:          return "fpv_swarm";
        case ARCHETYPE_SUPPLY_WAGON: return "supply_wagon";
        case ARCHETYPE_FIGHTER:      return "stealth_fighter_6g";
        case ARCHETYPE_CITIZEN:      return "citizen";
        case ARCHETYPE_CARAVAN:      return "trade_caravan";
        case ARCHETYPE_WARSHIP:      return "trireme";
        case ARCHETYPE_UNIQUE:       return "legionary";
        default:                     return nullptr;
    }
}

} // namespace

void step_unit_weapons_tick(
    ProjectileStore& projectiles,
    EntityStore& entities,
    const SpatialGrid& grid,
    CombatTickStats& stats,
    const StrategicState* strategic_or_null,
    const PlayerEconState* players_or_null,
    const db::GameDb* game_db_or_null,
    const TacticalBattlefieldState* battlefield_or_null) noexcept
{
    u32 candidates[32]{};
    const u32 n = entities.active_count;
    for (u32 d = 0u; d < n; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (static_cast<MovementDomain>(entities.domain[d]) == MovementDomain::Static_Building) continue;
        if (entities.weapon_cooldown_ticks[d] > 0u) continue;

        const auto stance = static_cast<StanceType>(entities.stance[d]);
        // HoldFire suppresses all weapon discharge (ambush / stealth discipline)
        if (stance == StanceType::HoldFire) continue;

        const u8 pid = entities.player_id[d];
        const u16 arch = entities.archetype_id[d];
        // Supply Wagon (6), Trade Caravan (9), and Spy (12) are unarmed / non-direct-fire units
        if (arch == ARCHETYPE_SUPPLY_WAGON || arch == ARCHETYPE_CARAVAN || arch == ARCHETYPE_SPY || arch == ARCHETYPE_MERCHANT || arch == ARCHETYPE_FISHING_BOAT || arch == ARCHETYPE_NAVAL_TRANSPORT) continue;

        fx32 range_m = fx32::from_int(50);
        i32  dmg     = 15;
        u16  cd      = 20u;
        auto pkind   = ProjectileKind::Bullet;
        bool can_int = false;
        fx32 splash  = fx32::zero();
        fx32 proj_speed = fx32::from_int(80);

        switch (arch) {
            case ARCHETYPE_CAVALRY:   range_m = fx32::from_int(45); dmg = 25; cd = 20u; break;
            case ARCHETYPE_MBT:       range_m = fx32::from_int(75); dmg = 45; cd = 30u; pkind = ProjectileKind::TankShell; can_int = true; break;
            case ARCHETYPE_SHORAD:    range_m = fx32::from_int(85); dmg = 30; cd = 18u; pkind = ProjectileKind::Atgm; can_int = true; break;
            case ARCHETYPE_UCAV:      range_m = fx32::from_int(80); dmg = 35; cd = 28u; pkind = ProjectileKind::Atgm; can_int = true; break;
            case ARCHETYPE_FIGHTER:   range_m = fx32::from_int(140); dmg = 40; cd = 20u; pkind = ProjectileKind::Atgm; can_int = true; break;
            case ARCHETYPE_BOMBER:    range_m = fx32::from_int(85); dmg = 75; cd = 42u; pkind = ProjectileKind::Artillery; splash = fx32::from_int(10); can_int = true; break;
            case ARCHETYPE_GENERAL:   range_m = fx32::from_int(42); dmg = 12; cd = 20u; break;
            case ARCHETYPE_PATRIOT:   range_m = fx32::from_int(46); dmg = 16; cd = 20u; break;
            case ARCHETYPE_SCOUT:     range_m = fx32::from_int(40); dmg = 8;  cd = 22u; break;
            case ARCHETYPE_WARSHIP:   range_m = fx32::from_int(95); dmg = 55; cd = 32u; pkind = ProjectileKind::Artillery; splash = fx32::from_int(8); can_int = true; break;
            case ARCHETYPE_SUBMARINE: range_m = fx32::from_int(72); dmg = 50; cd = 34u; pkind = ProjectileKind::Atgm; break;
            case ARCHETYPE_UNIQUE:    range_m = fx32::from_int(56); dmg = 32; cd = 18u; break;
            case ARCHETYPE_CITIZEN:
                if ((entities.flags[d] & EntityFlags::ArmedMilitia) == 0u) continue;
                range_m = fx32::from_int(38); dmg = 14; cd = 22u;
                break;
            default: break;
        }

        if (game_db_or_null != nullptr && game_db_or_null->is_valid()) {
            const char* uid = combat_db_unit_id(arch);
            if (uid != nullptr) {
                const db::UnitDef* ud = game_db_or_null->find_unit(uid);
                if (ud != nullptr && ud->weapon_primary != db::NONE16) {
                    const db::WeaponDef* wd = game_db_or_null->get_weapon(ud->weapon_primary);
                    if (wd != nullptr) {
                        if (wd->range_max.raw > 0) range_m = wd->range_max;
                        if (wd->damage > 0) dmg = wd->damage;
                        if (wd->cooldown_ticks > 0u) cd = wd->cooldown_ticks;
                        if (wd->splash_radius.raw > 0) splash = wd->splash_radius;
                        if (wd->projectile_speed.raw > 0) proj_speed = wd->projectile_speed;
                        if (wd->interceptable_mass > 0u) can_int = true;
                    }
                }
            }
        }

        // Apply +20% General 38 m golden command aura damage bonus
        if (is_unit_in_general_aura(entities, d)) {
            dmg = scale_dmg_pct(dmg, 120);
        }
        // Apply +15% Patriot 44 m aura damage bonus
        if (is_unit_in_patriot_aura(entities, d)) {
            dmg = scale_dmg_pct(dmg, 115);
        }
        // Sprint 17: 12 Nation-Specific Unique Unit combat profiles
        if (arch == ARCHETYPE_UNIQUE && players_or_null != nullptr && pid < MAX_PLAYERS) {
            const NationUniqueUnitSpec& uu = get_nation_unique_unit_spec(players_or_null[pid].nation_id);
            dmg = scale_dmg_pct(dmg, static_cast<i32>(uu.dmg_pct));
            if (uu.range_bonus_m != 0) range_m = range_m + fx32::from_int(uu.range_bonus_m);
        }
        // Sprint 17: High-Ground elevation range bonus (+15% when elevated >= 1.5 m)
        if ((entities.flags[d] & EntityFlags::HighGround) != 0u) {
            range_m = fx32::from_raw(static_cast<i32>((static_cast<i64>(range_m.raw) * 115LL) / 100LL));
        }
        // Sprint 17: Dynamic Rainstorm slightly dampens ranged/air damage (-10%)
        if (battlefield_or_null != nullptr && battlefield_or_null->weather == static_cast<u8>(WeatherType::Rainstorm)) {
            dmg = scale_dmg_pct(dmg, 90);
        }
        // Japanese Nation perk: +12% military damage
        if (players_or_null != nullptr && pid < MAX_PLAYERS &&
            players_or_null[pid].nation_id == static_cast<u8>(NationId::Japanese)) {
            dmg = scale_dmg_pct(dmg, 112);
        }

        // Prefer explicit enemy target_entity if alive and in range (skip if Guarding a friendly VIP)
        u32 target_d = INVALID_DENSE_IDX;
        const auto order = static_cast<OrderType>(entities.current_order[d]);
        if (order != OrderType::Guard && !entities.target_entity[d].is_null()) {
            const u32 td = entities.resolve_dense(entities.target_entity[d]);
            if (td != INVALID_DENSE_IDX &&
                (entities.flags[td] & EntityFlags::PendingDestroy) == 0u &&
                entities.player_id[td] != pid)
            {
                const Vec2fx delta = entities.curr_pos[td].xz() - entities.curr_pos[d].xz();
                if (delta.length() <= range_m) {
                    target_d = td;
                }
            }
        }

        // Auto-acquire enemy in range according to Rise of Nations 6-Stance Doctrine
        if (target_d == INVALID_DENSE_IDX) {
            const u32 found = grid.query_radius(entities, entities.curr_pos[d].xz(), range_m, candidates, 32u);
            i32 best_prio = -1;
            i64 best_dist_sq = 0x7FFFFFFFFFFFFFFFLL;
            for (u32 k = 0u; k < found; ++k) {
                const u32 td = candidates[k];
                if (td == d || entities.player_id[td] == pid) continue;
                if ((entities.flags[td] & EntityFlags::Alive) == 0u) continue;
                if ((entities.flags[td] & EntityFlags::PendingDestroy) != 0u) continue;
                if (strategic_or_null != nullptr && !strategic_or_null->are_hostile(pid, entities.player_id[td])) continue;
                // Stealth check: cloaked targets require a friendly Scout, Spy, SHORAD, or RadarActive within 52 m
                const bool is_sub_stealth = (entities.archetype_id[td] == ARCHETYPE_SUBMARINE);
                if (is_sub_stealth || (entities.flags[td] & EntityFlags::StealthActive) != 0u) {
                    bool detected = false;
                    const i64 tx = static_cast<i64>(entities.curr_pos[td].x.raw >> 16);
                    const i64 tz = static_cast<i64>(entities.curr_pos[td].z.raw >> 16);
                    for (u32 det = 0u; det < n; ++det) {
                        if (entities.player_id[det] != pid) continue;
                        if ((entities.flags[det] & EntityFlags::Alive) == 0u) continue;
                        const u16 da = entities.archetype_id[det];
                        if (da != ARCHETYPE_SCOUT && da != ARCHETYPE_SPY && da != ARCHETYPE_SHORAD && da != ARCHETYPE_WARSHIP &&
                            (entities.flags[det] & EntityFlags::RadarActive) == 0u) continue;
                        const i64 ddx = static_cast<i64>(entities.curr_pos[det].x.raw >> 16) - tx;
                        const i64 ddz = static_cast<i64>(entities.curr_pos[det].z.raw >> 16) - tz;
                        i64 det_r = (da == ARCHETYPE_WARSHIP) ? 110LL : ((da == ARCHETYPE_SHORAD) ? 160LL : 90LL);
                        if (battlefield_or_null != nullptr && (battlefield_or_null->weather == static_cast<u8>(WeatherType::Fog) || battlefield_or_null->is_night())) {
                            det_r = (det_r * 75LL) / 100LL;
                        }
                        if (ddx * ddx + ddz * ddz <= det_r * det_r) { detected = true; break; }
                    }
                    if (!detected) continue;
                }

                const u16 tarch = entities.archetype_id[td];
                const bool is_bldg = (static_cast<MovementDomain>(entities.domain[td]) == MovementDomain::Static_Building) || (tarch >= 100u);
                const bool is_econ = (tarch == ARCHETYPE_CITIZEN || tarch == ARCHETYPE_CARAVAN || tarch == ARCHETYPE_SUPPLY_WAGON);

                i32 prio = 0;
                const auto tdom = static_cast<MovementDomain>(entities.domain[td]);
                const bool is_air_tgt = (tdom == MovementDomain::Air_Low_Rotary_Swarm || tdom == MovementDomain::Air_High_Sortie);
                if (arch == ARCHETYPE_FIGHTER && is_air_tgt) {
                    prio = 4; // Fighter air-superiority intercept priority
                } else if (stance == StanceType::Raid) {
                    prio = is_econ ? 2 : (is_bldg ? 0 : 1);
                } else if (stance == StanceType::Raze) {
                    prio = is_bldg ? 2 : 1;
                } else {
                    prio = is_bldg ? 0 : 1;
                }

                const i64 dsq = (entities.curr_pos[td].xz() - entities.curr_pos[d].xz()).length_sq().raw;
                if (prio > best_prio || (prio == best_prio && dsq < best_dist_sq)) {
                    best_prio = prio;
                    best_dist_sq = dsq;
                    target_d = td;
                }
            }
        }

        if (target_d == INVALID_DENSE_IDX) continue;
        // Sprint 17: True 3D High-Ground tactical advantage (+20% damage when attacker is >= 1.5 m above target)
        if ((entities.curr_pos[d].y.raw - entities.curr_pos[target_d].y.raw) >= 98304) {
            dmg = scale_dmg_pct(dmg, 120);
        }

        // Sprint 7: Apply 10x10 Combined-Arms Counter Matrix
        {
            const UnitClass atk_cls = classify_unit_class(arch, static_cast<MovementDomain>(entities.domain[d]));
            const UnitClass def_cls = classify_unit_class(entities.archetype_id[target_d], static_cast<MovementDomain>(entities.domain[target_d]));
            i32 mult_pct = get_counter_multiplier_pct(atk_cls, def_cls, game_db_or_null);
            // Bomber deals Siege-class 2.5x damage vs Buildings; Fighter deals 1.8x air-superiority vs Air
            if (arch == ARCHETYPE_BOMBER && def_cls == UnitClass::Building) {
                mult_pct = 250;
            } else if (arch == ARCHETYPE_FIGHTER && def_cls == UnitClass::Air) {
                mult_pct = 180;
            } else if (arch == ARCHETYPE_UCAV && (def_cls == UnitClass::Armor || def_cls == UnitClass::Cavalry)) {
                mult_pct = 160;
            }
            dmg = scale_dmg_pct(dmg, mult_pct);
        }

        // Sprint 7: Aircraft sortie payload fuel expenditure -> triggers automatic RTB to rearm
        if (arch == ARCHETYPE_BOMBER || arch == ARCHETYPE_FIGHTER || arch == ARCHETYPE_UCAV) {
            const i32 drain = (arch == ARCHETYPE_BOMBER) ? 40 : 25;
            if (entities.capacitor_energy[d] > drain) entities.capacitor_energy[d] -= drain;
            else entities.capacitor_energy[d] = 0;
        }

        const Vec2fx to_target = entities.curr_pos[target_d].xz() - entities.curr_pos[d].xz();
        const Vec2fx dir = normalize_safe(to_target);
        const Vec3fx start_pos{ entities.curr_pos[d].x, entities.curr_pos[d].y + fx32::from_int(2), entities.curr_pos[d].z };
        const Vec3fx vel{ dir.x * proj_speed, fx32::from_int(2), dir.z * proj_speed };

        auto res = projectiles.spawn(
            entities.handle[d], entities.handle[target_d], pid, pkind,
            start_pos, vel, fx32::from_int(4), dmg, splash, 60u, can_int);
        if (res.is_ok()) {
            entities.weapon_cooldown_ticks[d] = cd;
            entities.turret_yaw[d] = Vec2fx::heading_of(to_target);
            entities.flags[d] |= EntityFlags::Attacking;
            stats.shots_fired++;
            stats.push_event(start_pos, 0u, pid, 1u);
        }
    }
}

} // namespace ron
