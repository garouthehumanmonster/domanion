shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, unshaded;

// Subtle animated white surf & wake ripple rings around harbor dock and moored triremes
uniform float u_speed = 1.6;
uniform float u_strength : hint_range(0.0, 0.95) = 0.62;

void fragment() {
	vec2 uv = UV * 2.0 - 1.0;
	float d = length(uv * vec2(1.0, 1.32));
	float wave = sin(d * 15.0 - TIME * u_speed) * 0.5 + 0.5;
	float foam = smoothstep(0.42, 0.88, wave) * (1.0 - smoothstep(0.35, 0.98, d)) * smoothstep(0.16, 0.36, d);
	float wet_base = (1.0 - smoothstep(0.18, 0.46, d)) * 0.34;
	ALBEDO = mix(vec3(0.14, 0.34, 0.38), vec3(0.94, 0.97, 0.99), smoothstep(0.05, 0.25, foam));
	ALPHA = clamp(max(foam * u_strength, wet_base), 0.0, 0.85);
}
