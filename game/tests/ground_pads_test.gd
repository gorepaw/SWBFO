extends SceneTree

# A landing pad on open ground (a starport's, by a town's command posts in a
# city battle) is drawn on the ground, lit as the ground is: drawn flat 0.4 m
# over its spot, unshaded, its pale-blue plate stood a soldier's knees deep
# over level ground with plants through it, and glowed at night like a pool
# of water (Dathomir's Science Outpost, Endor's Research Outpost, Yavin 4's
# Mining Outpost). A hangar's pad stays flat on its deck. Run:
#   godot --headless --path game --script res://tests/ground_pads_test.gd

const GameSession = preload("res://scenes/game_session.gd")


class StubClient:
	extends RefCounted
	var pads: Array = []

	func get_hangar_pads() -> Array:
		return pads

	# Bumpy ground round 18 m, up to a metre either way (a starport's pad is
	# level only to a meter); the same under everything (no floors).
	func get_ground_height(x: float, z: float, _below: float) -> float:
		return StubClient.ground(x, z)

	static func ground(x: float, z: float) -> float:
		return 18.0 + 0.6 * sin(x * 0.3) + 0.4 * cos(z * 0.25)


var _failures := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failures += 1


func _pad(at: Vector3, yaw: float, team: int, post: int) -> Dictionary:
	return {"position": at, "yaw": yaw, "half_width": 12.5, "half_length": 14.0, "team": team, "post": post}


# Every vertex a pad's node draws, in world space, and whether all its
# pieces are lit.
func _drawn(node: Node3D) -> Dictionary:
	var points := PackedVector3Array()
	var lit := true
	for part: Node in node.get_children():
		var mi := part as MeshInstance3D
		var arrays := mi.mesh.surface_get_arrays(0)
		for v: Vector3 in arrays[Mesh.ARRAY_VERTEX]:
			points.append(mi.global_transform * v)
		var material := mi.mesh.surface_get_material(0) as BaseMaterial3D
		lit = lit and material != null and material.shading_mode != BaseMaterial3D.SHADING_MODE_UNSHADED
	return {"points": points, "lit": lit}


func _process(_delta: float) -> bool:
	var session := GameSession.new()
	var stub := StubClient.new()
	session._client = stub
	session._world = Node3D.new()
	root.add_child(session._world)
	var at := Vector3(-25.7, StubClient.ground(-25.7, -1554.1), -1554.1)
	var deck := Vector3(400.0, 560.0, -900.0)
	stub.pads = [_pad(at, 0.7, -1, -1), _pad(deck, 0.0, 2, -1)]
	session._elapsed = 10.0
	session._update_world_pads()
	var nodes: Array = session._pad_root.get_children()
	_check(nodes.size() == 2, "both pads drawn (%d)" % nodes.size())
	# The starport's: on the ground everywhere, never more than a few
	# centimeters over it nor under it.
	var starport := _drawn(nodes[0])
	var highest := -INF
	var lowest := INF
	for p: Vector3 in starport["points"]:
		var over := p.y - StubClient.ground(p.x, p.z)
		highest = maxf(highest, over)
		lowest = minf(lowest, over)
	_check(lowest >= -0.05, "the starport's pad is never under the ground (%.2f m at its lowest)" % lowest)
	_check(highest <= 0.2, "nor more than 0.2 m over it: no wading knee-deep through it (%.2f m at most)" % highest)
	_check(bool(starport["lit"]), "it's lit as the ground is, not unshaded (no glow at night)")
	# The hangar's: flat on its deck, a few centimeters up, as before.
	var hangar := _drawn(nodes[1])
	var flat := true
	for p: Vector3 in hangar["points"]:
		flat = flat and p.y >= deck.y + 0.05 and p.y <= deck.y + 0.08
	_check(flat, "a hangar's pad lies flat on its deck")
	session._world.free()
	session.free()
	print("ground_pads_test: %s" % ("FAILED (%d)" % _failures if _failures > 0 else "passed"))
	quit(1 if _failures > 0 else 0)
	return true
