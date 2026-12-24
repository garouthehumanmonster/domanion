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

    // 2026 Era-Adaptive Ambient Music & Master/SFX/Music Volume Controls (zero-heap)
    void set_volumes(float master, float sfx, float music) noexcept {
        master_vol_ = (master < 0.0f) ? 0.0f : (master > 1.0f ? 1.0f : master);
        sfx_vol_    = (sfx    < 0.0f) ? 0.0f : (sfx    > 1.0f ? 1.0f : sfx);
        music_vol_  = (music  < 0.0f) ? 0.0f : (music  > 1.0f ? 1.0f : music);
    }
    void set_music_enabled(bool enabled) noexcept { music_enabled_ = enabled; }
    void set_music_age(u8 age) noexcept { music_age_ = (age < 8u) ? age : 7u; }
    float master_volume() const noexcept { return master_vol_; }
    float sfx_volume() const noexcept { return sfx_vol_; }
    float music_volume() const noexcept { return music_vol_; }

private:
    SfxVoice voices_[SFX_MAX_VOICES]{};
    u32      next_steal_{0u};
    float    master_vol_{1.0f};
    float    sfx_vol_{1.0f};
    float    music_vol_{0.55f};
    bool     music_enabled_{false};
    u8       music_age_{0u};
    u64      music_sample_idx_{0u};
    u32      last_kind_tick_[16]{};
    u8       last_variant_[16]{};
};

// -------------------------------------------------------------------------
// Sprint 2: Selection Context & 3x4 Context-Sensitive Command Card
// -------------------------------------------------------------------------
enum class SelectionContext : u8 {
    None          = 0,
    Citizen       = 1,
    CityCenter    = 2,
    Barracks      = 3,
    ArmorFactory  = 4,
    Dock          = 5,
    Airbase       = 6,
    Market        = 7,
    MilitaryUnit  = 8,
    OtherBuilding = 9,
};

enum class CommandCardAction : u8 {
    None                 = 0,
    // Buildings (Economy / Civic + Military)
    BuildFarm            = 1,
    BuildLumber          = 2,
    BuildMine            = 3,
    BuildCity            = 4,
    BuildBarracks        = 5,
    BuildUniversity      = 6,
    BuildSilo            = 7,
    AdvanceAge           = 8,
    TrainInfantry        = 9,
    TrainMbt             = 10,
    LaunchNuke           = 11,
    StopUnits            = 12,
    TrainCitizen         = 13,
    BuildOilWell         = 14,
    BuildMarket          = 15,
    BuildSenate          = 16,
    BuildDock            = 17,
    BuildWonder          = 18,
    BuildArmorFactory    = 19,
    BuildAirbase         = 20,
    BuildFort            = 21,
    // Citizen page & utility
    ToggleCitizenPage    = 22,
    RepairBuilding       = 23,
    // City Center actions
    TownAlarm            = 24,
    UpgradeCity          = 25,
    SetRallyPoint        = 26,
    Ungarrison           = 27,
    // Barracks units
    TrainLightInf        = 28,
    TrainScout           = 29,
    TrainGeneral         = 30,
    TrainSpy             = 31,
    // Armor Factory / Stable units
    TrainCavalry         = 32,
    TrainLightArmor      = 33,
    TrainArtillery       = 34,
    TrainSupplyWagon     = 35,
    TrainShorad          = 36,
    // Dock units
    TrainFishingBoat     = 37,
    TrainTransport       = 38,
    TrainWarship         = 39,
    TrainSubmarine       = 40,
    // Airbase units
    TrainFighter         = 41,
    TrainBomber          = 42,
    TrainHelo            = 43,
    TrainUcav            = 44,
    TrainFpvSwarm        = 45,
    // Market units & commodity exchange
    TrainCaravan         = 46,
    TrainMerchant        = 47,
    MarketBuyFood        = 48,
    MarketSellFood       = 49,
    MarketBuyTimber      = 50,
    MarketSellTimber     = 51,
    MarketBuyMetal       = 52,
    MarketSellMetal      = 53,
    MarketBuyOil         = 54,
    MarketSellOil        = 55,
    // Military stances, formations, orders, and hero/specialist abilities
    StanceAggressive     = 56,
    StanceDefensive      = 57,
    StanceHoldGround     = 58,
    StanceHoldFire       = 59,
    StanceRaid           = 60,
    StanceRaze           = 61,
    CycleFormation       = 62,
    GuardVip             = 63,
    AttackMoveMode       = 64,
    GeneralForcedMarch   = 65,
    GeneralEntrench      = 66,
    GeneralAmbush        = 67,
    GeneralDecoy         = 68,
    SpyToggleCloak       = 69,
    SpyBribe             = 70,
    SpyInformer          = 71,
    SpySabotage          = 72,
    // No-selection / modal shortcuts
    SelectIdleCitizen    = 73,
    SelectCapital        = 74,
    OpenTechTree         = 75,
    OpenDiplomacy        = 76,
    OpenSenateModal      = 77,
    // Sprint 10/13: City Enhancement Buildings, University Scholar & Wonder Gallery
    BuildGranary         = 78,
    BuildLumberMill      = 79,
    BuildSmelter         = 80,
    BuildTemple          = 81,
    BuildRefinery        = 82,
    TrainScholar         = 83,
    OpenWondersModal     = 84,
};

struct CommandCardSlot {
    const char*       label{""};
    const char*       hotkey{""};
    CommandCardAction action{CommandCardAction::None};
    bool              enabled{false};
    bool              active{false};
    u32               icon_idx{31u};
};

struct CommandCardTooltip {
    char title[64]{};
    char hotkey[16]{};
    char hint[96]{};
    char disabled_reason[64]{};
    i64  cost[NUM_RESOURCES]{}; // Whole units: Food, Timber, Metal, Oil, Wealth, Knowledge
    u8   min_age{0u};           // 0 = Age I .. 7 = Age VIII
    bool has_cost{false};
    bool enabled{false};
};

// -------------------------------------------------------------------------
// Sprint 2: F10 Skirmish Lobby Configuration
// -------------------------------------------------------------------------
struct SkirmishLobbyConfig {
    u64 map_seed{2026001ull};
    u8  map_type{0u};       // 0=Continent, 1=Highlands, 2=Islands, 3=Mediterranean
    u8  player_count{4u};   // 2..4
    u8  ai_difficulty{1u};  // 0=Easy, 1=Moderate, 2=Tough, 3=Tougher
    u8  starting_age{0u};   // 0..7 (Age I..VIII)
    u8  victory_rules{0u};  // 0=Standard(All), 1=ConquestOnly, 2=Wonder/Territory70
    u8  player_nation{0u};  // 0=Romans, 1=Germans, 2=Americans, 3=Japanese
};

// Apply lobby rules (starting age, AI difficulty, victory rules, nations) onto a freshly initialized SimWorld.
void apply_skirmish_lobby_config(SimWorld& world, const SkirmishLobbyConfig& cfg, u32 active_players) noexcept;

// -------------------------------------------------------------------------
// Gate 25 + Sprint 2: RTS HUD & Input Controller (Consumes RenderSnapshot -> Emits SimCommands)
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
    u32  control_group_size(u32 group_idx) const noexcept { return (group_idx < HUD_CONTROL_GROUPS) ? control_groups_[group_idx].count : 0u; }

    // Citizen 2-page command card state (0 = Economy/Civic, 1 = Military)
    u8   citizen_build_page() const noexcept { return citizen_build_page_; }
    void set_citizen_build_page(u8 page) noexcept { citizen_build_page_ = (page & 1u); }
    void toggle_citizen_build_page() noexcept { citizen_build_page_ ^= 1u; }

    // Build, Nuke, Rally, and Attack-Move targeting placement modes
    void start_build_mode(BuildingType type) noexcept {
        pending_build_    = type;
        pending_wonder_   = WonderType::None;
        build_mode_       = true;
        nuke_mode_        = false;
        rally_mode_       = false;
        attack_move_mode_ = false;
    }
    void start_wonder_build_mode(WonderType wt) noexcept {
        pending_build_    = BuildingType::Wonder;
        pending_wonder_   = wt;
        build_mode_       = true;
        nuke_mode_        = false;
        rally_mode_       = false;
        attack_move_mode_ = false;
    }
    void cancel_build_mode() noexcept { build_mode_ = false; pending_wonder_ = WonderType::None; }
    bool has_pending_build() const noexcept { return build_mode_; }
    BuildingType pending_build() const noexcept { return pending_build_; }
    WonderType pending_wonder() const noexcept { return pending_wonder_; }

    void start_nuke_mode() noexcept {
        nuke_mode_        = true;
        build_mode_       = false;
        rally_mode_       = false;
        attack_move_mode_ = false;
    }
    void cancel_nuke_mode() noexcept { nuke_mode_ = false; }
    bool is_nuke_mode() const noexcept { return nuke_mode_; }

    void start_rally_mode() noexcept {
        rally_mode_       = true;
        build_mode_       = false;
        nuke_mode_        = false;
        attack_move_mode_ = false;
    }
    void cancel_rally_mode() noexcept { rally_mode_ = false; }
    bool is_rally_mode() const noexcept { return rally_mode_; }

    void start_attack_move_mode() noexcept {
        attack_move_mode_ = true;
        build_mode_       = false;
        nuke_mode_        = false;
        rally_mode_       = false;
    }
    void cancel_attack_move_mode() noexcept { attack_move_mode_ = false; }
    bool is_attack_move_mode() const noexcept { return attack_move_mode_; }

    void cancel_all_modes() noexcept {
        build_mode_       = false;
        nuke_mode_        = false;
        rally_mode_       = false;
        attack_move_mode_ = false;
    }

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
    u32 issue_ungarrison_selected(SimWorld& world, u8 local_player_id) noexcept;
    u32 issue_set_stance(SimWorld& world, u8 local_player_id, StanceType stance) noexcept;
    u32 issue_guard_vip(SimWorld& world, u8 local_player_id) noexcept;
    u32 issue_repair_nearest(SimWorld& world, u8 local_player_id) noexcept;
    Result<void> issue_forced_march(SimWorld& world, u8 local_player_id) noexcept;
    Result<void> issue_market_trade(SimWorld& world, u8 local_player_id, ResourceType commodity, bool is_buy) noexcept;
    Result<void> issue_set_rally_point(SimWorld& world, u8 local_player_id, float world_x, float world_z) noexcept;
    Result<void> issue_upgrade_city(SimWorld& world, u8 local_player_id) noexcept;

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

    bool select_capital(
        const RenderSnapshot& snap,
        u8 local_player_id,
        float& out_x, float& out_z) noexcept;

    Result<void> issue_town_alarm(SimWorld& world, u8 local_player_id, u8 mode = 2u) noexcept;
    Result<void> issue_choose_government(SimWorld& world, u8 local_player_id, GovernmentType gov) noexcept;
    Result<void> issue_embark_transport(SimWorld& world, u8 local_player_id, EntityHandle transport_h, EntityHandle unit_h) noexcept;
    Result<void> issue_disembark_transport(SimWorld& world, u8 local_player_id, EntityHandle transport_h, Vec2fx beach_xz) noexcept;
    Result<void> issue_diplomacy_set(SimWorld& world, u8 local_player_id, u8 target_pid, DiplomacyStatus status) noexcept;
    Result<void> issue_send_tribute(SimWorld& world, u8 local_player_id, u8 target_pid, ResourceType res) noexcept;
    Result<void> issue_general_ability(SimWorld& world, u8 local_player_id, u8 ability_id) noexcept;
    Result<void> issue_spy_ability(SimWorld& world, u8 local_player_id, u8 ability_id, EntityHandle target) noexcept;
    u32          issue_air_order(SimWorld& world, u8 local_player_id, u8 sub_order, float world_x, float world_z) noexcept;

    // Hotkey command helpers
    Result<void> issue_build(SimWorld& world, u8 player_id, BuildingType type, float world_x, float world_z, WonderType wonder_type = WonderType::None) noexcept;
    Result<void> issue_train(SimWorld& world, u8 player_id, u16 unit_archetype_id) noexcept;
    Result<void> issue_advance_age(SimWorld& world, u8 player_id) noexcept;
    Result<void> issue_research_tech(SimWorld& world, u8 player_id, u8 tech_id) noexcept;
    Result<void> issue_launch_nuke(SimWorld& world, u8 player_id, float world_x, float world_z) noexcept;

    // Sprint 2: Selection Context, 3x4 Context-Sensitive Command Card & Rich Hover Tooltip
    SelectionContext primary_selection_context(
        const RenderSnapshot& snap,
        u8 local_player_id) const noexcept;

    static u32 action_icon_index(CommandCardAction action) noexcept;

    void build_command_card(
        const RenderSnapshot& snap,
        u8 local_player_id,
        CommandCardSlot out_slots[HUD_COMMAND_CARD_SLOTS]) const noexcept;

    void build_command_tooltip(
        const RenderSnapshot& snap,
        u8 local_player_id,
        CommandCardAction action,
        CommandCardTooltip& out_tooltip) const noexcept;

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
    WonderType   pending_wonder_{WonderType::None};
    bool         build_mode_{false};
    bool         nuke_mode_{false};
    bool         rally_mode_{false};
    bool         attack_move_mode_{false};
    u8           citizen_build_page_{0u};
    u16          active_subgroup_arch_{0xFFFFu};
    u32          idle_citizen_cursor_{0u};
};

} // namespace ron::bridge
