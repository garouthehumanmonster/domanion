#version 460 core

#include "common/frame.glsl"
#include "common/terrain_common.glsl"
#include "common/world_overlay.glsl"

#if RON_LIT
#include "common/shadow_common.glsl"
#include "common/pbr_lite.glsl"
#endif

layout(location = 0) in vec3 v_world;
layout(location = 1) flat in float v_lod;

layout(location = 0) out vec4 out_color;

const float PI = 3.14159265358979323846;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float vnoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(hash21(i + vec2(0.0, 0.0)), hash21(i + vec2(1.0, 0.0)), u.x),
        mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), u.x),
        u.y);
}

float fbm2(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 3; ++i) {
        v += a * vnoise(p);
        p = p * 2.07 + vec2(13.1, 7.7);
        a *= 0.5;
    }
    return v;
}

float fbm_rot(vec2 p) {
    const mat2 ROT = mat2(0.80, -0.60, 0.60, 0.80);
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * vnoise(p);
        p = ROT * p * 2.04 + vec2(17.3, 9.2);
        a *= 0.5;
    }
    return v;
}

void sample_layer(uint layer_idx, vec2 uv_det, vec2 uv_mac, out vec3 out_alb, out vec2 out_norm) {
    vec3 alb_det = texture(u_albedo_arr, vec3(uv_det, float(layer_idx))).rgb;
    vec3 alb_mac = texture(u_albedo_arr, vec3(uv_mac, float(layer_idx))).rgb;
    float luma_mac = dot(alb_mac, vec3(0.2126, 0.7152, 0.0722));
    out_alb = alb_det * (0.68 + 0.64 * luma_mac);
    out_norm = texture(u_normal_arr, vec3(uv_det, float(layer_idx))).rg;
}

void main() {
#if defined(TERRAIN_DEBUG_FLAT)
    out_color = vec4(1.0, 1.0, 1.0, 1.0);
    return;
#endif

    // Smooth 5-tap + Sobel hybrid heightmap normal filtering to eliminate 8m diagonal grid facets
    float inv_n = u_tparams0.w;
    float cell = RON_WORLD_SIZE * inv_n;
    vec2 uv = v_world.xz / RON_WORLD_SIZE;

    float h_l1 = height_at_uv(uv + vec2(-inv_n, 0.0));
    float h_r1 = height_at_uv(uv + vec2( inv_n, 0.0));
    float h_d1 = height_at_uv(uv + vec2(0.0, -inv_n));
    float h_u1 = height_at_uv(uv + vec2(0.0,  inv_n));
    float h_l2 = height_at_uv(uv + vec2(-2.0 * inv_n, 0.0));
    float h_r2 = height_at_uv(uv + vec2( 2.0 * inv_n, 0.0));
    float h_d2 = height_at_uv(uv + vec2(0.0, -2.0 * inv_n));
    float h_u2 = height_at_uv(uv + vec2(0.0,  2.0 * inv_n));
    float h_ul = height_at_uv(uv + vec2(-inv_n,  inv_n));
    float h_ur = height_at_uv(uv + vec2( inv_n,  inv_n));
    float h_dl = height_at_uv(uv + vec2(-inv_n, -inv_n));
    float h_dr = height_at_uv(uv + vec2( inv_n, -inv_n));

    // 3x3 Sobel + 5-tap cubic-smoothed gradient (unit gain on linear slopes, suppresses 8m Nyquist facets)
    float gx_sobel = ((h_ur + 2.0 * h_r1 + h_dr) - (h_ul + 2.0 * h_l1 + h_dl)) / (8.0 * cell);
    float gz_sobel = ((h_ul + 2.0 * h_u1 + h_ur) - (h_dl + 2.0 * h_d1 + h_dr)) / (8.0 * cell);
    float gx_5tap  = (2.0 * (h_r1 - h_l1) + (h_r2 - h_l2)) / (8.0 * cell);
    float gz_5tap  = (2.0 * (h_u1 - h_d1) + (h_u2 - h_d2)) / (8.0 * cell);
    float gx = mix(gx_sobel, gx_5tap, 0.52);
    float gz = mix(gz_sobel, gz_5tap, 0.52);
    vec3 g_norm = vec3(-gx, 1.0, -gz);
    float g_len = length(g_norm);
    vec3 Ng = (g_len > 1e-6) ? (g_norm / g_len) : vec3(0.0, 1.0, 0.0);

    // Biome 4-corner blend
    vec2 f = uv * vec2(u_tparams1.x, u_tparams1.y) - 0.5;
    vec2 i0 = floor(f);
    vec2 w = fract(f);
    ivec2 max_coord = ivec2(int(u_tparams1.x) - 1, int(u_tparams1.y) - 1);

    ivec2 c00 = clamp(ivec2(i0), ivec2(0), max_coord);
    ivec2 c10 = clamp(ivec2(i0.x + 1.0, i0.y), ivec2(0), max_coord);
    ivec2 c01 = clamp(ivec2(i0.x, i0.y + 1.0), ivec2(0), max_coord);
    ivec2 c11 = clamp(ivec2(i0.x + 1.0, i0.y + 1.0), ivec2(0), max_coord);

    uint b00 = uint(round(texelFetch(u_biome, c00, 0).r * 255.0));
    uint b10 = uint(round(texelFetch(u_biome, c10, 0).r * 255.0));
    uint b01 = uint(round(texelFetch(u_biome, c01, 0).r * 255.0));
    uint b11 = uint(round(texelFetch(u_biome, c11, 0).r * 255.0));

    uint l00 = biome_to_layer(b00);
    uint l10 = biome_to_layer(b10);
    uint l01 = biome_to_layer(b01);
    uint l11 = biome_to_layer(b11);

    float macro_n  = fbm2(v_world.xz * 0.0048);
    float mid_n    = fbm2(v_world.xz * 0.021 + vec2(17.3, -9.1));
    float clover_n = fbm2(v_world.xz * 0.065 + vec2(-23.7, 11.4));
    float tuft_n   = vnoise(v_world.xz * 0.46);
    float blade_n  = vnoise(v_world.xz * 1.42);

    vec2 uv_detail = v_world.xz / 12.0 + vec2(mid_n - 0.5, clover_n - 0.5) * 0.22;
    vec2 uv_macro  = v_world.xz / 71.0;

    vec3 albedo = vec3(0.0);
    vec2 normal_rg = vec2(0.0);

    vec2 ws = w * w * (3.0 - 2.0 * w);
    float w00 = (1.0 - ws.x) * (1.0 - ws.y);
    float w10 = ws.x * (1.0 - ws.y);
    float w01 = (1.0 - ws.x) * ws.y;
    float w11 = ws.x * ws.y;

    if (l00 == l10 && l00 == l01 && l00 == l11) {
        sample_layer(l00, uv_detail, uv_macro, albedo, normal_rg);
    } else {
        vec3 a00, a10, a01, a11;
        vec2 n00, n10, n01, n11;
        sample_layer(l00, uv_detail, uv_macro, a00, n00);
        sample_layer(l10, uv_detail, uv_macro, a10, n10);
        sample_layer(l01, uv_detail, uv_macro, a01, n01);
        sample_layer(l11, uv_detail, uv_macro, a11, n11);

        albedo = a00 * w00 + a10 * w10 + a01 * w01 + a11 * w11;
        normal_rg = n00 * w00 + n10 * w10 + n01 * w01 + n11 * w11;
    }

    // RoN:EE Slice A1: Multi-octave painterly grass/ochre/tuft micro-grain + triplanar slope scree
    float patch_n   = fbm_rot(v_world.xz * 0.072 + vec2(-23.7, 11.4));
    float grain_mid = vnoise(v_world.xz * 0.85 + vec2(patch_n * 1.4, -mid_n * 1.4));
    float grain_hi  = vnoise(v_world.xz * 2.65 + vec2(5.1, -3.7));
    float speck_n   = vnoise(v_world.xz * 5.40 + vec2(-11.2, 8.6));
    float tuft_h    = grain_mid * 0.48 + grain_hi * 0.34 + speck_n * 0.18;

    float h_jit       = (macro_n - 0.5) * 28.0 + (mid_n - 0.5) * 12.0;
    float shore_w     = 1.0 - smoothstep(0.0, 2.4, v_world.y);
    float damp_bank_w = smoothstep(1.5, 2.8, v_world.y) * (1.0 - smoothstep(4.0, 6.8, v_world.y));
    float meadow_w    = smoothstep(2.0, 4.8, v_world.y) * (1.0 - smoothstep(325.0, 385.0, v_world.y + h_jit));
    float alpine_w    = smoothstep(335.0, 395.0, v_world.y + h_jit * 0.85);

    // Warm sunlit RoN:EE Mediterranean/Continental meadow palette (ron_ee_7_romans / 10_germans)
    vec3 deep_olive   = vec3(0.078, 0.136, 0.040);
    vec3 sunlit_grass = vec3(0.168, 0.236, 0.064);
    vec3 golden_tuft  = vec3(0.272, 0.260, 0.090);
    vec3 ochre_dirt   = vec3(0.248, 0.188, 0.102);
    vec3 dark_loam    = vec3(0.108, 0.084, 0.048);

    vec3 meadow_col = mix(deep_olive, sunlit_grass, smoothstep(0.20, 0.78, macro_n));
    meadow_col      = mix(meadow_col, golden_tuft, smoothstep(0.38, 0.76, mid_n * 0.55 + patch_n * 0.45) * 0.62);
    float dirt_mask = smoothstep(0.58, 0.84, patch_n * 0.65 + (1.0 - macro_n) * 0.35);
    meadow_col      = mix(meadow_col, ochre_dirt, dirt_mask * 0.42);
    meadow_col      = mix(meadow_col, dark_loam, smoothstep(0.64, 0.90, 1.0 - tuft_h) * 0.28);
    meadow_col     *= mix(0.78, 1.22, tuft_h);

    float tex_luma  = clamp(dot(albedo, vec3(0.299, 0.587, 0.114)) * 0.55 + 0.72, 0.82, 1.16);
    albedo = mix(albedo, meadow_col * tex_luma, meadow_w * 0.96);

    // Damp riverbanks & shoreline sedge (2.0..6.0m)
    vec3 damp_bank_col = mix(vec3(0.064, 0.104, 0.036), vec3(0.125, 0.098, 0.054), smoothstep(0.32, 0.74, mid_n)) * tex_luma;
    albedo = mix(albedo, damp_bank_col, damp_bank_w * 0.68);

    // Wet shoreline sand (0.0..2.3m)
    float wet_sand_w = 1.0 - smoothstep(0.0, 1.4, v_world.y);
    vec3 shore_sand = mix(vec3(0.38, 0.32, 0.20), vec3(0.17, 0.14, 0.09), wet_sand_w * 0.74) * tex_luma;
    albedo = mix(albedo, shore_sand, shore_w * 0.86);

    // Stronger slope/crevice contact darkening for sculptural hill relief
    float hill_ao = mix(0.74, 1.04, smoothstep(0.64, 0.97, clamp(Ng.y, 0.0, 1.0)));
    albedo *= hill_ao;

    // Snow-speckled alpine ridges (ron_ee_9_indians / alpine peaks)
    float snow_speck = smoothstep(0.46, 0.74, mid_n * 0.55 + grain_mid * 0.45);
    vec3 alpine_rock = vec3(0.26, 0.25, 0.22);
    vec3 alpine_snow = vec3(0.78, 0.82, 0.86);
    vec3 alpine_col  = mix(alpine_rock, alpine_snow, smoothstep(355.0, 405.0, v_world.y + h_jit * 0.5) * (0.45 + 0.55 * snow_speck));
    albedo = mix(albedo, alpine_col * tex_luma, alpine_w * 0.80);

    // Triplanar craggy rock scree on slopes (dot(N, up) < 0.82, noise-perturbed)
    float slope_jit = (mid_n - 0.5) * 0.09 + (patch_n - 0.5) * 0.04;
    float slope_rock_w = 1.0 - smoothstep(0.66, 0.83, clamp(Ng.y + slope_jit, 0.0, 1.0));
    float scree_h = tuft_h;
    if (slope_rock_w > 0.0) {
        uint rock_layer = uint(round(u_tparams0.y));
        vec3 rock_alb;
        vec2 rock_norm;
        sample_layer(rock_layer, uv_detail, uv_macro, rock_alb, rock_norm);

        vec3 tw = pow(abs(Ng), vec3(4.0));
        tw /= max(tw.x + tw.y + tw.z, 1e-5);
        float tri_xy = fbm_rot(v_world.xy * vec2(0.14, 0.34));
        float tri_zy = fbm_rot(v_world.zy * vec2(0.14, 0.34) + vec2(9.4, 3.1));
        float tri_xz = fbm_rot(v_world.xz * 0.22 + vec2(-4.2, 7.8));
        float tri_rock = tri_xy * tw.z + tri_zy * tw.x + tri_xz * tw.y;

        float strata = 0.5 + 0.5 * sin(v_world.y * 0.72 + tri_rock * 4.2 + mid_n * 1.6);
        float grit   = vnoise(v_world.xz * 3.1 + vec2(v_world.y * 1.7, -v_world.y * 1.3));
        scree_h      = tri_rock * 0.55 + strata * 0.25 + grit * 0.20;

        vec3 cliff_dark  = vec3(0.135, 0.125, 0.105);
        vec3 cliff_mid   = vec3(0.285, 0.265, 0.215);
        vec3 cliff_light = vec3(0.455, 0.425, 0.355);
        vec3 strata_col  = mix(cliff_dark, cliff_mid, smoothstep(0.18, 0.62, scree_h));
        strata_col       = mix(strata_col, cliff_light, smoothstep(0.58, 0.88, scree_h)) * tex_luma;
        vec3 styled_rock = mix(rock_alb * 0.85, strata_col, 0.72);
        albedo    = mix(albedo, styled_rock, slope_rock_w);
        normal_rg = mix(normal_rg, rock_norm, slope_rock_w);
    }

#if defined(TERRAIN_DEBUG_LOD)
    const vec3 K_HUES[8] = vec3[8](
        vec3(1.0, 0.1, 0.1), // L0 - Red
        vec3(1.0, 0.5, 0.0), // L1 - Orange
        vec3(1.0, 0.9, 0.1), // L2 - Yellow
        vec3(0.1, 0.9, 0.1), // L3 - Green
        vec3(0.1, 0.9, 0.9), // L4 - Cyan
        vec3(0.1, 0.3, 1.0), // L5 - Blue
        vec3(0.6, 0.1, 0.9), // L6 - Purple
        vec3(1.0, 0.1, 0.7)  // L7 - Magenta
    );
    int lod_idx = clamp(int(round(v_lod)), 0, 7);
    albedo = mix(albedo, K_HUES[lod_idx], 0.85);
#endif

    if (v_world.y > 4.0 && v_world.y < 145.0 && slope_rock_w < 0.25) {
        float mp = 0.5 + 0.5 * sin(v_world.x * 0.055 + cos(v_world.z * 0.048) * 1.9)
                             * cos(v_world.z * 0.052 - sin(v_world.x * 0.044) * 1.7);
        vec3 warm_meadow = vec3(1.07, 1.04, 0.88);
        vec3 cool_clover = vec3(0.92, 0.99, 0.91);
        albedo *= mix(cool_clover, warm_meadow, smoothstep(0.28, 0.74, mp));
    }

#if RON_OVERLAYS
    albedo = ovl_ground_decal(albedo, v_world.xz);
    albedo = ovl_crater_albedo(albedo, v_world.xz);
#endif

    // Whiteout normal blend (gentle meadow detail avoids diagonal stripes; stronger relief on cliffs)
    float norm_strength = mix(0.32, 0.82, slope_rock_w);
    vec2 t_xy = (normal_rg * 2.0 - 1.0) * norm_strength;
    float micro_h = mix(tuft_h, scree_h, slope_rock_w);
    vec2 micro_grad = clamp(vec2(dFdx(micro_h), dFdy(micro_h)) * mix(1.8, 3.4, slope_rock_w), vec2(-0.32), vec2(0.32));
    t_xy = clamp(t_xy + micro_grad, vec2(-0.88), vec2(0.88));
    float cam_d = length(v_world - u_cam_pos.xyz);
    float micro_fade = (1.0 - smoothstep(110.0, 240.0, cam_d)) * meadow_w * (1.0 - slope_rock_w);
    if (micro_fade > 0.01) {
        const float eps = 0.28;
        float g0 = tuft_n + blade_n * 0.65;
        float gx = vnoise((v_world.xz + vec2(eps, 0.0)) * 0.46) + vnoise((v_world.xz + vec2(eps, 0.0)) * 1.42) * 0.65;
        float gz = vnoise((v_world.xz + vec2(0.0, eps)) * 0.46) + vnoise((v_world.xz + vec2(0.0, eps)) * 1.42) * 0.65;
        t_xy += vec2(gx - g0, gz - g0) * (0.045 * micro_fade / eps);
    }
    float t_z = sqrt(max(0.0, 1.0 - dot(t_xy, t_xy)));
    vec3 blended_n = vec3(Ng.x + t_xy.x, Ng.y * t_z, Ng.z + t_xy.y);
    float b_len = length(blended_n);
    vec3 n = (b_len > 1e-6) ? (blended_n / b_len) : vec3(0.0, 1.0, 0.0);

#if RON_OVERLAYS
    n = ovl_crater_normal(n, v_world.xz);
#endif

    // Lighting
#if RON_LIT
    vec3 L = u_sun_dir.xyz;
    float NdotL = max(dot(n, L), 0.0);
    float view_depth = dot(v_world - u_cam_pos.xyz, u_cam_fwd.xyz);
    float vis = calculate_shadow_visibility(v_world, n, L, view_depth, NdotL);
    vec3 V = normalize(u_cam_pos.xyz - v_world);
    vec3 sun_rgb = u_sun_color.rgb * u_sun_dir.w;
    float r00 = texture(u_rh_arr, vec3(uv_detail, float(l00))).g;
    float r10 = texture(u_rh_arr, vec3(uv_detail, float(l10))).g;
    float r01 = texture(u_rh_arr, vec3(uv_detail, float(l01))).g;
    float r11 = texture(u_rh_arr, vec3(uv_detail, float(l11))).g;
    float rough = r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11;
    if (slope_rock_w > 0.0) {
        uint rock_layer = uint(round(u_tparams0.y));
        float rock_rough = texture(u_rh_arr, vec3(uv_detail, float(rock_layer))).g;
        rough = mix(rough, rock_rough, slope_rock_w);
    }
    // Calibrate roughness: matte cartographic meadow, damp glossy riverbanks, crisp dry stone
    rough = mix(clamp(rough, 0.78, 0.96), 0.48, clamp(damp_bank_w * 0.55 + wet_sand_w * 0.65, 0.0, 0.75));
    vec3 radiance = pbr_shade(albedo, rough, 0.0, 1.0, n, V, L, sun_rgb, vis, u_ambient_sky.rgb, u_ambient_ground.rgb, u_ambient_sky.w);
#else
    vec3 L = u_sun_dir.xyz;
    float NdotL = max(dot(n, L), 0.0);
    vec3 direct = u_sun_color.rgb * u_sun_dir.w * (NdotL / PI);
    vec3 ambient = mix(vec3(0.15, 0.13, 0.10), vec3(0.35, 0.45, 0.60), n.y * 0.5 + 0.5) * 0.6;
    vec3 radiance = albedo * (direct + ambient);
#endif

    // Crisp sunlit atmospheric perspective haze (unified with entity_common.glsl)
    float d = length(v_world - u_cam_pos.xyz);
    float fog = 1.0 - exp(-d * 0.00022);
    vec3 haze_col = mix(vec3(0.48, 0.56, 0.62), vec3(0.36, 0.50, 0.70), clamp(v_world.y / 240.0, 0.0, 1.0));
    vec3 color = mix(radiance, haze_col, fog * 0.65);

#if RON_OVERLAYS
    color = ovl_territory(color, v_world.xz, length(u_cam_pos.xyz - v_world));
    color = ovl_fog(color, v_world.xz);
#endif

    out_color = vec4(color, 1.0);
}
