#include "buildings_internal.hpp"
#include "flowfield.hpp"
#include "game_db.hpp"
#include <cstring>

namespace ron {

void step_unit_separation_tick(
    EntityStore& entities,
    const SpatialGrid& grid,
    const BuildingStore& buildings) noexcept
{
    const u32 count = entities.active_count;
    u32 nearby[16]{};

    for (u32 d = 0u; d < count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (static_cast<MovementDomain>(entities.domain[d]) == MovementDomain::Static_Building) continue;

        const Vec2fx pos = entities.curr_pos[d].xz();
        const fx32 my_r = entities.radius[d];
        i64 push_x = 0;
        i64 push_z = 0;

        // 1. Unit-to-unit soft separation
        const u32 n = grid.query_radius(entities, pos, fx32::from_int(7), nearby, 16u, d);
        for (u32 k = 0u; k < n; ++k) {
            const u32 od = nearby[k];
            if (static_cast<MovementDomain>(entities.domain[od]) == MovementDomain::Static_Building) continue;

            const i64 dx = static_cast<i64>(pos.x.raw) - static_cast<i64>(entities.curr_pos[od].x.raw);
            const i64 dz = static_cast<i64>(pos.z.raw) - static_cast<i64>(entities.curr_pos[od].z.raw);
            const i64 min_sep = static_cast<i64>(my_r.raw) + static_cast<i64>(entities.radius[od].raw) + (1LL << 16);
            const i64 dsq_hi = ((dx >> 8) * (dx >> 8)) + ((dz >> 8) * (dz >> 8));
            const i64 sep_hi = (min_sep >> 8) * (min_sep >> 8);
            if (dsq_hi < sep_hi) {
                if (dx == 0 && dz == 0) {
                    push_x += ((d & 1u) != 0u) ? (1LL << 14) : -(1LL << 14);
                    push_z += ((d & 2u) != 0u) ? (1LL << 14) : -(1LL << 14);
                } else {
                    push_x += (dx >> 2);
                    push_z += (dz >> 2);
                }
            }
        }

        // 2. Push mobile units cleanly outside building footprints
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            const i64 dx = static_cast<i64>(pos.x.raw) - static_cast<i64>(buildings.pos[b].x.raw);
            const i64 dz = static_cast<i64>(pos.z.raw) - static_cast<i64>(buildings.pos[b].z.raw);
            const i64 b_rad = static_cast<i64>(buildings.radius[b].raw) + static_cast<i64>(my_r.raw) + (2LL << 16);
            if (dx > -b_rad && dx < b_rad && dz > -b_rad && dz < b_rad) {
                const i64 dsq_hi = ((dx >> 8) * (dx >> 8)) + ((dz >> 8) * (dz >> 8));
                const i64 rad_hi = (b_rad >> 8) * (b_rad >> 8);
                if (dsq_hi < rad_hi) {
                    if (dx == 0 && dz == 0) {
                        push_x += (1LL << 15);
                    } else {
                        push_x += (dx >> 1);
                        push_z += (dz >> 1);
                    }
                }
            }
        }

        if (push_x != 0 || push_z != 0) {
            constexpr i64 MAX_PUSH = (1LL << 15); // 0.5 m max nudge per tick
            if (push_x >  MAX_PUSH) push_x =  MAX_PUSH;
            if (push_x < -MAX_PUSH) push_x = -MAX_PUSH;
            if (push_z >  MAX_PUSH) push_z =  MAX_PUSH;
            if (push_z < -MAX_PUSH) push_z = -MAX_PUSH;
            entities.curr_pos[d].x = clamp_fx(fx32::from_raw(entities.curr_pos[d].x.raw + static_cast<i32>(push_x)), fx32::zero(), fx32::from_int(4095));
            entities.curr_pos[d].z = clamp_fx(fx32::from_raw(entities.curr_pos[d].z.raw + static_cast<i32>(push_z)), fx32::zero(), fx32::from_int(4095));
        }
    }
}


CaravanTickResult step_trade_caravans_tick(
    EntityStore& entities,
    const BuildingStore& buildings,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS]) noexcept
{
    CaravanTickResult out{};
    constexpr i64 ARRIVE_RSQ = 26LL * 26LL;

    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        if (players[pid].alive == 0u) continue;

        Vec2fx hubs[16]{};
        u32 hub_count = 0u;
        u32 market_count = 0u;
        Vec2fx first_market{};

        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.player_id[b] != pid || buildings.completed[b] == 0u) continue;
            const auto bt = static_cast<BuildingType>(buildings.type_id[b]);
            if (bt == BuildingType::CityCenter && hub_count < 16u) {
                hubs[hub_count++] = buildings.pos[b].xz();
            } else if (bt == BuildingType::Market) {
                if (market_count == 0u) first_market = buildings.pos[b].xz();
                market_count++;
            }
        }
        if (market_count == 0u || hub_count == 0u) continue;
        // If player only has 1 city, shuttle between City Center and Market
        if (hub_count == 1u) {
            hubs[hub_count++] = first_market;
        }

        // Count active caravans for this player and advance their shuttle routes
        u32 caravan_count = 0u;
        const u32 n_ent = entities.active_count;
        for (u32 d = 0u; d < n_ent; ++d) {
            if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
            if (entities.player_id[d] != pid || entities.archetype_id[d] != ARCHETYPE_CARAVAN) continue;
            caravan_count++;

            const i64 cx = entities.curr_pos[d].x.raw >> 16;
            const i64 cz = entities.curr_pos[d].z.raw >> 16;
            const i64 tx = entities.target_pos_xz[d].x.raw >> 16;
            const i64 tz = entities.target_pos_xz[d].z.raw >> 16;
            const i64 dx = cx - tx;
            const i64 dz = cz - tz;

            const bool idle = (entities.current_order[d] == static_cast<u8>(OrderType::Idle));
            const bool arrived = (dx * dx + dz * dz <= ARRIVE_RSQ);
            if (idle || arrived) {
                if (arrived && !idle) {
                    const u32 clvl = techs[pid].commerce_level;
                    const i64 w_gain = 35LL + static_cast<i64>(clvl) * 15LL;
                    const i64 f_gain = 15LL + static_cast<i64>(clvl) * 5LL;
                    players[pid].stockpile.milli[4] += w_gain * ECON_MILLI_UNIT;
                    players[pid].stockpile.milli[0] += f_gain * ECON_MILLI_UNIT;
                    out.deliveries++;
                    out.wealth_earned += static_cast<u32>(w_gain);
                }
                // Pick the farthest hub from current position as next trade destination
                u32 best_h = 0u;
                i64 best_dsq = -1LL;
                for (u32 h = 0u; h < hub_count; ++h) {
                    const i64 hdx = cx - (hubs[h].x.raw >> 16);
                    const i64 hdz = cz - (hubs[h].z.raw >> 16);
                    const i64 dsq = hdx * hdx + hdz * hdz;
                    if (dsq > best_dsq) { best_dsq = dsq; best_h = h; }
                }
                entities.target_pos_xz[d] = hubs[best_h];
                entities.current_order[d] = static_cast<u8>(OrderType::Move);
                entities.flags[d] |= EntityFlags::Moving;
            }
        }

        const u32 desired = (market_count < hub_count) ? market_count : hub_count;
        if (caravan_count < desired) {
            SpawnParams sp{};
            sp.player_id    = static_cast<u8>(pid);
            sp.archetype_id = ARCHETYPE_CARAVAN;
            sp.domain       = MovementDomain::Land_Heavy;
            sp.pos          = Vec3fx::from_xz(first_market, fx32::zero());
            sp.move_speed   = fx32::from_int(10);
            sp.radius       = fx32::from_int(2);
            sp.max_hp       = 90;
            auto res = entities.spawn(sp);
            if (res.is_ok()) {
                const u32 cd = entities.resolve_dense(res.value);
                if (cd != INVALID_DENSE_IDX) {
                    entities.target_pos_xz[cd] = hubs[0];
                    entities.current_order[cd] = static_cast<u8>(OrderType::Move);
                    entities.flags[cd] |= EntityFlags::Moving;
                }
                out.spawned++;
            }
        }
    }
    return out;
}


// -------------------------------------------------------------------------
// Sprint 6: Patriot 45 s Auto-Respawn at Senate & Government-Specific Auras (1 Hz)
// -------------------------------------------------------------------------
u32 step_patriot_respawn_and_auras_1hz(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS]) noexcept
{
    u32 respawned = 0u;
    for (u32 pid = 0u; pid < MAX_PLAYERS; ++pid) {
        if (players[pid].alive == 0u) continue;
        const u8 upid = static_cast<u8>(pid);
        if (buildings.gov_tier_mask[pid] == 0u && players[pid].government_type == 0u) continue;

        bool has_patriot = false;
        for (u32 d = 0u; d < entities.active_count; ++d) {
            if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
            if (entities.player_id[d] == upid && entities.archetype_id[d] == ARCHETYPE_PATRIOT) {
                has_patriot = true;
                break;
            }
        }
        players[pid].patriot_alive = has_patriot ? 1u : 0u;
        if (has_patriot) {
            buildings.patriot_respawn_sec[pid] = 0u;
            continue;
        }

        Vec2fx senate_xz{};
        bool has_senate = false;
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.player_id[b] == upid &&
                buildings.completed[b] != 0u &&
                static_cast<BuildingType>(buildings.type_id[b]) == BuildingType::Senate)
            {
                senate_xz = buildings.rally_point_xz[b];
                has_senate = true;
                break;
            }
        }
        if (!has_senate) continue;

        if (buildings.patriot_respawn_sec[pid] == 0u) {
            buildings.patriot_respawn_sec[pid] = PATRIOT_RESPAWN_SECONDS;
        } else {
            buildings.patriot_respawn_sec[pid]--;
            if (buildings.patriot_respawn_sec[pid] == 0u) {
                const UnitTrainSpec& ps = get_unit_train_spec(ARCHETYPE_PATRIOT);
                SpawnParams sp{};
                sp.archetype_id  = ARCHETYPE_PATRIOT;
                sp.player_id     = upid;
                sp.domain        = ps.domain;
                sp.pos           = Vec3fx::from_xz(senate_xz, fx32::zero());
                sp.move_speed    = ps.move_speed;
                sp.radius        = ps.radius_m;
                sp.max_hp        = ps.max_hp;
                sp.max_capacitor = ps.max_capacitor;
                if (entities.spawn(sp).is_ok()) {
                    players[pid].patriot_alive = 1u;
                    respawned++;
                }
            }
        }
    }

    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (entities.hp[d] <= 0 || entities.hp[d] >= entities.max_hp[d]) continue;
        const u8 pid = entities.player_id[d];
        if (pid >= MAX_PLAYERS || players[pid].alive == 0u) continue;

        if (static_cast<MovementDomain>(entities.domain[d]) == MovementDomain::Naval_Deep &&
            (players[pid].rare_res_mask & 8u) != 0u)
        {
            const i32 missing = entities.max_hp[d] - entities.hp[d];
            entities.hp[d] += (missing < 4) ? missing : 4;
        }

        if (entities.archetype_id[d] < 100u && entities.archetype_id[d] != ARCHETYPE_PATRIOT &&
            is_unit_in_patriot_aura(entities, d))
        {
            const bool heal_patriot =
                player_has_government(buildings, players[pid], pid, GovernmentType::Republic) ||
                player_has_government(buildings, players[pid], pid, GovernmentType::Democracy) ||
                player_has_government(buildings, players[pid], pid, GovernmentType::Capitalism);
            if (heal_patriot) {
                const i32 missing = entities.max_hp[d] - entities.hp[d];
                entities.hp[d] += (missing < 5) ? missing : 5;
            }
        }
    }

    return respawned;
}

// -------------------------------------------------------------------------
// Sprint 6: Periodic National Wonder Effects (1 Hz — Terra Cotta Army 30 s spawn)
// -------------------------------------------------------------------------
u32 step_wonders_periodic_1hz(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u32 current_tick) noexcept
{
    u32 spawned = 0u;
    if (current_tick > 0u && (current_tick % 600u) == 0u) {
        const u8 tc_owner = buildings.wonder_owner[static_cast<u32>(WonderType::TerraCottaArmy)];
        if (tc_owner < MAX_PLAYERS && players[tc_owner].alive != 0u &&
            players[tc_owner].population_used < players[tc_owner].population_cap)
        {
            for (u32 b = 0u; b < buildings.active_count; ++b) {
                if (buildings.player_id[b] == tc_owner &&
                    buildings.completed[b] != 0u &&
                    static_cast<BuildingType>(buildings.type_id[b]) == BuildingType::Wonder &&
                    buildings.wonder_type[b] == static_cast<u8>(WonderType::TerraCottaArmy))
                {
                    const UnitTrainSpec& inf = get_unit_train_spec(ARCHETYPE_INFANTRY);
                    SpawnParams sp{};
                    sp.archetype_id = ARCHETYPE_INFANTRY;
                    sp.player_id    = tc_owner;
                    sp.domain       = inf.domain;
                    sp.pos          = Vec3fx::from_xz(buildings.rally_point_xz[b], fx32::zero());
                    sp.move_speed   = inf.move_speed;
                    sp.radius       = inf.radius_m;
                    sp.max_hp       = inf.max_hp;
                    if (entities.spawn(sp).is_ok()) {
                        spawned++;
                    }
                    break;
                }
            }
        }
    }
    return spawned;
}


// -------------------------------------------------------------------------
// Sprint 7: Naval Transport Embark/Disembark & Fishing Boat Food Gathering
// -------------------------------------------------------------------------
void TransportCargoStore::init() noexcept {
    std::memset(static_cast<void*>(this), 0, sizeof(TransportCargoStore));
}

u32 TransportCargoStore::find_slot(EntityHandle transport_h) const noexcept {
    if (transport_h.is_null()) return MAX_ACTIVE_TRANSPORTS;
    for (u32 i = 0u; i < active_count; ++i) {
        if (transport_handle[i].raw == transport_h.raw) return i;
    }
    return MAX_ACTIVE_TRANSPORTS;
}

u8 TransportCargoStore::cargo_count_for(EntityHandle transport_h) const noexcept {
    const u32 slot = find_slot(transport_h);
    return (slot < active_count) ? cargo_count[slot] : 0u;
}

bool transport_embark_unit(
    TransportCargoStore& transports,
    EntityStore& entities,
    EntityHandle transport_h,
    EntityHandle unit_h) noexcept
{
    const u32 td = entities.resolve_dense(transport_h);
    const u32 ud = entities.resolve_dense(unit_h);
    if (td == INVALID_DENSE_IDX || ud == INVALID_DENSE_IDX || td == ud) return false;
    if ((entities.flags[td] & EntityFlags::Alive) == 0u || (entities.flags[ud] & EntityFlags::Alive) == 0u) return false;
    if ((entities.flags[td] & EntityFlags::PendingDestroy) != 0u || (entities.flags[ud] & EntityFlags::PendingDestroy) != 0u) return false;
    if (entities.archetype_id[td] != ARCHETYPE_NAVAL_TRANSPORT) return false;
    if (entities.player_id[td] != entities.player_id[ud]) return false;

    const auto udom = static_cast<MovementDomain>(entities.domain[ud]);
    if (udom != MovementDomain::Land_Infantry && udom != MovementDomain::Land_Heavy) return false;

    // Must be within 44 m shoreline embark range
    const i64 dx = static_cast<i64>(entities.curr_pos[td].x.raw >> 16) - static_cast<i64>(entities.curr_pos[ud].x.raw >> 16);
    const i64 dz = static_cast<i64>(entities.curr_pos[td].z.raw >> 16) - static_cast<i64>(entities.curr_pos[ud].z.raw >> 16);
    if (dx * dx + dz * dz > 44LL * 44LL) return false;

    u32 slot = transports.find_slot(transport_h);
    if (slot == MAX_ACTIVE_TRANSPORTS) {
        if (transports.active_count >= MAX_ACTIVE_TRANSPORTS) return false;
        slot = transports.active_count++;
        transports.transport_handle[slot] = transport_h;
        transports.cargo_count[slot] = 0u;
    }
    if (transports.cargo_count[slot] >= TRANSPORT_MAX_CARGO) return false;

    const u8 cidx = transports.cargo_count[slot]++;
    transports.passenger_arch[slot][cidx]   = entities.archetype_id[ud];
    transports.passenger_hp[slot][cidx]     = entities.hp[ud];
    transports.passenger_max_hp[slot][cidx] = entities.max_hp[ud];

    entities.hp[ud] = 0;
    entities.flags[ud] |= EntityFlags::PendingDestroy;
    return true;
}

u32 transport_disembark_all(
    TransportCargoStore& transports,
    EntityStore& entities,
    EntityHandle transport_h,
    Vec2fx beach_xz,
    const u8* surface_grid_or_null) noexcept
{
    const u32 td = entities.resolve_dense(transport_h);
    if (td == INVALID_DENSE_IDX || (entities.flags[td] & EntityFlags::Alive) == 0u) return 0u;
    const u32 slot = transports.find_slot(transport_h);
    if (slot == MAX_ACTIVE_TRANSPORTS || transports.cargo_count[slot] == 0u) return 0u;

    // Transport must be near the beach drop point (within 48 m)
    const i64 dx = static_cast<i64>(entities.curr_pos[td].x.raw >> 16) - static_cast<i64>(beach_xz.x.raw >> 16);
    const i64 dz = static_cast<i64>(entities.curr_pos[td].z.raw >> 16) - static_cast<i64>(beach_xz.z.raw >> 16);
    if (dx * dx + dz * dz > 48LL * 48LL) return 0u;

    // Validate beach cell is land if surface_grid is provided (or search nearest land within 24 m)
    Vec2fx drop_xz = beach_xz;
    if (surface_grid_or_null != nullptr) {
        const i32 cx = static_cast<i32>(flow_coord(beach_xz.x));
        const i32 cz = static_cast<i32>(flow_coord(beach_xz.z));
        bool found_land = false;
        i64 best_dsq = 0x7FFFFFFFFFFFFFFFLL;
        for (i32 oz = -3; oz <= 3; ++oz) {
            const i32 nz = cz + oz;
            if (nz < 0 || nz >= static_cast<i32>(FLOW_GRID_DIM)) continue;
            for (i32 ox = -3; ox <= 3; ++ox) {
                const i32 nx = cx + ox;
                if (nx < 0 || nx >= static_cast<i32>(FLOW_GRID_DIM)) continue;
                const u8 surf = surface_grid_or_null[flow_cell_index(static_cast<u32>(nx), static_cast<u32>(nz))];
                if (surf != FLOW_SURF_DEEP_WATER && surf != FLOW_SURF_SHALLOW_WATER) {
                    const i64 dsq = static_cast<i64>(ox * ox + oz * oz);
                    if (dsq < best_dsq) {
                        best_dsq = dsq;
                        drop_xz = Vec2fx{ fx32::from_int(nx * static_cast<i32>(FLOW_CELL_SIZE_M) + 4),
                                          fx32::from_int(nz * static_cast<i32>(FLOW_CELL_SIZE_M) + 4) };
                        found_land = true;
                    }
                }
            }
        }
        if (!found_land) return 0u;
    }

    const u8 pid = entities.player_id[td];
    const u8 count = transports.cargo_count[slot];
    u32 disembarked = 0u;
    for (u8 i = 0u; i < count; ++i) {
        const u16 arch = transports.passenger_arch[slot][i];
        const UnitTrainSpec& us = get_unit_train_spec(arch);
        const i32 off_x = (static_cast<i32>(i % 4u) - 1) * 3;
        const i32 off_z = (static_cast<i32>(i / 4u) - 1) * 3;
        SpawnParams sp{};
        sp.archetype_id    = arch;
        sp.player_id       = pid;
        sp.domain          = us.domain;
        sp.pos             = Vec3fx{ drop_xz.x + fx32::from_int(off_x), fx32::zero(), drop_xz.z + fx32::from_int(off_z) };
        sp.move_speed      = us.move_speed;
        sp.radius          = us.radius_m;
        sp.max_hp          = transports.passenger_max_hp[slot][i] > 0 ? transports.passenger_max_hp[slot][i] : us.max_hp;
        sp.aps_max_charges = us.aps_charges;
        sp.max_capacitor   = us.max_capacitor;
        auto res = entities.spawn(sp);
        if (res.is_ok()) {
            const u32 nd = entities.resolve_dense(res.value);
            if (nd != INVALID_DENSE_IDX && transports.passenger_hp[slot][i] > 0) {
                entities.hp[nd] = transports.passenger_hp[slot][i];
            }
            disembarked++;
        }
    }
    transports.cargo_count[slot] = 0u;
    return disembarked;
}

void transport_prune_dead(
    TransportCargoStore& transports,
    const EntityStore& entities) noexcept
{
    u32 i = 0u;
    while (i < transports.active_count) {
        const u32 td = entities.resolve_dense(transports.transport_handle[i]);
        if (td == INVALID_DENSE_IDX || (entities.flags[td] & EntityFlags::Alive) == 0u) {
            const u32 last = transports.active_count - 1u;
            if (i != last) {
                transports.transport_handle[i] = transports.transport_handle[last];
                transports.cargo_count[i]      = transports.cargo_count[last];
                for (u32 c = 0u; c < TRANSPORT_MAX_CARGO; ++c) {
                    transports.passenger_arch[i][c]   = transports.passenger_arch[last][c];
                    transports.passenger_hp[i][c]     = transports.passenger_hp[last][c];
                    transports.passenger_max_hp[i][c] = transports.passenger_max_hp[last][c];
                }
            }
            transports.transport_handle[last] = NULL_ENTITY;
            transports.cargo_count[last]      = 0u;
            for (u32 c = 0u; c < TRANSPORT_MAX_CARGO; ++c) {
                transports.passenger_arch[last][c]   = 0u;
                transports.passenger_hp[last][c]     = 0;
                transports.passenger_max_hp[last][c] = 0;
            }
            transports.active_count = last;
            continue;
        }
        ++i;
    }
}

u32 step_fishing_boats_1hz(
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    const u8* surface_grid_or_null) noexcept
{
    u32 boats_gathering = 0u;
    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((entities.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (entities.archetype_id[d] != ARCHETYPE_FISHING_BOAT) continue;
        const u8 pid = entities.player_id[d];
        if (pid >= MAX_PLAYERS || players[pid].alive == 0u) continue;

        bool on_water = true;
        if (surface_grid_or_null != nullptr) {
            const u32 cx = flow_coord(entities.curr_pos[d].x);
            const u32 cz = flow_coord(entities.curr_pos[d].z);
            const u8 surf = surface_grid_or_null[flow_cell_index(cx, cz)];
            on_water = (surf == FLOW_SURF_DEEP_WATER || surf == FLOW_SURF_SHALLOW_WATER);
        }
        if (on_water) {
            players[pid].stockpile.milli[static_cast<u32>(ResourceType::Food)] += 4LL * ECON_MILLI_UNIT;
            entities.flags[d] |= EntityFlags::Gathering;
            boats_gathering++;
        }
    }
    return boats_gathering;
}

} // namespace ron
