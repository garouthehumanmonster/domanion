#include "render/hud_renderer.hpp"
#include "render/gl_state.hpp"
#include <glad/gl.h>
#include <cstdio>
#include <cstring>
#include <vector>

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
    0.220f, 0.393f, 0.220f, 0.483f, 0.483f, 0.365f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f,
    0.483f, 0.483f, 0.220f, 0.220f, 0.393f, 0.393f, 0.393f, 0.483f, 0.483f, 0.483f, 0.465f, 0.483f,
    0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.302f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f,
    0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.483f, 0.302f,
    0.483f, 0.302f, 0.393f, 0.483f, 0.220f, 0.447f, 0.431f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f,
    0.447f, 0.284f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f,
    0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.447f, 0.284f, 0.220f, 0.284f, 0.483f,
};

constexpr float MSDF_CELL_SCALE = 13.0f;

constexpr const char* K_AGE_ROMAN[8] = {
    "I", "II", "III", "IV", "V", "VI", "VII", "VIII"
};

} // namespace

bool HudRenderer::init(VramLedger& ledger) noexcept {
    destroy();

    if (!font_tex_.create_2d(ledger, VramCat::UiAtlas, "HudFontAtlas", TexFmt::R8, ATLAS_W, ATLAS_H, 1u)) {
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

    if (!quad_ssbo_.create(ledger, VramCat::UiAtlas, "HudQuadSsbo",
                           HUD_MAX_QUADS * sizeof(HudQuad), nullptr, GL_DYNAMIC_STORAGE_BIT)) {
        destroy();
        return false;
    }

    return true;
}

void HudRenderer::destroy() noexcept {
    quad_ssbo_.destroy();
    title_art_tex_.destroy();
    art_icons_tex_.destroy();
    font_tex_.destroy();
    msdf_tex_id_ = 0u;
    count_ = 0u;
}

static bool upload_ppm_to_rgba8(VramLedger& ledger, GpuTexture& dst, const char* name, const char* path, bool key_studio_bg = false) noexcept {
    if (!path || path[0] == '\0') return false;
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    char magic[4]{};
    int w = 0, h = 0, maxv = 0;
    if (std::fscanf(f, "%3s %d %d %d", magic, &w, &h, &maxv) != 4 ||
        magic[0] != 'P' || magic[1] != '6' || w <= 0 || h <= 0 || w > 2048 || h > 2048 || maxv != 255) {
        std::fclose(f);
        return false;
    }
    (void)std::fgetc(f); // consume single whitespace byte after header
    const usize rgb_bytes = static_cast<usize>(w) * static_cast<usize>(h) * 3u;
    std::vector<u8> rgb(rgb_bytes);
    if (std::fread(rgb.data(), 1, rgb_bytes, f) != rgb_bytes) {
        std::fclose(f);
        return false;
    }
    std::fclose(f);
    std::vector<u8> rgba(static_cast<usize>(w) * static_cast<usize>(h) * 4u);
    for (usize i = 0u, j = 0u; i < rgb_bytes; i += 3u, j += 4u) {
        const u8 r = rgb[i + 0u];
        const u8 g = rgb[i + 1u];
        const u8 b = rgb[i + 2u];
        rgba[j + 0u] = r;
        rgba[j + 1u] = g;
        rgba[j + 2u] = b;
        if (key_studio_bg) {
            const int dr = static_cast<int>(r) - 12;
            const int dg = static_cast<int>(g) - 14;
            const int db = static_cast<int>(b) - 19;
            const int d = (dr < 0 ? -dr : dr) + (dg < 0 ? -dg : dg) + (db < 0 ? -db : db);
            rgba[j + 3u] = (d <= 14) ? 0u : ((d >= 34) ? 255u : static_cast<u8>(((d - 14) * 255) / 20));
        } else {
            rgba[j + 3u] = 255u;
        }
    }
    if (!dst.create_2d(ledger, VramCat::UiAtlas, name, TexFmt::RGBA8, static_cast<u32>(w), static_cast<u32>(h), 1u)) {
        return false;
    }
    glTextureParameteri(dst.id(), GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(dst.id(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(dst.id(), GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(dst.id(), GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureSubImage2D(dst.id(), 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    return true;
}

bool HudRenderer::load_art_textures(VramLedger& ledger, const char* icons_ppm_path, const char* title_ppm_path) noexcept {
    bool ok_icons = upload_ppm_to_rgba8(ledger, art_icons_tex_, "HudArtIcons2026", icons_ppm_path, true);
    bool ok_title = upload_ppm_to_rgba8(ledger, title_art_tex_, "HudTitleArt2026", title_ppm_path, false);
    return ok_icons || ok_title;
}

void HudRenderer::art_icon(float x, float y, float size, u32 cell_0_to_63, Vec4 tint) noexcept {
    if (art_icons_tex_.id() == 0u || size <= 0.0f) return;
    float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
    art_icon_uv(cell_0_to_63, u0, v0, u1, v1);
    HudQuad q{};
    q.rect[0]  = x;          q.rect[1]  = y;          q.rect[2]  = size;       q.rect[3]  = size;
    q.uv[0]    = 2.0f + u0;  q.uv[1]    = 2.0f + v0;  q.uv[2]    = 2.0f + u1;  q.uv[3]    = 2.0f + v1;
    q.color[0] = tint.x;     q.color[1] = tint.y;     q.color[2] = tint.z;     q.color[3] = tint.w;
    push_quad(q);
}

void HudRenderer::title_backdrop(float x, float y, float w, float h, Vec4 tint) noexcept {
    if (title_art_tex_.id() == 0u || w <= 0.0f || h <= 0.0f) return;
    HudQuad q{};
    q.rect[0]  = x;       q.rect[1]  = y;       q.rect[2]  = w;       q.rect[3]  = h;
    q.uv[0]    = 4.0f;    q.uv[1]    = 4.0f;    q.uv[2]    = 5.0f;    q.uv[3]    = 5.0f;
    q.color[0] = tint.x;  q.color[1] = tint.y;  q.color[2] = tint.z;  q.color[3] = tint.w;
    push_quad(q);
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

void HudRenderer::line(float x0, float y0, float x1, float y1, float thickness, Vec4 color) noexcept {
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float dist = std::sqrt(dx * dx + dy * dy);
    if (dist < 0.5f) return;
    const float t = (thickness > 0.5f) ? thickness : 1.0f;
    const u32 steps = std::min<u32>(96u, std::max<u32>(2u, static_cast<u32>(dist / (t * 2.2f))));
    for (u32 i = 0u; i <= steps; ++i) {
        const float f = static_cast<float>(i) / static_cast<float>(steps);
        rect(x0 + dx * f - t * 0.5f, y0 + dy * f - t * 0.5f, t, t, color);
    }
}

void HudRenderer::bevel_panel(float x, float y, float w, float h, Vec4 fill, float bevel_w, float chamfer) noexcept {
    if (w <= 0.0f || h <= 0.0f) return;
    HudQuad q{};
    q.rect[0]  = x;      q.rect[1]  = y;      q.rect[2]  = w;        q.rect[3]  = h;
    q.uv[0]    = -3.0f;  q.uv[1]    = 0.0f;   q.uv[2]    = bevel_w;  q.uv[3]    = chamfer;
    q.color[0] = fill.x; q.color[1] = fill.y; q.color[2] = fill.z;   q.color[3] = fill.w;
    push_quad(q);
}

void HudRenderer::panel(float x, float y, float w, float h, Vec4 bg, Vec4 border, float border_px) noexcept {
    if (w <= 0.0f || h <= 0.0f) return;
    rect(x + 2.0f, y + 3.0f, w, h, {0.02f, 0.03f, 0.05f, bg.w * 0.48f});
    bevel_panel(x, y, w, h, bg, 0.035f, 0.08f);
    if (border_px > 0.0f && border.w > 0.01f) {
        rect_outline(x, y, w, h, border_px, border);
    }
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

void HudRenderer::draw_button(const HudButtonDesc& btn) noexcept {
    if (btn.w <= 0.0f || btn.h <= 0.0f) return;

    // Atmospheric Elevation tokens (#08090e obsidian canvas, #141925 interactive surface, 1px hairline border)
    Vec4 bg     = {0.078f, 0.098f, 0.145f, 0.95f};
    Vec4 border = {1.000f, 1.000f, 1.000f, 0.13f};
    Vec4 fg     = {0.949f, 0.961f, 0.984f, 1.00f}; // WCAG AA primary (#f2f5fb)
    Vec4 hk_col = {0.960f, 0.820f, 0.420f, 1.00f}; // High-contrast brass hotkey
    Vec4 ic_col = {0.940f, 0.960f, 0.990f, 1.00f}; // Crisp readable icon glyph

    if (!btn.enabled) {
        bg     = {0.105f, 0.120f, 0.165f, 0.94f};
        border = {0.620f, 0.670f, 0.770f, 0.42f};
        fg     = {0.800f, 0.840f, 0.900f, 0.96f};
        hk_col = {0.740f, 0.780f, 0.850f, 0.94f};
        ic_col = {0.780f, 0.820f, 0.880f, 0.92f};
    } else if (btn.active) {
        bg     = {0.075f, 0.205f, 0.145f, 0.96f};
        border = {0.204f, 0.827f, 0.478f, 0.96f}; // Emerald active (#34d37a)
        fg     = {0.965f, 0.995f, 0.975f, 1.00f};
        hk_col = {0.520f, 0.960f, 0.680f, 1.00f};
        ic_col = {0.440f, 0.940f, 0.640f, 1.00f};
    } else if (btn.accent) {
        bg     = {btn.accent_color.x * 0.20f, btn.accent_color.y * 0.20f, btn.accent_color.z * 0.20f, 0.96f};
        border = {btn.accent_color.x, btn.accent_color.y, btn.accent_color.z, 0.85f};
        fg     = {0.985f, 0.965f, 0.905f, 1.00f};
        ic_col = btn.accent_color;
    }

    if (btn.hovered) {
        if (btn.enabled) {
            bg     = btn.active ? Vec4{0.095f, 0.245f, 0.175f, 0.98f}
                   : (btn.accent ? Vec4{btn.accent_color.x * 0.28f, btn.accent_color.y * 0.28f, btn.accent_color.z * 0.28f, 0.98f}
                                 : Vec4{0.110f, 0.137f, 0.204f, 0.98f});
            border = btn.active ? Vec4{HUD_COL_STATE_FRIENDLY.x, HUD_COL_STATE_FRIENDLY.y, HUD_COL_STATE_FRIENDLY.z, 1.00f}
                                : Vec4{HUD_COL_ACCENT_BRASS.x, HUD_COL_ACCENT_BRASS.y, HUD_COL_ACCENT_BRASS.z, 0.92f};
        } else {
            border = {HUD_COL_STATE_DANGER.x, HUD_COL_STATE_DANGER.y, HUD_COL_STATE_DANGER.z, 0.48f};
        }
    }

    if (btn.error) {
        bg     = {0.220f, 0.065f, 0.065f, 0.96f};
        border = {HUD_COL_STATE_DANGER.x, HUD_COL_STATE_DANGER.y, HUD_COL_STATE_DANGER.z, 0.98f};
        fg     = HUD_COL_INK_PARCHMENT;
        ic_col = HUD_COL_STATE_DANGER;
    } else if (btn.loading) {
        bg     = {HUD_COL_SURFACE_RAISED.x, HUD_COL_SURFACE_RAISED.y, HUD_COL_SURFACE_RAISED.z, 0.92f};
        border = {HUD_COL_ACCENT_BRASS.x, HUD_COL_ACCENT_BRASS.y, HUD_COL_ACCENT_BRASS.z, 0.72f};
        fg     = {HUD_COL_INK_PARCHMENT.x, HUD_COL_INK_PARCHMENT.y, HUD_COL_INK_PARCHMENT.z, 0.78f};
    } else if (btn.selected) {
        bg     = {0.070f, 0.165f, 0.120f, 0.97f};
        border = {HUD_COL_STATE_FRIENDLY.x, HUD_COL_STATE_FRIENDLY.y, HUD_COL_STATE_FRIENDLY.z, 0.95f};
        fg     = HUD_COL_INK_PARCHMENT;
        ic_col = HUD_COL_STATE_FRIENDLY;
    }

    const bool strong_border = btn.hovered || btn.active || btn.selected || btn.error || btn.focused;
    bevel_panel(btn.x, btn.y, btn.w, btn.h, bg, 0.045f, 0.09f);
    if (btn.active || btn.hovered || !btn.enabled || btn.selected || btn.error || btn.loading || btn.focused) {
        rect(btn.x + 2.0f, btn.y + 1.0f, btn.w - 4.0f, strong_border ? 1.5f : 1.0f, border);
    }
    if (btn.selected) {
        rect(btn.x + 2.0f, btn.y + btn.h - 2.5f, btn.w - 4.0f, 2.0f, {HUD_COL_STATE_FRIENDLY.x, HUD_COL_STATE_FRIENDLY.y, HUD_COL_STATE_FRIENDLY.z, 0.95f});
    }
    if (btn.loading && btn.w > 8.0f) {
        rect(btn.x + 2.0f, btn.y + btn.h - 3.0f, (btn.w - 4.0f) * 0.45f, 2.0f, {HUD_COL_ACCENT_BRASS.x, HUD_COL_ACCENT_BRASS.y, HUD_COL_ACCENT_BRASS.z, 0.90f});
    }
    if (btn.focused) {
        rect_outline(btn.x - 2.0f, btn.y - 2.0f, btn.w + 4.0f, btn.h + 4.0f, 1.5f, {HUD_COL_ACCENT_BRASS.x, HUD_COL_ACCENT_BRASS.y, HUD_COL_ACCENT_BRASS.z, 0.95f});
    }

    const bool has_art  = (btn.art_cell < HUD_ART_CELLS) && has_art_icons();
    const bool has_icon = !has_art && (btn.icon_idx < 32u) && has_msdf_atlas();
    const bool has_hk   = (btn.hotkey != nullptr && btn.hotkey[0] != '\0');
    const bool has_lbl  = (btn.label != nullptr && btn.label[0] != '\0');

    if (has_hk) {
        char hk_buf[24]{};
        auto starts_with_ci = [](const char* s, const char* pfx) -> bool {
            for (; *pfx; ++s, ++pfx) {
                const char a = (*s >= 'A' && *s <= 'Z') ? static_cast<char>(*s + 32) : *s;
                if (a != *pfx) return false;
            }
            return true;
        };
        if (starts_with_ci(btn.hotkey, "shift+"))      std::snprintf(hk_buf, sizeof(hk_buf), "S+%s", btn.hotkey + 6);
        else if (starts_with_ci(btn.hotkey, "ctrl+"))  std::snprintf(hk_buf, sizeof(hk_buf), "C+%s", btn.hotkey + 5);
        else if (starts_with_ci(btn.hotkey, "alt+"))   std::snprintf(hk_buf, sizeof(hk_buf), "A+%s", btn.hotkey + 4);
        else                                           std::snprintf(hk_buf, sizeof(hk_buf), "%s", btn.hotkey);

        const float hk_scale = (btn.h >= 34.0f) ? 0.85f : 0.88f;
        const float hkw = text_width(hk_buf, hk_scale);
        const float hkh = text_height(hk_scale);
        if (btn.h >= 34.0f) {
            const float bx_p = std::max(btn.x + 30.0f, btn.x + btn.w - hkw - 7.0f);
            const float by_p = btn.y + 3.0f;
            rect(bx_p, by_p, hkw + 5.0f, hkh + 4.0f, {0.031f, 0.035f, 0.055f, 0.94f});
            rect_outline(bx_p, by_p, hkw + 5.0f, hkh + 4.0f, 1.0f,
                         btn.enabled ? Vec4{0.878f, 0.722f, 0.329f, 0.56f} : Vec4{1.0f, 1.0f, 1.0f, 0.14f});
            text(bx_p + 2.5f, by_p + 2.0f, hk_scale, hk_col, hk_buf);
        } else {
            text(btn.x + btn.w - hkw - 4.0f, btn.y + 3.0f, hk_scale, hk_col, hk_buf);
        }
    }

    if (has_art) {
        const float art_sz = (btn.h >= 36.0f) ? 18.0f : ((btn.h >= 24.0f) ? 15.0f : 12.0f);
        const Vec4 art_tint = btn.enabled ? Vec4{1.0f, 1.0f, 1.0f, 1.0f}
                                          : Vec4{0.78f, 0.82f, 0.88f, 0.90f};
        if (btn.h >= 34.0f) {
            rect(btn.x + 4.0f, btn.y + 3.0f, 22.0f, 22.0f, {0.031f, 0.035f, 0.055f, 0.96f});
            rect_outline(btn.x + 4.0f, btn.y + 3.0f, 22.0f, 22.0f, 1.0f, {1.0f, 1.0f, 1.0f, 0.15f});
            art_icon(btn.x + 6.0f, btn.y + 5.0f, art_sz, btn.art_cell, art_tint);
        } else {
            art_icon(btn.x + 4.0f, btn.y + (btn.h - art_sz) * 0.5f, art_sz, btn.art_cell, art_tint);
        }
    } else if (has_icon) {
        const float icon_sz = (btn.h >= 36.0f) ? 16.0f : ((btn.h >= 24.0f) ? 13.0f : 11.0f);
        if (btn.h >= 34.0f) {
            rect(btn.x + 4.0f, btn.y + 3.0f, 22.0f, 22.0f, {0.031f, 0.035f, 0.055f, 0.96f});
            rect_outline(btn.x + 4.0f, btn.y + 3.0f, 22.0f, 22.0f, 1.0f, {1.0f, 1.0f, 1.0f, 0.15f});
            icon(btn.x + 7.0f, btn.y + 6.0f, icon_sz, btn.icon_idx, ic_col);
        } else {
            icon(btn.x + 5.0f, btn.y + (btn.h - icon_sz) * 0.5f, icon_sz, btn.icon_idx, ic_col);
        }
    }

    if (has_lbl) {
        const bool centered = btn.center_label || (!has_art && !has_icon && !has_hk);
        const float lbl_scale = (btn.h >= 34.0f) ? 1.02f : 1.02f;
        const float ty = centered
            ? (btn.y + (btn.h - text_height(lbl_scale)) * 0.5f)
            : ((btn.h >= 34.0f)
                ? (btn.y + btn.h - text_height(lbl_scale) - 4.0f)
                : (btn.y + (btn.h - text_height(lbl_scale)) * 0.5f));
        const float tx = centered
            ? (btn.x + (btn.w - text_width(btn.label, lbl_scale)) * 0.5f)
            : ((btn.h < 34.0f)
                ? (has_art ? (btn.x + 22.0f) : (has_icon ? (btn.x + 20.0f) : (btn.x + 5.0f)))
                : (btn.x + 5.0f));
        text(tx, ty, lbl_scale, fg, btn.label);
    }
}

void HudRenderer::draw_tooltip_card(float anchor_x, float anchor_y, const HudTooltipDesc& tip) noexcept {
    if (!tip.title || tip.title[0] == '\0') return;

    const bool has_costs = (tip.cost_food > 0 || tip.cost_timber > 0 || tip.cost_metal > 0 ||
                            tip.cost_oil > 0 || tip.cost_wealth > 0 || tip.cost_knowledge > 0);
    const bool has_age   = (tip.min_age > 0u);
    const bool has_hint  = (tip.role_hint != nullptr && tip.role_hint[0] != '\0');
    const bool has_dis   = (!tip.enabled && tip.disabled_reason != nullptr && tip.disabled_reason[0] != '\0');

    // Split role_hint into up to 2 clean lines (~36 chars each)
    char hint1[64]{};
    char hint2[64]{};
    if (has_hint) {
        const std::size_t len = std::strlen(tip.role_hint);
        if (len <= 36u) {
            std::snprintf(hint1, sizeof(hint1), "%s", tip.role_hint);
        } else {
            std::size_t split = 36u;
            while (split > 16u && tip.role_hint[split] != ' ') --split;
            if (tip.role_hint[split] != ' ') split = 36u;
            const std::size_t n1 = (split < sizeof(hint1) - 1u) ? split : (sizeof(hint1) - 1u);
            std::memcpy(hint1, tip.role_hint, n1);
            hint1[n1] = '\0';
            const char* rest = tip.role_hint + split;
            while (*rest == ' ') ++rest;
            std::snprintf(hint2, sizeof(hint2), "%s", rest);
        }
    }

    char cost_buf[128]{};
    if (has_costs) {
        std::size_t pos = 0u;
        auto append_cost = [&](const char* tag, i32 v) {
            if (v <= 0 || pos >= sizeof(cost_buf) - 1u) return;
            const int n = std::snprintf(cost_buf + pos, sizeof(cost_buf) - pos,
                                        "%s%s:%d", (pos > 0u ? "  " : ""), tag, v);
            if (n > 0) pos += static_cast<std::size_t>(n);
        };
        append_cost("FD", tip.cost_food);
        append_cost("TB", tip.cost_timber);
        append_cost("MT", tip.cost_metal);
        append_cost("OL", tip.cost_oil);
        append_cost("WL", tip.cost_wealth);
        append_cost("KN", tip.cost_knowledge);
    }

    float card_w = 274.0f;
    const float title_w = text_width(tip.title, 1.35f) + 74.0f;
    if (title_w > card_w) card_w = title_w;
    if (has_costs) {
        const float cw = text_width(cost_buf, 1.15f) + 22.0f;
        if (cw > card_w) card_w = cw;
    }
    if (has_hint) {
        const float hw1 = text_width(hint1, 1.10f) + 20.0f;
        const float hw2 = (hint2[0] != '\0') ? (text_width(hint2, 1.10f) + 20.0f) : 0.0f;
        if (hw1 > card_w) card_w = hw1;
        if (hw2 > card_w) card_w = hw2;
    }
    if (card_w > 340.0f) card_w = 340.0f;

    float card_h = 34.0f; // title + divider
    if (has_costs || has_age) card_h += 18.0f;
    if (has_hint)             card_h += (hint2[0] != '\0') ? 30.0f : 16.0f;
    if (has_dis)              card_h += 22.0f;
    card_h += 6.0f;

    float tx = anchor_x - card_w * 0.5f;
    float ty = anchor_y - card_h - 10.0f;
    if (tx < 8.0f) tx = 8.0f;
    if (tx + card_w > static_cast<float>(win_w_) - 8.0f) {
        tx = static_cast<float>(win_w_) - card_w - 8.0f;
    }
    if (ty < 8.0f) ty = anchor_y + 16.0f;
    if (ty + card_h > static_cast<float>(win_h_) - 8.0f) {
        ty = static_cast<float>(win_h_) - card_h - 8.0f;
    }

    const Vec4 border = has_dis ? Vec4{0.937f, 0.302f, 0.275f, 0.88f}
                                : Vec4{1.000f, 1.000f, 1.000f, 0.16f};
    panel(tx, ty, card_w, card_h, {0.031f, 0.035f, 0.055f, 0.97f}, border, 1.0f);
    rect(tx + 1.0f, ty + 1.0f, card_w - 2.0f, 1.0f,
         has_dis ? Vec4{0.937f, 0.302f, 0.275f, 0.65f} : Vec4{0.878f, 0.722f, 0.329f, 0.55f});

    float cy = ty + 8.0f;
    text(tx + 10.0f, cy, 1.32f, {0.98f, 0.93f, 0.76f, 1.0f}, tip.title);
    if (tip.hotkey && tip.hotkey[0] != '\0') {
        char hk_buf[24]{};
        std::snprintf(hk_buf, sizeof(hk_buf), "[%s]", tip.hotkey);
        const float hkw = text_width(hk_buf, 1.12f);
        text(tx + card_w - hkw - 10.0f, cy + 1.0f, 1.12f, {0.82f, 0.88f, 0.98f, 0.95f}, hk_buf);
    }
    cy += 17.0f;
    rect(tx + 8.0f, cy, card_w - 16.0f, 1.0f, {0.78f, 0.66f, 0.34f, 0.34f});
    cy += 6.0f;

    if (has_costs || has_age) {
        if (has_costs) {
            const Vec4 cost_col = tip.affordable ? Vec4{0.86f, 0.95f, 0.78f, 0.96f}
                                                 : Vec4{0.98f, 0.54f, 0.42f, 0.98f};
            text(tx + 10.0f, cy, 1.12f, cost_col, cost_buf);
        }
        if (has_age) {
            const u8 age_idx = (tip.min_age < 8u) ? tip.min_age : 7u;
            char age_buf[24]{};
            std::snprintf(age_buf, sizeof(age_buf), "AGE %s+", K_AGE_ROMAN[age_idx]);
            const float aw = text_width(age_buf, 1.05f);
            text(tx + card_w - aw - 10.0f, cy, 1.05f, {0.72f, 0.84f, 0.98f, 0.94f}, age_buf);
        }
        cy += 17.0f;
    }

    if (has_hint) {
        text(tx + 10.0f, cy, 1.08f, {0.82f, 0.86f, 0.90f, 0.94f}, hint1);
        cy += 14.0f;
        if (hint2[0] != '\0') {
            text(tx + 10.0f, cy, 1.08f, {0.82f, 0.86f, 0.90f, 0.94f}, hint2);
            cy += 14.0f;
        }
    }

    if (has_dis) {
        rect(tx + 8.0f, cy, card_w - 16.0f, 18.0f, {0.36f, 0.08f, 0.08f, 0.90f});
        rect_outline(tx + 8.0f, cy, card_w - 16.0f, 18.0f, 1.0f, {0.94f, 0.36f, 0.32f, 0.92f});
        text(tx + 14.0f, cy + 4.0f, 1.08f, {1.0f, 0.78f, 0.74f, 1.0f}, tip.disabled_reason);
    }
}

void HudRenderer::draw_production_queue(float x, float y, float w, float h,
                                        const char* building_name,
                                        const HudQueueItem* items,
                                        u32 item_count,
                                        float active_progress,
                                        u32 total_queued) noexcept {
    if (w <= 0.0f || h <= 0.0f) return;
    panel(x, y, w, h, {0.051f, 0.063f, 0.094f, 0.95f}, {1.000f, 1.000f, 1.000f, 0.13f}, 1.0f);
    rect(x + 1.0f, y + 1.0f, w - 2.0f, 1.0f, {0.878f, 0.722f, 0.329f, 0.42f});

    const float clamped_prog = (active_progress < 0.0f) ? 0.0f : ((active_progress > 1.0f) ? 1.0f : active_progress);

    char hdr[64]{};
    std::snprintf(hdr, sizeof(hdr), "%s  QUEUE %u",
                  (building_name && building_name[0] != '\0') ? building_name : "PRODUCTION",
                  total_queued);
    text(x + 8.0f, y + 6.0f, 1.15f, {0.95f, 0.88f, 0.64f, 1.0f}, hdr);

    if (item_count == 0u || !items || total_queued == 0u) {
        text(x + 8.0f, y + 24.0f, 1.08f, {0.62f, 0.68f, 0.74f, 0.85f}, "IDLE - SELECT UNIT TO TRAIN");
        return;
    }

    // Radial progress timer + active icon on the left
    const float r_cx = x + 26.0f;
    const float r_cy = y + h * 0.5f + 7.0f;
    const float r_rad = 15.0f;
    ring(r_cx, r_cy, r_rad, r_rad, 3.0f, 0.16f, {0.30f, 0.36f, 0.44f, 0.85f});
    if (clamped_prog > 0.01f) {
        const float inner_r = 4.0f + (r_rad - 4.0f) * clamped_prog;
        ring(r_cx, r_cy, inner_r, inner_r, 2.5f, 0.26f, {0.36f, 0.92f, 0.52f, 0.96f});
    }
    if (items[0].icon_idx < 32u && has_msdf_atlas()) {
        icon(r_cx - 8.0f, r_cy - 8.0f, 16.0f, items[0].icon_idx, {0.98f, 0.95f, 0.84f, 1.0f});
    }

    // Active item label + percentage + segmented linear bar
    const float bx = x + 48.0f;
    const float bw = w - 56.0f;
    char pct[48]{};
    std::snprintf(pct, sizeof(pct), "%s %u%%",
                  (items[0].label && items[0].label[0] != '\0') ? items[0].label : "TRAINING",
                  static_cast<unsigned>(clamped_prog * 100.0f));
    text(bx, y + 21.0f, 1.08f, {0.92f, 0.96f, 0.94f, 1.0f}, pct);

    const float bar_y = y + 34.0f;
    const float bar_h = 6.0f;
    rect(bx, bar_y, bw, bar_h, {0.06f, 0.09f, 0.14f, 0.95f});
    rect(bx, bar_y, bw * clamped_prog, bar_h, {0.34f, 0.88f, 0.50f, 0.96f});
    rect_outline(bx, bar_y, bw, bar_h, 1.0f, {0.62f, 0.72f, 0.80f, 0.65f});

    // Queued item icons row (up to 5 slots)
    const u32 max_slots = (item_count < 5u) ? item_count : 5u;
    const float slot_sz = 18.0f;
    const float slot_y  = y + 44.0f;
    if (slot_y + slot_sz <= y + h - 3.0f) {
        for (u32 i = 0u; i < max_slots; ++i) {
            const float sx = bx + static_cast<float>(i) * (slot_sz + 4.0f);
            if (sx + slot_sz > x + w - 6.0f) break;
            const bool is_head = (i == 0u);
            rect(sx, slot_y, slot_sz, slot_sz,
                 is_head ? Vec4{0.14f, 0.24f, 0.18f, 0.95f} : Vec4{0.08f, 0.11f, 0.16f, 0.90f});
            rect_outline(sx, slot_y, slot_sz, slot_sz, 1.0f,
                         is_head ? Vec4{0.42f, 0.92f, 0.56f, 0.95f} : Vec4{0.42f, 0.50f, 0.60f, 0.75f});
            if (items[i].icon_idx < 32u && has_msdf_atlas()) {
                icon(sx + 2.0f, slot_y + 2.0f, slot_sz - 4.0f, items[i].icon_idx, {0.94f, 0.90f, 0.78f, 0.95f});
            }
            if (items[i].count > 1u) {
                char cnt[8]{};
                std::snprintf(cnt, sizeof(cnt), "%u", static_cast<unsigned>(items[i].count));
                text(sx + slot_sz - 7.0f, slot_y + slot_sz - 8.0f, 0.85f, {1.0f, 0.95f, 0.65f, 1.0f}, cnt);
            }
        }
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
    if (art_icons_tex_.id() != 0u) {
        glBindTextureUnit(TEX_HUD_ART, art_icons_tex_.id());
    }
    if (title_art_tex_.id() != 0u) {
        glBindTextureUnit(TEX_HUD_TITLE, title_art_tex_.id());
    }
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_SSBO_HUD_QUADS, quad_ssbo_.id());

    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, static_cast<GLsizei>(count_));

    glDisable(GL_BLEND);
    glUseProgram(0);
}

} // namespace ron::render
