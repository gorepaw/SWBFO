# A Food & Chemical station's Gene Lab hatches the eggs carried (admin
# report 250): each egg, Bio-Engineered or the catalog's own (Yarsa's), gets
# a Hatch button, and a click sends the datapad Lab's hatch request for that
# item. Nothing else carried gets one. Pass `-- <prefix>` (not headless) for
# a screenshot.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")

var _screen: WorkbenchScreen
var _shot := ""
var _frames := 0
var _sent: Array = []


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	assert(store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK)
	_screen = WorkbenchScreen.new(art)
	root.add_child(_screen)
	_screen.store = store
	_screen.catalog = store.get_catalog()
	_screen.spec = {"samples": []}
	_screen.inventory = [
		{"id": 11, "def_id": "wp_rifle_e11", "grade": 1, "custom_name": "", "color_json": "{}"},
		{"id": 12, "def_id": "bio_creature_egg", "grade": 1, "custom_name": "Eopie Egg", "color_json": "{}"},
		{"id": 13, "def_id": "ch_starter_egg", "grade": 1, "custom_name": "", "color_json": "{}"}]
	_screen.specialist_requested.connect(func(action: int, id: String, amount: int, iid: int, text: String) -> void:
		_sent.append([action, id, amount, iid, text]))
	_screen.open_screen("food", "Food & Chemical Crafting Station")
	_screen._tab = "lab"
	_screen.queue_redraw()


func _fail(why: String) -> bool:
	printerr("gene_lab_hatch: FAIL %s" % why)
	quit(1)
	return true


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames < 4:
		return false
	var ids: Array = _screen._regions.map(func(r: Dictionary) -> String: return r["id"])
	var hatches: Array = ids.filter(func(i: String) -> bool: return i.begins_with("lab_hatch:"))
	hatches.sort()
	if hatches != ["lab_hatch:12", "lab_hatch:13"]:
		return _fail("the eggs' Hatch buttons: %s" % [hatches])
	if _shot != "":
		root.get_texture().get_image().save_png("%s_lab.png" % _shot)
	# A click sends the datapad Lab's request (SpecialistRequest hatch_egg) for that egg.
	_screen._on_click("lab_hatch:12", Vector2.ZERO)
	if _sent != [[WorkbenchScreen.HATCH_EGG, "", 0, 12, ""]] or WorkbenchScreen.HATCH_EGG != 8:
		return _fail("sent: %s" % [_sent])
	_screen._on_click("lab_hatch:13", Vector2.ZERO)
	if _sent.size() != 2 or int(_sent[1][3]) != 13:
		return _fail("sent: %s" % [_sent])
	print("gene_lab_hatch: OK")
	quit(0)
	return true
