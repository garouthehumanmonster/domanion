#include "bridge/hud_audio.hpp"
#include "sim/buildings_tech.hpp"
#include "sim/economy_territory.hpp"
#include "sim/warfare_fow.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ron::bridge {

void SfxMixer64::reset() noexcept {
    for (auto& v : voices_) v = SfxVoice{};
    for (u32 i = 0u; i < 16u; ++i) {
        last_kind_tick_[i] = 0xFFFFFFFFu;
        last_variant_[i]   = 0u;
    }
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

        const u32 kind_idx = static_cast<u32>(ev.type) & 15u;
        const u32 cooldown = (ev.type == SimEventType::OrderAck) ? 6u
                           : (ev.type == SimEventType::AlertUnderAttack || ev.type == SimEventType::TownAlarm) ? 100u
                           : 0u;
        if (cooldown > 0u && last_kind_tick_[kind_idx] != 0xFFFFFFFFu &&
            ev.tick >= last_kind_tick_[kind_idx] &&
            (ev.tick - last_kind_tick_[kind_idx]) < cooldown) {
            continue;
        }
        last_kind_tick_[kind_idx] = ev.tick;

        const bool global_cue =
            (ev.type == SimEventType::OrderAck) ||
            (ev.type == SimEventType::AgeAdvanced) ||
            (ev.type == SimEventType::AlertUnderAttack) ||
            (ev.type == SimEventType::TownAlarm) ||
            (ev.type == SimEventType::WonderBuilt) ||
            (ev.type == SimEventType::DiplomacyChanged) ||
            (ev.type == SimEventType::SpyAction);

        const float dx = ev.pos[0] - listener_x;
        const float dz = ev.pos[2] - listener_z;
        const float dist = std::sqrt(dx * dx + dz * dz);
        const float mag_boost = std::clamp((ev.magnitude > 0.1f) ? (0.75f + 0.12f * ev.magnitude) : 0.85f, 0.55f, 1.35f);
        const float atten = global_cue
                          ? 0.60f
                          : (mag_boost / (1.0f + dist * 0.004f));
        if (atten < 0.02f) continue;

        const float pan = global_cue ? 0.0f : std::clamp(dx / 300.0f, -1.0f, 1.0f);
        const float gl = atten * (0.5f - 0.5f * pan);
        const float gr = atten * (0.5f + 0.5f * pan);

        // Prefer a free slot; when all 64 voices are busy, steal the oldest voice of the same
        // event kind first (polyphony throttling) before falling back to round-robin stealing.
        u32 slot = SFX_MAX_VOICES;
        for (u32 v = 0u; v < SFX_MAX_VOICES; ++v) {
            if (voices_[v].active == 0u) { slot = v; break; }
        }
        if (slot == SFX_MAX_VOICES) {
            u32 same_kind_slot = SFX_MAX_VOICES;
            u32 min_left = 0xFFFFFFFFu;
            const u8 k = static_cast<u8>(ev.type);
            for (u32 v = 0u; v < SFX_MAX_VOICES; ++v) {
                if (voices_[v].kind == k && voices_[v].samples_left < min_left) {
                    min_left = voices_[v].samples_left;
                    same_kind_slot = v;
                }
            }
            slot = (same_kind_slot < SFX_MAX_VOICES) ? same_kind_slot : (next_steal_++ % SFX_MAX_VOICES);
        }

        SfxVoice& v = voices_[slot];
        v.active    = 1u;
        v.kind      = static_cast<u8>(ev.type);
        v.phase     = 0.0f;
        v.gain_l    = gl;
        v.gain_r    = gr;
        v.rng_state = (static_cast<u32>(ev.tick) * 747796405u + i * 2891336453u) | 1u;

        static constexpr float K_DETUNE[3] = { 0.94f, 1.00f, 1.06f };
        const u8 var = static_cast<u8>((last_variant_[kind_idx] + 1u + (v.rng_state % 2u)) % 3u);
        float detune = 1.0f;
        switch (ev.type) {
            case SimEventType::WeaponFired:
            case SimEventType::Explosion:
            case SimEventType::HitImpact:
            case SimEventType::OrderAck:
            case SimEventType::UnitDestroyed:
                last_variant_[kind_idx] = var;
                detune = K_DETUNE[var];
                break;
            default:
                break;
        }

        switch (ev.type) {
            case SimEventType::WeaponFired:
                v.freq_hz      = 190.0f * detune;
                v.decay        = 0.9990f;
                v.samples_left = 4800u;
                break;
            case SimEventType::Explosion:
                v.freq_hz      = ((ev.magnitude >= 5.0f) ? 48.0f : 65.0f) * detune;
                v.decay        = (ev.magnitude >= 5.0f) ? 0.9999f : 0.9997f;
                v.samples_left = (ev.magnitude >= 5.0f) ? 48000u : 24000u;
                break;
            case SimEventType::HitImpact:
                v.freq_hz      = 420.0f * detune;
                v.decay        = 0.9985f;
                v.samples_left = 3600u;
                break;
            case SimEventType::OrderAck:
                v.freq_hz      = 660.0f * detune;
                v.decay        = 0.9992f;
                v.samples_left = 4000u;
                break;
            case SimEventType::UnitSpawned:
                v.freq_hz      = 523.25f; // C5 -> G5 rising chime
                v.decay        = 0.9994f;
                v.samples_left = 7200u;
                break;
            case SimEventType::UnitDestroyed:
                v.freq_hz      = 110.0f * detune;  // descending thud + debris crunch
                v.decay        = 0.9995f;
                v.samples_left = 14400u;
                break;
            case SimEventType::CraterCreated:
                v.freq_hz      = 62.0f;   // seismic rumble + gravel burst
                v.decay        = 0.9996f;
                v.samples_left = 16000u;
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
                v.freq_hz      = 880.0f;  // A5 resonant town bell chime
                v.decay        = 0.99975f;
                v.samples_left = 28800u;
                break;
            case SimEventType::WonderBuilt:
                v.freq_hz      = 659.25f; // E5 cathedral chime
                v.decay        = 0.9999f;
                v.samples_left = 44000u;
                break;
            case SimEventType::DiplomacyChanged:
                v.freq_hz      = 440.0f;  // A4 -> E5 brass heraldic fanfare
                v.decay        = 0.9997f;
                v.samples_left = 20000u;
                break;
            case SimEventType::SpyAction:
                v.freq_hz      = 277.18f; // C#4 stealth FM sting
                v.decay        = 0.9995f;
                v.samples_left = 14400u;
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

    // Count active voices per kind for smooth polyphony gain throttling
    u32 kind_counts[16]{};
    for (u32 v = 0u; v < SFX_MAX_VOICES; ++v) {
        if (voices_[v].active != 0u) {
            kind_counts[voices_[v].kind & 15u]++;
        }
    }

    for (u32 v = 0u; v < SFX_MAX_VOICES; ++v) {
        SfxVoice& voice = voices_[v];
        if (voice.active == 0u) continue;

        const u32 to_mix = (voice.samples_left < frame_count) ? voice.samples_left : frame_count;
        const auto ev_type = static_cast<SimEventType>(voice.kind);
        const u32 kc = kind_counts[voice.kind & 15u];
        const float poly_scale = (kc > 1u) ? (1.0f / std::sqrt(static_cast<float>(kc))) : 1.0f;

        auto next_noise = [&]() noexcept -> float {
            voice.rng_state ^= voice.rng_state << 13;
            voice.rng_state ^= voice.rng_state >> 17;
            voice.rng_state ^= voice.rng_state << 5;
            return static_cast<float>(static_cast<i32>(voice.rng_state)) * (1.0f / 2147483648.0f);
        };

        for (u32 s = 0u; s < to_mix; ++s) {
            const float ph = voice.phase * K_TWO_PI;
            float sample = 0.0f;
            float freq_mult = 1.0f;

            switch (ev_type) {
                case SimEventType::WeaponFired: {
                    const float n = next_noise();
                    sample = 0.40f * std::sin(ph) + 0.60f * n;
                    break;
                }
                case SimEventType::Explosion: {
                    const float n = next_noise();
                    sample = 0.50f * std::sin(ph) + 0.20f * std::sin(ph * 0.5f) + 0.45f * n;
                    break;
                }
                case SimEventType::HitImpact: {
                    const float n = next_noise();
                    sample = 0.55f * std::sin(ph) + 0.30f * std::sin(ph * 2.76f) + 0.15f * n;
                    break;
                }
                case SimEventType::OrderAck: {
                    // Crisp two-tone confirmation pip
                    freq_mult = (voice.samples_left < 2000u) ? 1.333f : 1.0f;
                    sample = 0.75f * std::sin(ph) + 0.25f * std::sin(ph * 2.0f);
                    break;
                }
                case SimEventType::UnitSpawned: {
                    // Ascending major-fifth chime (C5 -> G5)
                    freq_mult = (voice.samples_left < 3600u) ? 1.5f : 1.0f;
                    sample = 0.68f * std::sin(ph) + 0.24f * std::sin(ph * 2.0f) + 0.08f * std::sin(ph * 3.0f);
                    break;
                }
                case SimEventType::UnitDestroyed: {
                    // Descending low thud + debris crunch
                    const float n = next_noise();
                    freq_mult = 0.45f + 0.55f * (static_cast<float>(voice.samples_left) / 14400.0f);
                    sample = 0.58f * std::sin(ph) + 0.42f * n;
                    break;
                }
                case SimEventType::CraterCreated: {
                    // Deep seismic sub-rumble + rock/dirt spray
                    const float n = next_noise();
                    sample = 0.55f * std::sin(ph) + 0.25f * std::sin(ph * 1.5f) + 0.35f * n;
                    break;
                }
                case SimEventType::TownAlarm: {
                    // Resonant metallic bell chime with inharmonic partials & double toll
                    const float toll = (voice.samples_left > 14400u) ? 1.0f : 0.85f;
                    sample = toll * (0.50f * std::sin(ph)
                                   + 0.28f * std::sin(ph * 2.0f)
                                   + 0.16f * std::sin(ph * 2.756f)
                                   + 0.08f * std::sin(ph * 3.98f));
                    break;
                }
                case SimEventType::DiplomacyChanged: {
                    // Regal heraldic brass horn fanfare (A4 -> E5 fifth)
                    freq_mult = (voice.samples_left < 10000u) ? 1.498f : 1.0f;
                    sample = 0.56f * std::sin(ph) + 0.28f * std::sin(ph * 2.0f) + 0.16f * std::sin(ph * 3.0f);
                    break;
                }
                case SimEventType::SpyAction: {
                    // Taut stealth sting: tritone FM whisper sweep + subtle noise
                    const float n = next_noise();
                    const float mod = 1.6f * std::sin(ph * 1.4142f);
                    freq_mult = 0.80f + 0.20f * (static_cast<float>(voice.samples_left) / 14400.0f);
                    sample = 0.65f * std::sin(ph + mod) + 0.20f * std::sin(ph * 0.5f) + 0.15f * n;
                    break;
                }
                case SimEventType::AgeAdvanced: {
                    // Triumphant rising triad arpeggio (C5 -> E5 -> G5)
                    freq_mult = (voice.samples_left < 12000u) ? 1.5f
                              : (voice.samples_left < 24000u) ? 1.25f : 1.0f;
                    sample = 0.55f * std::sin(ph) + 0.30f * std::sin(ph * 2.0f) + 0.15f * std::sin(ph * 3.0f);
                    break;
                }
                case SimEventType::AlertUnderAttack: {
                    // Two-pulse urgent war horn
                    const float env = ((voice.samples_left / 5500u) & 1u) ? 1.0f : 0.45f;
                    sample = env * (0.60f * std::sin(ph) + 0.28f * std::sin(ph * 1.5f) + 0.12f * std::sin(ph * 2.0f));
                    break;
                }
                case SimEventType::WonderBuilt: {
                    // Shimmering cathedral chord
                    sample = 0.45f * std::sin(ph) + 0.30f * std::sin(ph * 1.5f) + 0.25f * std::sin(ph * 2.25f);
                    break;
                }
                case SimEventType::None:
                default:
                    sample = std::sin(ph);
                    break;
            }

            out_interleaved_lr[s * 2u + 0u] += sample * voice.gain_l * poly_scale;
            out_interleaved_lr[s * 2u + 1u] += sample * voice.gain_r * poly_scale;

            voice.phase += voice.freq_hz * freq_mult * inv_sr;
            if (voice.phase >= 1.0f) voice.phase -= std::floor(voice.phase);
            voice.gain_l *= voice.decay;
            voice.gain_r *= voice.decay;
        }

        voice.samples_left -= to_mix;
        if (voice.samples_left == 0u || (voice.gain_l + voice.gain_r) < 0.0005f) {
            voice.active = 0u;
        }
    }

    const float sfx_scale = master_vol_ * sfx_vol_;
    for (u32 i = 0u; i < frame_count * 2u; ++i) {
        out_interleaved_lr[i] *= sfx_scale;
    }

    // 2026 Era-Adaptive Procedural Orchestral / Modal Ambient Score (zero-allocation)
    if (music_enabled_ && music_vol_ > 0.001f && master_vol_ > 0.001f) {
        static constexpr float K_SCALE_ANCIENT[8] = { 146.83f, 164.81f, 174.61f, 220.00f, 246.94f, 261.63f, 293.66f, 220.00f }; // D Dorian
        static constexpr float K_SCALE_GUNPOWD[8] = { 196.00f, 220.00f, 246.94f, 293.66f, 329.63f, 293.66f, 246.94f, 196.00f }; // G Major regal
        static constexpr float K_SCALE_MODERN[8]  = { 130.81f, 164.81f, 196.00f, 246.94f, 261.63f, 196.00f, 174.61f, 130.81f }; // C Maj7 cinematic
        const float* scale = (music_age_ <= 2u) ? K_SCALE_ANCIENT
                           : (music_age_ <= 4u) ? K_SCALE_GUNPOWD : K_SCALE_MODERN;
        const float root_hz = scale[0] * 0.5f;
        const float fifth_hz = root_hz * 1.4983f;
        const float m_gain = 0.14f * music_vol_ * master_vol_;
        const float beat_sec = (music_age_ <= 2u) ? 0.65f : ((music_age_ <= 4u) ? 0.55f : 0.50f);

        constexpr double K_TWO_PI_D = 6.28318530717958647692;
        const double inv_sr_d = 1.0 / static_cast<double>(sample_rate_hz);
        auto wrap_sin = [&](double phase_rad) noexcept -> float {
            return std::sin(static_cast<float>(std::fmod(phase_rad, K_TWO_PI_D)));
        };

        for (u32 s = 0u; s < frame_count; ++s) {
            const double t = static_cast<double>(music_sample_idx_++) * inv_sr_d;
            const double beat_pos = t / static_cast<double>(beat_sec);
            const u32 step = static_cast<u32>(beat_pos) & 7u;
            const float local_t = static_cast<float>(beat_pos - static_cast<double>(static_cast<u64>(beat_pos)));
            const float pluck_env = std::exp(-local_t * ((music_age_ <= 3u) ? 5.2f : 3.2f));
            const float note_hz = scale[step];

            const double root_ph  = t * static_cast<double>(root_hz) * K_TWO_PI_D;
            const double fifth_ph = t * static_cast<double>(fifth_hz) * K_TWO_PI_D;
            const double mel_ph   = t * static_cast<double>(note_hz) * K_TWO_PI_D;
            const float pad_l = 0.42f * wrap_sin(root_ph)
                              + 0.24f * wrap_sin(fifth_ph);
            const float pad_r = 0.40f * wrap_sin(root_ph + 0.35)
                              + 0.26f * wrap_sin(fifth_ph + 0.60);
            const float mel = pluck_env * (
                0.55f * wrap_sin(mel_ph) +
                0.22f * wrap_sin(mel_ph * 2.0));

            out_interleaved_lr[s * 2u + 0u] += (pad_l + mel * 0.85f) * m_gain;
            out_interleaved_lr[s * 2u + 1u] += (pad_r + mel * 0.95f) * m_gain;
        }
    }

    for (u32 i = 0u; i < frame_count * 2u; ++i) {
        out_interleaved_lr[i] = std::clamp(out_interleaved_lr[i], -1.0f, 1.0f);
    }
}


} // namespace ron::bridge
