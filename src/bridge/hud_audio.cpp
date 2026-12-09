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

        // Find free slot or round-robin steal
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
                v.samples_left = 4800u; // 100 ms
                break;
            case SimEventType::Explosion:
                v.freq_hz      = 65.0f;
                v.decay        = 0.9997f;
                v.samples_left = 24000u; // 500 ms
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

    // Soft-clip master bus to [-1, 1]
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
        const u32 owner_id = (inst.ids >> 8) & 0x0Fu;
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
        const u32 owner_id = (inst.ids >> 8) & 0x0Fu;
        if (owner_id != static_cast<u32>(local_player_id)) continue;

        const float x = inst.pos_curr[0];
        const float z = inst.pos_curr[2];
        if (x >= min_x && x <= max_x && z >= min_z && z <= max_z) {
            if (!selection_.add(snap.entity_handles[i])) break;
        }
    }
    return selection_.count;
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

    // Check if right-click landed on an enemy entity -> AttackTarget
    EntityHandle enemy_target = NULL_ENTITY;
    float best_dsq = 144.0f; // 12 m pick radius
    const u32 n = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;
    for (u32 i = 0u; i < n; ++i) {
        const render::EntityInstance& inst = snap.entities[i];
        const u32 owner_id = (inst.ids >> 8) & 0x0Fu;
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
    const fx32 tx = fx32::from_raw(static_cast<i32>(world_x * 65536.0f));
    const fx32 tz = fx32::from_raw(static_cast<i32>(world_z * 65536.0f));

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
            cmd.type      = attack_move ? CommandType::AttackMove : CommandType::Move;
            cmd.target_xz = { tx, tz };
        }
        if (SimBridge::submit_command(world, cmd).is_ok()) {
            submitted++;
        }
    }
    return submitted;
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
    for (u32 b = 0u; b < bs.active_count; ++b) {
        if (bs.player_id[b] != player_id || bs.completed[b] == 0u) continue;
        const auto bt = static_cast<BuildingType>(bs.type_id[b]);
        if (bt == BuildingType::Barracks || bt == BuildingType::ArmorFactory || bt == BuildingType::Airbase) {
            producer_uid = bs.uid[b];
            break;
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

} // namespace ron::bridge
