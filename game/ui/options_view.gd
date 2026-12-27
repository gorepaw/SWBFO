# The options, as the pause menu and the main menu's Settings screen both
# show them (in Battlefront II's style): three pages, General (page id
# "settings": mouse, view, audio, the UI scale and skin), Graphics (the window, resolution and
# rendering quality) and Keybinds (every rebindable action with its keyboard
# and controller bindings, scrolled with the wheel), with tabs between them.
# Draws on and handles clicks for a Bf2Screen `s` (its text, buttons and
# regions).
extends RefCounted

const Bf2Screen = preload("res://ui/bf2_screen.gd")
const Settings = preload("res://ui/settings.gd")
const Lighting = preload("res://rendering/lighting.gd")
const ViewDistance = preload("res://rendering/view_distance.gd")
const ROW := 30.0   # units, a keybind row
const BIND_W := 170.0  # units, a binding's button
const TABS := [["settings", "General"], ["graphics", "Graphics"], ["keybinds", "Keybinds"]]
# The Graphics page's rows: a label this wide, then its control.
const G_LABEL := 118.0
const G_CONTROL := 150.0
const G_ROW := 33.0
const G_QUALITY_ROW := 31.0  # (the Quality column: 12 rows)


static func paint_tabs(s: Control, box: Rect2, page: String) -> void:
	var u: float = s.u
	var w := 160.0 * u
	var x0 := box.get_center().x - 1.5 * w - 10 * u
	var y := box.position.y + 50 * u
	for i in TABS.size():
		s.button(Rect2(x0 + i * (w + 10 * u), y, w, 28 * u), TABS[i][1], "page:" + TABS[i][0], page == TABS[i][0])


static func paint_settings(s: Control, box: Rect2, settings: Settings) -> void:
	var u: float = s.u
	var x := box.position.x + 50 * u
	var y := box.position.y + 100 * u
	s.text("gamefont_medium", "Mouse", Vector2(x, y), "Left", Bf2Screen.ACCENT)
	y += 30 * u
	_slider(s, Vector2(x, y), "Sensitivity", "sensitivity", (settings.mouse_sensitivity - 0.2) / 2.8,
			"%.1f" % settings.mouse_sensitivity)
	y += 36 * u
	_toggle(s, Vector2(x, y), "Invert Mouse", "invert", settings.invert_mouse)
	y += 36 * u
	_toggle(s, Vector2(x, y), "Auto Target", "auto_target", settings.auto_target)
	y += 36 * u
	_toggle(s, Vector2(x, y), "Aim Assist", "aim_assist", settings.aim_assist)
	y += 36 * u
	_toggle(s, Vector2(x, y), "Toggle Sprint", "toggle_sprint", settings.toggle_sprint)
	y += 46 * u
	s.text("gamefont_medium", "View", Vector2(x, y), "Left", Bf2Screen.ACCENT)
	y += 30 * u
	_slider(s, Vector2(x, y), "Field of View", "fov", (settings.field_of_view - 50.0) / 50.0,
			"%d" % roundi(settings.field_of_view))
	y += 36 * u
	_toggle(s, Vector2(x, y), "First Person", "first_person", settings.first_person)
	y += 36 * u
	_toggle(s, Vector2(x, y), "Show My Name", "show_own_name", settings.show_own_name)
	# The right column: audio (the display's on the Graphics page).
	x = box.position.x + 410 * u
	y = box.position.y + 100 * u
	s.text("gamefont_medium", "Audio", Vector2(x, y), "Left", Bf2Screen.ACCENT)
	y += 30 * u
	for row: Array in [["Master", "master_volume", settings.master_volume], ["Effects", "sfx_volume", settings.sfx_volume],
			["Music", "music_volume", settings.music_volume], ["Voice", "voice_volume", settings.voice_volume]]:
		_slider(s, Vector2(x, y), row[0], row[1], row[2], "%d%%" % roundi(float(row[2]) * 100.0))
		y += 34 * u
	# The interface: its size (applied when the slider's let go: the screen
	# would change size under the pointer), and the look, Battlefront II's or
	# Galaxies' (docs/GALAXIES_UI_SKIN.md), when Galaxies' was exported.
	y += 12 * u
	s.text("gamefont_medium", "Interface", Vector2(x, y), "Left", Bf2Screen.ACCENT)
	y += 30 * u
	_slider(s, Vector2(x, y), "UI Scale", "ui_scale",
			inverse_lerp(Settings.UI_SCALE_MIN, Settings.UI_SCALE_MAX, settings.ui_scale),
			"%d%%" % roundi(settings.ui_scale * 100.0))
	if Settings.galaxies_skin_available():
		y += 34 * u
		_choice(s, Vector2(x, y), "UI Skin", "ui_skin", Settings.SKIN_NAMES[settings.ui_skin])
		y += 34 * u
		_choice(s, Vector2(x, y), "Colours", "ui_scheme", Settings.SwgSkin.SCHEMES[settings.ui_scheme][1],
				settings.ui_skin == Settings.SKIN_GALAXIES)


# The Graphics page: the display at the left (window mode, resolution,
# screen, vsync, frame-rate limit, brightness, the frame-rate counter), the
# rendering quality at the right (a preset, or each of render scale,
# upscaler, anti-aliasing, MSAA, shadows, lighting, reflections, bolt
# lights, texture filtering, view distance and ground cover; a little closer
# together than the display's, to fit). Every change applies at once
# (the resolution when its slider's let go; view distance and ground cover
# show from the next world loaded).
static func paint_graphics(s: Control, box: Rect2, settings: Settings) -> void:
	var u: float = s.u
	var x := box.position.x + 40 * u
	var y := box.position.y + 100 * u
	var row := G_ROW * u
	s.text("gamefont_medium", "Display", Vector2(x, y), "Left", Bf2Screen.ACCENT)
	y += 30 * u
	_choice(s, Vector2(x, y), "Window Mode", "window_mode", Settings.WINDOW_MODE_NAMES[settings.window_mode])
	y += row
	var list := Settings.resolutions()
	var shown := settings.shown_resolution()
	_slider(s, Vector2(x, y), "Resolution", "resolution",
			float(Settings.resolution_index(list, shown)) / maxf(1.0, list.size() - 1.0),
			"%dx%d" % [shown.x, shown.y], G_LABEL, G_CONTROL)
	y += 21 * u
	s.text("gamefont_tiny", s.fit_text("gamefont_tiny", settings.resolution_note(), (G_CONTROL + 85) * u),
			Vector2(x + G_LABEL * u, y), "Left", Bf2Screen.DIM)
	y += row - 6 * u
	if DisplayServer.get_screen_count() > 1:
		var screen := settings.monitor if settings.monitor >= 0 else DisplayServer.window_get_current_screen()
		_choice(s, Vector2(x, y), "Monitor", "monitor", "Screen %d" % (screen + 1))
		y += row
	_choice(s, Vector2(x, y), "Vertical Sync", "vsync_mode", Settings.VSYNC_NAMES[settings.vsync_mode])
	y += row
	var limit := maxi(0, Settings.FPS_LIMITS.find(settings.max_fps))
	_slider(s, Vector2(x, y), "Frame Limit", "max_fps", float(limit) / (Settings.FPS_LIMITS.size() - 1),
			"None" if settings.max_fps == 0 else "%d" % settings.max_fps, G_LABEL, G_CONTROL)
	y += row
	_slider(s, Vector2(x, y), "Brightness", "brightness", settings.brightness - 0.5,
			"%d%%" % roundi(settings.brightness * 100.0), G_LABEL, G_CONTROL)
	y += row
	_toggle(s, Vector2(x, y), "Show FPS", "show_fps", settings.show_fps, G_LABEL)

	x = box.position.x + 405 * u
	y = box.position.y + 100 * u
	row = G_QUALITY_ROW * u
	s.text("gamefont_medium", "Quality", Vector2(x, y), "Left", Bf2Screen.ACCENT)
	y += 30 * u
	var preset := settings.preset_index()
	_choice(s, Vector2(x, y), "Preset", "preset", "Custom" if preset < 0 else Settings.QUALITY_NAMES[preset])
	y += row
	var top := Settings.RENDER_SCALE_MAX if settings.upscaler == Settings.UPSCALE_BILINEAR else 1.0
	var scale := settings.effective_render_scale()
	_slider(s, Vector2(x, y), "Render Scale", "render_scale",
			(scale - Settings.RENDER_SCALE_MIN) / (top - Settings.RENDER_SCALE_MIN),
			"%d%%" % roundi(scale * 100.0), G_LABEL, G_CONTROL)
	y += row
	_choice(s, Vector2(x, y), "Upscaler", "upscaler", Settings.UPSCALER_NAMES[settings.upscaler])
	y += row
	_choice(s, Vector2(x, y), "Anti-Aliasing", "anti_aliasing", "By FSR 2" if settings.upscaler == Settings.UPSCALE_FSR2
			else Settings.AA_NAMES[settings.anti_aliasing], settings.upscaler != Settings.UPSCALE_FSR2)
	y += row
	_choice(s, Vector2(x, y), "MSAA", "msaa", Settings.MSAA_NAMES[settings.msaa])
	y += row
	_choice(s, Vector2(x, y), "Shadows", "shadow_quality", Settings.QUALITY_NAMES[settings.shadow_quality])
	y += row
	_choice(s, Vector2(x, y), "Lighting", "lighting", Lighting.quality_name(settings.lighting_quality))
	y += row
	_toggle(s, Vector2(x, y), "Reflections", "reflections", settings.reflections, G_LABEL)
	y += row
	_toggle(s, Vector2(x, y), "Bolt Lights", "bolt_lights", settings.bolt_lights, G_LABEL)
	y += row
	_choice(s, Vector2(x, y), "Textures", "texture_filtering",
			"Anisotropic " + Settings.FILTER_NAMES[settings.texture_filtering] if settings.texture_filtering > 0 else "Trilinear")
	y += row
	_slider(s, Vector2(x, y), "View Distance", "view_distance",
			(settings.view_distance - ViewDistance.MIN) / (ViewDistance.MAX - ViewDistance.MIN),
			"%d%%" % roundi(settings.view_distance * 100.0), G_LABEL, G_CONTROL)
	y += row
	_toggle(s, Vector2(x, y), "Ground Cover", "ground_cover", settings.ground_cover, G_LABEL)
	var hint := "Fullscreen never changes your screen's own mode: another resolution is scaled to fit it."
	s.text("gamefont_tiny", s.fit_text("gamefont_tiny", hint, box.size.x - 60 * u),
			Vector2(box.get_center().x, box.end.y - 74 * u), "Center", Bf2Screen.DIM)


# The keybinds from row `scroll`, one action to a row with its keyboard or
# mouse binding and its controller one (bug report 201); returns the scroll,
# kept in range. `rebinding` is the binding waiting for an input: an action's
# name for its keyboard one, "pad:<action>" for its controller one.
static func paint_keybinds(s: Control, box: Rect2, settings: Settings, rebinding: String, scroll: int) -> int:
	var u: float = s.u
	var left := box.position.x + 40 * u
	var key_x := box.end.x - 50 * u - 2 * BIND_W * u - 10 * u
	var pad_x := box.end.x - 50 * u - BIND_W * u
	var top := box.position.y + 96 * u
	s.text("gamefont_tiny", "Action", Vector2(left, top), "Left", Bf2Screen.DIM)
	s.text("gamefont_tiny", "Keyboard / Mouse", Vector2(key_x + BIND_W * u * 0.5, top), "Center", Bf2Screen.DIM)
	s.text("gamefont_tiny", "Controller / Joystick", Vector2(pad_x + BIND_W * u * 0.5, top), "Center", Bf2Screen.DIM)
	top += 20 * u
	var bottom := box.end.y - 66 * u
	var rows := maxi(1, int((bottom - top) / (ROW * u)))
	var total := Settings.ACTIONS.size()
	scroll = clampi(scroll, 0, maxi(0, total - rows))
	for r in rows:
		var i := scroll + r
		if i >= total:
			break
		var action: Array = Settings.ACTIONS[i]
		var name: String = action[0]
		var y := top + r * ROW * u
		s.text("gamefont_small", s.fit_text("gamefont_small", action[1], key_x - left - 10 * u),
				Vector2(left, y + 5 * u), "Left", Bf2Screen.TEXT)
		var waiting := "Press an input..."
		var key_label := waiting if rebinding == name else Settings.binding_name(settings.bindings[name])
		s.button(Rect2(Vector2(key_x, y), Vector2(BIND_W, ROW - 4) * u), key_label, "bind:" + name, rebinding == name)
		var pad_label := waiting if rebinding == "pad:" + name \
				else Settings.binding_name(str(settings.pad_bindings.get(name, "")))
		s.button(Rect2(Vector2(pad_x, y), Vector2(BIND_W, ROW - 4) * u), pad_label, "bind:pad:" + name,
				rebinding == "pad:" + name)
	if total > rows:
		# Where the list is: Battlefront's scroll bar down the right side (the
		# screen's "_scroll" is this list's first row; dragging it sets that).
		s.scrollbar(Rect2(box.end.x - 24 * u, top, 8 * u, rows * ROW * u), "_scroll", rows, total)
	var hint := "Press a key, mouse button, controller button, stick or trigger. Esc cancels, Backspace clears." \
			if rebinding != "" else "Click a binding to change it. Scroll for more."
	s.text("gamefont_tiny", hint, Vector2(box.get_center().x, bottom + 2 * u), "Center", Bf2Screen.DIM)
	return scroll


# A binding clicked (`rebinding`, as paint_keybinds takes it): from now on
# a stick or trigger counts from where it sits.
static func begin_rebind(settings: Settings) -> void:
	settings.pad_rest = Settings.axes_at_rest()
	settings.rebind_modifier = KEY_NONE


# An input while `rebinding` waits: a key or mouse button sets the action's
# keyboard binding, a controller's button, stick or trigger its controller
# binding, whichever of the two was clicked; Escape cancels, Backspace clears
# the one clicked. Returns what's waiting afterwards ("" when done), or null
# if the event is none of those (a mouse moved, a stick barely pushed).
# A modifier (Shift, Ctrl, Alt, Meta) pressed waits for what comes with it
# (Shift, then L, is "Shift+L"): let go with nothing between, it's the binding.
static func rebind(settings: Settings, rebinding: String, event: InputEvent) -> Variant:
	var action := rebinding.trim_prefix("pad:")
	if event is InputEventKey and not rebinding.begins_with("pad:"):
		var held := (event as InputEventKey).physical_keycode
		if Settings.is_modifier_key(held):
			if event.pressed:
				if not event.echo:
					settings.rebind_modifier = held
			elif settings.rebind_modifier == held:
				settings.rebind_modifier = KEY_NONE
				settings.bindings[action] = int(held)
				settings.apply()
				return ""
			return rebinding
	if event is InputEventKey and event.pressed:
		var key := (event as InputEventKey).physical_keycode
		if key == KEY_ESCAPE:
			return ""
		if key == KEY_BACKSPACE:
			if rebinding.begins_with("pad:"):
				settings.pad_bindings[action] = ""
			else:
				settings.bindings[action] = ""
			settings.apply()
			return ""
	var pad: Variant = Settings.pad_binding_from(event, settings.pad_rest)
	if pad != null:
		settings.pad_bindings[action] = pad
		settings.apply()
		return ""
	var binding: Variant = Settings.binding_from(event)
	if binding != null:
		settings.bindings[action] = binding
		settings.apply()
		return ""
	return null


static func _slider(s: Control, at: Vector2, label: String, id: String, fraction: float, value: String,
		label_w := 140.0, track_w := 160.0) -> void:
	var u: float = s.u
	s.text("gamefont_small", s.fit_text("gamefont_small", label, (label_w - 6) * u), at + Vector2(0, 3) * u, "Left",
			Bf2Screen.TEXT)
	# A groove, filled with Battlefront's slider bar up to the value, and its
	# red-lit knob.
	var track := Rect2(at + Vector2(label_w, 6) * u, Vector2(track_w, 10) * u)
	var fill := clampf(fraction, 0, 1)
	var skin: RefCounted = s.art.skin()
	if skin != null:
		skin.draw_slider(s, track, fill)
		s.text("gamefont_small", value, at + Vector2(label_w + track_w + 12, 3) * u, "Left", Bf2Screen.DIM)
		s.region(Rect2(track.position - Vector2(6, 8) * u, track.size + Vector2(12, 16) * u), "slider:" + id)
		return
	s.draw_rect(track, Color(0.02, 0.03, 0.06, 0.9))
	var bar: Texture2D = s.art.texture("slider_bg")
	if bar != null:
		# Only the bar's opaque middle band (its sides are clear), so the fill
		# runs right up to the knob.
		s.draw_texture_rect_region(bar, Rect2(track.position, Vector2(track.size.x * fill, track.size.y)),
				Rect2(bar.get_width() * 0.375, 0, bar.get_width() * 0.25, bar.get_height()), Color(0.75, 0.85, 1.0))
	s.draw_rect(track, Color(0.55, 0.6, 0.7), false, maxf(1.0, u))
	var knob := Vector2(track.position.x + fill * track.size.x, track.get_center().y)
	s.draw_rect(Rect2(knob - Vector2(7, 11) * u, Vector2(14, 22) * u), Color(0.05, 0.05, 0.08))
	s.art.draw_icon(s, "slider_fg", Rect2(knob - Vector2(6, 10) * u, Vector2(12, 20) * u))
	s.text("gamefont_small", value, at + Vector2(label_w + track_w + 12, 3) * u, "Left", Bf2Screen.DIM)
	s.region(Rect2(track.position - Vector2(6, 8) * u, track.size + Vector2(12, 16) * u), "slider:" + id)


static func _toggle(s: Control, at: Vector2, label: String, id: String, on: bool, label_w := 140.0) -> void:
	var u: float = s.u
	s.text("gamefont_small", label, at + Vector2(0, 3) * u, "Left", Bf2Screen.TEXT)
	var mark := Rect2(at + Vector2(label_w, -2) * u, Vector2(22, 22) * u)
	s.art.draw_icon(s, "bf2_radiobutton_on" if on else "bf2_radiobutton_off", mark)
	s.region(Rect2(at - Vector2(0, 4) * u, Vector2(label_w + 30, 28) * u), "toggle:" + id)


# A choice stepped through with the arrows at either side of its value
# ("choice:<id>:-1" and ":1"); `enabled` false shows it, dimmed, unclickable.
static func _choice(s: Control, at: Vector2, label: String, id: String, value: String, enabled := true) -> void:
	var u: float = s.u
	s.text("gamefont_small", s.fit_text("gamefont_small", label, (G_LABEL - 6) * u), at + Vector2(0, 3) * u, "Left",
			Bf2Screen.TEXT)
	var box := Rect2(at + Vector2(G_LABEL, -3) * u, Vector2(G_CONTROL + 60, 24) * u)
	var arrow := Vector2(24, 24) * u
	s.button(Rect2(box.position, arrow), "<", "choice:%s:-1" % id, false, false, enabled)
	s.button(Rect2(Vector2(box.end.x - arrow.x, box.position.y), arrow), ">", "choice:%s:1" % id, false, false, enabled)
	var middle := box.size.x - 2 * arrow.x - 8 * u
	s.text("gamefont_small", s.fit_text("gamefont_small", value, middle), Vector2(box.get_center().x, at.y + 3 * u),
			"Center", Bf2Screen.TEXT if enabled else Bf2Screen.DIM)


# A click on a slider or toggle: applied. False if it was neither.
static func click(s: Control, id: String, at: Vector2, settings: Settings) -> bool:
	if id.begins_with("slider:"):
		drag(s, id, at, settings)
		return true
	if id.begins_with("toggle:"):
		match id.substr(7):
			"invert": settings.invert_mouse = not settings.invert_mouse
			"auto_target": settings.auto_target = not settings.auto_target
			"aim_assist": settings.aim_assist = not settings.aim_assist
			"toggle_sprint": settings.toggle_sprint = not settings.toggle_sprint
			"first_person": settings.first_person = not settings.first_person
			"show_own_name": settings.show_own_name = not settings.show_own_name
			"show_fps": settings.show_fps = not settings.show_fps
			"ground_cover": settings.ground_cover = not settings.ground_cover  # (from the next world loaded)
			"reflections": settings.reflections = not settings.reflections
			"bolt_lights": settings.bolt_lights = not settings.bolt_lights
		settings.apply()
		return true
	if id.begins_with("choice:"):
		var parts := id.split(":")
		step_choice(settings, parts[1], int(parts[2]))
		settings.apply()
		return true
	return false


# A Graphics page choice stepped by `by` (1 or -1), wrapping round.
static func step_choice(settings: Settings, what: String, by: int) -> void:
	match what:
		"window_mode": settings.window_mode = wrapi(settings.window_mode + by, 0, Settings.WINDOW_MODE_NAMES.size())
		"monitor":
			var count := maxi(1, DisplayServer.get_screen_count())
			var screen := settings.monitor if settings.monitor >= 0 else DisplayServer.window_get_current_screen()
			settings.monitor = wrapi(screen + by, 0, count)
		"vsync_mode": settings.vsync_mode = wrapi(settings.vsync_mode + by, 0, Settings.VSYNC_NAMES.size())
		"preset":
			var at := settings.preset_index()
			if at < 0:
				at = 2 if by > 0 else 3  # (from Custom: High, or Ultra going back)
				at -= by
			settings.apply_preset(wrapi(at + by, 0, Settings.PRESETS.size()))
		"upscaler":
			settings.upscaler = wrapi(settings.upscaler + by, 0, Settings.UPSCALER_NAMES.size())
			if settings.upscaler != Settings.UPSCALE_BILINEAR:
				settings.render_scale = minf(settings.render_scale, 1.0)  # (FSR only scales up)
		"anti_aliasing": settings.anti_aliasing = wrapi(settings.anti_aliasing + by, 0, Settings.AA_NAMES.size())
		"msaa": settings.msaa = wrapi(settings.msaa + by, 0, Settings.MSAA_NAMES.size())
		"shadow_quality": settings.shadow_quality = wrapi(settings.shadow_quality + by, 0, Settings.QUALITY_NAMES.size())
		"lighting": settings.lighting_quality = wrapi(settings.lighting_quality + by, Lighting.LOW, Lighting.ULTRA + 1)
		"texture_filtering":
			settings.texture_filtering = wrapi(settings.texture_filtering + by, 0, Settings.FILTER_NAMES.size())
		"ui_skin": settings.ui_skin = wrapi(settings.ui_skin + by, 0, Settings.SKIN_NAMES.size())
		"ui_scheme": settings.ui_scheme = wrapi(settings.ui_scheme + by, 0, Settings.SwgSkin.SCHEMES.size())


# A slider let go: the resolution's applied now (not while it's dragged: the
# window would change size under the pointer).
static func release(id: String, settings: Settings) -> void:
	if id == "slider:resolution" or id == "slider:ui_scale":
		settings.apply()


static func drag(s: Control, id: String, at: Vector2, settings: Settings) -> void:
	if not id.begins_with("slider:"):
		return
	var u: float = s.u
	var area := Rect2()
	for r: Dictionary in s._regions:
		if r["id"] == id:
			area = r["rect"]
	if area.size.x <= 0:
		return
	var fraction := clampf((at.x - area.position.x - 6 * u) / (area.size.x - 12 * u), 0.0, 1.0)
	match id.substr(7):
		"sensitivity": settings.mouse_sensitivity = snappedf(0.2 + fraction * 2.8, 0.1)
		"fov": settings.field_of_view = roundf(50.0 + fraction * 50.0)
		"ui_scale":  # (applied when let go: release)
			settings.ui_scale = clampf(snappedf(lerpf(Settings.UI_SCALE_MIN, Settings.UI_SCALE_MAX, fraction),
					Settings.UI_SCALE_STEP), Settings.UI_SCALE_MIN, Settings.UI_SCALE_MAX)
		"resolution":
			var list := Settings.resolutions()
			settings.resolution = list[roundi(fraction * (list.size() - 1))]
		"max_fps":
			settings.max_fps = Settings.FPS_LIMITS[roundi(fraction * (Settings.FPS_LIMITS.size() - 1))]
			settings.apply()
		"brightness":
			settings.brightness = snappedf(0.5 + fraction, 0.05)
			settings.apply()
		"view_distance":  # (from the next world loaded)
			var reach := snappedf(lerpf(ViewDistance.MIN, ViewDistance.MAX, fraction), 0.05)
			if not is_equal_approx(reach, settings.view_distance):
				settings.view_distance = reach
				settings.apply()
		"render_scale":
			var top := Settings.RENDER_SCALE_MAX if settings.upscaler == Settings.UPSCALE_BILINEAR else 1.0
			var scale := snappedf(lerpf(Settings.RENDER_SCALE_MIN, top, fraction), 0.05)
			if not is_equal_approx(scale, settings.render_scale):
				settings.render_scale = scale
				settings.apply()
		"master_volume":
			settings.master_volume = snappedf(fraction, 0.05)
			settings.apply()
		"sfx_volume":
			settings.sfx_volume = snappedf(fraction, 0.05)
			settings.apply()
		"music_volume":
			settings.music_volume = snappedf(fraction, 0.05)
			settings.apply()
		"voice_volume":
			settings.voice_volume = snappedf(fraction, 0.05)
			settings.apply()
