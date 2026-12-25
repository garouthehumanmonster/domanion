shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, unshaded;

uniform vec4 u_color : source_color = vec4(0.82, 0.22, 0.18, 0.68);
uniform float u_inner = 0.72;
uniform float u_outer = 0.90;

void fragment() {
	vec2 p = (UV - vec2(0.5)) * 2.0;
	float r = length(p);
	float mid = (u_inner + u_outer) * 0.5;
	float hw = (u_outer - u_inner) * 0.5;
	float d = abs(r - mid) / max(hw, 0.001);
	float ring = 1.0 - smoothstep(0.35, 1.05, d);
	// Soft subtle interior disk tint for crisp grounding without neon plastic hoop look
	float core_fade = (1.0 - smoothstep(0.0, u_inner, r)) * 0.10;
	float alpha = clamp(ring * u_color.a + core_fade * u_color.a, 0.0, 1.0);
	if (alpha < 0.01) discard;
	ALBEDO = u_color.rgb;
	ALPHA = alpha;
}
