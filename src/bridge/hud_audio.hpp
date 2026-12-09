#pragma once

#include "bridge/bridge_types.hpp"
#include "bridge/sim_bridge.hpp"
#include "sim/buildings_tech.hpp"
#include "sim/sim_world.hpp"
#include <cstddef>

namespace ron::bridge {

inline constexpr u32 SFX_MAX_VOICES = 64u;

// -------------------------------------------------------------------------
// Gate 25: 64-Voice Procedural Software SFX Mixer (Consumes SimEventRing)
// Zero heap allocations, zero external audio assets required.
// -------------------------------------------------------------------------
struct SfxVoice {
    u8    active{0u};
    u8    kind{0u};       // SimEventType
    float phase{0.0f};
    float freq_hz{220.0f};
    float decay{0.999f};
    float gain_l{0.0f};
    float gain_r{0.0f};
    u32   samples_left{0u};
    u32   rng_state{1u};
};

class SfxMixer64 {
public:
    SfxMixer64() noexcept { reset(); }

    void reset() noexcept;

    // Consume events from a RenderSnapshot and trigger up to 64 concurrent voices.
    // Returns number of voices triggered.
    u32 consume_events(const SimEventRing& ring, float listener_x, float listener_z) noexcept;

    // Mix `frame_count` stereo f32 frames (interleaved L, R) at `sample_rate_hz`.
    void mix_stereo_f32(float* out_interleaved_lr, u32 frame_count, u32 sample_rate_hz = 48000u) noexcept;

    u32 active_voice_count() const noexcept;

private:
    SfxVoice voices_[SFX_MAX_VOICES]{};
    u32      next_steal_{0u};
};

// -------------------------------------------------------------------------
// Gate 25: RTS HUD & Input Controller (Consumes RenderSnapshot -> Emits SimCommands)
// -------------------------------------------------------------------------
class RtsHudController {
public:
    RtsHudController() noexcept = default;

    SelectionSet& selection() noexcept { return selection_; }
    const SelectionSet& selection() const noexcept { return selection_; }

    // Single-click world-XZ unit picking (selects nearest friendly entity within max_radius_m).
    // Returns true if an entity was selected.
    bool select_at_world(
        const RenderSnapshot& snap,
        float world_x,
        float world_z,
        float max_radius_m,
        u8 local_player_id,
        bool additive = false) noexcept;

    // Drag-box world-XZ selection (selects all friendly entities inside [min, max]).
    u32 box_select(
        const RenderSnapshot& snap,
        float min_x, float min_z,
        float max_x, float max_z,
        u8 local_player_id) noexcept;

    // Right-click order: AttackTarget if an enemy is near (world_x, world_z), else Move / AttackMove.
    // Returns number of SimCommands submitted.
    u32 issue_right_click_order(
        SimWorld& world,
        const RenderSnapshot& snap,
        float world_x,
        float world_z,
        u8 local_player_id,
        bool attack_move = false) noexcept;

    // Hotkey command helpers
    Result<void> issue_build(SimWorld& world, u8 player_id, BuildingType type, float world_x, float world_z) noexcept;
    Result<void> issue_train(SimWorld& world, u8 player_id, u16 unit_archetype_id) noexcept;
    Result<void> issue_advance_age(SimWorld& world, u8 player_id) noexcept;
    Result<void> issue_launch_nuke(SimWorld& world, u8 player_id, float world_x, float world_z) noexcept;

    // Format compact HUD status line for window title / overlay bar
    void format_hud_status(
        const RenderSnapshot& snap,
        u8 local_player_id,
        char* out_buf,
        usize buf_size) const noexcept;

private:
    SelectionSet selection_{};
};

} // namespace ron::bridge
