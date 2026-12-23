# The datapad's and the bazaar's profession levels come from professions.ini's
# [curve] through the character store, not a copy of the curve in
# specialist_ui.gd (the copy went stale at Base 100, PerLevel 15, and showed a
# level-25 profession as about 77). Every level read here matches the store's
# own profession_level for the same experience.
#   godot --path game --script res://tests/specialist_levels_test.gd
extends SceneTree

const SpecialistUIScript = preload("res://scenes/specialist_ui.gd")


class StubClient:
	extends RefCounted
	var list: Array = []
	func get_professions() -> Array:
		return list


var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


func _initialize() -> void:
	var ui = SpecialistUIScript.new()
	_check(ui._level_for(1_000_000) == 1, "with no store, every profession reads level 1")
	if not ClassDB.class_exists("SwbfoCharacterStore"):
		printerr("FAIL: no SwbfoCharacterStore (build the swbfo_godot extension)")
		quit(1)
		return
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	if store.load_professions(ProjectSettings.globalize_path("res://professions/professions.ini")) != OK:
		printerr("FAIL: professions.ini didn't load")
		quit(1)
		return
	ui.professions_store = store
	# The experience a level starts at, from the store, and one point short of it.
	for level: int in [2, 10, 25, 50, 99, 100]:
		var start := 0
		var xp := 0
		while xp < 100_000_000:
			if int(store.profession_level(xp)["level"]) >= level:
				start = xp
				break
			xp += 1 if xp < 1000 else maxi(1, xp / 2000)
		# (find the exact start by stepping back)
		while start > 0 and int(store.profession_level(start - 1)["level"]) >= level:
			start -= 1
		_check(ui._level_for(start) == level, "level %d at %d experience" % [level, start])
		_check(ui._level_for(start - 1) == level - 1, "level %d one point short of it" % (level - 1))
	# The old copy's own mistake: on today's curve, level 25 isn't about 77.
	var client := StubClient.new()
	var at_25 := 0
	while int(store.profession_level(at_25)["level"]) < 25:
		at_25 += 100
	client.list = [{"id": "merchant", "xp": at_25}, {"id": "doctor", "xp": 0}]
	var levels: Dictionary = ui._levels(client)
	_check(int(levels.get("merchant", 0)) == int(store.profession_level(at_25)["level"]),
			"the bazaar's Merchant level is the store's (%d)" % int(levels.get("merchant", 0)))
	_check(int(levels.get("doctor", 0)) == 1, "no experience reads level 1")
	ui.free()
	print("all passed" if _failed == 0 else "%d failed" % _failed)
	quit(1 if _failed > 0 else 0)
