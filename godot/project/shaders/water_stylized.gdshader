shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_back, specular_schlick_ggx;

uniform vec3 u_shallow_col = vec3(0.06, 0.40, 0.48);
uniform vec3 u_mid_col     = vec3(0.02, 0.22, 0.36);
uniform vec3 u_deep_col    = vec3(0.01, 0.10, 0.24);

void fragment() {
	vec2 p = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz;
	// Smooth elongated wind-driven Mediterranean swells (no repeating polka-dot peaks!)
	float warp = sin(p.x * 0.025 + p.y * 0.018 + TIME * 0.25) * 2.2;
	float s1 = sin((p.x * 0.055 + p.y * 0.018) + warp * 0.35 + TIME * 0.65);
	float s2 = sin((p.x * 0.022 - p.y * 0.068) - warp * 0.28 + TIME * 0.48);
	float s3 = sin((p.x * 0.140 + p.y * 0.050) + s2 * 0.6 + TIME * 1.05);
	float swell = s1 * 0.46 + s2 * 0.34 + s3 * 0.20;
	float ndv = clamp(dot(NORMAL, VIEW), 0.0, 1.0);
	float fres = pow(1.0 - ndv, 2.8);
	vec3 base = mix(u_deep_col, u_mid_col, clamp(0.42 + swell * 0.22, 0.0, 1.0));
	vec3 col = mix(base, u_shallow_col, clamp(0.24 + fres * 0.58 + swell * 0.12, 0.0, 1.0));
	// Soft shimmering sea-foam streaks only along broad wave bands
	float foam = smoothstep(0.76, 0.99, s1 * 0.65 + s3 * 0.35) * 0.18;
	col = mix(col, vec3(0.82, 0.94, 0.98), foam);
	ALBEDO = col;
	ROUGHNESS = 0.20;
	SPECULAR = 0.58;
	ALPHA = mix(0.78, 0.93, fres);
}
