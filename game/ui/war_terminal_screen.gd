# A hub's War Terminal, in Battlefront II's style: every mode, ground and
# space (kind "both"; the Ground Battle and Space Terminals were merged
# 2026-12-12). The player picks the era first (Galactic Civil War or Clone
# Wars: its two sides, each under its icon, to fight for), then the game mode
# in two rows: Conquest, Capture the Flag (either flag mode), Deathmatch; then
# Space Assault, Orbital Assault, any ground mode. A test hub's "ground"
# terminal leaves Space Assault out, a "space" one has no modes. While queued:
# where and when the battle is, and leaving the queue.
# Keys work too: 1 and 2 pick a side of the era shown, the leave-queue key
# leaves, Esc or the use key closes it. An admin also picks the battlefield
# (any of the hub's that fits the era, ground or space, and mode shown).
extends "res://ui/bf2_screen.gd"

signal side_chosen(side: int, mode: String, battlefield: String)
signal leave_requested
signal closed

# Set by the game before each redraw:
var title := ""          # the terminal's name
var kind := "ground"     # "ground", "space" or "both"
var sides: Array = []    # [{name, icon}]: the hub's, two per era (GCW first, then Clone Wars)
var queued := -1         # the side queued for, or -1
var battlefield := ""    # where the next battle is fought, once chosen
var starts_in := 0.0     # seconds
var in_queue := 0
var keys := {}           # {leave, close}: key names for the hints
var battles: Array = []  # an admin's: the hub's battlefields [{id, name, era, space, modes}]; else empty

const ERAS := ["Galactic Civil War", "Clone Wars"]
# Battlefront II's ground modes, by id (core::game_mode_id), and "any".
const GROUND_MODES := [
	["conquest", "Conquest", "Hold command posts; holding more bleeds their reinforcements."],
	# Both flag modes, one queue (core::queue_mode): two flags or one, as the battlefield has it.
	["ctf", "Capture the Flag", "Bring a flag home to your base: theirs, or the one in the middle. 5 captures win."],
	# Deathmatch: Battlefront II's Hunt.
	["deathmatch", "Deathmatch", "No posts to take: the first side to the kill limit wins."],
	# Ground and sky at once (docs/ORBITAL_ASSAULT.md): on the large maps that offer it.
	["orbital", "Orbital Assault",
			"Take the posts below two capital ships; each ship's systems cost its side reinforcements."],
	["any", "Any Mode", "Whatever the next battlefield offers, except Orbital Assault."],
]
# A terminal doing both offers space battles as one more mode.
const SPACE_MODE := ["assault", "Space Assault", "Points for kills and for the enemy capital ship's systems."]

var _era := 0
var _mode := "conquest"
var _pick := ""  # an admin's pick of battlefield (its id); "": the hub's choice


func _is_space() -> bool:
	return kind == "space" or (kind == "both" and _mode == "assault")


func _modes() -> Array:
	return GROUND_MODES + [SPACE_MODE] if kind == "both" else GROUND_MODES


# The mode buttons' two rows: the infantry modes, then the ships' and "any".
func _mode_rows() -> Array:
	var rows: Array = [[], []]
	for m: Array in GROUND_MODES:
		rows[0 if m[0] in ["conquest", "ctf", "deathmatch"] else 1].append(m)
	if kind == "both":
		rows[1].push_front(SPACE_MODE)
	return rows


# The era queued in follows the side; otherwise the one picked.
func _shown_era() -> int:
	if queued >= 0:
		return 0 if queued < 2 else 1
	return _era if sides.size() > 2 else 0


func _era_sides() -> Array:
	var first := _shown_era() * 2
	var out: Array = []
	for i in range(first, mini(first + 2, sides.size())):
		out.append(i)
	return out


# Picks the n-th side of the era shown (keys 1 and 2).
func pick(n: int) -> void:
	var shown := _era_sides()
	if queued < 0 and n >= 0 and n < shown.size():
		side_chosen.emit(int(shown[n]), "assault" if _is_space() else _mode, _pick)


# An admin's battlefields to pick from: the era, ground or space, and mode shown.
func _pick_choices() -> Array:
	var out: Array = []
	for b: Dictionary in battles:
		if int(b.get("era", 0)) != _shown_era() or bool(b.get("space", false)) != _is_space():
			continue
		var modes := b.get("modes", PackedStringArray()) as PackedStringArray
		if not _is_space() and _mode != "any" and not modes.has(_mode) and not (_mode == "ctf" and modes.has("1flag")):
			continue
		out.append(b)
	return out


func _pick_name() -> String:
	for b: Dictionary in battles:
		if str(b.get("id", "")) == _pick:
			return str(b.get("name", _pick))
	return "Any (the hub's choice)"


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.5)))
	if kind != "both" and _mode == "assault":
		_mode = "conquest"
	var space_only := kind == "space"
	# As tall as what it holds (a fixed 570 of the screen's 600 left dead
	# space, and put the title above the screen's top: bug report 22).
	var box := centered(660, _box_height(space_only), Vector2(0, 14))
	text("gamefont_large", title, Vector2(size.x * 0.5, box.position.y - 44 * u), "Center", ACCENT)
	frame(box)
	var y := box.position.y + 12 * u
	# (Travel to other planets is the starports': their travel terminals.)
	# The era: Galactic Civil War or Clone Wars.
	if sides.size() > 2:
		var era_w := 240.0 * u
		var x0 := box.get_center().x - era_w - 6 * u
		for e in ERAS.size():
			var enabled := queued < 0
			button(Rect2(x0 + e * (era_w + 12 * u), y, era_w, 28 * u), ERAS[e], "era:%d" % e, _shown_era() == e, false,
					enabled)
		y += 38 * u
	var heading := "Choose a side" if queued < 0 else "Queued for the %s" % _side_name(queued)
	text("gamefont_medium", heading, Vector2(box.get_center().x, y + 6 * u), "Center", TEXT)
	y += 34 * u
	# The mode (ground): Battlefront II's.
	if not space_only:
		var gap := 10.0 * u
		var mode_w := 196.0 * u
		var mode_h := 32.0 * u
		for row: Array in _mode_rows():
			var mx := box.get_center().x - (row.size() * mode_w + (row.size() - 1) * gap) * 0.5
			for i in row.size():
				var m: Array = row[i]
				button(Rect2(mx + i * (mode_w + gap), y, mode_w, mode_h), str(m[1]), "mode:%s" % m[0], _mode == m[0],
						false, queued < 0)
			y += mode_h + 8 * u
		y -= 2 * u
		text("gamefont_tiny", _mode_blurb(), Vector2(box.get_center().x, y + 2 * u), "Center", DIM)
		y += 22 * u
	else:
		text("gamefont_tiny", "Space Assault: points for kills and for the enemy capital ship's systems.",
				Vector2(box.get_center().x, y), "Center", DIM)
		y += 22 * u
	# An admin's pick of battlefield.
	if not battles.is_empty() and queued < 0:
		var choices := _pick_choices()
		if _pick != "" and not choices.any(func(b: Dictionary) -> bool: return str(b.get("id", "")) == _pick):
			_pick = ""
		var row := Rect2(box.get_center().x - 230 * u, y, 460 * u, 26 * u)
		button(Rect2(row.position, Vector2(34, 26) * u), "<", "pick:-1", false, false, not choices.is_empty())
		button(Rect2(Vector2(row.end.x - 34 * u, row.position.y), Vector2(34, 26) * u), ">", "pick:1", false, false,
				not choices.is_empty())
		text("gamefont_small", "Battlefield: %s" % _pick_name(), Vector2(row.get_center().x, row.position.y + 4 * u),
				"Center", ACCENT if _pick != "" else TEXT)
		y += 34 * u
	# The era's two sides.
	var shown := _era_sides()
	var card_w := 240.0
	var side_x0 := (box.size.x / u - (shown.size() * card_w + maxi(0, shown.size() - 1) * 32.0)) * 0.5
	for n in shown.size():
		var card := Rect2(Vector2(box.position.x + (side_x0 + n * (card_w + 32)) * u, y), Vector2(card_w, 196) * u)
		_paint_side(card, int(shown[n]), n)
	var bottom := Rect2(Vector2(box.position.x + 24 * u, box.end.y - 92 * u), Vector2(box.size.x - 48 * u, 82 * u))
	if queued >= 0:
		var where := "The battle on %s" % battlefield if battlefield != "" else "The battle"
		var when := "starts in %d" % ceili(starts_in) if starts_in > 0.5 else "is starting"
		text("gamefont_small", "%s %s" % [where, when], Vector2(bottom.get_center().x, bottom.position.y), "Center", TEXT)
		text("gamefont_tiny", "%d in the queue" % in_queue, Vector2(bottom.get_center().x, bottom.position.y + 22 * u),
				"Center", DIM)
		button(Rect2(Vector2(bottom.get_center().x - 110 * u, bottom.position.y + 42 * u), Vector2(220, 32) * u),
				"Leave the Queue", "leave")
	else:
		text("gamefont_tiny", "Bots fill the places players don't. The battlefield is chosen when the first soldier queues.",
				Vector2(bottom.get_center().x, bottom.position.y + 4 * u), "Center", DIM)
		button(Rect2(Vector2(bottom.get_center().x - 80 * u, bottom.position.y + 42 * u), Vector2(160, 32) * u),
				"Back", "close")
	var hint := "1-2  choose a side     %s  close" % keys.get("close", "Esc")
	if queued >= 0:
		hint = "%s  leave the queue     %s  close" % [keys.get("leave", "X"), keys.get("close", "Esc")]
	text("gamefont_tiny", hint, Vector2(size.x * 0.5, box.end.y + 14 * u), "Center", DIM)


# The box's height (units): _paint's rows (the era buttons, the heading, the
# modes and their blurb, an admin's battlefield row), the side cards, and the
# bottom's 92 under a 12 gap. The battlefield row counts while queued too
# (hidden then), so queueing doesn't resize the window.
func _box_height(space_only: bool) -> float:
	var h := 12.0 + 34.0
	if sides.size() > 2:
		h += 38.0
	h += (_mode_rows().size() * 40.0 - 2.0 + 22.0) if not space_only else 22.0
	if not battles.is_empty():
		h += 34.0
	return h + 196.0 + 12.0 + 92.0


func _mode_blurb() -> String:
	for m: Array in _modes():
		if m[0] == _mode:
			return str(m[2])
	return ""


func _paint_side(card: Rect2, i: int, n: int) -> void:
	var side: Dictionary = sides[i]
	var chosen := queued == i
	var hovered := _hover == "side:%d" % i and queued < 0
	frame(card, "border_3_pieces", Color(1, 1, 1) if not (chosen or hovered) else Color(0.75, 0.88, 1.0))
	var icon := Vector2(96, 96) * u
	var tint := ACCENT if chosen else (TEXT if queued < 0 else DIM)
	art.draw_icon(self, str(side.get("icon", "")),
			Rect2(Vector2(card.get_center().x - icon.x * 0.5, card.position.y + 18 * u), icon), tint)
	text("gamefont_medium", str(side.get("name", "")), Vector2(card.get_center().x, card.position.y + 122 * u),
			"Center", tint)
	var label := "Queued" if chosen else "Fight for the %s" % side.get("name", "")
	button(Rect2(Vector2(card.position.x + 16 * u, card.end.y - 46 * u), Vector2(card.size.x - 32 * u, 32 * u)),
			"%d  %s" % [n + 1, label], "side:%d" % i, chosen or hovered, false, queued < 0)
	if queued < 0:
		region(card, "side:%d" % i)


func _side_name(i: int) -> String:
	return str(sides[i].get("name", "")) if i >= 0 and i < sides.size() else ""


func _on_click(id: String, _at: Vector2) -> void:
	if id.begins_with("era:") and queued < 0:
		_era = int(id.substr(4))
	elif id.begins_with("mode:") and queued < 0:
		_mode = id.substr(5)
	elif id.begins_with("pick:") and queued < 0:
		# Cycles through "" (the hub's choice) and the battlefields that fit.
		var ids: Array = [""]
		for b: Dictionary in _pick_choices():
			ids.append(str(b.get("id", "")))
		_pick = str(ids[posmod(ids.find(_pick) + int(id.substr(5)), ids.size())])
	elif id.begins_with("side:"):
		side_chosen.emit(int(id.substr(5)), "assault" if _is_space() else _mode, _pick)
	elif id == "leave":
		leave_requested.emit()
	elif id == "close":
		closed.emit()
	queue_redraw()
