# Checks ground loadout names carry no slot number (admin report 292: "when i
# had us get rid of the number next to the loadout for ships lets do that for
# our ground loadouts too"; ships: admin report 279, ship_names_test).
# The spawn screen's carousel (a battle, a queued match or a city battle)
# read "3  Sniper"; it now reads "Sniper". Checks, painted:
# 1. The carousel's label is the loadout's name alone, for each loadout as
#    the arrows turn through them (the number keys still pick by position:
#    the screen's loadout_chosen index is untouched).
# 2. No text it writes starts with a slot number.
#   godot --headless --path game --script res://tests/loadout_names_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const SpawnScreen = preload("res://ui/spawn_screen.gd")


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


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failed += 1


func _initialize() -> void:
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


func _process(_delta: float) -> bool:
	_frames += 1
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
