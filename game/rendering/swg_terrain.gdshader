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
// Where the terrain is taken away (a city's rooms: core::TerrainHoles), game x z.
// A planet's towns are a patch each (Stage 13), as many as it has: all of
// them on one grid of cells, cut in HOLE_TILE-cell tiles (render_terrain.gd
// build_hole_tiles). Only the tiles with a hole in them are kept, side by side
// in holes_atlas; holes_index has a texel per tile of the grid, which of
// them it is (0: none). A point looks up its tile, then its cells: the same
// two reads for any number of towns.
const int HOLE_TILE = 64;
uniform sampler2D holes_index : filter_nearest, repeat_disable;  // RG8: atlas tile + 1 (R + 256 G), 0: no holes
uniform sampler2D holes_atlas : filter_nearest, repeat_disable;  // R > 0: a hole (3: a lid)
uniform bool has_holes = false;
uniform vec2 holes_origin;        // game (x, z) of the grid's cell (0, 0)'s corner
uniform float holes_cell = 0.25;  // meters
uniform ivec2 holes_tiles;        // the grid's size, in tiles (holes_index's size)
uniform int holes_atlas_columns = 1;
// A lid (core TerrainHoles::lid_cell: the ground a little over a cave's
// floor, there from above only) is drawn from outside, not from a room
// (game_session sets this while the camera's in one).
uniform bool lids_hidden = false;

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

// A grid tile's place in holes_atlas (its first cell), or -1: no holes in it.
ivec2 hole_tile(ivec2 tile) {
	if (any(lessThan(tile, ivec2(0))) || any(greaterThanEqual(tile, holes_tiles))) {
		return ivec2(-1);
	}
	vec2 entry = texelFetch(holes_index, tile, 0).rg;
	int slot = int(entry.r * 255.0 + 0.5) + 256 * int(entry.g * 255.0 + 0.5) - 1;
	if (slot < 0) {
		return ivec2(-1);
	}
	return ivec2(slot % holes_atlas_columns, slot / holes_atlas_columns) * HOLE_TILE;
}

// Whether the grid's cell is a hole (1 or 0; 0 off the grid).
float hole_cell(ivec2 at) {
	ivec2 tile = ivec2(floor(vec2(at) / float(HOLE_TILE)));
	ivec2 place = hole_tile(tile);
	if (place.x < 0) {
		return 0.0;
	}
	int value = int(texelFetch(holes_atlas, place + at - tile * HOLE_TILE, 0).r * 255.0 + 0.5);
	if (value == 3) {
		return lids_hidden ? 1.0 : 0.0;
	}
	return value > 0 ? 1.0 : 0.0;
}

// Within a hole: the four cells round the point, blended by how near their
// middles it is, more than half holes. Its edge runs smooth between the
// cells' middles, not along their 0.25 m squares' sides (a staircase where
// it crossed the grid: by the cloning centre).
bool in_hole(vec2 xz) {
	vec2 t = (xz - holes_origin) / holes_cell - 0.5;
	ivec2 i = ivec2(floor(t));
	// Most of the ground: the four cells in one tile with no holes (one read).
	ivec2 tile = ivec2(floor(vec2(i) / float(HOLE_TILE)));
	ivec2 within = i - tile * HOLE_TILE;
	if (hole_tile(tile).x < 0 && all(lessThan(within, ivec2(HOLE_TILE - 1)))) {
		return false;
	}
	vec2 f = t - floor(t);
	float low = mix(hole_cell(i), hole_cell(i + ivec2(1, 0)), f.x);
	float high = mix(hole_cell(i + ivec2(0, 1)), hole_cell(i + ivec2(1, 1)), f.x);
	return mix(low, high, f.y) > 0.5;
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
