# The open world's sound, from Galaxies: each planet's ambience (its land's
# loop: desert wind, jungle, swamp...) and a town's own loop near its travel
# point. Matches have Battlefront's sound instead: this fades out while one's
# on. The music is the music player's (music_player.gd); it asks in_town().
#
# Its files are Galaxies' (game/audio/swg_audio_files.txt), extracted by
# swgtool extract-list (rebuild_imported_assets.py) to res://imported_assets/audio/swg/. Without
# them it stays silent.
#
#   var world_audio := WorldAudio.new(root)
#   world_audio.update(delta, "tatooine", client, in_match)   # each frame
extends RefCounted

const DIR := "res://imported_assets/audio/swg"
# Each planet's land: its loop away from towns (and a town's, where it has one
# for all its towns).
const PLANETS := {
	"tatooine": {"land": "amb_desert_lp.wav", "town": "amb_tat_city_small_lp.wav"},
	"naboo": {"land": "amb_grass_lp.wav"},
	"corellia": {"land": "amb_grass_lp.wav"},
	"talus": {"land": "amb_forest_lp.wav"},
	"rori": {"land": "amb_swamp_lp.wav"},
	"dantooine": {"land": "amb_grass_lp.wav"},
	"lok": {"land": "amb_whistling_wind_lp.wav"},
	"yavin4": {"land": "amb_jungle_lp.wav"},
	"endor": {"land": "amb_forest_lp.wav"},
	"dathomir": {"land": "amb_swamp_lp.wav"},
}
# A town's loop: amb_<planet>_<its name>_lp.wav, or the name Galaxies gave
# its loop where ours differs; a town with none has the generic one.
const TOWN_NAMES := {
	"tatooine": {"bestine": "bestine_township"},
	"lok": {"nyms_stronghold": "nym_stronghold", "scrapyard_landing": "outpost"},
	"yavin4": {"imperial_outpost": "imperial_base", "labor_outpost": "outpost_2"},
	"endor": {"research_outpost": "outpost2"},
	"dathomir": {"science_outpost": "outpost_2"},
	"dantooine": {"agro_outpost": "outpost2"},
}
const GENERIC_TOWN := "amb_city_small_lp.wav"
const TOWN_RADIUS := 420.0         # m from a town's travel point that it sounds like the town
const LAND_DB := -9.0              # the land's loop, under everything
const TOWN_DB := -7.0
const FADE_SECONDS := 3.0
const TOWN_CHECK_SECONDS := 1.0

var _root: Node
var _amb: Array[AudioStreamPlayer] = []  # two, crossfading
var _amb_active := 0
var _amb_file := ""
var _planet := ""
var _town_file := ""
var _town_check := 0.0
var _cache: Dictionary = {}  # file -> AudioStream (or null: missing)
var _silenced := false


func _init(root: Node) -> void:
	_root = root
	for i in 2:
		var p := AudioStreamPlayer.new()
		p.bus = &"SFX" if AudioServer.get_bus_index("SFX") >= 0 else &"Master"
		p.volume_db = -80.0
		_root.add_child(p)
		_amb.append(p)


func dispose() -> void:
	for p: AudioStreamPlayer in _amb:
		p.queue_free()
	_amb.clear()


func has_files() -> bool:
	return DirAccess.dir_exists_absolute(ProjectSettings.globalize_path(DIR))


# Whether we're near a town's travel point (within TOWN_RADIUS): its loop's playing.
func in_town() -> bool:
	return _town_file != ""


# Each frame: `planet` its bake's name ("tatooine"), `client` for the towns'
# travel points, `in_match` while a match's sound plays instead.
func update(delta: float, planet: String, client: Object, in_match: bool) -> void:
	if _amb.is_empty():
		return
	planet = planet.to_lower()
	if in_match or not PLANETS.has(planet):
		_silence(delta)
		return
	if planet != _planet:
		_planet = planet
		_town_file = ""
		_town_check = 0.0
	_silenced = false
	_town_check -= delta
	if _town_check <= 0.0:
		_town_check = TOWN_CHECK_SECONDS
		_town_file = _town_loop(planet, client)
	var spec: Dictionary = PLANETS[planet]
	var wanted := _town_file if _town_file != "" else str(spec.get("land", ""))
	_update_ambience(delta, wanted, TOWN_DB if _town_file != "" else LAND_DB)


func _silence(delta: float) -> void:
	for p: AudioStreamPlayer in _amb:
		if p.playing:
			p.volume_db = move_toward(p.volume_db, -80.0, 80.0 / FADE_SECONDS * delta)
			if p.volume_db <= -79.0:
				p.stop()
	if not _silenced:
		_silenced = true
		_amb_file = ""
		_town_file = ""
		_planet = ""


# The loop for the town whose travel point is nearest, within TOWN_RADIUS;
# "" out in the land.
func _town_loop(planet: String, client: Object) -> String:
	if client == null or not client.is_spawned():
		return ""
	var at: Vector3 = client.get_presented()["position"]
	var best := TOWN_RADIUS
	var town := ""
	for v: Dictionary in client.get_vendors():
		if str(v.get("kind", "")) != "travel" or str(v.get("detail", "")) == "":
			continue
		var p: Vector3 = v["position"]
		var d := Vector2(p.x - at.x, p.z - at.z).length()
		if d < best:
			best = d
			town = str(v["detail"])
	if town == "":
		return ""
	var key := town.to_lower().replace("'", "").replace(" ", "_")
	key = str((TOWN_NAMES.get(planet, {}) as Dictionary).get(key, key))
	var own := "amb_%s_%s_lp.wav" % [planet, key]
	if _stream(own) != null:
		return own
	var spec: Dictionary = PLANETS.get(planet, {})
	return str(spec.get("town", GENERIC_TOWN))


func _update_ambience(delta: float, file: String, target_db: float) -> void:
	if file != _amb_file:
		var stream := _stream(file)
		_amb_file = file
		if stream != null:
			_amb_active = 1 - _amb_active
			var p := _amb[_amb_active]
			p.stream = stream
			p.volume_db = -60.0
			p.play(randf() * maxf(0.0, stream.get_length() - 1.0))
	var step := 60.0 / FADE_SECONDS * delta
	for i in _amb.size():
		var p := _amb[i]
		if not p.playing:
			continue
		if i == _amb_active:
			p.volume_db = move_toward(p.volume_db, target_db, step)
		else:
			p.volume_db = move_toward(p.volume_db, -80.0, step)
			if p.volume_db <= -79.0:
				p.stop()


# A file of DIR, loaded at run time (no import needed): a WAV looping on
# itself. null if missing.
func _stream(file: String) -> AudioStream:
	if file == "":
		return null
	if _cache.has(file):
		return _cache[file]
	var path := ProjectSettings.globalize_path(DIR.path_join(file))
	var stream: AudioStream = null
	if FileAccess.file_exists(path) and file.ends_with(".wav"):
		var wav := AudioStreamWAV.load_from_file(path)
		if wav != null:
			wav.loop_mode = AudioStreamWAV.LOOP_FORWARD
			wav.loop_begin = 0
			wav.loop_end = int(wav.get_length() * wav.mix_rate)
			stream = wav
	_cache[file] = stream
	return stream
