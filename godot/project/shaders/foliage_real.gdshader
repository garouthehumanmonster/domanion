shader_type spatial;
render_mode depth_draw_opaque, cull_disabled, diffuse_burley, specular_schlick_ggx;

uniform sampler2D u_leaf_tex : source_color, filter_linear_mipmap_anisotropic, repeat_disable;
uniform sampler2D u_leaf_nrm : hint_normal, filter_linear_mipmap_anisotropic, repeat_disable;
uniform vec3 u_tint = vec3(0.92, 0.96, 0.82);
uniform float u_wind_amp = 0.18;

varying float v_shade;

void vertex() {
	vec3 wo = (MODEL_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
	float h = clamp(VERTEX.y / 6.0, 0.0, 1.0);
	float sway = sin(TIME * 1.45 + wo.x * 0.14 + wo.z * 0.11 + VERTEX.x * 0.4);
	VERTEX.x += sway * u_wind_amp * h * h;
	VERTEX.z += sway * u_wind_amp * 0.45 * h * h;
	v_shade = clamp(0.72 + h * 0.34, 0.60, 1.08);
}

void fragment() {
	vec4 tex = texture(u_leaf_tex, UV);
	ALPHA = tex.a;
	ALPHA_SCISSOR_THRESHOLD = 0.36;
	ALBEDO = tex.rgb * u_tint * v_shade * 1.18;
	ROUGHNESS = 0.78;
	SPECULAR = 0.14;
	BACKLIGHT = tex.rgb * vec3(0.48, 0.58, 0.24);
}
