# Stage 12: the datapad, in Battlefront II's frame. Everything the Wave 7B
# and 7C professions keep that isn't a button on the HUD:
#
#   Kit         the active loadout's abilities and being open to bounty hunters
#   Companions  hatched and registered creatures and droids: field or
#               store one, Equip one (the loadout's Companion Slot: the one
#               the companion_summon key fields), train a mount, rename, release
#   Lab         the DNA samples you hold (destroy one); hatch eggs and register droids you
#               carry. (Eggs are engineered at a Food & Chemical station's
#               Gene Lab, droids assembled and refitted at a Weapon & Droid
#               station's Droids: workbench_screen.gd.)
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

const ItemGrade = preload("res://ui/item_grade.gd")
const ItemTooltip = preload("res://ui/item_tooltip.gd")
const MARK_NUMERALS := ["", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X"]
# The Mk XP bar, as the professions screen's XP bars (docs/COMPANIONS.md, 8); greyed while its owner's level holds the Mk back.
const BAR_BACK := Color(0.08, 0.1, 0.14, 0.9)
const BAR_FILL := Color(0.95, 0.72, 0.25, 0.9)
const BAR_LOCKED := Color(0.4, 0.42, 0.47, 0.35)

signal request(action: int, id: String, target: int, position: Vector3, amount: int, item_id: int, text: String)
signal closed
signal city_page_requested(hall: int, city: String)  # Civic Office robes: a city's page from anywhere in it
# The player's choice for the ability bar: put `ability` on key `slot` (0..9),
# take it off the bar (slot -1), or (ability "") set the bar back to filling
# itself. SpecialistUI keeps the layout.
signal bar_edit(ability: String, slot: int)

# net::SpecialistRequest::Action
const SUMMON := 1
const DISMISS := 2
const RENAME := 4
const RELEASE := 5
const MOUNT := 6
const HATCH_EGG := 8
const REGISTER := 11
const SLICE := 21
const BOUNTY_FLAG := 23
const COMPANION_SLOT := 25
const CHOOSE_INSPIRATION := 27
const SLICE_REQUEST := 29
const SLICE_ANSWER := 30
const DISCARD_SAMPLE := 33
const FIT_COMPANION_AUGMENT := 34
const PICK_COMPANION_PERK := 35
const SWITCH_COMPANION_BEHAVIOR := 36
const PACK_COMPANION := 37  # a creature into a Creature Carrier, a droid into its item (docs/COMPANIONS.md, 7)

const TABS := ["Kit", "Companions", "Lab", "Slicing", "Inspiration", "Structures"]
const STRUCTURES_TAB := 5
const BAR_KEYS := 10  # the ability bar's keys (SpecialistUI.ABILITY_KEYS)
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
var bar_ids: Array = []    # the ability on each of the bar's ten keys now ("" empty)
var painted_marks: Array = []  # the Companions tab's Mk bars and Enhancement Slot icons last painted: {kind, rect, ...} (screen_fit_test)

var _tab := 0
var _scroll := 0
var _slice_item := -1
var _slice := ""
var _confirm_release := -1
var _confirm_discard := -1  # a DNA sample's id: Destroy clicked once, "Sure?" now
var _defs := {}
var _name_edit: LineEdit
var _renaming := -1
# A companion's detail (docs/COMPANIONS.md, 4): its id (-1: the list), the
# socket picked (-1: none), and an augment clicked once over a filled socket.
var _detail := -1
var _detail_tab := 0  # a companion's detail: 0 its augments, 1 its companion perks
var _aug_socket := -1
var _confirm_fit := -1
var _confirm_pack := -1  # a companion's id: Pack clicked once, "Sure?" now
# The Structures tab.
var structures: Array = []      # take_structure_reply()'s, merged by id
var civic_hall := 0             # the hall of the city you stand in, while you wear a Civic Office robe
var civic_city := ""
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
	_confirm_discard = -1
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
	return ItemTooltip.def_or_retired(_defs, def_id)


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
	draw_rect(rect, ui(Color(0.18, 0.22, 0.3, 0.55) if hot else Color(0.1, 0.13, 0.18, 0.4)))
	if id != "":
		region(rect, id)


func _paint() -> void:
	painted_marks.clear()
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := centered(900, 520, Vector2(0, 12))
	text("gamefont_large", "Datapad", Vector2(size.x * 0.5, box.position.y - 44 * u), "Center", ACCENT)
	draw_rect(box, ui(Color(0.04, 0.05, 0.07, 0.92)))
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
		3: _paint_slicing(body)
		4: _paint_inspiration(body)
		5: _paint_structures(body)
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
		var bx := rect.end.x - 8 * u - BAR_KEYS * 26 * u
		text("gamefont_tiny", "Bar", Vector2(bx - 8 * u, y + 24 * u), "Right", DIM, 0.9)
		for n in BAR_KEYS:
			button(Rect2(bx + n * 26 * u, y + 20 * u, 24 * u, 21 * u),
					str(key_names.get("ability_%d" % (n + 1), str((n + 1) % 10))), "bar:%s:%d" % [ability, n], on_key == n)
		text("gamefont_tiny", "%s %d  ·  %ds cooldown%s" % [str(a.get("profession", "")).capitalize(), int(a.get("level", 1)),
				int(a.get("cooldown", 0)), "" if str(a.get("where", "both")) == "both" else "  ·  " + str(a.get("where")) + " only"],
				Vector2(rect.end.x - 8 * u, y + 5 * u), "Right", DIM, 0.9)
		# (Cut short of the key buttons.)
		var description := fit_text("gamefont_tiny", str(a.get("description", "")), bx - rect.position.x - 44 * u, 0.9)
		text("gamefont_tiny", description, Vector2(rect.position.x + 8 * u, y + 24 * u), "Left", TEXT, 0.9)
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
		text("gamefont_small", "Hatch an egg (Creature Handler) or register a droid.",
				Vector2(body.get_center().x, y + 40 * u), "Center", DIM)
		return
	if _renaming >= 0:
		_name_edit.position = Vector2(body.position.x, body.end.y - 30 * u)
		_name_edit.size = Vector2(300 * u, 26 * u)
	for c: Dictionary in list:
		if int(c["id"]) == _detail:
			_paint_companion_detail(Rect2(body.position.x, y, body.size.x, body.end.y - y), c)
			return
	_detail = -1
	_scroll = clampi(_scroll, 0, maxi(0, list.size() - 7))
	for i in mini(7, list.size() - _scroll):
		var c: Dictionary = list[_scroll + i]
		var id := int(c["id"])
		var tpl := _companion_template(str(c.get("template", "")))
		var rect := Rect2(body.position.x, y, body.size.x, 46 * u)
		_row(rect, "", id == active or id == second)
		var bx := rect.end.x - 8 * u
		var buttons := [["Release" if _confirm_release != id else "Sure?", "release:%d" % id],
				["More", "detail:%d" % id],
				# (Equip: the loadout's Companion Slot, the one the summon key
				# fields; it said "Slot", and the owner couldn't find it: bug report 302.)
				["Equip" if slot != id else "Equipped", "slot:%d" % id]]
		if bool(tpl.get("mountable", false)) and not bool(c.get("mount", false)):
			buttons.append(["Train mount", "mount:%d" % id])
		var out := id == active or id == second
		buttons.append(["Store" if out else "Field", ("store:%d" if out else "field:%d") % id])
		for b: Array in buttons:
			var w := 92.0 * u if str(b[0]) != "Train mount" else 120.0 * u
			bx -= w
			button(Rect2(bx, y + 10 * u, w, 26 * u), str(b[0]), str(b[1]), str(b[0]) == "Equipped")
			bx -= 4 * u
		# Its name and stats stop short of the first button (the stat line ran under
		# them, bug report 251); More has the whole of it.
		var room := bx - rect.position.x - 12 * u
		var left := rect.position.x + 8 * u
		var slots_w := _slots_width(int(c.get("sockets", 0)), 9.0 * u)
		# Its name in its grade's color, as items' (docs/COMPANIONS.md), its Enhancement Slots at the end of that line,
		# its stats and, under them, its progress toward the next Mk (bug report 252).
		var title := _companion_title(c, tpl)
		if id == slot:
			title = "[%s] %s" % [_summon_key(), title]  # the equipped one: the key that fields it
		text("gamefont_small", fit_text("gamefont_small", title, room - slots_w - (6.0 * u if slots_w > 0.0 else 0.0)),
				Vector2(left, y + 3 * u), "Left", ItemGrade.color_of(int(c.get("grade", 1))))
		_paint_slots(c, Vector2(left + room - slots_w, y + 5 * u), 9.0 * u)
		text("gamefont_tiny", fit_text("gamefont_tiny", _traits(c, tpl), room, 0.9), Vector2(left, y + 19 * u), "Left", DIM, 0.9)
		_paint_mark_bar(Rect2(left, y + 37 * u, room, 5 * u), c, tpl, false)
		y += 50 * u
	scrollbar(Rect2(body.end.x + 5 * u, body.position.y + 28 * u, 8 * u, 7 * 50 * u - 4 * u), "_scroll", 7, list.size())
	if _renaming < 0:
		text("gamefont_tiny", fit_text("gamefont_tiny", companions_hint(_hover, slot, _summon_key()), body.size.x, 0.85),
				Vector2(body.position.x, body.end.y - 26 * u), "Left", DIM, 0.85)


# The summon key's name ("Y"), from key_names.
func _summon_key() -> String:
	var key := str(key_names.get("companion_summon", ""))
	return key if key != "" else "Y"


# The Companions list's line under the rows (bug report 302): what Equip does
# while the cursor is on an Equip button, else whether one is equipped.
static func companions_hint(hover: String, slot: int, key: String) -> String:
	if hover.begins_with("slot:"):
		if int(hover.substr(5)) == slot:
			return "Equipped: %s fields it. Click to unequip; %s then fields the first you can." % [key, key]
		return "Equip: %s fields this one (this loadout's companion; each loadout keeps its own)." % key
	if slot == 0:
		return "None equipped: %s fields the first you can. Equip one to choose (each loadout keeps its own)." % key
	return "%s fields the equipped one, marked [%s]. Each loadout keeps its own." % [key, key]


# A companion's line: Mk, grade, lean, health, a hit, role and primary
# function (its progress is the Mk bar, its Enhancement Slots the icons).
func _traits(c: Dictionary, tpl: Dictionary) -> String:
	var mark := int(c.get("mark", 0))
	var modules: PackedStringArray = c.get("modules", PackedStringArray())
	var names := PackedStringArray()
	for m in modules:
		names.append(str(_book_entry("modules", m).get("name", m)))
	return "Mk %s %s %s  ·  %d health  %d a hit  ·  %s%s%s" % [
			MARK_NUMERALS[clampi(mark, 0, 10)] if mark > 0 else "0", str(c.get("grade_name", "Standard")),
			str(c.get("lean", "Balanced")), roundi(float(c.get("max_health", 0.0))),
			roundi(float(c.get("hit_damage", 0.0))), str(tpl.get("role", "")),
			"  ·  " + ", ".join(names) if not names.is_empty() else "",
			"  ·  mount trained" if bool(c.get("mount", false)) else ""]


# The specialist book's module or augment of an id ({} if none).
func _book_entry(list: String, id: String) -> Dictionary:
	for e: Dictionary in book.get(list, []):
		if str(e.get("id", "")) == id:
			return e
	return {}


# A companion's detail: rename, and its augment sockets (docs/COMPANIONS.md,
# 4): pick a socket, then an augment you carry that fits. Fitting over a
# filled socket destroys what's there (as gear's), so that asks twice.
func _paint_companion_detail(body: Rect2, c: Dictionary) -> void:
	var id := int(c["id"])
	var tpl := _companion_template(str(c.get("template", "")))
	var x := body.position.x
	var y := body.position.y
	button(Rect2(x, y, 92 * u, 26 * u), "Back", "detail:-1")
	button(Rect2(x + 96 * u, y, 92 * u, 26 * u), "Rename", "rename:%d" % id)
	# Into a Creature Carrier (an Empty one used) or, a droid, its droid item:
	# to trade, sell or bank (docs/COMPANIONS.md, 7). Asks twice.
	button(Rect2(x + 192 * u, y, 92 * u, 26 * u), "Sure?" if _confirm_pack == id else "Pack", "pack:%d" % id)
	text("gamefont_small", fit_text("gamefont_small", _companion_title(c, tpl), body.end.x - 224 * u - (x + 296 * u)),
			Vector2(x + 296 * u, y + 4 * u), "Left", ItemGrade.color_of(int(c.get("grade", 1))))
	button(Rect2(body.end.x - 216 * u, y, 120 * u, 26 * u), "Enhancements", "dtab:0", _detail_tab == 0)
	button(Rect2(body.end.x - 92 * u, y, 92 * u, 26 * u), "Perks", "dtab:1", _detail_tab == 1)
	y += 34 * u
	# Its stats, its Enhancement Slots (icons, filled or empty) at the line's end, and its progress toward the next Mk.
	var slots_w := _slots_width(int(c.get("sockets", 0)), 12.0 * u)
	var slots_note := 0.0
	if slots_w > 0.0:
		var note_w: float = art.text_width("gamefont_tiny", "Enhancement Slots", u * 0.9)
		slots_note = slots_w + note_w + 18.0 * u
		text("gamefont_tiny", "Enhancement Slots", Vector2(body.end.x - slots_w - 8 * u, y), "Right", DIM, 0.9)
		_paint_slots(c, Vector2(body.end.x - slots_w, y - 1 * u), 12.0 * u)
	text("gamefont_tiny", fit_text("gamefont_tiny", _traits(c, tpl), body.size.x - slots_note, 0.9), Vector2(x, y), "Left", DIM, 0.9)
	_paint_mark_bar(Rect2(x, y + 20 * u, body.size.x, 24 * u), c, tpl, true)
	y += 52 * u
	if _detail_tab == 1:
		_paint_companion_perks(Rect2(x, y, body.size.x, body.end.y - y), c, tpl)
		return
	var half := (body.size.x - 18 * u) * 0.5
	var sockets := clampi(int(c.get("sockets", 0)), 0, 3)
	var fitted: PackedStringArray = c.get("augments", PackedStringArray())
	text("gamefont_small", "Enhancement Slots", Vector2(x, y), "Left", TEXT)
	var ly := y + 26 * u
	if _aug_socket >= sockets:
		_aug_socket = -1
	for s in sockets:
		var aid := str(fitted[s]) if s < fitted.size() else ""
		var rect := Rect2(x, ly, half, 28 * u)
		_row(rect, "socket:%d" % s, s == _aug_socket)
		text("gamefont_tiny", "Slot %d: %s" % [s + 1, str(_book_entry("augments", aid).get("name", aid)) if aid != "" else "empty"],
				Vector2(rect.position.x + 8 * u, ly + 7 * u), "Left", ACCENT if s == _aug_socket else (TEXT if aid != "" else DIM))
		ly += 30 * u
	if sockets == 0:
		text("gamefont_tiny", "No Enhancement Slots: a companion rolls 0 to 3 when it's hatched or built.",
				Vector2(x + 8 * u, ly + 6 * u), "Left", DIM, 0.9)
	# The augments carried that fit it (a creature's or a droid's).
	var rx := x + half + 18 * u
	text("gamefont_small", "Enhancements you carry", Vector2(rx, y), "Left", TEXT)
	var ry := y + 26 * u
	var kind := str(tpl.get("kind", "creature"))
	var any := false
	for item: Dictionary in items:
		var aug := _book_entry("augments", str(item.get("def_id", "")))
		if aug.is_empty() or str(aug.get("fits", "")) != kind:
			continue
		if ry > body.end.y - 64 * u:
			break
		any = true
		var iid := int(item["id"])
		var rect := Rect2(rx, ry, half, 40 * u)
		_row(rect, "")
		text("gamefont_tiny", str(aug.get("name", _item_name(item))), Vector2(rect.position.x + 8 * u, ry + 4 * u), "Left", TEXT)
		text("gamefont_tiny", str(aug.get("description", "")), Vector2(rect.position.x + 8 * u, ry + 21 * u), "Left", DIM, 0.8)
		var filled := _aug_socket >= 0 and _aug_socket < fitted.size() and str(fitted[_aug_socket]) != ""
		button(Rect2(rect.end.x - 76 * u, ry + 7 * u, 70 * u, 26 * u), "Sure?" if _confirm_fit == iid and filled else "Fit",
				"fitaug:%d" % iid, false, false, _aug_socket >= 0)
		ry += 44 * u
	if not any:
		text("gamefont_tiny", "None that fit. %s enhancements are crafted at a workbench (Companion Enhancements)." % (
				"Droid" if kind == "droid" else "Creature"), Vector2(rx + 8 * u, ry + 6 * u), "Left", DIM, 0.85)
	text("gamefont_tiny", "Pick a slot, then an enhancement. Fitting over one destroys it. Not in a fight.",
			Vector2(x, body.end.y - 26 * u), "Left", DIM, 0.85)


# A companion's perks (docs/COMPANIONS.md, 3): at each Mk it has reached, one
# of three (free to change, out of a fight); a pick it does itself can be
# switched off. The one under the mouse is described below.
func _paint_companion_perks(body: Rect2, c: Dictionary, tpl: Dictionary) -> void:
	var x := body.position.x
	var y := body.position.y
	var mark := int(c.get("mark", 0))
	var picks: PackedInt32Array = c.get("perks", PackedInt32Array())
	var off := int(c.get("behaviors_off", 0))
	var support := str(tpl.get("role", "")) == "support"
	for m in c.get("modules", PackedStringArray()):
		support = support or str(_book_entry("modules", m).get("role", "")) == "support"
	var label_w := 52 * u
	var switch_w := 60 * u
	var col_w := (body.size.x - label_w - switch_w - 12 * u) / 3.0
	var row_h := 27 * u
	var hovered := {}
	for t in 10:
		var mk := t + 1
		var reached := mark >= mk
		var ry := y + t * row_h
		text("gamefont_tiny", "Mk %s" % MARK_NUMERALS[mk], Vector2(x, ry + 6 * u), "Left", TEXT if reached else DIM)
		var picked := picks[t] if t < picks.size() else 0
		for col in 3:
			var perk := _perk_at(mk, col)
			var bid := "perk:%d:%d" % [mk, col + 1]
			var rect := Rect2(x + label_w + col * col_w, ry, col_w - 4 * u, row_h - 3 * u)
			button(rect, str(perk.get("name", "?")), bid, picked == col + 1, false, reached)
			if not reached:
				region(rect, "pinfo:%d:%d" % [mk, col + 1])  # (described, not picked)
			if _hover == bid or _hover == "pinfo:%d:%d" % [mk, col + 1]:
				hovered = perk
		var chosen := _perk_at(mk, picked - 1) if picked > 0 else {}
		if str(chosen.get("behavior", "")) != "":
			var is_on := (off & (1 << t)) == 0
			button(Rect2(body.end.x - switch_w, ry, switch_w, row_h - 3 * u), "On" if is_on else "Off",
					"behav:%d:%d" % [mk, 0 if is_on else 1], is_on)
	var hint := "At each Mk it has reached it knows one of three. Free to change, out of a fight; what it does itself can be switched off."
	if mark <= 0:
		hint = "No companion perks yet: it learns its first at Mk I, from fighting with it out."
	if not hovered.is_empty():
		var said := str(hovered.get("support", "")) if support else ""
		hint = "%s (Mk %s): %s" % [str(hovered.get("name", "")), MARK_NUMERALS[int(hovered.get("mark", 1))],
				said if said != "" else str(hovered.get("description", ""))]
	text("gamefont_tiny", hint, Vector2(x, body.end.y - 26 * u), "Left", DIM, 0.85)


# The companion perk at Mk `mk`, column `col` (0..2) ({} if none).
func _perk_at(mk: int, col: int) -> Dictionary:
	for p: Dictionary in book.get("companion_perks", []):
		if int(p.get("mark", 0)) == mk and int(p.get("column", -1)) == col:
			return p
	return {}


# A companion's name with what it is and where it came from, "Eopie  (hatched)"
# or "Biter  (Eopie, hatched)": a name that is its species' says the species once.
func _companion_title(c: Dictionary, tpl: Dictionary) -> String:
	var given := str(c.get("name", ""))
	var species := str(tpl.get("name", c.get("template", "")))
	var parts := PackedStringArray()
	if given.nocasecmp_to(species) != 0 and species != "":
		parts.append(species)
	if str(c.get("origin", "")) != "":
		parts.append(str(c.get("origin")))
	return given if parts.is_empty() else "%s  (%s)" % [given, ", ".join(parts)]


# What holds its next Mk back, its owner's level: "Mk VII unlocks at Creature
# Handler 70" ("" when the level's there, or at Mk X). Held, it earns nothing
# toward it (add_companion_progress), so its bar is greyed.
func _mark_hold(c: Dictionary, tpl: Dictionary) -> String:
	var mark := int(c.get("mark", 0))
	if mark >= 10:
		return ""
	var droid := str(tpl.get("kind", "")) == "droid"
	var need := (mark + 1) * 10
	if _level("droid_operations" if droid else "creature_handler") >= need:
		return ""
	return "Mk %s unlocks at %s %d" % [MARK_NUMERALS[mark + 1], "Droid Operations" if droid else "Creature Handler", need]


# Its XP toward the next Mk (docs/COMPANIONS.md, 1; mark_xp of mark_cost, as the
# professions screen's XP bars): in a list row a thin bar with "45/120" over its
# end; in the detail, "Toward Mk I", the bar and "45 / 120". Greyed while its
# owner's level holds the Mk back, and there (the detail only) it says so.
func _paint_mark_bar(rect: Rect2, c: Dictionary, tpl: Dictionary, detail: bool) -> void:
	var mark := int(c.get("mark", 0))
	var cost := int(c.get("mark_cost", 0))
	var maxed := mark >= 10
	var hold := _mark_hold(c, tpl)
	var fraction := 1.0 if maxed else (0.0 if hold != "" or cost <= 0 else clampf(float(c.get("mark_xp", 0.0)) / cost, 0.0, 1.0))
	var amount := "" if hold != "" else ("Mk X" if maxed else ("%d / %d" if detail else "%d/%d") % [floori(float(c.get("mark_xp", 0.0))), cost])
	var bar := rect
	if detail:
		text("gamefont_tiny", "Mk X: fully raised" if maxed else "Toward Mk %s" % MARK_NUMERALS[mark + 1],
				Vector2(rect.position.x, rect.position.y), "Left", DIM, 0.9)
		text("gamefont_tiny", hold if hold != "" else amount, Vector2(rect.end.x, rect.position.y), "Right",
				ACCENT if hold != "" else TEXT, 0.9)
		bar = Rect2(rect.position.x, rect.position.y + 17 * u, rect.size.x, 6 * u)
	else:
		var amount_w: float = art.text_width("gamefont_tiny", amount, u * 0.75)
		if amount != "":
			text("gamefont_tiny", amount, Vector2(rect.end.x, rect.position.y - 4 * u), "Right", DIM, 0.75)
			bar.size.x = maxf(8.0 * u, rect.size.x - amount_w - 6 * u)
	draw_rect(bar, ui(BAR_BACK))
	if hold != "":
		draw_rect(bar, ui(BAR_LOCKED))
	else:
		draw_rect(Rect2(bar.position, Vector2(bar.size.x * fraction, bar.size.y)), ui(BAR_FILL))
	painted_marks.append({"kind": "bar", "rect": bar, "locked": hold != "", "fraction": fraction})


# The width of `n` slot icons of `px` pixels (0 for none).
func _slots_width(n: int, px: float) -> float:
	var k := clampi(n, 0, 3)
	return 0.0 if k == 0 else k * (px + 3.0 * u) - 3.0 * u


# A companion's Enhancement Slots as small diamonds from `at`: filled (an
# enhancement fitted) solid, empty an outline (bug report 252).
func _paint_slots(c: Dictionary, at: Vector2, px: float) -> void:
	var fitted: PackedStringArray = c.get("augments", PackedStringArray())
	var flags: Array = []
	for s in clampi(int(c.get("sockets", 0)), 0, 3):
		flags.append(s < fitted.size() and str(fitted[s]) != "")
	# (The same diamonds gear's sockets show: ItemTooltip.draw_socket_pips.)
	var rects := ItemTooltip.draw_socket_pips(self, at, flags, px)
	for s in rects.size():
		painted_marks.append({"kind": "slot", "rect": rects[s], "filled": flags[s]})


# Fits augment item `iid` into the picked socket of the companion shown; over
# a filled one, only on the second click.
func _fit_augment(iid: int) -> void:
	if _detail < 0 or _aug_socket < 0:
		return
	for c: Dictionary in spec.get("companions", []):
		if int(c["id"]) != _detail:
			continue
		var fitted: PackedStringArray = c.get("augments", PackedStringArray())
		var filled := _aug_socket < fitted.size() and str(fitted[_aug_socket]) != ""
		if filled and _confirm_fit != iid:
			_confirm_fit = iid
			return
		_send(FIT_COMPANION_AUGMENT, _detail, iid, "", "", _aug_socket)
		_confirm_fit = -1


func _paint_lab(body: Rect2) -> void:
	var samples: Array = spec.get("samples", [])
	var half := (body.size.x - 18 * u) * 0.5
	var x := body.position.x
	var y := body.position.y
	text("gamefont_small", "DNA samples %d/%d (Bio-Engineer %d)" % [samples.size(), MAX_SAMPLES, _level("bio_engineer")],
			Vector2(x, y), "Left", TEXT)
	y += 26 * u
	# The case holds up to MAX_SAMPLES: as many rows as fit above the note, the wheel scrolls.
	var list_top := y
	var shown := maxi(1, int((body.end.y - 34 * u - list_top) / (30 * u)))
	_scroll = clampi(_scroll, 0, maxi(0, samples.size() - shown))
	for i in mini(shown, samples.size() - _scroll):
		var s: Dictionary = samples[_scroll + i]
		var tpl := _companion_template(str(s.get("template", "")))
		var rect := Rect2(x, y, half, 28 * u)
		var sid := int(s.get("id", 0))
		_row(rect, "")
		text("gamefont_tiny", "%s  Q%d" % [str(tpl.get("name", s.get("template", ""))), roundi(float(s.get("quality", 0.0)) * 100)],
				Vector2(rect.position.x + 8 * u, y + 7 * u), "Left", TEXT)
		# Samples aren't items (no dropping or selling one): Destroy, then Sure?.
		button(Rect2(rect.end.x - 86 * u, y + 2 * u, 80 * u, 24 * u), "Sure?" if _confirm_discard == sid else "Destroy",
				"discard:%d" % sid)
		y += 30 * u
	if samples.is_empty():
		text("gamefont_tiny", "Sample creatures with your kit's Sample DNA.", Vector2(x + 8 * u, y + 6 * u), "Left", DIM)
	elif samples.size() > shown:
		scrollbar(Rect2(x + half + 5 * u, list_top, 8 * u, shown * 30 * u - 2 * u), "_scroll", shown, samples.size())
	text("gamefont_tiny", "Engineer eggs from them at a Food & Chemical Crafting Station's Gene Lab.",
			Vector2(x, body.end.y - 22 * u), "Left", DIM, 0.85)
	# Eggs and droids carried.
	x += half + 18 * u
	y = body.position.y
	text("gamefont_small", "Eggs, droids and carriers you carry", Vector2(x, y), "Left", TEXT)
	y += 26 * u
	var any := false
	for item: Dictionary in items:
		var def_id := str(item.get("def_id", ""))
		var familiar := str(_def(def_id).get("companion", "")) != ""  # (a dungeon boss's)
		if def_id != "bio_creature_egg" and def_id != "companion_droid" and def_id != "creature_carrier" and not familiar:
			continue
		if y > body.end.y - 64 * u:
			break
		any = true
		var rect := Rect2(x, y, half, 30 * u)
		_row(rect, "")
		text("gamefont_tiny", _item_name(item), Vector2(rect.position.x + 8 * u, y + 8 * u), "Left", TEXT)
		# (A catalog egg, Yarsa's starter one, says Hatch as its def does.)
		var hatches := def_id == "bio_creature_egg" or str(_def(def_id).get("use_label", "")) == "Hatch"
		var label := "Hatch" if hatches else ("Register" if def_id == "companion_droid" else "Unpack")
		button(Rect2(rect.end.x - 96 * u, y + 2 * u, 90 * u, 26 * u), label,
				("register:%d" if def_id == "companion_droid" else "hatch:%d") % int(item["id"]))
		y += 34 * u
	if not any:
		text("gamefont_tiny", "None. Eggs are engineered at a Food & Chemical station, droids built at a Weapon & Droid one.",
				Vector2(x + 8 * u, y + 6 * u), "Left", DIM, 0.85)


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
	if civic_hall > 0:
		# A Civic Office robe (docs/TAILORING.md): the hall's City page here.
		button(Rect2(body.end.x - 240 * u, body.end.y - 30 * u, 240 * u, 26 * u),
				"%s City Hall" % civic_city, "civic_hall")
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
	elif id == "civic_hall":
		if civic_hall > 0:
			city_page_requested.emit(civic_hall, civic_city)
	elif id.begins_with("bar:"):
		var parts := id.split(":")
		var slot := int(parts[2])
		bar_edit.emit(parts[1], -1 if bar_ids.size() > slot and bar_ids[slot] == parts[1] else slot)
	elif id.begins_with("detail:"):
		_detail = int(id.substr(7))
		_detail_tab = 0
		_aug_socket = -1
		_confirm_fit = -1
		_confirm_pack = -1
	elif id.begins_with("pack:"):
		var cid := int(id.substr(5))
		if _confirm_pack == cid:
			_send(PACK_COMPANION, cid)
			_confirm_pack = -1
		else:
			_confirm_pack = cid
	elif id.begins_with("dtab:"):
		_detail_tab = int(id.substr(5))
	elif id.begins_with("perk:"):
		var parts := id.split(":")
		_send(PICK_COMPANION_PERK, _detail, 0, "", "", int(parts[1]) * 4 + int(parts[2]))
	elif id.begins_with("behav:"):
		var parts := id.split(":")
		_send(SWITCH_COMPANION_BEHAVIOR, _detail, 0, "on" if parts[2] == "1" else "off", "", int(parts[1]))
	elif id.begins_with("socket:"):
		_aug_socket = int(id.substr(7))
		_confirm_fit = -1
	elif id.begins_with("fitaug:"):
		_fit_augment(int(id.substr(7)))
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
	elif id.begins_with("discard:"):
		var sid := int(id.substr(8))
		if _confirm_discard == sid:
			_send(DISCARD_SAMPLE, sid)
			_confirm_discard = -1
		else:
			_confirm_discard = sid
	elif id.begins_with("hatch:"):
		_send(HATCH_EGG, 0, int(id.substr(6)))
	elif id.begins_with("register:"):
		_send(REGISTER, 0, int(id.substr(9)))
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
