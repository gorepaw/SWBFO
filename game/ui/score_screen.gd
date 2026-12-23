# Scores (held Tab) and the end of a match, in Battlefront II's style: the two
# sides in panels under their icons and reinforcements, a row per soldier
# (kills, deaths, captures under Battlefront's stats icons), yours
# highlighted; at the end, victory or defeat and the next match's countdown.
extends "res://ui/bf2_screen.gd"

# Set by the game before each redraw:
var sides: Array = []      # per team: {name, icon, color, tickets, players: [{name, kills, deaths, captures, you}]}
var own_team := -1
var ended := false
var winner := -1
var next_in := 0.0         # seconds to the next match, at the end
var leave_hint := ""       # how to go back to the terminal instead (a hub's battle)

# Each side's first row shown, scrolled with the wheel when its soldiers
# overflow the panel; and what the last paint fitted, to clamp against.
var _scroll_0 := 0
var _scroll_1 := 0
var _boxes: Array[Rect2] = [Rect2(), Rect2()]
var _shown := [0, 0]
var _total := [0, 0]


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	visibility_changed.connect(func() -> void:
		if not visible:
			_scroll_0 = 0
			_scroll_1 = 0)


# The wheel scrolls the panel under the pointer, or both while the mouse is
# held for aiming (Tab mid-match, no pointer). Read in _input: held Tab, the
# screen takes no GUI events, so it never blocks the game under it; at a
# match's end the pointer's free and its clicks drag the bars (battle_ui.gd).
func _input(event: InputEvent) -> void:
	if not visible or not (event is InputEventMouseButton) or not event.pressed:
		return
	var button: int = (event as InputEventMouseButton).button_index
	if button != MOUSE_BUTTON_WHEEL_UP and button != MOUSE_BUTTON_WHEEL_DOWN:
		return
	var step := -1 if button == MOUSE_BUTTON_WHEEL_UP else 1
	var free := Input.mouse_mode != Input.MOUSE_MODE_CAPTURED
	var moved := false
	for i in 2:
		if free and not _boxes[i].has_point((event as InputEventMouseButton).position):
			continue
		var prop := "_scroll_%d" % i
		var before := int(get(prop))
		set(prop, clampi(before + step, 0, maxi(0, int(_total[i]) - int(_shown[i]))))
		moved = moved or int(get(prop)) != before
	if moved:
		queue_redraw()
	get_viewport().set_input_as_handled()


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.35 if not ended else 0.55)))
	var top := 60.0
	if ended:
		var headline := "Draw" if winner < 0 else ("Victory" if winner == own_team else "Defeat")
		var color := ACCENT if winner < 0 else (Color(0.4, 0.65, 1.0) if winner == own_team else Color(1.0, 0.35, 0.3))
		text("gamefont_large", headline, Vector2(size.x * 0.5, 34 * u), "Center", color, 1.6)
		if winner >= 0 and winner < sides.size():
			text("gamefont_medium", "%s win" % sides[winner]["name"], Vector2(size.x * 0.5, 74 * u), "Center", TEXT)
		top = 110.0
	var width := 330.0
	for i in sides.size():
		var side: Dictionary = sides[i]
		var x: float = size.x * 0.5 + (-width - 10 if i == 0 else 10) * u
		_paint_side(i, Rect2(Vector2(x, top * u), Vector2(width, 600 - top - 60) * u), side)
	if ended:
		var y := size.y - (64 if leave_hint != "" else 44) * u
		text("gamefont_medium", "Next battle in %d" % ceili(next_in), Vector2(size.x * 0.5, y), "Center", DIM)
		if leave_hint != "":
			text("gamefont_small", leave_hint, Vector2(size.x * 0.5, y + 24 * u), "Center", ACCENT)


func _paint_side(index: int, box: Rect2, side: Dictionary) -> void:
	frame(box)
	if index < 2:
		_boxes[index] = box
	var x: float = box.position.x + 16 * u
	var y := box.position.y + 12 * u
	art.draw_icon(self, side["icon"], Rect2(Vector2(x, y), Vector2(34, 34) * u), side["color"])
	text("gamefont_large", side["name"], Vector2(x + 44 * u, y + 2 * u), "Left", side["color"])
	var limit := int(side.get("score_limit", 0))
	var counter := "%d/%d" % [int(side.get("score", 0)), limit] if limit > 0 else str(ceili(float(side["tickets"])))
	text("gamefont_large", counter, Vector2(box.end.x - 16 * u, y + 2 * u), "Right", side["color"])
	y += 48 * u
	# Column heads: Battlefront's stats icons.
	var columns := [box.end.x - 120 * u, box.end.x - 75 * u, box.end.x - 30 * u]
	for c in 3:
		art.draw_icon(self, ["stats_kills", "stats_deaths", "stats_cpp"][c],
				Rect2(Vector2(columns[c] - 11 * u, y), Vector2(22, 22) * u), Color(1, 1, 1, 0.85))
	y += 28 * u
	var players: Array = side["players"].duplicate()
	players.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return int(a["kills"]) > int(b["kills"]) if int(a["kills"]) != int(b["kills"]) else int(a["deaths"]) < int(b["deaths"]))
	var row := 21.0 * u
	var bottom := box.end.y - 8 * u
	var shown := maxi(1, floori((bottom - y) / row))
	var prop := "_scroll_%d" % index
	var first := clampi(int(get(prop)), 0, maxi(0, players.size() - shown)) if index < 2 else 0
	if index < 2:
		set(prop, first)
		_shown[index] = shown
		_total[index] = players.size()
		scrollbar(Rect2(Vector2(box.end.x - 6 * u, y - 3 * u), Vector2(0, shown * row)), prop, shown, players.size())
	for p: Dictionary in players.slice(first, first + shown):
		if p.get("you", false):
			# Nine-sliced, so the thin outline frames the whole row; stretched
			# whole, its sides came out thick and over the name and captures.
			frame(Rect2(Vector2(box.position.x + 6 * u, y - 3 * u), Vector2(box.size.x - 12 * u, row + 2 * u)),
					"listbox_hilight", Color(1, 1, 1, 0.9), 6.0)
		var color := ACCENT if p.get("you", false) else TEXT
		text("gamefont_small", str(p["name"]), Vector2(x, y), "Left", color)
		for c in 3:
			text("gamefont_small", str(p[["kills", "deaths", "captures"][c]]), Vector2(columns[c], y), "Center", color)
		y += row
