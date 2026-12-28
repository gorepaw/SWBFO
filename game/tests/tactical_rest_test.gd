extends SceneTree

# Thrown and deployed tacticals at rest (bug report 339: "Auto turret doesnt
# really float when deployed, most tacticals that are thrown sink into the
# floort a little bit too far"), for every grenade's, mine's and gadget's
# model the items name (rendering/bf2_effects.gd place_projectile):
# 1. After tumbling there, its lowest point is on the floor (within 2 cm),
#    upright; one modelled above its origin (the auto-turret) hovers there
#    with its mesh over the spot, level.
# 2. On a slope it lies along it; the turret stays level.
# 3. The recon droid flies upright, where it's put.
# Run: godot --headless --path game --script res://tests/tactical_rest_test.gd

const Effects = preload("res://rendering/bf2_effects.gd")

const AT := Vector3(3, 5, -2)

var _failures := 0
var _ran := false


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


# The models the items' grenades, mines and gadgets are drawn with.
func _models() -> Array[String]:
	var found: Array[String] = []
	for dir: String in ["res://items", "res://imported_assets/items"]:
		for file: String in DirAccess.get_files_at(dir):
			if not file.ends_with(".ini"):
				continue
			var keys := {}
			for line: String in (FileAccess.get_file_as_string(dir.path_join(file)) + "\n[end]").split("\n"):
				line = line.strip_edges()
				if line.begins_with("["):
					var model := str(keys.get("OrdnanceModel", ""))
					if model == "" and str(keys.get("Archetype", "")) in ["grenade", "placed"]:
						model = str(keys.get("Model", ""))
					if model.ends_with(".gltf") and not model.contains("missile") and not found.has(model):
						found.append(model)
					keys = {}
				elif line.contains("="):
					keys[line.get_slice("=", 0).strip_edges()] = line.get_slice("=", 1).strip_edges()
	return found


# The lowest and highest of a drawn thing's mesh points, in the world.
func _extent(node: Node) -> AABB:
	var points: Array[Vector3] = []
	_points(node, points)
	var box := AABB(points[0], Vector3.ZERO)
	for p: Vector3 in points:
		box = box.expand(p)
	return box


func _points(node: Node, points: Array[Vector3]) -> void:
	var mesh := node as MeshInstance3D
	if mesh != null and mesh.mesh != null:
		for s in mesh.mesh.get_surface_count():
			for v: Vector3 in mesh.mesh.surface_get_arrays(s)[Mesh.ARRAY_VERTEX]:
				points.append(mesh.global_transform * v)
	for child: Node in node.get_children():
		_points(child, points)


func _thrown(effects: Effects, model: String) -> Node3D:
	var node := effects.make_projectile({"kind": "grenade", "model": model})
	for i in 7:  # (tumbling in flight)
		effects.place_projectile(node, AT + Vector3.UP, Vector3(4, -3, 1), 0.05)
	for i in 30:
		effects.place_projectile(node, AT, Vector3.ZERO, 0.05)
	return node


func _process(_delta: float) -> bool:
	if not _ran:
		_ran = true
		return false
	var parent := Node3D.new()
	root.add_child(parent)
	var effects := Effects.new(parent, "res://imported_assets/effects")
	# A floor at AT, sloped by `slope` (rise per metre along x).
	var slope := [0.0]
	effects.ground_ray = func(from: Vector3, to: Vector3) -> float:
		var y: float = AT.y + slope[0] * (from.x - AT.x)
		return (from.y - y) / (from.y - to.y) if from.y >= y and to.y <= y else -1.0

	var models := _models()
	_check(models.size() >= 8, "the items name their tacticals' models (%d)" % models.size())
	var turrets := 0
	for model: String in models:
		if not FileAccess.file_exists("res://imported_assets/" + model):
			_check(false, model + " isn't exported")
			continue
		var flies := model.contains(Effects.FLYING_MODEL)
		slope[0] = 0.0
		var node := _thrown(effects, model)
		var box := _extent(node)
		var low := box.position.y - AT.y
		print("%s: lowest %.3f m, top %.3f m" % [model, low, box.end.y - AT.y])
		_check(node.basis.y.is_equal_approx(Vector3.UP), model + " rests upright")
		var middle := box.get_center()
		_check(Vector2(middle.x - AT.x, middle.z - AT.z).length() < 0.35, model + " rests over its spot")
		if flies:
			_check(node.position.is_equal_approx(AT), "the recon droid flies where it's put")
			effects.place_projectile(node, AT, Vector3(6, 0, 0), 0.05)
			_check(node.basis.y.is_equal_approx(Vector3.UP), "and upright as it moves")
		elif low > 0.5:
			turrets += 1
			_check(model.contains("dropturret") and low < 1.0, model + " hovers")
		else:
			_check(absf(low) <= 0.02, "%s's lowest point is on the floor (%.3f m)" % [model, low])
		node.free()
		slope[0] = 0.3
		node = _thrown(effects, model)
		var up := node.basis.y
		if flies or low > 0.5:
			_check(up.is_equal_approx(Vector3.UP), model + " stays level over a slope")
		else:
			_check(up.angle_to(Vector3(-0.3, 1, 0).normalized()) < 0.02, model + " lies along a slope")
		node.free()
	_check(turrets == 1, "the auto-turret's model hovers (%d)" % turrets)

	if _failures == 0:
		print("tactical_rest_test: all passed")
	quit(1 if _failures > 0 else 0)
	return true
