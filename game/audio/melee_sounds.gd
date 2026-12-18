# Galaxies' melee weapons' own sounds (bug report 70): a swing's whoosh and a
# hit's strike, as each weapon's client data file (clientdata/weapon/
# client_melee_<name>.cdf) has them: its "swing" effect's samples, and its
# "hit" effect's family, struck on flesh, or on metal (a droid) where Galaxies
# has that. The samples are extracted to imported_assets/audio/swg (game/audio/
# swg_audio_files.txt). A lightsaber keeps Battlefront II's sounds: callers
# ask this only for a weapon without a blade.
#
#   const MeleeSounds = preload("res://audio/melee_sounds.gd")
#   MeleeSounds.swing_path(MeleeSounds.kind_of(model, anim_set))
extends RefCounted

const DIR := "res://imported_assets/audio/swg"
# A client data file (client_melee_<key>.cdf) -> its swing's samples (one at
# random), and its hit's sample family (<family>_flesh, <family>_metal).
const CLIENT_DATA := {
	"sword_basic": [["wep_lrg_sharp_miss"], "wep_lg_blade_hit"],
	"axe": [["wep_lrg_sharp_miss"], "wep_lg_blade_hit"],
	"vibro_axe": [["wep_lrg_sharp_miss"], "wep_blunt_vibro_hit"],
	"baton": [["wep_sml_blunt_miss"], "wep_mace_hit"],
	"knife": [["wep_swing_knife", "wep_swing_knife_2"], "wep_sm_blade_hit"],
	"small_edged_vibro": [["wep_sml_sharp_miss"], "wep_edged_vibro_hit"],
	"metal_lance": [["wep_lrg_sharp_miss"], "wep_lg_blade_hit"],
	"nightsister_halberd": [["wep_lrg_sharp_miss"], "wep_lg_blade_hit"],
	"wood_lance": [["wep_lrg_blunt_miss"], "wep_mace_hit"],
	"polearm_vibro_axe": [["wep_lrg_sharp_miss"], "wep_edged_vibro_hit"],
	"knuckler": [["wep_sml_blunt_miss"], "wep_knuckler_hit"],
	# Fists (core unarmed_weapon): Galaxies' unarmed swing (pl_swing_unarmed
	# without its kicks) and light punch.
	"unarmed": [["pl_swing_fist_01", "pl_swing_fist_02"], "pl_punch_lt_hit"],
	# A creature's bite and claws: a heavy punch's (no swing of its own).
	"creature": [[], "pl_punch_hv_hit"],
}
# A melee template's folder (object/weapon/melee/<folder>/) -> the client data
# file its base gives it (swords, two-handed swords), or that its kind's
# templates name (knives, polearms, knucklers: for the few that name none).
const FOLDERS := {"sword": "sword_basic", "2h_sword": "sword_basic", "knife": "knife", "baton": "baton",
		"axe": "axe", "polearm": "metal_lance", "special": "knuckler"}
# The templates that name another (shared_<name>.iff -> its client data file).
const TEMPLATES := {
	"shared_knife_vibroblade": "small_edged_vibro",
	"shared_axe_vibroaxe": "vibro_axe",
	"shared_lance_vibrolance": "polearm_vibro_axe",
	"shared_polearm_vibro_axe": "polearm_vibro_axe",
	"shared_lance_nightsister": "nightsister_halberd",
	"shared_lance_staff_wood_s1": "wood_lance",
	"shared_lance_staff_wood_s2": "wood_lance",
}

static var _by_model := {}  # a catalog melee weapon's model path -> its client data key
static var _exists := {}    # sample path -> extracted


# The client data key of the melee weapon whose model is `model` (a
# WeaponDef's, game/imported_assets/-relative; "none": fists) held in
# `anim_set`: the catalog's Galaxies weapons by their template, any other
# (Battlefront's Gamorrean axe) as a vibroblade or, two-handed, an axe.
static func kind_of(model: String, anim_set: String) -> String:
	if model == "none":
		return "unarmed"
	if _by_model.is_empty():
		_load_catalog()
	if _by_model.has(model):
		return _by_model[model]
	return "axe" if anim_set == "melee_2h" else "small_edged_vibro"


# A swing's sample for `kind` (res:// path), or "" (none).
static func swing_path(kind: String) -> String:
	var swings: Array = (CLIENT_DATA.get(kind, CLIENT_DATA["small_edged_vibro"]) as Array)[0]
	return "" if swings.is_empty() else DIR.path_join(str(swings.pick_random()) + ".wav")


# A hit's sample for `kind` on metal (a droid) or flesh: flesh where the
# family has no metal one (the mace's).
static func hit_path(kind: String, metal := false) -> String:
	var family := str((CLIENT_DATA.get(kind, CLIENT_DATA["small_edged_vibro"]) as Array)[1])
	if metal:
		var path := DIR.path_join(family + "_metal.wav")
		if not _exists.has(path):
			_exists[path] = FileAccess.file_exists(ProjectSettings.globalize_path(path))  # (as Bf2Audio looks)
		if _exists[path]:
			return path
	return DIR.path_join(family + "_flesh.wav")


static func _load_catalog() -> void:
	_by_model["none"] = "unarmed"
	var file := FileAccess.open("res://items/swg_catalog.ini", FileAccess.READ)
	if file == null:
		return
	var item := {}
	var lines := file.get_as_text().split("\n")
	lines.append("[end]")
	for raw: String in lines:
		var line := raw.strip_edges()
		if line.begins_with("["):
			var template := str(item.get("Template", ""))
			if template.begins_with("object/weapon/melee/") and item.has("Id"):
				var model := str(item.get("Model", "weapons/%s/%s.gltf" % [item["Id"], item["Id"]]))
				var named := template.get_file().get_basename()
				_by_model[model] = TEMPLATES.get(named, FOLDERS.get(template.get_slice("/", 3), "small_edged_vibro"))
			item = {}
		elif line.contains("="):
			item[line.get_slice("=", 0).strip_edges()] = line.get_slice("=", 1).strip_edges()
