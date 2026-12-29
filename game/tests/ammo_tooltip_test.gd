# Checks the item tooltip's ammo line (bug report 229: "Standard Ammo: 9999 /
# 999 rounds", a stale constant). A stack's maximum is the one the server
# clamps to (core::max_ammo_for, exported as the def's ammo_cap): 9,999
# standard rounds, 99 heavy, for every ammo item in the catalog, both on a
# stack ("Standard Ammo: 9999 / 9999 rounds") and on the bare item ("Max N").
# And where a counted stack's rounds go: in the world and in battles alike,
# and what happens run dry (backup power at 80%; report 343).
# Needs the built GDExtension.
#   godot --headless --path game --script res://tests/ammo_tooltip_test.gd
extends SceneTree

const ItemTooltip = preload("res://ui/item_tooltip.gd")

var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failed += 1


func _line_with(lines: Array, needle: String) -> String:
	for line: Dictionary in lines:
		var text := str(line.get("text", ""))
		if text.contains(needle):
			return text
	return ""


func _initialize() -> void:
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	var db := OS.get_user_data_dir().path_join("ammo_tooltip_test.sqlite")
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(db + suffix):
			DirAccess.remove_absolute(db + suffix)
	_check(store.open(db) == OK, "the store opens")
	_check(store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK, "the catalog loads")

	var seen := {"standard": 0, "heavy": 0}
	for def: Dictionary in store.get_catalog():
		if str(def.get("kind", "")) != "ammo":
			continue
		var id := str(def.get("id", ""))
		var ac := str(def.get("ammo_class", ""))
		if not seen.has(ac):
			continue
		seen[ac] += 1
		var cap := 9999 if ac == "standard" else 99
		_check(int(def.get("ammo_cap", 0)) == cap, "%s (%s) carries the server's cap %d (got %d)" % [id, ac, cap, int(def.get("ammo_cap", 0))])
		var stack := _line_with(ItemTooltip.build_lines(def, {"quantity": 5000}, store), " rounds")
		var want := "%s Ammo: 5000 / %d rounds" % [ac.capitalize(), cap]
		_check(stack == want, "%s's stack tooltip says \"%s\" (want \"%s\")" % [id, stack, want])
		var pack := _line_with(ItemTooltip.build_lines(def, {}, store), "(Max ")
		_check(pack.ends_with("(Max %d)" % cap), "%s's pack tooltip says \"%s\"" % [id, pack])
		# Where its rounds go (Eyvarr Kresh, 2026-12-27): a counted stack says
		# battles spend it too (and a queued battle's free rounds stay there);
		# plain heavy warheads, not counted, say nothing.
		var lines := ItemTooltip.build_lines(def, {"quantity": 5000}, store)
		var use := _line_with(lines, "fire from this stack")
		var counted := ac == "standard" or not bool(def.get("generic_ammo", false))
		_check((use.contains("in the world and in battles")) == counted,
				"%s (%s%s) says where it's spent: \"%s\"" % [id, ac, "" if counted else ", plain", use])
		# Run dry (report 343): backup power on standard ammo, never the retired
		# queued battle's free rounds; ammo droids' top-up on the plain cells only.
		_check(_line_with(lines, "for that battle only").is_empty() and _line_with(lines, "free rounds").is_empty(),
				"%s's tooltip no longer offers a queued battle's free rounds" % id)
		_check(_line_with(lines, "backup power, at 80% damage").is_empty() == (ac != "standard"),
				"%s's tooltip tells backup power only on standard ammo" % id)
		var plain := ac == "standard" and bool(def.get("generic_ammo", false))
		_check(_line_with(lines, "Ammo droids: +50 a visit, up to 200 held").is_empty() == (not plain),
				"%s's tooltip tells the ammo droids' top-up only on plain standard cells" % id)

	_check(seen["standard"] > 0, "the catalog has standard ammo (%d)" % seen["standard"])
	_check(seen["heavy"] > 0, "the catalog has heavy ammo (%d)" % seen["heavy"])

	# A def without a cap leaves the maximum out rather than guessing one.
	var bare := ItemTooltip.ammo_stack_text({"ammo_class": "standard"}, 7)
	_check(bare == "Standard Ammo: 7 rounds", "no ammo_cap: \"%s\"" % bare)
	_check(ItemTooltip.ammo_use_lines({"ammo_class": "heavy", "generic_ammo": true}).is_empty(),
			"plain heavy warheads say nothing of where they're spent")
	_check(ItemTooltip.ammo_use_lines({"ammo_class": "heavy"}).size() == 1, "an effect heavy ammo says it's spent")

	print("ammo_tooltip_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
