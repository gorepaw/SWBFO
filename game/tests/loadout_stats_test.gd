# The Gear & Loadouts screen's stats lines, drawn with the real store
# (SwbfoCharacterStore), not a stand-in: a call the store doesn't take stops
# the panel's painting at the stats, losing them, the help lines and Copy From...
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")

var _screen: InventoryScreen
var _frames := 0


func _fail(msg: String) -> void:
	print("FAIL loadout_stats_test: " + msg)
	quit(1)


func _initialize() -> void:
	var db_path := ProjectSettings.globalize_path("res://loadout_stats_test_temp.sqlite")
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null or store.open(db_path) != OK or store.load_catalog(
			ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) != OK:
		return _fail("setup")
	var cid := int(store.create_character("Stats", "wookiee", "male", "{}", "Mos Eisley", Vector3.ZERO, 0.0)["id"])
	store.ensure_starter_kit(cid)
	_screen = InventoryScreen.new(art)
	root.add_child(_screen)
	_screen.catalog = store.get_catalog()
	_screen.store = store
	_screen.species = "wookiee"
	_screen.inventory = store.list_items(cid)
	_screen.loadouts = store.list_loadouts(cid)
	_screen.open_screen()


func _process(_delta: float) -> bool:
	if _screen == null:
		quit(1)
		return true
	_frames += 1
	if _frames < 4:
		_screen.queue_redraw()
		return false
	# Two stats lines, two help lines.
	if _screen.bottom_line_rects.size() < 4:
		_fail("expected the stats and help lines, got %d" % _screen.bottom_line_rects.size())
		return true
	if _screen.copy_button_rect.size.x <= 0.0:
		_fail("no Copy From... button")
		return true
	print("loadout_stats_test: all passed")
	quit(0)
	return true
