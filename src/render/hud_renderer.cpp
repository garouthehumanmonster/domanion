#include "render/hud_renderer.hpp"
#include "render/gl_state.hpp"
#include <glad/gl.h>
#include <cstring>

namespace ron::render {

namespace {

// Compact 5x7 bitmap font fallback for ASCII 32..95 (64 glyphs, 7 rows each, 5 LSBs per row, bit 4 = leftmost pixel).
constexpr u8 K_FONT_5X7[64][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, // ' ' (32)
    {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, // '!' (33)
    {0x0A,0x0A,0x00,0x00,0x00,0x00,0x00}, // '"' (34)
    {0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00}, // '#' (35)
    {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, // '$' (36)
    {0x18,0x19,0x02,0x04,0x08,0x13,0x03}, // '%' (37)
    {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D}, // '&' (38)
    {0x04,0x04,0x00,0x00,0x00,0x00,0x00}, // ''' (39)
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, // '(' (40)
    {0x08,0x04,0x02,0x02,0x02,0x04,0x08}, // ')' (41)
    {0x00,0x04,0x15,0x0E,0x15,0x04,0x00}, // '*' (42)
    {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}, // '+' (43)
    {0x00,0x00,0x00,0x00,0x00,0x04,0x08}, // ',' (44)
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, // '-' (45)
    {0x00,0x00,0x00,0x00,0x00,0x04,0x00}, // '.' (46)
    {0x01,0x01,0x02,0x04,0x08,0x10,0x10}, // '/' (47)
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, // '0' (48)
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, // '1' (49)
    {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, // '2' (50)
    {0x1F,0x01,0x02,0x06,0x01,0x11,0x0E}, // '3' (51)
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, // '4' (52)
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, // '5' (53)
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, // '6' (54)
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, // '7' (55)
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, // '8' (56)
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, // '9' (57)
    {0x00,0x00,0x04,0x00,0x04,0x00,0x00}, // ':' (58)
    {0x00,0x00,0x04,0x00,0x04,0x08,0x00}, // ';' (59)
    {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, // '<' (60)
    {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}, // '=' (61)
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, // '>' (62)
    {0x0E,0x11,0x01,0x06,0x04,0x00,0x04}, // '?' (63)
    {0x0E,0x11,0x17,0x15,0x17,0x10,0x0E}, // '@' (64)
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, // 'A' (65)
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, // 'B' (66)
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, // 'C' (67)
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, // 'D' (68)
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, // 'E' (69)
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, // 'F' (70)
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, // 'G' (71)
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, // 'H' (72)
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, // 'I' (73)
    {0x07,0x02,0x02,0x02,0x12,0x12,0x0C}, // 'J' (74)
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, // 'K' (75)
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, // 'L' (76)
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, // 'M' (77)
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, // 'N' (78)
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, // 'O' (79)
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, // 'P' (80)
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, // 'Q' (81)
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, // 'R' (82)
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, // 'S' (83)
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, // 'T' (84)
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, // 'U' (85)
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, // 'V' (86)
    {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, // 'W' (87)
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, // 'X' (88)
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, // 'Y' (89)
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, // 'Z' (90)
    {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}, // '[' (91)
    {0x10,0x10,0x08,0x04,0x02,0x01,0x01}, // '\' (92)
    {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}, // ']' (93)
    {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, // '^' (94)
    {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}, // '_' (95)
};

constexpr u32 ATLAS_W = 128u;
constexpr u32 ATLAS_H = 32u;
constexpr u32 CELL_W  = 8u;
constexpr u32 CELL_H  = 8u;
constexpr u32 COLS    = 16u;

// TEX_MSDF (slot 21) layout: 1024x512 RGBA8
//   - 95 ASCII glyphs (32..126): 48x48 cells, 12 cols, row-major from (0, 0)
//   - 32 icons: 64x64 cells, 16 cols, row-major from (0, 384)
constexpr float MSDF_ATLAS_W  = 1024.0f;
constexpr float MSDF_ATLAS_H  = 512.0f;
constexpr u32   MSDF_GLYPH_SZ = 48u;
constexpr u32   MSDF_GLYPH_COLS = 12u;
constexpr u32   MSDF_ICON_SZ  = 64u;
constexpr u32   MSDF_ICON_COLS = 16u;
constexpr u32   MSDF_ICON_Y0  = 384u;

// Proportional advance fractions (in units of cell_px) derived from tools/texture_baker/font_data.py (ASCII 32..126)
constexpr float K_MSDF_ADV_FRAC[95] = {
    0.280f, 0.220f, 0.266f, 0.483f, 0.483f, 0.483f, 0.483f, 0.220f, 0.257f, 0.257f, 0.357f, 0.393f,
    0.220f, 0.393f, 0.220f, 0.483f, 0.483f, 0.339f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f,
    0.483f, 0.483f, 0.220f, 0.220f, 0.393f, 0.393f, 0.393f, 0.483f, 0.483f, 0.483f, 0.465f, 0.483f,
    0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.302f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f,
    0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.302f,
    0.483f, 0.302f, 0.393f, 0.483f, 0.220f, 0.447f, 0.431f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f,
    0.447f, 0.284f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f,
    0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.284f, 0.220f, 0.284f, 0.483f,
};

constexpr float MSDF_CELL_SCALE = 13.0f;

} // namespace

bool HudRenderer::init(VramLedger& ledger) noexcept {
    destroy();

    if (!font_tex_.create_2d(ledger, VramCat::PostFx, "HudFontAtlas", TexFmt::R8, ATLAS_W, ATLAS_H, 1u)) {
        return false;
    }
    glTextureParameteri(font_tex_.id(), GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(font_tex_.id(), GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(font_tex_.id(), GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(font_tex_.id(), GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    u8 pixels[ATLAS_W * ATLAS_H]{};
    for (u32 g = 0u; g < 64u; ++g) {
        const u32 cx = (g % COLS) * CELL_W;
        const u32 cy = (g / COLS) * CELL_H;
        for (u32 row = 0u; row < 7u; ++row) {
            const u8 bits = K_FONT_5X7[g][row];
            for (u32 col = 0u; col < 5u; ++col) {
                if ((bits >> (4u - col)) & 1u) {
                    pixels[(cy + row) * ATLAS_W + (cx + col)] = 255u;
                }
            }
        }
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTextureSubImage2D(font_tex_.id(), 0, 0, 0, ATLAS_W, ATLAS_H, GL_RED, GL_UNSIGNED_BYTE, pixels);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    if (!quad_ssbo_.create(ledger, VramCat::PostFx, "HudQuadSsbo",
                           HUD_MAX_QUADS * sizeof(HudQuad), nullptr, GL_DYNAMIC_STORAGE_BIT)) {
        destroy();
        return false;
    }

    return true;
}

void HudRenderer::destroy() noexcept {
    quad_ssbo_.destroy();
    font_tex_.destroy();
    msdf_tex_id_ = 0u;
    count_ = 0u;
}

void HudRenderer::begin(int win_w, int win_h) noexcept {
    win_w_ = (win_w > 0) ? win_w : 1280;
    win_h_ = (win_h > 0) ? win_h : 720;
    count_ = 0u;
}

void HudRenderer::push_quad(const HudQuad& q) noexcept {
    if (count_ < HUD_MAX_QUADS) {
        quads_[count_++] = q;
    }
}

void HudRenderer::rect(float x, float y, float w, float h, Vec4 color) noexcept {
    if (w <= 0.0f || h <= 0.0f) return;
    HudQuad q{};
    q.rect[0]  = x;       q.rect[1]  = y;       q.rect[2]  = w;       q.rect[3]  = h;
    q.uv[0]    = -1.0f;   q.uv[1]    = 0.0f;    q.uv[2]    = 0.0f;    q.uv[3]    = 0.0f;
    q.color[0] = color.x; q.color[1] = color.y; q.color[2] = color.z; q.color[3] = color.w;
    push_quad(q);
}

void HudRenderer::rect_outline(float x, float y, float w, float h, float thickness, Vec4 color) noexcept {
    if (w <= 0.0f || h <= 0.0f || thickness <= 0.0f) return;
    rect(x, y, w, thickness, color);
    rect(x, y + h - thickness, w, thickness, color);
    rect(x, y + thickness, thickness, h - 2.0f * thickness, color);
    rect(x + w - thickness, y + thickness, thickness, h - 2.0f * thickness, color);
}

void HudRenderer::panel(float x, float y, float w, float h, Vec4 bg, Vec4 border, float border_px) noexcept {
    if (w <= 0.0f || h <= 0.0f) return;
    // Soft outer drop-shadow for crisp Rise of Nations panel separation
    rect(x + 2.0f, y + 3.0f, w, h, {0.02f, 0.03f, 0.05f, bg.w * 0.48f});
    rect(x, y, w, h, bg);
    // Subtle top bevel highlight
    rect(x + border_px, y + border_px, w - 2.0f * border_px, 1.0f, {0.95f, 0.88f, 0.72f, 0.16f});
    rect_outline(x, y, w, h, border_px, border);
}

void HudRenderer::ring(float cx, float cy, float rx, float ry, float thickness_px, float fill_alpha, Vec4 color) noexcept {
    if (rx <= 0.5f || ry <= 0.5f) return;
    const float r_min = (rx < ry) ? rx : ry;
    const float frac = (thickness_px / r_min < 0.04f) ? 0.04f : ((thickness_px / r_min > 1.0f) ? 1.0f : (thickness_px / r_min));
    HudQuad q{};
    q.rect[0]  = cx - rx;  q.rect[1]  = cy - ry;  q.rect[2]  = rx * 2.0f;  q.rect[3]  = ry * 2.0f;
    q.uv[0]    = -2.0f;    q.uv[1]    = 0.0f;     q.uv[2]    = frac;       q.uv[3]    = fill_alpha;
    q.color[0] = color.x;  q.color[1] = color.y;  q.color[2] = color.z;    q.color[3] = color.w;
    push_quad(q);
}

void HudRenderer::icon(float x, float y, float size, u32 icon_idx, Vec4 color) noexcept {
    if (msdf_tex_id_ == 0u || size <= 0.0f) return;
    const u32 idx = icon_idx & 31u;
    const u32 ix = (idx % MSDF_ICON_COLS) * MSDF_ICON_SZ;
    const u32 iy = MSDF_ICON_Y0 + (idx / MSDF_ICON_COLS) * MSDF_ICON_SZ;
    HudQuad q{};
    q.rect[0]  = x;
    q.rect[1]  = y;
    q.rect[2]  = size;
    q.rect[3]  = size;
    q.uv[0]    = static_cast<float>(ix) / MSDF_ATLAS_W;
    q.uv[1]    = static_cast<float>(iy) / MSDF_ATLAS_H;
    q.uv[2]    = static_cast<float>(ix + MSDF_ICON_SZ) / MSDF_ATLAS_W;
    q.uv[3]    = static_cast<float>(iy + MSDF_ICON_SZ) / MSDF_ATLAS_H;
    q.color[0] = color.x;
    q.color[1] = color.y;
    q.color[2] = color.z;
    q.color[3] = color.w;
    push_quad(q);
}

void HudRenderer::text(float x, float y, float scale, Vec4 color, const char* str) noexcept {
    if (!str || scale <= 0.0f) return;
    float cx = x;
    const float adv = 6.0f * scale;

    if (msdf_tex_id_ != 0u) {
        // Proportional MSDF typography from TEX_MSDF (slot 21, 95 ASCII glyphs 32..126 in 48x48 cells)
        const float cell_px = MSDF_CELL_SCALE * scale;
        const float off_x   = -(8.0f / 48.0f) * cell_px;
        const float off_y   = -(10.0f / 48.0f) * cell_px;
        for (const char* p = str; *p != '\0'; ++p) {
            int ch = static_cast<unsigned char>(*p);
            if (ch < 32 || ch > 126) ch = '?';
            const u32 g = static_cast<u32>(ch - 32);
            const float g_adv = K_MSDF_ADV_FRAC[g] * cell_px;
            if (ch == ' ') {
                cx += g_adv;
                continue;
            }
            const u32 gx = (g % MSDF_GLYPH_COLS) * MSDF_GLYPH_SZ;
            const u32 gy = (g / MSDF_GLYPH_COLS) * MSDF_GLYPH_SZ;

            HudQuad q{};
            q.rect[0]  = cx + off_x;
            q.rect[1]  = y + off_y;
            q.rect[2]  = cell_px;
            q.rect[3]  = cell_px;
            q.uv[0]    = static_cast<float>(gx) / MSDF_ATLAS_W;
            q.uv[1]    = static_cast<float>(gy) / MSDF_ATLAS_H;
            q.uv[2]    = static_cast<float>(gx + MSDF_GLYPH_SZ) / MSDF_ATLAS_W;
            q.uv[3]    = static_cast<float>(gy + MSDF_GLYPH_SZ) / MSDF_ATLAS_H;
            q.color[0] = color.x;
            q.color[1] = color.y;
            q.color[2] = color.z;
            q.color[3] = color.w;
            push_quad(q);
            cx += g_adv;
        }
        return;
    }

    // Fallback 5x7 bitmap font (negative v0/v1 signals mode 3 in hud_quad.vert)
    const float gw = 5.0f * scale;
    const float gh = 7.0f * scale;
    for (const char* p = str; *p != '\0'; ++p) {
        int ch = static_cast<unsigned char>(*p);
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch == ' ') {
            cx += adv;
            continue;
        }
        if (ch < 32 || ch > 95) ch = '?';
        const u32 g = static_cast<u32>(ch - 32);
        const u32 gx = (g % COLS) * CELL_W;
        const u32 gy = (g / COLS) * CELL_H;

        HudQuad q{};
        q.rect[0]  = cx;
        q.rect[1]  = y;
        q.rect[2]  = gw;
        q.rect[3]  = gh;
        q.uv[0]    = static_cast<float>(gx) / static_cast<float>(ATLAS_W);
        q.uv[1]    = -static_cast<float>(gy) / static_cast<float>(ATLAS_H);
        q.uv[2]    = static_cast<float>(gx + 5u) / static_cast<float>(ATLAS_W);
        q.uv[3]    = -static_cast<float>(gy + 7u) / static_cast<float>(ATLAS_H);
        q.color[0] = color.x;
        q.color[1] = color.y;
        q.color[2] = color.z;
        q.color[3] = color.w;
        push_quad(q);
        cx += adv;
    }
}

float HudRenderer::text_width(const char* str, float scale) noexcept {
    if (!str || scale <= 0.0f) return 0.0f;
    const float cell_px = MSDF_CELL_SCALE * scale;
    float w = 0.0f;
    for (const char* p = str; *p != '\0'; ++p) {
        int ch = static_cast<unsigned char>(*p);
        if (ch < 32 || ch > 126) ch = '?';
        w += K_MSDF_ADV_FRAC[ch - 32] * cell_px;
    }
    return (w > scale) ? (w - scale * 0.5f) : w;
}

void HudRenderer::flush(const ShaderLibrary& shaders) noexcept {
    if (count_ == 0u || quad_ssbo_.id() == 0u || font_tex_.id() == 0u) return;

    glNamedBufferSubData(quad_ssbo_.id(), 0,
                         static_cast<GLsizeiptr>(count_ * sizeof(HudQuad)), quads_);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, win_w_, win_h_);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const u32 prog = shaders.program(ProgramId::HudQuad);
    glUseProgram(prog);
    glUniform2f(0, 1.0f / static_cast<float>(win_w_), 1.0f / static_cast<float>(win_h_));
    if (msdf_tex_id_ != 0u) {
        glBindTextureUnit(TEX_MSDF, msdf_tex_id_);
    }
    glBindTextureUnit(TEX_HUD_FONT, font_tex_.id());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_SSBO_HUD_QUADS, quad_ssbo_.id());

    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, static_cast<GLsizei>(count_));

    glDisable(GL_BLEND);
    glUseProgram(0);
}

} // namespace ron::render
