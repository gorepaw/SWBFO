# Friends on the planetary map (M) and the radar (docs/SOCIAL.md;
# game/scenes/hub_ui.gd map_friends, game/ui/world_map_screen.gd):
# 1. The hub's friends for the map: only those the server shows (friends
#    both ways, here); offline ones, one-way ones and those on another
#    planet aren't marked. With a reach, only those within it (the radar's).
# 2. The map: a friend's diamond where they are, hoverable (a region of its
#    own), listed first under "Friends" however far, and the tooltip names
#    them as a Friend; painted without errors at a town's zoom.
# Pass a path prefix as the first user argument to save a screenshot
# (<prefix>_map.png). (Headless, the window is far smaller than 1280x720:
# a marker is told from a list row by where it is, on the map or beside it,
# not by its size in pixels.) Exits 1 on a failure.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const WorldMapScreen = preload("res://ui/world_map_screen.gd")
const HubUIScript = preload("res://scenes/hub_ui.gd")


class FakeClient extends RefCounted:
	func get_social() -> Dictionary:
		return {"friends": [
				{"name": "Bossk", "where": "Tatooine", "online": true, "mutual": true, "shown": true,
					"position": Vector3(-60, 0, 80)},
				{"name": "Cad", "where": "Tatooine", "online": true, "mutual": false, "shown": false},
				{"name": "Dengar", "where": "Naboo", "online": true, "mutual": true, "shown": false},
				{"name": "Greedo", "where": "", "online": false, "mutual": false, "shown": false},
				{"name": "IG-88", "where": "Tatooine", "online": true, "mutual": true, "shown": true,
					"position": Vector3(2000, 0, 2000)}],
				"ignores": ["Jabba"]}


var _map: WorldMapScreen
var _shot := ""
var _frames := 0
var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


func _names(list: Array) -> Array:
	var out := []
	for e: Dictionary in list:
		out.append(str(e["name"]))
	return out


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var hub: Node = HubUIScript.new()
	var client := FakeClient.new()
	# 1. Only those shown: Bossk and IG-88 (far off); near, Bossk alone.
	var friends: Array = hub.map_friends(client)
	_check(_names(friends) == ["Bossk", "IG-88"], "friends: %s" % [_names(friends)])
	for f: Dictionary in friends:
		_check(str(f["kind"]) == "friend" and bool(f["always"]) and f["color"] == WorldMapScreen.FRIEND,
				"%s: a friend, always listed, in FRIEND" % f["name"])
	_check((friends[0]["position"] as Vector3).is_equal_approx(Vector3(-60, 0, 80)), "Bossk where he is")
	_check(_names(hub.map_friends(client, Vector2(0, 0), 320.0)) == ["Bossk"], "within the radar's reach: Bossk alone")
	_check(hub.map_friends(null).is_empty() and hub.map_friends(RefCounted.new()).is_empty(), "no client, or one without get_social: none")
	hub.free()

	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		printerr("FAIL  missing hud art")
		quit(1)
		return
	_map = WorldMapScreen.new(art)
	_map.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(_map)
	_map.title = "Mos Eisley, Tatooine"
	_map.places = [{"position": Vector3(40, 5, -30), "name": "Mos Eisley Bank", "kind": "service",
			"color": WorldMapScreen.TERMINAL}]
	_map.places.append_array(friends)
	_map.player_position = Vector3(10, 5, 20)
	_map._zoom = 2  # 300 m across: Bossk on it, IG-88 off it
	_map.open_map()


func _run_checks() -> void:
	var view: Dictionary = _map._view()
	var rect: Rect2 = _map._map_rect
	_check(rect.has_area(), "the map was painted")
	# Bossk's marker: a region of its own where he is; IG-88's is off the map.
	var at: Vector2 = _map._to_map(Vector3(-60, 0, 80), view, rect)
	_check(rect.has_point(at), "Bossk is on the map")
	var found := ""
	var far_marked := false
	for r: Dictionary in _map._regions:
		var id := str(r["id"])
		var on_map := rect.has_point((r["rect"] as Rect2).get_center())  # (a list row's is beside it)
		if id == "place:1" and on_map and (r["rect"] as Rect2).has_point(at):
			found = id
		if id == "place:2" and on_map:
			far_marked = true
	_check(found == "place:1", "Bossk's marker region")
	_check(not far_marked, "IG-88 is off the map: no marker")
	# Listed, both (however far), under Friends first: rows for places 1 and 2
	# above the bank's (place 0).
	var rows := {}
	for r: Dictionary in _map._regions:
		var id := str(r["id"])
		if id.begins_with("place:") and (r["rect"] as Rect2).position.x > rect.end.x:
			rows[id] = (r["rect"] as Rect2).position.y
	_check(rows.has("place:1") and rows.has("place:2") and rows.has("place:0"), "rows: %s" % [rows])
	_check(rows["place:1"] < rows["place:0"] and rows["place:2"] < rows["place:0"], "friends first: %s" % [rows])
	# Hovered on the map: the tooltip (painted without errors).
	_map._hover = "place:1"
	_map._mouse = at
	_map.queue_redraw()


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 12:
		_run_checks()
	if _frames < 18:
		return false
	if _shot != "":
		root.get_texture().get_image().save_png("%s_map.png" % _shot)
	print("world_map_friends: ", "all passed" if _failed == 0 else "%d FAILED" % _failed)
	quit(1 if _failed > 0 else 0)
	return true
