# Planetary weather (Stage 11): what falls or blows on a battlefield by its
# planet, as Battlefront's own maps have it (their world effects' Precipitation
# and Wind, bf2tool export-effects: effects/weather/<map>.json): Kamino's
# storm (its rain streaks, splashing on the ground in its rain-splash effect,
# a darker sky, lightning and thunder), Hoth's snow, Mygeeto's silt,
# Mustafar's embers, Felucia's pollen, each in its own texture, color, pace
# and wind. Dagobah and Geonosis have none (Battlefront's don't). Particles
# fall in a box that follows the camera; the ambience (rain hiss, wind,
# thunder) is made here from noise. Looks only: it changes nothing in play.
extends RefCounted

# Per planet code (a Battlefront map's first three letters, or "swg_tat"
# for Galaxies' Tatooine): the kind of weather and how it looks.
const PROFILES := {
	"kam": {"kind": "rain", "amount": 9000, "fall": 22.0, "wind": Vector3(2.5, 0, 1.0), "fog": 0.0035,
			"fog_color": Color(0.42, 0.47, 0.55), "dim": 0.62, "lightning": true, "hiss": 0.55},
	"fel": {"kind": "mist", "amount": 900, "fall": -0.15, "wind": Vector3(0.3, 0, 0.1), "fog": 0.006,
			"fog_color": Color(0.55, 0.62, 0.5), "dim": 0.95, "lightning": false, "hiss": 0.0},
	# Tatooine ("tat", "swg_tat") has no weather: the blowing sand was cut.
	"hot": {"kind": "snow", "amount": 4500, "fall": 2.2, "wind": Vector3(6.0, 0, 2.5), "fog": 0.0026,
			"fog_color": Color(0.82, 0.86, 0.92), "dim": 0.95, "lightning": false, "hiss": 0.3},
	"myg": {"kind": "snow", "amount": 1800, "fall": 1.6, "wind": Vector3(2.0, 0, 1.0), "fog": 0.0012,
			"fog_color": Color(0.7, 0.76, 0.85), "dim": 0.95, "lightning": false, "hiss": 0.12},
	"mus": {"kind": "ash", "amount": 2400, "fall": 0.5, "wind": Vector3(1.0, 0, 0.5), "fog": 0.0018,
			"fog_color": Color(0.45, 0.25, 0.18), "dim": 0.9, "lightning": false, "hiss": 0.08},
}

const BOX := Vector3(46, 26, 46)  # m: where particles live, centered on the camera
var _box := BOX  # (a Battlefront map's: as far round the camera as its Range)
const BF2_WEATHER := "res://imported_assets/effects/weather/"
const BF2_TEXTURES := "res://imported_assets/effects/textures/"
const BF2_DENSITY := 40.0     # particles in the box per unit of a map's ParticleDensity (ASSUMPTION: by eye)
const BF2_QUAD_SCALE := 7.0   # a quad's size per unit of its ParticleSize (ASSUMPTION: by eye; theirs are tiny)
var _host: Node               # the game (its effects player and ground, for the rain's splashes)
var _splashes := 0.0          # splashes owed

var _root: Node3D
var _particles: Array[GPUParticles3D] = []
var _profile := {}
var _sun: DirectionalLight3D
var _sun_energy := 1.0
var _environment: Environment
var _flash := 0.0
var _next_flash := 8.0
var _thunder_in := -1.0
var _rumble := 0.0
var _player: AudioStreamPlayer
var _playback: AudioStreamGeneratorPlayback
var _noise_state := [0.0, 0.0, 0.0]
var _gust := 0.0
var _rng := RandomNumberGenerator.new()


# The planet code of a bake: a Battlefront map's ("kam1" -> "kam"), or
# Galaxies' Tatooine.
static func planet_of(bake: String, is_bf2: bool) -> String:
	var name := bake.get_file().to_lower()
	if is_bf2:
		return name.substr(0, 3)
	return "swg_tat" if name.contains("tatooine") or name.contains("tat") else ""


static func has_weather(planet: String) -> bool:
	return PROFILES.has(planet)


func setup(parent: Node3D, planet: String, environment: Environment, sun: DirectionalLight3D,
		audio_parent: Node = null, headless := false) -> void:
	clear()
	if not PROFILES.has(planet) or parent == null:
		return
	_profile = _with_bf2(PROFILES[planet], planet)
	_box = BOX
	if _profile.has("bf2"):
		var reach := float(_profile.get("range", 15.0))
		_box = Vector3(reach * 2.0, minf(BOX.y, reach * 1.6), reach * 2.0)
	_host = audio_parent
	_environment = environment
	_sun = sun
	_root = Node3D.new()
	_root.name = "Weather"
	parent.add_child(_root)
	if headless:
		return  # no particles or sound to see or hear
	# The sky: overcast, closer fog.
	if _environment != null and float(_profile["fog"]) > 0.0:
		_environment.fog_enabled = true
		_environment.fog_mode = Environment.FOG_MODE_EXPONENTIAL
		_environment.fog_density = maxf(_environment.fog_density, float(_profile["fog"]))
		_environment.fog_light_color = _profile["fog_color"]
	if _sun != null:
		_sun.light_energy *= float(_profile["dim"])
		_sun_energy = _sun.light_energy
	_add_particles()
	if audio_parent != null and float(_profile["hiss"]) > 0.0:
		_add_ambience(audio_parent)


# A planet's profile with its Battlefront map's own weather over it, if
# exported: what falls (streaks: rain; quads: its texture), how much, its
# color and alpha, how fast (below 0, it rises), and the wind.
static func _with_bf2(profile: Dictionary, planet: String) -> Dictionary:
	var file := ""
	for f in DirAccess.get_files_at(BF2_WEATHER):
		if f.begins_with(planet) and f.ends_with(".json"):
			file = f
			break
	if file == "":
		return profile
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(BF2_WEATHER + file))
	if not parsed is Dictionary:
		return profile
	var out := profile.duplicate()
	var rain: Dictionary = (parsed as Dictionary).get("precipitation", {})
	if not rain.is_empty():
		var first := func(key: String, fallback: float) -> float:
			var v: Array = rain.get(key, [])
			return float(v[0]) if not v.is_empty() else fallback
		var color: Array = rain.get("color", [255, 255, 255])
		var alpha: Array = rain.get("alpha", [0.4, 0.4])
		out["bf2"] = rain
		out["kind"] = "rain" if str(rain.get("type", "")) == "streaks" else "bf2_quads"
		out["amount"] = int(first.call("density", 100.0) * BF2_DENSITY)
		out["fall"] = first.call("velocity", 2.0)
		out["color"] = Color(float(color[0]) / 255.0, float(color[1]) / 255.0, float(color[2]) / 255.0,
				(float(alpha[0]) + float(alpha[alpha.size() - 1])) * 0.5)
		out["size"] = first.call("size", 0.02)
		out["streak"] = first.call("streak_length", 1.0)
		out["range"] = first.call("range", 15.0)
	var wind: Array = ((parsed as Dictionary).get("wind", {}) as Dictionary).get("velocity", [])
	if wind.size() >= 2:
		out["wind"] = Vector3(float(wind[0]), 0, float(wind[1]))
	return out


func clear() -> void:
	if _root != null and is_instance_valid(_root):
		_root.queue_free()
	if _player != null and is_instance_valid(_player):
		_player.queue_free()
	_root = null
	_player = null
	_playback = null
	_particles.clear()
	_profile = {}


func _add_particles() -> void:
	var kind := str(_profile["kind"])
	var layers := 2 if kind in ["rain", "snow"] else 1
	for layer in layers:
		var particles := GPUParticles3D.new()
		particles.amount = int(_profile["amount"]) / layers
		particles.local_coords = false
		particles.lifetime = _box.y / maxf(1.0, absf(float(_profile["fall"]))) if kind in ["rain", "snow"] else 6.0
		if kind == "bf2_quads":
			particles.lifetime = clampf(_box.y / maxf(0.5, absf(float(_profile["fall"]))), 4.0, 12.0)
		particles.preprocess = particles.lifetime
		particles.visibility_aabb = AABB(-_box, _box * 2)
		particles.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		var process := ParticleProcessMaterial.new()
		process.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
		process.emission_box_extents = Vector3(_box.x * 0.5, _box.y * 0.5, _box.z * 0.5)
		var wind: Vector3 = _profile["wind"]
		var fall := float(_profile["fall"]) * (1.0 + 0.25 * layer)
		var velocity := wind + Vector3.DOWN * fall
		process.direction = velocity.normalized() if velocity.length() > 0.01 else Vector3.DOWN
		process.spread = 4.0 if kind == "rain" else 20.0
		if kind == "bf2_quads":
			# Drifting as Battlefront's do: slowly, every which way, turning.
			process.spread = 60.0
			process.initial_velocity_min = maxf(0.2, velocity.length() * 0.5)
			process.initial_velocity_max = maxf(0.6, velocity.length() * 1.5)
			process.angle_min = 0.0
			process.angle_max = 360.0
			process.turbulence_enabled = true
			process.turbulence_noise_strength = 0.4
		process.initial_velocity_min = velocity.length() * 0.85
		process.initial_velocity_max = velocity.length() * 1.15
		process.gravity = Vector3.ZERO
		match kind:
			"ash":
				# Embers drift up and glow; ash flakes tumble down.
				process.gravity = Vector3(0, 0.25, 0)
				process.turbulence_enabled = true
				process.turbulence_noise_strength = 0.6
			"snow", "sand", "mist":
				process.turbulence_enabled = true
				process.turbulence_noise_strength = 0.35 if kind == "snow" else 0.8
		particles.process_material = process
		particles.draw_pass_1 = _particle_mesh(kind)
		particles.position = Vector3.ZERO
		_root.add_child(particles)
		_particles.append(particles)


func _particle_mesh(kind: String) -> Mesh:
	var quad := QuadMesh.new()
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.vertex_color_use_as_albedo = true
	material.billboard_mode = BaseMaterial3D.BILLBOARD_PARTICLES
	match kind:
		"rain":
			quad.size = Vector2(0.012, 0.55)
			material.billboard_mode = BaseMaterial3D.BILLBOARD_FIXED_Y
			material.albedo_color = Color(0.72, 0.78, 0.88, 0.35)
			if _profile.has("bf2"):
				quad.size = Vector2(float(_profile["size"]), 0.55 * float(_profile["streak"]))
				material.albedo_color = _profile["color"]
		"bf2_quads":
			var size := float(_profile["size"]) * BF2_QUAD_SCALE
			quad.size = Vector2(size, size)
			material.albedo_color = _profile["color"]
			var image := Image.new()
			var tex := str((_profile["bf2"] as Dictionary).get("texture", ""))
			var bytes := FileAccess.get_file_as_bytes(BF2_TEXTURES + tex + ".png")
			if tex != "" and not bytes.is_empty() and image.load_png_from_buffer(bytes) == OK:
				material.albedo_texture = ImageTexture.create_from_image(image)
		"snow":
			quad.size = Vector2(0.06, 0.06)
			material.albedo_color = Color(1, 1, 1, 0.85)
		"sand":
			quad.size = Vector2(0.04, 0.04)
			material.albedo_color = Color(0.82, 0.66, 0.45, 0.55)
		"ash":
			quad.size = Vector2(0.05, 0.05)
			material.albedo_color = Color(1.0, 0.45, 0.12, 0.9)
			material.emission_enabled = true
			material.emission = Color(1.0, 0.35, 0.08)
			material.emission_energy_multiplier = 2.0
		_:  # mist: big soft motes
			quad.size = Vector2(2.5, 2.5)
			material.albedo_color = Color(0.85, 0.9, 0.85, 0.06)
	quad.material = material
	return quad


func _add_ambience(parent: Node) -> void:
	var stream := AudioStreamGenerator.new()
	stream.mix_rate = 22050.0
	stream.buffer_length = 0.25
	_player = AudioStreamPlayer.new()
	_player.stream = stream
	_player.volume_db = linear_to_db(float(_profile["hiss"]))
	_player.bus = "Master"
	parent.add_child(_player)
	_player.play()
	_playback = _player.get_stream_playback() as AudioStreamGeneratorPlayback


# Each frame: the particles follow the camera; lightning and the ambience.
func update(camera_position: Vector3, delta: float) -> void:
	if _root == null or _profile.is_empty():
		return
	for particles in _particles:
		particles.global_position = camera_position + Vector3.UP * (_box.y * 0.25)
	if bool(_profile.get("lightning", false)) and _sun != null:
		_next_flash -= delta
		if _next_flash <= 0.0:
			_flash = 1.0
			_next_flash = _rng.randf_range(7.0, 20.0)
			_thunder_in = _rng.randf_range(0.4, 2.5)  # the strike's distance
		_flash = maxf(0.0, _flash - delta * 5.0)
		var flicker := _flash * (0.6 + 0.4 * sin(_flash * 40.0))
		_sun.light_energy = _sun_energy + flicker * 3.0
		if _environment != null:
			_environment.ambient_light_energy = 1.0 + flicker * 1.5
		if _thunder_in >= 0.0:
			_thunder_in -= delta
			if _thunder_in < 0.0:
				_rumble = 1.0
	_gust = 0.6 + 0.4 * sin(Time.get_ticks_msec() * 0.0004) * sin(Time.get_ticks_msec() * 0.00013)
	_splash(camera_position, delta)
	_fill_audio()


# The rain's splashes (its map's ground effect: Kamino's com_sfx_rainsplash)
# on the ground round the camera, as many a second as the map says.
func _splash(camera_position: Vector3, delta: float) -> void:
	var rain: Dictionary = _profile.get("bf2", {})
	var effect := str(rain.get("ground_effect", ""))
	if effect == "" or _host == null or not is_instance_valid(_host):
		return
	var fx: Object = _host.get("_effects")
	var client: Object = _host.get("_client")
	if fx == null or client == null:
		return
	var per_sec: Array = rain.get("ground_effects_per_sec", [15])
	var spread: Array = rain.get("ground_effect_spread", [8])
	_splashes = minf(_splashes + delta * (float(per_sec[0]) if not per_sec.is_empty() else 15.0), 8.0)
	while _splashes >= 1.0:
		_splashes -= 1.0
		var a := _rng.randf() * TAU
		var r := (float(spread[0]) if not spread.is_empty() else 8.0) * sqrt(_rng.randf())
		var at := camera_position + Vector3(cos(a) * r, 0, sin(a) * r)
		var ground := float(client.get_ground_height(at.x, at.z, camera_position.y + 2.0))
		if ground < -1e6:
			continue
		fx.spawn_burst(effect, Vector3(at.x, ground + 0.02, at.z))


# Rain hisses (bright noise with droplet ticks); wind and sand rush (low,
# gusting noise); thunder rumbles under it.
func _fill_audio() -> void:
	if _playback == null:
		return
	var kind := str(_profile["kind"])
	var frames := _playback.get_frames_available()
	for i in frames:
		var white := _rng.randf_range(-1.0, 1.0)
		# One-pole low-passes: [0] the hiss's body, [1] the wind's rush, [2] thunder.
		_noise_state[0] += (white - _noise_state[0]) * (0.55 if kind == "rain" else 0.25)
		_noise_state[1] += (white - _noise_state[1]) * 0.02
		_noise_state[2] += (white - _noise_state[2]) * 0.004
		var sample := 0.0
		if kind == "rain":
			sample = _noise_state[0] * 0.6 + _noise_state[1] * 0.8
			if _rng.randf() < 0.0015:
				sample += _rng.randf_range(-0.5, 0.5)  # a drop on something near
		else:
			sample = _noise_state[1] * 2.2 * _gust + _noise_state[0] * 0.08
		if _rumble > 0.0:
			sample += _noise_state[2] * 14.0 * _rumble
			_rumble = maxf(0.0, _rumble - 1.0 / (22050.0 * 3.5))
		sample = clampf(sample, -1.0, 1.0)
		_playback.push_frame(Vector2(sample, sample))
