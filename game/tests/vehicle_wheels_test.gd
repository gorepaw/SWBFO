extends SceneTree

# Bug report 194: a Battlefront II vehicle's wheels and treads roll as it
# goes (game/rendering/vehicles.gd find_wheels, spin_wheels): the textures of
# what their nodes draw scroll by the drawn model's speed and turn, as
# Battlefront scrolls them (WheelVelocToU/V, WheelOmegaToU/V). The Hailfire's
# hoops (each its own mesh, one held by a BoneAttachment3D on its bone, as
# Godot's glTF import holds a joint's mesh) scroll their U ahead and against each other as
# it turns on the spot; the snail tank's treads (a surface of its skinned
# body, found by material) scroll their V; each vehicle's copies are its own;
# a class without wheels (an export from before them) draws as before. Run:
#   godot --headless --path game --script res://tests/vehicle_wheels_test.gd

const Vehicles = preload("res://rendering/vehicles.gd")

const STEP := 0.1  # s a frame: an empty vehicle's drawn place catches up at once (EASE 12)

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	_run()
	return true


func _material(name: String) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.resource_name = name
	return m


# A mesh of a box a surface for each of `materials`.
func _mesh(materials: Array) -> ArrayMesh:
	var arrays := BoxMesh.new().get_mesh_arrays()
	var mesh := ArrayMesh.new()
	for k in materials.size():
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		mesh.surface_set_material(k, materials[k])
	return mesh


# A Hailfire-like model: two hoops sharing one material, and a body whose
# second surface is the treads.
func _model(hoop: StandardMaterial3D) -> Node3D:
	var root := Node3D.new()
	var left := MeshInstance3D.new()
	left.name = "wheel_left"
	left.mesh = _mesh([hoop])
	root.add_child(left)
	var skeleton := Skeleton3D.new()
	skeleton.name = "Skeleton3D"
	skeleton.add_bone("wheel_right")
	root.add_child(skeleton)
	var holder := BoneAttachment3D.new()
	holder.name = "attachment"
	holder.bone_name = "wheel_right"
	skeleton.add_child(holder)
	var right := MeshInstance3D.new()
	right.name = "hoop_mesh"
	right.mesh = left.mesh  # (the same mesh and material, as a template's duplicate shares them)
	holder.add_child(right)
	var body := MeshInstance3D.new()
	body.name = "cis_tread_tank_skinned"
	body.mesh = _mesh([_material("body_tex"), _material("track_tex")])
	root.add_child(body)
	return root


func _wheels() -> Array:
	return [
		{"node": "wheel_left", "materials": PackedStringArray(["hoop_tex"]), "veloc_to_u": 0.4, "veloc_to_v": 0.0,
			"omega_to_u": -1.1, "omega_to_v": 0.0},
		{"node": "wheel_right", "materials": PackedStringArray(["hoop_tex"]), "veloc_to_u": 0.4, "veloc_to_v": 0.0,
			"omega_to_u": 1.1, "omega_to_v": 0.0},
		{"node": "tracks", "materials": PackedStringArray(["track_tex"]), "veloc_to_u": 0.0,
			"veloc_to_v": -0.8333333, "omega_to_u": 0.0, "omega_to_v": 0.0},
	]


# The scroll from `before` to `after`, within half a repeat.
func _moved(before: Vector3, after: Vector3) -> Vector2:
	return Vector2(wrapf(after.x - before.x, -0.5, 0.5), wrapf(after.y - before.y, -0.5, 0.5))


func _offset(node: Node3D, path: String, surface: int) -> Vector3:
	var mi := node.get_node(path) as MeshInstance3D
	var m := mi.get_surface_override_material(surface) as BaseMaterial3D
	return m.uv1_offset if m != null else Vector3(INF, INF, INF)


func _run() -> void:
	# The scroll itself: U ahead, turning, backing up; within 0..1.
	var hoop_left: Dictionary = _wheels()[0]
	var o := Vehicles.wheel_scroll(Vector2.ZERO, hoop_left, 1.0, 0.0, 0.5)
	_check(o.is_equal_approx(Vector2(0.2, 0.0)), "1 m/s for 0.5 s scrolls U 0.4 x 0.5 (%s)" % o)
	o = Vehicles.wheel_scroll(Vector2.ZERO, hoop_left, 0.0, 1.0, 0.1)
	_check(is_equal_approx(o.x, fposmod(-0.11, 1.0)), "turning left scrolls the left hoop back (%s)" % o)
	o = Vehicles.wheel_scroll(Vector2(0.1, 0.0), hoop_left, -1.0, 0.0, 0.5)
	_check(is_equal_approx(o.x, 0.9), "backing up scrolls it the other way, kept within 0..1 (%s)" % o)

	# Found on a model: each hoop by its node, the treads by their material;
	# copies of their own, the template's left alone.
	var hoop := _material("hoop_tex")
	var template := _model(hoop)
	var copy := template.duplicate() as Node3D
	var found := Vehicles.find_wheels(copy, _wheels())
	_check(found.size() == 3, "three wheels found (%d)" % found.size())
	copy.free()
	_check(hoop.uv1_offset == Vector3.ZERO, "the shared material is untouched")
	_check(Vehicles.find_wheels(template, []).is_empty(), "a class without wheels finds none")
	_check(Vehicles.find_wheels(template, [{"node": "nope", "materials": PackedStringArray(), "veloc_to_u": 1.0}]).is_empty(),
			"a wheel naming nothing on the model is left out")

	# Drawn: a class with them and one without (an old export), both driven
	# by update as the game does.
	var root := Node3D.new()
	get_root().add_child(root)
	var classes := [
		{"name": "test_hailfire", "kind": "hover", "model": "", "wheels": _wheels(),
			"bounds_min": Vector3(-4, 0, -4), "bounds_max": Vector3(4, 8, 4)},
		{"name": "test_plain", "kind": "hover", "model": "",
			"bounds_min": Vector3(-1, 0, -2), "bounds_max": Vector3(1, 1, 2)},
	]
	var v := Vehicles.new()
	v.setup(root, classes)
	v._templates[0] = template
	var state := {"id": 1, "vehicle": 0, "alive": true, "driver": 0, "position": Vector3.ZERO, "yaw": 0.0,
			"velocity": Vector3.ZERO, "health": 100.0, "max_health": 100.0, "team": 0}
	var plain := {"id": 2, "vehicle": 1, "alive": true, "driver": 0, "position": Vector3(20, 0, 0), "yaw": 0.0,
			"velocity": Vector3.ZERO, "health": 100.0, "max_health": 100.0, "team": 0}
	v.update([state, plain], {}, STEP)
	var node := v.node_of(1)
	_check(node != null and v.node_of(2) != null, "both drawn")
	if node == null:
		quit(1)
		return
	var left0 := _offset(node, "wheel_left", 0)
	var right0 := _offset(node, "Skeleton3D/attachment/hoop_mesh", 0)
	var track0 := _offset(node, "cis_tread_tank_skinned", 1)
	_check(left0 == Vector3.ZERO and right0 == Vector3.ZERO and track0 == Vector3.ZERO, "standing still: nothing scrolled")
	_check((node.get_node("wheel_left") as MeshInstance3D).get_surface_override_material(0) !=
			(node.get_node("Skeleton3D/attachment/hoop_mesh") as MeshInstance3D).get_surface_override_material(0),
			"each hoop has its own copy")
	_check((node.get_node("cis_tread_tank_skinned") as MeshInstance3D).get_surface_override_material(0) == null,
			"the body's own surface isn't scrolled")

	# Ahead at 1 m/s (yaw 0 faces -z): both hoops' U forward, the treads' V back.
	for i in 5:
		state["position"] = Vector3(0, 0, -0.1 * (i + 1))
		v.update([state, plain], {}, STEP)
	var left1 := _offset(node, "wheel_left", 0)
	var right1 := _offset(node, "Skeleton3D/attachment/hoop_mesh", 0)
	var track1 := _offset(node, "cis_tread_tank_skinned", 1)
	_check(_moved(left0, left1).x > 0.05 and _moved(right0, right1).x > 0.05, "ahead: the hoops roll forward (%s, %s)" % [left1, right1])
	_check(is_equal_approx(_moved(left0, left1).x, _moved(right0, right1).x), "ahead: both alike")
	_check(_moved(track0, track1).y < -0.05 and is_zero_approx(track1.x), "ahead: the treads run back along V (%s)" % track1)
	var faster := Vehicles.wheel_scroll(Vector2.ZERO, hoop_left, 2.0, 0.0, 1.0).x
	_check(is_equal_approx(faster, 2.0 * Vehicles.wheel_scroll(Vector2.ZERO, hoop_left, 1.0, 0.0, 1.0).x),
			"twice as fast, twice the scroll")

	# Backing up: the other way.
	for i in 12:
		state["position"] = Vector3(0, 0, -0.5 + 0.1 * (i + 1))
		v.update([state, plain], {}, STEP)
	var left2 := _offset(node, "wheel_left", 0)
	_check(_moved(left1, left2).x < -0.05, "backing up: the hoops roll back (%s -> %s)" % [left1, left2])

	# Turning left on the spot (yaw rising): the hoops against each other.
	for i in 20:
		v.update([state, plain], {}, STEP)  # (settled, standing)
	var left3 := _offset(node, "wheel_left", 0)
	var right3 := _offset(node, "Skeleton3D/attachment/hoop_mesh", 0)
	for i in 3:
		state["yaw"] = 0.1 * (i + 1)
		v.update([state, plain], {}, STEP)
	var left4 := _offset(node, "wheel_left", 0)
	var right4 := _offset(node, "Skeleton3D/attachment/hoop_mesh", 0)
	_check(_moved(left3, left4).x < -0.05 and _moved(right3, right4).x > 0.05,
			"turning left: the left hoop back, the right forward (%s, %s)" % [_moved(left3, left4), _moved(right3, right4)])

	# Put somewhere new (a respawn): no roll.
	for i in 20:
		v.update([state, plain], {}, STEP)  # (settled again)
	var left5 := _offset(node, "wheel_left", 0)
	state["position"] = Vector3(500, 0, 500)
	v.update([state, plain], {}, STEP)
	_check(absf(_moved(left5, _offset(node, "wheel_left", 0)).x) < 0.02, "teleported: the hoops barely move")

	print("vehicle wheels: %d failure(s)" % _failures)
	v.clear()
	quit(1 if _failures > 0 else 0)
