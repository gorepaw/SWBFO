# The overlaps request 295's city battle mockup fixed (the owner, 2026-12-25:
# "looks perfect in the city battle full, implement it"):
# 1. The group list starts under the left rail (24 units under where it
#    ends: its header over the first row), else 30% down as before.
# 2. While a city battle's scoreboard is up, the left rail stops 6 units
#    short of it (about 303 units at 16:9), so a commander's transmission
#    wraps instead of running under it.
# 3. Too many buffs for one column at full height: every pill one line, its
#    name only, about six to a column; one under the cursor says what it does.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const HubHud = preload("res://ui/hub_hud.gd")
const GroupHud = preload("res://ui/group_hud.gd")
const AbilityBar = preload("res://ui/ability_bar.gd")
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
	var motion := InputEventMouseMotion.new()
	var group := GroupHud.new(art)
	group.size = Vector2(1920, 1080)
	group.u = 1.8
	_check(_near(group.members_top(), 1080 * 0.3), "the group list at 30% with no rail")
	group.rail_bottom = 500.0
	_check(_near(group.members_top(), 500.0 + 24.0 * 1.8), "the group list 24 units under a long rail")
	group.free()
	hud.size = Vector2(1920, 1080)
	hud.u = 1.8
	hud.info = {"name": "Landon Gorepaw", "level": 12, "fp": 100, "credits": 500, "loadout_index": 0}
	await _paint(hud)
	_check(_near(hud.rail_end, (hud.panel_layout()["rect"] as Rect2).end.y, 0.5),
			"rail_end the status panel's drawn bottom (its lights' keycaps): %.1f" % hud.rail_end)
	hud.top_cover = 0.0
	var free_w: float = hud._rail_width()
	hud.top_cover = 0.2
	var boarded: float = hud._rail_width()
	var board_x := (1920.0 - CityBattleHud.PANEL_W * 1.8) * 0.5
	_check(_near(free_w / 1.8, 340.0) and _near(boarded / 1.8, 303.33, 0.1) and 14 * 1.8 + boarded <= board_x - 6 * 1.8 + 0.01,
			"the rail 6 units short of the scoreboard: %.2f (free %.2f)" % [boarded / 1.8, free_w / 1.8])
	var bar := AbilityBar.new(art)
	bar.set_anchors_preset(Control.PRESET_TOP_LEFT)
	root.add_child(bar)
	bar.size = Vector2(1920, 1080)
	var buffs: Array = []
	for i in 7:
		buffs.append({"name": "Buff %d" % i, "remaining": 100.0 + i, "heal_per_second": 2.0})
	bar.effects = buffs.slice(0, 3)
	await _paint(bar)
	_check(not bar.effects_compact and _near((bar.effect_rects[0] as Rect2).size.y / bar.u, 31.0), "three buffs: two lines each")
	bar.effects = buffs
	await _paint(bar)
	var one_line := bar.effect_rects.all(func(r: Rect2) -> bool: return _near(r.size.y / bar.u, 18.0))
	var columns := {}
	for r: Rect2 in bar.effect_rects:
		columns[roundi(r.end.x)] = int(columns.get(roundi(r.end.x), 0)) + 1
	_check(bar.effects_compact and one_line and int(columns.values().max()) >= 6,
			"seven buffs: one line each, %s to a column" % [columns.values()])
	var tip_at := (bar.effect_rects[0] as Rect2).get_center()
	_check(bar._has_point(tip_at), "a pill takes the mouse while it's free")
	motion.position = tip_at
	bar._gui_input(motion)
	var bar_trace := await _paint(bar)
	_check(bar_trace.any(func(e: Dictionary) -> bool: return str(e["text"]).begins_with("heals")), "its tooltip says what it does")
	bar.queue_free()
	hud.queue_free()
	print("hud_overlap_test: ", "FAILED %d" % _failures if _failures else "ok")
	quit(1 if _failures else 0)
