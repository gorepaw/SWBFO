# Checks the item tooltip's heat line (bug report 213): a gun on heat shows
# its shots from cold before it overheats ("Overheats after: N shots"), from
# the store's resolve_item_stats (core::heat_shots_from_cold), not its heat
# per shot: the Geonosian Drill (a shotgun) 5 as Battlefront II's clip, 6
# Exceptional (grade cools it), 7 with a Heat Sink; the E-11 50; Mk never
# moves it. Needs the built GDExtension.
#   godot --headless --path game --script res://tests/heat_tooltip_test.gd
extends SceneTree

const ItemTooltip = preload("res://ui/item_tooltip.gd")

var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failed += 1


func _heat_line(lines: Array) -> String:
	for line: Dictionary in lines:
		var text := str(line.get("text", ""))
		if text.begins_with("Overheats after") or text.begins_with("Heat / shot"):
			return text
	return ""


func _initialize() -> void:
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	var db := OS.get_user_data_dir().path_join("heat_tooltip_test.sqlite")
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(db + suffix):
			DirAccess.remove_absolute(db + suffix)
	_check(store.open(db) == OK, "the store opens")
	_check(store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK, "the catalog loads")
	var defs := {}
	for def: Dictionary in store.get_catalog():
		defs[str(def.get("id", ""))] = def

	# grade: 1 Standard, 3 Exceptional.
	for case: Array in [["wp_rifle_geo_drill", 1, 1, "{}", 5], ["wp_rifle_geo_drill", 1, 10, "{}", 5],
			["wp_rifle_geo_drill", 3, 1, "{}", 6], ["wp_rifle_geo_drill", 3, 1, "{\"mods\":\"mod_heat_sink\"}", 7],
			["wp_rifle_geo_drill", 3, 1, "{\"mods\":\"mod_heat_sink,mod_heat_sink\"}", 8],
			["wp_rifle_e11", 1, 1, "{}", 50], ["wp_bf2_imp_pistol", 1, 1, "{}", 9]]:
		var id: String = case[0]
		var stats: Dictionary = store.resolve_item_stats(id, case[1], case[2], case[3])
		_check(int(stats.get("heat_shots", -1)) == int(case[4]),
				"%s grade %d Mk %d %s: %d shots from cold (got %d)" % [id, case[1], case[2], case[3], case[4],
				int(stats.get("heat_shots", -1))])
		if not defs.has(id):
			_check(false, id + " is in the catalog")
			continue
		var line := _heat_line(ItemTooltip.build_lines(defs[id], {"grade": case[1], "mark": case[2],
				"color_json": case[3]}, store))
		_check(line == "Overheats after: %d shots" % case[4], "%s's tooltip says \"%s\"" % [id, line])

	print("heat_tooltip_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
