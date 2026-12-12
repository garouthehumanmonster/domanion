#pragma once

#include "core/types.hpp"
#include "render/gl_objects.hpp"
#include "render/gl_bindings.hpp"
#include "render/persistent_ring.hpp"
#include "render/vfx_types.hpp"
#include "render/vfx_atlas.hpp"
#include "render/shader_library.hpp"

namespace ron::render {

class ParticleSystem {
public:
    ParticleSystem() noexcept = default;
    ~ParticleSystem() noexcept { destroy(); }

    ParticleSystem(const ParticleSystem&) = delete;
    ParticleSystem& operator=(const ParticleSystem&) = delete;
    ParticleSystem(ParticleSystem&&) = delete;
    ParticleSystem& operator=(ParticleSystem&&) = delete;

    bool init(VramLedger& ledger, u32 caps_ssbo_align = 256u, u32 caps_ubo_align = 256u,
              const assets::TextureData* tex26 = nullptr) noexcept;
    void destroy() noexcept;
    void reset_pool() noexcept;

    // Frame-safe lifecycle (zero runtime GPU/CPU allocations)
    void begin_frame() noexcept;
    bool emit(const ParticleSpawn& s) noexcept;
    u32  emit_batch(const ParticleSpawn* spawns, u32 count) noexcept;
    void simulate(float dt, float near_plane, float far_plane, float soft_range_m,
                  const ShaderLibrary& shaders,
                  u32 flags = VFX_FLAG_SOFT_DEPTH | VFX_FLAG_OCEAN_FADE,
                  float drag = 0.0f, float ocean_y = 0.0f, float time_s = 0.0f) noexcept;
    void draw(u32 hdr_fbo, u32 w, u32 h, u32 scene_depth_tex,
              const ShaderLibrary& shaders) const noexcept;
    void end_frame() noexcept;

    void readback_control(ParticleControl& out) const noexcept;

    const GpuBuffer& particles_ssbo() const noexcept { return particles_; }
    const GpuBuffer& control_ssbo() const noexcept { return ctrl_; }
    const VfxAtlas& atlas() const noexcept { return atlas_; }
    u32 queued_spawns() const noexcept { return spawn_count_; }

private:
    u32 alive_in_id() const noexcept { return ping_pong_ == 0u ? alive_a_.id() : alive_b_.id(); }
    u32 alive_out_id() const noexcept { return ping_pong_ == 0u ? alive_b_.id() : alive_a_.id(); }

    GpuBuffer particles_;
    GpuBuffer alive_a_;
    GpuBuffer alive_b_;
    GpuBuffer free_stack_;
    GpuBuffer ctrl_;
    GpuBuffer vfx_ubo_;
    PersistentRing spawn_ring_;
    VfxAtlas atlas_;

    u32 empty_vao_{0};
    u32 ping_pong_{0};
    u8* mapped_spawn_{nullptr};
    u32 spawn_count_{0};
    VfxUbo cpu_ubo_{};
};

} // namespace ron::render
