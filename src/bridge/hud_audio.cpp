#include "bridge/hud_audio.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ron::bridge {

namespace {

const char* age_roman(u8 age_idx) noexcept {
    static const char* K_ROMAN[NUM_AGES] = { "I", "II", "III", "IV", "V", "VI", "VII", "VIII" };
    return K_ROMAN[(age_idx < NUM_AGES) ? age_idx : (NUM_AGES - 1u)];
}

const char* resource_upper_name(u32 r) noexcept {
    static const char* K_RES[NUM_RESOURCES] = { "FOOD", "TIMBER", "METAL", "OIL", "WEALTH", "KNOWLEDGE" };
    return K_RES[(r < NUM_RESOURCES) ? r : 0u];
}

void copy_str(char* dst, usize cap, const char* src) noexcept {
    if (!dst || cap == 0u) return;
    std::snprintf(dst, cap, "%s", src ? src : "");
}

bool check_bundle_afford(
    const i64 res[NUM_RESOURCES],
    const ResourceBundle& cost,
    char* out_reason,
    usize reason_cap) noexcept
{
    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
        const i64 req = cost.milli[r] / ECON_MILLI_UNIT;
        if (req > 0 && res[r] < req) {
            if (out_reason && reason_cap > 0u) {
                const i64 deficit = req - res[r];
                std::snprintf(out_reason, reason_cap, "NEED %lld %s",
                              static_cast<long long>(deficit), resource_upper_name(r));
            }
            return false;
        }
    }
    return true;
}

void fill_tooltip_costs(CommandCardTooltip& tip, const ResourceBundle& cost) noexcept {
    tip.has_cost = false;
    for (u32 r = 0u; r < NUM_RESOURCES; ++r) {
        tip.cost[r] = cost.milli[r] / ECON_MILLI_UNIT;
        if (tip.cost[r] > 0) tip.has_cost = true;
    }
}

u16 archetype_for_train_action(CommandCardAction action, u8 cur_age) noexcept {
    switch (action) {
        case CommandCardAction::TrainCitizen:     return ARCHETYPE_CITIZEN;
        case CommandCardAction::TrainInfantry:    return ARCHETYPE_INFANTRY;
        case CommandCardAction::TrainLightInf:    return ARCHETYPE_UNIQUE;
        case CommandCardAction::TrainScout:       return ARCHETYPE_SCOUT;
        case CommandCardAction::TrainGeneral:     return ARCHETYPE_GENERAL;
        case CommandCardAction::TrainSpy:         return ARCHETYPE_SPY;
        case CommandCardAction::TrainCavalry:     return (cur_age >= 5u) ? ARCHETYPE_MBT : ARCHETYPE_CAVALRY;
        case CommandCardAction::TrainLightArmor:  return ARCHETYPE_CAVALRY;
        case CommandCardAction::TrainArtillery:   return ARCHETYPE_MBT;
        case CommandCardAction::TrainMbt:         return ARCHETYPE_MBT;
        case CommandCardAction::TrainSupplyWagon: return ARCHETYPE_SUPPLY_WAGON;
        case CommandCardAction::TrainShorad:      return ARCHETYPE_SHORAD;
        case CommandCardAction::TrainFishingBoat: return ARCHETYPE_FISHING_BOAT;
        case CommandCardAction::TrainTransport:   return ARCHETYPE_NAVAL_TRANSPORT;
        case CommandCardAction::TrainWarship:     return ARCHETYPE_WARSHIP;
        case CommandCardAction::TrainSubmarine:   return ARCHETYPE_SUBMARINE;
        case CommandCardAction::TrainFighter:     return ARCHETYPE_FIGHTER;
        case CommandCardAction::TrainBomber:      return ARCHETYPE_BOMBER;
        case CommandCardAction::TrainHelo:        return ARCHETYPE_UCAV;
        case CommandCardAction::TrainUcav:        return ARCHETYPE_UCAV;
        case CommandCardAction::TrainFpvSwarm:    return ARCHETYPE_FPV;
        case CommandCardAction::TrainCaravan:     return ARCHETYPE_CARAVAN;
        case CommandCardAction::TrainMerchant:    return ARCHETYPE_MERCHANT;
        case CommandCardAction::TrainScholar:     return ARCHETYPE_SCHOLAR;
        default:                                  return 0xFFFFu;
    }
}

BuildingType building_for_build_action(CommandCardAction action) noexcept {
    switch (action) {
        case CommandCardAction::BuildCity:         return BuildingType::CityCenter;
        case CommandCardAction::BuildFarm:         return BuildingType::Farm;
        case CommandCardAction::BuildLumber:       return BuildingType::LumberCamp;
        case CommandCardAction::BuildMine:         return BuildingType::Mine;
        case CommandCardAction::BuildOilWell:      return BuildingType::OilWell;
        case CommandCardAction::BuildMarket:       return BuildingType::Market;
        case CommandCardAction::BuildUniversity:   return BuildingType::University;
        case CommandCardAction::BuildSenate:       return BuildingType::Senate;
        case CommandCardAction::BuildDock:         return BuildingType::Dock;
        case CommandCardAction::BuildWonder:       return BuildingType::Wonder;
        case CommandCardAction::BuildBarracks:     return BuildingType::Barracks;
        case CommandCardAction::BuildArmorFactory: return BuildingType::ArmorFactory;
        case CommandCardAction::BuildAirbase:      return BuildingType::Airbase;
        case CommandCardAction::BuildFort:         return BuildingType::Fort;
        case CommandCardAction::BuildSilo:         return BuildingType::MissileSilo;
        case CommandCardAction::BuildGranary:      return BuildingType::Granary;
        case CommandCardAction::BuildLumberMill:   return BuildingType::LumberMill;
        case CommandCardAction::BuildSmelter:      return BuildingType::Smelter;
        case CommandCardAction::BuildTemple:       return BuildingType::Temple;
        case CommandCardAction::BuildRefinery:     return BuildingType::Refinery;
        default:                                   return BuildingType::Count;
    }
}

} // namespace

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

        switch (ev.type) {
            case SimEventType::WeaponFired:
                v.freq_hz      = 190.0f;
                v.decay        = 0.9990f;
                v.samples_left = 4800u;
                break;
            case SimEventType::Explosion:
                v.freq_hz      = (ev.magnitude >= 5.0f) ? 48.0f : 65.0f;
                v.decay        = (ev.magnitude >= 5.0f) ? 0.9999f : 0.9997f;
                v.samples_left = (ev.magnitude >= 5.0f) ? 48000u : 24000u;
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
                v.freq_hz      = 523.25f; // C5 -> G5 rising chime
                v.decay        = 0.9994f;
                v.samples_left = 7200u;
                break;
            case SimEventType::UnitDestroyed:
                v.freq_hz      = 110.0f;  // descending thud + debris crunch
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

        for (u32 s = 0u; s < frame_count; ++s) {
            const double t = static_cast<double>(music_sample_idx_++) * static_cast<double>(inv_sr);
            const double beat_pos = t / static_cast<double>(beat_sec);
            const u32 step = static_cast<u32>(beat_pos) & 7u;
            const float local_t = static_cast<float>(beat_pos - static_cast<double>(static_cast<u64>(beat_pos)));
            const float pluck_env = std::exp(-local_t * ((music_age_ <= 3u) ? 5.2f : 3.2f));
            const float note_hz = scale[step];

            const float pad_l = 0.42f * std::sin(static_cast<float>(t * root_hz * K_TWO_PI))
                              + 0.24f * std::sin(static_cast<float>(t * fifth_hz * K_TWO_PI));
            const float pad_r = 0.40f * std::sin(static_cast<float>(t * root_hz * K_TWO_PI + 0.35))
                              + 0.26f * std::sin(static_cast<float>(t * fifth_hz * K_TWO_PI + 0.60));
            const float mel = pluck_env * (
                0.55f * std::sin(static_cast<float>(t * note_hz * K_TWO_PI)) +
                0.22f * std::sin(static_cast<float>(t * note_hz * 2.0f * K_TWO_PI)));

            out_interleaved_lr[s * 2u + 0u] += (pad_l + mel * 0.85f) * m_gain;
            out_interleaved_lr[s * 2u + 1u] += (pad_r + mel * 0.95f) * m_gain;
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

u32 RtsHudController::action_icon_index(CommandCardAction action) noexcept {
    switch (action) {
        case CommandCardAction::BuildFarm:         return 14u; // res_food
        case CommandCardAction::BuildLumber:       return 15u; // res_timber
        case CommandCardAction::BuildMine:         return 16u; // res_metal
        case CommandCardAction::BuildOilWell:      return 19u; // res_oil
        case CommandCardAction::BuildMarket:       return 17u; // res_wealth
        case CommandCardAction::BuildUniversity:   return 18u; // res_knowledge
        case CommandCardAction::BuildCity:         return 29u; // ui_square_ring
        case CommandCardAction::BuildSenate:       return 28u; // ui_star
        case CommandCardAction::BuildDock:         return 8u;  // sym_naval
        case CommandCardAction::BuildWonder:       return 28u; // ui_star
        case CommandCardAction::BuildBarracks:     return 4u;  // sym_infantry
        case CommandCardAction::BuildArmorFactory: return 5u;  // sym_armor
        case CommandCardAction::BuildAirbase:      return 7u;  // sym_air
        case CommandCardAction::BuildFort:         return 26u; // ui_shield
        case CommandCardAction::BuildSilo:         return 10u; // sym_missile
        case CommandCardAction::ToggleCitizenPage: return 22u; // ui_swap
        case CommandCardAction::RepairBuilding:    return 11u; // sym_engineer
        case CommandCardAction::AdvanceAge:        return 21u; // ui_arrow_up
        case CommandCardAction::TrainCitizen:      return 11u; // sym_engineer
        case CommandCardAction::TownAlarm:         return 27u; // ui_bell/alert
        case CommandCardAction::UpgradeCity:       return 21u; // ui_arrow_up
        case CommandCardAction::SetRallyPoint:     return 25u; // ui_flag/pin
        case CommandCardAction::Ungarrison:        return 23u; // ui_exit
        case CommandCardAction::TrainInfantry:     return 4u;  // sym_infantry
        case CommandCardAction::TrainLightInf:     return 4u;  // sym_infantry
        case CommandCardAction::TrainScout:        return 9u;  // sym_recon
        case CommandCardAction::TrainGeneral:      return 28u; // ui_star
        case CommandCardAction::TrainSpy:          return 9u;  // sym_recon
        case CommandCardAction::TrainCavalry:      return 5u;  // sym_armor
        case CommandCardAction::TrainLightArmor:   return 5u;  // sym_armor
        case CommandCardAction::TrainArtillery:    return 6u;  // sym_artillery
        case CommandCardAction::TrainMbt:          return 5u;  // sym_armor
        case CommandCardAction::TrainSupplyWagon:  return 12u; // sym_supply
        case CommandCardAction::TrainShorad:       return 6u;  // sym_artillery/AA
        case CommandCardAction::TrainFishingBoat:  return 14u; // res_food
        case CommandCardAction::TrainTransport:    return 8u;  // sym_naval
        case CommandCardAction::TrainWarship:      return 8u;  // sym_naval
        case CommandCardAction::TrainSubmarine:    return 8u;  // sym_naval
        case CommandCardAction::TrainFighter:      return 7u;  // sym_air
        case CommandCardAction::TrainBomber:       return 7u;  // sym_air
        case CommandCardAction::TrainHelo:         return 7u;  // sym_air
        case CommandCardAction::TrainUcav:         return 7u;  // sym_air
        case CommandCardAction::TrainFpvSwarm:     return 7u;  // sym_air
        case CommandCardAction::TrainCaravan:      return 17u; // res_wealth
        case CommandCardAction::TrainMerchant:     return 17u; // res_wealth
        case CommandCardAction::MarketBuyFood:
        case CommandCardAction::MarketSellFood:    return 14u;
        case CommandCardAction::MarketBuyTimber:
        case CommandCardAction::MarketSellTimber:  return 15u;
        case CommandCardAction::MarketBuyMetal:
        case CommandCardAction::MarketSellMetal:   return 16u;
        case CommandCardAction::MarketBuyOil:
        case CommandCardAction::MarketSellOil:     return 19u;
        case CommandCardAction::StanceAggressive:  return 20u; // sword/attack
        case CommandCardAction::StanceDefensive:   return 26u; // shield
        case CommandCardAction::StanceHoldGround:  return 29u; // hold
        case CommandCardAction::StanceHoldFire:    return 24u; // cross
        case CommandCardAction::StanceRaid:        return 17u; // raid econ
        case CommandCardAction::StanceRaze:        return 10u; // raze
        case CommandCardAction::CycleFormation:    return 22u;
        case CommandCardAction::GuardVip:          return 26u;
        case CommandCardAction::AttackMoveMode:    return 20u;
        case CommandCardAction::GeneralForcedMarch:return 21u;
        case CommandCardAction::GeneralEntrench:   return 26u;
        case CommandCardAction::GeneralAmbush:     return 9u;
        case CommandCardAction::GeneralDecoy:      return 28u;
        case CommandCardAction::SpyToggleCloak:    return 9u;
        case CommandCardAction::SpyBribe:          return 17u;
        case CommandCardAction::SpyInformer:       return 18u;
        case CommandCardAction::SpySabotage:       return 10u;
        case CommandCardAction::LaunchNuke:        return 10u;
        case CommandCardAction::StopUnits:         return 24u;
        case CommandCardAction::SelectIdleCitizen: return 11u;
        case CommandCardAction::SelectCapital:     return 29u;
        case CommandCardAction::OpenTechTree:      return 18u;
        case CommandCardAction::OpenDiplomacy:     return 28u;
        case CommandCardAction::OpenSenateModal:   return 28u;
        case CommandCardAction::BuildGranary:      return 0u;
        case CommandCardAction::BuildLumberMill:   return 1u;
        case CommandCardAction::BuildSmelter:      return 2u;
        case CommandCardAction::BuildTemple:       return 28u;
        case CommandCardAction::BuildRefinery:     return 3u;
        case CommandCardAction::TrainScholar:      return 5u;
        case CommandCardAction::OpenWondersModal:  return 28u;
        case CommandCardAction::None:              return 31u;
    }
    return 31u;
}

SelectionContext RtsHudController::primary_selection_context(
    const RenderSnapshot& snap,
    u8 local_player_id) const noexcept
{
    if (selection_.count == 0u) return SelectionContext::None;

    const u32 bcount = (snap.building_count <= BRIDGE_MAX_BUILDINGS) ? snap.building_count : BRIDGE_MAX_BUILDINGS;
    const u32 ecount = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;

    // Resolve primary selected handle (respecting subgroup focus if active)
    EntityHandle primary = selection_.handles[0];
    if (active_subgroup_arch_ != 0xFFFFu) {
        for (u32 i = 0u; i < ecount; ++i) {
            if (!selection_.contains(snap.entity_handles[i])) continue;
            if (snap.entities[i].model() == active_subgroup_arch_) {
                primary = snap.entity_handles[i];
                break;
            }
        }
    }

    auto map_building_ctx = [](BuildingType bt) noexcept -> SelectionContext {
        switch (bt) {
            case BuildingType::CityCenter:   return SelectionContext::CityCenter;
            case BuildingType::Barracks:     return SelectionContext::Barracks;
            case BuildingType::ArmorFactory: return SelectionContext::ArmorFactory;
            case BuildingType::Dock:         return SelectionContext::Dock;
            case BuildingType::Airbase:      return SelectionContext::Airbase;
            case BuildingType::Market:       return SelectionContext::Market;
            default:                         return SelectionContext::OtherBuilding;
        }
    };

    for (u32 b = 0u; b < bcount; ++b) {
        if (snap.buildings[b].player_id == local_player_id &&
            snap.buildings[b].mirror_handle == primary) {
            return map_building_ctx(static_cast<BuildingType>(snap.buildings[b].type_id));
        }
    }

    for (u32 i = 0u; i < ecount; ++i) {
        if (snap.entity_handles[i] != primary) continue;
        if (snap.entities[i].owner() != static_cast<u32>(local_player_id)) return SelectionContext::None;
        const u32 arch = snap.entities[i].model();
        if (arch >= 100u && arch < 100u + static_cast<u32>(BuildingType::Count)) {
            return map_building_ctx(static_cast<BuildingType>(arch - 100u));
        }
        if (arch == ARCHETYPE_CITIZEN) return SelectionContext::Citizen;
        return SelectionContext::MilitaryUnit;
    }

    return SelectionContext::None;
}

void RtsHudController::build_command_card(
    const RenderSnapshot& snap,
    u8 local_player_id,
    CommandCardSlot out_slots[HUD_COMMAND_CARD_SLOTS]) const noexcept
{
    for (u32 i = 0u; i < HUD_COMMAND_CARD_SLOTS; ++i) {
        out_slots[i] = CommandCardSlot{};
    }

    const u8 pid   = (local_player_id < MAX_PLAYERS) ? local_player_id : 0u;
    const i64* res = snap.player_resources[pid];
    const u8 age   = snap.player_age[pid];
    const u64 tmask = snap.player_tech_mask[pid];
    const bool pop_ok = (snap.player_pop_used[pid] < snap.player_pop_cap[pid]);

    auto can_afford_bundle = [&](const ResourceBundle& cost) -> bool {
        return check_bundle_afford(res, cost, nullptr, 0u);
    };

    auto can_build = [&](BuildingType bt) -> bool {
        const BuildingSpec& sp = get_building_spec(bt);
        return age >= sp.min_age && can_afford_bundle(sp.cost);
    };

    auto can_train_arch = [&](u16 arch) -> bool {
        const UnitTrainSpec& us = get_unit_train_spec(arch);
        return pop_ok &&
               age >= us.min_age &&
               ((tmask & us.required_tech_mask) == us.required_tech_mask) &&
               can_afford_bundle(us.cost);
    };

    auto set_slot = [&](u32 idx, const char* label, const char* hk, CommandCardAction act, bool en, bool active = false) {
        if (idx >= HUD_COMMAND_CARD_SLOTS) return;
        out_slots[idx] = CommandCardSlot{ label, hk, act, en, active, action_icon_index(act) };
    };

    const bool can_age = (age + 1u < NUM_AGES) &&
                         can_afford_bundle(get_age_spec(static_cast<u8>(age + 1u)).advance_cost);

    const SelectionContext ctx = primary_selection_context(snap, pid);

    switch (ctx) {
        case SelectionContext::Citizen:
            if (citizen_build_page_ == 0u) {
                // Page 1 — Economy / Civic
                set_slot(0,  "CITY",     "C",   CommandCardAction::BuildCity,         can_build(BuildingType::CityCenter),  build_mode_ && pending_build_ == BuildingType::CityCenter);
                set_slot(1,  "FARM",     "F",   CommandCardAction::BuildFarm,         can_build(BuildingType::Farm),        build_mode_ && pending_build_ == BuildingType::Farm);
                set_slot(2,  "LUMBER",   "L",   CommandCardAction::BuildLumber,       can_build(BuildingType::LumberCamp),  build_mode_ && pending_build_ == BuildingType::LumberCamp);
                set_slot(3,  "MINE",     "M",   CommandCardAction::BuildMine,         can_build(BuildingType::Mine),        build_mode_ && pending_build_ == BuildingType::Mine);
                set_slot(4,  "OIL WELL", "O",   CommandCardAction::BuildOilWell,      can_build(BuildingType::OilWell),     build_mode_ && pending_build_ == BuildingType::OilWell);
                set_slot(5,  "MARKET",   "K",   CommandCardAction::BuildMarket,       can_build(BuildingType::Market),      build_mode_ && pending_build_ == BuildingType::Market);
                set_slot(6,  "UNIV",     "U",   CommandCardAction::BuildUniversity,   can_build(BuildingType::University),  build_mode_ && pending_build_ == BuildingType::University);
                set_slot(7,  "SENATE",   "S",   CommandCardAction::BuildSenate,       can_build(BuildingType::Senate),      build_mode_ && pending_build_ == BuildingType::Senate);
                set_slot(8,  "DOCK",     "D",   CommandCardAction::BuildDock,         can_build(BuildingType::Dock),        build_mode_ && pending_build_ == BuildingType::Dock);
                set_slot(9,  "WONDER",   "W",   CommandCardAction::BuildWonder,       can_build(BuildingType::Wonder),      build_mode_ && pending_build_ == BuildingType::Wonder);
                set_slot(10, "MILITARY", "Tab", CommandCardAction::ToggleCitizenPage, true,                                 false);
                set_slot(11, "REPAIR",   "R",   CommandCardAction::RepairBuilding,    true,                                 false);
            } else {
                // Page 2 — Military
                set_slot(0,  "BARRACKS", "B",   CommandCardAction::BuildBarracks,     can_build(BuildingType::Barracks),     build_mode_ && pending_build_ == BuildingType::Barracks);
                set_slot(1,  "ARMOR",    "A",   CommandCardAction::BuildArmorFactory, can_build(BuildingType::ArmorFactory), build_mode_ && pending_build_ == BuildingType::ArmorFactory);
                set_slot(2,  "AIRBASE",  "I",   CommandCardAction::BuildAirbase,      can_build(BuildingType::Airbase),      build_mode_ && pending_build_ == BuildingType::Airbase);
                set_slot(3,  "FORT",     "T",   CommandCardAction::BuildFort,         can_build(BuildingType::Fort),         build_mode_ && pending_build_ == BuildingType::Fort);
                set_slot(4,  "SILO",     "X",   CommandCardAction::BuildSilo,         can_build(BuildingType::MissileSilo),  build_mode_ && pending_build_ == BuildingType::MissileSilo);
                set_slot(5,  "GRANARY",  "N",   CommandCardAction::BuildGranary,      can_build(BuildingType::Granary),      build_mode_ && pending_build_ == BuildingType::Granary);
                set_slot(6,  "LUMB MILL","J",   CommandCardAction::BuildLumberMill,   can_build(BuildingType::LumberMill),   build_mode_ && pending_build_ == BuildingType::LumberMill);
                set_slot(7,  "SMELTER",  "E",   CommandCardAction::BuildSmelter,      can_build(BuildingType::Smelter),      build_mode_ && pending_build_ == BuildingType::Smelter);
                set_slot(8,  "TEMPLE",   "P",   CommandCardAction::BuildTemple,       can_build(BuildingType::Temple),       build_mode_ && pending_build_ == BuildingType::Temple);
                set_slot(9,  "REFINERY", "Y",   CommandCardAction::BuildRefinery,     can_build(BuildingType::Refinery),     build_mode_ && pending_build_ == BuildingType::Refinery);
                set_slot(11, "ECONOMY",  "Tab", CommandCardAction::ToggleCitizenPage, true,                                  false);
            }
            break;

        case SelectionContext::CityCenter: {
            bool can_civic = false;
            static constexpr u8 K_CIVIC_BITS[4] = {
                TechBit::Civic1, TechBit::Civic2, TechBit::Civic3, TechBit::Civic4
            };
            for (u8 cid : K_CIVIC_BITS) {
                if ((tmask & (1ull << cid)) == 0ull) {
                    const TechSpec& ts = get_tech_spec(cid);
                    can_civic = (age >= ts.min_age) &&
                                ((tmask & ts.prereq_mask) == ts.prereq_mask) &&
                                can_afford_bundle(ts.cost);
                    break;
                }
            }
            bool has_gar = false;
            const u32 bc = (snap.building_count <= BRIDGE_MAX_BUILDINGS) ? snap.building_count : BRIDGE_MAX_BUILDINGS;
            for (u32 b = 0u; b < bc; ++b) {
                if (snap.buildings[b].player_id == pid &&
                    selection_.contains(snap.buildings[b].mirror_handle) &&
                    snap.buildings[b].garrison_count > 0u) {
                    has_gar = true;
                    break;
                }
            }
            set_slot(0, "CITIZEN",    "K",       CommandCardAction::TrainCitizen,  can_train_arch(ARCHETYPE_CITIZEN), false);
            set_slot(1, "AGE UP",     "G",       CommandCardAction::AdvanceAge,    can_age,                           false);
            set_slot(2, "ALARM",      "Shift+B", CommandCardAction::TownAlarm,     true,                              snap.player_town_alarm[pid] != 0u);
            set_slot(3, "UPGRADE",    "V",       CommandCardAction::UpgradeCity,   can_civic || can_age,              false);
            set_slot(4, "RALLY",      "Y",       CommandCardAction::SetRallyPoint, true,                              rally_mode_);
            set_slot(5, "UNGARRISON", "U",       CommandCardAction::Ungarrison,    has_gar,                           false);
            break;
        }

        case SelectionContext::Barracks:
            set_slot(0, "HEAVY INF", "Q", CommandCardAction::TrainInfantry, can_train_arch(ARCHETYPE_INFANTRY), false);
            set_slot(1, "LIGHT INF", "W", CommandCardAction::TrainLightInf, can_train_arch(ARCHETYPE_UNIQUE),   false);
            set_slot(2, "SCOUT",     "E", CommandCardAction::TrainScout,    can_train_arch(ARCHETYPE_SCOUT),    false);
            set_slot(3, "GENERAL",   "R", CommandCardAction::TrainGeneral,  can_train_arch(ARCHETYPE_GENERAL),  false);
            set_slot(4, "SPY",       "T", CommandCardAction::TrainSpy,      can_train_arch(ARCHETYPE_SPY),      false);
            set_slot(5, "RALLY",     "Y", CommandCardAction::SetRallyPoint, true,                               rally_mode_);
            break;

        case SelectionContext::ArmorFactory:
            set_slot(0, "CAV / MBT", "Q", CommandCardAction::TrainCavalry,     can_train_arch(archetype_for_train_action(CommandCardAction::TrainCavalry, age)), false);
            set_slot(1, "LT ARMOR",  "W", CommandCardAction::TrainLightArmor,  can_train_arch(ARCHETYPE_CAVALRY),      false);
            set_slot(2, "ARTILLERY", "E", CommandCardAction::TrainArtillery,   can_train_arch(ARCHETYPE_MBT),          false);
            set_slot(3, "SUPPLY",    "R", CommandCardAction::TrainSupplyWagon, can_train_arch(ARCHETYPE_SUPPLY_WAGON), false);
            set_slot(4, "SHORAD",    "T", CommandCardAction::TrainShorad,      can_train_arch(ARCHETYPE_SHORAD),       false);
            set_slot(5, "RALLY",     "Y", CommandCardAction::SetRallyPoint,    true,                                   rally_mode_);
            break;

        case SelectionContext::Dock:
            set_slot(0, "FISH BOAT", "Q", CommandCardAction::TrainFishingBoat, can_train_arch(ARCHETYPE_WARSHIP),   false);
            set_slot(1, "TRANSPORT", "W", CommandCardAction::TrainTransport,   can_train_arch(ARCHETYPE_WARSHIP),   false);
            set_slot(2, "WARSHIP",   "E", CommandCardAction::TrainWarship,     can_train_arch(ARCHETYPE_WARSHIP),   false);
            set_slot(3, "SUBMARINE", "R", CommandCardAction::TrainSubmarine,   can_train_arch(ARCHETYPE_SUBMARINE), false);
            set_slot(4, "RALLY",     "Y", CommandCardAction::SetRallyPoint,    true,                                rally_mode_);
            break;

        case SelectionContext::Airbase:
            set_slot(0, "FIGHTER",   "Q", CommandCardAction::TrainFighter,  can_train_arch(ARCHETYPE_FIGHTER), false);
            set_slot(1, "BOMBER",    "W", CommandCardAction::TrainBomber,   can_train_arch(ARCHETYPE_BOMBER),  false);
            set_slot(2, "HELO",      "E", CommandCardAction::TrainHelo,     can_train_arch(ARCHETYPE_UCAV),    false);
            set_slot(3, "UCAV",      "R", CommandCardAction::TrainUcav,     can_train_arch(ARCHETYPE_UCAV),    false);
            set_slot(4, "FPV SWARM", "T", CommandCardAction::TrainFpvSwarm, can_train_arch(ARCHETYPE_FPV),     false);
            set_slot(5, "RALLY",     "Y", CommandCardAction::SetRallyPoint, true,                              rally_mode_);
            break;

        case SelectionContext::Market: {
            const i64 wealth = res[static_cast<u32>(ResourceType::Wealth)];
            const i32* mp    = snap.player_market_price[pid];
            set_slot(0, "CARAVAN",  "Q", CommandCardAction::TrainCaravan,     can_train_arch(ARCHETYPE_CARAVAN), false);
            set_slot(1, "MERCHANT", "W", CommandCardAction::TrainMerchant,    can_train_arch(ARCHETYPE_CARAVAN), false);
            set_slot(2, "BUY FD",   "",  CommandCardAction::MarketBuyFood,    wealth >= mp[0],                   false);
            set_slot(3, "SELL FD",  "",  CommandCardAction::MarketSellFood,   res[0] >= MARKET_LOT_UNITS,        false);
            set_slot(4, "BUY TM",   "",  CommandCardAction::MarketBuyTimber,  wealth >= mp[1],                   false);
            set_slot(5, "SELL TM",  "",  CommandCardAction::MarketSellTimber, res[1] >= MARKET_LOT_UNITS,        false);
            set_slot(6, "BUY MT",   "",  CommandCardAction::MarketBuyMetal,   wealth >= mp[2],                   false);
            set_slot(7, "SELL MT",  "",  CommandCardAction::MarketSellMetal,  res[2] >= MARKET_LOT_UNITS,        false);
            set_slot(8, "BUY OL",   "",  CommandCardAction::MarketBuyOil,     age >= 5u && wealth >= mp[3],      false);
            set_slot(9, "SELL OL",  "",  CommandCardAction::MarketSellOil,    age >= 5u && res[3] >= MARKET_LOT_UNITS, false);
            break;
        }

        case SelectionContext::MilitaryUnit: {
            bool has_general = false;
            bool has_patriot = false;
            bool has_spy     = false;
            const u32 ecount = (snap.entity_count <= MAX_ENTITIES) ? snap.entity_count : MAX_ENTITIES;
            for (u32 i = 0u; i < ecount; ++i) {
                if (!selection_.contains(snap.entity_handles[i])) continue;
                const u32 a = snap.entities[i].model();
                if (a == ARCHETYPE_GENERAL) has_general = true;
                else if (a == ARCHETYPE_PATRIOT) has_patriot = true;
                else if (a == ARCHETYPE_SPY) has_spy = true;
            }

            // 6 Combat Stances + Formation Cycle + Guard VIP + Attack-Move
            set_slot(0, "AGGRESSIVE", "Shift+E", CommandCardAction::StanceAggressive, true, false);
            set_slot(1, "DEFENSIVE",  "Shift+G", CommandCardAction::StanceDefensive,  true, false);
            set_slot(2, "HOLD GRND",  "Shift+H", CommandCardAction::StanceHoldGround, true, false);
            set_slot(3, "HOLD FIRE",  "Shift+F", CommandCardAction::StanceHoldFire,   true, false);
            set_slot(4, "RAID",       "Shift+R", CommandCardAction::StanceRaid,       true, false);
            set_slot(5, "RAZE",       "Shift+Z", CommandCardAction::StanceRaze,       true, false);
            set_slot(6, "FORMATION",  "Shift+V", CommandCardAction::CycleFormation,   true, false);
            set_slot(7, "GUARD VIP",  "R",       CommandCardAction::GuardVip,         true, false);
            set_slot(8, "ATK MOVE",   "A",       CommandCardAction::AttackMoveMode,   true, attack_move_mode_);

            if (has_spy && !has_general && !has_patriot) {
                set_slot(9,  "BRIBE",    "F7", CommandCardAction::SpyBribe,     true, false);
                set_slot(10, "INFORMER", "F8", CommandCardAction::SpyInformer,  true, false);
                set_slot(11, "SABOTAGE", "E",  CommandCardAction::SpySabotage,  true, false);
            } else if (has_general || has_patriot) {
                set_slot(9,  "MARCH",    "E",  CommandCardAction::GeneralForcedMarch, true, false);
                set_slot(10, "ENTRENCH", "F7", CommandCardAction::GeneralEntrench,    true, false);
                set_slot(11, "AMBUSH",   "F8", CommandCardAction::GeneralAmbush,      true, false);
            } else {
                set_slot(9,  "STOP",     "S",  CommandCardAction::StopUnits,  true, false);
                set_slot(10, "DECOY",    "",   CommandCardAction::GeneralDecoy, false, false);
                set_slot(11, "GARRISON", "Z",  CommandCardAction::Ungarrison, true, false);
            }
            break;
        }

        case SelectionContext::OtherBuilding: {
            BuildingType sel_bt = BuildingType::Count;
            const u32 bc = (snap.building_count <= BRIDGE_MAX_BUILDINGS) ? snap.building_count : BRIDGE_MAX_BUILDINGS;
            for (u32 b = 0u; b < bc; ++b) {
                if (snap.buildings[b].player_id == pid && selection_.contains(snap.buildings[b].mirror_handle)) {
                    sel_bt = static_cast<BuildingType>(snap.buildings[b].type_id);
                    break;
                }
            }
            if (sel_bt == BuildingType::MissileSilo) {
                set_slot(0, "NUKE",   "N", CommandCardAction::LaunchNuke,    age >= 6u && snap.armageddon_clock > 0u, nuke_mode_);
                set_slot(1, "RALLY",  "Y", CommandCardAction::SetRallyPoint, true, rally_mode_);
            } else if (sel_bt == BuildingType::Senate) {
                set_slot(0, "GOVRNMT", "F4", CommandCardAction::OpenSenateModal, true, false);
                set_slot(1, "RALLY",   "Y",  CommandCardAction::SetRallyPoint,   true, rally_mode_);
            } else if (sel_bt == BuildingType::University) {
                set_slot(0, "SCHOLAR", "S",   CommandCardAction::TrainScholar, can_train_arch(ARCHETYPE_SCHOLAR), false);
                set_slot(1, "TECHS",   "Tab", CommandCardAction::OpenTechTree, true, false);
                set_slot(2, "AGE UP",  "G",   CommandCardAction::AdvanceAge,   can_age, false);
            } else if (sel_bt == BuildingType::Fort) {
                set_slot(0, "GENERAL",    "R", CommandCardAction::TrainGeneral,  can_train_arch(ARCHETYPE_GENERAL), false);
                set_slot(1, "UNGARRISON", "U", CommandCardAction::Ungarrison,    true, false);
                set_slot(2, "RALLY",      "Y", CommandCardAction::SetRallyPoint, true, rally_mode_);
            } else {
                set_slot(0, "IDLE CIT", ".",   CommandCardAction::SelectIdleCitizen, snap.player_idle_citizens[pid] > 0u, false);
                set_slot(1, "CAPITAL",  "Hm",  CommandCardAction::SelectCapital,     true, false);
                set_slot(2, "AGE UP",   "G",   CommandCardAction::AdvanceAge,        can_age, false);
                set_slot(3, "TECHS",    "Tab", CommandCardAction::OpenTechTree,      true, false);
            }
            break;
        }

        case SelectionContext::None:
            // Helpful quick-select / macro fallback so the card is never dead
            set_slot(0,  "IDLE CIT",  ".",   CommandCardAction::SelectIdleCitizen, snap.player_idle_citizens[pid] > 0u, false);
            set_slot(1,  "CAPITAL",   "Hm",  CommandCardAction::SelectCapital,     true, false);
            set_slot(2,  "CITY",      "C",   CommandCardAction::BuildCity,         can_build(BuildingType::CityCenter), build_mode_ && pending_build_ == BuildingType::CityCenter);
            set_slot(3,  "FARM",      "F",   CommandCardAction::BuildFarm,         can_build(BuildingType::Farm),       build_mode_ && pending_build_ == BuildingType::Farm);
            set_slot(4,  "BARRACKS",  "B",   CommandCardAction::BuildBarracks,     can_build(BuildingType::Barracks),   build_mode_ && pending_build_ == BuildingType::Barracks);
            set_slot(5,  "MARKET",    "P",   CommandCardAction::BuildMarket,       can_build(BuildingType::Market),     build_mode_ && pending_build_ == BuildingType::Market);
            set_slot(6,  "UNIV",      "U",   CommandCardAction::BuildUniversity,   can_build(BuildingType::University), build_mode_ && pending_build_ == BuildingType::University);
            set_slot(7,  "AGE UP",    "G",   CommandCardAction::AdvanceAge,        can_age, false);
            set_slot(8,  "CITIZEN",   "K",   CommandCardAction::TrainCitizen,      can_train_arch(ARCHETYPE_CITIZEN),   false);
            set_slot(9,  "INFANTRY",  "T",   CommandCardAction::TrainInfantry,     can_train_arch(ARCHETYPE_INFANTRY),  false);
            set_slot(10, "TECHS",     "Tab", CommandCardAction::OpenTechTree,      true, false);
            set_slot(11, "DIPLOMACY", "F2",  CommandCardAction::OpenDiplomacy,     true, false);
            break;
    }
}

void RtsHudController::build_command_tooltip(
    const RenderSnapshot& snap,
    u8 local_player_id,
    CommandCardAction action,
    CommandCardTooltip& out_tooltip) const noexcept
{
    out_tooltip = CommandCardTooltip{};
    const u8 pid    = (local_player_id < MAX_PLAYERS) ? local_player_id : 0u;
    const i64* res  = snap.player_resources[pid];
    const u8 age    = snap.player_age[pid];
    const u64 tmask = snap.player_tech_mask[pid];
    const bool pop_ok = (snap.player_pop_used[pid] < snap.player_pop_cap[pid]);

    // 1. Building placement actions
    const BuildingType bt = building_for_build_action(action);
    if (bt != BuildingType::Count) {
        const BuildingSpec& sp = get_building_spec(bt);
        out_tooltip.min_age = sp.min_age;
        fill_tooltip_costs(out_tooltip, sp.cost);

        switch (bt) {
            case BuildingType::CityCenter:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "CITY CENTER");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "C");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Expands borders, +50 Pop Cap, trains Citizens");
                break;
            case BuildingType::Farm:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "FARM");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Steady Food income (+45/min)");
                break;
            case BuildingType::LumberCamp:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LUMBER CAMP");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "L");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Harvests Timber (+45/min) near forests");
                break;
            case BuildingType::Mine:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "MINE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "M");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Extracts Metal (+40/min) from ore veins");
                break;
            case BuildingType::OilWell:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "OIL WELL");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "O");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Pumps Oil (+45/min) for Armor & Air");
                break;
            case BuildingType::Market:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "MARKET");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "K");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "+50 Wealth/min, Trade Caravans & Commodity Exchange");
                break;
            case BuildingType::University:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "UNIVERSITY");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "U");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Generates Knowledge (+45/min) for Age & Techs");
                break;
            case BuildingType::Senate:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SENATE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "S");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Unlocks 6 Governments [F4] & Patriot Hero");
                break;
            case BuildingType::Dock:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "DOCK");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "D");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Coastal harbor: Warships, Transports & Submarines");
                break;
            case BuildingType::Wonder:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "NATIONAL WONDER");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "W");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Empire-wide bonus & Wonder Victory countdown");
                break;
            case BuildingType::Barracks:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "BARRACKS");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "B");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Trains Infantry, Scouts, Generals & Spies");
                break;
            case BuildingType::ArmorFactory:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "ARMOR FACTORY");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "A");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Builds MBTs, Light Armor, Artillery, Supply & SHORAD");
                break;
            case BuildingType::Airbase:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "AIRBASE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "I");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Launches Fighters, Bombers, Helos, UCAVs & FPVs");
                break;
            case BuildingType::Fort:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "FORT / TOWER");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "T");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Border stronghold, garrison fire & General training");
                break;
            case BuildingType::MissileSilo:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "MISSILE SILO");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "X");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Arms strategic nuclear ICBMs (-1 Armageddon Clock)");
                break;
            case BuildingType::Granary:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "GRANARY");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "N");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Boosts city Farm Food output by +20% (stacks up to 3)");
                break;
            case BuildingType::LumberMill:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LUMBER MILL");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "J");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Boosts city Timber output by +20% & reinforces structures");
                break;
            case BuildingType::Smelter:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SMELTER");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Boosts city Metal output by +20% (requires Age II)");
                break;
            case BuildingType::Temple:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "TEMPLE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "P");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Pushes borders (+24m) & adds Taxation Wealth from territory %");
                break;
            case BuildingType::Refinery:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "REFINERY");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Y");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Boosts empire-wide Oil output by +33% (requires Age VI)");
                break;
            case BuildingType::Count:
                break;
        }

        if (age < sp.min_age) {
            out_tooltip.enabled = false;
            std::snprintf(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason),
                          "REQUIRES AGE %s", age_roman(sp.min_age));
        } else if (!check_bundle_afford(res, sp.cost, out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason))) {
            out_tooltip.enabled = false;
        } else {
            out_tooltip.enabled = true;
        }
        return;
    }

    // 2. Unit training actions
    const u16 arch = archetype_for_train_action(action, age);
    if (arch != 0xFFFFu) {
        const UnitTrainSpec& us = get_unit_train_spec(arch);
        out_tooltip.min_age = us.min_age;
        fill_tooltip_costs(out_tooltip, us.cost);

        switch (action) {
            case CommandCardAction::TrainCitizen:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "CITIZEN");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "K");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Gathers resources & constructs buildings 3x faster");
                break;
            case CommandCardAction::TrainInfantry:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "HEAVY INFANTRY");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Q");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Counters Cavalry/Armor; captures weakened Cities");
                break;
            case CommandCardAction::TrainLightInf: {
                const NationUniqueUnitSpec& uus = get_nation_unique_unit_spec(snap.player_nation[pid]);
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), uus.name);
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "W");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), uus.perk_label);
                break;
            }
            case CommandCardAction::TrainScout:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SCOUT");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "High speed & LOS; detects stealth & claims Ruins");
                break;
            case CommandCardAction::TrainGeneral:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "GENERAL");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "R");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "38m command aura; Forced March, Entrench & Ambush");
                break;
            case CommandCardAction::TrainSpy:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SPY");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "T");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Stealth agent; Bribe, Informer & Sabotage");
                break;
            case CommandCardAction::TrainCavalry:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), (age >= 5u) ? "MAIN BATTLE TANK" : "CAVALRY / ARMOR");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Q");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Crushes Light Infantry & Siege; weak vs Heavy Inf");
                break;
            case CommandCardAction::TrainLightArmor:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LIGHT ARMOR / RECON");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "W");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Fast flanker & raider against economy & ranged");
                break;
            case CommandCardAction::TrainArtillery:
            case CommandCardAction::TrainMbt:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "ARTILLERY / HEAVY SIEGE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Heavy siege firepower vs Buildings & Forts (2.5x)");
                break;
            case CommandCardAction::TrainSupplyWagon:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SUPPLY WAGON");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "R");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "48m anti-attrition shield & field healing (+4 HP/s)");
                break;
            case CommandCardAction::TrainShorad:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LASER SHORAD / AA");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "T");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Counters Air & jams FPV swarms within 100m");
                break;
            case CommandCardAction::TrainFishingBoat:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "FISHING BOAT");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Q");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Naval coastal vessel; gathers Food on sea shoals");
                break;
            case CommandCardAction::TrainTransport:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "NAVAL TRANSPORT");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "W");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Ferries ground forces across bays & oceans");
                break;
            case CommandCardAction::TrainWarship:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), (age >= 7u) ? "SUPERCARRIER" : "WARSHIP / FRIGATE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint),
                         (age >= 7u) ? "Mobile airbase: auto-launches up to 2 Fighters every 15s"
                                     : "Surface combatant; counters Transports & coastal targets");
                break;
            case CommandCardAction::TrainSubmarine:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SUBMARINE");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "R");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Stealth hunter; 2.0x torpedo damage vs Warships");
                break;
            case CommandCardAction::TrainFighter:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STEALTH FIGHTER");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Q");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Air-superiority interceptor; counters Bombers & UCAVs");
                break;
            case CommandCardAction::TrainBomber:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STRATEGIC BOMBER");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "W");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Heavy air strike vs Buildings & Fortifications");
                break;
            case CommandCardAction::TrainHelo:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "ATTACK HELO");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Low-altitude anti-armor gunship; weak vs SHORAD");
                break;
            case CommandCardAction::TrainUcav:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STRIKE UCAV");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "R");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Unmanned precision strike drone");
                break;
            case CommandCardAction::TrainFpvSwarm:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "FPV DRONE SWARM");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "T");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Cheap top-attack loitering swarm; countered by EW");
                break;
            case CommandCardAction::TrainCaravan:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "TRADE CARAVAN");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Q");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Generates continuous Wealth between friendly Cities");
                break;
            case CommandCardAction::TrainMerchant:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "MERCHANT");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "W");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Claims Rare Resources for empire-wide buffs");
                break;
            case CommandCardAction::TrainScholar:
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "UNIVERSITY SCHOLAR");
                copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "S");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Garrisons in University (+10 Knowledge/min, max 7)");
                break;
            default:
                break;
        }

        if (age < us.min_age) {
            out_tooltip.enabled = false;
            std::snprintf(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason),
                          "REQUIRES AGE %s", age_roman(us.min_age));
        } else if ((tmask & us.required_tech_mask) != us.required_tech_mask) {
            out_tooltip.enabled = false;
            copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "REQUIRES SCIENCE IV");
        } else if (!pop_ok) {
            out_tooltip.enabled = false;
            copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "POPULATION CAP REACHED");
        } else if (!check_bundle_afford(res, us.cost, out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason))) {
            out_tooltip.enabled = false;
        } else {
            out_tooltip.enabled = true;
        }
        return;
    }

    // 3. Special / Modal / Market / Stance / Hero ability actions
    switch (action) {
        case CommandCardAction::AdvanceAge:
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "G");
            if (age + 1u < NUM_AGES) {
                const AgeSpec& next_a = get_age_spec(static_cast<u8>(age + 1u));
                std::snprintf(out_tooltip.title, sizeof(out_tooltip.title), "ADVANCE TO %s", next_a.name);
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Upgrades units & buildings, expands Pop & Borders");
                out_tooltip.min_age = age;
                fill_tooltip_costs(out_tooltip, next_a.advance_cost);
                out_tooltip.enabled = check_bundle_afford(res, next_a.advance_cost,
                                                          out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason));
            } else {
                copy_str(out_tooltip.title, sizeof(out_tooltip.title), "INFORMATION AGE");
                copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Maximum historical age reached");
                copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "MAX AGE REACHED");
                out_tooltip.enabled = false;
            }
            break;

        case CommandCardAction::ToggleCitizenPage:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title),
                     (citizen_build_page_ == 0u) ? "MILITARY BUILDINGS" : "ECONOMY BUILDINGS");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Tab");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Switch Citizen construction page");
            out_tooltip.enabled = true;
            break;

        case CommandCardAction::RepairBuilding:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "REPAIR BUILDING");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "R");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Send selected Citizens to repair nearest damaged structure");
            out_tooltip.enabled = true;
            break;

        case CommandCardAction::TownAlarm:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "TOWN ALARM BELL");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+B");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Garrison nearby Citizens into Cities for defensive fire");
            out_tooltip.enabled = true;
            break;

        case CommandCardAction::UpgradeCity:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "UPGRADE CITY (CIVIC)");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "V");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Researches next Civic tier to expand City borders");
            {
                static constexpr u8 K_CIVIC[4] = { TechBit::Civic1, TechBit::Civic2, TechBit::Civic3, TechBit::Civic4 };
                bool found = false;
                for (u8 cid : K_CIVIC) {
                    if ((tmask & (1ull << cid)) == 0ull) {
                        found = true;
                        const TechSpec& ts = get_tech_spec(cid);
                        out_tooltip.min_age = ts.min_age;
                        fill_tooltip_costs(out_tooltip, ts.cost);
                        if (age < ts.min_age) {
                            std::snprintf(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason),
                                          "REQUIRES AGE %s", age_roman(ts.min_age));
                        } else {
                            out_tooltip.enabled = check_bundle_afford(res, ts.cost,
                                                                      out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason));
                        }
                        break;
                    }
                }
                if (!found) {
                    copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "ALL CIVIC TIERS RESEARCHED");
                }
            }
            break;

        case CommandCardAction::SetRallyPoint:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SET RALLY POINT");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Y");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Click map to direct newly trained units");
            out_tooltip.enabled = true;
            break;

        case CommandCardAction::Ungarrison:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "UNGARRISON ALL");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "U");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Deploy all units garrisoned inside this structure");
            out_tooltip.enabled = true;
            break;

        case CommandCardAction::MarketBuyFood:
        case CommandCardAction::MarketBuyTimber:
        case CommandCardAction::MarketBuyMetal:
        case CommandCardAction::MarketBuyOil: {
            const u32 comm = (action == CommandCardAction::MarketBuyFood) ? 0u
                           : (action == CommandCardAction::MarketBuyTimber ? 1u
                           : (action == CommandCardAction::MarketBuyMetal ? 2u : 3u));
            const i32 price = snap.player_market_price[pid][comm];
            std::snprintf(out_tooltip.title, sizeof(out_tooltip.title), "BUY 100 %s", resource_upper_name(comm));
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Purchase 100 units at live Market Wealth price");
            out_tooltip.cost[static_cast<u32>(ResourceType::Wealth)] = price;
            out_tooltip.has_cost = true;
            out_tooltip.min_age = (comm == 3u) ? 5u : 0u;
            if (comm == 3u && age < 5u) {
                copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "REQUIRES AGE VI");
            } else if (res[static_cast<u32>(ResourceType::Wealth)] < price) {
                std::snprintf(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason),
                              "NEED %lld WEALTH", static_cast<long long>(price - res[static_cast<u32>(ResourceType::Wealth)]));
            } else {
                out_tooltip.enabled = true;
            }
            break;
        }

        case CommandCardAction::MarketSellFood:
        case CommandCardAction::MarketSellTimber:
        case CommandCardAction::MarketSellMetal:
        case CommandCardAction::MarketSellOil: {
            const u32 comm = (action == CommandCardAction::MarketSellFood) ? 0u
                           : (action == CommandCardAction::MarketSellTimber ? 1u
                           : (action == CommandCardAction::MarketSellMetal ? 2u : 3u));
            const i32 sell_wl = (snap.player_market_price[pid][comm] * 80) / 100;
            std::snprintf(out_tooltip.title, sizeof(out_tooltip.title), "SELL 100 %s (+%d WL)", resource_upper_name(comm), sell_wl);
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Liquidate 100 units for immediate Wealth");
            out_tooltip.cost[comm] = MARKET_LOT_UNITS;
            out_tooltip.has_cost = true;
            out_tooltip.min_age = (comm == 3u) ? 5u : 0u;
            if (comm == 3u && age < 5u) {
                copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "REQUIRES AGE VI");
            } else if (res[comm] < MARKET_LOT_UNITS) {
                std::snprintf(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason),
                              "NEED %lld %s", static_cast<long long>(MARKET_LOT_UNITS - res[comm]), resource_upper_name(comm));
            } else {
                out_tooltip.enabled = true;
            }
            break;
        }

        case CommandCardAction::StanceAggressive:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STANCE: AGGRESSIVE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+E");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Pursue and engage all nearby hostiles freely");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::StanceDefensive:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STANCE: DEFENSIVE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+G");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Engage in range with short leash pursuit");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::StanceHoldGround:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STANCE: HOLD GROUND");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+H");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Never chase; hold position and fire in range");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::StanceHoldFire:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STANCE: HOLD FIRE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+F");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Suppress auto-fire for stealth ambushes");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::StanceRaid:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STANCE: RAID");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+R");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Prioritize enemy Citizens, Caravans & Supply Wagons");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::StanceRaze:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STANCE: RAZE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+Z");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Prioritize enemy Cities and Structures");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::CycleFormation:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "CYCLE FORMATION");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Shift+V");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Cycle Line / Wedge / Box / Column for RMB-drag");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::GuardVip:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "GUARD VIP");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "R");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Escort General, Patriot, Caravan or Supply Wagon");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::AttackMoveMode:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "ATTACK-MOVE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "A");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Advance to target engaging all enemies along the way");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::GeneralForcedMarch:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "FORCED MARCH");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "40 Craft: +35% army movement speed for 8 seconds");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::GeneralEntrench:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "ENTRENCH");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F7");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "35 Craft: Fortify nearby infantry (-30% damage taken)");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::GeneralAmbush:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "AMBUSH");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F8");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "45 Craft: Cloak nearby friendly units in stealth");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::GeneralDecoy:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "DECOY SQUAD");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "50 Craft: Deploy 2 decoy units to draw enemy fire");
            out_tooltip.enabled = false;
            copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "REQUIRES SELECTED GENERAL");
            break;
        case CommandCardAction::SpyToggleCloak:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STEALTH CLOAK");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Toggle Spy stealth invisibility");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::SpyBribe:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SPY BRIBE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F7");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "60 Craft: Convert nearby enemy unit to your side");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::SpyInformer:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SPY INFORMER");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F8");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Reveal enemy vision around target");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::SpySabotage:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SPY SABOTAGE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "45 Craft: Heavily damage enemy structure or vehicle");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::LaunchNuke:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LAUNCH NUCLEAR ICBM");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "N");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Devastating blast (-1 Armageddon Clock)");
            out_tooltip.min_age = 6u;
            if (age < 6u) {
                copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "REQUIRES AGE VII");
            } else if (snap.armageddon_clock == 0u) {
                copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "ARMAGEDDON EXHAUSTED");
            } else {
                out_tooltip.enabled = true;
            }
            break;
        case CommandCardAction::StopUnits:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "STOP");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "S");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Halt all current orders");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::SelectIdleCitizen:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SELECT IDLE CITIZEN");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), ".");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Cycle & focus next idle Citizen");
            out_tooltip.enabled = (snap.player_idle_citizens[pid] > 0u);
            if (!out_tooltip.enabled) {
                copy_str(out_tooltip.disabled_reason, sizeof(out_tooltip.disabled_reason), "NO IDLE CITIZENS");
            }
            break;
        case CommandCardAction::SelectCapital:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SELECT CAPITAL");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Home");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Select and center camera on your Capital City");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::OpenTechTree:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LIBRARY TECH TREE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Tab");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Research Civic, Military, Commerce, Science & Future Techs");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::OpenDiplomacy:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "DIPLOMACY & SCORE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F2");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Manage Alliances, Peace, War & Send Tribute");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::OpenSenateModal:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SENATE GOVERNMENTS");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F4");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Choose Government pair & deploy Patriot Hero");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::OpenWondersModal:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "NATIONAL WONDERS");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "F6");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Browse & build 14 unique Wonders (8 WP wins)");
            out_tooltip.enabled = true;
            break;
        case CommandCardAction::BuildGranary:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "GRANARY");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "N");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "+20% Food gather rate & +20% Farm output near city");
            break;
        case CommandCardAction::BuildLumberMill:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "LUMBER MILL");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "J");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "+20% Timber gather rate & +15% building durability");
            break;
        case CommandCardAction::BuildSmelter:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "SMELTER");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "E");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "+20% Metal gather rate & military logistics boost");
            break;
        case CommandCardAction::BuildTemple:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "TEMPLE");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "P");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "+12 m border push + Taxation Wealth from territory");
            break;
        case CommandCardAction::BuildRefinery:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "REFINERY");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "Y");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Empire-wide +33% Oil gather rate (Age VI+)");
            break;
        case CommandCardAction::TrainScholar:
            copy_str(out_tooltip.title, sizeof(out_tooltip.title), "UNIVERSITY SCHOLAR");
            copy_str(out_tooltip.hotkey, sizeof(out_tooltip.hotkey), "S");
            copy_str(out_tooltip.hint, sizeof(out_tooltip.hint), "Garrisons in University (+10 Knowledge/min, max 7)");
            break;
        default:
            break;
    }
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
        "DOMINION 2026 | %s | %s %s | F:%lld T:%lld M:%lld O:%lld W:%lld K:%lld | Pop %u/%u | Sel %u | NukeClk %u",
        age_name,
        weather_display_name(snap.weather_type),
        day_phase_label(snap.day_phase),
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
