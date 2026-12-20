# Checks for the music player and its catalog (game/audio/music_player.gd,
# music_catalog.gd), on this install's Galaxies and Battlefront files:
# 1. The catalog: Galaxies' pieces and Battlefront's (named by era, their
#    stings left out), each with a length and a gain; Battlefront's cues,
#    the space maps' and the title screen's among them.
# 2. Automatic's pools: a planet's own pieces most often, dawn's at dawn,
#    a town's in town, the cantina's in a cantina, the title screen's.
# 3. Always music: a piece plays as soon as there's somewhere to be, and the
#    next fades in before it ends; a fight brings its music, and it stays
#    for a while after; somewhere else's pieces come in without a gap.
# 4. A match's cue, a sting and the cue after it.
# 5. Playlists: made, filled, played (in order, shuffled), Automatic's
#    "never" marks, a battle keeping its music, all kept between runs.
extends SceneTree

const MusicPlayer = preload("res://audio/music_player.gd")
const Catalog = preload("res://audio/music_catalog.gd")
const CONFIG := "user://music_player_test.cfg"

var _failures := 0
var _frames := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		push_error("FAILED: " + what)


# Steps the player until nothing's loading (pieces load on worker threads).
func _settle(player: MusicPlayer, frames := 3) -> void:
	for i in 400:
		player._process(0.02)
		if player._loads.is_empty():
			frames -= 1
			if frames <= 0:
				return
		OS.delay_msec(5)


func _ids(tracks: Array) -> Array:
	return tracks.map(func(t: Dictionary) -> String: return t["id"])


func _pool_ids(catalog: Catalog, context: Dictionary) -> Dictionary:
	var out := {}
	for pair: Array in catalog.pool(context):
		out[pair[0]["id"]] = float(pair[1])
	return out


func _run() -> void:
	DirAccess.remove_absolute(ProjectSettings.globalize_path(CONFIG))
	var catalog := Catalog.new()
	catalog.build()

	# 1. The catalog.
	var swg := catalog.group_tracks(Catalog.ALL_SWG)
	var bf2 := catalog.group_tracks(Catalog.ALL_BF2)
	print("music: %d Galaxies pieces, %d Battlefront pieces, %d cues" % [swg.size(), bf2.size(), catalog.cues.size()])
	_check(swg.size() >= 120, "Galaxies' pieces extracted (%d): run tools/assets/rebuild_imported_assets.py" % swg.size())
	_check(bf2.size() >= 85, "Battlefront's pieces exported (%d)" % bf2.size())
	for t: Dictionary in catalog.tracks:
		_check(float(t["length"]) >= Catalog.STING_SECONDS, "%s has a length (%.1f)" % [t["id"], t["length"]])
		_check(absf(float(t["gain_db"])) <= Catalog.MAX_GAIN_DB, "%s's gain in range" % t["id"])
		_check(str(t["title"]) != "" and str(t["group"]) != "", "%s has a title and group" % t["id"])
	_check(catalog.get_track("swg:mus_theme_yoda")["title"] == "Yoda's Theme", "Galaxies' titles")
	_check(catalog.get_track("swg:mus_theme_yoda")["gain_db"] > 5.0, "a quiet piece is brought up")
	for cue: String in ["all_tat_amb_start", "imp_hot_amb_end", "rep_geo_amb_middle", "imp_spa_amb_start", "cis_spa_amb_end",
			"shell_soundtrack", "all_tat_amb_victory"]:
		_check(catalog.cues.has(cue), "cue %s" % cue)
	var sting_id: String = (catalog.cues.get("all_tat_amb_victory", [""]) as Array)[0]
	_check(sting_id != "" and not _ids(catalog.tracks).has(sting_id) and catalog.by_id.has(sting_id),
			"a victory sting is playable but not listed")
	var gcw := catalog.group_tracks(Catalog.BF2_GCW)
	_check(not gcw.is_empty() and str(gcw[0]["title"]) == "Galactic Civil War 1" and str(gcw[0]["detail"]) != "",
			"Battlefront's pieces named by era and where they play")
	_check(not catalog.group_tracks(Catalog.BF2_MENUS).is_empty(), "the title screen's music exported")
	_check(catalog.group_tracks(Catalog.EVERYTHING).size() == swg.size() + bf2.size(), "Everything")

	# 2. Pools.
	var noon := _pool_ids(catalog, {"kind": "world", "planet": "tatooine", "hour": 12.0})
	_check(noon.get("swg:mus_theme_tatooine", 0.0) == 3.0 and noon.get("swg:mus_desert_amb_a", 0.0) == 2.0
			and noon.get("swg:mus_explore_a", 0.0) == 1.5 and noon.get("swg:mus_theme_emperor", 0.0) == 0.4,
			"Tatooine's wilds: its own, the desert's, any wilds', themes")
	_check(not noon.has("swg:mus_theme_naboo") and not noon.has("swg:mus_sunrise_a") and not noon.has("swg:mus_combat_a_lp"),
			"nothing of Naboo's, dawn's or a fight's at noon on Tatooine")
	_check(noon.size() >= 12, "Tatooine's wilds have enough to choose from (%d)" % noon.size())
	var dawn := _pool_ids(catalog, {"kind": "world", "planet": "tatooine", "hour": 6.0})
	_check(dawn.has("swg:mus_sunrise_a") and not dawn.has("swg:mus_sunset_a"), "dawn's pieces at dawn")
	_check(Catalog.pool_key({"kind": "world", "planet": "tatooine", "hour": 6.0}) != Catalog.pool_key({"kind": "world", "planet": "tatooine", "hour": 12.0}),
			"dawn is a pool of its own")
	var town := _pool_ids(catalog, {"kind": "town", "planet": "naboo", "hour": 12.0})
	_check(town.has("swg:mus_starport_a_lp") and town.get("swg:mus_theed_palace_lp", 0.0) == 4.0, "Naboo's towns")
	var cantina := _pool_ids(catalog, {"kind": "cantina", "planet": "tatooine"})
	_check(cantina.size() == 4 and cantina.has("swg:mus_figrin_dan_song_1"), "the cantina bands")
	var title := _pool_ids(catalog, {"kind": "title"})
	_check(title.has("swg:mus_title_lp") and catalog.group_tracks(Catalog.BF2_MENUS).all(
			func(t: Dictionary) -> bool: return title.has(t["id"])), "the title screen: both games' title music")
	for kind: String in ["combat", "battle", "dungeon", "space"]:
		_check(catalog.pool({"kind": kind, "planet": "lok"}).size() >= 3, "a %s pool" % kind)
	for planet: String in Catalog.PLANET_LANDS:
		_check(catalog.pool({"kind": "world", "planet": planet, "hour": 12.0}).size() >= 10, "%s's wilds" % planet)

	# 3. Always music.
	var player := MusicPlayer.new(catalog, CONFIG)
	root.add_child(player)
	player.set_process(false)  # (stepped by hand)
	_settle(player)
	_check(player.current().is_empty(), "nothing before there's somewhere to be")
	player.set_context({"kind": "world", "planet": "tatooine", "hour": 12.0})
	_settle(player)
	var first := player.current()
	_check(noon.has(str(first.get("id", ""))), "a piece of Tatooine's wilds plays (%s)" % first.get("id", ""))
	_check(player._players[player._active].playing, "it's playing")
	# Near its end: the next fades in while it fades out.
	var p: AudioStreamPlayer = player._players[player._active]
	p.seek(maxf(0.0, p.stream.get_length() - MusicPlayer.FADE + 1.0))
	_settle(player, 1)
	var second := player.current()
	_check(second.get("id", "") != first.get("id", "") and noon.has(str(second.get("id", ""))), "the next piece, before the end")
	_check(player._players[0].playing and player._players[1].playing, "crossfaded: both play for a moment")
	# A fight: its music now, and for a while after.
	player.note_combat()
	_settle(player)
	var combat := _pool_ids(catalog, {"kind": "combat", "planet": "tatooine"})
	_check(combat.has(str(player.current().get("id", ""))), "a fight's music")
	player._process(MusicPlayer.COMBAT_HOLD - 1.0)
	_settle(player)
	_check(combat.has(str(player.current().get("id", ""))), "still the fight's, a while after")
	player._process(2.0)
	_settle(player)
	_check(noon.has(str(player.current().get("id", ""))), "the wilds' again after the fight")
	# Into town: a piece of the wilds that's also the town's plays on; one that isn't gives way.
	var town_ctx := {"kind": "town", "planet": "tatooine", "hour": 12.0}
	var town_pool := _pool_ids(catalog, town_ctx)
	var before := str(player.current()["id"])
	player.set_context(town_ctx)
	_settle(player)
	_check(town_pool.has(str(player.current()["id"])), "a town's piece in town")
	_check((str(player.current()["id"]) == before) == town_pool.has(before), "a piece that fits both plays on")
	# "Never in Automatic".
	player.set_context({"kind": "cantina", "planet": "tatooine"})
	for id: String in ["swg:mus_figrin_dan_song_1", "swg:mus_figrin_dan_song_2", "swg:mus_max_rebo_song_1"]:
		player.set_never_auto(id, true)
	_settle(player)
	for i in 3:
		player.skip()
		_settle(player)
		_check(str(player.current()["id"]) == "swg:mus_max_rebo_song_2", "never-marked pieces left out of Automatic")

	# 4. A match: its cue's pieces; a sting, then the cue after it.
	player.set_context({"kind": "match"})
	player.set_match_cue("all_tat_amb_start")
	_settle(player)
	_check((catalog.cues["all_tat_amb_start"] as Array).has(player.current()["id"]), "the match's cue plays")
	player.set_match_cue("all_tat_amb_victory", false, "all_tat_amb_start")
	_settle(player)
	_check(str(player.current()["id"]) == sting_id, "the victory sting")
	player._players[player._active].stop()  # (the sting over)
	_settle(player)
	_check((catalog.cues["all_tat_amb_start"] as Array).has(player.current()["id"]), "the match's music after the sting")
	player.clear_match_cue()
	_settle(player)
	_check(_pool_ids(catalog, {"kind": "battle"}).has(str(player.current()["id"])) or player.current()["source"] == "bf2",
			"a match with no cue keeps battle music")

	# 5. Playlists.
	_check(player.create_playlist("Mine") and not player.create_playlist("Mine") and not player.create_playlist("  "),
			"a playlist made once, with a name")
	var mine := ["swg:mus_theme_yoda", "swg:mus_theme_jawas", gcw[0]["id"]]
	for id: String in mine:
		player.toggle_in_playlist("Mine", id)
	player.toggle_in_playlist("Mine", "swg:mus_theme_jawas")
	player.toggle_in_playlist("Mine", "swg:mus_theme_jawas")  # (out, then in again: at the end)
	_check(_ids(player.playlist_tracks("own:Mine")) == ["swg:mus_theme_yoda", gcw[0]["id"], "swg:mus_theme_jawas"], "filled")
	# A match keeps its music while a playlist plays (unless told not to).
	player.set_match_cue("all_tat_amb_middle")
	player.set_shuffle(false)
	player.play_playlist("own:Mine")
	_settle(player)
	_check((catalog.cues["all_tat_amb_middle"] as Array).has(player.current()["id"]), "the battle keeps its music")
	player.set_battles_keep_music(false)
	_settle(player)
	_check(str(player.current()["id"]) in _ids(player.playlist_tracks("own:Mine")), "the playlist in battle, when asked")
	player.set_context({"kind": "world", "planet": "naboo", "hour": 12.0})
	player.play_track("swg:mus_theme_yoda", "own:Mine")
	_settle(player)
	_check(str(player.current()["id"]) == "swg:mus_theme_yoda", "a piece played from the list")
	player.skip()
	_settle(player)
	_check(str(player.current()["id"]) == gcw[0]["id"], "in order: the next")
	player.back()
	_settle(player)
	_check(str(player.current()["id"]) == "swg:mus_theme_yoda", "back")
	player.set_shuffle(true)
	var seen := {}
	for i in 3:
		player.skip()
		_settle(player)
		seen[str(player.current()["id"])] = true
	_check(seen.size() == 3, "shuffled: each once before any again (%s)" % [seen.keys()])
	# Kept between runs.
	var again := MusicPlayer.new(catalog, CONFIG)
	_check(again.mode == "playlist" and again.playlist == "own:Mine" and again.shuffle and not again.battles_keep_music
			and again.playlists.get("Mine", []) == player.playlists["Mine"] and again.never_auto.has("swg:mus_figrin_dan_song_1"),
			"kept between runs")
	again.free()
	player.delete_playlist("Mine")
	_check(player.mode == "auto" and player.playlists.is_empty(), "deleting the playlist playing: Automatic again")
	player.queue_free()
	DirAccess.remove_absolute(ProjectSettings.globalize_path(CONFIG))


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 1:
		_run()  # (on the first frame: the root's in the tree, so the player can play)
		return false
	if _failures > 0:
		print("music_player_test: %d failed" % _failures)
	else:
		print("music_player_test: all passed")
	quit(1 if _failures > 0 else 0)
	return true
