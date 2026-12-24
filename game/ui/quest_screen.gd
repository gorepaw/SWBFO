# Quests in Battlefront II's frames, fonts and colors. Two modes:
# - offers: what a quest giver or a mission terminal offers (a list, the
#   chosen one's story, steps and reward, and Accept);
# - log: the quest journal (active quests with their progress, Track and
#   Abandon, and the completed ones). A quest whose steps are done and that
#   offers a choice of rewards waits here for it: Choose Reward opens the
#   choice's popup (reward_choice_screen.gd), as finishing the steps did.
#   A quest on a battle step can skip it (Skip Battle, confirmed): it passes,
#   or the quest gives way to its ground version. Its Standing tab: your
#   standing and rank with each guild faction (Jabba, the RSF, ...), and
#   your city reputation (ui/city_towns.gd), scrolling. Its
#   Statistics tab: your career, as Battlefront II's career screen shows it
#   (battles, combat, your character's figures, and the nine Career Medals
#   with their levels: docs/AWARDS.md).
#   The Active and Completed lists filter by questline (All, Getting
#   Started, Legacy, Other), and each quest wears its line's emblem
#   (quest_lines.gd). Its Collections tab: the themeparks' collections
#   (docs/THEMEPARKS.md, T6), each with its slots' progress and reward, and
#   first the badges earned.
# A profession terminal's jobs (bounties, hunts, gigs, orders, faction
# orders) are missions like any terminal's; a bounty terminal's player mark
# offers to put credits on their head too (Post).
# Quests are the dictionaries SwbfoClient.get_quests() gives.
extends "res://ui/bf2_screen.gd"

const QuartermasterScreen = preload("res://ui/quartermaster_screen.gd")
const QuestLines = preload("res://ui/quest_lines.gd")
const CityTowns = preload("res://ui/city_towns.gd")

signal quest_accepted(id: String)
signal quest_abandoned(id: String)
signal quest_tracked(id: String)
signal choice_requested(id: String)  # Choose Reward: the popup for it
signal quest_skipped(id: String)
signal bounty_posted(target: String, amount: int)
signal closed

const DONE_COLOR := Color(0.45, 0.85, 0.5)
const POSTED_AMOUNTS := [500, 2500]  # what a Post button puts on an opted-in player's head

var mode := "log"            # "offers" or "log"
var source := ""             # offers: who offers them
var offers: Array = []       # quests on offer
var offer_note := ""         # offering nothing: why (the server's)
var waiting := false         # offers: asked, not answered yet
var active: Array = []       # log: active quests
var completed: Array = []    # log: completed quest titles
var completed_lines: PackedStringArray = []  # log: each completed quest's questline, as `completed`
var collections: Array = []  # log: the collections (get_quests()["collections"])
var badges: PackedStringArray = []  # log: the badges earned
var tracked := ""            # the tracked quest's id
var catalog: Array = []      # item defs, for reward names
var player_position := Vector3.ZERO
var combat_level := 1        # yours: quests' levels are shown against it
var groups: Array = []       # the guild factions (SwbfoCharacterStore.get_reputation_groups())
var reputation: Dictionary = {}  # yours (SwbfoClient.get_reputation()): "group:<id>", "rank:<id>", "town:<id>"
var planet_bake := ""            # the world you're on (SwbfoClient.get_bake()): the town you stand in, for Standing
var career: Dictionary = {}      # yours (SwbfoClient.get_career()): {stats, medals}
# Your character's figures, set by the hub UI: combat_level, experience,
# credits, bank, faction_points, items, professions, profession_xp.
var character_stats: Dictionary = {}

var _tab := "active"         # log: "active", "completed", "collections", "standing" or "statistics"
var _medal := 0              # statistics: the medal described (clicked; hovering shows another)
var _filter := "all"         # log: the questline shown (QuestLines.FILTERS)
var _selected := 0
var _confirm_abandon := ""
var _confirm_skip := ""      # log: the quest whose Skip Battle was clicked once
var _scroll := 0             # the list's first row; on the Standing tab, STANDING_STEPs scrolled
var _standing_most := 0      # Standing: the most _scroll goes (as last painted)
var _view := Rect2()         # Standing: its visible area (_put and _fill draw only inside it)
var _names: Dictionary = {}
static var _direction_re: RegEx  # strip_direction's, compiled once


func open_offers(from: String) -> void:
	mode = "offers"
	source = from
	offers = []
	offer_note = ""
	waiting = true
	_selected = 0
	_scroll = 0
	visible = true
	queue_redraw()


func open_log() -> void:
	mode = "log"
	_tab = "active"
	_filter = "all"
	_selected = 0
	_scroll = 0
	_confirm_abandon = ""
	visible = true
	queue_redraw()


# The log, on the first quest waiting on a reward choice (if any).
func open_choice() -> void:
	open_log()
	for i in active.size():
		if bool((active[i] as Dictionary).get("choosing", false)):
			_selected = i
			_scroll = maxi(0, i - 8)
			break
	queue_redraw()


func _list() -> Array:
	if mode == "offers":
		return offers
	var out := []
	if _tab == "collections":
		# The badges first, then the collections by category (open ones first).
		out.append({"badges": true, "title": "Badges earned (%d)" % badges.size()})
		var sorted := collections.duplicate()
		sorted.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
			if str(a.get("giver", "")) != str(b.get("giver", "")):
				return str(a.get("giver", "")) < str(b.get("giver", ""))
			if bool(a.get("open", false)) != bool(b.get("open", false)):
				return bool(a.get("open", false))
			return false)
		out.append_array(sorted)
		return out
	if _tab == "active":
		for quest: Dictionary in active:
			if QuestLines.passes(str(quest.get("line", "")), _filter):
				out.append(quest)
		return out
	# Completed: {title, line}.
	for i in completed.size():
		var line := completed_lines[i] if i < completed_lines.size() else ""
		if QuestLines.passes(line, _filter):
			out.append({"title": str(completed[i]), "line": line})
	return out


func _item_name(def_id: String) -> String:
	if _names.size() != catalog.size():
		_names.clear()
		for def: Dictionary in catalog:
			_names[str(def.get("id", ""))] = str(def.get("name", def.get("id", "")))
	return str(_names.get(def_id, def_id))


# A reward's item names with repeats collapsed, in first-seen order: a quest
# that gives two of a thing lists it twice, shown "Kaadu Roast x2" (the server
# grants one for each).
static func counted_names(names: Array) -> PackedStringArray:
	var order := PackedStringArray()
	var counts := {}
	for name in names:
		var key := str(name)
		if not counts.has(key):
			order.append(key)
			counts[key] = 0
		counts[key] = int(counts[key]) + 1
	var out := PackedStringArray()
	for key in order:
		out.append(key if int(counts[key]) == 1 else "%s x%d" % [key, int(counts[key])])
	return out


# Words laid into lines no wider than `width` pixels.
func _wrap(font: String, value: String, width: float, scale := 1.0) -> PackedStringArray:
	var lines := PackedStringArray()
	for paragraph in value.split("\n"):
		var line := ""
		for word in paragraph.split(" ", false):
			var candidate := word if line == "" else line + " " + word
			if line != "" and art.text_width(font, candidate, u * scale) > width:
				lines.append(line)
				line = word
			else:
				line = candidate
		lines.append(line)
	return lines


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed:
		var standing := mode == "log" and _tab == "standing"
		var most := _standing_most if standing else maxi(0, _list().size() - 9)
		var by := 2 if standing else 1
		if event.button_index == MOUSE_BUTTON_WHEEL_UP:
			_scroll = maxi(0, _scroll - by)
			queue_redraw()
			accept_event()
			return
		elif event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			_scroll = mini(most, _scroll + by)
			queue_redraw()
			accept_event()
			return
	super._gui_input(event)


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := centered(800, 500, Vector2(0, 10))
	var heading := source if mode == "offers" else "Quest Log"
	text("gamefont_large", heading, Vector2(size.x * 0.5, box.position.y - 42 * u), "Center", ACCENT)
	frame(box)
	var x := box.position.x + 18 * u
	var y := box.position.y + 14 * u
	var list := _list()
	_selected = clampi(_selected, 0, maxi(0, list.size() - 1))

	if mode == "log":
		button(Rect2(x, y, 120 * u, 28 * u), "Active (%d)" % active.size(), "tab:active", _tab == "active")
		button(Rect2(x + 126 * u, y, 150 * u, 28 * u), "Completed (%d)" % completed.size(), "tab:completed",
				_tab == "completed")
		button(Rect2(x + 282 * u, y, 130 * u, 28 * u), "Collections", "tab:collections", _tab == "collections")
		button(Rect2(x + 418 * u, y, 110 * u, 28 * u), "Standing", "tab:standing", _tab == "standing")
		button(Rect2(x + 534 * u, y, 110 * u, 28 * u), "Statistics", "tab:statistics", _tab == "statistics")
	else:
		text("gamefont_medium", "Missions" if offers.any(func(q: Dictionary) -> bool: return bool(q.get("mission", false)))
				else "Work on offer", Vector2(x, y + 4 * u), "Left", TEXT)
	button(Rect2(box.end.x - 110 * u, y, 92 * u, 28 * u), "Close", "close", false, true)
	y += 40 * u
	if mode == "log" and _tab == "standing":
		_paint_standing(Rect2(x, y, box.size.x - 36 * u, box.end.y - y - 18 * u))
		return
	if mode == "log" and _tab == "statistics":
		_paint_statistics(Rect2(x, y, box.size.x - 36 * u, box.end.y - y - 18 * u))
		return
	if mode == "log" and _tab != "collections":
		# The questline filters, each line's with its emblem.
		var fx := x
		for f: Array in QuestLines.FILTERS:
			var fid := str(f[0])
			var emblem := QuestLines.has_emblem(fid)
			var w: float = art.text_width("gamefont_tiny", str(f[1]), u) + (52.0 if emblem else 30.0) * u
			var cell := Rect2(fx, y, w, 24 * u)
			button(cell, ("     " if emblem else "") + str(f[1]), "filter:" + fid, _filter == fid)
			QuestLines.draw(art, self, fid, Rect2(cell.position + Vector2(9, 4) * u, Vector2(16, 16) * u))
			fx += w + 6 * u
		y += 32 * u

	# The list, left.
	var list_rect := Rect2(x, y, 250 * u, box.end.y - y - 18 * u)
	draw_rect(list_rect, ui(Color(0.04, 0.06, 0.09, 0.6)))
	var row_h := 38.0 * u
	if list.is_empty():
		var empty := "Asking..." if waiting else ((offer_note if offer_note != "" else "No work for you right now.")
				if mode == "offers" else _empty_log_text())
		var ly := list_rect.position.y + 10 * u
		for line in _wrap("gamefont_tiny", empty, list_rect.size.x - 20 * u):
			text("gamefont_tiny", line, Vector2(list_rect.position.x + 10 * u, ly), "Left", DIM)
			ly += art.line_height("gamefont_tiny", u) + 2 * u
	_scroll = clampi(_scroll, 0, maxi(0, list.size() - 9))
	scrollbar(Rect2(list_rect.end.x - 10 * u, list_rect.position.y + 4 * u, 7 * u, 9 * row_h - 4 * u), "_scroll", 9, list.size())
	for i in range(_scroll, mini(list.size(), _scroll + 9)):
		var row := Rect2(list_rect.position.x + 4 * u, list_rect.position.y + 4 * u + (i - _scroll) * row_h,
				list_rect.size.x - (19.0 if list.size() > 9 else 8.0) * u, row_h - 4 * u)
		var chosen := i == _selected
		draw_rect(row, Color(0.25, 0.32, 0.45, 0.55) if chosen else (Color(0.18, 0.22, 0.3, 0.4)
				if _hover == "row:%d" % i else Color(0.1, 0.13, 0.18, 0.4)))
		region(row, "row:%d" % i)
		var quest: Dictionary = list[i]
		if mode == "log" and _tab == "collections":
			_paint_collection_row(quest, row, chosen)
			continue
		var line := str(quest.get("line", ""))
		var indent := 26.0 if QuestLines.has_emblem(line) else 8.0
		if mode == "log" and _tab == "completed":
			QuestLines.draw(art, self, line, Rect2(row.position + Vector2(5, 9) * u, Vector2(16, 16) * u))
			text("gamefont_tiny", _fit(str(quest.get("title", "")), row.size.x - (indent + 8) * u),
					row.position + Vector2(indent, 10) * u, "Left", DONE_COLOR)
			continue
		QuestLines.draw(art, self, line, Rect2(row.position + Vector2(5, 3) * u, Vector2(16, 16) * u))
		var title := str(quest.get("title", ""))
		var mark := "> " if mode == "log" and str(quest.get("id", "")) == tracked else ""
		text("gamefont_tiny", _fit(mark + title, row.size.x - (indent + 50) * u), row.position + Vector2(indent, 4) * u,
				"Left", ACCENT if chosen else TEXT)
		text("gamefont_tiny", "Lv %d" % int(quest.get("level", 1)), row.position + Vector2(row.size.x - 8 * u, 4 * u),
				"Right", level_color(int(quest.get("level", 1)), combat_level))
		var sub := ""
		if mode == "log":
			var steps: Array = quest.get("steps", [])
			sub = step_label(quest, steps.size() - 1, player_position)
			if bool(quest.get("choosing", false)):
				sub = "Choose your reward"
			elif int(quest.get("needed", 0)) > 1:
				sub += "  %d/%d" % [int(quest.get("count", 0)), int(quest.get("needed", 0))]
		else:
			sub = "%d Cr  %d XP" % [int(quest.get("credits", 0)), int(quest.get("experience", 0))]
		text("gamefont_tiny", _fit(sub, row.size.x - 16 * u), row.position + Vector2(8, 19) * u, "Left", DIM)

	# The chosen quest, right.
	var detail := Rect2(list_rect.end.x + 16 * u, y, box.end.x - list_rect.end.x - 34 * u, list_rect.size.y)
	if list.is_empty() or (mode == "log" and _tab == "completed"):
		return
	var quest: Dictionary = list[_selected]
	if mode == "log" and _tab == "collections":
		_paint_collection(quest, detail)
		return
	_paint_detail(quest, detail)


# A collections tab row: its title, and its category and how far it is.
func _paint_collection_row(c: Dictionary, row: Rect2, chosen: bool) -> void:
	if bool(c.get("badges", false)):
		text("gamefont_tiny", str(c["title"]), row.position + Vector2(8, 10) * u, "Left", ACCENT if chosen else TEXT)
		return
	var done := bool(c.get("done", false))
	var open := bool(c.get("open", false))
	text("gamefont_tiny", _fit(str(c.get("title", "")), row.size.x - 16 * u), row.position + Vector2(8, 4) * u, "Left",
			DONE_COLOR if done else (ACCENT if chosen else (TEXT if open else DIM)))
	var counts: PackedInt32Array = c.get("counts", PackedInt32Array())
	var needs: PackedInt32Array = c.get("needs", PackedInt32Array())
	var slots_done := 0
	for i in counts.size():
		if i < needs.size() and counts[i] >= needs[i]:
			slots_done += 1
	var state := "Done" if done else ("%d/%d" % [slots_done, needs.size()] if open else "Not open yet")
	text("gamefont_tiny", _fit("%s  |  %s" % [str(c.get("giver", "")), state], row.size.x - 16 * u),
			row.position + Vector2(8, 19) * u, "Left", DIM)


# A collection: its story, its slots (each with its progress), its reward
# and badge; or, for the first row, the badges earned.
func _paint_collection(c: Dictionary, rect: Rect2) -> void:
	var x := rect.position.x
	var y := rect.position.y
	var line_h: float = art.line_height("gamefont_tiny", u) + 2 * u
	if bool(c.get("badges", false)):
		text("gamefont_medium", "Badges", Vector2(x, y), "Left", ACCENT)
		y += 30 * u
		if badges.is_empty():
			for line in _wrap("gamefont_tiny", "None yet. Collections, and some of the themeparks' quests, earn them.", rect.size.x):
				text("gamefont_tiny", line, Vector2(x, y), "Left", DIM)
				y += line_h
		for badge in badges:
			text("gamefont_tiny", str(badge), Vector2(x + 6 * u, y), "Left", DONE_COLOR)
			y += line_h
			if y > rect.end.y - line_h:
				break
		return
	var done := bool(c.get("done", false))
	text("gamefont_medium", str(c.get("title", "")), Vector2(x, y), "Left", DONE_COLOR if done else ACCENT)
	y += 26 * u
	text("gamefont_tiny", str(c.get("giver", "")) + ("   |   Done" if done else ("" if bool(c.get("open", false))
			else "   |   Not open to you yet")), Vector2(x, y), "Left", DIM)
	y += 20 * u
	for line in _wrap("gamefont_tiny", str(c.get("summary", "")), rect.size.x):
		text("gamefont_tiny", line, Vector2(x, y), "Left", TEXT)
		y += line_h
	y += 8 * u
	text("gamefont_small", "Collect", Vector2(x, y), "Left", ACCENT)
	y += 22 * u
	var steps: Array = c.get("steps", [])
	var counts: PackedInt32Array = c.get("counts", PackedInt32Array())
	var needs: PackedInt32Array = c.get("needs", PackedInt32Array())
	for i in steps.size():
		var need := needs[i] if i < needs.size() else 1
		var have := counts[i] if i < counts.size() else 0
		var got := have >= need
		var label := ("[x] " if got else "[ ] ") + str(steps[i])
		if need > 1 and not got:
			label += "  (%d/%d)" % [have, need]
		for line in _wrap("gamefont_tiny", label, rect.size.x - 10 * u):
			text("gamefont_tiny", line, Vector2(x + 6 * u, y), "Left", DONE_COLOR if got else TEXT)
			y += line_h
		if y > rect.end.y - 70 * u:
			break
	y += 8 * u
	text("gamefont_small", "Reward", Vector2(x, y), "Left", ACCENT)
	y += 22 * u
	var reward := PackedStringArray()
	if int(c.get("credits", 0)) > 0:
		reward.append("%d Credits" % int(c["credits"]))
	if int(c.get("experience", 0)) > 0:
		reward.append("%d XP" % int(c["experience"]))
	reward.append_array(counted_names(Array(c.get("items", [])).map(func(item) -> String: return _item_name(str(item)))))
	for line in c.get("standing", PackedStringArray()):
		reward.append(str(line))  # standing, a badge
	for line in _wrap("gamefont_tiny", ", ".join(reward) if not reward.is_empty() else "None", rect.size.x):
		text("gamefont_tiny", line, Vector2(x, y), "Left", TEXT)
		y += line_h


# The war's four sides (client.get_reputation()'s ids, core::playable_factions)
# as their quartermasters name them, two eras side by side.
const WAR_FACTIONS := [["rebellion", "Rebel Alliance"], ["empire", "Galactic Empire"],
		["republic", "Galactic Republic"], ["separatists", "Separatists (CIS)"]]


const STANDING_STEP := 20.0  # units: the Standing tab scrolls by these (the wheel, two)
const CITY_NOTE := "Town quests, missions, terminal jobs, Sabacc emblems and the casinos earn it; each town's quartermaster sells blueprints by it."


# The war's sides first (battles and faction missions move them; their
# quartermasters sell by them), two to a row; then each guild faction: its
# name, your rank in it (if it gives ranks), your standing and how far to
# the next, and what it is; then city reputation (bug report 235): each town
# you have any standing with and the one you stand in, by planet, two to a
# row. It scrolls when it runs past the frame: laid out once unseen for its
# height, then drawn scrolled.
func _paint_standing(rect: Rect2) -> void:
	draw_rect(rect, ui(Color(0.04, 0.06, 0.09, 0.6)))
	var step := STANDING_STEP * u
	var shown := maxi(1, floori((rect.size.y - 8 * u) / step))
	var top := rect.position.y + 10 * u
	_view = Rect2()  # (nothing drawn: measuring)
	var steps := ceili((_layout_standing(rect, top) - rect.position.y) / step)
	_standing_most = maxi(0, steps - shown)
	_scroll = clampi(_scroll, 0, _standing_most)
	_view = rect.grow_individual(0, -4 * u, 0, -4 * u)
	_layout_standing(rect, top - _scroll * step)
	scrollbar(Rect2(rect.end.x - 10 * u, rect.position.y + 4 * u, 7 * u, rect.size.y - 8 * u), "_scroll", shown, steps)


# The Standing tab from `y` down, drawn where it's inside _view: where it ends.
func _layout_standing(rect: Rect2, y: float) -> float:
	var lh: float = art.line_height("gamefont_tiny", u) + 2 * u
	var left := rect.position.x + 12 * u
	var width := rect.size.x - 28 * u  # (the scrollbar's room at the right)
	var col_w := (width - 12 * u) * 0.5
	for i in WAR_FACTIONS.size():
		var f: Array = WAR_FACTIONS[i]
		var cx := left + (i % 2) * (col_w + 12 * u)
		_paint_standing_cell(str(f[1]), int(reputation.get(str(f[0]), 0)), Vector2(cx, y + (i / 2) * 44 * u))
	y += 2 * 44 * u + 2 * u
	_put("gamefont_tiny", "Battles, faction missions and the war's quests move these; each side's quartermaster sells by it.",
			Vector2(left, y), "Left", DIM)
	y += lh + 6 * u
	_fill(Rect2(left, y, width, maxf(1.0, u)), ui(Color(0.3, 0.36, 0.5, 0.6)))
	y += 10 * u
	for g: Dictionary in groups:
		var id := str(g.get("id", ""))
		var info := standing_of(int(reputation.get("group:" + id, 0)))
		var ranks: PackedStringArray = g.get("ranks", PackedStringArray())
		var rank := int(reputation.get("rank:" + id, 0))
		_put("gamefont_small", str(g.get("name", id)), Vector2(left, y), "Left", ACCENT)
		if rank > 0 and rank <= ranks.size():
			_put("gamefont_tiny", ranks[rank - 1], Vector2(left + width, y + 2 * u), "Right", DONE_COLOR)
		y += 20 * u
		var bar := Rect2(left, y + 3 * u, 220 * u, 8 * u)
		_fill(bar, ui(Color(0.12, 0.16, 0.2, 0.85)))
		_fill(Rect2(bar.position, Vector2(bar.size.x * float(info["frac"]), bar.size.y)), ui(ACCENT))
		_put("gamefont_tiny", "%s  %d / %d" % [info["tier"], int(info["val"]), int(info["next_v"])],
				Vector2(bar.end.x + 10 * u, y), "Left", TEXT)
		y += 16 * u
		for line in _wrap("gamefont_tiny", str(g.get("description", "")), width):
			_put("gamefont_tiny", line, Vector2(left, y), "Left", DIM)
			y += lh
		y += 10 * u
	# City reputation: its towns by planet, the one you stand in even at none.
	_fill(Rect2(left, y, width, maxf(1.0, u)), ui(Color(0.3, 0.36, 0.5, 0.6)))
	y += 10 * u
	_put("gamefont_small", "City Reputation", Vector2(left, y), "Left", ACCENT)
	y += 22 * u
	for line in _wrap("gamefont_tiny", CITY_NOTE, width):
		_put("gamefont_tiny", line, Vector2(left, y), "Left", DIM)
		y += lh
	y += 6 * u
	var here := CityTowns.town_here(planet_bake, player_position)
	var cities := CityTowns.rows(reputation, here)
	if cities.is_empty():
		_put("gamefont_tiny", "None yet.", Vector2(left, y), "Left", DIM)
		y += lh
	var planet := ""
	var col := 0
	for i in cities.size():
		var c: Dictionary = cities[i]
		var p := str(c["planet"])
		if i == 0 or p != planet:
			if col == 1:
				y += 44 * u  # (the last planet's odd town's row)
			col = 0
			planet = p
			_put("gamefont_tiny", p if p != "" else "Elsewhere", Vector2(left, y), "Left", TEXT)
			y += lh + 4 * u
		var at := Vector2(left + col * (col_w + 12 * u), y)
		var is_here := bool(c["here"])
		if is_here:
			_put("gamefont_tiny", "You are here", Vector2(at.x + col_w, at.y + 2 * u), "Right", DONE_COLOR)
		_paint_standing_cell(fit_text("gamefont_small", str(c["name"]), col_w - (80.0 if is_here else 0.0) * u),
				int(c["value"]), at)
		col += 1
		if col == 2:
			col = 0
			y += 44 * u
	if col == 1:
		y += 44 * u
	return y + 10 * u


# A war side's or a town's standing, at `at`: its name, the bar, and the tier
# with how far to the next.
func _paint_standing_cell(title: String, value: int, at: Vector2) -> void:
	var info := standing_of(value)
	_put("gamefont_small", title, at, "Left", ACCENT)
	var bar := Rect2(at.x, at.y + 23 * u, 150 * u, 8 * u)
	_fill(bar, ui(Color(0.12, 0.16, 0.2, 0.85)))
	_fill(Rect2(bar.position, Vector2(bar.size.x * float(info["frac"]), bar.size.y)), ui(ACCENT))
	_put("gamefont_tiny", "%s  %d / %d" % [info["tier"], int(info["val"]), int(info["next_v"])],
			Vector2(bar.end.x + 10 * u, at.y + 20 * u), "Left", TEXT)


# Standing's text and fills, drawn only where they're wholly inside its
# visible area (_view): scrolled past, they're left out (and with no area,
# all are: measuring).
func _put(font: String, value: String, at: Vector2, align := "Left", color := TEXT) -> void:
	if _view.size.y > 0.0 and at.y >= _view.position.y - 0.5 and at.y + art.line_height(font, u) <= _view.end.y + 0.5:
		text(font, value, at, align, color)


func _fill(r: Rect2, color: Color) -> void:
	if _view.size.y > 0.0 and r.position.y >= _view.position.y - 0.5 and r.end.y <= _view.end.y + 0.5:
		draw_rect(r, color)


# Medal levels' colors (Green, Veteran, Elite, Legendary).
const LEVEL_COLORS := {"Green": Color(0.6, 0.66, 0.78), "Veteran": Color(0.85, 0.9, 1.0),
		"Elite": Color(0.45, 0.85, 0.5), "Legendary": Color(1.0, 0.8, 0.35)}


# Your career, laid out as Battlefront II's career screen: three columns of
# figures (battles, combat, your character), then the Career Medals in its
# two columns (five and four), each with the times earned and its level, and
# under them what the hovered (or clicked) medal takes and gives.
func _paint_statistics(rect: Rect2) -> void:
	draw_rect(rect, ui(Color(0.04, 0.06, 0.09, 0.6)))
	var stats: Dictionary = career.get("stats", {})
	var n := func(key: String) -> int: return int(stats.get(key, 0))
	var kills: int = n.call("kills")
	var deaths: int = n.call("deaths")
	var matches: int = n.call("matches")
	var finished: int = n.call("wins") + n.call("losses") + n.call("draws")
	var favorite := "-"
	var most := 0
	for key: String in stats:
		if key.begins_with("weapon.") and int(stats[key]) > most:
			most = int(stats[key])
			favorite = _item_name(key.substr(7))
	var columns := [
		["Battles", [["Battles fought", str(matches)], ["Victories", str(n.call("wins"))],
				["Defeats", str(n.call("losses"))], ["Draws", str(n.call("draws"))],
				["Left early", str(n.call("left"))],
				["Win rate", "%d%%" % roundi(100.0 * n.call("wins") / finished) if finished > 0 else "-"],
				["Captures", str(n.call("captures"))], ["Favorite weapon", favorite]]],
		["Combat", [["Kills", str(kills)], ["Deaths", str(deaths)],
				["Kill/Death ratio", "%.2f" % (float(kills) / deaths) if deaths > 0 else str(kills)],
				["Head shots", str(n.call("headshots"))], ["Vehicles destroyed", str(n.call("vehicles"))],
				["Battle points", str(n.call("points"))], ["Killing spree", str(n.call("best_streak"))],
				["Most points in a life", str(n.call("best_points"))]]],
		["Character", [["Combat level", str(int(character_stats.get("combat_level", 1)))],
				# Against NPCs (combat_level_bonus, /help combat): dealt x it, taken / it.
				["Against NPCs", "x%.2f dealt, %d%% taken" % [float(character_stats.get("npc_bonus", 1.0)),
						roundi(100.0 / maxf(1.0, float(character_stats.get("npc_bonus", 1.0))))]],
				["Experience", _count(int(character_stats.get("experience", 0)))],
				["Credits", _count(int(character_stats.get("credits", 0)))],
				["Bank", _count(int(character_stats.get("bank", 0)))],
				["Faction points", _count(int(character_stats.get("faction_points", 0)))],
				["Items owned", str(int(character_stats.get("items", 0)))],
				["Quests completed", str(completed.size())],
				["Professions", "%d (%s XP)" % [int(character_stats.get("professions", 0)),
						_count(int(character_stats.get("profession_xp", 0)))]]]],
	]
	var lh: float = art.line_height("gamefont_tiny", u) + 3 * u
	var col_w := (rect.size.x - 24 * u) / 3.0
	var top := rect.position.y + 10 * u
	for c in columns.size():
		var cx := rect.position.x + 12 * u + c * col_w
		text("gamefont_small", str(columns[c][0]), Vector2(cx, top), "Left", ACCENT)
		var ry := top + 24 * u
		for row: Array in columns[c][1]:
			text("gamefont_tiny", str(row[0]), Vector2(cx, ry), "Left", DIM)
			text("gamefont_tiny", _fit(str(row[1]), col_w * 0.45), Vector2(cx + col_w - 16 * u, ry), "Right", TEXT)
			ry += lh
	var y := top + 24 * u + 8 * lh + 8 * u
	draw_rect(Rect2(rect.position.x + 12 * u, y, rect.size.x - 24 * u, maxf(1.0, u)), ui(Color(0.3, 0.36, 0.5, 0.6)))
	y += 10 * u
	text("gamefont_small", "Career Medals (%d)" % n.call("medals"), Vector2(rect.position.x + 12 * u, y), "Left", ACCENT)
	y += 26 * u
	var medals: Array = career.get("medals", [])
	var half := (rect.size.x - 36 * u) * 0.5
	var row_h := 22.0 * u
	var shown := _medal
	for i in medals.size():
		var m: Dictionary = medals[i]
		var col := 0 if i < 5 else 1
		var row := Rect2(rect.position.x + 12 * u + col * (half + 12 * u), y + (i if i < 5 else i - 5) * row_h,
				half, row_h - 3 * u)
		var id := "medal:%d" % i
		if _hover == id:
			shown = i
		draw_rect(row, Color(0.25, 0.32, 0.45, 0.55) if i == _medal else (Color(0.18, 0.22, 0.3, 0.4)
				if _hover == id else Color(0.1, 0.13, 0.18, 0.4)))
		region(row, id)
		var level := str(m.get("level", "Green"))
		var tone: Color = LEVEL_COLORS.get(level, TEXT)
		text("gamefont_tiny", str(m.get("name", "")), row.position + Vector2(8, 3) * u, "Left", tone)
		text("gamefont_tiny", "x%d" % int(m.get("times", 0)), row.position + Vector2(row.size.x * 0.55, 3 * u),
				"Right", TEXT)
		text("gamefont_tiny", level, row.position + Vector2(row.size.x - 8 * u, 3 * u), "Right", tone)
	if medals.is_empty():
		return
	# The medal described: what earns it, what it gives, how far to its next level.
	var m: Dictionary = medals[clampi(shown, 0, medals.size() - 1)]
	var info_y := y + 5 * row_h + 6 * u
	var gives := ("Its award, the %s, is sold by your faction's quartermaster." % str(m.get("award", ""))
			if bool(m.get("weapon", false)) else "")
	var next := int(m.get("next", 0))
	var progress := ("Earned %d times: %d more for the next level." % [int(m.get("times", 0)), next - int(m.get("times", 0))]
			if next > 0 else "Earned %d times: Legendary." % int(m.get("times", 0)))
	var line := "%s: %s. %s %s" % [str(m.get("name", "")), str(m.get("how", "")), gives, progress]
	for l in _wrap("gamefont_tiny", line, rect.size.x - 24 * u):
		if info_y > rect.end.y - lh:
			break
		text("gamefont_tiny", l, Vector2(rect.position.x + 12 * u, info_y), "Left", TEXT)
		info_y += lh


# A count with thousands separators (12,500).
static func _count(value: int) -> String:
	var digits := str(absi(value))
	var out := ""
	while digits.length() > 3:
		out = "," + digits.right(3) + out
		digits = digits.left(digits.length() - 3)
	return ("-" if value < 0 else "") + digits + out


# A standing's tier (the seven, as the quartermasters show them), the next
# tier's threshold, and how far toward it.
static func standing_of(value: int) -> Dictionary:
	var tiers: Array = QuartermasterScreen.REP_THRESHOLDS
	var idx := 0
	for i in tiers.size():
		if value >= int(tiers[i][1]):
			idx = i
	var floor_v := int(tiers[idx][1])
	var next_v := int(tiers[idx + 1][1]) if idx + 1 < tiers.size() else 42999
	return {"val": value, "tier": str(tiers[idx][0]), "next_v": next_v,
			"frac": clampf(float(value - floor_v) / maxf(1.0, float(next_v - floor_v)), 0.0, 1.0)}


# A quest's level against yours: grey when trivial (10 or more below), green
# well below, white about even, yellow a little above, red well above.
static func level_color(level: int, mine: int) -> Color:
	var gap := level - mine
	if gap <= -10:
		return Color(0.55, 0.55, 0.58)
	if gap <= -3:
		return Color(0.45, 0.85, 0.5)
	if gap <= 1:
		return Color(0.92, 0.94, 1.0)
	if gap <= 4:
		return Color(1.0, 0.85, 0.3)
	return Color(1.0, 0.35, 0.3)


func _fit(value: String, width: float) -> String:
	if art.text_width("gamefont_tiny", value, u) <= width:
		return value
	while value.length() > 1 and art.text_width("gamefont_tiny", value + "...", u) > width:
		value = value.substr(0, value.length() - 1)
	return value + "..."


# Step `index` of `quest` as shown in the log, its list and the HUD's tracker
# (bug report 183). A mission terminal's lair or camp step says where the
# place is from where you stand now, "(1.2 km north-east)", from the quest's
# waypoint and `own`, updating as you move. The server once baked one into
# the text, measured from the town when the mission was offered, which never
# changed: any such text (an older server's) is taken out first.
static func step_label(quest: Dictionary, index: int, own: Vector3) -> String:
	var steps: Array = quest.get("steps", [])
	if index < 0 or index >= steps.size():
		return ""
	var label := strip_direction(str(steps[index]))
	var id := str(quest.get("id", ""))
	var located := id.begins_with("mission:lair:") or id.begins_with("mission:camp:")
	# The waypoint is the current step's (an offer's: its first).
	if located and quest.has("waypoint") and not bool(quest.get("choosing", false)) \
			and index == int(quest.get("step", 0)):
		var at: Vector3 = quest["waypoint"]
		label += " (" + describe_direction(own, at) + ")"
	return label


# `text` without a "(1.2 km north-east)" or "(470 m south)" in it.
static func strip_direction(text: String) -> String:
	if not text.contains(" m ") and not text.contains(" km "):
		return text  # (most steps: the list asks for each row every frame)
	if _direction_re == null:
		_direction_re = RegEx.create_from_string(" ?\\((\\d+ m|\\d+(\\.\\d+)? km) (north|south|east|west)(-(east|west))?\\)")
	return _direction_re.sub(text, "", true)


# "1.2 km north-east", from `from` to `to`, as the server words it
# (describe_direction in quest.cpp; +z is north, -x is east).
static func describe_direction(from: Vector3, to: Vector3) -> String:
	var east := -(to.x - from.x)
	var north := to.z - from.z
	var meters := Vector2(east, north).length()
	var bearing := rad_to_deg(atan2(east, north))
	if bearing < 0.0:
		bearing += 360.0
	var names := ["north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"]
	var direction: String = names[roundi(bearing / 45.0) % 8]
	if meters < 1000.0:
		return "%d m %s" % [roundi(meters / 10.0) * 10, direction]
	return "%.1f km %s" % [meters / 1000.0, direction]


func _paint_detail(quest: Dictionary, rect: Rect2) -> void:
	var x := rect.position.x
	var y := rect.position.y
	text("gamefont_medium", str(quest.get("title", "")), Vector2(x, y), "Left", ACCENT)
	text("gamefont_small", "Level %d" % int(quest.get("level", 1)), Vector2(rect.end.x, y + 4 * u), "Right",
			level_color(int(quest.get("level", 1)), combat_level))
	y += 26 * u
	var quest_line := str(quest.get("line", ""))
	if QuestLines.has_emblem(quest_line):
		# Its questline: the emblem and the line's name, in its color.
		QuestLines.draw(art, self, quest_line, Rect2(Vector2(x, y - 1 * u), Vector2(16, 16) * u))
		text("gamefont_tiny", QuestLines.name_of(quest_line), Vector2(x + 22 * u, y), "Left", QuestLines.tint_of(quest_line))
		y += 20 * u
	var giver := str(quest.get("giver", ""))
	var where := ""
	if quest.has("waypoint"):
		var at: Vector3 = quest["waypoint"]
		where = "   |   %s" % _distance(Vector2(at.x - player_position.x, at.z - player_position.z).length())
	if giver != "":
		text("gamefont_tiny", "From: " + giver + where, Vector2(x, y), "Left", DIM)
		y += 20 * u
	var line_h: float = art.line_height("gamefont_tiny", u) + 2 * u
	for line in _wrap("gamefont_tiny", str(quest.get("summary", "")), rect.size.x):
		text("gamefont_tiny", line, Vector2(x, y), "Left", TEXT)
		y += line_h
	y += 10 * u
	text("gamefont_small", "Steps", Vector2(x, y), "Left", ACCENT)
	y += 22 * u
	var steps: Array = quest.get("steps", [])
	var current := int(quest.get("step", 0)) if mode == "log" else -1
	for i in steps.size():
		var done := mode == "log" and i < current
		var label := step_label(quest, i, player_position)
		if mode == "log" and i == current and int(quest.get("needed", 0)) > 1:
			label += "  (%d/%d)" % [int(quest.get("count", 0)), int(quest.get("needed", 0))]
		var color := DONE_COLOR if done else (TEXT if mode == "offers" or i == current else DIM)
		var bullet := "[x] " if done else ("[ ] " if mode == "log" else "%d. " % (i + 1))
		for line in _wrap("gamefont_tiny", bullet + label, rect.size.x - 10 * u):
			text("gamefont_tiny", line, Vector2(x + 6 * u, y), "Left", color)
			y += line_h
	y += 10 * u
	text("gamefont_small", "Reward", Vector2(x, y), "Left", ACCENT)
	y += 22 * u
	var reward := PackedStringArray()
	if int(quest.get("credits", 0)) > 0:
		reward.append("%d Credits" % int(quest["credits"]))
	if int(quest.get("experience", 0)) > 0:
		reward.append("%d XP" % int(quest["experience"]))
	if int(quest.get("faction_points", 0)) > 0:
		reward.append("%d Faction Points" % int(quest["faction_points"]))
	reward.append_array(counted_names(Array(quest.get("items", [])).map(func(item) -> String: return _item_name(str(item)))))
	for line in quest.get("standing", PackedStringArray()):
		reward.append(str(line))  # standing, ranks, a blessing
	var choices: Array = Array(quest.get("choices", PackedStringArray()))
	var choosing := mode == "log" and bool(quest.get("choosing", false))
	if not reward.is_empty() or choices.is_empty():
		for line in _wrap("gamefont_tiny", ", ".join(reward) if not reward.is_empty() else "None", rect.size.x):
			text("gamefont_tiny", line, Vector2(x, y), "Left", TEXT)
			y += line_h
	if not choices.is_empty():
		# One of these, chosen when the quest is done.
		text("gamefont_tiny", "Choose your reward:" if choosing else ("And one of:" if not reward.is_empty()
				else "One of:"), Vector2(x, y), "Left", ACCENT if choosing else DIM)
		y += line_h + 2 * u
		var col_w := (rect.size.x - 8 * u) * 0.5
		for i in choices.size():
			var cell := Rect2(x + (i % 2) * (col_w + 8 * u), y + (i >> 1) * 28 * u, col_w, 24 * u)
			draw_rect(cell, ui(Color(0.1, 0.13, 0.18, 0.5)))
			text("gamefont_tiny", _fit(_item_name(str(choices[i])), col_w - 16 * u), cell.position + Vector2(8, 5) * u,
					"Left", TEXT)
		y += ceili(choices.size() / 2.0) * 28 * u

	var buttons_y := rect.end.y - 30 * u
	var id := str(quest.get("id", ""))
	var skippable := mode == "log" and bool(quest.get("can_skip", false)) and not choosing
	if skippable:
		var skip_to := str(quest.get("skip_to", ""))
		var note := ("Skipping it takes on %s instead." % skip_to) if skip_to != "" else "Skipping it passes the step."
		text("gamefont_tiny", _fit("Space battles can be skipped for now. " + note, rect.size.x),
				Vector2(x, buttons_y - 20 * u), "Left", DIM)
	if mode == "offers":
		button(Rect2(rect.end.x - 140 * u, buttons_y, 140 * u, 30 * u), "Accept", "accept:" + id, false, true)
		var mark := str(quest.get("bounty_target", ""))
		if mark != "":
			# Anyone at the terminal may add to a player's bounty: whoever collects it gets it.
			text("gamefont_tiny", _fit("Put credits on %s's head: theirs who collects it." % mark, rect.size.x),
					Vector2(x, buttons_y - 20 * u), "Left", DIM)
			for i in POSTED_AMOUNTS.size():
				var amount: int = POSTED_AMOUNTS[i]
				button(Rect2(x + i * 128 * u, buttons_y, 120 * u, 30 * u), "Post %d" % amount, "post:%d:%s" % [amount, mark])
	else:
		var is_tracked := id == tracked
		button(Rect2(x, buttons_y, 130 * u, 30 * u), "Tracked" if is_tracked else "Track", "track:" + id, is_tracked)
		if skippable:
			var sure := _confirm_skip == id
			button(Rect2(x + 138 * u, buttons_y, 150 * u, 30 * u), "Confirm Skip" if sure else "Skip Battle",
					"skip:" + id, sure)
		if choosing:
			button(Rect2(rect.end.x - 170 * u, buttons_y, 170 * u, 30 * u), "Choose Reward", "choose:" + id, false, true)
		else:
			var confirming := _confirm_abandon == id
			button(Rect2(rect.end.x - 170 * u, buttons_y, 170 * u, 30 * u),
					"Confirm Abandon" if confirming else "Abandon", "abandon:" + id, confirming)


# The log's empty list: what to do, or that the filtered line has none.
func _empty_log_text() -> String:
	if _filter == "all":
		return ("No active quests. Look for people with a marker over their heads, or a mission terminal."
				if _tab == "active" else "Nothing finished yet.")
	var which := "other" if _filter == "other" else QuestLines.name_of(_filter)
	return "No %s quests %s." % [which, "under way" if _tab == "active" else "finished yet"]


func _distance(meters: float) -> String:
	return "%d m" % roundi(meters) if meters < 1000 else "%.1f km" % (meters / 1000.0)


func _on_click(id: String, _at: Vector2) -> void:
	if id == "close":
		closed.emit()
	elif id.begins_with("filter:"):
		_filter = id.substr(7)
		_selected = 0
		_scroll = 0
		_confirm_abandon = ""
	elif id.begins_with("tab:"):
		_tab = id.substr(4)
		_selected = 0
		_scroll = 0
		_confirm_abandon = ""
	elif id.begins_with("medal:"):
		_medal = int(id.substr(6))
	elif id.begins_with("row:"):
		_selected = int(id.substr(4))
		_confirm_abandon = ""
		_confirm_skip = ""
	elif id.begins_with("skip:"):
		var skipped := id.substr(5)
		if _confirm_skip == skipped:
			_confirm_skip = ""
			quest_skipped.emit(skipped)
		else:
			_confirm_skip = skipped
	elif id.begins_with("choose:"):
		choice_requested.emit(id.substr(7))
	elif id.begins_with("accept:"):
		quest_accepted.emit(id.substr(7))
	elif id.begins_with("post:"):
		var parts := id.split(":", true, 2)
		bounty_posted.emit(parts[2], int(parts[1]))
	elif id.begins_with("track:"):
		quest_tracked.emit(id.substr(6))
	elif id.begins_with("abandon:"):
		var quest_id := id.substr(8)
		if _confirm_abandon == quest_id:
			_confirm_abandon = ""
			quest_abandoned.emit(quest_id)
		else:
			_confirm_abandon = quest_id
	queue_redraw()
