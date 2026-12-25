shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_back, specular_schlick_ggx;

uniform vec3 u_shallow_col = vec3(0.08, 0.48, 0.56);
uniform vec3 u_deep_col    = vec3(0.02, 0.16, 0.34);

void fragment() {
	vec2 p = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz;
	float w1 = sin(p.x * 0.12 + TIME * 1.1) * cos(p.y * 0.09 - TIME * 0.8);
	float w2 = sin(p.x * 0.27 - p.y * 0.19 + TIME * 1.7);
	float ripple = w1 * 0.6 + w2 * 0.4;
	float ndv = clamp(dot(NORMAL, VIEW), 0.0, 1.0);
	float fres = pow(1.0 - ndv, 3.0);
	vec3 col = mix(u_deep_col, u_shallow_col, 0.42 + ripple * 0.10 + fres * 0.25);
	ALBEDO = col;
	ROUGHNESS = 0.22;
	SPECULAR = 0.55;
	ALPHA = mix(0.76, 0.92, fres);
}
