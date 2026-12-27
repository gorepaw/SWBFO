# Checks for the inventory's categories and sorting (game/ui/inventory_screen.gd,
# game/ui/item_sort.gd), at 1920x1080 and 1360x768:
# 1. The tabs (bug reports 307-309): shields and jewelry under Armor,
#    instruments and ammo under Weapons, Junk and Medical apart, Companions;
#    Sabacc cards and mounts keep theirs.
# 2. The Rescue Beacon is at the top of every list it's in, whatever the sort.
# 3. The sort (bug report 307): no "Sort:" on the buttons, each label inside
#    its button, the row inside the panel; Mk, Grade and the rest, several at
#    once (click order is priority, again turns it, a third time takes it
#    out, x clears).
# 4. The Companions tab lists the datapad's companions; the Companion slot
#    shows the loadout's; Equip, a drop on the slot and [x] save the loadout's
#    companion (bug report 309).
# 5. The crafting station's Salvage tab sorts the same way (bug report 310).
# Pass a path prefix as the first user argument to save screenshots
# (<prefix>_inventory_<w>.png).
#
#   godot --headless --path game --script res://tests/inventory_tabs_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")
const ItemSort = preload("res://ui/item_sort.gd")

const BOOK := {"companions": {
	"kreetle": {"name": "Kreetle", "kind": "creature", "level": 1},
	"droid_battle": {"name": "Battle Droid", "kind": "droid", "level": 10},
}}

var _screen: InventoryScreen
var _failures: Array[String] = []
var _shot := ""


func _expect(ok: bool, what: String) -> void:
	if not ok:
		_failures.append(what)


func _ids() -> Array:
	return _screen._filtered.map(func(inst: Dictionary) -> String: return str(inst["def_id"]))


func _inst_ids() -> Array:
	return _screen._filtered.map(func(inst: Dictionary) -> int: return int(inst["id"]))


func _companion(id: int, template: String, name: String, mark: int, grade: int) -> Dictionary:
	return {"id": id, "template": template, "name": name, "mark": mark, "grade": grade,
			"grade_name": ["Flawed", "Standard", "Fine", "Exceptional", "Legendary"][grade], "lean": "Balanced"}


# Paints once (tracing what's drawn) and returns the trace.
func _paint(screen: Control) -> Array:
	Bf2Art.text_trace = []
	screen.queue_redraw()
	await process_frame
	await process_frame
	var trace: Array = Bf2Art.text_trace
	Bf2Art.text_trace = null
	return trace


func _region(screen: Control, id: String) -> Rect2:
	for reg: Dictionary in screen._regions:
		if str(reg["id"]) == id:
			return reg["rect"]
	return Rect2()


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	var db := OS.get_user_data_dir().path_join("inventory_tabs_test.sqlite")
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(db + suffix):
			DirAccess.remove_absolute(db + suffix)
	assert(store.open(db) == OK)
	assert(store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK, store.get_last_error())
	var catalog: Array = store.get_catalog()
	var kinds := {}
	for d: Dictionary in catalog:
		kinds[str(d["id"])] = str(d.get("kind", ""))
	# [def_id, the kind it should be, the tab it goes under]
	var items := [
		["junk_worrt_hide", "junk", "junk"], ["vehicle_speeder_bike", "vehicle", "vehicle"],
		["sabacc_plus_3", "sabacc_card", "sabacc_card"], ["sabacc_double_prismatic", "sabacc_card", "sabacc_card"],
		["vehicle_swoop_bike", "vehicle", "vehicle"], ["supply_field_rations", "supply", "medical"],
		["rescue_beacon", "supply", "other"], ["sabacc_minus_2_gilded", "sabacc_card", "sabacc_card"],
		["psg_mark1", "deflector_shield", "armor"], ["jw_heroism_necklace", "jewelry", "armor"],
		["armor_ubese_helmet", "armor", "armor"], ["instrument_slitherhorn", "instrument", "weapon"],
		["ammo_tibanna_standard", "ammo", "weapon"], ["wp_rifle_e11", "weapon", "weapon"],
		["dwb_passkey_airlock", "quest", "other"], ["ch_starter_egg", "supply", "companion"],
	]
	var inventory: Array = []
	for i in items.size():
		var want_kind: String = items[i][1]
		_expect(kinds.get(items[i][0], "?") == want_kind, "%s is a %s, not %s" % [items[i][0], kinds.get(items[i][0], "?"), want_kind])
		inventory.append({"id": 100 + i, "def_id": items[i][0], "grade": 1, "quantity": 1, "mark": 0})
	# Three more rifles to sort: Mk and grade apart.
	inventory.append({"id": 200, "def_id": "wp_rifle_e11", "grade": 3, "quantity": 1, "mark": 2})  # Exceptional Mk II
	inventory.append({"id": 201, "def_id": "wp_rifle_e11", "grade": 2, "quantity": 1, "mark": 5})  # Fine Mk V
	inventory.append({"id": 202, "def_id": "wp_rifle_e11", "grade": 3, "quantity": 1, "mark": 4})  # Exceptional Mk IV

	_screen = InventoryScreen.new(art)
	_screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_screen.position = Vector2.ZERO
	root.add_child(_screen)
	_screen.catalog = catalog
	# (No store: the list's prices fall back to SellValue, and the stats line isn't asked.)
	_screen.inventory = inventory
	_screen.companions = [_companion(7, "kreetle", "Nibbles", 3, 2), _companion(8, "droid_battle", "", 1, 4)]
	_screen.companion_book = BOOK
	_screen.loadouts = [{"slot_index": 0, "name": "Loadout 1", "primary_id": 0, "sidearm_id": 0, "secondary_id": 0,
			"gear_ids": {}, "appearance_ids": {}, "companion": "7"}]
	var saved: Array = []
	_screen.loadout_saved.connect(func(slot: int, lo: Dictionary) -> void: saved.append([slot, lo.duplicate(true)]))
	_screen.size = Vector2(1920, 1080)
	_screen.open_screen()

	# 1. The tabs.
	var tab_ids: Array = InventoryScreen.CATEGORIES.map(func(c: Array) -> String: return c[0])
	_expect(tab_ids == ["all", "weapon", "armor", "clothing", "vehicle", "companion", "ship", "sabacc_card", "housing",
			"junk", "medical", "other"], "tabs: %s" % [tab_ids])
	var by_tab := {}
	for it: Array in items:
		var def: Dictionary = {}
		for d: Dictionary in catalog:
			if str(d["id"]) == it[0]:
				def = d
				break
		var tab := InventoryScreen.tab_of(def)
		_expect((tab if tab != "" else "other") == it[2], "%s under %s, not %s" % [it[0], tab, it[2]])
	for cat: Array in [["all", "name"], ["all", "mk"], ["all", "grade"], ["other", "name"], ["medical", "value"]]:
		_screen._category = cat[0]
		_screen.sort_keys = [[cat[1], ItemSort.default_dir(cat[1])]]
		await _paint(_screen)
		var got := _ids()
		_expect(not got.is_empty() and got[0] == "rescue_beacon" if cat[0] != "medical" else not got.has("rescue_beacon"),
				"%s by %s: beacon not first: %s" % [cat[0], cat[1], got])
	for want: Array in [["weapon", ["ammo_tibanna_standard", "instrument_slitherhorn", "wp_rifle_e11"]],
			["armor", ["armor_ubese_helmet", "jw_heroism_necklace", "psg_mark1"]],
			["junk", ["junk_worrt_hide"]], ["medical", ["supply_field_rations"]],
			["sabacc_card", ["sabacc_double_prismatic", "sabacc_minus_2_gilded", "sabacc_plus_3"]],
			["vehicle", ["vehicle_speeder_bike", "vehicle_swoop_bike"]],
			["other", ["dwb_passkey_airlock", "rescue_beacon"]], ["companion", ["ch_starter_egg"]]]:
		_screen._category = want[0]
		_screen.sort_keys = []
		await _paint(_screen)
		var got := _ids()
		var uniq: Array = []
		for g: String in got:
			if not uniq.has(g):
				uniq.append(g)
		uniq.sort()
		_expect(uniq == want[1], "%s tab: %s" % [want[0], uniq])

	# 3. Sorting: Mk highest first; Grade then Mk; a field's three clicks; x.
	_screen._category = "weapon"
	_screen.sort_keys = []
	_screen._on_click("sort:mk", Vector2.ZERO)
	_expect(_screen.sort_keys == [["mk", -1]], "one click on Mk: %s" % [_screen.sort_keys])
	await _paint(_screen)
	var order := _inst_ids()
	_expect(order.slice(0, 3) == [201, 202, 200], "by Mk: %s" % [order])
	_screen._on_click("sort:clear", Vector2.ZERO)
	_screen._on_click("sort:grade", Vector2.ZERO)
	_screen._on_click("sort:mk", Vector2.ZERO)
	_expect(_screen.sort_keys == [["grade", -1], ["mk", -1]], "Grade then Mk: %s" % [_screen.sort_keys])
	await _paint(_screen)
	order = _inst_ids()
	_expect(order.slice(0, 3) == [202, 200, 201], "by grade, then Mk: %s" % [order])
	_screen._on_click("sort:grade", Vector2.ZERO)  # (turned: lowest grade first)
	_expect(_screen.sort_keys == [["grade", 1], ["mk", -1]], "Grade turned: %s" % [_screen.sort_keys])
	_screen._on_click("sort:grade", Vector2.ZERO)  # (out: Mk alone)
	_expect(_screen.sort_keys == [["mk", -1]], "Grade out: %s" % [_screen.sort_keys])
	_screen._on_click("sort:clear", Vector2.ZERO)
	_expect(_screen.sort_keys.is_empty(), "x: %s" % [_screen.sort_keys])

	# The buttons, at both sizes: no "Sort:", labels inside, the row inside the panel.
	for res: Vector2 in [Vector2(1920, 1080), Vector2(1360, 768)]:
		_screen.size = res
		_screen._category = "all"
		_screen.sort_keys = [["grade", -1], ["mk", -1]]
		var trace := await _paint(_screen)
		var rects: Array[Rect2] = _screen.sort_button_rects
		_expect(rects.size() == ItemSort.FIELDS.size() + 1, "%s: %d sort buttons" % [res, rects.size()])
		var panel := Rect2()
		for f: Rect2 in _screen.painted_frames:
			if rects.size() > 0 and f.encloses(rects[0]) and (panel.size.x == 0.0 or f.get_area() < panel.get_area()):
				panel = f
		for i in rects.size():
			_expect(panel.encloses(rects[i]), "%s: sort button %d %s outside its panel %s" % [res, i, rects[i], panel])
			if i > 0:
				_expect(rects[i].position.x >= rects[i - 1].end.x, "%s: sort buttons overlap" % res)
		for e: Dictionary in trace:
			if e["kind"] != "button":
				continue
			_expect(not str(e["text"]).begins_with("Sort"), "%s: a button still says %s" % [res, e["text"]])
			var r: Rect2 = e["rect"]
			if rects.has(r):
				# Inside the pill's middle (its caps are half its height each side).
				_expect(float(e["width"]) <= r.size.x - r.size.y * 0.6, "%s: \"%s\" (%.0f px) overruns its button %s"
						% [res, e["text"], float(e["width"]), r])
		# The category buttons' labels fit too (six to a row now).
		for e: Dictionary in trace:
			if e["kind"] == "button" and InventoryScreen.CATEGORIES.any(func(c: Array) -> bool: return c[1] == e["text"]):
				_expect(float(e["width"]) <= (e["rect"] as Rect2).size.x - 4.0, "%s: tab \"%s\" overruns" % [res, e["text"]])
		if _shot != "":
			root.get_texture().get_image().save_png("%s_inventory_%d.png" % [_shot, int(res.x)])
	_screen.size = Vector2(1920, 1080)

	# 4. Companions: the tab's rows, the slot, Equip, a drop, [x].
	_screen._category = "companion"
	_screen.sort_keys = [["mk", -1]]
	var trace := await _paint(_screen)
	var rows: Array = _screen._companion_rows.map(func(c: Dictionary) -> int: return int(c["id"]))
	_expect(rows == [7, 8], "companion rows by Mk: %s" % [rows])
	var texts: Array = trace.filter(func(e: Dictionary) -> bool: return e["kind"] == "text").map(
			func(e: Dictionary) -> String: return str(e["text"]))
	var buttons: Array = trace.filter(func(e: Dictionary) -> bool: return e["kind"] == "button").map(
			func(e: Dictionary) -> String: return str(e["text"]))
	_expect(texts.has("Battle Droid"), "an unnamed companion goes by its kind: %s" % [texts])
	_expect(buttons.count("Equipped") == 1 and buttons.count("Equip") == 1, "Equip buttons: %s" % [buttons])
	_expect(_screen._list_count() == 3, "two companions and the egg: %d" % _screen._list_count())
	var comp_slot := Rect2()
	for sr: Dictionary in _screen._slot_rects:
		if str(sr["slot"]) == "companion":
			comp_slot = sr["rect"]
			_expect(int(sr["companion"]) == 7, "the Companion slot holds %s" % sr["companion"])
	_expect(comp_slot.size.x > 0.0, "no Companion slot drawn")
	var named := false
	for e: Dictionary in trace:
		if e["kind"] == "text" and str(e["text"]) == "Nibbles" and comp_slot.encloses((e["rect"] as Rect2).grow(-1.0)):
			named = true
	_expect(named, "the slot doesn't name Nibbles")
	_expect(_region(_screen, "unequip:gear:companion").size.x > 0.0, "no [x] on the Companion slot")
	_screen._on_click("cequip:8", Vector2.ZERO)
	_expect(saved.size() == 1 and str(saved[0][1].get("companion", "")) == "8", "Equip saved: %s" % [saved])
	_screen._on_click("cequip:8", Vector2.ZERO)  # (Equipped: out)
	_expect(saved.size() == 2 and str(saved[1][1].get("companion", "x")) == "", "Equipped took out: %s" % [saved])
	_screen._on_click("cequip:7", Vector2.ZERO)
	_screen._on_click("unequip:gear:companion", Vector2.ZERO)
	_expect(saved.size() == 4 and str(saved[3][1].get("companion", "x")) == "", "[x] took out: %s" % [saved])
	# A companion row dragged onto the slot.
	trace = await _paint(_screen)
	var row_r := Rect2()
	for e: Dictionary in trace:
		if e["kind"] == "button" and str(e["text"]) == "Equip":
			row_r = e["rect"]
	_expect(row_r.size.x > 0.0, "no Equip button to find the row by")
	var on_row := Vector2(row_r.position.x - 120.0, row_r.get_center().y)
	var move := InputEventMouseMotion.new()
	move.position = on_row
	_screen._gui_input(move)
	await _paint(_screen)
	var press := InputEventMouseButton.new()
	press.button_index = MOUSE_BUTTON_LEFT
	press.pressed = true
	press.position = on_row
	_screen._gui_input(press)
	_expect(_screen._drag_companion != 0, "a press on a companion row doesn't pick it up")
	move = InputEventMouseMotion.new()
	move.position = comp_slot.get_center()
	_screen._gui_input(move)
	var release := InputEventMouseButton.new()
	release.button_index = MOUSE_BUTTON_LEFT
	release.pressed = false
	release.position = comp_slot.get_center()
	_screen._gui_input(release)
	_expect(saved.size() == 5 and str(saved[4][1].get("companion", "")) != "", "drop on the slot: %s" % [saved.back()])

	# 5. The Salvage tab: the same buttons, sorting its list.
	var bench := WorkbenchScreen.new(art)
	bench.set_anchors_preset(Control.PRESET_TOP_LEFT)
	bench.position = Vector2.ZERO
	root.add_child(bench)
	bench.catalog = catalog
	bench.store = store
	bench.inventory = [inventory[16], inventory[17], inventory[18], inventory[13]]  # (the four rifles)
	for res: Vector2 in [Vector2(1920, 1080), Vector2(1360, 768)]:
		bench.size = res
		bench.open_screen("armor", "Armor & Clothing Crafting Station")
		bench._tab = "salvage"
		bench.salvage_sort = []
		bench._on_click("ssort:grade", Vector2.ZERO)
		bench._on_click("ssort:mk", Vector2.ZERO)
		var btrace := await _paint(bench)
		var got: Array = bench.salvage_rows().map(func(e: Dictionary) -> int: return int(e["inst"]["id"]))
		_expect(got == [202, 200, 201, 113], "%s: salvage by grade, then Mk: %s" % [res, got])
		_expect(bench.salvage_sort_rects.size() == ItemSort.FIELDS.size() + 1, "%s: salvage sort buttons: %d" % [res, bench.salvage_sort_rects.size()])
		_expect(_region(bench, "ssort:mk").size.x > 0.0, "%s: no Mk sort on the Salvage tab" % res)
		for r: Rect2 in bench.salvage_sort_rects:
			_expect(Rect2(Vector2.ZERO, res).encloses(r), "%s: salvage sort button off screen %s" % [res, r])
		for e: Dictionary in btrace:
			if e["kind"] == "button" and bench.salvage_sort_rects.has(e["rect"]):
				var r: Rect2 = e["rect"]
				_expect(float(e["width"]) <= r.size.x - r.size.y * 0.6, "%s: salvage \"%s\" overruns %s" % [res, e["text"], r])
		var rowtxt: Array = btrace.filter(func(e: Dictionary) -> bool: return e["kind"] == "text").map(
				func(e: Dictionary) -> String: return str(e["text"]))
		_expect(rowtxt.any(func(t: String) -> bool: return t.contains("Mk IV") and t.contains("(Exceptional)")),
				"%s: a salvage row doesn't show its Mk and grade: %s" % [res, rowtxt])
		if _shot != "":
			root.get_texture().get_image().save_png("%s_salvage_%d.png" % [_shot, int(res.x)])

	if not _failures.is_empty():
		for f: String in _failures:
			print("FAIL: ", f)
		quit(1)
		return
	print("inventory_tabs_test: all passed")
	quit(0)
