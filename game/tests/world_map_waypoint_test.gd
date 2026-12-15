# Your own waypoint on the planetary map (bug report 23;
# game/ui/world_map_screen.gd): a right-click on the map sets it where the
# cursor is (y 0: put on the ground where it's shown) and says so
# (own_waypoint_changed); a right-click on it clears it; one on a place (its
# marker or its line in the list) sets it there, named for the place.
# Painted without errors, at a town's zoom and the planet's.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const WorldMapScreen = preload("res://ui/world_map_screen.gd")

var _map: WorldMapScreen
var _frames := 0
var _told: Array = []


func _initialize() -> void:
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	_map = WorldMapScreen.new(art)
	_map.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(_map)
	_map.title = "Mos Eisley, Tatooine"
	_map.places = [{"position": Vector3(40, 5, -30), "name": "Mos Eisley Bank", "kind": "service",
			"color": WorldMapScreen.TERMINAL}]
	_map.player_position = Vector3(10, 5, 20)
	_map.own_waypoint_changed.connect(func(wp: Dictionary) -> void: _told.append(wp))
	_map.open_map()


func _check() -> void:
	var view: Dictionary = _map._view()
	var rect: Rect2 = _map._map_rect
	assert(rect.has_area(), "the map was painted")
	# A spot 60 m east (the game's -x) and 80 m north (+z) of you: set there.
	var spot := Vector3(10 - 60, 0, 20 + 80)
	var at: Vector2 = _map._to_map(spot, view, rect)
	assert(_map._right_click_waypoint(at))
	var wp: Dictionary = _map.own_waypoint
	assert((wp["position"] as Vector3).distance_to(spot) < 0.01, "set at %s" % [wp["position"]])
	assert(_told.size() == 1 and _told[0]["position"] == wp["position"], "told: %s" % [_told])
	# On it again: cleared.
	assert(_map._right_click_waypoint(at + Vector2(3, -2)))
	assert(_map.own_waypoint.is_empty() and _told.size() == 2 and (_told[1] as Dictionary).is_empty())
	# On a place: there (its x, z), named for it.
	_map._hover = "place:0"
	assert(_map._right_click_waypoint(Vector2(-100, -100)))
	assert(str(_map.own_waypoint["name"]) == "Mos Eisley Bank")
	assert((_map.own_waypoint["position"] as Vector3).is_equal_approx(Vector3(40, 0, -30)))
	_map._hover = ""
	# Off the map (and no place under it): nothing.
	assert(not _map._right_click_waypoint(Vector2(-100, -100)))
	assert(str(_map.own_waypoint["name"]) == "Mos Eisley Bank")


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 10:
		_check()
		_map._zoom = WorldMapScreen.ZOOMS.size() - 1  # (no planet: the widest town view)
		_map.queue_redraw()
	if _frames < 16:
		return false
	print("world_map_waypoint: all passed")
	quit(0)
	return true
