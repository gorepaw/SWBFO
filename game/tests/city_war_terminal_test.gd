# A player city's War Terminal (docs/HOUSING.md, Civic structures;
# game/scenes/hub_ui.gd at_recruiter): decor whose item's Terminal is "war"
# is a War Terminal in reach, as a town's is (every queue: "both"), named
# as its item, not the vendor beside it; out of its 3 m, or a floor up, it
# isn't; and a town's War Terminal is found as before.
extends SceneTree

const HubUIScript = preload("res://scenes/hub_ui.gd")

const CATALOG := [
	{"id": "decor_city_war_terminal", "name": "War Terminal", "kind": "decor", "terminal": "war", "container": 0},
	{"id": "decor_vendor_terminal", "name": "Vendor Terminal", "kind": "decor", "terminal": "vendor", "container": 0}]


class FakeClient extends RefCounted:
	var at := Vector3(10, 5, 10)
	# (A town's, far off: ClientLists.of keeps a frame's lists, so it's here from the start.)
	var towns: Array = [{"name": "War Terminal", "position": Vector3(51, 5, 50), "radius": 4.0, "kind": "both"}]

	func is_spawned() -> bool:
		return true

	func get_presented() -> Dictionary:
		return {"position": at, "alive": true}

	func get_recruiters() -> Array:
		return towns

	func get_decor() -> Array:
		return [{"structure": 42, "pieces": [
			{"id": 9, "def_id": "decor_vendor_terminal", "name": "Lyra's Wares", "position": Vector3(10.4, 5, 10)},
			{"id": 12, "def_id": "decor_city_war_terminal", "name": "", "position": Vector3(11, 5, 11)}]}]


func _initialize() -> void:
	var client := FakeClient.new()
	var hub: Node = HubUIScript.new()
	hub._catalog = CATALOG
	var found: Dictionary = hub.at_recruiter(client)
	assert(str(found.get("name", "")) == "War Terminal" and str(found.get("kind", "")) == "both", "found: %s" % [found])
	assert(bool(found.get("city", false)) and (found["position"] as Vector3).is_equal_approx(Vector3(11, 5, 11)))
	# Out of reach, or a floor up: none.
	client.at = Vector3(14.5, 5, 11)
	hub._near.clear()
	assert(hub.at_recruiter(client).is_empty(), "out of reach")
	client.at = Vector3(11, 9, 11)
	hub._near.clear()
	assert(hub.at_recruiter(client).is_empty(), "a floor up")
	# A town's still found where it stands (none of the city's in reach).
	client.at = Vector3(50, 5, 50)
	hub._near.clear()
	found = hub.at_recruiter(client)
	assert(not bool(found.get("city", false)) and (found["position"] as Vector3).is_equal_approx(Vector3(51, 5, 50)))
	hub.free()
	print("city_war_terminal_test: all passed")
	quit(0)
