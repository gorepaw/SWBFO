# Dev tool: renders a baked terrain region (swgtool bake-terrain) as a mesh at
# its real world coordinates, optionally with a character standing on it.
#
#   godot --path game --script res://tools/render_terrain.gd -- <bake_prefix> <output.png> [character.gltf] [step] [--terrain3d]
#
# <bake_prefix> names the .r32/.json pair (plus .shaders and textures, if the
# bake has ground textures). [step] samples every Nth height (default 2).
# --terrain3d renders through the Terrain3D addon instead of a mesh. SWG
# is left-handed, so world X is mirrored (Godot x = -SWG x).
# Needs a real window: rendering doesn't run in --headless mode.
extends SceneTree

const TERRAIN_SHADER = preload("res://rendering/swg_terrain.gdshader")
const Terrain3DBake = preload("res://tools/terrain3d_bake.gd")
const SETTLE_FRAMES := 6
const TEXTURE_SIZE := 512  # ground textures are resized to this to share one array
const MAX_FAMILIES := 32   # matches the shader
const HOLE_TILE := 64      # cells a side of a terrain holes tile (matches the shader)

var _frames := 0
var _output := ""


func _init() -> void:
	var args := OS.get_cmdline_user_args()
	var use_terrain3d := args.has("--terrain3d")
	args.erase("--terrain3d")
	if args.size() < 2:
		printerr("usage: -- <bake_prefix> <output.png> [character.gltf] [step] [--terrain3d]")
		quit(2)
		return
	_output = args[1]
	var step := int(args[3]) if args.size() >= 4 else 2

	var meta: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(args[0] + ".json"))
	var heights := FileAccess.get_file_as_bytes(args[0] + ".r32").to_float32_array()
	var samples: int = meta["samples"]
	var spacing: float = meta["spacing"]
	var origin := Vector2(meta["origin_x"], meta["origin_z"])
	if heights.size() != samples * samples:
		printerr("height data doesn't match the metadata")
		quit(1)
		return

	if use_terrain3d:
		if not Terrain3DBake.available():
			printerr("Terrain3D isn't installed (tools/install_terrain3d.ps1)")
			quit(1)
			return
		Terrain3DBake.create(root, args[0], meta)
	else:
		var terrain := MeshInstance3D.new()
		terrain.mesh = build_mesh(heights, samples, spacing, origin, step)
		terrain.material_override = build_material(args[0], meta)
		root.add_child(terrain)

	# Stand at the center of the region.
	var center_column := samples / 2
	var center := Vector3(-(origin.x + center_column * spacing), heights[center_column * samples + center_column],
			origin.y + center_column * spacing)
	if args.size() >= 3 and args[2] != "-":
		var document := GLTFDocument.new()
		var state := GLTFState.new()
		if document.append_from_file(args[2], state) == OK:
			var character := document.generate_scene(state)
			character.position = center
			character.scale = Vector3.ONE * 12.0  # exaggerated so it reads at this distance
			root.add_child(character)

	_setup_scene(center)
	DisplayServer.window_set_size(Vector2i(1280, 720))


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == SETTLE_FRAMES:
		root.get_texture().get_image().save_png(_output)
		print("wrote ", _output)
		quit(0)
		return true
	return false


# Ground texture material for a bake (rendering/swg_terrain.gdshader), or
# plain sand if the bake has no ground texture map. Also used by other tools.
static func build_material(prefix: String, meta: Dictionary) -> Material:
	var samples: int = meta["samples"]
	var indices := FileAccess.get_file_as_bytes(prefix + ".shaders")
	if not meta.has("shader_families") or indices.size() != samples * samples:
		var plain := StandardMaterial3D.new()
		plain.albedo_color = Color(0.78, 0.66, 0.47)
		plain.roughness = 0.95
		return plain

	# One array layer per family: its first texture, or its map color.
	var texture_dir := prefix.replace("\\", "/").get_base_dir().path_join(meta["texture_dir"])
	var images: Array[Image] = []
	var sizes := PackedFloat32Array()
	for family: Dictionary in meta["shader_families"]:
		var image: Image = null
		var children: Array = family["children"]
		if not children.is_empty() and children[0]["texture"] != "":
			image = Image.load_from_file(texture_dir.path_join(children[0]["texture"]))
		if image == null:
			var color: Array = family["color"]
			image = Image.create(4, 4, false, Image.FORMAT_RGBA8)
			image.fill(Color8(color[0], color[1], color[2]))
		image.convert(Image.FORMAT_RGBA8)
		image.resize(TEXTURE_SIZE, TEXTURE_SIZE)
		image.generate_mipmaps()
		images.append(image)
		sizes.append(family["size"])
	sizes.resize(MAX_FAMILIES)
	var textures := Texture2DArray.new()
	textures.create_from_images(images)
	var family_map := ImageTexture.create_from_image(
			Image.create_from_data(samples, samples, false, Image.FORMAT_R8, indices))

	var material := ShaderMaterial.new()
	material.shader = TERRAIN_SHADER
	material.set_shader_parameter("family_map", family_map)
	material.set_shader_parameter("family_textures", textures)
	material.set_shader_parameter("family_size", sizes)
	material.set_shader_parameter("map_origin", Vector2(meta["origin_x"], meta["origin_z"]))
	material.set_shader_parameter("map_spacing", float(meta["spacing"]))
	material.set_shader_parameter("map_samples", samples)
	# Where a city's rooms take the terrain away (swgtool export-city).
	var tiles := build_hole_tiles(FileAccess.get_file_as_bytes(prefix + ".holes"))
	if not tiles.is_empty():
		material.set_shader_parameter("has_holes", true)
		material.set_shader_parameter("holes_index", ImageTexture.create_from_image(tiles["index"]))
		material.set_shader_parameter("holes_atlas", ImageTexture.create_from_image(tiles["atlas"]))
		material.set_shader_parameter("holes_origin", tiles["origin"])
		material.set_shader_parameter("holes_cell", tiles["cell"])
		material.set_shader_parameter("holes_tiles", tiles["tiles"])
		material.set_shader_parameter("holes_atlas_columns", tiles["columns"])
	return material


# A bake's terrain holes (<bake>.holes: a patch per town, one after another,
# as core::save_terrain_hole_patches writes them) as rendering/swg_terrain.gdshader
# reads them, every patch of them: all on one grid of cells, cut in
# HOLE_TILE-cell tiles; the tiles with a hole in them side by side in "atlas"
# (R8, "columns" tiles a row), and "index" (RG8, a texel per grid tile: its
# place in the atlas + 1, R + 256 G; 0: none). "origin": game x z of the
# grid's cell (0, 0)'s corner; "cell": meters; "tiles": the grid's size in
# tiles; "patches": how many patches it holds. Empty without holes.
# Patches overlapping each other have their holes merged.
static func build_hole_tiles(holes: PackedByteArray) -> Dictionary:
	var patches: Array[Dictionary] = []
	var at := 0
	while at + 40 <= holes.size():
		var width := holes.decode_s32(at + 32)
		var height := holes.decode_s32(at + 36)
		if width <= 0 or height <= 0 or holes.size() < at + 40 + width * height:
			break
		patches.append({"at": at + 40, "width": width, "height": height, "cell": holes.decode_double(at + 24),
				"origin": Vector2(holes.decode_double(at + 8), holes.decode_double(at + 16))})
		at += 40 + width * height
	if patches.is_empty():
		return {}
	# One grid for them all: city_export lays every patch on the same cell
	# size, its corners on whole cells.
	var cell: float = patches[0]["cell"]
	var low := Vector2(INF, INF)
	var high := Vector2(-INF, -INF)
	for p in patches:
		if not is_equal_approx(p["cell"], cell):
			push_warning("terrain holes: a patch of %s m cells (not %s m), skipped" % [p["cell"], cell])
			continue
		low = low.min(p["origin"])
		high = high.max(p["origin"] + Vector2(p["width"], p["height"]) * cell)
	var cells := Vector2i(ceili((high.x - low.x) / cell - 0.01), ceili((high.y - low.y) / cell - 0.01))
	var tiles := (cells + Vector2i(HOLE_TILE - 1, HOLE_TILE - 1)) / HOLE_TILE

	# The tiles with holes in them, and each patch's part of them.
	var slots := {}  # grid tile (x + z * tiles.x) -> atlas slot
	var parts: Array[Array] = []  # [patch image, its rect, slot, where in the tile]
	var count := 0
	for p in patches:
		if not is_equal_approx(p["cell"], cell):
			continue
		var width: int = p["width"]
		var height: int = p["height"]
		var start: int = p["at"]
		var image := Image.create_from_data(width, height, false, Image.FORMAT_R8,
				holes.slice(start, start + width * height))
		var origin: Vector2 = p["origin"]
		var offset := Vector2i(((origin - low) / cell).round())
		for tz in range(offset.y / HOLE_TILE, (offset.y + height - 1) / HOLE_TILE + 1):
			var z0 := maxi(tz * HOLE_TILE - offset.y, 0)
			var z1 := mini((tz + 1) * HOLE_TILE - offset.y, height)
			# A band of rows with no holes at all (most of a town): skipped whole.
			var band := holes.slice(start + z0 * width, start + z1 * width)
			if band.count(0) == band.size():
				continue
			for tx in range(offset.x / HOLE_TILE, (offset.x + width - 1) / HOLE_TILE + 1):
				var x0 := maxi(tx * HOLE_TILE - offset.x, 0)
				var x1 := mini((tx + 1) * HOLE_TILE - offset.x, width)
				var rect := Rect2i(x0, z0, x1 - x0, z1 - z0)
				var data := image.get_region(rect).get_data()
				if data.count(0) == data.size():
					continue
				var key := tx + tz * tiles.x
				if not slots.has(key):
					slots[key] = count
					count += 1
				parts.append([image, rect, slots[key], Vector2i(x0 + offset.x - tx * HOLE_TILE, z0 + offset.y - tz * HOLE_TILE)])

	var columns := maxi(ceili(sqrt(float(count))), 1)
	var rows := maxi(ceili(float(count) / columns), 1)
	var atlas := Image.create_empty(columns * HOLE_TILE, rows * HOLE_TILE, false, Image.FORMAT_R8)
	var filled := {}  # slot -> true once a part is in it
	for part in parts:
		var slot: int = part[2]
		var dest: Vector2i = Vector2i(slot % columns, slot / columns) * HOLE_TILE + part[3]
		var rect: Rect2i = part[1]
		if not filled.has(slot):
			atlas.blit_rect(part[0], rect, dest)
			filled[slot] = true
			continue
		# Where two towns' patches overlap: either's holes.
		var data := (part[0] as Image).get_region(rect).get_data()
		for y in rect.size.y:
			for x in rect.size.x:
				var value := data[y * rect.size.x + x]
				if value != 0:
					atlas.set_pixel(dest.x + x, dest.y + y, Color8(value, 0, 0))
	var index := PackedByteArray()
	index.resize(tiles.x * tiles.y * 2)
	for key: int in slots:
		var entry: int = slots[key] + 1
		index[key * 2] = entry & 255
		index[key * 2 + 1] = entry >> 8
	return {"index": Image.create_from_data(tiles.x, tiles.y, false, Image.FORMAT_RG8, index),
			"atlas": atlas, "origin": low, "cell": cell, "tiles": tiles, "columns": columns,
			"patches": patches.size()}


# Also used by other tools (preload this script).
static func build_mesh(heights: PackedFloat32Array, samples: int, spacing: float, origin: Vector2, step: int) -> ArrayMesh:
	var count := (samples - 1) / step + 1
	var vertices := PackedVector3Array()
	vertices.resize(count * count)
	for row in count:
		for column in count:
			var h := heights[row * step * samples + column * step]
			vertices[row * count + column] = Vector3(-(origin.x + column * step * spacing), h,
					origin.y + row * step * spacing)
	var indices := PackedInt32Array()
	for row in count - 1:
		for column in count - 1:
			var a := row * count + column
			var b := a + 1
			var c := a + count
			var d := c + 1
			# Mirroring X flips handedness, so wind triangles to face up
			# (verified by rendering: the other order shows the underside).
			indices.append_array([a, c, b, b, c, d])
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = vertices
	arrays[Mesh.ARRAY_INDEX] = indices
	var tool := SurfaceTool.new()
	tool.create_from_arrays(arrays)
	tool.generate_normals()
	return tool.commit()


func _setup_scene(center: Vector3) -> void:
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.62, 0.72, 0.85)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.5, 0.5, 0.55)
	environment.fog_enabled = true
	environment.fog_light_color = Color(0.75, 0.72, 0.68)
	environment.fog_density = 0.0002
	var world := WorldEnvironment.new()
	world.environment = environment
	root.add_child(world)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, -40, 0)
	sun.light_energy = 1.3
	sun.shadow_enabled = true
	root.add_child(sun)

	var camera := Camera3D.new()
	camera.fov = 55
	camera.far = 20000
	root.add_child(camera)
	camera.look_at_from_position(center + Vector3(260, 160, 420), center + Vector3(0, 10, 0))
