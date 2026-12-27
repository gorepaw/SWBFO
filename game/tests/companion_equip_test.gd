# Bug report 302: "we have Y summoning/unsummoning "equipped" companion and
# defaulting to first position. thing is i cant figure out how to "equip" a
# companion". The datapad's Companions rows have an Equip button (it said
# "Slot"), the equipped one's name starts with the summon key, a line under the
# rows says what Equip does, and the summon key falls back to the first
# companion your levels can field (not just the first) when none is equipped.
#
#   godot --headless --path game --script res://tests/companion_equip_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const DatapadScreen = preload("res://ui/datapad_screen.gd")
const SpecialistUI = preload("res://scenes/specialist_ui.gd")
const Settings = preload("res://ui/settings.gd")

const BOOK := {"companions": {
	"kreetle": {"name": "Kreetle", "kind": "creature", "role": "dps", "level": 1, "mountable": false},
	"droid_battle": {"name": "Battle Droid", "kind": "droid", "role": "dps", "level": 10, "mountable": false},
	"eopie": {"name": "Eopie", "kind": "creature", "role": "tank", "level": 5, "mountable": true},
}}

var _failures: Array[String] = []


func _companion(id: int, template: String, name: String, mark := 0) -> Dictionary:
	return {"id": id, "template": template, "name": name, "origin": "hatched", "mark": mark, "grade": 1,
			"grade_name": "Standard", "lean": "Balanced", "sockets": 0, "mark_xp": 0.0, "mark_cost": 100,
			"max_health": 300.0, "hit_damage": 20.0, "mount": false, "modules": PackedStringArray(),
			"augments": PackedStringArray()}


func _expect(ok: bool, what: String) -> void:
	if not ok:
		_failures.append(what)


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	var list := [_companion(1, "kreetle", "Nibbles"), _companion(2, "droid_battle", "B1"), _companion(3, "eopie", "Old Eo", 3)]
	# Equipped: that one, whatever the levels.
	var pick: Dictionary = SpecialistUI.summon_choice({"companion_slot": 3, "companions": list}, BOOK, {}, false)
	_expect(int(pick["id"]) == 3 and not bool(pick["fallback"]) and str(pick["blocked"]) == "", "equipped: %s" % pick)
	# None equipped, no Creature Handler (the owner's case): the droid his Droid Operations can field, not the Kreetle.
	pick = SpecialistUI.summon_choice({"companion_slot": 0, "companions": list}, BOOK, {"droid_operations": 12}, false)
	_expect(int(pick["id"]) == 2 and bool(pick["fallback"]) and str(pick["name"]) == "B1" and str(pick["blocked"]) == "",
			"first fieldable: %s" % pick)
	# Creature Handler 10: the Kreetle first; the Mk III Eopie would need 30.
	pick = SpecialistUI.summon_choice({"companion_slot": 0, "companions": list}, BOOK, {"creature_handler": 10}, false)
	_expect(int(pick["id"]) == 1, "the first one: %s" % pick)
	pick = SpecialistUI.summon_choice({"companion_slot": 0, "companions": [list[2]]}, BOOK, {"creature_handler": 10}, false)
	_expect(int(pick["id"]) == 3 and str(pick["blocked"]) == "Old Eo (Mk 3) needs Creature Handler 30", "Mk held: %s" % pick)
	# None fieldable: the first's reason (the server still asked, about the first).
	pick = SpecialistUI.summon_choice({"companion_slot": 0, "companions": list}, BOOK, {}, false)
	_expect(int(pick["id"]) == 1 and str(pick["blocked"]) == "a Kreetle needs Creature Handler 1", "none fieldable: %s" % pick)
	# In a match: the server sends the loadout's.
	pick = SpecialistUI.summon_choice({"companion_slot": 0, "companions": list}, BOOK, {"creature_handler": 50}, true)
	_expect(int(pick["id"]) == 0 and not bool(pick["fallback"]), "in a match: %s" % pick)
	# The key's label in Settings says it's the equipped one.
	var label := ""
	for b: Array in Settings.ACTIONS:
		if str(b[0]) == "companion_summon":
			label = str(b[1])
	_expect(label.contains("Equipped"), "settings label: %s" % label)

	# The datapad: Equip / Equipped, the equipped row marked [Y], the line under the rows.
	var art: RefCounted = Bf2Art.load_from("res://imported_assets/hud")
	var pad := DatapadScreen.new(art)
	root.add_child(pad)
	pad.spec = {"active_companion": 0, "second_companion": 0, "companion_slot": 2, "companions": list}
	pad.book = BOOK
	pad.levels = {"creature_handler": 10, "droid_operations": 12}
	pad.key_names = {"companion_summon": "Y"}
	pad.set_anchors_preset(Control.PRESET_TOP_LEFT)
	pad.position = Vector2.ZERO
	pad.size = Vector2(1920, 1080)
	pad.open_datapad(1)
	Bf2Art.text_trace = []
	pad.queue_redraw()
	await process_frame
	await process_frame
	var trace: Array = Bf2Art.text_trace
	Bf2Art.text_trace = null
	var buttons := trace.filter(func(e: Dictionary) -> bool: return e["kind"] == "button").map(
			func(e: Dictionary) -> String: return str(e["text"]))
	var texts := trace.filter(func(e: Dictionary) -> bool: return e["kind"] == "text").map(
			func(e: Dictionary) -> String: return str(e["text"]))
	_expect(buttons.count("Equip") == 2 and buttons.count("Equipped") == 1, "buttons: %s" % [buttons])
	_expect(not buttons.has("Slot") and not buttons.has("Slotted"), "still Slot: %s" % [buttons])
	_expect(texts.any(func(t: String) -> bool: return t.begins_with("[Y] B1")), "no [Y] on the equipped row: %s" % [texts])
	_expect(not texts.any(func(t: String) -> bool: return t.begins_with("[Y] Nibbles")), "[Y] on another row")
	_expect(texts.has(DatapadScreen.companions_hint("", 2, "Y")), "no line under the rows: %s" % [texts])
	# The line under the rows: on an Equip button, what it does; none equipped, what the key does then.
	_expect(DatapadScreen.companions_hint("slot:1", 2, "Y").begins_with("Equip: Y fields this one"), "hint on Equip")
	_expect(DatapadScreen.companions_hint("slot:2", 2, "Y").begins_with("Equipped: Y fields it"), "hint on Equipped")
	_expect(DatapadScreen.companions_hint("", 0, "Y").begins_with("None equipped: Y fields the first you can"), "hint, none")
	# A click on Equip sends the Companion Slot request with its id; on Equipped, 0 (unequip).
	var sent: Array = []
	pad.request.connect(func(action: int, _id: String, _t: int, _p: Vector3, amount: int, _i: int, _x: String) -> void:
		sent.append([action, amount]))
	pad._on_click("slot:1", Vector2.ZERO)
	pad._on_click("slot:2", Vector2.ZERO)
	_expect(sent == [[DatapadScreen.COMPANION_SLOT, 1], [DatapadScreen.COMPANION_SLOT, 0]], "requests: %s" % [sent])
	pad.queue_free()

	if not _failures.is_empty():
		for f: String in _failures:
			print("FAIL: ", f)
		quit(1)
		return
	print("companion_equip_test: OK")
	quit(0)
