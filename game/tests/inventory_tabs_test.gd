# Checks for the inventory's categories (game/ui/inventory_screen.gd):
# 1. Sabacc cards have their own tab (not Junk/Med's), and so do mounts and
#    speeders (Mounts).
# 2. The Rescue Beacon is at the top of every list it's in, whatever the sort.
# Pass a path prefix as the first user argument to save a screenshot
# (<prefix>_inventory.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")

var _screen: InventoryScreen
var _shot := ""
var _frames := 0
var _checks: Array = []  # [category, sort, check(ids) -> String ("" passes)]


func _ids() -> Array:
	return _screen._filtered.map(func(inst: Dictionary) -> String: return str(inst["def_id"]))


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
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
	_screen = InventoryScreen.new(art)
	_screen.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(_screen)
	_screen.catalog = store.get_catalog()
	var ids := ["junk_worrt_hide", "vehicle_speeder_bike", "sabacc_plus_3", "sabacc_double_prismatic",
			"vehicle_swoop_bike", "supply_bacta_stim", "rescue_beacon", "sabacc_minus_2_gilded"]
	_screen.inventory = []
	for i in ids.size():
		_screen.inventory.append({"id": 100 + i, "def_id": ids[i], "grade": 1, "quantity": 1})
	_screen.open_screen()
	_checks = [
		["all", "name", func(got: Array) -> String:
			return "" if got.size() == ids.size() and got[0] == "rescue_beacon" else "all: %s" % [got]],
		["all", "kind", func(got: Array) -> String:
			return "" if got[0] == "rescue_beacon" else "all by kind: %s" % [got]],
		["all", "grade", func(got: Array) -> String:
			return "" if got[0] == "rescue_beacon" else "all by grade: %s" % [got]],
		["sabacc_card", "name", func(got: Array) -> String:
			got.sort()
			return "" if got == ["sabacc_double_prismatic", "sabacc_minus_2_gilded", "sabacc_plus_3"] else "sabacc: %s" % [got]],
		["vehicle", "name", func(got: Array) -> String:
			got.sort()
			return "" if got == ["vehicle_speeder_bike", "vehicle_swoop_bike"] else "mounts: %s" % [got]],
		["misc", "name", func(got: Array) -> String:
			return "" if got.size() == 2 and got[0] == "rescue_beacon" and not got.any(
					func(id: String) -> bool: return id.begins_with("sabacc_")) else "junk/med: %s" % [got]],
	]


# Each check: choose its tab and sort, let a frame paint the list, then look.
func _process(_delta: float) -> bool:
	if _screen == null:
		quit(1)  # (setup failed: see the error above)
		return true
	_frames += 1
	var step := _frames / 2 - 1
	if _frames % 2 == 0 and step >= 0 and step < _checks.size():
		_screen._category = _checks[step][0]
		_screen._sort_by = _checks[step][1]
		_screen.queue_redraw()
	elif _frames % 2 == 1 and step >= 0 and step < _checks.size():
		var why: String = _checks[step][2].call(_ids())
		if why != "":
			push_error(why)
			quit(1)
			return true
		if step == 0 and _shot != "":
			root.get_texture().get_image().save_png(_shot + "_inventory.png")
	elif step >= _checks.size():
		print("inventory_tabs_test: all passed")
		quit(0)
	return false
