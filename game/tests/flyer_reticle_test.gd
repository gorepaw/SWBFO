# A starfighter pilot's reticle (BattleUI._flyer_aim_point): where the guns'
# bolts go, steady from frame to frame (the owner, 2026-12-29: "sometimes the
# reticle like moves down and then snaps back"; a player's Dearic report:
# "The aiming reticle and the hostile reticle are in different places").
#  - In a city battle, a soldier on the ground coming and going from the
#    screen's middle (the reticle's aim candidate one frame, not the next)
#    moved it a tenth of the screen down and back each time: now it doesn't
#    move at all.
#  - In a space battle, an enemy ship coming and going from it moves it only
#    a little a frame, easing, never a jump.
#  - With the guns' aim assist holding a ship (city battle or space), the
#    reticle sits on it and on the point the bolts pass through at its
#    range, from the guns' muzzle (it was drawn from the ship's origin, under
#    and behind the muzzle: off by the eye point's offset over the range).
#  - Nothing held: on the bolts' line, FLYER_RETICLE_FAR out, turned or not.
#  - What the reticle names and marks is what's on the guns' line, not the
#    camera's middle (the Dearic report); a capital ship's system only where
#    that line meets its own shape, not just its box (admin report 356: "the
#    lasers justs seem to pass through they dont seem to collide").
#  - A bug report's context has the reticle's last jumps and its place up
#    to our death (admin report 360: "just before i died the reticle went
#    waaay off").
#   godot --headless --path game --script res://tests/flyer_reticle_test.gd
extends SceneTree

const BattleUI = preload("res://scenes/battle_ui.gd")
const ClientLists = preload("res://scenes/client_lists.gd")

const SHIP := Vector3(0, 60, 0)
const EYE := Vector3(0, 1.2, 1.5)   # the class's eye point: its guns' muzzle, over and ahead of its origin
const STEP := 1.0 / 60.0
const PX := 1080.0                  # pixels reckoned on a 1080-line screen


class StubClient:
	extends RefCounted
	var match := {}
	var status := {"pvp_side": 2, "assist_target": 0}
	var remotes: Array = []
	var vehicles: Array = []
	func get_match() -> Dictionary:
		return match
	func get_player_status() -> Dictionary:
		return status
	func get_field() -> Dictionary:
		return {}
	func get_remotes() -> Array:
		return remotes
	func get_vehicles() -> Array:
		return vehicles
	func get_vehicle_labels() -> PackedStringArray:
		return PackedStringArray(["Vulture Droid", "Droid Tri-Fighter"])
	func get_entity_id() -> int:
		return 1
	func is_allied(a: int, b: int) -> bool:
		return a == b
	func raycast(_from: Vector3, _to: Vector3) -> float:
		return -1.0
	func get_vendors() -> Array:
		return []
	func get_quartermasters() -> Array:
		return []
	func get_quest_npcs() -> Array:
		return []
	func get_workbenches() -> Array:
		return []
	func get_recruiters() -> Array:
		return []
	func get_mission_terminals() -> Array:
		return []


# A client whose world's ray strikes `part` (a destructible's index, -1 the
# hull's plain plating) `t` of the way, or nothing (part -2).
class PartClient:
	extends StubClient
	var part := -2
	var t := 0.5
	func raycast_part(_from: Vector3, _to: Vector3) -> Dictionary:
		return {} if part == -2 else {"t": t, "part": part}


class StubVehicles:
	extends RefCounted
	var classes: Array = []
	func class_of(index: int) -> Dictionary:
		return classes[index] if index >= 0 and index < classes.size() else {}


var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


func _fighter() -> Dictionary:
	return {"kind": "flyer", "eye": EYE, "yaw_min": -0.26, "yaw_max": 0.26, "pitch_min": -0.09, "pitch_max": 0.09,
			"bounds_min": Vector3(-3, -1, -4), "bounds_max": Vector3(3, 1.5, 4)}


# The chase camera as game_session places it behind and over a flyer.
func _chase(camera: Camera3D, yaw: float) -> void:
	var look := Basis(Vector3.UP, yaw)
	var pivot := SHIP + Vector3.UP * 2.5
	camera.global_position = pivot + look * Vector3(0, 0.3, 10.0)
	camera.look_at(pivot + look * Vector3(0, 0, -10), Vector3.UP)


func _ui(client: StubClient) -> BattleUI:
	var ui := BattleUI.new()
	ui.driving = _fighter()
	var vehicles := StubVehicles.new()
	vehicles.classes = [_fighter(), _fighter()]
	ui.vehicles_ref = vehicles
	ui.pilot_aim = Vector2(0, 0)
	return ui


func _own(yaw := 0.0) -> Dictionary:
	return {"position": SHIP, "yaw": yaw, "pitch": 0.0, "seat": 0}


# One HUD frame as _update_bf2_hud has it: the reticle (from last frame's
# aim candidate), then what the reticle's on this frame. Its screen spot, px.
func _frame(ui: BattleUI, client: StubClient, camera: Camera3D, own: Dictionary) -> Vector2:
	ClientLists.next_step()
	var at := ui._flyer_aim_point(own, camera, client, STEP)
	ui._aimed = ui._aimed_at(client, camera, ui._aim_candidates(client, 0, camera), ui._gun_from, ui._gun_dir)
	var view := camera.get_viewport().get_visible_rect().size
	return Vector2(at.x * view.x, at.y * view.y) * (PX / view.y)


func _screen(camera: Camera3D, point: Vector3) -> Vector2:
	var view := camera.get_viewport().get_visible_rect().size
	return camera.unproject_position(point) * (PX / view.y)


# Where the guns' bolts leave from and go (core vehicle_muzzle, vehicle_aim).
func _muzzle(yaw := 0.0) -> Vector3:
	return SHIP + Basis(Vector3.UP, yaw + PI) * EYE


func _gun_dir(yaw := 0.0) -> Vector3:
	return Vector3(-sin(yaw), 0, -cos(yaw))


func _steadiness(name: String, ui: BattleUI, client: StubClient, camera: Camera3D, toggle: Callable,
		key: String, worst_allowed: float) -> void:
	var last := Vector2.INF
	var worst := 0.0
	var aimed := 0
	for i in 120:
		toggle.call(i)
		var p := _frame(ui, client, camera, _own())
		if str(ui._aimed.get("key", "")) == key:
			aimed += 1
		if last.is_finite():
			worst = maxf(worst, p.distance_to(last))
		last = p
	_check(aimed > 20 and aimed < 100, "%s: the reticle's aim candidate came and went (%d of 120 frames)" % [name, aimed])
	_check(worst <= worst_allowed, "%s: the reticle moved at most %.2f px a frame (<= %.1f)" % [name, worst, worst_allowed])


func _run() -> void:
	var camera := Camera3D.new()
	camera.fov = 65
	root.add_child(camera)
	_chase(camera, 0.0)
	var forward := -camera.global_basis.z
	var right := camera.global_basis.x

	# A city battle: an enemy soldier on the ground ahead, 90 m down the
	# guns' line, walking in and out of the reticle's cone.
	var city := StubClient.new()
	var ui := _ui(city)
	var soldier := {"id": 5, "alive": true, "look": 0, "actor_kind": 0, "team": 0, "pvp_side": 0, "name": "B1",
			"health": 100.0, "max_health": 100.0, "level": 0, "position": Vector3.ZERO}
	city.remotes = [soldier]
	var walk := func(i: int) -> void:
		var side := 2.0 if int(i / 3.0) % 2 == 0 else 4.0
		soldier["position"] = _muzzle() + _gun_dir() * 90.0 + right * side - Vector3.UP * 1.1
	_steadiness("city battle, a soldier under the reticle", ui, city, camera, walk, "e5", 0.01)
	# (What it was: the reticle drawn from the ship's origin as far out as the
	# soldier, then 600 m out, each time he came and went.)
	var to_soldier := SHIP.distance_to(soldier["position"])
	var old_near := _screen(camera, SHIP + _gun_dir() * clampf(to_soldier, 30.0, 2000.0))
	var old_far := _screen(camera, SHIP + _gun_dir() * 600.0)
	print("      (before: %.0f px down and back each time, at %.0f m)" % [old_near.y - old_far.y, to_soldier])
	ui.free()

	# A space battle: an enemy ship 80 m out, in and out of the cone.
	var space := StubClient.new()
	space.match = {"phase": 1}
	ui = _ui(space)
	var ship := {"id": 7, "vehicle": 0, "alive": true, "driver": 9, "team": 1, "health": 100.0, "max_health": 100.0,
			"position": Vector3.ZERO, "grounded": false}
	space.vehicles = [ship]
	var weave := func(i: int) -> void:
		var side := 2.0 if int(i / 3.0) % 2 == 0 else 6.0
		ship["position"] = _muzzle() + _gun_dir() * 80.0 + right * side
	_steadiness("space battle, a ship in and out of the reticle", ui, space, camera, weave, "v7", 4.0)
	ui.free()

	# The guns' aim assist holding a ship 120 m down their line: the reticle
	# on it, and on where the bolts pass at that range.
	for battle: String in ["city battle", "space battle"]:
		var client := StubClient.new()
		if battle == "space battle":
			client.match = {"phase": 1}
		client.status["assist_target"] = 7
		ui = _ui(client)
		var held := {"id": 7, "vehicle": 1, "alive": true, "driver": 9, "team": 1, "health": 100.0,
				"max_health": 100.0, "grounded": false,
				"position": _muzzle() + _gun_dir() * 120.0 - Vector3.UP * 0.25}  # (its middle 0.25 m over it)
		client.vehicles = [held]
		var p := Vector2.ZERO
		for i in 90:
			p = _frame(ui, client, camera, _own())
		var bolts := _screen(camera, _muzzle() + _gun_dir() * 120.0)
		var old := _screen(camera, SHIP + _gun_dir() * 120.0)
		_check(p.distance_to(bolts) < 0.5, "%s, the guns holding a ship: the reticle on the bolts' path at its range (%.2f px off; from the ship's origin it was %.1f px)"
				% [battle, p.distance_to(bolts), old.distance_to(bolts)])
		ui.free()

	# Nothing held, turned 0.15 rad off the nose (within the guns' limits):
	# on their line, 600 m out.
	var empty := StubClient.new()
	ui = _ui(empty)
	ui.pilot_aim = Vector2(0.15, 0)
	_chase(camera, 0.15)
	var p := Vector2.ZERO
	for i in 10:
		p = _frame(ui, empty, camera, _own())
	var far := _screen(camera, _muzzle() + _gun_dir(0.15) * BattleUI.FLYER_RETICLE_FAR)
	_check(p.distance_to(far) < 0.5, "nothing held, turned: on the guns' line, far out (%.2f px off)" % p.distance_to(far))
	ui.free()

	# The Dearic report ("The aiming reticle and the hostile reticle are in
	# different places"): the look turned 0.2 rad off the nose, the camera
	# still behind it, an enemy ship 120 m down the guns' line is what the
	# reticle names and marks (it was the camera's middle, 24 m off).
	var turned := StubClient.new()
	turned.match = {"phase": 1}
	ui = _ui(turned)
	ui.pilot_aim = Vector2(0.2, 0)
	_chase(camera, 0.0)
	var foe := {"id": 8, "vehicle": 0, "alive": true, "driver": 9, "team": 1, "health": 100.0, "max_health": 100.0,
			"position": _muzzle() + _gun_dir(0.2) * 120.0, "grounded": false}
	turned.vehicles = [foe]
	for i in 3:
		_frame(ui, turned, camera, _own())
	_check(str(ui._aimed.get("key", "")) == "v8", "the guns turned: the ship on their line is the one named (%s)" % str(ui._aimed.get("key", "")))
	var camera_aimed := ui._aimed_at(turned, camera, ui._aim_candidates(turned, 0, camera))
	_check(camera_aimed.is_empty(), "(down the camera's middle it isn't)")
	ui.free()

	# Admin report 356 ("the lasers justs seem to pass through"): a capital
	# ship's Sensors, its box 34 m across round a smaller dish, named only
	# where the guns' ray meets the Sensors' own shape first.
	var parts := PartClient.new()
	parts.match = {"phase": 1}
	ui = _ui(parts)
	_chase(camera, 0.0)
	for i in 2:
		_frame(ui, parts, camera, _own())
	var sensors := {"key": "c55", "name": "Sensors", "at": _muzzle() + _gun_dir() * 300.0, "team": 2,
			"friend": false, "hostile": true, "peaceful": false, "health": 64000.0, "max_health": 64000.0,
			"range": 1400.0, "margin": 65.0, "box": Vector3(17, 12, 17), "part": true,
			"center": _muzzle() + _gun_dir() * 300.0, "half": Vector3(17, 12, 17), "shield": 0.9}
	parts.part = 55
	parts.t = 290.0 / BattleUI.PART_RAY_REACH
	var on := ui._aimed_at(parts, camera, [sensors], ui._gun_from, ui._gun_dir)
	_check(str(on.get("key", "")) == "c55", "the guns' ray on the Sensors' dish: named")
	_check(on.has("at") and absf((on["at"] as Vector3).distance_to(ui._gun_from) - 290.0) < 0.5,
			"and its spot where the ray strikes it (%.1f m)" % ((on.get("at", Vector3.ZERO) as Vector3).distance_to(ui._gun_from)))
	parts.part = -2
	_check(ui._aimed_at(parts, camera, [sensors], ui._gun_from, ui._gun_dir).is_empty(),
			"through its box's empty corner, striking nothing: not named")
	parts.part = 54
	_check(ui._aimed_at(parts, camera, [sensors], ui._gun_from, ui._gun_dir).is_empty(),
			"striking the hull under it first: not named")
	ui.free()

	# Admin report 360: a bug report's context carries the reticle's last
	# jumps and where it was up to our death.
	ui = _ui(empty)
	ui.driving = {}
	var foot := {"seat": 0}
	ui._note_reticle(Vector2(0.5, 0.5), foot, 0.6)
	ui._note_reticle(Vector2(0.5, 0.9), foot, 0.6)
	ui._note_reticle_death()
	var trail: String = ui.aim_trail()
	print("  ", trail)
	_check(trail.contains("(0.50, 0.50) -> (0.50, 0.90) on foot"), "the context names the reticle's jump")
	_check(trail.contains("up to our death") and trail.contains("reticle now not shown"), "and where it was up to our death")
	ui.free()


var _frames := 0


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 1:
		_run()  # (in the tree by now: the camera's place is read)
	print("flyer_reticle_test: ", "all passed" if _failed == 0 else "%d failed" % _failed)
	quit(1 if _failed > 0 else 0)
	return true
