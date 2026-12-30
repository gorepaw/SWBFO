extends SceneTree

# A walker's aimers and barrels stay on it as modelled while it stands, walks
# and turns (admin report 368, an AT-AT on Geonosis: "that walkers head is
# messed up"). Battlefront II poses them by aim, never by the walkers' clips,
# and those clips hold some of them in a frame of their own: played as they
# are, the AT-AT's idle and walk turned its head half a turn on its side
# (its guns left hanging ahead), an AT-ST turning on the spot did the same to
# its ear and chin guns, and the AT-TE's cannon sat 3.9 m ahead of its mount.
# Vehicles.hold_aimers takes those tracks out: here no clip of these walkers
# moves a bone named aimer* or barrel* (or one under it), and posed by its
# clips each such bone sits where it rests on what carries it. Needs the
# imported assets (bf2tool export-vehicle). Run:
#   godot --headless --path game --script res://tests/walker_aimer_test.gd

const Vehicles = preload("res://rendering/vehicles.gd")

const WALKERS := ["imp_walk_atat", "imp_walk_atst", "rep_walk_atte"]

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	_run()
	return true


func _classes() -> Array:
	var out: Array = []
	for name: String in WALKERS:
		var client: Object = ClassDB.instantiate("SwbfoClient")
		client.set_world_vehicles(ProjectSettings.globalize_path("res://imported_assets/vehicles/" + name))
		var found: Array = client.get_vehicle_classes()
		_check(found.size() == 1, "%s loads" % name)
		out.append(found[0] if not found.is_empty() else {})
	return out


# Whether `bone` is an aimer or barrel, or hangs from one.
func _aimed(skeleton: Skeleton3D, bone: int) -> bool:
	while bone >= 0:
		var bone_name := skeleton.get_bone_name(bone).to_lower()
		if bone_name.begins_with("aimer") or bone_name.begins_with("barrel"):
			return true
		bone = skeleton.get_bone_parent(bone)
	return false


func _run() -> void:
	var world := Node3D.new()
	root.add_child(world)
	var classes := _classes()
	if classes.has({}):
		printerr("FAIL: the walkers didn't load (imported assets?)")
		quit(1)
		return
	var vehicles := Vehicles.new()
	vehicles.setup(world, classes)
	var checked := 0
	for index in WALKERS.size():
		var name: String = WALKERS[index]
		vehicles.update([{"id": 100 + index, "vehicle": index, "position": Vector3(index * 40.0, 0.0, 0.0),
				"velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0, "bank": 0.0, "health": 100.0,
				"max_health": 100.0, "driver": 0, "team": 1, "alive": true, "gunners": [], "towing": 0}], {}, 0.05)
		var node: Node3D = vehicles.node_of(100 + index)
		_check(node != null, "%s drawn" % name)
		if node == null:
			continue
		var skeletons := node.find_children("*", "Skeleton3D", true, false)
		var players := node.find_children("*", "AnimationPlayer", true, false)
		_check(not skeletons.is_empty() and not players.is_empty(), "%s has a skeleton and clips" % name)
		if skeletons.is_empty() or players.is_empty():
			continue
		var skeleton: Skeleton3D = skeletons[0]
		var player: AnimationPlayer = players[0]
		var aimed: Array[int] = []
		for bone in skeleton.get_bone_count():
			if _aimed(skeleton, bone):
				aimed.append(bone)
		_check(not aimed.is_empty(), "%s has aimers" % name)
		for clip: String in player.get_animation_list():
			var anim := player.get_animation(clip)
			for t in anim.get_track_count():
				var path := anim.track_get_path(t)
				if path.get_subname_count() > 0:
					var bone := skeleton.find_bone(str(path.get_subname(0)))
					_check(not aimed.has(bone), "%s's %s doesn't move %s" % [name, clip, str(path.get_subname(0))])
			if clip.begins_with("death"):
				continue
			# Posed by the clip part way through: each aimer where it rests
			# on its parent.
			player.play(clip)
			player.seek(anim.length * 0.5, true)
			for bone in aimed:
				var parent := skeleton.get_bone_parent(bone)
				var pose := skeleton.get_bone_global_pose(bone)
				var rest := skeleton.get_bone_global_rest(bone)
				if parent >= 0:
					pose = skeleton.get_bone_global_pose(parent).affine_inverse() * pose
					rest = skeleton.get_bone_global_rest(parent).affine_inverse() * rest
				var turned := pose.basis.get_rotation_quaternion().angle_to(rest.basis.get_rotation_quaternion())
				var moved := pose.origin.distance_to(rest.origin)
				_check(turned < 0.01 and moved < 0.01, "%s's %s: %s rests on its parent (%.3f rad, %.3f m off)"
						% [name, clip, skeleton.get_bone_name(bone), turned, moved])
				checked += 1
		if name == "imp_walk_atat":
			# Its head faces ahead, the way the walker does, not off its side.
			player.play("idle")
			player.seek(0.0, true)
			var head := skeleton.find_bone("aimer_head")
			_check(head >= 0, "the AT-AT has its head (aimer_head)")
			if head >= 0:
				var ahead := (skeleton.get_bone_global_pose(head).basis * Vector3(0, 0, 1)).normalized()
				_check(ahead.z > 0.99, "the AT-AT's head faces ahead standing (%s)" % str(ahead))
	print("walker_aimer_test: %d aimer poses checked" % checked)
	print("walker_aimer_test: ", "FAIL (%d)" % _failures if _failures > 0 else "OK")
	quit(1 if _failures > 0 else 0)
