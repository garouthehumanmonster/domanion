shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, unshaded, shadows_disabled;

uniform float u_hp = 1.0;
uniform vec3 u_fill_color : source_color = vec3(0.86, 0.22, 0.20);

void vertex() {
	// True camera-facing billboard
	MODELVIEW_MATRIX = VIEW_MATRIX * mat4(
		vec4(normalize(cross(vec3(0.0, 1.0, 0.0), INV_VIEW_MATRIX[2].xyz)), 0.0),
		vec4(0.0, 1.0, 0.0, 0.0),
		vec4(normalize(INV_VIEW_MATRIX[2].xyz), 0.0),
		MODEL_MATRIX[3]
	);
	MODELVIEW_MATRIX = MODELVIEW_MATRIX * mat4(
		vec4(length(MODEL_MATRIX[0].xyz), 0.0, 0.0, 0.0),
		vec4(0.0, length(MODEL_MATRIX[1].xyz), 0.0, 0.0),
		vec4(0.0, 0.0, length(MODEL_MATRIX[2].xyz), 0.0),
		vec4(0.0, 0.0, 0.0, 1.0)
	);
}

void fragment() {
	vec2 uv = UV;
	bool border = uv.x < 0.04 || uv.x > 0.96 || uv.y < 0.16 || uv.y > 0.84;
	if (border) {
		ALBEDO = vec3(0.06, 0.05, 0.05);
		ALPHA = 0.92;
	} else {
		float inner_x = (uv.x - 0.04) / 0.92;
		if (inner_x <= u_hp) {
			ALBEDO = mix(u_fill_color * 0.82, u_fill_color * 1.15, 1.0 - uv.y);
			ALPHA = 0.96;
		} else {
			ALBEDO = vec3(0.14, 0.11, 0.11);
			ALPHA = 0.82;
		}
	}
}
