shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_back, specular_schlick_ggx;

uniform sampler2D u_water_nrm : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D u_depth_tex : hint_depth_texture, filter_linear, repeat_disable;
uniform vec3 u_shallow_col = vec3(0.08, 0.52, 0.56);
uniform vec3 u_mid_col     = vec3(0.03, 0.28, 0.44);
uniform vec3 u_deep_col    = vec3(0.015, 0.11, 0.25);

varying vec3 v_world_pos;

void vertex() {
	v_world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

void fragment() {
	vec2 p = v_world_pos.xz;
	// True seabed depth using DEPTH_TEXTURE
	float depth_raw = texture(u_depth_tex, SCREEN_UV).r;
	vec3 ndc = vec3(SCREEN_UV * 2.0 - 1.0, depth_raw);
	vec4 view_pos = INV_PROJECTION_MATRIX * vec4(ndc, 1.0);
	view_pos.xyz /= max(view_pos.w, 0.0001);
	float water_depth = max(0.0, (-view_pos.z) - (-VERTEX.z));

	// 2 rotated non-repeating wave normal maps (fast & zero diagonal tiling!)
	mat2 rot = mat2(vec2(0.76, -0.65), vec2(0.65, 0.76));
	vec2 uv1 = p * 0.036 + vec2(TIME * 0.016, TIME * 0.010);
	vec2 uv2 = (rot * p) * 0.012 + vec2(-TIME * 0.008, TIME * 0.013);
	vec3 wave_n = mix(texture(u_water_nrm, uv1).rgb, texture(u_water_nrm, uv2).rgb, 0.50);

	float shallow_t = exp(-water_depth * 0.16);
	float mid_t = exp(-water_depth * 0.042);
	vec3 col = mix(u_deep_col, u_mid_col, mid_t);
	col = mix(col, u_shallow_col, shallow_t * 0.88);

	// Crisp animated shoreline surf foam strictly along depth < 1.1m
	float foam_wave = sin(water_depth * 7.5 - TIME * 2.8 + wave_n.r * 5.0) * 0.5 + 0.5;
	float shore_foam = (1.0 - smoothstep(0.0, 1.15, water_depth)) * smoothstep(0.32, 0.85, foam_wave + 0.35 * (1.0 - water_depth));
	col = mix(col, vec3(0.90, 0.96, 0.98), clamp(shore_foam * 0.85, 0.0, 0.92));

	ALBEDO = col;
	NORMAL_MAP = wave_n;
	NORMAL_MAP_DEPTH = 0.58;
	ROUGHNESS = 0.08;
	SPECULAR = 0.88;
	ALPHA = clamp(mix(0.42, 0.97, 1.0 - exp(-water_depth * 0.22)) + shore_foam * 0.45, 0.38, 0.97);
}
