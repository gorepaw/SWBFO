# Bug report 205 ("that harvesting ui elements can be lower"): the channel bar
# (Harvesting (J to stop), salvaging, sampling, the loadout switch: AbilityBar's
# channel) sat at 62% of the screen's height, just under the middle, over the
# character. It stands low now, over the slots and their "You" label, and
# follows whatever the bottom HUD takes. At 1920x1080, 1600x900, 1366x768,
# 1280x720 and 1024x768, with a companion's frame beside the slots:
# 1. its bar is the same size (260 x 14 units), centred, in the lower part of
#    the screen, its name, bar and share ending above the slots' "You" label;
# 2. it never meets a slot, the companion's frame or the weapon panel at the
#    bottom left;
# 3. with the "Press E" bar up it ends above that bar;
# 4. with the resource scanner open (no slots, the companion small at the
#    bottom, the scanner's panels low in the middle) it ends above the
#    panels, and clear of the "Press E" bar over them, and of the companion.
# 5. Admin request 259: an ability's channel (Track's scouting, a Seeker
#    Probe's, Sample DNA's) holds you still as a harvest does, so its label
#    is its ChannelName (else its Name) and the key that stops it, read from
#    the shipped specialists.ini; drawn, it sits where the harvest's did.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const AbilityBar = preload("res://ui/ability_bar.gd")
const HubHud = preload("res://ui/hub_hud.gd")
const SpecialistUI = preload("res://scenes/specialist_ui.gd")
const SIZES := [Vector2(1920, 1080), Vector2(1600, 900), Vector2(1366, 768), Vector2(1280, 720), Vector2(1024, 768)]
# The weapon panel at the bottom left (the screenshot of the report, at 16:9
# and 4:3 alike): units from the screen's left, and from its top.
const WEAPON_PANEL := Rect2(0.0, 440.0, 230.0, 160.0)


func _fail(msg: String) -> void:
	push_error("channel_bar_test: " + msg)
	quit(1)


func _initialize() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var bar := AbilityBar.new(art)
	root.add_child(bar)
	var hud := HubHud.new(art)
	root.add_child(hud)
	for c: Control in [bar, hud]:
		c.set_anchors_preset(Control.PRESET_TOP_LEFT)
	var slots: Array = []
	for i in 7:
		slots.append({"key": str(i + 1), "id": "doc_heal_dart", "name": "Heal Dart", "cooldown": 0.0, "total": 1.0,
				"aim": {"label": "You", "tone": "self"}})
	bar.slots = slots
	bar.companion = {"name": "Biter", "health": 120.0, "max_health": 300.0, "mode": "Following"}
	bar.channel = {"name": "Harvesting (J to stop)", "progress": 0.26, "left": 2.9}
	hud.scanner_covers = []
	var checked := 0
	for s: Vector2 in SIZES:
		var where := "%dx%d" % [int(s.x), int(s.y)]
		bar.size = s
		hud.size = s
		bar.scanning = false
		bar.cover_top = 0.0
		bar.prompt_up = false
		hud.scanner = {}
		await _redraw(bar, hud)
		var u: float = bar.u
		var top := s.y - 5.0 * u - AbilityBar.SLOT * u  # the slots' top
		var slot_band := Rect2(0.0, top - AbilityBar.AIM_LABEL_RISE * u, s.x, s.y - top + AbilityBar.AIM_LABEL_RISE * u)  # (with their labels)
		var weapon := Rect2(WEAPON_PANEL.position.x * u, s.y - (600.0 - WEAPON_PANEL.position.y) * u, WEAPON_PANEL.size.x * u, WEAPON_PANEL.size.y * u)

		# 1. Low, centred, the same size, over the "You" label.
		var r: Rect2 = bar.channel_rect
		if not r.has_area():
			return _fail("no channel rect at %s" % where)
		if absf(r.get_center().x - s.x * 0.5) > 0.5:
			return _fail("not centred at %s: %s" % [where, r])
		if absf(r.size.x - (AbilityBar.CHANNEL_W + 8.0) * u) > 0.5:
			return _fail("a different size at %s: %s" % [where, r])
		if r.position.y < s.y * 0.7:
			return _fail("not in the lower part at %s: %s" % [where, r])
		if r.end.y > slot_band.position.y - 0.5:
			return _fail("not above the slots' labels at %s: %s, %s" % [where, r, slot_band])
		if slot_band.position.y - r.end.y > 12.0 * u:
			return _fail("too far over the slots at %s: %s" % [where, r])
		# 2. Clear of its neighbours.
		if r.intersects(slot_band):
			return _fail("meets the slots at %s" % where)
		if bar.pet_rect.has_area() and r.intersects(bar.pet_rect):
			return _fail("meets the companion at %s: %s, %s" % [where, r, bar.pet_rect])
		if r.intersects(weapon):
			return _fail("meets the weapon panel at %s: %s, %s" % [where, r, weapon])

		# 3. The "Press E" bar up: over it.
		bar.prompt_up = true
		await _redraw(bar, hud)
		r = bar.channel_rect
		if r.end.y > s.y - 92.0 * u - 0.5:
			return _fail("meets the Press E bar at %s: %s" % [where, r])
		if r.intersects(weapon) or r.position.y < 0.0:
			return _fail("Press E: off its place at %s: %s" % [where, r])
		bar.prompt_up = false

		# 4. The scanner open.
		hud.scanner = {"mode": "Mineral", "mode_label": "Mineral", "resource_name": "Duralumin", "concentration": 0.4,
				"peak_distance": 120.0, "cooldown": 0.0,
				"spawns": [{"id": "a", "name": "Duralumin", "label": "Duralumin"}, {"id": "b", "name": "Steel", "label": "Steel"}]}
		bar.scanning = true
		for prompt in [false, true]:
			bar.prompt_up = prompt
			# (The panels sit clear of the companion's frame, which is drawn small
			# at the bottom: two frames, so each knows the other's place.)
			for _i in 2:
				await _redraw(bar, hud)
				hud.scanner_covers = [bar.pet_rect]
				bar.cover_top = hud.scanner_top
			await _redraw(bar, hud)
			r = bar.channel_rect
			var tag := "%s, scanner%s" % [where, ", Press E" if prompt else ""]
			if hud.scanner_top <= 0.0:
				return _fail("the scanner's panels weren't drawn at %s" % tag)
			var cover := hud.scanner_top - (32.0 * u if prompt else 0.0)
			if not r.has_area() or r.end.y > cover - 0.5:
				return _fail("not above the scanner's panels at %s: %s, top %f" % [tag, r, cover])
			if r.position.y < 0.0:
				return _fail("off the top at %s: %s" % [tag, r])
			if bar.pet_rect.has_area() and r.intersects(bar.pet_rect):
				return _fail("meets the companion at %s" % tag)
			if r.intersects(weapon):
				return _fail("meets the weapon panel at %s: %s, %s" % [tag, r, weapon])
			if absf(r.size.x - (AbilityBar.CHANNEL_W + 8.0) * u) > 0.5 or absf(r.get_center().x - s.x * 0.5) > 0.5:
				return _fail("size or centre changed at %s: %s" % [tag, r])
		bar.prompt_up = false
		hud.scanner_covers = []
		hud.scanner = {}
		bar.scanning = false
		bar.cover_top = 0.0
		checked += 1
	# 5. The labels (SpecialistUI.channel_label), from the shipped abilities.
	var abilities := _shipped_abilities()
	var expect := {"rg_track": "Scouting (J to stop)", "bh_seeker_probe": "Launching seeker (J to stop)",
			"bh_hvt_world": "Spotting (J to stop)", "bio_sample": "Sampling (J to stop)",
			"harvest_body": "Harvesting (J to stop)", "salvage_body": "Salvaging (J to stop)",
			"salvage_site": "Salvaging the wreck (J to stop)"}
	for id: String in expect:
		var got: String = SpecialistUI.channel_label(id, abilities, "J")
		if got != expect[id]:
			return _fail("label for %s: %s, not %s" % [id, got, expect[id]])
	# (No ChannelName: its Name; no key bound: the name alone.)
	if SpecialistUI.channel_label("x", {"x": {"name": "Odd Job"}}, "J") != "Odd Job (J to stop)":
		return _fail("no ChannelName: not its Name")
	if SpecialistUI.channel_label("rg_track", abilities, "") != "Scouting":
		return _fail("no key bound: not the name alone")
	# Drawn, Track's sits where the harvest's did, the same size.
	var s: Vector2 = SIZES[0]
	bar.size = s
	hud.size = s
	bar.channel = {"name": "Harvesting (J to stop)", "progress": 0.26, "left": 2.9}
	await _redraw(bar, hud)
	var harvest_rect: Rect2 = bar.channel_rect
	bar.channel = {"name": SpecialistUI.channel_label("rg_track", abilities, "J"), "progress": 0.5, "left": 1.5}
	await _redraw(bar, hud)
	if not bar.channel_rect.has_area() or not bar.channel_rect.is_equal_approx(harvest_rect):
		return _fail("Scouting's bar isn't where the harvest's is: %s, %s" % [bar.channel_rect, harvest_rect])
	print("channel_bar_test: all passed (%d sizes)" % checked)
	quit(0)


# The abilities as the client has them (Id, Name, ChannelName): read from
# game/professions/specialists.ini, as the extension's book is.
func _shipped_abilities() -> Dictionary:
	var out := {}
	var text := FileAccess.get_file_as_string("res://professions/specialists.ini")
	var current := {}
	for raw: String in text.split("\n"):
		var line := raw.strip_edges()
		if line.begins_with("["):
			current = {}
			continue
		var eq := line.find("=")
		if eq < 0 or line.begins_with(";"):
			continue
		var key := line.substr(0, eq).strip_edges()
		var value := line.substr(eq + 1).strip_edges()
		if key == "Id":
			current["id"] = value
			out[value] = current
		elif key == "Name":
			current["name"] = value
		elif key == "ChannelName":
			current["channel_name"] = value
	return out


func _redraw(bar: Control, hud: Control) -> void:
	bar.queue_redraw()
	hud.queue_redraw()
	await process_frame
	await process_frame
