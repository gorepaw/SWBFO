# Stage 12: the datapad, in Battlefront II's frame. Everything the Wave 7B
# and 7C professions keep that isn't a button on the HUD:
#
#   Kit         the active loadout's abilities and being open to bounty hunters
#   Companions  tamed, hatched and registered creatures and droids: field or
#               store one, put it in the loadout's Companion Slot, train a
#               mount, rename, release
#   Lab         DNA samples: engineer eggs (tissues and additives are a workbench's); hatch
#               eggs and register droids you carry
#   Droids      assemble a chassis with modules from the Material Vault;
#               a Droid Engineer's Refit changes a carried droid's modules
#   Slicing     a Smuggler's permanent sidegrades on weapons and armor
#   Inspiration what to build in an Entertainer's audience, and what you have
#   Structures  every structure you own, admin or collect from, every
#               planet's (docs/HOUSING.md, Part 4): condition, maintenance,
#               pay in; an installation's spawn, start and stop, power and
#               hopper (collected at a Harvester Network terminal)
#
# (A profession terminal's jobs, bounties among them, are quests: the quest
# log has them, and a bounty terminal's offers post bounties.)
#
# The controller (SpecialistUI) sets the data; requests go out as `request`.
extends "res://ui/bf2_screen.gd"

signal request(action: int, id: String, target: int, position: Vector3, amount: int, item_id: int, text: String)
signal closed
# The player's choice for the ability bar: put `ability` on key `slot` (0..5),
# take it off the bar (slot -1), or (ability "") set the bar back to filling
# itself. SpecialistUI keeps the layout.
signal bar_edit(ability: String, slot: int)

# net::SpecialistRequest::Action
const SUMMON := 1
const DISMISS := 2
const RENAME := 4
const RELEASE := 5
const MOUNT := 6
const ENGINEER_EGG := 7
const HATCH_EGG := 8
const GROW_TISSUE := 9
const ASSEMBLE := 10
const REGISTER := 11
const SLICE := 21
const BOUNTY_FLAG := 23
const COMPANION_SLOT := 25
const CHOOSE_INSPIRATION := 27
const SLICE_REQUEST := 29
const SLICE_ANSWER := 30
const REFIT := 31

const TABS := ["Kit", "Companions", "Lab", "Droids", "Slicing", "Inspiration", "Structures"]
const STRUCTURES_TAB := 6
# net::StructureRequest's actions (the Structures tab asks the server itself).
const STRUCTURE_INFO := 0
const STRUCTURE_MINE := 1
const STRUCTURE_PAY := 13
const STRUCTURE_REFRESH := 1.5
const InstallationPanel := preload("res://ui/installation_panel.gd")
const ROWS := 8
const MAX_SAMPLES := 100   # server_specialists.cpp max_samples: the Lab's sample case

var spec := {}             # SwbfoClient.get_specialist()
var book := {}             # SwbfoClient.get_specialist_book()
var items: Array = []      # what you carry (SwbfoClient.get_inventory())
var catalog: Array = []    # item defs, for names
var levels := {}           # profession id -> level
var perks: Array = []      # the perks learned (ids), every profession's
var nearby: Array = []     # players within 10 m (names), to ask a slice of
var feedback := ""
var key_names := {}        # action -> key label
var bar_ids: Array = []    # the ability on each of the bar's six keys now ("" empty)

var _tab := 0
var _scroll := 0
var _sample_a := -1
var _sample_b := -1
var _chassis := ""
var _modules: Array = []
var _refit := 0            # a carried droid being refitted (its item id; 0: assembling)
var _refit_extra := false  # whether it has an Extra Bay
var _slice_item := -1
var _slice := ""
var _confirm_release := -1
var _defs := {}
var _name_edit: LineEdit
var _renaming := -1
# The Structures tab.
var structures: Array = []      # take_structure_reply()'s, merged by id
var _structure := 0             # the one chosen (its id)
var _structure_page := "harvest"
var _at_network := false
var _structures_since := 99.0
var _ask_mine := true           # the refresh alternates: all of them, then the chosen one's choices
var _structure_client: Object
var _panel := InstallationPanel.new()


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	_name_edit = LineEdit.new()
	_name_edit.visible = false
	_name_edit.max_length = 24
	_name_edit.placeholder_text = "New name, then Enter"
	_name_edit.text_submitted.connect(_on_rename_submitted)
	add_child(_name_edit)


func open_datapad(tab := -1) -> void:
	if tab >= 0:
		_tab = tab
	_scroll = 0
	feedback = ""
	_confirm_release = -1
	visible = true
	queue_redraw()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed \
			and (event as InputEventMouseButton).button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
		_scroll = maxi(0, _scroll + (-1 if (event as InputEventMouseButton).button_index == MOUSE_BUTTON_WHEEL_UP else 1))
		queue_redraw()
		accept_event()
		return
	super._gui_input(event)


func _send(action: int, amount := 0, item_id := 0, id := "", text_value := "", target := 0) -> void:
	request.emit(action, id, target, Vector3.ZERO, amount, item_id, text_value)


func _def(def_id: String) -> Dictionary:
	if _defs.size() != catalog.size():
		_defs.clear()
		for d: Dictionary in catalog:
			_defs[str(d.get("id", ""))] = d
	return _defs.get(def_id, {})


func _item_name(item: Dictionary) -> String:
	var custom := str(item.get("custom_name", ""))
	if custom != "":
		return custom
	return str(_def(str(item.get("def_id", ""))).get("name", item.get("def_id", "?")))


func _companion_template(id: String) -> Dictionary:
	return (book.get("companions", {}) as Dictionary).get(id, {})


func _level(profession: String) -> int:
	return int(levels.get(profession, 0))


func _row(rect: Rect2, id: String, selected := false) -> void:
	var hot := _hover == id or selected
	draw_rect(rect, Color(0.18, 0.22, 0.3, 0.55) if hot else Color(0.1, 0.13, 0.18, 0.4))
	if id != "":
		region(rect, id)


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color(0, 0, 0, 0.55))
	var box := centered(900, 520, Vector2(0, 12))
	text("gamefont_large", "Datapad", Vector2(size.x * 0.5, box.position.y - 44 * u), "Center", ACCENT)
	draw_rect(box, Color(0.04, 0.05, 0.07, 0.92))
	frame(box)
	button(Rect2(box.end.x - 104 * u, box.position.y + 10 * u, 88 * u, 26 * u), "Close", "close", false, true)
	var tx := box.position.x + 14 * u
	for i in TABS.size():
		var w := minf(104.0 * u, (box.size.x - 140 * u) / TABS.size() - 4 * u)
		button(Rect2(tx, box.position.y + 10 * u, w, 26 * u), TABS[i], "tab:%d" % i, i == _tab)
		tx += w + 4 * u
	var body := Rect2(box.position.x + 18 * u, box.position.y + 50 * u, box.size.x - 36 * u, box.size.y - 90 * u)
	_name_edit.visible = _renaming >= 0 and _tab == 1
	match _tab:
		0: _paint_kit(body)
		1: _paint_companions(body)
		2: _paint_lab(body)
		3: _paint_droids(body)
		4: _paint_slicing(body)
		5: _paint_inspiration(body)
		6: _paint_structures(body)
	if feedback != "":
		feedback_text("gamefont_small", feedback, Vector2(box.get_center().x, box.end.y - 30 * u), "Center", ACCENT, box.size.x - 24 * u)


func _paint_kit(body: Rect2) -> void:
	var y := body.position.y
	var abilities: Dictionary = book.get("abilities", {})
	var kit: Array = spec.get("abilities", [])
	text("gamefont_medium", "This loadout's kit", Vector2(body.position.x, y), "Left", TEXT)
	var flag_on := bool(spec.get("bounty_flag", false))
	button(Rect2(body.end.x - 260 * u, y - 2 * u, 260 * u, 26 * u),
			"Open to bounty hunters: %s" % ("ON" if flag_on else "OFF"), "bounty_flag", flag_on)
	button(Rect2(body.end.x - 400 * u, y - 2 * u, 130 * u, 26 * u), "Reset bar", "bar_reset")
	text("gamefont_tiny", "Choose a key for each ability to set your bar.",
			Vector2(body.end.x - 410 * u, y + 3 * u), "Right", DIM, 0.9)
	y += 30 * u
	if kit.is_empty():
		text("gamefont_small", "No abilities: a specialist's trainer teaches them.",
				Vector2(body.get_center().x, y + 30 * u), "Center", DIM)
		return
	_scroll = clampi(_scroll, 0, maxi(0, kit.size() - ROWS))
	for i in mini(ROWS, kit.size() - _scroll):
		var entry: Dictionary = kit[_scroll + i]
		var a: Dictionary = abilities.get(str(entry.get("id", "")), {})
		var rect := Rect2(body.position.x, y, body.size.x, 44 * u)
		_row(rect, "")
		var ability := str(entry.get("id", ""))
		var on_key := bar_ids.find(ability)
		var key := str(key_names.get("ability_%d" % (on_key + 1), "")) if on_key >= 0 else ""
		text("gamefont_small", "%s%s" % ["[%s] " % key if key != "" else "", str(a.get("name", entry["id"]))],
				Vector2(rect.position.x + 8 * u, y + 3 * u), "Left", ACCENT)
		# Which of the bar's keys it's on: a button each (the one it's on takes it off).
		var bx := rect.end.x - 8 * u - 6 * 30 * u
		text("gamefont_tiny", "Bar", Vector2(bx - 8 * u, y + 24 * u), "Right", DIM, 0.9)
		for n in 6:
			button(Rect2(bx + n * 30 * u, y + 20 * u, 27 * u, 21 * u),
					str(key_names.get("ability_%d" % (n + 1), str(n + 3))), "bar:%s:%d" % [ability, n], on_key == n)
		text("gamefont_tiny", "%s %d  ·  %ds cooldown%s" % [str(a.get("profession", "")).capitalize(), int(a.get("level", 1)),
				int(a.get("cooldown", 0)), "" if str(a.get("where", "both")) == "both" else "  ·  " + str(a.get("where")) + " only"],
				Vector2(rect.end.x - 8 * u, y + 5 * u), "Right", DIM, 0.9)
		text("gamefont_tiny", str(a.get("description", "")), Vector2(rect.position.x + 8 * u, y + 24 * u), "Left", TEXT, 0.9)
		y += 48 * u
	var kit_top := body.position.y + 30 * u
	scrollbar(Rect2(body.end.x + 5 * u, kit_top, 8 * u, ROWS * 48 * u - 4 * u), "_scroll", ROWS, kit.size())


func _paint_companions(body: Rect2) -> void:
	var list: Array = spec.get("companions", [])
	var y := body.position.y
	var active := int(spec.get("active_companion", 0))
	var second := int(spec.get("second_companion", 0))  # (a Creature Handler's The Pack)
	var slot := int(spec.get("companion_slot", 0))
	var cooldown := float(spec.get("companion_cooldown", 0.0))
	text("gamefont_small", "Companions %d  ·  Creature Handler %d  ·  Droid Operations %d%s" % [list.size(),
			_level("creature_handler"), _level("droid_operations"),
			"  ·  recovering %ds" % ceili(cooldown) if cooldown > 0 else ""],
			Vector2(body.position.x, y), "Left", TEXT)
	y += 28 * u
	if list.is_empty():
		text("gamefont_small", "Tame a creature (Creature Handler), hatch an egg, or register a droid.",
				Vector2(body.get_center().x, y + 40 * u), "Center", DIM)
		return
	if _renaming >= 0:
		_name_edit.position = Vector2(body.position.x, body.end.y - 30 * u)
		_name_edit.size = Vector2(300 * u, 26 * u)
	_scroll = clampi(_scroll, 0, maxi(0, list.size() - 7))
	for i in mini(7, list.size() - _scroll):
		var c: Dictionary = list[_scroll + i]
		var id := int(c["id"])
		var tpl := _companion_template(str(c.get("template", "")))
		var rect := Rect2(body.position.x, y, body.size.x, 46 * u)
		_row(rect, "", id == active or id == second)
		var title := "%s  (%s, %s)" % [str(c.get("name", "")), str(tpl.get("name", c.get("template", ""))), str(c.get("origin", ""))]
		text("gamefont_small", title, Vector2(rect.position.x + 8 * u, y + 3 * u), "Left", ACCENT if id == active or id == second else TEXT)
		var traits := "Q%d  health x%.2f  damage x%.2f  %s%s%s" % [roundi(float(c.get("quality", 0.5)) * 100),
				float(c.get("health", 1.0)), float(c.get("damage", 1.0)), str(tpl.get("role", "")),
				"  ·  " + ", ".join(c.get("modules", PackedStringArray())) if not (c.get("modules", PackedStringArray()) as PackedStringArray).is_empty() else "",
				"  ·  mount trained" if bool(c.get("mount", false)) else ""]
		text("gamefont_tiny", traits, Vector2(rect.position.x + 8 * u, y + 25 * u), "Left", DIM, 0.9)
		var bx := rect.end.x - 8 * u
		var buttons := [["Release" if _confirm_release != id else "Sure?", "release:%d" % id],
				["Rename", "rename:%d" % id],
				["Slot" if slot != id else "Slotted", "slot:%d" % id]]
		if bool(tpl.get("mountable", false)) and not bool(c.get("mount", false)):
			buttons.append(["Train mount", "mount:%d" % id])
		var out := id == active or id == second
		buttons.append(["Store" if out else "Field", ("store:%d" if out else "field:%d") % id])
		for b: Array in buttons:
			var w := 92.0 * u if str(b[0]) != "Train mount" else 120.0 * u
			bx -= w
			button(Rect2(bx, y + 10 * u, w, 26 * u), str(b[0]), str(b[1]), str(b[0]) == "Slotted")
			bx -= 4 * u
		y += 50 * u
	scrollbar(Rect2(body.end.x + 5 * u, body.position.y + 28 * u, 8 * u, 7 * 50 * u - 4 * u), "_scroll", 7, list.size())


func _paint_lab(body: Rect2) -> void:
	var samples: Array = spec.get("samples", [])
	var half := (body.size.x - 18 * u) * 0.5
	var x := body.position.x
	var y := body.position.y
	text("gamefont_small", "DNA samples %d/%d (Bio-Engineer %d)" % [samples.size(), MAX_SAMPLES, _level("bio_engineer")],
			Vector2(x, y), "Left", TEXT)
	y += 26 * u
	# The case holds up to MAX_SAMPLES: as many rows as fit above the button, the wheel scrolls.
	var list_top := y
	var shown := maxi(1, int((body.end.y - 62 * u - list_top) / (30 * u)))
	_scroll = clampi(_scroll, 0, maxi(0, samples.size() - shown))
	for i in mini(shown, samples.size() - _scroll):
		var s: Dictionary = samples[_scroll + i]
		var sid := int(s["id"])
		var tpl := _companion_template(str(s.get("template", "")))
		var rect := Rect2(x, y, half, 28 * u)
		var tag := " [A]" if sid == _sample_a else (" [B]" if sid == _sample_b else "")
		_row(rect, "sample:%d" % sid, tag != "")
		text("gamefont_tiny", "%s  Q%d%s" % [str(tpl.get("name", s.get("template", ""))), roundi(float(s.get("quality", 0.0)) * 100), tag],
				Vector2(rect.position.x + 8 * u, y + 7 * u), "Left", ACCENT if tag != "" else TEXT)
		y += 30 * u
	if samples.is_empty():
		text("gamefont_tiny", "Sample creatures with your kit's Sample DNA.", Vector2(x + 8 * u, y + 6 * u), "Left", DIM)
	elif samples.size() > shown:
		scrollbar(Rect2(x + half + 5 * u, list_top, 8 * u, shown * 30 * u - 2 * u), "_scroll", shown, samples.size())
	var by := body.end.y - 34 * u
	button(Rect2(x, by, 150 * u, 28 * u), "Engineer egg", "egg", false, false, _sample_a >= 0)
	text("gamefont_tiny", "Click a sample for A, another for B (optional: splices in its toughness).",
			Vector2(x, by - 20 * u), "Left", DIM, 0.85)
	# Eggs and droids carried.
	x += half + 18 * u
	y = body.position.y
	text("gamefont_small", "Eggs and droids you carry", Vector2(x, y), "Left", TEXT)
	y += 26 * u
	var any := false
	for item: Dictionary in items:
		var def_id := str(item.get("def_id", ""))
		if def_id != "bio_creature_egg" and def_id != "companion_droid":
			continue
		any = true
		var rect := Rect2(x, y, half, 30 * u)
		_row(rect, "")
		text("gamefont_tiny", _item_name(item), Vector2(rect.position.x + 8 * u, y + 8 * u), "Left", TEXT)
		var egg := def_id == "bio_creature_egg"
		button(Rect2(rect.end.x - 96 * u, y + 2 * u, 90 * u, 26 * u), "Hatch" if egg else "Register",
				("hatch:%d" if egg else "register:%d") % int(item["id"]))
		y += 34 * u
	if not any:
		text("gamefont_tiny", "None. Engineer an egg, or buy a droid from a Droid Engineer.", Vector2(x + 8 * u, y + 6 * u), "Left", DIM)


# A droid item's companion record, split: [id, template, name, origin,
# quality, health, damage, speed, colors, modules, mount, tactical, extra_bay, hardened].
func _droid_record(item: Dictionary) -> PackedStringArray:
	var parsed: Variant = JSON.parse_string(str(item.get("color_json", "")))
	if not parsed is Dictionary:
		return PackedStringArray()
	return str((parsed as Dictionary).get("companion", "")).split("|")


# How many modules the droid on the bench takes: its chassis's bays, and an
# Extra Bay's (the engineer's when assembling, the droid's own when refitting).
func _bays() -> int:
	var extra := _refit_extra if _refit != 0 else perks.has("de_perk_extra_bay")
	return int(_companion_template(_chassis).get("bays", 0)) + (1 if extra else 0)


func _paint_droids(body: Rect2) -> void:
	var x := body.position.x
	var y := body.position.y
	var level := _level("droid_engineer")
	text("gamefont_small", "Chassis (Droid Engineer %d)" % level, Vector2(x, y), "Left", TEXT)
	y += 26 * u
	var col := 300.0 * u
	for c: Dictionary in (book.get("companions", {}) as Dictionary).values():
		if str(c.get("kind", "")) != "droid":
			continue
		var cid := str(c["id"])
		var rect := Rect2(x, y, col, 40 * u)
		var ok := int(c.get("build_level", 1)) <= level
		_row(rect, "chassis:" + cid if ok else "", cid == _chassis and _refit == 0)
		text("gamefont_tiny", "%s  (%s, %d bays)" % [str(c.get("name", cid)), str(c.get("role", "")), int(c.get("bays", 0))],
				Vector2(rect.position.x + 8 * u, y + 3 * u), "Left", TEXT if ok else DIM)
		text("gamefont_tiny", "DE %d  ·  %s" % [int(c.get("build_level", 1)), ", ".join(c.get("materials", []))],
				Vector2(rect.position.x + 8 * u, y + 21 * u), "Left", DIM, 0.85)
		y += 44 * u
	# A Droid Engineer's Refit: the droids you carry, to change the modules of.
	if perks.has("de_perk_refit"):
		y += 6 * u
		text("gamefont_small", "Refit a droid you carry", Vector2(x, y), "Left", TEXT)
		y += 24 * u
		var shown := 0
		for item: Dictionary in items:
			if str(item.get("def_id", "")) != "companion_droid" or shown >= 4:
				continue
			var record := _droid_record(item)
			if record.size() < 10:
				continue
			shown += 1
			var iid := int(item["id"])
			var rect := Rect2(x, y, col, 28 * u)
			_row(rect, "refit:%d" % iid, iid == _refit)
			text("gamefont_tiny", _item_name(item) + ("  [%s]" % record[9] if record[9] != "" else ""),
					Vector2(rect.position.x + 8 * u, y + 7 * u), "Left", ACCENT if iid == _refit else TEXT)
			y += 30 * u
		if shown == 0:
			text("gamefont_tiny", "None carried.", Vector2(x + 8 * u, y + 4 * u), "Left", DIM)
	# Modules for the chosen chassis.
	x += col + 18 * u
	y = body.position.y
	var chassis := _companion_template(_chassis)
	text("gamefont_small", "Modules%s" % ("" if chassis.is_empty() else " (%d of %d bays)" % [_modules.size(), _bays()]),
			Vector2(x, y), "Left", TEXT)
	y += 26 * u
	for m: Dictionary in book.get("modules", []):
		var mid := str(m["id"])
		var ok := int(m.get("level", 1)) <= level and not chassis.is_empty()
		var rect := Rect2(x, y, body.end.x - x, 34 * u)
		_row(rect, "module:" + mid if ok else "", _modules.has(mid))
		text("gamefont_tiny", "%s [%s, DE %d]  %s" % [str(m.get("name", mid)), str(m.get("bay", "")), int(m.get("level", 1)),
				str(m.get("description", ""))], Vector2(rect.position.x + 8 * u, y + 9 * u), "Left",
				ACCENT if _modules.has(mid) else (TEXT if ok else DIM), 0.85)
		y += 36 * u
	button(Rect2(body.end.x - 200 * u, body.end.y - 30 * u, 200 * u, 28 * u), "Refit" if _refit != 0 else "Assemble",
			"assemble", false, false, _chassis != "")


func _paint_slicing(body: Rect2) -> void:
	var half := (body.size.x - 18 * u) * 0.5
	var x := body.position.x
	var y := body.position.y
	text("gamefont_small", "Weapons and armor (Smuggler %d; 250 cr a slice, or ask one near for 500)" % _level("smuggler"),
			Vector2(x, y), "Left", TEXT)
	y += 26 * u
	var shown := 0
	for item: Dictionary in items:
		var kind := str(_def(str(item.get("def_id", ""))).get("kind", ""))
		if kind != "weapon" and kind != "armor":
			continue
		if shown >= 11:
			break
		shown += 1
		var rect := Rect2(x, y, half, 28 * u)
		var iid := int(item["id"])
		_row(rect, "sliceitem:%d" % iid, iid == _slice_item)
		var current := ""
		var cj := str(item.get("color_json", ""))
		var at := cj.find("\"slice\"")
		if at >= 0:
			current = cj.substr(at).get_slice("\"", 3)
		text("gamefont_tiny", _item_name(item) + ("  [%s]" % current if current != "" else ""), Vector2(rect.position.x + 8 * u, y + 7 * u),
				"Left", ACCENT if iid == _slice_item else TEXT)
		y += 30 * u
	x += half + 18 * u
	y = body.position.y
	text("gamefont_small", "Slices", Vector2(x, y), "Left", TEXT)
	y += 26 * u
	for s: Dictionary in book.get("slices", []):
		var sid := str(s["id"])
		var rect := Rect2(x, y, half, 40 * u)
		var ok := maxi(50, int(s.get("level", 1))) <= _level("smuggler")
		_row(rect, "slice:" + sid, sid == _slice)  # (any: a Smuggler near may slice it for you)
		text("gamefont_tiny", "%s (%s, Smuggler %d)" % [str(s.get("name", sid)), str(s.get("applies", "")), maxi(50, int(s.get("level", 1)))],
				Vector2(rect.position.x + 8 * u, y + 3 * u), "Left", ACCENT if sid == _slice else (TEXT if ok else DIM))
		text("gamefont_tiny", str(s.get("description", "")), Vector2(rect.position.x + 8 * u, y + 21 * u), "Left", DIM, 0.85)
		y += 44 * u
	button(Rect2(body.end.x - 200 * u, body.end.y - 30 * u, 200 * u, 28 * u), "Slice it", "do_slice", false, false,
			_slice_item >= 0 and _slice != "")
	# Asking a Smuggler near to slice it (500 cr to them, when it's done).
	var ax := body.end.x - 210 * u
	for n: String in nearby.slice(0, 3):
		ax -= 190 * u
		button(Rect2(ax, body.end.y - 30 * u, 184 * u, 28 * u), "Ask %s" % n, "askslice:" + n, false, false,
				_slice_item >= 0 and _slice != "")
	# Asks of you (a Smuggler's): do them, or not.
	var jobs: Array = spec.get("slice_jobs", [])
	var jy := body.end.y - 70 * u
	for j: Dictionary in jobs.slice(0, 3):
		var jr := Rect2(body.position.x, jy, body.size.x, 34 * u)
		_row(jr, "")
		text("gamefont_tiny", "%s asks: %s into their %s (+%d cr)" % [str(j.get("owner_name", "")), str(j.get("slice", "")),
				str(j.get("item_name", "")), int(j.get("fee", 0))], Vector2(jr.position.x + 8 * u, jy + 9 * u), "Left", ACCENT)
		button(Rect2(jr.end.x - 200 * u, jy + 4 * u, 96 * u, 26 * u), "Slice it", "jobyes:%d" % int(j.get("id", 0)))
		button(Rect2(jr.end.x - 100 * u, jy + 4 * u, 92 * u, 26 * u), "Decline", "jobno:%d" % int(j.get("id", 0)))
		jy -= 38 * u


# Inspiration (docs/PROFESSIONS.md): one long buff, built by watching an
# Entertainer perform. What you have, and the menu: an option is built when
# the performer you watch has learned its milestone.
func _paint_inspiration(body: Rect2) -> void:
	var x := body.position.x
	var y := body.position.y
	var have := {}
	for e: Dictionary in spec.get("effects", []):
		if str(e.get("id", "")) == "inspiration":
			have = e
	if have.is_empty():
		text("gamefont_small", "No Inspiration: watch an Entertainer perform (5 minutes for an hour).", Vector2(x, y), "Left", DIM)
	else:
		var left := int(have.get("remaining", 0.0))
		text("gamefont_small", "%s  ·  %d:%02d left (counts down while you play; a death in the open world ends it)" %
				[str(have.get("name", "")), left / 60, left % 60], Vector2(x, y), "Left", ACCENT)
	y += 30 * u
	var choice := str(spec.get("inspiration_choice", ""))
	text("gamefont_small", "Build in an audience:", Vector2(x, y), "Left", TEXT)
	button(Rect2(body.end.x - 260 * u, y - 2 * u, 260 * u, 26 * u), "Whatever they perform", "insp:", choice == "")
	y += 30 * u
	for i: Dictionary in book.get("inspirations", []):
		var iid := str(i.get("id", ""))
		var rect := Rect2(x, y, body.size.x, 40 * u)
		_row(rect, "insp:" + iid, iid == choice)
		text("gamefont_tiny", "%s  (%s, a performer's milestone %d)" % [str(i.get("name", iid)), str(i.get("kind", "")),
				int(i.get("level", 1))], Vector2(rect.position.x + 8 * u, y + 3 * u), "Left", ACCENT if iid == choice else TEXT)
		text("gamefont_tiny", str(i.get("description", "")), Vector2(rect.position.x + 8 * u, y + 21 * u), "Left", DIM, 0.85)
		y += 44 * u
		if y > body.end.y - 44 * u:
			break


# The Structures tab's side: the server's answers, and a fresh look every
# STRUCTURE_REFRESH seconds while it's showing (SpecialistUI calls it).
func step_structures(client: Object, delta: float) -> void:
	if not visible or _tab != STRUCTURES_TAB or client == null or not client.has_method("structure_request"):
		return
	_structure_client = client
	var reply: Dictionary = client.take_structure_reply()
	if not reply.is_empty():
		_panel.learn(reply)
		_panel.vault = client.get_materials()
		_at_network = bool(reply.get("at_network", false))
		if str(reply.get("message", "")) != "":
			feedback = str(reply["message"])
		var got: Array = reply.get("structures", [])
		if got.size() != 1:
			structures = got.duplicate()  # all of them (a single one's answer has one)
		else:
			var found := false
			for i in structures.size():
				if int(structures[i]["id"]) == int(got[0]["id"]):
					var keep: Dictionary = structures[i]
					var fresh: Dictionary = got[0]
					if (fresh.get("choices", []) as Array).is_empty() and not (keep.get("choices", []) as Array).is_empty():
						fresh["choices"] = keep["choices"]  # (all of them come without)
					structures[i] = fresh
					found = true
			if not found:
				structures.append(got[0])
		if _structure == 0 and not structures.is_empty():
			_structure = int(structures[0]["id"])
		queue_redraw()
	_structures_since += delta
	if _structures_since >= STRUCTURE_REFRESH:
		_structures_since = 0.0
		if _ask_mine or _structure == 0:
			client.structure_request(0, STRUCTURE_MINE)
		else:
			client.structure_request(_structure, STRUCTURE_INFO)
		_ask_mine = not _ask_mine


func _chosen_structure() -> Dictionary:
	for s: Dictionary in structures:
		if int(s["id"]) == _structure:
			return s
	return {}


func _paint_structures(body: Rect2) -> void:
	var x := body.position.x
	var y := body.position.y
	if structures.is_empty():
		text("gamefont_small", "Reading your structures..." if _structures_since < STRUCTURE_REFRESH * 2.0 and _structure_client != null
				else "You own no structures.", Vector2(x, y), "Left", DIM)
		return
	text("gamefont_tiny", "At a Harvester Network terminal: hoppers collect from here." if _at_network
			else "Hoppers are collected at a Harvester Network terminal (every town's artisan terminals).",
			Vector2(x, body.end.y - 4 * u), "Left", ACCENT if _at_network else DIM)
	# The list, on the left.
	var list_w := 330.0 * u
	var row_h := 44.0 * u
	var shown := int((body.size.y - 24 * u) / (row_h + 4 * u))
	_scroll = clampi(_scroll, 0, maxi(0, structures.size() - shown))
	for i in shown:
		if _scroll + i >= structures.size():
			break
		var s: Dictionary = structures[_scroll + i]
		var rect := Rect2(x, y, list_w, row_h)
		_row(rect, "structure:%d" % int(s["id"]), int(s["id"]) == _structure)
		var sign := str(s["name"]) if str(s["name"]) != "" else str(s["type_name"])
		text("gamefont_tiny", fit_text("gamefont_tiny", "%s   (%s)" % [sign, str(s["planet"])], list_w - 16 * u),
				Vector2(rect.position.x + 8 * u, y + 4 * u), "Left", TEXT)
		var facts := ["%d%%" % int(s["condition"])]
		var rate := float(s["maintenance"])
		if rate > 0.0:
			facts.append("%dh upkeep" % int(float(s["pool"]) / rate))
		if bool(s.get("factory", false)):
			if str(s.get("factory_schematic", "")) != "":
				facts.append("%d/%d made" % [int(s["factory_made"]), int(s["factory_count"])])
			if bool(s.get("can_collect", false)):
				var held := 0
				for o: Dictionary in s.get("output", []):
					held += int(o["count"])
				facts.append("output %d/%d" % [held, int(s["output_capacity"])])
			facts.append(str(s["status"]) if str(s["status"]) != "" else "working")
		elif bool(s.get("installation", false)):
			var total := 0.0
			for h: Dictionary in s.get("hopper", []):
				total += float(h["amount"])
			if bool(s.get("can_collect", false)):
				facts.append("hopper %d/%d" % [int(total), int(float(s["hopper_capacity"]))])
			facts.append(str(s["status"]) if str(s["status"]) != "" else "working")
		var warn := str(s["state"]) == "condemned" or int(s["condition"]) < 100 or (rate > 0.0 and float(s["pool"]) < rate * 24.0)
		text("gamefont_tiny", "   ".join(facts), Vector2(rect.position.x + 8 * u, y + 23 * u), "Left",
				Color(1.0, 0.6, 0.35) if warn else DIM)
		y += row_h + 4 * u
	# The chosen one, on the right.
	var d := _chosen_structure()
	if d.is_empty():
		return
	var rx := x + list_w + 20 * u
	var rw := body.end.x - rx
	var ry := body.position.y
	var manage := bool(d["can_manage"])
	var rate := float(d["maintenance"])
	var pool := float(d["pool"])
	var line := "%s   %s" % [str(d["type_name"]), str(d["planet"])]
	text("gamefont_small", fit_text("gamefont_small", line, rw), Vector2(rx, ry), "Left", TEXT)
	ry += 22 * u
	if manage:
		var upkeep := "Pool %d Cr, %d Cr an hour" % [int(pool), int(rate)]
		if rate > 0.0:
			upkeep += " (%dd %dh)" % [int(pool / rate / 24.0), int(pool / rate) % 24]
		if int(d["repair"]) > 0:
			upkeep += "   repairs %d Cr" % int(d["repair"])
		text("gamefont_tiny", upkeep, Vector2(rx, ry), "Left", DIM)
		ry += 20 * u
		var bw := 80.0 * u
		var week := int(ceil(rate * 24.0 * 7.0)) + int(d["repair"])
		button(Rect2(rx, ry, bw, 24 * u), "Pay 1,000", "spay:1000")
		button(Rect2(rx + bw + 6 * u, ry, bw, 24 * u), "Pay 10,000", "spay:10000")
		if week > 0:
			button(Rect2(rx + 2 * (bw + 6 * u), ry, bw + 10 * u, 24 * u), "A week", "spay:%d" % week)
		ry += 32 * u
	if not bool(d.get("installation", false)):
		text("gamefont_tiny", "Its doors, lists and decor are managed at its terminal.", Vector2(rx, ry), "Left", DIM)
		return
	var pages := ["harvest", "hopper"] if manage else ["hopper"]
	if not _structure_page in pages:
		_structure_page = pages[0]
	var pw := 100.0 * u
	for i in pages.size():
		var title := str(pages[i]).capitalize()
		if bool(d.get("factory", false)):
			title = {"harvest": "Run", "hopper": "Output"}.get(str(pages[i]), title)
		button(Rect2(rx + i * (pw + 6 * u), ry, pw, 24 * u), title, "spage:" + str(pages[i]),
				_structure_page == pages[i])
	ry += 32 * u
	_panel.paint(self, Rect2(rx, ry, rw, body.end.y - 24 * u - ry), d, _structure_page, _at_network, _structure_client)


func _on_click(id: String, _at: Vector2) -> void:
	feedback = ""
	if id.begins_with("structure:"):
		_structure = int(id.substr(10))
		if _structure_client != null:
			_structure_client.structure_request(_structure, STRUCTURE_INFO)
		return
	if id.begins_with("spage:"):
		_structure_page = id.substr(6)
		return
	if id.begins_with("spay:"):
		if _structure_client != null:
			_structure_client.structure_request(_structure, STRUCTURE_PAY, "", int(id.substr(5)))
		return
	if id.begins_with("inst:"):
		var ask := _panel.click(id, _chosen_structure())
		if not ask.is_empty() and _structure_client != null:
			_structure_client.structure_request(_structure, int(ask[0]), str(ask[1]), int(ask[2]))
		return
	if id == "close":
		_renaming = -1
		closed.emit()
	elif id.begins_with("tab:"):
		_tab = int(id.substr(4))
		_scroll = 0
		_renaming = -1
	elif id == "bounty_flag":
		_send(BOUNTY_FLAG, 0 if bool(spec.get("bounty_flag", false)) else 1)
	elif id.begins_with("insp:"):
		_send(CHOOSE_INSPIRATION, 0, 0, id.substr(5))
	elif id == "bar_reset":
		bar_edit.emit("", -1)
	elif id.begins_with("bar:"):
		var parts := id.split(":")
		var slot := int(parts[2])
		bar_edit.emit(parts[1], -1 if bar_ids.size() > slot and bar_ids[slot] == parts[1] else slot)
	elif id.begins_with("field:"):
		_send(SUMMON, int(id.substr(6)))
	elif id.begins_with("store:"):
		_send(DISMISS, int(id.substr(6)))  # just that one
	elif id.begins_with("slot:"):
		var cid := int(id.substr(5))
		_send(COMPANION_SLOT, 0 if int(spec.get("companion_slot", 0)) == cid else cid)
	elif id.begins_with("mount:"):
		_send(MOUNT, int(id.substr(6)))
	elif id.begins_with("rename:"):
		_renaming = int(id.substr(7))
		_name_edit.text = ""
		_name_edit.visible = true
		_name_edit.grab_focus()
	elif id.begins_with("release:"):
		var cid := int(id.substr(8))
		if _confirm_release == cid:
			_send(RELEASE, cid)
			_confirm_release = -1
		else:
			_confirm_release = cid
	elif id.begins_with("sample:"):
		var sid := int(id.substr(7))
		if _sample_a == sid:
			_sample_a = -1
		elif _sample_b == sid:
			_sample_b = -1
		elif _sample_a < 0:
			_sample_a = sid
		else:
			_sample_b = sid
	elif id == "egg":
		_send(ENGINEER_EGG, _sample_a, maxi(0, _sample_b))
		_sample_a = -1
		_sample_b = -1
	elif id.begins_with("hatch:"):
		_send(HATCH_EGG, 0, int(id.substr(6)))
	elif id.begins_with("register:"):
		_send(REGISTER, 0, int(id.substr(9)))
	elif id.begins_with("chassis:"):
		_chassis = id.substr(8)
		_modules.clear()
		_refit = 0
	elif id.begins_with("refit:"):
		_refit = int(id.substr(6))
		for item: Dictionary in items:
			if int(item.get("id", 0)) == _refit:
				var record := _droid_record(item)
				_chassis = record[1] if record.size() > 1 else ""
				_modules = Array(record[9].split(",", false)) if record.size() > 9 else []
				_refit_extra = record.size() > 12 and record[12] == "1"
	elif id.begins_with("module:"):
		var mid := id.substr(7)
		if _modules.has(mid):
			_modules.erase(mid)
		elif _modules.size() < _bays():
			_modules.append(mid)
	elif id == "assemble":
		if _refit != 0:
			_send(REFIT, 0, _refit, "", ",".join(_modules))
		else:
			_send(ASSEMBLE, 0, 0, _chassis, ",".join(_modules))
	elif id.begins_with("sliceitem:"):
		_slice_item = int(id.substr(10))
	elif id.begins_with("slice:"):
		_slice = id.substr(6)
	elif id.begins_with("askslice:"):
		_send(SLICE_REQUEST, 0, _slice_item, _slice, id.substr(9))
	elif id.begins_with("jobyes:"):
		_send(SLICE_ANSWER, int(id.substr(7)), 0, "", "", 1)
	elif id.begins_with("jobno:"):
		_send(SLICE_ANSWER, int(id.substr(6)), 0, "", "", 0)
	elif id == "do_slice":
		_send(SLICE, 0, _slice_item, _slice)
	queue_redraw()


func _on_rename_submitted(new_name: String) -> void:
	if _renaming >= 0 and new_name.strip_edges() != "":
		_send(RENAME, _renaming, 0, "", new_name.strip_edges())
	_renaming = -1
	_name_edit.visible = false
	queue_redraw()
