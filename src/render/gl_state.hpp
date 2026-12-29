#pragma once

#include "core/types.hpp"

namespace ron::render {

void gl_state_init();
void begin_reverse_z_depth_pass() noexcept;
void draw_fullscreen_triangle();

} // namespace ron::render
