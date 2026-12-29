#pragma once

#include "bridge/bridge_types.hpp"
#include "bridge/step_accumulator.hpp"
#include "core/arena.hpp"
#include "core/result.hpp"
#include "sim/sim_world.hpp"
#include <atomic>

namespace ron::bridge {

// -------------------------------------------------------------------------
// Pure Fixed-Point -> Render-Float Conversion Helpers (Bridge-Exclusive)
// -------------------------------------------------------------------------
inline constexpr float fx32_to_f32(fx32 v) noexcept {
    return v.to_render_f32();
}

// Angle16 [0..65535] -> radians in [0, 2*pi)
float angle16_to_rad(Angle16 a) noexcept;

// Sprint 5: Era-aware visual model & scale mapping (slots 0..103 < MAX_MODELS=128)
inline constexpr u32 MODEL_ID_SENATE           = 85u;
inline constexpr u32 MODEL_ID_SCAFFOLD         = 86u;
inline constexpr u32 MODEL_ID_WONDER_BASE      = 87u; // 87..93 (7 distinct Wonder silhouettes)
inline constexpr u32 MODEL_ID_MERCHANT         = 94u;
inline constexpr u32 MODEL_ID_PATRIOT          = 95u;
inline constexpr u32 MODEL_ID_GENERAL          = 96u;
inline constexpr u32 MODEL_ID_PIKEMAN          = 97u;
inline constexpr u32 MODEL_ID_CHARIOT          = 98u;
inline constexpr u32 MODEL_ID_HOWITZER         = 99u;
inline constexpr u32 MODEL_ID_FISHING_BOAT     = 100u;
inline constexpr u32 MODEL_ID_NAVAL_TRANSPORT  = 101u;
inline constexpr u32 MODEL_ID_ANCIENT_RUINS    = 102u;
inline constexpr u32 MODEL_ID_RARE_RESOURCE    = 103u;
inline constexpr u32 CATALOG_MODEL_COUNT       = 104u;

struct VisualModelMapping {
    u32   model_id;
    float scale;
};

// Maps (archetype_id, owner_age, wonder_variant) -> GPU catalog model_id + world scale.
VisualModelMapping map_archetype_era_visual(u32 arch, u8 owner_age, u8 wonder_variant = 0u) noexcept;
const char* era_unit_name(u16 archetype_id, u8 age) noexcept;
const char* nation_unit_name(u16 archetype_id, u8 age, u8 nation_id) noexcept;
const char* weather_display_name(u8 weather_type) noexcept;
const char* day_phase_label(u8 day_phase) noexcept;
const char* era_building_name(BuildingType type, u8 age) noexcept;

// -------------------------------------------------------------------------
// Per-Entity Bridge-Side VAT Animation State & Dying Corpse Pool
// (Lives exclusively in SimBridge arena — zero SimState POD layout impact)
// -------------------------------------------------------------------------
inline constexpr u32 BRIDGE_MAX_DYING_CORPSES     = 256u;
inline constexpr u32 BRIDGE_CORPSE_DURATION_TICKS = 20u; // 1.0s @ 20 Hz (12-frame Die fall = 0.75s + settle)

struct EntityAnimTrack {
    u64   clip_start_tick;
    u64   last_seen_epoch;
    float last_pos[3];
    float last_yaw;
    float last_scale;
    u32   last_ids;
    u16   generation;
    u16   archetype_id;
    u8    prev_clip;
    u8    player_id;
    u8    active;
    u8    pad;
};
static_assert(std::is_trivially_copyable_v<EntityAnimTrack>);

struct DyingCorpse {
    render::EntityInstance instance; // clip=3 (Die), anim_t=(tick - death_tick)*DT_S
    u64  death_tick;
    u16  archetype_id;
    u8   player_id;
    u8   active;
};
static_assert(std::is_trivially_copyable_v<DyingCorpse>);

// -------------------------------------------------------------------------
// SimBridge: Double-Buffered Lock-Free Sim -> Render Snapshot & Event Bridge
// -------------------------------------------------------------------------
class SimBridge {
public:
    SimBridge() noexcept = default;
    ~SimBridge() noexcept = default;

    SimBridge(const SimBridge&) = delete;
    SimBridge& operator=(const SimBridge&) = delete;
    SimBridge(SimBridge&&) = delete;
    SimBridge& operator=(SimBridge&&) = delete;

    // Allocates both ~2.69 MiB RenderSnapshot buffers + VAT track tables from bridge_arena (zero heap allocs).
    Result<void> init(MemoryArena& bridge_arena) noexcept;

    bool is_initialized() const noexcept {
        return buffers_[0] != nullptr && buffers_[1] != nullptr;
    }

    // Queue a SimEvent for inclusion in the next extracted RenderSnapshot.
    bool emit_event(const SimEvent& ev) noexcept;

    // Extract read-only SimState into back buffer (converting fx32/Angle16 -> float)
    // and atomically publish it as the new front buffer.
    void extract_and_publish(
        const SimState& sim,
        const SelectionSet* selection = nullptr,
        u64 state_hash = 0u) noexcept;

    // Read-only lock-free access to the latest published snapshot (for render/UI thread).
    const RenderSnapshot& front() const noexcept {
        const u32 idx = front_idx_.load(std::memory_order_acquire);
        return *buffers_[idx];
    }

    // Read-only access to the previous (back) snapshot before the next extract.
    const RenderSnapshot& back() const noexcept {
        const u32 idx = front_idx_.load(std::memory_order_acquire) ^ 1u;
        return *buffers_[idx];
    }

    // Copy active dying corpses (playing clip 3 Die fall animation) for renderer submission.
    u32 copy_dying_corpses(DyingCorpse* out, u32 max_out) const noexcept;
    u32 dying_corpse_count() const noexcept { return active_corpse_count_; }

    // Command Bus gateway: validates and enqueues UI/AI commands into SimWorld.
    static Result<void> submit_command(SimWorld& world, const SimCommand& cmd) noexcept;

    // Translate SimEvents in a snapshot into GPU-ready render::ParticleSpawn structs
    // (returns number of ParticleSpawn records written, up to max_out).
    static u32 translate_events_to_vfx(
        const SimEventRing& ring,
        render::ParticleSpawn* out_spawns,
        u32 max_out) noexcept;

    // Emit glowing tracer / exhaust ParticleSpawn records for active flying projectiles.
    static u32 emit_projectile_tracers(
        const RenderSnapshot& snap,
        render::ParticleSpawn* out_spawns,
        u32 max_out) noexcept;

    // Sprint 5: Emit rising construction scaffolding instances for incomplete buildings (progress < 100%).
    static u32 emit_construction_scaffolding(
        const RenderSnapshot& snap,
        render::EntityInstance* out_scaffolds,
        u32 max_out) noexcept;

    // Emit living-world ambient VFX (construction dust/sparks, damaged building smoke/fire, ship wakes).
    static u32 emit_world_life_vfx(
        const RenderSnapshot& snap,
        float time_s,
        render::ParticleSpawn* out_spawns,
        u32 max_out) noexcept;

    u64 publish_count() const noexcept { return publish_count_.load(std::memory_order_acquire); }
    void set_game_db(const db::GameDb* db) noexcept { game_db_ = db; }

private:
    const db::GameDb* game_db_{nullptr};
    RenderSnapshot*  buffers_[2]{nullptr, nullptr};
    EntityAnimTrack* anim_tracks_{nullptr};
    u32*             prev_slots_[2]{nullptr, nullptr}; // Packed EntityHandle::raw (slot + 12-bit gen)
    u32              prev_slot_count_{0u};
    u32              prev_slot_buf_{0u};
    u64              extract_epoch_{0u};
    DyingCorpse*     corpses_{nullptr};
    u32              corpse_cursor_{0u};
    u32              active_corpse_count_{0u};
    SimEventRing     pending_events_{};
    std::atomic<u32> front_idx_{0u};
    std::atomic<u64> publish_count_{0u};
};

} // namespace ron::bridge
