# The Free Camera key (admin report 363): detached, the mouse orbits and the
# wheel zooms the view while the look and the aim sent stay as they were and
# nothing else is sent; the key again, or dying, getting on a ride, a loading
# screen or another world, puts the view back.
#
#   tools/test/run_gd_tests.sh free_camera_test
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const Settings = preload("res://ui/settings.gd")
const FreeCamera = preload("res://scenes/free_camera.gd")


class FakeClient extends RefCounted:
	var alive := true
	var riding := -1
	var generation := 0
	var wall := 2.0  # m: nothing nearer than this is in the camera's way

	func is_spawned() -> bool:
		return true

	func get_presented() -> Dictionary:
		return {"vehicle": riding, "position": Vector3.ZERO, "team": 0, "alive": alive}

	func get_match() -> Dictionary:
		return {}

	func get_entity_id() -> int:
		return 7

	func get_generation() -> int:
		return generation

	func raycast(_from: Vector3, _to: Vector3) -> float:
		return -1.0

	func get_view_floor(_x: float, _z: float, _below: float) -> float:
		return 0.0


var failures: Array[String] = []


func check(ok: bool, why: String) -> void:
	if not ok:
		failures.append(why)


func press(session: Node, action: String) -> bool:
	var event := InputEventAction.new()
	event.action = action
	event.pressed = true
	return session.call("_free_camera_input", event, false)


# A keyboard key down, as it reaches the session.
func key(session: Node, code: Key) -> bool:
	var event := InputEventKey.new()
	event.physical_keycode = code
	event.pressed = true
	return session.call("_free_camera_input", event, false)


func wheel(session: Node, button: MouseButton, times: int) -> void:
	for i in times:
		var event := InputEventMouseButton.new()
		event.button_index = button
		event.pressed = true
		session.call("_free_camera_input", event, false)


func _initialize() -> void:
	var settings := Settings.new()
	check(settings.bindings["free_camera"] == KEY_O, "the default key isn't O")
	for action: Array in Settings.ACTIONS:
		check(action[0] == "free_camera" or typeof(action[2]) != TYPE_INT or action[2] != KEY_O,
				"%s is on O too" % action[0])
		if not InputMap.has_action(action[0]):
			InputMap.add_action(action[0])

	var session := GameSession.new()
	var client := FakeClient.new()
	var camera := Camera3D.new()
	var view := Transform3D(Basis(Vector3.UP, 0.4), Vector3(0.7, 1.9, 4.5))
	camera.transform = view
	session.set("_client", client)
	session.set("_camera", camera)
	session.set("_settings", settings)
	session.set("_mouse_captured", true)
	session.set("_yaw", 0.4)
	session.set("_pitch", -0.2)
	session.set("_sent_aim", Vector2(0.45, -0.15))
	var free: FreeCamera = session.get("_free_cam")

	# Not detached: keys and the mouse are the game's.
	check(not key(session, KEY_R), "a key taken while attached")

	check(press(session, "free_camera") and free.on, "the key didn't detach")
	var motion := InputEventMouseMotion.new()
	motion.relative = Vector2(PI / GameSession.MOUSE_SENSITIVITY, -100)  # half a turn round: the face
	check(session.call("_free_camera_input", motion, false), "the mouse not taken")
	check(absf(angle_difference(free.yaw, 0.4 + PI)) < 0.01, "didn't orbit to the front: %f" % free.yaw)
	check(session.get("_yaw") == 0.4 and session.get("_pitch") == -0.2, "the look turned with the orbit")
	var sent: Dictionary = session.call("_controls")
	check(sent["yaw"] == Vector2(0.45, -0.15).x and sent["pitch"] == Vector2(0.45, -0.15).y, "the aim moved: %s" % sent)
	for key in ["fire", "forward", "right", "jump", "use", "secondary", "reload"]:
		check(not sent.has(key), "sent %s while detached" % key)
	check(key(session, KEY_R) and key(session, KEY_E) and key(session, KEY_V), "a key got through while detached")
	check(not key(session, KEY_ENTER), "the chat's Enter taken")

	session.call("_update_camera", Vector3.ZERO, 0.016)
	var pivot: Vector3 = session.call("_camera_pivot", Vector3.ZERO)
	check(absf(camera.position.distance_to(pivot) - GameSession.CAMERA_DISTANCE) < 0.01, "not at its distance")
	check(camera.position.z < -3.0, "not in front of the character: %s" % camera.position)
	check((-camera.basis.z).dot((pivot - camera.position).normalized()) > 0.999, "not looking at the character")

	wheel(session, MOUSE_BUTTON_WHEEL_DOWN, 30)
	check(is_equal_approx(free.distance, FreeCamera.MAX_DISTANCE), "wheel out: %f" % free.distance)
	wheel(session, MOUSE_BUTTON_WHEEL_UP, 60)
	check(is_equal_approx(free.distance, FreeCamera.MIN_DISTANCE), "wheel in: %f" % free.distance)

	check(press(session, "free_camera") and not free.on, "the key didn't attach")
	check(camera.transform.is_equal_approx(view), "the view not put back")
	check(session.get("_yaw") == 0.4 and session.get("_pitch") == -0.2, "the look changed")
	check(session.get("_wait_fire_release"), "a held click would fire")

	# Ends by itself: dead, on a ride, a loading screen, another world.
	for case in ["dead", "ride", "loading", "world"]:
		press(session, "free_camera")
		check(free.on and not session.call("_free_camera_over"), "%s: over at once" % case)
		client.alive = case != "dead"
		client.riding = 0 if case == "ride" else -1
		client.generation = 1 if case == "world" else 0
		session.set("_travel_up", case == "loading")
		check(session.call("_free_camera_over"), "%s didn't end it" % case)
		session.call("_end_free_camera")
		check(camera.transform.is_equal_approx(view), "%s: the view not put back" % case)
		client.alive = true
		client.riding = -1
		client.generation = 0
		session.set("_travel_up", false)

	# Dead, it doesn't detach.
	client.alive = false
	press(session, "free_camera")
	check(not free.on, "detached while dead")

	for why in failures:
		printerr("FAIL: ", why)
	if failures.is_empty():
		print("free_camera_test: all passed")
	camera.free()
	session.free()
	quit(0 if failures.is_empty() else 1)
