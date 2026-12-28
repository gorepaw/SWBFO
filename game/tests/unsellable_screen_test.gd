# Sabacc emblems, ship chassis and bodysuits are never sold, salvaged or traded
# (the owner, 2026-12-28): the vendor's sell list, the workbench's Salvage tab,
# the inventory's Salvage button and the trade screens' lists (vendor stall,
# house container, city quest reward) leave them out, and none has a sell price.
# Needs the built GDExtension (the real catalog).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")
const VendorScreen = preload("res://ui/vendor_screen.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")
const TRADE_SCREENS := ["res://ui/vendor_stall_screen.gd", "res://ui/container_screen.gd",
		"res://ui/city_quest_screen.gd"]

const HIDDEN := ["emblem_anchorhead", "chassis_rebellion_xwing", "suit_imp_stormtrooper"]
const OTHERS := ["junk_womp_rat_hide", "wp_pistol_d18"]

var _frames := 0
var _vendor: Control
var _bench: Control


func _fail(msg: String) -> void:
	push_error("unsellable_screen_test: " + msg)
	print("FAIL unsellable_screen_test: " + msg)
	quit(1)


func _initialize() -> void:
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	var db := OS.get_user_data_dir().path_join("unsellable_screen_test.sqlite")
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(db + suffix):
			DirAccess.remove_absolute(db + suffix)
	if store.open(db) != OK:
		return _fail("could not open the store")
	if store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) != OK:
		return _fail("could not load the catalog: " + str(store.get_last_error()))
	var catalog: Array = store.get_catalog()
	var by_id := {}
	for def: Dictionary in catalog:
		by_id[str(def.get("id", ""))] = def
	var inventory: Array = []
	for id: String in HIDDEN + OTHERS:
		if not by_id.has(id):
			return _fail("the catalog has no " + id)
		inventory.append({"id": inventory.size() + 1, "def_id": id, "quantity": 1})
	for id: String in HIDDEN:
		if int(by_id[id].get("sell_value", 0)) != 0:
			return _fail("%s has a sell value" % id)
		if not bool(by_id[id].get("no_trade", false)):
			return _fail("%s isn't No Trade" % id)
		if InventoryScreen.can_salvage(by_id[id], true, false):
			return _fail("%s has a Salvage button" % id)
	for path: String in TRADE_SCREENS:
		var screen: Control = load(path).new()
		screen.inventory = inventory
		screen._defs = by_id
		var listed: Array = screen._carried().map(func(i: Dictionary) -> String: return str(i["def_id"]))
		listed.sort()
		if listed != OTHERS:
			return _fail("%s lists %s" % [path, listed])
		screen.free()

	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		return _fail("missing hud art")
	_vendor = VendorScreen.new(art)
	_vendor.size = Vector2(1280, 720)
	root.add_child(_vendor)
	_vendor.catalog = catalog
	_vendor.inventory = inventory
	_vendor.store = store
	_vendor.open_vendor("Junk Dealer", "junk_dealer")
	_bench = WorkbenchScreen.new(art)
	_bench.size = Vector2(1280, 720)
	root.add_child(_bench)
	_bench.catalog = catalog
	_bench.inventory = inventory
	_bench.store = store
	for def: Dictionary in catalog:
		_bench._cat_by_id[str(def.get("id", ""))] = def


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames < 5:
		return false
	var sell: Array = _vendor._filtered.map(func(i: Dictionary) -> String: return str(i["def_id"]))
	if sell != ["junk_womp_rat_hide"]:
		_fail("the sell list is %s" % [sell])
		return true
	var salvage: Array = _bench.salvage_rows().map(func(e: Dictionary) -> String: return str(e["inst"]["def_id"]))
	salvage.sort()
	if salvage != OTHERS:
		_fail("the salvage list is %s" % [salvage])
		return true
	print("unsellable_screen_test: all passed")
	quit(0)
	return true
