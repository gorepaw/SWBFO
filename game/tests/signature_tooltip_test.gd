# Checks the item tooltip's lines for Battlefront II's award, hero and unit
# weapons (docs/WEAPONS.md, Signatures): each one's signature by name with what
# it does, none on standard issue, and a burst gun's fire rate with its bursts
# counted (an award rifle 3.3 a second in bursts of 3, not its 1.3 bursts a
# second). Needs the built GDExtension.
#   godot --headless --path game --script res://tests/signature_tooltip_test.gd
extends SceneTree

const ItemTooltip = preload("res://ui/item_tooltip.gd")

var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failed += 1


func _line(lines: Array, start: String) -> String:
	for line: Dictionary in lines:
		if str(line.get("text", "")).begins_with(start):
			return str(line["text"])
	return ""


func _initialize() -> void:
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	var db := OS.get_user_data_dir().path_join("signature_tooltip_test.sqlite")
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(db + suffix):
			DirAccess.remove_absolute(db + suffix)
	_check(store.open(db) == OK, "the store opens")
	_check(store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK, "the catalog loads")
	var defs := {}
	for def: Dictionary in store.get_catalog():
		defs[str(def.get("id", ""))] = def

	for case: Array in [["wp_bf2_imp_award_pistol", "Quick Draw"], ["wp_bf2_imp_award_rifle", "Focused Burst"],
			["wp_bf2_imp_award_sniper_rifle", "Piercing Beam"], ["wp_bf2_imp_award_shotgun", "Flechettes"],
			["wp_bf2_imp_award_rocket_launcher", "Steered Rocket"], ["wp_bf2_hero_jango_pistol", "Refuel"],
			["wp_bf2_hero_han_pistol", "Shoots First"], ["wp_bf2_hero_leia_pistol", "Rallying Shot"],
			["wp_bf2_hero_boba_rifle", "Bounty Collected"], ["wp_bf2_hero_chewbacca_launcher", "Bowl Over"],
			["wp_bf2_cis_droideka_repeater", "Planted"], ["wp_bf2_cis_bulldog", "Concussion Rockets"]]:
		var def: Dictionary = defs.get(case[0], {})
		var line := _line(ItemTooltip.build_lines(def, {"grade": 1, "mark": 0, "color_json": "{}"}, store), case[1] + ": ")
		_check(line.length() > str(case[1]).length() + 10, "%s: \"%s\"" % [case[0], line])
	_check(not (defs["wp_bf2_imp_pistol"] as Dictionary).has("signature"), "standard issue has none")

	for case: Array in [["wp_bf2_imp_award_rifle", "Fire Rate: 3.3 /s (bursts of 3)"],
			["wp_bf2_hero_han_pistol", "Fire Rate: 3.3 /s (bursts of 2)"], ["wp_bf2_imp_pistol", "Fire Rate: 5.0 /s"]]:
		var line := _line(ItemTooltip.build_lines(defs[case[0]], {"grade": 1, "mark": 0, "color_json": "{}"}, store),
				"Fire Rate")
		_check(line == case[1], "%s: \"%s\"" % [case[0], line])

	print("signature_tooltip_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
