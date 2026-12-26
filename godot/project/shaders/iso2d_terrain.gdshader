shader_type canvas_item;

uniform sampler2D u_grass_a : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2D u_grass_b : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2D u_grass_lush : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2D u_cobble : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2D u_road : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2D u_sand : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2D u_water : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2D u_splat : filter_linear, repeat_disable;
uniform sampler2D u_shade : filter_linear, repeat_disable;
uniform vec2 u_world_size = vec2(2560.0, 1440.0);
uniform float u_time = 0.0;
uniform float u_tile_px = 190.0;
uniform float u_age_warmth = 0.0;

float hash21(vec2 p) {
	p = fract(p * vec2(123.34, 456.21));
	p += dot(p, p + 45.32);
	return fract(p.x * p.y);
}

float vnoise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	float a = hash21(i);
	float b = hash21(i + vec2(1.0, 0.0));
	float c = hash21(i + vec2(0.0, 1.0));
	float d = hash21(i + vec2(1.0, 1.0));
	return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float fbm(vec2 p) {
	float v = 0.0;
	float a = 0.5;
	for (int i = 0; i < 3; i++) {
		v += a * vnoise(p);
		p *= 2.07;
		a *= 0.5;
	}
	return v;
}

void fragment() {
	vec2 wp = UV * u_world_size;
	// True 2:1 isometric ground plane UVs so grass/cobble/sand/waves match buildings' perspective!
	vec2 iso_uv = vec2(wp.x, wp.y * 2.0) / u_tile_px;
	// Rotate flagstone pavers 45 deg to align with the 2:1 isometric diamond grid!
	float c = 0.70710678;
	vec2 cob_uv = vec2(iso_uv.x * c - iso_uv.y * c, iso_uv.x * c + iso_uv.y * c) * 0.92;

	float n_macro = fbm(iso_uv * 0.55 + vec2(4.2, 1.7));
	float n_edge = (fbm(iso_uv * 3.8 + vec2(9.1, 3.3)) - 0.5);
	float n_fine = vnoise(iso_uv * 9.5);

	vec4 sp = texture(u_splat, UV);
	float m_cob = sp.r;
	float m_road = sp.g;
	float m_sand = sp.b;
	float m_water = sp.a;
	float shade_ao = texture(u_shade, UV).r;

	// Painterly grass blend (zero muddy olive!)
	vec3 ga = texture(u_grass_a, iso_uv * 1.15).rgb;
	vec3 gb = texture(u_grass_b, iso_uv * 0.95 + vec2(0.37, 0.21)).rgb;
	vec3 gl = texture(u_grass_lush, iso_uv * 1.05 + vec2(0.61, 0.13)).rgb;
	vec3 grass = mix(ga, gb, smoothstep(0.32, 0.68, n_macro));
	// Dappled shaded forest turf beneath groves
	float grove_t = clamp((1.0 - shade_ao) * 1.65, 0.0, 1.0);
	grass = mix(grass, gl * 0.88, grove_t * 0.72);
	// Warm sun patches across open meadow
	grass *= mix(0.95, 1.06, smoothstep(0.40, 0.78, fbm(iso_uv * 0.35 + vec2(12.0, 7.0))));

	vec3 col = grass;

	// Sunlit packed-ochre country path (crisp organic edge with tiny grassy transition)
	float road_w = smoothstep(0.26, 0.54, m_road + n_edge * 0.24);
	vec3 road_tex = texture(u_road, iso_uv * 1.35).rgb;
	// Subtle darker border rim right where turf meets packed earth
	float road_rim = smoothstep(0.14, 0.30, m_road + n_edge * 0.24) * (1.0 - road_w);
	col *= mix(1.0, 0.84, road_rim * 0.65);
	col = mix(col, road_tex * vec3(1.04, 1.00, 0.92), road_w);

	// Roman travertine flagstone plaza (crisp masonry curb with natural mossy edge break!)
	float cob_d = m_cob + n_edge * 0.085 + (n_fine - 0.5) * 0.03;
	float cob_w = smoothstep(0.45, 0.55, cob_d);
	vec3 cob_tex = texture(u_cobble, cob_uv * 1.25).rgb;
	// Subtle warm Age III patina shift
	cob_tex *= mix(vec3(1.02, 1.00, 0.97), vec3(1.05, 0.99, 0.91), u_age_warmth);
	// Painted stone curb shadow along outer rim of plaza
	float curb_ao = smoothstep(0.36, 0.47, cob_d) * (1.0 - cob_w);
	float curb_hi = smoothstep(0.48, 0.53, cob_d) * (1.0 - smoothstep(0.54, 0.63, cob_d));
	col *= mix(1.0, 0.76, curb_ao * 0.72);
	col = mix(col, mix(cob_tex * 1.08, cob_tex, 1.0 - curb_hi * 0.35), cob_w);

	// Warm golden Mediterranean beach sand + dark wet shoreline edge
	float sand_d = m_sand + n_edge * 0.14;
	float sand_w = smoothstep(0.28, 0.56, sand_d);
	vec3 sand_tex = texture(u_sand, iso_uv * 1.25).rgb;
	float wet_band = smoothstep(0.0, 0.22, m_water + n_edge * 0.06) * (1.0 - smoothstep(0.22, 0.36, m_water));
	sand_tex *= mix(1.0, 0.68, wet_band);
	col = mix(col, sand_tex, sand_w);

	// Sunlit Aegean turquoise-to-azure water with crisp painterly surf foam!
	float w_d = m_water + n_edge * 0.05;
	float w_mask = smoothstep(0.14, 0.22, w_d);
	vec2 w_uv1 = iso_uv * 1.15 + vec2(u_time * 0.014, u_time * 0.008);
	vec2 w_uv2 = iso_uv * 1.65 - vec2(u_time * 0.010, -u_time * 0.012);
	vec3 w_t1 = texture(u_water, w_uv1).rgb;
	vec3 w_t2 = texture(u_water, w_uv2).rgb;
	vec3 water_tex = mix(w_t1, w_t2, 0.44);
	// Shallow emerald-turquoise near sand -> deep sapphire offshore
	float deep_t = smoothstep(0.20, 0.82, w_d);
	vec3 shallow_tint = vec3(0.45, 0.96, 0.90);
	vec3 deep_tint = vec3(0.22, 0.50, 0.78);
	vec3 water = water_tex * mix(shallow_tint, deep_tint, deep_t);
	// Subtle golden sun sparkle crests on open water
	float crest = smoothstep(0.68, 0.86, (w_t1.g + w_t2.b) * 0.5 + n_fine * 0.08);
	water += vec3(0.22, 0.26, 0.28) * crest * 0.45;
	// Animated white shoreline surf foam lapping against wet beach sand
	float wave_osc = sin(w_d * 52.0 - u_time * 2.1 + n_macro * 5.0) * 0.5 + 0.5;
	float foam_edge = (1.0 - smoothstep(0.14, 0.27, w_d)) * smoothstep(0.10, 0.16, w_d);
	float foam_ring = smoothstep(0.24, 0.36, w_d) * (1.0 - smoothstep(0.36, 0.46, w_d)) * smoothstep(0.55, 0.88, wave_osc);
	float foam = clamp(foam_edge * 0.82 + foam_ring * 0.45, 0.0, 0.88);
	water = mix(water, vec3(0.94, 0.96, 0.94), foam);

	col = mix(col, water, w_mask);

	// Soft forest canopy ground shade + gentle drifting cloud shadow
	float cloud_n = fbm(iso_uv * 0.16 + vec2(u_time * 0.008, -u_time * 0.004));
	float cloud_sh = smoothstep(0.56, 0.82, cloud_n) * 0.10;
	col *= mix(1.0, 0.72, clamp((1.0 - shade_ao) * 0.85, 0.0, 0.55));
	col *= (1.0 - cloud_sh);

	// Gentle sunlit Mediterranean warmth grading
	col = clamp(col * vec3(1.02, 1.01, 0.97), 0.0, 1.0);
	COLOR = vec4(col, 1.0);
}
