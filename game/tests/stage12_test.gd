# Headless check for Stage 12's client side: the extension reads
# specialists.ini for the screens, and the ability bar, datapad, bazaar and
# field effects draw with real data without errors.
#
#   godot --headless --path game --script res://tests/stage12_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const AbilityBar = preload("res://ui/ability_bar.gd")
const AbilityIcons = preload("res://ui/ability_icons.gd")
const ClientLists = preload("res://scenes/client_lists.gd")
const DatapadScreen = preload("res://ui/datapad_screen.gd")
const ItemTooltip = preload("res://ui/item_tooltip.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")
const BazaarScreen = preload("res://ui/bazaar_screen.gd")
const FieldEffects = preload("res://rendering/field_effects.gd")
const SpecialistUI = preload("res://scenes/specialist_ui.gd")
const ActionLooks = preload("res://rendering/action_looks.gd")
const NpcSpecials = preload("res://rendering/npc_specials.gd")
const CARRIER = preload("res://rendering/swg_particle_carrier.gd")
# What the server reports besides abilities (net::FieldAction).
const OTHER_ACTIONS := ["survey_mineral", "survey_chemical", "survey_gas", "survey_water", "forage", "harvest_body",
		"salvage_body", "salvage", "salvage_wreck", "craft", "dye"]

var _frames := 0
var _screens: Array = []
var _field: RefCounted
var _world: Node3D
var _abilities := {}


# The Sabacc emblems with a show when their card is played (Flourish = yes).
static func _emblem_shows() -> Array:
	var out := []
	var text := FileAccess.get_file_as_string("res://items/sabacc_emblems.ini")
	var id := ""
	for raw: String in text.split("\n"):
		var line := raw.strip_edges()
		if line == "[item]":
			id = ""
		elif line.begins_with("Id ="):
			id = line.trim_prefix("Id =").strip_edges()
		elif line.replace(" ", "") == "Flourish=yes" and not id.is_empty():
			out.append(id)
	return out


func _initialize() -> void:
	var client: Object = ClassDB.instantiate("SwbfoClient")
	assert(client.has_method("get_specialist") and client.has_method("get_field"))
	var book: Dictionary = client.get_specialist_book(ProjectSettings.globalize_path("res://professions/specialists.ini"))
	var abilities: Dictionary = book.get("abilities", {})
	assert(abilities.size() >= 30, "abilities: %d" % abilities.size())
	assert(str((abilities["doc_heal_dart"] as Dictionary)["profession"]) == "doctor")
	assert((book.get("companions", {}) as Dictionary).has("dewback"))
	# (Droids' primary functions, and companion augments: docs/COMPANIONS.md, 4.)
	assert((book.get("modules", []) as Array).size() >= 4 and (book.get("augments", []) as Array).size() >= 16)
	# Companion perks (docs/COMPANIONS.md, 3): three at each Mk, I to X.
	assert((book.get("companion_perks", []) as Array).size() == 30)
	assert((book.get("slices", []) as Array).size() >= 7)
	assert((client.get_specialist() as Dictionary).is_empty())  # not connected
	print("specialist book: OK")
	_check_bar_layout()
	_abilities = abilities  # (aiming is checked on the first frame: a camera in the tree)
	# What others see done: every action looked up is one the server reports.
	var looks := ActionLooks.load_looks(ActionLooks.LOOKS_PATH)
	assert(looks.size() >= 40, "action looks: %d" % looks.size())
	# (An NPC special's tell, "npc:<id>": a special npc_specials.ini has.)
	var specials := NpcSpecials.special_ids()
	assert(specials.size() >= 90, "npc specials: %d" % specials.size())
	# (A Sabacc emblem's show, "emblem_<id>": an emblem with Flourish = yes.)
	var shows := _emblem_shows()
	assert(shows.size() >= 13, "emblem shows: %d" % shows.size())
	for id: String in looks:
		var known := specials.has(id.trim_prefix("npc:")) if id.begins_with("npc:") \
				else shows.has(id) if id.begins_with("emblem_") \
				else (abilities.has(id) or OTHER_ACTIONS.has(id))
		assert(known, "action_looks.ini: no action %s" % id)
	for id: String in shows:
		assert(looks.has(id), "action_looks.ini: no look for %s" % id)
	# The states' looks: each one npc_specials.gd draws (core/npc_special.h).
	var states := NpcSpecials.load_sections(ActionLooks.LOOKS_PATH, "[state]")
	assert(states.size() == NpcSpecials.STATE_BITS.size(), "action_looks.ini [state]s: %d" % states.size())
	for s: Dictionary in states:
		assert(NpcSpecials.STATE_BITS.has(str(s.get("id", ""))), "action_looks.ini: no state %s" % s.get("id", ""))
	assert(NpcSpecials.load_sections(NpcSpecials.SPECIALS_PATH, "[spit]").size() >= 13)
	assert(str((looks["doc_field_dressing"] as Dictionary)["animation"]) == "all_b_heal_other")
	# The Healing Dart's fired: a pistol drawn (no body clip), but used on
	# oneself, the self-heal clip and no shot.
	var scratch := Node3D.new()
	var dart_looks := ActionLooks.new(scratch)
	assert(dart_looks.shot_for("doc_heal_dart") == "weapons/wp_tactical_flare/wp_tactical_flare.gltf")
	assert(dart_looks.clip_for("doc_heal_dart") == &"")
	assert(dart_looks.shot_for("doc_heal_dart", true) == "")
	assert(dart_looks.clip_for("doc_heal_dart", true) == &"all_b_heal_self")
	assert(ActionLooks.on_self(5, {"target": 0}) and ActionLooks.on_self(5, {"target": 5}) and not ActionLooks.on_self(5, {"target": 6}))
	scratch.free()
	print("action looks: OK")

	var art: RefCounted = Bf2Art.load_from("res://imported_assets/hud")
	var layer := CanvasLayer.new()
	root.add_child(layer)
	var spec := {
		"revision": 3,
		"abilities": [{"id": "doc_heal_dart", "cooldown": 2.5}, {"id": "ch_frenzy", "cooldown": 0.0}],
		"effects": [{"id": "inspiration", "name": "Inspired: Second Wind", "remaining": 1800.0, "duration": 3600.0, "flags": 8}],
		"inspiration_choice": "insp_second_wind",
		"companions": [{"id": 1, "template": "womp_rat", "name": "Biter", "origin": "hatched", "mark": 3, "grade": 2,
				"grade_name": "Fine", "lean": "Sturdy", "max_health": 290.0, "hit_damage": 21.0, "health": 1.1, "damage": 1.0, "speed": 1.0, "modules": PackedStringArray(), "mount": false},
				{"id": 2, "template": "droid_battle", "name": "B1", "origin": "assembled", "mark": 0, "grade": 1,
				"grade_name": "Standard", "lean": "Balanced", "max_health": 570.0, "hit_damage": 33.0, "health": 1.1, "damage": 1.1, "speed": 1.0, "modules": PackedStringArray(["dmod_blaster"]), "mount": false}],
		"active_companion": 1, "companion_entity": 9, "companion_cooldown": 0.0, "companion_mode": 0, "companion_slot": 2,
		"samples": [{"id": 4, "template": "dewback", "quality": 0.7}],
		"bazaar": [{"id": 8, "seller": "Gubb", "shop": "Gubb's Shop", "def_id": "wp_rifle_e11", "grade": 1,
				"custom_name": "", "price": 900}],
		"my_listings": [], "prices": [{"def_id": "wp_rifle_e11", "count": 2, "low": 800, "high": 1000, "average": 900, "last": 1000}],
		"performing": true, "bounty_flag": false,
		"channel": "", "channel_remaining": 0.0,
	}
	# The icons: Galaxies' painted ones where the atlases were extracted
	# (game/ui/swg_ui_files.txt), else drawn; never none.
	var swg_icons := FileAccess.file_exists(AbilityIcons.ATLAS_DIR + "ui_new_icons_temp2.dds")
	for id: String in AbilityIcons.GALAXIES:
		assert(abilities.has(id), "ability_icons.gd GALAXIES: no ability %s" % id)
		var icon: Texture2D = AbilityIcons.texture(id)
		assert(icon != null, id)
		assert(AbilityIcons.painted(id) == swg_icons, id)
		if swg_icons:
			var cut: Array = AbilityIcons.GALAXIES[id]
			assert(icon.get_width() == int(cut[3]) - int(cut[1]) and icon.get_width() >= 40, "%s: %d wide" % [id, icon.get_width()])
	for id: String in abilities:
		assert(AbilityIcons.texture(id) != null, "no icon for %s" % id)
	print("ability icons: OK (%s)" % ("Galaxies'" if swg_icons else "drawn: no atlases"))
	var bar := AbilityBar.new(art)
	bar.slots = [{"key": "1", "id": "doc_heal_dart", "name": "Healing Dart", "cooldown": 2.5, "total": 6.0,
			"aim": {"label": "Vessa Tarn", "tone": "ally"}},
			{"key": "2", "id": "doc_field_dressing", "name": "Field Dressing", "cooldown": 0.0, "total": 12.0,
			"aim": {"label": "Too far", "tone": "far"}},
			{"key": "3", "id": "doc_cleanse", "name": "Bio Cleanse", "cooldown": 0.0, "total": 15.0,
			"aim": {"label": "You", "tone": "self"}},
			{"key": "4", "name": "Frenzy", "cooldown": 0.0, "total": 45.0}]
	bar.ally_mark = {"at": Vector2(400, 300), "name": "Vessa Tarn", "health": 0.4, "down": false}
	bar.effects = [{"name": "Inspired", "remaining": 12.0, "debuff": false}]
	bar.companion = {"name": "Biter", "health": 120.0, "max_health": 300.0, "mode": "Following"}
	bar.channel = {"name": "Sampling... hold still", "progress": 0.4}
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
	# A Creature Carrier (docs/COMPANIONS.md, 7): Pack asks twice, then sends
	# PACK_COMPANION; the carrier's tooltip shows what's inside.
	var packer := DatapadScreen.new(art)
	packer.spec = spec
	packer.book = book
	var sent: Array = []
	packer.request.connect(func(action: int, _id: String, _t: int, _p: Vector3, amount: int, _i: int, _x: String) -> void:
		sent.append([action, amount]))
	packer._on_click("detail:1", Vector2.ZERO)
	packer._on_click("pack:1", Vector2.ZERO)
	assert(sent.is_empty())
	packer._on_click("pack:1", Vector2.ZERO)
	assert(sent.size() == 1 and int(sent[0][0]) == DatapadScreen.PACK_COMPANION and int(sent[0][1]) == 1)
	packer.free()
	var defs := {}
	for d: Dictionary in crafting.get_catalog():
		defs[str(d.get("id", ""))] = d
	assert(bool(defs["creature_carrier"].get("companion_item", false)) and ItemTooltip.use_label(defs["creature_carrier"]) == "Unpack")
	var scar := "7|womp_rat|Old Scar|tamed|2|1.0000|1.0000|1.0000|0||1|0|0|0|6|12.50|1|2|caug_adrenal_graft,|1230000000|5"
	var carried := {"id": 30, "def_id": "creature_carrier", "grade": 1, "custom_name": "Creature Carrier: Old Scar",
			"color_json": JSON.stringify({"companion": scar, "packed": "1"})}
	var tip_lines: Array = ItemTooltip.build_lines(defs["creature_carrier"], carried, crafting).map(
			func(l: Dictionary) -> String: return str(l["text"]))
	assert(tip_lines.has("Companion: Mk VI  ·  Fine  ·  Sturdy"), str(tip_lines))
	assert(tip_lines.has("Fielding it needs Creature Handler 60") and tip_lines.has("Toward Mk VII: 12 / 210"), str(tip_lines))
	assert(tip_lines.has("Enhancements: Adrenal Graft, empty") and tip_lines.has("Companion perks: 3 picked"), str(tip_lines))
	assert(tip_lines.has("Trained as a mount already"), str(tip_lines))
	# A dungeon familiar: Mk 0, its def's grade, its sockets empty.
	var familiar: Array = ItemTooltip.build_lines(defs["familiar_tk_bantha_legendary"],
			{"id": 31, "def_id": "familiar_tk_bantha_legendary", "grade": 1, "color_json": "{}"}, crafting).map(
			func(l: Dictionary) -> String: return str(l["text"]))
	assert(familiar.has("Companion: Mk 0  ·  Legendary  ·  its lean rolled when unpacked"), str(familiar))
	assert(familiar.has("Enhancements: empty, empty, empty") and ItemTooltip.use_label(defs["familiar_tk_bantha_legendary"]) == "Unpack", str(familiar))
	print("creature carrier: OK")
	for station: Array in [["food", "lab"], ["weapon", ""], ["clothing", ""], ["structure", ""], ["general", "lab"]]:
		var bench := WorkbenchScreen.new(art)
		bench.spec = spec
		bench.book = book
		bench.store = crafting
		bench.schematics = crafting.get_schematics()
		# A probe carried (a blaster its primary function), a primary
		# function, a droid augment (fitted from the datapad, not here) and a
		# weapon module.
		bench.inventory = items + [{"id": 13, "def_id": "companion_droid", "grade": 1, "custom_name": "Probe",
				"color_json": JSON.stringify({"companion": "0|droid_probe|Probe|assembled|0.6|1|1|1|0|dmod_blaster|0|0|1|0"})},
				{"id": 14, "def_id": "dmod_stun_emitter", "grade": 1, "custom_name": "", "color_json": ""},
				{"id": 16, "def_id": "dmod_scanner", "grade": 1, "custom_name": "", "color_json": ""},
				{"id": 15, "def_id": "mod_heat_sink", "grade": 1, "custom_name": "", "color_json": ""}]
		bench.catalog = crafting.get_catalog()
		bench.perks = {"droid_engineer": PackedStringArray(["de_perk_refit"])}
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
	var kit := ["bh_a", "bh_b", "bh_c", "bh_d", "bh_e", "ent_perform", "dr_a", "dr_b", "dr_c", "dr_d", "ch_frenzy", "ch_mend"]
	var first_ten := kit.slice(0, 10)
	var ui: GDScript = SpecialistUI
	# By default: the first ten.
	assert(ui.resolve_bar([], kit, []) == first_ten)
	# A short kit leaves the rest empty.
	assert(ui.resolve_bar([], ["bh_a", "bh_b"], []) == ["bh_a", "bh_b", "", "", "", "", "", "", "", ""])
	# Frenzy onto the first key: the bar keeps everything else where it was.
	var edited: Dictionary = ui.edit_bar([], [], kit, "ch_frenzy", 0)
	assert(ui.resolve_bar(edited["layout"], kit, edited["off"]) == ["ch_frenzy"] + first_ten.slice(1))
	# bh_a, bumped off the bar by it, takes no empty key while the bar is full of others.
	var bumped: Array = ui.resolve_bar(edited["layout"], kit, edited["off"])
	assert(not bumped.has("bh_a"))
	# Taking an ability off leaves its key to the next one, and it stays off.
	var off: Dictionary = ui.edit_bar([], [], kit, "bh_b", -1)
	var after: Array = ui.resolve_bar(off["layout"], kit, off["off"])
	assert(not after.has("bh_b") and after.has("dr_d") and after.size() == 10, str(after))
	# Moving one to another key swaps nothing else: it leaves its old key empty.
	var moved: Dictionary = ui.edit_bar([], [], kit, "bh_a", 9)
	var moved_bar: Array = ui.resolve_bar(moved["layout"], kit, moved["off"])
	assert(moved_bar[9] == "bh_a" and moved_bar.count("bh_a") == 1, str(moved_bar))
	# A layout from another kit: keys whose ability isn't here fill themselves.
	var other: Array = ui.resolve_bar(["zz_gone", "ch_frenzy"], ["bh_a", "ch_frenzy"], [])
	assert(other == ["bh_a", "ch_frenzy", "", "", "", "", "", "", "", ""], str(other))
	# Resetting clears the choices.
	var reset: Dictionary = ui.edit_bar(edited["layout"], edited["off"], kit, "", -1)
	assert(reset["layout"].is_empty() and reset["off"].is_empty())
	print("ability bar layout: OK")


# A Healing Dart seen: it leaves the user's muzzle once the pistol's up,
# flies at whom it was fired at (following them), and the heal plays on them
# as it lands, not before; used on oneself, the heal at once and no dart.
func _check_dart() -> void:
	var holder := Node3D.new()
	root.add_child(holder)
	var looks := ActionLooks.new(holder)
	looks.muzzle_of = func(entity: int) -> Variant: return Vector3(0, 1.5, 0.3) if entity == 1 else null
	var positions := {1: Vector3.ZERO, 2: Vector3(0, 0, -20)}
	var fired := {1: {"action": "doc_heal_dart", "serial": 1, "target": 2, "position": Vector3.ZERO, "ongoing": false}}
	looks.update(fired, positions, Vector3(0, 2, 5), null, 0.016)
	assert(looks.busy() and looks._darts.size() == 1 and looks._playing.is_empty())
	looks.update(fired, positions, Vector3(0, 2, 5), null, 0.1)  # (past DART_DELAY: it leaves)
	assert(looks._darts.size() == 1)
	assert((looks._darts[0]["position"] as Vector3).distance_to(Vector3(0, 1.5, 0.3)) < 5.0, str(looks._darts[0]["position"]))
	positions[2] = Vector3(4, 0, -20)  # (they moved: it follows)
	var landed := false
	for i in 60:
		looks.update(fired, positions, Vector3(0, 2, 5), null, 0.05)
		if looks._darts.is_empty():
			landed = true
			break
	assert(landed, "the dart never landed")
	var heal_exported := FileAccess.file_exists(ActionLooks.DIR + "medic_heal.cef.json")
	if heal_exported:
		assert(not looks._playing.is_empty(), "no heal played on landing")
		assert(int(looks._playing[0]["follow"]) == 2)
		assert((looks._playing[0]["node"] as Node3D).global_position.distance_to(Vector3(4, 1, -20)) < 0.5)
	# On oneself: no dart, the heal on them at once.
	var own := ActionLooks.new(holder)
	own.update({1: {"action": "doc_heal_dart", "serial": 2, "target": 1, "position": Vector3.ZERO, "ongoing": false}},
			positions, Vector3(0, 2, 5), null, 0.016)
	assert(own._darts.is_empty())
	if heal_exported:
		assert(not own._playing.is_empty() and int(own._playing[0]["follow"]) == 1)
	holder.queue_free()
	print("healing dart: OK")


# A client stand-in for SpecialistUI's aiming: the player at the origin, in
# the open world, and whoever's in `remotes`.
class AimClient extends RefCounted:
	var remotes: Array = []
	var perks: Array = []
	var pvp_side := -1
	func is_spawned() -> bool: return true
	func get_player_status() -> Dictionary: return {"pvp_side": pvp_side}
	func get_presented() -> Dictionary: return {"position": Vector3.ZERO, "team": 1, "life": "alive"}
	func get_match() -> Dictionary: return {}
	func get_remotes() -> Array: return remotes
	func get_professions() -> Array: return [{"id": "doctor", "xp": 0, "perks": perks}]
	func raycast(_from: Vector3, _to: Vector3) -> float: return -1.0


# Whom an ally ability reaches: the ally on the crosshair in its range; no one
# aimed at, the user; one past its range, too far (said, not cast on the user).
func _check_ally_aim(abilities: Dictionary) -> void:
	var ui: Node = SpecialistUI.new()
	root.add_child(ui)
	var camera := Camera3D.new()
	root.add_child(camera)
	camera.global_position = Vector3(0, 1.6, 0)
	camera.look_at(Vector3(0, 1.0, -30))  # down -z, at chest height
	var client := AimClient.new()
	var near := {"id": 7, "actor_kind": 0, "name": "Vessa Tarn", "team": 1, "alive": true, "position": Vector3(0, 0, -3),
			"health": 100.0, "max_health": 400.0}
	var dart: Dictionary = abilities["doc_heal_dart"]
	var dressing: Dictionary = abilities["doc_field_dressing"]
	# No one there: the user.
	var aim: Dictionary = ui._aim(client, camera, "ally", ui.ALLY_REACH, false)
	assert(int(aim["entity"]) == 0)
	assert(ui._ally_target(client, dart, aim)["tone"] == "self")
	# 3 m ahead: both reach her.
	client.remotes = [near]
	ClientLists.next_step()  # (the remotes are read once a step)
	aim = ui._aim(client, camera, "ally", ui.ALLY_REACH, false)
	assert(int(aim["entity"]) == 7, str(aim))
	assert(ui._ally_target(client, dart, aim) == {"label": "Vessa Tarn", "tone": "ally"})
	assert(ui._ally_target(client, dressing, aim)["tone"] == "ally")
	# 30 m ahead: the dart (40 m) does, Field Dressing (4 m) is too far.
	var far := near.duplicate()
	far["position"] = Vector3(0, 0, -30)
	client.remotes = [far]
	ClientLists.next_step()  # (the remotes are read once a step)
	aim = ui._aim(client, camera, "ally", ui.ALLY_REACH, false)
	assert(ui._ally_target(client, dart, aim)["tone"] == "ally")
	assert(ui._ally_target(client, dressing, aim)["tone"] == "far")
	# Off to the side: not aimed at.
	var aside := near.duplicate()
	aside["position"] = Vector3(8, 0, -10)
	client.remotes = [aside]
	ClientLists.next_step()  # (the remotes are read once a step)
	assert(int(ui._aim(client, camera, "ally", ui.ALLY_REACH, false)["entity"]) == 0)
	# Sticky: picked in the narrow cone, kept in the wide one (2 m aside at
	# 10 m), over another ally dead ahead; off the wide cone too, let go.
	var ahead := near.duplicate()
	ahead["position"] = Vector3(0, 0, -10)
	client.remotes = [ahead]
	ClientLists.next_step()
	assert(int(ui._aim(client, camera, "ally", ui.ALLY_REACH, false)["entity"]) == 7)
	var strafed := near.duplicate()
	strafed["position"] = Vector3(2, 0, -10)
	var other := near.duplicate()
	other["id"] = 9
	other["position"] = Vector3(0, 0, -15)
	client.remotes = [strafed, other]
	ClientLists.next_step()
	assert(int(ui._aim(client, camera, "ally", ui.ALLY_REACH, false)["entity"]) == 7)
	client.remotes = [strafed.merged({"position": Vector3(5, 0, -10)}, true)]
	ClientLists.next_step()
	assert(int(ui._aim(client, camera, "ally", ui.ALLY_REACH, false)["entity"]) == 0)
	# ...and not picked again by the wide cone alone.
	client.remotes = [strafed]
	ClientLists.next_step()
	assert(int(ui._aim(client, camera, "ally", ui.ALLY_REACH, false)["entity"]) == 0)
	# Fallen: a target only with Defibrillator.
	var down := near.duplicate()
	down["alive"] = false
	client.remotes = [down]
	ClientLists.next_step()  # (the remotes are read once a step)
	assert(int(ui._aim(client, camera, "ally", ui.ALLY_REACH, false)["entity"]) == 0)
	client.perks = ["doc_perk_defibrillator"]
	ClientLists.next_step()
	assert(int(ui._aim(client, camera, "ally", ui.ALLY_REACH, false)["entity"]) == 7)
	# A city battle: one flagged for another side is no ally (to one flagged
	# too); for ours, or with either unflagged, still one.
	var foe := near.merged({"pvp_side": 2}, true)
	client.remotes = [foe]
	client.pvp_side = 1
	ClientLists.next_step()
	assert(int(ui._aim(client, camera, "ally", ui.ALLY_REACH, false)["entity"]) == 0)
	client.remotes = [near.merged({"pvp_side": 1}, true)]
	ClientLists.next_step()
	assert(int(ui._aim(client, camera, "ally", ui.ALLY_REACH, false)["entity"]) == 7)
	client.remotes = [foe]
	client.pvp_side = -1
	ClientLists.next_step()
	assert(int(ui._aim(client, camera, "ally", ui.ALLY_REACH, false)["entity"]) == 7)
	ui.queue_free()
	camera.queue_free()
	print("ally aim: OK")


func _process(_delta: float) -> bool:
	_frames += 1
	for s: Control in _screens:
		s.queue_redraw()
	if _frames == 1:
		_check_ally_aim(_abilities)
		_check_dart()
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
		# A field dressing on 2: its clip, and its effect on 2 at once if it's
		# exported (the Healing Dart's lands later: _check_dart).
		var actions := ActionLooks.new(_world)
		var before := _world.get_child_count()
		actions.update({1: {"action": "doc_field_dressing", "target": 2, "position": Vector3.ZERO, "serial": 1, "ongoing": false}},
				{1: Vector3.ZERO, 2: Vector3(10, 0, 0)}, Vector3.ZERO, null, 0.016)
		assert(actions.clip_for("doc_field_dressing") == &"all_b_heal_other")
		if FileAccess.file_exists(ActionLooks.DIR + "healing_healwound.cef.json"):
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
	assert(groups.has("Droids") and groups.has("Droid Modules") and groups.has("Companion Enhancements"), "groups: %s" % [groups])
	bench._on_click("sch:sch_droid_probe", Vector2.ZERO)
	# One bay, its primary function (docs/COMPANIONS.md, 4).
	assert(bench._is_droid(bench._current_schematic()) and bench._slot_enhancements.size() == 1)
	var fits: Array = bench._enhancement_items().map(func(e: Dictionary) -> int: return int(e["inst"]["id"]))
	assert(fits == [14], "a droid's bay takes a primary function, not an augment: %s" % [fits])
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
	# Refit the probe carried: its blaster in its bay, swapped for the emitter.
	bench._on_click("refitpick", Vector2.ZERO)
	assert(bench._refit == 13 and bench._slot_enhancements.size() == 1)
	assert(bench._slot_enhancements[0] == "dmod_blaster")
	bench._on_click("eslot:0", Vector2.ZERO)
	assert(bench._slot_enhancements[0] is int and bench._slot_enhancements[0] == 14, "%s" % [bench._slot_enhancements])
	bench._on_click("craft:1", Vector2.ZERO)
	assert(refits == [[WorkbenchScreen.REFIT, 13, "dmod_stun_emitter"]], "refits: %s" % [refits])
	# Back to a new droid: an empty bay.
	bench._on_click("refitpick", Vector2.ZERO)
	assert(bench._refit == 0 and bench._slot_enhancements == [0])
	# A weapon takes no modules: it rolls augment sockets, and the Heat Sink
	# carried goes in one from the inventory (docs/AUGMENTS.md).
	bench._on_click("sch:sch_wp_rifle_dlt20a", Vector2.ZERO)
	assert(bool(bench._current_schematic().get("sockets", false)))
	fits = bench._enhancement_items().map(func(e: Dictionary) -> int: return int(e["inst"]["id"]))
	assert(fits.is_empty(), "a rifle takes no modules: %s" % [fits])
	bench._on_click("sch:sch_droid_droideka", Vector2.ZERO)
	print("droid schematics: OK")
