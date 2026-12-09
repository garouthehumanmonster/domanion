#version 460 core

layout(binding = TEX_HUD_FONT) uniform sampler2D u_hud_font;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;

out vec4 frag_color;

void main() {
    if (v_uv.x < 0.0) {
        frag_color = v_color;
    } else {
        float mask = texture(u_hud_font, v_uv).r;
        frag_color = vec4(v_color.rgb, v_color.a * mask);
    }
}
