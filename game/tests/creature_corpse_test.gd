extends SceneTree

# A creature killed in the open world lies dead (bug reports 160 and 161:
# Cu Pa corpses stood on mid-stride or in their idle, a loot beam on them).
# A bantha's export's "die" has it down, so that's played once and held. The
# Cu Pa's "die" is a stagger on its feet: it plays that and rolls onto its
# side, its middle staying over where it fell. Alive again, both stand. Run:
#   godot --headless --path game --script res://tests/creature_corpse_test.gd

const GameSession = preload("res://scenes/game_session.gd")
const PEOPLE := "res://imported_assets/terrain/tatooine_city/people/"

var _failures := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failures += 1


func _state(alive: bool) -> Dictionary:
	return {"actor_kind": 2, "look": 1, "alive": alive, "life": "alive" if alive else "dead",
			"position": Vector3(0, 5, 0), "yaw": 0.0, "velocity": Vector3.ZERO, "pose": 0,
			"name": "Cu Pa", "health": 100.0 if alive else 0.0, "max_health": 100.0}


func _load(name: String) -> Node3D:
	var document := GLTFDocument.new()
	var gltf := GLTFState.new()
	if document.append_from_file(PEOPLE + name + ".gltf", gltf) != OK:
		return null
	return document.generate_scene(gltf) as Node3D


# Its drawn body in its own space, as _update_person measures it.
func _body(model: Node3D) -> AABB:
	var body := AABB()
	var first := true
	for mesh: Node in model.find_children("*", "MeshInstance3D", true, false):
		var mi := mesh as MeshInstance3D
		var box := (model.global_transform.affine_inverse() * mi.global_transform) * mi.get_aabb()
		body = box if first else body.merge(box)
		first = false
	return body


func _creature(session: Node, id: int, name: String, rolls: bool) -> void:
	var model := _load(name)
	if model == null:
		_check(false, "%s exported at %s" % [name, PEOPLE])
		return
	root.add_child(model)
	var player := model.find_child("AnimationPlayer", true, false) as AnimationPlayer
	_check(player != null and player.has_animation("die"), "%s's export has a die clip" % name)
	session._remotes[id] = {"model": model, "person": true, "actor_kind": 2, "player": player, "tag": null,
			"body": _body(model)}
	session._update_person(id, _state(true))
	_check(player.assigned_animation == "idle", "%s alive stands idle (%s)" % [name, player.assigned_animation])
	var stood := model.global_transform * _body(model).get_center()
	_check(GameSession._clip_lies(model, player, "die") != rolls,
			"%s's die %s" % [name, "leaves it standing" if rolls else "has it down"])
	for i in 90:  # (a second and a half of frames)
		session._update_person(id, _state(false))
		player.advance(session._delta)
	_check(player.assigned_animation == "die" and not player.is_playing(),
			"%s killed plays its die once and holds it (playing: %s)" % [name, player.is_playing()])
	if rolls:
		_check(absf(absf(model.rotation.z) - PI * 0.5) < 0.01, "%s rolled onto its side (%.2f)" % [name, model.rotation.z])
		_check(model.position.y > 5.0, "%s lifted off the ground as it lies (%.2f)" % [name, model.position.y])
		var middle := model.global_transform * _body(model).get_center()
		var off := Vector2(middle.x - stood.x, middle.z - stood.z).length()
		_check(off < 0.05, "%s's middle over where it fell (%.2f m off)" % [name, off])
	else:
		_check(model.rotation.z == 0.0, "%s's own fall is left alone, not rolled" % name)
	session._update_person(id, _state(true))
	_check(player.assigned_animation == "idle" and model.rotation.z == 0.0 and model.position.y == 5.0,
			"%s back alive (respawned) stands again" % name)
	model.free()


func _process(_delta: float) -> bool:
	var session := GameSession.new()  # (kept out of the tree: its own start isn't wanted here)
	session._delta = 1.0 / 60.0
	_creature(session, 7, "bantha", false)
	_creature(session, 8, "cu_pa", true)
	session.free()
	print("creature_corpse_test: %s" % ("FAILED (%d)" % _failures if _failures > 0 else "passed"))
	quit(1 if _failures > 0 else 0)
	return true
