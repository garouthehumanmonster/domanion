#version 460 core

in vec2 v_local_px;
in float v_r;
flat in vec3 v_color;
flat in uint v_shape;

out vec4 frag_color;

// 5-pointed star SDF centered at origin, radius r
float sd_star5(vec2 p, float r) {
    const vec2 k1 = vec2(0.809016994375, -0.587785252292);
    const vec2 k2 = vec2(-k1.x, k1.y);
    p.x = abs(p.x);
    p -= 2.0 * max(dot(k1, p), 0.0) * k1;
    p -= 2.0 * max(dot(k2, p), 0.0) * k2;
    p.x = abs(p.x);
    p.y -= r;
    vec2 ba = 0.45 * vec2(-k1.y, k1.x) - vec2(0.0, 1.0);
    float h = clamp(dot(p, ba) / dot(ba, ba), 0.0, r);
    return length(p - ba * h) * sign(p.y * ba.x - p.x * ba.y);
}

void main() {
    if (v_shape == 254u) {
        // RoN:EE framed cartographic city square with crisp dark outer rim
        float d = max(abs(v_local_px.x), abs(v_local_px.y)) - v_r * 0.82;
        float fill = 1.0 - smoothstep(-0.35, 0.45, d);
        float rim  = 1.0 - smoothstep(0.65, 1.35, d);
        if (rim <= 0.0) discard;
        vec3 col = mix(vec3(0.08, 0.06, 0.03), v_color, fill);
        frag_color = vec4(col, rim);
        return;
    }
    if (v_shape == 253u) {
        // Rare Resource diamond marker with crisp dark rim
        float d = (abs(v_local_px.x) + abs(v_local_px.y)) - v_r;
        float fill = 1.0 - smoothstep(-0.3, 0.7, d);
        float rim  = 1.0 - smoothstep(0.6, 1.4, d);
        if (rim <= 0.0) discard;
        vec3 col = mix(vec3(0.06, 0.06, 0.10), v_color, fill);
        frag_color = vec4(col, rim);
        return;
    }

    // Standard circular blip (alpha == 255, preserves test_minimap.cpp exact contract)
    float dist = length(v_local_px);
    float alpha = 1.0 - smoothstep(v_r - 1.0, v_r, dist);
    if (alpha <= 0.0) discard;
    frag_color = vec4(v_color, alpha);
}
