#pragma once

#include "core/types.hpp"
#include "render/gl_objects.hpp"
#include "render/gl_bindings.hpp"
#include "render/vfx_types.hpp"
#include "render/shader_library.hpp"

namespace ron::render {

class PostFxSystem {
public:
    PostFxSystem() noexcept = default;
    ~PostFxSystem() noexcept { destroy(); }

    PostFxSystem(const PostFxSystem&) = delete;
    PostFxSystem& operator=(const PostFxSystem&) = delete;
    PostFxSystem(PostFxSystem&&) = delete;
    PostFxSystem& operator=(PostFxSystem&&) = delete;

    bool init(VramLedger& ledger, u32 width, u32 height) noexcept;
    void destroy() noexcept;

    void set_params(float exposure, float bloom_intensity, float bloom_threshold,
                    float bloom_knee, float dither_strength, u32 flags,
                    float bloom_radius = 1.0f) noexcept;

    // 5-mip R11G11B10F Karis prefilter + 13-tap CoD downsample + 9-tap tent upsample
    void run_bloom(u32 hdr_tex, const ShaderLibrary& shaders) noexcept;

    // ProgramId::TonemapAces (Exposure + Bloom + Stephen Hill ACES + IGN dither + IEC sRGB)
    void present_aces(u32 hdr_tex, u32 dst_fbo, u32 dst_w, u32 dst_h,
                      const ShaderLibrary& shaders) noexcept;

    u32 width() const noexcept { return width_; }
    u32 height() const noexcept { return height_; }
    u32 bloom_mips() const noexcept { return bloom_mips_; }
    u32 bloom_down_id() const noexcept { return bloom_down_.id(); }
    u32 bloom_up_id() const noexcept { return bloom_up_.id(); }
    const TonemapUbo& cpu_ubo() const noexcept { return cpu_ubo_; }

private:
    u32 width_{0};
    u32 height_{0};
    u32 bloom_w_{0};
    u32 bloom_h_{0};
    u32 bloom_mips_{0};

    GpuTexture bloom_down_;
    GpuTexture bloom_up_;
    GpuBuffer  tonemap_ubo_;
    TonemapUbo cpu_ubo_{};
};

} // namespace ron::render
