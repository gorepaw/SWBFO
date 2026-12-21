# Checks the Gear & Loadouts screen's tooltips on equipped slots (bug report
# 203, game/ui/inventory_screen.gd): "need hoverover tooltips for equipped
# items in paperdoll/inventory screen".
# 1. In the Gear (Combat), Cosmetic Override and Ships panels, at 1920x1080,
#    1600x900, 1366x768, 1280x720 and 1024x768, hovering each slot with an
#    item in it shows the item list's tooltip (ItemTooltip) titled with the
#    item's full name (with its Mk), its stats lines with it; it stays inside
#    the window and doesn't cover the slot.
# 2. An empty slot shows none.
# 3. None shows while an item is dragged, or under Copy From's chooser or
#    Salvage's question.
# Pass a path prefix as the first user argument to save a screenshot of
# each hovered slot (<prefix>_slottip_<w>x<h>_<mode>_<slot>.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")
const ItemTooltip = preload("res://ui/item_tooltip.gd")

const SIZES := [Vector2(1920, 1080), Vector2(1600, 900), Vector2(1366, 768), Vector2(1280, 720), Vector2(1024, 768)]
const CATALOG := [
	{"id": "wp_plx1", "name": "PLX-1 Rocket Launcher", "kind": "weapon", "slot": "primary",
			"archetype": "heavy_launcher", "salvageable": true},
	{"id": "wp_dh17", "name": "DH-17 Blaster Pistol", "kind": "weapon", "slot": "sidearm", "archetype": "pistol"},
	{"id": "arm_padded_chest", "name": "Padded Chestplate", "kind": "armor", "slot": "chest", "armor_class": "medium",
			"modifiers": [{"stat_name": "mitigation", "add": 0.06}]},
	{"id": "jw_ring", "name": "Signet Ring of the Outer Rim", "kind": "jewelry", "slot": "ring",
			"modifiers": [{"stat_name": "stagger_resist", "add": 0.08}]},
	{"id": "veh_xp34", "name": "XP-34 Landspeeder", "kind": "vehicle", "slot": "mount"},
	{"id": "ins_slitherhorn", "name": "Slitherhorn", "kind": "instrument", "slot": "instrument", "audience_radius": 5.0},
	{"id": "clo_shirt", "name": "Spacer's Flight Jacket", "kind": "clothing", "slot": "chest"},
	{"id": "ship_xwing", "name": "Incom T-65B X-wing Chassis", "kind": "ship_chassis", "slot": "chassis"},
	{"id": "ship_engine", "name": "Overcharged Ion Engine", "kind": "ship_part", "slot": "engine"},
]
const INVENTORY := [
	{"id": 1, "def_id": "wp_plx1", "grade": 2, "mark": 0, "quantity": 1},
	{"id": 2, "def_id": "wp_dh17", "grade": 1, "mark": 3, "quantity": 1},
	{"id": 3, "def_id": "arm_padded_chest", "grade": 3, "mark": 1, "quantity": 1},
	{"id": 4, "def_id": "jw_ring", "grade": 4, "quantity": 1},
	{"id": 5, "def_id": "veh_xp34", "grade": 1, "quantity": 1},
	{"id": 6, "def_id": "ins_slitherhorn", "quantity": 1},
	{"id": 7, "def_id": "clo_shirt", "grade": 1, "quantity": 1},
	{"id": 8, "def_id": "ship_xwing", "quantity": 1},
	{"id": 9, "def_id": "ship_engine", "grade": 2, "mark": 2, "quantity": 1},
	{"id": 10, "def_id": "wp_plx1", "grade": 1, "quantity": 1},  # (in the list: Salvage's question)
]
# The slots with something in them, by panel, and what (the rest are empty).
const FILLED := {
	"gear": {"primary": 1, "sidearm": 2, "chest": 3, "ring2": 4, "mount": 5, "instrument": 6},
	"appearance": {"chest": 7},
	"ships": {"ship:chassis": 8, "ship:engine": 9},
}


class StubStore extends RefCounted:
	func compute_loadout_stats(_species: String, _lo: Dictionary, _inv: Array, _resolved: bool) -> Dictionary:
		return {"max_health": 415.0, "run_speed": 7.0, "max_energy": 100.0, "armor_class": "medium",
				"mitigation": 0.06, "mitigation_laser": 0.0, "mitigation_ballistic": 0.0, "mitigation_explosive": 0.0}

	func resolve_item_stats(def_id: String, _grade: int, _mark: int, _color_json: String) -> Dictionary:
		if def_id.begins_with("wp_"):
			return {"damage": 120.0, "shot_delay": 0.8, "damage_type": "explosive", "rounds_per_clip": 1,
					"bolt_speed": 60.0, "bolt_life": 2.0, "yaw_spread": 0.5, "explosion_damage": 200.0,
					"explosion_outer": 4.0}
		return {}

	func mark_requirement(_def_id: String, mark: int) -> Dictionary:
		return {"profession": "Brawler", "level": mark * 10}

	func ship_part_stats(_def_id: String, _grade: int, _mark: int, _color_json: String) -> Dictionary:
		return {"speed": 1.12, "turn": 0.95}


var _screen: InventoryScreen
var _shot := ""
var _steps: Array = []  # [setup: Callable, check: Callable], run a frame apart
var _step := 0
var _frames := 0
var _hovered := 0  # filled slots checked
var _empty := 0    # empty ones


func _fail(msg: String) -> void:
	push_error("slot_tooltip_test: " + msg)
	quit(1)


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		return _fail("missing hud art")
	_screen = InventoryScreen.new(art)
	root.add_child(_screen)
	_screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_screen.position = Vector2.ZERO
	_screen.store = StubStore.new()
	_screen.catalog = CATALOG.duplicate(true)
	_screen.inventory = INVENTORY.duplicate(true)
	_screen.loadouts = [{"slot_index": 0, "name": "Rocket", "primary_id": 1, "sidearm_id": 2, "secondary_id": 0,
			"gear_ids": {"chest": 3, "ring2": 4, "mount": 5, "instrument": 6}, "appearance_ids": {"chest": 7}}]
	_screen.ship_loadouts = [{"slot_index": 0, "name": "Red Five", "chassis_id": 8, "part_ids": {"engine": 9}}]
	_screen.at_bench = true
	_screen.open_screen()
	for s: Vector2 in SIZES:
		for mode in ["gear", "appearance", "ships"]:
			_steps.append([_layout.bind(s, mode), _queue_hovers.bind(s, mode)])
	_steps.append([_layout.bind(SIZES[0], "gear"), _queue_hidden])


# Sets the window's size and panel, the mouse away from everything.
func _layout(s: Vector2, mode: String) -> void:
	_screen.size = s
	_screen._paperdoll_mode = mode
	_screen._mouse_pos = Vector2(-1000, -1000)
	_screen._dragging_inst = {}
	_screen._drag_active = false
	_screen.close_popup()


func _inst(id: int) -> Dictionary:
	for inst: Dictionary in INVENTORY:
		if int(inst["id"]) == id:
			return inst
	return {}


func _def(def_id: String) -> Dictionary:
	for def: Dictionary in CATALOG:
		if str(def["id"]) == def_id:
			return def
	return {}


# Laid out: a hover of each slot, checked the frame after.
func _queue_hovers(s: Vector2, mode: String) -> String:
	var want: Dictionary = FILLED[mode]
	var count: int = {"gear": InventoryScreen.GEAR_SLOTS.size(), "appearance": InventoryScreen.APPEARANCE_SLOTS.size(),
			"ships": InventoryScreen.SHIP_SLOTS.size()}[mode]
	if _screen._slot_rects.size() != count:
		return "%dx%d %s: %d slots drawn, %d expected" % [int(s.x), int(s.y), mode, _screen._slot_rects.size(), count]
	if _screen.tooltip_rect != Rect2():
		return "%dx%d %s: a tooltip with the mouse off the screen" % [int(s.x), int(s.y), mode]
	var at := _step + 1
	for sr: Dictionary in _screen._slot_rects:
		var slot := str(sr["slot"])
		var rect: Rect2 = sr["rect"]
		var id := int(want.get(slot, 0))
		_steps.insert(at, [func() -> void: _screen._mouse_pos = rect.get_center(),
				_check_hover.bind(s, mode, slot, rect, id)])
		at += 1
	return ""


func _check_hover(s: Vector2, mode: String, slot: String, rect: Rect2, id: int) -> String:
	var label := "%dx%d %s %s" % [int(s.x), int(s.y), mode, slot]
	var tip := _screen.tooltip_rect
	if id == 0:
		_empty += 1
		if tip != Rect2() or _screen.tooltip_title != "":
			return "%s: the empty slot shows a tooltip (%s at %s)" % [label, _screen.tooltip_title, tip]
		return ""
	_hovered += 1
	var inst := _inst(id)
	var def := _def(str(inst["def_id"]))
	var full := ItemTooltip.item_name(def, inst)
	if _screen.tooltip_title != full:
		return "%s: the tooltip is titled \"%s\", not \"%s\"" % [label, _screen.tooltip_title, full]
	var lines := ItemTooltip.build_lines(def, inst, _screen.store)
	var u := _screen.u
	# The title and a row a line at least (long ones wrap to more).
	if tip.size.y < (34.0 + lines.size() * 16.0) * u - 0.5:
		return "%s: the tooltip %s is too short for its %d lines" % [label, tip, lines.size()]
	if not Rect2(Vector2.ZERO, _screen.size).encloses(tip):
		return "%s: the tooltip %s leaves the %s window" % [label, tip, _screen.size]
	if tip.intersects(rect):
		return "%s: the tooltip %s covers its slot %s" % [label, tip, rect]
	if tip.position.distance_to(rect.get_center()) > 400.0 * u:
		return "%s: the tooltip %s is far from its slot %s" % [label, tip, rect]
	if _shot != "":
		root.get_texture().get_image().save_png("%s_slottip_%dx%d_%s_%s.png" % [_shot, int(s.x), int(s.y), mode,
				slot.replace(":", "_")])
	return ""


# Dragging, Copy From's chooser and Salvage's question each hide it.
func _queue_hidden() -> String:
	var primary: Rect2
	for sr: Dictionary in _screen._slot_rects:
		if str(sr["slot"]) == "primary":
			primary = sr["rect"]
	var at := _step + 1
	_steps.insert(at, [func() -> void: _screen._mouse_pos = primary.get_center(),
			func() -> String:
				return "" if _screen.tooltip_title == "PLX-1 Rocket Launcher" \
						else "the primary slot shows no tooltip before the hidden checks"])
	_steps.insert(at + 1, [func() -> void:
				_screen._dragging_inst = _inst(10).duplicate()
				_screen._drag_active = true,
			_check_hidden.bind("while dragging")])
	_steps.insert(at + 2, [func() -> void:
				_screen._dragging_inst = {}
				_screen._drag_active = false
				_screen._on_click("copy:open", Vector2.ZERO),
			_check_hidden.bind("under Copy From's chooser")])
	_steps.insert(at + 3, [func() -> void:
				_screen.close_popup()
				_screen._salvage_ask_id = 10,
			_check_hidden.bind("under Salvage's question")])
	_steps.insert(at + 4, [func() -> void: _screen.close_popup(),
			func() -> String:
				return "" if _screen.tooltip_title == "PLX-1 Rocket Launcher" \
						else "the tooltip didn't come back after the question closed"])
	return ""


func _check_hidden(why: String) -> String:
	if _screen.tooltip_rect != Rect2() or _screen.tooltip_title != "":
		return "a tooltip (%s) shows %s" % [_screen.tooltip_title, why]
	return ""


func _process(_delta: float) -> bool:
	if _screen == null:
		quit(1)  # (setup failed: see the error above)
		return true
	_frames += 1
	if _frames < 2:
		return false
	if _step >= _steps.size():
		if _hovered != SIZES.size() * 9 or _empty == 0:
			_fail("checked %d filled slots (%d expected) and %d empty" % [_hovered, SIZES.size() * 9, _empty])
			return true
		print("slot_tooltip_test: all passed (%d filled slots, %d empty, %d sizes)" % [_hovered, _empty, SIZES.size()])
		quit(0)
		return true
	var pair: Array = _steps[_step]
	if _frames % 2 == 0:
		(pair[0] as Callable).call()
		_screen.queue_redraw()
		return false
	var why := str((pair[1] as Callable).call())
	if why != "":
		_fail(why)
		return true
	_step += 1
	return false
