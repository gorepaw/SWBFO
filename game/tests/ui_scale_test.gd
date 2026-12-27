# The UI Scale slider (the owner, 2026-12-26, request 303: "i want a UI scale
# slider"; 50% to 125%, "the UI is big"):
# 1. Settings: 100% by default, saved under [interface] ui_scale, clamped to
#    50%..125% and snapped to 5% when loaded; apply() hands it to Bf2Art.
# 2. A unit is the window's height / 600 times it, but never under
#    Bf2Art.MIN_UNIT_PX pixels (legible text in a small window: 50% at 768
#    lines high is 62.5%), and that floor never takes it above 100%.
# 3. The General page's slider: dragging sets the value, letting go applies
#    it (every screen redraws at it); the page still fits at 125% (a short
#    window shrinks it to fit: Bf2Screen.fit_height).
# 4. The HUD keeps together at 50% and 125%, at 1920x1080 and 1360x768: the
#    status panel is its usual units at the new unit, Battlefront's HUD is
#    scaled about the edges it keeps to (the minimap about the top-right
#    corner, the health bar about the bottom-left), and the notices under
#    the minimap stay centred on it.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const Bf2Hud = preload("res://ui/bf2_hud.gd")
const HubHud = preload("res://ui/hub_hud.gd")
const Settings = preload("res://ui/settings.gd")
const SettingsScreen = preload("res://ui/settings_screen.gd")
const OptionsView = preload("res://ui/options_view.gd")

const TEST_PATH := "user://ui_scale_test.cfg"
const SIZES := [Vector2(1920, 1080), Vector2(1360, 768)]

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if ok:
		print("ok   ", what)
	else:
		_failures += 1
		print("FAIL ", what)


func _near(a: float, b: float, tol := 0.01) -> bool:
	return absf(a - b) <= tol


func _initialize() -> void:
	_run.call_deferred()


func _paint(screen: Control) -> void:
	screen.queue_redraw()
	await process_frame
	await process_frame


func _run() -> void:
	_settings_file()
	_units()
	await _page()
	await _hud()
	Bf2Art.ui_factor = 1.0
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_PATH))
	print("ui_scale_test: %s" % ("all passed" if _failures == 0 else "%d FAILED" % _failures))
	quit(0 if _failures == 0 else 1)


func _settings_file() -> void:
	var s := Settings.new()
	s.path = TEST_PATH
	_check(is_equal_approx(s.ui_scale, 1.0), "1. the UI Scale is 100% by default")
	s.ui_scale = 0.75
	s.save_file()
	var cfg := ConfigFile.new()
	cfg.load(TEST_PATH)
	_check(is_equal_approx(float(cfg.get_value("interface", "ui_scale", -1.0)), 0.75),
			"1. saved under [interface] ui_scale")
	var back := Settings.new()
	back.path = TEST_PATH
	back.load_file()
	_check(is_equal_approx(back.ui_scale, 0.75), "1. loaded back: %.2f" % back.ui_scale)
	_check(is_equal_approx(Bf2Art.ui_factor, 0.75), "1. loading applies it (Bf2Art.ui_factor %.2f)" % Bf2Art.ui_factor)
	for pair: Array in [[3.0, 1.25], [0.1, 0.5], [0.77, 0.75], [1.12, 1.1]]:
		cfg.set_value("interface", "ui_scale", pair[0])
		cfg.save(TEST_PATH)
		var t := Settings.new()
		t.path = TEST_PATH
		t.load_file()
		_check(is_equal_approx(t.ui_scale, pair[1]), "1. a file's %.2f loads as %.2f: %.2f" % [pair[0], pair[1], t.ui_scale])
	Bf2Art.ui_factor = 1.0


func _units() -> void:
	for c: Array in [[1.0, 1080.0, 1.8], [0.5, 1080.0, 0.9], [1.25, 1080.0, 2.25], [1.0, 768.0, 1.28],
			[0.5, 768.0, 0.8], [1.25, 768.0, 1.6], [0.5, 720.0, 0.8], [1.0, 400.0, 400.0 / 600.0],
			[0.5, 400.0, 400.0 / 600.0]]:
		Bf2Art.ui_factor = c[0]
		var unit: float = Bf2Art.unit(c[1])
		_check(_near(unit, c[2], 1e-4), "2. at %d%% and %d lines a unit is %.3f px: %.3f" % [roundi(c[0] * 100), c[1], c[2], unit])
	Bf2Art.ui_factor = 1.0


func _page() -> void:
	var art: RefCounted = Bf2Art.load_from("res://imported_assets/hud")
	var settings := Settings.new()
	settings.path = TEST_PATH
	var page := SettingsScreen.new(art)
	page.settings = settings
	root.add_child(page)
	page.set_anchors_preset(Control.PRESET_TOP_LEFT)
	page.position = Vector2.ZERO
	page.size = Vector2(1920, 1080)
	await _paint(page)
	var slider := Rect2()
	for r: Dictionary in page._regions:
		if r["id"] == "slider:ui_scale":
			slider = r["rect"]
	_check(slider.size.x > 0.0, "3. the General page has a UI Scale slider")
	if slider.size.x <= 0.0:
		page.queue_free()
		return
	OptionsView.drag(page, "slider:ui_scale", Vector2(slider.position.x, slider.get_center().y), settings)
	_check(is_equal_approx(settings.ui_scale, 0.5), "3. dragged to the left end: 50%% (%.2f)" % settings.ui_scale)
	_check(is_equal_approx(Bf2Art.ui_factor, 1.0), "3. not applied while it's held")
	OptionsView.release("slider:ui_scale", settings)
	_check(is_equal_approx(Bf2Art.ui_factor, 0.5), "3. applied when it's let go")
	await _paint(page)
	_check(_near(page.u, 0.9, 1e-3), "3. the page redrawn at 50%%: %.3f px a unit" % page.u)
	for r: Dictionary in page._regions:  # (the 50% page's slider now)
		if r["id"] == "slider:ui_scale":
			slider = r["rect"]
	OptionsView.drag(page, "slider:ui_scale", Vector2(slider.end.x, slider.get_center().y), settings)
	_check(is_equal_approx(settings.ui_scale, 1.25), "3. dragged to the right end: 125%% (%.2f)" % settings.ui_scale)
	OptionsView.release("slider:ui_scale", settings)
	for s: Vector2 in SIZES:
		page.size = s
		await _paint(page)
		var window := Rect2(Vector2.ZERO, s).grow(0.5)
		var inside := page.painted_frames.all(func(r: Rect2) -> bool: return window.encloses(r))
		inside = inside and page._regions.all(func(r: Dictionary) -> bool: return window.encloses(r["rect"]))
		_check(inside and page.u <= Bf2Art.unit(s.y) + 1e-4 and page.u > s.y / 600.0,
				"3. at 125%% and %dx%d the page fits, bigger than at 100%% (%.3f px a unit)" % [s.x, s.y, page.u])
	page.queue_free()
	Bf2Art.ui_factor = 1.0
	await process_frame


func _hud() -> void:
	var art: RefCounted = Bf2Art.load_from("res://imported_assets/hud")
	var bf2 := Bf2Hud.new()
	_check(bf2.load_layout("res://imported_assets/hud"), "4. Battlefront's HUD layout loads")
	root.add_child(bf2)
	bf2.set_anchors_preset(Control.PRESET_TOP_LEFT)
	var hub := HubHud.new(art)
	hub.set_anchors_preset(Control.PRESET_TOP_LEFT)
	root.add_child(hub)
	hub.info = {"name": "Landon Gorepaw", "level": 17, "fp": 5248, "credits": 13357, "loadout_index": 0,
			"loadout_names": ["", "", "", "", ""], "loadout_keys": ["F1", "F2", "F3", "F4", "F5"],
			"keys": {"inventory": "I", "datapad": "P", "professions": "K"}, "lights": {}}
	hub.status_lines = [{"text": "Battle for Bestine"}]
	var map_node: Dictionary = bf2._find(bf2._layout, "player1map")
	var health_node: Dictionary = bf2._find(bf2._layout, "player1healthbar")
	for factor: float in [0.5, 1.25]:
		for s: Vector2 in SIZES:
			Bf2Art.ui_factor = factor
			var f: float = Bf2Art.ui_factor_at(s.y)
			var tag := "%d%% at %dx%d" % [roundi(factor * 100), s.x, s.y]
			bf2.size = s
			hub.size = s
			await _paint(hub)
			_check(_near(hub.u, Bf2Art.unit(s.y), 1e-4), "4. %s: the hub HUD at %.3f px a unit" % [tag, hub.u])
			var box: Rect2 = hub.panel_layout()["box"]
			_check(box.position.is_equal_approx(Vector2(14, 14) * hub.u) and _near(box.size.y / hub.u, 62.0),
					"4. %s: the status panel at (14, 14) units, 62 tall: %s" % [tag, box])
			var at_100 := Transform2D()
			var map_xf: Transform2D = bf2._local(map_node, true, s)
			Bf2Art.ui_factor = 1.0
			at_100 = bf2._local(map_node, true, s)
			Bf2Art.ui_factor = factor
			var want := Vector2(s.x - (s.x - at_100.origin.x) * f, at_100.origin.y * f)
			_check(map_xf.origin.is_equal_approx(want) and _near(map_xf.get_scale().x, at_100.get_scale().x * f, 1e-4),
					"4. %s: the minimap scaled about the top-right corner: %s (want %s)" % [tag, map_xf.origin, want])
			var centre: float = hub.status_layout()["centre"]
			_check(_near(centre, map_xf.origin.x, 0.5), "4. %s: the notices centred on the minimap (%.1f vs %.1f)"
					% [tag, centre, map_xf.origin.x])
			var health_xf: Transform2D = bf2._local(health_node, true, s)
			Bf2Art.ui_factor = 1.0
			var health_100: Transform2D = bf2._local(health_node, true, s)
			Bf2Art.ui_factor = factor
			var hwant := Vector2(health_100.origin.x * f, s.y - (s.y - health_100.origin.y) * f)
			_check(health_xf.origin.is_equal_approx(hwant), "4. %s: the health bar scaled about the bottom-left corner: %s (want %s)"
					% [tag, health_xf.origin, hwant])
	Bf2Art.ui_factor = 1.0
	bf2.queue_free()
	hub.queue_free()
	await process_frame
