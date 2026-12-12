#version 460 core

struct IconGpu {
    vec4  rect;    // screen x, y, w, h (top-down px)
    uint  icon_id; // 0..31
    uint  owner;   // 0..15
    float alpha;   // 0..1
    uint  shape;   // 0..3
};

layout(std140, binding = BIND_UBO_MARKS) uniform MarksUbo {
    vec4 u_icon_p;
    vec4 u_bar_p;
    vec4 u_screen;
    vec4 u_atlas;
    vec4 u_owner_color[16];
    vec4 u_icon_uv[32];
};

layout(std430, binding = BIND_SSBO_ICONS) readonly buffer IconsBlock {
    IconGpu b_icons[];
};

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec2 v_local;
layout(location = 2) out vec4 v_owner_col;
layout(location = 3) out float v_alpha;
layout(location = 4) flat out uint v_shape;

const vec2 QUAD_POS[6] = vec2[6](
    vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(1.0, 1.0),
    vec2(0.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0)
);

void main() {
    IconGpu ic = b_icons[gl_InstanceID];
    vec2 q = QUAD_POS[gl_VertexID % 6];

    vec2 px = ic.rect.xy + q * ic.rect.zw;
    vec2 ndc = vec2(px.x * u_screen.z * 2.0 - 1.0,
                    1.0 - px.y * u_screen.w * 2.0);
    gl_Position = vec4(ndc, 0.0, 1.0);

    vec4 uv_rect = u_icon_uv[ic.icon_id & 31u];
    v_uv        = mix(uv_rect.xy, uv_rect.zw, q);
    v_local     = q;
    v_owner_col = u_owner_color[ic.owner & 15u];
    v_alpha     = ic.alpha;
    v_shape     = ic.shape;
}
