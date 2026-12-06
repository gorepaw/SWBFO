# Checks for the Quest Log's Statistics tab (game/ui/quest_screen.gd):
# 1. SwbfoClient.get_career() lists Battlefront II's nine medals in its
#    career screen's order, Green with none earned (not connected: no stats).
# 2. The tab paints a career: the figures, the medals' levels, and the
#    hovered medal's description; clicking a medal picks it.
# Pass a path prefix as the first user argument to save a screenshot
# (<prefix>_statistics.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const QuestScreen = preload("res://ui/quest_screen.gd")

var _screen: QuestScreen
var _shot := ""
var _frames := 0


func _fail(why: String) -> void:
	push_error(why)
	quit(1)


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var client: Object = ClassDB.instantiate("SwbfoClient")
	var career: Dictionary = client.get_career()
	var medals: Array = career.get("medals", [])
	var ids := medals.map(func(m: Dictionary) -> String: return str(m["id"]))
	if ids != ["gunslinger", "demolition", "regulator", "guardian", "frenzy", "technician", "marksman",
			"endurance", "war_hero"]:
		_fail("medals: %s" % [ids])
		return
	if not (career.get("stats", {}) as Dictionary).is_empty() or str(medals[0]["level"]) != "Green" \
			or int(medals[0]["next"]) != 4 or not bool(medals[0]["weapon"]) or bool(medals[3]["weapon"]):
		_fail("career unconnected: %s" % [career])
		return
	# A career with some medals, as the server would send it.
	var counts := {"gunslinger": 5, "frenzy": 17, "endurance": 70, "war_hero": 1}
	var stats := {"matches": 23, "wins": 13, "losses": 8, "draws": 1, "left": 1, "kills": 241, "deaths": 97,
			"captures": 31, "headshots": 44, "vehicles": 6, "points": 560, "best_points": 38,
			"best_streak": 14, "medals": 93, "weapon.wp_pistol_dl44": 51, "weapon.wp_rifle_e11": 120}
	for m: Dictionary in medals:
		var times := int(counts.get(str(m["id"]), 0))
		m["times"] = times
		m["level"] = "Legendary" if times >= 64 else ("Elite" if times >= 16 else ("Veteran" if times >= 4 else "Green"))
		m["next"] = 0 if times >= 64 else (64 if times >= 16 else (16 if times >= 4 else 4))
	_screen = QuestScreen.new(art)
	_screen.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(_screen)
	_screen.career = {"stats": stats, "medals": medals}
	_screen.character_stats = {"combat_level": 37, "experience": 412500, "credits": 18250, "bank": 120000,
			"faction_points": 2310, "items": 64, "professions": 5, "profession_xp": 181400}
	_screen.completed = ["Getting Started", "Into the Dune Sea"]
	_screen.open_log()
	_screen._on_click("tab:statistics", Vector2.ZERO)
	_screen._on_click("medal:4", Vector2.ZERO)


func _process(_delta: float) -> bool:
	if _screen == null:
		return true
	_frames += 1
	if _frames == 3:
		if _screen._tab != "statistics" or _screen._medal != 4:
			_fail("tab %s, medal %d" % [_screen._tab, _screen._medal])
			return true
		if _shot != "":
			root.get_texture().get_image().save_png(_shot + "_statistics.png")
		print("statistics_tab_test: all passed")
		quit(0)
	return false
