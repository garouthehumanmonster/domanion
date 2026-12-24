#version 460 core

layout(binding = TEX_MSDF)     uniform sampler2D u_msdf_atlas;
layout(binding = TEX_HUD_FONT)  uniform sampler2D u_hud_font;
layout(binding = TEX_HUD_ART)   uniform sampler2D u_hud_art;
layout(binding = TEX_HUD_TITLE) uniform sampler2D u_hud_title;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) in vec2 v_local;
layout(location = 3) flat in vec2 v_ring; // x = ring_thickness_frac, y = fill_alpha
layout(location = 4) flat in float v_mode;

out vec4 frag_color;

float msdf_median(float r, float g, float b) {
    return max(min(r, g), min(max(r, g), b));
}

void main() {
    if (v_mode > 0.5 && v_mode < 1.5) {
        // SDF ellipse ring
        float r = length(v_local);
        float aa = max(fwidth(r), 0.015);
        float outer = 1.0 - smoothstep(1.0 - aa, 1.0 + aa, r);
        float inner_r = max(0.0, 1.0 - v_ring.x);
        float ring_mask = outer * smoothstep(inner_r - aa, inner_r + aa, r);
        float fill_mask = outer * (1.0 - smoothstep(inner_r - aa, inner_r + aa, r)) * v_ring.y;
        float alpha = clamp(ring_mask + fill_mask, 0.0, 1.0) * v_color.a;
        if (alpha <= 0.004) discard;
        frag_color = vec4(v_color.rgb, alpha);
    } else if (v_mode < 0.5) {
        // Solid panel / bar quad
        frag_color = v_color;
    } else if (v_mode < 2.5) {
        // Razor-sharp Chlumsky MSDF typography & icons from TEX_MSDF (slot 21, 1024x512 RGBA8, RANGE_PX=4.0)
        vec3 s = texture(u_msdf_atlas, v_uv).rgb;
        float sd = msdf_median(s.r, s.g, s.b);
        vec2 unit_range = vec2(4.0) / vec2(textureSize(u_msdf_atlas, 0));
        vec2 screen_tex_size = vec2(1.0) / max(fwidth(v_uv), vec2(1e-6));
        float screen_px_range = max(0.5 * dot(unit_range, screen_tex_size), 1.0);
        float weight_bias = mix(0.035, 0.0, clamp((screen_px_range - 1.0) / 1.4, 0.0, 1.0));
        float screen_px_dist = screen_px_range * (sd - 0.5 + weight_bias);
        float alpha = smoothstep(-0.55, 0.55, screen_px_dist) * v_color.a;
        if (alpha <= 0.004) discard;
        frag_color = vec4(v_color.rgb, alpha);
    } else if (v_mode < 3.5) {
        // Fallback 5x7 bitmap font (when UiAtlas is not bound)
        float mask = texture(u_hud_font, v_uv).r;
        frag_color = vec4(v_color.rgb, v_color.a * mask);
    } else if (v_mode < 4.5) {
        // 2026 Painted 4x4 RTS Icon Atlas (TEX_HUD_ART)
        vec4 texel = texture(u_hud_art, v_uv);
        frag_color = texel * v_color;
    } else if (v_mode > 5.5) {
        // Procedural historical 45-deg chamfer + top-left warm brass bevel / bottom-right dark recess
        vec2 p = abs(v_local);
        vec2 fw = max(fwidth(v_local), vec2(0.004));
        float aa = max(fw.x, fw.y);
        float chamfer = (v_ring.y > 0.0) ? clamp(v_ring.y, 0.0, 0.45) : 0.08;
        float d_box = max(p.x - 1.0, p.y - 1.0);
        float d_chamfer = (p.x + p.y - (2.0 - chamfer)) * 0.70710678;
        float sd = max(d_box, d_chamfer);
        if (sd > aa) discard;
        float edge_alpha = 1.0 - smoothstep(-aa, aa, sd);
        float bevel_w = (v_ring.x > 0.0) ? clamp(v_ring.x, 0.005, 0.35) : max(aa * 2.5, 0.035);
        float border = smoothstep(-bevel_w - aa, -bevel_w + aa, sd);
        float diag = (v_local.x + v_local.y) * 0.5;
        vec3 brass = vec3(0.76, 0.62, 0.34);
        vec3 recess = vec3(0.08, 0.07, 0.05);
        vec3 rim_col = mix(brass, recess, smoothstep(-0.35, 0.35, diag));
        vec3 col = mix(v_color.rgb, rim_col, border * 0.85);
        frag_color = vec4(col, v_color.a * edge_alpha);
    } else {
        // 2026 Painted Title Screen Key Art (TEX_HUD_TITLE)
        vec4 texel = texture(u_hud_title, v_uv);
        frag_color = texel * v_color;
    }
}
