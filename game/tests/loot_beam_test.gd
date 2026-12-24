# A corpse's loot beam starts at its corpse, on the ground (bug report 230: one
# beam stood up in the air, begun where its body was in flight when first sent
# and never moved, the body landing somewhere else). The beam's base follows
# its corpse's spot every update, set on the ground under it when the spot is in
# the air; a spot on the ground, a rock or a slope is kept as the server has it.
#
#   godot --headless --path game --script res://tests/loot_beam_test.gd
extends SceneTree

const HubUI = preload("res://scenes/hub_ui.gd")

var _failures := 0


# A client of one flat world at height 2 with a rock 3 m high at x = 10..12.
class FakeClient:
	extends RefCounted
	var corpses: Array = []

	func get_corpses() -> Array:
		return corpses

	func get_ground_height(x: float, _z: float, below: float) -> float:
		var floor_y := 3.0 if x >= 10.0 and x <= 12.0 else 2.0
		return floor_y if floor_y <= below else 2.0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failures += 1


func _corpse(id: int, at: Vector3) -> Dictionary:
	return {"entity_id": id, "name": "Shinn's Mugger", "position": at, "remains": 0,
			"items": [{"slot": 0, "def_id": "junk", "grade": 0, "mark": 0, "sockets": 0}]}


func _base(hub: Node, id: int) -> Vector3:
	var beam: MeshInstance3D = hub._corpse_nodes[id]["icon"]
	return beam.position - Vector3.UP * (HubUI.LOOT_BEAM_HEIGHT * 0.5)


func _initialize() -> void:
	# The base itself.
	_check(HubUI.loot_beam_base(Vector3(1, 2, 3), 2.0) == Vector3(1, 2, 3), "on the ground: its spot")
	_check(HubUI.loot_beam_base(Vector3(1, 2.2, 3), 2.0) == Vector3(1, 2, 3), "a little over it: down to it")
	_check(HubUI.loot_beam_base(Vector3(1, 9, 3), 2.0) == Vector3(1, 2, 3), "in the air: down to the ground under it")
	_check(HubUI.loot_beam_base(Vector3(1, 2, 3), 2.3) == Vector3(1, 2, 3), "a floor a step over its spot: its spot, never under")
	_check(HubUI.loot_beam_base(Vector3(1, 2, 3), 20.0) == Vector3(1, 2, 3), "a roof far over it: its spot")
	_check(HubUI.loot_beam_base(Vector3(1, 300, 3), 2.0) == Vector3(1, 300, 3), "a floor far under it (a pit): its spot")
	_check(HubUI.loot_beam_base(Vector3(1, 5, 3), NAN) == Vector3(1, 5, 3), "no floor: its spot")

	# Through the update: a body sent mid-air (thrown by a blast), then landed;
	# one on a rock; creatures' corpses the same.
	var hub: Node = HubUI.new()
	var world := Node3D.new()
	root.add_child(world)
	hub._world_root = world
	var client := FakeClient.new()
	client.corpses = [_corpse(1, Vector3(0, 8.0, 0)), _corpse(2, Vector3(11, 3.0, 0)), _corpse(3, Vector3(0, 2.0, 5))]
	hub._update_corpse_markers(client)
	_check(absf(_base(hub, 1).y - 2.0) < 0.01, "a body in flight when first sent: its beam on the ground under it (%.2f)" % _base(hub, 1).y)
	_check(absf(_base(hub, 2).y - 3.0) < 0.01, "a body on a rock: its beam on the rock (%.2f)" % _base(hub, 2).y)
	_check(absf(_base(hub, 3).y - 2.0) < 0.01, "a body on the ground: its beam there (%.2f)" % _base(hub, 3).y)
	# It lands off to one side (the server's corpse follows its body): the beam goes with it.
	client.corpses = [_corpse(1, Vector3(6, 2.0, 4)), _corpse(2, Vector3(11, 3.0, 0)), _corpse(3, Vector3(0, 2.0, 5))]
	hub._update_corpse_markers(client)
	var landed := _base(hub, 1)
	_check(absf(landed.x - 6.0) < 0.01 and absf(landed.z - 4.0) < 0.01 and absf(landed.y - 2.0) < 0.01,
			"landed: the beam moved to where its body is (%s)" % landed)
	hub.free()
	world.free()


func _process(_delta: float) -> bool:
	print("loot_beam_test: ", "passed" if _failures == 0 else "FAILED (%d)" % _failures)
	quit(1 if _failures > 0 else 0)
	return true
