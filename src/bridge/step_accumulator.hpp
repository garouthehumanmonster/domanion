#pragma once

#include "core/types.hpp"
#include "bridge/bridge_types.hpp"

namespace ron::bridge {

struct StepResult {
    u32   steps{0};     // Number of fixed 20 Hz simulation ticks to execute [0, max_steps]
    float alpha{0.0f};  // Interpolation factor in [0.0f, 1.0f] for render prev->curr
    bool  clamped{false}; // True if frame_dt_s or backlog exceeded spiral-of-death ceiling
};

// -------------------------------------------------------------------------
// StepAccumulator: Deterministic 20 Hz Fixed-Step Accumulator (Max 4 Steps)
// -------------------------------------------------------------------------
class StepAccumulator {
public:
    explicit StepAccumulator(
        double tick_dt_s = BRIDGE_SIM_TICK_DT_S,
        u32 max_steps_per_frame = BRIDGE_MAX_STEPS_FRAME,
        double max_frame_dt_s = 0.25) noexcept;

    void reset() noexcept;

    // Advance accumulator by wall-clock frame delta in seconds.
    // Guards NaN/Inf/negative inputs and clamps spiral-of-death spikes.
    StepResult advance(double frame_dt_s) noexcept;

    double tick_dt_s() const noexcept { return tick_dt_s_; }
    double accumulator_s() const noexcept { return accumulator_s_; }
    u32    max_steps() const noexcept { return max_steps_; }
    u64    total_steps() const noexcept { return total_steps_; }
    u32    clamped_frames() const noexcept { return clamped_frames_; }

private:
    double tick_dt_s_{BRIDGE_SIM_TICK_DT_S};
    double max_frame_dt_s_{0.25};
    double accumulator_s_{0.0};
    u32    max_steps_{BRIDGE_MAX_STEPS_FRAME};
    u64    total_steps_{0};
    u32    clamped_frames_{0};
};

} // namespace ron::bridge
