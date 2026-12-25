# The third-person camera in tight spaces (admin report 284: "3rd person can
# be rough in caves and buildings", the Darklighter cave's screen all rock,
# the camera 22 m from the feet with a 4.5 m boom). GameSession._boom_position
# with a fake client's collision (axis-aligned walls) and view floor:
# - nothing in the way: exactly where it always was (pivot + the boom);
# - a wall behind: pulled in short of it, at once; let out slowly after;
# - a wall's edge only a sphere would meet (the boom's one ray slips by it):
#   pulled in too;
# - in a cave, the view floor there the terrain's surface over the cave (no
#   floor under the head: a seam, behind a wall): not lifted up through the
#   ceiling to it, as the camera was;
# - in the open, a hillside's view floor over the head lifts it as before,
#   and so does the ground under it when it dips (looking up);
# - shots still land under the reticle with the camera pulled in (_aim from
#   the moved camera, the server's bolt from 1.6 m).
#   godot --path game --script res://tests/camera_boom_test.gd
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const CameraBoom = preload("res://scenes/camera_boom.gd")

const FEET := Vector3(10.0, 50.0, -20.0)


# Collision as the client's raycast sees it: rectangles across an axis
# ({"axis": 0|1|2, "at": c, "min": Vector3, "max": Vector3}); a view floor.
class FakeClient:
	extends RefCounted
	var presented := {}
	var walls: Array = []
	var floor_y := -1000.0

	func is_spawned() -> bool:
		return true

	func get_presented() -> Dictionary:
		return presented

	func get_entity_id() -> int:
		return 1

	func get_remotes() -> Array:
		return []

	func get_view_floor(_x: float, _z: float, _below: float) -> float:
		return floor_y

	func raycast(a: Vector3, b: Vector3) -> float:
		var best := -1.0
		for wall: Dictionary in walls:
			var axis := int(wall["axis"])
			var span := b[axis] - a[axis]
			if absf(span) < 1e-9:
				continue
			var t := (float(wall["at"]) - a[axis]) / span
			if t < 0.0 or t > 1.0 or (best >= 0.0 and t >= best):
				continue
			var p := a.lerp(b, t)
			var low: Vector3 = wall["min"]
			var high: Vector3 = wall["max"]
			var inside := true
			for k in 3:
				if k != axis and (p[k] < low[k] or p[k] > high[k]):
					inside = false
			if inside:
				best = t
		return best


static func _wall(axis: int, at: float, low := Vector3(-1e5, -1e5, -1e5), high := Vector3(1e5, 1e5, 1e5)) -> Dictionary:
	return {"axis": axis, "at": at, "min": low, "max": high}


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
	client.presented = {"position": FEET, "crouched": false, "vehicle": -1, "seat": 0, "weapon": 0, "alive": true}
	var pivot: Vector3 = session._camera_pivot(FEET)
	var basis := Basis.IDENTITY  # (facing -z, level: the boom goes back along +z)
	var boom := Vector3(GameSession.CAMERA_SHOULDER, 0.3, GameSession.CAMERA_DISTANCE)
	var dt := 1.0 / 60.0

	# Nothing in the way: where it always was.
	var free: Vector3 = session._boom_position(pivot, basis, dt)
	_check(free.is_equal_approx(pivot + basis * boom), "unobstructed, the camera's where it always was (%s, %s wanted)" % [
			free, pivot + basis * boom])
	var turned := Basis(Vector3.UP, 0.8) * Basis(Vector3.RIGHT, -0.4)
	var free_turned: Vector3 = session._boom_position(pivot, turned, dt)
	_check(free_turned.is_equal_approx(pivot + turned * boom), "unobstructed, turned and looking down, too (%s, %s wanted)" % [
			free_turned, pivot + turned * boom])

	# A wall 2 m behind the pivot: in front of it at once.
	client.walls = [_wall(2, pivot.z + 2.0)]
	var walled: Vector3 = session._boom_position(pivot, basis, dt)
	_check(walled.z <= pivot.z + 2.0 - 0.2 and walled.z > pivot.z + 1.0,
			"a wall 2 m behind: pulled in short of it at once (%.2f m behind the pivot)" % (walled.z - pivot.z))
	_check(is_equal_approx(session._camera_distance, GameSession.CAMERA_DISTANCE * session._boom_fraction),
			"the bug report's distance is the boom let out (%.2f)" % session._camera_distance)
	var aimed_in := _shot_lands(session, client, camera, pivot, basis, walled)
	_check(aimed_in < 0.02, "pulled in, a shot still lands under the reticle (%.3f m off)" % aimed_in)
	# The wall gone: let out over a few frames, not at once.
	client.walls = []
	var first: Vector3 = session._boom_position(pivot, basis, dt)
	_check(first.z < pivot.z + boom.z - 0.5 and first.z > walled.z,
			"the wall gone, it eases out (%.2f m back after a frame)" % (first.z - pivot.z))
	for i in 120:
		session._boom_position(pivot, basis, dt)
	_check(session._boom_position(pivot, basis, dt).is_equal_approx(pivot + basis * boom), "and is all the way out in 2 s")
	var aimed_free := _shot_lands(session, client, camera, pivot, basis, pivot + basis * boom)
	_check(aimed_free < 0.02, "out again, a shot lands under the reticle (%.3f m off)" % aimed_free)

	# A doorway's edge 15 cm right of the boom's end, a little in front of
	# it: its one ray slips past.
	var spot := pivot + basis * boom
	client.walls = [_wall(2, spot.z - 0.2, Vector3(spot.x + 0.15, -1e5, -1e5), Vector3(1e5, 1e5, 1e5))]
	_check(client.raycast(pivot, spot) < 0.0, "(the boom's own ray misses the edge)")
	var edged: Vector3 = session._boom_position(pivot, basis, dt)
	_check(edged.z < spot.z - 0.3, "a wall's edge beside the boom's end pulls it in too (%.2f m back)" % (edged.z - pivot.z))
	client.walls = []
	for i in 300:
		session._boom_position(pivot, basis, dt)

	# In a cave: the terrain's surface 18 m over the head is the view floor
	# there (nothing under the head at that spot), and the cave's ceiling
	# 1.2 m over the head. Not lifted through it.
	client.floor_y = FEET.y + 18.0
	client.walls = [_wall(1, pivot.y + 1.2)]
	var cave: Vector3 = session._boom_position(pivot, basis, dt)
	_check(cave.is_equal_approx(pivot + basis * boom) and cave.distance_to(FEET) < 5.0,
			"in a cave, not lifted through its ceiling to the terrain over it (%.2f m from the feet)" % cave.distance_to(FEET))
	# In the open (nothing over the head), a hillside behind over the head:
	# lifted over it, as before.
	client.walls = []
	client.floor_y = pivot.y + 1.0
	var hill: Vector3 = session._boom_position(pivot, basis, dt)
	_check(is_equal_approx(hill.y, pivot.y + 1.4), "in the open, a hillside over the head still lifts it (%.2f over the pivot)" % (
			hill.y - pivot.y))
	# Looking up, the camera dips into the ground under it: lifted over it.
	client.floor_y = FEET.y
	var up := Basis(Vector3.RIGHT, 0.55)
	var dipped := pivot + up * boom
	var looked_up: Vector3 = session._boom_position(pivot, up, dt)
	_check(dipped.y < FEET.y + 0.4 and is_equal_approx(looked_up.y, FEET.y + 0.4),
			"looking up, the ground under it lifts it as before (%.2f over the feet)" % (looked_up.y - FEET.y))

	# CameraBoom on its own: in at once, out slowly; a covered floor over the
	# head, or none, never lifts.
	_check(is_equal_approx(CameraBoom.follow(1.0, 0.3, dt), 0.3), "follow: in at once")
	_check(CameraBoom.follow(0.3, 1.0, dt) < 0.4, "follow: out slowly")
	_check(is_equal_approx(CameraBoom.lift(1.0, 20.0, 2.0, 0.4, true), 1.0), "lift: a covered floor over the head doesn't")
	_check(is_equal_approx(CameraBoom.lift(1.0, 20.0, 2.0, 0.4, false), 20.4), "lift: an open one does")
	_check(is_equal_approx(CameraBoom.lift(1.0, NAN, 2.0, 0.4, false), 1.0), "lift: no floor doesn't")
	_check(is_equal_approx(CameraBoom.fraction(4.0, 4.0), 1.0) and CameraBoom.fraction(0.1, 4.0) >= CameraBoom.MIN_FRACTION,
			"fraction: all of it free is all of it; never under the least")

	session.free()
	print("camera_boom_test: %s" % ("all passed" if _failures == 0 else "%d failed" % _failures))
	quit(1 if _failures > 0 else 0)


# Where the server's bolt (from 1.6 m over the feet along _aim's yaw and
# pitch) meets a wall 30 m ahead, from what's under the reticle (the camera
# at `at`, looking as _update_camera has it), in m off.
func _shot_lands(session: Object, client: FakeClient, camera: Camera3D, pivot: Vector3, basis: Basis, at: Vector3) -> float:
	var walls_were: Array = client.walls
	var ahead := FEET.z - 30.0
	client.walls = walls_were + [_wall(2, ahead)]
	session._weapons = [{"projectile": "bolt", "bolt_speed": 200.0, "bolt_life": 2.0, "bolt_gravity": 0.0}]
	session._first_person = false
	camera.global_position = at
	camera.look_at(pivot + basis * Vector3(GameSession.CAMERA_SHOULDER, 0, -10), Vector3.UP)
	var forward := -camera.global_basis.z
	var reticle := at + forward * ((ahead - at.z) / forward.z)
	var aim: Vector2 = session._aim()
	var direction := Vector3(-sin(aim.x) * cos(aim.y), sin(aim.y), -cos(aim.x) * cos(aim.y))  # (core aim_direction)
	var origin := FEET + Vector3.UP * GameSession.shot_eye_height(false)
	var lands := origin + direction * ((ahead - origin.z) / direction.z)
	client.walls = walls_were
	return lands.distance_to(reticle)


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: " + what)
	else:
		print("ok: " + what)
