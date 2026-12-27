# City battles and PvP flags on the HUD (docs/CITY_BATTLES.md), in Battlefront
# II's style. Draws only, and takes no clicks: the game keeps the mouse.
#
#   - In or near a battle's area: at the top, the town and the phase (its
#     countdown), the four sides' reinforcements and fighters (yours marked,
#     a side out struck through), and a square per post in its owner's color.
#   - Standing in a post: Battlefront's capture display at the right of the
#     screen (ui/capture_display.gd, bug report 42), as in queued battles.
#   - A big town's capital ships (Part 6; bug report 79): under each side's
#     reinforcements, its ship's shield and hull bars and its systems
#     standing (or LOST), Battlefront's space banner in a strip; the panel
#     shows out to the ships and past them, where their pilots fly.
#   - Your side out (bug report 43): a line, spectating.
#   - Farther off on the planet: one line, "Battle for Theed", and the four
#     sides' scores in their colors while it's on, or "begins in 0:42"
#     while it forms (bug report 207).
#     (Both lines are status_lines(), centred under the minimap by
#     ui/hub_hud.gd: bug reports 71, 72 and 207.)
#   - Asked to pick a side: the four, with their keys (1-4) and the seconds
#     left; handle_input takes those keys while it's up.
#   - Waiting to deploy (just joined, or dead): battle_ui.gd's spawn screen,
#     queued battles' own (bug report 48), with your side's held posts, its
#     staging point and its capital ship's hangar (Part 6) to pick from.
#   - Flagged: drawn in the loadout box (ui/hub_hud.gd), not here.
extends "res://ui/bf2_screen.gd"

const CaptureDisplay = preload("res://ui/capture_display.gd")
const SIDES := ["Rebellion", "Empire", "Republic", "Separatists"]
# Each side's color in the open world's battles, wherever a side is shown
# (this panel, the posts' squares and holograms, the minimap and the world
# map, flagged players' holograms, the flag in the loadout box): the
# Rebellion green, the Empire red, the Republic yellow, the Separatists
# purple; and the Empire blue to its own (side_color's `own_side`).
const SIDE_COLORS := [Color(0.35, 0.85, 0.35), Color(1.0, 0.3, 0.25), Color(1.0, 0.85, 0.25), Color(0.72, 0.45, 1.0)]
const EMPIRE_TO_ITS_OWN := Color(0.35, 0.6, 1.0)
const NEUTRAL := Color(0.75, 0.75, 0.75)
const NEAR_FACTOR := 1.6   # within this many area radii, the full panel
const SHIP_REACH := 500.0  # m past a capital ship's hull the panel still shows (city_reach_past_ships)
const SHIELD_COLOR := Color(0.35, 0.65, 1.0)  # Battlefront's shield blue (the HUD's own shield bar)
const SHIP_ROW := 30.0     # units the ships' row adds to the panel
const PANEL_W := 420.0
const SERVICE_PICK := 30   # net::ServiceRequest::battle_side
# Each side's capital ship (docs/CITY_BATTLES.md, Part 6).
const SHIPS := ["Mon Calamari cruiser", "Star Destroyer", "Acclamator", "Providence"]

var covered := false  # a screen's up: nothing but the pick shown

var _battle: Dictionary = {}
var _status: Dictionary = {}
var _own := Vector3.ZERO
var _dead := false
var _capture := {}    # the capture display's state (CaptureDisplay.state), {} for none


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	focus_mode = Control.FOCUS_NONE


static func side_name(side: int) -> String:
	return SIDES[side] if side >= 0 and side < SIDES.size() else "None"


# `own_side`: the side the one looking is flagged for (-1: none).
static func side_color(side: int, own_side := -1) -> Color:
	if side == 1 and own_side == 1:
		return EMPIRE_TO_ITS_OWN
	return SIDE_COLORS[side] if side >= 0 and side < SIDE_COLORS.size() else NEUTRAL


# The holograms' name for a side (TeamTags: the insignia's), "neutral" for none.
static func insignia(side: int) -> String:
	return ["alliance", "empire", "republic", "cis"][side] if side >= 0 and side < 4 else "neutral"


# A side's color to this player.
func _color(side: int) -> Color:
	return side_color(side, int(_status.get("pvp_side", -1)))


func update(client: Object, own_position: Vector3) -> void:
	if client == null or not client.has_method("get_city_battle") or not client.get_match().is_empty():
		_battle = {}
		_status = {}
		visible = false
		return
	_battle = client.get_city_battle()
	_status = client.get_player_status()
	_own = own_position
	_dead = client.is_spawned() and str(client.get_presented().get("life", "")) != "alive"
	visible = not _battle.is_empty()
	_capture = {}
	# (Riders don't capture, in any seat, bug report 195: the server counts only
	# soldiers on foot, so the display stays away while you ride.)
	var riding: bool = client.is_spawned() and int(client.get_presented().get("vehicle", -1)) >= 0
	if visible and not _dead and not riding and str(_battle.get("phase", "")) == "live":
		_capture = _capture_state(client)
	if visible:
		queue_redraw()


# Battlefront's capture display for the post you stand in (bug report 42):
# the state ui/capture_display.gd draws, in the sides' colors.
func _capture_state(client: Object) -> Dictionary:
	for p: Dictionary in _battle.get("posts", []):
		var at: Vector3 = p["position"]
		if Vector2(_own.x - at.x, _own.z - at.z).length() > float(p.get("radius", 8.0)):
			continue
		var own_side := int(_status.get("pvp_side", -1))
		var holder := int(p.get("holder", -1))
		var other := -1
		if bool(p.get("contested", false)):
			other = own_side if holder != own_side else _other_side_in(client, p, own_side)
		var color_of := func(side: int) -> Color:
			return CaptureDisplay.NEUTRAL if side < 0 else _color(side)
		return CaptureDisplay.state(int(p.get("owner", -1)), holder, float(p.get("charge", 0.0)),
				bool(p.get("contested", false)), own_side, other, color_of, Time.get_ticks_msec() / 1000.0)
	return {}


# A side other than `own_side` with someone alive in post `p` (who contests
# it), seen from here; -1 if none is.
func _other_side_in(client: Object, p: Dictionary, own_side: int) -> int:
	if not client.has_method("get_remotes"):
		return -1
	var at: Vector3 = p["position"]
	var radius := float(p.get("radius", 8.0))
	for r: Dictionary in client.get_remotes():
		var side := int(r.get("pvp_side", -1))
		# (A rider in it doesn't contest it, bug report 195.)
		if side < 0 or side == own_side or not bool(r.get("alive", true)) or int(r.get("vehicle", -1)) >= 0:
			continue
		var there: Vector3 = r["position"]
		if Vector2(there.x - at.x, there.z - at.z).length() <= radius:
			return side
	return -1


# Your side out of a live battle (bug report 43): you only watch it.
# Whether you watch as a spectator (your side out): no vehicle for you (bug
# report 47's prompt, as the server refuses it).
func is_spectating() -> bool:
	return _spectating()


func _spectating() -> bool:
	return str(_battle.get("phase", "")) == "live" and (_side_out() or bool(_status.get("spectating", false)))


# Whether your side is out of the battle (no reinforcements left).
func _side_out() -> bool:
	var side := int(_status.get("pvp_side", -1))
	var tickets: Array = _battle.get("tickets", [])
	return side >= 0 and side < tickets.size() and float(tickets[side]) <= 0.0



func picking() -> bool:
	return float(_status.get("pick_in", -1.0)) >= 0.0 and not _battle.is_empty()


# A side's key while the pick is up (1-4, the number row or the keypad):
# that side picked. True if it took the key.
func handle_input(event: InputEvent, client: Object) -> bool:
	if client == null or not (event is InputEventKey) or not event.pressed or event.is_echo():
		return false
	if not picking():
		return false
	var key := (event as InputEventKey).physical_keycode
	var side := -1
	for i in 4:
		if key == KEY_1 + i or key == KEY_KP_1 + i:
			side = i
	if side < 0:
		return false
	var tickets: Array = _battle.get("tickets", [])
	if side < tickets.size() and float(tickets[side]) <= 0.0:
		return true  # (out: taken, nothing sent)
	client.service(SERVICE_PICK, "", side, 0)
	return true


func _near() -> bool:
	if _battle.is_empty():
		return false
	var c: Vector3 = _battle["center"]
	var from_middle := Vector2(_own.x - c.x, _own.z - c.z).length()
	if from_middle <= float(_battle["area_radius"]) * NEAR_FACTOR:
		return true
	# Up by the capital ships, where the battle's pilots fly (bug report 79:
	# the ships hang past the area, and their state is wanted there most).
	for ship: Dictionary in _battle.get("ships", []):
		var at: Vector3 = ship["at"]
		var half := ((ship["box_max"] as Vector3) - (ship["box_min"] as Vector3)) * 0.5
		if Vector2(_own.x - at.x, _own.z - at.z).length() <= Vector2(half.x, half.z).length() * 2.0 + SHIP_REACH:
			return true
	return false


# Where the panel ends, in screen heights from the top (0: none drawn), for
# what would sit under it: Battlefront's target readout (battle_ui.gd).
func panel_bottom() -> float:
	if not visible or covered or _battle.is_empty() or not _near():
		return 0.0
	var rows := 78.0 + (SHIP_ROW if not (_battle.get("ships", []) as Array).is_empty() else 0.0)
	return (4.0 + rows + 4.0) * Bf2Art.ui_factor_at(size.y) / Bf2Art.FONT_REFERENCE  # (at the UI Scale)


func _paint() -> void:
	if picking():
		_paint_pick()
	if covered:
		return
	CaptureDisplay.paint(self, art, size, _capture)
	if not _battle.is_empty():
		if _near():
			_paint_panel()
	# (Your flag and its countdown: the loadout box's, ui/hub_hud.gd.)


# The one-line notices the HUD stacks under the minimap (bug reports 71, 72:
# they stood at the top middle, over the target's health bar): [{text, color,
# after ([[text, color]]: what follows the text, optional)}].
# "Battle for X" (forming or on: its countdown or its scores after it) when
# you're far from it; while you're out of
# the battle you're near, that you're spectating. Drawn by ui/hub_hud.gd.
func status_lines() -> Array:
	var out: Array = []
	if covered or _battle.is_empty():
		return out
	if _near():
		if _spectating():
			var c: Vector3 = _battle["center"]
			var in_area := Vector2(_own.x - c.x, _own.z - c.z).length() <= float(_battle["area_radius"])
			# (Its side still in it: no reinforcement was left for you, bug report 94.)
			var text := ("SPECTATING: %s is out of the battle" if in_area
					else "%s is out of the battle: you can't rejoin it") if _side_out() \
					else "SPECTATING: %s had no reinforcements left for you"
			out.append({"text": text % side_name(int(_status.get("pvp_side", -1))), "color": Color(1.0, 0.45, 0.35)})
	elif str(_battle.get("phase", "")) != "ended":
		# Followed (bug report 207) while it's on by the four sides' scores
		# (their reinforcements, as the panel's), each in its side's color,
		# and while it forms (it was "Battle for X soon") by the server's
		# countdown to its start, worded as the panel's.
		var live := str(_battle["phase"]) == "live"
		out.append({"text": "Battle for %s" % _battle["town"], "color": ACCENT,
				"after": score_parts() if live else [["begins in " + _clock(float(_battle.get("time_left", 0.0))), TEXT]]})
	return out


# The four sides' scores (their reinforcements left, rounded up as the panel
# shows them), each in its side's color; a side out of the battle "OUT",
# dimmed: [[text, color]] (bug report 207).
func score_parts() -> Array:
	var parts: Array = []
	var tickets: Array = _battle.get("tickets", [])
	for i in SIDES.size():
		var t := float(tickets[i]) if i < tickets.size() else 0.0
		parts.append(["OUT", DIM] if t <= 0.0 else [str(ceili(t)), _color(i)])
	return parts


func _clock(seconds: float) -> String:
	var s := maxi(0, ceili(seconds))
	return "%d:%02d" % [s / 60, s % 60]


func _paint_panel() -> void:
	var own_side := int(_status.get("pvp_side", -1))
	var ships := {}  # side -> its capital ship
	for ship: Dictionary in _battle.get("ships", []):
		ships[int(ship.get("side", -1))] = ship
	var box := Rect2((size.x - PANEL_W * u) * 0.5, 4 * u, PANEL_W * u, (78.0 + (SHIP_ROW if not ships.is_empty() else 0.0)) * u)
	frame(box)  # the loadout box's and the quest log's translucent grey (bug report 89), not "border_popup"'s black
	var phase := str(_battle.get("phase", ""))
	var title := "BATTLE FOR %s" % str(_battle["town"]).to_upper()
	var sub := ""
	match phase:
		"forming": sub = "begins in %s" % _clock(float(_battle["time_left"]))
		"live": sub = _clock(float(_battle.get("elapsed", 0.0)))
		"ended":
			var w := int(_battle.get("winner", -1))
			sub = "%s wins" % side_name(w) if w >= 0 else "the fighting died down"
	text("gamefont_small", title, Vector2(box.position.x + 10 * u, box.position.y + 5 * u), "Left", ACCENT)
	text("gamefont_tiny", sub, Vector2(box.end.x - 10 * u, box.position.y + 7 * u), "Right", TEXT, 0.9)
	# The four sides.
	var tickets: Array = _battle.get("tickets", [])
	var fighters: Array = _battle.get("fighters", [])
	var col_w := (box.size.x - 20 * u) / 4.0
	for i in 4:
		var x := box.position.x + 10 * u + i * col_w
		var y := box.position.y + 24 * u
		var none := i < tickets.size() and float(tickets[i]) <= 0.0
		var out := none and phase == "live"
		var absent := none and phase == "forming"  # (not in it: a player city's, Part 7)
		var color: Color = _color(i) if not (out or absent) else DIM
		var label := side_name(i) + (" *" if i == own_side else "")
		text("gamefont_tiny", label, Vector2(x, y), "Left", color, 0.85)
		var t := int(ceil(float(tickets[i]))) if i < tickets.size() else 0
		text("gamefont_small", "OUT" if out else "-" if absent else str(t), Vector2(x, y + 12 * u), "Left", color)
		if i < fighters.size():
			text("gamefont_tiny", "%d" % int(fighters[i]), Vector2(x + col_w - 12 * u, y + 15 * u), "Right", DIM, 0.75)
		if i == own_side:
			draw_rect(Rect2(x - 3 * u, y - 1 * u, col_w - 6 * u, 32 * u + (SHIP_ROW * u if ships.has(i) else 0.0)),
					Color(color, 0.12))
		if ships.has(i):
			_paint_ship(ships[i], Rect2(x, y + 32 * u, col_w - 12 * u, SHIP_ROW * u - 4 * u), color)
	# The posts: a square each in its owner's color (a capture under way: its charge).
	var posts: Array = _battle.get("posts", [])
	var sq := 10.0 * u
	var gap := 4.0 * u
	var row_w := posts.size() * (sq + gap) - gap
	var px := box.position.x + (box.size.x - row_w) * 0.5
	var py := box.end.y - sq - 5 * u
	for i in posts.size():
		var p: Dictionary = posts[i]
		var r := Rect2(px + i * (sq + gap), py, sq, sq)
		var owner := int(p.get("owner", -1))
		draw_rect(r, ui(Color(0, 0, 0, 0.6)))
		if owner >= 0:
			draw_rect(r.grow(-1 * u), _color(owner))
		elif int(p.get("holder", -1)) >= 0:
			var ch := clampf(float(p.get("charge", 0.0)), 0.0, 1.0)
			draw_rect(Rect2(r.position.x + 1 * u, r.end.y - 1 * u - (sq - 2 * u) * ch, sq - 2 * u, (sq - 2 * u) * ch),
					_color(int(p["holder"])))
		if bool(p.get("contested", false)):
			draw_rect(r, ui(Color(1, 1, 1, 0.9)), false, 1.5)


# A side's capital ship under its column (bug report 79): its shield (blue)
# and hull (its side's color) as Battlefront's bars, and its systems standing
# of all; LOST once they're all gone. `r`: where, `color`: its side's.
func _paint_ship(ship: Dictionary, r: Rect2, color: Color) -> void:
	var side := int(ship.get("side", -1))
	var ship_name: String = SHIPS[side] if side >= 0 and side < SHIPS.size() else "Capital ship"
	if bool(ship.get("lost", false)):
		text("gamefont_tiny", fit_text("gamefont_tiny", ship_name, r.size.x, 0.7), r.position, "Left", DIM, 0.7)
		text("gamefont_tiny", "SHIP LOST", r.position + Vector2(0, 11 * u), "Left", Color(1.0, 0.45, 0.35), 0.85)
		return
	var shield := float(ship.get("shield", -1.0))
	var hull := float(ship.get("hull", -1.0))
	var label_w := 27.0 * u
	var bar_h := 4.0 * u
	var rows := [["SHIELD", shield, SHIELD_COLOR], ["HULL", hull, color]]
	for k in rows.size():
		var value := float(rows[k][1])
		var y := r.position.y + 1 * u + k * 8 * u
		text("gamefont_tiny", str(rows[k][0]), Vector2(r.position.x, y - 2 * u), "Left", DIM, 0.6)
		var bar := Rect2(r.position.x + label_w, y, r.size.x - label_w, bar_h)
		draw_rect(bar.grow(1 * u), ui(BAR_TRACK))
		if value > 0.0:
			draw_rect(Rect2(bar.position, Vector2(bar.size.x * clampf(value, 0.0, 1.0), bar.size.y)), rows[k][2])
		elif k == 0 and value == 0.0:
			text("gamefont_tiny", "DOWN", Vector2(bar.end.x, y - 2 * u), "Right", Color(1.0, 0.45, 0.35), 0.6)
	var up := int(ship.get("systems_up", 0))
	var total := int(ship.get("systems_total", 0))
	if total > 0:
		text("gamefont_tiny", "SYSTEMS %d/%d" % [up, total], Vector2(r.position.x, r.position.y + 16 * u), "Left",
				TEXT if up == total else ACCENT, 0.6)


func _paint_pick() -> void:
	var box := Rect2((size.x - 460 * u) * 0.5, size.y * 0.36, 460 * u, 78 * u)
	frame(box, "border_3_pieces")  # the loadout box's translucent grey, not "border_popup"'s black (bug report 253)
	text("gamefont_small", "THE BATTLE FOR %s: PICK A SIDE" % str(_battle.get("town", "")).to_upper(),
			Vector2(box.position.x + 12 * u, box.position.y + 7 * u), "Left", ACCENT)
	text("gamefont_small", "%d" % ceili(float(_status.get("pick_in", 0.0))),
			Vector2(box.end.x - 12 * u, box.position.y + 7 * u), "Right", Color(1.0, 0.45, 0.35))
	var tickets: Array = _battle.get("tickets", [])
	var col_w := (box.size.x - 24 * u) / 4.0
	for i in 4:
		var out := i < tickets.size() and float(tickets[i]) <= 0.0 and str(_battle.get("phase", "")) == "live"
		var x := box.position.x + 12 * u + i * col_w
		var r := Rect2(x, box.position.y + 30 * u, col_w - 8 * u, 36 * u)
		draw_rect(r, Color(_color(i), 0.16 if not out else 0.05))
		frame(r, "border_popup", _color(i) if not out else DIM, 6.0)
		text("gamefont_small", "[%d]" % (i + 1), Vector2(r.position.x + 6 * u, r.position.y + 3 * u), "Left",
				ACCENT if not out else DIM, 0.9)
		text("gamefont_tiny", side_name(i), Vector2(r.position.x + 6 * u, r.position.y + 19 * u), "Left",
				_color(i) if not out else DIM, 0.9)
	text("gamefont_tiny", "No pick: the side with the fewest players.",
			Vector2(size.x * 0.5, box.end.y + 4 * u), "Center", DIM, 0.8)

