#pragma once

#include "core/types.hpp"
#include "render/gl_objects.hpp"
#include "render/gl_bindings.hpp"

namespace ron::render {

// 256x256x8 (9 mips) RGBA8 procedural VFX sprite array (~2.67 MiB in VramCat::VfxAtlas)
class VfxAtlas {
public:
    static constexpr u32 WIDTH  = 256u;
    static constexpr u32 HEIGHT = 256u;
    static constexpr u32 LAYERS = 8u;
    static constexpr u32 MIPS   = 9u;

    VfxAtlas() noexcept = default;
    ~VfxAtlas() noexcept { destroy(); }

    VfxAtlas(const VfxAtlas&) = delete;
    VfxAtlas& operator=(const VfxAtlas&) = delete;
    VfxAtlas(VfxAtlas&&) = delete;
    VfxAtlas& operator=(VfxAtlas&&) = delete;

    bool init(VramLedger& ledger) noexcept;
    void bind(u32 unit = TEX_VFX_ATLAS) const noexcept;
    void destroy() noexcept;

    u32 texture_id() const noexcept { return tex_.id(); }
    const GpuTexture& texture() const noexcept { return tex_; }
    bool is_valid() const noexcept { return tex_.id() != 0; }

private:
    GpuTexture tex_;
};

} // namespace ron::render
