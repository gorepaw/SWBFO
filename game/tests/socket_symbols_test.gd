# Checks how gear shows its augment sockets (bug report 271: "tooltip says
# Augments: empty, still unclear how many slots. socket number should be
# indicated by some sort of small symbol in the inventory too"):
# 1. The tooltip's line always gives the count, "Augment Sockets: 1/2", then
#    each fitted augment ("- Precision Barrel"); a card's say "Emblem Slots";
#    nothing for an item with no sockets.
# 2. The symbols' reading (ItemTooltip.socket_flags): a bool a socket, true
#    where one is fitted, none for 0 sockets or no store.
# 3. The Gear & Loadouts screen at each window size: a socketed row in the item
#    list draws a diamond a socket (the right ones solid), inside its row and
#    clear of the row's name; an unsocketed row draws none; a socketed item
#    worn in a gear slot draws them between its name and its [x], inside the
#    slot and clear of the name.
# Pass a path prefix as the first user argument to save a screenshot of each
# size (<prefix>_sockets_<w>x<h>.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")
const ItemTooltip = preload("res://ui/item_tooltip.gd")

const SIZES := [Vector2(1920, 1080), Vector2(1600, 900), Vector2(1366, 768), Vector2(1280, 720), Vector2(1024, 768),
		Vector2(800, 600)]
const CATALOG := [
	{"id": "wp_rifle_e11", "name": "E-11 Blaster Rifle", "kind": "weapon", "slot": "primary"},
	{"id": "arm_chest", "name": "Kashyyykian Hunting Chestplate", "kind": "armor", "slot": "chest"},
	{"id": "sabacc_card", "name": "Sabacc Card", "kind": "sabacc_card", "slot": ""},
]
const INVENTORY := [
	{"id": 1, "def_id": "wp_rifle_e11", "grade": 1, "mark": 0, "quantity": 1,
			"color_json": "{\"mods\":\"mod_precision_barrel\",\"sockets\":\"2\"}"},  # 1 of 2 fitted
	{"id": 2, "def_id": "wp_rifle_e11", "grade": 1, "mark": 0, "quantity": 1, "color_json": "{}"},  # none
	{"id": 3, "def_id": "arm_chest", "grade": 3, "mark": 10, "quantity": 1,
			"color_json": "{\"sockets\":\"3\"}"},  # 3 empty, a long name
	{"id": 4, "def_id": "wp_rifle_e11", "grade": 1, "mark": 0, "quantity": 1,
			"color_json": "{\"sockets\":\"2\"}"},  # 2 empty
]


class StubStore extends RefCounted:
	func compute_loadout_stats(_species: String, _lo: Dictionary, _inv: Array, _resolved: bool) -> Dictionary:
		return {"max_health": 415.0, "run_speed": 7.0, "max_energy": 100.0, "armor_class": "none",
				"mitigation": 0.0, "mitigation_laser": 0.0, "mitigation_ballistic": 0.0, "mitigation_explosive": 0.0}

	func item_sockets(def_id: String, color_json: String) -> int:
		var d: Variant = JSON.parse_string(color_json if color_json != "" else "{}")
		if def_id == "" or not d is Dictionary:
			return 0
		var mods: String = str((d as Dictionary).get("mods", ""))
		return clampi(maxi(int((d as Dictionary).get("sockets", "0")), 0 if mods == "" else mods.split(",").size()), 0, 3)

	func resolve_item_stats(def_id: String, _grade := 1, _mark := 0, color_json := "{}") -> Dictionary:
		var names := PackedStringArray()
		if color_json.contains("mod_precision_barrel"):
			names.append("Precision Barrel")
		return {"modules": names, "sockets": item_sockets(def_id, color_json)}


var _inv: InventoryScreen
var _frames := 0
var _shot := ""


func _fail(msg: String) -> void:
	push_error("socket_symbols_test: " + msg)
	quit(1)


func _lines_of(def: Dictionary, inst: Dictionary) -> PackedStringArray:
	var out := PackedStringArray()
	for line: Dictionary in ItemTooltip.build_lines(def, inst, StubStore.new()):
		out.append(str(line.get("text", "")))
	return out


func _check_text() -> String:
	var rifle: Dictionary = CATALOG[0]
	var two_empty := _lines_of(rifle, INVENTORY[3])
	if not two_empty.has("Augment Sockets: 0/2"):
		return "2 empty sockets: no \"Augment Sockets: 0/2\" in %s" % [two_empty]
	var one_of_two := _lines_of(rifle, INVENTORY[0])
	if not one_of_two.has("Augment Sockets: 1/2") or not one_of_two.has("- Precision Barrel"):
		return "1 of 2 fitted: no \"Augment Sockets: 1/2\" and \"- Precision Barrel\" in %s" % [one_of_two]
	for line in one_of_two + two_empty:
		if line.begins_with("Augments"):
			return "the old \"Augments:\" line is still there: %s" % line
	var none := _lines_of(rifle, INVENTORY[1])
	for line in none:
		if line.contains("Socket") or line.contains("Augment"):
			return "no sockets, but the tooltip says \"%s\"" % line
	var card := _lines_of(CATALOG[2], {"id": 9, "def_id": "sabacc_card", "color_json": "{\"sockets\":\"1\"}"})
	if not card.has("Emblem Slots: 0/1"):
		return "a Sabacc card's slots: %s" % [card]
	# The symbols' reading.
	var store := StubStore.new()
	if ItemTooltip.socket_flags(store, INVENTORY[0]) != [true, false]:
		return "1 of 2 fitted reads %s" % [ItemTooltip.socket_flags(store, INVENTORY[0])]
	if ItemTooltip.socket_flags(store, INVENTORY[2]) != [false, false, false]:
		return "3 empty reads %s" % [ItemTooltip.socket_flags(store, INVENTORY[2])]
	if not ItemTooltip.socket_flags(store, INVENTORY[1]).is_empty() \
			or not ItemTooltip.socket_flags(null, INVENTORY[0]).is_empty():
		return "no sockets, or no store, still reads a symbol"
	return ""


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	var why := _check_text()
	if why != "":
		return _fail(why)
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		return _fail("missing hud art")
	_inv = InventoryScreen.new(art)
	root.add_child(_inv)
	_inv.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_inv.position = Vector2.ZERO
	_inv.store = StubStore.new()
	_inv.catalog = CATALOG.duplicate(true)
	_inv.inventory = INVENTORY.duplicate(true)
	# The rifle with one of two fitted and the long-named chest piece are worn.
	_inv.loadouts = [{"slot_index": 0, "name": "Loadout 1", "primary_id": 1, "sidearm_id": 0, "secondary_id": 0,
			"gear_ids": {"chest": 3}, "appearance_ids": {}}]
	_inv.open_screen()


func _marks(kind: String) -> Dictionary:
	var out := {}
	for m: Dictionary in _inv.socket_marks:
		if str(m["kind"]) == kind:
			out[int(m["id"])] = m
	return out


func _check_marks(label: String) -> String:
	var rows := _marks("row")
	var slots := _marks("slot")
	for id in rows:
		if not [1, 3, 4].has(id):
			return "%s: a row for item %d, which has no sockets" % [label, id]
	for want: Array in [[1, [true, false]], [3, [false, false, false]], [4, [false, false]]]:
		if not rows.has(want[0]):
			return "%s: no diamonds on item %d's row (%s)" % [label, want[0], rows.keys()]
		var m: Dictionary = rows[want[0]]
		var why := _check_one(label + " row %d" % want[0], m, want[1])
		if why != "":
			return why
	var worn := {1: [true, false], 3: [false, false, false]}
	for id in worn:
		if not slots.has(id):
			return "%s: no diamonds on the slot holding item %d (%s)" % [label, id, slots.keys()]
		var why := _check_one(label + " slot %d" % id, slots[id], worn[id])
		if why != "":
			return why
		# Clear of the slot's [x] at the slot's right end.
		var area: Rect2 = slots[id]["area"]
		for r: Rect2 in slots[id]["rects"]:
			if r.end.x > area.end.x - 20.0 * _inv.u:
				return "%s slot %d: a diamond %s runs under the [x] (slot %s)" % [label, id, r, area]
	return ""


func _check_one(label: String, m: Dictionary, flags: Array) -> String:
	var rects: Array = m["rects"]
	if rects.size() != flags.size() or m["flags"] != flags:
		return "%s: %d diamonds %s, wanted %s" % [label, rects.size(), m["flags"], flags]
	var area: Rect2 = m["area"]
	var prev := -1.0e9
	for r: Rect2 in rects:
		if not area.encloses(r):
			return "%s: a diamond %s is outside %s" % [label, r, area]
		if r.position.x < float(m["text_end"]) + 2.0:
			return "%s: a diamond at x %.1f overlaps the text, which ends at %.1f" % [label, r.position.x, float(m["text_end"])]
		if r.position.x < prev:
			return "%s: the diamonds overlap each other" % label
		prev = r.end.x
	return ""


func _process(_delta: float) -> bool:
	if _inv == null:
		quit(1)
		return true
	_frames += 1
	var i := (_frames - 1) / 2
	if i >= SIZES.size():
		print("socket_symbols_test: all passed")
		quit(0)
		return true
	var s: Vector2 = SIZES[i]
	if _frames % 2 == 1:
		_inv.size = s
		_inv.queue_redraw()
		return false
	var label := "%dx%d" % [int(s.x), int(s.y)]
	var why := _check_marks(label)
	if why != "":
		_fail(why)
		return true
	if _shot != "":
		root.get_texture().get_image().save_png("%s_sockets_%dx%d.png" % [_shot, int(s.x), int(s.y)])
	return false
