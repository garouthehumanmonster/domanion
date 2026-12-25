shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_back, specular_schlick_ggx;

uniform vec3 u_shallow_col = vec3(0.06, 0.42, 0.50);
uniform vec3 u_mid_col     = vec3(0.02, 0.23, 0.38);
uniform vec3 u_deep_col    = vec3(0.01, 0.10, 0.24);

void fragment() {
	vec2 p = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz;
	// Smooth non-grid directional swells + animated wave normal for crisp golden sun-glint!
	float warp = sin(p.x * 0.022 + p.y * 0.016 + TIME * 0.22) * 2.0;
	float a1 = (p.x * 0.062 + p.y * 0.024) + warp * 0.32 + TIME * 0.72;
	float a2 = (p.x * 0.026 - p.y * 0.074) - warp * 0.26 + TIME * 0.54;
	float a3 = (p.x * 0.180 + p.y * 0.110) + TIME * 1.25;
	float s1 = sin(a1);
	float s2 = sin(a2);
	float s3 = sin(a3);
	float swell = s1 * 0.48 + s2 * 0.34 + s3 * 0.18;

	// Analytical wave normal perturbation in world space -> shimmering sunlit sea!
	vec3 nw = normalize(vec3(
		cos(a1) * 0.06 + cos(a3) * 0.035,
		1.0,
		cos(a2) * 0.065 - cos(a3) * 0.028
	));
	NORMAL = normalize((VIEW_MATRIX * vec4(nw, 0.0)).xyz);

	float ndv = clamp(dot(NORMAL, VIEW), 0.0, 1.0);
	float fres = pow(1.0 - ndv, 2.8);
	vec3 base = mix(u_deep_col, u_mid_col, clamp(0.42 + swell * 0.20, 0.0, 1.0));
	vec3 col = mix(base, u_shallow_col, clamp(0.24 + fres * 0.58 + swell * 0.10, 0.0, 1.0));
	float foam = smoothstep(0.82, 0.99, s1 * 0.42 + s2 * 0.34 + s3 * 0.24) * 0.10;
	col = mix(col, vec3(0.82, 0.93, 0.98), foam);

	ALBEDO = col;
	ROUGHNESS = 0.09;
	SPECULAR = 0.85;
	ALPHA = mix(0.78, 0.94, fres);
}
