// How much of a light on Battlefront's ground or props comes through the
// map's fog (Environment's depth fog, as the engine works it out). The passes
// that add light can't take the engine's own: each would add the fog's color
// again.
uniform float fog_begin = 1e9;  // (none, unless BakedLights sets the map's)
uniform float fog_end = 2e9;
uniform float fog_curve = 1.0;
uniform float fog_density = 1.0;

float through_fog(vec3 view_position) {
	return 1.0 - clamp(pow(smoothstep(fog_begin, fog_end, length(view_position)), fog_curve) * fog_density, 0.0, 1.0);
}
