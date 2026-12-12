#pragma once

#include "core/types.hpp"
#include "assets/texture_data.hpp"
#include "render/gl_objects.hpp"
#include "render/gl_bindings.hpp"

namespace ron::render {

// VFX sprite atlas (slot TEX_VFX_ATLAS = 23, VramCat::VfxAtlas <= 32 MiB):
// - Production path: pre-baked 2048x2048 BC3 (4 mips, ~5.31 MiB) 4x4 effect x 4x4 flipbook from textures_2026.tex26
// - Isolated test fallback: procedural 256x256x8 RGBA8 (9 mips, ~2.67 MiB)
class VfxAtlas {
public:
    static constexpr u32 WIDTH  = 256u;
    static constexpr u32 HEIGHT = 256u;
    static constexpr u32 LAYERS = 8u;
    static constexpr u32 MIPS   = 9u;

    static constexpr u32 TEX26_WIDTH  = 2048u;
    static constexpr u32 TEX26_HEIGHT = 2048u;

    VfxAtlas() noexcept = default;
    ~VfxAtlas() noexcept { destroy(); }

    VfxAtlas(const VfxAtlas&) = delete;
    VfxAtlas& operator=(const VfxAtlas&) = delete;
    VfxAtlas(VfxAtlas&&) = delete;
    VfxAtlas& operator=(VfxAtlas&&) = delete;

    // Procedural 256x256x8 RGBA8 fallback (used in isolated headless unit tests without .tex26)
    bool init(VramLedger& ledger) noexcept;

    // Production 2048x2048 BC3 flipbook upload from textures_2026.tex26 ("vfx_atlas")
    bool init_from_tex26(VramLedger& ledger, const assets::TextureData& tex26) noexcept;

    void bind(u32 unit = TEX_VFX_ATLAS) const noexcept;
    void destroy() noexcept;

    u32 texture_id() const noexcept { return tex_.id(); }
    const GpuTexture& texture() const noexcept { return tex_; }
    bool is_valid() const noexcept { return tex_.id() != 0; }
    bool is_tex26_flipbook() const noexcept { return is_tex26_flipbook_; }
    u32 width() const noexcept { return tex_.width(); }
    u32 height() const noexcept { return tex_.height(); }
    u32 layers() const noexcept { return tex_.layers(); }
    u32 mips() const noexcept { return tex_.mips(); }

private:
    GpuTexture tex_;
    bool is_tex26_flipbook_{false};
};

} // namespace ron::render
