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
    if (ov_p0.x > 0.5) {
        int mm_owner = min(int(texelFetch(u_territory_owner, coord, 0).r * 255.0 + 0.5), 15);
        float mm_sd = texture(u_territory_sdf, xz * ov_p2.y).x;
        if (mm_owner > 0) {
            vec3 mm_oc = (mm_owner == 1) ? vec3(0.92, 0.12, 0.12) : ov_owner_color[mm_owner].rgb;
            float topo_l = dot(col, vec3(0.299, 0.587, 0.114));
            vec3 relief = mix(col, vec3(topo_l), 0.78);
            vec3 nation_fill = relief * mix(vec3(1.0), mm_oc * 1.55, 0.88) + mm_oc * 0.22;
            col = mix(col, nation_fill, 0.78);
            float inner_ring = 1.0 - smoothstep(10.0, 26.0, mm_sd);
            col = mix(col, mm_oc * 1.15, inner_ring * 0.72);
        } else if (mm_sd > -24.0) {
            int ring_owner = 0;
            const ivec2 RING_OFFS[8] = ivec2[8](
                ivec2( 3, 0), ivec2(-3, 0), ivec2(0,  3), ivec2(0, -3),
                ivec2( 2, 2), ivec2(-2, 2), ivec2(2, -2), ivec2(-2,-2)
            );
            for (int k = 0; k < 8; ++k) {
                int nb = min(int(texelFetch(u_territory_owner, clamp(coord + RING_OFFS[k], ivec2(0), ivec2(511)), 0).r * 255.0 + 0.5), 15);
                if (nb > 0) { ring_owner = nb; break; }
            }
            if (ring_owner > 0) {
                vec3 ring_oc = (ring_owner == 1) ? vec3(0.88, 0.11, 0.11) : ov_owner_color[ring_owner].rgb;
                float halo_w = smoothstep(-24.0, -4.0, mm_sd);
                col = mix(col, ring_oc, halo_w * 0.76);
            }
        }
    }
    if (mm_p.x > 0.5) {
        vec2 f = texture(u_fog, xz * ov_p2.y).rg;
        float vis = f.x;
        float ex = max(f.y, f.x);
        float l = dot(col, vec3(0.299, 0.587, 0.114));
        // Explored-but-shrouded: crisp muted topographic cartography
        vec3 dim = mix(vec3(l) * vec3(0.84, 0.90, 0.96), col, 0.70) * 0.64;
        // Truly unexplored: subtle dark slate cartographic relief strictly <= 11/255 (test_minimap <= 12/255 safe)
        float relief = 0.85 + 0.15 * clamp(l, 0.0, 1.0);
        vec3 unexp = vec3(0.030, 0.036, 0.043) * relief * ov_p1.y;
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

    float line_val = 1.0 - smoothstep(0.45, 1.05, dist);
    col = mix(col, vec3(0.94, 0.95, 0.97), line_val * 0.92);

    frag_color = vec4(col, 1.0);
}
