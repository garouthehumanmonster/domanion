#pragma once

#include "core/types.hpp"
#include "render/gl_objects.hpp"
#include "render/gl_bindings.hpp"
#include "render/vram_ledger.hpp"
#include "render/shader_library.hpp"
#include "render/overlay_types.hpp"
#include <type_traits>

namespace ron::render {

constexpr u32 HUD_MAX_QUADS = 4096u;

struct alignas(16) HudQuad {
    float rect[4];  // x, y, w, h in top-down window pixels
    float uv[4];    // u0, v0, u1, v1 (uv[0] < 0 => solid quad)
    float color[4]; // r, g, b, a
};
static_assert(sizeof(HudQuad) == 48);
static_assert(alignof(HudQuad) == 16);
static_assert(std::is_trivially_copyable_v<HudQuad>);

class HudRenderer {
public:
    HudRenderer() noexcept = default;
    ~HudRenderer() noexcept { destroy(); }

    HudRenderer(const HudRenderer&) = delete;
    HudRenderer& operator=(const HudRenderer&) = delete;

    bool init(VramLedger& ledger) noexcept;
    void destroy() noexcept;

    void begin(int win_w, int win_h) noexcept;
    void rect(float x, float y, float w, float h, Vec4 color) noexcept;
    void rect_outline(float x, float y, float w, float h, float thickness, Vec4 color) noexcept;
    void ring(float cx, float cy, float rx, float ry, float thickness_px, float fill_alpha, Vec4 color) noexcept;
    void text(float x, float y, float scale, Vec4 color, const char* str) noexcept;
    void flush(const ShaderLibrary& shaders) noexcept;

    static float text_width(const char* str, float scale) noexcept;
    static float text_height(float scale) noexcept { return 7.0f * scale; }

    u32 quad_count() const noexcept { return count_; }

private:
    void push_quad(const HudQuad& q) noexcept;

    GpuTexture font_tex_;
    GpuBuffer  quad_ssbo_;
    HudQuad    quads_[HUD_MAX_QUADS]{};
    u32        count_{0u};
    int        win_w_{1280};
    int        win_h_{720};
};

} // namespace ron::render
