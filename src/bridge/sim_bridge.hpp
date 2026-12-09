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

    // Allocates both ~2.69 MiB RenderSnapshot buffers from bridge_arena (zero heap allocs).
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

    u64 publish_count() const noexcept { return publish_count_.load(std::memory_order_acquire); }

private:
    RenderSnapshot*  buffers_[2]{nullptr, nullptr};
    SimEventRing     pending_events_{};
    std::atomic<u32> front_idx_{0u};
    std::atomic<u64> publish_count_{0u};
};

} // namespace ron::bridge
