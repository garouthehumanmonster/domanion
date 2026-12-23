#include "bridge/hud_audio.hpp"
#include "sim/buildings_tech.hpp"
#include "sim/economy_territory.hpp"
#include "sim/warfare_fow.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ron::bridge {

u32 RtsHudController::issue_right_click_order(
    SimWorld& world,
    const RenderSnapshot& snap,
    float world_x,
    float world_z,
    u8 local_player_id,
    bool attack_move) noexcept
{
    if (selection_.count == 0u) return 0u;

    EntityHandle enemy_target = NULL_ENTITY;
    float best_dsq = 144.0f;
    const u32 n = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;
    for (u32 i = 0u; i < n; ++i) {
        const render::EntityInstance& inst = snap.entities[i];
        const u32 owner_id = inst.owner();
        if (owner_id == static_cast<u32>(local_player_id)) continue;
        const float dx = inst.pos_curr[0] - world_x;
        const float dz = inst.pos_curr[2] - world_z;
        const float dsq = dx * dx + dz * dz;
        if (dsq <= best_dsq) {
            best_dsq = dsq;
            enemy_target = snap.entity_handles[i];
        }
    }

    const u32 exec_tick = world.state().current_tick;
    const fx32 tx = fx32::from_raw(static_cast<i32>(std::clamp(world_x, 0.0f, 4095.0f) * 65536.0f));
    const fx32 tz = fx32::from_raw(static_cast<i32>(std::clamp(world_z, 0.0f, 4095.0f) * 65536.0f));

    // If a single friendly building is selected, right-click sets its rally point
    if (selection_.count == 1u) {
        BuildingStore& bs = world.state().buildings;
        for (u32 b = 0u; b < bs.active_count; ++b) {
            if (bs.player_id[b] == local_player_id && bs.mirror_entity[b] == selection_.handles[0]) {
                bs.rally_point_xz[b] = { tx, tz };
                return 1u;
            }
        }
    }

    // Compute grid formation offsets for multi-unit Move / AttackMove orders
    u32 cols = 1u;
    while (cols * cols < selection_.count) cols++;
    const u32 rows = (selection_.count + cols - 1u) / cols;
    constexpr float SPACING_M = 6.5f;

    u32 submitted = 0u;
    for (u32 i = 0u; i < selection_.count; ++i) {
        SimCommand cmd{};
        cmd.execute_tick = exec_tick;
        cmd.player_id    = local_player_id;
        cmd.subject      = selection_.handles[i];
        if (!enemy_target.is_null()) {
            cmd.type   = CommandType::AttackTarget;
            cmd.target = enemy_target;
        } else {
            cmd.type = attack_move ? CommandType::AttackMove : CommandType::Move;
            if (selection_.count > 1u) {
                const float col_f = static_cast<float>(i % cols) - 0.5f * static_cast<float>(cols - 1u);
                const float row_f = static_cast<float>(i / cols) - 0.5f * static_cast<float>(rows - 1u);
                const float ux = std::clamp(world_x + col_f * SPACING_M, 0.0f, 4095.0f);
                const float uz = std::clamp(world_z + row_f * SPACING_M, 0.0f, 4095.0f);
                cmd.target_xz = {
                    fx32::from_raw(static_cast<i32>(ux * 65536.0f)),
                    fx32::from_raw(static_cast<i32>(uz * 65536.0f))
                };
            } else {
                cmd.target_xz = { tx, tz };
            }
        }
        if (SimBridge::submit_command(world, cmd).is_ok()) {
            submitted++;
        }
    }
    return submitted;
}

u32 RtsHudController::issue_stop_order(SimWorld& world, u8 local_player_id) noexcept {
    if (selection_.count == 0u) return 0u;
    const u32 exec_tick = world.state().current_tick;
    u32 submitted = 0u;
    for (u32 i = 0u; i < selection_.count; ++i) {
        SimCommand cmd{};
        cmd.execute_tick = exec_tick;
        cmd.player_id    = local_player_id;
        cmd.subject      = selection_.handles[i];
        cmd.type         = CommandType::Stop;
        if (SimBridge::submit_command(world, cmd).is_ok()) {
            submitted++;
        }
    }
    return submitted;
}

u32 RtsHudController::issue_toggle_garrison(SimWorld& world, u8 local_player_id) noexcept {
    BuildingStore& bs = world.state().buildings;
    EntityStore& es = world.entities();

    u32 target_b = bs.active_count;
    for (u32 b = 0u; b < bs.active_count; ++b) {
        if (bs.player_id[b] != local_player_id || bs.completed[b] == 0u) continue;
        const auto bt = static_cast<BuildingType>(bs.type_id[b]);
        if (bt == BuildingType::CityCenter || bt == BuildingType::Fort) {
            target_b = b;
            break;
        }
    }
    if (target_b >= bs.active_count) return 0u;

    u32 garrisoned = 0u;
    if (selection_.count > 0u) {
        for (u32 i = 0u; i < selection_.count; ++i) {
            if (building_garrison_unit(bs, es, target_b, selection_.handles[i])) {
                garrisoned++;
            }
        }
        if (garrisoned > 0u) {
            es.sweep_pending_destroys();
            selection_.clear();
            return garrisoned;
        }
    }
    return building_ungarrison_all(bs, es, target_b, world.game_db());
}

u32 RtsHudController::issue_ungarrison_selected(SimWorld& world, u8 local_player_id) noexcept {
    BuildingStore& bs = world.state().buildings;
    EntityStore& es   = world.entities();
    if (selection_.count > 0u) {
        for (u32 b = 0u; b < bs.active_count; ++b) {
            if (bs.player_id[b] == local_player_id && selection_.contains(bs.mirror_entity[b])) {
                return building_ungarrison_all(bs, es, b, world.game_db());
            }
        }
    }
    return issue_toggle_garrison(world, local_player_id);
}

u32 RtsHudController::issue_set_stance(SimWorld& world, u8 local_player_id, StanceType stance) noexcept {
    if (selection_.count == 0u) return 0u;
    const u32 exec_tick = world.state().current_tick;
    u32 submitted = 0u;
    for (u32 i = 0u; i < selection_.count; ++i) {
        SimCommand cmd{};
        cmd.execute_tick = exec_tick;
        cmd.player_id    = local_player_id;
        cmd.subject      = selection_.handles[i];
        cmd.type         = CommandType::SetStance;
        cmd.sub_param    = static_cast<u8>(stance);
        if (SimBridge::submit_command(world, cmd).is_ok()) {
            submitted++;
        }
    }
    return submitted;
}

u32 RtsHudController::issue_guard_vip(SimWorld& world, u8 local_player_id) noexcept {
    if (selection_.count == 0u) return 0u;
    const EntityStore& es = world.entities();

    // Locate highest-priority friendly VIP (General > Patriot > Caravan > Supply Wagon > Citizen) not already in selection
    EntityHandle vip = NULL_ENTITY;
    int best_prio = -1;
    for (u32 d = 0u; d < es.active_count; ++d) {
        if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((es.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (es.player_id[d] != local_player_id) continue;
        if (selection_.contains(es.handle[d])) continue;

        const u16 arch = es.archetype_id[d];
        int prio = -1;
        if (arch == ARCHETYPE_GENERAL)           prio = 5;
        else if (arch == ARCHETYPE_PATRIOT)      prio = 4;
        else if (arch == ARCHETYPE_CARAVAN)      prio = 3;
        else if (arch == ARCHETYPE_SUPPLY_WAGON) prio = 2;
        else if (arch == ARCHETYPE_CITIZEN)      prio = 1;
        if (prio > best_prio) {
            best_prio = prio;
            vip = es.handle[d];
        }
    }
    if (vip.is_null()) return 0u;

    const u32 exec_tick = world.state().current_tick;
    u32 submitted = 0u;
    for (u32 i = 0u; i < selection_.count; ++i) {
        if (selection_.handles[i] == vip) continue;
        SimCommand cmd{};
        cmd.execute_tick = exec_tick;
        cmd.player_id    = local_player_id;
        cmd.subject      = selection_.handles[i];
        cmd.target       = vip;
        cmd.type         = CommandType::GuardTarget;
        if (SimBridge::submit_command(world, cmd).is_ok()) {
            submitted++;
        }
    }
    return submitted;
}

u32 RtsHudController::issue_repair_nearest(SimWorld& world, u8 local_player_id) noexcept {
    if (selection_.count == 0u) return 0u;
    const BuildingStore& bs = world.state().buildings;
    u32 best_b = bs.active_count;
    for (u32 b = 0u; b < bs.active_count; ++b) {
        if (bs.player_id[b] != local_player_id) continue;
        if (bs.completed[b] == 0u || bs.hp[b] < bs.max_hp[b]) {
            best_b = b;
            break;
        }
    }
    if (best_b >= bs.active_count) return 0u;

    const Vec2fx bpos = bs.pos[best_b].xz();
    const u32 exec_tick = world.state().current_tick;
    u32 issued = 0u;
    for (u32 i = 0u; i < selection_.count; ++i) {
        SimCommand cmd{};
        cmd.execute_tick = exec_tick;
        cmd.player_id    = local_player_id;
        cmd.subject      = selection_.handles[i];
        cmd.type         = CommandType::Move;
        cmd.target_xz    = bpos;
        if (SimBridge::submit_command(world, cmd).is_ok()) issued++;
    }
    return issued;
}

Result<void> RtsHudController::issue_forced_march(SimWorld& world, u8 local_player_id) noexcept {
    EntityHandle gen = NULL_ENTITY;
    const EntityStore& es = world.entities();
    for (u32 i = 0u; i < selection_.count; ++i) {
        const u32 d = es.resolve_dense(selection_.handles[i]);
        if (d != INVALID_DENSE_IDX &&
            (es.archetype_id[d] == ARCHETYPE_GENERAL || es.archetype_id[d] == ARCHETYPE_PATRIOT) &&
            es.player_id[d] == local_player_id) {
            gen = selection_.handles[i];
            break;
        }
    }
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = local_player_id;
    cmd.subject      = gen;
    cmd.type         = CommandType::ForcedMarch;
    return SimBridge::submit_command(world, cmd);
}

Result<void> RtsHudController::issue_market_trade(
    SimWorld& world, u8 local_player_id, ResourceType commodity, bool is_buy) noexcept
{
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = local_player_id;
    cmd.type         = CommandType::MarketTrade;
    cmd.param_id     = static_cast<u16>(commodity);
    cmd.sub_param    = is_buy ? 1u : 0u;
    return SimBridge::submit_command(world, cmd);
}

Result<void> RtsHudController::issue_set_rally_point(
    SimWorld& world, u8 local_player_id, float world_x, float world_z) noexcept
{
    BuildingStore& bs = world.state().buildings;
    const fx32 tx = fx32::from_raw(static_cast<i32>(std::clamp(world_x, 0.0f, 4095.0f) * 65536.0f));
    const fx32 tz = fx32::from_raw(static_cast<i32>(std::clamp(world_z, 0.0f, 4095.0f) * 65536.0f));

    for (u32 b = 0u; b < bs.active_count; ++b) {
        if (bs.player_id[b] == local_player_id && selection_.contains(bs.mirror_entity[b])) {
            bs.rally_point_xz[b] = { tx, tz };
            return Result<void>::ok();
        }
    }
    return Result<void>::err(ErrorCode::OutOfBounds);
}

Result<void> RtsHudController::issue_upgrade_city(SimWorld& world, u8 local_player_id) noexcept {
    if (local_player_id >= MAX_PLAYERS) return Result<void>::err(ErrorCode::InvalidArgument);
    const TechState& ts = world.state().techs[local_player_id];
    static constexpr u8 K_CIVIC_BITS[4] = {
        TechBit::Civic1, TechBit::Civic2, TechBit::Civic3, TechBit::Civic4
    };
    for (u8 cid : K_CIVIC_BITS) {
        if (!ts.has_tech(cid)) {
            return issue_research_tech(world, local_player_id, cid);
        }
    }
    return issue_advance_age(world, local_player_id);
}

Result<void> RtsHudController::issue_build(
    SimWorld& world, u8 player_id, BuildingType type, float world_x, float world_z, WonderType wonder_type) noexcept
{
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = player_id;
    cmd.type         = CommandType::ConstructBuilding;
    cmd.param_id     = static_cast<u16>(static_cast<u16>(type) | (static_cast<u16>(wonder_type) << 8u));
    cmd.target_xz    = {
        fx32::from_raw(static_cast<i32>(world_x * 65536.0f)),
        fx32::from_raw(static_cast<i32>(world_z * 65536.0f))
    };
    return SimBridge::submit_command(world, cmd);
}

Result<void> RtsHudController::issue_train(
    SimWorld& world, u8 player_id, u16 unit_archetype_id) noexcept
{
    const BuildingStore& bs = world.state().buildings;
    u32 producer_uid = 0u;
    auto can_produce = [&](BuildingType bt) -> bool {
        switch (unit_archetype_id) {
            case ARCHETYPE_CITIZEN:
                return bt == BuildingType::CityCenter;
            case ARCHETYPE_INFANTRY:
            case ARCHETYPE_UNIQUE:
            case ARCHETYPE_SCOUT:
            case ARCHETYPE_SPY:
                return bt == BuildingType::Barracks;
            case ARCHETYPE_GENERAL:
                return bt == BuildingType::Barracks || bt == BuildingType::Fort || bt == BuildingType::CityCenter;
            case ARCHETYPE_PATRIOT:
                return bt == BuildingType::Senate || bt == BuildingType::CityCenter;
            case ARCHETYPE_CAVALRY:
                return bt == BuildingType::ArmorFactory || bt == BuildingType::Barracks;
            case ARCHETYPE_MBT:
            case ARCHETYPE_SHORAD:
                return bt == BuildingType::ArmorFactory;
            case ARCHETYPE_SUPPLY_WAGON:
                return bt == BuildingType::ArmorFactory || bt == BuildingType::Barracks || bt == BuildingType::CityCenter;
            case ARCHETYPE_WARSHIP:
            case ARCHETYPE_SUBMARINE:
            case ARCHETYPE_FISHING_BOAT:
            case ARCHETYPE_NAVAL_TRANSPORT:
                return bt == BuildingType::Dock;
            case ARCHETYPE_FIGHTER:
            case ARCHETYPE_BOMBER:
            case ARCHETYPE_UCAV:
            case ARCHETYPE_FPV:
                return bt == BuildingType::Airbase;
            case ARCHETYPE_CARAVAN:
            case ARCHETYPE_MERCHANT:
                return bt == BuildingType::Market;
            default:
                return bt == BuildingType::Barracks || bt == BuildingType::ArmorFactory ||
                       bt == BuildingType::Dock || bt == BuildingType::Airbase;
        }
    };
    for (u32 b = 0u; b < bs.active_count; ++b) {
        if (bs.player_id[b] != player_id || bs.completed[b] == 0u) continue;
        if (can_produce(static_cast<BuildingType>(bs.type_id[b])) && selection_.contains(bs.mirror_entity[b])) {
            producer_uid = bs.uid[b];
            break;
        }
    }
    if (producer_uid == 0u) {
        for (u32 b = 0u; b < bs.active_count; ++b) {
            if (bs.player_id[b] != player_id || bs.completed[b] == 0u) continue;
            if (can_produce(static_cast<BuildingType>(bs.type_id[b]))) {
                producer_uid = bs.uid[b];
                break;
            }
        }
    }
    if (producer_uid == 0u) return Result<void>::err(ErrorCode::OutOfBounds);

    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = player_id;
    cmd.type         = CommandType::TrainUnit;
    cmd.subject      = EntityHandle{ producer_uid };
    cmd.param_id     = unit_archetype_id;
    return SimBridge::submit_command(world, cmd);
}

Result<void> RtsHudController::issue_advance_age(SimWorld& world, u8 player_id) noexcept {
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = player_id;
    cmd.type         = CommandType::AdvanceAge;
    return SimBridge::submit_command(world, cmd);
}

Result<void> RtsHudController::issue_research_tech(SimWorld& world, u8 player_id, u8 tech_id) noexcept {
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = player_id;
    cmd.type         = CommandType::ResearchTech;
    cmd.param_id     = static_cast<u16>(tech_id);
    return SimBridge::submit_command(world, cmd);
}

Result<void> RtsHudController::issue_launch_nuke(
    SimWorld& world, u8 player_id, float world_x, float world_z) noexcept
{
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = player_id;
    cmd.type         = CommandType::StrategicPower;
    cmd.param_id     = 1u;
    cmd.target_xz    = {
        fx32::from_raw(static_cast<i32>(world_x * 65536.0f)),
        fx32::from_raw(static_cast<i32>(world_z * 65536.0f))
    };
    return SimBridge::submit_command(world, cmd);
}


void RtsHudController::compute_formation_slot(
    u32 idx, u32 total,
    float cx, float cz,
    float dir_x, float dir_z,
    float spacing_m,
    FormationType fmt,
    float& out_x, float& out_z) noexcept
{
    const float len = std::sqrt(dir_x * dir_x + dir_z * dir_z);
    const float fx = (len > 1e-4f) ? (dir_x / len) : 0.0f;
    const float fz = (len > 1e-4f) ? (dir_z / len) : -1.0f;
    const float rx = -fz;
    const float rz =  fx;
    const float sp = (spacing_m > 2.0f) ? spacing_m : 5.5f;

    float local_r = 0.0f; // right offset
    float local_f = 0.0f; // forward offset

    if (fmt == FormationType::Line) {
        const u32 cols = (total > 10u) ? 10u : (total > 0u ? total : 1u);
        const u32 row = idx / cols;
        const u32 col = idx % cols;
        local_r = (static_cast<float>(col) - 0.5f * static_cast<float>(cols - 1u)) * sp;
        local_f = -static_cast<float>(row) * sp;
    } else if (fmt == FormationType::Wedge) {
        if (idx > 0u) {
            const u32 rank = (idx + 1u) / 2u;
            const float side = (idx % 2u == 1u) ? -1.0f : 1.0f;
            local_r = side * static_cast<float>(rank) * sp * 0.85f;
            local_f = -static_cast<float>(rank) * sp * 0.95f;
        }
    } else if (fmt == FormationType::Column) {
        const u32 cols = 2u;
        const u32 row = idx / cols;
        const u32 col = idx % cols;
        local_r = (static_cast<float>(col) - 0.5f) * sp;
        local_f = -static_cast<float>(row) * sp;
    } else { // Box
        u32 side = 1u;
        while (side * side < total) ++side;
        const u32 row = idx / side;
        const u32 col = idx % side;
        local_r = (static_cast<float>(col) - 0.5f * static_cast<float>(side - 1u)) * sp;
        local_f = -(static_cast<float>(row) - 0.5f * static_cast<float>(side - 1u)) * sp;
    }

    out_x = std::clamp(cx + rx * local_r + fx * local_f, 4.0f, 4092.0f);
    out_z = std::clamp(cz + rz * local_r + fz * local_f, 4.0f, 4092.0f);
}

u32 RtsHudController::issue_formation_move(
    SimWorld& world,
    float start_x, float start_z,
    float end_x, float end_z,
    FormationType fmt,
    u8 local_player_id,
    bool attack_move) noexcept
{
    if (selection_.count == 0u) return 0u;
    const float dx = end_x - start_x;
    const float dz = end_z - start_z;
    const float drag_len = std::sqrt(dx * dx + dz * dz);
    float dir_x = (drag_len > 1.0f) ? (dx / drag_len) : 0.0f;
    float dir_z = (drag_len > 1.0f) ? (dz / drag_len) : -1.0f;
    if (fmt == FormationType::Line && drag_len > 2.0f) {
        const float px = -dir_z;
        const float pz =  dir_x;
        dir_x = px;
        dir_z = pz;
    }
    const float spacing = (drag_len > 6.0f && selection_.count > 1u)
        ? std::clamp(drag_len / static_cast<float>(std::min<u32>(selection_.count, 10u)), 4.5f, 14.0f)
        : 6.0f;
    const float cx = 0.5f * (start_x + end_x);
    const float cz = 0.5f * (start_z + end_z);

    u32 issued = 0u;
    const u32 exec_tick = world.state().current_tick;
    for (u32 i = 0u; i < selection_.count; ++i) {
        float sx = cx, sz = cz;
        compute_formation_slot(i, selection_.count, cx, cz, dir_x, dir_z, spacing, fmt, sx, sz);
        SimCommand cmd{};
        cmd.execute_tick = exec_tick;
        cmd.player_id    = local_player_id;
        cmd.type         = attack_move ? CommandType::AttackMove : CommandType::Move;
        cmd.flags        = CommandFlags::FormationMove;
        cmd.subject      = selection_.handles[i];
        cmd.target_xz    = { fx32::from_raw(static_cast<i32>(sx * 65536.0f)), fx32::from_raw(static_cast<i32>(sz * 65536.0f)) };
        if (SimBridge::submit_command(world, cmd).is_ok()) issued++;
    }
    return issued;
}


u32 RtsHudController::issue_air_order(SimWorld& world, u8 local_player_id, u8 sub_order, float world_x, float world_z) noexcept {
    u32 issued = 0u;
    const u32 exec_tick = world.state().current_tick;
    for (u32 i = 0u; i < selection_.count; ++i) {
        SimCommand cmd{};
        cmd.execute_tick = exec_tick;
        cmd.player_id    = local_player_id;
        cmd.type         = CommandType::AirOrder;
        cmd.sub_param    = sub_order;
        cmd.subject      = selection_.handles[i];
        cmd.target_xz    = { fx32::from_raw(static_cast<i32>(world_x * 65536.0f)), fx32::from_raw(static_cast<i32>(world_z * 65536.0f)) };
        if (SimBridge::submit_command(world, cmd).is_ok()) issued++;
    }
    return issued;
}


Result<void> RtsHudController::issue_embark_transport(
    SimWorld& world, u8 local_player_id, EntityHandle transport_h, EntityHandle unit_h) noexcept
{
    SimCommand cmd{};
    cmd.type      = CommandType::EmbarkTransport;
    cmd.player_id = local_player_id;
    cmd.subject   = unit_h;
    cmd.target    = transport_h;
    return world.command_bus().enqueue(cmd);
}

Result<void> RtsHudController::issue_disembark_transport(
    SimWorld& world, u8 local_player_id, EntityHandle transport_h, Vec2fx beach_xz) noexcept
{
    SimCommand cmd{};
    cmd.type      = CommandType::DisembarkTransport;
    cmd.player_id = local_player_id;
    cmd.subject   = transport_h;
    cmd.target_xz = beach_xz;
    return world.command_bus().enqueue(cmd);
}


} // namespace ron::bridge
