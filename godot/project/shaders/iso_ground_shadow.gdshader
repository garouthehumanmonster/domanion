shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, unshaded;

// Soft directional isometric ground shadow + tight contact AO skirt for 2.5D sprites
// Casts gently toward lower-right (+X, +Z) matching upper-left baked sprite sunlight.
uniform float u_strength : hint_range(0.0, 0.85) = 0.44;
uniform vec2 u_cast_offset = vec2(0.18, 0.14);

void fragment() {
	vec2 uv = UV * 2.0 - 1.0;
	// Tight contact AO directly under the isometric diamond footprint
	float d_core = length(uv * vec2(1.05, 1.35));
	float core_ao = (1.0 - smoothstep(0.32, 0.88, d_core)) * 0.75;
	// Soft directional cast shadow toward lower-right
	vec2 suv = (uv - u_cast_offset) * vec2(0.82, 1.12);
	float cast_sh = (1.0 - smoothstep(0.28, 0.98, length(suv))) * 0.55;
	float a = clamp(max(core_ao, cast_sh), 0.0, 1.0) * u_strength;
	ALBEDO = vec3(0.05, 0.06, 0.09);
	ALPHA = a;
}
