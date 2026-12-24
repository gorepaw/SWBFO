extends SceneTree

# A starfighter's takeoff clip, as Battlefront II plays it (bug report 262:
# an ARC-170 flew with its wings shut; nothing played the clip, so every
# flyer was drawn in its landed pose). Its AnimationName bank's "takeoff"
# (exported by its hash, 2e85b141, before bf2tool knew the name) runs from
# its landed pose to its flying one: flying, the ARC-170's S-foils are open
# and the X-wing's gear is up, cruising or boosting alike (Battlefront has
# no clip or key for boosting); landed, they're back in the clip's first
# frame, played back smoothly rather than snapped; taking off it plays on
# again; coming down to land (slower than it ever flies) it folds, a dive
# doesn't. A flyer without the clip (the TIE fighter) is drawn as before.
# Needs the imported assets (bf2tool export-vehicle). Run:
#   godot --headless --path game --script res://tests/flyer_takeoff_test.gd

const Vehicles = preload("res://rendering/vehicles.gd")

const SHIPS := ["rep_fly_arc170fighter_sc", "all_fly_xwing_sc", "imp_fly_tiefighter_sc"]
# A bone each clip moves, to watch: the ARC-170's upper right S-foil, the
# X-wing's front landing gear.
const WATCHED := {"rep_fly_arc170fighter_sc": "bone_rwing_top", "all_fly_xwing_sc": "xwing_f_gear1"}
const STEP := 0.05  # s a frame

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
	for name: String in SHIPS:
		var client: Object = ClassDB.instantiate("SwbfoClient")
		client.set_world_vehicles(ProjectSettings.globalize_path("res://imported_assets/vehicles/" + name))
		var found: Array = client.get_vehicle_classes()
		_check(found.size() == 1, "%s loads" % name)
		out.append(found[0] if not found.is_empty() else {})
	return out


func _vehicle(index: int, grounded: bool, velocity: Vector3) -> Dictionary:
	return {"id": 100 + index, "vehicle": index, "position": Vector3(index * 40.0, 50.0, 0.0), "velocity": velocity,
			"yaw": 0.0, "pitch": 0.0, "bank": 0.0, "health": 100.0, "max_health": 100.0, "driver": 0, "team": 1,
			"alive": true, "gunners": [], "towing": 0, "grounded": grounded}


# The watched bone's rotation track in `anim`: [skeleton, bone, track], or [].
func _watched(node: Node3D, anim: Animation, bone_name: String) -> Array:
	var skeletons := node.find_children("*", "Skeleton3D", true, false)
	if skeletons.is_empty():
		return []
	var skeleton: Skeleton3D = skeletons[0]
	var bone := skeleton.find_bone(bone_name)
	for t in anim.get_track_count():
		var path := anim.track_get_path(t)
		if anim.track_get_type(t) == Animation.TYPE_ROTATION_3D and path.get_subname_count() > 0 \
				and str(path.get_subname(0)) == bone_name:
			return [skeleton, bone, t]
	return []


# How far (rad) the watched bone is drawn from the clip's pose at `time`.
func _off(watched: Array, anim: Animation, time: float) -> float:
	var skeleton: Skeleton3D = watched[0]
	var drawn := skeleton.get_bone_pose_rotation(int(watched[1]))
	return drawn.angle_to(anim.rotation_track_interpolate(int(watched[2]), time))


# When in the clip the watched bone is furthest from both its ends' poses.
func _midway(watched: Array, anim: Animation) -> float:
	var track := int(watched[2])
	var first := anim.rotation_track_interpolate(track, 0.0)
	var last := anim.rotation_track_interpolate(track, anim.length)
	var best := anim.length * 0.5
	var most := -1.0
	for i in range(1, 40):
		var time := anim.length * i / 40.0
		var q := anim.rotation_track_interpolate(track, time)
		var apart := minf(q.angle_to(first), q.angle_to(last))
		if apart > most:
			most = apart
			best = time
	return best


# `seconds` of frames, STEP each (the last shorter).
func _frames(vehicles: RefCounted, list: Array, seconds: float) -> void:
	var left := seconds
	while left > 1e-6:
		var step := minf(STEP, left)
		vehicles.update(list, {}, step)
		left -= step


func _run() -> void:
	var world := Node3D.new()
	root.add_child(world)
	var classes := _classes()
	if classes.size() != SHIPS.size() or classes.has({}):
		printerr("FAIL: the ships didn't load (imported assets?)")
		quit(1)
		return
	var vehicles := Vehicles.new()
	vehicles.setup(world, classes)
	for index in 2:
		var name: String = SHIPS[index]
		var c: Dictionary = classes[index]
		var cruise := float(c.get("top_speed", 95.0))
		var boost := float(c.get("boost_speed", 150.0))
		var flying := _vehicle(index, false, Vector3(0, 0, -cruise))
		vehicles.update([flying], {}, STEP)
		var node: Node3D = vehicles.node_of(100 + index)
		_check(node != null, "%s drawn" % name)
		if node == null:
			continue
		var players := node.find_children("*", "AnimationPlayer", true, false)
		var player: AnimationPlayer = players[0] if not players.is_empty() else null
		var clip := Vehicles.takeoff_clip(player)
		_check(clip != "", "%s has its takeoff clip" % name)
		if clip == "":
			continue
		var anim := player.get_animation(clip)
		var length := anim.length
		var watched := _watched(node, anim, WATCHED[name])
		_check(not watched.is_empty(), "%s's %s is moved by its clip" % [name, WATCHED[name]])
		if watched.is_empty():
			continue
		_check(_off(watched, anim, 0.0) > 0.1, "%s: the clip's first and last frames differ" % name)
		# First seen flying: its flying pose at once.
		_check(_off(watched, anim, length) < 0.01, "%s cruising: its flying pose (open, gear up) (%.3f rad off)"
				% [name, _off(watched, anim, length)])
		flying["velocity"] = Vector3(0, 0, -boost)
		_frames(vehicles, [flying], 1.0)
		_check(_off(watched, anim, length) < 0.01, "%s boosting: still its flying pose" % name)
		# Landed: back to its first frame, played back, not snapped.
		var landed := _vehicle(index, true, Vector3.ZERO)
		var mid := _midway(watched, anim)
		_frames(vehicles, [landed], length - mid)
		var midway := _off(watched, anim, mid)
		_check(midway < 0.02 and _off(watched, anim, 0.0) > 0.02 and _off(watched, anim, length) > 0.02,
				"%s landing: part way back, played at the clip's speed (%.3f rad off its pose at %.2f s)"
				% [name, midway, mid])
		_frames(vehicles, [landed], mid + 0.2)
		_check(_off(watched, anim, 0.0) < 0.01, "%s landed: its landed pose (wings shut, gear down)" % name)
		# Taking off: straight up, the clip plays on to its flying pose.
		var lifting := _vehicle(index, false, Vector3(0, 4.0, 0))
		_frames(vehicles, [lifting], length + 0.2)
		_check(_off(watched, anim, length) < 0.01, "%s taken off: its flying pose again" % name)
		# Coming down to land, slower than it flies: it folds; diving: it doesn't.
		var least := float(c.get("min_speed", 0.0))
		_check(least > 0.0, "%s has a MinSpeed" % name)
		_check(Vehicles.landed_pose(c, _vehicle(index, false, Vector3(0, -10.0, -least * 0.3))),
				"%s setting down: its landed pose" % name)
		_check(not Vehicles.landed_pose(c, _vehicle(index, false, Vector3(0, -cruise, -2.0))),
				"%s diving: its flying pose" % name)
		_check(not Vehicles.landed_pose(c, _vehicle(index, false, Vector3(0, 0, -boost))),
				"%s boosting: its flying pose" % name)
		var setting_down := _vehicle(index, false, Vector3(0, -10.0, -least * 0.3))
		_frames(vehicles, [setting_down], length + 0.2)
		_check(_off(watched, anim, 0.0) < 0.01, "%s setting down: folded" % name)
		vehicles.clear()
	# A flyer without the clip: drawn, flown and landed as before, nothing posed.
	var tie := _vehicle(2, false, Vector3(0, 0, -100.0))
	vehicles.update([tie], {}, STEP)
	var tie_node: Node3D = vehicles.node_of(102)
	_check(tie_node != null, "the TIE fighter drawn")
	if tie_node != null:
		var players := tie_node.find_children("*", "AnimationPlayer", true, false)
		_check(Vehicles.takeoff_clip(players[0] if not players.is_empty() else null) == "",
				"the TIE fighter has no takeoff clip")
	_frames(vehicles, [tie], 0.5)
	_frames(vehicles, [_vehicle(2, true, Vector3.ZERO)], 0.5)
	_check(vehicles.node_of(102) != null, "the TIE fighter still drawn, landed")
	vehicles.clear()
	world.queue_free()
	if _failures == 0:
		print("flyer takeoff: all checks passed")
	quit(1 if _failures > 0 else 0)
