#version 460 core

#define RON_OVERLAYS 1
#include "common/world_overlay.glsl"

layout(std140, binding = BIND_UBO_MINIMAP) uniform MinimapBlock {
    vec4 mm_quad[2]; // BL.x, BL.z, BR.x, BR.z, TR.x, TR.z, TL.x, TL.z
    vec4 mm_p;       // fog_on, blip_count, time_s, line_px
};

layout(binding = TEX_MINIMAP_BASE) uniform sampler2D u_minimap_base;

out vec4 frag_color;

float dist_to_seg(vec2 p, vec2 a, vec2 b) {
    vec2 ba = b - a;
    vec2 pa = p - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-4), 0.0, 1.0);
    return length(pa - ba * h);
}

void main() {
    ivec2 coord = ivec2(gl_FragCoord.xy);
    vec2 xz = (vec2(coord) + 0.5) / 512.0 * 4096.0;

    vec3 col = texelFetch(u_minimap_base, coord, 0).rgb;
    col = ovl_territory(col, xz, 800.0);
    if (mm_p.x > 0.5) {
        vec2 f = texture(u_fog, xz * ov_p2.y).rg;
        float vis = f.x;
        float ex = max(f.y, f.x);
        float l = dot(col, vec3(0.299, 0.587, 0.114));
        // Explored-but-shrouded: crisp muted topographic cartography
        vec3 dim = mix(vec3(l) * vec3(0.84, 0.90, 0.96), col, 0.70) * 0.64;
        // Truly unexplored: subtle dark war-table relief strictly <= 11/255 (test_minimap <= 12/255 safe)
        vec3 base_raw = texelFetch(u_minimap_base, coord, 0).rgb;
        float is_water = smoothstep(0.04, 0.25, base_raw.b - base_raw.r);
        vec3 land_unexp = mix(vec3(0.024, 0.029, 0.032), vec3(0.042, 0.043, 0.040), clamp(l * 1.15, 0.0, 1.0));
        vec3 water_unexp = vec3(0.015, 0.022, 0.035);
        vec3 unexp = mix(land_unexp, water_unexp, is_water) * ov_p1.y;
        col = mix(unexp, mix(dim, col, vis), ex);
    }

    vec2 bl = mm_quad[0].xy / 8.0;
    vec2 br = mm_quad[0].zw / 8.0;
    vec2 tr = mm_quad[1].xy / 8.0;
    vec2 tl = mm_quad[1].zw / 8.0;

    vec2 p = gl_FragCoord.xy;
    float d0 = dist_to_seg(p, bl, br);
    float d1 = dist_to_seg(p, br, tr);
    float d2 = dist_to_seg(p, tr, tl);
    float d3 = dist_to_seg(p, tl, bl);
    float dist = min(min(d0, d1), min(d2, d3));

    float line_val = 1.0 - smoothstep(0.6, 1.4, dist);
    col = mix(col, vec3(0.98, 0.88, 0.48), line_val);

    frag_color = vec4(col, 1.0);
}
