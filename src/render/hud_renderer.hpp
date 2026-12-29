#pragma once

#include "core/types.hpp"
#include "render/gl_objects.hpp"
#include "render/gl_bindings.hpp"
#include "render/vram_ledger.hpp"
#include "render/shader_library.hpp"
#include "render/overlay_types.hpp"
#include "render/hud_art_cells.hpp"
#include <type_traits>

namespace ron::render {

constexpr u32 HUD_MAX_QUADS = 6144u;
struct alignas(16) HudQuad {
    float rect[4];  // x, y, w, h in top-down window pixels
    float uv[4];    // u0, v0, u1, v1 (uv[0] <= -1.5 => ring; uv[0] < 0 => solid; uv[3] < 0 => bitmap; else => MSDF)
    float color[4]; // r, g, b, a
};
static_assert(sizeof(HudQuad) == 48);
static_assert(alignof(HudQuad) == 16);
static_assert(std::is_trivially_copyable_v<HudQuad>);

// Living War-Table Atlas WCAG AA+ semantic color tokens
inline constexpr Vec4 HUD_COL_SURFACE_ATLAS  {0.031f, 0.035f, 0.055f, 1.000f}; // #08090E
inline constexpr Vec4 HUD_COL_SURFACE_RAISED {0.051f, 0.063f, 0.094f, 1.000f}; // #0D1018
inline constexpr Vec4 HUD_COL_INK_PARCHMENT  {0.984f, 0.965f, 0.906f, 1.000f}; // #FBF6E7
inline constexpr Vec4 HUD_COL_ACCENT_BRASS   {0.878f, 0.722f, 0.329f, 1.000f}; // #E0B854
inline constexpr Vec4 HUD_COL_STATE_FRIENDLY {0.341f, 0.941f, 0.600f, 1.000f}; // #57F099
inline constexpr Vec4 HUD_COL_STATE_DANGER   {0.937f, 0.302f, 0.275f, 1.000f}; // #EF4D46

struct HudButtonDesc {
    float       x{0.0f};
    float       y{0.0f};
    float       w{0.0f};
    float       h{0.0f};
    const char* label{""};
    const char* hotkey{""};
    u32         icon_idx{0xFFFFFFFFu};
    u32         art_cell{0xFFFFFFFFu};
    bool        enabled{true};
    bool        active{false};
    bool        hovered{false};
    bool        accent{false};
    bool        center_label{false};
    Vec4        accent_color{0.86f, 0.72f, 0.34f, 1.0f};
    bool        focused{false};
    bool        selected{false};
    bool        loading{false};
    bool        error{false};
};

struct HudTooltipDesc {
    const char* title{""};
    const char* hotkey{""};
    const char* role_hint{""};
    const char* disabled_reason{""};
    i32         cost_food{0};
    i32         cost_timber{0};
    i32         cost_metal{0};
    i32         cost_oil{0};
    i32         cost_wealth{0};
    i32         cost_knowledge{0};
    u8          min_age{0u};
    bool        enabled{true};
    bool        affordable{true};
};

struct HudQueueItem {
    const char* label{""};
    u32         icon_idx{0xFFFFFFFFu};
    float       progress{0.0f};
    u8          count{1u};
};

class HudRenderer {
public:
    HudRenderer() noexcept = default;
    ~HudRenderer() noexcept { destroy(); }

    HudRenderer(const HudRenderer&) = delete;
    HudRenderer& operator=(const HudRenderer&) = delete;

    bool init(VramLedger& ledger) noexcept;
    void destroy() noexcept;

    // Bind the pre-allocated TEX_MSDF (slot 21, 1024x512 RGBA8) atlas from UiAtlas.
    // Pass 0 to fall back to the built-in 5x7 bitmap font.
    void set_msdf_atlas(u32 tex_id) noexcept { msdf_tex_id_ = tex_id; }
    bool has_msdf_atlas() const noexcept { return msdf_tex_id_ != 0u; }

    void begin(int win_w, int win_h) noexcept;
    void rect(float x, float y, float w, float h, Vec4 color) noexcept;
    void rect_outline(float x, float y, float w, float h, float thickness, Vec4 color) noexcept;
    void line(float x0, float y0, float x1, float y1, float thickness, Vec4 color) noexcept;
    void panel(float x, float y, float w, float h, Vec4 bg, Vec4 border, float border_px = 1.5f) noexcept;
    void bevel_panel(float x, float y, float w, float h, Vec4 fill, float bevel_w = 0.04f, float chamfer = 0.08f) noexcept;
    void ring(float cx, float cy, float rx, float ry, float thickness_px, float fill_alpha, Vec4 color) noexcept;
    void icon(float x, float y, float size, u32 icon_idx, Vec4 color) noexcept;
    bool load_art_textures(VramLedger& ledger, const char* icons_ppm_path, const char* title_ppm_path) noexcept;
    bool has_art_icons() const noexcept { return art_icons_tex_.id() != 0u; }
    bool has_title_art() const noexcept { return title_art_tex_.id() != 0u; }
    static constexpr void art_icon_uv(u32 cell_0_to_63, float& u0, float& v0, float& u1, float& v1) noexcept {
        hud_art_icon_uv(cell_0_to_63, u0, v0, u1, v1);
    }
    void art_icon(float x, float y, float size, u32 cell_0_to_63, Vec4 tint = {1.0f, 1.0f, 1.0f, 1.0f}) noexcept;
    void title_backdrop(float x, float y, float w, float h, Vec4 tint = {1.0f, 1.0f, 1.0f, 1.0f}) noexcept;
    void text(float x, float y, float scale, Vec4 color, const char* str) noexcept;
    void flush(const ShaderLibrary& shaders) noexcept;

    // Sprint 2 interactive UI helpers (0 MiB VRAM, 0 extra textures/buffers)
    static bool hit_test(float mx, float my, float x, float y, float w, float h) noexcept {
        return mx >= x && mx <= (x + w) && my >= y && my <= (y + h);
    }
    void draw_button(const HudButtonDesc& btn) noexcept;
    void draw_tooltip_card(float anchor_x, float anchor_y, const HudTooltipDesc& tip) noexcept;
    void draw_production_queue(float x, float y, float w, float h,
                               const char* building_name,
                               const HudQueueItem* items,
                               u32 item_count,
                               float active_progress,
                               u32 total_queued) noexcept;

    static float text_width(const char* str, float scale) noexcept;
    static float text_height(float scale) noexcept { return 7.0f * scale; }

    u32 quad_count() const noexcept { return count_; }

private:
    void push_quad(const HudQuad& q) noexcept;

    GpuTexture font_tex_;
    GpuTexture art_icons_tex_;
    GpuTexture title_art_tex_;
    GpuBuffer  quad_ssbo_;
    HudQuad    quads_[HUD_MAX_QUADS]{};
    u32        msdf_tex_id_{0u};
    u32        count_{0u};
    int        win_w_{1280};
    int        win_h_{720};
};

} // namespace ron::render
