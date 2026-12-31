// Galaxies ground textures on a baked terrain region (swgtool bake-terrain).
// Each bake sample has one texture family; the four samples around a point
// are blended bilinearly. The mesh must be built at world coordinates
// (Godot x = -SWG x), with an identity transform.
shader_type spatial;

const int MAX_FAMILIES = 32;

// Rain on it (Lighting: 0 dry, 1 soaked): darker, and catching the sky.
global uniform float wetness;

uniform sampler2D family_map : filter_nearest, repeat_disable;  // R: family index / 255 (255: none)
uniform sampler2DArray family_textures : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform float family_size[MAX_FAMILIES];  // meters per texture repeat
uniform vec2 map_origin;                  // SWG (x, z) of sample (0, 0)
uniform float map_spacing;
uniform int map_samples;
// Where the terrain is taken away (a city's rooms: core::TerrainHoles), game x z;
// lids drawn from outside only (lids_hidden).
#include "res://rendering/swg_holes.gdshaderinc"

varying vec2 swg_xz;
varying vec2 game_xz;
varying vec3 world_pos;

void vertex() {
	swg_xz = vec2(-VERTEX.x, VERTEX.z);
	game_xz = VERTEX.xz;
	world_pos = VERTEX;
}

vec3 family_color(ivec2 sample_index, float macro_blend) {
	ivec2 s = clamp(sample_index, ivec2(0), ivec2(map_samples - 1));
	float index = texelFetch(family_map, s, 0).r * 255.0;
	if (index > 254.5) {
		return vec3(0.5);
	}
	int family = int(index + 0.5);
	vec3 detail = texture(family_textures, vec3(swg_xz / family_size[family], float(family))).rgb;
	if (macro_blend <= 0.001) {
		return detail;
	}
	vec3 macro = texture(family_textures, vec3(swg_xz / (family_size[family] * 8.0), float(family))).rgb;
	return mix(detail, macro, macro_blend);
}

void fragment() {
	if (has_holes && in_hole(game_xz)) {
		discard;
	}
	float dist = length(CAMERA_POSITION_WORLD - world_pos);
	float macro_blend = smoothstep(350.0, 2000.0, dist) * 0.65;
	vec2 grid = (swg_xz - map_origin) / map_spacing;
	ivec2 base = ivec2(floor(grid));
	vec2 f = fract(grid);
	vec3 bottom = mix(family_color(base, macro_blend), family_color(base + ivec2(1, 0), macro_blend), f.x);
	vec3 top = mix(family_color(base + ivec2(0, 1), macro_blend), family_color(base + ivec2(1, 1), macro_blend), f.x);
	ALBEDO = mix(bottom, top, f.y) * (1.0 - 0.32 * wetness);
	// A little sheen at grazing angles (0.95 was chalky), more when wet.
	ROUGHNESS = mix(0.88, 0.38, wetness);
}
