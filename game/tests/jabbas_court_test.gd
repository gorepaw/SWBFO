# Jabba's court (cantinas/jabbas_palace.ini, rendering/cantina_life.gd): built
# as the camera nears the throne room, which is 45 m from the palace's middle,
# and not from as near the far end; Max Rebo plays his organ and Sy Snootles
# sings with their own skeletons' clips, Droopy McCool with a horn in his hand,
# while the cantina's music is on, and they rest when it's off; Max is blue;
# Salacious Crumb laughs by himself. And each venue's own clips (`clip`,
# `idle`, `moves`) are in its people's exports: the robot bartender's too.
extends SceneTree

const CantinaLife = preload("res://rendering/cantina_life.gd")
const SwgBuilding = preload("res://rendering/swg_building.gd")
const TERRAIN := "res://imported_assets/terrain/"
const MIDDLE := Vector3(9, 4, 40)  # of the throne room
const ENDS := 20000                # frames

var _building: Node3D
var _life: Node3D
var _camera: Camera3D
var _music: Node
var _stage := 0
var _frames := 0
var _failed := false


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failed = true
		print("FAIL ", what)


func _initialize() -> void:
	_check_clips()
	_building = SwgBuilding.load_lit(ProjectSettings.globalize_path(TERRAIN + "tatooine_city/thm_tato_jabbas_palace.gltf"))
	_building.transform = Transform3D(Basis(Vector3(0.6448268, 0, 0.7643287), Vector3.UP,
			Vector3(-0.7643287, 0, 0.6448268)), Vector3(5984.7764, 89.901924, -6301.0713))
	root.add_child(_building)
	CantinaLife.hang(_building, "tatooine_city/thm_tato_jabbas_palace.gltf", TERRAIN.trim_prefix("res://").trim_suffix("/"))
	_life = _building.get_node_or_null("cantina_life")
	_check(_life != null, "not hung in Jabba's palace")
	_check(_building.has_meta(CantinaLife.CantinaLights.CANTINA), "a band and no cantina music")
	var script := GDScript.new()
	script.source_code = """extends Node
var paused := false
var duck := 0.0
func get_context() -> Dictionary: return {"kind": "cantina"}
func current() -> Dictionary: return {"tags": ["cantina"]}
"""
	script.reload()
	_music = script.new()
	_music.name = "SwbfoMusic"
	root.add_child(_music)
	_camera = Camera3D.new()
	root.add_child(_camera)
	_camera.make_current()


func _check_clips() -> void:
	var own := 0
	var bartenders := 0
	for venue: Dictionary in CantinaLife.venues():
		for spot in CantinaLife.read_spots(venue):
			var clips: Array = (spot["moves"] as Array).duplicate()
			if spot["clip"] != "":
				clips.append(spot["clip"])
			if spot["idle"] != "idle":
				clips.append(spot["idle"])
			if clips.is_empty():
				continue
			own += 1
			bartenders += int(spot["look"] == "robo_bartender")
			var at := ""
			for city in DirAccess.get_directories_at(TERRAIN):
				var file := TERRAIN + city + "/people/" + str(spot["look"]) + ".gltf"
				if at == "" and FileAccess.file_exists(file):
					at = file
			var model: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(at))
			var has := (model.get("animations", []) as Array).map(func(a: Dictionary) -> String: return a["name"])
			for clip: String in clips:
				_check(has.has(clip), "%s %s: %s has no clip %s" % [venue["file"], spot["id"], spot["look"], clip])
			for other: String in spot["colors"]:
				_check(FileAccess.get_file_as_string(at.replace(".gltf", ".colors.json")).contains('"%s"' % other),
						"%s %s: no color %s" % [venue["file"], spot["id"], other])
	_check(own >= 8, "only %d with their own clips" % own)
	_check(bartenders >= 5, "%d robot bartenders" % bartenders)


func _spot(look: String) -> Dictionary:
	for spot: Dictionary in _life.spots:
		if spot["look"] == look:
			return spot
	return {}


func _clip(look: String) -> String:
	return str((_spot(look)["player"] as AnimationPlayer).current_animation)


func _stand(local: Vector3) -> void:
	_camera.global_position = _building.global_transform * local


func _process(_delta: float) -> bool:
	_frames += 1
	if _life == null or _failed or _frames > ENDS:
		_check(_frames <= ENDS, "stuck at stage %d" % _stage)
		quit(1)
		return true
	match _stage:
		0:
			_stand(MIDDLE + Vector3(0, 0, CantinaLife.BUILD_NEAR + 15.0))  # the way in
			_life.step(0.5)
			_check(_life._task < 0, "built from the palace's other end")
			_stage = 1
		1:
			_stand(MIDDLE)
			_life.step(0.5)
			if _life.is_built():
				_stage = 2
		2:
			_life.step(0.5)
			_check(_life._holder.visible, "not drawn in the throne room")
			_check(_life.spots.filter(func(s: Dictionary) -> bool: return s.has("body")).size() == CantinaLife.CAP, "not all built")
			for who: Array in [["max_rebo", "emt_play_organ"], ["sy_snootles", "emt_sing_1"],
					["droopy_mccool", "all_b_dnc_musician_sax_loop"]]:
				_check(_clip(who[0]) == who[1], "%s plays %s" % [who[0], _clip(who[0])])
			_check(_spot("max_rebo").get("held") != null, "no organ")
			_check(_spot("droopy_mccool").get("held") is Node3D, "no horn")
			_check(_blue(_spot("max_rebo")["body"]), "Max Rebo isn't blue")
			_music.paused = true
			_life.step(0.5)
			_check(_clip("max_rebo") == "emt_rub_belly", "Max without music: " + _clip("max_rebo"))
			_check(_clip("sy_snootles") == "idle", "Sy without music: " + _clip("sy_snootles"))
			_frames = 0
			_stage = 3
		3:
			_life.step(0.5)
			if _clip("salacious_crumb") == "emt_laugh":
				print("ok: Jabba's court")
				quit(0)
				return true
			_check(_frames < 60, "Salacious Crumb never laughs")
	return false


# A color its skin is drawn with more blue than red.
func _blue(body: Node3D) -> bool:
	for node: Node in body.find_children("*", "MeshInstance3D", true, false):
		var mesh := node as MeshInstance3D
		for s in mesh.mesh.get_surface_count():
			var material: Material = mesh.get_active_material(s)
			if material is BaseMaterial3D and (material as BaseMaterial3D).albedo_color.b > (material as BaseMaterial3D).albedo_color.r + 0.1:
				return true
			if material is ShaderMaterial:
				for uniform: Dictionary in (material as ShaderMaterial).shader.get_shader_uniform_list():
					var value: Variant = (material as ShaderMaterial).get_shader_parameter(uniform["name"])
					if value is Color and (value as Color).b > (value as Color).r + 0.1:
						return true
					if value is Vector3 and (value as Vector3).z > (value as Vector3).x + 0.1:
						return true
	return false
