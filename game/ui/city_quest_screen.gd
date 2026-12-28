# A City Quest Terminal in a player city (docs/HOUSING.md, H12), in
# Battlefront II's frame. The board: the city's quests, the newest first
# (left), and the one picked (right): its words, steps and reward, taken
# with a click, handed in here when it asks for items, taken down by its
# author. A citizen writes one (Write a quest): a title, words, up to four
# steps (bring, hunt, go to, visit, craft), the reward each time it's done,
# how many times, the standing it asks for, and up to one item a time from
# what they carry, all held by the terminal until it's paid out. The server
# keeps it (SwbfoClient.city_quest_request): it asks again every 3 s while
# open, and closes if you walk off.
#
#   screen.open_terminal(client, structure, piece, name)
#   screen.step(client, delta)   # each frame while open
#   screen.catalog = [...]       # item defs, for names
#   screen.waypoint = {...}      # your own map waypoint ({position, name}), for a step's place
extends "res://ui/bf2_screen.gd"

signal closed
signal waypoint_requested(position: Vector3, name: String)

const ItemTooltip = preload("res://ui/item_tooltip.gd")

const OPEN := 0
const POST := 1
const WITHDRAW := 2
const ACCEPT := 3
const HAND_IN := 4
# CityQuestStepKind's order.
const BRING := 0
const HUNT := 1
const GO_TO := 2
const VISIT := 3
const CRAFT := 4
const KINDS := ["Bring", "Hunt", "Go to", "Visit", "Craft"]
const TIERS := ["Hated", "Unfriendly", "Neutral", "Friendly", "Honored", "Revered", "Exalted"]
const LOWEST_ASKED := 2  # Neutral
const MOST_STEPS := 4
const MOST_TIMES := 20
const MOST_ITEMS := 10
const ROWS := 8
const ITEM_ROWS := 6
const ASK_EVERY := 3.0
const WALK_OFF := 6.0
# Standing's tiers by points (core reputation_tier).
const TIER_FROM := [-1000000000, -3000, 0, 3000, 9000, 21000, 42000]

var title := "City Quests"
var catalog: Array = []
var inventory: Array = []
var credits := 0
var board := {}        # take_city_quest_sync()'s last answer with the city's quests
var feedback := ""
var structure := 0
var piece := 0
var mode := "board"    # or "write"
var waypoint := {}
var gm := false        # a Game Master takes down anyone's (docs/GM.md)

var _client: Object = null
var _opened_at := Vector3.ZERO
var _ask_cd := 0.0
var _scroll := 0
var _scroll_items := 0
var _selected := 0     # a quest's id
var _defs := {}
# Writing one.
var _title: LineEdit
var _words: TextEdit
var _target: LineEdit  # an item's name (bring, craft), a place's (go to)
var _count: LineEdit
var _radius: LineEdit
var _credits: LineEdit
var _times: LineEdit
var _steps: Array = []  # [{kind, target, label, count, where?, radius}]
var _kind := BRING
var _choice := 0       # the creature or villager picked
var _spot := 0         # 0 none, 1 here, 2 my waypoint
var _tier := LOWEST_ASKED
var _rewards: Array = []  # inventory ids
var _posting := false     # a post asked, its answer not in


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	_title = _edit("Title", 48)
	_words = TextEdit.new()
	_words.placeholder_text = "What it's about (400 characters)"
	_words.wrap_mode = TextEdit.LINE_WRAPPING_BOUNDARY
	_words.text_changed.connect(func() -> void:
		if _words.text.length() > 400:
			_words.text = _words.text.left(400)
			_words.set_caret_column(_words.text.length()))
	add_child(_words)
	_target = _edit("", 40)
	_count = _edit("How many", 3)
	_radius = _edit("Across (m)", 3)
	_credits = _edit("Credits each time", 6)
	_times = _edit("Times", 2)


func _edit(hint: String, most: int) -> LineEdit:
	var e := LineEdit.new()
	e.placeholder_text = hint
	e.max_length = most
	add_child(e)
	return e


func open_terminal(client: Object, structure_id: int, piece_id: int, name: String) -> void:
	_client = client
	structure = structure_id
	piece = piece_id
	title = name
	board = {}
	mode = "board"
	feedback = "Opening..."
	_scroll = 0
	_selected = 0
	_reset_form()
	_opened_at = client.get_presented()["position"] if client.is_spawned() else Vector3.ZERO
	_ask(OPEN)
	visible = true
	queue_redraw()


func close_screen() -> void:
	visible = false
	_client = null


func is_typing() -> bool:
	for e: Control in [_title, _words, _target, _count, _radius, _credits, _times]:
		if e.has_focus():
			return true
	return false


func _reset_form() -> void:
	for e: Control in [_title, _target, _count, _radius, _credits, _times]:
		(e as LineEdit).text = ""
	_words.text = ""
	_steps = []
	_kind = BRING
	_choice = 0
	_spot = 0
	_tier = LOWEST_ASKED
	_rewards = []
	_scroll_items = 0


func _ask(action: int, extra := {}) -> void:
	if _client == null:
		return
	var request := {"structure": structure, "piece": piece, "action": action}
	request.merge(extra, true)
	_client.city_quest_request(request)
	_ask_cd = ASK_EVERY


# Each frame while open (hub_ui): its answers, a fresh look every 3 s.
func step(client: Object, delta: float) -> void:
	if not visible or client == null:
		return
	_client = client
	var sync: Dictionary = _client.take_city_quest_sync()
	if not sync.is_empty() and int(sync.get("piece", 0)) == piece:
		if str(sync.get("city", "")) != "":
			board = sync
			title = "%s Quests" % str(sync["city"])
		if str(sync.get("message", "")) != "" or not bool(sync.get("ok", false)):
			feedback = str(sync.get("message", ""))
		elif feedback == "Opening...":
			feedback = ""
		if _posting:
			_posting = false
			if bool(sync.get("ok", false)):
				mode = "board"  # (posted: it's on the board now)
				_reset_form()
		queue_redraw()
	inventory = _client.get_inventory()
	var status: Dictionary = _client.get_player_status()
	credits = int(status.get("credits", credits))
	gm = bool(status.get("gm", false))
	_ask_cd -= delta
	if _ask_cd <= 0.0:
		_ask(OPEN)
	if _client.is_spawned():
		var own: Vector3 = _client.get_presented()["position"]
		if own.distance_to(_opened_at) > WALK_OFF:
			closed.emit()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed \
			and (event as InputEventMouseButton).button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
		var step := -1 if (event as InputEventMouseButton).button_index == MOUSE_BUTTON_WHEEL_UP else 1
		if mode == "write":
			_scroll_items = maxi(0, _scroll_items + step)
		else:
			_scroll = maxi(0, _scroll + step)
		queue_redraw()
		accept_event()
		return
	super._gui_input(event)


func _lookup() -> void:
	if _defs.size() != catalog.size():
		_defs.clear()
		for d: Dictionary in catalog:
			_defs[str(d.get("id", ""))] = d


func _name_of(item: Dictionary) -> String:
	var custom := str(item.get("custom_name", ""))
	if custom != "":
		return custom
	var name := ItemTooltip.item_name(_defs.get(str(item.get("def_id", "")), {}), item)
	var quantity := int(item.get("quantity", 1))
	return name if quantity <= 1 else "%s x%d" % [name, quantity]


static func tier_of(points: int) -> int:
	var t := 0
	for i in TIER_FROM.size():
		if points >= int(TIER_FROM[i]):
			t = i
	return t


static func step_line(s: Dictionary) -> String:
	var n := int(s.get("count", 1))
	var label := str(s.get("label", ""))
	match int(s.get("kind", 0)):
		BRING:
			return "Bring %s%s here" % [label, " x%d" % n if n > 1 else ""]
		HUNT:
			return "Hunt %s %s%s" % [n, label, " near a marked place" if s.has("where") else ""]
		GO_TO:
			return "Go to %s" % (label if label != "" else "a marked place")
		VISIT:
			return "Visit %s" % label
		CRAFT:
			return "Craft %s%s" % [label, " x%d" % n if n > 1 else ""]
	return label


func _reward_line(q: Dictionary) -> String:
	var parts: Array = []
	if int(q.get("credits", 0)) > 0:
		parts.append("%d Cr" % int(q["credits"]))
	var items: Array = q.get("items", [])
	if not items.is_empty():
		parts.append(_name_of(items[0]) + (" (and %d more, one each time)" % (items.size() - 1) if items.size() > 1 else ""))
	return ", ".join(parts) if not parts.is_empty() else "Nothing"


func _quest(id: int) -> Dictionary:
	for q: Dictionary in board.get("quests", []):
		if int(q["id"]) == id:
			return q
	return {}


func _paint() -> void:
	_lookup()
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := centered(900, 520, Vector2(0, 10))
	text("gamefont_large", title, Vector2(size.x * 0.5, box.position.y - 42 * u), "Center", ACCENT)
	draw_rect(box, ui(Color(0.04, 0.05, 0.07, 0.92)))
	frame(box)
	button(Rect2(box.end.x - 104 * u, box.position.y + 10 * u, 88 * u, 26 * u), "Close", "close", false, true)
	var writing := mode == "write"
	for e: Control in [_title, _words, _target, _count, _radius, _credits, _times]:
		e.visible = false
	if writing:
		_paint_write(box)
	else:
		_paint_board(box)
	if feedback != "":
		feedback_text("gamefont_small", feedback, Vector2(box.get_center().x, box.end.y - 26 * u), "Center", ACCENT, box.size.x - 24 * u)


func _paint_board(box: Rect2) -> void:
	var half := (box.size.x - 54 * u) * 0.5
	var lx := box.position.x + 18 * u
	var rx := lx + half + 18 * u
	var y := box.position.y + 14 * u
	var standing := int(board.get("standing", 0))
	text("gamefont_small", "Your standing: %s (%d)" % [TIERS[tier_of(standing)], standing], Vector2(lx, y + 4 * u), "Left", TEXT)
	text("gamefont_tiny", "%d more pay experience today" % int(board.get("xp_left", 0)), Vector2(box.end.x - 116 * u, y + 7 * u),
			"Right", DIM, 0.9)
	y += 34 * u
	var quests: Array = board.get("quests", [])
	if _selected == 0 and not quests.is_empty():
		_selected = int(quests[0]["id"])
	var row_h := 40.0 * u
	_scroll = clampi(_scroll, 0, maxi(0, quests.size() - ROWS))
	if quests.is_empty() and not board.is_empty():
		text("gamefont_small", "No quests are up.", Vector2(lx + half * 0.5, y + 40 * u), "Center", DIM)
	for i in mini(ROWS, quests.size() - _scroll):
		var q: Dictionary = quests[_scroll + i]
		var qid := int(q["id"])
		var rect := Rect2(lx, y + i * (row_h + 2 * u), half, row_h)
		var lit := qid == _selected or _hover == "pick:%d" % qid
		draw_rect(rect, ui(Color(0.2, 0.25, 0.35, 0.6) if lit else Color(0.1, 0.13, 0.18, 0.4)))
		text("gamefont_tiny", fit_text("gamefont_tiny", str(q["title"]), half - 110 * u), Vector2(rect.position.x + 8 * u, rect.position.y + 5 * u),
				"Left", ACCENT if qid == _selected else TEXT)
		var tag := "Yours" if bool(q["mine"]) else "Taken" if bool(q["taken"]) else "Done" if bool(q["done"]) \
				else "%d open" % int(q["open"]) if int(q["open"]) > 0 else "Full"
		text("gamefont_tiny", tag, Vector2(rect.end.x - 8 * u, rect.position.y + 5 * u), "Right", DIM, 0.9)
		text("gamefont_tiny", fit_text("gamefont_tiny", "%s  ·  %s" % [str(q["author"]), _reward_line(q)], half - 16 * u, 0.85),
				Vector2(rect.position.x + 8 * u, rect.position.y + 22 * u), "Left", DIM, 0.85)
		region(rect, "pick:%d" % qid)
	scrollbar(Rect2(lx + half + 5 * u, y, 8 * u, ROWS * (row_h + 2 * u) - 2 * u), "_scroll", ROWS, quests.size())
	# Writing one: a citizen's.
	var by := box.end.y - 64 * u
	if bool(board.get("citizen", false)):
		var mine := int(board.get("mine_posted", 0))
		var most := int(board.get("mine_limit", 3))
		var here := int(board.get("city_posted", 0))
		var city_most := int(board.get("city_limit", 5))
		button(Rect2(lx, by, 150 * u, 26 * u), "Write a quest", "write", false, false, mine < most and here < city_most)
		text("gamefont_tiny", "Yours up: %d of %d   ·   the city's: %d of %d" % [mine, most, here, city_most],
				Vector2(lx + 160 * u, by + 6 * u), "Left", DIM, 0.9)
	# The one picked.
	var q := _quest(_selected)
	var ry := box.position.y + 48 * u
	if q.is_empty():
		return
	text("gamefont_medium", fit_text("gamefont_medium", str(q["title"]), half), Vector2(rx, ry), "Left", TEXT)
	ry += 26 * u
	var days := maxi(0, ceili((int(q.get("expires", 0)) - Time.get_unix_time_from_system()) / 86400.0))
	text("gamefont_tiny", "By %s   ·   asks %s standing   ·   %d day%s left" % [str(q["author"]),
			TIERS[clampi(int(q["tier"]), 0, TIERS.size() - 1)], days, "" if days == 1 else "s"], Vector2(rx, ry), "Left", DIM, 0.9)
	ry += 22 * u
	if str(q.get("text", "")) != "":
		ry = wrapped_text("gamefont_tiny", str(q["text"]), Vector2(rx, ry), half) + 8 * u
	var steps: Array = q.get("steps", [])
	for i in steps.size():
		text("gamefont_tiny", "%d.  %s" % [i + 1, step_line(steps[i])], Vector2(rx + 4 * u, ry), "Left", TEXT)
		ry += 18 * u
	ry += 8 * u
	text("gamefont_small", "Each time: %s" % _reward_line(q), Vector2(rx, ry), "Left", ACCENT)
	ry += 22 * u
	text("gamefont_tiny", "%d of %d still open" % [int(q["open"]), int(q["times"])], Vector2(rx, ry), "Left", DIM, 0.9)
	# What can be done with it.
	var bx := rx
	var bw := 110.0 * u
	var qid := int(q["id"])
	var row := box.end.y - 64 * u
	if bool(q["mine"]) or gm:
		button(Rect2(bx, row, bw, 26 * u), "Take down", "withdraw:%d" % qid)
	elif bool(q["taken"]):
		var brings := steps.any(func(s: Dictionary) -> bool: return int(s.get("kind", 0)) == BRING)
		button(Rect2(bx, row, bw, 26 * u), "Hand in", "hand_in", false, false, brings)
	elif not bool(q["done"]):
		button(Rect2(bx, row, bw, 26 * u), "Take it", "accept:%d" % qid, false, false, int(q["open"]) > 0)
	for s: Dictionary in steps:
		if s.has("where"):
			button(Rect2(bx + bw + 8 * u, row, bw, 26 * u), "Waypoint", "waypoint:%d" % qid)
			break


func _paint_write(box: Rect2) -> void:
	var half := (box.size.x - 54 * u) * 0.5
	var lx := box.position.x + 18 * u
	var rx := lx + half + 18 * u
	var y := box.position.y + 14 * u
	text("gamefont_medium", "Write a quest", Vector2(lx, y), "Left", TEXT)
	y += 30 * u
	_place(_title, Rect2(lx, y, half, 26 * u))
	y += 32 * u
	_words.visible = true
	_words.position = Vector2(lx, y)
	_words.size = Vector2(half, 70 * u)
	_words.add_theme_font_size_override("font_size", roundi(12 * u))
	y += 78 * u
	# Its steps.
	text("gamefont_small", "Steps (%d of %d)" % [_steps.size(), MOST_STEPS], Vector2(lx, y), "Left", TEXT)
	y += 22 * u
	for i in _steps.size():
		text("gamefont_tiny", fit_text("gamefont_tiny", "%d.  %s" % [i + 1, step_line(_steps[i])], half - 40 * u),
				Vector2(lx + 4 * u, y + 4 * u), "Left", TEXT)
		button(Rect2(lx + half - 30 * u, y, 30 * u, 22 * u), "x", "drop:%d" % i)
		y += 24 * u
	if _steps.size() < MOST_STEPS:
		y += 4 * u
		carousel_row(Rect2(lx, y, 150 * u, 26 * u), KINDS[_kind], "kind", KINDS.size())
		var fx := lx + 158 * u
		var fw := half - 158 * u
		match _kind:
			BRING, CRAFT:
				_place(_target, Rect2(fx, y, fw - 70 * u, 26 * u), "Item name")
				_place(_count, Rect2(fx + fw - 64 * u, y, 64 * u, 26 * u), "How many")
				y += 30 * u
				var found := _match_item(_target.text)
				text("gamefont_tiny", "-> " + str(found.get("name", "no item by that name")) if _target.text.strip_edges() != "" else "Type part of an item's name",
						Vector2(fx, y + 2 * u), "Left", DIM, 0.9)
			HUNT:
				var creatures: Array = board.get("creatures", [])
				var c: Dictionary = creatures[clampi(_choice, 0, creatures.size() - 1)] if not creatures.is_empty() else {}
				carousel_row(Rect2(fx, y, fw - 70 * u, 26 * u), "%s (%d)" % [str(c.get("name", "None here")), int(c.get("level", 0))] if not c.is_empty() else "None here",
						"choice", creatures.size())
				_place(_count, Rect2(fx + fw - 64 * u, y, 64 * u, 26 * u), "How many")
				y += 30 * u
				_spot_buttons(fx, y, ["Anywhere", "Near here", "Near my waypoint"])
			GO_TO:
				_place(_target, Rect2(fx, y, fw - 70 * u, 26 * u), "Place name (optional)")
				_place(_radius, Rect2(fx + fw - 64 * u, y, 64 * u, 26 * u), "Across (m)")
				y += 30 * u
				_spot_buttons(fx, y, ["", "Here", "My waypoint"])
			VISIT:
				var villagers: Array = board.get("villagers", [])
				var v: Dictionary = villagers[clampi(_choice, 0, villagers.size() - 1)] if not villagers.is_empty() else {}
				carousel_row(Rect2(fx, y, fw, 26 * u), str(v.get("name", "No villagers here")), "choice", villagers.size())
				y += 30 * u
		y += 26 * u
		button(Rect2(lx, y, 150 * u, 26 * u), "Add the step", "add")
	# The reward.
	var ry := box.position.y + 44 * u
	text("gamefont_small", "Each time it's done", Vector2(rx, ry), "Left", TEXT)
	ry += 22 * u
	text("gamefont_tiny", "Credits", Vector2(rx, ry), "Left", DIM, 0.9)
	text("gamefont_tiny", "Times it's paid (1 to %d)" % MOST_TIMES, Vector2(rx + half * 0.5 + 4 * u, ry), "Left", DIM, 0.9)
	ry += 16 * u
	_place(_credits, Rect2(rx, ry, half * 0.5 - 4 * u, 26 * u))
	_place(_times, Rect2(rx + half * 0.5 + 4 * u, ry, half * 0.5 - 4 * u, 26 * u))
	ry += 32 * u
	carousel_row(Rect2(rx, ry, half, 26 * u), "Asks %s standing" % TIERS[_tier], "tier", TIERS.size() - LOWEST_ASKED)
	ry += 34 * u
	var times := clampi(int(_times.text.strip_edges()), 1, MOST_TIMES) if _times.text.strip_edges() != "" else 1
	var most_items := mini(times, MOST_ITEMS)
	text("gamefont_small", "Items (one each time: %d of %d)" % [_rewards.size(), most_items], Vector2(rx, ry), "Left", TEXT)
	ry += 22 * u
	var carried := _carried()
	_scroll_items = clampi(_scroll_items, 0, maxi(0, carried.size() - ITEM_ROWS))
	if carried.is_empty():
		text("gamefont_tiny", "You carry nothing to give.", Vector2(rx + 8 * u, ry + 6 * u), "Left", DIM)
	for i in mini(ITEM_ROWS, carried.size() - _scroll_items):
		var item: Dictionary = carried[_scroll_items + i]
		var iid := int(item["id"])
		var chosen := _rewards.has(iid)
		var rect := Rect2(rx, ry + i * 26 * u, half, 24 * u)
		draw_rect(rect, ui(Color(0.2, 0.25, 0.35, 0.6) if chosen or _hover == "item:%d" % iid else Color(0.1, 0.13, 0.18, 0.4)))
		text("gamefont_tiny", ("[x] " if chosen else "[ ] ") + _name_of(item), Vector2(rect.position.x + 8 * u, rect.position.y + 5 * u),
				"Left", ACCENT if chosen else TEXT)
		region(rect, "item:%d" % iid)
	scrollbar(Rect2(rx + half + 5 * u, ry, 8 * u, ITEM_ROWS * 26 * u - 2 * u), "_scroll_items", ITEM_ROWS, carried.size())
	ry += ITEM_ROWS * 26 * u + 8 * u
	var each := maxi(0, int(_credits.text.strip_edges())) if _credits.text.strip_edges() != "" else 0
	var cost := each * times
	text("gamefont_tiny", "Held until it's paid out: %d Cr (you have %d)%s" % [cost, credits,
			", and %d item%s" % [_rewards.size(), "" if _rewards.size() == 1 else "s"] if not _rewards.is_empty() else ""],
			Vector2(rx, ry), "Left", ACCENT if cost <= credits else Color(1.0, 0.55, 0.45), 0.9)
	var row := box.end.y - 64 * u
	button(Rect2(rx, row, 120 * u, 26 * u), "Post it", "post", false, false, not _steps.is_empty() and _title.text.strip_edges() != "")
	button(Rect2(rx + 128 * u, row, 120 * u, 26 * u), "Back", "back")


func _place(edit: LineEdit, rect: Rect2, hint := "") -> void:
	edit.visible = true
	edit.position = rect.position
	edit.size = rect.size
	if hint != "":
		edit.placeholder_text = hint
	var font: Font = art.godot_font("gamefont_small") if art != null else null
	if font != null:
		if not edit.has_theme_font_override("font"):
			edit.add_theme_font_override("font", font)
		edit.add_theme_font_size_override("font_size", roundi(art.line_height("gamefont_small", u)))
	else:
		edit.add_theme_font_size_override("font_size", roundi(13 * u))


func _spot_buttons(x: float, y: float, labels: Array) -> void:
	var w := 104.0 * u
	var shown := 0
	for i in labels.size():
		if str(labels[i]) == "":
			continue
		var usable: bool = i != 2 or not waypoint.is_empty()
		button(Rect2(x + shown * (w + 4 * u), y, w, 22 * u), str(labels[i]), "spot:%d" % i, _spot == i, false, usable)
		shown += 1


# What a citizen carries that may be a reward: not a quest item, a No Trade one
# or the rescue beacon.
func _carried() -> Array:
	var out: Array = []
	for item: Dictionary in inventory:
		var def: Dictionary = _defs.get(str(item.get("def_id", "")), {})
		if str(def.get("kind", "")) == "quest" or bool(def.get("no_trade", false)) \
				or str(item.get("def_id", "")) == "rescue_beacon":
			continue
		out.append(item)
	return out


# The catalog item whose name best fits what's typed: a whole match, else
# the shortest name holding it. {} if none.
func _match_item(typed: String) -> Dictionary:
	var want := typed.strip_edges().to_lower()
	if want == "":
		return {}
	var best := {}
	for d: Dictionary in catalog:
		if str(d.get("kind", "")) == "quest" or bool(d.get("no_trade", false)):
			continue
		var name := str(d.get("name", "")).to_lower()
		if name == want:
			return d
		if name.contains(want) and (best.is_empty() or name.length() < str(best.get("name", "")).length()):
			best = d
	return best


func _where_from_spot() -> Variant:
	if _spot == 1 and _client != null and _client.is_spawned():
		return _client.get_presented()["position"]
	if _spot == 2 and not waypoint.is_empty():
		return waypoint["position"]
	return null


func _add_step() -> void:
	var s := {"kind": _kind, "count": 1}
	match _kind:
		BRING, CRAFT:
			var d := _match_item(_target.text)
			if d.is_empty():
				feedback = "No item by that name"
				return
			s["target"] = str(d["id"])
			s["label"] = str(d.get("name", d["id"]))
			s["count"] = maxi(1, int(_count.text.strip_edges())) if _count.text.strip_edges() != "" else 1
		HUNT:
			var creatures: Array = board.get("creatures", [])
			if creatures.is_empty():
				feedback = "No creatures to hunt here"
				return
			var c: Dictionary = creatures[clampi(_choice, 0, creatures.size() - 1)]
			s["target"] = str(c["id"])
			s["label"] = str(c["name"])
			s["count"] = maxi(1, int(_count.text.strip_edges())) if _count.text.strip_edges() != "" else 1
			var at: Variant = _where_from_spot()
			if at != null:
				s["where"] = at
		GO_TO:
			var at: Variant = _where_from_spot()
			if at == null:
				feedback = "Mark the place: Here, or your map waypoint (right-click the map)"
				return
			s["where"] = at
			s["label"] = _target.text.strip_edges()
			s["radius"] = float(clampi(int(_radius.text.strip_edges()) if _radius.text.strip_edges() != "" else 20, 10, 100))
		VISIT:
			var villagers: Array = board.get("villagers", [])
			if villagers.is_empty():
				feedback = "The city has no villagers"
				return
			var v: Dictionary = villagers[clampi(_choice, 0, villagers.size() - 1)]
			s["target"] = str(v["name"])
			s["label"] = str(v["name"])
	_steps.append(s)
	_target.text = ""
	_count.text = ""
	_radius.text = ""
	_spot = 0
	feedback = ""


func _post() -> void:
	var times := clampi(int(_times.text.strip_edges()), 1, MOST_TIMES) if _times.text.strip_edges() != "" else 1
	_posting = true
	_ask(POST, {"title": _title.text.strip_edges(), "text": _words.text.strip_edges(), "steps": _steps.duplicate(true),
			"credits": maxi(0, int(_credits.text.strip_edges())) if _credits.text.strip_edges() != "" else 0,
			"times": times, "tier": _tier, "items": _rewards.duplicate()})


func _on_click(id: String, _at: Vector2) -> void:
	if _client == null:
		return
	if id == "close":
		closed.emit()
		return
	feedback = ""
	if id.begins_with("pick:"):
		_selected = int(id.substr(5))
	elif id.begins_with("accept:"):
		_ask(ACCEPT, {"quest": int(id.substr(7))})
	elif id.begins_with("withdraw:"):
		_ask(WITHDRAW, {"quest": int(id.substr(9))})
	elif id == "hand_in":
		_ask(HAND_IN)
	elif id.begins_with("waypoint:"):
		var q := _quest(int(id.substr(9)))
		for s: Dictionary in q.get("steps", []):
			if s.has("where"):
				waypoint_requested.emit(s["where"], str(q.get("title", "City quest")))
				feedback = "Waypoint set"
				break
	elif id == "write":
		mode = "write"
	elif id == "back":
		mode = "board"
	elif id == "kind:prev" or id == "kind:next":
		_kind = posmod(_kind + (1 if id.ends_with("next") else -1), KINDS.size())
		_choice = 0
		_spot = 0
	elif id == "choice:prev" or id == "choice:next":
		_choice += 1 if id.ends_with("next") else -1
		var list: Array = board.get("creatures" if _kind == HUNT else "villagers", [])
		_choice = posmod(_choice, maxi(1, list.size()))
	elif id == "tier:prev" or id == "tier:next":
		var span := TIERS.size() - LOWEST_ASKED
		_tier = LOWEST_ASKED + posmod(_tier - LOWEST_ASKED + (1 if id.ends_with("next") else -1), span)
	elif id.begins_with("spot:"):
		var s := int(id.substr(5))
		_spot = 0 if _spot == s and _kind == HUNT else s
	elif id == "add":
		_add_step()
	elif id.begins_with("drop:"):
		var i := int(id.substr(5))
		if i >= 0 and i < _steps.size():
			_steps.remove_at(i)
	elif id.begins_with("item:"):
		var iid := int(id.substr(5))
		var times := clampi(int(_times.text.strip_edges()), 1, MOST_TIMES) if _times.text.strip_edges() != "" else 1
		if _rewards.has(iid):
			_rewards.erase(iid)
		elif _rewards.size() < mini(times, MOST_ITEMS):
			_rewards.append(iid)
		else:
			feedback = "One item each time it's done: raise its times first"
	elif id == "post":
		_post()
	queue_redraw()
