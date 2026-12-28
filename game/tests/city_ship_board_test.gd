# Boarding a city ship (docs/CITY_BATTLES.md Part 8; game/scenes/hub_ui.gd
# at_city_ship): standing under a standing city ship (inside its box turned
# with it, below its lowest point) offers boarding it; standing where you're
# set down aboard (its type's board spot, turned and raised with it) offers
# leaving it; a deck up, beside it, a ship still going up, or a house, offers
# nothing. The interact key uses it when nothing else is aimed at, as a lift.
extends SceneTree

const HubUIScript = preload("res://scenes/hub_ui.gd")


class FakeClient extends RefCounted:
	var at := Vector3(100, 5, 200)
	var ship_state := "standing"

	func is_spawned() -> bool:
		return true

	func get_presented() -> Dictionary:
		return {"position": at, "alive": true}

	func get_structures() -> Array:
		# (A quarter turn: its +z points along the world's +x.)
		return [{"id": 3, "type": "house_generic_small_1", "position": Vector3(100, 5, 200), "yaw": 0.0,
				"state": "standing", "name": "", "type_name": "Small House"},
			{"id": 7, "type": "civic_city_ship_yt1300", "position": Vector3(100, 48, 200), "yaw": PI / 2.0,
				"state": ship_state, "name": "", "type_name": "YT-1300 Light Freighter"}]

	func get_structure_type(id: String) -> Dictionary:
		if id == "civic_city_ship_yt1300":
			return {"float_height": 43.0, "min_x": -10.0, "max_x": 10.0, "min_z": -5.0, "max_z": 15.0,
					"bottom": -3.0, "board": Vector3(2, 0, 6)}
		return {"float_height": 0.0, "min_x": -4.0, "max_x": 4.0, "min_z": -4.0, "max_z": 4.0, "bottom": 0.0}


func _initialize() -> void:
	var client := FakeClient.new()
	var hub: Node = HubUIScript.new()
	# Under it: board it.
	var found: Dictionary = hub.at_city_ship(client)
	assert(int(found.get("id", 0)) == 7 and bool(found.get("up", false)), "found: %s" % [found])
	assert(str(found.get("name", "")) == "YT-1300 Light Freighter", "found: %s" % [found])
	# Its box turns with it: 12 m along its +z is 12 m along the world's +x.
	client.at = Vector3(112, 5, 200)
	assert(bool(hub.at_city_ship(client).get("up", false)), "under its turned box")
	client.at = Vector3(100, 5, 212)
	assert(hub.at_city_ship(client).is_empty(), "beside its turned box")
	# Aboard, where you're set down (its (2, 0, 6), turned: 6 m along +x, 2 m along -z): leave it.
	client.at = Vector3(106.5, 48, 198)
	found = hub.at_city_ship(client)
	assert(int(found.get("id", 0)) == 7 and not bool(found.get("up", true)), "found: %s" % [found])
	# A deck up, or across the ship: nothing.
	client.at = Vector3(106.5, 52, 198)
	assert(hub.at_city_ship(client).is_empty(), "a deck up")
	client.at = Vector3(94, 48, 202)
	assert(hub.at_city_ship(client).is_empty(), "elsewhere aboard")
	# The interact key's: the ship's, where nothing else is aimed at.
	client.at = Vector3(100, 5, 200)
	assert(hub._aim_pick(client, {"lift": {}, "ship": hub.at_city_ship(client)}) == "ship")
	# Under it, a terminal in reach is still the key's; aboard, where you're
	# set down, leaving beats the ship's own terminal a few steps off.
	var terminal := {"position": Vector3(101, 5, 200)}
	assert(hub._aim_pick(client, {"service": terminal, "ship": hub.at_city_ship(client)}) == "service")
	client.at = Vector3(106.5, 48, 198)
	terminal = {"position": Vector3(108, 48, 198)}
	assert(hub._aim_pick(client, {"service": terminal, "ship": hub.at_city_ship(client)}) == "ship", "leave first")
	# Still going up: nothing. (Another client: a frame's lists are kept, ClientLists.)
	var building := FakeClient.new()
	building.ship_state = "building"
	assert(hub.at_city_ship(building).is_empty(), "building")
	hub.free()
	print("city_ship_board_test: all passed")
	quit(0)
