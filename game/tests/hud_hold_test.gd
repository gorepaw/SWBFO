# Battlefront's HUD keeps what each top-level element of its layout draws
# until what it's drawn from changes (bf2_hud._mark; admin report 258's
# hud_hold). Checks:
# 1. fed the same fields again, nothing's gone through and it isn't redrawn;
# 2. one event changed goes through the elements drawn from it and no others
#    (the health: the health bar, not the ammo's panel);
# 3. an event gone hides its element; the radar's fields go through the
#    radar alone; the skin's colour scheme, the UI Scale and a nudge, all;
# 4. a clip arc, still while it's held, is gone through again when its hold
#    runs out and as it fades, and then stands still, put away;
# 5. whatever was kept, the draws are those of a HUD gone through whole (the
#    switch off), in the same order, with the health bar in the same place.
#   godot --headless --path game --script res://tests/hud_hold_test.gd
extends SceneTree

const Bf2Hud = preload("res://ui/bf2_hud.gd")
const Bf2Art = preload("res://ui/bf2_art.gd")
const PerfSwitches = preload("res://rendering/perf_switches.gd")

var _failures := 0
var _hud: Bf2Hud
var _fields := {}
var _yaw := 0.0


# A skin, as far as the HUD is concerned here: its scheme, changed in place.
class TestSkin extends RefCounted:
	var scheme := "alpha_blue"
	func draw_ham_bar(_on: CanvasItem, _bar: Rect2, _kind: String, _fraction: float) -> void: pass
	func draw_ham_plate(_on: CanvasItem, _plate: Rect2, _notch := true) -> void: pass
	func radar_ring(_radius: float) -> Array: return []
	func radar_blip(_kind: String, _radius: float) -> Array: return []


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failures += 1


func _initialize() -> void:
	_run.call_deferred()


# The fields set again from nothing, as battle_ui does each frame.
func _feed() -> bool:
	_hud.bindings.clear()
	_hud.bindings.merge(_fields)
	_hud.map_markers.clear()
	for i in 12:
		_hud.map_markers.append({"position": Vector2(i * 4, 9), "kind": "soldier", "color": Color.RED})
	_hud.map_player = {"position": Vector2(10, 10), "yaw": _yaw}
	_hud.map_cities = []
	_hud.map_plan = {}
	_hud.perks = []
	_hud.capture = {}
	_hud.locked_target = {}
	_hud.apply_tables()
	return _hud._mark()


# The names of the elements gone through by a draw of what's been fed.
func _walked() -> Array:
	var before := {}
	for unit: Bf2Hud.Unit in _hud._units:
		before[unit] = unit.walks
	_feed()
	_hud.queue_redraw()
	await process_frame
	await process_frame
	var out: Array = []
	for unit: Bf2Hud.Unit in _hud._units:
		if unit.walks > before[unit]:
			out.append(str(unit.node.get("text", "")))
	return out


func _places() -> Array:
	return _hud._sorted.map(func(entry: Array) -> float: return entry[0])


func _run() -> void:
	_hud = Bf2Hud.new()
	if not _hud.load_layout("res://imported_assets/hud"):
		print("SKIP hud_hold_test: no exported HUD")
		quit(0)
		return
	root.add_child(_hud)
	_hud.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_hud.size = Vector2(1280, 720)
	_hud.minimap = {"texture": ImageTexture.create_from_image(Image.create(8, 8, false, Image.FORMAT_RGBA8)),
			"left_x": -50.0, "right_x": 50.0, "top_z": -50.0, "bottom_z": 50.0}
	_fields = {"player1.weaponsEnable": true, "player1.health": true, "player1.healthFraction": 1.0,
			"player1.energyFraction": 1.0, "player1.weapon1.reticule.position": true,
			"player1.weapon1.name": "E-11", "player1.weapon1.change": true,
			"player1.weapon1.totalAmmoBullets": "30/200", "player1.map.enable": true}
	await _walked()
	await _walked()
	# 1.
	_check(not _feed(), "1. the same fields again: nothing to draw")
	var walked: Array = await _walked()
	_check(walked.is_empty(), "1. ... and drawn all the same, nothing gone through (%s)" % [walked])
	# 2.
	_fields["player1.healthFraction"] = 0.4
	_check(_feed(), "2. hurt: to be drawn")
	walked = await _walked()
	_check("player1healthbar" in walked and not "player1weaponinformation" in walked and not "player1map" in walked,
			"2. the health bar gone through, not the weapons' or the radar (%s)" % [walked])
	# 3.
	var shown := _hud._sorted.size()
	_fields.erase("player1.weapon1.totalAmmoBullets")
	walked = await _walked()
	_check(walked == ["player1weaponinformation"] and _hud._sorted.size() == shown - 1,
			"3. the ammo count gone: one draw fewer (%s, %d of %d)" % [walked, _hud._sorted.size(), shown])
	_yaw = 0.5
	walked = await _walked()
	_check(walked == ["player1map"], "3. turned: the radar alone (%s)" % [walked])
	var all := _hud._units.size()
	Bf2Art.ui_factor = 0.75
	walked = await _walked()
	_check(walked.size() == all, "3. the UI Scale: all of them (%d of %d)" % [walked.size(), all])
	Bf2Art.ui_factor = 1.0
	await _walked()
	await _walked()
	_hud.nudges["player1targetnamegroup"] = Vector2(0, 0.1)
	walked = await _walked()
	_check(walked.size() == all, "3. a nudge: all of them (%d)" % walked.size())
	_hud.skin = TestSkin.new()
	await _walked()
	await _walked()
	_fields["player1.healthFraction"] = 0.25
	await _walked()
	_check(is_equal_approx(_hud._health_fraction, 0.25), "3. the skin's health bar at a new health (%.2f)" % _hud._health_fraction)
	_hud.skin.scheme = "rebel"
	walked = await _walked()
	_check(walked.size() == all, "3. the skin's colours changed in place: all of them (%d)" % walked.size())
	_hud.skin = null
	await _walked()
	await _walked()
	# 4. (Its hold is 6 s: its last change put back in time, not waited for.)
	_fields["player1.weapon1.totalClipFraction"] = 0.5
	walked = await _walked()
	_check("player1reticule" in walked, "4. a clip: its arc gone through (%s)" % [walked])
	walked = await _walked()
	_check(not "player1reticule" in walked, "4. held, it stands still (%s)" % [walked])
	var reticule: Bf2Hud.Unit = null
	for unit: Bf2Hud.Unit in _hud._units:
		if str(unit.node.get("text", "")) == "player1reticule":
			reticule = unit
	var now := Time.get_ticks_msec() / 1000.0
	_check(reticule.until > now + 4.0 and reticule.until < now + 7.0,
			"4. ... till its hold runs out (in %.1f s)" % (reticule.until - now))
	var lit := reticule.draws.size()
	var bar: Dictionary = _hud._segment_bars["player1weapon1clipbar"]
	bar["since"] = float(bar["since"]) - 7.35  # (held 6.03 s, blinking 1.02 s, half a second's fade)
	reticule.until = now
	walked = await _walked()
	_check("player1reticule" in walked and reticule.until == 0.0, "4. fading, it's gone through every frame")
	bar["since"] = float(bar["since"]) - 2.0
	await _walked()
	walked = await _walked()
	_check(not "player1reticule" in walked and reticule.draws.size() < lit,
			"4. put away, it stands still (%d draws of %d)" % [reticule.draws.size(), lit])
	# 5.
	_fields["player1.team1.texture"] = "hud_flag_icon"
	_fields["player1.team1.reinforcements"] = 180
	_fields["player1.weapon1.totalAmmoBullets"] = "12/200"
	_fields["player1.weapon1.target.className"] = "Kitster Banai"
	await _walked()
	var kept := _places()
	var health := _hud.stat_stack()
	PerfSwitches.hud_hold = false
	walked = await _walked()
	_check(walked.size() == all, "5. the switch off: all of them gone through")
	_check(_places() == kept and kept.size() > 10, "5. ... to the same draws in the same order (%d)" % kept.size())
	_check(_hud.stat_stack() == health and health.size.x > 0.0, "5. ... and the same status stack (%s)" % health)
	PerfSwitches.hud_hold = true
	_hud.queue_free()
	await process_frame
	print("hud_hold_test: %s" % ("all passed" if _failures == 0 else "%d FAILED" % _failures))
	quit(0 if _failures == 0 else 1)
