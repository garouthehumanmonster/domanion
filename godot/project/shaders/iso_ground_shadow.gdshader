shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, unshaded;

// Crisp isometric contact AO + soft lower-right directional shadow (upper-left sun)
uniform float u_strength : hint_range(0.0, 0.85) = 0.56;
uniform vec2 u_cast_offset = vec2(0.24, 0.18);

void fragment() {
	vec2 uv = UV * 2.0 - 1.0;
	// Tight dark contact AO directly under the building/tree base
	float d_core = length(uv * vec2(1.18, 1.50));
	float core_ao = (1.0 - smoothstep(0.26, 0.78, d_core)) * 0.88;
	// Soft directional cast shadow toward lower-right
	vec2 suv = (uv - u_cast_offset) * vec2(0.84, 1.15);
	float cast_sh = (1.0 - smoothstep(0.22, 0.94, length(suv))) * 0.52;
	float a = clamp(max(core_ao, cast_sh), 0.0, 1.0) * u_strength;
	ALBEDO = vec3(0.04, 0.05, 0.08);
	ALPHA = a;
}
