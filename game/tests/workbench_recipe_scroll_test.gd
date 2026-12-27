# The workbench's recipe column (request 305): every schematic's material and
# module rows stay inside it at 1920x1080 and 1360x768, what doesn't fit is
# reached by scrolling, and the wheel over the column scrolls it.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")

var _screen: WorkbenchScreen
var _ids: Array = []
var _sizes: Array = [Vector2(1920, 1080), Vector2(1360, 768)]
var _at := 0         # which schematic
var _size := 0       # which size
var _wait := 0
var _seen := {}      # rows seen across this schematic's scroll positions
var _failures: Array[String] = []
var _scrolled := 0   # schematics that needed scrolling
var _longest := ""   # one with the most rows


func _initialize() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	assert(store.load_professions(ProjectSettings.globalize_path("res://professions/professions.ini")) == OK)
	assert(store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK)
	assert(store.load_crafting(ProjectSettings.globalize_path("res://crafting/resources.ini"),
			ProjectSettings.globalize_path("res://crafting/schematics.ini")) == OK)
	_screen = WorkbenchScreen.new(art)
	root.add_child(_screen)
	_screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_screen.store = store
	_screen.catalog = store.get_catalog()
	_screen.resources = store.get_resources()
	_screen.schematics = store.get_schematics()
	_screen.materials = []
	_screen.open_screen("general", "Crafting Station")
	_screen.size = _sizes[0]
	# Those with 5 or more rows (the rest fit with room to spare).
	var most := 0
	for s: Dictionary in _screen.schematics:
		var rows: int = (s.get("slots", []) as Array).size() + _screen._enh_slots(s)
		if rows >= 5:
			_ids.append(str(s.get("id", "")))
		if rows > most:
			most = rows
			_longest = str(s.get("id", ""))
	assert(not _ids.is_empty())
	_open(0)


func _open(i: int) -> void:
	_at = i
	_seen = {}
	_screen._select_schematic(_ids[_at])
	_screen.queue_redraw()
	_wait = 0


func _rows() -> Array:
	return _screen._regions.filter(func(r: Dictionary) -> bool:
			return str(r["id"]).begins_with("cslot:") or str(r["id"]).begins_with("eslot:"))


func _process(_delta: float) -> bool:
	_wait += 1
	if _wait < 2:
		return false
	_wait = 0
	var column: Rect2 = _screen._recipe_rect
	var sch := _screen._current_schematic()
	var where := "%s at %s" % [_ids[_at], _screen.size]
	for r: Dictionary in _rows():
		if not column.grow(0.5).encloses(r["rect"]):
			_failures.append("%s: %s %s leaves the column %s" % [where, r["id"], r["rect"], column])
		_seen[str(r["id"])] = true
	var bar: Dictionary = _screen._scrollbars.get("_slot_scroll", {})
	if not bar.is_empty() and _screen._slot_scroll < int(bar["total"]) - int(bar["shown"]):
		# The wheel over the column: the next row.
		var was := _screen._slot_scroll
		var wheel := InputEventMouseButton.new()
		wheel.button_index = MOUSE_BUTTON_WHEEL_DOWN
		wheel.pressed = true
		wheel.position = column.get_center()
		_screen._gui_input(wheel)
		if _screen._slot_scroll != was + 1:
			_failures.append("%s: the wheel over the column didn't scroll it" % where)
		else:
			return false
	if not bar.is_empty():
		_scrolled += 1
	var want: int = (sch.get("slots", []) as Array).size() + _screen._slot_enhancements.size()
	if _seen.size() != want:
		_failures.append("%s: %d of %d rows reached (%s)" % [where, _seen.size(), want, _seen.keys()])
	if _at + 1 < _ids.size():
		_open(_at + 1)
		return false
	if _size + 1 < _sizes.size():
		_size += 1
		_screen.size = _sizes[_size]
		_open(0)
		return false
	for f in _failures.slice(0, 20):
		print("FAIL ", f)
	print("workbench_recipe_scroll_test: %d schematics (the longest %s), %d scrolled, %s" % [_ids.size(), _longest,
			_scrolled, "FAILED %d" % _failures.size() if _failures else "ok"])
	quit(1 if _failures else 0)
	return true
