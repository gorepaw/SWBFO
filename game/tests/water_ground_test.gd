# A Galaxies planet's water is drawn only where the server has it
# (core::Heightfield::water_at, World::swim_floor_at): over terrain lower than
# its surface, not in the terrain's holes. SwgWater.add_water, given the
# terrain's material, hands each table's material the bake's heights and the
# terrain's holes (bf2_water.gdshader's has_ground, has_holes). Naboo's ocean
# is one plane at -210 m over the whole planet, and it was drawn through the
# old war bunker's rooms under the beach north-east of Kaadara (bug report
# 392). From a room, the terrain's lids hide its water too (set_lids_hidden).
# Looks the heights up as the shader does: left out under the bunker,
# drawn over the sea and over Lake Paonga. Needs Naboo's imported terrain. Run:
#   godot --headless --path game --script res://tests/water_ground_test.gd
extends SceneTree

const SwgWater = preload("res://rendering/swg_water.gd")
const TerrainTool = preload("res://tools/render_terrain.gd")
const BAKE := "res://imported_assets/terrain/naboo"
const OVER := 0.25  # bf2_water.gdshader's GROUND_OVER

var _failures := 0


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failures += 1


func _initialize() -> void:
	var meta: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(BAKE + ".json"))
	var ground := TerrainTool.build_material(BAKE, meta) as ShaderMaterial
	_check(ground != null and bool(ground.get_shader_parameter("has_holes")), "Naboo's terrain material has its holes")
	var parent := Node3D.new()
	root.add_child(parent)
	var sun := DirectionalLight3D.new()
	parent.add_child(sun)
	var count := SwgWater.add_water(parent, BAKE, sun, Color(0.7, 0.75, 0.8), null, ground)
	_check(count > 20, "Naboo's water tables drawn (%d)" % count)
	var ocean := parent.find_child("Water_NabooOcean", false, false) as MeshInstance3D
	_check(ocean != null, "the ocean is drawn")
	if ocean == null:
		_finish()
		return
	var material := ocean.material_override as ShaderMaterial
	_check(bool(material.get_shader_parameter("has_ground")), "the ocean's material knows the ground's heights")
	_check(bool(material.get_shader_parameter("has_holes")), "the ocean's material knows the terrain's holes")
	_check(material.get_shader_parameter("holes_atlas") == ground.get_shader_parameter("holes_atlas"), "the terrain's own holes")
	# From a room the terrain's lids are holes, and so they are to its water.
	SwgWater.set_lids_hidden(parent, true)
	_check(bool(material.get_shader_parameter("lids_hidden")), "indoors, the water's lids are hidden with the terrain's")
	SwgWater.set_lids_hidden(parent, false)
	_check(not bool(material.get_shader_parameter("lids_hidden")), "outdoors, drawn again")
	var texture := material.get_shader_parameter("ground_height") as Texture2D
	_check(texture != null and texture.get_width() == int(meta["samples"]), "a height a sample")
	if texture == null:
		_finish()
		return
	var image := texture.get_image()
	var origin: Vector2 = material.get_shader_parameter("ground_origin")
	var spacing := float(material.get_shader_parameter("ground_spacing"))
	# The height the shader reads at Galaxies (x, z): bilinear between samples.
	var height_at := func(gx: float, gz: float) -> float:
		var f := (Vector2(gx, gz) - origin) / spacing
		var i := Vector2i(f.floor())
		var t := f - Vector2(i)
		var a := lerpf(image.get_pixel(i.x, i.y).r, image.get_pixel(i.x + 1, i.y).r, t.x)
		var b := lerpf(image.get_pixel(i.x, i.y + 1).r, image.get_pixel(i.x + 1, i.y + 1).r, t.x)
		return lerpf(a, b, t.y)
	var drawn := func(gx: float, gz: float, surface: float) -> bool:
		return height_at.call(gx, gz) <= surface + OVER
	# The old war bunker's rooms (its lowest floor at -222, the ground over it at -207).
	for spot: Vector2 in [Vector2(5549, 6915), Vector2(5545, 6930), Vector2(5553, 6920)]:
		_check(not drawn.call(spot.x, spot.y, -210.0), "under the war bunker at %s (ground %.1f): no sea drawn"
				% [spot, height_at.call(spot.x, spot.y)])
	# Out at sea (the guide's hideout spots, under it in our terrain), and Lake Paonga.
	_check(drawn.call(6610.0, 7104.0, -210.0), "out at sea off Kaadara (ground %.1f): the sea drawn" % height_at.call(6610.0, 7104.0))
	_check(drawn.call(4890.0, -5836.0, 3.0), "on Lake Paonga (ground %.1f): the lake drawn" % height_at.call(4890.0, -5836.0))
	# The heights read are the bake's, near enough (a half's precision).
	var bytes := FileAccess.get_file_as_bytes(BAKE + ".r32")
	var n := int(meta["samples"])
	var worst := 0.0
	for k in 200:
		var c := (k * 7919) % n
		var r := (k * 104729) % n
		worst = maxf(worst, absf(bytes.decode_float((r * n + c) * 4) - image.get_pixel(c, r).r))
	_check(worst < 0.3, "the heights are the bake's (worst %.3f m off)" % worst)
	_finish()


func _finish() -> void:
	if _failures > 0:
		print("FAIL: %d checks" % _failures)
		quit(1)
	else:
		print("all passed")
		quit(0)
