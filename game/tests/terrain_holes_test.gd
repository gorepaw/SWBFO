# Every town's terrain holes are drawn: render_terrain.gd build_hole_tiles
# puts every patch of a bake's .holes (a patch per town) into the one tiled
# atlas rendering/swg_terrain.gdshader reads, not only the first 8 (Tatooine
# has 26, Naboo 34: every town past the 8th had the ground over its cellars).
# Looks cells up the way the shader does, at holes and at ground, in every
# patch of every bake (overlapping patches: either's holes).
extends SceneTree

const TerrainTool = preload("res://tools/render_terrain.gd")
const TILE := TerrainTool.HOLE_TILE

var _done := false
var _failures := 0


func _process(_delta: float) -> bool:
	if _done:
		return false
	_done = true
	_run()
	return false


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


# The cell at game (x, z) as the shader finds it: 0 ground, else its value.
func _lookup(tiles: Dictionary, index: Image, atlas: Image, xz: Vector2) -> int:
	var at := Vector2i(((xz - (tiles["origin"] as Vector2)) / float(tiles["cell"])).floor())
	var tile := Vector2i(floori(at.x / float(TILE)), floori(at.y / float(TILE)))
	var size: Vector2i = tiles["tiles"]
	if at.x < 0 or at.y < 0 or tile.x >= size.x or tile.y >= size.y:
		return 0
	var entry := index.get_pixelv(tile)
	var slot := roundi(entry.r * 255.0) + 256 * roundi(entry.g * 255.0) - 1
	if slot < 0:
		return 0
	var columns: int = tiles["columns"]
	var place := Vector2i(slot % columns, slot / columns) * TILE
	return roundi(atlas.get_pixelv(place + at - tile * TILE).r * 255.0)


# The patches as the file has them: [start, width, height, origin, cell].
func _patches(holes: PackedByteArray) -> Array:
	var out := []
	var at := 0
	while at + 40 <= holes.size():
		var width := holes.decode_s32(at + 32)
		var height := holes.decode_s32(at + 36)
		out.append([at + 40, width, height, Vector2(holes.decode_double(at + 8), holes.decode_double(at + 16)),
				holes.decode_double(at + 24)])
		at += 40 + width * height
	return out


# Whether any patch has a hole at game (x, z) (patches may overlap).
func _expected(holes: PackedByteArray, patches: Array, xz: Vector2) -> bool:
	for p: Array in patches:
		var c := Vector2i(((xz - (p[3] as Vector2)) / float(p[4])).floor())
		if c.x >= 0 and c.y >= 0 and c.x < p[1] and c.y < p[2] and holes[p[0] + c.y * p[1] + c.x] != 0:
			return true
	return false


func _run() -> void:
	var dir := "res://imported_assets/terrain/"
	var bakes := []
	for file in DirAccess.get_files_at(dir):
		if file.ends_with(".holes"):
			bakes.append(file.get_basename())
	_check(bakes.has("tatooine") and bakes.has("naboo") and bakes.has("corellia"), "the planets' .holes files are there: %s" % [bakes])
	var rng := RandomNumberGenerator.new()
	rng.seed = 92
	for bake: String in bakes:
		var holes := FileAccess.get_file_as_bytes(dir + bake + ".holes")
		var patches := _patches(holes)
		var t0 := Time.get_ticks_usec()
		var tiles := TerrainTool.build_hole_tiles(holes)
		var ms := (Time.get_ticks_usec() - t0) / 1000.0
		var index: Image = tiles["index"]
		var atlas: Image = tiles["atlas"]
		print("%s: %d patches, %d x %d tiles, atlas %d x %d, built in %.0f ms" % [bake, patches.size(),
				tiles["tiles"].x, tiles["tiles"].y, atlas.get_width(), atlas.get_height(), ms])
		_check(int(tiles["patches"]) == patches.size(), "%s: every patch in (%d of %d)" % [bake, tiles["patches"], patches.size()])
		_check(atlas.get_width() <= 16384 and atlas.get_height() <= 16384, "%s: the atlas fits a texture" % bake)
		var wrong := 0
		var seen := 0
		for n in patches.size():
			var p: Array = patches[n]
			var start: int = p[0]
			var end: int = start + p[1] * p[2]
			var found := 0
			# Holes (taken away: 1, hidden: 2) from random places on, and ground.
			for i in 60:
				var from := rng.randi_range(start, end - 1)
				var hit := holes.find(1 if i % 3 != 2 else 2, from)
				for at in [hit, from]:
					if at < start or at >= end:
						continue
					var k: int = at - start
					var xz: Vector2 = (p[3] as Vector2) + (Vector2(k % p[1], k / p[1]) + Vector2(0.5, 0.5)) * float(p[4])
					var want := _expected(holes, patches, xz)
					var got := _lookup(tiles, index, atlas, xz) != 0
					if got != want:
						wrong += 1
						if wrong <= 5:
							print("  patch %d at %s: drawn %s, file %s" % [n, xz, got, want])
					if at == hit:
						found += 1
			if found > 0:
				seen += 1
		_check(wrong == 0, "%s: every looked-up cell as the file has it (%d wrong)" % [bake, wrong])
		_check(seen == patches.size(), "%s: a hole found in each patch (%d of %d)" % [bake, seen, patches.size()])

	# Tatooine's material: past its 8th patch (Jabba's Palace, the 9th).
	var meta: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(dir + "tatooine.json"))
	var material := TerrainTool.build_material("res://imported_assets/terrain/tatooine", meta) as ShaderMaterial
	_check(material != null and bool(material.get_shader_parameter("has_holes")), "Tatooine's terrain has holes")
	if material != null:
		var tiles := {"origin": material.get_shader_parameter("holes_origin"), "cell": material.get_shader_parameter("holes_cell"),
				"tiles": material.get_shader_parameter("holes_tiles"), "columns": material.get_shader_parameter("holes_atlas_columns")}
		var index := (material.get_shader_parameter("holes_index") as Texture2D).get_image()
		var atlas := (material.get_shader_parameter("holes_atlas") as Texture2D).get_image()
		var holes := FileAccess.get_file_as_bytes(dir + "tatooine.holes")
		var patches := _patches(holes)
		_check(patches.size() > 8, "Tatooine has more than 8 patches (%d)" % patches.size())
		for n in [8, patches.size() - 1]:
			var p: Array = patches[n]
			var k := holes.find(1, p[0]) - int(p[0])
			var xz: Vector2 = (p[3] as Vector2) + (Vector2(k % p[1], k / p[1]) + Vector2(0.5, 0.5)) * float(p[4])
			_check(_lookup(tiles, index, atlas, xz) == 1, "Tatooine's patch %d's hole at %s drawn" % [n, xz])

	print("terrain_holes_test: %s" % ("all passed" if _failures == 0 else "%d failed" % _failures))
	quit(1 if _failures > 0 else 0)
