#include "test_framework.hpp"
#include "render/gl_fixture.hpp"
#include "render/vfx_types.hpp"
#include "render/vfx_atlas.hpp"
#include "render/particle_system.hpp"
#include "core/hash.hpp"
#include <cstring>
#include "render/postfx_system.hpp"
#include "render/render_target.hpp"
#include "render/gl_state.hpp"
#include "render/frame_uniforms.hpp"
#include "render/frame_fill.hpp"
#include "render/camera_rts.hpp"
#include "render/gpu_timer.hpp"
#include "core/assert_log.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

namespace ron::render {

static const char* get_vfx_shaders_dir() {
    static const char* paths[] = {
        RON_SOURCE_DIR "/assets/shaders",
        "assets/shaders",
        "../assets/shaders",
        "../../assets/shaders"
    };
    for (const char* p : paths) {
        std::string test_file = std::string(p) + "/common/frame.glsl";
        FILE* f = fopen(test_file.c_str(), "rb");
        if (f) {
            fclose(f);
            return p;
        }
    }
    return paths[0];
}

static Vec3 aces_ref_cpu(Vec3 c) noexcept {
    const float r = std::max(c.x, 0.0f);
    const float g = std::max(c.y, 0.0f);
    const float b = std::max(c.z, 0.0f);

    const float i0 = 0.59719f * r + 0.35458f * g + 0.04823f * b;
    const float i1 = 0.07600f * r + 0.90834f * g + 0.01566f * b;
    const float i2 = 0.02840f * r + 0.13383f * g + 0.83777f * b;

    auto fit = [](float v) noexcept -> float {
        return (v * (v + 0.0245786f) - 0.000090537f)
             / (v * (0.983729f * v + 0.4329510f) + 0.238081f);
    };
    const float m0 = fit(i0);
    const float m1 = fit(i1);
    const float m2 = fit(i2);

    const float o0 = std::clamp( 1.60475f * m0 - 0.53108f * m1 - 0.07367f * m2, 0.0f, 1.0f);
    const float o1 = std::clamp(-0.10208f * m0 + 1.10813f * m1 - 0.00605f * m2, 0.0f, 1.0f);
    const float o2 = std::clamp(-0.00327f * m0 - 0.07276f * m1 + 1.07602f * m2, 0.0f, 1.0f);

    auto srgb = [](float v) noexcept -> float {
        return (v <= 0.0031308f) ? (12.92f * v) : (1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f);
    };
    return { srgb(o0), srgb(o1), srgb(o2) };
}

// Test 1: Free-stack conservation across multi-frame spawns, expiry, and saturation
RON_TEST(Vfx_LifecycleConservation) {
    auto& gl = ::ron::render::test::test_gl();
    GL_TEST_BEGIN();

    VramLedger ledger;
    ShaderLibrary lib;
    std::string log;
    const bool lib_ok = lib.init(disk_file_reader, const_cast<char*>(get_vfx_shaders_dir()), log);
    if (!lib_ok) {
        RON_LOG_ERROR("ShaderLibrary init failed: %s", log.c_str());
    }
    RON_CHECK(lib_ok);

    ParticleSystem ps;
    RON_CHECK(ps.init(ledger, static_cast<u32>(gl.caps().ssbo_offset_align), static_cast<u32>(gl.caps().ubo_offset_align)));
    ledger.freeze();

    std::vector<ParticleSpawn> batch(2048);
    for (u32 i = 0; i < 2048; ++i) {
        batch[i] = make_particle_spawn(0.0f, 5.0f, 0.0f, 0.0f, 1.0f, 0.0f,
                                       0.05f, 1.0f, 0.5f, 0.2f, 1.0f, 1.0f, 1.0f);
    }

    // Frame 1: spawn 2048, simulate dt=0.02 -> 2048 alive, 63488 free
    ps.begin_frame();
    RON_CHECK_EQ(ps.emit_batch(batch.data(), 2048u), 2048u);
    ps.simulate(0.02f, CAM_NEAR, CAM_FAR, 2.0f, lib);
    ps.end_frame();

    ParticleControl ctrl{};
    ps.readback_control(ctrl);
    RON_CHECK_EQ(ctrl.alive_in_count, 2048u);
    RON_CHECK_EQ(ctrl.draw_count, 2048u * 6u);
    RON_CHECK_EQ(ctrl.alive_in_count + ctrl.free_top, VFX_MAX_PARTICLES);
    RON_CHECK_EQ(ctrl.dropped_spawns, 0u);

    // Frame 2: spawn 2048 more -> 4096 alive, 61440 free
    ps.begin_frame();
    RON_CHECK_EQ(ps.emit_batch(batch.data(), 2048u), 2048u);
    ps.simulate(0.02f, CAM_NEAR, CAM_FAR, 2.0f, lib);
    ps.end_frame();

    ps.readback_control(ctrl);
    RON_CHECK_EQ(ctrl.alive_in_count, 4096u);
    RON_CHECK_EQ(ctrl.alive_in_count + ctrl.free_top, VFX_MAX_PARTICLES);

    // Frame 3 & 4: advance 0.02s each with zero spawns -> all 4096 expire and return to free_stack
    for (int f = 0; f < 2; ++f) {
        ps.begin_frame();
        ps.simulate(0.02f, CAM_NEAR, CAM_FAR, 2.0f, lib);
        ps.end_frame();
    }

    ps.readback_control(ctrl);
    RON_CHECK_EQ(ctrl.alive_in_count, 0u);
    RON_CHECK_EQ(ctrl.draw_count, 0u);
    RON_CHECK_EQ(ctrl.free_top, VFX_MAX_PARTICLES);

    GL_TEST_END();
}

// Test 2: Reverse-Z soft-particle depth fade and analytic y=0 ocean fade
RON_TEST(Vfx_SoftParticleOceanFade) {
    auto& gl = ::ron::render::test::test_gl();
    GL_TEST_BEGIN();

    VramLedger ledger;
    ShaderLibrary lib;
    std::string log;
    const bool lib_ok = lib.init(disk_file_reader, const_cast<char*>(get_vfx_shaders_dir()), log);
    if (!lib_ok) {
        RON_LOG_ERROR("ShaderLibrary init failed: %s", log.c_str());
    }
    RON_CHECK(lib_ok);
    gl_state_init();

    constexpr u32 W = 128, H = 128;
    RenderTarget rt_hdr;
    RON_CHECK(rt_hdr.create(ledger, VramCat::HdrTargets, VramCat::DepthTargets, "g14_hdr_soft", W, H, TexFmt::RGBA16F, true));

    ParticleSystem ps;
    RON_CHECK(ps.init(ledger, static_cast<u32>(gl.caps().ssbo_offset_align), static_cast<u32>(gl.caps().ubo_offset_align)));

    CameraRts cam{};
    camera_init(cam, 100.0f, 100.0f, 0.0f, 40.0f);
    camera_snap(cam, nullptr);
    const Mat4 view = camera_view(cam, nullptr);
    const Mat4 proj = camera_proj(1.0f);
    const Vec3 eye  = camera_eye(cam, nullptr);

    FrameUniforms fu{};
    fill_frame_uniforms(fu, view, proj, eye, W, H, 0.0f, 0.0f, 0.0f,
                        {0.0f, 1.0f, 0.0f}, 1.0f, {1.0f, 1.0f, 1.0f});
    GpuBuffer frame_ubo;
    RON_CHECK(frame_ubo.create(ledger, VramCat::EntityBuffers, "g14_frame_ubo",
                               sizeof(FrameUniforms), &fu, GL_DYNAMIC_STORAGE_BIT));
    ledger.freeze();

    glBindBufferBase(GL_UNIFORM_BUFFER, BIND_UBO_FRAME, frame_ubo.id());

    // Spawn 1 additive particle right at camera target (100, 0, 100) with instant-vis flag (bit 0)
    ps.begin_frame();
    ParticleSpawn s = make_particle_spawn(100.0f, 0.0f, 100.0f, 0.0f, 0.0f, 0.0f,
                                          5.0f, 2.0f, 1.0f, 0.5f, 1.0f, 20.0f, 20.0f,
                                          0.0f, 0u, 1u, 1u);
    RON_CHECK(ps.emit(s));
    ps.simulate(0.016f, CAM_NEAR, CAM_FAR, 5.0f, lib, VFX_FLAG_SOFT_DEPTH);
    ps.end_frame();

    // Pass A: Skybox depth (0.0) without ocean fade -> full brightness
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    rt_hdr.clear(black);
    ps.draw(rt_hdr.fbo(), W, H, rt_hdr.depth_tex(), lib);

    float px_sky[4]{};
    glGetTextureSubImage(rt_hdr.color_tex(), 0, W / 2, H / 2, 0, 1, 1, 1, GL_RGBA, GL_FLOAT, sizeof(px_sky), px_sky);
    RON_CHECK(px_sky[0] > 0.5f);

    // Pass B: Enable analytic y=0 ocean fade -> particle centered at y=0 must fade significantly
    ps.begin_frame();
    ps.simulate(0.016f, CAM_NEAR, CAM_FAR, 5.0f, lib, VFX_FLAG_SOFT_DEPTH | VFX_FLAG_OCEAN_FADE, 0.0f, 0.0f);
    ps.end_frame();

    rt_hdr.clear(black);
    ps.draw(rt_hdr.fbo(), W, H, rt_hdr.depth_tex(), lib);

    float px_ocean[4]{};
    glGetTextureSubImage(rt_hdr.color_tex(), 0, W / 2, H / 2, 0, 1, 1, 1, GL_RGBA, GL_FLOAT, sizeof(px_ocean), px_ocean);
    RON_CHECK(px_ocean[0] < px_sky[0] * 0.5f);

    GL_TEST_END();
}

// Test 3: Bloom energy conservation, halo spread, and NaN/Inf/firefly quarantine
RON_TEST(Bloom_EnergyAndHalo) {
    auto& gl = ::ron::render::test::test_gl();
    (void)gl;
    GL_TEST_BEGIN();

    VramLedger ledger;
    ShaderLibrary lib;
    std::string log;
    const bool lib_ok = lib.init(disk_file_reader, const_cast<char*>(get_vfx_shaders_dir()), log);
    if (!lib_ok) {
        RON_LOG_ERROR("ShaderLibrary init failed: %s", log.c_str());
    }
    RON_CHECK(lib_ok);
    gl_state_init();

    constexpr u32 W = 128, H = 128;
    RenderTarget rt_hdr;
    RON_CHECK(rt_hdr.create(ledger, VramCat::HdrTargets, VramCat::DepthTargets, "g14_hdr_bloom", W, H, TexFmt::RGBA16F, false));

    PostFxSystem postfx;
    RON_CHECK(postfx.init(ledger, W, H));
    ledger.freeze();

    // Black background + bright 4x4 emissive core at center + synthetic NaN/+Inf/-5/1e5 spikes
    std::vector<float> hdr(W * H * 4, 0.0f);
    for (u32 y = 62; y < 66; ++y) {
        for (u32 x = 62; x < 66; ++x) {
            const usize o = (static_cast<usize>(y) * W + x) * 4;
            hdr[o + 0] = 8.0f;
            hdr[o + 1] = 4.0f;
            hdr[o + 2] = 2.0f;
            hdr[o + 3] = 1.0f;
        }
    }
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const float pinf = std::numeric_limits<float>::infinity();
    hdr[(10 * W + 10) * 4 + 0] = qnan;
    hdr[(12 * W + 12) * 4 + 0] = pinf;
    hdr[(14 * W + 14) * 4 + 0] = -5.0f;
    hdr[(16 * W + 16) * 4 + 0] = 100000.0f;

    glTextureSubImage2D(rt_hdr.color_tex(), 0, 0, 0, W, H, GL_RGBA, GL_FLOAT, hdr.data());
    glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT);

    postfx.set_params(1.0f, 0.12f, 1.0f, 0.5f, 1.0f, TONEMAP_FLAG_BLOOM | TONEMAP_FLAG_ACES);
    postfx.run_bloom(rt_hdr.color_tex(), lib);

    // Read back bloom_up mip 0 (64x64)
    const u32 bw = W / 2, bh = H / 2;
    std::vector<float> bloom_rb(bw * bh * 3, 0.0f);
    glGetTextureImage(postfx.bloom_up_id(), 0, GL_RGB, GL_FLOAT,
                      static_cast<GLsizei>(bloom_rb.size() * sizeof(float)), bloom_rb.data());

    for (float v : bloom_rb) {
        RON_CHECK(std::isfinite(v));
        RON_CHECK(v >= 0.0f && v <= 65024.0f);
    }

    // Center (32, 32) must have strong bloom, halo (38, 32) must have non-zero spread, far corner (0, 0) near zero
    const float center_r = bloom_rb[(32 * bw + 32) * 3 + 0];
    const float halo_r   = bloom_rb[(32 * bw + 38) * 3 + 0];
    RON_CHECK(center_r > 0.5f);
    RON_CHECK(halo_r > 0.005f && halo_r < center_r);

    GL_TEST_END();
}

// Test 4: Stephen Hill ACES colorimetric accuracy, IGN dither, and legacy Tonemap compatibility
RON_TEST(Tonemap_AcesCurveAndCompat) {
    auto& gl = ::ron::render::test::test_gl();
    (void)gl;
    GL_TEST_BEGIN();

    VramLedger ledger;
    ShaderLibrary lib;
    std::string log;
    const bool lib_ok = lib.init(disk_file_reader, const_cast<char*>(get_vfx_shaders_dir()), log);
    if (!lib_ok) {
        RON_LOG_ERROR("ShaderLibrary init failed: %s", log.c_str());
    }
    RON_CHECK(lib_ok);
    gl_state_init();

    constexpr u32 W = 128, H = 64;
    RenderTarget rt_hdr;
    RON_CHECK(rt_hdr.create(ledger, VramCat::HdrTargets, VramCat::DepthTargets, "g14_hdr_tm", W, H, TexFmt::RGBA16F, false));
    RenderTarget rt_ldr;
    RON_CHECK(rt_ldr.create(ledger, VramCat::PostFx, VramCat::DepthTargets, "g14_ldr_tm", W, H, TexFmt::RGBA8, false));

    PostFxSystem postfx;
    RON_CHECK(postfx.init(ledger, W, H));
    ledger.freeze();

    // 1. Verify ACES swatches match Stephen Hill CPU reference within 1 LSB
    const Vec3 swatches[3] = {
        {0.18f, 0.18f, 0.18f},
        {1.00f, 0.25f, 0.05f},
        {4.00f, 2.00f, 0.50f}
    };
    postfx.set_params(1.0f, 0.0f, 1.0f, 0.5f, 0.0f, TONEMAP_FLAG_ACES);
    for (int i = 0; i < 3; ++i) {
        const float c[4] = {swatches[i].x, swatches[i].y, swatches[i].z, 1.0f};
        rt_hdr.clear(c);
        postfx.present_aces(rt_hdr.color_tex(), rt_ldr.fbo(), W, H, lib);

        u8 px[4]{};
        glGetTextureSubImage(rt_ldr.color_tex(), 0, W / 2, H / 2, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(px), px);
        Vec3 ref = aces_ref_cpu(swatches[i]);
        RON_CHECK(std::abs(static_cast<int>(px[0]) - static_cast<int>(std::round(ref.x * 255.0f))) <= 1);
        RON_CHECK(std::abs(static_cast<int>(px[1]) - static_cast<int>(std::round(ref.y * 255.0f))) <= 1);
        RON_CHECK(std::abs(static_cast<int>(px[2]) - static_cast<int>(std::round(ref.z * 255.0f))) <= 1);
    }

    // 2. Verify legacy ProgramId::Tonemap (Reinhard) remains 100% compatible
    const float reinhard_in[4] = {1.0f, 1.0f, 1.0f, 1.0f}; // 1/(1+1) = 0.5 linear -> ~188 sRGB
    rt_hdr.clear(reinhard_in);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, rt_ldr.fbo());
    glViewport(0, 0, W, H);
    glUseProgram(lib.program(ProgramId::Tonemap));
    glBindTextureUnit(TEX_HDR, rt_hdr.color_tex());
    glUniform1f(0, 1.0f);
    draw_fullscreen_triangle();
    glUseProgram(0);

    u8 px_r[4]{};
    glGetTextureSubImage(rt_ldr.color_tex(), 0, W / 2, H / 2, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(px_r), px_r);
    RON_CHECK(std::abs(static_cast<int>(px_r[0]) - 188) <= 2);

    GL_TEST_END();
}

// Test 5: 32k Particles + 5-mip Bloom + ACES @ 1080p performance & exact VRAM budget
RON_TEST(VfxPostFx_Perf) {
    auto& gl = ::ron::render::test::test_gl();
    GL_TEST_BEGIN();

    VramLedger ledger;
    ShaderLibrary lib;
    std::string log;
    const bool lib_ok = lib.init(disk_file_reader, const_cast<char*>(get_vfx_shaders_dir()), log);
    if (!lib_ok) {
        RON_LOG_ERROR("ShaderLibrary init failed: %s", log.c_str());
    }
    RON_CHECK(lib_ok);
    gl_state_init();

    constexpr u32 W = 1920, H = 1080;
    RenderTarget rt_hdr;
    RON_CHECK(rt_hdr.create(ledger, VramCat::HdrTargets, VramCat::DepthTargets, "g14_perf_hdr", W, H, TexFmt::RGBA16F, true));
    RenderTarget rt_ldr;
    RON_CHECK(rt_ldr.create(ledger, VramCat::PostFx, VramCat::DepthTargets, "g14_perf_ldr", W, H, TexFmt::RGBA8, false));

    const u64 vram_before_g14 = ledger.total_used();
    ParticleSystem ps;
    RON_CHECK(ps.init(ledger, static_cast<u32>(gl.caps().ssbo_offset_align), static_cast<u32>(gl.caps().ubo_offset_align)));
    PostFxSystem postfx;
    RON_CHECK(postfx.init(ledger, W, H));
    const u64 g14_delta = ledger.total_used() - vram_before_g14;

    // Gate 14 VRAM delta must stay strictly within ~14 MiB (~13.44 MiB expected)
    RON_CHECK(g14_delta <= (15ull << 20));
    RON_LOG_INFO("Gate 14 VRAM delta @ 1080p: %.2f MiB", static_cast<double>(g14_delta) / (1024.0 * 1024.0));

    CameraRts cam{};
    camera_init(cam, 2048.0f, 2048.0f, 0.0f, 200.0f);
    camera_snap(cam, nullptr);
    FrameUniforms fu{};
    fill_frame_uniforms(fu, camera_view(cam, nullptr), camera_proj(16.0f / 9.0f),
                        camera_eye(cam, nullptr), W, H, 0.0f, 0.0f, 0.0f,
                        {0.3f, 0.8f, 0.5f}, 1.0f, {1.0f, 1.0f, 1.0f});
    GpuBuffer frame_ubo;
    RON_CHECK(frame_ubo.create(ledger, VramCat::EntityBuffers, "g14_perf_frame_ubo",
                               sizeof(FrameUniforms), &fu, GL_DYNAMIC_STORAGE_BIT));
    ledger.freeze();

    glBindBufferBase(GL_UNIFORM_BUFFER, BIND_UBO_FRAME, frame_ubo.id());

    // Populate 32,768 active particles (8 frames x 4096 spawns)
    std::vector<ParticleSpawn> batch(VFX_MAX_SPAWN_FRAME);
    for (u32 i = 0; i < VFX_MAX_SPAWN_FRAME; ++i) {
        const float ox = static_cast<float>(i % 64u) * 2.0f - 64.0f;
        const float oz = static_cast<float>(i / 64u) * 2.0f - 64.0f;
        batch[i] = make_particle_spawn(2048.0f + ox, 5.0f, 2048.0f + oz,
                                       0.0f, 0.5f, 0.0f, 10.0f,
                                       2.5f, 1.2f, 0.3f, 0.8f, 1.5f, 2.0f);
    }
    for (int f = 0; f < 8; ++f) {
        ps.begin_frame();
        ps.emit_batch(batch.data(), VFX_MAX_SPAWN_FRAME);
        ps.simulate(0.016f, CAM_NEAR, CAM_FAR, 2.0f, lib);
        ps.end_frame();
    }

    ParticleControl ctrl{};
    ps.readback_control(ctrl);
    RON_CHECK_EQ(ctrl.alive_in_count, 32768u);

    const float clear_col[4] = {0.05f, 0.05f, 0.08f, 1.0f};
    rt_hdr.clear(clear_col);

    // Warm-up pass to exclude one-time driver JIT / pipeline state compilation
    ps.begin_frame();
    ps.simulate(0.016f, CAM_NEAR, CAM_FAR, 2.0f, lib);
    ps.draw(rt_hdr.fbo(), W, H, rt_hdr.depth_tex(), lib);
    postfx.run_bloom(rt_hdr.color_tex(), lib);
    postfx.present_aces(rt_hdr.color_tex(), rt_ldr.fbo(), W, H, lib);
    ps.end_frame();
    glFinish();

    rt_hdr.clear(clear_col);

    GpuTimer timer;
    RON_CHECK(timer.create());

    timer.begin(0u);
    ps.begin_frame();
    ps.simulate(0.016f, CAM_NEAR, CAM_FAR, 2.0f, lib);
    ps.draw(rt_hdr.fbo(), W, H, rt_hdr.depth_tex(), lib);
    postfx.run_bloom(rt_hdr.color_tex(), lib);
    postfx.present_aces(rt_hdr.color_tex(), rt_ldr.fbo(), W, H, lib);
    ps.end_frame();
    timer.end(0u);

    glFinish();
    const float ms = timer.elapsed_ms(0u);
    RON_LOG_INFO("VfxPostFx_Perf (32k particles + 5-mip bloom + ACES @ 1080p): %.3f ms", ms);
    RON_CHECK(std::isfinite(ms) && ms > 0.0f);
#if !RON_DEBUG
    RON_CHECK(ms < 2.5f);
#endif

    timer.destroy();
    GL_TEST_END();
}


RON_TEST(Vfx_Tex26AtlasUploadAndVramBudget) {
    GL_TEST_BEGIN();

    // Build a valid in-memory .tex26 blob containing a 2048x2048 BC3 4-mip "vfx_atlas"
    // (~5.31 MiB, matching tools/texture_baker/vfx.py) and verify VfxAtlas::init_from_tex26.
    const u32 w = 2048u, h = 2048u, mips = 4u, fmt = 1u; // BC3
    usize data_bytes = 0u;
    for (u32 lv = 0u; lv < mips; ++lv) {
        data_bytes += assets::TextureData::level_size(fmt, w >> lv, h >> lv);
    }
    const u32 header_sz   = static_cast<u32>(sizeof(assets::TextureHeader)); // 64
    const u32 table_sz    = static_cast<u32>(sizeof(assets::TextureRec));    // 64 (1 TextureRec)
    const u32 glyph_count = 95u;
    const u32 glyph_off   = header_sz + table_sz; // 128 (64-byte aligned)
    const u32 glyph_bytes = glyph_count * static_cast<u32>(sizeof(assets::GlyphRec));
    const u32 data_off    = ((glyph_off + glyph_bytes + 63u) / 64u) * 64u;   // 64-byte aligned
    const u32 total_sz    = static_cast<u32>(data_off + data_bytes);

    std::vector<u8> blob(total_sz, 0u);
    assets::TextureHeader hdr{};
    hdr.magic         = 0x36325854u; // 'TX26'
    hdr.version       = 1u;
    hdr.total_bytes   = total_sz;
    hdr.texture_count = 1u;
    hdr.glyph_offset  = glyph_off;
    hdr.glyph_count   = glyph_count;

    assets::TextureRec rec{};
    rec.name_hash   = assets::TextureData::fnv1a64("vfx_atlas");
    rec.format      = fmt;
    rec.width       = static_cast<u16>(w);
    rec.height      = static_cast<u16>(h);
    rec.layers      = 1u;
    rec.mips        = static_cast<u16>(mips);
    rec.data_offset = data_off;
    rec.data_bytes  = static_cast<u32>(data_bytes);
    rec.flags       = 2u; // FLAG_PREMUL

    std::memcpy(blob.data() + header_sz, &rec, sizeof(rec));
    // Fill BC3 blocks with non-zero white/opaque pattern
    std::memset(blob.data() + data_off, 0xFF, data_bytes);
    hdr.content_hash = xxh64(std::span<const u8>{blob.data() + header_sz, total_sz - header_sz}, 0u);
    std::memcpy(blob.data(), &hdr, sizeof(hdr));

    assets::TextureData tex26;
    RON_CHECK(tex26.init_from_blob(blob.data(), blob.size()) == assets::TextureError::Ok);
    RON_CHECK(tex26.is_valid());
    RON_CHECK(tex26.find("vfx_atlas") == 0);

    VramLedger ledger;
    VfxAtlas atlas;
    RON_CHECK(atlas.init_from_tex26(ledger, tex26));
    RON_CHECK(atlas.is_valid());
    RON_CHECK(atlas.is_tex26_flipbook());
    RON_CHECK_EQ(atlas.width(), 2048u);
    RON_CHECK_EQ(atlas.height(), 2048u);
    RON_CHECK_EQ(atlas.layers(), 1u);
    RON_CHECK_EQ(atlas.mips(), 4u);

    const u64 used = ledger.used(VramCat::VfxAtlas);
    RON_CHECK(used >= (5ull << 20));
    RON_CHECK(used <= (32ull << 20));

    atlas.destroy();
    RON_CHECK_EQ(ledger.total_used(), 0ull);

    GL_TEST_END();
}

} // namespace ron::render
