// A lit fitting's halo in a dim room (room_mood.gd): Galaxies' light glow
// sprite, added, facing the camera. One MultiMesh a building; each instance's
// color is the light's, its alpha how bright, its scale how wide.
shader_type spatial;
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, fog_disabled;

uniform sampler2D glow_texture : source_color, hint_default_black, filter_linear_mipmap;

void vertex() {
	float size = length(MODEL_MATRIX[0].xyz);
	MODELVIEW_MATRIX = VIEW_MATRIX * mat4(INV_VIEW_MATRIX[0] * size, INV_VIEW_MATRIX[1] * size,
			INV_VIEW_MATRIX[2] * size, MODEL_MATRIX[3]);
	// Drawn a little nearer the camera than it stands, so a wall just behind
	// cuts less of it.
	MODELVIEW_MATRIX[3].xyz *= max(1.0 - 0.3 * size / max(length(MODELVIEW_MATRIX[3].xyz), 0.5), 0.5);
}

void fragment() {
	ALBEDO = texture(glow_texture, UV).rgb * COLOR.rgb * COLOR.a;
}
