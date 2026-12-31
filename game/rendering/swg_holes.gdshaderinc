// Where a Galaxies planet's terrain is taken away (a town's rooms:
// core::TerrainHoles), for swg_terrain.gdshader (not drawn there) and
// bf2_water.gdshader (a planet's water isn't drawn there either, as the
// server's has no surface there: World::swim_floor_at). Set by
// render_terrain.gd's build_material / set_hole_parameters.
//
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
