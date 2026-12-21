# The game's music: one player for the whole run, a node on the tree's root,
# so a piece plays on through scene changes and loading screens. Pieces
# follow one another with a crossfade, never a silence between.
#
# Automatic (the default) picks for where you are: the game says where
# (set_context: the title screen, a planet's wilds or a town, a cantina, a
# fight, a city battle, a dungeon) and, in a match, Battlefront's own cue for
# its side, map and phase (set_match_cue). The pieces come from the catalog
# (music_catalog.gd), each at one loudness with the rest; a piece marked
# "never in Automatic" is left out.
#
# The jukebox (Esc, Jukebox: ui/jukebox_view.gd) can play a playlist instead,
# everywhere: one of the catalog's groups or one of the player's own. A match
# or city battle keeps its own music unless "Battles keep their music" is off.
# Its choices are kept in user://jukebox.cfg.
#
#   var music := MusicPlayer.of(get_tree())
#   music.set_context({"kind": "world", "planet": "tatooine", "hour": 14.0})   # each frame
extends Node

signal track_changed(track: Dictionary)

const Catalog = preload("res://audio/music_catalog.gd")
const Bf2Audio = preload("res://audio/bf2_audio.gd")
const WorkerTasks = preload("res://rendering/worker_tasks.gd")
const SCRIPT_PATH := "res://audio/music_player.gd"
const NODE_NAME := &"SwbfoMusic"
const CONFIG_PATH := "user://jukebox.cfg"
const FADE := 4.0           # s: one piece into the next
const SWITCH_FADE := 2.0    # s: somewhere else's music, or a skip
const STING_FADE := 0.8     # s: into a match's victory or defeat sting
const BASE_DB := -2.0       # every piece's level under the Music bus (with its own gain)
const DUCK_DB := -16.0      # under a Musician's song played close by
const COMBAT_HOLD := 22.0   # s after the last blow that a fight's music goes on
const RECENT := 6           # Automatic doesn't pick one of the last this many again

static var _instance: Node
static var _shared_catalog: Catalog

var catalog: Catalog
var mode := "auto"              # "auto", or "playlist" (the jukebox's)
var playlist := ""              # the playlist played: "group:<a catalog group>" or "own:<name>"
var shuffle := true
var battles_keep_music := true  # a match's or city battle's own music, even while a playlist plays
var paused := false
var playlists := {}             # the player's own: name -> Array of track ids
var never_auto := {}            # track id -> true: Automatic never picks it
var duck := 0.0                 # 0..1: how near a Musician's song is (the session sets it)
var save_path := CONFIG_PATH

var _players: Array[AudioStreamPlayer] = []
var _active := 0
var _amp := [0.0, 0.0]          # each player's fade, 0..1
var _amp_to := [0.0, 0.0]
var _amp_rate := [1.0, 1.0]     # per second
var _gain := [0.0, 0.0]         # each player's piece's gain, dB
var _current := {}              # the piece playing (or fading in)
var _context := {}              # where we are (set_context); {} not said yet
var _cue := ""                  # a match's Battlefront cue ("": none)
var _cue_loop := true
var _cue_after := ""            # a sting's: the cue that follows it
var _source := ""               # what's being picked from (_wanted_source()); a change brings a new piece
var _recent: Array[String] = []
var _bag: Array[String] = []    # a shuffled playlist's pieces still to come
var _history: Array[String] = []
var _forced := ""               # a piece asked for (the jukebox's play): next, whatever the source
# Pieces being loaded, each {"track", "task", "holder", "fade"}: the last is
# the one wanted, any before it were superseded (waited for, then dropped).
var _loads: Array[Dictionary] = []
var _combat_left := 0.0


# The player, made the first time it's asked for (and added to the root
# after this frame: a scene's _ready may ask while the root is busy).
static func of(tree: SceneTree) -> Node:
	if _instance == null or not is_instance_valid(_instance):
		_instance = (load(SCRIPT_PATH) as GDScript).new()
		_instance.name = NODE_NAME
		tree.root.add_child.call_deferred(_instance)
	return _instance


static func shared_catalog() -> Catalog:
	if _shared_catalog == null:
		_shared_catalog = Catalog.new()
		_shared_catalog.build()
	return _shared_catalog


func _init(with_catalog: Catalog = null, config := CONFIG_PATH) -> void:
	catalog = with_catalog if with_catalog != null else shared_catalog()
	save_path = config
	Bf2Audio._ensure_buses()
	for i in 2:
		var p := AudioStreamPlayer.new()
		p.bus = &"Music"
		p.volume_db = -80.0
		add_child(p)
		_players.append(p)
	load_config()


func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE:
		for job: Dictionary in _loads:
			WorkerTasks.finish(int(job["task"]))  # (a task is never left running)
		_loads.clear()


# --- what the game tells it -------------------------------------------------

# Where we are, each frame: see Catalog.pool_key. {"kind": "match"} while a
# match's cue (set_match_cue) is what plays.
func set_context(context: Dictionary) -> void:
	_context = context


func get_context() -> Dictionary:
	return _context


# A blow given or taken in the open world: its fight's music for a while.
func note_combat() -> void:
	_combat_left = COMBAT_HOLD


# A match's music: Battlefront's cue (all_tat_amb_middle...). `loop`: its
# clips one after another (false: a sting, played once, then `after`).
func set_match_cue(cue: String, loop := true, after := "") -> void:
	cue = cue.to_lower()
	if cue == _cue and loop == _cue_loop:
		return
	_cue = cue if catalog.cues.has(cue) else ""
	_cue_loop = loop
	_cue_after = after.to_lower()


func clear_match_cue() -> void:
	_cue = ""
	_cue_after = ""


# --- the jukebox's ----------------------------------------------------------

func current() -> Dictionary:
	return _current


func position() -> float:
	var p := _players[_active]
	return p.get_playback_position() if p.playing or p.stream_paused else 0.0


func length() -> float:
	var p := _players[_active]
	return p.stream.get_length() if p.stream != null else 0.0


func set_mode_auto() -> void:
	mode = "auto"
	paused = false
	save_config()
	_source = _wanted_source()
	if _source != "" and (_current.is_empty() or not _fits(_current)):
		_next(SWITCH_FADE)


# Plays a playlist ("group:<group>" or "own:<name>") from now on, from its
# first piece (or a shuffled one).
func play_playlist(id: String) -> void:
	if playlist_tracks(id).is_empty():
		return
	mode = "playlist"
	playlist = id
	paused = false
	_bag.clear()
	save_config()
	_source = _wanted_source()
	_next(SWITCH_FADE)  # (a new piece now, even if the one playing is on it)


# Plays one piece now; then the playlist `id` goes on from it ("": whatever
# was playing goes on, Automatic or a playlist).
func play_track(track_id: String, id := "") -> void:
	if not catalog.by_id.has(track_id):
		return
	if id != "":
		mode = "playlist"
		playlist = id
		_bag.clear()
		save_config()
	paused = false
	_source = _wanted_source()  # (so the change of source doesn't pick another next frame)
	_forced = track_id
	_next(SWITCH_FADE)


func skip() -> void:
	paused = false
	_next(SWITCH_FADE)


# The piece before this one (the start of this one, if there's none).
func back() -> void:
	paused = false
	if _history.size() >= 2:
		_history.pop_back()
		_forced = _history.pop_back()
	elif not _current.is_empty():
		_forced = _current["id"]
	_next(SWITCH_FADE)


func toggle_pause() -> void:
	paused = not paused
	var p := _players[_active]
	if not paused and p.stream_paused:
		p.stream_paused = false
	_fade(_active, 0.0 if paused else 1.0, 0.5)


func set_shuffle(on: bool) -> void:
	shuffle = on
	_bag.clear()
	save_config()


func set_battles_keep_music(on: bool) -> void:
	battles_keep_music = on
	save_config()


func set_never_auto(track_id: String, never: bool) -> void:
	if never:
		never_auto[track_id] = true
	else:
		never_auto.erase(track_id)
	save_config()


# The player's own playlists' names, in the order made.
func own_names() -> Array:
	return playlists.keys()


func create_playlist(list_name: String) -> bool:
	list_name = list_name.strip_edges().left(32)
	if list_name == "" or playlists.has(list_name):
		return false
	playlists[list_name] = []
	save_config()
	return true


func delete_playlist(list_name: String) -> void:
	playlists.erase(list_name)
	if playlist == "own:" + list_name:
		mode = "auto"
		playlist = ""
	save_config()


# Adds the piece to the player's playlist, or takes it out if it's there.
func toggle_in_playlist(list_name: String, track_id: String) -> void:
	if not playlists.has(list_name):
		return
	var ids: Array = playlists[list_name]
	if ids.has(track_id):
		ids.erase(track_id)
	else:
		ids.append(track_id)
	_bag.clear()
	save_config()


func playlist_tracks(id: String) -> Array[Dictionary]:
	if id.begins_with("group:"):
		return catalog.group_tracks(id.substr(6))
	var out: Array[Dictionary] = []
	if id.begins_with("own:"):
		for track_id: String in playlists.get(id.substr(4), []):
			var t := catalog.get_track(track_id)
			if not t.is_empty():
				out.append(t)
	return out


# What Automatic picks from here now (the jukebox lists it).
func auto_pool() -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for pair: Array in catalog.pool(_auto_context()):
		out.append(pair[0])
	return out


# Where Automatic's choice comes from, in words.
func auto_label() -> String:
	if _cue != "" and str(_context.get("kind", "")) == "match":
		return "Battle"
	return Catalog.describe(_auto_context())


# Whether a playlist chosen in the jukebox is what plays now (not a battle's own music).
func playlist_playing() -> bool:
	return _source.begins_with("list:")


# --- playing ----------------------------------------------------------------

func _process(delta: float) -> void:
	_combat_left = maxf(0.0, _combat_left - delta)
	_finish_loading()
	var wanted := _wanted_source()
	if wanted != _source:
		var into_sting := wanted.begins_with("cue:") and not _cue_loop
		_source = wanted
		if wanted != "" and (_current.is_empty() or into_sting or not _fits(_current)):
			_next(STING_FADE if into_sting else SWITCH_FADE)
	var p := _players[_active]
	if _loads.is_empty() and _source != "" and not paused:
		if _current.is_empty():
			_next(0.5)
		elif _source.begins_with("cue:") and not _cue_loop:
			if not p.playing:
				# The sting's over: the match's own music again.
				_cue = _cue_after
				_cue_loop = true
				_cue_after = ""
		elif not p.playing or p.stream == null or p.stream.get_length() - p.get_playback_position() <= FADE:
			_next(FADE if p.playing else 0.3)
	_update_levels(delta)


# What's picked from now: "list:<playlist>", "cue:<cue>" or "auto:<pool key>";
# "" nothing yet (where we are not said).
func _wanted_source() -> String:
	var kind := str(_context.get("kind", ""))
	var battle := kind == "match" or kind == "battle"
	if mode == "playlist" and not playlist_tracks(playlist).is_empty() and not (battles_keep_music and battle):
		return "list:" + playlist
	if kind == "match":
		# Battlefront's cue; till there is one (or after a sting with none to
		# follow), the city battles' music.
		return "cue:" + _cue if _cue != "" else "auto:" + Catalog.pool_key({"kind": "battle"})
	if _context.is_empty():
		return ""
	return "auto:" + Catalog.pool_key(_auto_context())


func _auto_context() -> Dictionary:
	var context := _context
	if str(context.get("kind", "")) == "match":
		return {"kind": "battle"}
	if _combat_left > 0.0 and str(context.get("kind", "")) in ["world", "town", "cantina", "dungeon"]:
		context = {"kind": "combat", "planet": context.get("planet", "")}
	return context


# Whether a piece belongs to what's picked from now (it plays on if so).
func _fits(track: Dictionary) -> bool:
	if _source.begins_with("cue:"):
		return (catalog.cues.get(_cue, []) as Array).has(track["id"])
	if _source.begins_with("list:"):
		return playlist_tracks(playlist).any(func(t: Dictionary) -> bool: return t["id"] == track["id"])
	if _source.begins_with("auto:"):
		return catalog.pool(_auto_context()).any(func(pair: Array) -> bool: return pair[0]["id"] == track["id"]) \
				and not never_auto.has(track["id"])
	return false


# The next piece, loaded off the main thread (Battlefront's run to 27 MB),
# then faded in over `fade` seconds as the one playing fades out.
func _next(fade: float) -> void:
	var track := _pick()
	if track.is_empty():
		return
	if not _loads.is_empty():
		var last: Dictionary = _loads[_loads.size() - 1]
		if str(last["track"]["id"]) == track["id"] and float(last["fade"]) >= 0.0:
			return
		for job: Dictionary in _loads:
			job["fade"] = -1.0  # (superseded: dropped when it's loaded)
	var holder := {}
	var path: String = track["path"]
	var task := WorkerThreadPool.add_task(func() -> void: holder["stream"] = load_stream(path), false, "music")
	_loads.append({"track": track, "task": task, "holder": holder, "fade": fade})


func _finish_loading() -> void:
	var i := 0
	while i < _loads.size():
		var job: Dictionary = _loads[i]
		if not WorkerThreadPool.is_task_completed(int(job["task"])):
			i += 1
			continue
		WorkerThreadPool.wait_for_task_completion(int(job["task"]))
		_loads.remove_at(i)
		var stream: AudioStream = (job["holder"] as Dictionary).get("stream")
		if stream == null:
			push_warning("music: can't read %s" % job["track"]["path"])
		elif float(job["fade"]) >= 0.0:
			_start(stream, job["track"], float(job["fade"]))


func _start(stream: AudioStream, track: Dictionary, fade: float) -> void:
	var old := _active
	_active = 1 - _active
	var p := _players[_active]
	p.stop()
	p.stream_paused = false
	p.stream = stream
	_gain[_active] = float(track.get("gain_db", 0.0))
	_amp[_active] = 0.0
	_fade(_active, 0.0 if paused else 1.0, fade)
	_fade(old, 0.0, fade)
	p.volume_db = -80.0
	p.play()
	_current = track
	_history.append(track["id"])
	if _history.size() > 50:
		_history.pop_front()
	_recent.append(track["id"])
	if _recent.size() > RECENT:
		_recent.pop_front()
	track_changed.emit(track)


func _fade(i: int, to: float, seconds: float) -> void:
	_amp_to[i] = to
	_amp_rate[i] = 1.0 / maxf(0.05, seconds)


func _update_levels(delta: float) -> void:
	for i in 2:
		var p := _players[i]
		_amp[i] = move_toward(float(_amp[i]), float(_amp_to[i]), float(_amp_rate[i]) * delta)
		if float(_amp[i]) <= 0.0001:
			if i != _active and p.playing:
				p.stop()
			elif i == _active and paused and p.playing and not p.stream_paused:
				p.stream_paused = true
			p.volume_db = -80.0
			continue
		p.volume_db = linear_to_db(float(_amp[i])) + BASE_DB + float(_gain[i]) + clampf(duck, 0.0, 1.0) * DUCK_DB


# The next piece for what's picked from now; {} if there's none.
func _pick() -> Dictionary:
	if _forced != "":
		var forced := catalog.get_track(_forced)
		_forced = ""
		if not forced.is_empty():
			return forced
	var current_id := str(_current.get("id", ""))
	if _source.begins_with("cue:"):
		var ids: Array = catalog.cues.get(_cue, [])
		var choices := ids.filter(func(id: String) -> bool: return id != current_id)
		if choices.is_empty():
			choices = ids
		return catalog.get_track(str(choices[randi() % choices.size()])) if not choices.is_empty() else {}
	if _source.begins_with("list:"):
		var list := playlist_tracks(playlist)
		if list.is_empty():
			return {}
		if not shuffle:
			var at := -1
			for i in list.size():
				if list[i]["id"] == current_id:
					at = i
			return list[(at + 1) % list.size()]
		# Shuffled: each once before any again (and not the one just played first).
		var ids: Array[String] = []
		for t: Dictionary in list:
			ids.append(t["id"])
		_bag.assign(_bag.filter(func(id: String) -> bool: return ids.has(id)))
		if _bag.is_empty():
			_bag = ids.duplicate()
			_bag.shuffle()
			if _bag.size() > 1 and _bag[0] == current_id:
				_bag.append(_bag.pop_front())
		return catalog.get_track(_bag.pop_front())
	if _source.begins_with("auto:"):
		return _pick_weighted(catalog.pool(_auto_context()), current_id)
	return {}


# A piece of the pool by its weight, not one of the last few played (if the
# pool has others), nor one marked never in Automatic.
func _pick_weighted(pool: Array, current_id: String) -> Dictionary:
	var allowed := pool.filter(func(pair: Array) -> bool: return not never_auto.has(pair[0]["id"]))
	if allowed.is_empty():
		return {}
	var fresh := allowed.filter(func(pair: Array) -> bool:
		return pair[0]["id"] != current_id and not _recent.has(pair[0]["id"]))
	if fresh.is_empty():
		fresh = allowed.filter(func(pair: Array) -> bool: return pair[0]["id"] != current_id)
	if fresh.is_empty():
		fresh = allowed
	var total := 0.0
	for pair: Array in fresh:
		total += float(pair[1])
	var roll := randf() * total
	for pair: Array in fresh:
		roll -= float(pair[1])
		if roll <= 0.0:
			return pair[0]
	return fresh[fresh.size() - 1][0]


# A piece's file as a stream (on a worker thread): an MP3 (Galaxies') or a WAV
# (Battlefront's), played once through. null if it can't be read.
static func load_stream(path: String) -> AudioStream:
	var abs_path := ProjectSettings.globalize_path(path)
	if not FileAccess.file_exists(abs_path):
		return null
	if path.ends_with(".mp3"):
		var mp3 := AudioStreamMP3.new()
		mp3.data = FileAccess.get_file_as_bytes(abs_path)
		mp3.loop = false
		return mp3 if not mp3.data.is_empty() else null
	if path.ends_with(".wav"):
		var wav := AudioStreamWAV.load_from_file(abs_path)
		if wav != null:
			wav.loop_mode = AudioStreamWAV.LOOP_DISABLED
		return wav
	return null


# --- kept between runs ------------------------------------------------------

func load_config() -> void:
	var cfg := ConfigFile.new()
	if cfg.load(save_path) != OK:
		return
	mode = str(cfg.get_value("jukebox", "mode", "auto"))
	if mode != "auto" and mode != "playlist":
		mode = "auto"
	playlist = str(cfg.get_value("jukebox", "playlist", ""))
	shuffle = bool(cfg.get_value("jukebox", "shuffle", true))
	battles_keep_music = bool(cfg.get_value("jukebox", "battles_keep_music", true))
	playlists = {}
	var own: Variant = cfg.get_value("jukebox", "playlists", {})
	if own is Dictionary:
		for list_name: Variant in own:
			var ids: Variant = (own as Dictionary)[list_name]
			if ids is Array:
				playlists[str(list_name)] = (ids as Array).map(func(id: Variant) -> String: return str(id))
	never_auto = {}
	for id: Variant in cfg.get_value("jukebox", "never_auto", []):
		never_auto[str(id)] = true
	if mode == "playlist" and playlist_tracks(playlist).is_empty():
		mode = "auto"


func save_config() -> void:
	var cfg := ConfigFile.new()
	cfg.set_value("jukebox", "mode", mode)
	cfg.set_value("jukebox", "playlist", playlist)
	cfg.set_value("jukebox", "shuffle", shuffle)
	cfg.set_value("jukebox", "battles_keep_music", battles_keep_music)
	cfg.set_value("jukebox", "playlists", playlists)
	cfg.set_value("jukebox", "never_auto", never_auto.keys())
	cfg.save(save_path)
