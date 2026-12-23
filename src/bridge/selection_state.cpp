#include "bridge/hud_audio.hpp"
#include "sim/buildings_tech.hpp"
#include "sim/economy_territory.hpp"
#include "sim/warfare_fow.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ron::bridge {

void apply_skirmish_lobby_config(SimWorld& world, const SkirmishLobbyConfig& cfg, u32 active_players) noexcept {
    SimState& st = world.state();
    st.strategic.victory_mode = (cfg.victory_rules <= 2u) ? cfg.victory_rules : 0u;

    const u8 clamped_age = (cfg.starting_age < NUM_AGES) ? cfg.starting_age : static_cast<u8>(NUM_AGES - 1u);
    const u8 mapped_diff = (cfg.ai_difficulty == 0u) ? static_cast<u8>(AiDifficulty::Easy)
                         : (cfg.ai_difficulty == 1u ? static_cast<u8>(AiDifficulty::Normal)
                                                    : static_cast<u8>(AiDifficulty::Hard));

    const u32 count = (active_players <= MAX_PLAYERS) ? active_players : MAX_PLAYERS;
    for (u32 p = 0u; p < count; ++p) {
        PlayerEconState& pe = st.players[p];
        TechState& ts       = st.techs[p];
        pe.nation_id        = static_cast<u8>((cfg.player_nation + p) % 12u);
        pe.ai_difficulty    = mapped_diff;

        if (cfg.ai_difficulty >= 3u && p > 0u) {
            // Tougher AI tier: economic opening bonus
            pe.stockpile.milli[0] += 200LL * ECON_MILLI_UNIT;
            pe.stockpile.milli[1] += 200LL * ECON_MILLI_UNIT;
            pe.stockpile.milli[2] += 150LL * ECON_MILLI_UNIT;
            pe.stockpile.milli[4] += 150LL * ECON_MILLI_UNIT;
        }

        if (clamped_age > 0u) {
            const AgeSpec& aspec = get_age_spec(clamped_age);
            pe.current_age    = clamped_age;
            ts.current_age    = clamped_age;
            pe.population_cap += aspec.pop_cap_bonus;
            for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
                if (pe.commerce_cap_per_min.milli[r] < aspec.base_commerce_cap_pm * ECON_MILLI_UNIT) {
                    pe.commerce_cap_per_min.milli[r] = aspec.base_commerce_cap_pm * ECON_MILLI_UNIT;
                }
            }
            for (u32 b = 0u; b < st.buildings.active_count; ++b) {
                if (st.buildings.player_id[b] == p &&
                    static_cast<BuildingType>(st.buildings.type_id[b]) == BuildingType::CityCenter) {
                    st.buildings.territory_radius[b] =
                        get_building_spec(BuildingType::CityCenter).border_radius_m + aspec.city_border_bonus_m;
                }
            }
            st.buildings.territory_dirty = 1u;
        }
    }
    for (u32 p = count; p < MAX_PLAYERS; ++p) {
        st.players[p].alive = 0u;
    }
}


bool RtsHudController::select_at_world(
    const RenderSnapshot& snap,
    float world_x,
    float world_z,
    float max_radius_m,
    u8 local_player_id,
    bool additive) noexcept
{
    if (!additive) {
        selection_.clear();
        active_subgroup_arch_ = 0xFFFFu;
    }

    float best_dsq = max_radius_m * max_radius_m;
    EntityHandle best_h = NULL_ENTITY;

    const u32 n = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;
    for (u32 i = 0u; i < n; ++i) {
        const render::EntityInstance& inst = snap.entities[i];
        const u32 owner_id = inst.owner();
        if (owner_id != static_cast<u32>(local_player_id)) continue;

        const float dx = inst.pos_curr[0] - world_x;
        const float dz = inst.pos_curr[2] - world_z;
        const float dsq = dx * dx + dz * dz;
        if (dsq <= best_dsq) {
            best_dsq = dsq;
            best_h = snap.entity_handles[i];
        }
    }

    if (!best_h.is_null()) {
        selection_.add(best_h);
        return true;
    }
    return false;
}

u32 RtsHudController::box_select(
    const RenderSnapshot& snap,
    float min_x, float min_z,
    float max_x, float max_z,
    u8 local_player_id) noexcept
{
    selection_.clear();
    active_subgroup_arch_ = 0xFFFFu;
    if (min_x > max_x) std::swap(min_x, max_x);
    if (min_z > max_z) std::swap(min_z, max_z);

    const u32 n = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;
    for (u32 i = 0u; i < n; ++i) {
        const render::EntityInstance& inst = snap.entities[i];
        const u32 owner_id = inst.owner();
        if (owner_id != static_cast<u32>(local_player_id)) continue;
        if (inst.model() >= 100u) continue; // Box select mobile units only

        const float x = inst.pos_curr[0];
        const float z = inst.pos_curr[2];
        if (x >= min_x && x <= max_x && z >= min_z && z <= max_z) {
            if (!selection_.add(snap.entity_handles[i])) break;
        }
    }
    return selection_.count;
}

void RtsHudController::assign_control_group(u32 group_idx) noexcept {
    if (group_idx >= HUD_CONTROL_GROUPS) return;
    control_groups_[group_idx] = selection_;
}

u32 RtsHudController::recall_control_group(u32 group_idx, const RenderSnapshot& snap) noexcept {
    if (group_idx >= HUD_CONTROL_GROUPS) return 0u;
    SelectionSet& grp = control_groups_[group_idx];
    SelectionSet alive{};
    const u32 n = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;

    for (u32 g = 0u; g < grp.count; ++g) {
        const EntityHandle h = grp.handles[g];
        for (u32 i = 0u; i < n; ++i) {
            if (snap.entity_handles[i] == h) {
                alive.add(h);
                break;
            }
        }
    }
    grp = alive;
    selection_ = alive;
    active_subgroup_arch_ = 0xFFFFu;
    return selection_.count;
}

bool RtsHudController::control_group_centroid(
    u32 group_idx, const RenderSnapshot& snap, float& out_x, float& out_z) const noexcept
{
    if (group_idx >= HUD_CONTROL_GROUPS) return false;
    const SelectionSet& grp = control_groups_[group_idx];
    if (grp.count == 0u) return false;

    const u32 n = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;
    double sum_x = 0.0, sum_z = 0.0;
    u32 found = 0u;

    for (u32 g = 0u; g < grp.count; ++g) {
        const EntityHandle h = grp.handles[g];
        for (u32 i = 0u; i < n; ++i) {
            if (snap.entity_handles[i] == h) {
                sum_x += static_cast<double>(snap.entities[i].pos_curr[0]);
                sum_z += static_cast<double>(snap.entities[i].pos_curr[2]);
                found++;
                break;
            }
        }
    }
    if (found == 0u) return false;
    out_x = static_cast<float>(sum_x / static_cast<double>(found));
    out_z = static_cast<float>(sum_z / static_cast<double>(found));
    return true;
}


u16 RtsHudController::cycle_subgroup(const RenderSnapshot& snap) noexcept {
    if (selection_.count == 0u) {
        active_subgroup_arch_ = 0xFFFFu;
        return 0xFFFFu;
    }
    u16 uniq[16]{};
    u32 ucount = 0u;
    const u32 n = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;
    for (u32 i = 0u; i < n; ++i) {
        if (!selection_.contains(snap.entity_handles[i])) continue;
        const u16 mid = static_cast<u16>(snap.entities[i].ids & 0xFFFFu);
        bool seen = false;
        for (u32 k = 0u; k < ucount; ++k) if (uniq[k] == mid) { seen = true; break; }
        if (!seen && ucount < 16u) uniq[ucount++] = mid;
    }
    if (ucount == 0u) {
        active_subgroup_arch_ = 0xFFFFu;
        return 0xFFFFu;
    }
    std::sort(uniq, uniq + ucount);
    for (u32 k = 0u; k < ucount; ++k) {
        if (uniq[k] == active_subgroup_arch_) {
            active_subgroup_arch_ = uniq[(k + 1u) % ucount];
            return active_subgroup_arch_;
        }
    }
    active_subgroup_arch_ = uniq[0];
    return active_subgroup_arch_;
}

u32 RtsHudController::select_same_type_in_radius(
    const RenderSnapshot& snap,
    float cx, float cz,
    float radius_m,
    u8 local_player_id,
    u16 archetype_id) noexcept
{
    selection_.clear();
    const float rsq = radius_m * radius_m;
    const u32 n = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;
    for (u32 i = 0u; i < n; ++i) {
        const u32 owner = (snap.entities[i].ids >> 16) & 0xFu;
        const u16 mid = static_cast<u16>(snap.entities[i].ids & 0xFFFFu);
        if (owner != local_player_id || mid != archetype_id) continue;
        const float dx = snap.entities[i].pos_curr[0] - cx;
        const float dz = snap.entities[i].pos_curr[2] - cz;
        if (dx * dx + dz * dz <= rsq) {
            selection_.add(snap.entity_handles[i]);
        }
    }
    active_subgroup_arch_ = (selection_.count > 0u) ? archetype_id : 0xFFFFu;
    return selection_.count;
}

bool RtsHudController::find_next_idle_citizen(
    const SimWorld& world,
    u8 local_player_id,
    float& out_x, float& out_z) noexcept
{
    const EntityStore& es = world.state().entities;
    const u32 n = es.active_count;
    if (n == 0u) return false;
    for (u32 step = 0u; step < n; ++step) {
        const u32 d = (idle_citizen_cursor_ + step) % n;
        if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((es.flags[d] & (EntityFlags::Garrisoned | EntityFlags::Gathering)) != 0u) continue;
        if (es.player_id[d] != local_player_id || es.archetype_id[d] != ARCHETYPE_CITIZEN) continue;
        if (es.current_order[d] != static_cast<u8>(OrderType::Idle)) continue;
        idle_citizen_cursor_ = (d + 1u) % n;
        selection_.clear();
        active_subgroup_arch_ = 0xFFFFu;
        selection_.add(es.handle[d]);
        out_x = static_cast<float>(es.curr_pos[d].x.raw) / 65536.0f;
        out_z = static_cast<float>(es.curr_pos[d].z.raw) / 65536.0f;
        return true;
    }
    return false;
}

bool RtsHudController::select_capital(
    const RenderSnapshot& snap,
    u8 local_player_id,
    float& out_x, float& out_z) noexcept
{
    const u32 bc = (snap.building_count <= BRIDGE_MAX_BUILDINGS) ? snap.building_count : BRIDGE_MAX_BUILDINGS;
    for (u32 b = 0u; b < bc; ++b) {
        if (snap.buildings[b].player_id == local_player_id &&
            static_cast<BuildingType>(snap.buildings[b].type_id) == BuildingType::CityCenter) {
            selection_.clear();
            active_subgroup_arch_ = 0xFFFFu;
            selection_.add(snap.buildings[b].mirror_handle);
            out_x = snap.buildings[b].x;
            out_z = snap.buildings[b].z;
            return true;
        }
    }
    return false;
}

Result<void> RtsHudController::issue_town_alarm(SimWorld& world, u8 local_player_id, u8 mode) noexcept {
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = local_player_id;
    cmd.type         = CommandType::TownAlarm;
    cmd.sub_param    = mode;
    return SimBridge::submit_command(world, cmd);
}

Result<void> RtsHudController::issue_choose_government(SimWorld& world, u8 local_player_id, GovernmentType gov) noexcept {
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = local_player_id;
    cmd.type         = CommandType::ChooseGovernment;
    cmd.param_id     = static_cast<u16>(gov);
    return SimBridge::submit_command(world, cmd);
}

Result<void> RtsHudController::issue_diplomacy_set(SimWorld& world, u8 local_player_id, u8 target_pid, DiplomacyStatus status) noexcept {
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = local_player_id;
    cmd.type         = CommandType::DiplomacySet;
    cmd.param_id     = target_pid;
    cmd.sub_param    = static_cast<u8>(status);
    return SimBridge::submit_command(world, cmd);
}

Result<void> RtsHudController::issue_send_tribute(SimWorld& world, u8 local_player_id, u8 target_pid, ResourceType res) noexcept {
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = local_player_id;
    cmd.type         = CommandType::SendTribute;
    cmd.param_id     = target_pid;
    cmd.sub_param    = static_cast<u8>(res);
    return SimBridge::submit_command(world, cmd);
}

Result<void> RtsHudController::issue_general_ability(SimWorld& world, u8 local_player_id, u8 ability_id) noexcept {
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = local_player_id;
    cmd.type         = CommandType::GeneralAbility;
    cmd.sub_param    = ability_id;
    if (selection_.count > 0u) cmd.subject = selection_.handles[0];
    return SimBridge::submit_command(world, cmd);
}

Result<void> RtsHudController::issue_spy_ability(SimWorld& world, u8 local_player_id, u8 ability_id, EntityHandle target) noexcept {
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = local_player_id;
    cmd.type         = CommandType::SpyAbility;
    cmd.sub_param    = ability_id;
    if (selection_.count > 0u) cmd.subject = selection_.handles[0];
    cmd.target       = target;
    return SimBridge::submit_command(world, cmd);
}


} // namespace ron::bridge
