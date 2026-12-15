# What you see is what you hit (bug report 19): the reticle and our own drawn
# bolts stop at a vehicle's box as it's drawn (game/rendering/vehicles.gd
# segment_hit), tilted as a flyer is, but not at the one we ride in nor at
# our side's; and at a body's upright cylinder (game_session.gd _body_hit).
extends SceneTree

const Vehicles = preload("res://rendering/vehicles.gd")
const GameSession = preload("res://scenes/game_session.gd")


var _done := false


func _process(_delta: float) -> bool:
	if _done:
		return false
	_done = true
	_run()
	return false


func _run() -> void:
	var holder := Node3D.new()
	root.add_child(holder)
	var vehicles := Vehicles.new()
	vehicles.setup(holder, [{"kind": "flyer", "bounds_min": Vector3(-2, 0, -3), "bounds_max": Vector3(2, 1.5, 3)}])
	var node := Node3D.new()
	holder.add_child(node)
	node.position = Vector3(10, 20, -5)
	node.rotation = Vector3(-PI / 2, 0.0 + PI, 0.0)  # nose straight up (pitch PI/2), yaw 0
	vehicles._nodes[7] = {"node": node, "class": 0, "state": {"alive": true, "driver": 42, "gunners": [], "team": 1}}
	# Its length stands upright: a shot across 2.5 m over its middle hits
	# (lying flat, its 1.5 m top would be under it).
	var a := Vector3(5, 22.5, -4.25)
	var b := Vector3(15, 22.5, -4.25)
	var t := vehicles.segment_hit(a, b, 1, 0)
	_expect(t > 0.0 and t < 0.5, "tilted box hit at %f" % t)
	# Our side's: passed through. The one we fly: passed through.
	_expect(vehicles.segment_hit(a, b, 1, 1) < 0.0, "an ally's is passed through")
	_expect(vehicles.segment_hit(a, b, 42, 0) < 0.0, "our own is passed through")
	# Beside it: missed.
	_expect(vehicles.segment_hit(a + Vector3(0, 0, 5), b + Vector3(0, 0, 5), 1, 0) < 0.0, "beside it, missed")
	# Wrecked: passed through.
	(vehicles._nodes[7]["state"] as Dictionary)["alive"] = false
	_expect(vehicles.segment_hit(a, b, 1, 0) < 0.0, "a wreck is passed through")

	# A body 0.45 m round, 1.8 m tall, standing at the origin.
	var feet := Vector3.ZERO
	var hit := GameSession._body_hit(Vector3(-5, 1, 0), Vector3(5, 1, 0), feet, 0.45, 1.8)
	_expect(absf(hit - 0.455) < 1e-3, "body hit at %f" % hit)
	_expect(GameSession._body_hit(Vector3(-5, 2.0, 0), Vector3(5, 2.0, 0), feet, 0.45, 1.8) < 0.0, "over its head")
	_expect(GameSession._body_hit(Vector3(-5, 1, 0.6), Vector3(5, 1, 0.6), feet, 0.45, 1.8) < 0.0, "beside it")
	# Falling onto its head from above.
	_expect(absf(GameSession._body_hit(Vector3(0, 3, 0), Vector3(0, 1, 0), feet, 0.45, 1.8) - 0.6) < 1e-3, "from above")
	vehicles.clear()
	print("drawn_hit_test: %s" % ("all passed" if _failures == 0 else "%d failed" % _failures))
	quit(1 if _failures > 0 else 0)


var _failures := 0


func _expect(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: " + what)
