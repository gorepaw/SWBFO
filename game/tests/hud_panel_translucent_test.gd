# Bug report 253 ("the frame for the eopie's health bar at the bottom, the
# background is black, it's not translucent like it's supposed to be like all
# the others"): the companion's frame beside the ability bar was drawn in
# "border_popup" (Battlefront's black popup, 0.96 opaque in the Galaxies skin)
# over a dark fill, where the loadout box and the quest tracker use
# "border_3_pieces" with nothing under it. Same for a group's loot-roll and
# invite prompts. At 1920x1080 and 1280x720, in Battlefront's look and the
# Galaxies skin:
# 1. the companion's frame (full size and small, while scanning) is drawn in
#    the very style the loadout box and the quest tracker are;
# 2. so is a group invite's prompt;
# 3. no HUD panel is drawn in the opaque "border_popup" while those are up;
# 4. bug report 255 ("the background of the harvesting progress bar (and
#    salvaging) is black"): a channel bar (Harvesting, with its progress) is in
#    that same style, not the black frame, and its track is the shared
#    translucent dark grey (Bf2Screen.BAR_TRACK, alpha < 1, no darker than the
#    "Press E" bar's): the only "border_popup" left on the bar are the Battlefront
#    look's slot cells.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const AbilityBar = preload("res://ui/ability_bar.gd")
const HubHud = preload("res://ui/hub_hud.gd")
const GroupHud = preload("res://ui/group_hud.gd")
const SwgSkin = preload("res://ui/swg_skin.gd")
const OPAQUE := "border_popup"


func _fail(msg: String) -> void:
	push_error("hud_panel_translucent_test: " + msg)
	quit(1)


# The style a screen painted `rect` in ("" if it painted no such frame).
func _style_of(screen: Control, rect: Rect2) -> String:
	for i in screen.painted_frames.size():
		if screen.painted_frames[i].is_equal_approx(rect):
			return screen.painted_styles[i]
	return ""


func _initialize() -> void:
	var base := Bf2Art.load_from("res://imported_assets/hud")
	var swg := SwgSkin.load_from()
	assert(base != null, "missing hud art")
	var checked := 0
	for skinned in [false, true]:
		var art: RefCounted = base
		if skinned:
			if swg == null:
				break  # (no Galaxies skin export here)
			Bf2Art.set_ui_skin(swg)
			art = base.ui_view()
		else:
			Bf2Art.set_ui_skin(null)
		var bar := AbilityBar.new(art)
		var hud := HubHud.new(art)
		var group := GroupHud.new(art)
		for c: Control in [bar, hud, group]:
			c.set_anchors_preset(Control.PRESET_TOP_LEFT)
			root.add_child(c)
		bar.slots = [{"key": "1", "id": "doc_heal_dart", "name": "Heal Dart", "cooldown": 0.0, "total": 1.0}]
		bar.channel = {"name": "Harvesting (J to stop)", "progress": 0.63, "left": 1.5}
		bar.companion = {"name": "Eopie", "health": 120.0, "max_health": 300.0, "mode": "Following"}
		hud.info = {"credits": 285, "fp": 300, "level": 5, "loadout_name": "Standard Issue", "inv_key": "I"}
		hud.tracker = {"title": "Cold Steel", "step": "Craft a Vibroblade", "line": "", "progress": 0.0, "distance": 49.0, "log_key": "L"}
		group._group = {"invite_from": "Trooper"}
		for s: Vector2 in [Vector2(1920, 1080), Vector2(1280, 720)]:
			var where := "%dx%d%s" % [int(s.x), int(s.y), ", Galaxies skin" if skinned else ""]
			for scanning in [false, true]:
				for c: Control in [bar, hud, group]:
					c.size = s
				bar.scanning = scanning
				for c: Control in [bar, hud, group]:
					c.queue_redraw()
				await process_frame
				await process_frame
				var tag := "%s%s" % [where, ", scanning" if scanning else ""]
				if not bar.pet_rect.has_area():
					return _fail("no companion frame at %s" % tag)
				var pet := _style_of(bar, bar.pet_rect)
				if pet == "":
					return _fail("the companion's frame wasn't painted as a frame at %s" % tag)
				# The panels the player sees it beside: the loadout box, the quest tracker.
				var shared: Array[String] = []
				for r: Rect2 in hud.painted_frames:
					shared.append(_style_of(hud, r))
				if shared.is_empty():
					return _fail("the hub HUD painted no panels at %s" % tag)
				for st: String in shared:
					if st != pet:
						return _fail("the companion's frame is in %s, the loadout box and quest tracker in %s (%s)" % [pet, st, tag])
				# 2. A group invite's prompt.
				if group.painted_frames.is_empty():
					return _fail("no group prompt painted at %s" % tag)
				for st: String in group.painted_styles:
					if st != pet:
						return _fail("the group prompt is in %s, not %s (%s)" % [st, pet, tag])
				# 3. Nothing opaque among the panels.
				for screen: Control in [bar, hud, group]:
					for st: String in screen.painted_styles:
						if st == OPAQUE and screen != bar:  # (the toolbar's slots and the channel's track stay dark cells)
							return _fail("a panel is in the opaque %s at %s" % [OPAQUE, tag])
				# 4. The channel bar.
				if not bar.channel_rect.has_area():
					return _fail("no channel bar painted at %s" % tag)
				if bar.painted_styles.count(pet) != 2:
					return _fail("the companion's and the channel's frames should both be in %s: %s (%s)" % [pet, bar.painted_styles, tag])
				var slot_cells := 0 if skinned or scanning else 1
				if bar.painted_styles.count(OPAQUE) != slot_cells:
					return _fail("the bar has %d frames in %s, expected %d (%s)" % [bar.painted_styles.count(OPAQUE), OPAQUE, slot_cells, tag])
				var track: Color = bar.BAR_TRACK
				if track.a >= 1.0 or track.a < 0.5 or absf(track.r - track.g) > 0.02 or absf(track.g - track.b) > 0.02 or track.r < 0.05:
					return _fail("the bar track isn't a translucent dark grey: %s (%s)" % [track, tag])
				if pet == OPAQUE:
					return _fail("the companion's frame is in the opaque %s at %s" % [OPAQUE, tag])
				checked += 1
		for c: Control in [bar, hud, group]:
			c.queue_free()
	Bf2Art.set_ui_skin(null)
	print("hud_panel_translucent_test: all passed (%d checks)" % checked)
	quit(0)
