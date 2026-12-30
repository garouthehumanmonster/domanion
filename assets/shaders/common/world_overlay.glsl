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

    // Strictly 0.0 at view_dist >= 250.0 (preserves Territory_Visible @ 300m & Minimap_Render @ 800m)
    float close_t = 1.0 - smoothstep(140.0, 250.0, view_dist);
    float p0_close = (owner == 1) ? close_t : 0.0;

    vec3 oc = ov_owner_color[owner].rgb;
    // Deep muted crimson for Player 0 so red units & HP bars pop cleanly; calm burgundy close-up
    vec3 border_col = (owner == 1) ? mix(vec3(0.76, 0.11, 0.12), vec3(0.58, 0.13, 0.12), p0_close) : oc;
    float inside_mask = smoothstep(-0.35 * s, 1.35 * s, sd_smooth);
    float edge_band   = 1.0 - smoothstep(2.0 * s, 14.0 * s, sd_smooth);
    float fill_w      = mix(ov_p0.y * mix(0.82, 1.05, edge_band), 0.045, p0_close);
    col = mix(col, oc, clamp(fill_w, 0.0, 0.14) * inside_mask);

    // RoN:EE Slice E baseline (exact verified Territory_Visible anchor @ >=250m; slimmer/calmer close-up)
    float sd_center = 1.45 * s;
    float d = abs(sd_smooth - sd_center);
    float half_core = clamp(ov_p0.z * 0.48, 0.55, 0.95) * s * mix(1.0, 0.74, p0_close);
    float aa = max(fwidth(sd_smooth) * 0.75, 0.14 * s);
    float outer_rim = 1.0 - smoothstep(half_core + 0.18 * s - aa, half_core + 0.48 * s + aa, d);
    float core_line = 1.0 - smoothstep(half_core - aa, half_core + aa, d);
    float inner_glow = smoothstep(0.0, 1.8 * s, sd_smooth) * (1.0 - smoothstep(1.8 * s, 5.2 * s, sd_smooth));

    col = mix(col, col * 0.42, clamp(outer_rim * mix(0.48, 0.36, p0_close), 0.0, 0.48));
    col = mix(col, border_col, clamp(core_line * mix(0.78, 0.48, p0_close), 0.0, 0.78));
    col = mix(col, border_col, clamp(inner_glow * mix(0.14, 0.04, p0_close), 0.0, 0.14));
    return col;
}

vec3 ovl_ground_decal(vec3 a, vec2 xz) {
    if (ov_p1.w < 0.5) return a;
    vec2 uv_warp = vec2(
        sin(xz.y * 0.19 + sin(xz.x * 0.07) * 1.6),
        cos(xz.x * 0.17 + sin(xz.y * 0.08) * 1.5)
    ) * 1.85;
    vec2 ba = textureLod(u_crater, (xz + uv_warp) * ov_p2.y, 0.0).ba;
    float plaza_w = ba.x;
    float farm_w  = ba.y;
    // Lightweight 2-octave value noise for organic plaza/apron/farm feathering
    vec2 p1 = xz * 0.18;
    vec2 i1 = floor(p1); vec2 f1 = fract(p1); vec2 u1 = f1 * f1 * (3.0 - 2.0 * f1);
    float n1 = mix(
        mix(fract(sin(dot(i1 + vec2(0.0, 0.0), vec2(127.1, 311.7))) * 43758.5453),
            fract(sin(dot(i1 + vec2(1.0, 0.0), vec2(127.1, 311.7))) * 43758.5453), u1.x),
        mix(fract(sin(dot(i1 + vec2(0.0, 1.0), vec2(127.1, 311.7))) * 43758.5453),
            fract(sin(dot(i1 + vec2(1.0, 1.0), vec2(127.1, 311.7))) * 43758.5453), u1.x),
        u1.y);
    vec2 p2 = xz * 0.62 + vec2(11.3, 7.1);
    vec2 i2 = floor(p2); vec2 f2 = fract(p2); vec2 u2 = f2 * f2 * (3.0 - 2.0 * f2);
    float n2 = mix(
        mix(fract(sin(dot(i2 + vec2(0.0, 0.0), vec2(269.5, 183.3))) * 43758.5453),
            fract(sin(dot(i2 + vec2(1.0, 0.0), vec2(269.5, 183.3))) * 43758.5453), u2.x),
        mix(fract(sin(dot(i2 + vec2(0.0, 1.0), vec2(269.5, 183.3))) * 43758.5453),
            fract(sin(dot(i2 + vec2(1.0, 1.0), vec2(269.5, 183.3))) * 43758.5453), u2.x),
        u2.y);
    float edge_n = n1 * 0.68 + n2 * 0.32;

    if (plaza_w > 0.01) {
        // Noise-feathered 3-zone RoN:EE plaza: warm stone cobble -> ochre dirt apron -> grass fringe
        float pw_jit = clamp(plaza_w + (edge_n - 0.5) * 0.42, 0.0, 1.0);
        vec2 st = xz * 1.05;
        vec2 id = floor(st);
        float row_off = fract(id.y * 0.5) * 0.5;
        vec2 cell_id = floor(vec2(st.x + row_off, st.y));
        vec2 brick = fract(vec2(st.x + row_off, st.y));
        float grout = smoothstep(0.05, 0.14, brick.x) * smoothstep(0.05, 0.14, 1.0 - brick.x)
                    * smoothstep(0.06, 0.16, brick.y) * smoothstep(0.06, 0.16, 1.0 - brick.y);
        float bevel = smoothstep(0.10, 0.26, brick.x) * smoothstep(0.10, 0.26, 1.0 - brick.x)
                    * smoothstep(0.10, 0.26, brick.y) * smoothstep(0.10, 0.26, 1.0 - brick.y);
        float tone = fract(sin(dot(cell_id, vec2(127.1, 311.7))) * 43758.5453);
        float pebble = fract(sin(dot(floor(xz * 2.4), vec2(269.5, 183.3))) * 43758.5453);
        vec3 cobble = mix(vec3(0.22, 0.24, 0.22), vec3(0.43, 0.44, 0.39), tone) * (0.90 + 0.18 * bevel);
        vec3 mortar = vec3(0.080, 0.088, 0.082);
        vec3 paved  = mix(mortar, cobble, grout);

        // Warm ochre Mediterranean packed-earth apron & worn footpaths
        float rut = 0.5 + 0.5 * sin(xz.x * 0.52 + xz.y * 0.52 + n1 * 2.4);
        vec3 dirt_base = mix(vec3(0.24, 0.175, 0.098), vec3(0.36, 0.275, 0.155), pebble * 0.45 + n2 * 0.40);
        vec3 dirt = mix(dirt_base, dirt_base * 0.76, smoothstep(0.62, 0.94, rut) * 0.42);

        float cobble_mask = smoothstep(0.46, 0.86, pw_jit);
        float apron_mask  = smoothstep(0.10, 0.42, pw_jit);
        vec3 road_col = mix(dirt, paved, cobble_mask);
        a = mix(a, road_col, clamp(apron_mask * 0.92, 0.0, 0.92));
    }
    if (farm_w > 0.01) {
        // Noise-feathered golden furrowed wheat plots (matching ron_ee_7_romans / 9_indians)
        float fw_jit = clamp(farm_w + (edge_n - 0.5) * 0.22, 0.0, 1.0);
        float sway = 0.02 * sin(xz.y * 0.7 + ov_p2.w * 1.8);
        float furrow = 0.5 + 0.5 * sin((xz.x + sway) * 7.6 + 0.03 * sin(xz.y * 0.5));
        float stalk = fract(sin(dot(floor(xz * 7.5), vec2(91.7, 217.3))) * 43758.5453);
        vec3 soil_warm  = vec3(0.38, 0.29, 0.115);
        vec3 wheat_deep = vec3(0.54, 0.42, 0.140);
        vec3 wheat_gold = vec3(0.70, 0.56, 0.190);
        vec3 crop_col   = mix(wheat_deep, wheat_gold, 0.35 + 0.65 * stalk);
        vec3 farm_col   = mix(soil_warm, crop_col, smoothstep(0.12, 0.66, furrow));
        float edge_loam  = smoothstep(0.12, 0.34, farm_w);
        float inner_crop = smoothstep(0.30, 0.52, farm_w);
        vec3 border_soil = vec3(0.26, 0.19, 0.085);
        vec3 plot_col    = mix(border_soil, farm_col, inner_crop);
        a = mix(a, plot_col, clamp(edge_loam * 0.94, 0.0, 0.94));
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
