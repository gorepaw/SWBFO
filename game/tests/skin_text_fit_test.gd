# The Galaxies UI skin keeps every screen's text where Battlefront's fits
# (docs/GALAXIES_UI_SKIN.md). Galaxies' Verdana runs a little wider or
# narrower than Battlefront's fonts, character by character, and the screens'
# layouts are Battlefront's. Each screen screen_fit_test paints (and its
# pages) is painted twice, Battlefront's look and Galaxies', at 1280x720 and
# 1024x768, with Bf2Art.text_trace recording its text. In Galaxies' look:
# 1. no button's label runs past the button's caps where Battlefront's
#    didn't;
# 2. no text runs out of the frame Battlefront's sat in (or off the window);
# 3. no two texts on a line run into each other where Battlefront's didn't.
#
#   godot --headless --path game --script res://tests/skin_text_fit_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const SwgSkin = preload("res://ui/swg_skin.gd")
const Settings = preload("res://ui/settings.gd")
const SIZES := [Vector2(1280, 720), Vector2(1024, 768)]
const SLACK := 1.0  # pixels

var _fit: GDScript = load("res://tests/screen_fit_test.gd")
var _art: RefCounted
var _skin: RefCounted
var _settings: RefCounted
var _failures: PackedStringArray = []
var _checked := 0


func _initialize() -> void:
	_art = Bf2Art.load_from("res://imported_assets/hud")
	_skin = SwgSkin.load_from()
	if _art == null or _skin == null:
		push_error("skin_text_fit_test: missing hud art or the Galaxies skin export")
		quit(1)
		return
	_art = _art.ui_view()
	_settings = Settings.new()
	_run.call_deferred()


func _run() -> void:
	var cases: Array = []
	for name: String in _fit.SCREENS:
		cases.append([name, "", {"settings": _fit.SETTINGS} if name == "settings_screen" else {}])
	for page: Array in _fit.PAGES:
		cases.append(page)
	var menu: GDScript = load("res://scenes/main_menu.gd")
	for c: Array in cases:
		var screen: Control = load("res://ui/%s.gd" % c[0]).new(_art)
		await _check(screen, c[0] + (" (%s)" % c[1] if c[1] != "" else ""), c[2])
	await _check(menu.JoinServerScreen.new(_art), "main menu: join server", {})
	await _check(menu.MainMenuOverlay.new(_art), "main menu", {})
	Bf2Art.text_trace = null
	Bf2Art.set_ui_skin(null)
	if not _failures.is_empty():
		for f in _failures:
			print("FAIL: ", f)
		print("skin_text_fit_test: %d FAILED in %d layouts" % [_failures.size(), _checked])
		quit(1)
		return
	print("skin_text_fit_test: all passed (%d layouts)" % _checked)
	quit(0)


func _paint(screen: Control, skin: RefCounted) -> Array:
	Bf2Art.set_ui_skin(skin)
	Bf2Art.text_trace = []
	screen.queue_redraw()
	await process_frame
	await process_frame
	var trace: Array = Bf2Art.text_trace
	Bf2Art.text_trace = null
	return trace


func _check(screen: Control, label: String, props: Dictionary) -> void:
	root.add_child(screen)
	screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	screen.position = Vector2.ZERO
	screen.visible = true
	for k: String in props:
		screen.set(k, _settings if props[k] is String and props[k] == _fit.SETTINGS else props[k])
	for s: Vector2 in SIZES:
		screen.size = s
		var before: Array = await _paint(screen, null)
		var after: Array = await _paint(screen, _skin)
		var frames: Array[Rect2] = screen.painted_frames.duplicate()
		_checked += 1
		_compare("%s at %dx%d" % [label, int(s.x), int(s.y)], before, after, frames, Rect2(Vector2.ZERO, s),
				float(screen.u))
	screen.queue_free()
	await process_frame


# Battlefront's entry for each of Galaxies' (the same text, font and kind,
# in painting order); null where a wrap made it different.
func _pairs(before: Array, after: Array) -> Array:
	var queues := {}
	for e: Dictionary in before:
		var key := "%s|%s|%s" % [e["kind"], e["font"], e["text"]]
		if not queues.has(key):
			queues[key] = []
		queues[key].append(e)
	var out: Array = []
	for e: Dictionary in after:
		var key := "%s|%s|%s" % [e["kind"], e["font"], e["text"]]
		var q: Array = queues.get(key, [])
		out.append(q.pop_front() if not q.is_empty() else null)
	return out


func _compare(where: String, before: Array, after: Array, frames: Array[Rect2], window: Rect2, u: float) -> void:
	var pairs := _pairs(before, after)
	var texts: Array = []  # [galaxies, battlefront] of each text
	for i in after.size():
		var now: Dictionary = after[i]
		var was: Variant = pairs[i]
		if was == null or str(now["text"]).strip_edges() == "":
			continue
		var r: Rect2 = now["rect"]
		if now["kind"] == "button":
			var room := r.size.x - r.size.y * 0.5
			if float(now["width"]) > room + SLACK and float(now["width"]) > float(was["width"]) + SLACK:
				_failures.append("%s: button \"%s\" (%s): its label is %.0f px in %.0f px of room (Battlefront's %.0f)"
						% [where, now["text"], now["font"], now["width"], room, was["width"]])
			continue
		texts.append([now, was])
		# The frame Battlefront's text sat in: the smallest enclosing it.
		var old: Rect2 = was["rect"]
		var home := window
		for f: Rect2 in frames:
			if f.grow(SLACK).encloses(old) and f.get_area() < home.get_area():
				home = f
		if home.grow(SLACK).encloses(old) and not home.grow(SLACK).encloses(r):
			_failures.append("%s: \"%s\" (%s) runs out of its %s by %.0f px" % [where, _short(now["text"]), now["font"],
					"window" if home == window else "frame", maxf(home.position.x - r.position.x, r.end.x - home.end.x)])
	# Two texts on one line run into each other.
	for i in texts.size():
		for j in range(i + 1, texts.size()):
			var a: Rect2 = texts[i][0]["rect"]
			var b: Rect2 = texts[j][0]["rect"]
			if not _same_line(a, b):
				continue
			var overlap := minf(a.end.x, b.end.x) - maxf(a.position.x, b.position.x)
			if overlap <= SLACK:
				continue
			var a0: Rect2 = texts[i][1]["rect"]
			var b0: Rect2 = texts[j][1]["rect"]
			if minf(a0.end.x, b0.end.x) - maxf(a0.position.x, b0.position.x) > -SLACK:
				continue  # (touched in Battlefront's look too: that's the layout's, not the skin's)
			_failures.append("%s: \"%s\" and \"%s\" run into each other by %.0f px" % [where, _short(texts[i][0]["text"]),
					_short(texts[j][0]["text"]), overlap])


func _same_line(a: Rect2, b: Rect2) -> bool:
	var shared := minf(a.end.y, b.end.y) - maxf(a.position.y, b.position.y)
	return shared > 0.5 * minf(a.size.y, b.size.y)


func _short(t: String) -> String:
	return t if t.length() <= 40 else t.substr(0, 37) + "..."
