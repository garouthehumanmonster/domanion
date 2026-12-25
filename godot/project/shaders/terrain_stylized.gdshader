shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx;

uniform vec2 u_plaza_center = vec2(2048.0, 2048.0);
uniform vec2 u_barracks_pos = vec2(2076.0, 2048.0);
uniform vec2 u_clash_center = vec2(2110.0, 2060.0);
uniform sampler2D u_territory_tex : filter_nearest, repeat_disable, hint_default_black;
uniform float u_world_size = 4096.0;
uniform float u_has_territory = 0.0;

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
	float d_road2 = sd_segment(xz, u_barracks_pos, u_clash_center) + n_edge * 0.7;

	float plaza_mask = 1.0 - smoothstep(12.0, 21.0, d_plaza);
	float barr_mask  = 1.0 - smoothstep(8.0, 13.5, d_barr);
	float road_mask  = (1.0 - smoothstep(2.6, 5.4, min(d_road1, d_road2))) * 0.84;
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

	// Shoreline sand strictly below sea level (keeps y=0 flat meadows lush green!)
	float beach = 1.0 - smoothstep(-1.2, -0.2, v_world_pos.y);
	col = mix(col, vec3(0.62, 0.54, 0.38), beach * 0.85);

	// National territory border ribbons (crisp Rise-of-Nations edge, zero muddy interior wash)
	if (u_has_territory > 0.5) {
		vec2 tuv = clamp(xz / u_world_size, vec2(0.0), vec2(1.0));
		int own = int(round(texture(u_territory_tex, tuv).r * 255.0));
		if (own > 0) {
			float r_edge = 0.85 / 512.0;
			float r_glow = 2.15 / 512.0;
			bool on_edge = false;
			bool on_glow = false;
			for (int k = 0; k < 8; k++) {
				float ang = float(k) * 0.785398;
				vec2 d = vec2(cos(ang), sin(ang));
				int n1 = int(round(texture(u_territory_tex, clamp(tuv + d * r_edge, vec2(0.0), vec2(1.0))).r * 255.0));
				int n2 = int(round(texture(u_territory_tex, clamp(tuv + d * r_glow, vec2(0.0), vec2(1.0))).r * 255.0));
				if (n1 != own) on_edge = true;
				if (n2 != own) on_glow = true;
			}
			vec3 tcol = vec3(0.86, 0.16, 0.15); // P0 Crimson
			if (own == 2) tcol = vec3(0.16, 0.42, 0.88); // P1 Cobalt
			else if (own == 3) tcol = vec3(0.18, 0.72, 0.30); // P2 Emerald
			else if (own == 4) tcol = vec3(0.90, 0.70, 0.14); // P3 Gold
			if (on_edge) {
				col = mix(col, tcol, 0.78);
			} else if (on_glow) {
				col = mix(col, tcol, 0.24);
			}
		}
	}

	ALBEDO = col;
	ROUGHNESS = 0.94;
	SPECULAR = 0.08;
	METALLIC = 0.0;
}
