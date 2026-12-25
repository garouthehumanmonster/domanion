shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_disabled, diffuse_burley, specular_schlick_ggx;

uniform float u_wind_strength = 0.20;
uniform float u_wind_speed = 1.35;
uniform vec3 u_root_color = vec3(0.088, 0.175, 0.056);
uniform vec3 u_tip_color  = vec3(0.225, 0.295, 0.088);

varying float v_height;
varying float v_tint;
varying vec2 v_world_xz;

void vertex() {
	float h = clamp(VERTEX.y, 0.0, 2.0);
	v_height = clamp(h / 0.85, 0.0, 1.0);
	vec3 world_origin = (MODEL_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
	v_world_xz = world_origin.xz;
	float sway = sin(TIME * u_wind_speed + world_origin.x * 0.11 + world_origin.z * 0.08);
	float gust = sin(TIME * (u_wind_speed * 0.36) + world_origin.x * 0.04 - world_origin.z * 0.05);
	float bend = (sway * 0.65 + gust * 0.35) * u_wind_strength * (h * h);
	VERTEX.x += bend;
	VERTEX.z += bend * 0.45;
	v_tint = fract(sin(dot(world_origin.xz, vec2(12.9898, 78.233))) * 43758.5453);
}

void fragment() {
	// Breath of the Wild / Northgard trick: force upward world normal in FRAGMENT so
	// double-sided backfaces NEVER invert to dark shark-tooth shadows!
	NORMAL = normalize((VIEW_MATRIX * vec4(0.0, 1.0, 0.0, 0.0)).xyz);
	vec3 col = mix(u_root_color, u_tip_color, smoothstep(0.05, 0.95, v_height));
	col *= mix(0.88, 1.14, v_tint);
	ALBEDO = col;
	ROUGHNESS = 0.88;
	SPECULAR = 0.05;
	BACKLIGHT = vec3(0.14, 0.18, 0.045);
}
