# Shots land under the reticle whatever the shooter's body (bug report 234:
# "gun shoots way lower than reticle in both first and third person now,
# short and long range", a tall Wookiee). The server fires a character's
# shots from its body's eyes over its feet (core body_size, combat.h
# eye_height_of: since 2026-12-28 each body's own, the owner: "have shots
# fire from each body's own eye height with hitboxes sized to match"; 1.6 m
# for everyone before), along the yaw and pitch the client sends.
# GameSession._aim worked those out from other eyes than the server's, so the
# server's bolt flew parallel to the line through the reticle, 0.62 m under
# it at every range for a tall Wookiee.
#
# Here a tall Wookiee, a human and Yoda (a bodysuit) face a wall, the
# reticle on a point of it, and the server's bolt (from body_size's eyes,
# standing or crouched, along what _aim sends, under gravity for a dropping
# one) is followed to the wall: it must meet it within 2 cm of the reticle's
# point. Third person (over the shoulder) with a straight bolt, first person
# (the camera in the head) with a dropping one, near and far, standing and
# crouched.
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")

const WOOKIEE_EYE := 1.98 * 1.12   # core species.cpp: a male Wookiee's eyes, height slider 1.0
const SERVER_EYE := 1.6            # core body.h human_body's eyes
const SERVER_CROUCHED_EYE := 1.1   # (crouched)
const YODA := "override:characters/rep_inf_yoda/rep_inf_yoda.gltf"
const FEET := Vector3(3.0, 5.0, 2.0)


# The client as _aim asks it: our presented state, its collision (a wall
# across at z = wall_z) and nobody else about.
class FakeClient:
	extends RefCounted
	var presented := {}
	var wall_z := 0.0

	func is_spawned() -> bool:
		return true

	func get_presented() -> Dictionary:
		return presented

	func get_entity_id() -> int:
		return 1

	func get_remotes() -> Array:
		return []

	# Where along a..b (0..1) it meets the wall; -1 if it doesn't.
	func raycast(a: Vector3, b: Vector3) -> float:
		if is_equal_approx(a.z, b.z):
			return -1.0
		var t := (wall_z - a.z) / (b.z - a.z)
		return t if t >= 0.0 and t <= 1.0 else -1.0


var _failures := 0


func _process(_delta: float) -> bool:
	quit(1)  # (unless _run gets to its end: a script error stops it short)
	_run()
	return true


func _run() -> void:
	var world := Node3D.new()
	root.add_child(world)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.current = true
	var session := GameSession.new()
	var client := FakeClient.new()
	session._client = client
	session._camera = camera

	# A human's eyes without a body (or the extension): the server's for a human.
	_check(is_equal_approx(GameSession.shot_eye_height(false), SERVER_EYE)
			and is_equal_approx(GameSession.shot_eye_height(true), SERVER_CROUCHED_EYE),
			"a human's shots leave from 1.6 m, 1.1 m crouched: %.2f m, %.2f m" % [
				GameSession.shot_eye_height(false), GameSession.shot_eye_height(true)])
	var human: Dictionary = GameSession.body_size("human", "male", "", "")
	var wookiee: Dictionary = GameSession.body_size("wookiee", "male", JSON.stringify({"height": 1.0}), "")
	var yoda: Dictionary = GameSession.body_size("human", "male", "", YODA)
	_check(is_equal_approx(float(human["eye"]), SERVER_EYE) and is_equal_approx(float(human["crouched_eye"]), SERVER_CROUCHED_EYE),
			"body_size: a human's eyes at %.2f m, %.2f m crouched" % [human["eye"], human["crouched_eye"]])
	_check(is_equal_approx(float(wookiee["eye"]), WOOKIEE_EYE), "body_size: a tall Wookiee's at %.2f m" % wookiee["eye"])
	_check(float(yoda["eye"]) < 0.7 and float(yoda["crouched_eye"]) < float(yoda["eye"]),
			"body_size: Yoda's at %.2f m, %.2f m crouched" % [yoda["eye"], yoda["crouched_eye"]])

	var straight := {"projectile": "bolt", "bolt_speed": 200.0, "bolt_life": 2.0, "bolt_gravity": 0.0}
	var dropping := {"projectile": "bolt", "bolt_speed": 200.0, "bolt_life": 2.0, "bolt_gravity": 1.0}
	for who: Array in [["a tall Wookiee", wookiee], ["a human", human], ["Yoda", yoda]]:
		var body: Dictionary = who[1]
		session._own = {"body": body}
		for crouched: bool in [false, true]:
			var posture := "%s, %s" % [who[0], "crouched" if crouched else "standing"]
			var eye := float(body["crouched_eye"] if crouched else body["eye"])
			for distance: float in [4.0, 60.0]:
				# Third person: the camera over the right shoulder, 3 m back.
				_shoot(session, client, camera, straight, false, crouched, distance,
						FEET + Vector3(0.7, eye + 0.7, 3.0), body, "third person, %s, a wall %.0f m off" % [posture, distance])
				# First person: the camera in the head, a little off the eyes
				# (bug report 234's Wookiee's camera 1.94 m up).
				_shoot(session, client, camera, dropping, true, crouched, distance,
						FEET + Vector3(0.0, eye - 0.1, -0.12), body,
						"first person, %s, a dropping bolt, a wall %.0f m off" % [posture, distance])

	session.free()
	print("shot_eye_height_test: %s" % ("all passed" if _failures == 0 else "%d failed" % _failures))
	quit(1 if _failures > 0 else 0)


# The reticle on a point of a wall `distance` ahead (a little to the left and
# above, so neither yaw nor pitch is level): the server's bolt along _aim's
# yaw and pitch must meet the wall there.
func _shoot(session: Object, client: FakeClient, camera: Camera3D, weapon: Dictionary, first_person: bool,
		crouched: bool, distance: float, camera_at: Vector3, body: Dictionary, what: String) -> void:
	session._weapons = [weapon]
	session._first_person = first_person
	client.presented = {"position": FEET, "crouched": crouched, "vehicle": -1, "seat": 0, "weapon": 0, "alive": true}
	client.wall_z = FEET.z - distance
	var reticle := Vector3(FEET.x - 0.3 * distance / 4.0, FEET.y + 0.6 + 0.05 * distance, client.wall_z)
	camera.global_position = camera_at
	camera.look_at(reticle, Vector3.UP)
	var aim: Vector2 = session._aim()
	var yaw := aim.x
	var pitch := aim.y
	var direction := Vector3(-sin(yaw) * cos(pitch), sin(pitch), -cos(yaw) * cos(pitch))  # (core aim_direction)
	var origin := FEET + Vector3.UP * float(body["crouched_eye"] if crouched else body["eye"])  # (core combat.cpp's shot)
	var velocity := direction * float(weapon["bolt_speed"])
	var g := float(weapon["bolt_gravity"]) * GameSession.WORLD_GRAVITY
	if velocity.z >= 0.0:
		_check(false, "%s: it fires away from the wall" % what)
		return
	var t := (client.wall_z - origin.z) / velocity.z
	var lands := origin + velocity * t + Vector3.DOWN * (0.5 * g * t * t)
	var off := lands - reticle
	_check(off.length() < 0.02, "%s: lands %.3f m from the reticle's point (%.3f m under it)" % [what, off.length(), -off.y])


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: " + what)
	else:
		print("ok: " + what)
