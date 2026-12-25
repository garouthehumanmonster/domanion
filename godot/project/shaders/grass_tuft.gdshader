shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_disabled, diffuse_burley, specular_schlick_ggx;

uniform float u_wind_strength = 0.20;
uniform float u_wind_speed = 1.40;
uniform vec3 u_root_color = vec3(0.075, 0.165, 0.052);
uniform vec3 u_tip_color  = vec3(0.220, 0.285, 0.082);

varying float v_height;
varying float v_tint;

void vertex() {
	float h = clamp(VERTEX.y, 0.0, 2.0);
	v_height = clamp(h / 0.95, 0.0, 1.0);
	vec3 world_origin = (MODEL_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
	float sway = sin(TIME * u_wind_speed + world_origin.x * 0.11 + world_origin.z * 0.08);
	float gust = sin(TIME * (u_wind_speed * 0.38) + world_origin.x * 0.04 - world_origin.z * 0.05);
	float bend = (sway * 0.65 + gust * 0.35) * u_wind_strength * (h * h);
	VERTEX.x += bend;
	VERTEX.z += bend * 0.45;
	v_tint = fract(sin(dot(world_origin.xz, vec2(12.9898, 78.233))) * 43758.5453);
	NORMAL = normalize(mix(NORMAL, vec3(0.0, 1.0, 0.0), 0.85));
}

void fragment() {
	vec3 col = mix(u_root_color, u_tip_color, smoothstep(0.04, 0.96, v_height));
	col *= mix(0.84, 1.16, v_tint);
	ALBEDO = col;
	ROUGHNESS = 0.88;
	SPECULAR = 0.06;
	BACKLIGHT = vec3(0.14, 0.18, 0.045);
}
