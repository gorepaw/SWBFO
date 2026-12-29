# The interact key that gets us off a ride or a ship does nothing else (admin
# report 362: it started the scanner's extraction too): riding, a press
# neither opens what's beside us nor extracts, and the next press, on foot,
# extracts. The press that gets us into a vehicle doesn't extract either.
#
#   <godot> --headless --path game --script res://tests/dismount_extract_test.gd
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const HubUI = preload("res://scenes/hub_ui.gd")
const ClientLists = preload("res://scenes/client_lists.gd")


class FakeHub extends HubUI:
	var scanner_out := true
	var looked := 0  # presses that looked for something to use
	var extracted := 0

	func try_open_terminal(_client: Object) -> bool:
		looked += 1
		return false

	func is_scanner_active() -> bool:
		return scanner_out

	func extract_scanner(_client: Object) -> bool:
		extracted += 1
		return true


class FakeClient extends RefCounted:
	var riding := -1
	var vehicles: Array = []

	func get_presented() -> Dictionary:
		return {"vehicle": riding, "position": Vector3.ZERO, "team": 0, "alive": true}

	func get_match() -> Dictionary:
		return {}

	func get_player_status() -> Dictionary:
		return {}

	func get_entity_id() -> int:
		return 7

	func get_vehicles() -> Array:
		return vehicles


func _initialize() -> void:
	var session := GameSession.new()
	var hub := FakeHub.new()
	var client := FakeClient.new()
	session.set("_client", client)
	session.set("_hub_ui", hub)
	session.get("_vehicles").classes = [{"name": "swg_speeder_bike", "kind": "hover",
			"bounds_min": Vector3(-0.5, 0, -1.5), "bounds_max": Vector3(0.5, 1.2, 1.5)}]
	var bike := {"id": 41, "vehicle": 0, "owner": 7, "alive": true, "driver": 0, "gunners": [], "team": 0,
			"position": Vector3(1.5, 0, 0), "yaw": 0.0}
	var failures: Array[String] = []

	# Riding with the scanner out: the press gets us off, nothing more.
	client.riding = 0
	session.call("_press_interact")
	if hub.extracted != 0 or hub.looked != 0:
		failures.append("the dismounting press extracted %d, looked for something to use %d" % [hub.extracted, hub.looked])

	# Off, the bike put away: the next press extracts.
	client.riding = -1
	session.call("_press_interact")
	if hub.extracted != 1:
		failures.append("a press on foot extracted %d times, not once" % hub.extracted)

	# Beside our parked bike, the press gets us on it: no extraction.
	client.vehicles = [bike]
	ClientLists.next_step()
	session.call("_press_interact")
	if hub.extracted != 1:
		failures.append("the mounting press extracted")

	# Well clear of it, extraction as ever.
	bike["position"] = Vector3(20, 0, 0)
	ClientLists.next_step()
	session.call("_press_interact")
	if hub.extracted != 2:
		failures.append("a press clear of the bike didn't extract")

	for why in failures:
		printerr("FAIL: ", why)
	if failures.is_empty():
		print("dismount_extract_test: all passed")
	hub.free()
	session.free()
	quit(0 if failures.is_empty() else 1)
