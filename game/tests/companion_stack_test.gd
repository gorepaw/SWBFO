# Bug report 256 ("i wish the companion health bar at the bottom was above my
# healthbar instead of at the bottom anchored to the actionbar"): the
# companion's frame stood at the bottom centre, left of the ability bar. It
# stands at the left now, over the player's own status stack: the weapon
# names, the weapon panels and the health bars (the Battlefront layout draws
# those and can't shift, so it goes over the lot: Bf2Hud.stat_stack), as wide
# as the health bar, a second (The Pack) stacked over the first. The channel
# bar stays on the ability bar. With a real Bf2Hud and AbilityBar, at every
# size screen_fit uses, in Battlefront's look and the Galaxies skin, with the
# shield bar up or not, with one companion and two, full size and small
# (the scanner out):
# 1. the frames' left edge is the health bar's, their width its width (full
#    size);
# 2. each ends above the stack's top (the weapon names, the panels, the shield
#    bar) and so above the health bar, never meeting a weapon panel;
# 3. two are stacked, the second wholly over the first, not meeting it;
# 4. they never meet the ability bar's slots (with their labels) or the
#    channel bar, and stay under the status panel at the top left;
# 5. without a status stack (no HUD), they stand at the bottom left, on screen.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const Bf2Hud = preload("res://ui/bf2_hud.gd")
const AbilityBar = preload("res://ui/ability_bar.gd")
const SwgSkin = preload("res://ui/swg_skin.gd")
const SIZES := [Vector2(1920, 1080), Vector2(1600, 900), Vector2(1366, 768), Vector2(1280, 720),
		Vector2(1280, 1024), Vector2(1024, 768)]


func _fail(msg: String) -> void:
	push_error("companion_stack_test: " + msg)
	quit(1)


func _pet(name: String) -> Dictionary:
	return {"name": name, "health": 120.0, "max_health": 300.0, "mode": "Following  (T: command, Y: store)"}


func _initialize() -> void:
	var swg := SwgSkin.load_from()
	var checked := 0
	for skinned in [false, true]:
		if skinned and swg == null:
			break  # (no Galaxies skin export here)
		Bf2Art.set_ui_skin(swg if skinned else null)
		var hud := Bf2Hud.new()
		root.add_child(hud)
		if not hud.load_layout("res://imported_assets/hud"):
			return _fail("no hud layout")
		hud.set_anchors_preset(Control.PRESET_TOP_LEFT)
		if skinned:
			hud.skin = swg
		hud.bindings = {"player1.weaponsEnable": true, "player1.health": true, "player1.healthFraction": 0.8,
				"player1.energyFraction": 1.0, "player1.weapon1.name": "E-11 Blaster Carbine",
				"player1.weapon1.change": true, "player1.weapon2.name": "C-22 Frag Detonator",
				"player1.weapon2.change": true, "player1.weapon2.totalAmmoBullets": "4",
				"player1.weapon1.ammoInfinite": true}
		var art: RefCounted = hud.art.ui_view() if skinned else hud.art
		var bar := AbilityBar.new(art)
		root.add_child(bar)
		bar.set_anchors_preset(Control.PRESET_TOP_LEFT)
		var slots: Array = []
		for i in 7:
			slots.append({"key": str(i + 1), "id": "doc_heal_dart", "name": "Heal Dart", "cooldown": 0.0, "total": 1.0,
					"aim": {"label": "You", "tone": "self"}})
		bar.slots = slots
		bar.channel = {"name": "Harvesting (J to stop)", "progress": 0.63, "left": 1.5}
		for s: Vector2 in SIZES:
			for shield in [-1.0, 0.6]:
				hud.size = s
				bar.size = s
				hud.shield_fraction = shield
				hud.queue_redraw()
				await process_frame
				await process_frame
				var stack := hud.stat_stack()
				var health: Rect2 = hud._health_rect
				var where := "%dx%d%s%s" % [int(s.x), int(s.y), ", Galaxies skin" if skinned else "", ", shield" if shield >= 0.0 else ""]
				if not stack.has_area() or health.size.x <= 0.0:
					return _fail("no status stack at %s" % where)
				if stack.position.y > health.position.y - 20.0 * s.y / 600.0:
					return _fail("the weapon block isn't in the stack at %s: %s, health %s" % [where, stack, health])
				for panel: Rect2 in hud._panels.values():
					if panel.has_area() and panel.position.y < stack.position.y - 0.5:
						return _fail("a weapon panel is over the stack's top at %s: %s, %s" % [where, panel, stack])
				for pets in [1, 2]:
					for scanning in [false, true]:
						bar.status_stack = stack
						bar.scanning = scanning
						bar.companion = _pet("Eopie")
						bar.companion2 = _pet("Dewback") if pets == 2 else {}
						bar.queue_redraw()
						await process_frame
						await process_frame
						var tag := "%s, %d companion%s%s" % [where, pets, "s" if pets == 2 else "", ", small" if scanning else ""]
						var u: float = bar.u
						if bar.pet_rects.size() != pets:
							return _fail("%d frames drawn at %s" % [bar.pet_rects.size(), tag])
						var slot_top := s.y - 5.0 * u - AbilityBar.SLOT * u - AbilityBar.AIM_LABEL_RISE * u
						var slot_band := Rect2(0.0, slot_top, s.x, s.y - slot_top)
						var previous := Rect2()
						for i in pets:
							var r: Rect2 = bar.pet_rects[i]
							# 1. At the health bar's left, as wide (full size).
							if absf(r.position.x - health.position.x) > 0.5:
								return _fail("frame %d isn't at the health bar's left at %s: %s, %s" % [i, tag, r, health])
							if not scanning and absf(r.size.x - health.size.x) > 0.5:
								return _fail("frame %d isn't the health bar's width at %s: %s, %s" % [i, tag, r, health])
							# 2. Over the stack, so over the health bar and the weapon panels.
							if r.end.y > stack.position.y + 0.5 or r.end.y > health.position.y:
								return _fail("frame %d isn't over the stack at %s: %s, stack %s" % [i, tag, r, stack])
							if r.intersects(health.grow(1.0)) or r.intersects(stack):
								return _fail("frame %d meets the status stack at %s: %s, %s" % [i, tag, r, stack])
							for panel: Rect2 in hud._panels.values():
								if panel.has_area() and r.intersects(panel):
									return _fail("frame %d meets a weapon panel at %s: %s, %s" % [i, tag, r, panel])
							# 3. Stacked upward.
							if i > 0 and (r.end.y > previous.position.y - 0.5 or r.intersects(previous)):
								return _fail("frame %d isn't over frame %d at %s: %s, %s" % [i, i - 1, tag, r, previous])
							previous = r
							# 4. Clear of the bar and what's above (the loadout box).
							if r.intersects(slot_band):
								return _fail("frame %d meets the slots at %s: %s" % [i, tag, r])
							if bar.channel_rect.has_area() and r.intersects(bar.channel_rect):
								return _fail("frame %d meets the channel bar at %s: %s, %s" % [i, tag, r, bar.channel_rect])
							if r.position.y < 90.45 * u:  # (the status panel and its lights: hub_hud._rail_top, request 295)
								return _fail("frame %d runs up into the status panel at %s: %s" % [i, tag, r])
						if not bar.pet_rect.encloses(previous):
							return _fail("pet_rect doesn't hold its frames at %s" % tag)
				bar.status_stack = Rect2()
				bar.scanning = false
				bar.companion = _pet("Eopie")
				bar.companion2 = _pet("Dewback")
				bar.queue_redraw()
				await process_frame
				await process_frame
				# 5. No HUD stack.
				for r: Rect2 in bar.pet_rects:
					if r.position.x < 0.0 or r.position.y < 0.0 or r.end.y > s.y or r.end.x > s.x * 0.5:
						return _fail("frame off its place with no HUD at %s: %s" % [where, r])
				checked += 1
		hud.queue_free()
		bar.queue_free()
	Bf2Art.set_ui_skin(null)
	print("companion_stack_test: all passed (%d sizes/looks)" % checked)
	quit(0)
