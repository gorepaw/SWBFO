# Melee weapons' Galaxies sounds (game/audio/melee_sounds.gd, bug report 70):
# every swing and hit sample it can pick is in swg_audio_files.txt and
# extracted; every Galaxies melee weapon in the catalog finds its weapon's
# sounds as Galaxies' client data files give them; a weapon outside it,
# fists and a creature have theirs.
#
#   godot --headless --path game --script res://tests/melee_sounds_test.gd
extends SceneTree

const MeleeSounds = preload("res://audio/melee_sounds.gd")

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


func _sample_listed(path: String) -> void:
	_check(FileAccess.get_file_as_string("res://audio/swg_audio_files.txt").contains("sample/" + path.get_file()),
			"%s is in swg_audio_files.txt" % path.get_file())
	_check(FileAccess.file_exists(path), "%s is extracted" % path.get_file())


func _initialize() -> void:
	for kind: String in MeleeSounds.CLIENT_DATA:
		var spec: Array = MeleeSounds.CLIENT_DATA[kind]
		for swing: String in spec[0]:
			_sample_listed(MeleeSounds.DIR.path_join(swing + ".wav"))
		_sample_listed(MeleeSounds.hit_path(kind))
		_sample_listed(MeleeSounds.hit_path(kind, true))
	for kind: String in MeleeSounds.FOLDERS.values() + MeleeSounds.TEMPLATES.values():
		_check(MeleeSounds.CLIENT_DATA.has(kind), "%s has its sounds" % kind)
	var model := func(id: String) -> String: return "weapons/%s/%s.gltf" % [id, id]
	var expect := {
		"wp_melee_vibroblade": "small_edged_vibro", "wp_melee_stun_baton": "baton",
		"wp_melee_vibrolance": "polearm_vibro_axe", "wp_melee_vibroknuckler": "knuckler",
		"wp_melee_dagger": "knife", "wp_melee_trando_skinner": "knife", "wp_melee_sword": "sword_basic",
		"wp_melee_2h_cleaver": "sword_basic", "wp_melee_heavy_axe": "axe", "wp_melee_vibro_axe": "vibro_axe",
		"wp_melee_nightsister_lance": "nightsister_halberd", "wp_melee_wood_staff": "wood_lance",
		"wp_melee_metal_staff": "metal_lance", "wp_melee_cryo_lance": "metal_lance",
	}
	for id: String in expect:
		var kind := MeleeSounds.kind_of(model.call(id), "melee")
		_check(kind == expect[id], "%s swings and hits as %s (got %s)" % [id, expect[id], kind])
	_check(MeleeSounds.kind_of("none", "melee") == "unarmed", "fists are unarmed")
	_check(MeleeSounds.kind_of("weapons/bf2/gam_inf_weap_axe.gltf", "melee_2h") == "axe",
			"a two-handed weapon outside the catalog is an axe")
	_check(MeleeSounds.swing_path("knife").get_file() in ["wep_swing_knife.wav", "wep_swing_knife_2.wav"],
			"a knife's swing is one of Galaxies' knife swings")
	_check(MeleeSounds.hit_path("baton", true).get_file() == "wep_mace_hit_flesh.wav",
			"a mace's hit on metal is its hit on flesh (Galaxies has none on metal)")
	_check(MeleeSounds.hit_path("small_edged_vibro", true).get_file() == "wep_edged_vibro_hit_metal.wav",
			"a vibroblade on a droid strikes metal")
	_check(MeleeSounds.swing_path("creature") == "", "a creature has no swing")
	print("melee_sounds_test: ", "OK" if _failures == 0 else "%d FAILED" % _failures)
	quit(0 if _failures == 0 else 1)
