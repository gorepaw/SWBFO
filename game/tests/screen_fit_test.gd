# Every Battlefront-style screen (ui/bf2_screen.gd) fits the window: at
# 1024x768 the Gear & Loadouts screen (920 units across, 1178 pixels at that
# height's 1.28 pixels a unit) was wider than the window, its left edge and
# part of the left slot column cut off.
# 1. Each screen, built and painted at 1920x1080, 1600x900, 1366x768,
#    1280x720, 1280x1024 and 1024x768 (and its other pages where they're
#    wider), keeps its frames and clickable regions inside the window, and
#    no two of its buttons overlap (the character creator's bottom bar did,
#    at 4:3 and 5:4).
# 2. At 1920x1080 and 1600x900 nothing changes: a unit is still the window's
#    height / 600.
# 3. A gambling table beside the docked chat sits centered in the room left
#    of it: the gap at its left is the gap to the chat's frame (bug report 402).
# 4. The same at the UI Scale's least and most (50% and 125%, request 303) at
#    1920x1080 and 1360x768: everything inside the window, no buttons on top of
#    each other, and never under Bf2Art.MIN_UNIT_PX pixels a unit (legible).
# A screen too wide for the window shrinks to fit (Bf2Screen.fit_width); the
# ones that did are listed.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const Settings = preload("res://ui/settings.gd")
const ChatPanel = preload("res://ui/chat_panel.gd")
const SIZES := [Vector2(1920, 1080), Vector2(1600, 900), Vector2(1366, 768), Vector2(1280, 720),
		Vector2(1280, 1024), Vector2(1024, 768)]
const UNCHANGED := [Vector2(1920, 1080), Vector2(1600, 900)]
# [UI Scale, window] painted besides SIZES (at 100%).
const SCALED := [[0.5, Vector2(1920, 1080)], [0.5, Vector2(1360, 768)], [1.25, Vector2(1920, 1080)],
		[1.25, Vector2(1360, 768)], [0.75, Vector2(1600, 900)], [0.75, Vector2(2560, 1080)]]
const SCREENS := [
	"ability_bar", "arcade_screen", "bank_screen", "bazaar_screen", "character_creator_screen", "chat_bubbles", "chat_panel",
	"city_battle_hud", "confirm_screen", "container_screen", "datapad_screen", "group_hud", "hub_hud",
	"info_terminal_screen", "inventory_screen", "keypad_screen", "load_character_screen", "loading_screen",
	"loot_screen", "pause_menu", "profession_screen", "quartermaster_screen", "quest_screen",
	"reward_choice_screen", "roulette_screen", "sabacc_screen", "score_screen", "settings_screen", "ship_picker",
	"slot_machine_screen", "spawn_screen", "structure_screen", "trainer_screen", "travel_screen", "vendor_screen",
	"vendor_stall_screen", "war_terminal_screen", "welcome_screen", "workbench_screen", "world_map_screen",
]
# Pages painted besides the default one: [screen, label, {property: value}].
const PAGES := [
	["pause_menu", "settings", {"_page": "settings", "settings": SETTINGS}],
	["pause_menu", "graphics", {"_page": "graphics", "settings": SETTINGS}],
	["pause_menu", "keybinds", {"_page": "keybinds", "settings": SETTINGS}],
	["pause_menu", "bug report", {"_page": "bug"}],
	["pause_menu", "player report", {"_page": "report"}],
	["character_creator_screen", "game master", {"gm_allowed": true}],
	# Character Select: its list and preview panel, a long name selected; and the delete prompt open.
	["load_character_screen", "characters", {"_characters": LOAD_CHARACTERS, "_selected": 1}],
	["load_character_screen", "deleting", {"_characters": LOAD_CHARACTERS, "_selected": 1, "_confirm_delete": true}],
	["settings_screen", "graphics", {"_page": "graphics", "settings": SETTINGS}],
	["settings_screen", "keybinds", {"_page": "keybinds", "settings": SETTINGS}],
	["vendor_screen", "sell", {"_mode": "sell"}],
	["roulette_screen", "docked", {"dock_left": true}],
	["sabacc_screen", "docked", {"dock_left": true}],
	["sabacc_screen", "match", {"state": SABACC_MATCH}],
	["sabacc_screen", "match, a flip card chosen", {"state": SABACC_MATCH, "_selected": 0}],
	["sabacc_screen", "match, docked", {"state": SABACC_MATCH, "_selected": 0, "dock_left": true}],
	["slot_machine_screen", "docked", {"dock_left": true}],
	["arcade_screen", "docked", {"dock_left": true}],
	# The datapad's Companions tab (bug report 251): long names, a mount, modules, one held back by its owner's level;
	# the row's text stays clear of its buttons. Then a long-named one's detail.
	["datapad_screen", "companions, long names", {"_tab": 1, "spec": COMPANIONS_SPEC, "book": COMPANIONS_BOOK,
			"levels": {"creature_handler": 10, "droid_operations": 40}}],
	["datapad_screen", "companions, a detail", {"_tab": 1, "_detail": 1, "spec": COMPANIONS_SPEC, "book": COMPANIONS_BOOK,
			"levels": {"creature_handler": 10, "droid_operations": 40}}],
	["datapad_screen", "companions, a held detail", {"_tab": 1, "_detail": 2, "spec": COMPANIONS_SPEC, "book": COMPANIONS_BOOK,
			"levels": {"creature_handler": 10, "droid_operations": 40}}],
	# The quest log's Standing tab (bug report 235): at the top, and scrolled to its city reputation's end.
	["quest_screen", "standing", {"_tab": "standing", "groups": STANDING_GROUPS, "reputation": STANDING_REPUTATION,
			"planet_bake": "tatooine", "player_position": Vector3(-3500, 0, -4800)}],
	["quest_screen", "standing, cities", {"_tab": "standing", "groups": STANDING_GROUPS,
			"reputation": STANDING_REPUTATION, "planet_bake": "tatooine", "player_position": Vector3(-3500, 0, -4800),
			"_scroll": 9999}],
]
# A Sabacc match on your turn, a flip card first in hand (its key hints and choices).
const SABACC_MATCH := {"table": "Sabacc Table", "game": 3, "phase": 0, "turn": 0, "you": 0, "set_number": 1,
		"sets_to_win": 3, "stake": 100, "opponent": "The House", "played": false, "practice": true,
		"boards": [[{"kind": "table", "value": 5, "counted": 5, "label": "5"}], [{"kind": "table", "value": 7, "counted": 7, "label": "7"}]],
		"totals": [5, 7], "standing": [false, false], "tiebreaker": [false, false], "sets": [0, 0], "their_hand": 4,
		"hand": [{"kind": "flip", "value": 3, "counted": 0, "label": "±3", "choices": 2, "grade": 0, "emblems": []},
				{"kind": "minus", "value": 2, "counted": 0, "label": "-2", "choices": 1, "grade": 0, "emblems": []},
				{"kind": "double", "value": 0, "counted": 0, "label": "D", "choices": 1, "grade": 0, "emblems": []},
				{"kind": "plus", "value": 4, "counted": 0, "label": "+4", "choices": 1, "grade": 0, "emblems": []}],
		"turn_left": 30.0, "payout": 0, "stakes": [20, 40, 100, 200]}
const STANDING_GROUPS := [
	{"id": "jabba", "name": "Jabba the Hutt", "description": "Tatooine's crimelord and his court at the palace. Errands for his people, his theme park among them, earn his favor; his quartermaster outfits those he trusts the way his bounty hunters are outfitted."},
	{"id": "swoop", "name": "Swoop Racers", "description": "Mos Entha's racers, run by Draknus. Win on their courses and they'll sell you what they carry."},
	{"id": "rsf", "name": "Royal Security Forces", "description": "Naboo's security forces, under Colonel Panaka and Lieutenant Colonel Typho. Their badges mark how far you've come with them."},
	{"id": "corsec", "name": "CorSec", "description": "The Corellian Security Force, Coronet's police. Lt. Jasper's cases, from a missing shipment to a nest of rogue officers, earn its trust."},
]
const STANDING_REPUTATION := {"republic": 50, "separatists": 50, "group:jabba": 3100, "town:theed": 9500,
		"town:anchorhead": -2999, "town:endor_southeast_panshee_village": 42999,
		"town:endor_gondula_lakeside_village": 21000, "town:yavin4_labor_outpost": 300, "town:lok_nyms_stronghold": 60,
		"town:dathomir_imperial_prison": 1200, "town:somewhere_new": 5}

const COMPANIONS_SPEC := {"active_companion": 1, "second_companion": 0, "companion_slot": 2, "companions": [
	{"id": 1, "name": "Bartholomew the Magnificent", "template": "eopie", "origin": "hatched", "grade": 3,
			"grade_name": "Exceptional", "lean": "Fierce", "sockets": 3, "mark": 0, "mark_xp": 45.0, "mark_cost": 120,
			"augments": ["caug_adrenal_graft"],
			"max_health": 790.0, "hit_damage": 68.0, "mount": false, "modules": []},
	{"id": 2, "name": "Eopie", "template": "eopie", "origin": "hatched", "grade": 1, "grade_name": "Standard",
			"lean": "Balanced", "sockets": 0, "mark": 3, "mark_xp": 45.0, "mark_cost": 120, "max_health": 1200.0,
			"hit_damage": 90.0, "mount": true, "modules": []},
	{"id": 3, "name": "Unit Seven Three Two Nine Hundred", "template": "droid_medical", "origin": "registered",
			"grade": 2, "grade_name": "Fine", "lean": "Sturdy", "sockets": 2, "mark": 1, "mark_xp": 10.0,
			"mark_cost": 100, "max_health": 500.0, "hit_damage": 12.0, "mount": false,
			"augments": ["caug_servo_motors", "caug_armor_plating"],
			"modules": ["mod_a", "mod_b"]},
]}
const COMPANIONS_BOOK := {"companions": {
	"eopie": {"name": "Eopie", "role": "tank", "kind": "creature", "mountable": true},
	"droid_medical": {"name": "Medical Droid", "role": "support", "kind": "droid", "mountable": false},
}, "modules": [{"id": "mod_a", "name": "Bacta Injector Module"}, {"id": "mod_b", "name": "Diagnostic Scanner Module"}],
		"augments": [{"id": "caug_adrenal_graft", "name": "Adrenal Graft", "fits": "creature"},
				{"id": "caug_servo_motors", "name": "Servo Motors", "fits": "droid"},
				{"id": "caug_armor_plating", "name": "Armor Plating", "fits": "droid"}]}
# What each page must paint: Mk bars, Enhancement Slot icons, how many bars are greyed, and some text it has or hasn't.
const COMPANIONS_EXPECT := {
	"datapad_screen (companions, long names)": {"bars": 3, "slots": 5, "locked": 1, "absent": ["unlocks at", "Toward Mk"]},
	"datapad_screen (companions, a detail)": {"bars": 1, "slots": 3, "locked": 0, "present": ["Toward Mk I", "45 / 120", "Enhancement Slots"]},
	"datapad_screen (companions, a held detail)": {"bars": 1, "slots": 0, "locked": 1, "present": ["Toward Mk IV", "Mk IV unlocks at Creature Handler 40"]},
}

# Character Select's list: more than it shows (its scroll bar), a long name, a Game Master.
const LOAD_CHARACTERS := [
	{"id": 1, "name": "Kael Vos", "species": "human", "gender": "male", "location": "Mos Eisley", "appearance": "{}"},
	{"id": 2, "name": "Bartholomew Ordo-Kryze the Second", "species": "twilek", "gender": "female",
			"location": "Theed Palace District", "appearance": "{}", "gm": true},
	{"id": 3, "name": "Lowbacca", "species": "wookiee", "gender": "male", "location": "Kachirho", "appearance": "{}"},
	{"id": 4, "name": "Navik", "species": "rodian", "gender": "male", "location": "Mos Eisley", "appearance": "{}"},
	{"id": 5, "name": "Momaw", "species": "ithorian", "gender": "male", "location": "Bestine", "appearance": "{}"},
	{"id": 6, "name": "Nien", "species": "sullustan", "gender": "female", "location": "Coronet", "appearance": "{}"},
	{"id": 7, "name": "Bossk", "species": "trandoshan", "gender": "male", "location": "Mos Espa", "appearance": "{}"},
	{"id": 8, "name": "Mira", "species": "zabrak", "gender": "female", "location": "Anchorhead", "appearance": "{}"},
	{"id": 9, "name": "Raddus", "species": "moncal", "gender": "male", "location": "Moenia", "appearance": "{}"},
]
# The title with all it shows: the news (a long title), the galaxy online, a server, and a long refusal.
const TITLE_PAGE := {
	"news": [
		{"date": "2026-12-23", "title": "Patch notes: 2026.12.23.3", "tag": "patch", "url": "https://swbfo.com/news.html#v2026.12.23.3"},
		{"date": "2026-12-22", "title": "City reputation, Sabacc emblems and a second Trade Outpost landing pad for every planet",
				"tag": "news", "url": "https://swbfo.com/news.html"},
		{"date": "2026-12-21", "title": "Patch notes: 2026.12.21.1", "tag": "patch", "url": "https://swbfo.com/news.html"},
		{"date": "2026-12-20", "title": "One-flag CTF scores at home", "tag": "news", "url": "https://swbfo.com/news.html"},
		{"date": "2026-12-19", "title": "Patch notes: 2026.12.19.2", "tag": "patch", "url": "https://swbfo.com/news.html"},
	],
	"galaxy": {"online": true, "players": 128},
	"server_text": "Server 203.0.113.250:7777",
	"version_text": "Build 2026.12.23.3",
	"status_text": "The server refused this character: that name is already taken by another account on this galaxy. Pick another name, or sign in to the account that made it.",
}

const SETTINGS := "<settings>"  # (a Settings in its place)

var _art: RefCounted
var _settings: RefCounted
var _failures: PackedStringArray = []
var _checked := 0
var _shrunk: PackedStringArray = []


func _initialize() -> void:
	_art = Bf2Art.load_from("res://imported_assets/hud")
	if _art == null:
		push_error("screen_fit_test: missing hud art")
		quit(1)
		return
	_settings = Settings.new()
	_run.call_deferred()


func _run() -> void:
	var cases: Array = []
	for name: String in SCREENS:
		cases.append([name, "", {"settings": SETTINGS} if name == "settings_screen" else {}])
	for page: Array in PAGES:
		cases.append(page)
	var menu: GDScript = load("res://scenes/main_menu.gd")
	for c: Array in cases:
		var screen: Control = load("res://ui/%s.gd" % c[0]).new(_art)
		await _check(screen, c[0] + (" (%s)" % c[1] if c[1] != "" else ""), c[2])
	await _check(menu.JoinServerScreen.new(_art), "main menu: join server", {})
	await _check(menu.MainMenuOverlay.new(_art), "main menu", {})
	await _check(menu.MainMenuOverlay.new(_art), "main menu (news, status, refusal)", TITLE_PAGE)
	if not _failures.is_empty():
		for f in _failures:
			push_error("screen_fit_test: " + f)
		print("screen_fit_test: %d FAILED of %d layouts" % [_failures.size(), _checked])
		quit(1)
		return
	print("screen_fit_test: scaled down to fit: %s" % ", ".join(_shrunk))
	print("screen_fit_test: all passed (%d layouts)" % _checked)
	quit(0)


# No text drawn under a button (the companion rows' stat line ran under theirs), and the next-Mk hint stays out of the row.
func _text_clear_of_buttons(trace: Array, where: String) -> void:
	var shown := 0
	for e: Dictionary in trace:
		if e["kind"] != "text":
			continue
		shown += 1
		if str(e["text"]).contains("(Mk "):
			_failures.append("%s: \"%s\" is the hint the row dropped" % [where, e["text"]])
		# Companions' own words (bug report 252): enhancements and slots, never augments or sockets.
		if str(e["text"]).to_lower().contains("augment") or str(e["text"]).to_lower().contains("socket"):
			_failures.append("%s: \"%s\" says augment or socket" % [where, e["text"]])
		var r: Rect2 = e["rect"]
		for b: Dictionary in trace:
			if b["kind"] == "button" and r.grow(-0.5).intersects((b["rect"] as Rect2).grow(-0.5)):
				_failures.append("%s: \"%s\" %s runs under the \"%s\" button %s" % [where, e["text"], r, b["text"], b["rect"]])
	if shown == 0:
		_failures.append("%s: no text traced" % where)


# A spec whose companions' "modules" and "augments" are packed string arrays, as the client's are (a const can't hold them).
func _packed(spec: Dictionary) -> Dictionary:
	var out: Dictionary = spec.duplicate(true)
	for c: Dictionary in out.get("companions", []):
		for key: String in ["modules", "augments"]:
			if c.has(key):
				c[key] = PackedStringArray(c[key])
	return out


# The Companions tab's Mk bars and Enhancement Slot icons (bug report 252): the number each page should show, greyed
# ones, inside the window and clear of every button, and the text each page has or lacks.
func _companion_marks(screen: Control, trace: Array, label: String, where: String, window: Rect2) -> void:
	var want: Dictionary = COMPANIONS_EXPECT.get(label, {})
	if want.is_empty():
		return
	var bars := 0
	var slots := 0
	var locked := 0
	for m: Dictionary in screen.painted_marks:
		var r: Rect2 = m["rect"]
		match str(m["kind"]):
			"bar":
				bars += 1
				locked += 1 if bool(m["locked"]) else 0
			"slot":
				slots += 1
		if not window.encloses(r):
			_failures.append("%s: a %s %s leaves the window" % [where, m["kind"], r])
		for b: Dictionary in trace:
			if b["kind"] == "button" and r.grow(-0.5).intersects((b["rect"] as Rect2).grow(-0.5)):
				_failures.append("%s: a %s %s is under the \"%s\" button %s" % [where, m["kind"], r, b["text"], b["rect"]])
	if bars != int(want["bars"]) or slots != int(want["slots"]) or locked != int(want["locked"]):
		_failures.append("%s: %d Mk bars (%d greyed) and %d slot icons, not %d (%d greyed) and %d" % [where, bars, locked, slots,
				int(want["bars"]), int(want["locked"]), int(want["slots"])])
	for need: String in want.get("present", []):
		if not trace.any(func(e: Dictionary) -> bool: return e["kind"] == "text" and str(e["text"]) == need):
			_failures.append("%s: \"%s\" isn't painted" % [where, need])
	for gone: String in want.get("absent", []):
		if trace.any(func(e: Dictionary) -> bool: return e["kind"] == "text" and str(e["text"]).contains(gone)):
			_failures.append("%s: \"%s\" is painted" % [where, gone])


# The world map's clock (bug report 270): painted in the screen's top left corner, inside the window, clear of the
# map's frame and its buttons, in the battle times' format.
func _map_clock(screen: Control, trace: Array, where: String, window: Rect2) -> void:
	var clock: Dictionary = {}
	for e: Dictionary in trace:
		if e["kind"] == "text" and str(e["text"]) == screen._clock_text:
			clock = e
			break
	if clock.is_empty():
		_failures.append("%s: no clock \"%s\" painted" % [where, screen._clock_text])
		return
	var r: Rect2 = clock["rect"]
	if not window.encloses(r):
		_failures.append("%s: the clock %s leaves the window" % [where, r])
	if r.position.x > screen.size.x * 0.1 or r.position.y > screen.size.y * 0.05:
		_failures.append("%s: the clock %s isn't in the top left corner" % [where, r])
	var covered: Array[Rect2] = screen.painted_frames.duplicate()
	for b: Dictionary in trace:
		if b["kind"] == "button":
			covered.append(b["rect"])
		elif b["kind"] == "text" and b != clock and str(b["text"]) != "local time":
			covered.append(b["rect"])
	for c: Rect2 in covered:
		if r.grow(-0.5).intersects(c.grow(-0.5)):
			_failures.append("%s: the clock %s overlaps %s" % [where, r, c])


func _check(screen: Control, label: String, props: Dictionary) -> void:
	root.add_child(screen)
	screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	screen.position = Vector2.ZERO
	screen.visible = true
	for k: String in props:
		if not k in screen:
			_failures.append("%s: no %s" % [label, k])
			screen.queue_free()
			return
		screen.set(k, _settings if props[k] is String and props[k] == SETTINGS else (_packed(props[k]) if k == "spec" else props[k]))
	var cases: Array = []
	for s: Vector2 in SIZES:
		cases.append([1.0, s])
	cases.append_array(SCALED)
	for c: Array in cases:
		var factor: float = c[0]
		var s: Vector2 = c[1]
		Bf2Art.ui_factor = factor
		screen.size = s
		var companions := label.begins_with("datapad_screen (companions")
		var trace_text := companions or label == "world_map_screen"
		if trace_text:
			Bf2Art.text_trace = []
		screen.queue_redraw()
		await process_frame
		await process_frame
		_checked += 1
		if trace_text:
			var trace: Array = Bf2Art.text_trace
			Bf2Art.text_trace = null
			if companions:
				_text_clear_of_buttons(trace, "%s at %dx%d" % [label, int(s.x), int(s.y)])
				_companion_marks(screen, trace, label, "%s at %dx%d" % [label, int(s.x), int(s.y)], Rect2(Vector2.ZERO, s).grow(0.5))
			else:
				_map_clock(screen, trace, "%s at %dx%d" % [label, int(s.x), int(s.y)], Rect2(Vector2.ZERO, s).grow(0.5))
		var where := "%s at %dx%d" % [label, int(s.x), int(s.y)]
		if factor != 1.0:
			where += " at %d%% UI Scale" % roundi(factor * 100.0)
		var tall: float = Bf2Art.unit(s.y)
		var u: float = screen.u
		var window := Rect2(Vector2.ZERO, s).grow(0.5)
		if factor != 1.0 and u < Bf2Art.MIN_UNIT_PX - 1e-4:
			_failures.append("%s: %.3f pixels a unit, under the legible least (%.2f)" % [where, u, Bf2Art.MIN_UNIT_PX])
		if factor == 1.0 and UNCHANGED.has(s) and not is_equal_approx(u, tall):
			_failures.append("%s: %.3f pixels a unit, not the window's height / 600 (%.3f)" % [where, u, tall])
		if u < tall - 1e-6:
			_shrunk.append("%s (x%.2f)" % [where, u / tall])
		var frames: Array[Rect2] = screen.painted_frames
		for r: Rect2 in frames:
			if not window.encloses(r):
				_failures.append("%s: a frame %s leaves the window (%.0f units across at %.3f pixels a unit)"
						% [where, r, r.size.x / u, u])
		for reg: Dictionary in screen._regions:
			var r: Rect2 = reg["rect"]
			if not window.encloses(r):
				_failures.append("%s: \"%s\" %s leaves the window" % [where, reg["id"], r])
		# No two buttons on top of each other (a layout squeezed past its room).
		var buttons: Array = []
		for reg: Dictionary in screen._regions:
			if screen._buttons.has(reg["id"]):
				buttons.append([reg["id"], reg["rect"]])
		for r: Rect2 in screen._dead_buttons:
			buttons.append(["(disabled)", r])
		for i in buttons.size():
			for j in range(i + 1, buttons.size()):
				var a: Rect2 = buttons[i][1]
				var b: Rect2 = buttons[j][1]
				if a.grow(-0.5).intersects(b.grow(-0.5)):
					_failures.append("%s: buttons \"%s\" %s and \"%s\" %s overlap" % [where, buttons[i][0], a, buttons[j][0], b])
		if screen.dock_left:
			var table := Rect2()
			for r: Rect2 in frames:
				if r.get_area() > table.get_area():
					table = r
			# The chat docked as game_session docks it, painted.
			var chat := ChatPanel.new(_art)
			root.add_child(chat)
			chat.set_anchors_preset(Control.PRESET_TOP_LEFT)
			chat.size = s
			chat.docked = true
			chat.dock_width = ChatPanel.dock_chat_units(s)
			chat.queue_redraw()
			await process_frame
			await process_frame
			var chat_x: float = chat.painted_frames[0].position.x
			chat.queue_free()
			for r: Rect2 in frames:
				if r.end.x > chat_x + 0.5:
					_failures.append("%s: a frame %s reaches under the docked chat (from x %.0f)" % [where, r, chat_x])
			if absf(table.position.x - (chat_x - table.end.x)) > 2.0:
				_failures.append("%s: %.1f px left of the table %s, %.1f px to the chat (from x %.0f)" % [where,
						table.position.x, table, chat_x - table.end.x, chat_x])
	Bf2Art.ui_factor = 1.0
	screen.queue_free()
	await process_frame
