# What a hub shows over Battlefront's HUD, in its style: the tooltip bar
# with what you can do where you stand (at a war terminal), the queue while
# you wait for a battle (your side, where, when), and how your last battle
# went when you're back. Draws only; the keys are the game's.
extends "res://ui/bf2_screen.gd"

const QuestLines = preload("res://ui/quest_lines.gd")
const CityBattleHud = preload("res://ui/city_battle_hud.gd")

const TOOLTIP_COLOR := Color8(192, 224, 224)  # Battlefront's tooltip box's
const VICTORY := Color(0.4, 0.65, 1.0)
const DEFEAT := Color(1.0, 0.35, 0.3)
const RAIL_GAP := 6.0      # between the left rail's boxes (and under the loadout box)
const NOTICE_MAX_W := 520.0  # the middle notice's widest (it was 680: it met the left rail)

# Set by the game before each redraw:
var tooltip := ""     # e.g. "Press E to use the War Terminal"; empty: none
var queue := {}       # {side, mode, icon, battlefield, starts_in, in_queue, leave_key}; empty: not queued
var notice := ""      # e.g. "Victory at Endor: 3 kills, 1 deaths, 2 captures"
var notice_alpha := 0.0
var level_up := {}    # {title, detail, alpha}: BF2-style profession level-up banner
# Screen heights covered at the top (a city battle's panel): the level-up
# banner goes under it (bug report 122).
var top_cover := 0.0
var info := {}        # {credits, fp, xp, loadout_name, inv_key}
var switching := {}   # {name, progress}: non-empty while channeling a loadout switch
var tracker := {}     # the tracked quest: {title, step, line, progress, distance, log_key, timer {text, urgent}}; empty: none
var tracker_hidden := false  # the spawn or results screen is up: the tracker isn't drawn over it (bug report 55)
# One-line notices stacked under the minimap, at the right: [{text, color}]
# (the city battle's "Battle for X", spectating; bug reports 71, 72). The
# quest tracker below them makes room.
var status_lines: Array = []
# Where the tracked quest's step is, on screen: {at (pixels), onscreen,
# angle (radians: which way it lies, off screen), distance}; empty: none.
var waypoint := {}
var scanner := {}     # {mode, resource_name, concentration, peak_distance, cooldown, hint}; empty: off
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


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	mouse_filter = Control.MOUSE_FILTER_IGNORE


func _paint() -> void:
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
	if not tracker.is_empty() and not tracker_hidden:
		_paint_tracker()
	if not scanner.is_empty():
		_paint_scanner()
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


func _paint_info() -> void:
	var stats := "%d FP   |   %d Cr   |   Level %d" % [int(info.get("fp", 0)), int(info.get("credits", 0)), int(info.get("level", 1))]
	# Wider when the stats and the PvP flag (icon and clock, ~64) wouldn't fit side by side.
	var need: float = art.text_width("gamefont_tiny", stats, u) + (88 * u if int(info.get("pvp_side", -1)) >= 0 else 24 * u)
	var box := Rect2(Vector2(14, 14) * u, Vector2(maxf(280 * u, need), 56 * u))
	frame(box, "border_3_pieces")
	text("gamefont_tiny", "Loadout: %s   [%s] Gear" % [str(info.get("loadout_name", "Standard Issue")), str(info.get("inv_key", "I"))],
			box.position + Vector2(12, 10) * u, "Left", ACCENT)
	text("gamefont_tiny", stats, box.position + Vector2(12, 30) * u, "Left", TEXT)
	_paint_pvp_flag(box)


# Flagged for PvP: the side's insignia at the stats row's right end, in its
# color, and the flag's countdown (if it has one) beside it.
func _paint_pvp_flag(box: Rect2) -> void:
	var side := int(info.get("pvp_side", -1))
	if side < 0:
		return
	var color := CityBattleHud.side_color(side, side)  # (as its own side sees it)
	var right := box.end.x - 12 * u
	var seconds := int(info.get("pvp_seconds", 0))
	if seconds > 0:
		var clock := "%d:%02d" % [seconds / 60, seconds % 60]
		text("gamefont_tiny", clock, Vector2(right, box.position.y + 30 * u), "Right", color)
		right -= art.text_width("gamefont_tiny", clock, u) + 4 * u
	var icon := 13 * u
	var line_mid: float = box.position.y + 30 * u + art.line_height("gamefont_tiny", u) * 0.5
	art.draw_icon(self, ["all_icon", "imp_icon", "rep_icon", "cis_icon"][side] if side < 4 else "",
			Rect2(Vector2(right - icon, line_mid - icon * 0.5), Vector2(icon, icon)), color)


func _paint_switching() -> void:
	var box := Rect2(Vector2(size.x * 0.5 - 150 * u, size.y * 0.72), Vector2(300, 46) * u)
	frame(box)
	text("gamefont_tiny", "Switching to %s..." % str(switching.get("name", "Loadout")),
			Vector2(box.get_center().x, box.position.y + 8 * u), "Center", ACCENT)
	var bar_bg := Rect2(box.position + Vector2(16, 26) * u, Vector2(268, 10) * u)
	draw_rect(bar_bg, Color(0.1, 0.12, 0.16, 0.9))
	var frac := clampf(float(switching.get("progress", 0.0)), 0.0, 1.0)
	draw_rect(Rect2(bar_bg.position, Vector2(bar_bg.size.x * frac, bar_bg.size.y)), ACCENT)


# Where the notices under the minimap start (the minimap's frame ends near
# 133 units down), and each line's height.
const STATUS_TOP := 138.0
const TRACKER_TOP := 150.0


func _status_line_height() -> float:
	return art.line_height("gamefont_tiny", u) + 2 * u


# The tracker's top: its usual place, or under the notices when they reach it.
func _tracker_top() -> float:
	if status_lines.is_empty():
		return TRACKER_TOP * u
	return maxf(TRACKER_TOP * u, STATUS_TOP * u + status_lines.size() * _status_line_height() + 6 * u)


# Small lines right-aligned under the minimap, in the tracker's right margin.
func _paint_status_lines() -> void:
	var y := STATUS_TOP * u
	for line: Dictionary in status_lines:
		text("gamefont_tiny", str(line.get("text", "")), Vector2(size.x - 14 * u, y), "Right",
				line.get("color", ACCENT), 0.9)
		y += _status_line_height()


# The tracked quest, at the right: its title, the step it's on and how far.
func _paint_tracker() -> void:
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


# The left rail (comm window, then the notices) starts under the loadout box
# at the gap the notices keep between themselves.
func _rail_top() -> float:
	return (14 + 56 + RAIL_GAP) * u


# The left rail's width: 340 at most, and never into what's in the middle
# (the queue, a notice, a level-up banner), RAIL_GAP short of it.
func _rail_width() -> float:
	var middle := size.x
	if not queue.is_empty():
		middle = minf(middle, size.x * 0.5 - 170 * u)
	if notice != "" and notice_alpha > 0:
		middle = minf(middle, (size.x - _notice_width()) * 0.5 - 20 * u)  # (its box's padding)
	if not level_up.is_empty() and float(level_up.get("alpha", 0.0)) > 0.0:
		middle = minf(middle, (size.x - _level_up_width()) * 0.5)
	return clampf(middle - RAIL_GAP * 2 * u - 14 * u, 160 * u, 340 * u)


# How wide the middle's notice and level-up banner are drawn.
func _notice_width() -> float:
	return minf(size.x - 80 * u, NOTICE_MAX_W * u)


func _level_up_width() -> float:
	return minf(size.x - 100 * u, 460 * u)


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
		var lines := _wrap_line(str(f.get("text", "")), rail_w - 24 * u)
		# As wide as its longest line (a short notice gets a short box), at
		# most the comm window's width.
		var widest := 0.0
		for line in lines:
			widest = maxf(widest, art.text_width("gamefont_tiny", line, u))
		var box := Rect2(Vector2(14 * u, y), Vector2(minf(rail_w, widest + 26 * u), 16 * u + lines.size() * lh))
		frame(box, "border_3_pieces", Color(1, 1, 1, alpha))
		var ty := y + 8 * u
		for line in lines:
			text("gamefont_tiny", line, Vector2(box.position.x + 12 * u, ty), "Left", Color(TEXT, alpha))
			ty += lh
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
	var t: Texture2D = art.texture("tooltipsborder")
	if t != null:
		# The bar is a strip across the middle of its texture.
		var strip := Rect2(Vector2(20, 106) * t.get_size() / Vector2(512, 256), Vector2(472, 42) * t.get_size() / Vector2(512, 256))
		draw_texture_rect_region(t, bar, strip, Color(TOOLTIP_COLOR, 0.95))
	else:
		draw_rect(bar, Color(0.1, 0.1, 0.1, 0.8))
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
	draw_rect(box, Color(0.03, 0.05, 0.09, 0.85 * alpha))
	draw_rect(box, Color(ACCENT, 0.8 * alpha), false, maxf(1.0, 1.5 * u))
	var y := box.position.y + pad
	text("gamefont_medium", str(popup.get("title", "")), Vector2(size.x * 0.5, y), "Center", Color(ACCENT, alpha))
	y += title_h
	for line in lines:
		text("gamefont_small", line, Vector2(size.x * 0.5, y), "Center", Color(TEXT, alpha))
		y += lh


# Back from a battle: Victory, Defeat or Draw, and the rest of the notice.
func _paint_notice() -> void:
	var headline := notice
	var detail := ""
	for outcome in ["Victory", "Defeat", "Draw"]:
		if notice.begins_with(outcome + " "):
			headline = outcome
			detail = notice.substr(outcome.length() + 1).trim_prefix("at ")
	var max_w := _notice_width()
	if detail == "" and art.text_width("gamefont_large", headline, u) > max_w:
		var lines := _wrap_line(headline, max_w, "gamefont_small")
		var top_w := size.y * 0.22
		var lh: float = art.line_height("gamefont_small", u) + 3 * u
		var pad_x := 20 * u
		var box_w := minf(max_w + pad_x * 2.0, size.x - 40 * u)
		var box := Rect2(Vector2((size.x - box_w) * 0.5, top_w - 10 * u),
				Vector2(box_w, lines.size() * lh + 20 * u))
		draw_rect(box, Color(0.03, 0.05, 0.09, 0.72 * notice_alpha))
		for line in lines:
			text("gamefont_small", line, Vector2(size.x * 0.5, top_w), "Center", Color(ACCENT, notice_alpha))
			top_w += lh
		return
	var color := VICTORY if headline == "Victory" else (DEFEAT if headline == "Defeat" else ACCENT)
	color.a = notice_alpha
	var top := size.y * 0.24
	text("gamefont_large", headline, Vector2(size.x * 0.5, top), "Center", color, 1.4 if detail != "" else 1.0)
	if detail != "":
		var dy := top + 48 * u
		var dlh: float = art.line_height("gamefont_small", u) + 3 * u
		for line in _wrap_line(detail, max_w, "gamefont_small"):
			text("gamefont_small", line, Vector2(size.x * 0.5, dy), "Center", Color(TEXT, notice_alpha))
			dy += dlh


func _paint_level_up() -> void:
	var alpha := clampf(float(level_up.get("alpha", 0.0)), 0.0, 1.0)
	var title_txt := str(level_up.get("title", "PROFESSION LEVEL UP"))
	var detail_txt := str(level_up.get("detail", ""))
	var max_w := _level_up_width()
	var lines := _wrap_line(detail_txt, max_w - 28 * u, "gamefont_small")
	var lh: float = art.line_height("gamefont_small", u) + 2 * u
	var box_h := (44 + maxi(1, lines.size()) * 20) * u
	var box := Rect2(Vector2((size.x - max_w) * 0.5, maxf(86 * u, top_cover * size.y + RAIL_GAP * u)), Vector2(max_w, box_h))
	frame(box, "border_3_pieces", Color(1.0, 0.95, 0.8, alpha))
	text("gamefont_medium", title_txt, Vector2(box.get_center().x, box.position.y + 10 * u),
			"Center", Color(ACCENT, alpha))
	var ly := box.position.y + 36 * u
	for ln in lines:
		text("gamefont_small", ln, Vector2(box.get_center().x, ly), "Center", Color(TEXT, alpha))
		ly += lh


# The planet's spawn list sits at the bottom, the scanner just above it.
# The scanner is as wide as its longest line needs (sized against every
# spawn of its mode too, so it doesn't jump as the reading changes).
func _paint_scanner() -> void:
	var mode_str := str(scanner.get("mode_label", scanner.get("mode", "Mineral"))).to_upper()
	var res_name := str(scanner.get("resource_name", ""))
	if res_name == "":
		res_name = "Scanning..."
	var pinned := str(scanner.get("pinned_id", "")) != ""
	if pinned:
		res_name = "PINNED: " + res_name
	var keys: Dictionary = scanner.get("keys", {})
	var tail := "[%s] Pin  [Wheel] Mode  [%s] Off" % [str(keys.get("pin", "R")), str(keys.get("off", "G"))]
	var longest: float = art.text_width("gamefont_tiny", res_name, u)
	for r in scanner.get("spawns", []):
		longest = maxf(longest, art.text_width("gamefont_tiny", "PINNED: " + str((r as Dictionary).get("name", "")), u))
	var head_w: float = art.text_width("gamefont_tiny", "SCANNER [%s]  " % mode_str, u) + longest \
			+ art.text_width("gamefont_tiny", "100%  |  Peak 99999 m", u) + 24 * u
	var hint_w := 0.0
	for h in [str(scanner.get("hint", "")), "Too near buildings to extract  " + tail,
			"Ground worked out: move 999 m  " + tail, "Generators harvest it  " + tail]:
		hint_w = maxf(hint_w, art.text_width("gamefont_tiny", h, u))
	var box_w := minf(maxf(380 * u, maxf(head_w, hint_w) + 24 * u), size.x - 40 * u)
	var bottom := size.y - 104 * u
	var list_h := _paint_spawns(bottom)
	if list_h > 0.0:
		bottom -= list_h + 6 * u
	var box := Rect2(Vector2((size.x - box_w) * 0.5, bottom - 74 * u), Vector2(box_w, 74 * u))
	frame(box)
	var conc := clampf(float(scanner.get("concentration", 0.0)), 0.0, 1.0)
	var dist := float(scanner.get("peak_distance", 0.0))
	var cd := float(scanner.get("cooldown", 0.0))
	text("gamefont_tiny", "SCANNER [%s]  %s" % [mode_str, res_name], Vector2(box.position.x + 12 * u, box.position.y + 8 * u), "Left", ACCENT)
	var dist_txt := "Peak %d m" % roundi(dist) if dist >= 0.0 else "No vein"
	text("gamefont_tiny", "%d%%  |  %s" % [roundi(conc * 100.0), dist_txt], Vector2(box.end.x - 12 * u, box.position.y + 8 * u), "Right", TEXT)
	var bar_bg := Rect2(Vector2(box.position.x + 12 * u, box.position.y + 28 * u), Vector2(box.size.x - 24 * u, 8 * u))
	draw_rect(bar_bg, Color(0.12, 0.16, 0.2, 0.85))
	var bar_col := Color(0.25, 0.92, 0.55) if conc >= 0.6 else (ACCENT if conc >= 0.3 else Color(0.85, 0.45, 0.25))
	draw_rect(Rect2(bar_bg.position, Vector2(bar_bg.size.x * conc, bar_bg.size.y)), bar_col)
	var hint := str(scanner.get("hint", "[E] Extract  " + tail))
	var pinned_generator := false
	for r in scanner.get("spawns", []):
		if pinned and str((r as Dictionary).get("id", "")) == str(scanner.get("pinned_id", "")):
			pinned_generator = bool((r as Dictionary).get("generator", false))
	var extracting := float(scanner.get("extract_progress", -1.0))
	if extracting >= 0.0:
		hint = "Extracting... hold still  %d%%" % roundi(extracting * 100.0)
		# Below the hint line and clear of the frame's bottom border.
		var track := Rect2(Vector2(box.position.x + 12 * u, box.position.y + 60 * u), Vector2(box.size.x - 24 * u, 4 * u))
		draw_rect(track, Color(0.12, 0.16, 0.2, 0.85))
		draw_rect(Rect2(track.position, Vector2(track.size.x * extracting, track.size.y)), ACCENT)
	elif pinned_generator:
		hint = "Generators harvest it  " + tail
	elif bool(scanner.get("near_buildings", false)):
		hint = "Too near buildings to extract  " + tail
	elif int(scanner.get("worked_out_m", 0)) > 0:
		hint = "Ground worked out: move %d m  " % int(scanner.get("worked_out_m", 0)) + tail
	elif cd > 0.05:
		hint = "[E] Extract  " + tail
	text("gamefont_tiny", hint, Vector2(box.get_center().x, box.position.y + 42 * u), "Center", DIM)


# Below the scanner, its bottom at `bottom`: the planet's resources of its
# mode (docs/HOUSING.md, Part 3), best first, each with its class, stats and
# the time it has left. As wide as its longest row needs. Returns its height
# (0 when there is nothing to list).
func _paint_spawns(bottom: float) -> float:
	var spawns: Array = scanner.get("spawns", [])
	if spawns.is_empty():
		return 0.0
	var shown := mini(spawns.size(), 5)
	var row_w := 0.0
	for i in shown:
		var r: Dictionary = spawns[i]
		var label := "> " + str(r.get("name", "")) + ("  generators only" if bool(r.get("generator", false)) else "")
		row_w = maxf(row_w, art.text_width("gamefont_tiny", label, u))
	row_w += art.text_width("gamefont_tiny", "Q1000 C1000 T1000 M1000 P1000   99d left", u) + 20 * u
	var list_w := minf(maxf(520 * u, row_w + 24 * u), size.x - 40 * u)
	var list_h := (shown * 17 + 26) * u
	var list := Rect2(Vector2((size.x - list_w) * 0.5, bottom - list_h), Vector2(list_w, list_h))
	draw_rect(list, Color(0.03, 0.05, 0.07, 0.72))
	frame(list)
	text("gamefont_tiny", "%s ON THIS PLANET" % str(scanner.get("mode_label", "")).to_upper(),
			Vector2(list.position.x + 12 * u, list.position.y + 6 * u), "Left", ACCENT)
	var y := list.position.y + 22 * u
	for i in shown:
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
		text("gamefont_tiny", label, Vector2(list.position.x + 12 * u, y), "Left",
				ACCENT if is_pinned else (DIM if generator else TEXT))
		text("gamefont_tiny", "Q%d C%d T%d M%d P%d   %s" % [int(st.get("quality", 0)), int(st.get("conductivity", 0)),
				int(st.get("toughness", 0)), int(st.get("malleability", 0)), int(st.get("purity", 0)), when],
				Vector2(list.end.x - 12 * u, y), "Right", DIM)
		y += 17.0 * u
	return list_h
