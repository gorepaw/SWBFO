# The HUD's status panel (request 295; the owner, 2026-12-25: "looks perfect
# in the city battle full, implement it"), its screen lights and the three
# overlaps the city battle mockup fixed.
# 1. The layout (hub_hud.panel_layout) at 1920x1080 and 1360x768: the frame
#    at (14, 14) units, 62 tall, at least 280 wide; the level's 44-unit cell
#    at (+9, +9); the five 14-unit loadout boxes 3 apart, 10 right of the
#    name, on its line, each saying its switch key (request 306: F1-F5 by
#    default, the player's rebinding; a long one widens its box to 20 at most
#    and takes the room from the name); the lights 9.45 in radius, 21.7 apart, K's centre a
#    unit inside the frame's bottom-right corner, each with a 7.65 keycap at
#    its bottom right carrying its (rebindable) key; no rivet under the
#    lights; the left rail 90.45 units down. A long name shrinks (not under
#    0.8), then is cut short: the panel stays within 292 units.
# 2. Clicks while the cursor is free: a light emits light_clicked with its
#    key's action, a loadout box loadout_clicked with its index; the mouse
#    goes through elsewhere (_has_point). A box under the cursor shows that
#    loadout's name under it.
# 3. The lights' registry (ui/screen_lights.gd): n quick blinks then off, n
#    then lit until opened, a slow blink until opened, lit until opened, lit
#    while a condition holds; the strongest shows, a blink's off phase showing
#    what's under it; opening clears the until-opened ones. The jewels: green
#    and blue copies of BF2's red light, the bezel still grey.
# (hub_ui's triggers for the lights: screen_lights_test.gd; the overlaps the
# mockup fixed: hud_overlap_test.gd.)
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const HubHud = preload("res://ui/hub_hud.gd")
const ScreenLights = preload("res://ui/screen_lights.gd")
const CityBattleHud = preload("res://ui/city_battle_hud.gd")

var _failures := 0
var _started := false


func _check(ok: bool, what: String) -> void:
	if ok:
		print("ok   ", what)
	else:
		_failures += 1
		print("FAIL ", what)


func _near(a: float, b: float, tol := 0.05) -> bool:
	return absf(a - b) <= tol


func _process(_delta: float) -> bool:
	if not _started:
		_started = true
		_run()
	return false


func _info(name := "Landon Gorepaw") -> Dictionary:
	return {"name": name, "level": 16, "fp": 4748, "credits": 4428, "loadout_index": 2,
			"loadout_names": ["E-11", "Sniper", "Field Medic", "Empty Loadout", "Empty Loadout"],
			"loadout_keys": ["F1", "F2", "F3", "F4", "F5"], "keys": {"inventory": "I", "datapad": "Tab", "professions": "K"},
			"lights": {"inventory": "bright", "datapad": "idle", "professions": "lit"}, "pvp_side": 3, "pvp_seconds": 111}


func _paint(screen: Control) -> Array:
	Bf2Art.text_trace = []
	screen.queue_redraw()
	await process_frame
	await process_frame
	var trace: Array = Bf2Art.text_trace
	Bf2Art.text_trace = null
	return trace


func _run() -> void:
	var art: RefCounted = Bf2Art.load_from("res://imported_assets/hud")
	var hud := HubHud.new(art)
	hud.set_anchors_preset(Control.PRESET_TOP_LEFT)
	root.add_child(hud)
	hud.info = _info()

	# 1. The layout.
	for s: Vector2 in [Vector2(1920, 1080), Vector2(1360, 768)]:
		hud.size = s
		await _paint(hud)
		var u: float = hud.u
		var tag := "%dx%d" % [int(s.x), int(s.y)]
		var lay: Dictionary = hud.panel_layout()
		var box: Rect2 = lay["box"]
		_check(box.position.is_equal_approx(Vector2(14, 14) * u) and _near(box.size.y / u, 62.0),
				"%s: the frame at (14, 14) units, 62 tall: %s" % [tag, box])
		var name_w: float = lay["name_w"]
		_check(_near(box.size.x / u, maxf(280.0, 60.0 + name_w / u + 10.0 + 82.0 + 12.0)),
				"%s: its width max(280, 60 + name + 10 + 82 + 12) units: %.2f" % [tag, box.size.x / u])
		var cell: Rect2 = lay["level_cell"]
		_check(cell.position.is_equal_approx(box.position + Vector2(9, 9) * u) and _near(cell.size.x / u, 44.0),
				"%s: the level's cell, 44 units at (+9, +9)" % tag)
		var boxes: Array = lay["loadouts"]
		_check(boxes.size() == 5, "%s: five loadout boxes" % tag)
		var first: Rect2 = boxes[0]
		_check(_near((first.position.x - (box.position.x + 60 * u + name_w)) / u, 10.0),
				"%s: the first box 10 units right of the name" % tag)
		var spaced := true
		for i in boxes.size():
			var r: Rect2 = boxes[i]
			spaced = spaced and _near(r.size.x / u, 14.0) and _near(r.size.y / u, 14.0) \
					and (i == 0 or _near((r.position.x - (boxes[i - 1] as Rect2).end.x) / u, 3.0))
		_check(spaced, "%s: 14-unit boxes, 3 apart" % tag)
		var name_mid: float = box.position.y + 9 * u + art.line_height("gamefont_small", u) * 0.5
		_check(_near(first.get_center().y, name_mid, 0.5), "%s: the boxes on the name's line" % tag)
		var lights: Array = lay["lights"]
		_check(lights.size() == 3 and str(lights[0]["action"]) == "inventory" and str(lights[1]["action"]) == "datapad"
				and str(lights[2]["action"]) == "professions", "%s: I, P, K left to right" % tag)
		var k: Vector2 = lights[2]["centre"]
		_check(k.is_equal_approx(box.end + Vector2(-1, -1) * u), "%s: K's centre a unit inside the corner: %s vs %s" % [tag, k, box.end])
		_check(_near(((lights[2]["centre"] as Vector2).x - (lights[1]["centre"] as Vector2).x) / u, 21.7)
				and _near(((lights[1]["centre"] as Vector2).x - (lights[0]["centre"] as Vector2).x) / u, 21.7),
				"%s: the lights 21.7 units apart" % tag)
		_check(_near((lights[0]["disc"] as Rect2).size.x / u, 18.9), "%s: radius 9.45" % tag)
		var cap: Rect2 = lights[0]["keycap"]
		_check(_near(cap.size.y / u, 7.65) and cap.position.x > (lights[0]["centre"] as Vector2).x
				and cap.position.y > (lights[0]["centre"] as Vector2).y, "%s: a 7.65 keycap at a light's bottom right" % tag)
		_check(str(lights[1]["key"]) == "Tab" and (lights[1]["keycap"] as Rect2).size.x > 7.65 * u,
				"%s: the keycap says the binding, and widens for a long one" % tag)
		var clear := true
		for rivet: Dictionary in lay["rivets"]:
			var at: Vector2 = rivet["at"]
			for light: Dictionary in lights:
				if (light["disc"] as Rect2).grow(float(rivet["r"])).has_point(at):
					clear = false
		_check(clear, "%s: no rivet under the lights" % tag)
		var corner_rivet := false
		for rivet: Dictionary in lay["rivets"]:
			corner_rivet = corner_rivet or (rivet["at"] as Vector2).is_equal_approx(box.grow(2.6 * u).end)
		_check(not corner_rivet and (lay["rivets"] as Array).size() == 7, "%s: 7 rivets (3 corners, 2 along the top, 2 along the bottom), none at the bottom-right corner" % tag)
		_check(_near(hud._rail_top() / u, 90.45), "%s: the rail 90.45 units down: %.2f" % [tag, hud._rail_top() / u])
		_check(hud._rail_top() > (lay["rect"] as Rect2).end.y, "%s: the rail under the lights and keycaps" % tag)
	# The texts drawn.
	hud.size = Vector2(1920, 1080)
	var trace := await _paint(hud)
	for t: String in ["LEVEL", "16", "Landon Gorepaw", "4748 FP   |   4428 Cr", "1:51", "I", "Tab", "K", "F1", "F2", "F3", "F4", "F5"]:
		_check(trace.any(func(e: Dictionary) -> bool: return str(e["text"]) == t), "drawn: %s" % t)
	# Rebound keys (request 306): the boxes say the new ones; long ones fit.
	for s: Vector2 in [Vector2(1920, 1080), Vector2(1360, 768)]:
		hud.size = s
		hud.info = _info("Bartholomew Xandercrombie-Velasquez the Magnificent")
		hud.info["loadout_keys"] = ["Q", "Unbound", "Mouse 8", "Shift+F1", "QuoteLeft"]
		var rebound := await _paint(hud)
		var tag := "%dx%d" % [int(s.x), int(s.y)]
		var lay: Dictionary = hud.panel_layout()
		var labels: Array = lay["loadout_labels"]
		for t: String in ["Q", "-", "M8", str(labels[3]["text"]), str(labels[4]["text"])]:
			_check(rebound.any(func(e: Dictionary) -> bool: return str(e["text"]) == t), "%s: rebound, drawn: %s" % [tag, t])
		_check(str(labels[3]["text"]).begins_with("S+"), "%s: Shift+F1 shortened: %s" % [tag, labels[3]["text"]])
		var fits := true
		var end := -INF
		for i in 5:
			var r: Rect2 = lay["loadouts"][i]
			var label: Dictionary = labels[i]
			fits = fits and r.size.x / hud.u <= 20.05 and r.position.x > end and float(label["scale"]) >= 0.55 \
					and art.text_width("gamefont_tiny", str(label["text"]), hud.u * float(label["scale"])) <= r.size.x
			end = r.end.x
		_check(fits, "%s: each label inside its box, boxes apart, none over 20 units" % tag)
		_check((lay["box"] as Rect2).size.x <= 292.0 * hud.u + 0.5 and end <= (lay["box"] as Rect2).end.x,
				"%s: the panel still within 292 units: %.1f" % [tag, (lay["box"] as Rect2).size.x / hud.u])
	hud.size = Vector2(1920, 1080)

	# A long name.
	hud.info = _info("Bartholomew Xandercrombie-Velasquez the Magnificent")
	await _paint(hud)
	var long_lay: Dictionary = hud.panel_layout()
	_check(float(long_lay["name_scale"]) >= 0.8 and float(long_lay["name_scale"]) < 1.0, "a long name shrinks, not under 0.8")
	_check(str(long_lay["name"]).ends_with(".."), "... then is cut short: %s" % long_lay["name"])
	_check((long_lay["box"] as Rect2).size.x <= 292.0 * hud.u + 0.5, "the panel within 292 units: %.1f" % [(long_lay["box"] as Rect2).size.x / hud.u])
	var board_left := (hud.size.x - CityBattleHud.PANEL_W * hud.u) * 0.5
	_check((long_lay["rect"] as Rect2).end.x < board_left, "clear of a city battle's scoreboard at 16:9")
	hud.info = _info()

	# 2. Clicks and the tooltip.
	await _paint(hud)
	var lay2: Dictionary = hud.panel_layout()
	var clicked_lights: Array = []
	var clicked_boxes: Array = []
	hud.light_clicked.connect(func(a: String) -> void: clicked_lights.append(a))
	hud.loadout_clicked.connect(func(i: int) -> void: clicked_boxes.append(i))
	for light: Dictionary in lay2["lights"]:
		_check(hud._has_point(light["centre"]), "the mouse takes %s's light" % light["action"])
		_press(hud, light["centre"])
	_check(clicked_lights == ["inventory", "datapad", "professions"], "the lights' clicks: %s" % [clicked_lights])
	_press(hud, (lay2["loadouts"][3] as Rect2).get_center())
	_check(clicked_boxes == [3], "box 4 clicked: loadout 3: %s" % [clicked_boxes])
	_check(not hud._has_point(Vector2(hud.size.x * 0.5, hud.size.y * 0.5)) and not hud._has_point((lay2["box"] as Rect2).get_center()),
			"the mouse goes through elsewhere (the panel's middle too)")
	var feed_hud := HubHud.new(art)
	feed_hud.feed_only = true
	feed_hud._panel_hits = hud._panel_hits.duplicate()
	_check(not feed_hud._has_point((lay2["loadouts"][0] as Rect2).get_center()), "the feed HUD takes none")
	feed_hud.free()
	var motion := InputEventMouseMotion.new()
	motion.position = (lay2["loadouts"][1] as Rect2).get_center()
	hud._gui_input(motion)
	var frames_before := 1
	var tip_trace := await _paint(hud)
	_check(tip_trace.any(func(e: Dictionary) -> bool: return str(e["text"]) == "Sniper"), "hovering box 2 shows its name")
	_check(tip_trace.any(func(e: Dictionary) -> bool: return str(e["text"]) == "Click or press F2 to switch"), "... and how to switch to it")
	_check(hud.painted_frames.size() == frames_before + 1 and hud.painted_frames[-1].position.y > (lay2["loadouts"][1] as Rect2).end.y,
			"... in a frame under it")
	motion.position = (lay2["loadouts"][2] as Rect2).get_center()
	hud._gui_input(motion)
	tip_trace = await _paint(hud)
	_check(tip_trace.any(func(e: Dictionary) -> bool: return str(e["text"]) == "Worn now"), "the worn one says so")
	hud.notification(Control.NOTIFICATION_MOUSE_EXIT)
	tip_trace = await _paint(hud)
	_check(not tip_trace.any(func(e: Dictionary) -> bool: return str(e["text"]) == "Field Medic"), "the name goes when the mouse leaves")

	# 3. The registry.
	var reg := ScreenLights.new()
	reg.blink("inventory", "new_item", 2, false, 100.0)
	_check(reg.state("inventory", 100.0) == "bright" and reg.state("inventory", 100.3) == "idle"
			and reg.state("inventory", 100.6) == "bright" and reg.state("inventory", 100.9) == "idle",
			"two quick blinks")
	_check(reg.blinking(100.9) and reg.state("inventory", 101.2) == "idle" and not reg.has("inventory", "new_item")
			and not reg.blinking(101.2), "... then off, the reason gone")
	reg.blink("datapad", "structure", 3, true, 200.0)
	_check(reg.state("datapad", 200.0) == "bright" and reg.state("datapad", 200.3) == "idle", "three blinks...")
	_check(reg.state("datapad", 202.0) == "lit" and reg.state("datapad", 900.0) == "lit", "... then lit")
	reg.opened("datapad")
	_check(reg.state("datapad", 900.0) == "idle", "... until the datapad's opened")
	reg.slow("professions", "perk_choice", 300.0)
	_check(reg.state("professions", 300.1) == "bright" and reg.state("professions", 301.0) == "idle"
			and reg.state("professions", 301.7) == "bright", "a slow blink")
	reg.slow("professions", "perk_choice", 301.0)
	_check(reg.state("professions", 301.7) == "bright", "... its phase kept when asked again")
	reg.set_while("professions", "held", true)
	_check(reg.state("professions", 301.0) == "lit", "a blink's off phase shows what's under it (lit)")
	reg.opened("professions")
	_check(reg.state("professions", 301.7) == "lit" and not reg.has("professions", "perk_choice"),
			"opening clears the slow blink, not a lit-while")
	reg.set_while("professions", "held", false)
	_check(reg.state("professions", 301.7) == "idle", "the condition gone: idle")
	reg.lit_until_opened("inventory", "x")
	reg.blink("inventory", "y", 2, false, 400.0)
	_check(reg.state("inventory", 400.0) == "bright" and reg.state("inventory", 400.3) == "lit", "a quick blink over a lit light")
	reg.opened("inventory")
	_check(reg.state("inventory", 400.0) == "idle", "opening clears it all")
	var red := ScreenLights.jewel("red")
	if red == null:
		print("skip the jewels (no loadscreens export)")
	else:
		var src := red.get_image()
		var green := ScreenLights.recolored(src, "green")
		var blue := ScreenLights.recolored(src, "blue")
		var mid := Vector2i(src.get_width() / 2, src.get_height() / 2)
		var cg := green.get_pixelv(mid)
		var cb := blue.get_pixelv(mid)
		var cr := src.get_pixelv(mid)
		_check(cg.g > cg.r * 2.0 and cb.b > cb.r * 2.0 and cr.r > cr.g * 2.0, "red, green and blue jewels: %s %s %s" % [cr, cg, cb])
		_check(cb.b > cr.r * 1.15, "the blue jewel lifted: %.2f vs red %.2f" % [cb.b, cr.r])
		var rim := Vector2i(2, src.get_height() / 2)
		var gr := green.get_pixelv(rim)
		var br := blue.get_pixelv(rim)
		_check(absf(gr.r - gr.g) < 0.06 and absf(br.r - br.b) < 0.06, "the bezel stays grey: %s %s" % [gr, br])

	hud.queue_free()
	print("status_panel_test: ", "FAILED %d" % _failures if _failures else "ok")
	quit(1 if _failures else 0)


func _press(screen: Control, at: Vector2) -> void:
	var press := InputEventMouseButton.new()
	press.button_index = MOUSE_BUTTON_LEFT
	press.pressed = true
	press.position = at
	screen._gui_input(press)
	var release := press.duplicate() as InputEventMouseButton
	release.pressed = false
	screen._gui_input(release)
