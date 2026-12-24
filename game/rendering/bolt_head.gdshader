// A blaster bolt's head (Bf2Effects.style_bolt): a round glow at its front,
// always facing the camera, faint from the side and full looked at down the
// bolt's axis (the node's z), where its beam (bolt_beam.gdshader) narrows to
// nothing: a shot flying away from its gun is a bright ball, not a thin
// cross. The node's scale is its size. Worked out in view space.
shader_type spatial;
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, skip_vertex_transform;

uniform vec4 tint : source_color = vec4(1.0);
uniform float energy = 1.0;
uniform float side_on = 0.25;  // its strength from the side (1 end-on)
instance uniform float fade = 1.0;  // (Bf2Effects.ghost)

varying float end_on;

void vertex() {
	vec3 origin = (MODELVIEW_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
	vec3 axis = normalize(mat3(MODELVIEW_MATRIX) * vec3(0.0, 0.0, 1.0));
	float size = length(mat3(MODELVIEW_MATRIX) * vec3(1.0, 0.0, 0.0));
	end_on = abs(dot(axis, normalize(-origin)));
	VERTEX = origin + vec3(VERTEX.xy * size, 0.0);
}

void fragment() {
	float r = length(UV * 2.0 - 1.0);
	float core = pow(max(0.0, 1.0 - r * 2.2), 2.0);  // a white-hot middle
	float halo = pow(max(0.0, 1.0 - r), 2.4);
	float strength = mix(side_on, 1.0, smoothstep(0.55, 0.97, end_on));
	ALBEDO = mix(tint.rgb, vec3(1.0), core * 0.7) * energy;
	ALPHA = clamp((halo + core) * strength * tint.a * fade, 0.0, 1.0);
}
