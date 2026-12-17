# City battles and PvP flags on the HUD (docs/CITY_BATTLES.md), in Battlefront
# II's style. Draws only, and takes no clicks: the game keeps the mouse.
#
#   - In or near a battle's area: at the top, the town and the phase (its
#     countdown), the four sides' reinforcements and fighters (yours marked,
#     a side out struck through), and a square per post in its owner's color.
#   - Standing in a post: Battlefront's capture display at the right of the
#     screen (ui/capture_display.gd, bug report 42), as in queued battles.
#   - Your side out (bug report 43): a line under the panel, spectating.
#   - Farther off on the planet: one line, "Battle for Theed".
#   - Asked to pick a side: the four, with their keys (1-4) and the seconds
#     left; handle_input takes those keys while it's up.
#   - Dead, your side's capital ship over the town (Part 6): where you'll
#     come back, and H to choose between its hangar and the nearest post.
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
const PANEL_W := 420.0
const SERVICE_PICK := 30   # net::ServiceRequest::battle_side
const HANGAR_SPAWN := 254  # request_spawn's post for your side's hangar (city_ships.h)
const NEAREST_POST := 255  # ...and for the post nearest where you fell
# Each side's capital ship (docs/CITY_BATTLES.md, Part 6).
const SHIPS := ["Mon Calamari cruiser", "Star Destroyer", "Acclamator", "Providence"]

var covered := false  # a screen's up: nothing but the pick shown

var _battle: Dictionary = {}
var _status: Dictionary = {}
var _own := Vector3.ZERO
var _dead := false
var _hangar := false  # your choice: back in your side's hangar (kept from life to life in a battle)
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
	_dead = client.is_spawned() and str(client.get_presented().get("life", "")) == "dead"
	if (_battle.is_empty() or _own_ship().is_empty()) and _hangar:
		_hangar = false
		client.request_spawn(0, NEAREST_POST)  # (the choice goes with the battle, or the ship)
	visible = not _battle.is_empty()
	_capture = {}
	if visible and not _dead and str(_battle.get("phase", "")) == "live":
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
		if side < 0 or side == own_side or not bool(r.get("alive", true)):
			continue
		var there: Vector3 = r["position"]
		if Vector2(there.x - at.x, there.z - at.z).length() <= radius:
			return side
	return -1


# Your side out of a live battle (bug report 43): you only watch it.
func _spectating() -> bool:
	var side := int(_status.get("pvp_side", -1))
	var tickets: Array = _battle.get("tickets", [])
	return str(_battle.get("phase", "")) == "live" and side >= 0 and side < tickets.size() \
			and float(tickets[side]) <= 0.0


# Your side's ship over this battle, if it has one (and it isn't lost: its
# hangar's gone with it).
func _own_ship() -> Dictionary:
	var side := int(_status.get("pvp_side", -1))
	for ship: Dictionary in _battle.get("ships", []):
		if int(ship.get("side", -1)) == side and not bool(ship.get("lost", false)):
			return ship
	return {}


func picking() -> bool:
	return float(_status.get("pick_in", -1.0)) >= 0.0 and not _battle.is_empty()


# A side's key while the pick is up (1-4, the number row or the keypad):
# that side picked. True if it took the key.
func handle_input(event: InputEvent, client: Object) -> bool:
	if client == null or not (event is InputEventKey) or not event.pressed or event.is_echo():
		return false
	# Dead, with a ship of your side's up: H, its hangar or the nearest post.
	if _dead and not _battle.is_empty() and (event as InputEventKey).physical_keycode == KEY_H \
			and not _own_ship().is_empty():
		_hangar = not _hangar
		client.request_spawn(0, HANGAR_SPAWN if _hangar else NEAREST_POST)
		queue_redraw()
		return true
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
	return Vector2(_own.x - c.x, _own.z - c.z).length() <= float(_battle["area_radius"]) * NEAR_FACTOR


func _paint() -> void:
	if picking():
		_paint_pick()
	if covered:
		return
	CaptureDisplay.paint(self, art, size, _capture)
	if not _battle.is_empty():
		if _near():
			_paint_panel()
		elif str(_battle.get("phase", "")) != "ended":
			text("gamefont_small", "Battle for %s%s" % [_battle["town"], "" if str(_battle["phase"]) == "live" else " soon"],
					Vector2(size.x * 0.5, 6 * u), "Center", ACCENT, 0.9)
	# (Your flag and its countdown: the loadout box's, ui/hub_hud.gd.)


func _clock(seconds: float) -> String:
	var s := maxi(0, ceili(seconds))
	return "%d:%02d" % [s / 60, s % 60]


func _paint_panel() -> void:
	var own_side := int(_status.get("pvp_side", -1))
	var box := Rect2((size.x - PANEL_W * u) * 0.5, 4 * u, PANEL_W * u, 78 * u)
	draw_rect(box, Color(0.04, 0.06, 0.1, 0.72))
	frame(box, "border_popup")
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
		var out := i < tickets.size() and float(tickets[i]) <= 0.0 and phase == "live"
		var color: Color = _color(i) if not out else DIM
		var label := side_name(i) + (" *" if i == own_side else "")
		text("gamefont_tiny", label, Vector2(x, y), "Left", color, 0.85)
		var t := int(ceil(float(tickets[i]))) if i < tickets.size() else 0
		text("gamefont_small", "OUT" if out else str(t), Vector2(x, y + 12 * u), "Left", color)
		if i < fighters.size():
			text("gamefont_tiny", "%d" % int(fighters[i]), Vector2(x + col_w - 12 * u, y + 15 * u), "Right", DIM, 0.75)
		if i == own_side:
			draw_rect(Rect2(x - 3 * u, y - 1 * u, col_w - 6 * u, 32 * u), Color(color, 0.12))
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
		draw_rect(r, Color(0, 0, 0, 0.6))
		if owner >= 0:
			draw_rect(r.grow(-1 * u), _color(owner))
		elif int(p.get("holder", -1)) >= 0:
			var ch := clampf(float(p.get("charge", 0.0)), 0.0, 1.0)
			draw_rect(Rect2(r.position.x + 1 * u, r.end.y - 1 * u - (sq - 2 * u) * ch, sq - 2 * u, (sq - 2 * u) * ch),
					_color(int(p["holder"])))
		if bool(p.get("contested", false)):
			draw_rect(r, Color(1, 1, 1, 0.9), false, 1.5)
	if _spectating():
		var c: Vector3 = _battle["center"]
		var in_area := Vector2(_own.x - c.x, _own.z - c.z).length() <= float(_battle["area_radius"])
		text("gamefont_small", ("SPECTATING: %s is out of the battle" if in_area
				else "%s is out of the battle: you can't rejoin it") % side_name(own_side),
				Vector2(size.x * 0.5, box.end.y + 8 * u), "Center", Color(1.0, 0.45, 0.35), 0.9)
	var ship := _own_ship()
	if _dead and not ship.is_empty() and phase == "live":
		var name: String = SHIPS[int(ship["side"])]
		var line := "Respawning in the %s's hangar   [H] nearest post" % name if _hangar \
				else "Respawning at the nearest post   [H] the %s's hangar" % name
		text("gamefont_small", line, Vector2(size.x * 0.5, box.end.y + 22 * u), "Center", ACCENT, 0.9)


func _paint_pick() -> void:
	var box := Rect2((size.x - 460 * u) * 0.5, size.y * 0.36, 460 * u, 78 * u)
	draw_rect(box, Color(0.04, 0.06, 0.1, 0.88))
	frame(box, "border_popup")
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

