# The buffs at the top right (bug report 351: "make the buffs in the top right
# go side by side instead of overlapping the quest tracker"): side by side in
# rows left of the radar, never on the quest tracker, the radar, the status
# panel, the FPS readout or each other; five to one row at 1920x1080.
#   tools/test/run_gd_tests.sh buff_row_test
#   (windowed, on the second monitor, -- --shot=<prefix> saves a picture)
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const HubHud = preload("res://ui/hub_hud.gd")
const AbilityBar = preload("res://ui/ability_bar.gd")
const FpsCounter = preload("res://ui/fps_counter.gd")

const MAP_RADIUS := 0.125  # screen heights (Bf2Hud's radar, AbilityBar.MAP_EDGE)
const NAMES := ["Gungan Shield Lore (Naboo)", "Corellian Munitions (Corellia)", "Swamp Remedies (Rori)",
		"Plains Runners (Dantooine)", "Dune Racers (Tatooine)", "Forest Sentinels (Endor)", "Well Fed", "Inspired: Second Wind"]
const MODIFIERS := [["shield_capacity", 1.05], ["ammo_use", 0.9], ["debuff_duration", 0.95],
		["energy_restore", 1.05], ["vehicle_speed", 1.05], ["max_health", 1.05], ["max_health", 1.1], ["energy_restore", 1.1]]

var _failures := 0
var _started := false
var _shot := ""


func _check(ok: bool, what: String) -> void:
	if ok:
		print("ok   ", what)
	else:
		_failures += 1
		print("FAIL ", what)


func _process(_delta: float) -> bool:
	if not _started:
		_started = true
		for arg in OS.get_cmdline_user_args():
			if arg.begins_with("--shot="):
				_shot = arg.trim_prefix("--shot=")
		_run()
	return false


func _buffs(count: int) -> Array:
	var out: Array = []
	for i in count:
		out.append({"name": NAMES[i], "id": "planet:%d" % i, "remaining": 1e7 if i < 5 else 900.0,
				"modifiers": [{"stat": MODIFIERS[i][0], "add": 0.0, "multiply": MODIFIERS[i][1]}]})
	return out


func _run() -> void:
	var art: RefCounted = Bf2Art.load_from("res://imported_assets/hud")
	var hud := HubHud.new(art)
	hud.set_anchors_preset(Control.PRESET_TOP_LEFT)
	root.add_child(hud)
	var bar := AbilityBar.new(art)
	bar.set_anchors_preset(Control.PRESET_TOP_LEFT)
	root.add_child(bar)
	hud.info = {"name": "Landon Gorepaw", "level": 35, "fp": 1414, "credits": 14610, "loadout_index": 2}
	hud.tracker = {"title": "Squill Diving", "step": "Find the Squill cave's entrance", "line": "legacy",
			"distance": "3.7 km", "log_key": "L"}
	for screen: Vector2 in [Vector2(1920, 1080), Vector2(1360, 768), Vector2(1024, 768)]:
		for factor: float in [0.5, 0.75, 1.0, 1.25]:
			Bf2Art.set_ui_factor(factor)
			hud.size = screen
			bar.size = screen
			hud.queue_redraw()
			bar.queue_redraw()
			await process_frame
			await process_frame
			var kept: Dictionary = hud.keep_clear()
			var f: float = Bf2Art.ui_factor_at(screen.y)
			var radius := screen.y * MAP_RADIUS * f
			var map := Rect2(screen.x - screen.x * (1.0 - HubHud.MAP_CENTER_X) * f - radius,
					screen.y * 0.110884 * f - radius, radius * 2.0, radius * 2.0)
			# (The counter's text at this height, as FpsCounter places it.)
			var tall := screen.y
			var fps := Rect2(screen.x - tall * 0.15 - tall * 0.012, tall * 0.008, tall * 0.15, tall / 36.0)
			var left: Array[Rect2] = kept["left"]
			var right: Array[Rect2] = kept["right"]
			right.append(fps)
			bar.keep_left = left
			bar.keep_right = right
			var tracker: Rect2 = hud._tracker_parts()["box"]
			var panel: Rect2 = hud.panel_layout()["rect"]
			for count in range(5, 9):
				var where := "%dx%d at %d%%, %d buffs" % [int(screen.x), int(screen.y), roundi(factor * 100), count]
				bar.effects = _buffs(count)
				bar.queue_redraw()
				await process_frame
				await process_frame
				var rects: Array[Rect2] = bar.effect_rects
				var bad := "" if rects.size() == count else "%d pills" % rects.size()
				var rows := {}
				for i in rects.size():
					var r: Rect2 = rects[i]
					rows[roundi(r.position.y)] = true
					for hit: Array in [["tracker", tracker], ["radar", map], ["status panel", panel], ["FPS", fps]]:
						if r.intersects(hit[1]):
							bad += " pill %d %s on the %s %s;" % [i, r, hit[0], hit[1]]
					if not Rect2(Vector2.ZERO, screen).encloses(r):
						bad += " pill %d off the screen %s;" % [i, r]
					for k in i:
						if r.intersects(rects[k]):
							bad += " pills %d and %d;" % [k, i]
				_check(bad == "", "%s: clear (%d rows)%s" % [where, rows.size(), bad])
				if count == 5 and screen.x / screen.y > 1.7 and factor <= 1.0:
					_check(rows.size() == 1, "%s: one row (%d)" % [where, rows.size()])
				if _shot != "" and factor == 1.0 and count == 5:
					await process_frame
					root.get_texture().get_image().save_png("%s_%d.png" % [_shot, int(screen.x)])
	Bf2Art.set_ui_factor(1.0)
	bar.queue_free()
	hud.queue_free()
	print("buff_row_test: ", "FAILED %d" % _failures if _failures else "ok")
	quit(1 if _failures else 0)
