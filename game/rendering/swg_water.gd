# A planet's water (Stage 13): its terrain's water tables (swgtool
# bake-terrain or export-water: <bake>.water), flat surfaces at their heights
# over their outlines: Naboo's lakes, rivers and sea. The terrain hides them
# where it's higher, so a table over a whole plain shows only in its hollows,
# as Galaxies drew them. Drawn with Battlefront's water shader
# (bf2_water.gdshader): each table's texture (its Galaxies water shader's),
# and, when Battlefront's Naboo map is exported, its rippling normal maps.
#
#   SwgWater.add_water(world, bake, sun, sky_color)   # -> how many surfaces
#
# The server and client keep to the same tables (core::Heightfield::water_at):
# deep water is swum. Given the terrain's material (`ground`: its holes), the
# water's drawn only where the server has it, over terrain lower than its
# surface and not where a town's rooms take the terrain away
# (World::swim_floor_at): a table's surface is one flat plane over a whole
# sea, and a room under the ground has only its own walls between the camera
# and that plane cutting through it (bug report 392: the sea in the old war
# bunker's stairway on Naboo's beach, 6 m under the sand).
extends RefCounted

const WATER_SHADER = preload("res://rendering/bf2_water.gdshader")
# Ripples borrowed from Battlefront's Naboo (bf2tool export-map nab2).
const RIPPLES_DIR := "res://imported_assets/maps/nab2/textures"
const RIPPLE_FRAMES := 16


static func has_water(bake: String) -> bool:
	return FileAccess.file_exists(bake + ".water")


# Each table: {name, height, outline: PackedVector2Array (x z), texture, repeat}.
static func load_tables(bake: String) -> Array:
	var tables: Array = []
	var file := FileAccess.open(bake + ".water", FileAccess.READ)
	if file == null:
		return tables
	while not file.eof_reached():
		var line := file.get_line().strip_edges()
		if line == "" or line.begins_with("#"):
			continue
		var fields := line.split(" ", false)
		if fields.size() < 3:
			continue
		var count := int(fields[2])
		if fields.size() < 3 + count * 2:
			continue
		var outline := PackedVector2Array()
		for i in count:
			outline.append(Vector2(float(fields[3 + i * 2]), float(fields[4 + i * 2])))
		var rest := 3 + count * 2
		tables.append({
			"name": fields[0],
			"height": float(fields[1]),
			"outline": outline,
			"texture": fields[rest] if fields.size() > rest else "",
			"repeat": float(fields[rest + 1]) if fields.size() > rest + 1 else 2.0,
		})
	return tables


# `ripples`: _ripples() made once before, to share (each call makes its own
# without: 16 frames read back and mipmapped).
static func add_water(parent: Node, bake: String, sun: DirectionalLight3D, sky_color: Color,
		ripples: Texture2DArray = null, ground: Material = null) -> int:
	var tables := load_tables(bake)
	if tables.is_empty():
		return 0
	if ripples == null:
		ripples = _ripples()
	var heights: Dictionary = ground_heights(bake) if ground != null else {}
	var materials := {}  # texture -> ShaderMaterial
	var count := 0
	for table: Dictionary in tables:
		var outline: PackedVector2Array = table["outline"]
		var indices := Geometry2D.triangulate_polygon(outline)
		if indices.is_empty():
			# Not a simple polygon: a fan from its first point.
			for i in range(1, outline.size() - 1):
				indices.append_array([0, i, i + 1])
		var y := float(table["height"])
		var tool := SurfaceTool.new()
		tool.begin(Mesh.PRIMITIVE_TRIANGLES)
		tool.set_normal(Vector3.UP)
		for t in range(0, indices.size(), 3):
			var a := outline[indices[t]]
			var b := outline[indices[t + 1]]
			var c := outline[indices[t + 2]]
			# Facing up: clockwise seen from above, a positive x z cross product
			# (as Bf2Map.add_water's rectangles).
			if (b - a).cross(c - a) < 0.0:
				var swap := b
				b = c
				c = swap
			for v: Vector2 in [a, b, c]:
				tool.add_vertex(Vector3(v.x, y, v.y))
		var mesh := MeshInstance3D.new()
		mesh.name = "Water_" + str(table["name"])
		mesh.mesh = tool.commit()
		var key := str(table["texture"])
		if not materials.has(key):
			materials[key] = _material(bake, key, float(table["repeat"]), ripples, sun, sky_color)
			set_ground(materials[key], heights, ground)
		mesh.material_override = materials[key]
		mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		parent.add_child(mesh)
		count += 1
	print("water: ", count, " tables")
	return count


# The bake's terrain heights for the water's shader (set_ground): {texture
# (RH: a sample a texel, Galaxies x along u, z along v), origin (Galaxies x z
# of sample 0), spacing, samples}; empty without them.
static func ground_heights(bake: String) -> Dictionary:
	var meta: Variant = JSON.parse_string(FileAccess.get_file_as_string(bake + ".json"))
	var bytes := FileAccess.get_file_as_bytes(bake + ".r32")
	if not meta is Dictionary or not (meta as Dictionary).has("samples"):
		return {}
	var samples := int(meta["samples"])
	if samples <= 1 or bytes.size() != samples * samples * 4:
		return {}
	var image := Image.create_from_data(samples, samples, false, Image.FORMAT_RF, bytes)
	image.convert(Image.FORMAT_RH)  # (a half's 0.125 m at 200 m: well inside GROUND_OVER)
	return {"texture": ImageTexture.create_from_image(image),
			"origin": Vector2(float(meta["origin_x"]), float(meta["origin_z"])),
			"spacing": float(meta["spacing"]), "samples": samples}


# Has a water material drawn only where the server has water: over the
# terrain's heights (ground_heights) where they're under its surface, and,
# from the terrain's material (render_terrain.gd build_material), not in its
# holes. Either may be missing (empty, null): then not tested.
static func set_ground(material: ShaderMaterial, heights: Dictionary, ground: Material) -> void:
	if not heights.is_empty():
		material.set_shader_parameter("has_ground", true)
		material.set_shader_parameter("ground_height", heights["texture"])
		material.set_shader_parameter("ground_origin", heights["origin"])
		material.set_shader_parameter("ground_spacing", heights["spacing"])
		material.set_shader_parameter("ground_samples", float(heights["samples"]))
	var terrain := ground as ShaderMaterial
	if terrain != null and terrain.get_shader_parameter("has_holes"):
		for key: String in ["has_holes", "holes_index", "holes_atlas", "holes_origin", "holes_cell", "holes_tiles",
				"holes_atlas_columns"]:
			material.set_shader_parameter(key, terrain.get_shader_parameter(key))


# The terrain's lids hidden or not (swg_holes.gdshaderinc's lids_hidden), on
# add_water's tables under parent as on the terrain's material: from a room,
# a lid's a hole, and water over it isn't drawn either (a room under a lake
# under a lid: Dantooine's and Corellia's research facilities).
static func set_lids_hidden(parent: Node, hidden: bool) -> void:
	for child in parent.get_children():
		var mesh := child as MeshInstance3D
		if mesh != null and String(mesh.name).begins_with("Water_") and mesh.material_override is ShaderMaterial:
			(mesh.material_override as ShaderMaterial).set_shader_parameter("lids_hidden", hidden)


static func _material(bake: String, texture: String, repeat: float, ripples: Texture2DArray,
		sun: DirectionalLight3D, sky_color: Color) -> ShaderMaterial:
	var material := ShaderMaterial.new()
	material.shader = WATER_SHADER
	if texture != "":
		var path := bake + "_textures/" + texture
		var image := Image.load_from_file(path) if FileAccess.file_exists(path) else null
		if image != null:
			image.generate_mipmaps()
			material.set_shader_parameter("main_texture", ImageTexture.create_from_image(image))
	# ASSUMPTION: Galaxies' shader size is meters per repeat; its water
	# textures are near-flat color, so a larger repeat hides their tiling.
	material.set_shader_parameter("repeat_meters", maxf(repeat, 2.0) * 8.0)
	if ripples != null:
		material.set_shader_parameter("normal_maps", ripples)
		material.set_shader_parameter("normal_frames", ripples.get_layers())
		material.set_shader_parameter("normal_meters", 6.0)
	material.set_shader_parameter("refraction_color", Color(0.25, 0.42, 0.5))
	material.set_shader_parameter("reflection_color", Color(0.75, 0.8, 0.85))
	material.set_shader_parameter("fresnel", Vector2(0.25, 0.8))
	material.set_shader_parameter("edge_fade", 1.2)
	material.set_shader_parameter("sun_direction", -sun.basis.z)
	material.set_shader_parameter("sun_color", sun.light_color)
	material.set_shader_parameter("sky_color", sky_color)
	return material


static func _ripples() -> Texture2DArray:
	var frames: Array[Image] = []
	for i in RIPPLE_FRAMES:
		var path := RIPPLES_DIR.path_join("water_normalmap_%d.png" % i)
		var image: Image = null
		if ResourceLoader.exists(path):
			var texture := load(path) as Texture2D
			image = texture.get_image() if texture != null else null
		elif FileAccess.file_exists(path):
			image = Image.load_from_file(path)
		if image != null and image.is_compressed():
			image.decompress()
		if image == null:
			break
		image.convert(Image.FORMAT_RGBA8)
		if not frames.is_empty() and image.get_size() != frames[0].get_size():
			image.resize(frames[0].get_width(), frames[0].get_height())
		image.generate_mipmaps()
		frames.append(image)
	if frames.is_empty():
		return null
	var array := Texture2DArray.new()
	array.create_from_images(frames)
	return array
