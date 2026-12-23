# Checks for the group HUD (game/ui/group_hud.gd), against a stand-in client:
# 1. Shown with a group or a roll or invite waiting; hidden with none, and
#    while a screen's up.
# 2. The roll keys answer the oldest roll still waiting on you (Need, Greed,
#    Pass), then the invite (Need's key accepts, Pass's declines; Greed's
#    leaves it be).
# 3. Drawn without errors: members (here with health, dead, elsewhere,
#    offline), rolls waiting and answered (one with augment sockets), an invite.
# Pass a path as the first user argument to save a screenshot.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const GroupHud = preload("res://ui/group_hud.gd")
const Settings = preload("res://ui/settings.gd")


class FakeClient:
	extends RefCounted
	var group := {}
	var sent: Array = []
	func get_group() -> Dictionary: return group
	func is_spawned() -> bool: return true
	func get_entity_id() -> int: return 4
	func get_presented() -> Dictionary: return {"health": 300.0, "alive": true}
	func get_max_health() -> float: return 400.0
	func get_remotes() -> Array:
		return [{"id": 5, "health": 100.0, "max_health": 400.0, "alive": true},
				{"id": 6, "health": 0.0, "max_health": 400.0, "alive": false}]
	func loot_roll(id: int, choice: String) -> void: sent.append(["roll", id, choice])
	func group_answer(accept: bool) -> void: sent.append(["invite", accept])
	func trip_answer(accept: bool) -> void: sent.append(["trip", accept])


var _hud: GroupHud
var _client: FakeClient
var _shot := ""
var _frames := 0


func _key_event(action: String) -> InputEventKey:
	var e := InputEventKey.new()
	e.physical_keycode = int(Settings.event_for(_hud.settings.bindings[action]).physical_keycode) as Key
	e.pressed = true
	return e


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var settings := Settings.new()
	for action: Array in Settings.ACTIONS:
		settings.bindings[action[0]] = action[2]
	settings.apply()
	var layer := CanvasLayer.new()
	root.add_child(layer)
	_hud = GroupHud.new(art)
	_hud.settings = settings
	_hud.catalog = [{"id": "wp_rifle_e11", "name": "E-11 Blaster Rifle", "kind": "weapon"}]
	layer.add_child(_hud)
	_client = FakeClient.new()

	# 1. Nothing to show: hidden.
	_hud.update(_client)
	assert(not _hud.visible)
	_client.group = {
		"leader": "Ahsoka",
		"members": [
			{"name": "Ahsoka", "where": "Tatooine", "entity": 5, "leader": true},
			{"name": "Me", "where": "Tatooine", "entity": 4, "leader": false},
			{"name": "Bossk", "where": "Tatooine", "entity": 6, "leader": false},
			{"name": "Cad", "where": "Naboo", "entity": 0, "leader": false},
			{"name": "Dengar", "where": "", "entity": 0, "leader": false},
		],
		"invite_from": "",
		"rolls": [
			{"id": 9, "def_id": "wp_rifle_e11", "grade": 2, "mark": 3, "seconds_left": 41.0, "choice": "", "from": "Womp Rat"},
			{"id": 7, "def_id": "wp_rifle_e11", "grade": 3, "mark": 3, "sockets": 2, "seconds_left": 12.0, "choice": "",
					"from": "Krayt"},
			{"id": 5, "def_id": "wp_rifle_e11", "grade": 1, "mark": 0, "seconds_left": 30.0, "choice": "greed", "from": "Rat"},
		],
	}
	_hud.update(_client)
	assert(_hud.visible)
	assert(is_equal_approx(float(_hud._health[5]), 0.25) and float(_hud._health[6]) < 0.0)
	assert(is_equal_approx(float(_hud._health[4]), 0.75))
	_hud.covered = true
	_hud.update(_client)
	assert(not _hud.visible)
	_hud.covered = false
	_hud.update(_client)

	# 2. The keys: the oldest still waiting (7, not 5: answered already).
	assert(_hud.handle_input(_key_event("roll_need"), _client))
	assert(_client.sent.back() == ["roll", 7, "need"], "sent: %s" % [_client.sent])
	(_client.group["rolls"][1] as Dictionary)["choice"] = "need"
	assert(_hud.handle_input(_key_event("roll_pass"), _client))
	assert(_client.sent.back() == ["roll", 9, "pass"])
	(_client.group["rolls"][0] as Dictionary)["choice"] = "pass"
	# Nothing waiting: the keys go by.
	assert(not _hud.handle_input(_key_event("roll_greed"), _client))
	# An invite: Need's key accepts, Pass's declines, Greed's leaves it.
	_client.group["invite_from"] = "Boba"
	assert(not _hud.handle_input(_key_event("roll_greed"), _client))
	assert(_hud.handle_input(_key_event("roll_need"), _client) and _client.sent.back() == ["invite", true])
	assert(_hud.handle_input(_key_event("roll_pass"), _client) and _client.sent.back() == ["invite", false])
	# A trip offered too (E1): answered before the invite.
	_client.group["trip_from"] = "Ahsoka"
	_client.group["trip"] = "Corellian Corvette"
	assert(_hud.handle_input(_key_event("roll_need"), _client) and _client.sent.back() == ["trip", true])
	assert(_hud.handle_input(_key_event("roll_pass"), _client) and _client.sent.back() == ["trip", false])
	assert(_hud._waiting_count() >= 2)
	# (Another key: not ours.)
	var other := InputEventKey.new()
	other.physical_keycode = KEY_W
	other.pressed = true
	assert(not _hud.handle_input(other, _client))

	# 3. Drawn with a roll waiting again, the answered ones, the trip and the invite.
	(_client.group["rolls"][1] as Dictionary)["choice"] = ""
	_hud.update(_client)


func _process(_delta: float) -> bool:
	_frames += 1
	_hud.update(_client)
	if _frames < 4:
		return false
	if _shot != "":
		var image := root.get_viewport().get_texture().get_image()
		image.save_png(_shot)
		print("saved ", _shot)
	print("group_hud_test: all passed")
	quit(0)
	return true
