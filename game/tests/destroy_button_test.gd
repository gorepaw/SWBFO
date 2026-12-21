# Checks that the inventory's Destroy Item button is withheld for an item marked
# NoDestroy (bug report 188): the Rescue Beacon. InventoryScreen.can_destroy_def
# decides it, for the button's drawing and for its click. Needs the built
# GDExtension for the catalog check (the swbfo_store exports "no_destroy").
extends SceneTree

const InventoryScreen = preload("res://ui/inventory_screen.gd")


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
