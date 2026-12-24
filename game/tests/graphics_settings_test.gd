# Checks for the Graphics page (game/ui/settings.gd, game/ui/options_view.gd):
# each setting really reaches the window and the renderer.
# 1. The defaults are the High preset, the look from before the page; a settings file from before the page
#    (Fullscreen and Vertical Sync on/off) keeps what it chose; every graphics
#    setting saves and loads (to a test file, not the player's). A file from
#    before View Distance and Reflections that was on Ultra is on the new
#    Ultra; one on High stays High.
# 2. The resolutions offered: every common shape from 640x360 to 8K and the
#    screen's own, smallest first; their shapes named; a window too big for
#    the screen shrinks, keeping its shape.
# 3. Applied: render scale, upscaler (FSR only scales up, FSR 2 takes over
#    anti-aliasing), FXAA/SMAA/TAA, MSAA, texture filtering, the shadow maps,
#    the frame-rate limit, brightness on the world's environment, the FPS
#    counter shown and taken away. Ultra: Ultra lighting (shadows reaching
#    640 m), reflections on the world, View Distance 150% (terrain detail
#    bands stretched, the last kept where chunks unload).
# 4. The window (not headless): a windowed resolution sizes the window; one
#    bigger than the screen is rendered at that size and scaled down; in
#    borderless fullscreen another resolution is rendered at that size and
#    scaled to the screen, the screen's own isn't scaled. Back windowed after.
# 5. The page: it draws (at 1280x720), its arrows step a choice, the preset
#    sets the rest and shows Custom once one differs, the resolution slider
#    applies only when it's let go.
# Pass a path as the first user argument to save a screenshot of the page.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const Settings = preload("res://ui/settings.gd")
const SettingsScreen = preload("res://ui/settings_screen.gd")
const OptionsView = preload("res://ui/options_view.gd")
const Lighting = preload("res://rendering/lighting.gd")
const ViewDistance = preload("res://rendering/view_distance.gd")

const TEST_PATH := "user://graphics_settings_test.cfg"

var _failures: PackedStringArray = []


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures.append(what)
		push_error("graphics_settings_test: " + what)


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	if not (Settings as Script).can_instantiate() or not (SettingsScreen as Script).can_instantiate():
		push_error("graphics_settings_test: settings.gd or settings_screen.gd doesn't compile")
		quit(1)
		return
	_defaults_and_file()
	_resolution_list()
	await _applied()
	await _window()
	await _page()
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_PATH))
	if _failures.is_empty():
		print("graphics_settings_test: OK")
		quit(0)
	else:
		print("graphics_settings_test: %d failed" % _failures.size())
		quit(1)


func _fresh() -> Settings:
	var settings := Settings.new()
	settings.path = TEST_PATH
	return settings


# 1.
func _defaults_and_file() -> void:
	var settings := _fresh()
	_check(settings.preset_index() == 2, "defaults are the High preset (got %d)" % settings.preset_index())
	# High is the look from before the Graphics page: the window as Godot sets
	# it up (nothing's applied to it yet here).
	_check(settings.anti_aliasing == Settings.AA_OFF and not root.use_taa
			and root.screen_space_aa == Viewport.SCREEN_SPACE_AA_DISABLED and settings.msaa == int(root.msaa_3d)
			and settings.texture_filtering == int(root.anisotropic_filtering_level)
			and Settings.SHADOW_SIZES[settings.shadow_quality] == root.positional_shadow_atlas_size
			and Settings.SHADOW_SIZES[settings.shadow_quality]
					== int(ProjectSettings.get_setting("rendering/lights_and_shadows/directional_shadow/size"))
			and is_equal_approx(settings.render_scale, root.scaling_3d_scale),
			"the defaults render as before the page")
	_check(settings.window_mode == Settings.WINDOWED and settings.resolution == Vector2i.ZERO,
			"windowed at the window's size by default")
	# An older file: Fullscreen on, Vertical Sync off.
	var old := ConfigFile.new()
	old.set_value("display", "fullscreen", true)
	old.set_value("display", "vsync", false)
	old.set_value("display", "lighting_quality", 1)
	old.save(TEST_PATH)
	var migrated := Settings.new()
	migrated.path = TEST_PATH
	migrated.load_file()
	_check(migrated.window_mode == Settings.BORDERLESS, "an old file's Fullscreen is borderless fullscreen")
	_check(migrated.vsync_mode == Settings.VSYNC_OFF, "an old file's Vertical Sync off stays off")
	_check(migrated.lighting_quality == 1, "an old file's lighting quality is kept")
	# A file from before View Distance on the old Ultra (High lighting): the new
	# Ultra. One on High: High as it was.
	for case: Array in [[3, 3], [2, 2]]:
		var before := ConfigFile.new()
		var preset: Dictionary = Settings.PRESETS[case[0]]
		for key: String in preset:
			if not Settings.PRESET_KEYS_ADDED.has(key):
				before.set_value("display", key, mini(int(preset[key]), 2) if key == "lighting_quality" else preset[key])
		before.save(TEST_PATH)
		var carried := _fresh()
		carried.load_file()
		_check(carried.preset_index() == case[1], "an old file on preset %d is on preset %d (%d)"
				% [case[0], case[1], carried.preset_index()])
	var ultra := _fresh()
	ultra.apply_preset(3)
	_check(ultra.lighting_quality == Lighting.ULTRA and ultra.reflections and is_equal_approx(ultra.view_distance, 1.5)
			and ultra.bolt_lights, "Ultra: Ultra lighting, reflections, 150% view distance, bolt lights")
	ultra.apply_preset(1)
	_check(not ultra.bolt_lights and not ultra.reflections, "Medium: no bolt lights or reflections")
	# Every graphics setting round trip.
	var out := _fresh()
	out.window_mode = Settings.BORDERLESS
	out.resolution = Vector2i(2560, 1080)
	out.monitor = 0
	out.vsync_mode = Settings.VSYNC_FAST
	out.max_fps = 144
	out.brightness = 1.25
	out.render_scale = 0.65
	out.upscaler = Settings.UPSCALE_FSR2
	out.anti_aliasing = Settings.AA_TAA
	out.msaa = 3
	out.shadow_quality = 0
	out.texture_filtering = 4
	out.show_fps = true
	out.ground_cover = false
	out.lighting_quality = Lighting.ULTRA
	out.view_distance = 1.75
	out.reflections = true
	out.bolt_lights = false
	out.save_file()
	var back := ConfigFile.new()
	back.load(TEST_PATH)
	var loaded := _fresh()
	# (Read without load_file's apply: that's checked in 3 and 4.)
	for key: String in ["window_mode", "resolution", "monitor", "vsync_mode", "max_fps", "brightness", "render_scale",
			"upscaler", "anti_aliasing", "msaa", "shadow_quality", "texture_filtering", "show_fps", "ground_cover",
			"lighting_quality", "view_distance", "reflections", "bolt_lights"]:
		_check(back.get_value("display", key) == out.get(key), "saved: " + key)
	loaded.load_file()
	for key: String in ["window_mode", "resolution", "monitor", "vsync_mode", "max_fps", "upscaler", "anti_aliasing",
			"msaa", "shadow_quality", "texture_filtering", "show_fps", "ground_cover", "lighting_quality", "reflections", "bolt_lights"]:
		_check(loaded.get(key) == out.get(key), "loaded: %s (%s)" % [key, loaded.get(key)])
	_check(is_equal_approx(loaded.view_distance, 1.75), "loaded: view distance")
	_check(is_equal_approx(loaded.brightness, 1.25) and is_equal_approx(loaded.render_scale, 0.65), "loaded: the sliders")
	# (load_file applied it: back to a plain window for what follows.)
	_fresh().apply()


# 2.
func _resolution_list() -> void:
	var list := Settings.resolutions()
	_check(list.size() >= 40, "at least 40 resolutions (%d)" % list.size())
	_check(list[0] == Vector2i(640, 360) and list[-1] == Vector2i(7680, 4320), "640x360 to 8K")
	_check(list.has(Settings.screen_size()), "the screen's own is offered")
	for i in range(1, list.size()):
		_check(list[i - 1].x * list[i - 1].y <= list[i].x * list[i].y, "smallest first at %s" % list[i])
	var shapes := {}
	for size: Vector2i in list:
		shapes[Settings.aspect_name(size)] = true
	for shape: String in ["4:3", "5:4", "3:2", "16:10", "16:9", "21:9", "32:9"]:
		_check(shapes.has(shape), "a %s resolution offered" % shape)
	_check(Settings.aspect_name(Vector2i(1366, 768)) == "16:9" and Settings.aspect_name(Vector2i(3440, 1440)) == "21:9",
			"1366x768 is 16:9, 3440x1440 21:9")
	_check(Settings.window_fit(Vector2i(1280, 720), Vector2i(1920, 1040)) == Vector2i(1280, 720), "a window that fits")
	_check(Settings.window_fit(Vector2i(3840, 2160), Vector2i(1920, 1040)) == Vector2i(1848, 1040),
			"a 4K window on a 1080p screen: 1848x1040 (%s)" % Settings.window_fit(Vector2i(3840, 2160), Vector2i(1920, 1040)))
	_check(Settings.resolution_index(list, Vector2i(1920, 1080)) == list.find(Vector2i(1920, 1080)), "an exact place")


# 3.
func _applied() -> void:
	var env := Environment.new()
	var sun := DirectionalLight3D.new()
	root.add_child(sun)
	Lighting.setup_menu(env, sun)
	var s := _fresh()
	s.render_scale = 0.8
	s.upscaler = Settings.UPSCALE_FSR
	s.anti_aliasing = Settings.AA_FXAA
	s.msaa = 2
	s.texture_filtering = 4
	s.shadow_quality = 3
	s.max_fps = 75
	s.brightness = 1.3
	s.show_fps = true
	s.apply()
	_check(is_equal_approx(root.scaling_3d_scale, 0.8) and root.scaling_3d_mode == Viewport.SCALING_3D_MODE_FSR,
			"render scale 80% with FSR")
	_check(root.screen_space_aa == Viewport.SCREEN_SPACE_AA_FXAA and not root.use_taa, "FXAA")
	_check(root.msaa_3d == Viewport.MSAA_4X, "MSAA 4x")
	_check(root.anisotropic_filtering_level == Viewport.ANISOTROPY_16X, "16x anisotropic")
	_check(root.positional_shadow_atlas_size == 8192, "Ultra shadows: 8192 atlas")
	_check(Engine.max_fps == 75, "frame limit 75")
	_check(env.adjustment_enabled and is_equal_approx(env.adjustment_brightness, 1.3), "brightness on the world")
	await process_frame
	await process_frame
	_check(root.get_node_or_null("FpsCounter") != null, "the FPS counter shown")
	# FSR only scales up; FSR 2 smooths edges itself.
	s.render_scale = 1.5
	s.apply()
	_check(is_equal_approx(root.scaling_3d_scale, 1.0), "FSR at 150%: held at 100%")
	s.upscaler = Settings.UPSCALE_FSR2
	s.anti_aliasing = Settings.AA_TAA
	s.apply()
	_check(root.scaling_3d_mode == Viewport.SCALING_3D_MODE_FSR2 and not root.use_taa
			and root.screen_space_aa == Viewport.SCREEN_SPACE_AA_DISABLED, "FSR 2 replaces TAA and FXAA")
	s.upscaler = Settings.UPSCALE_BILINEAR
	s.apply()
	_check(is_equal_approx(root.scaling_3d_scale, 1.5) and root.use_taa, "bilinear supersampled at 150%, TAA")
	s.anti_aliasing = Settings.AA_SMAA
	s.show_fps = false
	s.brightness = 1.0
	s.max_fps = 0
	s.apply()
	_check(root.screen_space_aa == Viewport.SCREEN_SPACE_AA_SMAA and not root.use_taa, "SMAA")
	_check(not env.adjustment_enabled, "brightness 100%: no adjustment")
	_check(Engine.max_fps == 0, "no frame limit")
	await process_frame
	_check(root.get_node_or_null("FpsCounter") == null, "the FPS counter taken away")
	# Ultra.
	_check(not env.ssr_enabled and Lighting.quality == Lighting.HIGH and is_equal_approx(ViewDistance.scale, 1.0),
			"High: no reflections, High lighting, 100% view distance")
	s.apply_preset(3)
	s.apply()
	_check(Lighting.quality == Lighting.ULTRA and is_equal_approx(sun.directional_shadow_max_distance, 640.0),
			"Ultra lighting: the sun's shadows reach 640 m")
	_check(env.ssr_enabled and env.ssil_enabled and env.ssao_enabled, "Ultra: reflections, bounce light, occlusion")
	_check(is_equal_approx(ViewDistance.scale, 1.5) and is_equal_approx(ViewDistance.of(260.0), 390.0),
			"Ultra: View Distance 150%")
	var bands := SwgTerrainStreamer._lod_bands(2.0)
	var plain := SwgTerrainStreamer._lod_bands(1.0)
	_check(is_equal_approx(plain[0], 750.0) and is_equal_approx(bands[0], 1500.0)
			and is_equal_approx(bands[-1], SwgTerrainStreamer.UNLOAD_DISTANCE), "terrain detail bands at 200%")
	for i in range(1, bands.size()):
		_check(bands[i] - bands[i - 1] >= 4.0 * SwgTerrainStreamer.HYSTERESIS, "terrain band %d past the one before" % i)
	_fresh().apply()
	_check(not env.ssr_enabled and Lighting.quality == Lighting.HIGH and is_equal_approx(ViewDistance.scale, 1.0),
			"back to High")
	sun.queue_free()


# 4.
func _window() -> void:
	if DisplayServer.get_name() == "headless":
		print("graphics_settings_test: headless, window checks skipped")
		return
	var s := _fresh()
	s.resolution = Vector2i(1024, 768)
	s.apply()
	await _frames(3)
	_check(DisplayServer.window_get_size() == Vector2i(1024, 768), "windowed 1024x768 (%s)" % DisplayServer.window_get_size())
	_check(root.content_scale_mode == Window.CONTENT_SCALE_MODE_DISABLED, "a window that fits isn't scaled")
	s.resolution = Vector2i(7680, 4320)
	s.apply()
	await _frames(3)
	var usable := DisplayServer.screen_get_usable_rect(DisplayServer.window_get_current_screen()).size
	_check(DisplayServer.window_get_size().x <= usable.x and DisplayServer.window_get_size().y <= usable.y,
			"an 8K window fits the screen (%s)" % DisplayServer.window_get_size())
	_check(root.content_scale_mode == Window.CONTENT_SCALE_MODE_VIEWPORT and root.content_scale_size == Vector2i(7680, 4320),
			"an 8K window renders at 8K")
	s.window_mode = Settings.BORDERLESS
	s.resolution = Vector2i(1280, 720)
	s.apply()
	await _frames(6)
	_check(DisplayServer.window_get_mode() == DisplayServer.WINDOW_MODE_FULLSCREEN, "borderless fullscreen")
	if Settings.screen_size() != Vector2i(1280, 720):
		_check(root.content_scale_size == Vector2i(1280, 720) and root.content_scale_mode == Window.CONTENT_SCALE_MODE_VIEWPORT,
				"fullscreen at 1280x720: rendered at 1280x720")
		_check(Vector2i(root.get_visible_rect().size) == Vector2i(1280, 720), "the viewport is 1280x720 (%s)"
				% root.get_visible_rect().size)
	s.resolution = Settings.screen_size()
	s.apply()
	_check(root.content_scale_mode == Window.CONTENT_SCALE_MODE_DISABLED, "fullscreen at the screen's own: not scaled")
	s.window_mode = Settings.WINDOWED
	s.resolution = Vector2i(1280, 720)
	s.apply()
	await _frames(6)
	_check(DisplayServer.window_get_mode() == DisplayServer.WINDOW_MODE_WINDOWED
			and DisplayServer.window_get_size() == Vector2i(1280, 720), "back windowed at 1280x720 (%s)"
			% DisplayServer.window_get_size())


# 5.
func _page() -> void:
	var s := _fresh()
	if DisplayServer.get_name() != "headless":
		s.resolution = Vector2i(1280, 720)
	s.apply()
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		_check(false, "missing hud art")
		return
	var layer := CanvasLayer.new()
	root.add_child(layer)
	var screen := SettingsScreen.new(art)
	layer.add_child(screen)
	screen.open(s)
	screen._on_click("page:graphics", Vector2.ZERO)
	await _frames(3)
	var ids := {}
	for r: Dictionary in screen._regions:
		ids[r["id"]] = r["rect"]
	for id: String in ["choice:window_mode:1", "slider:resolution", "choice:vsync_mode:1", "slider:max_fps",
			"slider:brightness", "toggle:show_fps", "choice:preset:1", "slider:render_scale", "choice:upscaler:1",
			"choice:anti_aliasing:1", "choice:msaa:1", "choice:shadow_quality:1", "choice:lighting:1",
			"choice:texture_filtering:1", "toggle:ground_cover", "toggle:reflections", "toggle:bolt_lights", "slider:view_distance",
			"page:settings", "page:graphics", "page:keybinds"]:
		_check(ids.has(id), "the page has " + id)
	screen._on_click("choice:anti_aliasing:1", Vector2.ZERO)
	_check(s.anti_aliasing == Settings.AA_FXAA and root.screen_space_aa == Viewport.SCREEN_SPACE_AA_FXAA,
			"AA: Off -> FXAA, applied")
	_check(s.preset_index() == -1, "Custom once a setting differs")
	screen._on_click("choice:preset:-1", Vector2.ZERO)
	_check(s.preset_index() == 3 and root.msaa_3d == Viewport.MSAA_4X and Lighting.quality == Lighting.ULTRA,
			"Custom back a step: Ultra, applied")
	screen._on_click("toggle:reflections", Vector2.ZERO)
	_check(not s.reflections and s.preset_index() == -1, "Reflections off: Custom")
	screen._on_click("toggle:reflections", Vector2.ZERO)
	screen._on_click("choice:preset:1", Vector2.ZERO)
	_check(s.preset_index() == 0 and is_equal_approx(root.scaling_3d_scale, 0.75), "Ultra on a step: Low, applied")
	screen._on_click("choice:shadow_quality:-1", Vector2.ZERO)
	_check(s.shadow_quality == 3, "a choice wraps round")
	screen._on_click("choice:preset:1", Vector2.ZERO)
	_check(s.preset_index() == 2, "Custom on a step: High")
	# The resolution slider: set while dragged, applied when let go.
	if DisplayServer.get_name() != "headless" and ids.has("slider:resolution"):
		var track: Rect2 = ids["slider:resolution"]
		var list := Settings.resolutions()
		var at := track.position + Vector2(6 * screen.u + (track.size.x - 12 * screen.u)
				* float(list.find(Vector2i(1024, 768))) / (list.size() - 1), track.size.y / 2)
		screen._on_click("slider:resolution", at)
		_check(s.resolution == Vector2i(1024, 768), "the slider picks 1024x768 (%s)" % s.resolution)
		await _frames(2)
		_check(DisplayServer.window_get_size() == Vector2i(1280, 720), "not applied while held")
		screen._on_release("slider:resolution", at)
		await _frames(3)
		_check(DisplayServer.window_get_size() == Vector2i(1024, 768), "applied when let go (%s)"
				% DisplayServer.window_get_size())
	await _frames(3)
	var args := OS.get_cmdline_user_args()
	if args.size() > 0 and DisplayServer.get_name() != "headless":
		root.get_texture().get_image().save_png(args[0])
	screen.queue_free()
	_fresh().apply()


func _frames(count: int) -> void:
	for i in count:
		await process_frame
