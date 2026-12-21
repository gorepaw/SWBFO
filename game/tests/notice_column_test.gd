# Bug report 198: the battle result's one long line ("Naboo: 5 kills, 6
# deaths, 0 captures (+103 FP, +178 Cr, +9419 profession XP)") ran across the
# quest tracker at the right. The hub HUD's middle messages (the result
# notice, the profession level-up banner) now stay in the free middle between
# the left rail and the tracker's frame.
# 1. At 1920x1080, 1600x900, 1280x720 and 1024x768 with the tracker shown, the
#    long banner's text (headline and wrapped detail) never meets the tracker's
#    rect (a margin apart), stays right of the left rail's narrowest end, and
#    keeps every word (wrapped, not cut: the lines join back into the text).
# 2. The left rail ends before the notice begins.
# 3. A text that fits the screen's middle with the tracker shown stays centred
#    on the screen; the long one, centred in the free column, when it
#    doesn't fit; with no tracker the long one is centred on the screen.
# 4. A headline long enough to be boxed alone wraps inside the column too.
# 5. The level-up banner's box keeps clear of the tracker as well.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const HubHud = preload("res://ui/hub_hud.gd")
const SIZES := [Vector2(1920, 1080), Vector2(1600, 900), Vector2(1280, 720), Vector2(1024, 768)]
const BANNER := "Defeat at Naboo: 5 kills, 6 deaths, 0 captures (+103 FP, +178 Cr, +9419 profession XP)"
const SHORT := "Victory at Endor: 12 kills, 1 death, 3 captures"
const LONG_HEADLINE := "The war terminal is closed while the battle for Mos Eisley goes on, and every queue is held until it ends"


func _initialize() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var hud := HubHud.new(art)
	root.add_child(hud)
	hud.set_anchors_preset(Control.PRESET_TOP_LEFT)
	hud.tracker = {"title": "Destroy: Valarian Compound Thugs",
			"step": "Break up the camp (7.5 km west): kill Valarian Syndicate", "progress": "0/23",
			"distance": "7.5 km", "log_key": "L"}
	hud.notice_alpha = 1.0
	var checked := 0
	for s: Vector2 in SIZES:
		hud.size = s
		hud.u = s.y / Bf2Art.FONT_REFERENCE
		var u: float = hud.u
		var where := "%dx%d" % [int(s.x), int(s.y)]
		hud.tracker_hidden = false
		var rail: Rect2 = hud._tracker_parts()["box"]
		var left_end := HubHud.COLUMN_LEFT * u
		assert(rail.size.x > 0.0 and rail.end.x <= s.x + 0.5, "the tracker's rect at %s: %s" % [where, rail])

		# 1. The long banner beside the tracker.
		hud.notice = BANNER
		var lay: Dictionary = hud._notice_layout()
		var text_rect: Rect2 = lay["rect"]
		assert(not text_rect.intersects(rail), "the banner meets the tracker at %s: %s, %s" % [where, text_rect, rail])
		assert(text_rect.end.x <= rail.position.x - HubHud.COLUMN_MARGIN * u + 0.5,
				"no margin to the tracker at %s: %s, %s" % [where, text_rect, rail])
		assert(text_rect.position.x >= left_end - 0.5, "the banner is in the left rail at %s: %s" % [where, text_rect])
		for r: Rect2 in lay["rects"]:
			assert(not r.intersects(rail), "a banner line meets the tracker at %s: %s" % [where, r])
		assert(lay["headline"] == "Defeat", "the headline at %s: %s" % [where, lay["headline"]])
		var detail_lines: PackedStringArray = lay["detail_lines"]
		assert(" ".join(detail_lines) == BANNER.trim_prefix("Defeat at "),
				"words lost at %s: %s" % [where, detail_lines])
		assert(not (" ".join(detail_lines)).contains(".."), "a cut line at %s" % where)
		# 2. The left rail stops short of it.
		assert(14.0 * u + hud._rail_width() <= text_rect.position.x + 0.5,
				"the rail meets the banner at %s: %s" % [where, hud._rail_width()])
		# 3. Centred on the screen when it fits, else in the column; no tracker: the screen's.
		var mid := s.x * 0.5
		var centre: float = lay["centre"]
		var widest := 0.0
		for r: Rect2 in lay["rects"]:
			widest = maxf(widest, r.size.x)
		var sym := 2.0 * minf(mid - left_end, rail.position.x - HubHud.COLUMN_MARGIN * u - mid)
		if widest <= sym:
			assert(absf(centre - mid) < 0.5, "not centred on the screen at %s: %f" % [where, centre])
		else:
			assert(centre - widest * 0.5 >= left_end - 0.5 and centre + widest * 0.5 <= rail.position.x, "the column's centre at %s" % where)
		hud.notice = SHORT
		var short: Dictionary = hud._notice_layout()
		assert(not (short["rect"] as Rect2).intersects(rail), "the short notice meets the tracker at %s" % where)
		var short_widest := 0.0
		for r: Rect2 in short["rects"]:
			short_widest = maxf(short_widest, r.size.x)
		if short_widest <= sym:
			assert(absf(float(short["centre"]) - mid) < 0.5, "the short notice is off centre at %s" % where)
		hud.notice = BANNER
		hud.tracker_hidden = true
		var free: Dictionary = hud._notice_layout()
		var free_widest := 0.0
		for r: Rect2 in free["rects"]:
			free_widest = maxf(free_widest, r.size.x)
		var free_sym := 2.0 * minf(mid - left_end, s.x - 40.0 * u - mid)
		if free_widest <= free_sym:
			assert(absf(float(free["centre"]) - mid) < 0.5, "no tracker: not centred at %s: %f" % [where, free["centre"]])
		assert(" ".join(free["detail_lines"] as PackedStringArray) == BANNER.trim_prefix("Defeat at "), "words lost, no tracker, at %s" % where)
		hud.tracker_hidden = false

		# 4. A headline alone, too long for one line: boxed, wrapped, in the column.
		hud.notice = LONG_HEADLINE
		var boxed: Dictionary = hud._notice_layout()
		var box: Rect2 = boxed["box"]
		assert(not bool(boxed["big"]) and box.size.x > 0.0, "the long headline wasn't boxed at %s" % where)
		assert(not box.intersects(rail), "the boxed headline meets the tracker at %s: %s" % [where, box])
		assert(box.position.x >= left_end - 0.5, "the boxed headline is in the left rail at %s: %s" % [where, box])
		assert(" ".join(boxed["headline_lines"] as PackedStringArray) == LONG_HEADLINE, "headline words lost at %s" % where)

		# 5. The level-up banner.
		var up_w: float = hud._level_up_width()
		var up_centre: float = hud._column(HubHud.LEVEL_UP_MAX_W * u, up_w).x
		var up_box := Rect2(up_centre - up_w * 0.5, 100.0 * u, up_w, 80.0 * u)
		assert(not up_box.intersects(rail) and up_box.end.x <= rail.position.x, "the level-up banner meets the tracker at %s: %s" % [where, up_box])
		assert(up_box.position.x >= left_end - 0.5, "the level-up banner is in the left rail at %s: %s" % [where, up_box])
		checked += 1
	hud.queue_free()
	print("notice_column_test: all passed (%d sizes)" % checked)
	quit(0)
