extends SceneTree

# Every vehicle's guns are drawn firing from their model's cannons, by turns,
# as Battlefront II's are (bug report 265: the ARC-170's lasers came out of
# the middle of its nose): every exported vehicle's guns name their fire
# points (FirePoints, from Battlefront's aimers and barrels), each a node or
# bone of its model; Vehicles.muzzle_point takes them in turn (the shot's
# muzzle) for the vehicle's driver or gunner, round and round; and the
# ARC-170's cannons alternate wing to wing, its torpedoes too. Needs the
# imported assets (bf2tool export-vehicle 14). Run:
#   godot --headless --path game --script res://tests/vehicle_fire_points_test.gd

const Vehicles = preload("res://rendering/vehicles.gd")
const ARC := "rep_fly_arc170fighter_sc"
const DRIVER := 77

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	_run()
	return true


func _run() -> void:
	var root := Node3D.new()
	get_root().add_child(root)
	var classes := _classes()
	_check(classes.size() >= 60, "the exported vehicles load (%d)" % classes.size())
	var vehicles := Vehicles.new()
	vehicles.setup(root, classes)
	var named := 0
	for index: int in classes.size():
		var c: Dictionary = classes[index]
		var guns: Array = c.get("guns", [])
		if guns.is_empty():
			continue
		var template: Node3D = vehicles._template(index)
		_check(template != null, "%s's model loads" % str(c["name"]))
		if template == null:
			continue
		var node: Node3D = template.duplicate()
		root.add_child(node)
		var entry := {"node": node, "class": index}
		for gun: Dictionary in guns:
			var names: PackedStringArray = gun.get("fire_points", PackedStringArray())
			if names.is_empty():
				continue
			named += 1
			var points: Array = vehicles._gun_points(entry, int(gun["seat"]), int(gun["slot"]))
			_check(points.size() == names.size(), "%s's %s (seat %d): its fire points %s are on its model (%d found)"
					% [str(c["name"]), str(gun["name"]), int(gun["seat"]), str(names), points.size()])
		if str(c["name"]) == ARC:
			_arc170(vehicles, node, index)
		node.queue_free()
	_check(named >= 100, "the vehicles' guns name their fire points (%d)" % named)
	print("vehicle_fire_points_test: %d guns name fire points" % named)
	print("vehicle_fire_points_test: ", "FAIL (%d)" % _failures if _failures > 0 else "OK")
	quit(1 if _failures > 0 else 0)


# The ARC-170 its driver flies: its cannons (slot 0) wing to wing, by the
# shot's turn, round again after two; its torpedoes (slot 1) the same, from
# their own pair; none for a pilot it hasn't.
func _arc170(vehicles: Vehicles, node: Node3D, index: int) -> void:
	vehicles._nodes[-1] = {"node": node, "class": index,
			"state": {"driver": DRIVER, "gunners": [], "alive": true}}
	var to_local := node.global_transform.affine_inverse()
	for slot: int in 2:
		var first: Variant = vehicles.muzzle_point(DRIVER, slot, 0)
		var second: Variant = vehicles.muzzle_point(DRIVER, slot, 1)
		var third: Variant = vehicles.muzzle_point(DRIVER, slot, 2)
		_check(first is Vector3 and second is Vector3, "the ARC-170's gun %d has fire points" % slot)
		if not (first is Vector3 and second is Vector3):
			continue
		var a: Vector3 = to_local * (first as Vector3)
		var b: Vector3 = to_local * (second as Vector3)
		_check(a.x * b.x < 0.0 and absf(a.x) > 2.0 and absf(b.x) > 2.0,
				"the ARC-170's gun %d alternates wing to wing (%s, %s)" % [slot, str(a), str(b)])
		_check(third is Vector3 and (third as Vector3).distance_to(first) < 0.001,
				"the ARC-170's gun %d comes round again after two" % slot)
	_check(vehicles.muzzle_point(DRIVER + 1, 0, 0) == null, "no fire point for one not aboard")
	vehicles._nodes.erase(-1)


# Every exported vehicle's class.
func _classes() -> Array:
	var out := []
	var dir := "res://imported_assets/vehicles"
	for name: String in DirAccess.get_directories_at(dir):
		if not FileAccess.file_exists(dir.path_join(name).path_join(name + ".ini")):
			continue
		var client: Object = ClassDB.instantiate("SwbfoClient")
		client.set_world_vehicles(ProjectSettings.globalize_path(dir.path_join(name)))
		for c: Dictionary in client.get_vehicle_classes():
			out.append(c)
	return out
