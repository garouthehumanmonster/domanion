#include "bridge/step_accumulator.hpp"
#include <algorithm>
#include <cmath>

namespace ron::bridge {

StepAccumulator::StepAccumulator(double tick_dt_s, u32 max_steps_per_frame, double max_frame_dt_s) noexcept
    : tick_dt_s_(tick_dt_s > 1e-6 ? tick_dt_s : BRIDGE_SIM_TICK_DT_S),
      max_frame_dt_s_(max_frame_dt_s > 0.0 ? max_frame_dt_s : 0.25),
      accumulator_s_(0.0),
      max_steps_(max_steps_per_frame > 0u ? max_steps_per_frame : BRIDGE_MAX_STEPS_FRAME),
      total_steps_(0),
      clamped_frames_(0) {}

void StepAccumulator::reset() noexcept {
    accumulator_s_ = 0.0;
    total_steps_ = 0;
    clamped_frames_ = 0;
}

StepResult StepAccumulator::advance(double frame_dt_s) noexcept {
    StepResult res{};

    if (!std::isfinite(frame_dt_s) || frame_dt_s <= 0.0) {
        const double raw_alpha = accumulator_s_ / tick_dt_s_;
        res.alpha = static_cast<float>(std::clamp(raw_alpha, 0.0, 1.0));
        return res;
    }

    double clamped_dt = frame_dt_s;
    if (clamped_dt > max_frame_dt_s_) {
        clamped_dt = max_frame_dt_s_;
        res.clamped = true;
    }

    accumulator_s_ += clamped_dt;

    u32 steps = 0u;
    while (accumulator_s_ + 1e-12 >= tick_dt_s_ && steps < max_steps_) {
        accumulator_s_ -= tick_dt_s_;
        if (accumulator_s_ < 0.0) {
            accumulator_s_ = 0.0;
        }
        ++steps;
    }

    // Spiral-of-death guard: discard excess backlog beyond one tick after max_steps_
    if (accumulator_s_ > tick_dt_s_) {
        accumulator_s_ = tick_dt_s_;
        res.clamped = true;
    }

    if (res.clamped) {
        ++clamped_frames_;
    }

    total_steps_ += steps;
    res.steps = steps;
    res.alpha = static_cast<float>(std::clamp(accumulator_s_ / tick_dt_s_, 0.0, 1.0));
    return res;
}

} // namespace ron::bridge
