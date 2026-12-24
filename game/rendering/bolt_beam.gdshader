// A blaster bolt's beam (Bf2Effects.style_bolt): one strip along the bolt's
// axis (the mesh's z, -0.5..0.5; x across), turned about that axis to face the
// camera, so it never shows an edge as the old crossed strips did from
// behind. The node's scale gives its width (x) and length (z). Battlefront's
// bolt texture runs along it (u along, v across) as before; with none, a soft
// glow across and toward the ends. Looked at end-on it fades (end_fade) and
// the bolt's head (bolt_head.gdshader) takes over. As a trail (tail 1) it
// fades from its front (u 0, toward -z: the way the bolt flies) to nothing.
// Worked out in view space: Galaxies' planets are kilometres across.
shader_type spatial;
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, skip_vertex_transform;

uniform sampler2D bolt_texture : source_color, hint_default_white, filter_linear_mipmap;
uniform bool use_texture = false;
uniform vec4 tint : source_color = vec4(1.0);
uniform float energy = 1.0;
uniform float end_fade = 0.85;
uniform float tail = 0.0;
// A city battle spectator's bolt drawn faint (Bf2Effects.ghost: an instance's
// transparency doesn't reach a shader of our own).
instance uniform float fade = 1.0;

varying float end_on;

void vertex() {
	vec3 origin = (MODELVIEW_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
	vec3 along_axis = mat3(MODELVIEW_MATRIX) * vec3(0.0, 0.0, 1.0);
	float len = length(along_axis);
	vec3 axis = along_axis / max(len, 1e-6);
	float width = length(mat3(MODELVIEW_MATRIX) * vec3(1.0, 0.0, 0.0));
	vec3 along = origin + axis * (VERTEX.z * len);
	vec3 side = cross(axis, normalize(-along));
	float s = length(side);
	side = s > 1e-4 ? side / s : normalize(cross(axis, abs(axis.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
	VERTEX = along + side * (VERTEX.x * width);
	end_on = abs(dot(axis, normalize(-origin)));
}

void fragment() {
	vec4 c = use_texture ? texture(bolt_texture, UV) : vec4(1.0);
	float a = c.a * tint.a;
	if (!use_texture) {
		a *= smoothstep(0.0, 1.0, 1.0 - abs(UV.y * 2.0 - 1.0));
		a *= smoothstep(0.0, 0.35, 1.0 - abs(UV.x * 2.0 - 1.0));
	}
	a *= mix(1.0, (1.0 - UV.x) * (1.0 - UV.x), tail);
	a *= 1.0 - end_fade * smoothstep(0.8, 0.985, end_on);
	ALBEDO = c.rgb * tint.rgb * energy;
	ALPHA = clamp(a * fade, 0.0, 1.0);
}
