# Battlefront II's HUD, drawn from its own layout, textures, models and fonts
# (bf2tool export-hud). It interprets one layout (by default "1playerhud")
# the way Battlefront does: a tree of elements (Group, Bitmap, BarBitmap,
# Text, Model3D, segmented arcs, the message list, the minimap), each
# placed, scaled, colored and shown by its properties, and fed by events: the
# game sets `bindings` (e.g. "player1.healthFraction" = 0.8) and elements
# whose EventEnable is unset stay hidden. Only the elements and events the
# game supplies show, so unsupported parts of Battlefront's HUD (vehicles,
# heroes, flags) simply don't appear.
#
# Units, worked out from the layouts (ASSUMPTIONS where noted):
#  - A top-level element's Position is a fraction of the screen (x of its
#    width, y of its height, y down), so anchored elements keep to their edge
#    on any aspect ratio.
#  - Below that, positions and sizes are fractions of a 4:3 screen of the same
#    height (x of 4/3 of the height, y of the height), as Battlefront's
#    layouts were made for 4:3: the reticle's clip ring (0.088 x 0.111) is
#    round there.
#  - HUD models are in units of a fifth of the screen height (MESH_UNIT):
#    frames fit the bars they surround at that scale.
#  - A higher ZOrder is drawn further back.
#  - Fonts' pixel sizes are for a 600-pixel-high screen (ASSUMPTION).
#
#   var hud := Bf2Hud.new()
#   hud.load_layout("res://imported_assets/hud")   # false if not exported
#   hud.bindings["player1.health"] = true ...      # each frame, then refresh()
#
# The layout is gone through an element of its top level (a "unit") at a
# time, and what each unit draws is kept: it's gone through again only when
# one of its own events, or what else it's drawn from, has changed (_mark),
# or when something in it moves by itself (_until: a pulse, an arc fading, a
# message going). refresh() redraws only when a unit has (admin report 258:
# the walk was 3-4.5 ms of every frame, for a HUD that mostly stood still).
extends Control

const Bf2Art = preload("res://ui/bf2_art.gd")
const CaptureDisplay = preload("res://ui/capture_display.gd")
const FloorPlan = preload("res://ui/floor_plan.gd")
const PerfSwitches = preload("res://rendering/perf_switches.gd")  # admin report 258's A/B

const MESH_UNIT := 0.2
const WEAPON_PROFILE_WIDTH := 2.6  # HUD units a held weapon's profile spans in its panel (ASSUMPTION, by eye)
const WEAPON_PROFILE_HEIGHT := 1.0  # HUD units it may stand: a grenade (or a stubby pistol) fits its panel (ASSUMPTION, by eye)
const WEAPON_PROFILE_LINE := 0.8   # of the tactical panel's width from its left: where both profiles center
const WEAPON_AMMO_SHARE := 0.5     # ... and where the ammo count's room ends
const WEAPON_PANEL_SHARE := 0.42   # of its panel's backdrop's width a held weapon's profile spans (ASSUMPTION, by eye)
const ASPECT := 4.0 / 3.0
const PULSE_LOW := 0.3  # a ColorPulseRate element's alpha at the bottom of its pulse (ASSUMPTION)
# The gap between the shield, health and stamina bars, as a share of the
# health bar's height (Battlefront's left 14 px at 720p under health; the
# shield's sat 8 px over it). One gap for both.
const STAT_BAR_GAP := 0.36
# Battlefront's placements we move (see `nudges`):
#  - the ammo counts a little right, clear of the panels' rounded ends;
#  - the stamina bar up under the health bar (STAT_BAR_GAP below it);
#  - the primary weapon's panel up toward the tactical's (Battlefront's left
#    a 15 px gap at 720p; now 5).
const PRIMARY_RAISE := -10.0 / 720.0
const DEFAULT_NUDGES := {
	"player1weapon1ammo": Vector2(0.025, PRIMARY_RAISE),
	"player1weapon1ammoInfinite": Vector2(0.025, PRIMARY_RAISE),
	"player1weapon2ammo": Vector2(0.025, 0.0),
	"player1weapon2ammoInfinite": Vector2(0.025, 0.0),
	"player1weapon1backdrop": Vector2(0.0, PRIMARY_RAISE),
	"player1weapon1group": Vector2(0.0, PRIMARY_RAISE),
	"player1energybar": Vector2(0.0, -10.0 / 720.0),
}
const FONT_REFERENCE := 600.0
const PIXEL_REFERENCE := 480.0   # "Pixels" positions (ASSUMPTION: a 640x480 screen)
const MAP_RADIUS := 0.125        # the small map's radius, in screen heights before its Scale (ASSUMPTION)
const MAP_RANGE := 90.0          # meters from the player to the small map's edge

const POST_ICON := "hud_flag_icon"   # com_bldg_controlzone's MapTexture

# Element keywords drawn (others, and properties, are skipped).
const MESSAGE_LIST := "d53e50d7"
const SEGMENT_BAR := "4b4bf31a"
const BAR_BITMAP := "BarBitmap"
# Properties without recovered names.
const SEGMENT_COUNT := "40fbdebd"  # NumSegments
const FADE_HOLD := "8e3e2923"     # FadeHoldTime
const TEXTURE_RECT := "1ffad2e0"   # u0, v0, u1, v1 of a bitmap's texture
# The health and stamina bars' own dark backs (uneven in size): not drawn;
# one shaded panel goes behind the shield, health and stamina bars instead.
const STAT_BAR_BACKS := ["player1health_empty", "player1energy_empty"]
const STAT_PANEL_COLOR := Color(0.02, 0.03, 0.05, 0.62)
const STAT_TRACK_COLOR := Color(0.0, 0.0, 0.0, 0.45)
# The target readout's health bar: its dark back and its fill. In the
# Galaxies skin, the back is where Galaxies' target box goes (a small status
# plate, its health a HAM bar) and the fill isn't drawn.
const TARGET_BAR_BACK := "player1targethealth_blankfill"
const TARGET_BAR_FILL := "player1targethealth_fill"
const TARGET_HEALTH := "player1.weapon1.target.healthFraction"
const TARGET_NAME_ROOM := 1.35  # the plate's room over the back for the name, in the back's heights
const MAX_LINES := "0269babe"
const COLOR_TABLE := "0d34920d"     # hudtransforms: an event's value -> a color event
const TABLE_ENTRY := "ed01cbb7"     # value, r, g, b
const TABLE_INPUT := "cce718ed"
const TABLE_OUTPUT := "6903ed32"

var bindings := {}        # event -> bool, float, String, Color, Array
var shield_fraction := -1.0  # 0..1 when wearing a Deflector Shield (PSG), < 0 when none
var force_fraction := -1.0  # 0..1 the Force pool (docs/JEDI.md, J4), < 0 when the Force isn't open
var tactical_recharge := -1.0  # the open world: how far the tactical slot's next charge has come (0..1), a jetpack's tank; < 0 none
var tactical_seconds := 0      # ... and the seconds left
var minimap := {}         # {texture, left_x, top_z, right_x, bottom_z} (game space), or empty
var map_range := MAP_RANGE  # meters to the small map's edge (a hub's open world shows further)
var map_markers: Array = []  # [{position: Vector2 (game x, z), color, kind: "post" | "soldier" | "droid", label, icon}]
var map_cities: Array = []  # [{position: Vector3, radius, registered}]: players' cities, their limits ringed (after H9)
var map_structures: Array = []  # [PackedVector2Array]: buildings' outlines (game x, z) near the player, drawn on the radar
var map_plan := {}        # inside a building: FloorPlan.view (its floor's picture in place of the ground's, and the way out)
var map_player := {}      # {position: Vector2, yaw}
# The ship locked as the target (a space battle), drawn by the layout's Target
# element: {on_screen: true, rect: Rect2 (pixels round it)} or {on_screen:
# false, at: Vector2 (pixels, by the screen's edge), angle (radians: its way
# from the middle, 0 up)}; {} for none.
var locked_target := {}
var messages: Array = []  # [{text, color, age}], newest last
# Battlefront's capture display while you stand in a command post's region
# (ui/capture_display.gd's state: {split, top, bottom}); {} for none.
var capture := {}
var perks: Array = []     # triggered perks to show (docs/PERKS.md): [{name, time (s left; < 0 held), flash (1..0)}]
# Our adjustments to Battlefront's placements: element name -> offset, in
# the 4:3 frame's units (x of 4/3 of the screen height, y of its height).
var nudges := DEFAULT_NUDGES.duplicate()

var art: RefCounted       # Bf2Art: textures, fonts, strings
var _dir := ""
var _layout: Array = []
var _tables: Array = []   # color tables from hudtransforms
var _meshes := {}
var _health_rect := Rect2()  # where the health bar is drawn (all of it), this frame; the shield's goes above
var _energy_rect := Rect2()  # ... and the stamina (energy) bar
var _stack_top := INF  # the top of the weapon names and panels over them, this frame (bug report 256)
var _health_fraction := 0.0
var _energy_fraction := 0.0
# The Galaxies UI skin (SwgSkin) in the open world while it's chosen, else
# null (battle_ui sets it; queued battles keep Battlefront's HUD): the bars
# in Galaxies' status box.
var skin: RefCounted = null
var _panels := {}  # weapon panel ("player1weapon1") -> its backdrop's screen rect, where its held weapon goes
var _discs := {}  # weapon panel -> its infinite-ammo disc's element (what its count centers on)
var _draws: Array = []    # the unit being gone through's: [[its place in the order, call]]
# A top-level element of the layout, and what it last came to.
class Unit:
	var node: Dictionary
	var order := 0        # its first draw's, among draws of one z
	var has_map := false  # drawn from the radar's fields, not from events alone
	var has_target := false
	var has_messages := false
	var held := false     # its draws are still right
	var until := INF      # s: gone through again from then, whatever's changed
	var walks := 0
	var draws: Array = []
	var health := Rect2()
	var energy := Rect2()
	var health_fraction := 0.0
	var energy_fraction := 0.0
	var top := INF


const UNIT_ORDER := 1000  # draws a unit may have
const Z_ORDER := 1e7      # a z's step in a draw's place: over every unit's order
const SHOWN_GAP := 0.25   # s off the screen after which an arc comes back as it stands, not fading there
var _units: Array[Unit] = []
var _by_event := {}       # event -> [the units drawn from it]
var _walking: Unit = null
var _until := INF         # the unit being gone through's `until`
var _sorted: Array = []   # every unit's draws, in order
var _shown_at := -INF     # s: when it was last on the screen
var _panels_moved := false
# What the units were last marked by (_mark).
var _seen_bindings := {}
var _seen_look: Array = []
var _seen_over: Array = []
var _seen_map: Array = []
var _seen_markers: Array = []
var _seen_target := {}
var _seen_message: Variant = null
var _seen_messages := 0


func load_layout(dir: String, layout := "1playerhud") -> bool:
	_dir = dir
	art = Bf2Art.load_from(dir)
	if art == null:
		return false
	var data: Dictionary = art.get_meta("data")
	if not data["layouts"].has(layout):
		return false
	_layout = data["layouts"][layout].duplicate()
	_discs.clear()
	for node: Dictionary in data["layouts"].get("hudtransforms", []):
		_collect_tables(node)
	_center_team_counts()
	_make_units()
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	return true


# The team counts over the team icons at the top: Battlefront set each
# count's group off its icon's (the friendly side's to the right, the
# enemy's to the left), so neither sat over its icon, and the enemy's a
# little higher. Each moved across to its icon's center and to the friendly
# count's height (a nudge, unless one is already set for it).
func _center_team_counts() -> void:
	for count in ["reinforcements", "points"]:
		var level := _find(_layout, "player1teams_team1%sgroup" % count)
		if level.is_empty():
			continue
		var level_y := float(_prop(level, "Position").get("values", [0.0, 0.0])[1])
		for team in ["team1", "team2"]:
			var icon := _find(_layout, "player1teams_%sicongroup" % team)
			var name := "player1teams_%s%sgroup" % [team, count]
			var group := _find(_layout, name)
			if icon.is_empty() or group.is_empty() or nudges.has(name):
				continue
			var at: Array = _prop(group, "Position").get("values", [0.0, 0.0])
			var icon_x := float(_prop(icon, "Position").get("values", [0.0])[0])
			nudges[name] = Vector2(icon_x - float(at[0]), level_y - float(at[1]))


# Events derived from others by the layouts' color tables (e.g. the health
# bar's color from the health fraction). Call after setting bindings.
func apply_tables() -> void:
	for table: Dictionary in _tables:
		if not bindings.has(table["input"]):
			continue
		var value := float(bindings[table["input"]])
		var entries: Array = table["entries"]
		var color: Color = entries[0][1]
		for i in entries.size():
			if value >= entries[i][0]:
				color = entries[i][1]
				if i + 1 < entries.size() and value < entries[i + 1][0]:
					var t: float = (value - entries[i][0]) / maxf(0.0001, entries[i + 1][0] - entries[i][0])
					color = color.lerp(entries[i + 1][1], t)
		bindings[table["output"]] = color


func _process(delta: float) -> void:
	for message: Dictionary in messages:
		message["age"] = float(message["age"]) + delta


func _make_units() -> void:
	_units.clear()
	_by_event.clear()
	_seen_look = []
	for node: Dictionary in _layout:
		var unit := Unit.new()
		unit.node = node
		unit.order = _units.size() * UNIT_ORDER
		_units.append(unit)
		_note_events(node, unit)


# Files `unit` under every event `node` and what's under it are drawn from.
func _note_events(node: Dictionary, unit: Unit) -> void:
	match str(node.get("keyword", "")):
		"Map": unit.has_map = true
		"Target": unit.has_target = true
		MESSAGE_LIST: unit.has_messages = true
	for child: Dictionary in node.get("children", []):
		if child.has("children"):
			_note_events(child, unit)
		elif str(child.get("keyword", "")).begins_with("Event"):
			var event := str(child.get("text", ""))
			for name: String in [event, event + ".suffix", event + ".suffixColor"]:
				if not _by_event.has(name):
					_by_event[name] = []
				if not unit in _by_event[name]:
					(_by_event[name] as Array).append(unit)


# Each frame, once its fields are set: drawn again if anything it shows has
# changed, else left as it stands.
func refresh() -> void:
	if _mark():
		queue_redraw()
	elif is_visible_in_tree():
		_shown_at = Time.get_ticks_msec() / 1000.0


# Marks the units to go through again for what's changed since the last call
# (held = false); whether anything's to be drawn again.
func _mark() -> bool:
	if not PerfSwitches.hud_hold:
		for unit: Unit in _units:
			unit.held = false
		_seen_look = []  # (on again: all of them gone through once)
		return true
	var changed := false
	# (The skin's colour scheme changes in place: options, UI colour.)
	var look := [size, Bf2Art.ui_factor, skin, str(skin.scheme) if skin != null else ""]
	if _seen_look.is_empty() or _seen_look[0] != look[0] or _seen_look[1] != look[1] \
			or not is_same(_seen_look[2], look[2]) or _seen_look[3] != look[3] or _seen_look[4] != nudges:
		look.append(nudges.duplicate())
		_seen_look = look
		for unit: Unit in _units:
			unit.held = false
		changed = true
	if bindings != _seen_bindings:
		for event: String in bindings:
			if not _seen_bindings.has(event) or not is_same(bindings[event], _seen_bindings[event]):
				for unit: Unit in _by_event.get(event, []):
					unit.held = false
		for event: String in _seen_bindings:
			if not bindings.has(event):
				for unit: Unit in _by_event.get(event, []):
					unit.held = false
		_seen_bindings = bindings.duplicate()
		changed = true
	# What's drawn over the units: the shield's and Force's bars, the
	# tactical ring, the perks and the capture display.
	var over := [shield_fraction, force_fraction, tactical_recharge, tactical_seconds, perks, capture]
	if over != _seen_over:
		_seen_over = over.duplicate(true)
		changed = true
	# The radar's: its structures and floor plan by which list they are (a
	# town's are hundreds), the rest, made anew each frame, by what's in them.
	var map := [map_player, map_range, minimap, map_structures, map_cities, map_plan]
	var map_same: bool = _seen_map.size() == map.size() and map_player == _seen_map[0] and map_range == _seen_map[1] \
			and is_same(minimap, _seen_map[2]) \
			and (is_same(map_structures, _seen_map[3]) or (map_structures.is_empty() and _seen_map[3].is_empty())) \
			and (is_same(map_plan, _seen_map[5]) or (map_plan.is_empty() and _seen_map[5].is_empty())) \
			and map_cities == _seen_map[4] and map_markers == _seen_markers
	if not map_same:
		_seen_map = map
		_seen_markers = map_markers.duplicate()
	var target_same := locked_target == _seen_target
	if not target_same:
		_seen_target = locked_target.duplicate()
	var message: Variant = messages[-1] if not messages.is_empty() else null
	var messages_same := messages.size() == _seen_messages and is_same(message, _seen_message)
	_seen_messages = messages.size()
	_seen_message = message
	var now := Time.get_ticks_msec() / 1000.0
	for unit: Unit in _units:
		if unit.held and (now >= unit.until or (unit.has_map and not map_same)
				or (unit.has_target and not target_same) or (unit.has_messages and not messages_same)):
			unit.held = false
		changed = changed or not unit.held
	return changed


func _draw() -> void:
	_mark()  # (drawn for another reason than refresh's: resized, shown)
	var screen := size
	_health_rect = Rect2()
	_energy_rect = Rect2()
	_stack_top = INF
	_panels_moved = false
	var health := Rect2()
	var energy := Rect2()
	var top := INF
	_sorted = []
	for unit: Unit in _units:
		if not unit.held:
			_walk(unit, screen)
		_sorted.append_array(unit.draws)
		if unit.health.size.x > 0.0:
			health = unit.health
			_health_fraction = unit.health_fraction
		if unit.energy.size.x > 0.0:
			energy = unit.energy
			_energy_fraction = unit.energy_fraction
		top = minf(top, unit.top)
	if _panels_moved:
		# (A weapon's profile goes by its panel's place, which may come after
		# it in the layout: every unit again next time, by the new places.)
		for unit: Unit in _units:
			unit.held = false
	_health_rect = health
	_energy_rect = energy
	_stack_top = top
	_draws = []
	_order = _units.size() * UNIT_ORDER
	_add_stat_panel()
	_sorted.append_array(_draws)
	_sorted.sort()  # (by their places, no two the same)
	for entry: Array in _sorted:
		(entry[1] as Callable).call()
	draw_set_transform_matrix(Transform2D())
	if shield_fraction >= 0.0:
		_draw_shield_bar(screen)
	if force_fraction >= 0.0:
		_draw_force_bar()
	if tactical_recharge >= 0.0:
		_draw_tactical_ring(screen)
	if not perks.is_empty():
		_draw_perks(screen)
	CaptureDisplay.paint(self, art, screen, capture)
	_shown_at = Time.get_ticks_msec() / 1000.0


# Goes through `unit`, keeping what it draws and the places it gives.
func _walk(unit: Unit, screen: Vector2) -> void:
	_walking = unit
	unit.walks += 1
	_draws = []
	_order = unit.order
	_until = INF
	_health_rect = Rect2()
	_energy_rect = Rect2()
	_stack_top = INF
	_element(unit.node, Transform2D(), Color.WHITE, 128.0, true, screen)
	unit.draws = _draws
	unit.until = _until
	unit.health = _health_rect
	unit.energy = _energy_rect
	unit.health_fraction = _health_fraction
	unit.energy_fraction = _energy_fraction
	unit.top = _stack_top
	unit.held = true


# The bottom-left stack of the player's own status, as last drawn (pixels): the health bar's x and
# width, from the top of what stands over it (the shield bar, the weapon panels, the weapon names)
# down to the health bar's bottom. Empty when no health bar is drawn. What the companions' frames
# (AbilityBar) stand over (bug report 256).
func stat_stack() -> Rect2:
	var health := _health_rect
	if health.size.x <= 0.0:
		return Rect2()
	var top := minf(_stack_top, _shield_rect().position.y if shield_fraction >= 0.0 else health.position.y)
	top = minf(top, health.position.y)
	return Rect2(health.position.x, top, health.size.x, health.end.y - top)


# The Deflector Shield's charge: a thin bar just above the health bar, as
# wide (Battlefront has none; this keeps clear of the weapon panels above).
func _draw_shield_bar(_screen: Vector2) -> void:
	var health := _health_rect
	if health.size.x <= 0.0:
		return
	var bar := _shield_rect()
	if skin != null:
		skin.draw_ham_bar(self, bar, "shield", shield_fraction)
		return
	draw_rect(bar, STAT_TRACK_COLOR)
	var frac := clampf(shield_fraction, 0.0, 1.0)
	if frac > 0.0:
		draw_rect(Rect2(bar.position, Vector2(bar.size.x * frac, bar.size.y)), Color(0.28, 0.85, 1.0, 0.96))


# The Force pool: a thin bar just under the stamina bar, as wide (Battlefront's
# heroes spent their stamina bar; ours keep stamina for swings and blocks).
func _draw_force_bar() -> void:
	if _energy_rect.size.x <= 0.0:
		return
	var bar := _force_rect()
	if skin != null:
		skin.draw_ham_bar(self, bar, "force", force_fraction)
		return
	draw_rect(bar, STAT_TRACK_COLOR)
	var frac := clampf(force_fraction, 0.0, 1.0)
	if frac > 0.0:
		draw_rect(Rect2(bar.position, Vector2(bar.size.x * frac, bar.size.y)), Color(0.62, 0.5, 1.0, 0.96))


func _force_rect() -> Rect2:
	var energy := _energy_rect
	var tall := maxf(3.0, energy.size.y * 0.55)
	var gap := maxf(2.0, roundf(energy.size.y * STAT_BAR_GAP))
	return Rect2(Vector2(energy.position.x, energy.end.y + gap), Vector2(energy.size.x, tall))


func _shield_rect() -> Rect2:
	var health := _health_rect
	var tall := maxf(3.0, health.size.y * 0.55)
	var gap := maxf(2.0, roundf(health.size.y * STAT_BAR_GAP))
	return Rect2(Vector2(health.position.x, health.position.y - tall - gap), Vector2(health.size.x, tall))


# One shaded panel behind the shield, health and stamina bars (drawn behind
# everything), with a dim track under each bar's empty part.
func _add_stat_panel() -> void:
	var bars: Array[Rect2] = []
	if _health_rect.size.x > 0.0:
		bars.append(_health_rect)
		if shield_fraction >= 0.0:
			bars.append(_shield_rect())
	if _energy_rect.size.x > 0.0:
		bars.append(_energy_rect)
		if force_fraction >= 0.0:
			bars.append(_force_rect())
	if bars.is_empty():
		return
	var panel: Rect2 = bars[0]
	for r: Rect2 in bars:
		panel = panel.merge(r)
	var pad := maxf(3.0, size.y * 0.006 * ui_factor())
	panel = panel.grow(pad)
	var tracks := [_health_rect, _energy_rect].filter(func(r: Rect2) -> bool: return r.size.x > 0.0)
	if skin != null:
		# Galaxies' plate around them (room at the left for its notch), its
		# bars in Battlefront's places.
		var plate := Rect2(panel.position - Vector2(pad * 2.0, pad), panel.size + Vector2(pad * 3.0, pad * 2.0))
		var health := [_health_rect, _health_fraction]
		var energy := [_energy_rect, _energy_fraction]
		_add(10000.0, func() -> void:
			draw_set_transform_matrix(Transform2D())
			skin.draw_ham_plate(self, plate)
			if (health[0] as Rect2).size.x > 0.0:
				skin.draw_ham_bar(self, health[0], "health", health[1])
			if (energy[0] as Rect2).size.x > 0.0:
				skin.draw_ham_bar(self, energy[0], "stamina", energy[1]))
		return
	_add(10000.0, func() -> void:
		draw_set_transform_matrix(Transform2D())
		draw_rect(panel, STAT_PANEL_COLOR)
		draw_rect(panel, Color(0.0, 0.0, 0.0, 0.5), false, 1.0)
		for r: Rect2 in tracks:
			draw_rect(r, STAT_TRACK_COLOR))


# The tactical slot's next charge coming back (a jetpack's tank): a ring
# filling clockwise at the right of its panel (the second weapon's), the
# seconds left in it.
func _draw_tactical_ring(screen: Vector2) -> void:
	var panel: Rect2 = _panels.get("player1weapon2", Rect2())
	if panel.size.x <= 0.0:
		return
	var radius := panel.size.y * 0.32
	var center := Vector2(panel.end.x + radius + panel.size.y * 0.15, panel.get_center().y)
	draw_circle(center, radius + 2.0, Color(0.02, 0.03, 0.05, 0.75))
	draw_arc(center, radius, 0.0, TAU, 40, Color(0.35, 0.45, 0.6, 0.55), maxf(2.0, radius * 0.22), true)
	var frac := clampf(tactical_recharge, 0.0, 1.0)
	if frac > 0.0:
		draw_arc(center, radius, -PI * 0.5, -PI * 0.5 + TAU * frac, maxi(4, roundi(40 * frac)),
				Color(1.0, 0.82, 0.35, 0.95), maxf(2.0, radius * 0.22), true)
	if art != null and art.has_font("gamefont_tiny") and tactical_seconds > 0:
		var scale := screen.y / FONT_REFERENCE * ui_factor()
		var h: float = art.line_height("gamefont_tiny", scale)
		art.draw_text(self, "gamefont_tiny", str(tactical_seconds), center - Vector2(0, h * 0.5), scale, "Center",
				Color(0.9, 0.93, 1.0, 0.95), true)


# Active and just-fired perks: a short list stacked up from above the health
# bar (and the shield's), a fired one bright, then settling.
func _draw_perks(screen: Vector2) -> void:
	var health := _health_rect
	var font := "gamefont_small"
	if health.size.x <= 0.0 or art == null or not art.has_font(font):
		return
	var scale := screen.y / FONT_REFERENCE * ui_factor()
	var step: float = art.line_height(font, scale)
	var bottom := health.position.y - health.size.y * (2.6 if shield_fraction >= 0.0 else 1.0)
	for i in perks.size():
		var p: Dictionary = perks[perks.size() - 1 - i]
		var text := str(p["name"])
		if float(p["time"]) > 0.0:
			text += "  %.1f" % float(p["time"])
		var flash := clampf(float(p["flash"]), 0.0, 1.0)
		var color := Color(0.75, 0.9, 1.0, 0.9).lerp(Color(1.0, 0.92, 0.45, 1.0), flash)
		art.draw_text(self, font, text, Vector2(health.position.x, bottom - (i + 1) * step), scale, "Left", color, true)


# --- the tree ---------------------------------------------------------------

# The kinds of element drawn (a set: looked up for every element every frame).
const DRAWN_KINDS := {"Group": true, "Bitmap": true, BAR_BITMAP: true, "Text": true, "Model3D": true,
		SEGMENT_BAR: true, MESSAGE_LIST: true, "Map": true}


func _element(node: Dictionary, parent: Transform2D, tint: Color, parent_z: float, top: bool, screen: Vector2) -> void:
	var kind: String = node["keyword"]
	if kind == "Target":
		# (Shown by locked_target: its enable events are the spawn's and death's.)
		_target(node, parent_z, screen)
		return
	if not DRAWN_KINDS.has(kind):
		return
	if not _enabled(node):
		return
	var xf := parent * _local(node, top, screen)
	var color := tint * _color(node)
	var z_value: Variant = _spec(node)[SPEC_Z]
	var z := float(z_value) if z_value != null else parent_z
	match kind:
		"Group":
			for child: Dictionary in node.get("children", []):
				_element(child, xf, color, z, false, screen)
		"Bitmap", BAR_BITMAP:
			_bitmap(node, xf, color, z, kind == BAR_BITMAP, screen)
		"Text":
			_text(node, xf, color, z, screen)
		"Model3D":
			_model(node, xf, color, z, screen)
		SEGMENT_BAR:
			_segment_bar(node, xf, color, z, screen)
		MESSAGE_LIST:
			_message_list(node, xf, color, z, screen)
		"Map":
			_map(node, xf, color, z, screen)


func _enabled(node: Dictionary) -> bool:
	var spec := _spec(node)
	var enable: Variant = spec[SPEC_ENABLE]
	if enable != null and not _truthy(enable):
		return false
	var disable: Variant = spec[SPEC_DISABLE]
	return disable == null or not _truthy(disable)


func _truthy(event: String) -> bool:
	if event == "initialize":
		return true
	var value: Variant = bindings.get(event, false)
	if value is bool:
		return value
	if value is float or value is int:
		return true  # a number is shown once the game supplies it
	return value != null and str(value) != ""


func _local(node: Dictionary, top: bool, screen: Vector2) -> Transform2D:
	var spec := _spec(node)
	var position := Vector2.ZERO
	match int(spec[SPEC_POSITION_MODE]):
		POSITION_PIXELS:
			position = spec[SPEC_POSITION] * screen.y / PIXEL_REFERENCE
		POSITION_FRACTION:
			var at: Vector2 = spec[SPEC_POSITION]
			position = Vector2(at.x * screen.x, at.y * screen.y) if top else Vector2(at.x * ASPECT * screen.y, at.y * screen.y)
	var name: String = spec[SPEC_NAME]
	if nudges.has(name):
		var nudge: Vector2 = nudges[name]
		position += Vector2(nudge.x * ASPECT * screen.y, nudge.y * screen.y)
	var event: Variant = spec[SPEC_EVENT_POSITION]
	var pinned := false
	if event != null and bindings.get(event) is Vector2:
		var p: Vector2 = bindings[event]
		position = Vector2(p.x * screen.x, p.y * screen.y)
		pinned = true
	var scale: Vector2 = spec[SPEC_SCALE]
	if top:
		# The UI Scale: a top-level element (and all under it) scaled about
		# the screen's edge or corner it's near, so it keeps to it (one in the
		# middle third, or placed by an event, scaled where it stands).
		var f := ui_factor()
		if not is_equal_approx(f, 1.0):
			var pivot := position
			if not pinned and screen.x > 0.0 and screen.y > 0.0:
				pivot = Vector2(_edge(position.x, screen.x), _edge(position.y, screen.y))
			position = pivot + (position - pivot) * f
			scale *= f
	var event_scale: Variant = spec[SPEC_EVENT_SCALE]
	if event_scale != null and bindings.get(event_scale) is float:
		scale *= float(bindings[event_scale])
	var rotation: float = spec[SPEC_ROTATION]
	var event_rotation: Variant = spec[SPEC_EVENT_ROTATION]
	if event_rotation != null and bindings.get(event_rotation) is float:
		rotation += float(bindings[event_rotation])  # (radians, ours)
	return Transform2D(rotation, scale, 0.0, position)


# Where a top-level element at `at` (of `span`) is scaled about: the near
# edge, or itself in the middle third.
static func _edge(at: float, span: float) -> float:
	var frac := at / span
	return 0.0 if frac < 1.0 / 3.0 else (span if frac > 2.0 / 3.0 else at)


# The UI Scale as it applies to this HUD (Bf2Art.ui_factor_at its height).
func ui_factor() -> float:
	return Bf2Art.ui_factor_at(size.y)


func _color(node: Dictionary) -> Color:
	var spec := _spec(node)
	var color: Color = spec[SPEC_COLOR]
	var event: Variant = spec[SPEC_EVENT_COLOR]
	if event != null and bindings.get(event) is Color:
		color = bindings[event]
	var alpha: Variant = spec[SPEC_ALPHA]
	if alpha != null:
		color.a = alpha
	var event_alpha: Variant = spec[SPEC_EVENT_ALPHA]
	if event_alpha != null and bindings.has(event_alpha):
		color.a *= float(bindings[event_alpha])
	# ColorPulseRate: a warning's pulse (the overheat's, "Incoming Missile!").
	# ASSUMPTION: pulses a second, its alpha between whole and PULSE_LOW.
	var pulse: float = spec[SPEC_PULSE]
	if pulse > 0.0:
		var t := Time.get_ticks_msec() / 1000.0
		color.a *= lerpf(PULSE_LOW, 1.0, 0.5 + 0.5 * cos(TAU * pulse * t))
		_until = 0.0
	return color


# An element's static properties, read from its children once (the layout
# is walked every frame, and each of these was a lookup and a conversion a
# frame): [SPEC_*]. Kept on the element as its props table is; events (the
# bindings), nudges and the screen's size are still read when used.
const SPEC := "(spec)"
const SPEC_ENABLE := 0          # EventEnable's event, or null
const SPEC_DISABLE := 1         # EventDisable's, or null
const SPEC_POSITION_MODE := 2   # POSITION_*
const SPEC_POSITION := 3        # Vector2: Position's x and y
const SPEC_NAME := 4            # the element's name (what nudges are by)
const SPEC_EVENT_POSITION := 5
const SPEC_SCALE := 6           # Vector2
const SPEC_EVENT_SCALE := 7
const SPEC_ROTATION := 8        # radians
const SPEC_EVENT_ROTATION := 9
const SPEC_COLOR := 10          # Color's, else white
const SPEC_EVENT_COLOR := 11
const SPEC_ALPHA := 12          # Alpha's, or null
const SPEC_EVENT_ALPHA := 13
const SPEC_PULSE := 14          # ColorPulseRate's (0: none)
const SPEC_Z := 15              # ZOrder's, or null (the parent's)
const POSITION_NONE := 0
const POSITION_PIXELS := 1      # "Pixels" (of a PIXEL_REFERENCE-high screen)
const POSITION_FRACTION := 2    # of the screen (top level), else of its height


func _spec(node: Dictionary) -> Array:
	var held: Variant = node.get(SPEC)
	if held != null:
		return held
	var spec := []
	spec.resize(SPEC_Z + 1)
	spec[SPEC_ENABLE] = _event_name(node, "EventEnable")
	spec[SPEC_DISABLE] = _event_name(node, "EventDisable")
	spec[SPEC_POSITION_MODE] = POSITION_NONE
	spec[SPEC_POSITION] = Vector2.ZERO
	var at := _prop(node, "Position")
	if not at.is_empty():
		var v: Array = at["values"]
		spec[SPEC_POSITION] = Vector2(float(v[0]), float(v[1]))
		spec[SPEC_POSITION_MODE] = POSITION_PIXELS if v.size() >= 4 and str(v[3]) == "Pixels" else POSITION_FRACTION
	spec[SPEC_NAME] = str(node.get("text", ""))
	spec[SPEC_EVENT_POSITION] = _event_name(node, "EventPosition")
	spec[SPEC_SCALE] = Vector2.ONE
	var s := _prop(node, "Scale")
	if not s.is_empty():
		spec[SPEC_SCALE] = Vector2(s["values"][0], s["values"][1])
	spec[SPEC_EVENT_SCALE] = _event_name(node, "EventScale")
	spec[SPEC_ROTATION] = 0.0
	var r := _prop(node, "Rotation")
	if not r.is_empty() and r["values"].size() >= 3:
		spec[SPEC_ROTATION] = deg_to_rad(float(r["values"][2]))
	spec[SPEC_EVENT_ROTATION] = _event_name(node, "EventRotation")
	spec[SPEC_COLOR] = Color.WHITE
	var c := _prop(node, "Color")
	if not c.is_empty():
		spec[SPEC_COLOR] = Color8(int(c["values"][0]), int(c["values"][1]), int(c["values"][2]))
	spec[SPEC_EVENT_COLOR] = _event_name(node, "EventColor")
	var alpha := _prop(node, "Alpha")
	spec[SPEC_ALPHA] = float(alpha["values"][0]) if not alpha.is_empty() else null
	spec[SPEC_EVENT_ALPHA] = _event_name(node, "EventAlpha")
	var pulse := _prop(node, "ColorPulseRate")
	spec[SPEC_PULSE] = maxf(0.0, float(pulse["values"][0])) if not pulse.is_empty() else 0.0
	var z := _prop(node, "ZOrder")
	var z_value: Variant = z["values"][0] if not z.is_empty() and z.get("values", []).size() > 0 else null
	spec[SPEC_Z] = z_value if z_value is float or z_value is int else null
	if not node.is_read_only() and not node.is_empty():  # (else worked out each time)
		node[SPEC] = spec
	return spec


# A property's event name (its text), or null if the element hasn't it.
func _event_name(node: Dictionary, keyword: String) -> Variant:
	var p := _prop(node, keyword)
	return null if p.is_empty() else str(p["text"])


# --- elements ---------------------------------------------------------------

func _bitmap(node: Dictionary, xf: Transform2D, color: Color, z: float, bar: bool, screen: Vector2) -> void:
	var name := str(_prop(node, "Bitmap").get("text", ""))
	var event := _prop(node, "EventBitmap")
	if not event.is_empty():
		name = str(bindings.get(str(event["text"]), name))
	var texture := _texture(name)
	if texture == null:
		return
	var rect := _rect(node, "BitmapRect", screen)
	var uv := Rect2(0, 0, 1, 1)
	var t := _prop(node, TEXTURE_RECT)
	if not t.is_empty():
		var v: Array = t["values"]
		uv = Rect2(v[0], v[1], float(v[2]) - float(v[0]), float(v[3]) - float(v[1]))
	if bar:
		if str(node.get("text", "")) in STAT_BAR_BACKS:
			return
		if skin != null and str(node.get("text", "")) in [TARGET_BAR_BACK, TARGET_BAR_FILL]:
			if str(node.get("text", "")) == TARGET_BAR_BACK:
				_add_target_box(Rect2(xf * rect.position, xf.basis_xform(rect.size)).abs())
			return
		var value_event := str(_prop(node, "EventValue").get("text", ""))
		if value_event == "player1.healthFraction":
			_health_rect = Rect2(xf * rect.position, xf.basis_xform(rect.size)).abs()
		elif value_event == "player1.energyFraction":
			_energy_rect = Rect2(xf * rect.position, xf.basis_xform(rect.size)).abs()
		var fraction := clampf(_number_event(node, "EventValue", _value(node, "Value", 0, 1.0)), 0.0, 1.0)
		if skin != null and value_event in ["player1.healthFraction", "player1.energyFraction"]:
			if value_event == "player1.healthFraction":
				_health_fraction = fraction
			else:
				_energy_fraction = fraction
			return  # (drawn in Galaxies' status box: _add_stat_panel)
		rect.size.x *= fraction
		uv.size.x *= fraction
		if fraction <= 0.0:
			return
	var region := Rect2(uv.position * texture.get_size(), uv.size * texture.get_size())
	_add(z, func() -> void:
		draw_set_transform_matrix(xf)
		draw_texture_rect_region(texture, rect, region, color))


# Galaxies' target box (the skin's): a small status plate over the target
# readout's name (just above the bar back) and its bar back, the target's
# health a HAM bar where the back was, as tall as Battlefront's fill.
func _add_target_box(back: Rect2) -> void:
	var fraction := clampf(float(bindings.get(TARGET_HEALTH, 0.0)), 0.0, 1.0)
	var pad := maxf(2.0, back.size.y * 0.3)
	var plate := back.grow_individual(pad * 2.0, back.size.y * TARGET_NAME_ROOM, pad, pad)
	var bar := back.grow_individual(0.0, -back.size.y * 0.2, 0.0, -back.size.y * 0.2)
	_add(10000.0, func() -> void:  # (behind everything, the name too)
		draw_set_transform_matrix(Transform2D())
		skin.draw_ham_plate(self, plate, false)
		skin.draw_ham_bar(self, bar, "health", fraction))


func _model(node: Dictionary, xf: Transform2D, color: Color, z: float, screen: Vector2) -> void:
	var name := str(_prop(node, "Mesh").get("text", ""))
	var event := _prop(node, "EventMesh")
	if not event.is_empty():
		name = str(bindings.get(str(event["text"]), ""))
	var model: Dictionary = _mesh(name)
	if model.is_empty():
		return
	var unit := MESH_UNIT * screen.y
	var placed := xf * Transform2D(0.0, Vector2(unit, unit), 0.0, Vector2.ZERO)
	var text := str(node.get("text", ""))
	if text.ends_with("backdrop"):
		# A weapon panel's backdrop: where a held weapon's profile goes.
		var box: AABB = (model["mesh"] as ArrayMesh).get_aabb()
		var corner := placed * Vector2(box.position.x, box.position.y)
		var far := placed * Vector2(box.end.x, box.end.y)
		var panel := Rect2(corner, far - corner).abs()
		if _panels.get(text.trim_suffix("backdrop")) != panel:
			_panels[text.trim_suffix("backdrop")] = panel
			_panels_moved = true
		_stack_top = minf(_stack_top, minf(corner.y, far.y))
	elif text.ends_with("ammoInfinite"):
		# The infinite-ammo disc sat a little left of its panel's backdrop:
		# its left edge flush with the backdrop's.
		# (Looked up when drawn: the backdrop comes later in the layout.)
		var key := text.trim_suffix("ammoInfinite")
		var box: AABB = (model["mesh"] as ArrayMesh).get_aabb()
		var base := placed
		_add(z, func() -> void:
			var at := base
			var panel: Rect2 = _panels.get(key, Rect2())
			if panel.size.x > 0.0:
				at.origin.x += panel.position.x - minf((base * Vector2(box.position.x, 0)).x,
						(base * Vector2(box.end.x, 0)).x)
			draw_set_transform_matrix(at)
			draw_mesh(model["mesh"], model["texture"], Transform2D(), color))
		return
	elif name.ends_with(".gltf"):
		# A held weapon's profile (Battlefront places its own weapons' meshes by
		# a per-weapon table this doesn't read): over its panel's backdrop,
		# toward its right, a WEAPON_PANEL_SHARE of its width.
		var panel: Rect2 = _panels.get(text.trim_suffix("mesh"), Rect2())
		if panel.size.x <= 0.0:
			return
		var size := panel.size.x * WEAPON_PANEL_SHARE / WEAPON_PROFILE_WIDTH
		# Both centered on one line, as far in from their panels' left as
		# WEAPON_PROFILE_LINE of the tactical's (the narrower) panel: the
		# primary's sat further right, out of line. A wide one (a rifle) is
		# kept clear of the ammo count at the panel's left.
		var narrow: Rect2 = _panels.get("player1weapon2", panel)
		var reach := minf(panel.size.x, narrow.size.x) if narrow.size.x > 0.0 else panel.size.x
		var at := Vector2(panel.position.x + reach * WEAPON_PROFILE_LINE, panel.get_center().y)
		var half_room := reach * (WEAPON_PROFILE_LINE - WEAPON_AMMO_SHARE)
		size = minf(size, 2.0 * half_room / WEAPON_PROFILE_WIDTH)
		placed = Transform2D(0.0, Vector2(size, size), 0.0, at)
		# Once, in the HUD's color for it (a "shadow" drawn offset under it
		# was offset in the profile's units, far down and right of it):
		# opaque and lightened, as the panel's alpha times the model's own
		# dark texture left it faint (docs/notes.md).
		var shown := Color(color.lerp(Color.WHITE, 0.55), 1.0)
		_add(z, func() -> void:
			draw_set_transform_matrix(placed)
			draw_mesh(model["mesh"], model["texture"], Transform2D(), shown))
		return
	_add(z, func() -> void:
		draw_set_transform_matrix(placed)
		draw_mesh(model["mesh"], model["texture"], Transform2D(), color))


func _text(node: Dictionary, xf: Transform2D, color: Color, z: float, screen: Vector2) -> void:
	var text := ""
	var suffix := ""  # (its own color after the text: "<event>.suffix", "<event>.suffixColor")
	var suffix_color := color
	var event_text := _prop(node, "EventText")
	var event_number := _prop(node, "EventNumber")
	var fixed := _child(node, "Text")
	if not event_text.is_empty():
		var event := str(event_text["text"])
		text = str(bindings.get(event, ""))
		suffix = str(bindings.get(event + ".suffix", ""))
		suffix_color = Color(bindings.get(event + ".suffixColor", color), color.a)
	elif not event_number.is_empty():
		var value: Variant = bindings.get(str(event_number["text"]))
		if value == null:
			return
		var format := str(_prop(node, "NumberToTime").get("text", ""))
		if format != "" and (value is float or value is int):
			text = "%d:%02d" % [int(value) / 60, int(value) % 60]
		else:
			text = str(value)
	elif not fixed.is_empty():
		text = art.localize(str(fixed["text"]))
	if text == "":
		return
	var font := str(_prop(node, "TextFont").get("text", "gamefont_small"))
	if not art.has_font(font):
		return
	if not event_text.is_empty() and str(event_text["text"]).begins_with("player1.weapon") \
			and str(event_text["text"]).ends_with(".name"):
		_stack_top = minf(_stack_top, xf.origin.y)  # (the held weapons' names: the stack's top, bug report 256)
	var scale := screen.y / FONT_REFERENCE
	var text_scale := _prop(node, "TextScale")
	if not text_scale.is_empty():
		scale *= float(text_scale["values"][0])
	var align := str(_prop(node, "TextAlignment").get("text", "Left"))
	var shadow := str(_prop(node, "TextStyle").get("text", "")) == "Shadow"
	if suffix != "":
		# Laid out as one line, aligned as the whole; drawn in two colors.
		var width: float = art.text_width(font, text, scale)
		var whole: float = width + art.text_width(font, suffix, scale)
		var left := -whole * 0.5 if align == "Center" else (-whole if align == "Right" else 0.0)
		_add(z, func() -> void:
			draw_set_transform_matrix(xf)
			art.draw_text(self, font, text, Vector2(left, 0.0), scale, "Left", color, shadow)
			art.draw_text(self, font, suffix, Vector2(left + width, 0.0), scale, "Left", suffix_color, shadow))
		return
	var name := str(node.get("text", ""))
	if name.ends_with("ammo"):
		# A weapon panel's count: centered over where its infinite-ammo disc
		# sits (flush with the panel's left), so a count and the disc line up
		# panel to panel; a wide one ("30/200") kept clear of the rounded end.
		# (Looked up when drawn: the backdrop comes later in the layout.)
		var key := name.trim_suffix("ammo")
		var parent := xf * _local(node, false, screen).affine_inverse()
		_add(z, func() -> void:
			var at := Vector2.ZERO
			var draw_align := align
			var panel: Rect2 = _panels.get(key, Rect2())
			var center := _ammo_disc_center(key, parent, panel, screen)
			if not is_nan(center) and absf(xf.x.x) > 0.0:
				var width: float = art.text_width(font, text, scale) * absf(xf.x.x)
				var left := maxf(center - width * 0.5, panel.position.x + panel.size.y * 0.15)
				at.x = (left - xf.origin.x) / xf.x.x
				draw_align = "Left"
			draw_set_transform_matrix(xf)
			art.draw_text(self, font, text, at, scale, draw_align, color, shadow))
		return
	_add(z, func() -> void:
		draw_set_transform_matrix(xf)
		art.draw_text(self, font, text, Vector2.ZERO, scale, align, color, shadow))


# The screen x of the middle of a weapon panel's infinite-ammo disc (drawn
# or not), placed as _model places it; NAN without the panel or the disc.
func _ammo_disc_center(key: String, parent: Transform2D, panel: Rect2, screen: Vector2) -> float:
	if panel.size.x <= 0.0:
		return NAN
	if not _discs.has(key):
		_discs[key] = _find(_layout, key + "ammoInfinite")
	var disc: Dictionary = _discs[key]
	if disc.is_empty():
		return NAN
	var model: Dictionary = _mesh(str(_prop(disc, "Mesh").get("text", "")))
	if model.is_empty():
		return NAN
	var unit := MESH_UNIT * screen.y
	var base := parent * _local(disc, false, screen) * Transform2D(0.0, Vector2(unit, unit), 0.0, Vector2.ZERO)
	var box: AABB = (model["mesh"] as ArrayMesh).get_aabb()
	return panel.position.x + absf(base.basis_xform(Vector2(box.size.x, 0.0)).x) * 0.5


# Battlefront's arcs of segments around the reticle (clip, heat, refire):
# `count` segments on an ellipse the size of Rect, each its share of the way
# from AngleStart to AngleEnd (degrees clockwise from up) past the last, the
# first at AngleStart: so the clip's run from -135.3 to 135.5, and the refire's
# two arcs of three meet on one at the bottom, the manual's "five dots". The
# first value x count show, each fading in and out (its FadeInTime and
# FadeOutTime). A bar with a FadeHoldTime (the clip's 6 s) is put away when
# nothing's changed that long: it blinks for its ReminderFlashingTotal (1 s),
# then fades over its FadeOutTime, and the next change brings it back. (The
# order's Battlefront II's own, its fades' phases; ASSUMPTION: the blink's
# rate.)
const REMINDER_BLINK := 0.17  # s on, then off
var _segment_bars := {}  # a bar's name -> {value, since, drawn, lit: each segment's 0..1}


# How much of a bar shows `idle` s after its last change.
static func bar_fade(idle: float, hold: float, reminder: float, fade_out: float) -> float:
	if hold <= 0.0 or idle < hold:
		return 1.0
	if idle < hold + reminder:
		return 1.0 if int((idle - hold) / REMINDER_BLINK) % 2 == 1 else 0.25
	return clampf(1.0 - (idle - hold - reminder) / maxf(0.01, fade_out), 0.0, 1.0)


# The angle of segment `i` of a bar (degrees clockwise from up).
static func segment_angle(start: float, end: float, count: int, i: int) -> float:
	return start + (end - start) * i / maxi(1, count)


func _segment_bar(node: Dictionary, xf: Transform2D, color: Color, z: float, screen: Vector2) -> void:
	var count := int(_value(node, SEGMENT_COUNT, 0, 10))
	var start := float(_value(node, "AngleStart", 0, 0))
	var end := float(_value(node, "AngleEnd", 0, 360))
	var fraction := clampf(_number_event(node, "EventValue", _value(node, "Value", 0, 1.0)), 0.0, 1.0)
	var lit := ceili(fraction * count - 0.001)
	var ring := _rect(node, "Rect", screen).size * 0.5
	var segment := _child(node, "Segment")
	if segment.is_empty() or count <= 0:
		return
	var bar_name := str(node.get("text", ""))
	var now := Time.get_ticks_msec() / 1000.0
	var bar: Dictionary = _segment_bars.get(bar_name, {})
	var shown: Array = [fraction, bindings.get(bar_name.left(bar_name.find("weapon") + 7) + ".name")]
	# (On the screen up to now: in its unit's last walk, which has stood since.)
	var walk := _walking.walks if _walking != null else 0
	if bar.is_empty() or int(bar["walk"]) < walk - 1 or now - _shown_at > SHOWN_GAP \
			or (bar["lit"] as PackedFloat32Array).size() != count:
		# (Not on the screen till now: as it stands, at once.)
		var fresh := PackedFloat32Array()
		fresh.resize(count)
		for i in count:
			fresh[i] = 1.0 if i < lit else 0.0
		bar = {"value": shown, "since": now, "drawn": now, "lit": fresh, "walk": walk}
		_segment_bars[bar_name] = bar
	if bar["value"] != shown:
		bar["value"] = shown
		bar["since"] = now
	var step := now - maxf(float(bar["drawn"]), _shown_at)
	bar["drawn"] = now
	bar["walk"] = walk
	var fade_in := maxf(0.001, float(_value(segment, "FadeInTime", 0, 0.0)))
	var fade_out := maxf(0.001, float(_value(segment, "FadeOutTime", 0, 0.0)))
	var levels: PackedFloat32Array = bar["lit"]
	var any := false
	var moving := false
	for i in count:
		levels[i] = minf(1.0, levels[i] + step / fade_in) if i < lit else maxf(0.0, levels[i] - step / fade_out)
		any = any or levels[i] > 0.0
		moving = moving or levels[i] != (1.0 if i < lit else 0.0)
	bar["lit"] = levels
	var hold := float(_value(node, FADE_HOLD, 0, 0.0))
	var reminder := float(_value(node, "ReminderFlashingTotal", 0, 0.0))
	var fade := float(_value(node, "FadeOutTime", 0, 0.0))
	var idle := now - float(bar["since"])
	var whole := bar_fade(idle, hold, reminder, fade)
	# It stands still till it starts to go, and once it's gone.
	if moving or (hold > 0.0 and idle >= hold and whole > 0.0):
		_until = 0.0
	elif hold > 0.0 and idle < hold:
		_until = minf(_until, float(bar["since"]) + hold)
	if not any or whole <= 0.0:
		return
	# Turned half round its upright (Rotation 0 180 0, the refire's right half):
	# mirrored, about its left edge, which its Position allows for.
	var turn := _prop(node, "Rotation")
	var mirrored: bool = not turn.is_empty() and turn["values"].size() >= 2 and absf(float(turn["values"][1])) == 180.0
	var texture := _texture(str(_prop(segment, "Bitmap").get("text", "white")))
	var piece := _rect(segment, "BitmapRect", screen).size
	var piece_color := color * _color(segment)
	if texture == null:
		return
	for i in count:
		if levels[i] <= 0.0:
			continue
		var angle := deg_to_rad(segment_angle(start, end, count, i))
		if mirrored:
			angle = -angle
		var at := Vector2(sin(angle) * ring.x - (ring.x * 2.0 if mirrored else 0.0), -cos(angle) * ring.y)
		var placed := xf * Transform2D(angle, at)
		var drawn := Color(piece_color, piece_color.a * levels[i] * whole)
		_add(z, func() -> void:
			draw_set_transform_matrix(placed)
			draw_texture_rect(texture, Rect2(-piece * 0.5, piece), false, drawn))


func _message_list(node: Dictionary, xf: Transform2D, color: Color, z: float, screen: Vector2) -> void:
	var format := _child(node, "Format")
	var font := str(_prop(format, "TextFont").get("text", "gamefont_small"))
	if not art.has_font(font) or messages.is_empty():
		return
	var lines := int(_value(node, MAX_LINES, 0, 8))
	var scale := screen.y / FONT_REFERENCE
	var step: float = art.line_height(font, scale)
	# Each message wrapped to the screen's edge (a long one ran off it), the
	# newest `lines` lines shown.
	var room := maxf(80.0, (screen.x - 16.0 - xf.origin.x) / maxf(0.01, xf.get_scale().x))
	var rows: Array = []  # [text, color]
	for message: Dictionary in messages.slice(maxi(0, messages.size() - lines)):
		# (Gone through again once one starts to fade.)
		_until = minf(_until, Time.get_ticks_msec() / 1000.0 + maxf(0.0, 13.0 - float(message["age"])) \
				if float(message["age"]) < 14.0 else INF)
		var fade := clampf(14.0 - float(message["age"]), 0.0, 1.0)  # out over the last second of 15
		var line_color: Color = message.get("color", color * _color(format))
		line_color.a *= fade
		for row in _wrap_words(str(message["text"]), font, scale, room):
			rows.append([row, line_color])
	rows = rows.slice(maxi(0, rows.size() - lines))
	for i in rows.size():
		var row: Array = rows[i]
		var at := Vector2(0, i * step)
		_add(z, func() -> void:
			draw_set_transform_matrix(xf)
			art.draw_text(self, font, str(row[0]), at, scale, "Left", row[1], true))


# `value` in lines at most `width` pixels wide in `font` (a word longer than
# that on a line of its own).
func _wrap_words(value: String, font: String, scale: float, width: float) -> PackedStringArray:
	var out := PackedStringArray()
	var line := ""
	for word in value.split(" ", false):
		var candidate := word if line == "" else line + " " + word
		if line != "" and art.text_width(font, candidate, scale) > width:
			out.append(line)
			line = word
		else:
			line = candidate
	if line != "" or out.is_empty():
		out.append(line)
	return out


# The small map: Battlefront's round radar (its map_mask backdrop), turned so
# the player looks up, with command posts and soldiers as dots and the
# player's view cone (hud_map_fov).
func _map(node: Dictionary, xf: Transform2D, color: Color, z: float, screen: Vector2) -> void:
	if minimap.is_empty() or map_player.is_empty():
		return
	var radius := MAP_RADIUS * screen.y
	var player: Vector2 = map_player["position"]
	var yaw := float(map_player["yaw"])
	var meters := radius / map_range
	# Game (x, z) -> map pixels: relative to the player, turned so its facing
	# (-z at yaw 0) points up.
	var to_map := func(p: Vector2) -> Vector2:
		return (p - player).rotated(yaw) * meters
	# Inside a building, its floor's plan in place of the ground (admin
	# report 374: FloorPlan), drawn as the ground is.
	var indoors := not map_plan.is_empty() and map_plan.get("texture") != null
	var ground: Dictionary = map_plan if indoors else minimap
	var texture: Texture2D = ground["texture"]
	var span := Vector2(float(ground["right_x"]) - float(ground["left_x"]),
			float(ground["bottom_z"]) - float(ground["top_z"]))
	var points := PackedVector2Array()
	var uvs := PackedVector2Array()
	for i in 48:
		var corner := Vector2.from_angle(TAU * i / 48.0) * radius
		points.append(corner)
		var world := player + (corner / meters).rotated(-yaw)
		uvs.append(Vector2((world.x - float(ground["left_x"])) / span.x, (world.y - float(ground["top_z"])) / span.y))
	var map_color := color
	_add(z, func() -> void:
		draw_set_transform_matrix(xf)
		draw_polygon(points, PackedColorArray([map_color]), uvs, texture))
	if indoors:
		_map_plan_overlay(to_map, player, radius, xf, z, color.a)
	# The buildings round you, as darker blocks over the ground (cut to the
	# disc): all of them one list of triangles (a town's are hundreds, and
	# each drawn as a polygon of its own was cut into triangles anew every
	# frame). An outline is convex (a footprint's rectangle, and what the
	# disc leaves of one), so it's a fan from its first corner. Those wholly
	# on the disc are kept as they stand in the world (_sort_blocks) and
	# drawn through the map's turn; only those at its rim are gone through
	# each frame.
	if not is_same(map_structures, _blocks_of) or map_range != _blocks_range \
			or player.distance_squared_to(_blocks_at) > BLOCK_SLACK * BLOCK_SLACK * 0.6:
		_sort_blocks(player)
	var block_points := PackedVector2Array()
	var block_indices := PackedInt32Array()
	var turn := Transform2D(yaw, Vector2.ZERO).scaled(Vector2(meters, meters))
	var reach := map_range * 1.15 + 30.0  # m: (its far corner may reach in)
	for outline: PackedVector2Array in _blocks_rim:
		if (outline[0] - player).length_squared() > reach * reach:
			continue
		var on_map := PackedVector2Array()
		var inside := true
		for p in outline:
			var q := turn * (p - player)
			on_map.append(q)
			inside = inside and q.length() < radius
		if inside:
			_add_fan(block_points, block_indices, on_map)  # (only those on the rim are cut)
		else:
			for piece in Geometry2D.intersect_polygons(on_map, points):
				_add_fan(block_points, block_indices, piece)
	if not block_indices.is_empty() or not _blocks_inside_indices.is_empty():
		var block_colors := PackedColorArray([Color(0.16, 0.13, 0.1, 0.7 * color.a)])
		var inside_points := _blocks_inside_points
		var inside_indices := _blocks_inside_indices
		var world_to_map := xf * Transform2D(turn.x, turn.y, -turn.basis_xform(player))
		_add(z - 0.5, func() -> void:
			if not inside_indices.is_empty():
				draw_set_transform_matrix(world_to_map)
				RenderingServer.canvas_item_add_triangle_array(get_canvas_item(), inside_indices, inside_points, block_colors)
			if not block_indices.is_empty():
				draw_set_transform_matrix(xf)
				RenderingServer.canvas_item_add_triangle_array(get_canvas_item(), block_indices, block_points, block_colors))
	# Players' cities' limits (after H9), as the planetary map rings them (a
	# registered one's brighter): what of each ring is on the disc.
	var rings := city_rings(map_cities, player, yaw, meters, radius, map_range, color.a)
	if not rings.is_empty():
		var ring_width := maxf(1.5, radius * 0.012)
		_add(z - 0.7, func() -> void:
			draw_set_transform_matrix(xf)
			for ring: Array in rings:
				draw_polyline(ring[0], ring[1], ring_width, true))
	var backdrop := _child(node, "BackdropSmall")
	var ring: Array = skin.radar_ring(radius) if skin != null else []
	if not ring.is_empty():
		# Galaxies' radar ring in place of Battlefront's backdrop, turned with
		# the map so its north mark points north (game +z, Galaxies' north: at
		# the map's foot facing yaw 0, which is -z).
		var ring_xf := xf * Transform2D(yaw + PI, Vector2.ZERO)
		var half := float(ring[2])
		var ring_color: Color = ring[3] * Color(1, 1, 1, color.a)
		_add(z - 0.8, func() -> void:
			draw_set_transform_matrix(ring_xf)
			draw_texture_rect_region(ring[0], Rect2(-Vector2(half, half), Vector2(half, half) * 2), ring[1], ring_color))
	var mask := _texture(str(_prop(backdrop, "Mask").get("text", "map_mask"))) if ring.is_empty() else null
	if mask != null:
		# The whole mask is the disc. (BackdropSmall's texture rectangle is left
		# alone: ASSUMPTION, it's the part of the map image shown.)
		var region := Rect2(Vector2.ZERO, mask.get_size())
		var backdrop_color := color * _color(backdrop)
		var pad := radius * 1.12
		_add(float(_value(backdrop, "ZOrder", 0, 255)), func() -> void:
			draw_set_transform_matrix(xf)
			draw_texture_rect_region(mask, Rect2(-Vector2(pad, pad), Vector2(pad, pad) * 2), region, backdrop_color))
	var fov := _mesh("hud_map_fov")
	if not fov.is_empty():
		var cone := xf * Transform2D(PI, Vector2(radius * 0.35, radius * 0.35), 0.0, Vector2.ZERO)
		var cone_color := color * Color(1, 1, 1, 0.5)
		_add(z - 1, func() -> void:
			draw_set_transform_matrix(cone)
			draw_mesh(fov["mesh"], fov["texture"], Transform2D(), cone_color))
	# You, at its middle: Battlefront's player marker (player_icon), pointing
	# the way you face (up: the map turns with you), outlined to stand out.
	var you := _texture("player_icon")
	if you != null:
		var you_size := radius * 0.13
		_add(z - 2.5, func() -> void:
			draw_set_transform_matrix(xf)
			var outline := you_size * 1.45
			draw_texture_rect(you, Rect2(-Vector2(outline, outline) * 0.5, Vector2(outline, outline)), false,
					Color(0, 0, 0, 0.75))
			draw_texture_rect(you, Rect2(-Vector2(you_size, you_size) * 0.5, Vector2(you_size, you_size)), false,
					Color(1.0, 0.92, 0.45)))
	var post_icon := _texture(POST_ICON)
	var dots: Array = []  # the markers drawn as dots, in their order: [at, size, color, a post's]
	for marker: Dictionary in map_markers:
		var at: Vector2 = to_map.call(marker["position"])
		if at.length() > radius * 0.95:
			if not (marker.get("kind") in ["post", "waypoint", "flag", "capture"]):
				continue
			at = at.normalized() * radius * 0.95  # posts, quest waypoints and flags stay on the rim
		var big: bool = marker.get("kind") == "post"
		var dot_size := radius * (0.16 if big else 0.07)
		var marker_color: Color = marker["color"]
		var icon := _texture(str(marker.get("icon", ""))) if marker.has("icon") else null
		if icon != null:
			# Its own map icon (a droid's: Battlefront's is a small square),
			# outlined to stand out on the light map.
			var icon_size := radius * 0.15
			_add(z - 1.5, func() -> void:
				draw_set_transform_matrix(xf)
				var outline := icon_size * 1.3
				draw_texture_rect(icon, Rect2(at - Vector2(outline, outline) * 0.5, Vector2(outline, outline)),
						false, Color(0, 0, 0, 0.6 * marker_color.a))
				draw_texture_rect(icon, Rect2(at - Vector2(icon_size, icon_size) * 0.5, Vector2(icon_size, icon_size)),
						false, marker_color))
			continue
		var blip: Array = skin.radar_blip(str(marker.get("kind", "")), radius) if skin != null and not big else []
		dots.append([at, dot_size, marker_color, big and post_icon != null, blip])
	if not dots.is_empty():
		# (One entry for them all: a town's radar has a hundred. A dot is the
		# disc's picture, tinted: drawn as a circle it was a polygon built
		# anew, twice a dot, every frame.)
		var disc := _dot()
		var grow := DOT_PIXELS * 0.5 / (DOT_PIXELS * 0.5 - 1.0)  # (the picture's edge is a pixel in)
		_add(z - 2, func() -> void:
			draw_set_transform_matrix(xf)
			for dot: Array in dots:
				var at: Vector2 = dot[0]
				var dot_size: float = dot[1]
				var marker_color: Color = dot[2]
				var blip: Array = dot[4]
				if dot[3]:
					# Battlefront's command post icon, in the owner's color.
					draw_texture_rect(post_icon, Rect2(at - Vector2(dot_size, dot_size) * 0.5, Vector2(dot_size, dot_size)),
							false, marker_color)
				elif not blip.is_empty():
					# Galaxies' blip (the skin's) in the marker's color, on a
					# dark copy a little larger to stand out on the light map.
					var blip_size: Vector2 = blip[2]
					var back_size := blip_size * 1.4
					draw_texture_rect_region(blip[0], Rect2(at - back_size * 0.5, back_size), blip[1],
							Color(0, 0, 0, 0.55 * marker_color.a))
					draw_texture_rect_region(blip[0], Rect2(at - blip_size * 0.5, blip_size), blip[1], marker_color)
				else:
					var half := dot_size * 0.5 * grow
					var back := (dot_size * 0.5 + 1.0) * grow
					draw_texture_rect(disc, Rect2(at.x - back, at.y - back, back * 2.0, back * 2.0), false,
							Color(0, 0, 0, 0.6 * marker_color.a))
					draw_texture_rect(disc, Rect2(at.x - half, at.y - half, half * 2.0, half * 2.0), false, marker_color))
	var north := _texture("hud_map_northpointer")
	if north != null and ring.is_empty():  # (Galaxies' ring has its own north mark)
		# North is +z (the game's -x is east), so it's world (0, 1) put through
		# the map's turn; the arrow points out from the middle that way. (It
		# was placed at (0, -1), which is south: bug report 45.)
		var direction := Vector2(0, 1).rotated(yaw)
		var north_at := xf * Transform2D(yaw + PI, direction * radius * 1.05)
		var north_size := radius * 0.18
		_add(z - 3, func() -> void:
			draw_set_transform_matrix(north_at)
			draw_texture_rect(north, Rect2(-Vector2(north_size, north_size) * 0.5, Vector2(north_size, north_size)),
					false, Color.WHITE))


# Inside a building (map_plan: FloorPlan.view), over its floor's picture: the
# room you're in outlined in gold, the shortest walk out a green line from
# you, and the ways out green dots, the walk's held on the rim when it's
# further than the radar reaches (admin report 374). A few dozen lines, each
# cut to the disc.
func _map_plan_overlay(to_map: Callable, player: Vector2, radius: float, xf: Transform2D, z: float, alpha: float) -> void:
	var edge := radius * 0.97
	var drawn := FloorPlan.overlay(map_plan, player, to_map,
			func(a: Vector2, b: Vector2) -> PackedVector2Array: return FloorPlan.clip_to_disc(a, b, edge),
			func(at: Vector2) -> bool: return at.length() <= edge,
			func(at: Vector2) -> Vector2: return at.normalized() * radius * 0.9)
	var outline: PackedVector2Array = drawn["outline"]
	var route: PackedVector2Array = drawn["route"]
	var exits: Array = drawn["exits"]
	var width := maxf(1.5, radius * 0.018)
	var dot := radius * 0.05
	var fade := Color(1, 1, 1, alpha)
	_add(z - 0.6, func() -> void:
		draw_set_transform_matrix(xf)
		if outline.size() >= 2:
			draw_multiline(outline, FloorPlan.CURRENT * fade, width)
		if route.size() >= 2:
			draw_multiline(route, Color(0, 0, 0, 0.6 * alpha), width * 2.2)
			draw_multiline(route, FloorPlan.ROUTE * fade, width)
		for exit: Array in exits:
			var at: Vector2 = exit[0]
			draw_circle(at, dot * 1.45, Color(0, 0, 0, 0.75 * alpha))
			draw_circle(at, dot, FloorPlan.EXIT * Color(1, 1, 1, alpha if exit[1] else 0.6 * alpha)))


# The radar's rings for players' cities' limits: what of each is on its disc
# (`radius` pixels, `map_range` m from `player`, turned by `yaw`), as runs of
# points about its middle, each [PackedVector2Array, Color] (a registered
# city's brighter).
static func city_rings(cities: Array, player: Vector2, yaw: float, meters: float, radius: float, map_range: float,
		alpha := 1.0) -> Array:
	var rings: Array = []
	for city: Dictionary in cities:
		var c: Vector3 = city["position"]
		var city_radius := float(city["radius"])
		var center := Vector2(c.x, c.z)
		if city_radius <= 0.0 or absf(center.distance_to(player) - city_radius) >= map_range:
			continue
		var ring_color := (Color(1.0, 0.8, 0.35, 0.9) if bool(city.get("registered", false))
				else Color(0.85, 0.75, 0.55, 0.6)) * Color(1, 1, 1, alpha)
		var runs: Array = []
		var run := PackedVector2Array()
		var steps := 128
		var from_start := false  # (the first run begins at the ring's start)
		for i in steps:
			var at := (center + Vector2.from_angle(TAU * i / steps) * city_radius - player).rotated(yaw) * meters
			if at.length() < radius * 0.97:
				run.append(at)
				from_start = from_start or i == 0
			else:
				if run.size() > 1:
					runs.append(run)
				run = PackedVector2Array()
		# (Round the ring: a run through its start joins the one before it;
		# a whole ring closes.)
		if run.size() == steps:
			run.append(run[0])
			runs.append(run)
		elif run.size() > 1 and from_start and not runs.is_empty():
			run.append_array(runs[0])
			runs[0] = run
		elif run.size() > 1:
			runs.append(run)
		for r: PackedVector2Array in runs:
			rings.append([r, ring_color])
	return rings


# A marker's dot: a white disc with a soft edge, DOT_PIXELS across (its edge
# a pixel in), made once and tinted where it's drawn.
const DOT_PIXELS := 16
static var _dot_texture: ImageTexture


static func _dot() -> Texture2D:
	if _dot_texture == null:
		var image := Image.create(DOT_PIXELS, DOT_PIXELS, false, Image.FORMAT_RGBA8)
		var middle := DOT_PIXELS * 0.5
		for y in DOT_PIXELS:
			for x in DOT_PIXELS:
				var from_middle := Vector2(x + 0.5 - middle, y + 0.5 - middle).length()
				image.set_pixel(x, y, Color(1, 1, 1, clampf(middle - 0.5 - from_middle, 0.0, 1.0)))
		_dot_texture = ImageTexture.create_from_image(image)
	return _dot_texture


# The radar's structures, sorted for where the player stands: those wholly on
# its disc from anywhere within BLOCK_SLACK m of there (their triangles, in
# the world's x z), and those that may cross its rim, which _map cuts to it
# each frame. Sorted again when the player has moved most of the slack, the
# structures are others or the radar's range is.
const BLOCK_SLACK := 3.0
var _blocks_of: Array = []
var _blocks_at := Vector2(INF, INF)
var _blocks_range := 0.0
var _blocks_inside_points := PackedVector2Array()
var _blocks_inside_indices := PackedInt32Array()
var _blocks_rim: Array[PackedVector2Array] = []


func _sort_blocks(player: Vector2) -> void:
	_blocks_of = map_structures
	_blocks_at = player
	_blocks_range = map_range
	_blocks_inside_points = PackedVector2Array()
	_blocks_inside_indices = PackedInt32Array()
	_blocks_rim = []
	for outline: PackedVector2Array in map_structures:
		if outline.is_empty():
			continue
		var center := Vector2.ZERO
		var farthest := 0.0
		for corner in outline:
			center += corner / outline.size()
			farthest = maxf(farthest, corner.distance_to(player))
		if farthest < map_range - BLOCK_SLACK:
			_add_fan(_blocks_inside_points, _blocks_inside_indices, outline)
			continue
		var across := 0.0
		for corner in outline:
			across = maxf(across, corner.distance_to(center))
		if center.distance_to(player) - across <= map_range + BLOCK_SLACK:
			_blocks_rim.append(outline)  # (the rest can't reach the disc)


# A convex outline's triangles (a fan from its first corner), added to a list
# of them (points, and indices into them).
static func _add_fan(points: PackedVector2Array, indices: PackedInt32Array, outline: PackedVector2Array) -> void:
	var first := points.size()
	points.append_array(outline)
	for i in range(1, outline.size() - 1):
		indices.append(first)
		indices.append(first + i)
		indices.append(first + i + 1)


# --- drawing helpers ----------------------------------------------------------

# The layout's Target element: Battlefront draws what's tracked through it
# (objectives, flags, attackers, the locked target), each state a child by
# its name. Ours draws the locked target: LockedOnScreen's corner (its
# bitmap's top-left quarter; the bitmap holds all four) at each corner round
# it, or LockedOffScreen's pointer at the screen's edge, turned its way.
# ASSUMPTION: their MinScale and MaxScale are a size by distance; ours keeps
# the BitmapRect's size.
func _target(node: Dictionary, z: float, screen: Vector2) -> void:
	if locked_target.is_empty():
		return
	var on_screen := bool(locked_target.get("on_screen", false))
	var state := "LockedOnScreen" if on_screen else "LockedOffScreen"
	var child: Dictionary = {}
	for c: Dictionary in node.get("children", []):
		if str(c.get("text", "")) == state:
			child = c
			break
	if child.is_empty():
		return
	var texture := _texture(str(_prop(child, "Bitmap").get("text", "")))
	if texture == null:
		return
	var color := _color(child)
	var size := _rect(child, "BitmapRect", screen).size * ui_factor()
	var tex := texture.get_size()
	if on_screen:
		var around: Rect2 = locked_target["rect"]
		var corners := [
			[around.position, Vector2(0, 0), Vector2(-1, -1)],
			[Vector2(around.end.x, around.position.y), Vector2(0.5, 0), Vector2(0, -1)],
			[Vector2(around.position.x, around.end.y), Vector2(0, 0.5), Vector2(-1, 0)],
			[around.end, Vector2(0.5, 0.5), Vector2(0, 0)],
		]
		_add(z, func() -> void:
			draw_set_transform_matrix(Transform2D.IDENTITY)
			for corner: Array in corners:
				var region := Rect2((corner[1] as Vector2) * tex, tex * 0.5)
				draw_texture_rect_region(texture, Rect2((corner[0] as Vector2) + (corner[2] as Vector2) * size, size),
						region, color))
	else:
		var at: Vector2 = locked_target["at"]
		var xf := Transform2D(float(locked_target.get("angle", 0.0)), at)
		_add(z, func() -> void:
			draw_set_transform_matrix(xf)
			draw_texture_rect(texture, Rect2(-size * 0.5, size), false, color))


# A draw at `z` (a higher one further back; those of one z in the layout's order).
var _order := 0


func _add(z: float, call: Callable) -> void:
	_draws.append([-z * Z_ORDER + _order, call])
	_order += 1


# A size property (BitmapRect, Rect): [w, h, horizontal align, vertical align,
# unit] as a rectangle around the element's origin.
func _rect(node: Dictionary, keyword: String, screen: Vector2) -> Rect2:
	var p := _prop(node, keyword)
	if p.is_empty():
		return Rect2(0, 0, 0, 0)
	var v: Array = p["values"]
	var s := Vector2(float(v[0]) * ASPECT * screen.y, float(v[1]) * screen.y)
	var origin := Vector2.ZERO
	var horizontal := str(v[2]) if v.size() > 2 else "Left"
	var vertical := str(v[3]) if v.size() > 3 else "Top"
	origin.x = -s.x * 0.5 if horizontal == "Center" else (-s.x if horizontal == "Right" else 0.0)
	origin.y = -s.y * 0.5 if vertical == "Center" else (-s.y if vertical == "Bottom" else 0.0)
	return Rect2(origin, s)


# --- data -------------------------------------------------------------------

# An element's property by its keyword (the first of that keyword among its
# children that has none of its own), {} if it has none. Looked up from a
# table of them kept on the element: the whole layout is gone through every
# frame, a dozen of these an element.
const PROPS := "(props)"
const NO_PROP := {}


func _prop(node: Dictionary, keyword: String) -> Dictionary:
	var props: Variant = node.get(PROPS)
	if props == null:
		if node.is_empty():
			return NO_PROP
		if node.is_read_only():  # (nowhere to keep the table)
			for child: Dictionary in node.get("children", []):
				if child["keyword"] == keyword and not child.has("children"):
					return child
			return NO_PROP
		props = {}
		for child: Dictionary in node.get("children", []):
			if not child.has("children") and not props.has(child["keyword"]):
				props[child["keyword"]] = child
		node[PROPS] = props
	return props.get(keyword, NO_PROP)


# An element anywhere in a tree, by name.
func _find(nodes: Array, name: String) -> Dictionary:
	for node: Dictionary in nodes:
		if str(node.get("text", "")) == name and node.has("children"):
			return node
		var found := _find(node.get("children", []), name)
		if not found.is_empty():
			return found
	return {}


func _child(node: Dictionary, keyword: String) -> Dictionary:
	for child: Dictionary in node.get("children", []):
		if child["keyword"] == keyword:
			return child
	return {}


func _value(node: Dictionary, keyword: String, index: int, fallback: Variant) -> Variant:
	var p := _prop(node, keyword)
	if p.is_empty() or p.get("values", []).size() <= index:
		return fallback
	var v: Variant = p["values"][index]
	return v if v is float or v is int else fallback


func _number_event(node: Dictionary, keyword: String, fallback: Variant) -> float:
	var p := _prop(node, keyword)
	if not p.is_empty():
		var value: Variant = bindings.get(str(p["text"]))
		if value is float or value is int:
			return float(value)
	return float(fallback)


func _texture(name: String) -> Texture2D:
	return art.texture(name)


# A HUD model flattened to 2D: Battlefront's models are flat in x, y (y up,
# as exported: Battlefront's space is the game's).
func _mesh(name: String) -> Dictionary:
	if name == "":
		return {}
	var key := name.to_lower()
	if _meshes.has(key):
		return _meshes[key]
	_meshes[key] = {}
	if key.ends_with(".gltf"):
		_meshes[key] = _weapon_profile(name)
		return _meshes[key]
	var path := _dir.path_join("models").path_join(key + ".gltf")
	if not FileAccess.file_exists(path):
		return {}
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(path, state) != OK:
		return {}
	var scene := document.generate_scene(state)
	var instance := scene.find_children("*", "MeshInstance3D", true, false)
	if instance.is_empty():
		scene.free()
		return {}
	var source: Mesh = (instance[0] as MeshInstance3D).mesh
	var mesh := ArrayMesh.new()
	var texture: Texture2D = null
	for surface in source.get_surface_count():
		var arrays := source.surface_get_arrays(surface)
		var flat := PackedVector2Array()
		for v: Vector3 in arrays[Mesh.ARRAY_VERTEX]:
			flat.append(Vector2(v.x, -v.y))
		var out := []
		out.resize(Mesh.ARRAY_MAX)
		out[Mesh.ARRAY_VERTEX] = flat
		out[Mesh.ARRAY_TEX_UV] = arrays[Mesh.ARRAY_TEX_UV]
		out[Mesh.ARRAY_INDEX] = arrays[Mesh.ARRAY_INDEX]
		if arrays[Mesh.ARRAY_COLOR] != null:
			out[Mesh.ARRAY_COLOR] = arrays[Mesh.ARRAY_COLOR]  # the models' shading and fades
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, out)
		var material := source.surface_get_material(surface) as BaseMaterial3D
		if texture == null and material != null:
			texture = material.albedo_texture
	scene.free()
	_meshes[key] = {"mesh": mesh, "texture": texture}
	return _meshes[key]


# A held weapon's model (imported_assets/-relative glTF, as a WeaponDef's) in
# the weapon panel, as Battlefront shows its weapons' own models there: seen
# from its right side, barrel to the right, flattened (its far side's
# triangles drawn first), centered on its bounds, in meters as HUD models
# are in their units.
func _weapon_profile(path: String) -> Dictionary:
	var full := "res://imported_assets/" + path
	if not FileAccess.file_exists(full):
		return {}
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(ProjectSettings.globalize_path(full), state) != OK:
		return {}
	var scene := document.generate_scene(state)
	var mesh := ArrayMesh.new()
	var texture: Texture2D = null
	var bounds := Rect2()
	var first := true
	var surfaces: Array[Dictionary] = []
	for instance: Node in scene.find_children("*", "MeshInstance3D", true, false):
		var source: Mesh = (instance as MeshInstance3D).mesh
		var to_scene := (instance as Node3D).transform  # under the weapon's root
		for surface in source.get_surface_count():
			var arrays := source.surface_get_arrays(surface)
			var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var flat := PackedVector2Array()
			var depth := PackedFloat32Array()
			for v: Vector3 in verts:
				var p := to_scene * v
				var point := Vector2(p.z, -p.y)
				flat.append(point)
				depth.append(p.x)
				bounds = Rect2(point, Vector2.ZERO) if first else bounds.expand(point)
				first = false
			var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
			if indices.is_empty():
				indices.resize(verts.size())
				for i in verts.size():
					indices[i] = i
			# The far side (+x: a model's right is -x) first, the near side over it.
			var order: Array[Vector2] = []
			for t in range(0, indices.size() - 2, 3):
				order.append(Vector2((depth[indices[t]] + depth[indices[t + 1]] + depth[indices[t + 2]]) / 3.0, t))
			order.sort_custom(func(a: Vector2, b: Vector2) -> bool: return a.x > b.x)
			var sorted := PackedInt32Array()
			for o in order:
				var t := int(o.y)
				sorted.append_array([indices[t], indices[t + 1], indices[t + 2]])
			surfaces.append({"flat": flat, "uv": arrays[Mesh.ARRAY_TEX_UV], "index": sorted})
			var material := source.surface_get_material(surface) as BaseMaterial3D
			if texture == null and material != null:
				texture = material.albedo_texture
	scene.free()
	if surfaces.is_empty():
		return {}
	# Every weapon as wide in its panel (WEAPON_PROFILE_WIDTH HUD units before
	# the panel's own scale), a pistol as a rifle, as Battlefront's own
	# weapon meshes fill theirs; one as tall as it's wide (a grenade) no
	# taller than WEAPON_PROFILE_HEIGHT.
	var center := bounds.get_center()
	var fit := minf(WEAPON_PROFILE_WIDTH / maxf(0.01, bounds.size.x),
			WEAPON_PROFILE_HEIGHT / maxf(0.01, bounds.size.y))
	for s: Dictionary in surfaces:
		var flat: PackedVector2Array = s["flat"]
		for i in flat.size():
			flat[i] = (flat[i] - center) * fit
		var out := []
		out.resize(Mesh.ARRAY_MAX)
		out[Mesh.ARRAY_VERTEX] = flat
		out[Mesh.ARRAY_TEX_UV] = s["uv"]
		out[Mesh.ARRAY_INDEX] = s["index"]
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, out)
	return {"mesh": mesh, "texture": texture}


func _collect_tables(node: Dictionary) -> void:
	if node["keyword"] == COLOR_TABLE:
		var entries: Array = []
		var input := ""
		var output := ""
		for child: Dictionary in node.get("children", []):
			var v: Array = child.get("values", [])
			if child["keyword"] == TABLE_ENTRY and v.size() >= 4:
				entries.append([float(v[0]), Color8(int(v[1]), int(v[2]), int(v[3]))])
			elif child["keyword"] == TABLE_INPUT:
				input = str(child["text"])
			elif child["keyword"] == TABLE_OUTPUT:
				output = str(child["text"])
		if not entries.is_empty() and input != "" and output != "":
			_tables.append({"input": input, "output": output, "entries": entries})
	for child: Dictionary in node.get("children", []):
		_collect_tables(child)
