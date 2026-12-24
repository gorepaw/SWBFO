# Checks the Salvage tab's "Salvage All Junk" (admin request 269,
# game/ui/workbench_screen.gd):
# 1. What it counts (junk_items): white junk with something in it to
#    salvage, never junk in a loadout (worn or the override panel), junk
#    whose definition is green or better, gear (even white), or junk with
#    nothing in it; its label "Salvage All Junk (N)".
# 2. Drawn on the Salvage tab only, in the header row between the tabs and
#    Close, overlapping neither; at 0 it's drawn disabled (no click region).
# 3. Its question: the count and the first three names, "+N more"; Salvage
#    sends every junk id once, in one signal; Cancel and close_popup send
#    nothing.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")

const CATALOG := [
	{"id": "junk_womp_rat_hide", "name": "Torn Womp Rat Hide", "kind": "junk", "salvageable": true},
	{"id": "junk_worrt_hide", "name": "Worrt Hide", "kind": "junk", "salvageable": true},
	{"id": "junk_bone", "name": "Bone Fragment", "kind": "junk", "salvageable": true},
	{"id": "junk_fine_pearl", "name": "Krayt Pearl", "kind": "junk", "grade": 2, "salvageable": true},
	{"id": "junk_leaflet", "name": "Leaflet", "kind": "junk", "salvageable": false},
	{"id": "wp_pistol_d18", "name": "D18 Pistol", "kind": "weapon", "slot": "sidearm", "salvageable": true},
]
const INVENTORY := [
	{"id": 11, "def_id": "junk_womp_rat_hide", "quantity": 1},
	{"id": 12, "def_id": "junk_worrt_hide", "quantity": 1},
	{"id": 13, "def_id": "junk_bone", "quantity": 1},
	{"id": 14, "def_id": "junk_womp_rat_hide", "quantity": 1},
	{"id": 15, "def_id": "junk_bone", "quantity": 1},
	{"id": 16, "def_id": "junk_fine_pearl", "quantity": 1},   # Fine junk: asks, so never here
	{"id": 17, "def_id": "junk_leaflet", "quantity": 1},      # nothing in it to salvage
	{"id": 18, "def_id": "wp_pistol_d18", "grade": 0, "quantity": 1},  # Flawed, white, but gear
	{"id": 19, "def_id": "junk_worrt_hide", "quantity": 1},   # in a loadout's override panel
]
const JUNK_IDS := [11, 12, 13, 14, 15]

var _bench: WorkbenchScreen
var _frames := 0
var _sent: Array = []


func _fail(msg: String) -> void:
	print("FAIL salvage_all_junk_test: " + msg)
	quit(1)


func _initialize() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		return _fail("missing hud art")
	_bench = WorkbenchScreen.new(art)
	root.add_child(_bench)
	_bench.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_bench.position = Vector2.ZERO
	_bench.size = Vector2(1920, 1080)
	_bench.catalog = CATALOG.duplicate(true)
	_bench.inventory = INVENTORY.duplicate(true)
	_bench.loadouts = [{"slot_index": 0, "name": "Loadout 1", "primary_id": 0, "sidearm_id": 0, "secondary_id": 0,
			"gear_ids": {}, "appearance_ids": {"back": 19}}]
	_bench.junk_salvaged.connect(func(ids: PackedInt64Array) -> void: _sent.append(Array(ids)))
	_bench.item_salvaged.connect(func(id: int) -> void: _sent.append(id))
	_bench.open_screen("structure", "Structure & Machinery Crafting Station")
	_bench._tab = "salvage"
	_bench.queue_redraw()


func _junk_ids() -> Array:
	var out: Array = []
	for entry: Dictionary in _bench.junk_items():
		out.append(int((entry["inst"] as Dictionary).get("id", 0)))
	return out


func _region(id: String) -> Rect2:
	for reg: Dictionary in _bench._regions:
		if str(reg["id"]) == id and (reg["rect"] as Rect2).size != _bench.size:
			return reg["rect"]
	return Rect2()


func _check_count() -> String:
	if _junk_ids() != JUNK_IDS:
		return "junk_items is %s, not %s" % [_junk_ids(), JUNK_IDS]
	if _bench.junk_button_label() != "Salvage All Junk (5)":
		return "the label is \"%s\"" % _bench.junk_button_label()
	return ""


func _check_header() -> String:
	var r := _region("salvage_junk")
	if r.size.x <= 0.0 or r != _bench.junk_button_rect:
		return "Salvage All Junk isn't a click region on the Salvage tab (%s, drawn %s)" % [r, _bench.junk_button_rect]
	var close := _region("close")
	if close.size.x <= 0.0 or r.intersects(close) or r.end.x > close.position.x:
		return "Salvage All Junk %s overlaps or passes Close %s" % [r, close]
	for reg: Dictionary in _bench._regions:
		var id := str(reg["id"])
		if id.begins_with("tab:"):
			var t: Rect2 = reg["rect"]
			if t.intersects(r) or absf(t.position.y - r.position.y) > 0.5:
				return "Salvage All Junk %s isn't in the tabs' row beside %s %s" % [r, id, t]
	return ""


func _check_question() -> String:
	var text: String = _bench.junk_confirm_text(_bench.junk_items())
	var want := "5 items: Torn Womp Rat Hide, Worrt Hide, Bone Fragment +2 more."
	if not text.begins_with(want):
		return "the question reads \"%s\", not \"%s ...\"" % [text, want]
	var one: String = _bench.junk_confirm_text(_bench.junk_items().slice(0, 1))
	if not one.begins_with("1 item: Torn Womp Rat Hide. "):
		return "one item's question reads \"%s\"" % one
	return ""


func _process(_delta: float) -> bool:
	if _bench == null:
		quit(1)
		return true
	_frames += 1
	match _frames:
		2:
			var why := _check_count()
			if why == "":
				why = _check_header()
			if why == "":
				why = _check_question()
			if why != "":
				_fail(why)
				return true
			# Its question, drawn over the tab.
			_bench._on_click("salvage_junk", Vector2.ZERO)
			if not _bench._junk_ask or not _sent.is_empty():
				_fail("the button didn't ask first (asking %s, sent %s)" % [_bench._junk_ask, _sent])
				return true
			_bench.queue_redraw()
		4:
			if _region("junk_ask:yes").size.x <= 0.0 or _region("junk_ask:cancel").size.x <= 0.0:
				_fail("the question's Salvage and Cancel weren't drawn")
				return true
			_bench._on_click("junk_ask:cancel", Vector2.ZERO)
			if _bench._junk_ask or not _sent.is_empty():
				_fail("Cancel didn't put the question away without salvaging")
				return true
			_bench._on_click("salvage_junk", Vector2.ZERO)
			if not _bench.close_popup() or _bench.close_popup() or not _sent.is_empty():
				_fail("close_popup didn't close the question just once, sending nothing")
				return true
			_bench._on_click("salvage_junk", Vector2.ZERO)
			_bench.queue_redraw()
		6:
			_bench._on_click("junk_ask:yes", Vector2.ZERO)
			if _sent != [JUNK_IDS] or _bench._junk_ask:
				_fail("Salvage on the question sent %s, not [%s] in one request" % [_sent, JUNK_IDS])
				return true
			# All of it gone: 0, and disabled.
			var left: Array = []
			for inst: Dictionary in INVENTORY:
				if int(inst["id"]) not in JUNK_IDS:
					left.append(inst)
			_bench.inventory = left
			_bench.queue_redraw()
		8:
			if _bench.junk_button_label() != "Salvage All Junk (0)":
				_fail("with no junk the label is \"%s\"" % _bench.junk_button_label())
				return true
			if _region("salvage_junk").size.x > 0.0 or not _bench._dead_buttons.has(_bench.junk_button_rect):
				_fail("with no junk Salvage All Junk isn't disabled")
				return true
			_bench._on_click("salvage_junk", Vector2.ZERO)
			if _bench._junk_ask:
				_fail("with no junk the button still asked")
				return true
			# Off the Salvage tab: not drawn.
			_bench._tab = "vault"
			_bench.queue_redraw()
		10:
			if _bench.junk_button_rect.size.x > 0.0 or _region("salvage_junk").size.x > 0.0:
				_fail("Salvage All Junk is drawn off the Salvage tab")
				return true
			print("salvage_all_junk_test: OK")
			quit(0)
			return true
	return false
