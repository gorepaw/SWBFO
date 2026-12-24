# Battlefront II audio manager: plays exported WAVs from
# res://imported_assets/audio/sounds.json (bf2tool export-audio) on three
# AudioServer buses: SFX, Music, Voice.
#
#   var audio := Bf2Audio.new(root, "res://imported_assets/audio")
#   audio.apply_volumes(settings)
#   audio.play_2d("imp_weap_inf_rifle_fire")
#   audio.play_3d("imp_weap_ord_exp", pos, camera.global_position)
#   audio.queue_vo("imp_off_com_report_captured_commandpost")
#   audio.set_music("imp_dag_amb_start")
extends RefCounted

const WorkerTasks = preload("res://rendering/worker_tasks.gd")
const UiSounds = preload("res://audio/ui_sounds.gd")
const SFX_POOL_3D := 32
const SFX_POOL_2D := 12
const DEDUP_WINDOW := 0.035
const MUSIC_FADE_SECONDS := 1.5
const MAX_VO_QUEUE := 2
# Stand-ins for craft sounds missing from the export or whose WAVs aren't on
# disk (see _resolve): a name's ending, then what may stand in for it, best first.
const FALLBACK_SUFFIXES := [
	["_ptorpedo_fire", ["imp_weap_fly_tiebomber_ptorpedo_fire", "imp_weap_fly_tieinter_ptorpedo_fire",
			"all_weap_fly_awing_missile_fire", "rep_weap_fly_anakinfighter_missle_fire"]],
	["_torpedo_fire", ["imp_weap_fly_tiebomber_ptorpedo_fire", "imp_weap_fly_tieinter_ptorpedo_fire",
			"all_weap_fly_awing_missile_fire", "rep_weap_fly_anakinfighter_missle_fire"]],
	["_missile_fire", ["all_weap_fly_awing_missile_fire", "imp_weap_fly_guided_rocket_fire",
			"rep_weap_fly_anakinfighter_missle_fire"]],
	["_cannon_fire", ["all_weap_fly_ywing_cannon_fire", "all_weap_fly_snowspeeder_cannon_fire",
			"rep_weap_fly_vwing_cannon_fire", "cis_weap_fly_grievousfighter_cannon_fire",
			"rep_weap_fly_gunship_cannon_fire"]],
	["_engine_parameterized", ["all_fly_snowspeeder_engine_parameterized", "all_fly_gunship_engine_parameterized",
			"rep_fly_gunship_engine_parameterized", "imp_fly_tiefighter_engine_parameterized"]],
	# Battlefront II's banks have no sample for this one (the gunships' and
	# the troop transport's guided rockets, their gunner's): a flyer's guided
	# rocket launching, the same ordnance (bug report 217).
	["com_weap_rocket_launcher_fire", ["imp_weap_fly_guided_rocket_fire"]],
]

var _root: Node
var _dir := ""
var _sounds: Dictionary = {}
var _wav_cache: Dictionary = {}  # rel_path -> AudioStreamWAV
var _engine_loops: Dictionary = {}  # an engine clip -> its seamless steady loop
var _loop_tasks: Dictionary = {}    # an engine clip -> [task id, {loop}]: its steady loop being made
var _whole_loops: Dictionary = {}   # an engine clip -> it looped whole (played till its steady loop's made)
var _players_3d: Array[AudioStreamPlayer3D] = []
var _players_3d_age: PackedFloat64Array = PackedFloat64Array()
var _players_2d: Array[AudioStreamPlayer] = []
var _players_2d_idx := 0
var _vo_player: AudioStreamPlayer
var _vo_queue: Array[String] = []
var _music_players: Array[AudioStreamPlayer] = []
var _music_active := 0
var _music_cue := ""
var _music_loop := true
var _music_fade_t := 0.0
var _music_fading := false
var _music_stopping := false
var _pending_layers: Array[Dictionary] = []
var _recent_plays: Dictionary = {}  # name -> elapsed time
var _fallbacks: Dictionary = {}  # missing name -> the sound played for it ("" none)
var _elapsed := 0.0


func _init(root: Node, dir: String) -> void:
	_root = root
	_dir = dir
	_ensure_buses()
	var json_path := dir.path_join("sounds.json")
	if FileAccess.file_exists(json_path):
		var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(json_path))
		if parsed is Dictionary:
			_sounds = parsed.get("sounds", {})
	for i in SFX_POOL_3D:
		var p := AudioStreamPlayer3D.new()
		p.bus = &"SFX"
		p.attenuation_model = AudioStreamPlayer3D.ATTENUATION_INVERSE_DISTANCE
		p.attenuation_filter_cutoff_hz = 20500.0
		_root.add_child(p)
		_players_3d.append(p)
		_players_3d_age.append(-1.0)
	for i in SFX_POOL_2D:
		var p := AudioStreamPlayer.new()
		p.bus = &"SFX"
		_root.add_child(p)
		_players_2d.append(p)
	_vo_player = AudioStreamPlayer.new()
	_vo_player.bus = &"Voice"
	_root.add_child(_vo_player)
	for i in 2:
		var m := AudioStreamPlayer.new()
		m.bus = &"Music"
		m.volume_db = -80.0
		_root.add_child(m)
		_music_players.append(m)


static func _ensure_buses() -> void:
	for bus_name: String in ["SFX", "Music", "Voice"]:
		if AudioServer.get_bus_index(bus_name) < 0:
			var idx := AudioServer.bus_count
			AudioServer.add_bus(idx)
			AudioServer.set_bus_name(idx, bus_name)
			AudioServer.set_bus_send(idx, "Master")


func apply_volumes(settings: RefCounted) -> void:
	if settings == null:
		return
	_set_bus_linear("Master", float(settings.get("master_volume")))
	_set_bus_linear("SFX", float(settings.get("sfx_volume")))
	_set_bus_linear("Music", float(settings.get("music_volume")))
	_set_bus_linear("Voice", float(settings.get("voice_volume")))


static func _set_bus_linear(bus_name: String, value: float) -> void:
	var idx := AudioServer.get_bus_index(bus_name)
	if idx < 0:
		return
	var v := clampf(value, 0.0, 1.0)
	AudioServer.set_bus_mute(idx, v <= 0.001)
	AudioServer.set_bus_volume_db(idx, linear_to_db(maxf(v, 0.0001)))


func has_sound(sound_name: String) -> bool:
	return _resolve(sound_name) != ""


# A sound's name as exported, or, for a craft's weapon or engine the export
# hasn't got (the X-wing's cannons and torpedoes, its engine: their space
# sound banks aren't read yet), the nearest one it has: the same kind of
# sound from a craft of its side, then any side. "" if none.
func _resolve(sound_name: String) -> String:
	var key := sound_name.to_lower()
	if key == "":
		return key
	if _fallbacks.has(key):
		return _fallbacks[key]
	var found := ""
	# (A name sounds.json lists whose WAVs aren't on disk is as good as missing:
	# the Vulture's cannon and torpedo, the TIE's and X-wing's cannons were
	# silent, bug report 155.)
	if _sounds.has(key) and _on_disk(_sounds[key]):
		found = key
	else:
		for pair: Array in FALLBACK_SUFFIXES:
			if key.ends_with(pair[0]):
				var side := key.get_slice("_", 0)
				for candidate: String in pair[1]:
					if candidate.begins_with(side + "_") and _sounds.has(candidate) and _on_disk(_sounds[candidate]):
						found = candidate
						break
				if found == "":
					for candidate: String in pair[1]:
						if _sounds.has(candidate) and _on_disk(_sounds[candidate]):
							found = candidate
							break
				break
	_fallbacks[key] = found
	return found


# Whether any of a sound's clips (or its layers') has its WAV on disk.
func _on_disk(spec: Dictionary) -> bool:
	for c: Dictionary in spec.get("clips", []):
		var file := str(c.get("file", ""))
		if _wav_cache.has(file) or FileAccess.file_exists(ProjectSettings.globalize_path(_dir.path_join(file))):
			return true
	for layer: Dictionary in spec.get("layers", []):
		if _on_disk(layer):
			return true
	return false


func play_2d(sound_name: String, volume_scale := 1.0) -> void:
	var key := _resolve(sound_name)
	if key == "":
		return
	var spec: Dictionary = _sounds[key]
	if str(spec.get("kind", "")) == "layered":
		_play_layered(spec, false, Vector3.ZERO, Vector3.ZERO, volume_scale)
		return
	if not _allow_play(key, spec):
		return
	var stream := _pick_stream(spec, true)
	if stream == null:
		return
	var player := _next_2d_player()
	if player == null:
		return
	player.stream = stream
	player.volume_db = _gain_to_db(spec, volume_scale)
	player.pitch_scale = _random_pitch(spec)
	player.play()


func play_3d(sound_name: String, pos: Vector3, camera_pos: Vector3, volume_scale := 1.0) -> void:
	var key := _resolve(sound_name)
	if key == "":
		return
	var spec: Dictionary = _sounds[key]
	if str(spec.get("kind", "")) == "layered":
		_play_layered(spec, true, pos, camera_pos, volume_scale)
		return
	if not bool(spec.get("mode_3d", true)):
		play_2d(key, volume_scale)
		return
	var max_dist := maxf(20.0, float(spec.get("max_distance", 100.0)))
	if pos.distance_squared_to(camera_pos) > max_dist * max_dist:
		return
	if not _allow_play(key, spec):
		return
	var stream := _pick_stream(spec, true)
	if stream == null:
		return
	var player := _acquire_3d_player(pos, camera_pos)
	if player == null:
		return
	player.stream = stream
	player.global_position = pos
	player.unit_size = maxf(2.0, float(spec.get("min_distance", 10.0)) * 0.6)
	player.max_distance = max_dist
	player.volume_db = _gain_to_db(spec, volume_scale)
	player.pitch_scale = _random_pitch(spec)
	player.play()


# A WAV file of the game's own (res:// path: a Galaxies sample under
# imported_assets/audio/swg), played once at `pos`. Nothing if it's missing.
func play_file_3d(path: String, pos: Vector3, camera_pos: Vector3, volume_db := 0.0, max_dist := 40.0) -> void:
	if pos.distance_squared_to(camera_pos) > max_dist * max_dist:
		return
	var stream: AudioStreamWAV = _wav_cache.get(path)
	if stream == null:
		var abs_path := ProjectSettings.globalize_path(path)
		if not FileAccess.file_exists(abs_path):
			return
		stream = AudioStreamWAV.load_from_file(abs_path)
		if stream == null:
			return
		_wav_cache[path] = stream
	var player := _acquire_3d_player(pos, camera_pos)
	if player == null:
		return
	player.stream = stream
	player.global_position = pos
	player.unit_size = 4.0
	player.max_distance = max_dist
	player.volume_db = volume_db
	player.pitch_scale = randf_range(0.95, 1.05)
	player.play()


# The same, played flat (the interface's sounds: game/audio/ui_sounds.gd).
func play_file_2d(path: String, volume_db := 0.0) -> void:
	var stream := _file_stream(path)
	if stream == null:
		return
	var player := _next_2d_player()
	if player == null:
		return
	player.stream = stream
	player.volume_db = volume_db
	player.pitch_scale = 1.0
	player.play()


func _file_stream(path: String) -> AudioStreamWAV:
	if _wav_cache.has(path):
		return _wav_cache[path]
	var stream: AudioStreamWAV = null
	var abs_path := ProjectSettings.globalize_path(path)
	if FileAccess.file_exists(abs_path):
		stream = AudioStreamWAV.load_from_file(abs_path)
	_wav_cache[path] = stream  # (a missing one is looked for once)
	return stream


func queue_vo(sound_name: String, urgent := false) -> void:
	var key := sound_name.to_lower()
	if key == "" or not _sounds.has(key):
		return
	if urgent:
		_vo_queue.clear()
		_vo_player.stop()
		_play_vo_now(key)
		return
	if _vo_queue.has(key):
		return
	if _vo_queue.size() >= MAX_VO_QUEUE:
		return
	if not _vo_player.playing and _vo_queue.is_empty():
		_play_vo_now(key)
	else:
		_vo_queue.append(key)


func set_music(cue_name: String, loop := true) -> void:
	var key := cue_name.to_lower()
	if key == "" or not _sounds.has(key):
		return
	if key == _music_cue and not _music_stopping:
		return
	_music_cue = key
	_music_loop = loop
	_music_stopping = false
	_start_music_clip(key)


func stop_music(fade := MUSIC_FADE_SECONDS) -> void:
	if _music_cue == "" and not _music_players[0].playing and not _music_players[1].playing:
		return
	_music_cue = ""
	_music_stopping = true
	_music_fading = true
	_music_fade_t = 0.0 if fade <= 0.0 else 0.001
	if fade <= 0.0:
		for m in _music_players:
			m.stop()
			m.volume_db = -80.0
		_music_fading = false
		_music_stopping = false


func update(delta: float, camera_pos: Vector3) -> void:
	_elapsed += delta
	# Delayed layered sub-sounds
	for i in range(_pending_layers.size() - 1, -1, -1):
		var item: Dictionary = _pending_layers[i]
		item["delay"] = float(item["delay"]) - delta
		if float(item["delay"]) <= 0.0:
			var layer: Dictionary = item["layer"]
			if bool(item["is_3d"]):
				_play_layer_3d(layer, item["pos"], camera_pos, float(item["volume"]))
			else:
				_play_layer_2d(layer, float(item["volume"]))
			_pending_layers.remove_at(i)
	# Voice-over queue
	if not _vo_player.playing and not _vo_queue.is_empty():
		var next_vo: String = _vo_queue.pop_front()
		_play_vo_now(next_vo)
	# Music crossfade & track chaining
	if _music_fading:
		_music_fade_t = minf(1.0, _music_fade_t + delta / MUSIC_FADE_SECONDS)
		var curr := _music_players[_music_active]
		var prev := _music_players[1 - _music_active]
		if _music_stopping:
			curr.volume_db = lerpf(0.0, -80.0, _music_fade_t)
			prev.volume_db = -80.0
			if _music_fade_t >= 1.0:
				curr.stop()
				prev.stop()
				_music_fading = false
				_music_stopping = false
		else:
			var target_db := _gain_to_db(_sounds.get(_music_cue, {}), 1.0)
			curr.volume_db = lerpf(-40.0, target_db, _music_fade_t)
			prev.volume_db = lerpf(target_db, -80.0, _music_fade_t)
			if _music_fade_t >= 1.0:
				prev.stop()
				_music_fading = false
	elif _music_cue != "" and _music_loop and not _music_players[_music_active].playing:
		_start_music_clip(_music_cue)


func clear() -> void:
	_pending_layers.clear()
	_vo_queue.clear()
	_recent_plays.clear()
	_vo_player.stop()
	for p in _players_3d:
		p.stop()
	for p in _players_2d:
		p.stop()
	stop_music(0.5)


func dispose() -> void:
	# A click queued this frame (UiSounds plays at the frame's end) mustn't
	# reach players freed here: Exit to Title disposes the game's audio in
	# the click's own frame.
	UiSounds.forget(self)
	clear()
	for p in _players_3d:
		if is_instance_valid(p):
			p.queue_free()
	_players_3d.clear()
	for p in _players_2d:
		if is_instance_valid(p):
			p.queue_free()
	_players_2d.clear()
	if is_instance_valid(_vo_player):
		_vo_player.queue_free()
	for m in _music_players:
		if is_instance_valid(m):
			m.queue_free()
	_music_players.clear()
	_wav_cache.clear()


# --- loops -------------------------------------------------------------------

# A sound looped from `node` (a lightsaber's hum) until the player returned
# is freed; null if there's no such sound.
func start_loop(sound_name: String, node: Node3D, volume_scale := 1.0) -> AudioStreamPlayer3D:
	var key := _resolve(sound_name)
	if key == "" or node == null:
		return null
	var spec: Dictionary = _sounds[key]
	var stream := _pick_stream(spec, true)
	if stream == null:
		return null
	if stream.loop_mode != AudioStreamWAV.LOOP_FORWARD:
		stream.loop_mode = AudioStreamWAV.LOOP_FORWARD
		stream.loop_begin = 0
		stream.loop_end = int(stream.get_length() * stream.mix_rate)
	var p := AudioStreamPlayer3D.new()
	p.bus = &"SFX"
	p.stream = stream
	p.attenuation_model = AudioStreamPlayer3D.ATTENUATION_INVERSE_DISTANCE
	p.unit_size = maxf(1.0, float(spec.get("min_distance", 10.0)) * 0.3)
	p.max_distance = maxf(10.0, float(spec.get("max_distance", 40.0)))
	p.volume_db = _gain_to_db(spec, volume_scale)
	node.add_child(p)
	p.play(randf() * stream.get_length())  # (sabers side by side don't beat)
	return p


# --- engines -------------------------------------------------------------------

# A vehicle's engine (export-audio's "engine" sounds, Battlefront's
# SoundParameterized): its loops, played from `node`, until stop_engine().
# {} if there's no such engine.
func start_engine(sound_name: String, node: Node3D) -> Dictionary:
	var spec: Dictionary = _sounds.get(_resolve(sound_name), {})
	if str(spec.get("kind", "")) != "engine":
		return {}
	var layers := []
	for layer: Dictionary in spec.get("layers", []):
		var clip := _pick_stream(layer, true)
		if clip == null:
			continue
		var stream := _steady(clip)
		var entry := {"layer": layer}
		if stream == null:
			stream = _whole_loop(clip)
			entry["pending"] = clip
		var p := AudioStreamPlayer3D.new()
		p.bus = &"SFX"
		p.stream = stream
		p.attenuation_model = AudioStreamPlayer3D.ATTENUATION_INVERSE_DISTANCE
		p.unit_size = maxf(2.0, float(layer.get("min_distance", 10.0)) * 0.6)
		p.max_distance = maxf(20.0, float(layer.get("max_distance", 100.0)))
		p.volume_db = -80.0
		node.add_child(p)
		p.play(randf() * stream.get_length())  # (engines side by side don't beat)
		entry["player"] = p
		layers.append(entry)
	return {"layers": layers} if not layers.is_empty() else {}


# An engine clip's steady loop (steady_loop): made already, else made on a
# worker thread, null till it's done (bug report 99: made on the spot, each
# new engine clip held the frame some hundreds of ms, as a city battle's
# turrets and ships came into hearing).
func _steady(clip: AudioStreamWAV) -> AudioStreamWAV:
	var made: AudioStreamWAV = _engine_loops.get(clip)
	if made != null:
		return made
	# One made at a time (a town's worth at once held up the rest of the
	# game); the others wait, asked for again each frame.
	for other: AudioStreamWAV in _loop_tasks.keys():
		var pending: Array = _loop_tasks[other]
		if WorkerThreadPool.is_task_completed(int(pending[0])):
			WorkerThreadPool.wait_for_task_completion(int(pending[0]))
			_loop_tasks.erase(other)
			var loop: AudioStreamWAV = (pending[1] as Dictionary).get("loop")
			_engine_loops[other] = loop if loop != null else _whole_loop(other)
	made = _engine_loops.get(clip)
	if made != null or not _loop_tasks.is_empty():
		return made
	var holder := {}
	var task := WorkerThreadPool.add_task(func() -> void: holder["loop"] = steady_loop(clip), false, "engine loop")
	_loop_tasks[clip] = [task, holder]
	return null


# The clip looped whole (what steady_loop gives a clip it can't read).
func _whole_loop(clip: AudioStreamWAV) -> AudioStreamWAV:
	var whole: AudioStreamWAV = _whole_loops.get(clip)
	if whole == null:
		whole = clip.duplicate() as AudioStreamWAV
		whole.loop_mode = AudioStreamWAV.LOOP_FORWARD
		whole.loop_begin = 0
		whole.loop_end = clip.data.size() / (4 if clip.stereo else 2) if clip.format == AudioStreamWAV.FORMAT_16_BITS \
				else clip.data.size() / (2 if clip.stereo else 1)
		_whole_loops[clip] = whole
	return whole


# (The steady loops being made are waited for: a task is never left running.)
func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE:
		for pending: Array in _loop_tasks.values():
			WorkerTasks.finish(int(pending[0]))
		_loop_tasks.clear()


# Each layer's pitch and gain from the vehicle's state, `parameters`: speed
# (forward, of its top speed), acceleration (-1..1), turn_on_time and
# turn_off_time (seconds), health (0..1). Each of a layer's graphs scales its
# pitch or gain by its value at that parameter. ASSUMPTION: gain stays at or
# under 1 (one AT-ST layer's graph reaches 8).
func update_engine(engine: Dictionary, parameters: Dictionary) -> void:
	for entry: Dictionary in engine.get("layers", []):
		var p: AudioStreamPlayer3D = entry["player"]
		if not is_instance_valid(p):
			continue
		if entry.has("pending"):
			# Its steady loop made: that in place of the clip looped whole.
			var steady := _steady(entry["pending"])
			if steady != null:
				entry.erase("pending")
				p.stream = steady
				p.play(randf() * steady.get_length())
		var layer: Dictionary = entry["layer"]
		var gain := float(layer.get("gain", 1.0))
		var pitch := float(layer.get("pitch", 1.0))
		for control: Dictionary in layer.get("controls", []):
			var parameter := str(control.get("parameter", ""))
			if not parameters.has(parameter):
				continue
			var y := _graph(control.get("points", []), float(parameters[parameter]))
			if str(control.get("target", "")) == "gain":
				gain *= y
			else:
				pitch *= y
		p.volume_db = linear_to_db(clampf(gain, 0.0001, 1.0))
		p.pitch_scale = clampf(pitch, 0.1, 4.0)


# An engine clip as a loop that holds one tone. Battlefront's engine clips are
# cut from a run and swell or fade at their ends, so looping one whole replays
# that swell every few seconds, as if the engine were revving up again and
# again. This takes the clip's steadiest stretch (the least change in loudness,
# at least 60% of it, unless it pulses) and crossfades its tail into its head (equal power, 0.3 s
# at most) so the seam is no step in loudness. A clip it can't read (not 16-bit
# mono, or very short) loops whole.
static func steady_loop(clip: AudioStreamWAV) -> AudioStreamWAV:
	var out := AudioStreamWAV.new()
	out.format = clip.format
	out.mix_rate = clip.mix_rate
	out.stereo = clip.stereo
	out.data = clip.data
	out.loop_mode = AudioStreamWAV.LOOP_FORWARD
	out.loop_begin = 0
	var n := clip.data.size() / 2
	out.loop_end = n
	var rate := clip.mix_rate
	if clip.format != AudioStreamWAV.FORMAT_16_BITS or clip.stereo or n < rate / 2:
		return out
	var win := maxi(1, rate / 20)  # 50 ms
	var count := n / win
	var level := PackedFloat64Array()  # each window's RMS
	for w in count:
		var sum := 0.0
		for i in range(w * win, (w + 1) * win):
			var v := float(clip.data.decode_s16(i * 2))
			sum += v * v
		level.append(sqrt(sum / win))
	var cum := PackedFloat64Array([0.0])
	var cum2 := PackedFloat64Array([0.0])
	for w in count:
		cum.append(cum[w] + level[w])
		cum2.append(cum2[w] + level[w] * level[w])
	var least := maxi(2, int(count * 0.6))
	var best_from := 0
	var best_to := count
	var best_score := INF
	for from in range(0, count - least + 1):
		for to in range(from + least, count + 1):
			var span := float(to - from)
			var mean := (cum[to] - cum[from]) / span
			if mean < 1.0:
				continue
			var variance := maxf(0.0, (cum2[to] - cum2[from]) / span - mean * mean)
			var score := sqrt(variance) / mean + 0.15 * (1.0 - span / count)  # (longer is better)
			if score < best_score:
				best_score = score
				best_from = from
				best_to = to
	if best_score > 0.6:  # (a pulsing clip, not a sustained tone: its whole run is its rhythm)
		best_from = 0
		best_to = count
	var start := best_from * win
	var seg := (best_to - best_from) * win
	var fade := mini(int(rate * 0.3), seg / 4)
	var total := seg - fade
	var bytes := PackedByteArray()
	bytes.resize(total * 2)
	for i in total:
		var v := float(clip.data.decode_s16((start + i) * 2))
		if i < fade:
			var t := (i + 0.5) / fade
			var tail := float(clip.data.decode_s16((start + seg - fade + i) * 2))
			v = tail * cos(t * PI * 0.5) + v * sin(t * PI * 0.5)
		bytes.encode_s16(i * 2, clampi(roundi(v), -32768, 32767))
	out.data = bytes
	out.loop_end = total
	return out


func stop_engine(engine: Dictionary) -> void:
	for entry: Dictionary in engine.get("layers", []):
		var p: AudioStreamPlayer3D = entry["player"]
		if is_instance_valid(p):
			p.queue_free()
	engine.clear()


# A graph's value at x: straight between its points, level past its ends.
static func _graph(points: Array, x: float) -> float:
	if points.is_empty():
		return 1.0
	if x <= float(points[0][0]):
		return float(points[0][1])
	for i in range(1, points.size()):
		var x1 := float(points[i][0])
		if x <= x1:
			var x0 := float(points[i - 1][0])
			var t := (x - x0) / maxf(1e-6, x1 - x0)
			return lerpf(float(points[i - 1][1]), float(points[i][1]), t)
	return float(points[points.size() - 1][1])


func _play_layered(spec: Dictionary, is_3d: bool, pos: Vector3, camera_pos: Vector3, volume_scale: float) -> void:
	for layer: Dictionary in spec.get("layers", []):
		var delay := float(layer.get("delay", 0.0))
		if delay > 0.001:
			_pending_layers.append({"delay": delay, "layer": layer, "is_3d": is_3d,
					"pos": pos, "volume": volume_scale})
		elif is_3d:
			_play_layer_3d(layer, pos, camera_pos, volume_scale)
		else:
			_play_layer_2d(layer, volume_scale)


func _play_layer_2d(layer: Dictionary, volume_scale: float) -> void:
	var stream := _pick_stream(layer, true)
	if stream == null:
		return
	var p := _next_2d_player()
	if p == null:
		return
	p.stream = stream
	p.volume_db = _gain_to_db(layer, volume_scale)
	p.pitch_scale = _random_pitch(layer)
	p.play()


func _play_layer_3d(layer: Dictionary, pos: Vector3, camera_pos: Vector3, volume_scale: float) -> void:
	if not bool(layer.get("mode_3d", true)):
		_play_layer_2d(layer, volume_scale)
		return
	var max_dist := maxf(20.0, float(layer.get("max_distance", 100.0)))
	if pos.distance_squared_to(camera_pos) > max_dist * max_dist:
		return
	var stream := _pick_stream(layer, true)
	if stream == null:
		return
	var p := _acquire_3d_player(pos, camera_pos)
	if p == null:
		return
	p.stream = stream
	p.global_position = pos
	p.unit_size = maxf(2.0, float(layer.get("min_distance", 10.0)) * 0.6)
	p.max_distance = max_dist
	p.volume_db = _gain_to_db(layer, volume_scale)
	p.pitch_scale = _random_pitch(layer)
	p.play()


func _play_vo_now(key: String) -> void:
	var spec: Dictionary = _sounds.get(key, {})
	if spec.is_empty():
		return
	var stream := _pick_stream(spec, true)
	if stream == null:
		return
	_vo_player.stream = stream
	_vo_player.volume_db = _gain_to_db(spec, 1.0)
	_vo_player.pitch_scale = 1.0
	_vo_player.play()


func _start_music_clip(key: String) -> void:
	var spec: Dictionary = _sounds.get(key, {})
	if spec.is_empty():
		return
	var stream := _pick_stream(spec, false)
	if stream == null:
		return
	var next_idx := 1 - _music_active
	var next_p := _music_players[next_idx]
	next_p.stream = stream
	next_p.volume_db = -40.0
	next_p.play()
	_music_active = next_idx
	_music_fading = true
	_music_fade_t = 0.0


func _allow_play(key: String, spec: Dictionary) -> bool:
	var prob := float(spec.get("play_probability", 1.0))
	if prob < 1.0 and randf() > prob:
		return false
	var last := float(_recent_plays.get(key, -1.0))
	if last >= 0.0 and _elapsed - last < DEDUP_WINDOW:
		return false
	_recent_plays[key] = _elapsed
	return true


# null once disposed (no players left). The pool must never be indexed or
# wrapped empty: `% 0` on ints is an integer divide-by-zero that kills the
# release build outright (its GDScript VM skips the zero check the editor's
# makes: Exit to Title crashed to the desktop on it, 2026.12.23.3).
func _next_2d_player() -> AudioStreamPlayer:
	if _players_2d.is_empty():
		return null
	for p in _players_2d:
		if not p.playing:
			return p
	var p := _players_2d[_players_2d_idx]
	_players_2d_idx = (_players_2d_idx + 1) % _players_2d.size()
	return p


# null once disposed (no players left).
func _acquire_3d_player(pos: Vector3, camera_pos: Vector3) -> AudioStreamPlayer3D:
	if _players_3d.is_empty():
		return null
	for i in _players_3d.size():
		if not _players_3d[i].playing:
			_players_3d_age[i] = _elapsed
			return _players_3d[i]
	# Voice stealing: replace farthest from camera (tie-break oldest).
	var best_idx := 0
	var best_score := -1.0
	for i in _players_3d.size():
		var dist2 := _players_3d[i].global_position.distance_squared_to(camera_pos)
		var age := _elapsed - _players_3d_age[i]
		var score := dist2 + age * 100.0
		if score > best_score:
			best_score = score
			best_idx = i
	_players_3d_age[best_idx] = _elapsed
	return _players_3d[best_idx]


func _pick_stream(spec: Dictionary, cache: bool) -> AudioStreamWAV:
	var clips: Array = spec.get("clips", [])
	if clips.is_empty():
		return null
	var total := 0.0
	for c: Dictionary in clips:
		total += maxf(0.01, float(c.get("weight", 1.0)))
	var pick := randf() * total
	var chosen := str(clips[0]["file"])
	for c: Dictionary in clips:
		pick -= maxf(0.01, float(c.get("weight", 1.0)))
		if pick <= 0.0:
			chosen = str(c["file"])
			break
	if cache and _wav_cache.has(chosen):
		return _wav_cache[chosen]
	var abs_path := ProjectSettings.globalize_path(_dir.path_join(chosen))
	if not FileAccess.file_exists(abs_path):
		return null
	var wav := AudioStreamWAV.load_from_file(abs_path)
	if wav != null and cache:
		_wav_cache[chosen] = wav
	return wav


static func _gain_to_db(spec: Dictionary, volume_scale: float) -> float:
	var gain := float(spec.get("gain", 1.0))
	var dev := float(spec.get("gain_dev", 0.0))
	if dev > 0.0:
		gain += randf_range(-dev, dev)
	return linear_to_db(clampf(gain * volume_scale, 0.001, 2.0))


static func _random_pitch(spec: Dictionary) -> float:
	var pitch := float(spec.get("pitch", 1.0))
	var dev := float(spec.get("pitch_dev", 0.0))
	if dev > 0.0:
		pitch += randf_range(-dev, dev)
	return clampf(pitch, 0.25, 4.0)
