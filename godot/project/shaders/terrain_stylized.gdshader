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

// Smooth C-infinity trigonometric painterly FBM — ZERO lattice grid, ZERO triangles, 3x faster ALU!
float pwave(vec2 p) {
	float v = 0.0;
	v += sin(p.x * 1.00 + p.y * 0.43) * cos(p.y * 0.87 - p.x * 0.31) * 0.38;
	v += sin(p.x * 2.13 - p.y * 1.71 + 1.4) * cos(p.x * 0.77 + p.y * 2.29 - 0.8) * 0.24;
	v += sin(p.x * 4.37 + p.y * 3.19 + 2.7) * cos(p.y * 4.81 - p.x * 2.93 + 1.1) * 0.14;
	return clamp(v * 0.65 + 0.5, 0.0, 1.0);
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
	float macro = pwave(xz * 0.014);
	float patch = pwave(xz * 0.046 + vec2(11.3, 27.9));
	float micro = pwave(xz * 0.26 + vec2(3.7, 9.1));

	// Rich velvety Mediterranean meadow (soft painterly emerald-olive & warm sunlit ochre)
	vec3 grass_moss  = vec3(0.072, 0.155, 0.052);
	vec3 grass_olive = vec3(0.125, 0.228, 0.072);
	vec3 grass_ochre = vec3(0.215, 0.260, 0.084);
	vec3 soil_dry    = vec3(0.295, 0.230, 0.132);

	vec3 meadow = mix(grass_moss, grass_olive, smoothstep(0.18, 0.72, macro));
	meadow = mix(meadow, grass_ochre, smoothstep(0.45, 0.88, patch) * 0.65);
	meadow *= mix(0.93, 1.07, micro);

	// Warm cobblestone town plaza & organically feathered dirt road
	float n_edge = (pwave(xz * 0.095) - 0.5) * 4.2;
	float d_plaza = length(xz - u_plaza_center) + n_edge;
	float d_barr  = length(xz - u_barracks_pos) + n_edge * 0.8;
	float d_road1 = sd_segment(xz, u_plaza_center, u_barracks_pos) + n_edge * 0.55;
	vec2 rb_ba = u_clash_center - u_barracks_pos;
	float rb_t = clamp(dot(xz - u_barracks_pos, rb_ba) / max(dot(rb_ba, rb_ba), 0.0001), 0.0, 1.0);
	float road2_fade = 1.0 - smoothstep(0.45, 0.95, rb_t + n_edge * 0.065);
	float d_road2 = sd_segment(xz, u_barracks_pos, u_clash_center) + n_edge * 0.7;

	float plaza_mask = 1.0 - smoothstep(13.0, 21.5, d_plaza);
	float plaza_rim  = (1.0 - smoothstep(0.0, 1.8, abs(d_plaza - 18.8))) * 0.72;
	float barr_mask  = 1.0 - smoothstep(8.5, 14.0, d_barr);
	float road1_mask = (1.0 - smoothstep(2.6, 5.4, d_road1)) * 0.88;
	float road2_mask = (1.0 - smoothstep(2.4, 5.6, d_road2)) * 0.82 * road2_fade;
	float road_mask  = max(road1_mask, road2_mask);
	float path_mask  = clamp(max(max(plaza_mask, barr_mask), road_mask), 0.0, 1.0);

	float d_clash = length(xz - u_clash_center) + n_edge * 1.4;
	float clash_dirt = (1.0 - smoothstep(10.0, 26.0, d_clash)) * smoothstep(0.36, 0.80, patch) * 0.36;

	// Warm aged limestone cobbles with rich mossy mortar seams
	vec2 cob_uv = xz * 0.58;
	float row_shift = step(0.5, fract(cob_uv.x * 0.5)) * 0.5;
	vec2 cob_cell = abs(fract(cob_uv + vec2(0.0, row_shift)) - 0.5);
	float tile_id = hash21(floor(cob_uv + vec2(0.0, row_shift)));
	float mortar = smoothstep(0.38, 0.49, max(cob_cell.x, cob_cell.y));
	vec3 stone_var = mix(vec3(0.34, 0.29, 0.21), vec3(0.45, 0.38, 0.27), tile_id);
	vec3 cobble = mix(stone_var, vec3(0.14, 0.16, 0.10), mortar * 0.85);
	cobble *= mix(0.90, 1.08, micro);

	vec3 dirt = mix(vec3(0.28, 0.21, 0.12), vec3(0.38, 0.29, 0.17), patch);
	vec3 path_col = mix(dirt, cobble, clamp(plaza_mask * 1.3, 0.0, 1.0) * 0.88);
	path_col = mix(path_col, vec3(0.14, 0.17, 0.09), plaza_rim * 0.65);

	vec3 col = mix(meadow, path_col, path_mask);
	col = mix(col, soil_dry, clash_dirt);

	// Organic warm limestone cliff rock strictly on genuinely steep cliffs (never rolling meadows!)
	float slope_rock = 1.0 - smoothstep(0.44, 0.64, clamp(v_world_normal.y, 0.0, 1.0));
	float rock_n = pwave(vec2(xz.x * 0.06 + xz.y * 0.04, v_world_pos.y * 0.14));
	vec3 rock_col = mix(vec3(0.20, 0.18, 0.15), vec3(0.40, 0.34, 0.27), rock_n);
	col = mix(col, rock_col, slope_rock);

	// Rich golden Mediterranean sand + wet darkened rim + crisp surf line
	float beach = 1.0 - smoothstep(0.0, 5.2, v_world_pos.y + (macro - 0.5) * 1.8);
	col = mix(col, vec3(0.48, 0.40, 0.25), beach * 0.92);
	float wet_sand = 1.0 - smoothstep(0.0, 1.25, v_world_pos.y);
	col = mix(col, vec3(0.26, 0.21, 0.13), wet_sand * 0.58);
	float foam_band = (1.0 - smoothstep(0.02, 0.78, abs(v_world_pos.y - 0.15))) * (0.48 + 0.52 * micro);
	col = mix(col, vec3(0.76, 0.84, 0.88), foam_band * 0.76);
	float seabed = 1.0 - smoothstep(-6.5, -0.2, v_world_pos.y);
	col = mix(col, vec3(0.06, 0.19, 0.22), seabed * 0.82);

	if (u_has_territory > 0.5) {
		vec2 tuv = clamp(xz / u_world_size, vec2(0.0), vec2(1.0));
		vec4 border = texture(u_territory_border_tex, tuv);
		col = mix(col, border.rgb, border.a * 0.88);
	}

	if (u_has_fow > 0.5) {
		vec2 fuv = clamp(xz / u_world_size, vec2(0.0), vec2(1.0));
		float f = texture(u_fow_tex, fuv).r;
		float vis_gain = mix(0.18, mix(0.56, 1.0, smoothstep(0.45, 0.90, f)), smoothstep(0.05, 0.45, f));
		col = mix(vec3(0.04, 0.06, 0.09), col, vis_gain);
	}

	// Softly upward-blended smooth normal (keeps grand hill shading, erases 6.9m triangle kinks!)
	vec3 n_w = normalize(mix(vec3(0.0, 1.0, 0.0), v_world_normal, 0.45));
	NORMAL = normalize((VIEW_MATRIX * vec4(n_w, 0.0)).xyz);

	ALBEDO = col;
	ROUGHNESS = mix(0.92, 0.74, max(plaza_mask * 0.7, wet_sand));
	SPECULAR = mix(0.06, 0.28, wet_sand);
	METALLIC = 0.0;
}
