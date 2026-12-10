#version 460 core

layout(binding = TEX_HUD_FONT) uniform sampler2D u_hud_font;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) in vec2 v_local;
layout(location = 3) flat in vec2 v_ring; // x = ring_thickness_frac, y = fill_alpha

out vec4 frag_color;

void main() {
    if (v_uv.x <= -1.5) {
        float r = length(v_local);
        float aa = max(fwidth(r), 0.015);
        float outer = 1.0 - smoothstep(1.0 - aa, 1.0 + aa, r);
        float inner_r = max(0.0, 1.0 - v_ring.x);
        float ring_mask = outer * smoothstep(inner_r - aa, inner_r + aa, r);
        float fill_mask = outer * (1.0 - smoothstep(inner_r - aa, inner_r + aa, r)) * v_ring.y;
        float alpha = clamp(ring_mask + fill_mask, 0.0, 1.0) * v_color.a;
        if (alpha <= 0.004) discard;
        frag_color = vec4(v_color.rgb, alpha);
    } else if (v_uv.x < 0.0) {
        frag_color = v_color;
    } else {
        float mask = texture(u_hud_font, v_uv).r;
        frag_color = vec4(v_color.rgb, v_color.a * mask);
    }
}
