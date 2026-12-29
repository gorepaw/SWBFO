# What a hub shows over Battlefront's HUD, in its style: the tooltip bar
# with what you can do where you stand (at a war terminal), the queue while
# you wait for a battle (your side, where, when), and how your last battle
# went when you're back. Draws, and while the cursor is free takes clicks on
# the status panel's loadouts and lights and the scanner's spawn list; the
# keys are the game's.
extends "res://ui/bf2_screen.gd"

# The status panel: a loadout's box clicked (0..4), and a screen's light
# clicked ("inventory", "datapad", "professions": its key's action).
signal loadout_clicked(index: int)
signal light_clicked(action: String)

const QuestLines = preload("res://ui/quest_lines.gd")
const CityBattleHud = preload("res://ui/city_battle_hud.gd")
const ScreenLights = preload("res://ui/screen_lights.gd")

const TOOLTIP_COLOR := Color8(192, 224, 224)  # Battlefront's tooltip box's
const VICTORY := Color(0.4, 0.65, 1.0)
const DEFEAT := Color(1.0, 0.35, 0.3)
const RAIL_GAP := 6.0      # between the left rail's boxes (and under the loadout box)
const NOTICE_MAX_W := 520.0  # the middle notice's widest (it was 680: it met the left rail)
const LEVEL_UP_MAX_W := 460.0  # the level-up banner's widest
# The free middle's left end: the left rail's narrowest (160, its margin and
# gaps), and the margin kept from the quest tracker's frame (units; bug report
# 198: the battle result's line ran across the tracker).
const COLUMN_LEFT := 206.0
const COLUMN_MARGIN := 14.0
# The status panel (panel_layout; units). Its frame's top-left corner, height
# and least width; the level's cell and the name line inset from its top
# left, the name and stats from its left, the stats row from its top.
const PANEL_TOP := 14.0
const PANEL_H := 62.0
const PANEL_MIN_W := 280.0
const PANEL_INSET := 9.0
const LEVEL_CELL := 44.0
const PANEL_TEXT_X := 60.0
const STATS_Y := 33.0
const PANEL_PAD_RIGHT := 12.0
const RING := 5.0          # the outer metal ring, outside the frame
const RIVET_AT := 2.6      # the rivets' line outside the frame (the ring's middle)
const RIVET_R := 2.8
const LOADOUT_BOX := 14.0  # a loadout's box, the gap between boxes, and the room after the name
const LOADOUT_GAP := 3.0
const LOADOUT_LEAD := 10.0
# A box's key ("F1"): a long one widens its box (to LOADOUT_BOX_MAX, the name
# giving up the room), then is drawn smaller (down to LOADOUT_TEXT_MIN), then cut.
const LOADOUT_BOX_MAX := 20.0
const LOADOUT_TEXT := 0.8
const LOADOUT_TEXT_MIN := 0.55
# A name wider than this is drawn smaller (down to NAME_MIN_SCALE), then cut
# short: the panel and its lights stay clear of a city battle's scoreboard.
const NAME_MAX_W := 128.0
const NAME_MIN_SCALE := 0.8
# The lights: radius, centres apart, K's centre from the frame's
# bottom-right corner (each way), the keycap's side and text scale, an idle
# jewel's brightness, and the room under them before the left rail.
const LIGHT_R := 9.45
const LIGHT_PITCH := 21.7
const LIGHT_CORNER := -1.0
const KEYCAP := 7.65
const KEYCAP_TEXT := 0.612
const LIGHT_IDLE := 0.38
const LIGHT_RAIL_GAP := 6.0
# [action (its key and its screen), jewel, glow], left to right.
const LIGHTS := [["inventory", "green", Color(0.2, 1.0, 0.3)], ["datapad", "blue", Color(0.3, 0.55, 1.0)],
		["professions", "red", Color(1.0, 0.22, 0.15)]]

# Set by the game before each redraw:
var tooltip := ""     # e.g. "Press E to use the War Terminal"; empty: none
var queue := {}       # {side, mode, icon, battlefield, starts_in, in_queue, leave_key}; empty: not queued
var notice := ""      # e.g. "Victory at Endor: 3 kills, 1 deaths, 2 captures"
var notice_alpha := 0.0
var level_up := {}    # {title, detail, alpha}: BF2-style profession level-up banner
# Screen heights covered at the top (a city battle's panel): the level-up
# banner goes under it (bug report 122).
var top_cover := 0.0
var info := {}        # the status panel's: see panel_layout
var switching := {}   # {name, progress}: non-empty while channeling a loadout switch
var tracker := {}     # the tracked quest: {title, step, line, progress, distance, log_key, timer {text, urgent}}; empty: none
var tracker_hidden := false  # the spawn or results screen is up: the tracker isn't drawn over it (bug report 55)
var tracker_off := false     # the player hid the tracker (Shift+L): its panel only, not the notices under the minimap
# Notices stacked under the minimap, centred on it: [{text, color, after
# ([[text, color]], optional: what follows the text)}] (the city battle's
# "Battle for X" with its scores or countdown, spectating; bug reports 71, 72,
# 207). The quest tracker below them makes room.
var status_lines: Array = []
# Where the tracked quest's step is, on screen: {at (pixels), onscreen,
# angle (radians: which way it lies, off screen), distance}; empty: none.
var waypoint := {}
var scanner := {}     # {mode, resource_name, concentration, peak_distance, cooldown, hint}; empty: off
# What's at the bottom that the scanner's panels keep clear of (bug report
# 149): the companion's frame, the chat; Rect2s in pixels (empty ones skipped).
var scanner_covers: Array = []
# Where the scanner's panels began when last drawn (pixels); 0: not drawn.
var scanner_top := 0.0
# Where the scanner's panels were drawn (empty: none): the feed's notices beside
# them wrap short of them (hub_ui hands the feed's HUD the main one's).
var scanner_rect := Rect2()
# The scanner's spawn list scrolls (the user, 2026-12-25): its first row
# shown, where it was drawn (the mouse takes it there while the cursor is
# free), and the pinned spawn it last scrolled to.
var _spawn_scroll := 0
var _spawn_list_rect := Rect2()
var _spawn_pinned := ""
var comm := {}        # a comm message being shown: {from, text, alpha, waiting (more after it)}; empty: none
var feed: Array = []  # notices, oldest first: [{text, alpha}], stacked at the left under the comm window
var floaters: Array = []  # gains floating up by the crosshair: [{text, color, t (0..1 of its life)}]
# Draws only the feed (placed under `comm`, which it doesn't draw): the hub's
# second HUD, over its screens, so a notice from one (a job you can't take)
# is seen over it.
var feed_only := false
# A refusal explained in the middle of the screen, over any screen open (the
# feed HUD draws it): {title, text, alpha}; empty: none.
var popup := {}
# In a queued battle, where the world's HUD is down (bug report 76): the feed
# HUD draws what's earned (floaters) and a profession's level-up banner too.
var draws_gains := false
# Where the left rail (the status panel, comm window and notices) ended when
# last drawn, pixels (0: nothing drawn): the group list starts under it.
var rail_end := 0.0
# The status panel's boxes and lights as drawn ("loadout:<i>", "light:<action>"
# -> Rect2): the mouse takes them while the cursor is free.
var _panel_hits := {}


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	# (The mouse goes through it everywhere but the status panel's boxes and
	# lights and the scanner's spawn list while the cursor is free: _has_point.)
	mouse_filter = Control.MOUSE_FILTER_STOP
	click_cue = &""  # (a light's screen sounds as it opens; a loadout's box clicks: _on_click)


func _has_point(point: Vector2) -> bool:
	if feed_only or Input.mouse_mode == Input.MOUSE_MODE_CAPTURED:
		return false
	if not scanner.is_empty() and _spawn_list_rect.has_point(point):
		return true
	for r: Rect2 in _panel_hits.values():
		if r.has_point(point):
			return true
	return false


# Whether `point` is over the scanner's spawn list while the cursor is free.
func over_spawn_list(point: Vector2) -> bool:
	return not feed_only and not scanner.is_empty() and _spawn_list_rect.has_point(point) \
			and Input.mouse_mode != Input.MOUSE_MODE_CAPTURED


# The wheel over the spawn list scrolls it; the rest (its scrollbar dragged,
# the status panel's clicks) as any screen's.
func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed and \
			(event.button_index == MOUSE_BUTTON_WHEEL_UP or event.button_index == MOUSE_BUTTON_WHEEL_DOWN):
		if over_spawn_list(event.position):
			_spawn_scroll += -1 if event.button_index == MOUSE_BUTTON_WHEEL_UP else 1
			queue_redraw()
		accept_event()
		return
	super._gui_input(event)


func _notification(what: int) -> void:
	if what == NOTIFICATION_MOUSE_EXIT and _hover != "":
		_hover = ""  # (a loadout's name put away)
		queue_redraw()


func _on_click(id: String, _at: Vector2) -> void:
	if id.begins_with("loadout:"):
		UiSounds.play(&"click")
		loadout_clicked.emit(int(id.substr(8)))
	elif id.begins_with("light:"):
		light_clicked.emit(id.substr(6))


func _paint() -> void:
	scanner_top = 0.0
	rail_end = 0.0
	_panel_hits.clear()
	if feed_only:
		if not feed.is_empty():
			_paint_feed()
		if not popup.is_empty() and float(popup.get("alpha", 0.0)) > 0.0:
			_paint_popup()
		if draws_gains and not floaters.is_empty():
			_paint_floaters()
		if draws_gains and not level_up.is_empty() and float(level_up.get("alpha", 0.0)) > 0.0:
			_paint_level_up()
		return
	if not info.is_empty():
		_paint_info()
	if not waypoint.is_empty():
		_paint_waypoint()
	if not tracker_hidden:
		_paint_status_lines()
	if _tracker_shown():
		_paint_tracker()
	if not scanner.is_empty():
		_paint_scanner()
	elif not feed_only:
		scanner_rect = Rect2()
		_spawn_list_rect = Rect2()
	if tooltip != "":
		_paint_tooltip()
	if not queue.is_empty():
		_paint_queue()
	if not switching.is_empty():
		_paint_switching()
	if not comm.is_empty() and float(comm.get("alpha", 0.0)) > 0.0:
		_paint_comm()
	if not feed.is_empty():
		_paint_feed()
	if not floaters.is_empty():
		_paint_floaters()
	if notice != "" and notice_alpha > 0:
		_paint_notice()
	if not level_up.is_empty() and float(level_up.get("alpha", 0.0)) > 0.0:
		_paint_level_up()
	if _hover.begins_with("loadout:") and Input.mouse_mode != Input.MOUSE_MODE_CAPTURED:
		_paint_loadout_tip()


# The status panel at the top left (request 295; the owner, 2026-12-25:
# "looks perfect in the city battle full, implement it"), in a double frame
# (Battlefront's panel, and its metal ring again outside it, riveted): the
# combat level big in a sunken cell, the character's name and the five
# loadouts beside it (the worn one lit), each box saying the key that switches
# to it (request 306), the faction points and credits under
# them with the PvP flag at that row's end, and on the frame's bottom-right
# corner three lights for the Inventory, Datapad and Professions screens,
# each with its key. While the cursor is free a loadout's box switches to it
# and a light opens its screen; a box's name shows over it.
# info: {name, level, fp, credits, loadout_index (0..4), loadout_names [5],
# loadout_keys [5], keys {inventory, datapad, professions}, lights {screen:
# "idle" | "lit" | "bright"}, pvp_side, pvp_seconds}
func panel_layout() -> Dictionary:
	var q := LOADOUT_BOX * u
	var labels: Array = []  # [{text, scale, w}], a box each
	var boxes_w := 4 * LOADOUT_GAP * u
	for i in 5:
		var label := _loadout_label(i)
		labels.append(label)
		boxes_w += float(label["w"])
	var name_max := NAME_MAX_W * u - (boxes_w - 5 * q - 4 * LOADOUT_GAP * u)
	var name := str(info.get("name", ""))
	var name_scale := 1.0
	var full_w: float = art.text_width("gamefont_small", name, u)
	if full_w > name_max:
		# A long name smaller, then cut short: the panel never reaches a city battle's scoreboard.
		name_scale = maxf(NAME_MIN_SCALE, name_max / full_w)
		name = fit_text("gamefont_small", name, name_max, name_scale)
	var name_w := minf(art.text_width("gamefont_small", name, u * name_scale), name_max)
	var w := maxf(PANEL_MIN_W * u, (PANEL_TEXT_X + LOADOUT_LEAD + PANEL_PAD_RIGHT) * u + name_w + boxes_w)
	var box := Rect2(Vector2(PANEL_TOP, PANEL_TOP) * u, Vector2(w, PANEL_H * u))
	var name_at := box.position + Vector2(PANEL_TEXT_X, PANEL_INSET) * u
	var line_mid: float = name_at.y + art.line_height("gamefont_small", u) * 0.5
	var loadouts: Array[Rect2] = []
	var bx := name_at.x + name_w + LOADOUT_LEAD * u
	for label: Dictionary in labels:
		loadouts.append(Rect2(Vector2(bx, line_mid - q * 0.5), Vector2(float(label["w"]), q)))
		bx += float(label["w"]) + LOADOUT_GAP * u
	# The lights: K's centre on the frame's corner (a unit in), P and I to its left.
	var r := LIGHT_R * u
	var corner := box.end + Vector2(LIGHT_CORNER, LIGHT_CORNER) * u
	var keys: Dictionary = info.get("keys", {})
	var lights: Array = []
	var drawn := box.grow(RING * u)
	for i in LIGHTS.size():
		var action: String = LIGHTS[i][0]
		var c := corner - Vector2((LIGHTS.size() - 1 - i) * LIGHT_PITCH * u, 0)
		var key := str(keys.get(action, ""))
		var cap_w := maxf(KEYCAP * u, art.text_width("gamefont_tiny", key, u * KEYCAP_TEXT) + 3 * u)
		var keycap := Rect2(c + Vector2(r * 0.42, r * 0.38), Vector2(cap_w, KEYCAP * u))
		var disc := Rect2(c - Vector2(r, r), Vector2(r, r) * 2.0)
		lights.append({"action": action, "centre": c, "disc": disc, "keycap": keycap, "key": key,
				"rect": disc.merge(keycap)})
		drawn = drawn.merge(disc.merge(keycap))
	# Rivets on the ring: its corners, and a third and two thirds along its
	# top and bottom; none under the lights (the bottom-right corner's is K's).
	var ring_line := box.grow(RIVET_AT * u)
	var lights_left: float = (lights[0]["disc"] as Rect2).position.x
	var rivets: Array = []
	var rr := RIVET_R * u
	for at: Vector2 in [ring_line.position, Vector2(ring_line.end.x, ring_line.position.y),
			Vector2(ring_line.position.x, ring_line.end.y), ring_line.end]:
		if at.y < box.end.y or at.x < lights_left - 2.0 * rr:
			rivets.append({"at": at, "r": rr})
	for share: float in [1.0 / 3.0, 2.0 / 3.0]:
		var x := ring_line.position.x + ring_line.size.x * share
		rivets.append({"at": Vector2(x, ring_line.position.y), "r": rr * 0.8})
		if x < lights_left - 2.0 * rr:
			rivets.append({"at": Vector2(x, ring_line.end.y), "r": rr * 0.8})
	return {"box": box, "ring": box.grow(RING * u), "level_cell": Rect2(box.position + Vector2(PANEL_INSET, PANEL_INSET) * u,
			Vector2(LEVEL_CELL, LEVEL_CELL) * u), "name": name, "name_scale": name_scale, "name_w": name_w,
			"name_at": Vector2(name_at.x, line_mid - art.line_height("gamefont_small", u * name_scale) * 0.5),
			"loadouts": loadouts, "loadout_labels": labels, "stats_at": box.position + Vector2(PANEL_TEXT_X, STATS_Y) * u, "lights": lights,
			"rivets": rivets, "rect": drawn}


func _paint_info() -> void:
	var lay := panel_layout()
	var box: Rect2 = lay["box"]
	art.draw_border(self, lay["ring"], "border_3_pieces", Color(0.95, 0.97, 1.0))
	frame(box, "border_3_pieces")
	if art.skin() == null:  # (the ring and its rivets are Battlefront's metal: none in another skin)
		for rivet: Dictionary in lay["rivets"]:
			_rivet(rivet["at"], rivet["r"])
	# The combat level, big in its cell.
	var cell: Rect2 = lay["level_cell"]
	_sunken(cell)
	text("gamefont_tiny", "LEVEL", Vector2(cell.get_center().x, cell.position.y + 4 * u), "Center", DIM, 0.75)
	var level := str(int(info.get("level", 1)))
	var level_scale := minf(1.3, (LEVEL_CELL - 6.0) * u / maxf(1.0, art.text_width("gamefont_large", level, u)))
	text("gamefont_large", level, Vector2(cell.get_center().x, cell.position.y + 14 * u), "Center", ACCENT, level_scale)
	text("gamefont_small", str(lay["name"]), lay["name_at"], "Left", ACCENT, float(lay["name_scale"]))
	var free := Input.mouse_mode != Input.MOUSE_MODE_CAPTURED
	var active := int(info.get("loadout_index", -1))
	var boxes: Array[Rect2] = lay["loadouts"]
	for i in boxes.size():
		var r := boxes[i]
		var on := i == active
		_sunken(r)
		if on:
			draw_rect(r.grow(-1), Color(ACCENT, 0.28))
			draw_rect(r, ACCENT, false, maxf(1.5, 0.9 * u))
		elif free and _hover == "loadout:%d" % i:
			draw_rect(r, Color(TEXT, 0.6), false, maxf(1.0, 0.6 * u))
		var label: Dictionary = lay["loadout_labels"][i]
		var scale := float(label["scale"])
		text("gamefont_tiny", str(label["text"]), Vector2(r.get_center().x,
				r.get_center().y - art.line_height("gamefont_tiny", u * scale) * 0.5), "Center", ACCENT if on else DIM, scale)
		_panel_hits["loadout:%d" % i] = r
		region(r, "loadout:%d" % i)
	text("gamefont_tiny", "%d FP   |   %d Cr" % [int(info.get("fp", 0)), int(info.get("credits", 0))], lay["stats_at"], "Left", TEXT)
	_paint_pvp_flag(box)
	var states: Dictionary = info.get("lights", {})
	for i in (lay["lights"] as Array).size():
		var light: Dictionary = lay["lights"][i]
		_paint_light(light, LIGHTS[i], str(states.get(light["action"], "idle")))
		_panel_hits["light:" + str(light["action"])] = light["rect"]
		region(light["rect"], "light:" + str(light["action"]))
	rail_end = maxf(rail_end, (lay["rect"] as Rect2).end.y)


# A light: BF2's loading light in its colour, dimmed while idle; blinking, a
# brighter jewel with a near-white hot centre, every glow inside its circle;
# its key on a keycap at its bottom right.
func _paint_light(light: Dictionary, spec: Array, state: String) -> void:
	var c: Vector2 = light["centre"]
	var r := LIGHT_R * u
	var glow: Color = spec[2]
	draw_circle(c + Vector2(1.2, 1.6), r * 0.98, Color(0, 0, 0, 0.6))
	var jewel := ScreenLights.jewel(str(spec[1]))
	var disc: Rect2 = light["disc"]
	if jewel != null:
		draw_texture_rect(jewel, disc, false, Color(LIGHT_IDLE, LIGHT_IDLE, LIGHT_IDLE) if state == "idle" else Color.WHITE)
	else:
		draw_circle(c, r * 0.9, Color(glow, 0.4 if state == "idle" else 1.0))
	if state == "bright":
		# (The jewel is about 0.72 of the light's radius, inside the bezel.)
		draw_circle(c, r * 0.66, Color(glow, 0.45))
		draw_circle(c, r * 0.46, Color(glow.lerp(Color.WHITE, 0.45), 0.6))
		draw_circle(c, r * 0.24, Color(glow.lerp(Color.WHITE, 0.85), 0.85))
	var keycap: Rect2 = light["keycap"]
	draw_rect(keycap, Color(0.05, 0.06, 0.08, 0.9))
	draw_rect(keycap, Color(0.62, 0.65, 0.7, 0.9), false, 1.0)
	text("gamefont_tiny", str(light["key"]), Vector2(keycap.get_center().x,
			keycap.get_center().y - art.line_height("gamefont_tiny", u * KEYCAP_TEXT) * 0.5), "Center", TEXT, KEYCAP_TEXT)


# A rivet on the outer ring: its shadow, the head and its highlight.
func _rivet(c: Vector2, r: float) -> void:
	draw_circle(c + Vector2(1, 1), r + 0.8, Color(0, 0, 0, 0.7))
	draw_circle(c, r, Color(0.42, 0.44, 0.46))
	draw_circle(c - Vector2(r, r) * 0.25, r * 0.7, Color(0.62, 0.64, 0.66))
	draw_circle(c - Vector2(r, r) * 0.35, r * 0.3, Color(0.85, 0.87, 0.9))


# A cell sunk into the panel: dark, shadowed at its top and left, lit at its
# bottom and right (the level's, a loadout's box).
func _sunken(rect: Rect2) -> void:
	draw_rect(rect, Color(0, 0, 0, 0.55))
	draw_line(rect.position, Vector2(rect.end.x, rect.position.y), Color(0, 0, 0, 0.9), 2.0)
	draw_line(rect.position, Vector2(rect.position.x, rect.end.y), Color(0, 0, 0, 0.9), 2.0)
	draw_line(Vector2(rect.position.x, rect.end.y), rect.end, Color(0.72, 0.74, 0.78, 0.55), 1.0)
	draw_line(Vector2(rect.end.x, rect.position.y), rect.end, Color(0.72, 0.74, 0.78, 0.55), 1.0)


# Loadout `i`'s switch key as its box says it: the player's binding, the long
# names shortened ("Mouse 4" as "M4"), "-" for none. {text, scale, w (pixels)}
func _loadout_label(i: int) -> Dictionary:
	var keys: Array = info.get("loadout_keys", [])
	var key := str(keys[i]) if i < keys.size() else str(i + 1)
	if key == "" or key == "Unbound":
		key = "-"
	for pair: Array in [["Left Mouse", "LMB"], ["Right Mouse", "RMB"], ["Middle Mouse", "MMB"],
			["Wheel Up", "WhU"], ["Wheel Down", "WhD"], ["Mouse ", "M"], ["Kp ", "K"],
			["Shift+", "S+"], ["Ctrl+", "C+"], ["Alt+", "A+"]]:
		key = key.replace(pair[0], pair[1])
	var pad := 3.0 * u
	var full_w: float = art.text_width("gamefont_tiny", key, u * LOADOUT_TEXT)
	var w := clampf(full_w + pad, LOADOUT_BOX * u, LOADOUT_BOX_MAX * u)
	var scale := LOADOUT_TEXT
	if full_w > w - pad:
		scale = maxf(LOADOUT_TEXT_MIN, LOADOUT_TEXT * (w - pad) / full_w)
		key = fit_text("gamefont_tiny", key, w - pad, scale)
	return {"text": key, "scale": scale, "w": w}


# A loadout box under the cursor: its name (and how to switch to it) just
# under it.
func _paint_loadout_tip() -> void:
	var i := int(_hover.substr(8))
	var names: Array = info.get("loadout_names", [])
	if i < 0 or i >= names.size() or not _panel_hits.has(_hover):
		return
	var anchor: Rect2 = _panel_hits[_hover]
	var title := str(names[i])
	var keys: Array = info.get("loadout_keys", [])
	var key := str(keys[i]) if i < keys.size() else str(i + 1)
	var detail := "Worn now" if i == int(info.get("loadout_index", -1)) else \
			"Click to switch" if key == "" or key == "Unbound" else "Click or press %s to switch" % key
	var w: float = maxf(art.text_width("gamefont_small", title, u), art.text_width("gamefont_tiny", detail, u)) + 24 * u
	var tip := Rect2(Vector2(anchor.position.x - 8 * u, anchor.end.y + 8 * u), Vector2(w, 40 * u))
	tip.position.x = clampf(tip.position.x, 4 * u, maxf(4 * u, size.x - tip.size.x - 4 * u))
	draw_rect(tip, ui(Color(0.04, 0.05, 0.07, 0.92)))
	frame(tip)
	text("gamefont_small", title, tip.position + Vector2(12, 5) * u, "Left", ACCENT)
	text("gamefont_tiny", detail, tip.position + Vector2(12, 23) * u, "Left", DIM)


# Flagged for PvP: the side's insignia at the stats row's right end, in its
# color, and the flag's countdown (if it has one) beside it.
func _paint_pvp_flag(box: Rect2) -> void:
	var side := int(info.get("pvp_side", -1))
	if side < 0:
		return
	var color := CityBattleHud.side_color(side, side)  # (as its own side sees it)
	var right := box.end.x - 10 * u
	var y := box.position.y + STATS_Y * u
	var seconds := int(info.get("pvp_seconds", 0))
	if seconds > 0:
		var clock := "%d:%02d" % [seconds / 60, seconds % 60]
		text("gamefont_tiny", clock, Vector2(right, y), "Right", color)
		right -= art.text_width("gamefont_tiny", clock, u) + 4 * u
	var icon := 13 * u
	var line_mid: float = y + art.line_height("gamefont_tiny", u) * 0.5
	art.draw_icon(self, ["all_icon", "imp_icon", "rep_icon", "cis_icon"][side] if side < 4 else "",
			Rect2(Vector2(right - icon, line_mid - icon * 0.5), Vector2(icon, icon)), color)


func _paint_switching() -> void:
	var box := Rect2(Vector2(size.x * 0.5 - 150 * u, size.y * 0.72), Vector2(300, 46) * u)
	frame(box)
	text("gamefont_tiny", "Switching to %s..." % str(switching.get("name", "Loadout")),
			Vector2(box.get_center().x, box.position.y + 8 * u), "Center", ACCENT)
	var bar_bg := Rect2(box.position + Vector2(16, 26) * u, Vector2(268, 10) * u)
	draw_rect(bar_bg, ui(BAR_TRACK))
	var frac := clampf(float(switching.get("progress", 0.0)), 0.0, 1.0)
	draw_rect(Rect2(bar_bg.position, Vector2(bar_bg.size.x * frac, bar_bg.size.y)), ui(ACCENT))


# Where the notices under the minimap start (the minimap's frame ends near
# 133 units down), and each line's height.
const STATUS_TOP := 138.0
const TRACKER_TOP := 150.0
# The minimap's centre across the screen: Battlefront's player1map stands at
# Position 0.917484 x 0.110884, a top-level element's, so a share of the
# screen's width (Bf2Hud._local) at any aspect.
const MAP_CENTER_X := 0.917484
const STATUS_SCALE := 0.9
const STATUS_MARGIN := 6.0  # units kept from the screen's right edge
const STATUS_GAP := 8.0     # units between a line's text and what follows it (the scores, a clock), and between those
# The effects' rows left of the minimap (AbilityBar: their right edge at
# MAP_CENTER_X of the width less MAP_EDGE of the height), kept this far clear.
const EFFECTS_RIGHT_X := 0.918
const EFFECTS_EDGE := 0.125
const EFFECTS_CLEAR := 4.0


func _status_line_height() -> float:
	return art.line_height("gamefont_tiny", u) + 2 * u


# The tracker's top: its usual place, or under the notices when they reach it.
func _tracker_top() -> float:
	if status_lines.is_empty():
		return TRACKER_TOP * u
	var rows: Array = status_layout()["rows"]
	return maxf(TRACKER_TOP * u, STATUS_TOP * u + rows.size() * _status_line_height() + 6 * u)


# The notices under the minimap (bug report 207): each centred on the
# minimap's centre, as wide as the room each side of it gives (the screen's
# right edge, the effects' column at its left): a line's text (wrapped to
# that), and under it its pieces (`after`: a battle's scores in the sides'
# colors, its countdown), always on a row of their own so the block keeps its
# shape as the numbers tick and as a battle goes from forming to live.
# Returns {centre (x, pixels), max_w, rows: [{pieces ([[text, color]]), rect
# (pixels)}], rect (all of them)}.
func status_layout() -> Dictionary:
	# (The minimap's scaled about the screen's right edge by the UI Scale: Bf2Hud.)
	var map_f: float = Bf2Art.ui_factor_at(size.y)
	var centre := size.x - size.x * (1.0 - MAP_CENTER_X) * map_f
	var effects_right := size.x - (size.x * (1.0 - EFFECTS_RIGHT_X) + size.y * EFFECTS_EDGE) * map_f
	var half := minf(size.x - STATUS_MARGIN * u - centre, centre - effects_right - EFFECTS_CLEAR * u)
	var max_w := maxf(half * 2.0, 40.0 * u)
	var gap := STATUS_GAP * u
	var lh := _status_line_height()
	var rows: Array = []
	for line: Dictionary in status_lines:
		var color: Color = line.get("color", ACCENT)
		var after: Array = line.get("after", [])
		var head := str(line.get("text", ""))
		for part in wrap_lines("gamefont_tiny", head, max_w, STATUS_SCALE):
			rows.append([[fit_text("gamefont_tiny", part, max_w, STATUS_SCALE), color]])
		var row: Array = []
		for piece: Array in after:
			var cut: Array = [fit_text("gamefont_tiny", str(piece[0]), max_w, STATUS_SCALE), piece[1]]
			if not row.is_empty() and _pieces_width(row + [cut]) > max_w:
				rows.append(row)
				row = []
			row.append(cut)
		if not row.is_empty():
			rows.append(row)
	var out: Array = []
	var whole_rect := Rect2()
	for i in rows.size():
		var w := _pieces_width(rows[i])
		var r := Rect2(Vector2(centre - w * 0.5, STATUS_TOP * u + i * lh), Vector2(w, lh))
		out.append({"pieces": rows[i], "rect": r})
		whole_rect = r if i == 0 else whole_rect.merge(r)
	return {"centre": centre, "max_w": max_w, "rows": out, "rect": whole_rect}


# How wide `pieces` ([[text, color]]) are in a row, STATUS_GAP between them.
func _pieces_width(pieces: Array) -> float:
	var w := 0.0
	for i in pieces.size():
		w += art.text_width("gamefont_tiny", str(pieces[i][0]), u * STATUS_SCALE) + (STATUS_GAP * u if i > 0 else 0.0)
	return w


# Small lines centred under the minimap, over the tracker (status_layout).
func _paint_status_lines() -> void:
	for row: Dictionary in status_layout()["rows"]:
		var r: Rect2 = row["rect"]
		var x := r.position.x
		for piece: Array in row["pieces"]:
			text("gamefont_tiny", str(piece[0]), Vector2(x, r.position.y), "Left", piece[1], STATUS_SCALE)
			x += art.text_width("gamefont_tiny", str(piece[0]), u * STATUS_SCALE) + STATUS_GAP * u


# The tracker's frame and its wrapped lines: {box (pixels), lines, titles,
# extra (the rows a long title adds)}. The middle's messages keep left of box.
func _tracker_parts() -> Dictionary:
	var step := str(tracker.get("step", ""))
	var progress := str(tracker.get("progress", ""))
	var lines := _wrap_line(step + ("  " + progress if progress != "" else ""), 258 * u)
	# A long title wraps too (it ran out past the frame's right side), each
	# line after the first pushing the step down a title's row.
	var titles := _wrap_line(str(tracker.get("title", "")), 258 * u, "gamefont_small")
	var extra := 20 * maxi(titles.size() - 1, 0)
	var timer: Dictionary = tracker.get("timer", {})
	var box := Rect2(Vector2(size.x - 296 * u, _tracker_top()),
			Vector2(282 * u, (58 + extra + 15 * lines.size() + (24 if not timer.is_empty() else 0)) * u))
	return {"box": box, "lines": lines, "titles": titles, "extra": extra}


# Whether the tracker is on screen (it's drawn by the world's HUD only).
func _tracker_shown() -> bool:
	return not feed_only and not tracker.is_empty() and not tracker_hidden and not tracker_off


# What the effects' rows at the top (AbilityBar) keep clear of, as drawn now:
# {left: they stay right of these (the status panel, the left rail, the
# queue), right: left of these (the quest tracker)}, pixels.
func keep_clear() -> Dictionary:
	var left: Array[Rect2] = []
	var right: Array[Rect2] = []
	if not is_visible_in_tree():
		return {"left": left, "right": right}
	if not feed_only:
		if not info.is_empty():
			left.append(panel_layout()["rect"])
		if not queue.is_empty():
			left.append(Rect2(Vector2(size.x * 0.5 - 170 * u, 14 * u), Vector2(340, 92) * u))
	if rail_end > _rail_top():
		left.append(Rect2(Vector2(14 * u, _rail_top()), Vector2(_rail_width(), rail_end - _rail_top())))
	if _tracker_shown():
		right.append(_tracker_parts()["box"])
	return {"left": left, "right": right}


# The tracked quest, at the right: its title, the step it's on and how far.
func _paint_tracker() -> void:
	var parts := _tracker_parts()
	var lines: PackedStringArray = parts["lines"]
	var titles: PackedStringArray = parts["titles"]
	var extra: int = parts["extra"]
	var timer: Dictionary = tracker.get("timer", {})
	var box: Rect2 = parts["box"]
	# Its questline's emblem and name head it, the frame in the line's color.
	var quest_line := str(tracker.get("line", ""))
	var emblem := QuestLines.has_emblem(quest_line)
	frame(box, "border_3_pieces", QuestLines.tint_of(quest_line) if emblem else Color.WHITE)
	var head := box.position + Vector2(12, 8) * u
	if emblem:
		QuestLines.draw(art, self, quest_line, Rect2(head + Vector2(0, -2) * u, Vector2(15, 15) * u))
		head.x += 20 * u
	text("gamefont_tiny", "%s   [%s] Log" % [QuestLines.name_of(quest_line) if emblem else "Quest",
			str(tracker.get("log_key", "L"))], head, "Left", QuestLines.tint_of(quest_line) if emblem else DIM)
	var distance := str(tracker.get("distance", ""))
	if distance != "":
		text("gamefont_tiny", distance, Vector2(box.end.x - 12 * u, box.position.y + 8 * u), "Right", ACCENT)
	for i in titles.size():
		text("gamefont_small", titles[i], box.position + Vector2(12, 24 + 20 * i) * u, "Left", ACCENT)
	var y := box.position.y + (44 + extra) * u
	for line in lines:
		text("gamefont_tiny", line, Vector2(box.position.x + 12 * u, y), "Left", TEXT)
		y += 15 * u
	if not timer.is_empty():
		# The clock, as the queue's countdown is drawn; red in its last 30 s.
		text("gamefont_small", str(timer.get("text", "")), Vector2(box.position.x + 12 * u, y + 4 * u), "Left",
				DEFEAT if bool(timer.get("urgent", false)) else ACCENT)


# A comm message, at the left under the loadout box: an incoming
# transmission, who it's from, and what they say.
func _comm_rect() -> Rect2:
	var w := _rail_width()
	var lines := _wrap_line(str(comm.get("text", "")), w - 24 * u)
	var lh: float = art.line_height("gamefont_tiny", u) + 3 * u
	return Rect2(Vector2(14 * u, _rail_top()), Vector2(w, 50 * u + lines.size() * lh))


# The left rail (comm window, then the notices) starts under the status
# panel's lights (K's bottom, a unit inside the frame's corner, plus its
# radius) with LIGHT_RAIL_GAP between.
func _rail_top() -> float:
	return (PANEL_TOP + PANEL_H + LIGHT_CORNER + LIGHT_R + LIGHT_RAIL_GAP) * u


# The left rail's width: 340 at most, and never into what's in the middle
# (the queue, a notice, a level-up banner), RAIL_GAP short of it; nor into a
# city battle's scoreboard (top_cover: it's up), RAIL_GAP short of it, so a
# commander's transmission wraps rather than run under it.
func _rail_width() -> float:
	var middle := size.x
	if not queue.is_empty():
		middle = minf(middle, size.x * 0.5 - 170 * u)
	if notice != "" and notice_alpha > 0:
		var col := _column(NOTICE_MAX_W * u)
		middle = minf(middle, col.x - col.y * 0.5 - 20 * u)  # (its box's padding)
	if not level_up.is_empty() and float(level_up.get("alpha", 0.0)) > 0.0:
		var col := _column(LEVEL_UP_MAX_W * u)
		middle = minf(middle, col.x - col.y * 0.5)
	var w := middle - RAIL_GAP * 2 * u - 14 * u
	if top_cover > 0.0:
		w = minf(w, (size.x - CityBattleHud.PANEL_W * u) * 0.5 - RAIL_GAP * u - 14 * u)
	return clampf(w, 160 * u, 340 * u)


# The free middle of the screen, as x pixels (left, right): from the left
# rail's narrowest end to the quest tracker's left edge when it's shown (its
# actual rect, bug report 198), or near the screen's right edge.
func _middle_bounds() -> Vector2:
	var left := COLUMN_LEFT * u
	var right := size.x - 40 * u
	if _tracker_shown():
		right = minf(right, (_tracker_parts()["box"] as Rect2).position.x - COLUMN_MARGIN * u)
	return Vector2(left, maxf(right, left + 120 * u))


# Where a message up to `max_w` pixels wide goes in the middle: Vector2(its
# centre x, its width). The width is the most the free middle gives it. The
# centre is the screen's middle when `need` (what it actually takes, the
# full width by default) fits there with room each side, else the free
# column's middle, nearest the screen's.
func _column(max_w: float, need := -1.0) -> Vector2:
	var bounds := _middle_bounds()
	var mid := size.x * 0.5
	var width := minf(max_w, bounds.y - bounds.x)
	var span_left := clampf(mid - width * 0.5, bounds.x, bounds.y - width)
	var centre := span_left + width * 0.5
	var sym := 2.0 * minf(mid - bounds.x, bounds.y - mid)
	if (need if need >= 0.0 else width) <= sym + 0.5:
		centre = mid
	return Vector2(centre, width)


# How wide the middle's notice and level-up banner may be drawn.
func _notice_width() -> float:
	return _column(NOTICE_MAX_W * u).y


func _level_up_width() -> float:
	return _column(minf(size.x - 100 * u, LEVEL_UP_MAX_W * u)).y


func _paint_comm() -> void:
	var alpha := clampf(float(comm.get("alpha", 0.0)), 0.0, 1.0)
	var box := _comm_rect()
	var lines := _wrap_line(str(comm.get("text", "")), box.size.x - 24 * u)
	var lh: float = art.line_height("gamefont_tiny", u) + 3 * u
	frame(box, "border_3_pieces", Color(1, 1, 1, alpha))
	var waiting := int(comm.get("waiting", 0))
	text("gamefont_tiny", "Incoming transmission" + ("  (+%d)" % waiting if waiting > 0 else ""),
			box.position + Vector2(12, 8) * u, "Left", Color(DIM, alpha))
	var from := str(comm.get("from", ""))
	text("gamefont_small", from if from != "" else "Unknown", box.position + Vector2(12, 22) * u, "Left",
			Color(ACCENT, alpha))
	var y := box.position.y + 42 * u
	for line in lines:
		text("gamefont_tiny", line, Vector2(box.position.x + 12 * u, y), "Left", Color(TEXT, alpha))
		y += lh
	rail_end = maxf(rail_end, box.end.y)


# The notices, a box each in the comm window's frame, under it (or where it
# would be), oldest at the top; each fades as it goes.
func _paint_feed() -> void:
	var y := _rail_top()
	if not comm.is_empty() and float(comm.get("alpha", 0.0)) > 0.0:
		y = _comm_rect().end.y + RAIL_GAP * u
	var rail_w := _rail_width()
	var lh: float = art.line_height("gamefont_tiny", u) + 3 * u
	for f: Dictionary in feed:
		var alpha := clampf(float(f.get("alpha", 1.0)), 0.0, 1.0)
		var room := rail_w
		var lines := _wrap_line(str(f.get("text", "")), room - 24 * u)
		# Beside the scanner's panels: short of them, wrapped narrower (none
		# at all where there's no room left of them).
		if scanner_rect.has_area():
			var tall := 16 * u + lines.size() * lh
			if y + tall > scanner_rect.position.y and y < scanner_rect.end.y \
					and 14 * u + rail_w > scanner_rect.position.x - RAIL_GAP * u:
				room = scanner_rect.position.x - RAIL_GAP * u - 14 * u
				if room < 140 * u:
					break
				lines = _wrap_line(str(f.get("text", "")), room - 24 * u)
		# As wide as its longest line (a short notice gets a short box), at
		# most the comm window's width.
		var widest := 0.0
		for line in lines:
			widest = maxf(widest, art.text_width("gamefont_tiny", line, u))
		var box := Rect2(Vector2(14 * u, y), Vector2(minf(room, widest + 26 * u), 16 * u + lines.size() * lh))
		frame(box, "border_3_pieces", Color(1, 1, 1, alpha))
		var ty := y + 8 * u
		for line in lines:
			text("gamefont_tiny", line, Vector2(box.position.x + 12 * u, ty), "Left", Color(TEXT, alpha))
			ty += lh
		rail_end = maxf(rail_end, box.end.y)
		y = box.end.y + RAIL_GAP * u


# What you just earned, rising from right of the crosshair and fading;
# several at once side by side in time, one over another.
func _paint_floaters() -> void:
	var base := Vector2(size.x * 0.5 + 60 * u, size.y * 0.5 - 20 * u)
	var lh: float = art.line_height("gamefont_small", u) + 4 * u
	for i in floaters.size():
		var f: Dictionary = floaters[i]
		var t := clampf(float(f.get("t", 0.0)), 0.0, 1.0)
		var color: Color = f.get("color", ACCENT)
		color.a = 1.0 - smoothstep(0.6, 1.0, t)
		var at := base + Vector2(0, -t * 70 * u - (floaters.size() - 1 - i) * lh)
		text("gamefont_small", str(f.get("text", "")), at, "Left", color)


func _wrap_line(value: String, width: float, font_name := "gamefont_tiny") -> PackedStringArray:
	var lines := PackedStringArray()
	for para in value.split("\n"):
		var line := ""
		for word in para.split(" ", false):
			var candidate := word if line == "" else line + " " + word
			if line != "" and art.text_width(font_name, candidate, u) > width:
				lines.append(line)
				line = word
			else:
				line = candidate
		if line != "":
			lines.append(line)
	return lines


# Battlefront's objective marker: its chevrons over the place, with the
# distance under them; off screen, its other chevrons at the edge, pointing
# the way.
func _paint_waypoint() -> void:
	var at: Vector2 = waypoint["at"]
	var icon_size := 30 * u
	var color := Color(ACCENT, 0.9)
	if bool(waypoint.get("onscreen", false)):
		if not bool(waypoint.get("icon", true)):
			# (A world chevron stands at `at`: the distance under it.)
			text("gamefont_tiny", str(waypoint.get("distance", "")), at + Vector2(0, 14 * u), "Center", color)
			return
		var t: Texture2D = art.texture("hud_objective_icon")
		if t != null:
			draw_texture_rect(t, Rect2(at - Vector2(icon_size * 0.5, icon_size), Vector2(icon_size, icon_size)), false, color)
		text("gamefont_tiny", str(waypoint.get("distance", "")), at + Vector2(0, 4 * u), "Center", color)
		return
	var t: Texture2D = art.texture("hud_objective_icon_offscreen")
	if t == null:
		return
	# Its chevrons point up: turned to point the way.
	draw_set_transform(at, float(waypoint.get("angle", 0.0)) + PI * 0.5)
	draw_texture_rect(t, Rect2(-Vector2(icon_size, icon_size) * 0.5, Vector2(icon_size, icon_size)), false, color)
	draw_set_transform(Vector2.ZERO)
	var inward := -Vector2.from_angle(float(waypoint.get("angle", 0.0))) * icon_size * 1.1
	text("gamefont_tiny", str(waypoint.get("distance", "")), at + inward - Vector2(0, 6 * u), "Center", color)


# Battlefront's tooltip: its text on a dark bar fading out at the ends.
func _paint_tooltip() -> void:
	var width: float = art.text_width("gamefont_tiny", tooltip, u) + 120 * u
	var bar := Rect2(Vector2((size.x - width) * 0.5, size.y - 92 * u), Vector2(width, 26 * u))
	if scanner_top > 0.0:
		bar.position.y = scanner_top - 32 * u  # (just over the scanner's panels, low at the bottom)
	var t: Texture2D = art.texture("tooltipsborder")
	if t != null:
		# The bar is a strip across the middle of its texture.
		var strip := Rect2(Vector2(20, 106) * t.get_size() / Vector2(512, 256), Vector2(472, 42) * t.get_size() / Vector2(512, 256))
		draw_texture_rect_region(t, bar, strip, Color(TOOLTIP_COLOR, 0.95))
	else:
		draw_rect(bar, ui(Color(0.1, 0.1, 0.1, 0.8)))
	text("gamefont_tiny", tooltip, Vector2(bar.get_center().x, bar.get_center().y - art.line_height("gamefont_tiny", u) * 0.5),
			"Center", TOOLTIP_COLOR)


# Queued: a panel at the top, the side's icon, where, and the countdown.
func _paint_queue() -> void:
	var box := Rect2(Vector2(size.x * 0.5 - 170 * u, 14 * u), Vector2(340, 92) * u)
	frame(box)
	art.draw_icon(self, str(queue.get("icon", "")), Rect2(box.position + Vector2(14, 16) * u, Vector2(56, 56) * u), ACCENT)
	var x := box.position.x + 82 * u
	text("gamefont_tiny", "Queued for the %s" % queue.get("side", ""), Vector2(x, box.position.y + 12 * u), "Left", DIM)
	var where := str(queue.get("battlefield", ""))
	text("gamefont_medium", where if where != "" else "Choosing a battlefield", Vector2(x, box.position.y + 30 * u),
			"Left", TEXT)
	text("gamefont_tiny", "%d in the queue     %s  leave" % [int(queue.get("in_queue", 0)), queue.get("leave_key", "X")],
			Vector2(x, box.position.y + 62 * u), "Left", DIM)
	var seconds := ceili(float(queue.get("starts_in", 0)))
	text("gamefont_large", "0:%02d" % seconds if seconds > 0 else "--", Vector2(box.end.x - 16 * u, box.position.y + 24 * u),
			"Right", ACCENT)


# A boxed title and its explanation, a little above the middle.
func _paint_popup() -> void:
	var alpha := clampf(float(popup.get("alpha", 0.0)), 0.0, 1.0)
	var max_w := minf(NOTICE_MAX_W * u, size.x - 80 * u)
	var lines := _wrap_line(str(popup.get("text", "")), max_w, "gamefont_small")
	var lh: float = art.line_height("gamefont_small", u) + 3 * u
	var title_h: float = art.line_height("gamefont_medium", u) + 8 * u
	var pad := 18 * u
	var box_w := max_w + pad * 2.0
	var box_h := pad * 2.0 + title_h + lines.size() * lh
	var box := Rect2(Vector2((size.x - box_w) * 0.5, size.y * 0.3 - box_h * 0.5), Vector2(box_w, box_h))
	draw_rect(box, ui(Color(0.03, 0.05, 0.09, 0.85 * alpha)))
	draw_rect(box, ui(Color(ACCENT, 0.8 * alpha)), false, maxf(1.0, 1.5 * u))
	var y := box.position.y + pad
	text("gamefont_medium", str(popup.get("title", "")), Vector2(size.x * 0.5, y), "Center", Color(ACCENT, alpha))
	y += title_h
	for line in lines:
		text("gamefont_small", line, Vector2(size.x * 0.5, y), "Center", Color(TEXT, alpha))
		y += lh


# Back from a battle: Victory, Defeat or Draw, and the rest of the notice.
# Where its text goes (bug report 198: its one long line ran across the quest
# tracker): wrapped inside the free middle (_column), never cut short.
# Returns {headline, detail, big (the headline alone is in the small font,
# in a box), headline_lines, detail_lines, centre (x, pixels), rects (each
# line's, pixels), rect (all of it: the box's when it has one), box (a Rect2,
# empty size: none), top (y of the first line)}.
func _notice_layout() -> Dictionary:
	var headline := notice
	var detail := ""
	for outcome in ["Victory", "Defeat", "Draw"]:
		if notice.begins_with(outcome + " "):
			headline = outcome
			detail = notice.substr(outcome.length() + 1).trim_prefix("at ")
	var max_w := NOTICE_MAX_W * u
	var width := _column(max_w).y
	var rects: Array[Rect2] = []
	if detail == "" and art.text_width("gamefont_large", headline, u) > width:
		# A long headline alone: small lines in a box that fits the column.
		var pad_x := 20 * u
		var small_lines := _wrap_line(headline, maxf(width - pad_x * 2.0, 40 * u), "gamefont_small")
		var box_top := size.y * 0.22
		var box_lh: float = art.line_height("gamefont_small", u) + 3 * u
		var widest := 0.0
		for line in small_lines:
			widest = maxf(widest, art.text_width("gamefont_small", line, u))
		var box_w := widest + pad_x * 2.0
		var box_centre := _column(max_w, box_w).x
		var box := Rect2(Vector2(box_centre - box_w * 0.5, box_top - 10 * u), Vector2(box_w, small_lines.size() * box_lh + 20 * u))
		for i in small_lines.size():
			var line_w: float = art.text_width("gamefont_small", small_lines[i], u)
			rects.append(Rect2(Vector2(box_centre - line_w * 0.5, box_top + i * box_lh), Vector2(line_w, box_lh)))
		return {"headline": headline, "detail": detail, "big": false, "headline_lines": small_lines,
				"detail_lines": PackedStringArray(), "centre": box_centre, "rects": rects, "rect": box, "box": box, "top": box_top,
				"lh": box_lh}
	var head_scale := 1.4 if detail != "" else 1.0
	var top := size.y * 0.24
	var head_w: float = art.text_width("gamefont_large", headline, u * head_scale)
	var head_h: float = art.line_height("gamefont_large", u * head_scale)
	var dlines := _wrap_line(detail, width, "gamefont_small") if detail != "" else PackedStringArray()
	var dlh: float = art.line_height("gamefont_small", u) + 3 * u
	var need := head_w
	for line in dlines:
		need = maxf(need, art.text_width("gamefont_small", line, u))
	var centre := _column(max_w, need).x
	rects.append(Rect2(Vector2(centre - head_w * 0.5, top), Vector2(head_w, head_h)))
	var dy := top + 48 * u
	for i in dlines.size():
		var lw: float = art.text_width("gamefont_small", dlines[i], u)
		rects.append(Rect2(Vector2(centre - lw * 0.5, dy + i * dlh), Vector2(lw, dlh)))
	var whole := rects[0]
	for r in rects:
		whole = whole.merge(r)
	return {"headline": headline, "detail": detail, "big": true, "headline_lines": PackedStringArray([headline]),
			"detail_lines": dlines, "centre": centre, "rects": rects, "rect": whole, "box": Rect2(), "top": top,
			"lh": dlh, "dy": dy}


func _paint_notice() -> void:
	var lay := _notice_layout()
	var headline: String = lay["headline"]
	var centre: float = lay["centre"]
	if not bool(lay["big"]):
		var box: Rect2 = lay["box"]
		draw_rect(box, ui(Color(0.03, 0.05, 0.09, 0.72 * notice_alpha)))
		var y: float = lay["top"]
		for line in lay["headline_lines"]:
			text("gamefont_small", line, Vector2(centre, y), "Center", Color(ACCENT, notice_alpha))
			y += float(lay["lh"])
		return
	var detail: String = lay["detail"]
	var color := VICTORY if headline == "Victory" else (DEFEAT if headline == "Defeat" else ACCENT)
	color.a = notice_alpha
	text("gamefont_large", headline, Vector2(centre, float(lay["top"])), "Center", color, 1.4 if detail != "" else 1.0)
	var dy: float = lay["dy"] if detail != "" else 0.0
	for line in lay["detail_lines"]:
		text("gamefont_small", line, Vector2(centre, dy), "Center", Color(TEXT, notice_alpha))
		dy += float(lay["lh"])


func _paint_level_up() -> void:
	var alpha := clampf(float(level_up.get("alpha", 0.0)), 0.0, 1.0)
	var title_txt := str(level_up.get("title", "PROFESSION LEVEL UP"))
	var detail_txt := str(level_up.get("detail", ""))
	var max_w := _level_up_width()
	var lines := _wrap_line(detail_txt, max_w - 28 * u, "gamefont_small")
	var lh: float = art.line_height("gamefont_small", u) + 2 * u
	var box_h := (44 + maxi(1, lines.size()) * 20) * u
	var centre := _column(LEVEL_UP_MAX_W * u, max_w).x
	var box := Rect2(Vector2(centre - max_w * 0.5, maxf(86 * u, top_cover * size.y + RAIL_GAP * u)), Vector2(max_w, box_h))
	frame(box, "border_3_pieces", Color(1.0, 0.95, 0.8, alpha))
	text("gamefont_medium", title_txt, Vector2(box.get_center().x, box.position.y + 10 * u),
			"Center", Color(ACCENT, alpha))
	var ly := box.position.y + 36 * u
	for ln in lines:
		text("gamefont_small", ln, Vector2(box.get_center().x, ly), "Center", Color(TEXT, alpha))
		ly += lh


# Battlefront's status bars and the weapons over them, at the bottom left,
# end about 166 units in (ability_bar's PET_LEFT): the scanner's panels keep
# right of them.
const STATUS_RIGHT := 176.0
const SCANNER_H := 74.0     # the scanner's panel's height (units)
const SCANNER_GAP := 6.0    # between its panels, and from the screen's bottom and what they keep clear of
const SCANNER_MIN_W := 220.0
const COLUMN_GAP := 20.0    # between a line's left and right parts (a spawn's name and its stats)
const SPAWNS_SHOWN := 5  # rows at once; the rest scrolled to (a planet keeps 12 minerals, docs/MATERIALS.md)
const TYPES_COLOR := Color(0.62, 0.8, 0.95)  # a spawn's recipe types, after its name

var _digit_w := 0.0  # the widest digit's width, this frame (_steady_width)


# The scanner (its reading, the concentration's bar, what the keys do) over
# the planet's resources of its mode (docs/HOUSING.md, Part 3), the two
# panels as low at the bottom middle as they fit: the ability bar is put
# away while the scanner is out and the companion's frame is small at the
# left (bug report 149; _scanner_place). Both are as wide as the wider one's
# lines need and no wider, each digit counted as the widest so a changing
# reading doesn't nudge them. Where the screen can't give that, a name is
# cut short with "..", never run into the text beside it.
func _paint_scanner() -> void:
	var mode_str := str(scanner.get("mode_label", scanner.get("mode", "Mineral"))).to_upper()
	var res_name := str(scanner.get("resource_name", ""))
	if res_name == "":
		res_name = "Scanning..."
	elif str(scanner.get("resource_type", "")) != "":
		res_name += " (%s)" % str(scanner.get("resource_type", ""))  # (what recipes take it as)
	var pinned := str(scanner.get("pinned_id", "")) != ""
	if pinned:
		res_name = "PINNED: " + res_name
	var keys: Dictionary = scanner.get("keys", {})
	var tail := "[%s] Pin  [Wheel] Mode  [%s] Off" % [str(keys.get("pin", "R")), str(keys.get("off", "G"))]
	var conc := clampf(float(scanner.get("concentration", 0.0)), 0.0, 1.0)
	var dist := float(scanner.get("peak_distance", 0.0))
	var cd := float(scanner.get("cooldown", 0.0))
	var dist_txt := "Peak %d m" % roundi(dist) if dist >= 0.0 else "No vein"
	var reading := "%d%%  |  %s" % [roundi(conc * 100.0), dist_txt]
	var head := "SCANNER [%s]  " % mode_str
	var base_hint := "[E] Extract  " + tail
	var hint := str(scanner.get("hint", base_hint))
	var pinned_generator := false
	for r in scanner.get("spawns", []):
		if pinned and str((r as Dictionary).get("id", "")) == str(scanner.get("pinned_id", "")):
			pinned_generator = bool((r as Dictionary).get("generator", false))
	var extracting := float(scanner.get("extract_progress", -1.0))
	if extracting >= 0.0:
		hint = "Extracting... hold still  %d%%" % roundi(extracting * 100.0)
	elif pinned_generator:
		hint = "Generators harvest it  " + tail
	elif bool(scanner.get("near_buildings", false)):
		hint = "Too near buildings to extract  " + tail
	elif int(scanner.get("worked_out_m", 0)) > 0:
		hint = "Ground worked out: move %d m  " % int(scanner.get("worked_out_m", 0)) + tail
	elif cd > 0.05:
		hint = base_hint
	# How wide each panel's lines need it (the hint never narrower than the
	# keys' usual line, so extracting doesn't shrink it).
	_digit_w = 0.0
	for d in "0123456789":
		_digit_w = maxf(_digit_w, art.text_width("gamefont_tiny", d, u))
	var pad := 12 * u
	var scan_w := maxf(_steady_width(head) + _steady_width(res_name) + COLUMN_GAP * u + _steady_width(reading),
			maxf(_steady_width(hint), _steady_width(base_hint))) + pad * 2.0
	var rows := _spawn_rows()
	var title := "%s ON THIS PLANET" % str(scanner.get("mode_label", "")).to_upper()
	var name_w := 0.0
	var stats_w := 0.0
	for row: Dictionary in rows:
		name_w = maxf(name_w, _steady_width(_spawn_name_line(row)) + 6 * u)  # (a few pixels' slack: the types drawn after the name)
		stats_w = maxf(stats_w, _steady_width(str(row["stats"])))
	var list_w := 0.0
	var list_h := 0.0
	var scrolls := rows.size() > SPAWNS_SHOWN
	if not rows.is_empty():
		list_w = maxf(name_w + COLUMN_GAP * u + stats_w, _steady_width(title)) + pad * 2.0 + (10 * u if scrolls else 0.0)
		list_h = (mini(rows.size(), SPAWNS_SHOWN) * 17 + 26) * u
	# A newly pinned spawn scrolled into view (the pin key goes down the whole list).
	var pin := str(scanner.get("pinned_id", ""))
	if pin != _spawn_pinned:
		_spawn_pinned = pin
		for i in rows.size():
			if bool(rows[i].get("pinned", false)):
				if i < _spawn_scroll:
					_spawn_scroll = i
				elif i >= _spawn_scroll + SPAWNS_SHOWN:
					_spawn_scroll = i - SPAWNS_SHOWN + 1
	_spawn_scroll = clampi(_spawn_scroll, 0, maxi(0, rows.size() - SPAWNS_SHOWN))
	var w := clampf(maxf(scan_w, list_w), SCANNER_MIN_W * u, maxf(SCANNER_MIN_W * u, size.x - (STATUS_RIGHT + 14) * u))
	var scan_h := SCANNER_H * u
	var stack := _scanner_place(w, scan_h + (list_h + SCANNER_GAP * u if list_h > 0.0 else 0.0))
	scanner_top = stack.position.y
	scanner_rect = stack
	var box := Rect2(stack.position, Vector2(w, scan_h))
	frame(box)
	var reading_w: float = art.text_width("gamefont_tiny", reading, u)
	var name_room: float = w - pad * 2.0 - art.text_width("gamefont_tiny", head, u) - COLUMN_GAP * u - reading_w
	text("gamefont_tiny", head + fit_text("gamefont_tiny", res_name, name_room),
			Vector2(box.position.x + pad, box.position.y + 8 * u), "Left", ACCENT)
	text("gamefont_tiny", reading, Vector2(box.end.x - pad, box.position.y + 8 * u), "Right", TEXT)
	var bar_bg := Rect2(Vector2(box.position.x + pad, box.position.y + 28 * u), Vector2(box.size.x - pad * 2.0, 8 * u))
	draw_rect(bar_bg, ui(BAR_TRACK))
	var bar_col := Color(0.25, 0.92, 0.55) if conc >= 0.6 else (ACCENT if conc >= 0.3 else Color(0.85, 0.45, 0.25))
	draw_rect(Rect2(bar_bg.position, Vector2(bar_bg.size.x * conc, bar_bg.size.y)), bar_col)
	if extracting >= 0.0:
		# Below the hint line and clear of the frame's bottom border.
		var track := Rect2(Vector2(box.position.x + pad, box.position.y + 60 * u), Vector2(box.size.x - pad * 2.0, 4 * u))
		draw_rect(track, ui(BAR_TRACK))
		draw_rect(Rect2(track.position, Vector2(track.size.x * extracting, track.size.y)), ui(ACCENT))
	text("gamefont_tiny", fit_text("gamefont_tiny", hint, box.size.x - pad * 2.0),
			Vector2(box.get_center().x, box.position.y + 42 * u), "Center", DIM)
	_spawn_list_rect = Rect2()
	if list_h > 0.0:
		_spawn_list_rect = Rect2(Vector2(box.position.x, box.end.y + SCANNER_GAP * u), Vector2(w, list_h))
		_paint_spawns(_spawn_list_rect, rows, title, stats_w)


# How wide `value` is in the HUD's small font, each digit as wide as the
# widest (_digit_w, set for the frame): 27% to 31% or Peak 1566 m to 1499 m
# doesn't change it.
func _steady_width(value: String) -> float:
	var w: float = art.text_width("gamefont_tiny", value, u)
	for c in value:
		if c >= "0" and c <= "9":
			w += _digit_w - art.text_width("gamefont_tiny", c, u)
	return w


# Where the scanner's panels go, `w` x `h` pixels: as low at the bottom as
# they can sit, in the middle, right of the status bars, and clear of
# `scanner_covers` (bug report 149). Beside a cover where there's room
# between them (moved off the middle as little as it takes), above it where
# there isn't.
func _scanner_place(w: float, h: float) -> Rect2:
	var bottom := size.y - SCANNER_GAP * u
	var left := STATUS_RIGHT * u
	var right := size.x - 14 * u
	for _pass in scanner_covers.size() + 1:
		left = STATUS_RIGHT * u
		right = size.x - 14 * u
		var blocked := false
		var rise := -INF  # the top of the lowest-reaching cover in the way
		for c: Rect2 in scanner_covers:
			if not c.has_area() or c.position.y >= bottom or c.end.y <= bottom - h:
				continue
			if c.get_center().x < size.x * 0.5:
				left = maxf(left, c.end.x + SCANNER_GAP * u)
			else:
				right = minf(right, c.position.x - SCANNER_GAP * u)
			blocked = true
			rise = maxf(rise, c.position.y)
		if not blocked or right - left >= w:
			break
		# Over the cover reaching least high; the next pass sees what's beside
		# the panels there.
		bottom = rise - SCANNER_GAP * u
	var x := clampf((size.x - w) * 0.5, left, maxf(left, right - w))
	return Rect2(x, bottom - h, w, h)


# The planet's resources of the scanner's mode, best first (all of them;
# SPAWNS_SHOWN at once), as the list shows them: [{label, types, stats, color, pinned}].
func _spawn_rows() -> Array:
	var rows: Array = []
	var spawns: Array = scanner.get("spawns", [])
	for i in spawns.size():
		var r: Dictionary = spawns[i]
		var st: Dictionary = r.get("stats", {})
		var left := int(r.get("seconds_left", -1))
		var when := ""
		if left >= 86400:
			when = "%dd left" % int(left / 86400.0)
		elif left >= 0:
			when = "%dh left" % maxi(1, int(left / 3600.0))
		var label := str(r.get("name", ""))
		var generator := bool(r.get("generator", false))
		if generator:
			label += "  generators only"
		var is_pinned := str(r.get("id", "")) != "" and str(r.get("id", "")) == str(scanner.get("pinned_id", ""))
		if is_pinned:
			label = "> " + label
		# What recipes take it as (docs/MATERIALS.md): "Copper / Non-Ferrous Metal / Metal".
		rows.append({"label": label, "types": str(r.get("type_line", "")), "pinned": is_pinned,
				"stats": "Q%d C%d T%d M%d P%d   %s" % [int(st.get("quality", 0)), int(st.get("conductivity", 0)),
					int(st.get("toughness", 0)), int(st.get("malleability", 0)), int(st.get("purity", 0)), when],
				"color": ACCENT if is_pinned else (DIM if generator else TEXT)})
	return rows


# A spawn row's name and types as one line (its width).
static func _spawn_name_line(row: Dictionary) -> String:
	var types := str(row.get("types", ""))
	return str(row["label"]) + ("  " + types if types != "" else "")


# The resources' list in `list`, under the scanner: each row's name at the
# left (cut short with ".." rather than run into its stats), its class's
# stats and the time it has left at the right. The same see-through panel as
# the scanner's (it had a darker fill under its frame: bug report 149).
func _paint_spawns(list: Rect2, rows: Array, title: String, stats_w: float) -> void:
	frame(list)
	var scrolls := rows.size() > SPAWNS_SHOWN
	text("gamefont_tiny", title + ("  %d" % rows.size() if scrolls else ""),
			Vector2(list.position.x + 12 * u, list.position.y + 6 * u), "Left", ACCENT)
	# More than SPAWNS_SHOWN: a thin scrollbar at the right (dragged, or the
	# wheel over the list, while the cursor is free), the stats left of it.
	var right := list.end.x - (22.0 if scrolls else 12.0) * u
	if scrolls:
		var track := Rect2(list.end.x - 12 * u, list.position.y + 22 * u, 5 * u, SPAWNS_SHOWN * 17 * u - 4 * u)
		draw_rect(track, ui(BAR_TRACK))  # (its trough seen, the thumb in it)
		scrollbar(track, "_spawn_scroll", SPAWNS_SHOWN, rows.size())
	var name_room := right - list.position.x - 12 * u - COLUMN_GAP * u - stats_w
	var y := list.position.y + 22 * u
	for i in range(_spawn_scroll, mini(rows.size(), _spawn_scroll + SPAWNS_SHOWN)):
		var row: Dictionary = rows[i]
		# The name, then what recipes take it as, dimmer (the name kept whole first).
		var nm := fit_text("gamefont_tiny", str(row["label"]), name_room)
		text("gamefont_tiny", nm, Vector2(list.position.x + 12 * u, y), "Left", row["color"])
		var after: float = art.text_width("gamefont_tiny", nm + "  ", u)
		if str(row.get("types", "")) != "" and name_room - after > 24 * u:
			text("gamefont_tiny", fit_text("gamefont_tiny", str(row["types"]), name_room - after),
					Vector2(list.position.x + 12 * u + after, y), "Left", TYPES_COLOR)
		text("gamefont_tiny", str(row["stats"]), Vector2(right, y), "Right", DIM)
		y += 17.0 * u
