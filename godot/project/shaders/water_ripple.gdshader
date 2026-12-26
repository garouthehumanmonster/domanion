shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, unshaded;

// Subtle animated white surf & wake ripple rings around harbor dock and moored triremes
uniform float u_speed = 1.6;
uniform float u_strength : hint_range(0.0, 0.85) = 0.42;

void fragment() {
	vec2 uv = UV * 2.0 - 1.0;
	float d = length(uv * vec2(1.0, 1.35));
	float wave = sin(d * 18.0 - TIME * u_speed) * 0.5 + 0.5;
	float ring = smoothstep(0.55, 0.92, wave) * (1.0 - smoothstep(0.30, 0.98, d)) * smoothstep(0.18, 0.40, d);
	ALBEDO = vec3(0.92, 0.96, 0.98);
	ALPHA = ring * u_strength;
}
