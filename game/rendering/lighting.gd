# The worlds' lighting in one place (docs/LIGHTING.md): the sun's shadows,
# ambient occlusion and bounce light; on Galaxies' planets the time of day
# (the sun's path, dusk, night under a moon and stars, street lamps), the
# haze and the second sun; and the weather's air: its fog, volumetric haze,
# ground mist, overcast sky and wet ground, as strong as the weather is
# (Weather: set_weather_haze, set_weather_strength). At the player's Lighting
# Quality (Settings.lighting_quality: LOW, MEDIUM, HIGH, ULTRA), with
# screen-space reflections where the player turned them on (Settings.reflections).
#
#   Lighting.set_quality(Lighting.HIGH)                 # Settings.apply(); re-tunes the world live
#   Lighting.reflections = true                         # Settings.apply(), before set_quality
#   Lighting.set_brightness(1.1)                        # Settings.apply_graphics(); the same
#   Lighting.setup_swg(environment, sun, look, world, planet, sky_material)
#   Lighting.setup_bf2(environment, sun)                # after Bf2Map.setup_environment
#   Lighting.update(delta, indoors)                     # each frame
#
# The tonemapper is AgX, chosen on comparison screenshots (it also bends
# Battlefront's baked light maps and Galaxies' cell lighting, unshaded and
# already final, so it was judged on them); SWBFO_TONEMAP picks another
# ("linear", "filmic") and SWBFO_EXPOSURE its exposure, for comparisons.
# The rest touches only lit materials (shadows, SSAO, SSIL, wetness) or the
# air (fog, volumetrics, the sky).
#
# The time of day is the wall clock's (UTC), so every player on a planet sees
# the same sky with nothing sent; each planet runs at its own offset. Looks
# only: nothing in play depends on it. SWBFO_TIME (hours, 0..24) or the
# session's "time" holds it still (screenshots). Battlefront's maps keep
# their own time of day: their light is baked.
extends RefCounted

const RoomLights = preload("res://rendering/room_lights.gd")

enum { LOW, MEDIUM, HIGH, ULTRA }
enum Kind { SWG, BF2, MENU }

# Galaxies' haze: exponential fog this dense (per meter) at a planet's
# haze 1.0 (hubs/<planet>_look.ini "haze"): over a third faded at 3 km,
# three quarters by 8 km.
const SWG_HAZE := 0.00016
# Where the weather's volumetric haze is on, its flat fog thins to this
# share, so the haze in all stays about what it was.
const THIN_UNDER_VOLUMETRIC := 0.6
# Tatoo II's light: where tatooine_sky.gdshader draws it from Tatoo I.
const SECOND_SUN_RIGHT := 0.21
const SECOND_SUN_DOWN := 0.12
const SECOND_SUN_ENERGY := 0.22

# The day: DAY_MINUTES of real time a turn, the daylight hours (DAWN to
# DUSK) taking DAYLIGHT_SHARE of it and the night the rest, so most of a
# session is in daylight. At 15:00 the sun stands where it always stood
# (34 degrees up, bearing -42), so a held 15:00 looks as before.
const DAY_MINUTES := 90.0
const DAWN := 5.0
const DUSK := 19.0
const DAYLIGHT_SHARE := 0.75
const SUN_HIGHEST := 48.08     # degrees: its height at noon
const SUN_YAW_AT_15 := -42.0   # degrees
const NIGHT_AMBIENT := Color(0.1, 0.12, 0.2)
const NIGHT_FOG := Color(0.05, 0.06, 0.1)
const DUSK_LIGHT := Color(1.0, 0.62, 0.36)
const MOON_LIGHT := Color(0.6, 0.7, 0.95)
const MOON_ENERGY := 0.24
# Street lamps: lit from when the daylight's below this.
const LAMPS_ON_BELOW := 0.4
const LAMP_GROUP := "street_lamps"  # their lights (SwgCity tags them)
# Wet ground: how fast it soaks and dries, a second (of 1).
const SOAK := 0.02
const DRY := 0.006

static var quality := HIGH
# Screen-space reflections: only lit, opaque, smooth surfaces show them, so
# mostly wet ground and walls in the rain (Galaxies' storms, Kamino's
# platforms) and anything polished; water is drawn see-through and doesn't.
static var reflections := false
# Bolt Lights (Settings.bolt_lights): the nearest bolts light what they pass
# (Bf2Effects._light_bolts).
static var bolt_lights := true
static var brightness := 1.0           # the player's (Settings.brightness): the world's, after the tonemapper
static var _kind := Kind.SWG
static var _environment: Environment   # the current world's (re-tuned when the quality changes)
static var _sun: DirectionalLight3D
static var _haze := 0.0                # its flat fog's density, clear
static var _weather := {}              # the weather's air (set_weather_haze); {} none
static var _strength := 1.0            # how strong the weather is now (0..1)
static var _swell := 1.0               # the gusts on the fog
static var _indoors := false
static var _mist: FogVolume            # the weather's ground mist, if any
# Galaxies' day.
static var _sky: ShaderMaterial
static var _second: DirectionalLight3D
static var _moon: DirectionalLight3D
static var _hour := -1.0               # held (>= 0), or the clock's
static var _offset := 0.0              # the planet's, hours
static var _clock_wait := 0.0
static var _daylight := 1.0            # 1 day, 0 night
static var _sun_base := {}             # its energy and color, the fog's color, the ambient's, as set up
static var _lamps_on := 0.0
static var _wet := 0.0
static var _wet_shown := -1.0


# The quality, and the renderer settings it decides; the current world's
# environment and sun follow.
# Ultra, for a strong graphics card: softer shadows reaching twice as far,
# occlusion and bounce light at full resolution and further out (bounce
# light on Battlefront's maps too, lighter), and a finer volumetric haze.
static func set_quality(value: int) -> void:
	quality = clampi(value, LOW, ULTRA)
	var ultra := quality == ULTRA
	RenderingServer.directional_soft_shadow_filter_set_quality(
			[RenderingServer.SHADOW_QUALITY_SOFT_VERY_LOW, RenderingServer.SHADOW_QUALITY_SOFT_LOW,
			RenderingServer.SHADOW_QUALITY_SOFT_MEDIUM, RenderingServer.SHADOW_QUALITY_SOFT_HIGH][quality])
	# (The lamps' and rooms' shadows: Godot's own Soft Low below Ultra.)
	RenderingServer.positional_soft_shadow_filter_set_quality(
			RenderingServer.SHADOW_QUALITY_SOFT_MEDIUM if ultra else RenderingServer.SHADOW_QUALITY_SOFT_LOW)
	# (quality, half size, adaptive target, blur passes, fade out from, to: m)
	if ultra:
		RenderingServer.environment_set_ssao_quality(RenderingServer.ENV_SSAO_QUALITY_HIGH, false, 0.5, 2, 100.0, 500.0)
		RenderingServer.environment_set_ssil_quality(RenderingServer.ENV_SSIL_QUALITY_MEDIUM, false, 0.5, 4, 80.0, 400.0)
	else:
		RenderingServer.environment_set_ssao_quality(
				RenderingServer.ENV_SSAO_QUALITY_MEDIUM if quality == HIGH else RenderingServer.ENV_SSAO_QUALITY_LOW,
				quality < HIGH, 0.5, 2, 60.0, 320.0)
		RenderingServer.environment_set_ssil_quality(RenderingServer.ENV_SSIL_QUALITY_LOW, true, 0.5, 4, 50.0, 300.0)
	RenderingServer.environment_set_volumetric_fog_volume_size(128 if ultra else 96 if quality == HIGH else 64,
			96 if ultra else 64)
	_retune()


# The player's brightness (0.5..1.5: Settings.apply_graphics), on this
# world and every one after: a multiplier after the tonemapper, so the
# lighting's look (AgX) holds and only the whole is lighter or darker.
static func set_brightness(value: float) -> void:
	brightness = clampf(value, 0.5, 1.5)
	if _environment != null:
		_brighten(_environment)


static func _brighten(env: Environment) -> void:
	env.adjustment_enabled = not is_equal_approx(brightness, 1.0)
	env.adjustment_brightness = brightness


static func quality_name(value: int) -> String:
	return ["Low", "Medium", "High", "Ultra"][clampi(value, LOW, ULTRA)]


# A Galaxies planet: its sky light, haze (exponential, colored by the sky
# toward the horizon, warmed toward the sun), the second sun's light where
# the sky has two, a moon, and its time of day. `look`: the planet's
# _look.ini values; `hold`: an hour to keep (-1: the clock's, or SWBFO_TIME).
static func setup_swg(environment: Environment, sun: DirectionalLight3D, look: Dictionary, parent: Node3D,
		planet: String, sky: ShaderMaterial, hold := -1.0) -> void:
	_register(environment, sun, Kind.SWG)
	environment.fog_enabled = true
	environment.fog_mode = Environment.FOG_MODE_EXPONENTIAL
	_haze = SWG_HAZE * float(look.get("haze", 1.0))
	environment.fog_aerial_perspective = 0.65
	environment.fog_sky_affect = 0.35
	environment.fog_sun_scatter = 0.12
	_sky = sky
	_sun_base = {"energy": sun.light_energy, "color": sun.light_color, "fog": environment.fog_light_color,
			"ambient": environment.ambient_light_color, "sky_share": environment.ambient_light_sky_contribution}
	var second: Color = look.get("sun_b_color", Color(1.0, 0.74, 0.45))
	if parent != null and second.get_luminance() > 0.01:
		_second = _light("SecondSun", second, SECOND_SUN_ENERGY)
		parent.add_child(_second)
	if parent != null:
		_moon = _light("Moon", MOON_LIGHT, MOON_ENERGY)
		_moon.visible = false
		parent.add_child(_moon)
	_offset = float(absi(planet.hash()) % 2400) / 100.0
	_hour = hold if hold >= 0.0 else _held_hour()
	_retune()


# A Battlefront map: its own fog, sky and lights stay as Bf2Map set them,
# and its time of day is its own.
static func setup_bf2(environment: Environment, sun: DirectionalLight3D) -> void:
	_register(environment, sun, Kind.BF2)
	_haze = environment.fog_density if environment.fog_mode == Environment.FOG_MODE_EXPONENTIAL else 0.0
	_retune()


# The main menu's backdrop (Galaxies' Tatooine, at a distance, mid-afternoon).
static func setup_menu(environment: Environment, sun: DirectionalLight3D) -> void:
	_register(environment, sun, Kind.MENU)
	_haze = environment.fog_density
	_retune()


# Whether this world's sun follows the clock (and so takes the weather's
# dimming from here, not from Weather).
static func runs_clock() -> bool:
	return _kind == Kind.SWG and not _sun_base.is_empty()


# The weather's air (Weather.setup): its flat fog's density and color, the
# volumetric haze in its color that's lit by the sun and shadowed by what
# stands in it (Medium and High), a ground mist's density (0: none),
# thickest at the ground and following the camera, light the haze gives
# off (Mustafar's lava, from below), how much it dims the sun, how
# overcast it makes the sky (0..1) and whether it wets the ground.
static func set_weather_haze(fog_density: float, color: Color, volumetric: float, mist: float,
		glow := Color(0, 0, 0), parent: Node3D = null, dim := 1.0, overcast := 0.0, wets := false) -> void:
	_weather = {"fog": fog_density, "color": color, "density": volumetric, "glow": glow, "mist": mist,
			"dim": dim, "overcast": overcast, "wets": wets}
	if _mist != null and is_instance_valid(_mist):
		_mist.queue_free()
	_mist = null
	if mist > 0.0 and parent != null:
		_mist = FogVolume.new()
		_mist.name = "GroundMist"
		_mist.shape = RenderingServer.FOG_VOLUME_SHAPE_BOX
		_mist.size = Vector3(150, 16, 150)
		var material := FogMaterial.new()
		material.density = mist
		material.albedo = color
		material.height_falloff = 0.3
		material.edge_fade = 0.7
		material.emission = glow * 2.0
		_mist.material = material
		parent.add_child(_mist)
	_retune()


# How strong the weather is now (0: clear, 1: full), and the gusts' swell
# on its fog (1: none).
static func set_weather_strength(strength: float, swell := 1.0) -> void:
	var s := clampf(strength, 0.0, 1.0)
	if absf(s - _strength) < 0.002 and absf(swell - _swell) < 0.002:
		return
	var retime := absf(s - _strength) > 0.01
	_strength = s
	_swell = swell
	_apply_air()
	if retime:
		_clock_wait = 0.0  # (the sun's dimming and the sky's overcast, at the next frame)


static func weather_strength() -> float:
	return _strength if not _weather.is_empty() else 0.0


# The ground mist round the camera, standing on the ground under it.
static func move_mist(camera_position: Vector3, ground: float) -> void:
	if _mist != null and is_instance_valid(_mist) and _mist.visible:
		_mist.global_position = Vector3(camera_position.x, ground + _mist.size.y * 0.35, camera_position.z)


static func has_mist() -> bool:
	return _mist != null and is_instance_valid(_mist) and _mist.visible


static func volumetric_on() -> bool:
	return quality >= MEDIUM and not _weather.is_empty() and float(_weather["density"]) > 0.0 \
			and _strength > 0.02 and not _indoors


static func indoors() -> bool:
	return _indoors


# Each frame: the time of day (twice a second: the sky's light is redrawn
# when it changes), the wet ground, and in a room no weather in the air.
static func update(delta: float, in_room := false) -> void:
	if _environment == null:
		return
	if in_room != _indoors:
		_indoors = in_room
		_apply_air()
	var target := _strength if not _weather.is_empty() and bool(_weather["wets"]) else 0.0
	_wet = move_toward(_wet, target, delta * (SOAK if target > _wet else DRY))
	if absf(_wet - _wet_shown) > 0.004 or (_wet == target and _wet != _wet_shown):
		_set_wet(_wet)
	if _kind != Kind.SWG:
		return
	_clock_wait -= delta
	if _clock_wait <= 0.0:
		_clock_wait = 0.5
		_tick_clock()


# The hour now on this planet (0..24).
static func hour() -> float:
	if _hour >= 0.0:
		return _hour
	var minutes := Time.get_unix_time_from_system() / 60.0
	var turn := fposmod(minutes / DAY_MINUTES + _offset / 24.0, 1.0)
	# Daylight's hours take DAYLIGHT_SHARE of the turn; the night the rest.
	if turn < DAYLIGHT_SHARE:
		return DAWN + (DUSK - DAWN) * turn / DAYLIGHT_SHARE
	return fposmod(DUSK + (24.0 - DUSK + DAWN) * (turn - DAYLIGHT_SHARE) / (1.0 - DAYLIGHT_SHARE), 24.0)


static func _held_hour() -> float:
	var held := OS.get_environment("SWBFO_TIME")
	return clampf(float(held), 0.0, 24.0) if held.is_valid_float() else -1.0


static func _register(environment: Environment, sun: DirectionalLight3D, kind: Kind) -> void:
	_environment = environment
	_sun = sun
	sun.light_cull_mask = RoomLights.OUTDOOR_LIGHTS  # (people in a room have its lights)
	_kind = kind
	_weather = {}
	_strength = 1.0
	_swell = 1.0
	_indoors = false
	_mist = null    # (freed with its world, as are the lights)
	_second = null
	_moon = null
	_sky = null
	_sun_base = {}
	_haze = 0.0
	_daylight = 1.0
	_lamps_on = 0.0
	_hour = -1.0
	_wet = 0.0
	_set_wet(0.0)


# Everything the quality decides, on the current world.
static func _retune() -> void:
	if _sun != null and is_instance_valid(_sun):
		_tune_sun(_sun)
	if _moon != null and is_instance_valid(_moon):
		_tune_sun(_moon)
	var env := _environment
	if env == null:
		return
	var swg := _kind != Kind.BF2
	# Contact shadow where things meet: under eaves and trees, round feet.
	# Battlefront's props carry baked occlusion already: lighter there.
	env.ssao_enabled = quality >= MEDIUM
	env.ssao_radius = 1.4 if swg else 1.0
	env.ssao_intensity = 1.8 if swg else 1.0
	env.ssao_power = 1.6
	env.ssao_detail = 0.6
	env.ssao_horizon = 0.06
	env.ssao_sharpness = 0.98
	env.ssao_light_affect = 0.15 if swg else 0.0
	# Sunlit stone and grass bouncing their color into the shade nearby (on
	# Ultra Battlefront's soldiers and vehicles too, lighter: its own props
	# are baked and unshaded, so they give the color but don't take it).
	env.ssil_enabled = quality >= HIGH and (swg or quality == ULTRA)
	env.ssil_radius = 6.0
	env.ssil_intensity = 0.7 if swg else 0.45
	env.ssil_sharpness = 0.98
	env.ssil_normal_rejection = 1.0
	env.volumetric_fog_anisotropy = 0.45  # forward scattering: shafts toward the sun
	env.volumetric_fog_length = 128.0 if quality == ULTRA else 96.0 if quality == HIGH else 64.0
	env.volumetric_fog_detail_spread = 2.0
	env.volumetric_fog_ambient_inject = 0.6
	env.volumetric_fog_sky_affect = 0.6
	env.volumetric_fog_emission_energy = 1.0
	env.ssr_enabled = reflections
	env.ssr_max_steps = 96 if quality == ULTRA else 64
	env.ssr_fade_in = 0.15
	env.ssr_fade_out = 2.0
	env.ssr_depth_tolerance = 0.25
	_tonemap(env)
	_brighten(env)
	_apply_air()
	_tick_clock()


# The tonemapper: AgX, or SWBFO_TONEMAP's ("linear", "filmic"), at an
# exposure that keeps the midtones about where Linear has them
# (TONEMAP_EXPOSURE: a sunlit test scene's mean brightness within 1% of
# Linear's) unless SWBFO_EXPOSURE sets one.
const TONEMAP_EXPOSURE := {"agx": 1.1, "filmic": 0.6, "linear": 1.0}


static func _tonemap(env: Environment) -> void:
	var pick := OS.get_environment("SWBFO_TONEMAP").to_lower()
	if not TONEMAP_EXPOSURE.has(pick):
		pick = "agx"
	var exposure := OS.get_environment("SWBFO_EXPOSURE")
	match pick:
		"agx":
			env.tonemap_mode = Environment.TONE_MAPPER_AGX
		"filmic":
			env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
		_:
			env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.tonemap_exposure = float(exposure) if exposure.is_valid_float() else float(TONEMAP_EXPOSURE[pick])


# The air as the weather and the hour have it: the flat fog's density, the
# volumetric haze, the mist; then the sun's dimming, the fog's color and
# the overcast with the hour (_tick_clock).
static func _apply_air() -> void:
	var env := _environment
	if env == null:
		return
	var s := weather_strength()
	var fog := _haze
	if not _weather.is_empty() and not _indoors:  # (a room's air is clear)
		fog = lerpf(_haze, float(_weather["fog"]), s)
	var vol := volumetric_on()
	if fog > 0.0:
		env.fog_density = fog * (THIN_UNDER_VOLUMETRIC if vol else 1.0) * _swell
	env.volumetric_fog_enabled = vol
	if vol:
		env.volumetric_fog_density = float(_weather["density"]) * s
		env.volumetric_fog_albedo = _weather["color"]
		env.volumetric_fog_emission = (_weather["glow"] as Color) * s
	if _mist != null and is_instance_valid(_mist):
		_mist.visible = vol
		(_mist.material as FogMaterial).density = float(_weather["mist"]) * s


# The sun, moon, sky, ambient light, fog color and lamps at this hour, under
# this weather.
static func _tick_clock() -> void:
	if not runs_clock() or _sun == null or not is_instance_valid(_sun):
		return
	var h := hour()
	# Its height follows the daylight hours (up at 6, highest at 12, down
	# at 18), its bearing turning 15 degrees an hour.
	var height := SUN_HIGHEST * sin((h - 6.0) / 12.0 * PI)
	var yaw := SUN_YAW_AT_15 + (h - 15.0) * 15.0
	_sun.rotation_degrees = Vector3(-height, yaw, 0.0)
	_daylight = smoothstep(-10.0, 8.0, height)
	var dusk := 1.0 - smoothstep(2.0, 18.0, absf(height - 2.0))  # the sun low: warm light, a glowing horizon
	var s := weather_strength()
	var dim := lerpf(1.0, float(_weather.get("dim", 1.0)), s)
	var overcast := float(_weather.get("overcast", 0.0)) * s
	var up := smoothstep(-2.0, 6.0, height)
	_sun.visible = height > -2.5
	_sun.light_energy = float(_sun_base["energy"]) * up * dim * (1.0 - 0.5 * overcast)
	_sun.light_color = (_sun_base["color"] as Color).lerp(DUSK_LIGHT, dusk * 0.7)
	if _second != null and is_instance_valid(_second):
		_second.basis = _second_sun_basis(_sun)
		_second.visible = _sun.visible
		_second.light_energy = SECOND_SUN_ENERGY * up * dim * (1.0 - overcast)
	if _moon != null and is_instance_valid(_moon):
		# High over the far side from where the sun went down.
		_moon.rotation_degrees = Vector3(-40.0, yaw + 160.0, 0.0)
		var night := 1.0 - _daylight
		_moon.visible = night > 0.02
		_moon.light_energy = MOON_ENERGY * night * (1.0 - 0.6 * overcast)
		_moon.shadow_enabled = not _sun.visible
	var env := _environment
	if env != null:
		env.ambient_light_color = NIGHT_AMBIENT.lerp(_sun_base["ambient"], _daylight)
		env.ambient_light_sky_contribution = lerpf(0.3, float(_sun_base["sky_share"]), _daylight)
		var fog_color: Color = _sun_base["fog"]
		if not _weather.is_empty():
			fog_color = fog_color.lerp(_weather["color"], s)
		fog_color = fog_color.lerp(DUSK_LIGHT * fog_color.get_luminance() * 1.3, dusk * 0.35)
		env.fog_light_color = NIGHT_FOG.lerp(fog_color, _daylight)
		env.fog_sun_scatter = 0.12 * _daylight * (1.0 - overcast)
	if _sky != null:
		# (Only what changed: each change redraws the sky's light.)
		_sky_param("daylight", _daylight)
		_sky_param("dusk", dusk)
		_sky_param("stars", (1.0 - smoothstep(-14.0, -4.0, height)) * (1.0 - overcast))
		_sky_param("overcast", overcast)
		if not _weather.is_empty() and _sky.get_shader_parameter("overcast_color") != _weather["color"]:
			_sky.set_shader_parameter("overcast_color", _weather["color"])
	_set_lamps(1.0 - smoothstep(LAMPS_ON_BELOW - 0.15, LAMPS_ON_BELOW, _daylight))


static func _sky_param(name: String, value: float) -> void:
	var now: Variant = _sky.get_shader_parameter(name)
	if now == null or absf(float(now) - value) > 0.003:
		_sky.set_shader_parameter(name, value)


# The towns' street lamps, as lit as `on` (0..1).
static func _set_lamps(on: float) -> void:
	if absf(on - _lamps_on) < 0.01 or _sun == null or not _sun.is_inside_tree():
		return
	_lamps_on = on
	for node: Node in _sun.get_tree().get_nodes_in_group(LAMP_GROUP):
		var lamp := node as OmniLight3D
		if lamp == null:
			continue
		lamp.visible = on > 0.01
		lamp.light_energy = float(lamp.get_meta("energy", 1.0)) * on


# The wet ground (0..1): Galaxies' ground and people darken and shine (the
# global shader parameter "wetness"; Weather wets the world's own materials).
static func _set_wet(wet: float) -> void:
	_wet_shown = wet
	RenderingServer.global_shader_parameter_set("wetness", wet)


static func wetness() -> float:
	return _wet_shown


static func _tune_sun(sun: DirectionalLight3D) -> void:
	sun.directional_shadow_fade_start = 0.85
	if sun != _moon:
		sun.shadow_enabled = true
	match quality:
		LOW:
			sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_2_SPLITS
			sun.directional_shadow_max_distance = 120.0
			sun.directional_shadow_split_1 = 0.25
			sun.directional_shadow_blend_splits = false
			sun.light_angular_distance = 0.0
		MEDIUM:
			sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
			sun.directional_shadow_max_distance = 220.0
			sun.directional_shadow_split_1 = 0.06
			sun.directional_shadow_split_2 = 0.16
			sun.directional_shadow_split_3 = 0.4
			sun.directional_shadow_blend_splits = false
			sun.light_angular_distance = 0.0
		HIGH:
			sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
			sun.directional_shadow_max_distance = 320.0
			sun.directional_shadow_split_1 = 0.05
			sun.directional_shadow_split_2 = 0.14
			sun.directional_shadow_split_3 = 0.38
			sun.directional_shadow_blend_splits = true
			sun.light_angular_distance = 0.5  # the sun's own size: softening with distance
		_:
			# Twice High's reach, its nearest cascade kept near (24 m; High's
			# 16 m) for crisp shadows at the feet: best with Ultra's 8192 maps.
			sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
			sun.directional_shadow_max_distance = 640.0
			sun.directional_shadow_split_1 = 0.0375
			sun.directional_shadow_split_2 = 0.11
			sun.directional_shadow_split_3 = 0.32
			sun.directional_shadow_blend_splits = true
			sun.light_angular_distance = 0.5


# A shadowless directional light kept out of the sky shader (whose first
# light stays the sun).
static func _light(name: String, color: Color, energy: float) -> DirectionalLight3D:
	var light := DirectionalLight3D.new()
	light.name = name
	light.light_color = color
	light.light_energy = energy
	light.shadow_enabled = false
	light.sky_mode = DirectionalLight3D.SKY_MODE_LIGHT_ONLY
	light.light_cull_mask = RoomLights.OUTDOOR_LIGHTS
	return light


# Where a two-sun sky draws the second sun, from the first (its basis).
static func _second_sun_basis(sun: DirectionalLight3D) -> Basis:
	var toward_a := sun.basis.z.normalized()  # the sky's LIGHT0_DIRECTION: toward the sun
	var right := Vector3.UP.cross(toward_a).normalized()
	var up := toward_a.cross(right).normalized()
	var toward_b := (toward_a + right * SECOND_SUN_RIGHT - up * SECOND_SUN_DOWN).normalized()
	return Basis.looking_at(-toward_b, Vector3.UP)
