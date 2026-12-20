extends SceneTree

# The open world's landing pads are drawn anew whenever any of them moves
# (bug reports 106 and 136): a city battle's capital ships' hangar pads come
# after the starports', and on Tatooine every big town's battle has as many
# (27), so a key of their count and first place (a starport's, the same every
# time) kept the last battle's pads drawn in the sky where its ships had been
# and the next battle's hangars bare. Run:
#   godot --headless --path game --script res://tests/world_pads_redraw_test.gd

const GameSession = preload("res://scenes/game_session.gd")


class StubClient:
	extends RefCounted
	var pads: Array = []

	func get_hangar_pads() -> Array:
		return pads


var _failures := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failures += 1


func _pad(at: Vector3, team: int) -> Dictionary:
	return {"position": at, "yaw": 0.0, "half_width": 5.0, "half_length": 6.0, "team": team, "post": -1}


# Where the drawn pads stand, less each one's lift over its spot.
func _drawn(session: GameSession) -> Array:
	var out: Array = []
	if session._pad_root == null or not is_instance_valid(session._pad_root):
		return out
	for node: Node3D in session._pad_root.get_children():
		out.append(Vector3(node.position.x, snappedf(node.position.y, 0.1), node.position.z))
	return out


func _process(_delta: float) -> bool:
	var session := GameSession.new()
	var stub := StubClient.new()
	session._client = stub
	session._world = Node3D.new()
	root.add_child(session._world)
	var starport := _pad(Vector3(-3607, 5, -4800), -1)
	# One battle's hangar pads, then the next's: as many, the starport's first.
	stub.pads = [starport, _pad(Vector3(-3792, 577.7, -6505.7), 3), _pad(Vector3(-3208, 522.1, -3094.3), 2)]
	session._elapsed = 10.0
	session._update_world_pads()
	var first := _drawn(session)
	_check(first.size() == 3, "the first battle's pads drawn (%d)" % first.size())
	stub.pads = [starport, _pad(Vector3(-5185, 546.9, -4677.7), 3), _pad(Vector3(-3377.7, 576.7, -3115), 2)]
	session._elapsed = 12.0
	session._update_world_pads()
	var next := _drawn(session)
	_check(next.size() == 3, "the next battle's pads drawn (%d)" % next.size())
	_check(next.size() == 3 and is_equal_approx(next[1].x, -5185.0) and is_equal_approx(next[2].z, -3115.0),
			"they stand in the next battle's hangars, not the last one's (%s)" % str(next))
	# Nothing changed: left as drawn (not built again every second).
	var root_before: Node3D = session._pad_root
	session._elapsed = 14.0
	session._update_world_pads()
	_check(session._pad_root == root_before, "unchanged pads aren't drawn again")
	# The battle over: only the starport's.
	stub.pads = [starport]
	session._elapsed = 16.0
	session._update_world_pads()
	_check(_drawn(session).size() == 1, "after the battle only the starport's pad is left")
	session._world.free()
	session.free()
	print("world_pads_redraw_test: %s" % ("FAILED (%d)" % _failures if _failures > 0 else "passed"))
	quit(1 if _failures > 0 else 0)
	return true
