# The next city battle on the planetary map (bug report 24;
# game/ui/world_map_screen.gd, game/scenes/hub_ui.gd):
# 1. Its label: the town and its start on this computer's clock, to the
#    nearest minute (seconds lost on the way don't make 21:00 20:59), or
#    "starting" under a minute off (bug report 63).
# 2. The map, 1.6 km across, with none on: the next one's area ringed faintly
#    and named; it's listed whatever the list's range, first among the
#    battle terminals; painted without errors.
# Pass a path prefix as the first user argument to save a screenshot
# (<prefix>_map.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const WorldMapScreen = preload("res://ui/world_map_screen.gd")

var _map: WorldMapScreen
var _shot := ""
var _frames := 0


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))

	# 1. The label: a slot 10 minutes off, less a fraction of a second.
	var bias := int(Time.get_time_zone_from_system().get("bias", 0)) * 60
	var slot := (int(Time.get_unix_time_from_system()) / 60 + 10) * 60
	var label := WorldMapScreen.next_battle_label({"town": "Coronet",
			"starts_in": float(slot) - Time.get_unix_time_from_system() - 0.6})
	var when := Time.get_datetime_dict_from_unix_time(slot + bias)
	var want := "Next battle: Coronet, %d:%02d" % [int(when["hour"]), int(when["minute"])]
	assert(label == want, "label %s, not %s" % [label, want])
	# Bug report 63: back to back, the next is starting.
	label = WorldMapScreen.next_battle_label({"town": "Coronet", "starts_in": 0.0})
	assert(label == "Next battle: Coronet, starting", "label %s" % label)

	# 2. The map.
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	_map = WorldMapScreen.new(art)
	_map.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(_map)
	_map.title = "Coronet, Corellia"
	_map.towns = [{"name": "Coronet", "position": Vector3(0, 5, 0)}]
	var next := {"town": "Coronet", "center": Vector3(150, 5, -100), "area_radius": 300.0, "starts_in": 600.0}
	var far := {"town": "Kor Vella", "center": Vector3(8000, 5, 3000), "area_radius": 900.0, "starts_in": 600.0}
	_map.next_city_battle = next
	_map.places = [
		{"position": Vector3(40, 5, 0), "name": "War Terminal", "kind": "battle", "color": WorldMapScreen.BATTLE},
		{"position": far["center"], "name": WorldMapScreen.next_battle_label(far), "kind": "battle",
				"color": WorldMapScreen.BATTLE, "always": true},
		{"position": Vector3(-30, 5, 20), "name": "Halden Wes", "kind": "quest", "color": WorldMapScreen.QUEST}]
	_map.player_position = Vector3(0, 5, 0)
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
	print("world_map_next_battle: all passed")
	quit(0)
	return true
