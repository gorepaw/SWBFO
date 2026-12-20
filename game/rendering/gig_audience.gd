# A gig's audience (bug reports 114 and 115): while an Entertainer performs
# for a terminal gig, the person it's played for turns to watch (hub_ui's
# gig_audience, game_session's _talk_facing) and now and then applauds, with
# Galaxies' audience clips: all_b_emt_applause_polite and _excited, the
# emotes' applause. A town's people are drawn from the city export with only
# idle, walk, sit and dead, so the clips are borrowed from the playable
# species' emotes file nearest their look (the same Galaxies skeleton; a body
# missing one of the clip's bones, a droid's, just watches).
#
#   var clip := GigAudience.cheer(person, model, player, look_path, delta)  # "" : its idle
#   GigAudience.stop(person)  # no longer watched: starts over next time
extends RefCounted

const EmoteClips = preload("res://rendering/emote_clips.gd")

const CLIPS: Array[StringName] = [&"all_b_emt_applause_polite", &"all_b_emt_applause_excited"]
const PAUSE := 3.0  # seconds of watching between rounds of applause
const SPECIES := ["bothan", "human", "ithorian", "moncal", "rodian", "sullustan", "trandoshan", "twilek",
		"wookiee", "zabrak"]


# The emotes file a person of this look (a Galaxies mobile template) borrows:
# its species' where it's a playable one, else a human's, of its sex.
static func species_file(look_path: String) -> String:
	var stem := look_path.get_file().get_basename().to_lower()
	var sex := "female" if stem.contains("female") else "male"
	var kind := "human"
	for s: String in SPECIES:
		if stem.contains(s) or (s == "moncal" and stem.contains("mon_cal")):
			kind = s
			break
	var file := "res://imported_assets/species/%s_%s/%s_%s_emotes.gltf" % [kind, sex, kind, sex]
	return file if FileAccess.file_exists(file) else ""


# The clip the person plays now (`delta` seconds on): applause, polite and
# excited in turn, each once with PAUSE between; "" (its own idle) while
# watching, while the clips load, or for a body they don't fit.
static func cheer(person: Dictionary, model: Node, player: AnimationPlayer, look_path: String, delta: float) -> String:
	if player == null or person.get("cheer_fits", true) == false:
		return ""
	if not player.has_animation(CLIPS[0]):
		var file := species_file(look_path)
		if file == "" or not EmoteClips.give(player, model, CLIPS[0], "emotes", file):
			if file == "":
				person["cheer_fits"] = false
			return ""
	if not person.has("cheer_fits"):
		person["cheer_fits"] = _fits(player, CLIPS)
		if not bool(person["cheer_fits"]):
			return ""
	var t := float(person.get("cheer_t", -PAUSE * 0.5)) + delta  # (a moment's watching first)
	var round_ := int(person.get("cheer_round", 0))
	var clip: StringName = CLIPS[round_ % CLIPS.size()]
	var length := player.get_animation(clip).length if player.has_animation(clip) else 0.0
	if t >= length + PAUSE:
		t = 0.0
		round_ += 1
		clip = CLIPS[round_ % CLIPS.size()]
	person["cheer_t"] = t
	person["cheer_round"] = round_
	return str(clip) if t >= 0.0 and t < length else ""


static func stop(person: Dictionary) -> void:
	person.erase("cheer_t")
	person.erase("cheer_round")


# Whether every bone the clips move is in the body's skeleton.
static func _fits(player: AnimationPlayer, clips: Array[StringName]) -> bool:
	var root := player.get_node_or_null(player.root_node)
	for clip: StringName in clips:
		if not player.has_animation(clip):
			return false
		var animation := player.get_animation(clip)
		for t in animation.get_track_count():
			var path := animation.track_get_path(t)
			var skeleton := root.get_node_or_null(NodePath(str(path.get_concatenated_names()))) as Skeleton3D \
					if root != null else null
			if skeleton == null or skeleton.find_bone(path.get_concatenated_subnames()) < 0:
				return false
	return true
