# Checks that the inventory's Destroy Item button is withheld for an item marked
# NoDestroy (bug report 188): the Rescue Beacon. InventoryScreen.can_destroy_def
# decides it, for the button's drawing and for its click. Needs the built
# GDExtension for the catalog check (the swbfo_store exports "no_destroy").
# And an item whose id the catalog no longer has (report 349: "bp armor
# chitin", shown as a Weapon) is a "Retired item (<id>)" under Misc, with its
# Destroy button (ItemTooltip.def_or_retired).
extends SceneTree

const InventoryScreen = preload("res://ui/inventory_screen.gd")
const ItemTooltip = preload("res://ui/item_tooltip.gd")


func _fail(msg: String) -> void:
	push_error("destroy_button_test: " + msg)
	quit(1)


func _initialize() -> void:
	# By the flag, and by the beacon's id as the fallback.
	if InventoryScreen.can_destroy_def({"id": "x", "no_destroy": true}):
		return _fail("a NoDestroy item should have no Destroy button")
	if InventoryScreen.can_destroy_def({"id": "rescue_beacon"}):
		return _fail("the Rescue Beacon should have no Destroy button")
	if not InventoryScreen.can_destroy_def({"id": "doc_antidote", "no_destroy": false}):
		return _fail("an ordinary item should have a Destroy button")
	if not InventoryScreen.can_destroy_def({}):
		return _fail("an item with no definition keeps its button")

	# A retired id: its stand-in, under Misc, destroyable, its tooltip no Weapon's.
	var defs := {"doc_antidote": {"id": "doc_antidote", "name": "Antidote", "kind": "supply"}}
	if ItemTooltip.def_or_retired(defs, "doc_antidote") != defs["doc_antidote"]:
		return _fail("a known id should give its own definition")
	if not ItemTooltip.def_or_retired({}, "bp_armor_chitin").is_empty() \
			or not ItemTooltip.def_or_retired(defs, "").is_empty():
		return _fail("no catalog yet, or no id, should give no definition")
	var gone := ItemTooltip.def_or_retired(defs, "bp_armor_chitin")
	if ItemTooltip.item_name(gone, {"def_id": "bp_armor_chitin"}) != "Retired item (bp_armor_chitin)":
		return _fail("a retired id's name: " + ItemTooltip.item_name(gone, {}))
	if InventoryScreen.tab_of(gone) != "":
		return _fail("a retired item should be listed under Misc, not " + InventoryScreen.tab_of(gone))
	if not InventoryScreen.can_destroy_def(gone):
		return _fail("a retired item should have a Destroy button")
	var tip: Array = ItemTooltip.build_lines(gone, {"def_id": "bp_armor_chitin"}, null)
	if tip.is_empty() or not str(tip[0]["text"]).begins_with("Misc") or "Weapon" in str(tip):
		return _fail("a retired item's tooltip: " + str(tip))

	# The catalog: the beacon's definition carries the flag, others don't.
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	var db := OS.get_user_data_dir().path_join("destroy_button_test.sqlite")
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(db + suffix):
			DirAccess.remove_absolute(db + suffix)
	if store.open(db) != OK:
		return _fail("could not open the store")
	if store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) != OK:
		return _fail("could not load the catalog: " + str(store.get_last_error()))
	var catalog: Variant = store.get_catalog()
	var beacon: Dictionary = {}
	var antidote: Dictionary = {}
	for def: Dictionary in catalog:
		if str(def.get("id", "")) == "rescue_beacon":
			beacon = def
		elif str(def.get("id", "")) == "doc_antidote":
			antidote = def
	if beacon.is_empty() or not bool(beacon.get("no_destroy", false)):
		return _fail("the Rescue Beacon's definition lacks no_destroy")
	if InventoryScreen.can_destroy_def(beacon):
		return _fail("the Rescue Beacon's definition still offers Destroy")
	if antidote.is_empty() or bool(antidote.get("no_destroy", false)):
		return _fail("an ordinary item's definition is marked no_destroy")
	print("destroy_button_test: all passed")
	quit(0)
