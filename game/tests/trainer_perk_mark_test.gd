# A trainer's hologram wears the perk chevron (HubUI._perk_waiting) only
# while they've a perk you could learn now: a pair at a level you've
# reached, neither of the two known, the pool not full.
#   godot --headless --path game --script res://tests/trainer_perk_mark_test.gd
extends SceneTree

const ClientLists = preload("res://scenes/client_lists.gd")


class FakeClient:
	extends RefCounted
	var professions: Array = []

	func get_professions() -> Array:
		return professions


func _initialize() -> void:
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	assert(store.load_professions(ProjectSettings.globalize_path("res://professions/professions.ini")) == OK)
	var ui := HubUI.new()
	ui.set_professions(store.get_professions(), store)
	ui._store = store
	var client := FakeClient.new()
	var asks := func(detail: String, professions: Array) -> bool:
		client.professions = professions
		ClientLists.next_step()
		return ui._perk_waiting(client, detail, {})

	# Rifles' first pair is at level 5: none for a newcomer, one at level 5, none once it's taken.
	assert(not asks.call("rifles", []), "a level-1 rifleman has nothing to learn")
	var level5 := 0
	while int(store.profession_level(level5)["level"]) < 5:
		level5 += 100
	assert(asks.call("rifles", [{"id": "rifles", "xp": level5, "perks": []}]), "level 5: its first pair waits")
	assert(not asks.call("rifles", [{"id": "rifles", "xp": level5, "perks": ["rifles_long_barrel"]}]),
			"one of the pair known: nothing left at level 5")
	# A licence (level 1) waits for anyone.
	assert(asks.call("surveying", []), "Surveying's licence is level 1")
	# A full pool: nothing, whatever's open.
	var full: Array = [{"id": "surveying", "xp": 0, "perks": []}]
	var known: Array = []
	for def: Dictionary in store.get_professions():
		if str(def["pool"]) == "combat" and known.size() < int(store.get_perk_cap()):
			known.append(str(def["perks"][0]["id"]))
	full.append({"id": "doctor", "xp": 0, "perks": known})
	assert(not asks.call("pistols", full + [{"id": "pistols", "xp": level5, "perks": []}]), "the combat pool is full")
	assert(asks.call("surveying", full), "the non-combat pool isn't")
	# Both pools full: even the level-1 licences' trainers have nothing.
	var crafts: Array = []
	for def: Dictionary in store.get_professions():
		if str(def["pool"]) == "noncombat" and crafts.size() < int(store.get_perk_cap()):
			crafts.append(str(def["perks"][0]["id"]))
	var all_full: Array = full + [{"id": "chef", "xp": 0, "perks": crafts}]
	for licence: String in ["surveying", "foraging", "salvaging", "doctor", "entertainer", "bounty_hunter"]:
		assert(not asks.call(licence, all_full), "%s: every slot is taken" % licence)
	# A trainer of two (Chief Brask): either one's perk counts.
	assert(asks.call("heavy_weapons,tactician", [{"id": "tactician", "xp": level5, "perks": []}]))
	ui.free()
	print("trainer_perk_mark_test: all passed")
	quit(0)
