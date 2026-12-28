# Checks Salvage's question (2026-12-21; blue and up since report 328): the
# inventory's Salvage button (game/ui/inventory_screen.gd) and the
# workbench's Salvage tab (game/ui/workbench_screen.gd) ask first for a blue
# or better item (Fine, Exceptional, Legendary: ItemGrade.salvage_asks) and
# salvage a green or white one (Standard, Flawed, or ungraded) at once.
# 1. ItemGrade.salvage_asks by grade.
# 2. The flow, as clicks, on both screens: a blue item asks and nothing is
#    salvaged until Salvage; Cancel salvages nothing; green and white ones go
#    at once; close_popup puts the question away, once.
# 3. At 1920x1080 and smaller windows, the question stays inside the panel
#    it covers (the inventory's item list, clear of its search box; the
#    workbench's tab body) with its two buttons inside it and apart, and the
#    inventory's footer buttons still don't overlap.
# Pass a path prefix as the first user argument to save a screenshot of
# each case (<prefix>_salvage_<screen>_<w>x<h>.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")
const ItemGrade = preload("res://ui/item_grade.gd")

const SIZES := [Vector2(1920, 1080), Vector2(1600, 900), Vector2(1280, 720), Vector2(1024, 768), Vector2(800, 600)]
const CATALOG := [
	{"id": "wp_pistol_d18", "name": "D18 Pistol", "kind": "weapon", "slot": "sidearm", "salvageable": true},
	{"id": "junk_plating", "name": "Scrap Plating", "kind": "junk", "salvageable": true},
]
const INVENTORY := [
	{"id": 1, "def_id": "wp_pistol_d18", "grade": 2, "quantity": 1},  # Fine: blue
	{"id": 2, "def_id": "wp_pistol_d18", "grade": 1, "quantity": 1},  # Standard: green (no question)
	{"id": 3, "def_id": "junk_plating", "quantity": 1},               # ungraded: white
	{"id": 4, "def_id": "wp_pistol_d18", "grade": 3, "quantity": 1},  # Exceptional: purple
]


class StubStore extends RefCounted:
	func compute_loadout_stats(_species: String, _lo: Dictionary, _inv: Array) -> Dictionary:
		return {"max_health": 415.0, "run_speed": 7.0, "max_energy": 100.0, "armor_class": "none",
				"mitigation": 0.0, "mitigation_laser": 0.0, "mitigation_ballistic": 0.0, "mitigation_explosive": 0.0}


var _inv: InventoryScreen
var _bench: WorkbenchScreen
var _shot := ""
var _cases: Array = []  # [screen, size]
var _frames := 0
var _salvaged: Array = []


func _fail(msg: String) -> void:
	push_error("salvage_confirm_test: " + msg)
	quit(1)


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	var why := _check_grades()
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
	_inv.loadouts = [{"slot_index": 0, "name": "Loadout 1", "primary_id": 0, "sidearm_id": 0, "secondary_id": 0,
			"gear_ids": {}, "appearance_ids": {}}]
	_inv.at_bench = true
	_inv.item_salvaged.connect(func(id: int) -> void: _salvaged.append(id))
	_inv.open_screen()
	_bench = WorkbenchScreen.new(art)
	root.add_child(_bench)
	_bench.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_bench.position = Vector2.ZERO
	_bench.catalog = CATALOG.duplicate(true)
	_bench.inventory = INVENTORY.duplicate(true)
	_bench.item_salvaged.connect(func(id: int) -> void: _salvaged.append(id))
	_bench.open_screen("general", "Crafting Station")
	_bench.visible = false
	for s: Vector2 in SIZES:
		_cases.append(["inventory", s])
		_cases.append(["workbench", s])


func _check_grades() -> String:
	var gun: Dictionary = CATALOG[0]
	for g in 5:
		var asks := ItemGrade.salvage_asks(gun, {"grade": g})
		if asks != (g >= 2):
			return "salvage_asks for grade %d (%s) is %s" % [g, ItemGrade.NAMES[g], str(asks)]
	if ItemGrade.salvage_asks(CATALOG[1], {"id": 3}):
		return "an ungraded (white) item asks before salvage"
	if not ItemGrade.salvage_asks({"id": "x", "kind": "junk", "grade": 2}, {}):
		return "an item whose definition is Fine doesn't ask"
	return ""


func _check_inventory_flow() -> String:
	_salvaged.clear()
	_inv._selected_item_id = 1
	_inv._on_click("salvage", Vector2.ZERO)
	if _inv._salvage_ask_id != 1 or not _salvaged.is_empty():
		return "inventory: a Fine (blue) item didn't ask first (asked %d, salvaged %s)" % [
				_inv._salvage_ask_id, _salvaged]
	_inv._on_click("salvage_ask:cancel", Vector2.ZERO)
	if _inv._salvage_ask_id != 0 or not _salvaged.is_empty():
		return "inventory: Cancel didn't put the question away without salvaging"
	_inv._on_click("salvage", Vector2.ZERO)
	_inv._on_click("salvage_ask:yes", Vector2.ZERO)
	if _salvaged != [1] or _inv._salvage_ask_id != 0 or _inv._selected_item_id != 0:
		return "inventory: Salvage on the question sent %s, not [1]" % [_salvaged]
	_inv._selected_item_id = 2
	_inv._on_click("salvage", Vector2.ZERO)
	_inv._selected_item_id = 3
	_inv._on_click("salvage", Vector2.ZERO)
	if _salvaged != [1, 2, 3] or _inv._salvage_ask_id != 0:
		return "inventory: green and white items didn't salvage at once: %s" % [_salvaged]
	_inv._selected_item_id = 4
	_inv._on_click("salvage", Vector2.ZERO)
	if _inv._salvage_ask_id != 4:
		return "inventory: an Exceptional item didn't ask first"
	if not _inv.close_popup() or _inv.close_popup() or _inv._salvage_ask_id != 0:
		return "inventory: close_popup didn't close the question just once"
	if _salvaged != [1, 2, 3]:
		return "inventory: closing the question salvaged %s" % [_salvaged]
	return ""


func _check_bench_flow() -> String:
	_salvaged.clear()
	_bench._on_click("salvage:4", Vector2.ZERO)
	if _bench._salvage_ask_id != 4 or not _salvaged.is_empty():
		return "workbench: an Exceptional item didn't ask first"
	_bench._on_click("salvage_ask:cancel", Vector2.ZERO)
	if _bench._salvage_ask_id != 0 or not _salvaged.is_empty():
		return "workbench: Cancel didn't put the question away without salvaging"
	_bench._on_click("salvage:1", Vector2.ZERO)
	_bench._on_click("salvage_ask:yes", Vector2.ZERO)
	if _salvaged != [1] or _bench._salvage_ask_id != 0:
		return "workbench: Salvage on the question sent %s, not [1]" % [_salvaged]
	_bench._on_click("salvage:2", Vector2.ZERO)
	_bench._on_click("salvage:3", Vector2.ZERO)
	if _salvaged != [1, 2, 3] or _bench._salvage_ask_id != 0:
		return "workbench: green and white items didn't salvage at once: %s" % [_salvaged]
	_bench._on_click("salvage:1", Vector2.ZERO)
	_bench._on_click("tab:vault", Vector2.ZERO)
	if _bench._salvage_ask_id != 0:
		return "workbench: changing tabs left the question open"
	_bench._tab = "salvage"
	_bench._on_click("salvage:1", Vector2.ZERO)
	if not _bench.close_popup() or _bench.close_popup():
		return "workbench: close_popup didn't close the question just once"
	if _salvaged != [1, 2, 3]:
		return "workbench: closing the question salvaged %s" % [_salvaged]
	return ""


# The inventory's item list, as _paint lays it out.
func _inv_right() -> Rect2:
	var u := _inv.u
	var box := _inv.centered(920, 540, Vector2(0, 8))
	var x := box.position.x + 16 * u
	var y := box.position.y + 12 * u
	var left := Rect2(x, y + 38 * u, 468 * u, box.size.y - 62 * u)
	return Rect2(left.end.x + 12 * u, y + 38 * u, box.end.x - left.end.x - 28 * u, box.size.y - 62 * u)


# The workbench's tab body, as _paint lays it out.
func _bench_body() -> Rect2:
	var u := _bench.u
	var box := _bench.centered(940, 526, Vector2(0, 7))
	var x := box.position.x + 16 * u
	var y := box.position.y + 10 * u + 34 * u
	return Rect2(x, y, box.size.x - 32 * u, box.end.y - y - 12 * u)


func _check_popup(label: String, screen: Control, popup: Rect2, area: Rect2) -> String:
	if popup.size.x <= 0.0 or popup.size.y <= 0.0:
		return "%s: no question drawn" % label
	if not area.encloses(popup):
		return "%s: the question %s leaves its panel %s" % [label, popup, area]
	var buttons: Array[Rect2] = []
	for reg: Dictionary in screen._regions:
		var id := str(reg["id"])
		var r: Rect2 = reg["rect"]
		if id not in ["salvage_ask:yes", "salvage_ask:cancel"] or r.size == screen.size:
			continue
		if not popup.encloses(r):
			return "%s: %s at %s is outside the question %s" % [label, id, r, popup]
		for other: Rect2 in buttons:
			if other.intersects(r):
				return "%s: the question's buttons overlap" % label
		buttons.append(r)
	if buttons.size() != 2:
		return "%s: the question has %d buttons (Salvage and Cancel expected)" % [label, buttons.size()]
	return ""


func _check_inventory_layout(label: String) -> String:
	var why := _check_popup(label, _inv, _inv.salvage_popup_rect, _inv_right())
	if why != "":
		return why
	if Rect2(_inv._search_edit.position, _inv._search_edit.size).intersects(_inv.salvage_popup_rect):
		return "%s: the question overlaps the search box" % label
	# The footer: Destroy Item, then Salvage, apart.
	var foot: Dictionary = {}
	for reg: Dictionary in _inv._regions:
		if str(reg["id"]) in ["destroy", "salvage"]:
			foot[str(reg["id"])] = reg["rect"]
	if not foot.has("destroy") or not foot.has("salvage"):
		return "%s: the footer lacks Destroy Item or Salvage: %s" % [label, foot.keys()]
	if (foot["destroy"] as Rect2).intersects(foot["salvage"]) \
			or (foot["salvage"] as Rect2).position.x < (foot["destroy"] as Rect2).end.x:
		return "%s: the footer's Destroy Item and Salvage overlap" % label
	return ""


func _process(_delta: float) -> bool:
	if _inv == null or _bench == null:
		quit(1)  # (setup failed: see the error above)
		return true
	_frames += 1
	var i := _frames / 2 - 1
	if i < 0:
		return false
	if i < _cases.size():
		var c: Array = _cases[i]
		var s: Vector2 = c[1]
		var on_inv: bool = c[0] == "inventory"
		if _frames % 2 == 0:
			_inv.visible = on_inv
			_bench.visible = not on_inv
			if on_inv:
				_inv.size = s
				_inv._selected_item_id = 4
				_inv._salvage_ask_id = 4
				_inv.queue_redraw()
			else:
				_bench.size = s
				_bench._tab = "salvage"
				_bench._salvage_ask_id = 4
				_bench.queue_redraw()
			return false
		var label := "%s %dx%d" % [c[0], int(s.x), int(s.y)]
		var why := _check_inventory_layout(label) if on_inv \
				else _check_popup(label, _bench, _bench.salvage_popup_rect, _bench_body())
		if why != "":
			_fail(why)
			return true
		if _shot != "":
			root.get_texture().get_image().save_png("%s_salvage_%s_%dx%d.png" % [_shot, c[0], int(s.x), int(s.y)])
		return false
	_inv._salvage_ask_id = 0
	_bench._salvage_ask_id = 0
	var flow := _check_inventory_flow()
	if flow == "":
		flow = _check_bench_flow()
	if flow != "":
		_fail(flow)
		return true
	print("salvage_confirm_test: all passed (%d layouts)" % _cases.size())
	quit(0)
	return true
