#include "render/postfx_system.hpp"
#include "render/gl_state.hpp"
#include <algorithm>

namespace ron::render {

bool PostFxSystem::init(VramLedger& ledger, u32 width, u32 height) noexcept {
    destroy();
    if (width == 0 || height == 0) return false;

    width_ = width;
    height_ = height;
    bloom_w_ = std::max(1u, width / 2u);
    bloom_h_ = std::max(1u, height / 2u);
    bloom_mips_ = std::min(VFX_BLOOM_MIPS, mip_count(bloom_w_, bloom_h_));
    if (bloom_mips_ == 0) bloom_mips_ = 1u;

    // 2x 5-mip R11G11B10F bloom chains (~5.27 MiB @ 1080p in VramCat::PostFx)
    if (!bloom_down_.create_2d(ledger, VramCat::PostFx, "postfx_bloom_down",
                               TexFmt::R11G11B10F, bloom_w_, bloom_h_, bloom_mips_) ||
        !bloom_up_.create_2d(ledger, VramCat::PostFx, "postfx_bloom_up",
                             TexFmt::R11G11B10F, bloom_w_, bloom_h_, bloom_mips_)) {
        destroy();
        return false;
    }

    for (u32 tex_id : {bloom_down_.id(), bloom_up_.id()}) {
        glTextureParameteri(tex_id, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
        glTextureParameteri(tex_id, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(tex_id, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(tex_id, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    cpu_ubo_ = TonemapUbo{};
    cpu_ubo_.exposure = 1.5f;
    cpu_ubo_.bloom_intensity = 0.08f;
    cpu_ubo_.bloom_threshold = 1.0f;
    cpu_ubo_.bloom_knee = 0.5f;
    cpu_ubo_.dither_strength = 1.0f;
    cpu_ubo_.bloom_radius = 1.0f;
    cpu_ubo_.flags = TONEMAP_FLAG_BLOOM | TONEMAP_FLAG_ACES | TONEMAP_FLAG_DITHER;
    cpu_ubo_.screen_w = width_;
    cpu_ubo_.screen_h = height_;
    cpu_ubo_.inv_screen_w = 1.0f / static_cast<float>(width_);
    cpu_ubo_.inv_screen_h = 1.0f / static_cast<float>(height_);

    if (!tonemap_ubo_.create(ledger, VramCat::PostFx, "postfx_tonemap_ubo",
                             sizeof(TonemapUbo), &cpu_ubo_, GL_DYNAMIC_STORAGE_BIT)) {
        destroy();
        return false;
    }

    return true;
}

void PostFxSystem::destroy() noexcept {
    tonemap_ubo_.destroy();
    bloom_up_.destroy();
    bloom_down_.destroy();
    width_ = 0;
    height_ = 0;
    bloom_w_ = 0;
    bloom_h_ = 0;
    bloom_mips_ = 0;
}

void PostFxSystem::set_params(float exposure, float bloom_intensity, float bloom_threshold,
                              float bloom_knee, float dither_strength, u32 flags,
                              float bloom_radius) noexcept {
    cpu_ubo_.exposure = exposure;
    cpu_ubo_.bloom_intensity = bloom_intensity;
    cpu_ubo_.bloom_threshold = bloom_threshold;
    cpu_ubo_.bloom_knee = bloom_knee;
    cpu_ubo_.dither_strength = dither_strength;
    cpu_ubo_.bloom_radius = bloom_radius;
    cpu_ubo_.flags = flags;
}

void PostFxSystem::run_bloom(u32 hdr_tex, const ShaderLibrary& shaders) noexcept {
    if (hdr_tex == 0 || bloom_down_.id() == 0 || bloom_up_.id() == 0) return;

    glNamedBufferSubData(tonemap_ubo_.id(), 0, sizeof(TonemapUbo), &cpu_ubo_);
    glBindBufferBase(GL_UNIFORM_BUFFER, BIND_UBO_TONEMAP, tonemap_ubo_.id());

    // 1. Karis prefilter: HDR -> bloom_down mip 0
    const u32 prefilter_prog = shaders.program(ProgramId::BloomPrefilter);
    if (prefilter_prog != 0) {
        glUseProgram(prefilter_prog);
        glBindTextureUnit(TEX_HDR, hdr_tex);
        glBindImageTexture(IMG_BLOOM_DST, bloom_down_.id(), 0, GL_FALSE, 0,
                           GL_WRITE_ONLY, GL_R11F_G11F_B10F);
        glUniform2i(0, static_cast<GLint>(bloom_w_), static_cast<GLint>(bloom_h_));
        glUniform2f(1, 1.0f / static_cast<float>(width_), 1.0f / static_cast<float>(height_));
        glDispatchCompute((bloom_w_ + 7u) / 8u, (bloom_h_ + 7u) / 8u, 1u);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    }

    // 2. 13-tap CoD downsample: bloom_down mip i-1 -> bloom_down mip i
    const u32 down_prog = shaders.program(ProgramId::BloomDown);
    if (down_prog != 0) {
        glUseProgram(down_prog);
        glBindTextureUnit(TEX_BLOOM_SRC, bloom_down_.id());
        for (u32 i = 1u; i < bloom_mips_; ++i) {
            const u32 src_w = std::max(1u, bloom_w_ >> (i - 1u));
            const u32 src_h = std::max(1u, bloom_h_ >> (i - 1u));
            const u32 dst_w = std::max(1u, bloom_w_ >> i);
            const u32 dst_h = std::max(1u, bloom_h_ >> i);

            glBindImageTexture(IMG_BLOOM_DST, bloom_down_.id(), static_cast<GLint>(i), GL_FALSE, 0,
                               GL_WRITE_ONLY, GL_R11F_G11F_B10F);
            glUniform2i(0, static_cast<GLint>(dst_w), static_cast<GLint>(dst_h));
            glUniform2f(1, 1.0f / static_cast<float>(src_w), 1.0f / static_cast<float>(src_h));
            glUniform1f(2, static_cast<float>(i - 1u));
            glDispatchCompute((dst_w + 7u) / 8u, (dst_h + 7u) / 8u, 1u);
            glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        }
    }

    // 3. 9-tap tent upsample across separate down/up chains (zero read/write hazard)
    const u32 up_prog = shaders.program(ProgramId::BloomUp);
    if (up_prog != 0 && bloom_mips_ > 1u) {
        glUseProgram(up_prog);
        glBindTextureUnit(TEX_HDR, bloom_down_.id());
        for (u32 step = bloom_mips_ - 1u; step > 0u; --step) {
            const u32 src_mip = step;
            const u32 dst_mip = step - 1u;
            const u32 src_w = std::max(1u, bloom_w_ >> src_mip);
            const u32 src_h = std::max(1u, bloom_h_ >> src_mip);
            const u32 dst_w = std::max(1u, bloom_w_ >> dst_mip);
            const u32 dst_h = std::max(1u, bloom_h_ >> dst_mip);

            const u32 src_tex = (step == bloom_mips_ - 1u) ? bloom_down_.id() : bloom_up_.id();
            glBindTextureUnit(TEX_BLOOM_SRC, src_tex);
            glBindImageTexture(IMG_BLOOM_DST, bloom_up_.id(), static_cast<GLint>(dst_mip), GL_FALSE, 0,
                               GL_WRITE_ONLY, GL_R11F_G11F_B10F);
            glUniform2i(0, static_cast<GLint>(dst_w), static_cast<GLint>(dst_h));
            glUniform2f(1, 1.0f / static_cast<float>(src_w), 1.0f / static_cast<float>(src_h));
            glUniform1f(2, static_cast<float>(src_mip));
            glUniform1f(3, static_cast<float>(dst_mip));
            glUniform1f(4, cpu_ubo_.bloom_radius);
            glDispatchCompute((dst_w + 7u) / 8u, (dst_h + 7u) / 8u, 1u);
            glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
        }
    }

    glUseProgram(0);
}

void PostFxSystem::present_aces(u32 hdr_tex, u32 dst_fbo, u32 dst_w, u32 dst_h,
                                const ShaderLibrary& shaders) noexcept {
    const u32 prog = shaders.program(ProgramId::TonemapAces);
    if (prog == 0 || hdr_tex == 0) return;

    cpu_ubo_.screen_w = dst_w;
    cpu_ubo_.screen_h = dst_h;
    cpu_ubo_.inv_screen_w = (dst_w > 0u) ? (1.0f / static_cast<float>(dst_w)) : 0.0f;
    cpu_ubo_.inv_screen_h = (dst_h > 0u) ? (1.0f / static_cast<float>(dst_h)) : 0.0f;
    glNamedBufferSubData(tonemap_ubo_.id(), 0, sizeof(TonemapUbo), &cpu_ubo_);

    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);

    glBindFramebuffer(GL_FRAMEBUFFER, dst_fbo);
    glViewport(0, 0, static_cast<GLsizei>(dst_w), static_cast<GLsizei>(dst_h));

    glUseProgram(prog);
    glBindBufferBase(GL_UNIFORM_BUFFER, BIND_UBO_TONEMAP, tonemap_ubo_.id());
    glBindTextureUnit(TEX_HDR, hdr_tex);
    const u32 bloom_src = (bloom_mips_ > 1u) ? bloom_up_.id() : bloom_down_.id();
    glBindTextureUnit(TEX_BLOOM_SRC, bloom_src);

    draw_fullscreen_triangle();

    glUseProgram(0);
}

} // namespace ron::render
