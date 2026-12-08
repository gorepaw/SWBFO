# Players' cities on the planetary map (docs/HOUSING.md, H8g;
# game/ui/world_map_screen.gd, game/scenes/hub_ui.gd):
# 1. The hub's map lists: a city's shuttleport (its Detail the city's name)
#    doesn't make it a town; an unregistered city's service points aren't
#    marked, a registered city's are; the towns' are.
# 2. The map itself, 1.6 km across: every city's limits ringed, a registered
#    one named; painted without errors.
# 3. The radar (after H9; Bf2Hud.city_rings): what of a city's ring is on its
#    disc, the whole ring for one within reach, part at its edge, none for
#    one far off or round a player deep inside; a registered city's brighter.
# Pass a path prefix as the first user argument to save a screenshot
# (<prefix>_map.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const WorldMapScreen = preload("res://ui/world_map_screen.gd")
const HubUIScript = preload("res://scenes/hub_ui.gd")
const Bf2Hud = preload("res://ui/bf2_hud.gd")


class FakeClient extends RefCounted:
	var cities := [
		{"name": "Dune Sea Haven", "position": Vector3(-200, 5, 300), "radius": 200.0, "rank": 2, "registered": true},
		{"name": "Lake Retreat", "position": Vector3(350, 5, -250), "radius": 150.0, "rank": 1, "registered": false}]

	func get_cities() -> Array:
		return cities

	func get_vendors() -> Array:
		return [
			{"name": "Mos Eisley Shuttleport", "kind": "travel", "position": Vector3(0, 5, 0), "radius": 6.0, "detail": "Mos Eisley"},
			{"name": "Mos Eisley Bank", "kind": "bank", "position": Vector3(20, 5, 10), "radius": 4.0, "detail": ""},
			{"name": "Dune Sea Haven Shuttleport", "kind": "travel", "position": Vector3(-180, 5, 320), "radius": 6.0, "detail": "Dune Sea Haven"},
			{"name": "Dune Sea Haven Bank", "kind": "bank", "position": Vector3(-220, 5, 280), "radius": 4.0, "detail": ""},
			{"name": "Lake Retreat Bank", "kind": "bank", "position": Vector3(340, 5, -240), "radius": 4.0, "detail": ""}]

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

	func get_quests() -> Dictionary:
		return {}


var _map: WorldMapScreen
var _shot := ""
var _frames := 0


func _names(list: Array) -> Array:
	var out := []
	for e: Dictionary in list:
		out.append(str(e["name"]))
	return out


# 3. A radar 100 px to its rim, 400 m away there (0.25 px a meter).
func _check_radar(cities: Array) -> void:
	var meters := 100.0 / 400.0
	# Beside Dune Sea Haven's edge (200 m from its hall): an arc of it, none of
	# Lake Retreat (over 600 m off).
	var rings := Bf2Hud.city_rings(cities, Vector2(-200, 300 + 250), 0.0, meters, 100.0, 400.0)
	assert(rings.size() == 1, "rings: %d" % rings.size())
	var arc: PackedVector2Array = rings[0][0]
	assert(arc.size() > 10 and arc.size() < 128, "an arc: %d" % arc.size())
	for p in arc:
		assert(p.length() < 100.0)
	assert((rings[0][1] as Color).a > 0.85, "registered: brighter")
	# Further back, the whole ring, closed (Dune Sea Haven within reach).
	rings = Bf2Hud.city_rings(cities, Vector2(-200, 300 + 150), 0.7, meters, 100.0, 400.0)
	assert(rings.size() == 1 and (rings[0][0] as PackedVector2Array).size() == 129, "whole: %s" % [rings.size()])
	# Deep inside a big city: its ring beyond the radar's reach.
	var big := [{"position": Vector3(0, 0, 0), "radius": 900.0, "registered": false}]
	assert(Bf2Hud.city_rings(big, Vector2(10, 10), 0.0, meters, 100.0, 400.0).is_empty())
	# At Lake Retreat's edge, from the east: one arc whose run crosses the
	# ring's start (east of its hall), joined, not two; unregistered: dimmer.
	rings = Bf2Hud.city_rings(cities, Vector2(350 + 150 + 100, -250), 0.0, meters, 100.0, 400.0)
	assert(rings.size() == 1, "joined: %d" % rings.size())
	assert((rings[0][1] as Color).a < 0.7)


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var client := FakeClient.new()
	var hub: Node = HubUIScript.new()
	var cities: Array = hub.map_cities(client)
	assert(cities.size() == 2)
	_check_radar(cities)
	var towns := _names(hub.map_towns(client, cities))
	assert(towns == ["Mos Eisley"], "towns: %s" % [towns])
	var places := _names(hub.map_places(client, Vector2.ZERO, 0.0, true, cities))
	assert("Dune Sea Haven Bank" in places and "Mos Eisley Bank" in places, "places: %s" % [places])
	assert(not "Lake Retreat Bank" in places, "an unregistered city's bank: %s" % [places])
	hub.free()

	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	_map = WorldMapScreen.new(art)
	_map.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(_map)
	_map.title = "Dune Sea Haven, Tatooine"
	_map.cities = cities
	_map.towns = [{"name": "Mos Eisley", "position": Vector3(0, 5, 0)}]
	var shown := []
	for v: Dictionary in client.get_vendors():
		if not "Lake Retreat" in str(v["name"]):
			shown.append({"position": v["position"], "name": v["name"], "kind": "service", "color": WorldMapScreen.TERMINAL})
	_map.places = shown
	_map.player_position = Vector3(-150, 5, 250)
	_map._zoom = WorldMapScreen.ZOOMS.size() - 1
	_map.open_map()


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames < 20:
		return false
	_map.queue_redraw()
	if _frames < 24:
		return false
	if _shot != "":
		root.get_texture().get_image().save_png("%s_map.png" % _shot)
	print("world_map_cities: all passed")
	quit(0)
	return true
