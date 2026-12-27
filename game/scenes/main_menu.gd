# Main menu scene: Galaxies backdrop, Battlefront II-styled title screen
# (New Character, Character Select, Join Server, Settings, Discord, Quit;
# the galaxy's status and swbfo.com's news beside them: TitleFeed), and
# transitions to the 3D Character Creator, Character Select (Load
# Character, with its 3D preview) and Settings screens.
extends Node3D

const Bf2Art = preload("res://ui/bf2_art.gd")
const Bf2Screen = preload("res://ui/bf2_screen.gd")
const Settings = preload("res://ui/settings.gd")
const Lighting = preload("res://rendering/lighting.gd")
const SettingsScreen = preload("res://ui/settings_screen.gd")
const LoadCharacterScreen = preload("res://ui/load_character_screen.gd")
const CharacterCreatorScreen = preload("res://ui/character_creator_screen.gd")
const CharacterStage = preload("res://rendering/character_stage.gd")
const CharacterPreview = preload("res://ui/character_preview.gd")
const TerrainTool = preload("res://tools/render_terrain.gd")
const TATOOINE_SKY = preload("res://rendering/tatooine_sky.gdshader")
const Bf2Audio = preload("res://audio/bf2_audio.gd")
const MusicPlayer = preload("res://audio/music_player.gd")
const UiSounds = preload("res://audio/ui_sounds.gd")
const GameSession = preload("res://scenes/game_session.gd")
const DISCORD_URL := "https://discord.gg/phyKtzWT9"
const LoadingScreen = preload("res://ui/loading_screen.gd")
const SwgCity = preload("res://rendering/swg_city.gd")
const TitleFeed = preload("res://ui/title_feed.gd")
const ShellArt = preload("res://ui/shell_art.gd")
# The backdrop: Mos Eisley itself (its buildings, round its middle), with
# starfighters crossing its sky now and then.
const BACKDROP_CENTER := Vector3(3550.0, -5.0, 4780.0)  # Galaxies (3550, -4780), Mos Eisley's middle, at the origin
const BACKDROP_RADIUS := 260.0
const FLYBY_EVERY := 14.0    # s between starfighter passes
const FLYBY_SPEED := 90.0    # m/s
const FLYERS := ["res://imported_assets/vehicles/all_fly_xwing_sc/all_fly_xwing.gltf",
		"res://imported_assets/vehicles/imp_fly_tiefighter_sc/imp_fly_tiefighter.gltf"]

const HUD_DIR := "res://imported_assets/hud"
const AUDIO_DIR := "res://imported_assets/audio"
const TERRAIN_BAKE := "res://imported_assets/terrain/tatooine"
const TERRAIN_BAKE_FALLBACK := "res://imported_assets/terrain/tatooine_mos_eisley"
const WORLD_DB := "res://world.sqlite"

var _art: RefCounted
var _settings: Settings
var _store: Object
var _audio: Bf2Audio
var _camera: Camera3D
var _backdrop: Node3D
var _stage: CharacterStage
var _stage_target := Vector3.ZERO  # where the camera looks in the creator (eased to stage_camera's)
# The creator's studio (_build_studio): the stage on Character Select's
# plinth, lit as it is, against the dark; the city, its sky and its sun
# put away meanwhile.
var _studio: Node3D
var _world_env: WorldEnvironment
var _menu_env: Environment
var _studio_env: Environment
var _sun: DirectionalLight3D
var _menu_overlay: Control
var _settings_screen: Control
var _load_screen: Control
var _creator_screen: Control
var _loading_screen: LoadingScreen
var _mode := "main"
var _orbit_time := 0.0
var _flyers: Array[Node3D] = []   # an X-wing, chased by TIEs
var _flyby_time := 4.0           # s into a pass (the first soon after the menu opens)
var _flyby_from := Vector3.ZERO
var _flyby_dir := Vector3.FORWARD
var _status_msg := ""
var _join_screen: Control
# The server to join instead of hosting one ("ip:port"); empty: play locally.
# `-- --connect <host[:port]>` on the command line sets it for every launch.
var _join_address := ""
var _connect_address := ""
# `-- --token-file <path>`: the join token the launcher got for that server
# (docs/BACKEND.md); sent when joining it.
var _join_token := ""
var _feed: TitleFeed  # the title's news and the galaxy's status (swbfo.com)


func _ready() -> void:
	_settings = Settings.new()
	_settings.load_file()
	_art = Bf2Art.load_from(HUD_DIR)
	Bf2Art.apply_cursor(_art)
	if _art != null:
		_art = _art.ui_view()  # (the menus follow the UI skin)
	_audio = Bf2Audio.new(self, AUDIO_DIR)
	UiSounds.setup(_audio)
	_audio.apply_volumes(_settings)
	# The title screen's music (both games' title themes), or what was playing
	# coming back from the game, faded into them.
	MusicPlayer.of(get_tree()).set_context({"kind": "title"})
	var args := OS.get_cmdline_user_args()
	var connect_at := args.find("--connect")
	var token_at := args.find("--token-file")
	if token_at >= 0 and token_at + 1 < args.size():
		_join_token = FileAccess.get_file_as_string(args[token_at + 1]).strip_edges()
	if connect_at >= 0 and connect_at + 1 < args.size():
		_connect_address = resolve_server(args[connect_at + 1])
		if _connect_address == "":
			_status_msg = "Can't find server " + args[connect_at + 1]
	# Sent back here because the server wouldn't let us in: say why.
	if GameSession.menu_notice != "":
		var notice := GameSession.menu_notice
		_status_msg = notice.left(1).to_upper() + notice.substr(1)
		GameSession.menu_notice = ""

	if ClassDB.class_exists("SwbfoCharacterStore"):
		_store = ClassDB.instantiate("SwbfoCharacterStore")
		var db_os := ProjectSettings.globalize_path(WORLD_DB)
		if _store.open(db_os) != OK:
			_status_msg = "Database error: " + str(_store.get_last_error())

	_setup_3d()
	_setup_ui()
	_show_mode("main")


func _process(delta: float) -> void:
	_orbit_time += delta
	if _audio != null:
		_audio.update(delta, _camera.global_position if _camera != null else Vector3.ZERO)
	if _camera == null:
		return
	if _mode == "create" and _stage != null:
		# The head (View: Face) or the whole body on its plinth, as it stands
		# now, in the open middle between the creator's panels and bars.
		var shot: Dictionary = _creator_screen.stage_camera(_camera.fov)
		if not shot.is_empty():
			var blend := minf(1.0, 8.0 * delta)
			_camera.global_position = _camera.global_position.lerp(shot["position"], blend)
			_stage_target = _stage_target.lerp(shot["target"], blend)
			_camera.h_offset = lerpf(_camera.h_offset, float(shot["h_offset"]), blend)
			_camera.v_offset = lerpf(_camera.v_offset, float(shot["v_offset"]), blend)
			_camera.look_at(_stage_target, Vector3.UP)
	else:
		_camera.h_offset = 0.0
		_camera.v_offset = 0.0
		# Slowly round the city, high over its rooftops, now nearer, now further.
		var angle := _orbit_time * 0.025
		var reach := 150.0 + 30.0 * sin(_orbit_time * 0.05)
		_camera.global_position = Vector3(sin(angle) * reach, 46.0 + 8.0 * sin(_orbit_time * 0.07), cos(angle) * reach)
		_camera.look_at(Vector3(0.0, 10.0, 0.0), Vector3.UP)
		_update_flyby(delta)


# An X-wing and two TIE fighters on its tail, from the starfighters'
# Battlefront models: they cross the sky over the city every FLYBY_EVERY.
func _add_flyers() -> void:
	for i in 3:
		var path: String = FLYERS[0 if i == 0 else 1]
		if not FileAccess.file_exists(path):
			return
		var document := GLTFDocument.new()
		var state := GLTFState.new()
		if document.append_from_file(ProjectSettings.globalize_path(path), state) != OK:
			return
		var ship := document.generate_scene(state) as Node3D
		ship.visible = false
		_backdrop.add_child(ship)
		_flyers.append(ship)


func _update_flyby(delta: float) -> void:
	if _flyers.size() < 3:
		return
	_flyby_time += delta
	if _flyby_time >= FLYBY_EVERY:
		_flyby_time = 0.0
		# Across the camera's view: from one side of the city to the other.
		var across := _camera.global_basis.x.slide(Vector3.UP).normalized()
		var side := 1.0 if randf() < 0.5 else -1.0
		_flyby_dir = (across * side + Vector3(randf_range(-0.3, 0.3), 0.0, randf_range(-0.3, 0.3))).normalized()
		_flyby_from = Vector3(0.0, randf_range(55.0, 85.0), 0.0) - _flyby_dir * 700.0
	var lead := _flyby_from + _flyby_dir * FLYBY_SPEED * _flyby_time
	var offsets := [Vector3.ZERO, Vector3(-14.0, 3.0, 0.0), Vector3(12.0, -4.0, 0.0)]
	var trail := [0.0, 55.0, 70.0]  # m behind the X-wing
	var basis := Basis.looking_at(-_flyby_dir, Vector3.UP)  # (their models' +z is ahead)
	for i in _flyers.size():
		var ship := _flyers[i]
		var weave := Vector3(0.0, sin(_flyby_time * 1.7 + i) * 3.0, 0.0) + basis * Vector3(sin(_flyby_time * 1.3 + i) * 6.0, 0, 0)
		ship.global_position = lead - _flyby_dir * float(trail[i]) + basis * (offsets[i] as Vector3) + weave
		ship.global_basis = basis.rotated(_flyby_dir, sin(_flyby_time * 1.3 + i) * 0.35)
		ship.visible = _flyby_time * FLYBY_SPEED < 1500.0


func _exit_tree() -> void:
	if _audio != null:
		_audio.dispose()
	if _store != null:
		_store.close()


func _setup_3d() -> void:
	var env := Environment.new()
	var sky_mat := ShaderMaterial.new()
	sky_mat.shader = TATOOINE_SKY
	var sky := Sky.new()
	sky.sky_material = sky_mat
	env.sky = sky
	env.background_mode = Environment.BG_SKY
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.ambient_light_sky_contribution = 0.75
	env.fog_enabled = true
	env.fog_light_color = Color(0.86, 0.77, 0.63)
	env.fog_density = 0.0005
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	_world_env = we
	_menu_env = env

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-42.0, -35.0, 0.0)
	sun.light_energy = 1.4
	add_child(sun)
	_sun = sun
	Lighting.setup_menu(env, sun)  # (its shadows and occlusion, as in the game)

	_camera = Camera3D.new()
	_camera.fov = 55.0
	_camera.far = 4000.0
	# The city far off softened, as a film's title is shot (_show_mode sets how much).
	_camera.attributes = CameraAttributesPractical.new()
	add_child(_camera)

	_backdrop = Node3D.new()
	add_child(_backdrop)
	var bake := TERRAIN_BAKE if FileAccess.file_exists(TERRAIN_BAKE + ".json") else TERRAIN_BAKE_FALLBACK
	if FileAccess.file_exists(bake + ".json") and FileAccess.file_exists(bake + ".r32"):
		var meta: Variant = JSON.parse_string(FileAccess.get_file_as_string(bake + ".json"))
		if meta is Dictionary:
			var mesh := MeshInstance3D.new()
			if ClassDB.class_exists("SwbfoTerrain"):
				var swbfo_t: Object = ClassDB.instantiate("SwbfoTerrain")
				if swbfo_t.load_bake(ProjectSettings.globalize_path(bake)) == OK:
					var ox := float(meta["origin_x"])
					var oz := float(meta["origin_z"])
					var sp := float(meta["spacing"])
					var c0 := clampi(int((3500.0 - ox) / sp) - 256, 0, int(meta["samples"]) - 2)
					var r0 := clampi(int((-4800.0 - oz) / sp) - 256, 0, int(meta["samples"]) - 2)
					mesh.mesh = swbfo_t.build_chunk(c0, r0, 512, 2, 0.0)
			if mesh.mesh == null:
				var heights := FileAccess.get_file_as_bytes(bake + ".r32").to_float32_array()
				mesh.mesh = TerrainTool.build_mesh(heights, int(meta["samples"]), float(meta["spacing"]),
						Vector2(float(meta["origin_x"]), float(meta["origin_z"])), 4)
			mesh.material_override = TerrainTool.build_material(bake, meta)
			mesh.position = BACKDROP_CENTER
			_backdrop.add_child(mesh)
		# Its buildings, streets and stalls round the middle (not what's indoors).
		if SwgCity.has_city(bake):
			var city := Node3D.new()
			city.position = BACKDROP_CENTER
			_backdrop.add_child(city)
			SwgCity.add_objects(city, bake, false, Vector2(-BACKDROP_CENTER.x, -BACKDROP_CENTER.z), BACKDROP_RADIUS,
					true)
	_add_flyers()

	_stage = CharacterStage.new()
	_stage.visible = false
	add_child(_stage)
	_build_studio()


# Character Select's look for the creator (character_preview.gd): its plinth
# under the feet (its top at the stage's floor), its warm key, blue rim and
# fill lights and the ring's glow, turned to this camera (in front, +z), and
# a dark room behind with a soft blue light on its far wall; through AgX, as
# the worlds are (docs/LIGHTING.md).
func _build_studio() -> void:
	_studio_env = Environment.new()
	_studio_env.background_mode = Environment.BG_COLOR
	_studio_env.background_color = Color(0.025, 0.032, 0.05)
	_studio_env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	_studio_env.ambient_light_color = Color(0.36, 0.4, 0.5)
	_studio_env.ambient_light_energy = 1.0
	Lighting._tonemap(_studio_env)
	_studio = Node3D.new()
	_studio.name = "Studio"
	_studio.visible = false
	add_child(_studio)
	var stand := CharacterPreview.plinth()
	stand.position.y = -CharacterPreview.PLINTH_TOP
	_studio.add_child(stand)
	var key := DirectionalLight3D.new()
	key.rotation_degrees = Vector3(-40, -25, 0)
	key.light_energy = 1.6
	key.light_color = Color(1.0, 0.95, 0.88)
	key.shadow_enabled = true
	key.directional_shadow_max_distance = 12.0
	_studio.add_child(key)
	var rim := DirectionalLight3D.new()
	rim.rotation_degrees = Vector3(-18, 160, 0)
	rim.light_energy = 1.2
	rim.light_color = Color(0.45, 0.7, 1.0)
	_studio.add_child(rim)
	var fill := DirectionalLight3D.new()
	fill.rotation_degrees = Vector3(-8, 30, 0)
	fill.light_energy = 0.35
	fill.light_color = Color(0.8, 0.86, 1.0)
	_studio.add_child(fill)
	var glow := OmniLight3D.new()
	glow.position = Vector3(0, 0.45, 0.35)
	glow.omni_range = 1.4
	glow.light_energy = 0.5
	glow.light_color = CharacterPreview.RING
	_studio.add_child(glow)
	# The floor: dark steel fading into the dark, the key light's shadow on it.
	var fade := Gradient.new()
	fade.set_color(0, Color(1, 1, 1, 1))
	fade.set_color(1, Color(1, 1, 1, 0))
	var pool := GradientTexture2D.new()
	pool.fill = GradientTexture2D.FILL_RADIAL
	pool.fill_from = Vector2(0.5, 0.5)
	pool.fill_to = Vector2(1.0, 0.5)
	pool.gradient = fade
	var floor_mat := StandardMaterial3D.new()
	floor_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	floor_mat.albedo_texture = pool
	floor_mat.albedo_color = Color(0.07, 0.08, 0.1)
	floor_mat.metallic = 0.2
	floor_mat.roughness = 0.75
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(9, 9)
	ground.mesh = plane
	ground.material_override = floor_mat
	ground.position.y = -CharacterPreview.PLINTH_TOP - 0.002
	_studio.add_child(ground)
	# The far wall's light: Battlefront's blue, brightest behind the head.
	var wash := Gradient.new()
	wash.set_color(0, Color(0.13, 0.25, 0.45, 1.0))
	wash.set_color(1, Color(0.16, 0.3, 0.52, 0.0))
	var wash_tex := GradientTexture2D.new()
	wash_tex.fill = GradientTexture2D.FILL_RADIAL
	wash_tex.fill_from = Vector2(0.5, 0.5)
	wash_tex.fill_to = Vector2(1.0, 0.5)
	wash_tex.gradient = wash
	var wall_mat := StandardMaterial3D.new()
	wall_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	wall_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	wall_mat.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	wall_mat.albedo_texture = wash_tex
	var wall := MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(9, 6)
	wall.mesh = quad
	wall.material_override = wall_mat
	wall.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	wall.position = Vector3(0, 1.3, -3.5)
	_studio.add_child(wall)


func _setup_ui() -> void:
	var layer := CanvasLayer.new()
	add_child(layer)

	_menu_overlay = MainMenuOverlay.new(_art)
	_menu_overlay.action_chosen.connect(_on_menu_action)
	_menu_overlay.set("version_text", TitleFeed.build_text())
	layer.add_child(_menu_overlay)
	_feed = TitleFeed.new()
	_feed.changed.connect(_on_feed)
	add_child(_feed)
	_on_feed()

	_load_screen = LoadCharacterScreen.new(_art)
	_load_screen.visible = false
	_load_screen.character_selected.connect(_launch_character)
	_load_screen.new_requested.connect(func() -> void: _show_mode("create"))
	_load_screen.closed.connect(func() -> void: _show_mode("main"))
	layer.add_child(_load_screen)

	_creator_screen = CharacterCreatorScreen.new(_art)
	_creator_screen.visible = false
	_creator_screen.character_created.connect(func(record: Dictionary) -> void: _launch_character(record, true))
	_creator_screen.closed.connect(func() -> void: _show_mode("main"))
	layer.add_child(_creator_screen)

	_settings_screen = SettingsScreen.new(_art)
	_settings_screen.visible = false
	_settings_screen.closed.connect(func() -> void: _show_mode("main"))
	layer.add_child(_settings_screen)

	_join_screen = JoinServerScreen.new(_art)
	_join_screen.visible = false
	_join_screen.closed.connect(func() -> void: _show_mode("main"))
	_join_screen.address_chosen.connect(_on_join_address)
	layer.add_child(_join_screen)

	_loading_screen = LoadingScreen.new(_art)
	_loading_screen.visible = false
	layer.add_child(_loading_screen)


# Whether this account may make a Game Master character (docs/GM.md), to
# offer it in the creator: an admin's join token (its role byte, read here
# unchecked; the server checks the signature and decides), or no token at
# all (playing on your own machine, or a server without accounts, where
# everyone is an admin).
func _admin_account() -> bool:
	if _join_token == "":
		return true
	var b64 := _join_token.replace("-", "+").replace("_", "/")
	while b64.length() % 4 != 0:
		b64 += "="
	var raw := Marshalls.base64_to_raw(b64)
	# u8 version, u64 account, u64 expires, 16 B nonce, then u8 role (1: admin).
	return raw.size() > 33 and raw[0] == 1 and raw[33] == 1


func _show_mode(mode: String) -> void:
	_mode = mode
	_menu_overlay.visible = mode == "main"
	_load_screen.visible = mode == "load"
	_creator_screen.visible = mode == "create"
	_settings_screen.visible = mode == "settings"
	_join_screen.visible = mode == "join"
	_stage.visible = mode == "create"
	_backdrop.visible = mode != "create"
	_studio.visible = mode == "create"
	_sun.visible = mode != "create"
	_world_env.environment = _studio_env if mode == "create" else _menu_env
	_focus_backdrop(mode)
	if _feed != null:
		_feed.active = mode == "main"
	match mode:
		"main":
			_join_address = _connect_address
			_menu_overlay.set("status_text", _status_msg)
			_menu_overlay.set("server_text", ("Server " + _join_address) if _join_address != "" else "")
			_menu_overlay.queue_redraw()
		"load":
			_load_screen.set("server_key", _join_address)
			_load_screen.open(_store)
		"create":
			_camera.global_position = Vector3(0.0, 1.0, 3.6)
			_stage_target = Vector3(0.0, 0.9, 0.0)
			_creator_screen.set("gm_allowed", _admin_account())
			_creator_screen.open(_store, _stage)
		"settings":
			_settings_screen.open(_settings)
		"join":
			_join_screen.call("open", _settings.server_address)


# The backdrop's depth of field: on the title the far city softened a
# little; behind Character Select, more, so the panels and the character in
# front read (none on Low lighting, or in the creator, whose stage is near).
func _focus_backdrop(mode: String) -> void:
	var dof: CameraAttributesPractical = null
	if _camera != null:
		dof = _camera.attributes as CameraAttributesPractical
	if dof == null:
		return
	var on := mode != "create" and Lighting.quality >= Lighting.MEDIUM
	dof.dof_blur_far_enabled = on
	dof.dof_blur_far_distance = 90.0 if mode == "load" else 320.0
	dof.dof_blur_far_transition = 140.0 if mode == "load" else 500.0
	dof.dof_blur_amount = 0.14 if mode == "load" else 0.08


# What swbfo.com has said (the news, the galaxy's status), onto the title.
func _on_feed() -> void:
	if _feed == null or _menu_overlay == null:
		return
	_menu_overlay.set("news", _feed.posts)
	_menu_overlay.set("galaxy", _feed.galaxy)
	_menu_overlay.queue_redraw()


func _on_menu_action(action: String) -> void:
	match action:
		"new":
			_show_mode("create")
		"load":
			_show_mode("load")
		"settings":
			_show_mode("settings")
		"join":
			_show_mode("join")
		"discord":
			OS.shell_open(DISCORD_URL)
		"quit":
			get_tree().quit(0)


# `fresh`: just made in the creator (see the server's hint below).
func _launch_character(record: Dictionary, fresh := false) -> void:
	var sp := str(record.get("species", "human"))
	var gen := str(record.get("gender", "male"))
	var char_name := str(record.get("name", "player"))
	var gltf_rel := "imported_assets/species/%s_%s/%s_%s.gltf" % [sp, gen, sp, gen]
	if not FileAccess.file_exists("res://" + gltf_rel):
		gltf_rel = "imported_assets/characters/stormtrooper/stormtrooper.gltf"
	if _store != null:
		_store.close()
		_store = null
	var bake_rel := "imported_assets/terrain/tatooine" if FileAccess.file_exists(TERRAIN_BAKE + ".json") else "imported_assets/terrain/tatooine_mos_eisley"
	GameSession.pending_config = {
		"bake": bake_rel,
		"character_path": gltf_rel,
		"host": 0,
		"db": "world.sqlite",
		"hub": "hubs/mos_eisley.ini",
		"name": char_name,
		"species": sp,
		"gender": gen,
		"appearance": str(record.get("appearance", "{}")),
		"gm": bool(record.get("gm", false)),  # made as a Game Master (docs/GM.md)
		"return_to_menu": true,
		"welcome": true,  # a new character's welcome screen (hub_ui._maybe_welcome)
	}
	if fresh:
		# Made anew (perhaps after deleting one by that name): welcomed again.
		var welcomed := ConfigFile.new()
		if welcomed.load("user://welcomed.cfg") == OK and welcomed.has_section_key("welcomed", char_name):
			welcomed.erase_section_key("welcomed", char_name)
			welcomed.save("user://welcomed.cfg")
	var subtitle := "Entering as %s..." % char_name
	if _join_address != "":
		# Join that server instead of hosting one: it keeps the character.
		GameSession.pending_config.erase("host")
		GameSession.pending_config.erase("db")
		GameSession.pending_config["server"] = _join_address
		if _join_token != "":
			GameSession.pending_config["join_token"] = _join_token
		# New here: deleting a character only reaches this machine, so the
		# server is told to start an old one of the account's by this name anew.
		if fresh:
			GameSession.pending_config["fresh"] = true
		subtitle = "Joining %s as %s..." % [_join_address, char_name]
	LoadingScreen.pending = {
		"title": "MOS EISLEY, TATOOINE",
		"subtitle": subtitle,
		"icon": "hud_flag_icon",
	}
	if _loading_screen != null and not DisplayServer.get_name().to_lower().contains("headless"):
		_loading_screen.show_loading("MOS EISLEY, TATOOINE", subtitle, "hud_flag_icon")
		await get_tree().process_frame
		await get_tree().process_frame
	get_tree().change_scene_to_file("res://scenes/game_session.tscn")


func _on_join_address(typed: String) -> void:
	var resolved := resolve_server(typed)
	if resolved == "":
		_join_screen.set("error_text", "Can't find that server. Use host:port, e.g. 203.0.113.5:7777.")
		_join_screen.queue_redraw()
		return
	_settings.server_address = typed.strip_edges()
	_settings.save_file()
	_show_mode("load")
	_join_address = resolved  # after _show_mode: "main" would reset it
	_load_screen.set("server_key", resolved)  # (its looks there first)
	_load_screen.call("refresh")


# "host[:port]" (port 7777 if left out; host a name or an IPv4 address) as
# "a.b.c.d:port", or "" if it doesn't parse or the name doesn't resolve.
static func resolve_server(typed: String) -> String:
	var text := typed.strip_edges()
	if text == "":
		return ""
	var host := text
	var port := 7777
	var colon := text.rfind(":")
	if colon > 0:
		host = text.substr(0, colon)
		var port_text := text.substr(colon + 1)
		if not port_text.is_valid_int() or int(port_text) < 1 or int(port_text) > 65535:
			return ""
		port = int(port_text)
	if not host.is_valid_ip_address():
		host = IP.resolve_hostname(host, IP.TYPE_IPV4)
		if host == "" or not host.is_valid_ip_address():
			return ""
	if host.contains(":"):  # IPv6: the server's sockets are IPv4
		return ""
	return "%s:%d" % [host, port]


# Asks for the address of a server to join; the character is picked next.
class JoinServerScreen extends Bf2Screen:
	signal address_chosen(address: String)
	signal closed
	var error_text := ""
	var _address: LineEdit

	func _init(shared_art: RefCounted = null) -> void:
		super._init(shared_art)
		_address = LineEdit.new()
		_address.placeholder_text = "host:port"
		_address.text_submitted.connect(func(t: String) -> void: address_chosen.emit(t))
		add_child(_address)

	func open(remembered: String) -> void:
		error_text = ""
		_address.text = remembered
		queue_redraw()
		_address.grab_focus.call_deferred()

	func _paint() -> void:
		var box := centered(420, 230)
		frame(box)
		text("gamefont_large", "JOIN SERVER", Vector2(box.get_center().x, box.position.y + 22 * u), "Center", ACCENT)
		text("gamefont_small", "The server's address. Your character is kept there.",
				Vector2(box.get_center().x, box.position.y + 58 * u), "Center", DIM)
		_address.position = Vector2(box.position.x + 40 * u, box.position.y + 84 * u)
		_address.size = Vector2(box.size.x - 80 * u, 28 * u)
		var w := 150.0 * u
		button(Rect2(box.get_center().x - w - 8 * u, box.end.y - 64 * u, w, 38 * u), "Continue", "continue")
		button(Rect2(box.get_center().x + 8 * u, box.end.y - 64 * u, w, 38 * u), "Back", "back", false, true)
		if error_text != "":
			text("gamefont_small", error_text, Vector2(box.get_center().x, box.position.y + 128 * u), "Center",
					Color(1.0, 0.35, 0.3))

	func _on_click(id: String, _at: Vector2) -> void:
		match id:
			"continue":
				address_chosen.emit(_address.text)
			"back":
				closed.emit()


# The title screen over the city: SWBFO's name in Battlefront's large font
# with the star flare running along it and the four sides' seals under it
# (shell.lvl's: ShellArt), the menu in a Battlefront frame at the left, and
# at the right the galaxy's status and swbfo.com's newest posts (a click
# opens one on the site); the build at the foot, and a refusal or error
# over it in red. The city's edges darkened under the panels so they read.
class MainMenuOverlay extends Bf2Screen:
	signal action_chosen(action: String)
	var status_text := ""        # why the server sent us back, or a database error
	var version_text := ""       # TitleFeed.build_text()
	var server_text := ""        # "Server <address>" when joining one; "" playing here
	var news: Array = []         # TitleFeed.posts
	var galaxy: Dictionary = {}  # TitleFeed.galaxy
	var _time := 0.0

	const MIN_WIDTH := 768.0     # units: a 4:3 window's 800 holds the menu and the news side by side
	const SIDE := 24.0
	const MENU_Y := 172.0
	const MENU_W := 280.0
	const PANEL_BOTTOM := 508.0
	const NEWS_W := 300.0
	const LOGO_SCALE := 2.6
	const FLARE_EVERY := 7.0     # s between the star flare's runs along the name
	const FLARE_RUN := 1.3       # s it takes
	const SEALS := ["seal_all", "seal_imp", "seal_rep", "seal_cis"]
	const ITEMS := [["New Character", "new"], ["Character Select", "load"], ["Join Server", "join"],
			["Settings", "settings"], ["Discord", "discord"]]
	const BLUE := Color(0.35, 0.65, 1.0)
	const TAGLINE := ["A Star Wars Galaxies Private Server", "with the Gameplay of Battlefront II"]

	func _ready() -> void:
		set_process(true)

	func _process(delta: float) -> void:
		_time += delta
		if is_visible_in_tree():
			queue_redraw()  # (the flare and the status light)

	func _paint() -> void:
		fit_width(MIN_WIDTH)
		fit_height(PANEL_BOTTOM + 8 + 24, false)  # (the panels from the top, the build's line 24 units off the bottom)
		_paint_shade()
		_paint_logo(Vector2((SIDE + 8) * u, 26 * u))
		_paint_menu(Rect2(SIDE * u, MENU_Y * u, MENU_W * u, (PANEL_BOTTOM - MENU_Y) * u))
		var right := size.x - (SIDE + NEWS_W) * u
		_paint_galaxy(Rect2(right, 26 * u, NEWS_W * u, 84 * u))
		_paint_news(Rect2(right, 122 * u, NEWS_W * u, (PANEL_BOTTOM - 122) * u))
		_paint_footer()

	# The city darker toward the edges, under the panels, the top and the foot.
	func _paint_shade() -> void:
		var dark := ui(Color(0.01, 0.02, 0.05, 0.7))
		var clear := Color(dark.r, dark.g, dark.b, 0.0)
		var reach := 460.0 * u
		draw_polygon(PackedVector2Array([Vector2.ZERO, Vector2(reach, 0), Vector2(reach, size.y), Vector2(0, size.y)]),
				PackedColorArray([dark, clear, clear, dark]))
		var from := size.x - reach * 0.85
		draw_polygon(PackedVector2Array([Vector2(from, 0), Vector2(size.x, 0), Vector2(size.x, size.y), Vector2(from, size.y)]),
				PackedColorArray([clear, dark, dark, clear]))
		var foot := size.y - 80 * u
		var deep := Color(dark.r, dark.g, dark.b, 0.85)
		draw_polygon(PackedVector2Array([Vector2(0, foot), Vector2(size.x, foot), Vector2(size.x, size.y), Vector2(0, size.y)]),
				PackedColorArray([clear, clear, deep, deep]))

	func _paint_logo(at: Vector2) -> void:
		var scale := LOGO_SCALE
		var lh: float = art.line_height("gamefont_large", u * scale)
		var w: float = art.text_width("gamefont_large", "SWBFO", u * scale)
		text("gamefont_large", "SWBFO", at, "Left", ACCENT, scale)
		# The star flare runs along the name now and then.
		var run := fmod(_time, FLARE_EVERY) / FLARE_RUN
		var flare := ShellArt.texture("star_flare")
		if flare != null and run < 1.0:
			var d := lh * 1.3
			draw_texture_rect(flare, Rect2(Vector2(at.x + w * run, at.y + lh * 0.45) - Vector2(d, d) * 0.5, Vector2(d, d)),
					false, Color(1.0, 0.96, 0.85, sin(run * PI)))
		var rule_y := at.y + lh + 4 * u
		draw_rect(Rect2(at.x, rule_y, w * 1.45, maxf(1.0, u)), Color(BLUE.r, BLUE.g, BLUE.b, 0.3))
		draw_rect(Rect2(at.x, rule_y, w, maxf(2.0, 2.0 * u)), Color(BLUE.r, BLUE.g, BLUE.b, 0.9))
		# The launcher's line, in two (one would run under the Galaxy panel in a 4:3 window).
		var small: float = art.line_height("gamefont_small", u)
		for i in TAGLINE.size():
			text("gamefont_small", TAGLINE[i], Vector2(at.x, rule_y + 8 * u + i * small), "Left", DIM)
		# The four sides (the Rebellion, the Empire, the Republic, the Separatists).
		var seal_y := rule_y + 16 * u + TAGLINE.size() * small
		for i in SEALS.size():
			var seal := ShellArt.texture(SEALS[i])
			if seal != null:
				draw_texture_rect(seal, Rect2(at.x + i * 28 * u, seal_y, 20 * u, 20 * u), false, Color(0.78, 0.85, 1.0, 0.75))

	func _paint_menu(box: Rect2) -> void:
		frame(box)
		# Its header: Battlefront's red header pill (a label, not a button).
		art.draw_button(self, Rect2(box.position.x + 26 * u, box.position.y + 16 * u, box.size.x - 52 * u, 30 * u),
				"Main Menu", false, true)
		var w := box.size.x - 52 * u
		var x := box.position.x + 26 * u
		var y := box.position.y + 62 * u
		for item: Array in ITEMS:
			button(Rect2(x, y, w, 34 * u), str(item[0]), str(item[1]))
			y += 42 * u
		button(Rect2(x, y, w, 34 * u), art.localize("common.quit"), "quit", false, true)

	func _paint_galaxy(box: Rect2) -> void:
		frame(box)
		text("gamefont_small", "Galaxy", box.position + Vector2(18, 14) * u, "Left", ACCENT)
		var state := "Checking..."
		var light := DIM
		if galaxy.get("error", false):
			state = "Can't reach swbfo.com"
		elif galaxy.has("online"):
			state = "Online" if galaxy["online"] else "Offline"
			light = Color(0.35, 0.9, 0.45) if galaxy["online"] else Color(1.0, 0.35, 0.3)
		var line_y := box.position.y + 36 * u
		var pulse: float = 0.65 + 0.35 * sin(_time * 3.0) if galaxy.get("online", false) else 1.0
		draw_circle(Vector2(box.position.x + 24 * u, line_y + 9 * u), 4.5 * u, Color(light.r, light.g, light.b, pulse))
		text("gamefont_medium", state, Vector2(box.position.x + 36 * u, line_y), "Left", TEXT)
		if galaxy.get("online", false):
			var players := int(galaxy.get("players", 0))
			text("gamefont_small", "%d playing" % players, Vector2(box.end.x - 18 * u, line_y + 2 * u), "Right", TEXT)
		var where := server_text if server_text != "" else "Playing on this computer"
		text("gamefont_tiny", fit_text("gamefont_tiny", where, box.size.x - 36 * u), box.position + Vector2(18, 62) * u, "Left", DIM)

	func _paint_news(box: Rect2) -> void:
		frame(box)
		text("gamefont_small", "HoloNet News", box.position + Vector2(18, 14) * u, "Left", ACCENT)
		var site := Rect2(box.end.x - 96 * u, box.position.y + 12 * u, 80 * u, 20 * u)
		text("gamefont_tiny", "swbfo.com", Vector2(site.end.x, site.position.y + 3 * u), "Right",
				TEXT if _hover == "news:site" else DIM)
		region(site, "news:site")
		var y := box.position.y + 42 * u
		var bottom := box.end.y - 14 * u
		if news.is_empty():
			text("gamefont_tiny", "No news from swbfo.com yet.", Vector2(box.get_center().x, y + 8 * u),
					"Center", DIM)
			return
		var width := box.size.x - 40 * u
		var tiny_h: float = art.line_height("gamefont_tiny", u) + 2 * u
		var small_h: float = art.line_height("gamefont_small", u) + 2 * u
		for i in news.size():
			var post: Dictionary = news[i]
			var lines := wrap_lines("gamefont_small", str(post.get("title", "")), width)
			if lines.size() > 2:
				lines = PackedStringArray([lines[0], fit_text("gamefont_small", " ".join(lines.slice(1)), width)])
			var h := tiny_h + small_h * lines.size() + 8 * u
			if y + h > bottom:
				break
			var entry := Rect2(box.position.x + 12 * u, y - 4 * u, box.size.x - 24 * u, h)
			var id := "news:%d" % i
			if _hover == id:
				draw_rect(entry, ui(Color(0.2, 0.45, 0.85, 0.22)))
			region(entry, id)
			var date := TitleFeed.date_text(str(post.get("date", "")))
			if str(post.get("tag", "")) == "patch":
				date += "  -  Patch notes"
			text("gamefont_tiny", date, Vector2(box.position.x + 20 * u, y), "Left", Color(BLUE.r, BLUE.g, BLUE.b, 0.95))
			var ly := y + tiny_h
			for line in lines:
				text("gamefont_small", line, Vector2(box.position.x + 20 * u, ly), "Left", TEXT if _hover != id else ACCENT)
				ly += small_h
			y += h + 4 * u

	func _paint_footer() -> void:
		var foot := size.y - 24 * u
		text("gamefont_tiny", version_text, Vector2(SIDE * u, foot), "Left", DIM)
		if status_text != "":
			# A server's refusal runs long: wrapped, its last line just over the build.
			var width := size.x - 2 * SIDE * u
			var lines := wrap_lines("gamefont_small", status_text, width)
			var lh: float = art.line_height("gamefont_small", u) + 2 * u
			var line_y := foot - 6 * u - lines.size() * lh
			draw_rect(Rect2(SIDE * u - 6 * u, line_y - 4 * u, width + 12 * u, lines.size() * lh + 6 * u), Color(0.08, 0.0, 0.0, 0.6))
			for line in lines:
				text("gamefont_small", line, Vector2(size.x * 0.5, line_y), "Center", Color(1.0, 0.35, 0.3))
				line_y += lh

	func _on_click(id: String, _at: Vector2) -> void:
		if id == "news:site":
			OS.shell_open(TitleFeed.SITE + "/news.html")
		elif id.begins_with("news:"):
			var i := int(id.substr(5))
			if i >= 0 and i < news.size():
				OS.shell_open(str((news[i] as Dictionary).get("url", TitleFeed.SITE + "/news.html")))
		else:
			action_chosen.emit(id)
