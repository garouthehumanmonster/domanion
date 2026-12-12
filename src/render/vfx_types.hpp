#pragma once

#include "core/types.hpp"
#include <type_traits>

namespace ron::render {

constexpr u32 VFX_MAX_PARTICLES     = 65536u;
constexpr u32 VFX_MAX_SPAWN_FRAME   = 4096u;
constexpr u32 VFX_BLOOM_MIPS        = 5u;

constexpr u32 VFX_FLAG_SOFT_DEPTH   = 1u << 0;
constexpr u32 VFX_FLAG_OCEAN_FADE   = 1u << 1;

constexpr u32 TONEMAP_FLAG_BLOOM    = 1u << 0;
constexpr u32 TONEMAP_FLAG_ACES     = 1u << 1;
constexpr u32 TONEMAP_FLAG_DITHER   = 1u << 2;
constexpr u32 TONEMAP_FLAG_FXAA     = 1u << 3;

// Baked 2048x2048 BC3 vfx_atlas 4x4 effect IDs (each cell is a 4x4 16-frame flipbook)
constexpr u8 VFX_EFF_FIRE_EXPLOSION = 0u;
constexpr u8 VFX_EFF_SMOKE_PUFF     = 1u;
constexpr u8 VFX_EFF_MUZZLE_FLASH   = 2u;
constexpr u8 VFX_EFF_DUST_CLOUD     = 3u;
constexpr u8 VFX_EFF_SPARK_BURST    = 4u;
constexpr u8 VFX_EFF_SHOCKWAVE_RING = 5u;
constexpr u8 VFX_EFF_FIRE_LOOP      = 6u;
constexpr u8 VFX_EFF_SMOKE_LOOP     = 7u;
constexpr u8 VFX_EFF_LASER_IMPACT   = 8u;
constexpr u8 VFX_EFF_EMP_PULSE      = 9u;
constexpr u8 VFX_EFF_DEBRIS_CHUNKS  = 10u;
constexpr u8 VFX_EFF_NUKE_MUSHROOM  = 11u;

// 64 B GPU Particle record (65536 * 64 B = 4.00 MiB exact)
struct alignas(16) Particle {
    float pos[3];
    float age;
    float vel[3];
    float lifetime;
    float color_rgb[3];
    float alpha_start;
    float size_start;
    float size_end;
    float gravity;
    u32   packed_meta; // bits 0..7=layer, 8..15=blend_mode(0=alpha,1=add), 16..23=flags, 24..31=reserved
};
static_assert(sizeof(Particle) == 64);
static_assert(alignof(Particle) == 16);
static_assert(std::is_trivially_copyable_v<Particle>);

// 64 B Spawn record (identical layout for zero-conversion copy)
using ParticleSpawn = Particle;
static_assert(sizeof(ParticleSpawn) == 64);
static_assert(alignof(ParticleSpawn) == 16);

// 64 B GPU Control + Indirect Draw (offset 0) + Indirect Dispatch (offset 32)
struct alignas(16) ParticleControl {
    u32 draw_count;          // alive_out_count * 6
    u32 draw_instance_count; // 1
    u32 draw_first;          // 0
    u32 draw_base_instance;  // 0
    u32 free_top;            // current free-stack count [0..65536]
    u32 alive_in_count;      // alive count entering next sim
    u32 alive_out_count;     // alive count produced by sim
    u32 spawn_count;         // spawns submitted this frame
    u32 sim_groups_x;        // (alive_in_count + 63) / 64
    u32 sim_groups_y;        // 1
    u32 sim_groups_z;        // 1
    u32 dropped_spawns;      // cumulative dropped spawns when pool exhausted
    u32 pad[4];
};
static_assert(sizeof(ParticleControl) == 64);
static_assert(alignof(ParticleControl) == 16);
static_assert(std::is_trivially_copyable_v<ParticleControl>);

// 128 B std140 UBO bound at BIND_UBO_VFX
struct alignas(16) VfxUbo {
    float dt;
    float near_plane;
    float far_plane;
    float inv_soft_range;
    float ocean_y;
    float drag;
    float time_s;
    u32   flags;
    float cam_right[4];
    float cam_up[4];
    float cam_pos[4];
    float screen_info[4]; // w, h, 1/w, 1/h
    u32   max_particles;
    u32   spawn_count;
    u32   pad0;
    u32   pad1;
    float pad2[4];
};
static_assert(sizeof(VfxUbo) == 128);
static_assert(alignof(VfxUbo) == 16);
static_assert(std::is_trivially_copyable_v<VfxUbo>);

// 64 B std140 UBO bound at BIND_UBO_TONEMAP
struct alignas(16) TonemapUbo {
    float exposure;
    float bloom_intensity;
    float bloom_threshold;
    float bloom_knee;
    float dither_strength;
    float bloom_radius;
    u32   flags;
    u32   screen_w;
    u32   screen_h;
    float inv_screen_w;
    float inv_screen_h;
    float pad0;
    float pad1[4];
};
static_assert(sizeof(TonemapUbo) == 64);
static_assert(alignof(TonemapUbo) == 16);
static_assert(std::is_trivially_copyable_v<TonemapUbo>);

inline u32 pack_particle_meta(u8 layer, u8 blend_mode = 1u, u8 flags = 0u) noexcept {
    return static_cast<u32>(layer)
         | (static_cast<u32>(blend_mode) << 8)
         | (static_cast<u32>(flags) << 16);
}

inline ParticleSpawn make_particle_spawn(
    float px, float py, float pz,
    float vx, float vy, float vz,
    float lifetime,
    float r, float g, float b, float alpha_start,
    float size_start, float size_end,
    float gravity = 0.0f, u8 layer = 0u, u8 blend_mode = 1u, u8 flags = 0u) noexcept {
    ParticleSpawn s{};
    s.pos[0] = px; s.pos[1] = py; s.pos[2] = pz; s.age = 0.0f;
    s.vel[0] = vx; s.vel[1] = vy; s.vel[2] = vz; s.lifetime = lifetime;
    s.color_rgb[0] = r; s.color_rgb[1] = g; s.color_rgb[2] = b; s.alpha_start = alpha_start;
    s.size_start = size_start; s.size_end = size_end; s.gravity = gravity;
    s.packed_meta = pack_particle_meta(layer, blend_mode, flags);
    return s;
}

} // namespace ron::render
