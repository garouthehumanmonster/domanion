#version 460 core

struct BarGpu {
    vec4  rect;    // screen x0, y0, w, h (top-down px)
    float color_r;
    float color_g;
    float color_b;
    float hp;      // 0..1
};

layout(std140, binding = BIND_UBO_MARKS) uniform MarksUbo {
    vec4 u_icon_p;
    vec4 u_bar_p;
    vec4 u_screen;
    vec4 u_atlas;
    vec4 u_owner_color[16];
    vec4 u_icon_uv[32];
};

layout(std430, binding = BIND_SSBO_BARS) readonly buffer BarsBlock {
    BarGpu b_bars[];
};

layout(location = 0) out vec2 v_local;
layout(location = 1) out vec3 v_color;
layout(location = 2) out float v_hp;
layout(location = 3) out vec2 v_size_px;

const vec2 QUAD_POS[6] = vec2[6](
    vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(1.0, 1.0),
    vec2(0.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0)
);

void main() {
    BarGpu bar = b_bars[gl_InstanceID];
    vec2 q = QUAD_POS[gl_VertexID % 6];

    // Expand by 1 px border on all sides for crisp dark frame
    vec2 origin = bar.rect.xy - vec2(1.0);
    vec2 size   = bar.rect.zw + vec2(2.0);
    vec2 px     = origin + q * size;

    vec2 ndc = vec2(px.x * u_screen.z * 2.0 - 1.0,
                    1.0 - px.y * u_screen.w * 2.0);
    gl_Position = vec4(ndc, 0.0, 1.0);

    v_local   = q;
    v_color   = vec3(bar.color_r, bar.color_g, bar.color_b);
    v_hp      = bar.hp;
    v_size_px = size;
}
