#version 460 core

#include "common/frame.glsl"

layout(std140, binding = BIND_UBO_VFX) uniform VfxUbo {
    vec4 u_time_depth;   // x=dt, y=near, z=far, w=inv_soft_range
    vec4 u_env;          // x=ocean_y, y=drag, z=time_s, w=flags(bits)
    vec4 u_cam_right;
    vec4 u_cam_up;
    vec4 u_cam_pos_vfx;
    vec4 u_screen_info;
    uvec4 u_counts;
    vec4 u_pad2;
};

layout(binding = TEX_SCENE_DEPTH) uniform sampler2D u_scene_depth;
layout(binding = TEX_VFX_ATLAS) uniform sampler2DArray u_vfx_atlas;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color_alpha;
layout(location = 2) in float v_life_t;
layout(location = 3) in vec3 v_world_pos;
layout(location = 4) flat in uint v_meta;

layout(location = 0) out vec4 o_color;

float linearize_reverse_z(float d, float n, float f) {
    if (d <= 0.0) return f;
    return (n * f) / (d * (f - n) + n);
}

void main() {
    uint layer      = v_meta & 7u;
    uint blend_mode = (v_meta >> 8u) & 0xFFu; // 0 = alpha smoke, 1 = additive emissive
    uint pflags     = (v_meta >> 16u) & 0xFFu;
    uint ubo_flags  = floatBitsToUint(u_env.w);

    vec4 sprite = texture(u_vfx_atlas, vec3(v_uv, float(layer)));
    if (sprite.a <= 0.001) discard;

    float life_fade = smoothstep(0.0, 0.1, v_life_t) * (1.0 - smoothstep(0.7, 1.0, v_life_t));
    if ((pflags & 1u) != 0u) {
        life_fade = 1.0;
    }

    float soft_fade = 1.0;
    if ((ubo_flags & 1u) != 0u) {
        float n = u_time_depth.y;
        float f = u_time_depth.z;
        float scene_d = texelFetch(u_scene_depth, ivec2(gl_FragCoord.xy), 0).r;
        float scene_z = linearize_reverse_z(scene_d, n, f);
        float part_z  = linearize_reverse_z(gl_FragCoord.z, n, f);

        // Analytic ray / y = ocean_y plane distance for naval soft particles
        if (((ubo_flags & 2u) != 0u) || ((pflags & 2u) != 0u)) {
            vec3 ray_dir = normalize(v_world_pos - u_cam_pos.xyz);
            float ocean_y = u_env.x;
            if (ray_dir.y < -1e-4 && u_cam_pos.y > ocean_y) {
                float t_ocean = (ocean_y - u_cam_pos.y) / ray_dir.y;
                vec3 hit = u_cam_pos.xyz + ray_dir * t_ocean;
                float water_z = -(u_view * vec4(hit, 1.0)).z;
                if (water_z > n) {
                    scene_z = min(scene_z, water_z);
                }
            }
        }

        float sf = clamp((scene_z - part_z) * u_time_depth.w, 0.0, 1.0);
        soft_fade = sf * sf * (3.0 - 2.0 * sf);
    }

    float a = clamp(sprite.a * v_color_alpha.a * life_fade * soft_fade, 0.0, 1.0);
    vec3 rgb = max(v_color_alpha.rgb * sprite.rgb, vec3(0.0)) * a;

    // Premultiplied dual blend (GL_ONE, GL_ONE_MINUS_SRC_ALPHA):
    // blend_mode == 1 (additive/emissive) outputs alpha = 0 so dst is preserved (1 - 0 = 1)
    // blend_mode == 0 (alpha smoke/dust) outputs alpha = a for standard premultiplied over
    float out_alpha = (blend_mode == 1u) ? 0.0 : a;
    o_color = vec4(rgb, out_alpha);
}
