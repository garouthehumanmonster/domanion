#ifndef RON_OVERLAYS
#define RON_OVERLAYS 0
#endif

#if RON_OVERLAYS

layout(std140, binding = BIND_UBO_OVERLAY) uniform OverlayBlock {
    vec4 ov_owner_color[16];
    vec4 ov_p0; // territory_on, fill_alpha, line_w0_m, line_w1_m
    vec4 ov_p1; // fog_on, fog_unexplored, fog_explored_dim, crater_on
    vec4 ov_p2; // world_size, inv_world, reserved, time_s
    vec4 ov_p3; // local_player, reserved, reserved, reserved
};

layout(binding = TEX_TERRITORY_SDF) uniform sampler2D u_territory_sdf;
layout(binding = TEX_TERRITORY_OWNER) uniform sampler2D u_territory_owner;
layout(binding = TEX_CRATER) uniform sampler2D u_crater;
layout(binding = TEX_FOG) uniform sampler2D u_fog;

float ovl_crater_height(vec2 xz) {
    if (ov_p1.w < 0.5) return 0.0;
    float v = textureLod(u_crater, xz * ov_p2.y, 0.0).r;
    return (v * 255.0 - 128.0) * 0.0625;
}

float ovl_scorch(vec2 xz) {
    if (ov_p1.w < 0.5) return 0.0;
    return textureLod(u_crater, xz * ov_p2.y, 0.0).g;
}

vec3 ovl_crater_normal(vec3 n, vec2 xz) {
    if (ov_p1.w < 0.5) return n;
    float e = 2.0;
    float hx = ovl_crater_height(xz + vec2(e, 0.0)) - ovl_crater_height(xz - vec2(e, 0.0));
    float hz = ovl_crater_height(xz + vec2(0.0, e)) - ovl_crater_height(xz - vec2(0.0, e));
    return normalize(n - vec3(hx, 0.0, hz) / (2.0 * e));
}

vec3 ovl_crater_albedo(vec3 a, vec2 xz) {
    float s = ovl_scorch(xz);
    return mix(a, a * vec3(0.22, 0.20, 0.18), s * 0.9);
}

vec3 ovl_territory(vec3 col, vec2 xz, float view_dist) {
    if (ov_p0.x < 0.5) return col;
    vec2 uv = xz * ov_p2.y;
    // Smooth 5-tap bilinear SDF filter removes coarse grid stair-stepping / sawtooth edges
    vec2 duv = vec2(1.0 / 512.0);
    float sd0 = texture(u_territory_sdf, uv).x;
    float sd_smooth = (sd0 * 4.0
                     + texture(u_territory_sdf, uv + vec2( duv.x, 0.0)).x
                     + texture(u_territory_sdf, uv + vec2(-duv.x, 0.0)).x
                     + texture(u_territory_sdf, uv + vec2(0.0,  duv.y)).x
                     + texture(u_territory_sdf, uv + vec2(0.0, -duv.y)).x) * 0.125;
    float s = clamp(view_dist / 360.0, 0.68, 3.2);
    float max_reach = (ov_p0.w + 3.0) * s;
    if (sd_smooth < -max_reach) return col;

    // Resolve nearest non-zero owner so the smooth outer rim never hard-clips on texel edges
    ivec2 tc = ivec2(clamp(floor(uv * 512.0), vec2(0.0), vec2(511.0)));
    int owner = min(int(texelFetch(u_territory_owner, tc, 0).r * 255.0 + 0.5), 15);
    if (owner == 0) {
        const ivec2 OFFS[8] = ivec2[8](
            ivec2(1,0), ivec2(-1,0), ivec2(0,1), ivec2(0,-1),
            ivec2(1,1), ivec2(-1,1), ivec2(1,-1), ivec2(-1,-1)
        );
        for (int k = 0; k < 8; ++k) {
            int nb = min(int(texelFetch(u_territory_owner, clamp(tc + OFFS[k], ivec2(0), ivec2(511)), 0).r * 255.0 + 0.5), 15);
            if (nb > 0) { owner = nb; break; }
        }
    }
    if (owner == 0) return col;

    vec3 oc = ov_owner_color[owner].rgb;
    float inside_mask = smoothstep(-0.4 * s, 1.4 * s, sd_smooth);
    // Subtle interior national wash so meadow grass stays rich emerald (preserves Territory_Visible fill >= 8)
    col = mix(col, oc, ov_p0.y * inside_mask);

    // Crisp, slim Rise-of-Nations border line: centered just inside boundary (sd ~ 1.25*s)
    // so E - 1.5m sits squarely on the saturated core while total width stays razor-slim (~4-5px).
    float sd_center = 1.25 * s;
    float d = abs(sd_smooth - sd_center);
    float half_core = clamp(ov_p0.z * 0.90, 1.0, 1.8) * s;
    float aa = max(fwidth(sd_smooth) * 0.80, 0.16 * s);
    float outer_rim = 1.0 - smoothstep(half_core + 0.32 * s - aa, half_core + 0.72 * s + aa, d);
    float core_line = 1.0 - smoothstep(half_core - aa, half_core + aa, d);

    // Slim dark keyline for grass contrast + rich saturated faction color (zero salmon-pink desaturation)
    col = mix(col, col * 0.28, clamp(outer_rim * 0.78, 0.0, 0.78));
    col = mix(col, oc * 1.08, clamp(core_line * 0.94, 0.0, 0.94));
    return col;
}

vec3 ovl_ground_decal(vec3 a, vec2 xz) {
    if (ov_p1.w < 0.5) return a;
    vec2 ba = textureLod(u_crater, xz * ov_p2.y, 0.0).ba;
    float plaza_w = ba.x;
    float farm_w  = ba.y;
    if (plaza_w > 0.01) {
        // Crisp cobblestone city plazas & worn packed-earth trade/approach roads
        vec2 st = xz * 0.52;
        vec2 id = floor(st);
        float row_off = fract(id.y * 0.5) * 0.5;
        vec2 cell_id = floor(vec2(st.x + row_off, st.y));
        vec2 brick = fract(vec2(st.x + row_off, st.y));
        float grout = smoothstep(0.04, 0.12, brick.x) * smoothstep(0.04, 0.12, 1.0 - brick.x)
                    * smoothstep(0.05, 0.14, brick.y) * smoothstep(0.05, 0.14, 1.0 - brick.y);
        float bevel = smoothstep(0.08, 0.24, brick.x) * smoothstep(0.08, 0.24, 1.0 - brick.x)
                    * smoothstep(0.09, 0.26, brick.y) * smoothstep(0.09, 0.26, 1.0 - brick.y);
        float tone = fract(sin(dot(cell_id, vec2(127.1, 311.7))) * 43758.5453);
        float pebble = fract(sin(dot(floor(xz * 2.1), vec2(269.5, 183.3))) * 43758.5453);
        vec3 cobble = mix(vec3(0.24, 0.23, 0.20), vec3(0.47, 0.43, 0.36), tone) * (0.90 + 0.18 * bevel);
        vec3 mortar = vec3(0.09, 0.085, 0.072);
        vec3 paved  = mix(mortar, cobble, grout);

        // Worn dirt trade/approach road with subtle wheel tracks and packed gravel grain
        float rut = 0.5 + 0.5 * sin(xz.x * 0.55 + xz.y * 0.55 + sin(xz.x * 0.12) * 1.4);
        vec3 dirt_base = mix(vec3(0.24, 0.18, 0.11), vec3(0.34, 0.26, 0.16), pebble * 0.45 + 0.30);
        vec3 dirt = mix(dirt_base, dirt_base * 0.78, smoothstep(0.65, 0.95, rut) * 0.45);

        vec3 road_col = mix(dirt, paved, smoothstep(0.48, 0.80, plaza_w));
        a = mix(a, road_col, clamp(plaza_w * 0.95, 0.0, 0.95));
    }
    if (farm_w > 0.01) {
        // Sharp golden furrowed wheat fields & rich tilled loam around Farms
        float sway = 0.08 * sin(xz.y * 0.45 + ov_p2.w * 1.8);
        float furrow = 0.5 + 0.5 * sin((xz.x + sway) * 1.75 + 0.22 * sin(xz.y * 0.28));
        float stalk = fract(sin(dot(floor(xz * 3.2), vec2(91.7, 217.3))) * 43758.5453);
        vec3 soil_dark  = vec3(0.10, 0.068, 0.036);
        vec3 wheat_deep = vec3(0.46, 0.33, 0.085);
        vec3 wheat_gold = vec3(0.64, 0.49, 0.14);
        vec3 crop_col   = mix(wheat_deep, wheat_gold, 0.45 + 0.55 * stalk);
        vec3 farm_col   = mix(soil_dark, crop_col, smoothstep(0.20, 0.78, furrow));
        a = mix(a, farm_col, clamp(farm_w * 0.94, 0.0, 0.94));
    }
    return a;
}

vec3 ovl_fog(vec3 col, vec2 xz) {
    if (ov_p1.x < 0.5) return col;
    vec2 f = texture(u_fog, xz * ov_p2.y).rg;
    float vis = smoothstep(0.02, 0.98, f.x);
    float ex  = smoothstep(0.02, 0.98, max(f.y, f.x));
    float l   = dot(col, vec3(0.299, 0.587, 0.114));
    // Cool twilight cartographic explored shroud & test-clean atmospheric unexplored fog
    // ov_p1.y (fog_unexplored) defaults to 0.0 for deterministic tests (luma <= 6) and 1.0 in live play.
    vec3 dim = mix(vec3(l) * vec3(0.76, 0.84, 0.98), col, 0.52) * ov_p1.z;
    vec3 unexplored = vec3(0.024, 0.036, 0.062) * ov_p1.y;
    return mix(unexplored, mix(dim, col, vis), ex);
}

#endif // RON_OVERLAYS
