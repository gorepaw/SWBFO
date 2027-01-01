// What the world's own lights (laser fire, lightsabers, explosions, a
// performer's) add to a building's rooms: a second pass over a cell's surface
// (SwgBuilding.apply_cell_lighting), added to the first, which draws it lit by
// Galaxies' own lights (swg_cell.gdshaderinc) and by nothing else. So a room
// with none of these near looks as Galaxies lit it, to the pixel.
//
// Shared by swg_cell_lights.gdshader (opaque), _alpha and _cutout, as the
// first pass draws the surface.
uniform sampler2D albedo_texture : hint_default_white, filter_linear_mipmap_anisotropic, repeat_enable;
uniform vec4 albedo_color = vec4(1.0);  // sRGB, as the first pass has it

void fragment() {
	vec4 texel = texture(albedo_texture, UV) * albedo_color;
#if defined(CELL_CUTOUT)
	if (texel.a < 0.5) {
		discard;
	}
#elif defined(CELL_ALPHA)
	ALPHA = texel.a;
#endif
	vec3 srgb = clamp(texel.rgb, 0.0, 1.0);
	ALBEDO = mix(srgb / 12.92, pow((srgb + 0.055) / 1.055, vec3(2.4)), step(0.04045, srgb));
}

void light() {
	// (Never the sun or moon: the rooms' own layer keeps them out too.)
	if (!LIGHT_IS_DIRECTIONAL) {
		DIFFUSE_LIGHT += max(dot(NORMAL, LIGHT), 0.0) * ATTENUATION * LIGHT_COLOR / PI;
	}
}
