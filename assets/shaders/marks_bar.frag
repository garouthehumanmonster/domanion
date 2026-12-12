#version 460 core

layout(location = 0) in vec2 v_local;
layout(location = 1) in vec3 v_color;
layout(location = 2) in float v_hp;
layout(location = 3) in vec2 v_size_px;

layout(location = 0) out vec4 o_color;

void main() {
    vec2 p_px = v_local * v_size_px;
    bool is_border = (p_px.x < 1.0) || (p_px.x > v_size_px.x - 1.0)
                  || (p_px.y < 1.0) || (p_px.y > v_size_px.y - 1.0);

    if (is_border) {
        o_color = vec4(0.05, 0.06, 0.08, 0.92);
        return;
    }

    float inner_w = max(v_size_px.x - 2.0, 1.0);
    float inner_h = max(v_size_px.y - 2.0, 1.0);
    float u = clamp((p_px.x - 1.0) / inner_w, 0.0, 1.0);
    float v = clamp((p_px.y - 1.0) / inner_h, 0.0, 1.0);

    if (u <= v_hp) {
        // Subtle vertical gradient for crisp readability over terrain
        float shade = mix(1.12, 0.80, v);
        o_color = vec4(v_color * shade, 0.96);
    } else {
        // Recessed dark trough
        o_color = vec4(0.10, 0.11, 0.14, 0.82);
    }
}
