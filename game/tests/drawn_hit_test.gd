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

	# A flyer landed: its landed pose's box (admin report 375: the droid
	# starfighter on its folded wings, its body 5-8 m up; its flying box lay
	# flat on the sand between its legs). Flying: its bounds.
	var landed := Vehicles.new()
	landed.setup(holder, [{"kind": "flyer", "bounds_min": Vector3(-3, -1, -3), "bounds_max": Vector3(3, 1.5, 7),
			"landed_bounds_min": Vector3(-4.6, -1.5, -2.3), "landed_bounds_max": Vector3(4.1, 8.4, 4.0)}])
	var ship := Node3D.new()
	holder.add_child(ship)
	ship.position = Vector3(0, 1.5, 0)
	ship.rotation = Vector3(0.0, PI, 0.0)  # yaw 0 (its nose toward -z)
	var state := {"alive": true, "driver": 0, "gunners": [], "team": 1, "grounded": true}
	landed._nodes[8] = {"node": ship, "class": 0, "state": state}
	var body_a := Vector3(-10, 7.5, 1)  # (across its body, 6 m up)
	var body_b := Vector3(10, 7.5, 1)
	var ahead_a := Vector3(-10, 1.5, -6)  # (a chest 6 m ahead of its middle, past its legs)
	var ahead_b := Vector3(10, 1.5, -6)
	_expect(landed.segment_hit(body_a, body_b, 1, 0) >= 0.0, "landed: its body, up on its legs, is hit")
	_expect(landed.segment_hit(ahead_a, ahead_b, 1, 0) < 0.0, "landed: nothing ahead of its legs")
	# Admin report 388: the reticle's line from under it, between its legs
	# (in its landed box), toward its nose: the reticle (from_outside)
	# doesn't stop at a box it's in. Nor, parked (no driver), does a bolt's
	# step from in it (its follow-up): out of it, not at the muzzle. From
	# outside, ahead of its legs looking back at it, both still stop.
	var under_a := Vector3(0.5, 2.5, 0.0)
	var under_b := Vector3(0.5, 2.5, -40.0)
	_expect(landed.segment_hit(under_a, under_b, 1, 0) < 0.0, "under it, parked: a bolt's step passes out")
	_expect(landed.segment_hit(under_a, under_b, 1, 0, true) < 0.0, "under it: the reticle's line passes on")
	var back := landed.segment_hit(under_b, under_a, 1, 0, true)
	_expect(absf(back - 0.9) < 1e-3, "ahead of it, looking back: its box at %f" % back)
	back = landed.segment_hit(under_b, under_a, 1, 0)
	_expect(absf(back - 0.9) < 1e-3, "ahead of it, a bolt: its box at %f" % back)
	# Driven (someone in it, as a driven one's box flies about): a bolt's
	# step in its box still meets it.
	state["driver"] = 50
	_expect(landed.segment_hit(under_a, under_b, 1, 0) == 0.0, "under it, driven: a bolt's step meets its box")
	state["driver"] = 0
	# Our own, in the open world (team -1, no side to spare it): our bolts
	# from outside pass by it, as do our group's; another's still hit it.
	state["team"] = -1
	state["owner"] = 1
	_expect(landed.segment_hit(body_a, body_b, 1, -1) < 0.0, "our own ship: our bolt passes by")
	_expect(landed.segment_hit(body_a, body_b, 1, -1, true) < 0.0, "our own ship: the reticle passes by")
	_expect(landed.segment_hit(body_a, body_b, 2, -1) >= 0.0, "our ship: a stranger's bolt hits it")
	_expect(landed.segment_hit(body_a, body_b, 2, -1, false, [1, 2]) < 0.0, "our ship: a groupmate's bolt passes by")
	_expect(landed.segment_hit(body_a, body_b, 2, -1, false, [2, 3]) >= 0.0, "a ship not of the group: hit")
	state["owner"] = 0
	state["driver"] = 3
	_expect(landed.segment_hit(body_a, body_b, 2, -1, false, [2, 3]) < 0.0, "driven by a groupmate: passes by")
	state["driver"] = 0
	state["gunners"] = [0, 2]
	_expect(landed.segment_hit(body_a, body_b, 2, -1) < 0.0, "at one of its guns: passes by")
	_expect(landed.segment_hit(body_a, body_b, 0, -1) >= 0.0, "no one's bolt (entity 0): hit")
	state["gunners"] = []
	state["team"] = 1
	# The reticle's point never nearer than RETICLE_NEAREST past the eyes
	# (our yaw is aimed at it from them, CAMERA_SHOULDER off the line).
	_expect(GameSession.reticle_distance(3.0, 3.0) == 3.0 + GameSession.RETICLE_NEAREST, "a stop at the eyes: pushed out")
	_expect(GameSession.reticle_distance(3.0, 40.0) == 40.0, "a stop far off: kept")
	var swing := atan2(GameSession.CAMERA_SHOULDER, GameSession.reticle_distance(3.0, 3.0) - 3.0)
	_expect(swing < deg_to_rad(20.0), "our yaw off the camera's by %f degrees at most" % rad_to_deg(swing))
	state["grounded"] = false
	_expect(landed.segment_hit(body_a, body_b, 1, 0) < 0.0, "flying: over its flying box, missed")
	_expect(landed.segment_hit(ahead_a, ahead_b, 1, 0) >= 0.0, "flying: its flying box ahead")
	var c := {"kind": "flyer", "bounds_min": Vector3.ZERO, "bounds_max": Vector3.ONE}
	_expect(Vehicles.box_of(c, {"grounded": true})[1] == Vector3.ONE, "landed without a landed box: its bounds")
	landed.clear()
	print("drawn_hit_test: %s" % ("all passed" if _failures == 0 else "%d failed" % _failures))
	quit(1 if _failures > 0 else 0)


var _failures := 0


func _expect(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: " + what)
