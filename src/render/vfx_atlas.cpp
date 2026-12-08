#include "render/vfx_atlas.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace ron::render {

bool VfxAtlas::init(VramLedger& ledger) noexcept {
    destroy();

    if (!tex_.create_2d_array(ledger, VramCat::VfxAtlas, "vfx_atlas_256x8",
                              TexFmt::RGBA8, WIDTH, HEIGHT, LAYERS, MIPS)) {
        return false;
    }

    std::vector<u8> layer_rgba(static_cast<usize>(WIDTH) * HEIGHT * 4u);

    for (u32 layer = 0; layer < LAYERS; ++layer) {
        for (u32 y = 0; y < HEIGHT; ++y) {
            const float ny = (static_cast<float>(y) + 0.5f) / static_cast<float>(HEIGHT) * 2.0f - 1.0f;
            for (u32 x = 0; x < WIDTH; ++x) {
                const float nx = (static_cast<float>(x) + 0.5f) / static_cast<float>(WIDTH) * 2.0f - 1.0f;
                const float r = std::sqrt(nx * nx + ny * ny);
                const float ang = std::atan2(ny, nx);

                float alpha = 0.0f;
                switch (layer) {
                    case 0: { // Soft radial glow
                        float t = std::clamp(1.0f - r, 0.0f, 1.0f);
                        alpha = t * t;
                        break;
                    }
                    case 1: { // Sharp spark core
                        float t = std::clamp(1.0f - r, 0.0f, 1.0f);
                        alpha = t * t * t * t;
                        break;
                    }
                    case 2: { // Puff / smoke cloud
                        float lobe = 0.85f + 0.15f * std::sin(ang * 5.0f) * std::cos(r * 6.0f);
                        float t = std::clamp(1.0f - r / lobe, 0.0f, 1.0f);
                        alpha = t * t * (3.0f - 2.0f * t);
                        break;
                    }
                    case 3: { // Shockwave ring
                        float ring = std::exp(-((r - 0.72f) * (r - 0.72f)) / 0.018f);
                        alpha = (r < 0.98f) ? ring : 0.0f;
                        break;
                    }
                    case 4: { // Flame wisp
                        float flame_r = std::sqrt(nx * nx * 1.4f + (ny + 0.15f) * (ny + 0.15f));
                        float t = std::clamp(1.0f - flame_r, 0.0f, 1.0f);
                        alpha = t * t * (0.75f + 0.25f * std::sin(ang * 3.0f + r * 4.0f));
                        break;
                    }
                    case 5: { // Muzzle flash star
                        float star = 0.55f + 0.45f * std::abs(std::cos(ang * 2.0f));
                        float t = std::clamp(1.0f - r / star, 0.0f, 1.0f);
                        alpha = t * t;
                        break;
                    }
                    case 6: { // Water splash spray
                        float spray = 0.75f + 0.25f * std::sin(ang * 7.0f);
                        float t = std::clamp(1.0f - r / spray, 0.0f, 1.0f);
                        alpha = t * t;
                        break;
                    }
                    default: { // Solid rounded ember / debris
                        float t = std::clamp((0.8f - r) * 5.0f, 0.0f, 1.0f);
                        alpha = t;
                        break;
                    }
                }

                alpha = std::clamp(alpha, 0.0f, 1.0f);
                const u8 a8 = static_cast<u8>(std::round(alpha * 255.0f));
                const usize o = (static_cast<usize>(y) * WIDTH + x) * 4u;
                layer_rgba[o + 0] = 255u;
                layer_rgba[o + 1] = 255u;
                layer_rgba[o + 2] = 255u;
                layer_rgba[o + 3] = a8;
            }
        }
        tex_.upload_level(0, layer, layer_rgba.data(), layer_rgba.size());
    }

    glGenerateTextureMipmap(tex_.id());
    glTextureParameteri(tex_.id(), GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(tex_.id(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(tex_.id(), GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(tex_.id(), GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    return true;
}

void VfxAtlas::bind(u32 unit) const noexcept {
    if (tex_.id() != 0) {
        glBindTextureUnit(unit, tex_.id());
    }
}

void VfxAtlas::destroy() noexcept {
    tex_.destroy();
}

} // namespace ron::render
