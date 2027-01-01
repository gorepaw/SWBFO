# Live 3D diagonal-framed scrolling planetary backdrop for the main menu:
# 3 SubViewports (each its own World3D) render active over-city views of
# Galaxies' planets at dramatic times of day, complete with orbiting cameras
# and starfighter flybys + laser bolts over the rooftops. A full-screen
# CanvasItem shader (menu_backdrop.gdshader) slices them into wide scrolling
# diagonal panels separated by glowing cyan/gold seams. When a slice scrolls
# off the left edge, its SubViewport recycles off-screen on the right and
# loads the next planet in the 10-planet tour.
#
# Only the 3 planets on show (and the next one, being read) are ever held:
# the one scrolling off is freed. The next planet's files (its whole-planet
# heightfield, its ground textures, its objects file and its ~50-160 glTF
# models) are read on a thread of its own during the ~29 s its slot is on
# show, so the recycle itself only places copies. (The owner, 2026-12-27:
# the menu froze for good after a few minutes. Each recycle read all of that
# on the main thread, seconds a time, every 29 s; see
# menu_backdrop_cycle_test.gd.) A Thread, not a WorkerThreadPool task:
# ResourceLoader.load() inside a pool task hands the load to another pool
# task, and that one drops the last reference to its load token without
# freeing it, one leaked object per texture loaded (~200 a planet).
extends Control

const Lighting = preload("res://rendering/lighting.gd")
const TerrainTool = preload("res://tools/render_terrain.gd")
const SwgCity = preload("res://rendering/swg_city.gd")
const SwgWater = preload("res://rendering/swg_water.gd")
const Bf2Map = preload("res://rendering/bf2_map.gd")
const TATOOINE_SKY = preload("res://rendering/tatooine_sky.gdshader")
const BACKDROP_SHADER = preload("res://rendering/menu_backdrop.gdshader")

const SLOT_COUNT := 3
const SLICE_W := 0.64          # wide panels (~1230px at 1920p): 2 full panoramas + 3rd entering/leaving
const SLANT_TAN := 0.40        # ~21.8 deg diagonal slant
const SCROLL_SPEED := 0.022    # screen widths / s (~42 px/s at 1920p: calm, cinematic glide)
const BACKDROP_RADIUS := 230.0 # m of outdoor city buildings around each city's middle
const FLYBY_EVERY := 11.0      # s between starfighter passes per planet
const FLYBY_SPEED := 92.0      # m/s
const FLYERS := [
	"res://imported_assets/vehicles/all_fly_xwing_sc/all_fly_xwing.gltf",
	"res://imported_assets/vehicles/imp_fly_tiefighter_sc/imp_fly_tiefighter.gltf",
]

# The 10 planets in the scrolling tour: each city's Galaxies (x, z), ground
# elevation, dramatic hour of day (golden hour dusk, twilight, sunrise, etc.),
# camera orbit height/radius, and starting yaw.
const PLANETS := [
	{"name": "tatooine", "gx": 3550.0, "gz": -4780.0, "y": 6.0, "hour": 17.75, "height": 44.0, "reach": 148.0, "yaw": 0.4},
	{"name": "naboo", "gx": 1799.0, "gz": 2709.0, "y": 12.9, "hour": 17.35, "height": 48.0, "reach": 152.0, "yaw": 1.1},
	{"name": "corellia", "gx": -150.0, "gz": -4440.0, "y": 28.4, "hour": 17.65, "height": 110.0, "reach": 220.0, "yaw": 4.1},
	{"name": "dathomir", "gx": -85.0, "gz": -1600.0, "y": 18.0, "hour": 17.9, "height": 42.0, "reach": 136.0, "yaw": 0.8},
	{"name": "talus", "gx": 422.0, "gz": -3004.0, "y": 5.7, "hour": 6.65, "height": 88.0, "reach": 190.0, "yaw": 1.7},
	{"name": "rori", "gx": -5241.0, "gz": -2281.0, "y": 80.6, "hour": 17.4, "height": 46.0, "reach": 144.0, "yaw": 2.6},
	{"name": "dantooine", "gx": -4224.0, "gz": -2400.0, "y": 4.2, "hour": 17.8, "height": 42.0, "reach": 138.0, "yaw": 0.3},
	{"name": "lok", "gx": 445.0, "gz": 5127.0, "y": 12.8, "hour": 17.6, "height": 44.0, "reach": 142.0, "yaw": 1.4},
	{"name": "yavin4", "gx": -312.0, "gz": 4865.0, "y": 34.8, "hour": 6.75, "height": 44.0, "reach": 135.0, "yaw": 2.2},
	{"name": "endor", "gx": 3221.0, "gz": -3471.0, "y": 24.3, "hour": 16.9, "height": 46.0, "reach": 138.0, "yaw": 0.9},
]

var _rect: ColorRect
var _mat: ShaderMaterial
var _slots: Array = []          # [{vp, root, cam, env, sun, flyers, bolts, x, planet_idx, orbit_t, flyby_t, ...}]
var _available: Array = []      # entries from PLANETS whose terrain bakes exist locally
var _next_planet := 0
var _active := true
var _blur_target := 0.0
var _blur_now := 0.0
var _flyer_templates: Array = []  # preloaded Node3D prototypes [xwing, tie]
var _headless := false
var _prep_thread: Thread          # reading the next planet; null none
var _prep: Dictionary = {}        # what it read (_prepare), for planet _prep_idx
var _prep_idx := -1
var _ripples: Texture2DArray      # the water's ripple frames, made once and shared
var _ripples_made := false
# Tests: build the strip headless too (it's skipped there otherwise), and how
# many planets have been loaded into recycled slots so far.
var build_headless := false
var recycles := 0


func _init() -> void:
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_IGNORE


func _ready() -> void:
	_headless = DisplayServer.get_name().to_lower().contains("headless")
	_rect = ColorRect.new()
	_rect.set_anchors_preset(Control.PRESET_FULL_RECT)
	_rect.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_mat = ShaderMaterial.new()
	_mat.shader = BACKDROP_SHADER
	_mat.set_shader_parameter("slice_w", SLICE_W)
	_mat.set_shader_parameter("slant_tan", SLANT_TAN)
	_rect.material = _mat
	add_child(_rect)

	if _headless and not build_headless:
		set_process(false)
		return

	_discover_planets()
	_load_flyer_templates()

	# Optional scroll offset (SWBFO_MENU_OFFSET, in slices) for deterministic screenshots.
	var start_shift := 0.0
	var env_off := OS.get_environment("SWBFO_MENU_OFFSET")
	if env_off.is_valid_float():
		start_shift = float(env_off)

	# Place 3 wide slices starting slightly left so Tatooine dusk + Naboo open the screen immediately.
	var vp_dim := _slot_resolution()
	for i in SLOT_COUNT:
		var slot := _make_slot(i, vp_dim)
		slot["x"] = -0.14 + float(i) * SLICE_W - start_shift
		# Wrap if SWBFO_MENU_OFFSET pushed slots past the left edge.
		while float(slot["x"]) + SLICE_W <= 0.0:
			slot["x"] = float(slot["x"]) + float(SLOT_COUNT) * SLICE_W
		_slots.append(slot)
		_mat.set_shader_parameter("tex%d" % i, slot["vp"].get_texture())
		if not _available.is_empty():
			var idx := (i + int(floor(maxf(0.0, start_shift / SLICE_W)))) % _available.size()
			_load_planet_into_slot(slot, idx)
			_next_planet = (idx + 1) % _available.size()
	_sync_shader()
	_start_prep(_next_planet)


func set_active(on: bool) -> void:
	_active = on
	visible = on
	for slot: Dictionary in _slots:
		var vp: SubViewport = slot["vp"]
		vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS if on and _slot_visible(slot) else SubViewport.UPDATE_DISABLED


func set_softened(on: bool) -> void:
	_blur_target = 1.0 if (on and Lighting.quality >= Lighting.MEDIUM) else 0.0


func _process(delta: float) -> void:
	if not _active or _slots.is_empty():
		return
	advance(minf(delta, 0.05))


# Scrolls the strip on by `dt` seconds (each frame: _process; a test calls it
# with more to run through the tour quickly).
func advance(dt: float) -> void:
	_blur_now = move_toward(_blur_now, _blur_target, dt * 4.0)

	# Keep SubViewport resolution in step with window resizes.
	var want_dim := _slot_resolution()
	var total_span := float(SLOT_COUNT) * SLICE_W
	for i in _slots.size():
		var slot: Dictionary = _slots[i]
		var vp: SubViewport = slot["vp"]
		if vp.size != want_dim:
			vp.size = want_dim

		slot["x"] = float(slot["x"]) - SCROLL_SPEED * dt
		# Once completely off the left edge, recycle off-screen on the right with the next planet!
		if float(slot["x"]) + SLICE_W <= -0.02:
			slot["x"] = float(slot["x"]) + total_span
			if _available.size() > SLOT_COUNT:
				_load_planet_into_slot(slot, _next_planet)
				_next_planet = (_next_planet + 1) % maxi(1, _available.size())
				recycles += 1
				_start_prep(_next_planet)

		var vis := _slot_visible(slot)
		vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS if vis else SubViewport.UPDATE_DISABLED
		if vis:
			_step_slot(slot, dt)

	_sync_shader()


func _slot_visible(slot: Dictionary) -> bool:
	var vs := get_viewport_rect().size
	var aspect := maxf(vs.x / maxf(vs.y, 1.0), 0.5)
	var slant_u := SLANT_TAN / aspect
	var x0 := float(slot["x"])
	return x0 + SLICE_W > -0.02 and x0 < 1.0 + slant_u + 0.02


func _exit_tree() -> void:
	_drop_prep()
	for proto in _flyer_templates:
		if proto is Node and is_instance_valid(proto):
			(proto as Node).free()
	_flyer_templates.clear()


func _slot_resolution() -> Vector2i:
	var vs := get_viewport_rect().size
	if vs.x < 64.0 or vs.y < 64.0:
		return Vector2i(1152, 648)
	# Match crisp display density while keeping 2-3 live 3D SubViewports at 60+ FPS.
	var scale := 0.64 if Lighting.quality >= Lighting.HIGH else 0.52
	var w := clampi(int(round(vs.x * scale)), 640, 1280)
	var h := clampi(int(round(vs.y * scale)), 360, 720)
	return Vector2i(w, h)


func _sync_shader() -> void:
	if _mat == null:
		return
	for i in _slots.size():
		_mat.set_shader_parameter("x%d" % i, float(_slots[i]["x"]))
	_mat.set_shader_parameter("viewport_size", get_viewport_rect().size)
	_mat.set_shader_parameter("blur_mix", _blur_now)


func _discover_planets() -> void:
	_available.clear()
	for p: Dictionary in PLANETS:
		var bake := "res://imported_assets/terrain/" + str(p["name"])
		if p["name"] == "tatooine" and not FileAccess.file_exists(bake + ".json"):
			bake = "res://imported_assets/terrain/tatooine_mos_eisley"
		if FileAccess.file_exists(bake + ".json") and FileAccess.file_exists(bake + ".r32"):
			var entry := p.duplicate()
			entry["bake"] = bake
			_available.append(entry)


func _load_flyer_templates() -> void:
	_flyer_templates.clear()
	for path: String in FLYERS:
		if not FileAccess.file_exists(path):
			_flyer_templates.append(null)
			continue
		var doc := GLTFDocument.new()
		var state := GLTFState.new()
		if doc.append_from_file(ProjectSettings.globalize_path(path), state) == OK:
			var flyer := doc.generate_scene(state) as Node3D
			Bf2Map.show_baked_colors(flyer)
			_flyer_templates.append(flyer)
		else:
			_flyer_templates.append(null)


func _make_slot(index: int, dim: Vector2i) -> Dictionary:
	var vp := SubViewport.new()
	vp.name = "BackdropSlot%d" % index
	vp.own_world_3d = true
	vp.world_3d = World3D.new()
	vp.size = dim
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	vp.msaa_3d = Viewport.MSAA_DISABLED
	vp.positional_shadow_atlas_size = 0
	add_child(vp)

	var root := Node3D.new()
	root.name = "Root"
	vp.add_child(root)

	var cam := Camera3D.new()
	cam.fov = 55.0
	cam.far = 3600.0
	root.add_child(cam)

	var we := WorldEnvironment.new()
	root.add_child(we)

	var sun := DirectionalLight3D.new()
	root.add_child(sun)

	var world_holder := Node3D.new()
	world_holder.name = "Planet"
	root.add_child(world_holder)

	return {
		"index": index,
		"vp": vp,
		"root": root,
		"world": world_holder,
		"cam": cam,
		"we": we,
		"sun": sun,
		"second_sun": null,
		"moon": null,
		"flyers": [] as Array[Node3D],
		"bolts": [] as Array[MeshInstance3D],
		"x": 0.0,
		"planet_idx": -1,
		"orbit_t": float(index) * 19.0,
		"flyby_t": 2.5 + float(index) * 3.8,
		"flyby_from": Vector3.ZERO,
		"flyby_dir": Vector3.FORWARD,
		"height": 46.0,
		"reach": 148.0,
		"yaw": 0.0,
	}


func _load_planet_into_slot(slot: Dictionary, idx: int) -> void:
	if _available.is_empty():
		return
	var p: Dictionary = _available[idx % _available.size()]
	slot["planet_idx"] = idx
	slot["height"] = float(p["height"])
	slot["reach"] = float(p["reach"])
	slot["yaw"] = float(p["yaw"])
	slot["orbit_t"] = 0.0
	slot["flyby_t"] = 3.0 + float(slot["index"]) * 2.5

	# Clear previous planet geometry and flyers.
	var old_world: Node3D = slot["world"]
	if old_world != null and is_instance_valid(old_world):
		old_world.queue_free()
	# Its files, read already on the prep thread (or read now if they aren't).
	var prep := _take_prep(idx)
	var holder := Node3D.new()
	holder.name = "Planet_" + str(p["name"])
	(slot["root"] as Node3D).add_child(holder)
	slot["world"] = holder
	slot["flyers"] = [] as Array[Node3D]
	slot["bolts"] = [] as Array[MeshInstance3D]

	# Configure this planet's sky, sun, dusk/twilight lighting, and fog independently
	# (never touching Lighting's global singleton state so multiple planets coexist cleanly).
	_setup_planet_atmosphere(slot, holder, str(p["name"]), float(p["hour"]))

	var bake: String = p["bake"]
	var gx := float(p["gx"])
	var gz := float(p["gz"])
	var gy := float(p["y"])
	var offset := Vector3(gx, -gy, -gz)

	if prep.get("terrain", false):
		var mesh := MeshInstance3D.new()
		mesh.mesh = prep["terrain_mesh"]
		mesh.material_override = prep["terrain_material"]
		mesh.position = offset
		holder.add_child(mesh)

	if SwgCity.has_city(bake):
		var city := Node3D.new()
		city.position = offset
		holder.add_child(city)
		var loaded: Dictionary = prep.get("city", {})
		SwgCity.add_objects(city, bake, false, Vector2(-gx, gz), BACKDROP_RADIUS, true, Transform3D.IDENTITY, "", loaded)
		SwgCity.free_loaded(loaded)

	# Lakes/rivers/sea where the planet has water (Naboo, Corellia, Rori, Talus...).
	var water_root := Node3D.new()
	water_root.position = offset
	holder.add_child(water_root)
	var we: WorldEnvironment = slot["we"]
	SwgWater.add_water(water_root, bake, slot["sun"], we.environment.fog_light_color, _shared_ripples())

	_add_flyers_to_slot(slot, holder)
	_step_slot(slot, 0.016)


# Reads planet `p`'s files into `into` (on the prep thread, or here): its
# terrain mesh and ground material ("terrain": true with "terrain_mesh" and
# "terrain_material", if its bake's .json reads) and its city's objects and
# models (SwgCity.load_objects: "city"). Touches no node in the tree.
static func _prepare(p: Dictionary, into: Dictionary) -> void:
	var bake: String = p["bake"]
	var gx := float(p["gx"])
	var gz := float(p["gz"])
	var meta: Variant = JSON.parse_string(FileAccess.get_file_as_string(bake + ".json"))
	if meta is Dictionary:
		var mesh: Mesh = null
		if ClassDB.class_exists("SwbfoTerrain"):
			var swbfo_t: Object = ClassDB.instantiate("SwbfoTerrain")
			if swbfo_t.load_bake(ProjectSettings.globalize_path(bake)) == OK:
				var ox := float(meta["origin_x"])
				var oz := float(meta["origin_z"])
				var sp := float(meta["spacing"])
				var c0 := clampi(int((gx - ox) / sp) - 256, 0, int(meta["samples"]) - 2)
				var r0 := clampi(int((gz - oz) / sp) - 256, 0, int(meta["samples"]) - 2)
				mesh = swbfo_t.build_chunk(c0, r0, 512, 2, 0.0)
		if mesh == null:
			var heights := FileAccess.get_file_as_bytes(bake + ".r32").to_float32_array()
			mesh = TerrainTool.build_mesh(heights, int(meta["samples"]), float(meta["spacing"]),
					Vector2(float(meta["origin_x"]), float(meta["origin_z"])), 4)
		into["terrain"] = true
		into["terrain_mesh"] = mesh
		into["terrain_material"] = TerrainTool.build_material(bake, meta)
	if SwgCity.has_city(bake):
		into["city"] = SwgCity.load_objects(bake, false, Vector2(-gx, gz), BACKDROP_RADIUS, true)


# Starts reading planet `idx` on its own thread, unless it's read or being read.
func _start_prep(idx: int) -> void:
	if _available.size() <= SLOT_COUNT or _prep_thread != null or _prep_idx == idx:
		return
	_drop_prep()  # (another planet's: not wanted now)
	var entry: Dictionary = _available[idx % _available.size()]
	var into := {}
	var thread := Thread.new()
	if thread.start(func() -> void: _prepare(entry, into), Thread.PRIORITY_LOW) != OK:
		return  # (read when it's wanted, then: _take_prep)
	_prep_thread = thread
	_prep = into
	_prep_idx = idx


# Planet `idx`'s files: as the thread read them (waited for if it's still
# going), or read here and now.
func _take_prep(idx: int) -> Dictionary:
	_finish_prep_thread()
	if _prep_idx == idx:
		var done := _prep
		_prep = {}
		_prep_idx = -1
		return done
	var made := {}
	_prepare(_available[idx % _available.size()], made)
	return made


# Waits for the thread, doing the drawing's queued work meanwhile: a glTF
# made off the main thread asks the drawing things that only the main thread
# answers (rendering/worker_tasks.gd, bug report 99), so waiting outright
# would hang.
func _finish_prep_thread() -> void:
	if _prep_thread == null:
		return
	while _prep_thread.is_alive():
		RenderingServer.force_sync()
		OS.delay_usec(500)
	_prep_thread.wait_to_finish()
	_prep_thread = null


# Lets go of what was read ahead (its model templates freed).
func _drop_prep() -> void:
	_finish_prep_thread()
	if _prep.has("city"):
		SwgCity.free_loaded(_prep["city"])
	_prep = {}
	_prep_idx = -1


# Whether the next planet is still being read (tests wait for it).
func prep_busy() -> bool:
	return _prep_thread != null and _prep_thread.is_alive()


func _shared_ripples() -> Texture2DArray:
	if not _ripples_made:
		_ripples = SwgWater._ripples()
		_ripples_made = true
	return _ripples


func _planet_look(planet: String) -> Dictionary:
	var look := {}
	var file := ConfigFile.new()
	if file.load("res://hubs/%s_look.ini" % planet) != OK:
		return look
	for key: String in file.get_section_keys("look") if file.has_section("look") else PackedStringArray():
		var rgb := str(file.get_value("look", key)).split(" ", false)
		if rgb.size() >= 3:
			look[key] = Color(float(rgb[0]), float(rgb[1]), float(rgb[2]))
		elif rgb.size() == 1:
			look[key] = float(rgb[0])
	return look


func _setup_planet_atmosphere(slot: Dictionary, holder: Node3D, planet: String, hour: float) -> void:
	var look := _planet_look(planet)
	var env := Environment.new()
	var sky_mat := ShaderMaterial.new()
	sky_mat.shader = TATOOINE_SKY
	for key: String in look:
		if key.ends_with("_color"):
			sky_mat.set_shader_parameter(key, look[key])
	var sky := Sky.new()
	sky.sky_material = sky_mat
	env.sky = sky
	env.background_mode = Environment.BG_SKY
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.ambient_light_sky_contribution = 0.75
	env.fog_enabled = true
	env.fog_mode = Environment.FOG_MODE_EXPONENTIAL
	env.fog_density = Lighting.SWG_HAZE * float(look.get("haze", 1.0)) * 1.15
	env.fog_aerial_perspective = 0.65
	env.fog_sky_affect = 0.35
	env.glow_enabled = true
	env.glow_intensity = 0.45
	env.glow_bloom = 0.08
	Lighting._tonemap(env)
	Lighting._brighten(env)

	# Compute sun elevation, dusk glow, and sky colors from Lighting.gd's exact clock formulas.
	var height := Lighting.SUN_HIGHEST * sin((hour - 6.0) / 12.0 * PI)
	var yaw := Lighting.SUN_YAW_AT_15 + (hour - 15.0) * 15.0
	var daylight := smoothstep(-10.0, 8.0, height)
	var dusk := 1.0 - smoothstep(2.0, 18.0, absf(height - 2.0))
	var up := smoothstep(-2.0, 6.0, height)

	var sun: DirectionalLight3D = slot["sun"]
	sun.rotation_degrees = Vector3(-height, yaw, 0.0)
	sun.visible = height > -2.5
	var base_sun_color: Color = look.get("sun", Color(1.0, 0.95, 0.86))
	sun.light_color = base_sun_color.lerp(Lighting.DUSK_LIGHT, dusk * 0.72)
	sun.light_energy = 1.45 * up
	sun.shadow_enabled = Lighting.quality >= Lighting.MEDIUM
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_2_SPLITS
	sun.directional_shadow_max_distance = 240.0
	sun.directional_shadow_fade_start = 0.85
	sun.directional_shadow_split_1 = 0.30
	sun.directional_shadow_blend_splits = false

	var base_fog: Color = look.get("fog", Color(0.86, 0.77, 0.63))
	var fog_col := base_fog.lerp(Lighting.DUSK_LIGHT * base_fog.get_luminance() * 1.35, dusk * 0.42)
	env.fog_light_color = Lighting.NIGHT_FOG.lerp(fog_col, daylight)
	env.fog_sun_scatter = 0.16 * daylight
	env.ambient_light_color = Lighting.NIGHT_AMBIENT.lerp(Color(0.55, 0.58, 0.65), daylight)
	env.ambient_light_sky_contribution = lerpf(0.35, 0.75, daylight)

	sky_mat.set_shader_parameter("daylight", daylight)
	sky_mat.set_shader_parameter("dusk", dusk)
	sky_mat.set_shader_parameter("stars", 1.0 - smoothstep(-14.0, -4.0, height))

	# Second sun (Tatooine's Tatoo II, etc.)
	var second_col: Color = look.get("sun_b_color", Color(1.0, 0.74, 0.45))
	if second_col.get_luminance() > 0.01:
		var s2 := Lighting._light("SecondSun", second_col, Lighting.SECOND_SUN_ENERGY * up)
		s2.basis = Lighting._second_sun_basis(sun)
		s2.visible = sun.visible
		holder.add_child(s2)

	var we: WorldEnvironment = slot["we"]
	we.environment = env


func _add_flyers_to_slot(slot: Dictionary, holder: Node3D) -> void:
	if _flyer_templates.size() < 2 or _flyer_templates[0] == null or _flyer_templates[1] == null:
		return
	var flyers: Array[Node3D] = slot["flyers"]
	for i in 3:
		var proto: Node3D = _flyer_templates[0 if i == 0 else 1]
		var ship := proto.duplicate() as Node3D
		ship.visible = false
		holder.add_child(ship)
		flyers.append(ship)

	# Glowing green/red laser bolt streaks chasing the X-wing across the sky!
	var bolts: Array[MeshInstance3D] = slot["bolts"]
	for i in 2:
		var m := MeshInstance3D.new()
		var box := BoxMesh.new()
		box.size = Vector3(0.45, 0.45, 16.0)
		m.mesh = box
		var mat := StandardMaterial3D.new()
		mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		mat.albedo_color = Color(0.55, 1.0, 0.65) if i == 0 else Color(1.0, 0.45, 0.35)
		mat.emission_enabled = true
		mat.emission = Color(0.2, 1.0, 0.35) if i == 0 else Color(1.0, 0.25, 0.18)
		mat.emission_energy_multiplier = 4.0
		m.material_override = mat
		m.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		m.visible = false
		holder.add_child(m)
		bolts.append(m)


func _step_slot(slot: Dictionary, delta: float) -> void:
	slot["orbit_t"] = float(slot["orbit_t"]) + delta
	var ot := float(slot["orbit_t"])
	var angle := float(slot["yaw"]) + ot * 0.024
	var reach := float(slot["reach"]) + 24.0 * sin(ot * 0.05)
	var cam: Camera3D = slot["cam"]
	cam.global_position = Vector3(sin(angle) * reach, float(slot["height"]) + 6.0 * sin(ot * 0.07), cos(angle) * reach)
	cam.look_at(Vector3(0.0, 9.0, 0.0), Vector3.UP)

	var flyers: Array[Node3D] = slot["flyers"]
	if flyers.size() < 3:
		return
	var ft := float(slot["flyby_t"]) + delta
	if ft >= FLYBY_EVERY:
		ft = 0.0
		var across := cam.global_basis.x.slide(Vector3.UP).normalized()
		var side := 1.0 if randf() < 0.5 else -1.0
		slot["flyby_dir"] = (across * side + Vector3(randf_range(-0.25, 0.25), 0.0, randf_range(-0.25, 0.25))).normalized()
		slot["flyby_from"] = Vector3(0.0, randf_range(50.0, 76.0), 0.0) - (slot["flyby_dir"] as Vector3) * 520.0
	slot["flyby_t"] = ft

	var fdir: Vector3 = slot["flyby_dir"]
	var lead: Vector3 = (slot["flyby_from"] as Vector3) + fdir * FLYBY_SPEED * ft
	var offsets := [Vector3.ZERO, Vector3(-13.0, 3.0, 0.0), Vector3(11.0, -3.5, 0.0)]
	var trail := [0.0, 50.0, 66.0]
	var basis := Basis.looking_at(-fdir, Vector3.UP)
	var in_view := ft * FLYBY_SPEED < 1150.0
	for i in flyers.size():
		var ship := flyers[i]
		var weave := Vector3(0.0, sin(ft * 1.7 + i) * 2.8, 0.0) + basis * Vector3(sin(ft * 1.3 + i) * 5.5, 0.0, 0.0)
		ship.global_position = lead - fdir * float(trail[i]) + basis * (offsets[i] as Vector3) + weave
		ship.global_basis = basis.rotated(fdir, sin(ft * 1.3 + i) * 0.35)
		ship.visible = in_view

	# Periodically streak green TIE laser bolts from the trailing TIEs toward the X-wing!
	var bolts: Array[MeshInstance3D] = slot["bolts"]
	for i in bolts.size():
		var bolt := bolts[i]
		var cycle := fmod(ft * 1.6 + float(i) * 0.5, 1.0)
		if in_view and cycle < 0.55:
			var shooter := flyers[1 + (i % 2)].global_position
			var target := flyers[0].global_position + fdir * 12.0
			bolt.global_position = shooter.lerp(target, cycle / 0.55)
			bolt.global_basis = basis
			bolt.visible = true
		else:
			bolt.visible = false
