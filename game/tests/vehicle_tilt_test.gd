extends SceneTree

# Bug report 77: a Galaxies speeder (FollowGround) is drawn pitched and rolled
# with the ground under it (game/rendering/vehicles.gd ground_tilt), level on
# flat ground, off the terrain (a floor, a jump) and for any other vehicle;
# its rider tilts with it; its box stays level, as the server has it. The
# classes come from game/vehicles (SwbfoClient.set_world_vehicles). Run:
#   godot --headless --path game --script res://tests/vehicle_tilt_test.gd

const Vehicles = preload("res://rendering/vehicles.gd")

var _failures := 0
var _slope := 0.5  # the test ground: y = -_slope * x (falls toward +x)


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	_run()
	return true


func _ground(x: float, _z: float) -> float:
	return -_slope * x


func _run() -> void:
	var client: Object = ClassDB.instantiate("SwbfoClient")
	client.set_world_vehicles(ProjectSettings.globalize_path("res://vehicles"))
	var classes: Array = client.get_vehicle_classes()
	var x34 := -1
	var mount := -1
	for i in classes.size():
		if str(classes[i]["name"]) == "swg_landspeeder_x34":
			x34 = i
		elif str(classes[i]["name"]) == "swg_mount_dewback":
			mount = i
	_check(x34 >= 0 and mount >= 0, "the X-34 and the dewback load")
	if x34 < 0 or mount < 0:
		quit(1)
		return
	_check(bool(classes[x34].get("follow_ground", false)), "the X-34 follows the ground")
	_check(float(classes[x34]["altitude"]) < 0.3, "the X-34 rides low (its model hovers already)")
	var root := Node3D.new()
	get_root().add_child(root)
	var v := Vehicles.new()
	v.setup(root, classes)

	var alt := float(classes[x34]["altitude"])
	# No ground given: level.
	_check(v.ground_tilt(x34, Vector3(0, alt, 0), 0.0) == Quaternion.IDENTITY, "no terrain: level")
	v.ground_height = _ground
	# Facing +x (yaw -PI/2: yaw 0 faces -z, positive turns left), downhill:
	# its nose pitched down by atan(slope), no roll.
	var tilt := v.ground_tilt(x34, Vector3(0, alt, 0), -PI / 2)
	var up := tilt * Vector3.UP
	var want := Vector3(_slope, 1, 0).normalized()
	_check(up.distance_to(want) < 0.01, "on the slope its up is the ground's normal (%s, want %s)" % [up, want])
	var nose := tilt * (Basis(Vector3.UP, -PI / 2 + PI) * Vector3(0, 0, 1))
	_check(nose.x > 0.8 and nose.y < -0.3, "facing downhill its nose dips (%s)" % nose)
	# Across the slope (facing -z): rolled, its nose level.
	tilt = v.ground_tilt(x34, Vector3(0, alt, 0), 0.0)
	nose = tilt * (Basis(Vector3.UP, PI) * Vector3(0, 0, 1))
	_check(absf(nose.y) < 0.01 and (tilt * Vector3.UP).distance_to(want) < 0.01, "across the slope it rolls")
	# Off the ground (in the air off a crest, on a floor): level.
	_check(v.ground_tilt(x34, Vector3(0, alt + 3.0, 0), 0.0) == Quaternion.IDENTITY, "3 m up: level")
	# A creature mount, or any vehicle not marked: never tilted.
	_check(v.ground_tilt(mount, Vector3(0, float(classes[mount]["altitude"]), 0), 0.0) == Quaternion.IDENTITY,
			"a dewback stays level")
	# Flat ground: level.
	_slope = 0.0
	_check(v.ground_tilt(x34, Vector3(0, alt, 0), 0.0) == Quaternion.IDENTITY, "flat: level")
	# A cliff (80 degrees): at most TILT_MAX.
	_slope = 5.7
	tilt = v.ground_tilt(x34, Vector3(0, alt, 0), 0.0)
	_check(absf(tilt.get_angle() - Vehicles.TILT_MAX) < 0.01, "a cliff tilts it only TILT_MAX (%.2f)" % tilt.get_angle())

	# Drawn: the node tilts, and a shot at its box is tested level (as the
	# server's): one across its nose, 1.5 m over where it rides, is over the
	# drawn (dipped) nose but in the level box.
	_slope = 0.5
	var state := {"id": 1, "vehicle": x34, "alive": true, "driver": 0, "position": Vector3(0, alt, 0),
			"yaw": -PI / 2, "velocity": Vector3.ZERO, "health": 100.0, "team": 0}
	v.update([state], {}, 0.016)
	var node := v.node_of(1)
	_check(node != null and (node.global_basis.y.normalized()).distance_to(want) < 0.02, "the drawn X-34 is tilted")
	var t := v.segment_hit(Vector3(2.5, alt + 1.5, -10), Vector3(2.5, alt + 1.5, 10), 99, -1)
	_check(t >= 0.0, "a shot through its level box hits, as the server's would")
	print("vehicle tilt: %d failure(s)" % _failures)
	v.clear()
	quit(1 if _failures > 0 else 0)
