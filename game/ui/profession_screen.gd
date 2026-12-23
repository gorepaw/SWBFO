# Professions in Battlefront II's frames, fonts and colors (docs/PROFESSIONS.md,
# docs/PERKS.md): the planner. Each profession's level and experience, what
# earns it more, and what it teaches: its perks (an A or a B at each tier: 5
# or 1, then 25/45/65/85). What a character knows works in every loadout;
# they may know at most `cap` perks in each pool, learned and given up at
# trainers; the Perks tab lists what they know against that cap. `professions` are SwbfoCharacterStore.get_professions()'s;
# `progress` is id -> experience and `known` id -> the perks learned
# (SwbfoClient.get_professions()).
extends "res://ui/bf2_screen.gd"

signal closed

const DONE_COLOR := Color(0.45, 0.85, 0.5)
const LOCKED_COLOR := Color(0.42, 0.46, 0.55)
const WAIT_COLOR := Color(0.75, 0.62, 0.35)
const BAR_BACK := Color(0.08, 0.1, 0.14, 0.9)
const BAR_FILL := Color(0.95, 0.72, 0.25, 0.9)
const TABS := [
	["combat", "Combat", ["armor", "weapon"]],
	["gathering", "Gathering", ["gathering"]],
	["crafting", "Crafting", ["crafting"]],
	["specialist", "Specialists", ["specialist"]],
	["companion", "Companions", ["companion"]],
	["perks", "Perks", []],
]
const ROWS := 11
const FULL_COLOR := Color(0.95, 0.55, 0.35)

var professions: Array = []
var progress: Dictionary = {}
var known: Dictionary = {}       # profession id -> [perk ids learned]
var store: Object            # SwbfoCharacterStore: the level curve
var cap := 10                # perks a character may know in each pool

var _tab := "combat"
var _selected := 0
var _scroll := 0
var _detail_scroll := 0
var _combat_scroll := 0      # the Perks tab's two columns
var _noncombat_scroll := 0


func open_screen() -> void:
	_selected = 0
	_scroll = 0
	_detail_scroll = 0
	_combat_scroll = 0
	_noncombat_scroll = 0
	visible = true
	queue_redraw()


func _list() -> Array:
	var categories: Array = []
	for tab: Array in TABS:
		if tab[0] == _tab:
			categories = tab[2]
	return professions.filter(func(p: Dictionary) -> bool: return str(p.get("category", "")) in categories)


func _xp(id: String) -> int:
	return int(progress.get(id, 0))


func _level(id: String) -> Dictionary:
	if store == null:
		return {"level": 1, "into": 0, "needed": 100}
	return store.profession_level(_xp(id))


func _profession(id: String) -> Dictionary:
	for p: Dictionary in professions:
		if str(p.get("id", "")) == id:
			return p
	return {}


# What a character knows, in order: [{name, profession, pool, level,
# description, waits}].
func _learned() -> Array:
	var out: Array = []
	for p: Dictionary in professions:
		var id := str(p.get("id", ""))
		var mine: Array = known.get(id, [])
		for perk: Dictionary in p.get("perks", []):
			if str(perk.get("id", "")) in mine:
				out.append({"name": str(perk.get("name", "")), "profession": str(p.get("name", id)),
						"pool": str(p.get("pool", "combat")), "level": int(perk.get("level", 0)),
						"description": str(perk.get("description", "")),
						"waits": str(perk.get("needs", "")) != ""})
	return out


# Words laid into lines no wider than `width` pixels.
func _wrap(font: String, value: String, width: float) -> PackedStringArray:
	var lines := PackedStringArray()
	for paragraph in value.split("\n"):
		var line := ""
		for word in paragraph.split(" ", false):
			var candidate := word if line == "" else line + " " + word
			if line != "" and art.text_width(font, candidate, u) > width:
				lines.append(line)
				line = word
			else:
				line = candidate
		lines.append(line)
	return lines


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed and event.button_index in [MOUSE_BUTTON_WHEEL_UP,
			MOUSE_BUTTON_WHEEL_DOWN]:
		var step := -1 if event.button_index == MOUSE_BUTTON_WHEEL_UP else 1
		if _tab == "perks":
			var column := "_combat_scroll" if event.position.x < size.x * 0.5 else "_noncombat_scroll"
			set(column, maxi(0, int(get(column)) + step))  # held in range when painted
		elif _region_at(event.position).begins_with("row:") or event.position.x < size.x * 0.4:
			_scroll = clampi(_scroll + step, 0, maxi(0, _list().size() - ROWS))
		else:
			_detail_scroll = maxi(0, _detail_scroll + step)
		queue_redraw()
		accept_event()
		return
	super._gui_input(event)


func _bar(rect: Rect2, fraction: float) -> void:
	draw_rect(rect, ui(BAR_BACK))
	draw_rect(Rect2(rect.position, Vector2(rect.size.x * clampf(fraction, 0, 1), rect.size.y)), ui(BAR_FILL))


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := centered(880, 520, Vector2(0, 10))
	text("gamefont_large", "Professions", Vector2(size.x * 0.5, box.position.y - 42 * u), "Center", ACCENT)
	frame(box)
	var x := box.position.x + 18 * u
	var y := box.position.y + 14 * u
	var tab_x := x
	for tab: Array in TABS:
		var w: float = art.text_width("gamefont_small", tab[1], u) + 28 * u
		button(Rect2(tab_x, y, w, 28 * u), tab[1], "tab:" + str(tab[0]), _tab == tab[0])
		tab_x += w + 6 * u
	button(Rect2(box.end.x - 110 * u, y, 92 * u, 28 * u), "Close", "close", false, true)
	y += 40 * u
	if _tab == "perks":
		_paint_perks(Rect2(x, y, box.size.x - 36 * u, box.end.y - y - 14 * u))
		return

	var list := _list()
	_selected = clampi(_selected, 0, maxi(0, list.size() - 1))
	var list_rect := Rect2(x, y, 260 * u, box.end.y - y - 14 * u)
	draw_rect(list_rect, ui(Color(0.04, 0.06, 0.09, 0.6)))
	var row_h := (list_rect.size.y - 8 * u) / ROWS
	var overflow := list.size() > ROWS
	scrollbar(Rect2(list_rect.end.x - 10 * u, list_rect.position.y + 4 * u, 7 * u, list_rect.size.y - 8 * u), "_scroll",
			ROWS, list.size())
	for i in range(_scroll, mini(list.size(), _scroll + ROWS)):
		var p: Dictionary = list[i]
		var id := str(p.get("id", ""))
		var row := Rect2(list_rect.position.x + 4 * u, list_rect.position.y + 4 * u + (i - _scroll) * row_h,
				list_rect.size.x - (19.0 if overflow else 8.0) * u, row_h - 3 * u)
		var chosen := i == _selected
		draw_rect(row, Color(0.25, 0.32, 0.45, 0.55) if chosen else (Color(0.18, 0.22, 0.3, 0.4)
				if _hover == "row:%d" % i else Color(0.1, 0.13, 0.18, 0.4)))
		region(row, "row:%d" % i)
		var available := bool(p.get("available", true))
		var name_color := (ACCENT if chosen else TEXT) if available else LOCKED_COLOR
		text("gamefont_tiny", str(p.get("name", id)), row.position + Vector2(8, 3) * u, "Left", name_color)
		if available:
			var lv := _level(id)
			text("gamefont_tiny", "Lv %d" % int(lv["level"]), Vector2(row.end.x - 8 * u, row.position.y + 3 * u),
					"Right", name_color)
			var needed := int(lv["needed"])
			_bar(Rect2(row.position.x + 8 * u, row.end.y - 9 * u, row.size.x - 16 * u, 4 * u),
					1.0 if needed <= 0 else float(lv["into"]) / needed)
		else:
			text("gamefont_tiny", "Wave %s" % str(p.get("wave", "")), Vector2(row.end.x - 8 * u, row.position.y + 3 * u),
					"Right", LOCKED_COLOR)
			text("gamefont_tiny", "Not in the game yet", row.position + Vector2(8, 17) * u, "Left", LOCKED_COLOR)

	var detail := Rect2(list_rect.end.x + 16 * u, y, box.end.x - list_rect.end.x - 34 * u, list_rect.size.y)
	if not list.is_empty():
		_paint_detail(list[_selected], detail)


func _paint_detail(p: Dictionary, rect: Rect2) -> void:
	var id := str(p.get("id", ""))
	var available := bool(p.get("available", true))
	var x := rect.position.x
	var y := rect.position.y
	text("gamefont_medium", str(p.get("name", id)), Vector2(x, y), "Left", ACCENT)
	var lv := _level(id)
	var level := int(lv["level"]) if available else 0
	if available:
		var needed := int(lv["needed"])
		var label := "Level %d" % level + ("   %d / %d XP" % [int(lv["into"]), needed] if needed > 0 else "   Mastered")
		text("gamefont_tiny", label, Vector2(rect.end.x, y + 4 * u), "Right", TEXT)
		y += 24 * u
		_bar(Rect2(x, y, rect.size.x, 6 * u), 1.0 if needed <= 0 else float(lv["into"]) / needed)
		y += 12 * u
	else:
		y += 24 * u
		text("gamefont_tiny", "Planned for Wave %s: not in the game yet." % str(p.get("wave", "")), Vector2(x, y),
				"Left", LOCKED_COLOR)
		y += 18 * u
	var line_h: float = art.line_height("gamefont_tiny", u) + 2 * u
	var lines := PackedStringArray()
	var colors: Array = []
	var add := func(line: String, color: Color) -> void:
		lines.append(line)
		colors.append(color)
	for line in _wrap("gamefont_tiny", str(p.get("description", "")), rect.size.x):
		add.call(line, TEXT)
	var earns := str(p.get("earns", ""))
	if earns != "":
		for line in _wrap("gamefont_tiny", "Experience: " + earns, rect.size.x):
			add.call(line, DIM)
	var perks: Array = p.get("perks", [])
	if not perks.is_empty():
		var category := str(p.get("category", ""))
		add.call("Choose one perk at each level; " + ("they work while you wear its armor." if category == "armor"
				else ("they work with its weapons." if category == "weapon"
				else ("the first is its licence." if int(p.get("first_perk", 5)) == 1 else "none is needed to begin."))), DIM)
	add.call("", TEXT)
	var mine: Array = known.get(id, [])
	var last_level := -1
	for perk: Dictionary in perks:
		var at := int(perk.get("level", 0))
		if at == last_level:
			add.call("            - or -", DIM)  # a level's perks exclude each other
		last_level = at
		var reached := available and at <= level
		var learned := str(perk.get("id", "")) in mine
		var waits := str(perk.get("needs", "")) != ""
		var head := "%s Lv %d  %s%s" % ["[x]" if learned else "[ ]", at,
				str(perk.get("name", "")), "   (not working yet)" if waits else ""]
		add.call(head, DONE_COLOR if learned else (TEXT if reached else (ACCENT if available else LOCKED_COLOR)))
		for line in _wrap("gamefont_tiny", str(perk.get("description", "")), rect.size.x - 18 * u):
			add.call("      " + line, WAIT_COLOR if waits else (TEXT if available else LOCKED_COLOR))
	var room := int((rect.end.y - 10 * u - y) / line_h)
	_detail_scroll = clampi(_detail_scroll, 0, maxi(0, lines.size() - room))
	scrollbar(Rect2(rect.end.x - 10 * u, y, 7 * u, room * line_h), "_detail_scroll", room, lines.size())
	for i in range(_detail_scroll, mini(lines.size(), _detail_scroll + room)):
		text("gamefont_tiny", lines[i], Vector2(x, y), "Left", colors[i])
		y += line_h


# The Perks tab: what the character knows, a column for each pool against
# the cap, and how perks are learned below them.
func _paint_perks(rect: Rect2) -> void:
	var learned := _learned()
	var hint_h := 24.0 * u
	var gap := 16.0 * u
	var w := (rect.size.x - gap) * 0.5
	var h := rect.size.y - hint_h
	_paint_pool(learned, "combat", Rect2(rect.position, Vector2(w, h)), "_combat_scroll")
	_paint_pool(learned, "noncombat", Rect2(rect.position.x + w + gap, rect.position.y, w, h), "_noncombat_scroll")
	var hint := "Learned and given up at trainers; giving up is free, and so is learning again."
	if learned.is_empty():
		hint = "Nothing yet: a trainer teaches what your levels have earned. Giving up is free, and so is learning again."
	text("gamefont_tiny", fit_text("gamefont_tiny", hint, rect.size.x), Vector2(rect.get_center().x, rect.end.y - 16 * u),
			"Center", DIM)


# One pool's column: its count against the cap, then each perk known (its
# name, profession and level, and what it does), then how many are open.
func _paint_pool(learned: Array, pool: String, rect: Rect2, property: String) -> void:
	draw_rect(rect, ui(Color(0.04, 0.06, 0.09, 0.6)))
	var mine := learned.filter(func(l: Dictionary) -> bool: return str(l.get("pool", "combat")) == pool)
	var x := rect.position.x + 10 * u
	var y := rect.position.y + 8 * u
	var width := rect.size.x - 20 * u
	var full := mine.size() >= cap
	text("gamefont_small", "%s  %d / %d" % ["Combat" if pool == "combat" else "Non-combat", mine.size(), cap],
			Vector2(x, y), "Left", FULL_COLOR if full else ACCENT)
	y += 30 * u
	var lines: Array = []  # [left, color, right, indent]
	for entry: Dictionary in mine:
		var waits: bool = entry["waits"]
		lines.append([str(entry["name"]) + ("   (not working yet)" if waits else ""), WAIT_COLOR if waits else TEXT,
				"%s  Lv %d" % [entry["profession"], int(entry["level"])], 0.0])
		for l in wrap_lines("gamefont_tiny", str(entry["description"]), width - 30 * u):
			lines.append([l, DIM, "", 14.0 * u])
		lines.append(["", TEXT, "", 0.0])
	if full:
		lines.append(["Full: give one up at a trainer to learn another.", FULL_COLOR, "", 0.0])
	else:
		var open := cap - mine.size()
		lines.append(["%d slot%s open" % [open, "" if open == 1 else "s"], LOCKED_COLOR, "", 0.0])
	var line_h: float = art.line_height("gamefont_tiny", u) + 2 * u
	var room := int((rect.end.y - 8 * u - y) / line_h)
	set(property, clampi(int(get(property)), 0, maxi(0, lines.size() - room)))
	var first := int(get(property))
	scrollbar(Rect2(rect.end.x - 10 * u, y, 7 * u, room * line_h), property, room, lines.size())
	var inner := width - (14.0 * u if lines.size() > room else 0.0)
	for i in range(first, mini(lines.size(), first + room)):
		var line: Array = lines[i]
		var right: String = line[2]
		var right_w := 0.0
		if right != "":
			right = fit_text("gamefont_tiny", right, inner * 0.45)
			right_w = art.text_width("gamefont_tiny", right, u) + 12 * u
			text("gamefont_tiny", right, Vector2(x + inner, y), "Right", DIM)
		var indent: float = line[3]
		text("gamefont_tiny", fit_text("gamefont_tiny", line[0], inner - indent - right_w), Vector2(x + indent, y),
				"Left", line[1])
		y += line_h


func _on_click(id: String, _at: Vector2) -> void:
	if id == "close":
		closed.emit()
	elif id.begins_with("tab:"):
		_tab = id.substr(4)
		_selected = 0
		_scroll = 0
		_detail_scroll = 0
		_combat_scroll = 0
		_noncombat_scroll = 0
	elif id.begins_with("row:"):
		_selected = int(id.substr(4))
		_detail_scroll = 0
	queue_redraw()
