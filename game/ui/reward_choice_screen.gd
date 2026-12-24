# A quest's choice of rewards, as a popup (A Ship of Your Own's fighters, a
# Legacy quest's weapons): opened on its own when the quest's steps are done,
# and again from the quest log's Choose Reward. A carousel in Battlefront II's
# style, as the summon picker's: each choice by name, turning in 3D when it
# has a model (a chassis its ship, a weapon its weapon), what kind of thing it
# is and its description, and what the quest gives besides. A / D, the
# arrows, the wheel or a pip turn it; Claim (or Enter) takes the one shown.
# Later (or Esc) puts it away: the quest waits in the log.
extends "res://ui/bf2_screen.gd"

const CarouselStage = preload("res://ui/carousel_stage.gd")
const QuestScreen = preload("res://ui/quest_screen.gd")  # its counted_names

signal chosen(quest_id: String, index: int)
signal closed

const FACTIONS := {"rebellion": "the Rebel Alliance", "empire": "the Galactic Empire",
		"republic": "the Galactic Republic", "separatists": "the Separatists"}
const ROLES := {"fighter": "Fighter", "interceptor": "Interceptor", "bomber": "Bomber", "transport": "Transport"}
const KINDS := {"weapon": "Weapon", "armor": "Armor", "deflector_shield": "Deflector Shield", "clothing": "Clothing",
		"enhancement": "Enhancement module", "jewelry": "Jewelry", "instrument": "Instrument", "vehicle": "Vehicle",
		"ship_part": "Ship part", "supply": "Supply", "quest": "Quest item", "decor": "Decoration", "deed": "Deed"}

var catalog: Array = []     # item defs (SwbfoCharacterStore's), for the choices' names, looks and kinds
var quest_id := ""
var title := ""             # the quest's
var besides := ""           # what the quest gives with the choice
var choices: Array = []     # [{id, name, description, kind, model}]
var current := 0

var _defs := {}
var _stage: CarouselStage
var _view := Rect2()
var _spin_from := 0.0


func _ready() -> void:
	_stage = CarouselStage.new()
	add_child(_stage)
	_stage.set_active(is_visible_in_tree())


func _notification(what: int) -> void:
	if what == NOTIFICATION_VISIBILITY_CHANGED and _stage != null:
		_stage.set_active(is_visible_in_tree())


# Opens on `quest` (a SwbfoClient.get_quests() active quest offering choices).
func open_for(quest: Dictionary) -> void:
	if _defs.size() != catalog.size():
		_defs.clear()
		for def: Dictionary in catalog:
			_defs[str(def.get("id", ""))] = def
	quest_id = str(quest.get("id", ""))
	title = str(quest.get("title", ""))
	choices = []
	for id: String in Array(quest.get("choices", PackedStringArray())):
		choices.append(_describe(id))
	var extra := PackedStringArray()
	if int(quest.get("credits", 0)) > 0:
		extra.append("%d Credits" % int(quest["credits"]))
	if int(quest.get("experience", 0)) > 0:
		extra.append("%d XP" % int(quest["experience"]))
	if int(quest.get("faction_points", 0)) > 0:
		extra.append("%d Faction Points" % int(quest["faction_points"]))
	extra.append_array(QuestScreen.counted_names(Array(quest.get("items", [])).map(
			func(item) -> String: return str((_defs.get(str(item), {}) as Dictionary).get("name", item)))))
	for line in quest.get("standing", PackedStringArray()):
		extra.append(str(line))
	besides = ", ".join(extra)
	current = 0
	visible = true
	if is_inside_tree():
		grab_focus()  # its keys (A / D, Enter)
	queue_redraw()


func _describe(id: String) -> Dictionary:
	var def: Dictionary = _defs.get(id, {})
	var kind := str(def.get("kind", ""))
	var model := ""
	var sort := str(KINDS.get(kind, ""))
	if kind == "ship_chassis":
		model = CarouselStage.vehicle_model(str(def.get("vehicle", "")))
		sort = "%s chassis" % ROLES.get(str(def.get("ship_role", "")), "Starfighter")
		# (Built and sold by its side; flown for whichever side its pilot fights on.)
		var side := str(FACTIONS.get(str(def.get("faction", "")), ""))
		if side != "":
			sort += "  |  a ship of %s" % side
	else:
		var rel := str(def.get("model", ""))
		if rel.ends_with(".gltf") or rel.ends_with(".glb"):
			model = "res://imported_assets/" + rel
	return {"id": id, "name": str(def.get("name", id)), "description": str(def.get("description", "")),
			"kind": sort, "model": model}


func cycle(step: int) -> void:
	if choices.size() > 1:
		current = posmod(current + step, choices.size())
		queue_redraw()


func _claim() -> void:
	if current >= 0 and current < choices.size():
		chosen.emit(quest_id, current)


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var any_model := choices.any(func(c: Dictionary) -> bool: return str(c["model"]) != "")
	var box := centered(480, 520 if any_model else 300, Vector2(0, -10))
	frame(box)
	var cx := box.get_center().x
	var x := box.position.x + 16 * u
	var w := box.size.x - 32 * u
	var y := box.position.y + 12 * u
	text("gamefont_medium", "CHOOSE YOUR REWARD", Vector2(cx, y), "Center", ACCENT)
	y += 28 * u
	text("gamefont_small", fit_text("gamefont_small", title, w), Vector2(cx, y), "Center", DIM)
	y += 26 * u
	if choices.is_empty():
		return
	current = clampi(current, 0, choices.size() - 1)
	var c: Dictionary = choices[current]
	carousel_row(Rect2(x, y, w, 28 * u), str(c["name"]), "pick", choices.size())
	y += 34 * u
	if any_model:
		_view = Rect2(x, y, w, 220 * u)
		draw_rect(_view, ui(Color(0, 0, 0, 0.35)))
		if _stage != null:
			var want := Vector2i(maxi(64, int(_view.size.x)), maxi(64, int(_view.size.y)))
			if _stage.size != want:
				_stage.size = want
			_stage.show_ship(str(c["model"]))
			draw_texture_rect(_stage.texture(), _view, false)
		region(_view, "pick:view")
		y += _view.size.y + 10 * u
	carousel_pips(Vector2(cx, y), "pick", choices.size(), current)
	y += 14 * u
	if str(c["kind"]) != "":
		text("gamefont_small", fit_text("gamefont_small", str(c["kind"]), w), Vector2(cx, y), "Center", TEXT)
		y += 22 * u
	var lh: float = art.line_height("gamefont_tiny", u) + 2 * u
	var bottom := box.end.y - 84 * u - (lh * 2 + 4 * u if besides != "" else 0.0)
	for line in wrap_lines("gamefont_tiny", str(c["description"]), w):
		if y > bottom - lh:
			break
		text("gamefont_tiny", line, Vector2(cx, y), "Center", DIM)
		y += lh
	if besides != "":
		var by := box.end.y - 84 * u - lh * 2 - 2 * u
		for line in wrap_lines("gamefont_tiny", "With it: " + besides, w).slice(0, 2):
			text("gamefont_tiny", line, Vector2(cx, by), "Center", ACCENT)
			by += lh
	var buttons_y := box.end.y - 76 * u
	button(Rect2(x, buttons_y, 130 * u, 34 * u), "Later", "later")
	button(Rect2(box.end.x - 16 * u - 200 * u, buttons_y, 200 * u, 34 * u), "Claim", "claim", false, true)
	text("gamefont_tiny", "A / D to look  |  Enter to claim  |  Esc: later, from the quest log",
			Vector2(cx, box.end.y - 30 * u), "Center", DIM)


func _on_click(id: String, at: Vector2) -> void:
	if id == "pick:prev":
		cycle(-1)
	elif id == "pick:next":
		cycle(1)
	elif id.begins_with("pick:pip:"):
		current = int(id.substr(9))
	elif id == "pick:view":
		_spin_from = at.x
		if _stage != null:
			_stage.turning = false
	elif id == "claim":
		_claim()
	elif id == "later":
		closed.emit()


func _on_drag(id: String, at: Vector2) -> void:
	if id == "pick:view" and _stage != null:
		_stage.rotate_by((at.x - _spin_from) * 0.012)
		_spin_from = at.x


func _gui_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo:
		var key := (event as InputEventKey).physical_keycode
		if key in [KEY_A, KEY_LEFT]:
			cycle(-1)
		elif key in [KEY_D, KEY_RIGHT]:
			cycle(1)
		elif key in [KEY_ENTER, KEY_KP_ENTER]:
			_claim()
		else:
			return  # Esc and the panels' keys: the session's (it closes the screen)
		accept_event()
		return
	if event is InputEventMouseButton:
		var mb := event as InputEventMouseButton
		if mb.pressed and mb.button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
			cycle(-1 if mb.button_index == MOUSE_BUTTON_WHEEL_UP else 1)
			accept_event()
			return
		if mb.button_index == MOUSE_BUTTON_LEFT and not mb.pressed and _stage != null:
			_stage.turning = true
	super._gui_input(event)
