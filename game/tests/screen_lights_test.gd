# The status panel's screen lights (request 295; the owner's rules,
# 2026-12-25): hub_ui's triggers, from what the client already has.
# - Inventory: something new carried blinks (not the first look, not a stack
#   moved), and so do materials gained into the vault; an egg made (the Lab's) blinks the Datapad too.
# - Datapad: a companion's Mk perk pick waiting blinks slowly until picked; a
#   companion fallen keeps it lit until another is fielded or it's opened; a
#   slice asked of you blinks then stays lit; a structure's full hopper blinks
#   then stays lit, a condemned one blinks slowly; each only once; the
#   datapad opened puts out what waited for it (structure_alerts' cases).
# - Professions: an open perk choice (a tier reached, none of its perks
#   known, room in its pool) blinks slowly, the first look too, until opened
#   or none is open; a new tier reached blinks slowly until opened; a level up
#   blinks.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const HubUI = preload("res://scenes/hub_ui.gd")
const ScreenLights = preload("res://ui/screen_lights.gd")

var _failures := 0
var _started := false


class FakeClient:
	var inventory: Array = []
	var professions: Array = []

	var materials: Array = []
	var materials_rev := 0

	func get_inventory() -> Array:
		return inventory

	func get_materials() -> Array:
		return materials

	func get_materials_revision() -> int:
		return materials_rev

	func get_professions() -> Array:
		return professions

	func get_presented() -> Dictionary:
		return {"max_force": 0.0}


class FakeStore:
	func profession_level(xp: int) -> Dictionary:
		return {"level": maxi(1, xp / 100)}

	func get_perk_cap() -> int:
		return 2


func _check(ok: bool, what: String) -> void:
	if ok:
		print("ok   ", what)
	else:
		_failures += 1
		print("FAIL ", what)


func _near(a: float, b: float, tol := 0.05) -> bool:
	return absf(a - b) <= tol


func _process(_delta: float) -> bool:
	if not _started:
		_started = true
		_run()
	return false


func _run() -> void:
	var hub: Node = HubUI.new()
	var lights: ScreenLights = hub.screen_lights()
	var client := FakeClient.new()
	client.inventory = [{"id": 1, "def_id": "e11", "quantity": 1}]
	hub._watch_carried(client, {"inventory_rev": 1})
	_check(not lights.has("inventory", "new_item"), "I: the first look sets what's carried")
	client.inventory = [{"id": 1, "def_id": "e11", "quantity": 1}, {"id": 2, "def_id": "stimpack", "quantity": 3}]
	hub._watch_carried(client, {"inventory_rev": 1})
	_check(not lights.has("inventory", "new_item"), "I: nothing looked at while the revision holds")
	hub._watch_carried(client, {"inventory_rev": 2})
	_check(lights.has("inventory", "new_item"), "I: something new carried blinks")
	lights.clear_all()
	client.inventory = [{"id": 1, "def_id": "e11", "quantity": 1}, {"id": 3, "def_id": "stimpack", "quantity": 3}]
	hub._watch_carried(client, {"inventory_rev": 3})
	_check(not lights.has("inventory", "new_item"), "I: the same count again (a stack moved) doesn't")
	client.inventory.append({"id": 9, "def_id": "bio_creature_egg", "quantity": 1})
	hub._watch_carried(client, {"inventory_rev": 4})
	_check(lights.has("datapad", "lab") and lights.has("inventory", "new_item"), "P: an egg made (the Lab's) blinks, I too")
	lights.clear_all()
	# Gathered materials (request 304): the vault, empty at first.
	hub._watch_materials(client)
	client.materials_rev = 1
	hub._watch_materials(client)
	_check(not lights.has("inventory", "new_item"), "I: the vault's first look sets what's held")
	client.materials = [{"resource_id": "orveth_gas", "amount": 13.0}]
	client.materials_rev = 2
	hub._watch_materials(client)
	_check(lights.has("inventory", "new_item"), "I: the first material ever gathered blinks")
	lights.clear_all()
	client.materials = [{"resource_id": "orveth_gas", "amount": 9.0}]
	client.materials_rev = 3
	hub._watch_materials(client)
	_check(not lights.has("inventory", "new_item"), "I: materials spent don't")
	client.materials = [{"resource_id": "orveth_gas", "amount": 22.0}]
	client.materials_rev = 4
	hub._watch_materials(client)
	_check(lights.has("inventory", "new_item"), "I: more of one gathered blinks")
	lights.clear_all()
	hub.on_world_arrived()
	hub._watch_materials(client)
	_check(not lights.has("inventory", "new_item"), "I: a new world's first look at the vault doesn't")
	hub._watch_datapad({"companions": [{"id": 7, "mark": 2, "perks": PackedInt32Array([1])}], "companion_cooldown": 0.0,
			"active_companion": 7, "slice_jobs": []})
	_check(lights.has("datapad", "companion_perk"), "P: a companion's Mk perk pick waiting: slow blink")
	hub._watch_datapad({"companions": [{"id": 7, "mark": 2, "perks": PackedInt32Array([1, 2])}], "companion_cooldown": 30.0,
			"active_companion": 7, "slice_jobs": [{"id": 4}]})
	_check(not lights.has("datapad", "companion_perk"), "P: picked: the blink ends")
	_check(lights.has("datapad", "companion_down") and lights.state("datapad", 9999.0) == "lit", "P: a companion fallen: lit")
	_check(lights.has("datapad", "slice"), "P: a slice asked of you blinks")
	hub._watch_datapad({"companions": [], "companion_cooldown": 12.0, "active_companion": 0, "slice_jobs": [{"id": 4}]})
	_check(lights.has("datapad", "companion_down"), "P: still down while none is fielded")
	hub._watch_datapad({"companions": [], "companion_cooldown": 0.0, "active_companion": 8, "slice_jobs": [{"id": 4}]})
	_check(not lights.has("datapad", "companion_down"), "P: another fielded: out")
	hub._watch_datapad({"companions": [], "companion_cooldown": 40.0, "active_companion": 0, "slice_jobs": []})
	hub.screen_opened("datapad")
	_check(not lights.has("datapad", "companion_down") and not lights.has("datapad", "slice"), "P: the datapad opened puts it all out")
	var alerts: Dictionary = HubUI.structure_alerts([
		{"id": 1, "state": "condemned", "maintenance": 0.0},
		{"id": 2, "state": "normal", "maintenance": 10.0, "pool": 100.0},
		{"id": 3, "installation": true, "hopper_capacity": 500.0, "hopper": [{"amount": 300.0}, {"amount": 200.0}]},
		{"id": 4, "installation": true, "factory": true, "factory_schematic": "x", "factory_count": 10, "factory_made": 10},
		{"id": 5, "installation": true, "hopper_capacity": 500.0, "hopper": [{"amount": 10.0}], "maintenance": 10.0, "pool": 5000.0}])
	_check(alerts.keys() == ["1:condemned", "2:upkeep", "3:hopper", "4:factory"], "structures wanting attention: %s" % [alerts.keys()])
	hub._read_structure_alerts([{"id": 3, "installation": true, "hopper_capacity": 5.0, "hopper": [{"amount": 5.0}]}])
	_check(lights.has("datapad", "structure") and not lights.has("datapad", "condemned"), "P: a full hopper: blinks then lit")
	hub._read_structure_alerts([{"id": 3, "installation": true, "hopper_capacity": 5.0, "hopper": [{"amount": 5.0}]},
			{"id": 1, "state": "condemned"}])
	_check(lights.has("datapad", "condemned"), "P: a structure condemned: slow blink")
	lights.clear_all()
	hub._read_structure_alerts([{"id": 3, "installation": true, "hopper_capacity": 5.0, "hopper": [{"amount": 5.0}]},
			{"id": 1, "state": "condemned"}])
	_check(not lights.has("datapad", "structure") and not lights.has("datapad", "condemned"), "P: the same again: not again")
	# K.
	hub._store = FakeStore.new()
	hub._professions = [{"id": "rifleman", "name": "Rifleman", "pool": "combat", "perks": [
		{"id": "r5a", "level": 5}, {"id": "r5b", "level": 5}, {"id": "r25a", "level": 25}, {"id": "r25b", "level": 25}]},
		{"id": "pistol", "name": "Pistols", "pool": "combat", "perks": [{"id": "p5a", "level": 5}, {"id": "p5b", "level": 5}]}]
	client.professions = [{"id": "rifleman", "xp": 600, "perks": []}, {"id": "pistol", "xp": 100, "perks": []}]
	hub._watch_perk_choices(client)
	_check(lights.has("professions", "perk_choice") and not lights.has("professions", "tier"),
			"K: a perk choice open at the first look: slow blink (no tier news)")
	hub._report_opened(null, "professions")
	_check(not lights.has("professions", "perk_choice"), "K: opened: out")
	hub._watch_perk_choices(client)
	_check(not lights.has("professions", "perk_choice"), "K: the same choice: not again")
	client.professions = [{"id": "rifleman", "xp": 2600, "perks": []}, {"id": "pistol", "xp": 100, "perks": []}]
	hub._watch_perk_choices(client)
	_check(lights.has("professions", "tier") and lights.has("professions", "perk_choice"), "K: a new tier reached, a new choice open")
	client.professions = [{"id": "rifleman", "xp": 2600, "perks": ["r5a"]}, {"id": "pistol", "xp": 600, "perks": ["p5b"]}]
	hub._watch_perk_choices(client)
	_check(not lights.has("professions", "perk_choice") and lights.has("professions", "tier"),
			"K: the pool full (cap 2): no choice open, the blink ends; the tier's waits for the screen")
	lights.clear_all()
	hub._prof_levels = {}
	hub._check_profession_level_ups(client)
	client.professions = [{"id": "rifleman", "xp": 2700, "perks": ["r5a"]}, {"id": "pistol", "xp": 600, "perks": ["p5b"]}]
	hub._check_profession_level_ups(client)
	_check(lights.has("professions", "level_up"), "K: a level up blinks")
	hub.free()

	print("screen_lights_test: ", "FAILED %d" % _failures if _failures else "ok")
	quit(1 if _failures else 0)
