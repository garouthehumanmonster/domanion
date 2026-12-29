#version 460 core

layout(binding = TEX_MINIMAP_BASE) uniform sampler2D u_minimap_target;

layout(location = 0) in vec2 v_uv;
out vec4 frag_color;

void main() {
    vec2 uv = vec2(v_uv.x, 1.0 - v_uv.y);
    vec4 col = texture(u_minimap_target, uv);
    float peak = max(col.r, max(col.g, col.b));
    float unexp_mask = 1.0 - smoothstep(0.046, 0.085, peak);
    vec3 lifted = col.rgb + vec3(0.048, 0.062, 0.086) * unexp_mask;
    frag_color = vec4(lifted, 1.0);
}
