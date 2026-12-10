# Headless check for Stage 12's client side: the extension reads
# specialists.ini for the screens, and the ability bar, datapad, bazaar and
# field effects draw with real data without errors.
#
#   godot --headless --path game --script res://tests/stage12_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const AbilityBar = preload("res://ui/ability_bar.gd")
const DatapadScreen = preload("res://ui/datapad_screen.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")
const BazaarScreen = preload("res://ui/bazaar_screen.gd")
const FieldEffects = preload("res://rendering/field_effects.gd")
const SpecialistUI = preload("res://scenes/specialist_ui.gd")
const ActionLooks = preload("res://rendering/action_looks.gd")
const NpcSpecials = preload("res://rendering/npc_specials.gd")
const CARRIER = preload("res://rendering/swg_particle_carrier.gd")
# What the server reports besides abilities (net::FieldAction).
const OTHER_ACTIONS := ["survey_mineral", "survey_chemical", "survey_gas", "survey_water", "forage", "harvest",
		"salvage_body", "salvage", "salvage_wreck", "craft", "dye"]

var _frames := 0
var _screens: Array = []
var _field: RefCounted
var _world: Node3D


func _initialize() -> void:
	var client: Object = ClassDB.instantiate("SwbfoClient")
	assert(client.has_method("get_specialist") and client.has_method("get_field"))
	var book: Dictionary = client.get_specialist_book(ProjectSettings.globalize_path("res://professions/specialists.ini"))
	var abilities: Dictionary = book.get("abilities", {})
	assert(abilities.size() >= 30, "abilities: %d" % abilities.size())
	assert(str((abilities["doc_heal_dart"] as Dictionary)["profession"]) == "doctor")
	assert((book.get("companions", {}) as Dictionary).has("dewback"))
	assert((book.get("modules", []) as Array).size() >= 8 and (book.get("slices", []) as Array).size() >= 7)
	assert((client.get_specialist() as Dictionary).is_empty())  # not connected
	print("specialist book: OK")
	_check_bar_layout()
	# What others see done: every action looked up is one the server reports.
	var looks := ActionLooks.load_looks(ActionLooks.LOOKS_PATH)
	assert(looks.size() >= 40, "action looks: %d" % looks.size())
	# (An NPC special's tell, "npc:<id>": a special npc_specials.ini has.)
	var specials := NpcSpecials.special_ids()
	assert(specials.size() >= 90, "npc specials: %d" % specials.size())
	for id: String in looks:
		var known := specials.has(id.trim_prefix("npc:")) if id.begins_with("npc:") \
				else (abilities.has(id) or OTHER_ACTIONS.has(id))
		assert(known, "action_looks.ini: no action %s" % id)
	# The states' looks: each one npc_specials.gd draws (core/npc_special.h).
	var states := NpcSpecials.load_sections(ActionLooks.LOOKS_PATH, "[state]")
	assert(states.size() == NpcSpecials.STATE_BITS.size(), "action_looks.ini [state]s: %d" % states.size())
	for s: Dictionary in states:
		assert(NpcSpecials.STATE_BITS.has(str(s.get("id", ""))), "action_looks.ini: no state %s" % s.get("id", ""))
	assert(NpcSpecials.load_sections(NpcSpecials.SPECIALS_PATH, "[spit]").size() >= 13)
	assert(str((looks["doc_heal_dart"] as Dictionary)["animation"]) == "all_b_heal_other")
	print("action looks: OK")

	var art: RefCounted = Bf2Art.load_from("res://imported_assets/hud")
	var layer := CanvasLayer.new()
	root.add_child(layer)
	var spec := {
		"revision": 3,
		"abilities": [{"id": "doc_heal_dart", "cooldown": 2.5}, {"id": "ch_tame", "cooldown": 0.0}],
		"effects": [{"id": "inspiration", "name": "Inspired: Second Wind", "remaining": 1800.0, "duration": 3600.0, "flags": 8}],
		"inspiration_choice": "insp_second_wind",
		"companions": [{"id": 1, "template": "womp_rat", "name": "Biter", "origin": "tamed", "quality": 0.6,
				"health": 1.1, "damage": 1.0, "speed": 1.0, "modules": PackedStringArray(), "mount": false},
				{"id": 2, "template": "droid_battle", "name": "B1", "origin": "assembled", "quality": 0.7,
				"health": 1.1, "damage": 1.1, "speed": 1.0, "modules": PackedStringArray(["dmod_blaster"]), "mount": false}],
		"active_companion": 1, "companion_entity": 9, "companion_cooldown": 0.0, "companion_mode": 0, "companion_slot": 2,
		"samples": [{"id": 4, "template": "dewback", "quality": 0.7}],
		"bazaar": [{"id": 8, "seller": "Gubb", "shop": "Gubb's Shop", "def_id": "wp_rifle_e11", "grade": 1,
				"custom_name": "", "price": 900}],
		"my_listings": [], "prices": [{"def_id": "wp_rifle_e11", "count": 2, "low": 800, "high": 1000, "average": 900, "last": 1000}],
		"performing": true, "bounty_flag": false,
		"channel": "", "channel_remaining": 0.0,
	}
	var bar := AbilityBar.new(art)
	bar.slots = [{"key": "3", "name": "Healing Dart", "cooldown": 2.5, "total": 6.0}, {"key": "4", "name": "Tame", "cooldown": 0.0, "total": 10.0}]
	bar.effects = [{"name": "Inspired", "remaining": 12.0, "debuff": false}]
	bar.companion = {"name": "Biter", "health": 120.0, "max_health": 300.0, "mode": "Following"}
	bar.channel = {"name": "Tame... hold still", "progress": 0.4}
	bar.performing = true
	layer.add_child(bar)
	var items := [{"id": 11, "def_id": "wp_rifle_e11", "grade": 1, "custom_name": "", "color_json": "{\"slice\":\"slice_overclock\"}"},
			{"id": 12, "def_id": "bio_creature_egg", "grade": 1, "custom_name": "Dewback Egg", "color_json": "{}"}]
	var catalog := [{"id": "wp_rifle_e11", "name": "E-11", "kind": "weapon"}, {"id": "bio_creature_egg", "name": "Egg", "kind": "supply"}]
	for tab in DatapadScreen.TABS.size():
		var pad := DatapadScreen.new(art)
		pad.spec = spec
		pad.book = book
		pad.items = items
		pad.catalog = catalog
		pad.levels = {"creature_handler": 60, "droid_engineer": 80, "smuggler": 100, "bio_engineer": 90}
		layer.add_child(pad)
		pad.open_datapad(tab)
		_screens.append(pad)
	# Eggs and droids are made at stations, not in the datapad: the Gene Lab at
	# a Food & Chemical one, and no other; droids are a Weapon & Droid
	# station's schematics (docs/CRAFTING.md, Droids), no tab of their own.
	assert(not DatapadScreen.TABS.has("Droids"))
	var tab_ids := func(bench: Object) -> Array:
		return bench._tabs().map(func(t: Array) -> String: return str(t[0]))
	var crafting: Object = ClassDB.instantiate("SwbfoCharacterStore")
	assert(crafting.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK)
	assert(crafting.load_crafting(ProjectSettings.globalize_path("res://crafting/resources.ini"),
			ProjectSettings.globalize_path("res://crafting/schematics.ini")) == OK)
	for station: Array in [["food", "lab"], ["weapon", ""], ["clothing", ""], ["structure", ""], ["general", "lab"]]:
		var bench := WorkbenchScreen.new(art)
		bench.spec = spec
		bench.book = book
		bench.store = crafting
		bench.schematics = crafting.get_schematics()
		# A probe carried (an Extra Bay its own, a blaster fitted), a droid
		# module and a weapon module.
		bench.inventory = items + [{"id": 13, "def_id": "companion_droid", "grade": 1, "custom_name": "Probe",
				"color_json": JSON.stringify({"companion": "0|droid_probe|Probe|assembled|0.6|1|1|1|0|dmod_blaster|0|0|1|0"})},
				{"id": 14, "def_id": "dmod_scanner", "grade": 1, "custom_name": "", "color_json": ""},
				{"id": 15, "def_id": "mod_heat_sink", "grade": 1, "custom_name": "", "color_json": ""}]
		bench.catalog = crafting.get_catalog()
		bench.perks = {"droid_engineer": PackedStringArray(["de_perk_refit", "de_perk_extra_bay"])}
		layer.add_child(bench)
		bench.open_screen(str(station[0]), "Station")
		var shown: Array = tab_ids.call(bench)
		assert(shown.has("lab") == (station[0] in ["food", "general"]), "%s: %s" % [station[0], shown])
		assert(not shown.has("droids"), "%s: %s" % [station[0], shown])
		if str(station[1]) != "":
			bench._tab = str(station[1])
		# Picking samples A and B.
		if station[0] == "food":
			bench._on_click("sample:4", Vector2.ZERO)
			assert(bench._sample_a == 4)
		if station[0] == "weapon":
			_droid_bench(bench)
		_screens.append(bench)
	print("station gene lab and droids: OK")
	var bazaar := BazaarScreen.new(art)
	bazaar.spec = spec
	bazaar.items = items
	bazaar.catalog = catalog
	bazaar.credits = 1500
	bazaar.merchant_level = 60
	layer.add_child(bazaar)
	bazaar.visible = true
	_screens.append(bazaar)
	_screens.append(bar)

	_world = Node3D.new()
	root.add_child(_world)


# The ability bar's layout rules: keys fill themselves in the kit's order until
# the player chooses, and their choices hold across edits and loadouts.
func _check_bar_layout() -> void:
	var kit := ["bh_a", "bh_b", "bh_c", "bh_d", "bh_e", "ent_perform", "ch_tame", "ch_mend"]
	var ui: GDScript = SpecialistUI
	# By default: the first six.
	assert(ui.resolve_bar([], kit, []) == ["bh_a", "bh_b", "bh_c", "bh_d", "bh_e", "ent_perform"])
	# A short kit leaves the rest empty.
	assert(ui.resolve_bar([], ["bh_a", "bh_b"], []) == ["bh_a", "bh_b", "", "", "", ""])
	# Tame onto the first key: the bar keeps everything else where it was.
	var edited: Dictionary = ui.edit_bar([], [], kit, "ch_tame", 0)
	assert(ui.resolve_bar(edited["layout"], kit, edited["off"]) == ["ch_tame", "bh_b", "bh_c", "bh_d", "bh_e", "ent_perform"])
	# bh_a, bumped off the bar by it, takes no empty key while the bar is full of others.
	var bumped: Array = ui.resolve_bar(edited["layout"], kit, edited["off"])
	assert(not bumped.has("bh_a"))
	# Taking an ability off leaves its key to the next one, and it stays off.
	var off: Dictionary = ui.edit_bar([], [], kit, "bh_b", -1)
	var after: Array = ui.resolve_bar(off["layout"], kit, off["off"])
	assert(not after.has("bh_b") and after.has("ent_perform") and after.size() == 6, str(after))
	# Moving one to another key swaps nothing else: it leaves its old key empty.
	var moved: Dictionary = ui.edit_bar([], [], kit, "bh_a", 5)
	var moved_bar: Array = ui.resolve_bar(moved["layout"], kit, moved["off"])
	assert(moved_bar[5] == "bh_a" and moved_bar.count("bh_a") == 1, str(moved_bar))
	# A layout from another kit: keys whose ability isn't here fill themselves.
	var other: Array = ui.resolve_bar(["zz_gone", "ch_tame"], ["bh_a", "ch_tame"], [])
	assert(other == ["bh_a", "ch_tame", "", "", "", ""], str(other))
	# Resetting clears the choices.
	var reset: Dictionary = ui.edit_bar(edited["layout"], edited["off"], kit, "", -1)
	assert(reset["layout"].is_empty() and reset["off"].is_empty())
	print("ability bar layout: OK")


func _process(_delta: float) -> bool:
	_frames += 1
	for s: Control in _screens:
		s.queue_redraw()
	if _frames == 1:
		_field = FieldEffects.new(_world)
		_field.update({
			"marks": [{"entity": 2, "remaining": 5.0, "kind": 0}],
			"cloaked": PackedInt64Array([3]),
			"performers": {1: {"style": "music", "radius": 20.0}},
			"companions": {9: 1},
			"deployables": [{"id": 1, "kind": "spawn_beacon", "owner": 1, "friendly": true, "position": Vector3(1, 0, 1), "radius": 3.0, "remaining": 80.0},
					{"id": 2, "kind": "trap", "owner": 2, "friendly": false, "position": Vector3(3, 0, 1), "radius": 2.5, "remaining": 80.0},
					{"id": 4, "kind": "rest", "owner": 1, "friendly": true, "position": Vector3(-4, 0, 1), "radius": 6.0, "remaining": 270.0}],
			"hazards": [{"id": 3, "kind": "bio", "position": Vector3.ZERO, "radius": 5.0, "remaining": 9.0},
					{"id": 0, "kind": "strike", "position": Vector3(5, 0, 5), "radius": 7.0, "remaining": 2.0}],
			"flair": {1: 1},
		}, {1: Vector3.ZERO, 2: Vector3(10, 0, 0), 3: Vector3(0, 0, 10), 9: Vector3(1, 0, 0)}, 1, 0.016)
		assert(_world.get_child_count() >= 8, "field nodes: %d" % _world.get_child_count())
		# A rest spot: its reach in motes (no disc), and, exported, Galaxies'
		# camp chairs, crate and lantern with no name over them.
		var rest: Node3D = _field._deployables[4]
		assert(rest.find_children("*", "CPUParticles3D", true, false).size() == 1, "rest spot's reach")
		if FileAccess.file_exists("res://imported_assets/decor/fieldkit_camp_chair_s2.objects.json"):
			assert(rest.find_children("*", "Label3D", true, false).is_empty(), "rest spot named")
			assert(rest.find_children("*", "OmniLight3D", true, false).size() == 1, "rest spot's lantern")
			assert(rest.get_child_count() >= 6, "rest spot's props: %d" % rest.get_child_count())
		# A healing dart on 2: its clip, and its effect on 2 if it's exported.
		var actions := ActionLooks.new(_world)
		var before := _world.get_child_count()
		actions.update({1: {"action": "doc_heal_dart", "target": 2, "position": Vector3.ZERO, "serial": 1, "ongoing": false}},
				{1: Vector3.ZERO, 2: Vector3(10, 0, 0)}, Vector3.ZERO, null, 0.016)
		assert(actions.clip_for("doc_heal_dart") == &"all_b_heal_other")
		if FileAccess.file_exists(ActionLooks.DIR + "medic_heal.cef.json"):
			assert(_world.get_child_count() > before and actions.busy(), "no healing effect")
			var effect: Node3D = _world.get_child(_world.get_child_count() - 1)
			assert(effect.global_position.distance_to(Vector3(10, 1, 0)) < 0.01, "at %s" % effect.global_position)
		# An NPC's special: its tell (a .prt alone too), a spit flying then
		# gone, landing, and 2 stunned (Start, then Loop while it lasts).
		actions.update({5: {"action": "npc:knockdownattack", "target": 1, "position": Vector3.ZERO, "serial": 1}},
				{1: Vector3.ZERO, 5: Vector3(2, 0, 0)}, Vector3.ZERO, null, 0.016)
		var specials := NpcSpecials.new(_world, actions)
		var spit := {"id": 7, "spit": 0, "position": Vector3(2, 1, 0), "velocity": Vector3(-20, 0, 0)}
		specials.update_spits([spit], Vector3.ZERO, null, 0.016)
		assert(specials._flying.has(7))
		specials.update_spits([], Vector3.ZERO, null, 0.016)
		assert(not specials._flying.has(7))
		specials.spit_landed({"spit": 0, "position": Vector3.ZERO, "normal": Vector3.UP, "hit_character": true},
				Vector3.ZERO, null)
		var flair := {2: NpcSpecials.STATE_BITS["stunned"] | 1}
		assert(specials.any_state(flair) and not specials.any_state({2: 1}))
		specials.update_states(flair, {2: Vector3(10, 0, 0)}, Vector3.ZERO, null)
		assert(specials._on.has(Vector2i(2, NpcSpecials.STATE_BITS["stunned"])))
		specials.update_states({}, {}, Vector3.ZERO, null)
		assert(specials._on.is_empty())
		if FileAccess.file_exists(NpcSpecials.DIR + "pt_state_stunned.json"):
			assert(actions.busy(), "no stunned look")
		print("npc specials: OK")
		# A survey under way by 1: from their feet, carriers (not drawn
		# themselves) each starting a geyser, all stopped when it stops.
		if FileAccess.file_exists(ActionLooks.DIR + "pt_trailing_survey_mineral_sample_.json"):
			actions.update({1: {"action": "survey_mineral", "position": Vector3.ZERO, "serial": 2, "ongoing": true}},
					{1: Vector3(3, 0, 0)}, Vector3.ZERO, null, 0.016)
			var survey: Node3D = _world.get_child(_world.get_child_count() - 1)
			assert(survey.global_position.distance_to(Vector3(3, 0, 0)) < 0.01, "survey at %s" % survey.global_position)
			assert(survey.get_child_count() == 1 and survey.get_child(0) is CARRIER, "survey: %s" % survey.get_children())
			var carrier: Node3D = survey.get_child(0)
			carrier._process(1.0)
			assert(carrier.get_child_count() >= 1 and carrier.get_child(0).get_child(0) is CPUParticles3D, "no geyser")
			carrier.emitting = false
			carrier._process(0.016)
			assert(not (carrier.get_child(0).get_child(0) as CPUParticles3D).emitting, "geyser still going")
	if _frames < 4:
		return false
	_field.update({}, {}, 1, 0.016)
	_field.clear()
	print("stage12 screens and field effects: OK")
	print("stage12_test: all passed")
	return true


# A Weapon & Droid station's droid schematics: a probe's bays (two, and the
# Extra Bay) take droid modules only; Refit picks the carried probe, its bays
# holding its own modules, and sends the modules it's to have; a new one is
# crafted one at a time.
func _droid_bench(bench: Object) -> void:
	var groups: Array = bench._groups()
	assert(groups.has("Droids") and groups.has("Droid Modules"), "groups: %s" % [groups])
	bench._on_click("sch:sch_droid_probe", Vector2.ZERO)
	assert(bench._is_droid(bench._current_schematic()) and bench._slot_enhancements.size() == 3)
	var fits: Array = bench._enhancement_items().map(func(e: Dictionary) -> int: return int(e["inst"]["id"]))
	assert(fits == [14], "a droid's bays take droid modules: %s" % [fits])
	var crafted: Array = []
	bench.craft_requested.connect(func(sid: String, _r: PackedStringArray, eids: PackedInt64Array, _q: int, n: int, _m: int) -> void:
		crafted.append([sid, Array(eids), n]))
	var refits: Array = []
	bench.specialist_requested.connect(func(action: int, _id: String, _a: int, iid: int, text: String) -> void:
		refits.append([action, iid, text]))
	bench._on_click("eslot:0", Vector2.ZERO)
	assert(bench._slot_enhancements[0] == 14)
	bench._on_click("craft:5", Vector2.ZERO)
	assert(crafted == [["sch_droid_probe", [14], 1]], "crafted: %s" % [crafted])
	# Refit the probe carried: its blaster in its first bay, its own Extra Bay.
	bench._on_click("refitpick", Vector2.ZERO)
	assert(bench._refit == 13 and bench._refit_extra and bench._slot_enhancements.size() == 3)
	assert(bench._slot_enhancements[0] == "dmod_blaster" and bench._slot_enhancements[1] is int)
	# The next bay offers the scanner (the blaster's in a bay already).
	bench._on_click("eslot:1", Vector2.ZERO)
	assert(bench._slot_enhancements[1] is int and bench._slot_enhancements[1] == 14, "%s" % [bench._slot_enhancements])
	bench._on_click("craft:1", Vector2.ZERO)
	assert(refits == [[WorkbenchScreen.REFIT, 13, "dmod_blaster,dmod_scanner"]], "refits: %s" % [refits])
	# Back to a new droid: empty bays.
	bench._on_click("refitpick", Vector2.ZERO)
	assert(bench._refit == 0 and bench._slot_enhancements == [0, 0, 0])
	# A weapon's slots take weapon modules, not droid ones.
	bench._on_click("sch:sch_wp_rifle_dlt20a", Vector2.ZERO)
	fits = bench._enhancement_items().map(func(e: Dictionary) -> int: return int(e["inst"]["id"]))
	assert(fits == [15], "a rifle takes weapon modules: %s" % [fits])
	bench._on_click("sch:sch_droid_droideka", Vector2.ZERO)
	print("droid schematics: OK")
