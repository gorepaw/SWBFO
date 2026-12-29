# Who sounds like what when hurt (a fall's, a battle's hit) or dying
# (game/audio/body_voices.gd, admin report 361: "everyone having the same male
# fall damage sound isnt great, females and droids need something else or
# nothing at the bare minimum"): a woman's body, a droid's and a man's each
# give their own fall grunt, a creature none; a bodysuit speaks as what it is
# (a droid, Leia) or, a soldier's armour, as its wearer; every sound picked is
# one Battlefront II's export has, with its clips extracted; every bodysuit
# named is one that's exported.
#
#   godot --headless --path game --script res://tests/body_voices_test.gd
extends SceneTree

const BodyVoices = preload("res://audio/body_voices.gd")
const SOUNDS_JSON := "res://imported_assets/audio/sounds.json"

var _failures := 0
var _sounds := {}


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


# Sound `name` is in the export, and its clips are extracted.
func _exported(name: String) -> void:
	_check(_sounds.has(name), "%s is in sounds.json" % name)
	for clip: Dictionary in (_sounds.get(name, {}) as Dictionary).get("clips", []):
		var file := "res://imported_assets/audio/" + str(clip.get("file", ""))
		_check(FileAccess.file_exists(file), "%s's clip %s is extracted" % [name, file])


func _initialize() -> void:
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(SOUNDS_JSON))
	if parsed is Dictionary:
		_sounds = (parsed as Dictionary).get("sounds", {})
	_check(not _sounds.is_empty(), "Battlefront II's sounds are exported (%s)" % SOUNDS_JSON)

	# The fall out in the world (no side): a woman, a droid and a man each
	# their own; a creature nothing.
	var woman := BodyVoices.voice_of("res://imported_assets/species/twilek_female/twilek_female.gltf", "female")
	var droid := BodyVoices.voice_of("res://imported_assets/characters/cis_inf_bdroid/cis_inf_bdroid.gltf", "male")
	var man := BodyVoices.voice_of("res://imported_assets/species/human_male/human_male.gltf", "male")
	_check(woman == "female", "a Twi'lek woman has a woman's voice (got %s)" % woman)
	_check(droid == "droid", "a B1 battle droid has a droid's voice (got %s)" % droid)
	_check(man == "male", "a human man has a man's voice (got %s)" % man)
	var falls := [BodyVoices.wound(woman), BodyVoices.wound(droid), BodyVoices.wound(man)]
	_check(falls[0] == "all_inf_com_chatter_wound_female", "a woman's fall: %s" % falls[0])
	_check(falls[1] == "cis_inf_com_chatter_wound", "a droid's fall: %s" % falls[1])
	_check(falls[2] == "all_inf_com_chatter_wound", "a man's fall: %s" % falls[2])
	_check(falls[0] != falls[2] and falls[1] != falls[2] and falls[0] != falls[1],
			"a woman, a droid and a man each fall with their own sound: %s" % [falls])
	for sound: String in falls:
		_exported(sound)
	_check(BodyVoices.wound(BodyVoices.voice_of("")) == "", "a body not drawn (a creature's, a den's) gives no grunt")
	_check(BodyVoices.wound("") == "" and BodyVoices.death("") == "", "no voice: nothing hurt or dying")

	# Bodysuits: a droid's speaks as a droid, a named woman's as a woman, a
	# named man's as a man, a soldier's armour as its wearer.
	var expect := [
		["characters/swg_battle_droid/swg_battle_droid.gltf", "female", "droid"],
		["characters/cis_inf_droideka/cis_inf_droideka.gltf", "male", "droid"],
		["characters/cis_inf_magnaguard/cis_inf_magnaguard.gltf", "male", "droid"],
		["characters/swg_r2d2/swg_r2d2.gltf", "male", "droid"],
		["characters/cis_inf_countdooku/cis_inf_countdooku.gltf", "female", "male"],
		["characters/all_inf_deathstarleia/all_inf_deathstarleia.gltf", "male", "female"],
		["characters/rep_inf_aaylasecura/rep_inf_aaylasecura.gltf", "male", "female"],
		["characters/imp_inf_stormtrooper/imp_inf_stormtrooper.gltf", "female", "female"],
		["characters/rep_inf_ep3trooper/rep_inf_ep3trooper.gltf", "male", "male"],
		["imported_assets/characters/stormtrooper/stormtrooper.gltf", "female", "female"],
		["characters/all_inf_wookie/all_inf_wookie.gltf", "male", "wookiee"],
		["res://imported_assets/species/wookiee_female/wookiee_female.gltf", "female", "wookiee"],
		["characters/imp_inf_bobafett/imp_inf_bobafett.gltf", "male", "fett"],
		["characters/jawa/jawa.gltf", "male", "jawa"],
		# People's looks (a person's: no gender of their own).
		["characters/swg_battle_droid", "male", "droid"],
		["characters/cis_inf_magnaguard", "male", "droid"],
		["object/mobile/shared_dressed_commoner_tatooine_rodian_female_01.iff", "male", "female"],
		["object/mobile/shared_r2.iff", "male", "droid"],
		["object/mobile/shared_dressed_noble_human_male_01.iff", "male", "male"],
	]
	for e: Array in expect:
		var got := BodyVoices.voice_of(str(e[0]), str(e[1]))
		_check(got == str(e[2]), "%s worn by a %s speaks as %s (got %s)" % [e[0], e[1], e[2], got])

	# A man's grunt is his side's; a woman's and a droid's whatever the side.
	_check(BodyVoices.wound("male", "rep") == "rep_inf_com_chatter_wound", "a clone's grunt")
	_check(BodyVoices.wound("male", "imp") == "imp_inf_com_chatter_wound", "a stormtrooper's grunt")
	_check(BodyVoices.wound("male", "cis") == "all_inf_com_chatter_wound", "a CIS man (Dooku) grunts as a man")
	_check(BodyVoices.wound("female", "imp") == "all_inf_com_chatter_wound_female", "an Imperial woman's grunt")
	_check(BodyVoices.death("droid", "rep") == "droid_death", "a droid dies as a droid on any side")
	_check(BodyVoices.death("female", "rep") == "all_inf_com_chatter_death_female", "a woman dies as a woman")

	# Every sound any voice can give is exported; every bodysuit named is.
	for voice: String in BodyVoices.SOUNDS:
		for sound: String in BodyVoices.SOUNDS[voice]:
			if sound != "":
				_exported(sound)
	for side: String in BodyVoices.MALE_SIDES + [""]:
		for sound: String in BodyVoices.male_sounds(side):
			_exported(sound)
	for suit: String in BodyVoices.SUITS:
		_check(DirAccess.dir_exists_absolute("res://imported_assets/characters/" + suit),
				"bodysuit %s is exported (imported_assets/characters/)" % suit)

	print("body_voices_test: %s" % ("PASS" if _failures == 0 else "%d FAILED" % _failures))
	quit(1 if _failures > 0 else 0)
