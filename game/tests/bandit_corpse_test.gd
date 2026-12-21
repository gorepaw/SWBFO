extends SceneTree

# A bandit killed in the open world lies dead (bug report 108: Valarian
# thugs' corpses stood on in their idle, waiting to be looted). Galaxies'
# people exports carry no Battlefront rig, so a bandit is drawn as a
# townsperson is (game_session's _update_person), which played "dead" only
# for a quest's body. Its death pose plays once and is held, not begun again
# when it's played out; alive again, it stands. Run:
#   godot --headless --path game --script res://tests/bandit_corpse_test.gd

const GameSession = preload("res://scenes/game_session.gd")
const THUG := "res://imported_assets/terrain/tatooine_city/people/dressed_tatooine_valarian_thug.gltf"

var _failures := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failures += 1


func _state(alive: bool) -> Dictionary:
	return {"actor_kind": 3, "look": 1, "alive": alive, "life": "alive" if alive else "dead",
			"position": Vector3(0, 5, 0), "yaw": 0.0, "velocity": Vector3.ZERO, "pose": 0,
			"name": "Valarian Thug", "health": 200.0 if alive else 0.0, "max_health": 200.0}


func _process(_delta: float) -> bool:
	var document := GLTFDocument.new()
	var gltf := GLTFState.new()
	if document.append_from_file(THUG, gltf) != OK:
		printerr("FAIL: no Valarian thug exported at ", THUG)
		quit(1)
		return true
	var model := document.generate_scene(gltf) as Node3D
	var player := model.find_child("AnimationPlayer", true, false) as AnimationPlayer
	_check(player != null and player.has_animation("dead"), "the thug's export has a death pose")
	root.add_child(model)
	var session := GameSession.new()  # (kept out of the tree: its own start isn't wanted here)
	session._delta = 0.016
	session._remotes[7] = {"model": model, "person": true, "actor_kind": 3, "player": player, "tag": null}
	session._update_person(7, _state(true))
	_check(player.assigned_animation == "idle", "alive, it stands idle (%s)" % player.assigned_animation)
	session._update_person(7, _state(false))
	_check(player.assigned_animation == "dead", "killed, it lies dead (%s)" % player.assigned_animation)
	player.advance(player.get_animation("dead").length + 1.0)
	session._update_person(7, _state(false))
	_check(player.assigned_animation == "dead" and not player.is_playing(),
			"its death pose is held once played out, not begun again (playing: %s)" % player.is_playing())
	session._update_person(7, _state(true))
	_check(player.assigned_animation == "idle", "back alive (respawned), it stands again (%s)" % player.assigned_animation)
	# Drawn as a Soldier, it falls Battlefront's way, its hips lower than its
	# own death pose's (bug report 179): its body's lifted by the difference.
	player.play("human_rifle_stand_death_forward")
	var lift := GameSession._death_lift(player)
	_check(lift > 0.05 and lift <= 0.15, "Battlefront's fall is lifted to its own death pose's hips (%.3f m)" % lift)
	session.free()
	model.free()
	print("bandit_corpse_test: %s" % ("FAILED (%d)" % _failures if _failures > 0 else "passed"))
	quit(1 if _failures > 0 else 0)
	return true
