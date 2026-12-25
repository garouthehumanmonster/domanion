shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx;

uniform sampler2D u_territory_border_tex : filter_linear, repeat_disable, hint_default_transparent;
uniform sampler2D u_fow_tex : filter_linear, repeat_disable, hint_default_white;
uniform float u_world_size = 4096.0;
uniform float u_has_territory = 0.0;
uniform float u_has_fow = 0.0;

varying vec3 v_world_pos;
varying vec3 v_world_normal;

float hash21(vec2 p) {
	p = fract(p * vec2(123.34, 456.21));
	p += dot(p, p + 45.32);
	return fract(p.x * p.y);
}

float vnoise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	vec2 u = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash21(i), hash21(i + vec2(1.0, 0.0)), u.x),
	           mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), u.x), u.y);
}

void vertex() {
	v_world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	v_world_normal = normalize((MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz);
}

void fragment() {
	vec2 xz = v_world_pos.xz;
	float n = vnoise(xz * 0.016);
	vec3 meadow = mix(vec3(0.065, 0.145, 0.048), vec3(0.195, 0.240, 0.078), n);
	float slope_rock = 1.0 - smoothstep(0.56, 0.78, clamp(v_world_normal.y, 0.0, 1.0));
	vec3 rock_col = mix(vec3(0.19, 0.17, 0.15), vec3(0.38, 0.33, 0.27), n);
	vec3 col = mix(meadow, rock_col, slope_rock);
	float beach = 1.0 - smoothstep(0.0, 5.2, v_world_pos.y);
	col = mix(col, vec3(0.48, 0.40, 0.25), beach * 0.92);
	float seabed = 1.0 - smoothstep(-6.5, -0.2, v_world_pos.y);
	col = mix(col, vec3(0.06, 0.19, 0.22), seabed * 0.82);

	if (u_has_territory > 0.5) {
		vec4 border = texture(u_territory_border_tex, clamp(xz / u_world_size, vec2(0.0), vec2(1.0)));
		col = mix(col, border.rgb, border.a);
	}
	if (u_has_fow > 0.5) {
		float f = texture(u_fow_tex, clamp(xz / u_world_size, vec2(0.0), vec2(1.0))).r;
		float vis_gain = mix(0.24, mix(0.58, 1.0, smoothstep(0.45, 0.90, f)), smoothstep(0.05, 0.45, f));
		col = mix(vec3(0.07, 0.10, 0.14), col, vis_gain);
	}
	ALBEDO = col;
	ROUGHNESS = 0.94;
	SPECULAR = 0.05;
	METALLIC = 0.0;
}
