# Checks ground loadout names carry no slot number (admin report 292: "when i
# had us get rid of the number next to the loadout for ships lets do that for
# our ground loadouts too"; ships: admin report 279, ship_names_test).
# The spawn screen's carousel (a battle, a queued match or a city battle)
# read "3  Sniper"; it now reads "Sniper". Checks, painted:
# 1. The carousel's label is the loadout's name alone, for each loadout as
#    the arrows turn through them (the number keys still pick by position:
#    the screen's loadout_chosen index is untouched).
# 2. No text it writes starts with a slot number.
# 3. Unnamed loadouts (blank, or still "Loadout N") show as their primary
#    weapon's name (sidearm's with no primary, "Empty Loadout" with neither),
#    told apart by " 2", " 3"; a name the player typed always wins, even when
#    it is "Loadout 4"; the saved name is not rewritten.
# 4. The same names on Gear & Loadouts' tabs, header and Copy From list, and
#    a rename box that starts blank for an unnamed loadout (needs the built
#    GDExtension).
#   godot --headless --path game --script res://tests/loadout_names_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const SpawnScreen = preload("res://ui/spawn_screen.gd")
const LoadoutNames = preload("res://ui/loadout_names.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")


# The spawn screen, recording what it writes.
class Recorder extends "res://ui/spawn_screen.gd":
	var written: Array[String] = []

	func text(font: String, value: String, at: Vector2, align := "Left", color := TEXT, scale := 1.0) -> void:
		written.append(value)
		super.text(font, value, at, align, color, scale)


var _failed := 0
var _frames := 0
var _screen: Recorder
var _chosen: Array[int] = []
var _gear: Control


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failed += 1


func _initialize() -> void:
	_check_names()
	_check_gear_screen()
	_check(SpawnScreen.unit_label({"name": "Sniper"}) == "Sniper", "the label is the name alone")
	_check(SpawnScreen.unit_label({}) == "", "no loadout: no label")
	var art := Bf2Art.load_from("res://imported_assets/hud")
	_check(art != null, "the hud art loads")
	_screen = Recorder.new(art)
	root.add_child(_screen)
	_screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_screen.position = Vector2.ZERO
	_screen.size = Vector2(1600, 900)
	_screen.title = "Mos Espa"
	_screen.side = {"name": "Separatists", "icon": "cis_icon", "color": Color.WHITE}
	_screen.loadouts = [
		{"name": "Plain", "weapons": [], "max_health": 400.0, "look": {}},
		{"name": "Sturdy", "weapons": [], "max_health": 500.0, "look": {}},
		{"name": "Sniper", "weapons": ["DLT-20A Longblaster"], "max_health": 634.0, "look": {}},
	]
	_screen.loadout = 2
	_screen.loadout_chosen.connect(func(i: int) -> void: _chosen.append(i))


func _check_names() -> void:
	# The rule, on its own.
	var shown := LoadoutNames.names([
		{"slot_index": 0, "name": "Loadout 1", "weapon": "E-11"},
		{"slot_index": 1, "name": "", "weapon": "E-11"},
		{"slot_index": 2, "name": "Sniper", "weapon": "DLT-20A"},
		{"slot_index": 3, "name": "Loadout 4", "weapon": ""},
		{"slot_index": 4, "name": "Loadout 2", "weapon": ""},  # (another slot's default: a name the player typed)
	])
	_check(shown == {0: "E-11", 1: "E-11 2", 2: "Sniper", 3: "Empty Loadout", 4: "Loadout 2"},
			"names as shown: %s" % [shown])
	shown = LoadoutNames.names([
		{"slot_index": 2, "name": "E-11", "weapon": ""},
		{"slot_index": 0, "name": "", "weapon": "E-11"},
		{"slot_index": 1, "name": "", "weapon": "E-11"},
	])
	_check(shown == {2: "E-11", 0: "E-11 2", 1: "E-11 3"}, "a typed name is taken first, the lowest free number: %s" % [shown])
	_check(LoadoutNames.typed(2, "Loadout 3") == "" and LoadoutNames.typed(2, "  ") == ""
			and LoadoutNames.typed(2, " Sniper ") == "Sniper" and LoadoutNames.typed(2, "Loadout 1") == "Loadout 1",
			"typed(): the slot's own default is no name")
	for name: Variant in shown.values():
		_check(not str(name).begins_with("Loadout "), "no \"Loadout N\" in %s" % name)


func _check_gear_screen() -> void:
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	_check(store != null and store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK, "the catalog loads")
	var art := Bf2Art.load_from("res://imported_assets/hud")
	var screen: Control = InventoryScreen.new(art)
	root.add_child(screen)
	screen.size = Vector2(1600, 900)
	screen.visible = false  # (not painted: the names only)
	screen.u = 900 / Bf2Art.FONT_REFERENCE
	screen.store = store
	screen.inventory = [
		{"id": 1, "def_id": "wp_rifle_e11", "quantity": 1, "grade": 1, "mark": 2},
		{"id": 2, "def_id": "wp_rifle_e11", "quantity": 1, "grade": 1, "mark": 0},
	]
	var los: Array = []
	for slot in 5:
		los.append({"slot_index": slot, "name": "Loadout %d" % (slot + 1), "primary_id": 0, "sidearm_id": 0,
				"secondary_id": 0, "gear_ids": {}, "appearance_ids": {}})
	los[0]["primary_id"] = 1
	los[1]["primary_id"] = 2
	los[2]["name"] = "Sniper"
	screen.loadouts = los
	var shown: Dictionary = screen.loadout_names()
	_check(shown == {0: "E-11 Blaster Carbine", 1: "E-11 Blaster Carbine 2", 2: "Sniper", 3: "Empty Loadout",
			4: "Empty Loadout"}, "the tabs' names, no Mk: %s" % [shown])
	for slot in 5:
		var tab: String = screen._tab_label(slot, shown)
		_check(not tab.begins_with("L%d" % (slot + 1)) and not tab.begins_with("Loadout") and not tab.begins_with("%d" % (slot + 1)),
				"tab %d shows no slot number: \"%s\"" % [slot, tab])
	_check(screen._loadout_name(1) == "E-11 Blaster Carbine 2", "Copy From lists it by name")
	_check(los[0]["name"] == "Loadout 1", "the saved name is not rewritten")
	_gear = screen


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 2:  # (its _ready has run: the name box is there)
		_gear._edit_slot = 0
		_gear._on_click("rename", Vector2.ZERO)
		_check(_gear._name_edit.text == "", "an unnamed loadout's rename box starts blank: \"%s\"" % _gear._name_edit.text)
		_check(_gear._name_edit.placeholder_text.contains("blank"), "its hint says what blank does")
		_gear._edit_slot = 2
		_gear._on_click("rename", Vector2.ZERO)
		_check(_gear._name_edit.text == "Sniper", "a typed name is the box's text")
	if _frames == 3:
		_screen.written.clear()
		_screen.queue_redraw()
	if _frames == 6:
		var w := _screen.written
		_check(w.has("Sniper"), "the carousel says \"Sniper\": %s" % [w])
		for value: String in w:
			_check(not (value.length() > 2 and value.substr(0, 1).is_valid_int() and value.substr(1, 2) == "  "),
					"no slot number in \"%s\"" % value)
		_screen.cycle(1)  # (the arrows still go by position: 2 -> 0)
		_check(_chosen == [0], "the arrow picks by position: %s" % [_chosen])
		_screen.loadout = 0
		_screen.written.clear()
		_screen.queue_redraw()
	if _frames < 9:
		return false
	_check(_screen.written.has("Plain") and not _screen.written.has("1  Plain"), "the first: \"Plain\" alone")
	print("loadout_names_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
	return true
