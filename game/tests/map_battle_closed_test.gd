# A city battle's closed places off the maps (admin report 374;
# game/scenes/hub_ui.gd): while a city battle's on, the town's places in its
# area (vendors, quartermasters, quest givers, workbenches, war and mission
# terminals) aren't on the planetary map's list (map_places) or the radar
# (_radar_markers_near); those outside it stay; when it's over they're back.
extends SceneTree

const HubUIScript = preload("res://scenes/hub_ui.gd")
const ClientLists = preload("res://scenes/client_lists.gd")


class FakeClient extends RefCounted:
	func get_cities() -> Array:
		return []

	func get_vendors() -> Array:
		return [
			{"name": "Wayfar Bank", "kind": "bank", "position": Vector3(10, 5, 10), "radius": 4.0, "detail": ""},
			{"name": "Wayfar Cantina Vendor", "kind": "general", "position": Vector3(-30, 5, 20), "radius": 4.0, "detail": ""},
			{"name": "Mos Taike Bank", "kind": "bank", "position": Vector3(900, 5, 0), "radius": 4.0, "detail": ""}]

	func get_quartermasters() -> Array:
		return [{"name": "Wayfar Quartermaster", "position": Vector3(0, 5, -40), "radius": 4.0}]

	func get_quest_npcs() -> Array:
		return [{"name": "Yondalla", "giver": true, "position": Vector3(40, 5, 0)},
				{"name": "Palu", "giver": true, "position": Vector3(950, 5, 30)}]

	func get_workbenches() -> Array:
		return [{"name": "Weapon & Droid Crafting Station", "position": Vector3(-50, 5, -50), "radius": 3.0}]

	func get_recruiters() -> Array:
		return [{"name": "War Terminal", "position": Vector3(5, 5, 60), "radius": 3.0}]

	func get_mission_terminals() -> Array:
		return [{"name": "Mission Terminal", "kind": "general", "position": Vector3(-20, 5, -10), "radius": 3.0}]

	func get_quests() -> Dictionary:
		return {"active": [], "ready_givers": PackedStringArray(["Yondalla", "Palu"])}  # (each has work for you)

	func get_social() -> Dictionary:
		return {}


func _names(list: Array) -> Array:
	var out := []
	for e: Dictionary in list:
		out.append(str(e["name"]))
	return out


func _check_battle() -> void:
	var client := FakeClient.new()
	var hub: Node = HubUIScript.new()
	var all := _names(hub.map_places(client))
	for name: String in ["Wayfar Bank", "Wayfar Quartermaster", "Yondalla", "Weapon & Droid Crafting Station",
			"War Terminal", "Mission Terminal", "Mos Taike Bank", "Palu"]:
		assert(name in all, "no battle: %s listed (%s)" % [name, all])
	var radar_count := (hub._radar_markers_near(client, Vector2.ZERO) as Array).size()
	assert(radar_count == 7, "no battle: the radar's %d" % radar_count)  # (all but Mos Taike's two: past its reach)

	# (The session sets the hub's war_zone from the client's city battle while it's on.)
	hub.war_zone = {"center": Vector3(0, 5, 0), "radius": 300.0}
	ClientLists.next_step()
	var during := _names(hub.map_places(client))
	assert(during == ["Mos Taike Bank", "Palu"], "in the battle: only what's outside its area (%s)" % [during])
	var radar: Array = hub._radar_markers_near(client, Vector2.ZERO)
	assert(radar.is_empty(), "in the battle: the radar's empty (%s)" % [radar])
	assert(hub.in_war_zone(Vector3(299, 0, 0)) and not hub.in_war_zone(Vector3(301, 0, 0)), "its area's edge")

	hub.war_zone = {}
	ClientLists.next_step()
	assert(_names(hub.map_places(client)).size() == all.size(), "over: back")
	assert((hub._radar_markers_near(client, Vector2.ZERO) as Array).size() == radar_count, "over: back on the radar")
	hub.free()


func _initialize() -> void:
	_check_battle()
	print("map_battle_closed: all passed")
	quit(0)
