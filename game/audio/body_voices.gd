# What a body sounds like when it's hurt or dies (admin report 361: "everyone
# having the same male fall damage sound isnt great, females and droids need
# something else or nothing at the bare minimum"). Battlefront II's own
# voices, by the body as it's drawn: its model file (a species' body, a
# bodysuit, a battlefield's native) and the character's gender.
#
#   male       a side's soldier's grunt (rep_/imp_/all_inf_com_chatter_*; the
#              Rebels' with no side of Battlefront's, out in the world)
#   female     the Rebels' woman's (all_inf_com_chatter_*_female)
#   droid      a battle droid's (cis_inf_com_chatter_wound, droid_death)
#   wookiee    a Wookiee's roar (all_inf_com_chatter_*_wookie)
#   fett, jango  Boba's and Jango's own
#   jawa, ewok, gamorrean, gungan, geonosian, wampa  that native's own hurt
#              (and death, where Battlefront has one)
#   ""         no voice (a creature, or a body Battlefront has nothing for)
#
# A bodysuit speaks as what it is when that's a droid, a Wookiee, a native or
# a named man or woman (Leia, Aayla Secura, Padme; Luke, Vader...); a
# soldier's armour (a stormtrooper's, a clone's) speaks as whoever wears it.
#
#   const BodyVoices = preload("res://audio/body_voices.gd")
#   BodyVoices.wound(BodyVoices.voice_of(model_path, gender), side)
extends RefCounted

# Bodysuits' folders (imported_assets/characters/<name>/) with a voice of
# their own, whoever wears them.
const SUITS := {
	"swg_battle_droid": "droid", "swg_c3po": "droid", "swg_r2d2": "droid",
	"all_inf_wookie": "wookiee", "all_inf_chewbacca": "wookiee", "wok_inf_wookiewarrior": "wookiee",
	"rep_inf_aaylasecura": "female", "all_inf_deathstarleia": "female", "gar_inf_nabooqueen": "female",
	"imp_inf_bobafett": "fett", "cis_inf_jangofett": "jango",
	"all_inf_hothlukeskywalker": "male", "all_inf_luke": "male", "all_inf_stormtrooperhansolo": "male",
	"all_inf_stormtrooperlukeskywalker": "male", "all_inf_tatooinehansolo": "male",
	"cis_inf_countdooku": "male", "cis_inf_darthmaul": "male", "cis_inf_generalgrevious": "male",
	"imp_inf_darthsidious": "male", "imp_inf_darthvader": "male", "rep_inf_ep3anakin": "male",
	"rep_inf_ep3obiwan": "male", "rep_inf_kiadimundi": "male", "rep_inf_macewindu": "male", "rep_inf_yoda": "male",
	"jawa": "jawa", "swg_jawa": "jawa", "tat_inf_jawa": "jawa",
	"ewok": "ewok", "ewk_inf": "ewok", "ewk_inf2": "ewok",
	"gamorrean": "gamorrean", "gam_inf_gamorreanguard": "gamorrean",
	"nab_inf_gungan": "gungan", "geonosian": "geonosian", "gen_inf_geonosian": "geonosian",
	"hot_inf_wampa": "wampa",
}
# Voices' sounds (Battlefront II's, imported_assets/audio/sounds.json):
# [hurt, death]; "" none. A man's are his side's (male_sounds).
const SOUNDS := {
	"female": ["all_inf_com_chatter_wound_female", "all_inf_com_chatter_death_female"],
	"droid": ["cis_inf_com_chatter_wound", "droid_death"],
	"wookiee": ["all_inf_com_chatter_wound_wookie", "all_inf_com_chatter_death_wookie"],
	"fett": ["fett_inf_com_chatter_wound", "fett_inf_com_chatter_death"],
	"jango": ["jango_inf_com_chatter_wound", "jango_inf_com_chatter_death"],
	"jawa": ["tat_inf_jawa_hurt", "tat_inf_jawa_death"],
	"ewok": ["end_inf_ewok_hurt", ""],
	"gamorrean": ["gam_hurt", ""],
	"gungan": ["gungan_hurt", ""],
	"geonosian": ["geo_inf_hurt", ""],
	"wampa": ["wampahurt", "wampadeath"],
}
# The sides whose soldiers have a man's voice of their own (battle_ui's
# side codes); any other side's man (a CIS hero), or none, the Rebels'.
const MALE_SIDES := ["all", "imp", "rep"]


# The voice of a body drawn with model file `model_path` (res:// or
# imported_assets/-relative; a person's look, a Galaxies template, does as
# well), worn by a character of `gender` ("female" or else male).
static func voice_of(model_path: String, gender := "male") -> String:
	var path := model_path.to_lower().replace("\\", "/")
	if path == "":
		return ""
	var female := gender.to_lower() == "female"
	var parts := path.get_base_dir().split("/")
	var folder := parts[parts.size() - 1] if not parts.is_empty() else ""
	if path.contains("species/"):
		# A playable species' own body: <species>_<gender>.
		if folder.begins_with("wookiee"):
			return "wookiee"
		return "female" if folder.ends_with("_female") else "male"
	# (A person's look names the folder alone: "characters/cis_inf_magnaguard".)
	var stem := path.get_file().get_basename()
	for name: String in [folder, stem]:
		if SUITS.has(name):
			return SUITS[name]
		# Battlefront II's CIS soldiers are all droids (B1s, B2s, droidekas,
		# Magnaguards, the assassin droid, pilots, engineers); its heroes are
		# in SUITS.
		if name.begins_with("cis_inf_"):
			return "droid"
	# A Galaxies template (a person's look): its file's name says.
	if stem.contains("droid") or stem.contains("probot") or stem.contains("3po") \
			or stem.begins_with("shared_r2") or stem.begins_with("shared_r3") \
			or stem.begins_with("shared_r4") or stem.begins_with("shared_r5"):
		return "droid"
	if stem.contains("female"):
		return "female"
	if folder.contains("droid"):
		return "droid"
	# A soldier's armour (a stormtrooper's, a clone's, a pilot's): its wearer's.
	return "female" if female else "male"


# A man's [hurt, death] on side `side` (battle_ui's side code, "" none).
static func male_sounds(side: String) -> Array:
	var s := side if side in MALE_SIDES else "all"
	return [s + "_inf_com_chatter_wound", s + "_inf_com_chatter_death"]


# The sound (a Bf2Audio name) `voice` gives when hurt, on side `side`; "" none.
static func wound(voice: String, side := "") -> String:
	if voice == "male":
		return str(male_sounds(side)[0])
	return str((SOUNDS.get(voice, ["", ""]) as Array)[0])


# The sound `voice` gives when it dies, on side `side`; "" none.
static func death(voice: String, side := "") -> String:
	if voice == "male":
		return str(male_sounds(side)[1])
	return str((SOUNDS.get(voice, ["", ""]) as Array)[1])
