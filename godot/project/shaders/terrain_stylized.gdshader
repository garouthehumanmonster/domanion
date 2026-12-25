shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx;

uniform vec2 u_plaza_center = vec2(2048.0, 2048.0);
uniform vec2 u_barracks_pos = vec2(2076.0, 2048.0);
uniform vec2 u_clash_center = vec2(2110.0, 2060.0);
uniform float u_world_size = 4096.0;
uniform float u_has_territory = 0.0;
uniform float u_has_fow = 0.0;

uniform sampler2D u_territory_border_tex : filter_linear, repeat_disable, hint_default_transparent;
uniform sampler2D u_fow_tex : filter_linear, repeat_disable, hint_default_white;

// Real CC0 1K PBR Texture Sets (Grass004, Ground048, PavingStones070, Ground054, Rock030)
uniform sampler2D u_grass_alb : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D u_grass_nrm : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D u_grass_rgh : filter_linear_mipmap_anisotropic, repeat_enable;

uniform sampler2D u_dirt_alb  : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D u_dirt_nrm  : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D u_dirt_rgh  : filter_linear_mipmap_anisotropic, repeat_enable;

uniform sampler2D u_cob_alb   : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D u_cob_nrm   : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D u_cob_rgh   : filter_linear_mipmap_anisotropic, repeat_enable;

uniform sampler2D u_sand_alb  : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D u_sand_nrm  : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D u_sand_rgh  : filter_linear_mipmap_anisotropic, repeat_enable;

uniform sampler2D u_rock_alb  : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D u_rock_nrm  : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D u_rock_rgh  : filter_linear_mipmap_anisotropic, repeat_enable;

varying vec3 v_world_pos;
varying vec3 v_world_normal;

float pwave(vec2 p) {
	float v = 0.0;
	v += sin(p.x * 1.00 + p.y * 0.43) * cos(p.y * 0.87 - p.x * 0.31) * 0.38;
	v += sin(p.x * 2.13 - p.y * 1.71 + 1.4) * cos(p.x * 0.77 + p.y * 2.29 - 0.8) * 0.24;
	return clamp(v * 0.72 + 0.5, 0.0, 1.0);
}

float sd_segment(vec2 p, vec2 a, vec2 b) {
	vec2 pa = p - a;
	vec2 ba = b - a;
	float h = clamp(dot(pa, ba) / max(dot(ba, ba), 0.0001), 0.0, 1.0);
	return length(pa - ba * h);
}

// Dual-scale rotated PBR sampling kills visible tiling repetition across 4K terrain
vec3 sample_pbr_dual(sampler2D tex, vec2 uv1, vec2 uv2, float w) {
	return mix(texture(tex, uv1).rgb, texture(tex, uv2).rgb, w);
}

void vertex() {
	v_world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	v_world_normal = normalize((MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz);
}

void fragment() {
	vec2 xz = v_world_pos.xz;
	mat2 rot = mat2(vec2(0.80, -0.60), vec2(0.60, 0.80));
	vec2 uv_near = xz * 0.095;
	vec2 uv_far  = (rot * xz) * 0.023 + vec2(17.3, 9.1);
	float blend_m = pwave(xz * 0.017);
	float macro_var = pwave(xz * 0.011 + vec2(4.2, 8.7));

	// Sample 5 real CC0 PBR sets
	vec3 g_alb = sample_pbr_dual(u_grass_alb, uv_near, uv_far, blend_m * 0.55) * mix(vec3(0.76, 0.86, 0.68), vec3(1.06, 1.02, 0.74), macro_var);
	vec3 g_nrm = sample_pbr_dual(u_grass_nrm, uv_near, uv_far, blend_m * 0.45);
	float g_rgh = mix(texture(u_grass_rgh, uv_near).r, texture(u_grass_rgh, uv_far).r, blend_m * 0.45);

	vec3 d_alb = sample_pbr_dual(u_dirt_alb, xz * 0.11, (rot * xz) * 0.031, blend_m * 0.40) * vec3(1.62, 1.52, 1.24);
	vec3 d_nrm = texture(u_dirt_nrm, xz * 0.11).rgb;
	float d_rgh = texture(u_dirt_rgh, xz * 0.11).r;

	vec3 c_alb = texture(u_cob_alb, xz * 0.16).rgb * vec3(1.04, 0.98, 0.88);
	vec3 c_nrm = texture(u_cob_nrm, xz * 0.16).rgb;
	float c_rgh = texture(u_cob_rgh, xz * 0.16).r;

	vec3 s_alb = sample_pbr_dual(u_sand_alb, xz * 0.08, (rot * xz) * 0.022, blend_m * 0.45);
	vec3 s_nrm = texture(u_sand_nrm, xz * 0.08).rgb;
	float s_rgh = texture(u_sand_rgh, xz * 0.08).r;

	vec2 rk_uv = xz * 0.065;
	vec3 r_alb = sample_pbr_dual(u_rock_alb, rk_uv, (rot * xz) * 0.021, 0.35);
	vec3 r_nrm = texture(u_rock_nrm, rk_uv).rgb;
	float r_rgh = texture(u_rock_rgh, rk_uv).r;

	// Town plaza & feathered dirt road masks
	float n_edge = (pwave(xz * 0.095) - 0.5) * 4.4;
	float d_plaza = length(xz - u_plaza_center) + n_edge;
	float d_barr  = length(xz - u_barracks_pos) + n_edge * 0.8;
	float d_road1 = sd_segment(xz, u_plaza_center, u_barracks_pos) + n_edge * 0.55;
	vec2 rb_ba = u_clash_center - u_barracks_pos;
	float rb_t = clamp(dot(xz - u_barracks_pos, rb_ba) / max(dot(rb_ba, rb_ba), 0.0001), 0.0, 1.0);
	float road2_fade = 1.0 - smoothstep(0.45, 0.95, rb_t + n_edge * 0.065);
	float d_road2 = sd_segment(xz, u_barracks_pos, u_clash_center) + n_edge * 0.7;

	float plaza_mask = 1.0 - smoothstep(13.5, 22.0, d_plaza);
	float barr_mask  = 1.0 - smoothstep(8.5, 14.5, d_barr);
	float road1_mask = (1.0 - smoothstep(2.4, 5.4, d_road1)) * 0.85;
	float road2_mask = (1.0 - smoothstep(2.2, 5.2, d_road2)) * 0.72 * road2_fade;
	float road_mask  = max(road1_mask, road2_mask);

	// Height-biased dirt/cobble transition (stones poke through edges organically!)
	float cob_h = clamp((c_alb.r + c_alb.g) * 0.5, 0.0, 1.0);
	float cob_w = smoothstep(0.28, 0.65, plaza_mask * 1.15 + (cob_h - 0.45) * 0.45 * plaza_mask);
	float dirt_w = clamp(max(barr_mask * 0.82, road_mask) + (1.0 - smoothstep(0.28, 0.66, pwave(xz * 0.035))) * 0.10, 0.0, 1.0);

	// Clash-field trampled earth patch
	float d_clash = length(xz - u_clash_center) + n_edge * 1.4;
	float clash_dirt = (1.0 - smoothstep(8.0, 24.0, d_clash)) * smoothstep(0.32, 0.76, pwave(xz * 0.048)) * 0.52;
	dirt_w = max(dirt_w, clash_dirt);

	// Composite Grass -> Dirt -> Cobble
	vec3 alb = mix(g_alb, d_alb, dirt_w);
	vec3 nrm = mix(g_nrm, d_nrm, dirt_w);
	float rgh = mix(g_rgh, d_rgh, dirt_w);

	alb = mix(alb, c_alb, cob_w);
	nrm = mix(nrm, c_nrm, cob_w);
	rgh = mix(rgh, c_rgh, cob_w);

	// Cliff rock strictly on steep slopes
	float slope_rock = 1.0 - smoothstep(0.50, 0.72, clamp(v_world_normal.y, 0.0, 1.0));
	alb = mix(alb, r_alb, slope_rock);
	nrm = mix(nrm, r_nrm, slope_rock);
	rgh = mix(rgh, r_rgh, slope_rock);

	// Sandy coastal beach + wet darkened shoreline
	float beach = 1.0 - smoothstep(0.0, 5.8, v_world_pos.y + (macro_var - 0.5) * 2.0);
	float wet_sand = 1.0 - smoothstep(-0.3, 1.45, v_world_pos.y);
	vec3 sand_col = mix(s_alb, s_alb * vec3(0.52, 0.48, 0.44), wet_sand * 0.78);
	alb = mix(alb, sand_col, beach * 0.94);
	nrm = mix(nrm, s_nrm, beach * 0.92);
	rgh = mix(rgh, mix(s_rgh, 0.28, wet_sand), beach * 0.94);

	// National territory border ribbon
	if (u_has_territory > 0.5) {
		vec2 tuv = clamp(xz / u_world_size, vec2(0.0), vec2(1.0));
		vec4 border = texture(u_territory_border_tex, tuv);
		alb = mix(alb, border.rgb, border.a * 0.88);
	}

	// Fog of War shroud
	if (u_has_fow > 0.5) {
		vec2 fuv = clamp(xz / u_world_size, vec2(0.0), vec2(1.0));
		float f = texture(u_fow_tex, fuv).r;
		float vis_gain = mix(0.20, mix(0.58, 1.0, smoothstep(0.45, 0.90, f)), smoothstep(0.05, 0.45, f));
		alb = mix(vec3(0.04, 0.06, 0.09), alb, vis_gain);
	}

	ALBEDO = alb;
	NORMAL_MAP = nrm;
	NORMAL_MAP_DEPTH = mix(0.95, 1.35, max(cob_w, slope_rock));
	ROUGHNESS = clamp(rgh, 0.18, 0.98);
	SPECULAR = mix(0.18, 0.42, wet_sand);
	METALLIC = 0.0;
}
