shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx;

uniform vec2 u_plaza_center = vec2(2048.0, 2048.0);
uniform vec2 u_barracks_pos = vec2(2076.0, 2048.0);
uniform vec2 u_clash_center = vec2(2110.0, 2060.0);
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
	float a = hash21(i);
	float b = hash21(i + vec2(1.0, 0.0));
	float c = hash21(i + vec2(0.0, 1.0));
	float d = hash21(i + vec2(1.0, 1.0));
	return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float fbm(vec2 p) {
	float v = 0.0;
	float amp = 0.5;
	mat2 rot = mat2(vec2(0.80, 0.60), vec2(-0.60, 0.80));
	for (int i = 0; i < 4; i++) {
		v += amp * vnoise(p);
		p = rot * p * 2.03 + vec2(17.1, 31.7);
		amp *= 0.5;
	}
	return v;
}

float sd_segment(vec2 p, vec2 a, vec2 b) {
	vec2 pa = p - a;
	vec2 ba = b - a;
	float h = clamp(dot(pa, ba) / max(dot(ba, ba), 0.0001), 0.0, 1.0);
	return length(pa - ba * h);
}

void vertex() {
	v_world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	v_world_normal = normalize((MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz);
}

void fragment() {
	vec2 xz = v_world_pos.xz;
	vec2 warp = vec2(fbm(xz * 0.024), fbm(xz * 0.024 + vec2(43.2, 19.7))) - 0.5;
	float macro = fbm(xz * 0.015 + warp * 1.4);
	float patch = fbm(xz * 0.048 + vec2(11.3, 27.9));
	float micro = vnoise(xz * 0.32);

	// Sunlit Mediterranean stylized meadow palette (rich velvety green, matte)
	vec3 grass_deep = vec3(0.11, 0.24, 0.065);
	vec3 grass_mid  = vec3(0.17, 0.35, 0.088);
	vec3 grass_warm = vec3(0.28, 0.44, 0.115);
	vec3 soil_dry   = vec3(0.42, 0.34, 0.20);

	vec3 meadow = mix(grass_deep, grass_mid, smoothstep(0.22, 0.72, macro));
	meadow = mix(meadow, grass_warm, smoothstep(0.50, 0.86, patch) * 0.68);
	meadow *= mix(0.90, 1.09, micro);

	// Warm dirt/cobblestone village plaza around Rome & winding path toward clash meadow
	float n_edge = (fbm(xz * 0.09) - 0.5) * 4.5;
	float d_plaza = length(xz - u_plaza_center) + n_edge;
	float d_barr  = length(xz - u_barracks_pos) + n_edge * 0.8;
	float d_road1 = sd_segment(xz, u_plaza_center, u_barracks_pos) + n_edge * 0.55;
	vec2 rb_ba = u_clash_center - u_barracks_pos;
	float rb_t = clamp(dot(xz - u_barracks_pos, rb_ba) / max(dot(rb_ba, rb_ba), 0.0001), 0.0, 1.0);
	float road2_fade = (1.0 - smoothstep(0.45, 0.95, rb_t + (fbm(xz * 0.07) - 0.5) * 0.28));
	float d_road2 = sd_segment(xz, u_barracks_pos, u_clash_center) + n_edge * 0.7;

	float plaza_mask = 1.0 - smoothstep(12.0, 21.0, d_plaza);
	float barr_mask  = 1.0 - smoothstep(8.0, 13.5, d_barr);
	float road1_mask = (1.0 - smoothstep(2.6, 5.4, d_road1)) * 0.84;
	float road2_mask = (1.0 - smoothstep(2.4, 5.6, d_road2)) * 0.80 * road2_fade;
	float road_mask  = max(road1_mask, road2_mask);
	float path_mask  = clamp(max(max(plaza_mask, barr_mask), road_mask), 0.0, 1.0);

	// Subtle worn clash-field dirt scuffed patch
	float d_clash = length(xz - u_clash_center) + n_edge * 1.4;
	float clash_dirt = (1.0 - smoothstep(10.0, 24.0, d_clash)) * smoothstep(0.36, 0.78, patch) * 0.38;

	// Warm limestone cobble texture strictly inside plaza
	vec2 cob_uv = xz * 0.55;
	vec2 cob_cell = abs(fract(cob_uv + vec2(0.0, step(0.5, fract(cob_uv.x * 0.5)) * 0.5)) - 0.5);
	float mortar = smoothstep(0.41, 0.50, max(cob_cell.x, cob_cell.y));
	vec3 cobble = mix(vec3(0.54, 0.48, 0.36), vec3(0.37, 0.32, 0.24), mortar * 0.75);
	cobble *= mix(0.90, 1.08, vnoise(xz * 0.85));

	vec3 dirt = mix(vec3(0.45, 0.36, 0.22), vec3(0.55, 0.45, 0.29), patch);
	vec3 path_col = mix(dirt, cobble, clamp(plaza_mask * 1.25, 0.0, 1.0) * 0.78);

	vec3 col = mix(meadow, path_col, path_mask);
	col = mix(col, soil_dry, clash_dirt);

	// Organic warm limestone cliff rock strictly on steep slopes
	float slope_rock = 1.0 - smoothstep(0.58, 0.76, clamp(v_world_normal.y, 0.0, 1.0));
	float rock_n = fbm(vec2(xz.x * 0.06 + xz.y * 0.04, v_world_pos.y * 0.14));
	vec3 rock_col = mix(vec3(0.30, 0.28, 0.25), vec3(0.50, 0.46, 0.39), rock_n);
	col = mix(col, rock_col, slope_rock);

	// Smooth coastline sand beach right above sea level (0m) + wet sand & crisp surf line
	float beach = 1.0 - smoothstep(0.0, 4.6, v_world_pos.y);
	col = mix(col, vec3(0.70, 0.61, 0.41), beach * 0.92);
	float wet_sand = 1.0 - smoothstep(0.0, 1.15, v_world_pos.y);
	col = mix(col, vec3(0.46, 0.39, 0.25), wet_sand * 0.52);
	float foam_band = (1.0 - smoothstep(0.02, 0.72, abs(v_world_pos.y - 0.14))) * (0.55 + 0.45 * vnoise(xz * 0.22));
	col = mix(col, vec3(0.88, 0.95, 0.97), foam_band * 0.72);
	// Wet dark seabed tint below sea level
	float seabed = 1.0 - smoothstep(-6.0, -0.2, v_world_pos.y);
	col = mix(col, vec3(0.16, 0.29, 0.28), seabed * 0.76);

	// Smooth precomputed national territory border ribbon (1 bilinear fetch!)
	if (u_has_territory > 0.5) {
		vec2 tuv = clamp(xz / u_world_size, vec2(0.0), vec2(1.0));
		vec4 border = texture(u_territory_border_tex, tuv);
		col = mix(col, border.rgb, border.a);
	}

	// Smooth Fog of War shroud (0=dark slate unexplored, 0.5=dim explored, 1.0=full daylight)
	if (u_has_fow > 0.5) {
		vec2 fuv = clamp(xz / u_world_size, vec2(0.0), vec2(1.0));
		float f = texture(u_fow_tex, fuv).r;
		float vis_gain = mix(0.14, mix(0.52, 1.0, smoothstep(0.45, 0.90, f)), smoothstep(0.05, 0.45, f));
		col = mix(vec3(0.045, 0.055, 0.075), col, vis_gain);
	}

	ALBEDO = col;
	ROUGHNESS = 0.94;
	SPECULAR = 0.08;
	METALLIC = 0.0;
}
