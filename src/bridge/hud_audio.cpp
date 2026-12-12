#include "bridge/hud_audio.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ron::bridge {

void SfxMixer64::reset() noexcept {
    for (auto& v : voices_) v = SfxVoice{};
    next_steal_ = 0u;
}

u32 SfxMixer64::active_voice_count() const noexcept {
    u32 n = 0u;
    for (u32 i = 0u; i < SFX_MAX_VOICES; ++i) {
        if (voices_[i].active != 0u) ++n;
    }
    return n;
}

u32 SfxMixer64::consume_events(const SimEventRing& ring, float listener_x, float listener_z) noexcept {
    u32 triggered = 0u;
    const u32 count = (ring.count <= BRIDGE_MAX_EVENTS) ? ring.count : BRIDGE_MAX_EVENTS;

    for (u32 i = 0u; i < count; ++i) {
        const SimEvent& ev = ring.events[i];
        if (ev.type == SimEventType::None) continue;

        const float dx = ev.pos[0] - listener_x;
        const float dz = ev.pos[2] - listener_z;
        const float dist = std::sqrt(dx * dx + dz * dz);
        const float atten = (ev.type == SimEventType::OrderAck) ? 0.5f : (1.0f / (1.0f + dist * 0.004f));
        if (atten < 0.02f) continue;

        const float pan = std::clamp(dx / 300.0f, -1.0f, 1.0f);
        const float gl = atten * (0.5f - 0.5f * pan);
        const float gr = atten * (0.5f + 0.5f * pan);

        u32 slot = SFX_MAX_VOICES;
        for (u32 v = 0u; v < SFX_MAX_VOICES; ++v) {
            if (voices_[v].active == 0u) { slot = v; break; }
        }
        if (slot == SFX_MAX_VOICES) {
            slot = next_steal_++ % SFX_MAX_VOICES;
        }

        SfxVoice& v = voices_[slot];
        v.active    = 1u;
        v.kind      = static_cast<u8>(ev.type);
        v.phase     = 0.0f;
        v.gain_l    = gl;
        v.gain_r    = gr;
        v.rng_state = (ev.tick * 747796405u + i * 2891336453u) | 1u;

        switch (ev.type) {
            case SimEventType::WeaponFired:
                v.freq_hz      = 190.0f;
                v.decay        = 0.9990f;
                v.samples_left = 4800u;
                break;
            case SimEventType::Explosion:
                v.freq_hz      = 65.0f;
                v.decay        = 0.9997f;
                v.samples_left = 24000u;
                break;
            case SimEventType::HitImpact:
                v.freq_hz      = 420.0f;
                v.decay        = 0.9985f;
                v.samples_left = 3600u;
                break;
            case SimEventType::OrderAck:
                v.freq_hz      = 660.0f;
                v.decay        = 0.9992f;
                v.samples_left = 4000u;
                break;
            case SimEventType::UnitSpawned:
                v.freq_hz      = 520.0f;
                v.decay        = 0.9993f;
                v.samples_left = 6000u;
                break;
            case SimEventType::UnitDestroyed:
                v.freq_hz      = 95.0f;
                v.decay        = 0.9995f;
                v.samples_left = 14400u;
                break;
            case SimEventType::CraterCreated:
                v.freq_hz      = 80.0f;
                v.decay        = 0.9995f;
                v.samples_left = 12000u;
                break;
            case SimEventType::AgeAdvanced:
                v.freq_hz      = 523.25f; // C5 Age-Up fanfare
                v.decay        = 0.99985f;
                v.samples_left = 36000u;
                break;
            case SimEventType::AlertUnderAttack:
                v.freq_hz      = 311.13f; // Eb4 war horn
                v.decay        = 0.99975f;
                v.samples_left = 22000u;
                break;
            case SimEventType::TownAlarm:
                v.freq_hz      = 880.0f; // A5 town bell
                v.decay        = 0.9997f;
                v.samples_left = 26000u;
                break;
            case SimEventType::WonderBuilt:
                v.freq_hz      = 659.25f; // E5 chime
                v.decay        = 0.9999f;
                v.samples_left = 44000u;
                break;
            case SimEventType::DiplomacyChanged:
                v.freq_hz      = 440.0f;
                v.decay        = 0.9996f;
                v.samples_left = 16000u;
                break;
            case SimEventType::SpyAction:
                v.freq_hz      = 277.18f;
                v.decay        = 0.9994f;
                v.samples_left = 12000u;
                break;
            case SimEventType::None:
                v.freq_hz      = 80.0f;
                v.decay        = 0.9995f;
                v.samples_left = 12000u;
                break;
        }
        triggered++;
    }
    return triggered;
}

void SfxMixer64::mix_stereo_f32(float* out_interleaved_lr, u32 frame_count, u32 sample_rate_hz) noexcept {
    if (!out_interleaved_lr || frame_count == 0u || sample_rate_hz == 0u) return;
    std::memset(out_interleaved_lr, 0, static_cast<usize>(frame_count) * 2u * sizeof(float));

    const float inv_sr = 1.0f / static_cast<float>(sample_rate_hz);
    constexpr float K_TWO_PI = 6.28318530717958647692f;

    for (u32 v = 0u; v < SFX_MAX_VOICES; ++v) {
        SfxVoice& voice = voices_[v];
        if (voice.active == 0u) continue;

        const u32 to_mix = (voice.samples_left < frame_count) ? voice.samples_left : frame_count;
        const bool noisy = (voice.kind == static_cast<u8>(SimEventType::Explosion) ||
                            voice.kind == static_cast<u8>(SimEventType::WeaponFired));

        for (u32 s = 0u; s < to_mix; ++s) {
            float sample = std::sin(voice.phase * K_TWO_PI);
            if (noisy) {
                voice.rng_state ^= voice.rng_state << 13;
                voice.rng_state ^= voice.rng_state >> 17;
                voice.rng_state ^= voice.rng_state << 5;
                const float n = static_cast<float>(static_cast<i32>(voice.rng_state)) * (1.0f / 2147483648.0f);
                sample = 0.45f * sample + 0.55f * n;
            }
            out_interleaved_lr[s * 2u + 0u] += sample * voice.gain_l;
            out_interleaved_lr[s * 2u + 1u] += sample * voice.gain_r;

            voice.phase += voice.freq_hz * inv_sr;
            if (voice.phase >= 1.0f) voice.phase -= 1.0f;
            voice.gain_l *= voice.decay;
            voice.gain_r *= voice.decay;
        }

        voice.samples_left -= to_mix;
        if (voice.samples_left == 0u || (voice.gain_l + voice.gain_r) < 0.0005f) {
            voice.active = 0u;
        }
    }

    for (u32 i = 0u; i < frame_count * 2u; ++i) {
        out_interleaved_lr[i] = std::clamp(out_interleaved_lr[i], -1.0f, 1.0f);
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
    if (!additive) selection_.clear();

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
    return building_ungarrison_all(bs, es, target_b);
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

    // Locate highest-priority friendly VIP (General > Caravan > Supply Wagon > Citizen) not already in selection
    EntityHandle vip = NULL_ENTITY;
    int best_prio = -1;
    for (u32 d = 0u; d < es.active_count; ++d) {
        if ((es.flags[d] & EntityFlags::Alive) == 0u) continue;
        if ((es.flags[d] & EntityFlags::PendingDestroy) != 0u) continue;
        if (es.player_id[d] != local_player_id) continue;
        if (selection_.contains(es.handle[d])) continue;

        const u16 arch = es.archetype_id[d];
        int prio = -1;
        if (arch == ARCHETYPE_GENERAL)           prio = 4;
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

Result<void> RtsHudController::issue_forced_march(SimWorld& world, u8 local_player_id) noexcept {
    EntityHandle gen = NULL_ENTITY;
    const EntityStore& es = world.entities();
    for (u32 i = 0u; i < selection_.count; ++i) {
        const u32 d = es.resolve_dense(selection_.handles[i]);
        if (d != INVALID_DENSE_IDX && es.archetype_id[d] == ARCHETYPE_GENERAL && es.player_id[d] == local_player_id) {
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

Result<void> RtsHudController::issue_build(
    SimWorld& world, u8 player_id, BuildingType type, float world_x, float world_z) noexcept
{
    SimCommand cmd{};
    cmd.execute_tick = world.state().current_tick;
    cmd.player_id    = player_id;
    cmd.type         = CommandType::ConstructBuilding;
    cmd.param_id     = static_cast<u16>(type);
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
        if (unit_archetype_id == ARCHETYPE_CITIZEN) return bt == BuildingType::CityCenter;
        if (unit_archetype_id == ARCHETYPE_GENERAL) return bt == BuildingType::Fort || bt == BuildingType::Barracks || bt == BuildingType::CityCenter;
        if (unit_archetype_id == ARCHETYPE_SUPPLY_WAGON) return bt == BuildingType::Barracks || bt == BuildingType::ArmorFactory || bt == BuildingType::CityCenter;
        return bt == BuildingType::Barracks || bt == BuildingType::ArmorFactory || bt == BuildingType::Airbase;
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

void RtsHudController::build_command_card(
    const RenderSnapshot& snap,
    u8 local_player_id,
    CommandCardSlot out_slots[HUD_COMMAND_CARD_SLOTS]) const noexcept
{
    const u8 pid = (local_player_id < MAX_PLAYERS) ? local_player_id : 0u;
    const i64* res = snap.player_resources[pid];
    const u8 age = snap.player_age[pid];

    auto can_afford_bundle = [&](const ResourceBundle& cost) -> bool {
        for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
            if (res[r] < cost.milli[r] / ECON_MILLI_UNIT) return false;
        }
        return true;
    };

    auto can_build = [&](BuildingType bt) -> bool {
        const BuildingSpec& sp = get_building_spec(bt);
        return age >= sp.min_age && can_afford_bundle(sp.cost);
    };

    const bool can_age = (age + 1u < NUM_AGES) && can_afford_bundle(get_age_spec(static_cast<u8>(age + 1u)).advance_cost);
    const bool pop_ok  = (snap.player_pop_used[pid] < snap.player_pop_cap[pid]);

    out_slots[0]  = { "FARM",    "F", CommandCardAction::BuildFarm,       can_build(BuildingType::Farm),        build_mode_ && pending_build_ == BuildingType::Farm };
    out_slots[1]  = { "LUMBER",  "L", CommandCardAction::BuildLumber,     can_build(BuildingType::LumberCamp),  build_mode_ && pending_build_ == BuildingType::LumberCamp };
    out_slots[2]  = { "MINE",    "M", CommandCardAction::BuildMine,       can_build(BuildingType::Mine),        build_mode_ && pending_build_ == BuildingType::Mine };
    out_slots[3]  = { "CITY",    "C", CommandCardAction::BuildCity,       can_build(BuildingType::CityCenter),  build_mode_ && pending_build_ == BuildingType::CityCenter };

    out_slots[4]  = { "BARRACKS","B", CommandCardAction::BuildBarracks,   can_build(BuildingType::Barracks),    build_mode_ && pending_build_ == BuildingType::Barracks };
    out_slots[5]  = { "UNIV",    "U", CommandCardAction::BuildUniversity, can_build(BuildingType::University),  build_mode_ && pending_build_ == BuildingType::University };
    out_slots[6]  = { "SILO",    "X", CommandCardAction::BuildSilo,       can_build(BuildingType::MissileSilo), build_mode_ && pending_build_ == BuildingType::MissileSilo };
    out_slots[7]  = { "AGE UP",  "G", CommandCardAction::AdvanceAge,      can_age,                              false };

    out_slots[8]  = { "INFANTRY","T", CommandCardAction::TrainInfantry,   pop_ok && res[0] >= 50,               false };
    out_slots[9]  = { "MBT TANK","Y", CommandCardAction::TrainMbt,        pop_ok && res[2] >= 120,              false };
    out_slots[10] = { "NUKE",    "N", CommandCardAction::LaunchNuke,      age >= 6u && snap.armageddon_clock > 0u, nuke_mode_ };
    out_slots[11] = { "CITIZEN", "K", CommandCardAction::TrainCitizen,    pop_ok && res[0] >= 50,               false };
}

void RtsHudController::format_hud_status(
    const RenderSnapshot& snap,
    u8 local_player_id,
    char* out_buf,
    usize buf_size) const noexcept
{
    if (!out_buf || buf_size == 0u) return;
    const u8 pid = (local_player_id < MAX_PLAYERS) ? local_player_id : 0u;
    const char* age_name = get_age_spec(snap.player_age[pid]).name;

    if (snap.match_over != 0u) {
        const char* status = (snap.winner_player_id == pid) ? "VICTORY!"
                           : (snap.winner_player_id == 0xFEu ? "ARMAGEDDON DRAW" : "DEFEAT");
        std::snprintf(out_buf, buf_size,
            "DOMINION 2026 | %s | Tick %u | %s | Armageddon %u",
            status, snap.tick, age_name, static_cast<unsigned>(snap.armageddon_clock));
        return;
    }

    std::snprintf(out_buf, buf_size,
        "DOMINION 2026 | %s | F:%lld T:%lld M:%lld O:%lld W:%lld K:%lld | Pop %u/%u | Sel %u | NukeClk %u",
        age_name,
        static_cast<long long>(snap.player_resources[pid][0]),
        static_cast<long long>(snap.player_resources[pid][1]),
        static_cast<long long>(snap.player_resources[pid][2]),
        static_cast<long long>(snap.player_resources[pid][3]),
        static_cast<long long>(snap.player_resources[pid][4]),
        static_cast<long long>(snap.player_resources[pid][5]),
        snap.player_pop_used[pid],
        snap.player_pop_cap[pid],
        selection_.count,
        static_cast<unsigned>(snap.armageddon_clock));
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
    // Facing perpendicular to drag line for Line formation, or along drag vector for Wedge/Column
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
        selection_.add(es.handle[d]);
        out_x = static_cast<float>(es.curr_pos[d].x.raw) / 65536.0f;
        out_z = static_cast<float>(es.curr_pos[d].z.raw) / 65536.0f;
        return true;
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

} // namespace ron::bridge
