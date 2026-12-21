extends SceneTree

# A creature killed in the open world lies dead (bug reports 160 and 161:
# Cu Pa corpses stood on mid-stride or in their idle, a loot beam on them).
# A bantha's export's "die" has it down, so that's played once and held. The
# Cu Pa's "die" is a stagger on its feet: it plays that and rolls onto its
# side. Either way its drawn body (skinned from its skeleton's pose once the
# fall's done) lies with its middle over its corpse's spot and its low on the
# ground (bug report 185's follow-up: the bantha's die left it 39 cm in the
# ground and its middle 1.5 m to one side, the Cu Pa's middle 0.4 m off).
# Alive again, both stand. Run:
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


# Its drawn body, world space, as skinned from its skeleton's pose now: boxed
# from the 1st to the 99th percentile of its skin's points each way, as
# game_session's _clip_end_box measures it.
static func _drawn_box(model: Node3D) -> AABB:
	var skeleton := model.find_child("Skeleton3D", true, false) as Skeleton3D
	var xs := PackedFloat32Array()
	var ys := PackedFloat32Array()
	var zs := PackedFloat32Array()
	for node: Node in model.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		var skin := mi.skin
		if skin == null or mi.mesh == null or skeleton == null:
			continue
		var binds: Array[Transform3D] = []
		for b in skin.get_bind_count():
			var bone := skin.get_bind_bone(b)
			if bone < 0:
				bone = skeleton.find_bone(skin.get_bind_name(b))
			binds.append(mi.global_transform * (skeleton.get_bone_global_pose(bone) if bone >= 0 else Transform3D())
					* skin.get_bind_pose(b))
		for s in mi.mesh.get_surface_count():
			var arrays := mi.mesh.surface_get_arrays(s)
			if arrays[Mesh.ARRAY_BONES] == null or arrays[Mesh.ARRAY_WEIGHTS] == null:
				continue
			var points: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var joints: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
			var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
			if points.is_empty():
				continue
			var per := joints.size() / points.size()
			for v in points.size():
				var at := Vector3.ZERO
				for k in per:
					var w := weights[v * per + k]
					if w > 0.0:
						at += (binds[joints[v * per + k]] * points[v]) * w
				xs.append(at.x)
				ys.append(at.y)
				zs.append(at.z)
	if xs.size() < 8:
		return AABB()
	xs.sort()
	ys.sort()
	zs.sort()
	var low := xs.size() / 100
	var high := xs.size() - 1 - low
	return AABB(Vector3(xs[low], ys[low], zs[low]), Vector3(xs[high] - xs[low], ys[high] - ys[low], zs[high] - zs[low]))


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
	else:
		_check(model.rotation.z == 0.0, "%s's own fall is left alone, not rolled" % name)
	# (Its corpse is at (0, 5, 0), the ground there at 5 with no client.)
	var drawn := _drawn_box(model)
	var low := drawn.position.y - 5.0
	_check(drawn.size != Vector3.ZERO and absf(low) < 0.06,
			"%s's body lies on the ground, not in it or over it (its low %.3f m)" % [name, low])
	var middle := drawn.get_center()
	var off := Vector2(middle.x, middle.z).length()
	_check(drawn.size != Vector3.ZERO and off < 0.10,
			"%s's body's middle is over its corpse's spot, its loot beam's (%.2f m off)" % [name, off])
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
