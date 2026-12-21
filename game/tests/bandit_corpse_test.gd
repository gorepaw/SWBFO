extends SceneTree

# A bandit killed in the open world lies dead (bug report 108: Valarian
# thugs' corpses stood on in their idle, waiting to be looted). Galaxies'
# people exports carry no Battlefront rig, so a bandit is drawn as a
# townsperson is (game_session's _update_person), which played "dead" only
# for a quest's body. Its death pose plays once and is held, not begun again
# when it's played out; alive again, it stands.
#
# A bandit whose Galaxies body has Battlefront's rifle clips is drawn by
# Soldier and falls Battlefront's way, forward or backward, and its body lies
# on the ground (bug report 185: corpses floated about 20 cm over the sand;
# bug report 179 before it: they lay in it). The drawn body is skinned from
# its skeleton's final pose (after Soldier's Grounder) once the fall's played
# out: its chest, hips and head lie on the ground as its own Galaxies death
# pose's do, give or take a few cm, and nothing of it is far under. Run:
#   godot --headless --path game --script res://tests/bandit_corpse_test.gd

const GameSession = preload("res://scenes/game_session.gd")
const Soldier = preload("res://rendering/soldier.gd")
const THUG := "res://imported_assets/terrain/tatooine_city/people/dressed_tatooine_valarian_thug.gltf"
const GROUND := 5.0  # (the state's height: with no client, the ground it's laid on)
# The bones whose skin is the trunk's (each vertex counted as the bone it's
# mostly on): what a body lying dead rests on, not a foot or a hand.
const TRUNK := ["root", "spine1", "spine2", "spine3", "neck", "Head"]
const FALL_TIME := 2.2  # s: Battlefront's fall (1.3 s) played out and the body eased onto the ground

var _failures := 0
var _session: Node
var _falls: Array = [["forward", Vector3(0, 0, -3)], ["backward", Vector3(0, 0, 3)]]
var _fall := -1
var _model: Node3D
var _time := 0.0
var _drawn := Vector2(NAN, NAN)  # (lowest, trunk's lowest) as last drawn


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failures += 1


func _state(alive: bool, velocity := Vector3.ZERO) -> Dictionary:
	return {"actor_kind": 3, "look": 1, "alive": alive, "life": "alive" if alive else "dead",
			"position": Vector3(0, GROUND, 0), "yaw": 0.0, "velocity": velocity, "pose": 0,
			"name": "Valarian Thug", "health": 200.0 if alive else 0.0, "max_health": 200.0}


func _load() -> Node3D:
	var document := GLTFDocument.new()
	var gltf := GLTFState.new()
	if document.append_from_file(THUG, gltf) != OK:
		return null
	return document.generate_scene(gltf) as Node3D


# Its drawn body's lowest point and its trunk's lowest (world heights), as
# skinned from its skeleton's pose now.
static func _drawn_low(model: Node3D) -> Vector2:
	var skeleton := model.find_child("Skeleton3D", true, false) as Skeleton3D
	var low := INF
	var trunk := INF
	for node: Node in model.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		var skin := mi.skin
		if skin == null or mi.mesh == null or skeleton == null:
			continue
		var names: Array[String] = []
		var binds: Array[Transform3D] = []
		for b in skin.get_bind_count():
			var bone := skin.get_bind_bone(b)
			if bone < 0:
				bone = skeleton.find_bone(skin.get_bind_name(b))
			names.append(skeleton.get_bone_name(bone) if bone >= 0 else "")
			binds.append(skeleton.global_transform * (skeleton.get_bone_global_pose(bone) if bone >= 0 else Transform3D())
					* skin.get_bind_pose(b))
		for s in mi.mesh.get_surface_count():
			var arrays := mi.mesh.surface_get_arrays(s)
			var points: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var joints: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
			var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
			if points.is_empty() or joints.is_empty():
				continue
			var per := joints.size() / points.size()
			for v in points.size():
				var at := Vector3.ZERO
				var top := -1.0
				var main := 0
				for k in per:
					var w := weights[v * per + k]
					if w <= 0.0:
						continue
					var j := joints[v * per + k]
					at += (binds[j] * points[v]) * w
					if w > top:
						top = w
						main = j
				low = minf(low, at.y)
				if names[main] in TRUNK:
					trunk = minf(trunk, at.y)
	return Vector2(low, trunk)


# Its skeleton's final pose each frame (after the Grounder), skinned once
# the fall's played out.
func _on_drawn() -> void:
	if _model != null and _time >= FALL_TIME:
		_drawn = _drawn_low(_model)


func _process(delta: float) -> bool:
	if _fall < 0:
		if not _galaxies_body() or not _has_battlefront_clips():
			return _finish()
		_fall = 0
		_begin_fall()
		return false
	# A Battlefront fall under way: it's posed and laid each frame, as
	# _update_person does, and the engine plays its clip and runs its
	# skeleton's modifiers (the Grounder) after this.
	_session._delta = delta
	_session._update_person(10 + _fall, _state(false, _falls[_fall][1]))
	_time += delta
	# (Measured as drawn once the fall's played out: _on_drawn, after this.)
	if _time < FALL_TIME or (is_nan(_drawn.x) and _time < FALL_TIME + 1.0):
		return false
	var way: String = _falls[_fall][0]
	var played := str((_model.find_child("AnimationPlayer", true, false) as AnimationPlayer).assigned_animation)
	_check(played == "human_rifle_stand_death_" + way, "drawn as a Soldier, it falls %s (%s)" % [way, played])
	_check(_model.visible, "its body stays drawn after the fall (%s)" % way)
	var trunk := _drawn.y - GROUND
	var low := _drawn.x - GROUND
	_check(trunk > -0.10 and trunk < 0.06,
			"its chest, hips and head lie on the ground, not floating (%s: lowest %.3f m)" % [way, trunk])
	_check(low > -0.12 and low < 0.02,
			"nothing of it floats or is deep in the ground, its feet included (%s: lowest %.3f m)" % [way, low])
	_model.queue_free()
	_model = null
	_fall += 1
	if _fall >= _falls.size():
		return _finish()
	_begin_fall()
	return false


# A fresh thug drawn by Soldier, as _update_person draws such a bandit, and
# killed: thrown forward or backward, it falls that way (Soldier._die).
func _begin_fall() -> void:
	_model = _load()
	root.add_child(_model)
	var soldier := Soldier.new(_model)
	(_model.find_child("Skeleton3D", true, false) as Skeleton3D).skeleton_updated.connect(_on_drawn)
	_session._remotes[10 + _fall] = {"model": _model, "person": true, "actor_kind": 3, "soldier": soldier, "tag": null}
	_time = 0.0
	_drawn = Vector2(NAN, NAN)


# The thug's export carries Battlefront's rifle clips, so game_session draws
# it with Soldier. They're retargeted onto bandits' looks by swgtool
# export-people (--bf2-lvl); export-city writes the same people without
# them, so a city step re-run without the people step after it leaves the
# bandits on Galaxies' clips (2026-12-21: Tatooine's, Talus's and
# Dathomir's), and the falls below can't be checked.
func _has_battlefront_clips() -> bool:
	var model := _load()
	var player := model.find_child("AnimationPlayer", true, false) as AnimationPlayer
	var clips := ["human_rifle_stand_idle_emote_full", "human_rifle_stand_death_forward", "human_rifle_stand_death_backward"]
	var missing := clips.filter(func(c: String) -> bool: return not player.has_animation(c))
	model.free()
	_check(missing.is_empty(), "the thug's export has Battlefront's rifle clips (missing: %s; re-run the planet's "
			% ", ".join(missing) + "people step after its city step: rebuild_imported_assets.py)")
	return missing.is_empty()


# Drawn as a townsperson (no Soldier): its own death pose, played once and
# held, lying on the ground.
func _galaxies_body() -> bool:
	var model := _load()
	if model == null:
		printerr("FAIL: no Valarian thug exported at ", THUG)
		_failures += 1
		return false
	var player := model.find_child("AnimationPlayer", true, false) as AnimationPlayer
	_check(player != null and player.has_animation("dead"), "the thug's export has a death pose")
	root.add_child(model)
	_session = GameSession.new()  # (kept out of the tree: its own start isn't wanted here)
	_session._delta = 0.016
	_session._remotes[7] = {"model": model, "person": true, "actor_kind": 3, "player": player, "tag": null}
	_session._update_person(7, _state(true))
	_check(player.assigned_animation == "idle", "alive, it stands idle (%s)" % player.assigned_animation)
	_session._update_person(7, _state(false))
	_check(player.assigned_animation == "dead", "killed, it lies dead (%s)" % player.assigned_animation)
	player.advance(player.get_animation("dead").length + 1.0)
	_session._update_person(7, _state(false))
	_check(player.assigned_animation == "dead" and not player.is_playing(),
			"its death pose is held once played out, not begun again (playing: %s)" % player.is_playing())
	var own := _drawn_low(model)
	_check(own.y - GROUND > -0.10 and own.y - GROUND < 0.06,
			"its own death pose lies on the ground (its trunk's lowest %.3f m)" % (own.y - GROUND))
	_session._update_person(7, _state(true))
	_check(player.assigned_animation == "idle", "back alive (respawned), it stands again (%s)" % player.assigned_animation)
	model.free()
	return true


func _finish() -> bool:
	if _session != null:
		_session.free()
	print("bandit_corpse_test: %s" % ("FAILED (%d)" % _failures if _failures > 0 else "passed"))
	quit(1 if _failures > 0 else 0)
	return true
