# Planetary weather (Stage 11): what falls or blows on a battlefield by its
# planet, as Battlefront's own maps have it (their world effects' Precipitation
# and Wind, bf2tool export-effects: effects/weather/<map>.json): Kamino's
# storm (its rain streaks, splashing on the ground in its rain-splash effect,
# a darker sky, lightning and thunder), Hoth's snow, Mygeeto's silt,
# Mustafar's embers, Felucia's pollen, each in its own texture, color, pace
# and wind. Dagobah and Geonosis have none (Battlefront's don't). Galaxies'
# planets have spells of weather that come and go (Naboo's and Rori's rain,
# Endor's and Yavin 4's forest mist, Lok's and Dathomir's dust), the same
# for every player on the planet: the spells follow the wall clock. Particles
# fall in a box that follows the camera; the ambience (rain hiss, wind,
# thunder) is made here from noise. The air, the sky and the wet ground are
# Lighting's. Looks only: it changes nothing in play. SWBFO_WEATHER (0..1)
# holds a Galaxies planet's weather that strong (screenshots).
#
# None falls under a roof (bug report 84: Kamino's rain fell through its
# halls). A height field of what's overhead (Godot's particle collision,
# drawn from above round the camera on the GPU, again as the camera goes
# SHELTER_STEP) hides each drop, flake or mote under the first thing over
# it: in Battlefront's halls, Galaxies' buildings, caves and porches, under
# overhangs, bridges and trees, and where it meets the ground (Galaxies'
# drifting mist only in a room). In a Galaxies room (the session's in_room)
# none is drawn at all: its building's shell, the roof, is hidden there. A
# Battlefront map's rain shadows (its "rainshadow" regions, exported with
# its weather) are its indoors: there the air is clear and the storm heard
# muffled, as in a Galaxies room (sheltered()).
extends RefCounted

# Per planet code (a Battlefront map's first three letters, or "swg_" and
# a Galaxies planet's bake): the kind of weather and how it looks. Its haze
# (Lighting.set_weather_haze, at Medium and High lighting): "haze", the
# volumetric fog's density, lit by the sun and shadowed; "mist", a ground
# mist's (0: none); "glow", light the haze gives off; "roll", how much the
# gusts swell and thin the fog (0: steady); "overcast", how grey it makes
# a Galaxies sky (0..1); "wets", whether it wets the ground. A Galaxies
# planet's "chance": the share of the time it's there (by spells); a
# Battlefront map's is always there. "tint": its particles' color, where
# not the kind's own.
const PROFILES := {
	"kam": {"kind": "rain", "amount": 9000, "fall": 22.0, "wind": Vector3(2.5, 0, 1.0), "fog": 0.0035,
			"fog_color": Color(0.42, 0.47, 0.55), "dim": 0.62, "lightning": true, "hiss": 0.55,
			"haze": 0.0028, "mist": 0.02, "roll": 0.5, "wets": true},
	"fel": {"kind": "mist", "amount": 900, "fall": -0.15, "wind": Vector3(0.3, 0, 0.1), "fog": 0.006,
			"fog_color": Color(0.55, 0.62, 0.5), "dim": 0.95, "lightning": false, "hiss": 0.0,
			"haze": 0.0045, "mist": 0.03, "roll": 0.2},
	# Tatooine ("tat", "swg_tat") has no weather: the blowing sand was cut.
	"hot": {"kind": "snow", "amount": 4500, "fall": 2.2, "wind": Vector3(6.0, 0, 2.5), "fog": 0.0026,
			"fog_color": Color(0.82, 0.86, 0.92), "dim": 0.95, "lightning": false, "hiss": 0.3,
			"haze": 0.002, "mist": 0.02, "roll": 0.5},
	"myg": {"kind": "snow", "amount": 1800, "fall": 1.6, "wind": Vector3(2.0, 0, 1.0), "fog": 0.0012,
			"fog_color": Color(0.7, 0.76, 0.85), "dim": 0.95, "lightning": false, "hiss": 0.12,
			"haze": 0.001, "mist": 0.0, "roll": 0.3},
	# Mustafar's smoke lit red from below by its lava.
	"mus": {"kind": "ash", "amount": 2400, "fall": 0.5, "wind": Vector3(1.0, 0, 0.5), "fog": 0.0018,
			"fog_color": Color(0.45, 0.25, 0.18), "dim": 0.9, "lightning": false, "hiss": 0.08,
			"haze": 0.0014, "mist": 0.015, "glow": Color(0.32, 0.07, 0.02), "roll": 0.2},
	# Galaxies' planets (Tatooine: none, its blowing sand cut as Battlefront's).
	"swg_naboo": {"kind": "rain", "amount": 5000, "fall": 18.0, "wind": Vector3(1.5, 0, 0.6), "fog": 0.0016,
			"fog_color": Color(0.52, 0.57, 0.63), "dim": 0.7, "lightning": false, "hiss": 0.4,
			"haze": 0.0012, "mist": 0.0, "roll": 0.3, "chance": 0.3, "overcast": 0.85, "wets": true},
	"swg_rori": {"kind": "rain", "amount": 7000, "fall": 20.0, "wind": Vector3(2.0, 0, 1.0), "fog": 0.002,
			"fog_color": Color(0.45, 0.5, 0.52), "dim": 0.62, "lightning": true, "hiss": 0.5,
			"haze": 0.0016, "mist": 0.015, "roll": 0.4, "chance": 0.4, "overcast": 0.95, "wets": true},
	"swg_corellia": {"kind": "rain", "amount": 3500, "fall": 16.0, "wind": Vector3(1.0, 0, 0.5), "fog": 0.0012,
			"fog_color": Color(0.6, 0.64, 0.68), "dim": 0.75, "lightning": false, "hiss": 0.3,
			"haze": 0.0008, "mist": 0.0, "roll": 0.2, "chance": 0.2, "overcast": 0.7, "wets": true},
	"swg_talus": {"kind": "mist", "amount": 700, "fall": -0.1, "wind": Vector3(0.4, 0, 0.2), "fog": 0.003,
			"fog_color": Color(0.62, 0.66, 0.6), "dim": 0.85, "lightning": false, "hiss": 0.0,
			"haze": 0.0025, "mist": 0.025, "roll": 0.2, "chance": 0.35, "overcast": 0.5},
	"swg_endor": {"kind": "mist", "amount": 900, "fall": -0.1, "wind": Vector3(0.3, 0, 0.1), "fog": 0.0035,
			"fog_color": Color(0.55, 0.62, 0.55), "dim": 0.85, "lightning": false, "hiss": 0.0,
			"haze": 0.003, "mist": 0.03, "roll": 0.2, "chance": 0.4, "overcast": 0.45},
	"swg_yavin4": {"kind": "mist", "amount": 900, "fall": -0.1, "wind": Vector3(0.3, 0, 0.1), "fog": 0.003,
			"fog_color": Color(0.6, 0.66, 0.58), "dim": 0.88, "lightning": false, "hiss": 0.0,
			"haze": 0.0025, "mist": 0.03, "roll": 0.2, "chance": 0.4, "overcast": 0.4},
	"swg_dathomir": {"kind": "sand", "amount": 1500, "fall": 0.4, "wind": Vector3(5.0, 0, 2.0), "fog": 0.0025,
			"fog_color": Color(0.6, 0.32, 0.25), "dim": 0.8, "lightning": false, "hiss": 0.25,
			"haze": 0.0018, "mist": 0.0, "roll": 0.5, "chance": 0.35, "overcast": 0.55,
			"tint": Color(0.7, 0.36, 0.28, 0.5)},
	"swg_lok": {"kind": "sand", "amount": 2500, "fall": 0.6, "wind": Vector3(8.0, 0, 3.0), "fog": 0.003,
			"fog_color": Color(0.72, 0.6, 0.45), "dim": 0.8, "lightning": false, "hiss": 0.35,
			"haze": 0.002, "mist": 0.0, "roll": 0.6, "chance": 0.3, "overcast": 0.5},
	"swg_dantooine": {"kind": "sand", "amount": 1200, "fall": 0.3, "wind": Vector3(4.0, 0, 1.5), "fog": 0.0012,
			"fog_color": Color(0.78, 0.76, 0.62), "dim": 0.92, "lightning": false, "hiss": 0.2,
			"haze": 0.0008, "mist": 0.0, "roll": 0.3, "chance": 0.2, "overcast": 0.25,
			"tint": Color(0.86, 0.82, 0.6, 0.45)},
}
const Lighting = preload("res://rendering/lighting.gd")
# A Galaxies planet's spells: SPELL_MINUTES each, weather or none, turning
# from one to the next over TURN_MINUTES; a spell's weather is from 0.55 to
# full strength.
const SPELL_MINUTES := 18.0
const TURN_MINUTES := 3.0
# Lightning only in a storm this strong.
const STORM := 0.6
# The world's own lit materials when wet: this much darker, this much smoother.
const WET_DARKEN := 0.2
const WET_SMOOTH := 0.45

const BOX := Vector3(46, 26, 46)  # m: where particles live, centered on the camera
var _box := BOX  # (a Battlefront map's: as far round the camera as its Range)
const BF2_WEATHER := "res://imported_assets/effects/weather/"
const BF2_TEXTURES := "res://imported_assets/effects/textures/"
const BF2_DENSITY := 40.0     # particles in the box per unit of a map's ParticleDensity (ASSUMPTION: by eye)
const BF2_QUAD_SCALE := 7.0   # a quad's size per unit of its ParticleSize (ASSUMPTION: by eye; theirs are tiny)
var _host: Node               # the game (its effects player and ground, for the rain's splashes)
var _splashes := 0.0          # splashes owed
# The roof height field: SHELTER_STEP m a move (it's drawn again when it
# moves, and every SHELTER_REDRAW s for what loaded or opened since), as
# tall as SHELTER_HEIGHT with its middle SHELTER_LIFT over the camera, as
# wide as the particles' box and two steps more (the camera's always within
# half a step of its middle).
const SHELTER_STEP := 4.0
const SHELTER_HEIGHT := 80.0
const SHELTER_LIFT := 20.0
const SHELTER_REDRAW := 2.0
# What it's drawn from: all but what's drawn over the world for the player
# (team tags: layer 2) and the people in Galaxies' rooms (RoomLights' slots,
# layers 13..20).
const SHELTER_MASK := 0xFFFFF & ~2 & ~(0xFF << 12)
var _shelter: GPUParticlesCollisionHeightField3D
var _shelter_wait := 0.0
var _rain_shadows: Array[Dictionary] = []  # {shape, center, to_local (Basis), size}
var _sheltered := false                    # the camera in one of them

var _root: Node3D
var _particles: Array[GPUParticles3D] = []
var _profile := {}
var _sun: DirectionalLight3D
var _environment: Environment
var _ambient_energy := 1.0             # the environment's own, the lightning brightening it
var _flash_light: DirectionalLight3D  # a strike's light, from where in the sky it struck
var _rolling := 0.0                    # how much the gusts swell the fog (the profile's "roll")
var _planet := ""
var _strength := 1.0                   # how strong it is now (0..1)
var _held := -1.0                      # SWBFO_WEATHER's strength (>= 0), or the spells'
var _spell_wait := 0.0
var _wet_materials := {}               # the world's lit materials -> [their dry albedo, roughness]
var _wet_shown := 0.0
var _flash := 0.0
var _next_flash := 8.0
var _thunder_in := -1.0
var _rumble := 0.0
var _player: AudioStreamPlayer
var _playback: AudioStreamGeneratorPlayback
var _synth := SwbfoNoiseSynth.new()  # the noise (_fill_audio)
var _gust := 0.0
var _rng := RandomNumberGenerator.new()


# The planet code of a bake: a Battlefront map's ("kam1" -> "kam"), or a
# Galaxies planet's ("naboo" -> "swg_naboo").
static func planet_of(bake: String, is_bf2: bool) -> String:
	var name := bake.get_file().to_lower()
	if is_bf2:
		return name.substr(0, 3)
	return "swg_" + name


# How strong a Galaxies planet's weather is at a time (Unix seconds): its
# spell's, eased in from the spell before. The same on every machine.
static func strength_at(planet: String, chance: float, unix_seconds: float) -> float:
	var minutes := unix_seconds / 60.0
	var spell := floori(minutes / SPELL_MINUTES)
	var into := minutes - spell * SPELL_MINUTES
	return lerpf(_spell_strength(planet, spell - 1, chance), _spell_strength(planet, spell, chance),
			smoothstep(0.0, TURN_MINUTES, into))


static func _spell_strength(planet: String, spell: int, chance: float) -> float:
	var h := absi(("%s:%d" % [planet, spell]).hash())
	if float(h % 10000) / 10000.0 >= chance:
		return 0.0
	return 0.55 + 0.45 * float((h / 10000) % 1000) / 1000.0


static func has_weather(planet: String) -> bool:
	return PROFILES.has(planet)


func setup(parent: Node3D, planet: String, environment: Environment, sun: DirectionalLight3D,
		audio_parent: Node = null, headless := false) -> void:
	clear()
	if not PROFILES.has(planet) or parent == null:
		return
	_profile = _with_bf2(PROFILES[planet], planet)
	_rain_shadows = rain_shadows_of(_profile)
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
	# The sky: overcast, closer fog (a Battlefront map's depth fog keeps its
	# density at 1: not one to keep), and the haze in it.
	if _environment != null and float(_profile["fog"]) > 0.0:
		_environment.fog_enabled = true
		var before := _environment.fog_density if _environment.fog_mode == Environment.FOG_MODE_EXPONENTIAL else 0.0
		_environment.fog_mode = Environment.FOG_MODE_EXPONENTIAL
		_environment.fog_density = maxf(before, float(_profile["fog"]))
		_environment.fog_light_color = _profile["fog_color"]
		Lighting.set_weather_haze(_environment.fog_density, _profile["fog_color"], float(_profile.get("haze", 0.0)),
				float(_profile.get("mist", 0.0)), _profile.get("glow", Color(0, 0, 0)), _root,
				float(_profile["dim"]), float(_profile.get("overcast", 0.0)), bool(_profile.get("wets", false)))
		_rolling = float(_profile.get("roll", 0.0))
	if _environment != null:
		_ambient_energy = _environment.ambient_light_energy
	# (A Galaxies sun follows the clock: Lighting dims it with the weather.)
	if _sun != null and not Lighting.runs_clock():
		_sun.light_energy *= float(_profile["dim"])
	_planet = planet
	var held := OS.get_environment("SWBFO_WEATHER")
	_held = clampf(float(held), 0.0, 1.0) if held.is_valid_float() else -1.0
	_strength = _strength_now()
	_spell_wait = 0.0
	Lighting.set_weather_strength(_strength)
	if bool(_profile.get("wets", false)):
		_gather_wet_materials(parent)
	# A strike's own light: from a bearing high in the sky, blue-white,
	# shadowless, and bright in the haze (the sun stays where it is).
	if bool(_profile.get("lightning", false)):
		_flash_light = DirectionalLight3D.new()
		_flash_light.name = "Lightning"
		_flash_light.light_color = Color(0.78, 0.84, 1.0)
		_flash_light.shadow_enabled = false
		_flash_light.sky_mode = DirectionalLight3D.SKY_MODE_LIGHT_ONLY
		_flash_light.light_volumetric_fog_energy = 2.5
		_flash_light.light_cull_mask = Lighting.RoomLights.OUTDOOR_LIGHTS  # (not into rooms or capital ships)
		_flash_light.visible = false
		_root.add_child(_flash_light)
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
	out["rain_shadows"] = (parsed as Dictionary).get("rain_shadows", [])
	return out


# A profile's rain shadows (a Battlefront map's "rainshadow" regions, as
# its exported weather has them: shape, center, size, rotation's rows), in
# the map's own frame (as the server takes its death regions). A box's size
# is its half extents; a cylinder's radius is the length of its size's x
# and z (Kamino's often have one of them near 0; only so do its two
# stations' come out alike, each reaching its far doors), its size's y half
# its height; a sphere's, its x.
static func rain_shadows_of(profile: Dictionary) -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for entry: Variant in profile.get("rain_shadows", []):
		if not entry is Dictionary:
			continue
		var c: Array = entry.get("center", [])
		var s: Array = entry.get("size", [])
		var r: Array = entry.get("rotation", [])
		if c.size() < 3 or s.size() < 3 or r.size() < 9:
			continue
		# Rows of the region's rotation, whose columns are its axes: their
		# transpose takes a point into its axes.
		var axes := Basis(Vector3(r[0], r[3], r[6]), Vector3(r[1], r[4], r[7]), Vector3(r[2], r[5], r[8]))
		var size := Vector3(absf(s[0]), absf(s[1]), absf(s[2]))
		var shape := str(entry.get("shape", "box")).to_lower()
		if shape == "cylinder":
			size.x = Vector2(size.x, size.z).length()
		out.append({"shape": shape, "center": Vector3(c[0], c[1], c[2]), "to_local": axes.transposed(),
				"size": size})
	return out


# Whether a point is in one of these rain shadows.
static func in_rain_shadow(shadows: Array[Dictionary], at: Vector3) -> bool:
	for shadow in shadows:
		var p: Vector3 = (shadow["to_local"] as Basis) * (at - (shadow["center"] as Vector3))
		var size: Vector3 = shadow["size"]
		match str(shadow["shape"]):
			"cylinder":
				if p.x * p.x + p.z * p.z <= size.x * size.x and absf(p.y) <= size.y:
					return true
			"sphere":
				if p.length_squared() <= size.x * size.x:
					return true
			_:
				if absf(p.x) <= size.x and absf(p.y) <= size.y and absf(p.z) <= size.z:
					return true
	return false


# Whether the camera's in one of the map's rain shadows (its indoors, as
# Battlefront has it): as of the last update.
func sheltered() -> bool:
	return _sheltered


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
	_flash_light = null  # (freed with the root)
	_shelter = null      # (so is it)
	_rain_shadows.clear()
	_sheltered = false
	_rolling = 0.0
	_planet = ""
	_strength = 1.0
	_set_wet_materials(0.0)  # (dry, should any outlive their world in a cache)
	_wet_materials.clear()


# How strong the weather is now: held, a Battlefront map's always full, or
# a Galaxies planet's spells.
func _strength_now() -> float:
	if _held >= 0.0:
		return _held
	if not _profile.has("chance"):
		return 1.0
	return strength_at(_planet, float(_profile["chance"]), Time.get_unix_time_from_system())


# The world's own lit, opaque materials (Galaxies' buildings and props,
# Battlefront's platforms), to darken and smooth as the ground gets wet.
# Its ground and people are shaders reading Lighting's "wetness".
func _gather_wet_materials(world: Node) -> void:
	for node: Node in world.find_children("*", "MeshInstance3D", true, false):
		var mesh := node as MeshInstance3D
		if mesh.mesh == null:
			continue
		for surface in mesh.mesh.get_surface_count():
			var material := mesh.get_active_material(surface) as BaseMaterial3D
			if material == null or _wet_materials.has(material) \
					or material.shading_mode == BaseMaterial3D.SHADING_MODE_UNSHADED \
					or material.transparency != BaseMaterial3D.TRANSPARENCY_DISABLED:
				continue
			_wet_materials[material] = [material.albedo_color, material.roughness]


func _set_wet_materials(wet: float) -> void:
	_wet_shown = wet
	for material: BaseMaterial3D in _wet_materials:
		if not is_instance_valid(material):
			continue
		var dry: Array = _wet_materials[material]
		var albedo: Color = dry[0]
		material.albedo_color = Color(albedo.r * (1.0 - WET_DARKEN * wet), albedo.g * (1.0 - WET_DARKEN * wet),
				albedo.b * (1.0 - WET_DARKEN * wet), albedo.a)
		material.roughness = float(dry[1]) * (1.0 - WET_SMOOTH * wet)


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
		# Gone under the first thing over it (the roof height field).
		if kind != "mist":
			process.collision_mode = ParticleProcessMaterial.COLLISION_HIDE_ON_CONTACT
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
	if kind != "mist":
		_shelter = GPUParticlesCollisionHeightField3D.new()
		_shelter.name = "Roofs"
		_shelter.size = Vector3(_box.x + SHELTER_STEP * 2.0, SHELTER_HEIGHT, _box.z + SHELTER_STEP * 2.0)
		_shelter.resolution = GPUParticlesCollisionHeightField3D.RESOLUTION_256
		_shelter.update_mode = GPUParticlesCollisionHeightField3D.UPDATE_MODE_WHEN_MOVED
		_shelter.heightfield_mask = SHELTER_MASK
		_root.add_child(_shelter)
		_shelter_wait = 0.0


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
			else:
				material.albedo_texture = puff_texture()  # (never a bare square)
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
		_:  # mist: big soft motes, round puffs fading to nothing at the rim,
			# and where one meets a wall or the ground (bug report 352: drawn
			# without a texture they were flat grey squares all over the sky).
			quad.size = Vector2(2.5, 2.5)
			material.albedo_color = Color(0.85, 0.9, 0.85, 0.1)  # (the middle's: the rim's 0)
			material.albedo_texture = puff_texture()
			material.proximity_fade_enabled = true
			material.proximity_fade_distance = 1.5
	if _profile.has("tint"):
		material.albedo_color = _profile["tint"]
	quad.material = material
	return quad


# A mote's puff: white, round, its alpha 1 in the middle falling smoothly
# to 0 at the rim and beyond it (the corners), so no quad shows its edges.
static var _puff: ImageTexture


static func puff_image(size := 64) -> Image:
	var image := Image.create_empty(size, size, false, Image.FORMAT_RGBA8)
	var half := size * 0.5
	for y in size:
		for x in size:
			var r := Vector2(x + 0.5 - half, y + 0.5 - half).length() / half
			var a := 0.0 if r >= 1.0 else pow(1.0 - r * r, 2.0)
			image.set_pixel(x, y, Color(1, 1, 1, a))
	return image


static func puff_texture() -> ImageTexture:
	if _puff == null:
		var image := puff_image()
		image.generate_mipmaps()
		_puff = ImageTexture.create_from_image(image)
	return _puff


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


# Each frame: how strong it is (its spell's), the particles and the roofs
# over them following the camera (none in a Galaxies room: in_room),
# lightning, the wet world, and the ambience (muffled in a room or a rain
# shadow).
func update(camera_position: Vector3, delta: float, in_room := false) -> void:
	if _root == null or _profile.is_empty():
		return
	_spell_wait -= delta
	if _spell_wait <= 0.0:
		_spell_wait = 1.0
		_strength = _strength_now()
	_sheltered = not _rain_shadows.is_empty() and in_rain_shadow(_rain_shadows, camera_position)
	for particles in _particles:
		particles.global_position = camera_position + Vector3.UP * (_box.y * 0.25)
		particles.amount_ratio = _strength
		particles.emitting = _strength > 0.01
		particles.visible = not in_room
	_follow_roofs(camera_position, delta)
	if _player != null:
		var loud := float(_profile["hiss"]) * _strength * (0.35 if in_room or _sheltered else 1.0)
		_player.volume_db = linear_to_db(maxf(loud, 0.0001))
	if absf(Lighting.wetness() - _wet_shown) > 0.02:
		_set_wet_materials(Lighting.wetness())
	if _flash_light != null:
		_next_flash -= delta
		if _next_flash <= 0.0 and _strength < STORM:
			_next_flash = 4.0  # (no storm now: look again in a while)
		elif _next_flash <= 0.0:
			_flash = 1.0
			_next_flash = _rng.randf_range(7.0, 20.0)
			_thunder_in = _rng.randf_range(0.4, 2.5)  # the strike's distance
			var bearing := _rng.randf() * TAU
			var height := deg_to_rad(_rng.randf_range(40.0, 75.0))
			var toward := Vector3(cos(bearing) * cos(height), sin(height), sin(bearing) * cos(height))
			_flash_light.basis = Basis.looking_at(-toward, Vector3.UP)
		_flash = maxf(0.0, _flash - delta * 5.0)
		var flicker := _flash * (0.6 + 0.4 * sin(_flash * 40.0))
		_flash_light.visible = flicker > 0.005
		_flash_light.light_energy = flicker * 3.5
		if _environment != null:
			_environment.ambient_light_energy = _ambient_energy + flicker * 1.5
			_environment.fog_light_energy = 1.0 + flicker * 1.2
		if _thunder_in >= 0.0:
			_thunder_in -= delta
			if _thunder_in < 0.0:
				_rumble = 1.0
	_gust = 0.6 + 0.4 * sin(Time.get_ticks_msec() * 0.0004) * sin(Time.get_ticks_msec() * 0.00013)
	# Rolling fog: the gusts swell and thin it, slowly.
	Lighting.set_weather_strength(_strength, 1.0 + _rolling * (_gust - 0.6))
	if Lighting.has_mist():
		Lighting.move_mist(camera_position, _ground_under(camera_position))
	_splash(camera_position, delta)
	_fill_audio()


# The roof height field over the camera: moved a step at a time (moving
# draws it again), and drawn again now and then where it is (a door opened,
# a building streamed in, a map's objects loaded).
func _follow_roofs(camera_position: Vector3, delta: float) -> void:
	if _shelter == null or not _shelter.is_inside_tree():
		return
	var at := Vector3(snappedf(camera_position.x, SHELTER_STEP),
			snappedf(camera_position.y + SHELTER_LIFT, SHELTER_STEP * 2.0),
			snappedf(camera_position.z, SHELTER_STEP))
	_shelter_wait -= delta
	if not _shelter.global_position.is_equal_approx(at):
		_shelter.global_position = at
		_shelter_wait = SHELTER_REDRAW
	elif _shelter_wait <= 0.0:
		_shelter_wait = SHELTER_REDRAW
		RenderingServer.particles_collision_height_field_update(_shelter.get_base())


# The ground under the camera (its eye's height under it if unknown).
func _ground_under(at: Vector3) -> float:
	var client: Object = _host.get("_client") if _host != null and is_instance_valid(_host) else null
	if client == null:
		return at.y - 1.7
	var ground := float(client.get_ground_height(at.x, at.z, at.y + 2.0))
	return ground if ground > -1e6 else at.y - 1.7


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
# gusting noise); thunder rumbles under it. A sample at a time, so in C++
# (SwbfoNoiseSynth, godot/src/swbfo_pose.cpp): about 1.7 ms a frame here.
func _fill_audio() -> void:
	if _playback == null:
		return
	_rumble = _synth.fill(_playback, str(_profile["kind"]) == "rain", _gust, _rumble)
