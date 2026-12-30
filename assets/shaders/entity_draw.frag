#version 460 core

#include "common/frame.glsl"
#include "entity_common.glsl"

#if RON_OVERLAYS
#include "common/world_overlay.glsl"
#endif

#if RON_LIT
#include "common/shadow_common.glsl"
#include "common/pbr_lite.glsl"
#endif

layout(binding = TEX_TRIM_ALBEDO)   uniform sampler2D u_trim_albedo;
layout(binding = TEX_TRIM_NORMAL)   uniform sampler2D u_trim_normal;
layout(binding = TEX_TRIM_ORM)      uniform sampler2D u_trim_orm;
layout(binding = TEX_TRIM_EMISSIVE) uniform sampler2D u_trim_emissive;

layout(location = 0) in vec3 v_world_pos;
layout(location = 1) in vec3 v_world_normal;
layout(location = 2) in vec2 v_uv;
layout(location = 3) flat in uint v_owner;
layout(location = 4) flat in uint v_flags;
layout(location = 5) flat in uint v_tint_class;
layout(location = 6) in float v_local_y;
layout(location = 7) flat in vec2 v_inst_xz;

layout(location = 0) out vec4 out_color;

#if RON_ENTITY_ALBEDO_DECODE
vec3 srgb_to_linear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
}
#endif

void main() {
    // 1. Albedo
    vec4 albedo_tex = texture(u_trim_albedo, v_uv);
    vec3 albedo = albedo_tex.rgb;
#if RON_ENTITY_ALBEDO_DECODE
    albedo = srgb_to_linear(albedo);
#endif

    // 2. Slice C: Exact trim-cell team-color masking (70-80% neutral materials + 20-30% crisp team trim)
    const bool is_prop = ((v_flags & 128u) != 0u);
    int trim_col  = clamp(int(floor(v_uv.x * 8.0)), 0, 7);
    int trim_row  = clamp(int(floor(v_uv.y * 8.0)), 0, 7);
    int trim_cell = trim_row * 8 + trim_col;

    bool is_team_cloth = (trim_cell == 8);
    bool is_veh_armor  = (trim_cell == 2 || trim_cell == 4);
    bool is_foliage    = (trim_cell == 26 || trim_cell == 28);

    float luma_a = dot(albedo, vec3(0.2126, 0.7152, 0.0722));
    if (!is_prop) {
        vec3 owner_c = K_OWNER_PALETTE[min(v_owner + 1u, 15u)];
        if (is_team_cloth) {
            vec3 cloth_luma = vec3(max(luma_a, 0.46));
            vec3 team_tinted = mix(cloth_luma, owner_c * 1.12, 0.86);
            albedo = mix(albedo, team_tinted, 0.88);
        } else if (is_veh_armor) {
            float luma_o = dot(owner_c, vec3(0.2126, 0.7152, 0.0722));
            vec3 owner_preserved = owner_c * (luma_a / max(luma_o, 0.001));
            albedo = mix(albedo, owner_preserved, 0.14);
        } else {
            albedo = mix(albedo, max(albedo, vec3(0.28, 0.27, 0.25)), 0.24);
        }
        if (trim_cell == 20) {
            float tile_var = fract(sin(dot(floor(v_world_pos.xz * 1.35), vec2(91.7, 217.3))) * 43758.5453);
            vec3 tile_tint = mix(vec3(0.86, 0.78, 0.72), vec3(1.14, 1.06, 0.92), tile_var);
            albedo *= tile_tint;
        }
        albedo = clamp(mix(vec3(luma_a), albedo, is_team_cloth ? 1.16 : 1.06), vec3(0.02), vec3(1.0));
    } else if (is_foliage) {
        float tree_h = fract(sin(dot(floor(v_inst_xz * 0.5), vec2(127.1, 311.7))) * 43758.5453);
        float leaf_val = clamp(dot(albedo, vec3(0.299, 0.587, 0.114)) * 9.5, 0.65, 1.55);
        float leaf_dap = fract(sin(dot(floor(v_world_pos.xz * 1.4), vec2(269.5, 183.3))) * 43758.5453);
        vec3 target_leaf = vec3(0.11, 0.19, 0.028);
        float blend_w = 0.76;
        if (tree_h > 0.66) {
            target_leaf = vec3(0.62, 0.30, 0.018);
            blend_w = 0.88;
        } else if (tree_h > 0.42) {
            target_leaf = vec3(0.54, 0.14, 0.015);
            blend_w = 0.88;
        } else if (tree_h < 0.22) {
            target_leaf = vec3(0.048, 0.135, 0.024);
        }
        albedo = clamp(mix(albedo, target_leaf * leaf_val * (0.90 + 0.20 * leaf_dap), blend_w), vec3(0.015), vec3(1.0));
    } else {
        albedo = clamp(mix(vec3(luma_a), albedo, 1.08), vec3(0.015), vec3(1.0));
    }

    // 3. Normal mapping via derivative tangent frame (Q6)
    vec3 dp1 = dFdx(v_world_pos);
    vec3 dp2 = dFdy(v_world_pos);
    vec2 duv1 = dFdx(v_uv);
    vec2 duv2 = dFdy(v_uv);
    vec3 T = dp1 * duv2.y - dp2 * duv1.y;
    vec3 B = dp2 * duv1.x - dp1 * duv2.x;
    vec3 N = normalize(v_world_normal);

    float len_T = length(T);
    float len_B = length(B);
    if (len_T > 1e-6 && len_B > 1e-6) {
        T = normalize(T - N * dot(N, T));
        B = normalize(B - N * dot(N, B) - T * dot(T, B));
    } else {
        vec3 up = abs(N.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
        T = normalize(cross(up, N));
        B = cross(N, T);
    }

    vec2 norm_rg = texture(u_trim_normal, v_uv).rg * 2.0 - 1.0;
    float norm_z = sqrt(max(0.0, 1.0 - dot(norm_rg, norm_rg)));
    vec3 world_n = normalize(T * norm_rg.x + B * norm_rg.y + N * norm_z);

    // 4. ORM & Emissive
    vec3 orm = texture(u_trim_orm, v_uv).rgb;
    float ao = orm.r;
    float rough = orm.g;
    float metal = orm.b;
    float emissive = texture(u_trim_emissive, v_uv).r;

    // 5. Lighting matching terrain shader
#if RON_LIT
    vec3 L = u_sun_dir.xyz;
    float NdotL = max(dot(world_n, L), 0.0);
    float view_depth = dot(v_world_pos - u_cam_pos.xyz, u_cam_fwd.xyz);
    float vis = calculate_shadow_visibility(v_world_pos, world_n, L, view_depth, NdotL);
    vec3 V = normalize(u_cam_pos.xyz - v_world_pos);
    vec3 sun_rgb = u_sun_color.rgb * u_sun_dir.w;
    // Balanced ground-contact AO (grounds bases cleanly without crushing shadow sides)
    float base_ao = is_foliage ? 1.0 : mix(0.64, 1.0, smoothstep(0.0, 1.05, max(v_local_y, 0.0)));
    float cav_ao  = mix(0.84, 1.0, clamp(world_n.y * 0.5 + 0.5, 0.0, 1.0));
    float eff_ao  = ao * base_ao * cav_ao;
    vec3 color = pbr_shade(albedo, rough, metal, eff_ao, world_n, V, L, sun_rgb, vis, u_ambient_sky.rgb, u_ambient_ground.rgb, u_ambient_sky.w);
    // Warm sunlit leaf translucency on oaks/pines/bushes so canopies read as layered groves
    if (is_foliage) {
        float leaf_wrap = clamp(dot(world_n, L) * 0.5 + 0.5, 0.0, 1.0);
        color += vec3(0.11, 0.15, 0.03) * (0.35 + 0.65 * leaf_wrap) * (0.35 + 0.65 * vis);
    }
    // Clamped, gentle sun-facing rim (zero fiery orange-white flare on citizen hats)
    float rim = pow(1.0 - clamp(dot(world_n, V), 0.0, 1.0), 3.2);
    float sun_facing = smoothstep(0.20, 0.80, dot(world_n, L));
    vec3 rim_col = min(u_sun_color.rgb, vec3(1.0));
    color += rim_col * (0.045 * rim * sun_facing * eff_ao * vis);
    color += albedo * emissive * 2.0;
    // Crisp golden-emerald Fresnel selection highlight for selected units/buildings
    if ((v_flags & 1u) != 0u && !is_prop) {
        float sel_rim = pow(1.0 - clamp(dot(world_n, V), 0.0, 1.0), 4.0);
        color += mix(albedo, vec3(1.0), 0.20) * vec3(0.95, 0.80, 0.36) * (0.14 * sel_rim * ao);
    }
#else
    vec3 L = u_sun_dir.xyz;
    float NdotL = max(dot(world_n, L), 0.0);
    vec3 direct = u_sun_color.rgb * u_sun_dir.w * (NdotL / 3.14159265);
    vec3 ambient = mix(vec3(0.18), vec3(0.32), world_n.y * 0.5 + 0.5) * ao;
    vec3 diff = albedo * direct * (1.0 - metal);
    vec3 amb = albedo * ambient;
    vec3 V = normalize(u_cam_pos.xyz - v_world_pos);
    vec3 H = normalize(L + V);
    float NdotH = max(dot(world_n, H), 0.0);
    float spec_power = mix(8.0, 128.0, 1.0 - rough);
    vec3 F0 = mix(vec3(0.04), albedo, metal);
    vec3 spec = u_sun_color.rgb * u_sun_dir.w * pow(NdotH, spec_power) * F0;
    vec3 color = diff + amb + spec + albedo * emissive * 2.0;
#endif

    // 6. FLAG_HIT_FLASH (bit 1)
    if ((v_flags & 2u) != 0u) {
        color += albedo * vec3(0.45, 0.22, 0.12) + vec3(0.04, 0.02, 0.01);
    }

    // 7. Distance fog
    color = entity_distance_fog(color, v_world_pos, u_cam_pos.xyz);

    // 8. Overlays
#if RON_OVERLAYS
    color = ovl_fog(color, v_world_pos.xz);
#endif

    out_color = vec4(color, 1.0);
}
