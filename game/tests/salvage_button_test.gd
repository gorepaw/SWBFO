# Checks when the inventory's Salvage button shows (bug report 191):
# InventoryScreen.can_salvage, for the button's drawing and for its click. It
# shows only at a crafting station (or with a Field Workshop belt), for an item
# core says has something in it to salvage, and not for one in a loadout.
# Needs the built GDExtension for the catalog check (swbfo_store exports
# "salvageable").
extends SceneTree

const InventoryScreen = preload("res://ui/inventory_screen.gd")


func _fail(msg: String) -> void:
	push_error("salvage_button_test: " + msg)
	quit(1)


func _initialize() -> void:
	var gun := {"id": "wp_pistol_d18", "salvageable": true}
	if not InventoryScreen.can_salvage(gun, true, false):
		return _fail("a salvageable item at a station should show Salvage")
	if InventoryScreen.can_salvage(gun, false, false):
		return _fail("away from a station there should be no Salvage")
	if InventoryScreen.can_salvage(gun, true, true):
		return _fail("an item in a loadout should have no Salvage (the server wants it unequipped)")
	if InventoryScreen.can_salvage({"id": "doc_antidote", "salvageable": false}, true, false):
		return _fail("an item with nothing to salvage should have no Salvage")
	if InventoryScreen.can_salvage({"id": "rescue_beacon", "salvageable": true}, true, false):
		return _fail("the Rescue Beacon is never salvaged")
	if InventoryScreen.can_salvage({}, true, false):
		return _fail("no definition, no Salvage")

	# The catalog: a pistol is salvageable, the beacon and a medicine are not.
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	var db := OS.get_user_data_dir().path_join("salvage_button_test.sqlite")
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(db + suffix):
			DirAccess.remove_absolute(db + suffix)
	if store.open(db) != OK:
		return _fail("could not open the store")
	if store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) != OK:
		return _fail("could not load the catalog: " + str(store.get_last_error()))
	var by_id := {}
	for def: Dictionary in store.get_catalog():
		by_id[str(def.get("id", ""))] = def
	for want: Array in [["rescue_beacon", false], ["doc_antidote", false], ["wp_pistol_d18", true]]:
		if not by_id.has(want[0]):
			continue  # (an id this catalog doesn't carry)
		var got := InventoryScreen.can_salvage(by_id[want[0]], true, false)
		if got != want[1]:
			return _fail("%s: Salvage at a station is %s, expected %s" % [want[0], str(got), str(want[1])])
	print("salvage_button_test: all passed")
	quit(0)
