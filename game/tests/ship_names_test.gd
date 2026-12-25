# Checks ship loadout names (admin report 279: "ditch the number denoting
# the slot and make the default name Vulture Droid or whatever it should be
# based on the chassis instead of Ship 1").
# 1. core ship_loadout_names through SwbfoCharacterStore, on the real
#    catalog: an unnamed loadout (or one still the old default "Ship N") is
#    its chassis's name without "Chassis"; a second on one chassis is
#    "Vulture Droid 2"; no chassis is "Empty Ship"; a player's name stays.
# 2. Gear & Loadouts' Ships tabs and header show those names, and renaming to
#    blank saves it unnamed (not "Ship N").
# 3. The summon picker's header is the name alone, no slot number, and its
#    footer hint names no number the player can't see.
# Needs the built GDExtension.
#   godot --headless --path game --script res://tests/ship_names_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")
const ShipPicker = preload("res://ui/ship_picker.gd")

const INVENTORY := [
	{"id": 1, "def_id": "chassis_separatists_vulture", "quantity": 1},
	{"id": 2, "def_id": "chassis_separatists_vulture", "quantity": 1},
	{"id": 3, "def_id": "chassis_neutral_z95", "quantity": 1},
]


# The picker, recording what it writes.
class Recorder extends "res://ui/ship_picker.gd":
	var written: Array[String] = []

	func text(font: String, value: String, at: Vector2, align := "Left", color := TEXT, scale := 1.0) -> void:
		written.append(value)
		super.text(font, value, at, align, color, scale)


var _failed := 0
var _frames := 0
var _picker: Recorder
var _screen: Control
var _saved: Array = []


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failed += 1


func _initialize() -> void:
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	_check(store != null, "SwbfoCharacterStore is registered")
	if store == null:
		quit(1)
		return
	_check(store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK, "the catalog loads")
	var loadouts := [
		{"slot_index": 0, "name": "Ship 1", "chassis_id": 1, "part_ids": {}},  # the old default
		{"slot_index": 1, "name": "", "chassis_id": 2, "part_ids": {}},
		{"slot_index": 2, "name": "Red Five", "chassis_id": 3, "part_ids": {}},
		{"slot_index": 3, "name": "", "chassis_id": 0, "part_ids": {}},
	]
	var names: Dictionary = store.ship_loadout_names(loadouts, INVENTORY)
	_check(str(names.get(0, "")) == "Vulture Droid", "\"Ship 1\" is unnamed: \"%s\"" % names.get(0, ""))
	_check(str(names.get(1, "")) == "Vulture Droid 2", "the second Vulture: \"%s\"" % names.get(1, ""))
	_check(str(names.get(2, "")) == "Red Five", "a player's name stays: \"%s\"" % names.get(2, ""))
	_check(str(names.get(3, "")) == "Empty Ship", "no chassis: \"%s\"" % names.get(3, ""))
	loadouts[2]["name"] = ""
	names = store.ship_loadout_names(loadouts, INVENTORY)
	_check(str(names.get(2, "")) == "Z-95 Headhunter", "unnamed Z-95: \"%s\"" % names.get(2, ""))

	# Gear & Loadouts, Ships.
	var screen: Control = InventoryScreen.new()
	root.add_child(screen)
	screen.store = store
	screen.inventory = INVENTORY.duplicate(true)
	screen.ship_loadouts = [loadouts[0], loadouts[1]]
	screen._paperdoll_mode = "ships"
	var shown: Dictionary = screen.ship_names()
	_check(str(shown.get(0, "")) == "Vulture Droid" and str(shown.get(1, "")) == "Vulture Droid 2"
			and str(shown.get(3, "")) == "Empty Ship" and str(shown.get(4, "")) == "Empty Ship",
			"the Ships tabs' names: %s" % shown)
	for slot in 5:
		var tab: String = screen._ship_tab_label(slot, shown)
		_check(not tab.begins_with("S%d" % (slot + 1)) and not tab.begins_with("%d" % (slot + 1)),
				"tab %d shows no slot number: \"%s\"" % [slot, tab])
	screen.ship_loadout_saved.connect(func(lo: Dictionary) -> void: _saved.append(lo))
	_screen = screen

	# The summon picker.
	_check(not ShipPicker.HINT.contains("number"), "the hint names no number: \"%s\"" % ShipPicker.HINT)
	_check(ShipPicker.HINT == "A / D to choose  |  Enter or 1-5 to summon  |  Esc to close",
			"the hint: \"%s\"" % ShipPicker.HINT)
	var art := Bf2Art.load_from("res://imported_assets/hud")
	_check(art != null, "the hud art loads")
	_picker = Recorder.new(art)
	root.add_child(_picker)
	_picker.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_picker.position = Vector2.ZERO
	_picker.size = Vector2(1600, 900)
	_picker.set_choices([
		{"slot": 0, "name": "Vulture Droid", "chassis": "Vulture Droid Chassis", "role": "fighter", "model": ""},
		{"slot": 1, "name": "Vulture Droid 2", "chassis": "Vulture Droid Chassis", "role": "fighter", "model": ""},
	])
	_check(ShipPicker.header_text({"slot": 3, "name": "", "chassis": "X-wing"}) == "X-wing",
			"a nameless choice shows its chassis")


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 2:  # (its _ready has run: the name box is there)
		_screen._ship_slot = 1
		_screen._on_rename_submitted("Gold Leader")
		_check(str(_screen.ship_names().get(1, "")) == "Gold Leader", "renamed: \"Gold Leader\"")
		_screen._on_rename_submitted("   ")
		_check(_saved.size() == 2 and str(_saved[0].get("name", "")) == "Gold Leader"
				and str(_saved[1].get("name", "x")) == "", "renamed, then blank: saved unnamed (%s)" % [_saved])
		_check(str(_screen.ship_names().get(1, "")) == "Vulture Droid 2", "blank again: the chassis names it")
	if _frames == 3:
		_picker.written.clear()
		_picker.queue_redraw()
	if _frames == 6:
		var w := _picker.written
		_check(w.has("SUMMON A SHIP"), "the picker painted (%d texts)" % w.size())
		_check(w.has("Vulture Droid"), "the header is the name alone: %s" % [w])
		for value: String in w:
			_check(not value.begins_with("1  ") and not value.contains("Ship 1"), "no slot number in \"%s\"" % value)
		_check(w.has(ShipPicker.HINT), "the footer is the hint")
		_picker.cycle(1)
		_picker.written.clear()
		_picker.queue_redraw()
	if _frames < 9:
		return false
	_check(_picker.written.has("Vulture Droid 2") and not _picker.written.has("2  Vulture Droid 2"),
			"the next: \"Vulture Droid 2\" alone")
	print("ship_names_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
	return true
