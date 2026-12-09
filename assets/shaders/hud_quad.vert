#version 460 core

struct HudQuad {
    vec4 rect;  // x, y, w, h in top-down window pixels
    vec4 uv;    // u0, v0, u1, v1 (uv.x < 0.0 => solid untextured quad)
    vec4 color; // r, g, b, a
};

layout(std430, binding = BIND_SSBO_HUD_QUADS) readonly buffer HudQuads {
    HudQuad quads[];
};

layout(location = 0) uniform vec2 u_inv_screen;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;

const vec2 K_CORNERS[6] = vec2[6](
    vec2(0.0, 0.0),
    vec2(1.0, 0.0),
    vec2(1.0, 1.0),
    vec2(0.0, 0.0),
    vec2(1.0, 1.0),
    vec2(0.0, 1.0)
);

void main() {
    HudQuad q = quads[gl_InstanceID];
    vec2 c = K_CORNERS[gl_VertexID];
    vec2 px = q.rect.xy + c * q.rect.zw;
    vec2 ndc = vec2(px.x * u_inv_screen.x * 2.0 - 1.0,
                    1.0 - px.y * u_inv_screen.y * 2.0);
    gl_Position = vec4(ndc, 0.0, 1.0);
    if (q.uv.x < 0.0) {
        v_uv = vec2(-1.0, 0.0);
    } else {
        v_uv = mix(q.uv.xy, q.uv.zw, c);
    }
    v_color = q.color;
}
