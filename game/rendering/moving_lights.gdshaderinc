// The light() of the passes that add the world's moving lights (laser fire,
// muzzle flashes, lightsabers, explosions: RoomLights.MOVING) to what's drawn
// unshaded, its own lighting baked in: Galaxies' rooms
// (swg_cell_lights.gdshaderinc), Battlefront's ground and props
// (baked_lights.gd).
void light() {
	// (Never the sun or moon: what's baked has them.)
	if (!LIGHT_IS_DIRECTIONAL) {
		DIFFUSE_LIGHT += max(dot(NORMAL, LIGHT), 0.0) * ATTENUATION * LIGHT_COLOR / PI;
	}
}
