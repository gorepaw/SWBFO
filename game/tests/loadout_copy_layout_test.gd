# Checks the Gear & Loadouts screen's Copy From... button (bug report 187,
# game/ui/inventory_screen.gd):
# 1. At 1920x1080 and smaller windows, in the Gear and the Cosmetic Override
#    panels, it stays inside the left panel and overlaps none of the
#    screen's other buttons, its slots, the preview or the panel's foot
#    lines (the stats and the help).
# 2. Its chooser (the other four loadouts) and its question stay inside the
#    left panel, under its header row and clear of the search box, with
#    their buttons inside them and apart.
# 3. The flow: Copy From..., a loadout, Copy asks for the copy once (from,
#    to) and shows the target with the source's every slot under its own
#    name; never itself; Cancel and close_popup put it away.
# Pass a path prefix as the first user argument to save a screenshot of
# each case (<prefix>_copy_<w>x<h>_<mode>_<popup>.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")

const SIZES := [Vector2(1920, 1080), Vector2(1600, 900), Vector2(1280, 720), Vector2(1024, 768), Vector2(800, 600)]


# The stats lines' numbers, as the store's compute_loadout_stats gives them.
class StubStore extends RefCounted:
	func compute_loadout_stats(_species: String, _lo: Dictionary, _inv: Array, _resolved: bool) -> Dictionary:
		return {"max_health": 415.0, "run_speed": 7.0, "max_energy": 100.0, "armor_class": "none",
				"mitigation": 0.0, "mitigation_laser": 0.0, "mitigation_ballistic": 0.0, "mitigation_explosive": 0.0}


var _screen: InventoryScreen
var _shot := ""
var _cases: Array = []  # [size, mode, popup]
var _frames := 0
var _copied: Array = []  # loadout_copied's [from, to]


func _fail(msg: String) -> void:
	push_error("loadout_copy_layout_test: " + msg)
	quit(1)


func _loadouts() -> Array:
	return [
		{"slot_index": 0, "name": "B1 Carbine", "primary_id": 1, "sidearm_id": 0, "secondary_id": 0,
				"gear_ids": {}, "appearance_ids": {}},
		{"slot_index": 1, "name": "Hot", "primary_id": 0, "sidearm_id": 0, "secondary_id": 0,
				"gear_ids": {"mount": 11, "instrument": 12}, "appearance_ids": {}},
		{"slot_index": 2, "name": "Sniper", "primary_id": 21, "sidearm_id": 22, "secondary_id": 0,
				"gear_ids": {"helmet": 23, "deflector_shield": 25}, "appearance_ids": {"chest": 24}, "companion": "7"},
	]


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
	_screen.loadouts = _loadouts()
	_screen.active_loadout_idx = 1  # editing "Hot"
	_screen.loadout_copied.connect(func(from_slot: int, to_slot: int) -> void: _copied.append([from_slot, to_slot]))
	_screen.open_screen()
	for s: Vector2 in SIZES:
		for mode in ["gear", "appearance"]:
			for popup in ["", "pick", "confirm"]:
				_cases.append([s, mode, popup])


func _rect_of(c: Control) -> Rect2:
	return Rect2(c.position, c.size)


# The left panel and its header row's foot, as _paint lays them out.
func _left_panel() -> Rect2:
	var u := _screen.u
	var box := _screen.centered(920, 540, Vector2(0, 8))
	var x := box.position.x + 16 * u
	var y := box.position.y + 12 * u
	return Rect2(x, y + 38 * u, 468 * u, box.size.y - 62 * u)


func _check_button(label: String) -> String:
	var r := _screen.copy_button_rect
	var left := _left_panel()
	if r.size.x <= 0.0 or r.size.y < 12.0 * _screen.u:
		return "%s: the button is %s, too small" % [label, r]
	if not left.encloses(r):
		return "%s: the button %s leaves the left panel %s" % [label, r, left]
	for reg: Dictionary in _screen._regions:
		var id := str(reg["id"])
		if id.begins_with("copy:"):
			continue  # (itself, and its chooser over everything: _check_popup)
		if (reg["rect"] as Rect2).intersects(r):
			return "%s: the button %s overlaps %s at %s" % [label, r, id, reg["rect"]]
	for sr: Dictionary in _screen._slot_rects:
		if (sr["rect"] as Rect2).intersects(r):
			return "%s: the button overlaps the %s slot at %s" % [label, sr["slot"], sr["rect"]]
	if _screen._stage_rect.intersects(r):
		return "%s: the button overlaps the preview %s" % [label, _screen._stage_rect]
	if _screen.bottom_line_rects.size() < 4:
		return "%s: expected the stats and help lines, got %d" % [label, _screen.bottom_line_rects.size()]
	for line: Rect2 in _screen.bottom_line_rects:
		if line.intersects(r):
			return "%s: the button overlaps a foot line at %s" % [label, line]
	if _rect_of(_screen._search_edit).intersects(r):
		return "%s: the button overlaps the search box" % label
	return ""


func _check_popup(label: String, popup: String) -> String:
	var p := _screen.copy_popup_rect
	var left := _left_panel()
	var screen_rect := Rect2(Vector2.ZERO, _screen.size)
	if not left.encloses(p):
		return "%s: the chooser %s leaves the left panel %s" % [label, p, left]
	if _rect_of(_screen._search_edit).intersects(p):
		return "%s: the chooser overlaps the search box" % label
	if _screen.copy_button_rect.intersects(p):
		return "%s: the chooser covers Copy From... itself" % label
	var buttons: Array[Rect2] = []
	var picks := 0
	for reg: Dictionary in _screen._regions:
		var id := str(reg["id"])
		var r: Rect2 = reg["rect"]
		if id in ["rename", "pmode:ships", "pmode:gear", "pmode:appearance"] and r.intersects(p):
			return "%s: the chooser covers the header's %s" % [label, id]
		if not id.begins_with("copy:") or id in ["copy:open", "copy:panel"] or r == screen_rect:
			continue
		if not p.encloses(r):
			return "%s: %s at %s is outside the chooser %s" % [label, id, r, p]
		for other: Rect2 in buttons:
			if other.intersects(r):
				return "%s: %s overlaps another of the chooser's buttons" % [label, id]
		buttons.append(r)
		if id.begins_with("copy:from:"):
			picks += 1
			if id == "copy:from:1":
				return "%s: the chooser offers the loadout being edited" % label
	if popup == "pick" and (picks != 4 or buttons.size() != 5):
		return "%s: the chooser shows %d loadouts and %d buttons (4 and 5 expected)" % [label, picks, buttons.size()]
	if popup == "confirm" and (picks != 0 or buttons.size() != 2):
		return "%s: the question shows %d buttons (Copy and Cancel expected)" % [label, buttons.size()]
	return ""


# The flow, as clicks: the copy asked once, shown at once.
func _check_flow() -> String:
	_screen._copy_step = ""
	_copied.clear()
	_screen._on_click("copy:open", Vector2.ZERO)
	if _screen._copy_step != "pick":
		return "Copy From... didn't open the chooser"
	_screen._on_click("copy:from:1", Vector2.ZERO)  # the loadout being edited
	if _screen._copy_step != "pick":
		return "a loadout was offered to copy onto itself"
	_screen._on_click("copy:from:2", Vector2.ZERO)
	if _screen._copy_step != "confirm" or _screen._copy_from != 2:
		return "picking Sniper didn't ask first"
	_screen._on_click("copy:cancel", Vector2.ZERO)
	if _screen._copy_step != "" or not _copied.is_empty():
		return "Cancel didn't put the question away without copying"
	_screen._on_click("copy:open", Vector2.ZERO)
	_screen._on_click("copy:from:2", Vector2.ZERO)
	_screen._on_click("copy:yes", Vector2.ZERO)
	if _copied != [[2, 1]]:
		return "Copy asked for %s, not [[2, 1]]" % [_copied]
	if _screen._copy_step != "":
		return "the chooser stayed open after Copy"
	var hot := _screen._loadout_at(1)
	var sniper := _screen._loadout_at(2)
	if str(hot.get("name", "")) != "Hot" or int(hot.get("slot_index", -1)) != 1:
		return "the copy didn't keep Hot's name and slot: %s" % [hot]
	for key in ["primary_id", "sidearm_id", "secondary_id", "gear_ids", "appearance_ids", "companion"]:
		if hot.get(key) != sniper.get(key):
			return "the copy's %s is %s, Sniper's %s" % [key, hot.get(key), sniper.get(key)]
	if int(sniper.get("primary_id", 0)) != 21 or str(sniper.get("name", "")) != "Sniper":
		return "the source changed: %s" % [sniper]
	if not _screen._copy_note.contains("Sniper's") or not _screen._copy_note.contains("Hot"):
		return "no note of the copy: %s" % _screen._copy_note
	if InventoryScreen.loadout_item_count(sniper) != 5 or InventoryScreen.loadout_item_count({}) != 0:
		return "loadout_item_count: %d" % InventoryScreen.loadout_item_count(sniper)
	_screen._on_click("copy:open", Vector2.ZERO)
	if not _screen.close_popup() or _screen.close_popup():
		return "close_popup didn't close it just once"
	return ""


func _process(_delta: float) -> bool:
	if _screen == null:
		quit(1)  # (setup failed: see the error above)
		return true
	_frames += 1
	var i := _frames / 2 - 1
	if i < 0:
		return false
	if i < _cases.size():
		var c: Array = _cases[i]
		var s: Vector2 = c[0]
		if _frames % 2 == 0:
			_screen.size = s
			_screen._paperdoll_mode = c[1]
			_screen._copy_step = c[2]
			_screen._copy_from = 2 if c[2] == "confirm" else -1
			_screen.queue_redraw()
			return false
		var label := "%dx%d %s%s" % [int(s.x), int(s.y), c[1], (" " + c[2]) if c[2] != "" else ""]
		var why := _check_button(label)
		if why == "" and c[2] != "":
			why = _check_popup(label, c[2])
		if why != "":
			_fail(why)
			return true
		if _shot != "":
			root.get_texture().get_image().save_png("%s_copy_%dx%d_%s_%s.png" % [_shot, int(s.x), int(s.y), c[1],
					c[2] if c[2] != "" else "none"])
		return false
	var flow := _check_flow()
	if flow != "":
		_fail(flow)
		return true
	print("loadout_copy_layout_test: all passed (%d layouts)" % _cases.size())
	quit(0)
	return true
