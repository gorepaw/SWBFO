extends SceneTree

# A starfighter's engines' glow, contrails and smoke are drawn on its
# engines and wingtips (bug report 316: "the particle effect emitting from
# the engines seem like theyre placed too low on many ships"). The X-wing's
# and Y-wing's takeoff clips lift their whole model (dummyroot) by 1.792 m
# and 1.330 m in every frame; since the clip played (bug report 262) the
# drawn ship floated that far above where the server puts it, and its
# glow, placed on Battlefront's hardpoints in the model's resting space,
# hung under its nozzles. And the X-wing's engines and wingtips are on its
# S-foils, which open 15 degrees in flight, and the Belbullab-22's engines
# set down with its body landed: an effect left where its part rests was off
# it. Checked for the X-wing, Y-wing, ARC-170, V-wing and Belbullab-22,
# piloted, landed and flying: each engine's glow (and the X-wing's
# contrails) is as far from the drawn model's surface nearest it as it is
# from the resting model's (the same few vertices, skinned as drawn); the
# X-wing and Y-wing aren't lifted, their lowest point drawn landed where the
# server sets them down (their lowest point at rest); the X-wing's glow is
# held to its S-foils.
# And Galaxies' ships (bug report 322: "the engine particle effects arent
# quite lined up", a parked Z-95): each engine's glow is centred on a
# nozzle of the engine piece drawn (its rear rim's middle, across its
# axis), landed and flying, stock and with its tier 2 engine: the Z-95, the
# Advanced X-wing (its S-foils folding), the Black Sun light fighter and
# the Y-wing Longprobe. Their classes' Thrust lines took the first engine
# their sidecar lists, often not the one drawn.
# Needs the imported assets (bf2tool export-vehicle, swgtool export-ships).
# Run:
#   godot --headless --path game --script res://tests/engine_glow_place_test.gd

const Vehicles = preload("res://rendering/vehicles.gd")

const SHIPS := ["all_fly_xwing_sc", "all_fly_ywing_sc", "rep_fly_arc170fighter_sc", "rep_fly_vwing",
		"cis_fly_greviousfighter"]
# Ships whose clip lifted the whole model: drawn landed on their lowest point.
const ON_GEAR := ["all_fly_xwing_sc", "all_fly_ywing_sc"]
# The bones the X-wing's engines' glow rides (its S-foils), by its Thrust lines' order.
const XWING_ENGINES := ["xwing_bl_hatch3", "xwing_br_hatch3", "xwing_bl_hatch4", "xwing_br_hatch4"]
const NEAREST := 4  # resting vertices each effect is measured from
const HOLD := 0.03  # m: an effect's distance to them may change this much
const STEP := 0.05
# Galaxies ships (game/vehicles), and the engine tiers each is checked with.
const SWG_SHIPS := {"swg_ship_z95": [1, 2], "swg_ship_advanced_xwing": [1], "swg_ship_blacksun_light": [1],
		"swg_ship_ywing_longprobe": [1, 2]}
const NOZZLE_REACH := 0.4  # m across its axis: a nozzle's rim, round its glow
const RIM := 0.05  # m: its rear rim's depth
const CENTRED := 0.05  # m: a glow this near its nozzle's middle, across it

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	_run()
	return true


class StubEffects:
	extends RefCounted

	func attach_trail(pivot: Node3D, _effect_name: String, _on_gpu := false) -> Node3D:
		var trail := Node3D.new()
		trail.name = "Trail"
		pivot.add_child(trail)
		return trail

	func detach_trail(trail: Node3D) -> void:
		trail.queue_free()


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
			"yaw": 0.0, "pitch": 0.0, "bank": 0.0, "health": 100.0, "max_health": 100.0, "driver": 7, "team": 1,
			"alive": true, "gunners": [], "towing": 0, "grounded": grounded}


# The model's skinned mesh, to skin its vertices as drawn and as it rests:
# {skeleton, to_node, verts, binds (per influence: bind index), bones (per
# influence: skeleton bone), weights, per, poses (per bind)}, or {}.
func _skin_of(node: Node3D) -> Dictionary:
	for mi: MeshInstance3D in node.find_children("*", "MeshInstance3D", true, false):
		if mi.mesh == null or mi.skin == null:
			continue
		var skeleton := mi.get_parent() as Skeleton3D
		if not mi.skeleton.is_empty() and mi.get_node_or_null(mi.skeleton) is Skeleton3D:
			skeleton = mi.get_node_or_null(mi.skeleton) as Skeleton3D
		if skeleton == null:
			continue
		var skin := mi.skin
		var bind_bone := PackedInt32Array()
		var poses: Array[Transform3D] = []
		for b in skin.get_bind_count():
			var bone := skin.get_bind_bone(b)
			if bone < 0:
				bone = skeleton.find_bone(String(skin.get_bind_name(b)))
			bind_bone.append(bone)
			poses.append(skin.get_bind_pose(b))
		var verts := PackedVector3Array()
		var binds := PackedInt32Array()
		var bones := PackedInt32Array()
		var weights := PackedFloat32Array()
		var per := 0
		for s in mi.mesh.get_surface_count():
			var arrays := mi.mesh.surface_get_arrays(s)
			var points: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			if arrays[Mesh.ARRAY_BONES] == null or arrays[Mesh.ARRAY_WEIGHTS] == null or points.is_empty():
				continue
			var b_arr: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
			var w_arr: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
			var p := b_arr.size() / points.size()
			if per != 0 and p != per:
				continue
			per = p
			verts.append_array(points)
			for k in b_arr.size():
				binds.append(b_arr[k])
				bones.append(bind_bone[b_arr[k]] if b_arr[k] >= 0 and b_arr[k] < bind_bone.size() else -1)
				weights.append(w_arr[k])
		if verts.is_empty():
			continue
		var out := {"skeleton": skeleton, "to_node": Vehicles.space_of(node, skeleton), "verts": verts, "binds": binds,
				"bones": bones, "weights": weights, "per": per, "poses": poses}
		var rest := PackedVector3Array()
		for i in verts.size():
			rest.append(_vertex(out, i, true))
		out["rest"] = rest
		return out
	return {}


# Vertex `i` of `skin` in its model's space: as drawn now, or (`rest`) as the model rests.
func _vertex(skin: Dictionary, i: int, rest: bool) -> Vector3:
	if rest and skin.has("rest"):
		return (skin["rest"] as PackedVector3Array)[i]
	var skeleton: Skeleton3D = skin["skeleton"]
	var per := int(skin["per"])
	var binds: PackedInt32Array = skin["binds"]
	var bones: PackedInt32Array = skin["bones"]
	var weights: PackedFloat32Array = skin["weights"]
	var poses: Array[Transform3D] = skin["poses"]
	var v: Vector3 = (skin["verts"] as PackedVector3Array)[i]
	var out := Vector3.ZERO
	for k in range(i * per, i * per + per):
		if weights[k] <= 0.0 or bones[k] < 0:
			continue
		var bone_space := skeleton.get_bone_global_rest(bones[k]) if rest else skeleton.get_bone_global_pose(bones[k])
		out += weights[k] * (bone_space * poses[binds[k]] * v)
	return (skin["to_node"] as Transform3D) * out


# The NEAREST resting vertices to `at`: their indices.
func _nearest(skin: Dictionary, at: Vector3) -> PackedInt32Array:
	var rest: PackedVector3Array = skin["rest"]
	var dist := []
	for i in rest.size():
		dist.append([rest[i].distance_squared_to(at), i])
	dist.sort_custom(func(a: Array, b: Array) -> bool: return float(a[0]) < float(b[0]))
	var out := PackedInt32Array()
	for k in mini(NEAREST, dist.size()):
		out.append(int(dist[k][1]))
	return out


# Where `holder` is drawn in `node`'s space, by its parents' poses now (a
# bone attachment's: its bone's pose, not waiting for the skeleton's update).
func _drawn_at(node: Node3D, holder: Node3D) -> Vector3:
	var parent := holder.get_parent()
	if parent is BoneAttachment3D:
		var attachment := parent as BoneAttachment3D
		var skeleton := attachment.get_parent() as Skeleton3D
		var bone := skeleton.find_bone(attachment.bone_name)
		return Vehicles.space_of(node, skeleton) * skeleton.get_bone_global_pose(bone) * holder.transform.origin
	return Vehicles.space_of(node, holder) * Vector3.ZERO


# Each effect in `points` ([what, rest place, holder]) is as far from its
# nearest resting vertices, drawn as they're drawn now, as it is from them
# at rest.
func _held(name: String, when: String, node: Node3D, skin: Dictionary, points: Array) -> void:
	for p: Array in points:
		var at: Vector3 = p[1]
		var holder: Node3D = p[2]
		var drawn := _drawn_at(node, holder)
		var worst := 0.0
		for i in _nearest(skin, at):
			var apart_rest := at.distance_to(_vertex(skin, i, true))
			var apart_now := drawn.distance_to(_vertex(skin, i, false))
			worst = maxf(worst, absf(apart_now - apart_rest))
		_check(worst < HOLD, "%s %s: its %s at %s is on its part as drawn (off by %.3f m)"
				% [name, when, p[0], str(at), worst])


# [what, rest place, holder] for each engine's glow (and contrail) lit on `entry`.
func _effects_of(c: Dictionary, entry: Dictionary) -> Array:
	var running: Dictionary = entry.get("effects", {})
	var out := []
	var thrusts: Array = c.get("thrusts", [])
	for i in thrusts.size():
		var holder: Variant = running.get("thrust%d" % i)
		if holder is Node3D:
			out.append(["engine %d's glow" % i, (thrusts[i] as Dictionary)["at"], holder])
	var contrails: Array = c.get("contrails", [])
	for i in mini(contrails.size(), Vehicles.CONTRAIL_KEYS.size()):
		var trail: Variant = running.get(Vehicles.CONTRAIL_KEYS[i])
		if trail is Node3D and (trail as Node3D).get_parent() is Node3D:
			out.append(["contrail %d" % i, (contrails[i] as Dictionary)["at"], (trail as Node3D).get_parent()])
	return out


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
	vehicles.setup(world, classes, StubEffects.new(), null)
	for index in SHIPS.size():
		var name: String = SHIPS[index]
		var c: Dictionary = classes[index]
		_check(not (c.get("thrusts", []) as Array).is_empty(), "%s has its engines' glow" % name)
		# Landed, piloted (its engines lit), as in a hangar.
		var landed := _vehicle(index, true, Vector3.ZERO)
		vehicles.update([landed], {}, STEP)
		var node: Node3D = vehicles.node_of(100 + index)
		_check(node != null, "%s drawn" % name)
		if node == null:
			continue
		var entry: Dictionary = vehicles.get("_nodes")[100 + index]
		_check(str(entry.get("takeoff_clip", "")) != "", "%s has its takeoff clip" % name)
		var skin := _skin_of(node)
		_check(not skin.is_empty(), "%s has a skinned model" % name)
		if skin.is_empty():
			continue
		var skeleton: Skeleton3D = skin["skeleton"]
		var dummy := skeleton.find_bone("dummyroot")
		if dummy >= 0:
			_check(skeleton.get_bone_pose_position(dummy).is_equal_approx(skeleton.get_bone_rest(dummy).origin),
					"%s: its clip doesn't lift the whole model (dummyroot at %s)"
					% [name, str(skeleton.get_bone_pose_position(dummy))])
		var points := _effects_of(c, entry)
		_check(points.size() == (c.get("thrusts", []) as Array).size(),
				"%s landed: each engine glows (%d)" % [name, points.size()])
		_held(name, "landed", node, skin, points)
		if name in ON_GEAR:
			var low := INF
			for i in (skin["verts"] as PackedVector3Array).size():
				low = minf(low, _vertex(skin, i, false).y)
			var bottom: Vector3 = c.get("bounds_min", Vector3.ZERO)
			_check(absf(low - bottom.y) < 0.05, "%s landed sits on its lowest point, where the server sets it down: "
					% name + "drawn %.3f m, at rest %.3f m (not floating)" % [low, bottom.y])
		if name == "all_fly_xwing_sc":
			for i in mini(points.size(), XWING_ENGINES.size()):
				var parent: Node = (points[i][2] as Node3D).get_parent()
				_check(parent is BoneAttachment3D and (parent as BoneAttachment3D).bone_name == XWING_ENGINES[i],
						"the X-wing's engine %d's glow rides its S-foil %s (%s)"
						% [i, XWING_ENGINES[i], str(parent.name) if parent != null else "none"])
		# Flying: its clip played to its flying pose (S-foils open, gear up).
		var flying := _vehicle(index, false, Vector3(0, 0, -float(c.get("top_speed", 95.0))))
		var player: AnimationPlayer = entry["walk"]["player"]
		var length := player.get_animation(str(entry["takeoff_clip"])).length if player != null else 0.0
		_frames(vehicles, [flying], length + 0.2)
		points = _effects_of(c, entry)
		_check(points.size() > (c.get("thrusts", []) as Array).size(),
				"%s flying: its engines glow and its contrails trail (%d)" % [name, points.size()])
		_held(name, "flying", node, skin, points)
		vehicles.clear()
	_galaxies(world)
	world.queue_free()
	if _failures == 0:
		print("engine glow place: all checks passed")
	quit(1 if _failures > 0 else 0)


# Every vertex of `node`'s meshes drawn now (its pieces shown), in its space.
func _drawn_vertices(node: Node3D) -> PackedVector3Array:
	var out := PackedVector3Array()
	for mi: MeshInstance3D in node.find_children("*", "MeshInstance3D", true, false):
		if mi.mesh == null or not mi.is_visible_in_tree():
			continue
		var to_node := Vehicles.space_of(node, mi)
		for s in mi.mesh.get_surface_count():
			var points: PackedVector3Array = mi.mesh.surface_get_arrays(s)[Mesh.ARRAY_VERTEX]
			for p in points:
				out.append(to_node * p)
	return out


# How far `at` is, across its nozzle's axis (the ship's z), from the middle of
# the rear rim of the drawn nozzle round it; INF with none.
func _off_nozzle(verts: PackedVector3Array, at: Vector3) -> float:
	var lo := Vector3.INF
	var near := PackedVector3Array()
	for p in verts:
		if Vector2(p.x - at.x, p.y - at.y).length() < NOZZLE_REACH and absf(p.z - at.z) < 1.0:
			near.append(p)
			lo.z = minf(lo.z, p.z)
	if near.is_empty():
		return INF
	var low := Vector2.INF
	var high := -Vector2.INF
	for p in near:
		if p.z < lo.z + RIM:
			low = Vector2(minf(low.x, p.x), minf(low.y, p.y))
			high = Vector2(maxf(high.x, p.x), maxf(high.y, p.y))
	return ((low + high) * 0.5).distance_to(Vector2(at.x, at.y))


func _galaxies_glow(name: String, when: String, node: Node3D, entry: Dictionary) -> void:
	var spots: Array = entry.get("swg_exhausts", [])
	_check(not spots.is_empty(), "%s %s: its shown engines' exhausts are found" % [name, when])
	var running: Dictionary = entry.get("effects", {})
	var verts := _drawn_vertices(node)
	var glows := 0
	while running.get("thrust%d" % glows) is Node3D:
		var at := Vehicles.space_of(node, running["thrust%d" % glows] as Node3D).origin
		var off := _off_nozzle(verts, at)
		_check(off < CENTRED, "%s %s: engine %d's glow at %s is centred on its nozzle (off by %.3f m)"
				% [name, when, glows, str(at), off])
		glows += 1
	_check(glows > 0 and glows == spots.size(), "%s %s: a glow at each of its exhausts (%d glows, %d exhausts)"
			% [name, when, glows, spots.size()])


func _galaxies(world: Node3D) -> void:
	var client: Object = ClassDB.instantiate("SwbfoClient")
	client.set_world_vehicles(ProjectSettings.globalize_path("res://vehicles"))
	var classes: Array = client.get_vehicle_classes()
	var vehicles := Vehicles.new()
	vehicles.setup(world, classes, StubEffects.new(), null)
	for name: String in SWG_SHIPS:
		var index := -1
		for k in classes.size():
			if str((classes[k] as Dictionary).get("name", "")) == name:
				index = k
		_check(index >= 0, "%s loads" % name)
		if index < 0:
			continue
		var c: Dictionary = classes[index]
		for tier: int in SWG_SHIPS[name]:
			vehicles.ship_looks = {index: {"engine": tier}}
			var what := "%s (engine tier %d)" % [name, tier]
			var landed := _vehicle(index, true, Vector3.ZERO)
			vehicles.update([landed], {}, STEP)
			var node: Node3D = vehicles.node_of(100 + index)
			_check(node != null, "%s drawn" % what)
			if node == null:
				continue
			var entry: Dictionary = vehicles.get("_nodes")[100 + index]
			_galaxies_glow(what, "landed", node, entry)
			var flying := _vehicle(index, false, Vector3(0, 0, -float(c.get("top_speed", 95.0))))
			_frames(vehicles, [flying], 3.5)  # (its wings open: Galaxies' 3 s)
			_galaxies_glow(what, "flying", node, entry)
			vehicles.clear()
