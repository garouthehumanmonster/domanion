#version 460 core

#include "common/frame.glsl"

struct Particle {
    vec4 pos_age;
    vec4 vel_life;
    vec4 color_alpha;
    vec4 size_grav_meta;
};

layout(std430, binding = BIND_SSBO_PARTICLES) readonly buffer ParticlePool {
    Particle particles[];
};

layout(std430, binding = BIND_SSBO_PARTICLE_ALIVE_B) readonly buffer AliveOut {
    uint alive_out[];
};

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color_alpha;
layout(location = 2) out float v_life_t;
layout(location = 3) out vec3 v_world_pos;
layout(location = 4) flat out uint v_meta;

const vec2 TRI_OFFSETS[6] = vec2[6](
    vec2(-0.5, -0.5),
    vec2( 0.5, -0.5),
    vec2( 0.5,  0.5),
    vec2(-0.5, -0.5),
    vec2( 0.5,  0.5),
    vec2(-0.5,  0.5)
);

const vec2 TRI_UVS[6] = vec2[6](
    vec2(0.0, 0.0),
    vec2(1.0, 0.0),
    vec2(1.0, 1.0),
    vec2(0.0, 0.0),
    vec2(1.0, 1.0),
    vec2(0.0, 1.0)
);

void main() {
    uint quad_idx = uint(gl_VertexID) / 6u;
    uint corner   = uint(gl_VertexID) % 6u;
    uint slot     = alive_out[quad_idx];

    Particle p = particles[slot];
    float life_t = clamp(p.pos_age.w / max(p.vel_life.w, 1e-5), 0.0, 1.0);
    float size = mix(p.size_grav_meta.x, p.size_grav_meta.y, life_t);

    vec3 cam_right = vec3(u_view[0][0], u_view[1][0], u_view[2][0]);
    vec3 cam_up    = vec3(u_view[0][1], u_view[1][1], u_view[2][1]);
    vec3 cam_dir   = vec3(u_view[0][2], u_view[1][2], u_view[2][2]);

    vec2 off = TRI_OFFSETS[corner] * size;
    // Slight camera-facing bias prevents RTS ground dust & chimney plumes clipping into roofs/slopes
    vec3 world_pos = p.pos_age.xyz + cam_dir * min(0.25 * size, 0.85) + cam_right * off.x + cam_up * off.y;

    gl_Position = u_view_proj * vec4(world_pos, 1.0);
    v_uv = TRI_UVS[corner];
    v_color_alpha = p.color_alpha;
    v_life_t = life_t;
    v_world_pos = world_pos;
    v_meta = floatBitsToUint(p.size_grav_meta.w);
}
