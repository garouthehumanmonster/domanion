#pragma once

#include "bridge/bridge_types.hpp"
#include "bridge/sim_bridge.hpp"
#include "sim/buildings_tech.hpp"
#include "sim/sim_world.hpp"
#include <cstddef>

namespace ron::bridge {

inline constexpr u32 SFX_MAX_VOICES = 64u;
inline constexpr u32 HUD_COMMAND_CARD_SLOTS = 12u;
inline constexpr u32 HUD_CONTROL_GROUPS = 10u; // indices 1..9 used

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
// Phase B: 3x4 Context Command Card Descriptors
// -------------------------------------------------------------------------
enum class CommandCardAction : u8 {
    None            = 0,
    BuildFarm       = 1,
    BuildLumber     = 2,
    BuildMine       = 3,
    BuildCity       = 4,
    BuildBarracks   = 5,
    BuildUniversity = 6,
    BuildSilo       = 7,
    AdvanceAge      = 8,
    TrainInfantry   = 9,
    TrainMbt        = 10,
    LaunchNuke      = 11,
    StopUnits       = 12,
    TrainCitizen    = 13,
};

struct CommandCardSlot {
    const char*       label{""};
    const char*       hotkey{""};
    CommandCardAction action{CommandCardAction::None};
    bool              enabled{false};
    bool              active{false};
};

// -------------------------------------------------------------------------
// Gate 25 + Phase B: RTS HUD & Input Controller (Consumes RenderSnapshot -> Emits SimCommands)
// -------------------------------------------------------------------------
class RtsHudController {
public:
    RtsHudController() noexcept = default;

    SelectionSet& selection() noexcept { return selection_; }
    const SelectionSet& selection() const noexcept { return selection_; }

    // Single-click world-XZ unit picking (selects nearest friendly entity within max_radius_m).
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

    // Control groups (Ctrl+1..9 assign, 1..9 recall, double-tap centroid camera jump)
    void assign_control_group(u32 group_idx) noexcept;
    u32  recall_control_group(u32 group_idx, const RenderSnapshot& snap) noexcept;
    bool control_group_centroid(u32 group_idx, const RenderSnapshot& snap, float& out_x, float& out_z) const noexcept;

    // Build & Nuke targeting placement modes
    void start_build_mode(BuildingType type) noexcept {
        pending_build_ = type;
        build_mode_    = true;
        nuke_mode_     = false;
    }
    void cancel_build_mode() noexcept { build_mode_ = false; }
    bool has_pending_build() const noexcept { return build_mode_; }
    BuildingType pending_build() const noexcept { return pending_build_; }

    void start_nuke_mode() noexcept {
        nuke_mode_  = true;
        build_mode_ = false;
    }
    void cancel_nuke_mode() noexcept { nuke_mode_ = false; }
    bool is_nuke_mode() const noexcept { return nuke_mode_; }
    void cancel_all_modes() noexcept { build_mode_ = false; nuke_mode_ = false; }

    // Right-click order: AttackTarget if an enemy is near (world_x, world_z), else Move / AttackMove.
    u32 issue_right_click_order(
        SimWorld& world,
        const RenderSnapshot& snap,
        float world_x,
        float world_z,
        u8 local_player_id,
        bool attack_move = false) noexcept;

    u32 issue_stop_order(SimWorld& world, u8 local_player_id) noexcept;
    u32 issue_toggle_garrison(SimWorld& world, u8 local_player_id) noexcept;
    u32 issue_set_stance(SimWorld& world, u8 local_player_id, StanceType stance) noexcept;
    u32 issue_guard_vip(SimWorld& world, u8 local_player_id) noexcept;
    Result<void> issue_forced_march(SimWorld& world, u8 local_player_id) noexcept;
    Result<void> issue_market_trade(SimWorld& world, u8 local_player_id, ResourceType commodity, bool is_buy) noexcept;

    // RoN 2026 v5 Controls: Formation Drag, Subgroup Tab Cycling, Double-Click Same-Type, Idle Citizen
    static void compute_formation_slot(
        u32 idx, u32 total,
        float cx, float cz,
        float dir_x, float dir_z,
        float spacing_m,
        FormationType fmt,
        float& out_x, float& out_z) noexcept;

    u32 issue_formation_move(
        SimWorld& world,
        float start_x, float start_z,
        float end_x, float end_z,
        FormationType fmt,
        u8 local_player_id,
        bool attack_move = false) noexcept;

    u16 cycle_subgroup(const RenderSnapshot& snap) noexcept;
    u16 active_subgroup_archetype() const noexcept { return active_subgroup_arch_; }

    u32 select_same_type_in_radius(
        const RenderSnapshot& snap,
        float cx, float cz,
        float radius_m,
        u8 local_player_id,
        u16 archetype_id) noexcept;

    bool find_next_idle_citizen(
        const SimWorld& world,
        u8 local_player_id,
        float& out_x, float& out_z) noexcept;

    Result<void> issue_town_alarm(SimWorld& world, u8 local_player_id, u8 mode = 2u) noexcept;
    Result<void> issue_choose_government(SimWorld& world, u8 local_player_id, GovernmentType gov) noexcept;
    Result<void> issue_diplomacy_set(SimWorld& world, u8 local_player_id, u8 target_pid, DiplomacyStatus status) noexcept;
    Result<void> issue_send_tribute(SimWorld& world, u8 local_player_id, u8 target_pid, ResourceType res) noexcept;
    Result<void> issue_general_ability(SimWorld& world, u8 local_player_id, u8 ability_id) noexcept;
    Result<void> issue_spy_ability(SimWorld& world, u8 local_player_id, u8 ability_id, EntityHandle target) noexcept;
    u32          issue_air_order(SimWorld& world, u8 local_player_id, u8 sub_order, float world_x, float world_z) noexcept;

    // Hotkey command helpers
    Result<void> issue_build(SimWorld& world, u8 player_id, BuildingType type, float world_x, float world_z) noexcept;
    Result<void> issue_train(SimWorld& world, u8 player_id, u16 unit_archetype_id) noexcept;
    Result<void> issue_advance_age(SimWorld& world, u8 player_id) noexcept;
    Result<void> issue_research_tech(SimWorld& world, u8 player_id, u8 tech_id) noexcept;
    Result<void> issue_launch_nuke(SimWorld& world, u8 player_id, float world_x, float world_z) noexcept;

    // Build 3x4 context command card descriptors with live resource/age affordability
    void build_command_card(
        const RenderSnapshot& snap,
        u8 local_player_id,
        CommandCardSlot out_slots[HUD_COMMAND_CARD_SLOTS]) const noexcept;

    // Format compact HUD status line for window title / overlay bar
    void format_hud_status(
        const RenderSnapshot& snap,
        u8 local_player_id,
        char* out_buf,
        usize buf_size) const noexcept;

private:
    SelectionSet selection_{};
    SelectionSet control_groups_[HUD_CONTROL_GROUPS]{};
    BuildingType pending_build_{BuildingType::Barracks};
    bool         build_mode_{false};
    bool         nuke_mode_{false};
    u16          active_subgroup_arch_{0xFFFFu};
    u32          idle_citizen_cursor_{0u};
};

} // namespace ron::bridge
