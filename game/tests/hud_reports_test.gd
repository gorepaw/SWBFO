# The HUD bug reports of 2026-12-19: what the reticle names in the world
# (BattleUI._aim_candidates) and the map's zoom steps.
#  - 131/132: a companion's health shows, an ally's blue (friend), red only
#    when its owner may fight us;
#  - 124: a soldier is named further off than TARGET_RANGE on foot;
#  - 126: a driven vehicle is named and read as itself (its health), its
#    driver not;
#  - 107: the map zooms in more than four steps.
#   godot --headless --path game --script res://tests/hud_reports_test.gd
extends SceneTree

const BattleUI = preload("res://scenes/battle_ui.gd")
const WorldMapScreen = preload("res://ui/world_map_screen.gd")


class StubClient:
	extends RefCounted
	var remotes: Array = []
	var vehicles: Array = []
	var field := {}
	func get_match() -> Dictionary:
		return {}
	func get_player_status() -> Dictionary:
		return {"pvp_side": 2}
	func get_field() -> Dictionary:
		return field
	func get_remotes() -> Array:
		return remotes
	func get_vehicles() -> Array:
		return vehicles
	func get_vehicle_classes() -> Array:
		return [{"label": "AAT"}]
	func get_entity_id() -> int:
		return 1
	func is_allied(a: int, b: int) -> bool:
		return a == b
	func raycast(_from: Vector3, _to: Vector3) -> float:
		return -1.0


var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


static func _remote(id: int, at: Vector3, kind: int, side := -1, name := "") -> Dictionary:
	return {"id": id, "alive": true, "look": 0, "actor_kind": kind, "position": at, "team": 0, "pvp_side": side,
			"name": name if name != "" else "r%d" % id, "health": 50.0, "max_health": 100.0, "level": 0}


func _by_key(candidates: Array, key: String) -> Dictionary:
	for c: Dictionary in candidates:
		if str(c["key"]) == key:
			return c
	return {}


func _run() -> void:
	var camera := Camera3D.new()
	root.add_child(camera)
	camera.look_at_from_position(Vector3(0, 1.7, 0), Vector3(0, 1.7, -10))
	var ui := BattleUI.new()
	var client := StubClient.new()
	client.remotes = [
		_remote(10, Vector3(0, 0, -8), 2),            # our companion
		_remote(11, Vector3(1, 0, -8), 2),            # a foe's
		_remote(12, Vector3(0, 0, -250), 0, 0, "Rhet Balor"),  # a bot of another side, far off
		_remote(13, Vector3(-2, 0, -20), 0, 0, "Driver"),      # driving the AAT
	]
	client.field = {"companions": {10: 1, 11: 99}, "hostile_companions": PackedInt64Array([11])}
	client.vehicles = [{"id": 40, "vehicle": 0, "position": Vector3(-2, 0, -20), "alive": true, "driver": 13,
			"gunners": [], "health": 300.0, "max_health": 1200.0, "team": 0}]
	var got: Array = ui._aim_candidates(client, 0, camera)

	var own := _by_key(got, "e10")
	_check(bool(own.get("friend", false)) and not bool(own.get("hostile", true)) and bool(own.get("vitals", false)),
			"our companion: a friend, not hostile, its health shown (%s)" % [own])
	var foe := _by_key(got, "e11")
	_check(bool(foe.get("hostile", false)) and not bool(foe.get("friend", true)), "a foe's companion: hostile (%s)" % [foe])
	var bot := _by_key(got, "e12")
	_check(not bot.is_empty() and float(bot.get("range", 0.0)) > 250.0, "a soldier 250 m off is named on foot (%s)" % [bot])
	_check(_by_key(got, "e13").is_empty(), "a vehicle's driver isn't a candidate of their own")
	var tank := _by_key(got, "v40")
	_check(str(tank.get("name", "")) == "AAT  (Driver)" and float(tank.get("health", 0.0)) == 300.0
			and float(tank.get("max_health", 0.0)) == 1200.0 and bool(tank.get("hostile", false)),
			"the AAT is named, its health its own, hostile (%s)" % [tank])

	# In a starfighter: no extra reach, nor the world's vehicles (its guns
	# are laid by what the reticle's on).
	ui.driving = {"kind": "flyer"}
	got = ui._aim_candidates(client, 0, camera)
	_check(_by_key(got, "e12").is_empty() and _by_key(got, "v40").is_empty(),
			"flying: no long reach, no world vehicles")
	ui.free()

	var map := WorldMapScreen.new()
	_check(map._zooms().size() >= 7, "the town's map zooms in %d steps" % map._zooms().size())
	map.planet = {"left_x": 8192.0, "right_x": -8192.0, "top_z": 8192.0, "bottom_z": -8192.0}
	var zooms: Array = map._zooms()
	_check(zooms.size() >= 9 and float(zooms[-1]) == 16384.0, "then the planet's in more, all of it last (%s)" % [zooms])
	var rising := true
	for i in range(1, zooms.size()):
		rising = rising and float(zooms[i]) > float(zooms[i - 1])
	_check(rising, "each step wider than the last")
	map.free()


var _frames := 0


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 1:
		_run()  # (in the tree by now: the camera's place is read)
	print("hud_reports_test: ", "all passed" if _failed == 0 else "%d failed" % _failed)
	quit(1 if _failed > 0 else 0)
	return true
