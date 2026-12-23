#include "buildings_internal.hpp"
#include "flowfield.hpp"
#include "game_db.hpp"
#include <cstring>

namespace ron {

void apply_wonder_completed(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u32 building_idx) noexcept
{
    const u8 pid = buildings.player_id[building_idx];
    const u8 wt  = buildings.wonder_type[building_idx];
    if (pid >= MAX_PLAYERS || wt == 0u || wt >= static_cast<u8>(WonderType::Count)) return;
    if (buildings.wonder_owner[wt] != 0xFFu) return;

    buildings.wonder_owner[wt] = pid;
    const WonderSpec& wspec = get_wonder_spec(static_cast<WonderType>(wt));

    u32 bi = 0u;
    while (bi < buildings.active_count) {
        if (bi != building_idx &&
            buildings.type_id[bi] == static_cast<u16>(BuildingType::Wonder) &&
            buildings.completed[bi] == 0u &&
            buildings.wonder_type[bi] == wt)
        {
            const u8 loser = buildings.player_id[bi];
            if (loser < MAX_PLAYERS && players[loser].alive != 0u) {
                for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                    players[loser].stockpile.milli[r] += wspec.cost.milli[r] / 2LL;
                }
            }
            const bool adjust_self = (building_idx == buildings.active_count - 1u);
            buildings.remove_at_dense(bi, entities);
            if (adjust_self) building_idx = bi;
            continue;
        }
        ++bi;
    }

    const auto wtype = static_cast<WonderType>(wt);
    if (wtype == WonderType::TajMahal) {
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.player_id[b] != pid || buildings.completed[b] == 0u) continue;
            buildings.max_hp[b] *= 2;
            buildings.hp[b]     *= 2;
            const u32 md = buildings.mirror_entity[b].is_null() ? INVALID_DENSE_IDX : entities.resolve_dense(buildings.mirror_entity[b]);
            if (md != INVALID_DENSE_IDX) {
                entities.max_hp[md] = buildings.max_hp[b];
                entities.hp[md]     = buildings.hp[b];
            }
        }
        buildings.territory_dirty = 1u;
    } else if (wtype == WonderType::StatueOfLiberty) {
        for (u32 d = 0u; d < entities.active_count; ++d) {
            if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if (entities.player_id[d] != pid || entities.archetype_id[d] >= 100u) continue;
            const i32 bonus = (entities.max_hp[d] * 20) / 100;
            entities.max_hp[d] += bonus;
            entities.hp[d]     += bonus;
        }
    } else if (wtype == WonderType::Kremlin) {
        const UnitTrainSpec& ss = get_unit_train_spec(ARCHETYPE_SPY);
        SpawnParams sp{};
        sp.archetype_id  = ARCHETYPE_SPY;
        sp.player_id     = pid;
        sp.domain        = ss.domain;
        sp.pos           = Vec3fx::from_xz(buildings.rally_point_xz[building_idx], fx32::zero());
        sp.move_speed    = ss.move_speed;
        sp.radius        = ss.radius_m;
        sp.max_hp        = ss.max_hp;
        sp.max_capacitor = ss.max_capacitor;
        (void)entities.spawn(sp);
    } else if (wtype == WonderType::EiffelTower) {
        buildings.territory_dirty = 1u;
    }
}

Result<u32> building_place(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS],
    const u8 (&territory_owner)[TERRITORY_CELLS],
    u8 player_id,
    BuildingType type,
    Vec2fx pos_xz,
    bool instant_complete,
    const u8* surface_grid_or_null,
    const db::GameDb* game_db_or_null,
    WonderType wonder_type) noexcept
{
    if (player_id >= MAX_PLAYERS) return Result<u32>::err(ErrorCode::InvalidArgument);
    if (buildings.active_count >= MAX_BUILDINGS) return Result<u32>::err(ErrorCode::OutOfMemory);

    const BuildingSpec spec = resolve_building_spec(type, game_db_or_null);
    const TechState& ts = techs[player_id];
    PlayerEconState& pe = players[player_id];

    WonderType resolved_wonder = WonderType::None;
    if (type == BuildingType::Wonder) {
        if (wonder_type != WonderType::None && static_cast<u32>(wonder_type) < static_cast<u32>(WonderType::Count)) {
            resolved_wonder = wonder_type;
        } else {
            for (u32 w = 1u; w < static_cast<u32>(WonderType::Count); ++w) {
                if (buildings.wonder_owner[w] != 0xFFu) continue;
                if (ts.current_age < get_wonder_spec(static_cast<WonderType>(w)).min_age) continue;
                bool self_building = false;
                for (u32 bi = 0u; bi < buildings.active_count; ++bi) {
                    if (buildings.player_id[bi] == player_id &&
                        buildings.type_id[bi] == static_cast<u16>(BuildingType::Wonder) &&
                        buildings.wonder_type[bi] == static_cast<u8>(w)) {
                        self_building = true;
                        break;
                    }
                }
                if (!self_building) { resolved_wonder = static_cast<WonderType>(w); break; }
            }
        }
        if (resolved_wonder == WonderType::None) {
            return Result<u32>::err(ErrorCode::InvalidArgument);
        }
        const WonderSpec& wspec = get_wonder_spec(resolved_wonder);
        if (ts.current_age < wspec.min_age) {
            return Result<u32>::err(ErrorCode::InvalidArgument);
        }
        if (buildings.wonder_owner[static_cast<u32>(resolved_wonder)] != 0xFFu) {
            return Result<u32>::err(ErrorCode::InvalidArgument);
        }
        u32 friendly_cities = 0u;
        u32 friendly_wonders = 0u;
        for (u32 bi = 0u; bi < buildings.active_count; ++bi) {
            if (buildings.player_id[bi] != player_id) continue;
            const auto bt = static_cast<BuildingType>(buildings.type_id[bi]);
            if (bt == BuildingType::CityCenter) {
                friendly_cities++;
            } else if (bt == BuildingType::Wonder) {
                friendly_wonders++;
                if (buildings.wonder_type[bi] == static_cast<u8>(resolved_wonder)) {
                    return Result<u32>::err(ErrorCode::InvalidArgument);
                }
            }
        }
        if (friendly_cities > 0u && friendly_wonders >= friendly_cities) {
            return Result<u32>::err(ErrorCode::InvalidArgument);
        }
    } else if (ts.current_age < spec.min_age) {
        return Result<u32>::err(ErrorCode::InvalidArgument);
    }

    // Enforce coastal water adjacency (<= 24 m) for Dock placement when surface_grid is provided
    if (type == BuildingType::Dock && surface_grid_or_null != nullptr) {
        const i32 cx = static_cast<i32>(flow_coord(pos_xz.x));
        const i32 cz = static_cast<i32>(flow_coord(pos_xz.z));
        const i64 px_m = static_cast<i64>(pos_xz.x.raw >> 16);
        const i64 pz_m = static_cast<i64>(pos_xz.z.raw >> 16);
        bool has_water = false;
        for (i32 dz = -3; dz <= 3 && !has_water; ++dz) {
            const i32 nz = cz + dz;
            if (nz < 0 || nz >= static_cast<i32>(FLOW_GRID_DIM)) continue;
            for (i32 dx = -3; dx <= 3; ++dx) {
                const i32 nx = cx + dx;
                if (nx < 0 || nx >= static_cast<i32>(FLOW_GRID_DIM)) continue;
                const i64 wx_m = static_cast<i64>(nx) * static_cast<i64>(FLOW_CELL_SIZE_M) + 4LL;
                const i64 wz_m = static_cast<i64>(nz) * static_cast<i64>(FLOW_CELL_SIZE_M) + 4LL;
                const i64 ddx = wx_m - px_m;
                const i64 ddz = wz_m - pz_m;
                if (ddx * ddx + ddz * ddz > 24LL * 24LL) continue;
                const u8 surf = surface_grid_or_null[flow_cell_index(static_cast<u32>(nx), static_cast<u32>(nz))];
                if (surf == FLOW_SURF_DEEP_WATER || surf == FLOW_SURF_SHALLOW_WATER) {
                    has_water = true;
                    break;
                }
            }
        }
        if (!has_water) {
            return Result<u32>::err(ErrorCode::InvalidArgument);
        }
    }

    // Non-CityCenter buildings must be placed inside friendly territory (once player owns territory)
    if (type != BuildingType::CityCenter && pe.territory_cells > 0u) {
        const u8 owner = territory_owner_at_world(territory_owner, pos_xz);
        if (owner != static_cast<u8>(player_id + 1u)) {
            return Result<u32>::err(ErrorCode::InvalidArgument);
        }
    }

    if (!instant_complete && type == BuildingType::CityCenter) {
        const u32 cur_cities = pe.cities_owned;
        const u32 max_cities = compute_city_limit(buildings, ts, player_id);
        if (cur_cities >= max_cities) {
            return Result<u32>::err(ErrorCode::OutOfMemory);
        }
    }
    if (!instant_complete && type == BuildingType::Farm) {
        // Rise of Nations: max 5 Farms per City (7 for Egyptians)
        const u32 max_farms = (pe.nation_id == static_cast<u8>(NationId::Egyptians)) ? 7u : 5u;
        u32 nearest_city = INVALID_DENSE_IDX;
        i64 best_dsq = 180LL * 180LL;
        const i64 px = static_cast<i64>(pos_xz.x.raw >> 16);
        const i64 pz = static_cast<i64>(pos_xz.z.raw >> 16);
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.player_id[b] != player_id) continue;
            if (static_cast<BuildingType>(buildings.type_id[b]) != BuildingType::CityCenter) continue;
            const i64 dx = static_cast<i64>(buildings.pos[b].x.raw >> 16) - px;
            const i64 dz = static_cast<i64>(buildings.pos[b].z.raw >> 16) - pz;
            const i64 dsq = dx * dx + dz * dz;
            if (dsq <= best_dsq) { best_dsq = dsq; nearest_city = b; }
        }
        if (nearest_city != INVALID_DENSE_IDX && count_city_farms(buildings, nearest_city) >= max_farms) {
            return Result<u32>::err(ErrorCode::OutOfMemory);
        }
    }

    if (!instant_complete) {
        ResourceBundle eff_cost = (type == BuildingType::Wonder)
            ? get_wonder_spec(resolved_wonder).cost
            : compute_escalated_building_cost(buildings, player_id, type, game_db_or_null);
        // Nation discounts: Egyptians -25% Wonders, Indians -15% Civic buildings
        if (type == BuildingType::Wonder && pe.nation_id == static_cast<u8>(NationId::Egyptians)) {
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) eff_cost.milli[r] = (eff_cost.milli[r] * 75LL) / 100LL;
        } else if (pe.nation_id == static_cast<u8>(NationId::Indians) &&
                   (type == BuildingType::Granary || type == BuildingType::LumberMill ||
                    type == BuildingType::Smelter || type == BuildingType::Temple ||
                    type == BuildingType::Market  || type == BuildingType::University)) {
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) eff_cost.milli[r] = (eff_cost.milli[r] * 85LL) / 100LL;
        }
        if (type == BuildingType::Barracks && player_has_government(buildings, pe, player_id, GovernmentType::Despotism)) {
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) eff_cost.milli[r] = (eff_cost.milli[r] * 85LL) / 100LL;
        } else if ((type == BuildingType::ArmorFactory || type == BuildingType::Airbase || type == BuildingType::Dock) &&
                   player_has_government(buildings, pe, player_id, GovernmentType::Socialism)) {
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) eff_cost.milli[r] = (eff_cost.milli[r] * 80LL) / 100LL;
        } else if (type == BuildingType::ArmorFactory && player_has_government(buildings, pe, player_id, GovernmentType::Monarchy)) {
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) eff_cost.milli[r] = (eff_cost.milli[r] * 80LL) / 100LL;
        }
        if (!econ_try_spend(pe, eff_cost)) {
            return Result<u32>::err(ErrorCode::InvalidArgument);
        }
    }

    // Spawn static mirror entity for rendering + ORCA static avoidance
    SpawnParams sp{};
    sp.archetype_id = static_cast<u16>(100u + static_cast<u16>(type));
    sp.player_id    = player_id;
    sp.domain       = MovementDomain::Static_Building;
    sp.pos          = Vec3fx::from_xz(pos_xz, fx32::zero());
    sp.move_speed   = fx32::zero();
    sp.radius       = spec.radius_m;
    sp.max_hp       = spec.max_hp;
    auto ent_res = entities.spawn(sp);
    if (!ent_res.is_ok()) {
        return Result<u32>::err(ent_res.error);
    }

    const u32 idx = buildings.active_count++;
    const u32 new_uid = buildings.next_uid++;

    const fx32 border_rad = (type == BuildingType::CityCenter)
        ? (spec.border_radius_m + get_age_spec(ts.current_age).city_border_bonus_m + fx32::from_int(static_cast<i32>(ts.civic_level) * 20))
        : spec.border_radius_m;

    bool already_has_capital = false;
    if (type == BuildingType::CityCenter) {
        for (u32 b = 0u; b < idx; ++b) {
            if (static_cast<BuildingType>(buildings.type_id[b]) == BuildingType::CityCenter &&
                buildings.original_owner[b] == player_id && buildings.is_capital[b] != 0u) {
                already_has_capital = true;
                break;
            }
        }
    }
    buildings.uid[idx]                  = new_uid;
    buildings.type_id[idx]              = static_cast<u16>(type);
    buildings.wonder_type[idx]          = static_cast<u8>(resolved_wonder);
    buildings.assimilation_ticks[idx]   = 0u;
    buildings.city_tier[idx]            = 0u;
    buildings.scholar_count[idx]        = 0u;
    buildings.original_owner[idx]       = player_id;
    buildings.is_capital[idx]           = (type == BuildingType::CityCenter && !already_has_capital) ? 1u : 0u;
    buildings.player_id[idx]            = player_id;
    buildings.completed[idx]            = instant_complete ? 1u : 0u;
    buildings.pos[idx]                  = Vec3fx::from_xz(pos_xz, fx32::zero());
    buildings.radius[idx]               = spec.radius_m;
    buildings.territory_radius[idx]     = border_rad;
    buildings.max_hp[idx]               = spec.max_hp;
    buildings.hp[idx]                   = instant_complete ? spec.max_hp : (spec.max_hp / 5);
    buildings.build_total_ticks[idx]    = spec.build_ticks;
    buildings.build_progress_ticks[idx] = instant_complete ? spec.build_ticks : 0u;
    buildings.train_queue_count[idx]    = 0u;
    buildings.silo_missiles[idx]        = (type == BuildingType::MissileSilo && instant_complete) ? 1u : 0u;
    buildings.train_ticks_left[idx]     = 0u;
    buildings.rally_point_xz[idx]       = Vec2fx{ pos_xz.x + spec.radius_m + fx32::from_int(6), pos_xz.z };
    buildings.mirror_entity[idx]        = ent_res.value;
    buildings.garrison_count[idx]       = 0u;
    for (u32 g = 0u; g < MAX_BUILDING_GARRISON; ++g) {
        buildings.garrison_archetype[idx][g] = 0u;
        buildings.garrison_hp[idx][g]        = 0u;
    }
    if (!instant_complete) {
        const u32 md = entities.resolve_dense(ent_res.value);
        if (md != INVALID_DENSE_IDX) {
            entities.flags[md] |= EntityFlags::UnderConstruction;
            entities.hp[md] = buildings.hp[idx];
        }
    }

    if (type == BuildingType::Wonder && resolved_wonder != WonderType::None) {
        buildings.build_total_ticks[idx] = get_wonder_spec(resolved_wonder).build_ticks;
        if (instant_complete) {
            buildings.build_progress_ticks[idx] = buildings.build_total_ticks[idx];
            apply_wonder_completed(buildings, entities, players, idx);
        }
    }
    if (player_owns_wonder(buildings, player_id, WonderType::TajMahal) && type != BuildingType::Wonder) {
        buildings.max_hp[idx] *= 2;
        buildings.hp[idx]     *= 2;
        const u32 md = entities.resolve_dense(buildings.mirror_entity[idx]);
        if (md != INVALID_DENSE_IDX) {
            entities.max_hp[md] = buildings.max_hp[idx];
            entities.hp[md]     = buildings.hp[idx];
        }
    }
    if (instant_complete && border_rad.raw > 0) {
        buildings.territory_dirty = 1u;
    }

    return Result<u32>::ok(new_uid);
}

Result<void> building_enqueue_train(
    BuildingStore& buildings,
    PlayerEconState (&players)[MAX_PLAYERS],
    const TechState (&techs)[MAX_PLAYERS],
    u32 building_uid,
    u8 player_id,
    u16 unit_archetype_id,
    const db::GameDb* game_db_or_null) noexcept
{
    if (player_id >= MAX_PLAYERS) return Result<void>::err(ErrorCode::InvalidArgument);
    const u32 idx = buildings.find_by_uid(building_uid);
    if (idx == INVALID_DENSE_IDX) return Result<void>::err(ErrorCode::OutOfBounds);
    if (buildings.player_id[idx] != player_id || buildings.completed[idx] == 0u || buildings.assimilation_ticks[idx] > 0u) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    if (buildings.train_queue_count[idx] >= BUILDING_QUEUE_CAP) {
        return Result<void>::err(ErrorCode::OutOfMemory);
    }
    if (unit_archetype_id == ARCHETYPE_SCHOLAR) {
        if (static_cast<BuildingType>(buildings.type_id[idx]) != BuildingType::University) {
            return Result<void>::err(ErrorCode::InvalidArgument);
        }
        u32 queued_scholars = 0u;
        for (u8 q = 0u; q < buildings.train_queue_count[idx]; ++q) {
            if (buildings.train_queue[idx][q] == ARCHETYPE_SCHOLAR) queued_scholars++;
        }
        if (static_cast<u32>(buildings.scholar_count[idx]) + queued_scholars >= MAX_UNIVERSITY_SCHOLARS) {
            return Result<void>::err(ErrorCode::OutOfMemory);
        }
    }

    const UnitTrainSpec uspec = resolve_unit_train_spec(unit_archetype_id, game_db_or_null);
    const TechState& ts = techs[player_id];
    PlayerEconState& pe = players[player_id];

    if (ts.current_age < uspec.min_age) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    if ((ts.unlocked_mask & uspec.required_tech_mask) != uspec.required_tech_mask) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    if (pe.population_used >= pe.population_cap) {
        return Result<void>::err(ErrorCode::OutOfMemory);
    }
    // Sprint 7: Airbase hangar capacity (6 aircraft per completed Airbase)
    const bool is_air_unit = (unit_archetype_id == ARCHETYPE_FIGHTER ||
                              unit_archetype_id == ARCHETYPE_BOMBER  ||
                              unit_archetype_id == ARCHETYPE_UCAV    ||
                              unit_archetype_id == ARCHETYPE_FPV);
    if (is_air_unit && static_cast<BuildingType>(buildings.type_id[idx]) == BuildingType::Airbase) {
        u32 ab_count = 0u;
        u32 queued_air = 0u;
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.player_id[b] != player_id || buildings.completed[b] == 0u) continue;
            if (static_cast<BuildingType>(buildings.type_id[b]) == BuildingType::Airbase) {
                ab_count++;
                queued_air += buildings.train_queue_count[b];
            }
        }
        if (ab_count > 0u && queued_air >= ab_count * AIRBASE_MAX_AIRCRAFT) {
            return Result<void>::err(ErrorCode::OutOfMemory);
        }
    }
    ResourceBundle ucost = uspec.cost;
    const auto btype_tr = static_cast<BuildingType>(buildings.type_id[idx]);
    const bool is_military_unit = (unit_archetype_id != ARCHETYPE_CITIZEN &&
                                   unit_archetype_id != ARCHETYPE_CARAVAN &&
                                   unit_archetype_id != ARCHETYPE_MERCHANT &&
                                   unit_archetype_id != ARCHETYPE_FISHING_BOAT);
    if (player_has_government(buildings, pe, player_id, GovernmentType::Despotism) &&
        (btype_tr == BuildingType::Barracks || is_military_unit)) {
        for (u32 r = 0u; r < NUM_RESOURCES; ++r) ucost.milli[r] = (ucost.milli[r] * 85LL) / 100LL;
    }
    if (player_has_government(buildings, pe, player_id, GovernmentType::Monarchy) &&
        (btype_tr == BuildingType::ArmorFactory || unit_archetype_id == ARCHETYPE_CAVALRY)) {
        for (u32 r = 0u; r < NUM_RESOURCES; ++r) ucost.milli[r] = (ucost.milli[r] * 80LL) / 100LL;
    }
    if (player_has_government(buildings, pe, player_id, GovernmentType::Socialism) &&
        (btype_tr == BuildingType::ArmorFactory || btype_tr == BuildingType::Airbase || btype_tr == BuildingType::Dock)) {
        for (u32 r = 0u; r < NUM_RESOURCES; ++r) ucost.milli[r] = (ucost.milli[r] * 80LL) / 100LL;
    }
    if (is_military_unit && player_owns_wonder(buildings, player_id, WonderType::AngkorWat)) {
        for (u32 r = 0u; r < NUM_RESOURCES; ++r) ucost.milli[r] = (ucost.milli[r] * 75LL) / 100LL;
    }
    if (btype_tr == BuildingType::Barracks && (pe.rare_res_mask & 4u) != 0u) {
        for (u32 r = 0u; r < NUM_RESOURCES; ++r) ucost.milli[r] = (ucost.milli[r] * 85LL) / 100LL;
    }
    if (!econ_try_spend(pe, ucost)) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }

    const u8 qpos = buildings.train_queue_count[idx]++;
    buildings.train_queue[idx][qpos] = unit_archetype_id;
    if (qpos == 0u) {
        u16 tt = uspec.train_ticks;
        if (ts.has_tech(TechBit::FutureAI)) tt = static_cast<u16>((tt > 4u) ? (tt / 2u) : 2u);
        if (player_has_government(buildings, pe, player_id, GovernmentType::Socialism) ||
            player_has_government(buildings, pe, player_id, GovernmentType::Monarchy) ||
            pe.nation_id == static_cast<u8>(NationId::Japanese)) {
            tt = static_cast<u16>((tt * 80u) / 100u);
        }
        if (player_owns_wonder(buildings, player_id, WonderType::Pentagon)) {
            tt = static_cast<u16>((tt * 75u) / 100u);
        }
        buildings.train_ticks_left[idx] = (tt > 0u) ? tt : 1u;
    }
    return Result<void>::ok();
}

Result<void> tech_try_research(
    PlayerEconState& player,
    TechState& tech,
    u8 tech_id,
    const db::GameDb* game_db_or_null,
    const BuildingStore* buildings_or_null,
    u8 player_id) noexcept
{
    if (tech_id >= NUM_TECHS) return Result<void>::err(ErrorCode::InvalidArgument);
    if (tech.has_tech(tech_id)) return Result<void>::err(ErrorCode::InvalidArgument);

    const TechSpec spec = resolve_tech_spec(tech_id, game_db_or_null);
    if (tech.current_age < spec.min_age) return Result<void>::err(ErrorCode::InvalidArgument);
    if ((tech.unlocked_mask & spec.prereq_mask) != spec.prereq_mask) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    // Sprint 18: Building Internal Upgrades require owning the matching completed enhancement building
    if (spec.track == 5u && buildings_or_null != nullptr && player_id < MAX_PLAYERS) {
        BuildingType req_btype = BuildingType::Granary;
        if (tech_id == TechBit::Sawmill)            req_btype = BuildingType::LumberMill;
        else if (tech_id == TechBit::BlastFurnace)  req_btype = BuildingType::Smelter;
        else if (tech_id == TechBit::CrackingTower) req_btype = BuildingType::Refinery;
        bool has_req_bldg = false;
        for (u32 b = 0u; b < buildings_or_null->active_count; ++b) {
            if (buildings_or_null->player_id[b] == player_id &&
                buildings_or_null->completed[b] != 0u &&
                static_cast<BuildingType>(buildings_or_null->type_id[b]) == req_btype) {
                has_req_bldg = true;
                break;
            }
        }
        if (!has_req_bldg) return Result<void>::err(ErrorCode::InvalidArgument);
    }
    ResourceBundle tcost = spec.cost;
    if (buildings_or_null != nullptr && player_id < MAX_PLAYERS) {
        if (player_owns_wonder(*buildings_or_null, player_id, WonderType::HangingGardens)) {
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) tcost.milli[r] = (tcost.milli[r] * 80LL) / 100LL;
        }
        if (spec.track <= 3u && player_owns_wonder(*buildings_or_null, player_id, WonderType::Versailles)) {
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) tcost.milli[r] = (tcost.milli[r] * 50LL) / 100LL;
        }
        if (player_owns_wonder(*buildings_or_null, player_id, WonderType::SuperCollider)) {
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) tcost.milli[r] = (tcost.milli[r] * 50LL) / 100LL;
        }
        if (spec.track == 1u && player_has_government(*buildings_or_null, player, player_id, GovernmentType::Despotism)) {
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) tcost.milli[r] = (tcost.milli[r] * 85LL) / 100LL;
        }
        if (spec.track >= 2u && player_has_government(*buildings_or_null, player, player_id, GovernmentType::Democracy)) {
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) tcost.milli[r] = (tcost.milli[r] * 80LL) / 100LL;
        }
    }
    if (!econ_try_spend(player, tcost)) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }

    tech.unlocked_mask |= (1ull << tech_id);
    switch (spec.track) {
        case 0u: tech.civic_level++; break;
        case 1u: tech.military_level++; break;
        case 2u:
            tech.commerce_level++;
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                player.commerce_cap_per_min.milli[r] += 100LL * ECON_MILLI_UNIT;
            }
            break;
        case 3u: tech.science_level++; break;
        case 4u:
            if (tech_id >= TechBit::FutureAI && tech_id <= TechBit::FutureWorldGovernment) {
                player.future_tech_mask |= static_cast<u8>(1u << (tech_id - TechBit::FutureAI));
                if (tech_id == TechBit::FutureGlobalProsperity) {
                    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                        player.commerce_cap_per_min.milli[r] = 9999LL * ECON_MILLI_UNIT;
                    }
                }
            }
            break;
        default: break;
    }
    return Result<void>::ok();
}

Result<void> tech_try_advance_age(
    PlayerEconState& player,
    TechState& tech,
    BuildingStore& buildings,
    EntityStore* entities_or_null,
    u8 player_id,
    const db::GameDb* game_db_or_null) noexcept
{
    if (player_id >= MAX_PLAYERS) return Result<void>::err(ErrorCode::InvalidArgument);
    if (tech.current_age + 1u >= NUM_AGES) return Result<void>::err(ErrorCode::InvalidArgument);
    const u8 next_age = static_cast<u8>(tech.current_age + 1u);
    const AgeSpec& spec = get_age_spec(next_age);

    ResourceBundle adv_cost = spec.advance_cost;
    if (game_db_or_null != nullptr && game_db_or_null->is_valid()) {
        const db::AgeDef* ad = game_db_or_null->get_age(next_age);
        if (ad != nullptr) {
            adv_cost = resource_bundle_from_db_cost(ad->advance_cost);
        }
    }

    if ((player.rare_res_mask & 1u) != 0u) {
        for (u32 r = 0u; r < NUM_RESOURCES; ++r) adv_cost.milli[r] = (adv_cost.milli[r] * 85LL) / 100LL;
    }
    if (!econ_try_spend(player, adv_cost)) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }

    tech.current_age   = next_age;
    player.current_age = next_age;

    // Update commerce caps to at least new Age base + commerce tech bonus
    const i64 cap_pm = (spec.base_commerce_cap_pm + static_cast<i64>(tech.commerce_level) * 100LL) * ECON_MILLI_UNIT;
    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
        if (player.commerce_cap_per_min.milli[r] < cap_pm) {
            player.commerce_cap_per_min.milli[r] = cap_pm;
        }
    }

    // Automatic global Era upgrade strictly filtered to advancing player_id
    if (entities_or_null != nullptr) {
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.completed[b] == 0u) continue;
            if (buildings.player_id[b] != player_id) continue;
            const u32 md = buildings.mirror_entity[b].is_null() ? INVALID_DENSE_IDX : entities_or_null->resolve_dense(buildings.mirror_entity[b]);
            if (md != INVALID_DENSE_IDX && entities_or_null->hp[md] > 0) {
                const i32 bonus = buildings.max_hp[b] / 10;
                buildings.max_hp[b] += bonus;
                buildings.hp[b] += bonus;
                entities_or_null->max_hp[md] = buildings.max_hp[b];
                entities_or_null->hp[md] = buildings.hp[b];
            }
        }
        for (u32 d = 0u; d < entities_or_null->active_count; ++d) {
            if ((entities_or_null->flags[d] & EntityFlags::Alive) == 0u) continue;
            if (entities_or_null->player_id[d] != player_id) continue;
            if (entities_or_null->archetype_id[d] >= 100u) continue;
            const i32 bonus = (entities_or_null->max_hp[d] * 12) / 100;
            if (bonus > 0) {
                entities_or_null->max_hp[d] += bonus;
                entities_or_null->hp[d] += bonus;
            }
        }
    }

    buildings.territory_dirty = 1u;
    return Result<void>::ok();
}

Result<void> senate_choose_government(
    PlayerEconState (&players)[MAX_PLAYERS],
    BuildingStore& buildings,
    EntityStore& entities,
    u8 player_id,
    GovernmentType gov) noexcept
{
    if (player_id >= MAX_PLAYERS || players[player_id].alive == 0u) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    const u8 gval = static_cast<u8>(gov);
    if (gval < 1u || gval > 6u) {
        return Result<void>::err(ErrorCode::InvalidArgument);
    }
    Vec2fx spawn_xz{};
    bool found_anchor = false;
    for (u32 b = 0u; b < buildings.active_count; ++b) {
        if (buildings.player_id[b] != player_id || buildings.completed[b] == 0u) continue;
        const auto bt = static_cast<BuildingType>(buildings.type_id[b]);
        if (bt == BuildingType::Senate) {
            spawn_xz = buildings.rally_point_xz[b];
            found_anchor = true;
            break;
        }
        if (bt == BuildingType::CityCenter && !found_anchor) {
            spawn_xz = buildings.rally_point_xz[b];
            found_anchor = true;
        }
    }
    if (!found_anchor) return Result<void>::err(ErrorCode::InvalidArgument);

    const u8 pair_idx = static_cast<u8>((gval - 1u) / 2u);
    const u8 pair_mask = static_cast<u8>(0x3u << (pair_idx * 2u));
    const u8 new_bit   = static_cast<u8>(1u << (gval - 1u));
    const u8 prev_mask = buildings.gov_tier_mask[player_id];
    buildings.gov_tier_mask[player_id] = static_cast<u8>((prev_mask & ~pair_mask) | new_bit);
    players[player_id].government_type = gval;
    buildings.patriot_respawn_sec[player_id] = 0u;

    if (gov == GovernmentType::Capitalism && (prev_mask & new_bit) == 0u) {
        players[player_id].stockpile.milli[static_cast<u32>(ResourceType::Oil)] += 500LL * ECON_MILLI_UNIT;
    }

    // Spawn Patriot hero if player doesn't already have one alive
    bool has_patriot = false;
    for (u32 d = 0u; d < entities.active_count; ++d) {
        if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
        if (entities.player_id[d] == player_id && entities.archetype_id[d] == ARCHETYPE_PATRIOT) {
            has_patriot = true;
            break;
        }
    }
    if (!has_patriot) {
        const UnitTrainSpec& ps = get_unit_train_spec(ARCHETYPE_PATRIOT);
        SpawnParams sp{};
        sp.archetype_id  = ARCHETYPE_PATRIOT;
        sp.player_id     = player_id;
        sp.domain        = ps.domain;
        sp.pos           = Vec3fx::from_xz(spawn_xz, fx32::zero());
        sp.move_speed    = ps.move_speed;
        sp.radius        = ps.radius_m;
        sp.max_hp        = ps.max_hp;
        sp.max_capacitor = ps.max_capacitor;
        if (entities.spawn(sp).is_ok()) {
            players[player_id].patriot_alive = 1u;
        }
    }
    return Result<void>::ok();
}

u32 trigger_town_alarm(
    BuildingStore& buildings,
    EntityStore& entities,
    PlayerEconState (&players)[MAX_PLAYERS],
    u8 player_id,
    u8 mode) noexcept
{
    if (player_id >= MAX_PLAYERS || players[player_id].alive == 0u) return 0u;
    const bool activate = (mode == 2u) ? (players[player_id].town_alarm_active == 0u) : (mode != 0u);
    players[player_id].town_alarm_active = activate ? 1u : 0u;

    u32 affected = 0u;
    if (activate) {
        // Garrison nearby Citizens (<= 120 m) into friendly CityCenters
        for (u32 d = 0u; d < entities.active_count; ++d) {
            if ((entities.flags[d] & EntityFlags::Alive) == 0u) continue;
            if ((entities.flags[d] & EntityFlags::Garrisoned) != 0u) continue;
            if (entities.player_id[d] != player_id || entities.archetype_id[d] != ARCHETYPE_CITIZEN) continue;
            const i64 ux = static_cast<i64>(entities.curr_pos[d].x.raw >> 16);
            const i64 uz = static_cast<i64>(entities.curr_pos[d].z.raw >> 16);
            u32 best_b = INVALID_DENSE_IDX;
            i64 best_dsq = 120LL * 120LL + 1LL;
            for (u32 b = 0u; b < buildings.active_count; ++b) {
                if (buildings.player_id[b] != player_id || buildings.completed[b] == 0u) continue;
                const auto bt = static_cast<BuildingType>(buildings.type_id[b]);
                if (bt != BuildingType::CityCenter && bt != BuildingType::Fort) continue;
                if (buildings.garrison_count[b] >= MAX_BUILDING_GARRISON) continue;
                const i64 dx = static_cast<i64>(buildings.pos[b].x.raw >> 16) - ux;
                const i64 dz = static_cast<i64>(buildings.pos[b].z.raw >> 16) - uz;
                const i64 dsq = dx * dx + dz * dz;
                if (dsq < best_dsq) { best_dsq = dsq; best_b = b; }
            }
            if (best_b != INVALID_DENSE_IDX) {
                if (building_garrison_unit(buildings, entities, best_b, entities.handle[d])) {
                    entities.flags[d] |= EntityFlags::UnderAlarm;
                    affected++;
                }
            } else if ((entities.flags[d] & EntityFlags::ArmedMilitia) == 0u) {
                // Sprint 17: Rise of Nations 'To Arms!' Armed Citizens Militia when garrisons are full/distant
                entities.flags[d] |= (EntityFlags::UnderAlarm | EntityFlags::ArmedMilitia);
                entities.max_hp[d] += 25;
                entities.hp[d]     += 25;
                affected++;
            }
        }
    } else {
        // All-Clear: ungarrison all friendly CityCenters & Forts
        for (u32 b = 0u; b < buildings.active_count; ++b) {
            if (buildings.player_id[b] != player_id || buildings.completed[b] == 0u) continue;
            if (buildings.garrison_count[b] > 0u) {
                affected += building_ungarrison_all(buildings, entities, b);
            }
        }
        for (u32 d = 0u; d < entities.active_count; ++d) {
            if (entities.player_id[d] == player_id) {
                if ((entities.flags[d] & EntityFlags::ArmedMilitia) != 0u) {
                    entities.flags[d] &= ~EntityFlags::ArmedMilitia;
                    if (entities.max_hp[d] > 45) entities.max_hp[d] -= 25;
                    if (entities.hp[d] > entities.max_hp[d]) entities.hp[d] = entities.max_hp[d];
                }
                entities.flags[d] &= ~EntityFlags::UnderAlarm;
            }
        }
    }
    return affected;
}

} // namespace ron
