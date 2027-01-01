# Checks the item tooltip's heat line (bug report 213): a gun on heat shows
# its shots from cold before it overheats and how long an overheat takes to
# clear, and a gun with a clip its clip and reload ("Clip: N  (Reload S s)") ("Overheats after: N shots  (Recovers S s)"), from the store's
# resolve_item_stats (core::heat_shots_from_cold, core::heat_recovery_time),
# not its heat per shot. The Geonosian Drill (a shotgun) has Battlefront II's
# 40 pellets, 5 shots, and 7 shots Exceptional with a Heat Sink; the E-11 50; Mk never moves it. A Power Cell's clip (x1.3) and slower
# reload (x1.15) move both kinds of gun alike. A ship part's
# heat shows as its guns' shots before overheating, the same in its tooltip and
# the inventory's ship view (the Heavy Laser Cannon's heat 1.15: -13%). Needs
# the built GDExtension.
#   godot --headless --path game --script res://tests/heat_tooltip_test.gd
extends SceneTree

const ItemTooltip = preload("res://ui/item_tooltip.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")

var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failed += 1


func _heat_line(lines: Array) -> String:
	for line: Dictionary in lines:
		var text := str(line.get("text", ""))
		if text.begins_with("Overheats after") or text.begins_with("Heat / shot") or text.begins_with("Clip: "):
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
	for case: Array in [["wp_bf2_imp_pistol", 1, 1, "{}", 9], ["wp_bf2_imp_pistol", 1, 10, "{}", 9],
			["wp_bf2_imp_pistol", 1, 1, "{\"mods\":\"mod_heat_sink\"}", 11]]:
		var id: String = case[0]
		var stats: Dictionary = store.resolve_item_stats(id, case[1], case[2], case[3])
		var recovery := float(stats.get("heat_recovery", 0.0))
		_check(int(stats.get("heat_shots", -1)) == int(case[4]),
				"%s grade %d Mk %d %s: %d shots from cold (got %d)" % [id, case[1], case[2], case[3], case[4],
				int(stats.get("heat_shots", -1))])
		_check(recovery > 0, "%s recovers from an overheat (%.2f s)" % [id, recovery])
		if not defs.has(id):
			_check(false, id + " is in the catalog")
			continue
		var line := _heat_line(ItemTooltip.build_lines(defs[id], {"grade": case[1], "mark": case[2],
				"color_json": case[3]}, store))
		_check(line == "Overheats after: %d shots  (Recovers %.1f s)" % [case[4], recovery],
				"%s's tooltip says \"%s\"" % [id, line])

	# A gun with a clip: its rounds and its reload, and no heat.
	for case: Array in [["wp_rifle_geo_drill", 1, 1, "{}", 40, 1.0], ["wp_rifle_geo_drill", 1, 10, "{}", 40, 1.0],
			["wp_rifle_geo_drill", 3, 1, "{}", 40, 1.0], ["wp_rifle_geo_drill", 3, 1, "{\"mods\":\"mod_heat_sink\"}", 56, 1.0],
			["wp_rifle_e11", 1, 1, "{}", 50, 1.0], ["wp_rifle_e11", 1, 1, "{\"mods\":\"mod_heat_sink\"}", 63, 1.0],
			["wp_rifle_e11", 1, 1, "{\"mods\":\"mod_power_cell\"}", 65, 1.15]]:
		var id: String = case[0]
		var stats: Dictionary = store.resolve_item_stats(id, case[1], case[2], case[3])
		var base := float(store.resolve_item_stats(id, 1, 1, "{}").get("reload_time", 0.0))
		var reload := float(stats.get("reload_time", 0.0))
		_check(int(stats.get("rounds_per_clip", -1)) == int(case[4]) and int(stats.get("heat_shots", -1)) == 0,
				"%s grade %d Mk %d %s: a clip of %d (got %d)" % [id, case[1], case[2], case[3], case[4],
				int(stats.get("rounds_per_clip", -1))])
		_check(base > 0 and absf(reload / base - float(case[5])) < 0.01, "%s reloads in %.2f s" % [id, reload])
		var line := _heat_line(ItemTooltip.build_lines(defs[id], {"grade": case[1], "mark": case[2],
				"color_json": case[3]}, store))
		_check(line == "Clip: %d  (Reload %.1f s)" % [case[4], reload], "%s's tooltip says \"%s\"" % [id, line])

	# Battlefront II's own heat pistol: a Power Cell's clip gives it 30% more
	# shots from cold too (9 to 12), and its slower reload 15% longer to clear.
	var pistol: Dictionary = store.resolve_item_stats("wp_bf2_imp_pistol", 1, 1, "{}")
	var pistol_cell: Dictionary = store.resolve_item_stats("wp_bf2_imp_pistol", 1, 1, "{\"mods\":\"mod_power_cell\"}")
	_check(int(pistol_cell.get("heat_shots", -1)) == 12,
			"wp_bf2_imp_pistol with a Power Cell: 12 shots from cold (got %d)" % int(pistol_cell.get("heat_shots", -1)))
	var pistol_slower := float(pistol_cell.get("heat_recovery", 0.0)) / maxf(0.001, float(pistol.get("heat_recovery", 0.0)))
	_check(absf(pistol_slower - 1.15) < 0.01,
			"wp_bf2_imp_pistol with a Power Cell recovers x%.3f as long (x1.15)" % pistol_slower)

	# A ship part's heat: its tooltip and the inventory's ship view give the
	# same shots before overheating (ships.cpp, tune_ship_gun: stock / heat).
	for case: Array in [["ship_weapon_cannon_heavy", "-13%"], ["ship_weapon_cannon_rapid", "-17%"],
			["ship_weapon_cannon", "stock"]]:
		var part: Dictionary = store.ship_part_stats(case[0], 1, 1, "{}")
		var shots := ""
		for line: Dictionary in ItemTooltip.ship_part_lines(part):
			if str(line.get("text", "")).begins_with("Shots Before Overheating: "):
				shots = str(line["text"]).trim_prefix("Shots Before Overheating: ")
		var view := InventoryScreen.ship_heat_text({"cannons": true, "heat": part.get("heat", 1.0)})
		_check((shots if shots != "" else "stock") == case[1] and view == "shots before overheating: guns " + case[1],
				"%s: tooltip \"%s\", ship view \"%s\" (%s)" % [case[0], shots, view, case[1]])

	print("heat_tooltip_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
