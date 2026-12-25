shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_back, unshaded;

uniform vec4 u_color : source_color = vec4(0.05, 0.07, 0.03, 0.44);
uniform float u_softness = 2.2;

void fragment() {
	vec2 p = UV * 2.0 - 1.0;
	float r = length(p);
	float a = pow(clamp(1.0 - r, 0.0, 1.0), u_softness);
	ALBEDO = u_color.rgb;
	ALPHA = a * u_color.a;
}
