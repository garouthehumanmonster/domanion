#version 460 core

struct HudQuad {
    vec4 rect;  // x, y, w, h in top-down window pixels
    vec4 uv;    // u0, v0, u1, v1 (uv.x <= -1.5 => SDF ring; uv.x < 0 => solid; uv.w < 0 => bitmap fallback; else => TEX_MSDF)
    vec4 color; // r, g, b, a
};

layout(std430, binding = BIND_SSBO_HUD_QUADS) readonly buffer HudQuads {
    HudQuad quads[];
};

layout(location = 0) uniform vec2 u_inv_screen;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;
layout(location = 2) out vec2 v_local;
layout(location = 3) flat out vec2 v_ring;
layout(location = 4) flat out float v_mode; // 0=solid, 1=ring, 2=MSDF, 3=bitmap fallback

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
    v_local = c * 2.0 - 1.0;
    v_ring = vec2(q.uv.z, q.uv.w);
    if (q.uv.x <= -2.5) {
        v_uv = vec2(0.0);
        v_mode = 6.0;
    } else if (q.uv.x <= -1.5) {
        v_uv = vec2(0.0);
        v_mode = 1.0;
    } else if (q.uv.x < 0.0) {
        v_uv = vec2(0.0);
        v_mode = 0.0;
    } else if (q.uv.w < 0.0) {
        v_uv = mix(vec2(q.uv.x, -q.uv.y), vec2(q.uv.z, -q.uv.w), c);
        v_mode = 3.0;
    } else if (q.uv.x >= 4.0) {
        v_uv = mix(q.uv.xy - vec2(4.0), q.uv.zw - vec2(4.0), c);
        v_mode = 5.0;
    } else if (q.uv.x >= 2.0) {
        v_uv = mix(q.uv.xy - vec2(2.0), q.uv.zw - vec2(2.0), c);
        v_mode = 4.0;
    } else {
        v_uv = mix(q.uv.xy, q.uv.zw, c);
        v_mode = 2.0;
    }
    v_color = q.color;
}
