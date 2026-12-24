# Checks the rescue beacon's Bind Here button and tooltips (admin report 275,
# game/ui/inventory_screen.gd): "a little button next to teleport that says
# bind here that is greyed out unless you are in a starport ... the
# functionality should be explained in a tooltip when hovering".
# 1. The beacon goes to Mos Eisley's starport until bound (beacon_destination).
# 2. With the beacon selected, Bind Here sits right of Teleport, greyed out
#    (painted dead, not clickable) unless the server says you stand in a
#    starport ("here"), then live; a click asks for the bind.
# 3. Hovering either shows its tooltip, greyed out or not: Teleport's names the
#    bound starport; Bind Here's says what it does, and why it's greyed out.
# 4. Another item selected: no Bind Here.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")

const CATALOG := [
	{"id": "rescue_beacon", "name": "Rescue Beacon", "kind": "supply", "slot": "supply", "use_label": "Teleport",
			"no_destroy": true},
	{"id": "doc_antidote", "name": "Bio Antidote", "kind": "supply", "slot": "supply"},
]
const INVENTORY := [
	{"id": 1, "def_id": "rescue_beacon", "grade": 3, "quantity": 1},
	{"id": 2, "def_id": "doc_antidote", "grade": 1, "quantity": 1},
]


class StubStore extends RefCounted:
	func compute_loadout_stats(_species: String, _lo: Dictionary, _inv: Array, _resolved: bool) -> Dictionary:
		return {"max_health": 415.0, "run_speed": 7.0, "max_energy": 100.0, "armor_class": "light",
				"mitigation": 0.0, "mitigation_laser": 0.0, "mitigation_ballistic": 0.0, "mitigation_explosive": 0.0}


var _screen: InventoryScreen
var _steps: Array = []  # [setup: Callable, check: Callable], run a frame apart
var _step := 0
var _frames := 0
var _bind_asked := 0


func _fail(msg: String) -> void:
	print("FAIL: beacon_bind_test: " + msg)
	push_error("beacon_bind_test: " + msg)
	quit(1)


func _initialize() -> void:
	# 1. The destination and the tooltips' words, without a screen.
	if InventoryScreen.beacon_destination({}) != "Mos Eisley Starport":
		return _fail("an unbound beacon should go to Mos Eisley Starport")
	if InventoryScreen.beacon_destination({"planet": "Naboo", "starport": "Theed Spaceport"}) != "Theed Spaceport":
		return _fail("a bound beacon should go to its starport")
	if InventoryScreen.beacon_bind_enabled({}) or not InventoryScreen.beacon_bind_enabled({"here": "Keren Starport"}):
		return _fail("Bind Here should work only with a starport here")
	var tele := InventoryScreen.beacon_teleport_tip({"planet": "Tatooine", "starport": "Mos Eisley Starport"})
	if not tele.contains("Mos Eisley Starport on Tatooine") or not tele.contains("10 minutes") or not tele.contains("Bind Here"):
		return _fail("Teleport's tooltip: " + tele)
	var greyed := InventoryScreen.beacon_bind_tip({"planet": "Tatooine", "starport": "Mos Eisley Starport"})
	if not greyed.contains("instead of Mos Eisley Starport") or not greyed.contains("not in a starport"):
		return _fail("greyed-out Bind Here's tooltip: " + greyed)
	var live := InventoryScreen.beacon_bind_tip({"planet": "Tatooine", "starport": "Mos Eisley Starport", "here": "Theed Spaceport"})
	if live != "Makes Theed Spaceport your rescue beacon's destination instead of Mos Eisley Starport.":
		return _fail("Bind Here's tooltip in Theed's spaceport: " + live)
	if not InventoryScreen.beacon_bind_tip({"starport": "Theed Spaceport", "here": "Theed Spaceport"}).contains("already"):
		return _fail("Bind Here's tooltip where it's already bound should say so")

	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		return _fail("missing hud art")
	_screen = InventoryScreen.new(art)
	root.add_child(_screen)
	_screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_screen.position = Vector2.ZERO
	_screen.size = Vector2(1920, 1080)
	_screen.store = StubStore.new()
	_screen.catalog = CATALOG.duplicate(true)
	_screen.inventory = INVENTORY.duplicate(true)
	_screen.loadouts = [{"slot_index": 0, "name": "Kit", "primary_id": 0, "sidearm_id": 0, "secondary_id": 0,
			"gear_ids": {}, "appearance_ids": {}}]
	_screen.beacon = {"planet": "Tatooine", "starport": "Mos Eisley Starport", "here": ""}
	_screen.beacon_bind_requested.connect(func() -> void: _bind_asked += 1)
	_screen.open_screen()
	_screen._selected_item_id = 1
	_screen._mouse_pos = Vector2(-1000, -1000)
	_steps = [
		[func() -> void: pass, _check_greyed],
		[func() -> void: _screen._mouse_pos = _screen.beacon_bind_rect.get_center(), _check_tip.bind("Bind Here", "not in a starport")],
		[func() -> void: _screen._mouse_pos = _screen.beacon_use_rect.get_center(), _check_tip.bind("Teleport", "Mos Eisley Starport on Tatooine")],
		[func() -> void:
				_screen._mouse_pos = Vector2(-1000, -1000)
				_screen.beacon = {"planet": "Tatooine", "starport": "Mos Eisley Starport", "here": "Theed Spaceport"},
			_check_live],
		[func() -> void: _screen._mouse_pos = _screen.beacon_bind_rect.get_center(),
			_check_tip.bind("Bind Here", "Makes Theed Spaceport your rescue beacon's destination")],
		[func() -> void:
				_screen._mouse_pos = Vector2(-1000, -1000)
				_screen._selected_item_id = 2,
			_check_other_item],
	]


func _check_greyed() -> String:
	var use := _screen.beacon_use_rect
	var bind := _screen.beacon_bind_rect
	if use == Rect2() or bind == Rect2():
		return "the beacon's Teleport and Bind Here weren't painted (%s, %s)" % [use, bind]
	if not (bind.position.x >= use.end.x and absf(bind.position.y - use.position.y) < 0.5):
		return "Bind Here %s isn't right of Teleport %s" % [bind, use]
	if _screen._buttons.has("beacon_bind") or not _screen._dead_buttons.has(bind):
		return "Bind Here isn't greyed out away from a starport"
	if not _screen._buttons.has("use_supply"):
		return "Teleport isn't live"
	if _screen.tooltip_rect != Rect2():
		return "a tooltip with the mouse off the screen"
	return ""


func _check_tip(title: String, words: String) -> String:
	if _screen.tooltip_title != title or _screen.tooltip_rect == Rect2():
		return "hovering %s shows \"%s\" %s" % [title, _screen.tooltip_title, _screen.tooltip_rect]
	var tip := _screen._beacon_tip_at(_screen._mouse_pos)
	if not str(tip.get("text", "")).contains(words):
		return "%s's tooltip doesn't say \"%s\": %s" % [title, words, tip.get("text", "")]
	if not Rect2(Vector2.ZERO, _screen.size).encloses(_screen.tooltip_rect):
		return "%s's tooltip %s leaves the window" % [title, _screen.tooltip_rect]
	return ""


func _check_live() -> String:
	if not _screen._buttons.has("beacon_bind"):
		return "Bind Here is still greyed out in a starport"
	_screen._on_click("beacon_bind", _screen.beacon_bind_rect.get_center())
	if _bind_asked != 1:
		return "clicking Bind Here didn't ask for the bind"
	return ""


func _check_other_item() -> String:
	if _screen._buttons.has("beacon_bind") or _screen.beacon_bind_rect != Rect2():
		return "Bind Here shows for an item that isn't the beacon"
	if _screen.tooltip_title != "":
		return "a beacon tooltip shows with another item selected"
	return ""


func _process(_delta: float) -> bool:
	if _screen == null:
		quit(1)  # (setup failed: see the error above)
		return true
	_frames += 1
	if _frames < 2:
		return false
	if _step >= _steps.size():
		print("beacon_bind_test: all passed")
		quit(0)
		return true
	var pair: Array = _steps[_step]
	if _frames % 2 == 0:
		(pair[0] as Callable).call()
		_screen.queue_redraw()
	else:
		var err: String = (pair[1] as Callable).call()
		if err != "":
			_fail(err)
			return true
		_step += 1
	return false
