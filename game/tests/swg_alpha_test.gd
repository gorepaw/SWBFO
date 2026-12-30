# Galaxies' blended materials drawn blended (bug report 373: Ephant Mon's hair,
# two alpha-blended cards on his head, drawn as solid grey flaps). Godot's
# glTF importer makes BLEND TRANSPARENCY_ALPHA_DEPTH_PRE_PASS and MASK
# TRANSPARENCY_ALPHA_SCISSOR; SwgColors.blend_of reads both, and SwgColors
# gives a customizable blended material swg_person's alpha variant. The
# interior cells (swg_building) choose their shader by the same blend_of.
#
#   godot --headless --path game --script res://tests/swg_alpha_test.gd
extends SceneTree

const Colors = preload("res://rendering/swg_colors.gd")
const EPHANT := "res://imported_assets/terrain/tatooine_city/people/ephant_mon.gltf"
const HAIR := "ephant_mon_hair_has15"  # alphaMode BLEND, customizable (MAIN)
const SKIN := "ephant_mon_gry_hcsb21"  # opaque, two colors

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


func _init() -> void:
	var plain := StandardMaterial3D.new()
	_check(Colors.blend_of(plain) == Colors.Blend.OPAQUE, "no transparency: opaque")
	_check(Colors.blend_of(null) == Colors.Blend.OPAQUE, "no material: opaque")
	plain.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_DEPTH_PRE_PASS
	_check(Colors.blend_of(plain) == Colors.Blend.ALPHA, "glTF BLEND (a depth prepass): blended")
	plain.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	_check(Colors.blend_of(plain) == Colors.Blend.ALPHA, "plain alpha: blended")
	plain.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	_check(Colors.blend_of(plain) == Colors.Blend.CUTOUT, "glTF MASK (a scissor): cut out")

	if not FileAccess.file_exists(EPHANT):
		print("FAIL: no export at ", EPHANT)
		quit(1)
		return
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	_check(document.append_from_file(EPHANT, state) == OK, "Ephant Mon's model loads")
	var model := document.generate_scene(state) as Node3D
	Colors.apply(model, Colors.load_colors(EPHANT), 0)
	var seen := {}
	for node in model.find_children("*", "MeshInstance3D", true, false):
		var mesh_instance := node as MeshInstance3D
		for surface in mesh_instance.mesh.get_surface_count():
			var original := mesh_instance.mesh.surface_get_material(surface) as BaseMaterial3D
			if original == null:
				continue
			var drawn := mesh_instance.get_surface_override_material(surface) as ShaderMaterial
			seen[String(original.resource_name)] = drawn.shader if drawn != null else null
	_check(seen.get(HAIR) == Colors.ALPHA_SHADER,
			"his hair drawn blended (swg_person_alpha), not as solid cards: %s" % [seen.get(HAIR)])
	_check(seen.get(SKIN) == Colors.SHADER, "his skin drawn opaque: %s" % [seen.get(SKIN)])
	model.free()
	print("swg_alpha_test: ", "FAILED %d" % _failures if _failures else "ok")
	quit(1 if _failures else 0)
