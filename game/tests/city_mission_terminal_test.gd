# A player city's mission terminals (docs/HOUSING.md, Civic structures;
# game/scenes/hub_ui.gd at_mission_terminal): decor whose item's Terminal
# is "mission" or "mission_<kind>" is a mission terminal in reach, named as
# its item, of its kind (general for "mission"), carrying its structure and
# piece for use_city_mission_terminal; out of its 3 m, or a floor up, it
# isn't; and a town's terminal is found as before.
extends SceneTree

const HubUIScript = preload("res://scenes/hub_ui.gd")

const CATALOG := [
	{"id": "decor_city_mission_terminal_scout", "name": "Scout Terminal", "kind": "decor", "terminal": "mission_scout", "container": 0},
	{"id": "decor_city_mission_terminal", "name": "Mission Terminal", "kind": "decor", "terminal": "mission", "container": 0},
	{"id": "decor_vendor_terminal", "name": "Vendor Terminal", "kind": "decor", "terminal": "vendor", "container": 0}]


class FakeClient extends RefCounted:
	var at := Vector3(10, 5, 10)
	# (A town's, far off: ClientLists.of keeps a frame's lists, so it's here from the start.)
	var towns: Array = [{"name": "Town Mission", "position": Vector3(51, 5, 50), "radius": 4.0, "index": 3, "kind": ""}]

	func is_spawned() -> bool:
		return true

	func get_presented() -> Dictionary:
		return {"position": at, "alive": true}

	func get_mission_terminals() -> Array:
		return towns

	func get_decor() -> Array:
		return [{"structure": 42, "pieces": [
			{"id": 9, "def_id": "decor_vendor_terminal", "name": "Lyra's Wares", "position": Vector3(10.4, 5, 10)},
			{"id": 12, "def_id": "decor_city_mission_terminal_scout", "name": "", "position": Vector3(11, 5, 11)},
			{"id": 14, "def_id": "decor_city_mission_terminal", "name": "", "position": Vector3(20, 5, 20)}]}]


func _initialize() -> void:
	var client := FakeClient.new()
	var hub: Node = HubUIScript.new()
	hub._catalog = CATALOG
	var found: Dictionary = hub.at_mission_terminal(client)
	assert(str(found.get("name", "")) == "Scout Terminal" and str(found.get("kind", "")) == "scout", "found: %s" % [found])
	assert(int(found.get("structure", 0)) == 42 and int(found.get("piece", 0)) == 12, "found: %s" % [found])
	assert((found["position"] as Vector3).is_equal_approx(Vector3(11, 5, 11)))
	# The general one is "general".
	client.at = Vector3(20, 5, 21)
	hub._near.clear()
	found = hub.at_mission_terminal(client)
	assert(str(found.get("kind", "")) == "general" and int(found.get("piece", 0)) == 14, "found: %s" % [found])
	# Out of reach, or a floor up: none.
	client.at = Vector3(14.5, 5, 11)
	hub._near.clear()
	assert(hub.at_mission_terminal(client).is_empty(), "out of reach")
	client.at = Vector3(11, 9, 11)
	hub._near.clear()
	assert(hub.at_mission_terminal(client).is_empty(), "a floor up")
	# A town's still found where it stands, with no piece.
	client.at = Vector3(50, 5, 50)
	hub._near.clear()
	found = hub.at_mission_terminal(client)
	assert(int(found.get("index", -1)) == 3 and int(found.get("piece", 0)) == 0, "found: %s" % [found])
	hub.free()
	print("city_mission_terminal_test: all passed")
	quit(0)
