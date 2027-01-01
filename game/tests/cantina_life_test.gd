# A cantina's scenery (cantinas/cantina.ini, rendering/cantina_life.gd): the
# layout's people all have looks that are exported, no more than the cap; it
# hangs in Mos Eisley's cantina and no other; it's built near, drawn only from
# in one of the rooms, its people lit by their rooms, and freed once far;
# sitters are at chair height; a player performing is turned to and applauded
# by those standing, never those sitting, and the watcher joins a dancer;
# drinkers hold a glass and sip; the band holds its instruments and plays only
# while the cantina's music is on and no player's playing; the barman moves.
extends SceneTree

const CantinaLife = preload("res://rendering/cantina_life.gd")
const SwgBuilding = preload("res://rendering/swg_building.gd")
const CITY := "res://imported_assets/terrain/tatooine_city"
# (As game_session.gd gives add_objects the world: its folder, the models named
# from it.)
const WORLD := "imported_assets/terrain"
const AT := Vector3(-3432.3462, 5.0, -4818.1304)

var _building: Node3D
var _life: Node3D
var _camera: Camera3D
var _stage := 0
var _frames := 0
var _failed := false
var _music: Node                     # stands in for audio/music_player.gd


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failed = true
		print("FAIL ", what)


func _initialize() -> void:
	var spots := CantinaLife.read_spots()
	var people := 0
	for spot in spots:
		var look: String = spot["look"]
		if look == "":
			continue
		people += 1
		_check(FileAccess.file_exists(CITY + "/people/" + look + ".gltf"), "no person exported for " + look)
	_check(people >= 14 and people <= CantinaLife.CAP, "people: %d" % people)
	_building = SwgBuilding.load_lit(ProjectSettings.globalize_path(CITY + "/thm_tato_cantina.gltf"))
	# (The town's object: its basis as the export gives it.)
	_building.transform = Transform3D(Basis(Vector3(0.7870544, 0, 0.6168836), Vector3(0, 1, 0),
			Vector3(-0.6168836, 0, 0.7870544)), AT)
	root.add_child(_building)
	CantinaLife.hang(_building, "tatooine_city/thm_tato_cantina.gltf", WORLD)
	_check(_building.get_node_or_null("cantina_life") != null, "not hung from the world's folder")
	_building.get_node("cantina_life").free()
	CantinaLife.hang(_building, "naboo_city/thm_tato_cantina.gltf", WORLD)
	_check(_building.get_node_or_null("cantina_life") == null, "hung on another planet")
	var away := _building.position
	_building.position = away + Vector3(400, 0, 0)
	CantinaLife.hang(_building, "tatooine_city/thm_tato_cantina.gltf", WORLD)
	_check(_building.get_node_or_null("cantina_life") == null, "hung in another town's cantina")
	_building.position = away
	CantinaLife.hang(_building, "tatooine_city/thm_tato_cantina.gltf", WORLD)
	_life = _building.get_node_or_null("cantina_life")
	_check(_life != null, "not hung in Mos Eisley's")
	var script := GDScript.new()
	script.source_code = """extends Node
var paused := false
var duck := 0.0
var context := {"kind": "cantina"}
var track := {"tags": ["cantina"]}
func get_context() -> Dictionary: return context
func current() -> Dictionary: return track
"""
	script.reload()
	_music = script.new()
	_music.name = "SwbfoMusic"
	root.add_child(_music)
	_camera = Camera3D.new()
	root.add_child(_camera)
	_camera.make_current()


func _look(local: Vector3, at: Vector3) -> void:
	_camera.look_at_from_position(_building.global_transform * local, _building.global_transform * at)


func _sitting() -> Array:
	return _life.spots.filter(func(s: Dictionary) -> bool: return s["role"] == "sit" and s.has("player"))


func _standing() -> Array:
	return _life.spots.filter(func(s: Dictionary) -> bool: return s["role"] == "stand" and s.has("player"))


func _role(role: String) -> Array:
	return _life.spots.filter(func(s: Dictionary) -> bool: return s["role"] == role and s.has("player"))


func _clip(spot: Dictionary) -> String:
	return str((spot["player"] as AnimationPlayer).current_animation)


func _process(_delta: float) -> bool:
	_frames += 1
	if _life == null or _failed or _frames > 20000:
		_check(_frames <= 20000, "stuck at stage %d" % _stage)
		quit(1)
		return true
	match _stage:
		0:
			_look(Vector3(-120, 3, 0), Vector3.ZERO)  # far off
			_life.step(0.5)
			_check(not _life.is_built() and _life._task < 0, "built from far off")
			_stage = 1
		1:
			_look(Vector3(-42, 1.0, 0), Vector3(-30, 0, 0))  # outside its rooms' reach, near
			_life.step(0.5)
			if _life.is_built():
				_stage = 2
		2:
			_look(Vector3(-60, 10, 0), Vector3.ZERO)  # out in the street
			_life.step(0.5)
			_check(not _life._holder.visible, "drawn from outside")
			_check(CantinaLife.lit(self).is_empty(), "lit while not drawn")
			_look(Vector3(-20, 1.2, 0), Vector3(0, 0, 0))
			_life.step(0.5)
			_check(_life._holder.visible, "not drawn from inside")
			_look(Vector3(7.5, 0.9, -3.9), Vector3(7.5, -0.5, -10))  # over the bar: no floor under it
			_life.step(0.5)
			_check(_life._holder.visible, "gone over the bar")
			var built: Array = _life.spots.filter(func(s: Dictionary) -> bool: return s.has("body"))
			_check(built.size() >= 14 and built.size() <= CantinaLife.CAP, "built %d" % built.size())
			_check(not CantinaLife.lit(self).is_empty() and CantinaLife.lit(self).size() <= 10, "rooms lit")
			_check(built.size() == CantinaLife.CAP, "not all %d built" % CantinaLife.CAP)
			_check(_sitting().size() >= 6, "sitting %d" % _sitting().size())
			var drinkers: Array = built.filter(func(s: Dictionary) -> bool: return s["drink"])
			_check(drinkers.size() >= 4, "drinkers %d" % drinkers.size())
			for spot: Dictionary in drinkers:
				_check(spot.get("glass") != null and spot.has("sip"), "no glass or sip " + spot["id"])
				_check(_clip(spot) == spot["base"] or _clip(spot) == spot.get("sip", "?"), "not holding it " + spot["id"])
				_check(str(spot["base"]) in ["seated_hold", "all_b_idl_drink"], "not a drinker's pose " + spot["id"])
			_check(_role("band").size() >= 4, "band %d" % _role("band").size())
			for spot: Dictionary in _role("band"):
				_check(spot.get("held") != null, "no instrument " + spot["id"])
				_check((spot["player"] as AnimationPlayer).has_animation(spot["play"]), "no loop " + spot["id"])
			_check(_role("barman").size() == 1, "no barman")
			for spot: Dictionary in _sitting():
				var hips: float = (spot["body"] as Node3D).global_position.y \
						+ CantinaLife._hips_height(spot["player"], "sit")
				_check(absf(hips - (AT.y - 0.9 + CantinaLife.SEAT_HIPS)) < 0.02, "hips off the seat " + spot["id"])
				_check(_clip(spot) == spot["base"] or _clip(spot) == spot.get("sip", "?"), "not sitting " + spot["id"])
			for spot: Dictionary in _life.spots:
				if spot["role"] == "dance":
					_check(str((spot["player"] as AnimationPlayer).current_animation).begins_with("all_b_dnc_"),
							"not dancing " + spot["id"])
				if spot["role"] == "stand" and not spot["drink"]:
					_check((spot["player"] as AnimationPlayer).has_animation("all_b_emt_applause_polite"),
							"no applause for " + spot["id"])
			# Talk: someone of a group gestures.
			_life.step(0.5)
			var talking: Array = _standing().filter(func(s: Dictionary) -> bool:
				return str((s["player"] as AnimationPlayer).current_animation).begins_with("all_b_emt_"))
			_check(talking.size() >= 2, "no one talks or argues")
			for spot: Dictionary in _role("band"):
				_check(_clip(spot) == spot["play"], "the band's not playing " + spot["id"])
			var sipped := {}
			var moved := false
			for i in 20:
				_life.step(1.0)
				for spot: Dictionary in drinkers:
					if _clip(spot) == spot["sip"]:
						sipped[spot["id"]] = true
				moved = moved or _clip(_role("barman")[0]).begins_with("all_b_emt_")
			_check(sipped.size() == drinkers.size(), "only %d sip" % sipped.size())
			_check(moved, "the barman never moves")
			_music.context = {"kind": "town"}
			_life.step(0.5)
			_check(_clip(_role("band")[0]) == "idle", "plays without the cantina's music")
			_music.context = {"kind": "cantina"}
			CantinaLife.performing = [{"at": _building.global_transform * Vector3(7.0, -0.9, -9.0), "style": "music"}]
			_life.step(0.5)
			_check(_clip(_role("band")[0]) == "idle", "plays over a player")
			CantinaLife.performing = [{"at": _building.global_transform * Vector3(7.0, -0.9, -9.0), "style": "dance"}]
			for i in 8:
				_life.step(2.0)
			var watch: Dictionary = _life.spots.filter(func(s: Dictionary) -> bool: return s["role"] == "watch")[0]
			_check(str(watch["rest"]).begins_with("all_b_dnc_"), "the watcher didn't join")
			var applauding: Array = _standing().filter(func(s: Dictionary) -> bool: return s.has("clap"))
			_check(applauding.size() >= 2, "only %d applaud" % applauding.size())
			for spot: Dictionary in _sitting():
				_check(_clip(spot) == spot["base"] or _clip(spot) == spot.get("sip", ""), "stood up " + spot["id"])
			CantinaLife.performing = []
			_life.step(0.5)
			_check(str(watch["rest"]) == "idle", "the watcher dances on")
			_check(_standing().filter(func(s: Dictionary) -> bool: return s.has("clap")).is_empty(), "still applauding")
			_stage = 3
		3:
			_look(Vector3(-120, 3, 0), Vector3.ZERO)
			_life.step(0.5)
			_check(not _life.is_built() and _life.spots.is_empty(), "not freed far off")
			if not _failed:
				print("cantina_life_test: all passed")
			quit(1 if _failed else 0)
			return true
	return false
