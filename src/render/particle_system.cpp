#include "render/particle_system.hpp"
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <vector>

namespace ron::render {

bool ParticleSystem::init(VramLedger& ledger, u32 caps_ssbo_align, u32 caps_ubo_align,
                          const assets::TextureData* tex26) noexcept {
    destroy();

    // 1. Particle pool SSBO: 65536 * 64 B = 4.00 MiB (VramCat::PostFx)
    if (!particles_.create(ledger, VramCat::PostFx, "vfx_particles_ssbo",
                           static_cast<u64>(VFX_MAX_PARTICLES) * sizeof(Particle), nullptr, 0u)) {
        destroy();
        return false;
    }

    // 2. Ping-pong alive lists + free stack: 3 * 256 KiB = 0.75 MiB (VramCat::PostFx)
    const u64 list_bytes = static_cast<u64>(VFX_MAX_PARTICLES) * sizeof(u32);
    if (!alive_a_.create(ledger, VramCat::PostFx, "vfx_alive_a_ssbo", list_bytes, nullptr, 0u) ||
        !alive_b_.create(ledger, VramCat::PostFx, "vfx_alive_b_ssbo", list_bytes, nullptr, 0u)) {
        destroy();
        return false;
    }

    {
        std::vector<u32> init_free(VFX_MAX_PARTICLES);
        for (u32 i = 0; i < VFX_MAX_PARTICLES; ++i) {
            init_free[i] = i;
        }
        if (!free_stack_.create(ledger, VramCat::PostFx, "vfx_free_stack_ssbo",
                                list_bytes, init_free.data(), GL_DYNAMIC_STORAGE_BIT)) {
            destroy();
            return false;
        }
    }

    // 3. Control + Indirect Draw/Dispatch SSBO (64 B, VramCat::PostFx)
    ParticleControl init_ctrl{};
    init_ctrl.draw_instance_count = 1u;
    init_ctrl.free_top = VFX_MAX_PARTICLES;
    init_ctrl.sim_groups_y = 1u;
    init_ctrl.sim_groups_z = 1u;
    if (!ctrl_.create(ledger, VramCat::PostFx, "vfx_ctrl_ssbo",
                      sizeof(ParticleControl), &init_ctrl, GL_DYNAMIC_STORAGE_BIT)) {
        destroy();
        return false;
    }

    // 4. VfxUbo (128 B, VramCat::PostFx)
    cpu_ubo_ = VfxUbo{};
    cpu_ubo_.max_particles = VFX_MAX_PARTICLES;
    if (!vfx_ubo_.create(ledger, VramCat::PostFx, "vfx_ubo",
                         sizeof(VfxUbo), &cpu_ubo_, GL_DYNAMIC_STORAGE_BIT)) {
        destroy();
        return false;
    }

    // 5. Triple-buffered PersistentRing spawn queue: 3 * 4096 * 64 B = 0.75 MiB (VramCat::Staging)
    if (!spawn_ring_.create(ledger, VramCat::Staging, "vfx_spawn_ring",
                            static_cast<u64>(VFX_MAX_SPAWN_FRAME) * sizeof(ParticleSpawn),
                            caps_ssbo_align, caps_ubo_align)) {
        destroy();
        return false;
    }

    // 6. Real 2048x2048 BC3 VFX Atlas from .tex26 (~5.31 MiB) or procedural 256x256x8 fallback
    const bool atlas_ok = (tex26 && tex26->is_valid() && tex26->find("vfx_atlas") >= 0)
                        ? atlas_.init_from_tex26(ledger, *tex26)
                        : atlas_.init(ledger);
    if (!atlas_ok) {
        destroy();
        return false;
    }

    glCreateVertexArrays(1, &empty_vao_);
    ping_pong_ = 0u;
    mapped_spawn_ = nullptr;
    spawn_count_ = 0u;
    return true;
}

void ParticleSystem::destroy() noexcept {
    if (empty_vao_ != 0) {
        glDeleteVertexArrays(1, &empty_vao_);
        empty_vao_ = 0;
    }
    atlas_.destroy();
    spawn_ring_.destroy();
    vfx_ubo_.destroy();
    ctrl_.destroy();
    free_stack_.destroy();
    alive_b_.destroy();
    alive_a_.destroy();
    particles_.destroy();
    ping_pong_ = 0u;
    mapped_spawn_ = nullptr;
    spawn_count_ = 0u;
}

void ParticleSystem::reset_pool() noexcept {
    if (free_stack_.id() == 0 || ctrl_.id() == 0) return;
    std::vector<u32> init_free(VFX_MAX_PARTICLES);
    for (u32 i = 0; i < VFX_MAX_PARTICLES; ++i) {
        init_free[i] = i;
    }
    glNamedBufferSubData(free_stack_.id(), 0,
                         static_cast<GLsizeiptr>(init_free.size() * sizeof(u32)), init_free.data());
    ParticleControl init_ctrl{};
    init_ctrl.draw_instance_count = 1u;
    init_ctrl.free_top = VFX_MAX_PARTICLES;
    init_ctrl.sim_groups_y = 1u;
    init_ctrl.sim_groups_z = 1u;
    glNamedBufferSubData(ctrl_.id(), 0, sizeof(ParticleControl), &init_ctrl);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    ping_pong_ = 0u;
    spawn_count_ = 0u;
}

void ParticleSystem::begin_frame() noexcept {
    mapped_spawn_ = spawn_ring_.begin_frame();
    spawn_count_ = 0u;
}

bool ParticleSystem::emit(const ParticleSpawn& s) noexcept {
    if (!mapped_spawn_ || spawn_count_ >= VFX_MAX_SPAWN_FRAME) return false;
    std::memcpy(mapped_spawn_ + static_cast<usize>(spawn_count_) * sizeof(ParticleSpawn),
                &s, sizeof(ParticleSpawn));
    ++spawn_count_;
    return true;
}

u32 ParticleSystem::emit_batch(const ParticleSpawn* spawns, u32 count) noexcept {
    if (!mapped_spawn_ || !spawns || count == 0u) return 0u;
    const u32 avail = VFX_MAX_SPAWN_FRAME - spawn_count_;
    const u32 n = std::min(count, avail);
    if (n > 0u) {
        std::memcpy(mapped_spawn_ + static_cast<usize>(spawn_count_) * sizeof(ParticleSpawn),
                    spawns, static_cast<usize>(n) * sizeof(ParticleSpawn));
        spawn_count_ += n;
    }
    return n;
}

void ParticleSystem::simulate(float dt, float near_plane, float far_plane, float soft_range_m,
                              const ShaderLibrary& shaders,
                              u32 flags, float drag, float ocean_y, float time_s) noexcept {
    const u32 spawn_prog = shaders.program(ProgramId::VfxSpawn);
    const u32 sim_prog   = shaders.program(ProgramId::VfxSim);
    const u32 fin_prog   = shaders.program(ProgramId::VfxFinalize);
    if (spawn_prog == 0 || sim_prog == 0 || fin_prog == 0 || particles_.id() == 0) return;

    cpu_ubo_.dt = dt;
    cpu_ubo_.near_plane = near_plane;
    cpu_ubo_.far_plane = far_plane;
    cpu_ubo_.inv_soft_range = (soft_range_m > 1e-5f) ? (1.0f / soft_range_m) : 1.0f;
    cpu_ubo_.ocean_y = ocean_y;
    cpu_ubo_.drag = drag;
    cpu_ubo_.time_s = time_s;
    cpu_ubo_.flags = flags;
    cpu_ubo_.max_particles = VFX_MAX_PARTICLES;
    cpu_ubo_.spawn_count = spawn_count_;
    glNamedBufferSubData(vfx_ubo_.id(), 0, sizeof(VfxUbo), &cpu_ubo_);

    glBindBufferBase(GL_UNIFORM_BUFFER, BIND_UBO_VFX, vfx_ubo_.id());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_SSBO_PARTICLES, particles_.id());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_SSBO_PARTICLE_ALIVE_A, alive_in_id());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_SSBO_PARTICLE_ALIVE_B, alive_out_id());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_SSBO_PARTICLE_FREE, free_stack_.id());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_SSBO_PARTICLE_CTRL, ctrl_.id());

    // 1. Spawn pass (pops from free_stack -> appends to alive_in)
    if (spawn_count_ > 0u) {
        glBindBufferRange(GL_SHADER_STORAGE_BUFFER, BIND_SSBO_PARTICLE_SPAWN,
                          spawn_ring_.buffer(),
                          static_cast<GLintptr>(spawn_ring_.slot_offset()),
                          static_cast<GLsizeiptr>(static_cast<u64>(spawn_count_) * sizeof(ParticleSpawn)));
        glUseProgram(spawn_prog);
        glDispatchCompute((spawn_count_ + 63u) / 64u, 1u, 1u);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    }

    // 2. Prepare DispatchIndirectCommand from post-spawn alive_in_count
    glUseProgram(fin_prog);
    glUniform1ui(0, 0u);
    glDispatchCompute(1u, 1u, 1u);
    glMemoryBarrier(GL_COMMAND_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);

    // 3. Indirect simulate pass (alive_in -> alive_out, expired -> free_stack)
    glUseProgram(sim_prog);
    glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, ctrl_.id());
    glDispatchComputeIndirect(static_cast<GLintptr>(offsetof(ParticleControl, sim_groups_x)));
    glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, 0);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

    // 4. Finalize DrawArraysIndirectCommand from alive_out_count
    glUseProgram(fin_prog);
    glUniform1ui(0, 1u);
    glDispatchCompute(1u, 1u, 1u);
    glMemoryBarrier(GL_COMMAND_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT);

    glUseProgram(0);

    // Flip ping-pong so newly populated alive_out becomes alive_in for draw & next tick
    ping_pong_ ^= 1u;
    spawn_count_ = 0u;
}

void ParticleSystem::draw(u32 hdr_fbo, u32 w, u32 h, u32 scene_depth_tex,
                          const ShaderLibrary& shaders) const noexcept {
    const u32 prog = shaders.program(ProgramId::ParticleDraw);
    if (prog == 0 || empty_vao_ == 0) return;

    glBindFramebuffer(GL_FRAMEBUFFER, hdr_fbo);
    glViewport(0, 0, static_cast<GLsizei>(w), static_cast<GLsizei>(h));

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_GREATER);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); // Premultiplied dual alpha/additive

    glUseProgram(prog);
    glBindBufferBase(GL_UNIFORM_BUFFER, BIND_UBO_VFX, vfx_ubo_.id());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_SSBO_PARTICLES, particles_.id());
    // After ping_pong_ flip in simulate(), alive_in_id() holds the freshly compacted alive list
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_SSBO_PARTICLE_ALIVE_B, alive_in_id());
    if (scene_depth_tex != 0) {
        glBindTextureUnit(TEX_SCENE_DEPTH, scene_depth_tex);
    }
    atlas_.bind(TEX_VFX_ATLAS);

    glBindVertexArray(empty_vao_);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, ctrl_.id());
    glDrawArraysIndirect(GL_TRIANGLES, nullptr);

    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glBindVertexArray(0);
    glUseProgram(0);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
}

void ParticleSystem::end_frame() noexcept {
    spawn_ring_.end_frame();
    mapped_spawn_ = nullptr;
}

void ParticleSystem::readback_control(ParticleControl& out) const noexcept {
    if (ctrl_.id() == 0) {
        out = ParticleControl{};
        return;
    }
    glGetNamedBufferSubData(ctrl_.id(), 0, sizeof(ParticleControl), &out);
}

} // namespace ron::render
