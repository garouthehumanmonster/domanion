#version 460 core

layout(binding = TEX_MSDF) uniform sampler2D u_msdf;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec2 v_local;
layout(location = 2) in vec4 v_owner_col;
layout(location = 3) in float v_alpha;
layout(location = 4) flat in uint v_shape;

layout(location = 0) out vec4 o_color;

float median3(float r, float g, float b) {
    return max(min(r, g), min(max(r, g), b));
}

float badge_sdf(vec2 p, uint shape) {
    if (shape == 0u) {
        // Ground unit: crisp circle
        return length(p) - 0.46;
    } else if (shape == 1u) {
        // Air unit: diamond
        return (abs(p.x) + abs(p.y)) - 0.46;
    } else if (shape == 2u) {
        // Naval unit: wide hexagon
        vec2 q = abs(p);
        return max(q.y * 0.866 + q.x * 0.5, q.x) - 0.44;
    }
    // Building: rounded square
    vec2 d = abs(p) - vec2(0.36);
    return length(max(d, vec2(0.0))) + min(max(d.x, d.y), 0.0) - 0.08;
}

void main() {
    vec2 p = v_local - vec2(0.5);
    float sd = badge_sdf(p, v_shape);
    float aa = max(fwidth(sd), 0.02);
    float mask = 1.0 - smoothstep(-aa, aa, sd);
    if (mask <= 0.005) discard;

    // Dark border rim + owner-tinted badge interior
    float border = smoothstep(-0.085 - aa, -0.085 + aa, sd);
    vec3 bg = mix(v_owner_col.rgb * 0.82 + vec3(0.06), vec3(0.05, 0.06, 0.08), border);

    // Sample MSDF icon glyph
    vec3 msdf = texture(u_msdf, v_uv).rgb;
    float sig = median3(msdf.r, msdf.g, msdf.b) - 0.5;
    float px_dist = sig * 4.0;
    float glyph = clamp(px_dist + 0.5, 0.0, 1.0);
    // Keep glyph inside inner badge area
    glyph *= (1.0 - border);

    vec3 col = mix(bg, vec3(0.98, 0.98, 1.0), glyph * 0.95);
    float out_a = clamp(mask * v_alpha * 0.92, 0.0, 1.0);
    o_color = vec4(col, out_a);
}
