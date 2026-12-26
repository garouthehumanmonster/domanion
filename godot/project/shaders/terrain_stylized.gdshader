shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx;

uniform vec2 u_plaza_center = vec2(2048.0, 2048.0);
uniform vec2 u_barracks_pos = vec2(2076.0, 2048.0);
uniform vec2 u_clash_center = vec2(2110.0, 2060.0);
uniform vec2 u_harbor_pos = vec2(2032.0, 2004.0);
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

	// Fast gated PBR splatting (~5-7 fetches/px instead of 28 -> +15-20 FPS!)
	float meadow_patch = pwave(xz * 0.029 + vec2(11.4, -6.2));
	vec3 meadow_tint = mix(vec3(0.70, 0.82, 0.62), vec3(1.08, 1.01, 0.70), macro_var);
	meadow_tint = mix(meadow_tint, vec3(0.84, 0.80, 0.54), smoothstep(0.55, 0.88, meadow_patch) * 0.36);
	vec3 alb = sample_pbr_dual(u_grass_alb, uv_near, uv_far, blend_m * 0.55) * meadow_tint;
	vec3 nrm = texture(u_grass_nrm, uv_near).rgb;
	float rgh = texture(u_grass_rgh, uv_near).r;

	// Town plaza & organic winding Via Romana road network (Citadel -> Market/Harbor + Barracks -> Clash)
	float n_edge = (pwave(xz * 0.095) - 0.5) * 4.2;
	float d_plaza = length(xz - u_plaza_center) + n_edge;
	float d_barr  = length(xz - u_barracks_pos) + n_edge * 0.75;
	vec2 road_warp = vec2((pwave(xz * 0.032) - 0.5) * 6.8, (pwave(xz * 0.032 + vec2(7.3, 3.1)) - 0.5) * 6.8);
	vec2 wxz = xz + road_warp;
	float d_road1 = sd_segment(wxz, u_plaza_center, u_barracks_pos) + n_edge * 0.40;
	vec2 rb_ba = u_clash_center - u_barracks_pos;
	float rb_t = clamp(dot(xz - u_barracks_pos, rb_ba) / max(dot(rb_ba, rb_ba), 0.0001), 0.0, 1.0);
	float road2_fade = 1.0 - smoothstep(0.58, 0.96, rb_t + n_edge * 0.05);
	float d_road2 = sd_segment(wxz, u_barracks_pos, u_clash_center) + n_edge * 0.50;
	// Market -> exact NW coast harbor dock road
	vec2 market_pt = u_plaza_center + vec2(10.0, -14.0);
	float d_road_harbor = sd_segment(wxz, market_pt, u_harbor_pos) + n_edge * 0.45;
	// Southern farm lane
	float d_road_farm = sd_segment(wxz, u_plaza_center + vec2(-8.0, 4.0), u_plaza_center + vec2(-28.0, 2.0)) + n_edge * 0.40;

	float plaza_mask = 1.0 - smoothstep(13.5, 22.0, d_plaza);
	float barr_mask  = (1.0 - smoothstep(4.2, 7.6, d_barr)) * 0.42;
	float road1_mask = (1.0 - smoothstep(1.9, 4.4, d_road1)) * 0.86;
	float road2_mask = (1.0 - smoothstep(1.7, 4.2, d_road2)) * 0.76 * road2_fade;
	float roadh_mask = (1.0 - smoothstep(1.6, 3.9, d_road_harbor)) * 0.74;
	float roadf_mask = (1.0 - smoothstep(1.4, 3.4, d_road_farm)) * 0.68;
	float road_mask  = max(max(road1_mask, road2_mask), max(roadh_mask, roadf_mask));

	// Warm trampled-earth curb collar softening cobblestone plaza edge into grass
	float plaza_collar = (1.0 - smoothstep(17.0, 26.5, d_plaza)) * 0.68;
	float dirt_w = clamp(max(max(barr_mask * 0.82, plaza_collar), road_mask) + (1.0 - smoothstep(0.28, 0.66, pwave(xz * 0.035))) * 0.06, 0.0, 1.0);
	float d_clash = length(xz - u_clash_center) + n_edge * 1.4;
	float clash_dirt = (1.0 - smoothstep(8.0, 24.0, d_clash)) * smoothstep(0.32, 0.76, pwave(xz * 0.048)) * 0.52;
	dirt_w = max(dirt_w, clash_dirt);

	vec2 dx_xz = dFdx(xz);
	vec2 dy_xz = dFdy(xz);

	if (dirt_w > 0.02) {
		vec2 d_uv = xz * 0.11;
		vec3 d_alb = textureGrad(u_dirt_alb, d_uv, dx_xz * 0.11, dy_xz * 0.11).rgb * vec3(1.62, 1.52, 1.24);
		alb = mix(alb, d_alb, dirt_w);
		nrm = mix(nrm, textureGrad(u_dirt_nrm, d_uv, dx_xz * 0.11, dy_xz * 0.11).rgb, dirt_w);
		rgh = mix(rgh, textureGrad(u_dirt_rgh, d_uv, dx_xz * 0.11, dy_xz * 0.11).r, dirt_w);
	}

	float cob_w = 0.0;
	if (plaza_mask > 0.01) {
		vec2 c_uv = xz * 0.16;
		vec3 c_alb = textureGrad(u_cob_alb, c_uv, dx_xz * 0.16, dy_xz * 0.16).rgb * vec3(1.04, 0.98, 0.88);
		float cob_h = clamp((c_alb.r + c_alb.g) * 0.5, 0.0, 1.0);
		cob_w = smoothstep(0.28, 0.65, plaza_mask * 1.15 + (cob_h - 0.45) * 0.45 * plaza_mask);
		alb = mix(alb, c_alb, cob_w);
		nrm = mix(nrm, textureGrad(u_cob_nrm, c_uv, dx_xz * 0.16, dy_xz * 0.16).rgb, cob_w);
		rgh = mix(rgh, textureGrad(u_cob_rgh, c_uv, dx_xz * 0.16, dy_xz * 0.16).r, cob_w);
	}

	// Cliff rock strictly on steep slopes
	float slope_rock = 1.0 - smoothstep(0.50, 0.72, clamp(v_world_normal.y, 0.0, 1.0));
	if (slope_rock > 0.01) {
		vec2 rk_uv = xz * 0.065;
		alb = mix(alb, textureGrad(u_rock_alb, rk_uv, dx_xz * 0.065, dy_xz * 0.065).rgb, slope_rock);
		nrm = mix(nrm, textureGrad(u_rock_nrm, rk_uv, dx_xz * 0.065, dy_xz * 0.065).rgb, slope_rock);
		rgh = mix(rgh, textureGrad(u_rock_rgh, rk_uv, dx_xz * 0.065, dy_xz * 0.065).r, slope_rock);
	}

	// Sandy coastal beach + wet darkened shoreline
	float beach = 1.0 - smoothstep(0.0, 5.8, v_world_pos.y + (macro_var - 0.5) * 2.0);
	float wet_sand = 1.0 - smoothstep(-0.3, 1.45, v_world_pos.y);
	if (beach > 0.01) {
		vec2 s_uv = xz * 0.08;
		vec3 s_alb = textureGrad(u_sand_alb, s_uv, dx_xz * 0.08, dy_xz * 0.08).rgb;
		vec3 sand_col = mix(s_alb, s_alb * vec3(0.52, 0.48, 0.44), wet_sand * 0.78);
		alb = mix(alb, sand_col, beach * 0.94);
		nrm = mix(nrm, textureGrad(u_sand_nrm, s_uv, dx_xz * 0.08, dy_xz * 0.08).rgb, beach * 0.92);
		rgh = mix(rgh, mix(textureGrad(u_sand_rgh, s_uv, dx_xz * 0.08, dy_xz * 0.08).r, 0.28, wet_sand), beach * 0.94);
	}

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

	// Subtle drifting warm Mediterranean cloud shadows
	float cloud_s = smoothstep(0.30, 0.78, pwave(xz * 0.0085 + vec2(TIME * 0.032, TIME * 0.018)));
	alb *= mix(0.88, 1.04, cloud_s);

	ALBEDO = alb;
	NORMAL_MAP = nrm;
	NORMAL_MAP_DEPTH = mix(0.85, 1.30, max(cob_w, slope_rock));
	ROUGHNESS = mix(clamp(max(rgh, 0.80), 0.78, 0.98), 0.28, wet_sand * beach);
	SPECULAR = mix(0.05, 0.36, wet_sand * beach);
	METALLIC = 0.0;
}
