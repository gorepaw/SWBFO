# Stage 12: the specialist kit on the HUD, in Battlefront II's style. Along
# the bottom, the active loadout's abilities (their keys, their cooldowns);
# at the top right, the buffs and debuffs on you in a row left of the radar; to the left
# of the bar your fielded
# companion (clear of the status bars); in the middle a channel's progress (sampling). Draws
# only: SpecialistUI sets what it shows and handles the keys.
extends "res://ui/bf2_screen.gd"

const AbilityIcons = preload("res://ui/ability_icons.gd")
const EffectIcons = preload("res://ui/effect_icons.gd")

const SLOT := 40.0          # units, a slot's side
const ICON := 29.0          # ... and its icon's
const GAP := 3.0
const READY := Color(0.55, 0.85, 1.0)
const COOLING := Color(0.05, 0.06, 0.09, 0.72)
const BUFF := Color(0.4, 0.85, 0.55)
const DEBUFF := Color(1.0, 0.4, 0.35)
const AIMED := Color(0.45, 1.0, 0.55)  # an ally ability's target in reach
const PAINTED := 35.0  # a Galaxies icon's side (units): most of the slot, as in Galaxies' toolbar
# The companion's frame, left of the bar: its size, and how far from the
# screen's left it may start (Bf2Hud's shield/health/stamina panel ends about
# 166 units in, at 16:9 and 4:3 alike: a clear gap past it).
# The frame every HUD panel is drawn in (the loadout box, the quest tracker): see-through, no fill under it.
const PANEL_STYLE := "border_3_pieces"
const PET_W := 160.0   # (a frame's width where there's no health bar to match)
const PET_LEFT := 14.0  # ... and where it starts
const PET_GAP := 4.0    # between stacked frames
const PET_CLEAR := 6.0  # over the weapon names
# ... and while the resource scanner is out (bug report 149): smaller, its
# name and health only, at PET_LEFT on the bottom, so the scanner's panels
# can sit low beside it.
const PET_W_SMALL := 112.0
const PET_H_SMALL := 26.0
# Where the HUD's radar sits (Bf2Hud, by eye at 16:9 and 4:3): its center a
# share of the screen's width from the left, its edge a share of the height
# from that; the effects' rows start left of it, and pills that would pass
# EFFECTS_BOTTOM are drawn on one line each.
const MAP_CENTER_X := 0.918
const MAP_EDGE := 0.125
const EFFECTS_BOTTOM := 0.24
const EFFECT_MIN_W := 108.0  # units: a pill's narrowest before a row wraps (five fit a row at 16:9)
const EFFECT_GAP := 4.0      # between pills, and between rows
const EFFECT_CLEAR := 6.0    # from what a row keeps clear of
const NAME_LINE := 12.0      # a wrapped name's line, a change's line
const PART_LINE := 13.0
# The channel's progress bar (bug report 205: it sat just under the middle of
# the screen, over the character): its size, and where it stands, low in the
# middle, its name over it and its share under it, the whole of them ending
# CHANNEL_CLEAR above whatever the bottom HUD takes (the slots and their "You"
# label, "Press E" bar, or the scanner's panels).
const CHANNEL_W := 260.0
const CHANNEL_H := 14.0
const CHANNEL_NAME_ABOVE := 26.0   # the name's top, over the bar's
const CHANNEL_STATUS_BELOW := 8.0  # the share's top, under the bar's bottom
const CHANNEL_CLEAR := 6.0
const AIM_LABEL_RISE := 14.0       # an ally ability's label's top, over its slot
const PROMPT_BAR_TOP := 92.0       # the hub's "Press E" bar's top, over the screen's bottom (hub_hud._paint_tooltip)

# Set by SpecialistUI before each redraw:
# [{key, id, name, cooldown, total, where, aim}]; at most ten. `aim`, on an
# ability cast on an ally: whom it would reach now, {label, tone} (tone "ally"
# aimed at one in reach, "self" no one aimed at, "far" one out of its reach).
var slots: Array = []
# The ally the crosshair is on while an ally ability is on the bar: where they
# are on screen, {at, name, health (0..1), down}; empty: none.
var ally_mark := {}
var effects: Array = []      # [{name, remaining, debuff, id, flags, modifiers, heal_per_second, damage_per_second, damage_type}]
var companion := {}          # {name, health, max_health, mode, cooldown}; empty: none
var companion2 := {}         # a second, stacked over it (The Pack, a Droid Commander); empty: none
# Where the player's own status stack is (Bf2Hud.stat_stack, pixels: the health bar's x and width, from the top
# of the weapon names to its bottom); the companions' frames stand over it. Empty: no HUD, bottom left.
var status_stack := Rect2()
var channel := {}            # {name, progress (0..1)}; empty: none
var hint := ""               # e.g. "Aim at an ally: Z heals" (the last ability used, or a target prompt)
var performing := false
var prompt_up := false       # the hub's "Press E to ..." bar (hub_hud's tooltip, size.y - 92u, 26u tall) is up
# The resource scanner is out (bug report 149): the slots aren't drawn and the
# companion's frame is small at the left, the scanner's panels taking the
# bottom middle. `cover_top`: where those panels begin (pixels; 0: not
# drawn), the hints and "Performing" going over them (and over the "Press E"
# bar, which then sits just above them).
var scanning := false
var cover_top := 0.0
var pet_rect := Rect2()      # the companions' frames as last drawn, together (pixels); empty: none
var pet_rects: Array[Rect2] = []  # ... each one, the first at the bottom
var channel_rect := Rect2()  # the channel's name, bar and share as last drawn (pixels); empty: none
var effect_rects: Array[Rect2] = []  # the effects' pills as last drawn (pixels)
var effects_compact := false  # ... drawn on one line each, names only (too many rows at full height)
# What the effects' rows stay right of (the status panel, the left rail, the
# queue, a city battle's panel, a match's team counts) and left of (the quest
# tracker, the FPS readout): pixels. HubHud.keep_clear and game_session.
var keep_left: Array[Rect2] = []
var keep_right: Array[Rect2] = []
var effects_cover := 0.0  # pixels: how far down pills reach into the top middle (0: none), for what's there


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	# (The mouse goes through it everywhere but the effects' pills while the
	# cursor is free: one under it says what it does. _has_point.)
	mouse_filter = Control.MOUSE_FILTER_STOP
	focus_mode = Control.FOCUS_NONE
	click_cue = &""


func _has_point(point: Vector2) -> bool:
	if Input.mouse_mode == Input.MOUSE_MODE_CAPTURED:
		return false
	for r in effect_rects:
		if r.has_point(point):
			return true
	return false


func _notification(what: int) -> void:
	if what == NOTIFICATION_MOUSE_EXIT and _hover != "":
		_hover = ""
		queue_redraw()


func _paint() -> void:
	var bottom := size.y - 5 * u  # (it was 18: low enough to clear the prompts and popups over it)
	var shown: Array = [] if scanning else slots
	var width := shown.size() * (SLOT + GAP) * u - GAP * u
	var x0 := (size.x - width) * 0.5
	# (The companions' frames stand at the left over the player's status bars: see below.)
	var top := bottom - SLOT * u
	var skin: Variant = art.skin() if art != null else null  # (the Galaxies UI skin: its toolbar's slots)
	for i in shown.size():
		var s: Dictionary = shown[i]
		var rect := Rect2(x0 + i * (SLOT + GAP) * u, top, SLOT * u, SLOT * u)
		if skin != null:
			skin.draw_toolbar_slot(self, rect)
		else:
			draw_rect(rect, ui(Color(0.06, 0.08, 0.12, 0.8)))
			frame(rect, "border_popup")
		var name := str(s.get("name", ""))
		var id := str(s.get("id", ""))
		var icon := AbilityIcons.texture(id)
		if icon != null:
			# Its icon alone, in the middle of the slot (the key in its corner):
			# Galaxies' in its own colors, a drawn one tinted.
			var painted := AbilityIcons.painted(id)
			var side := (PAINTED if painted else ICON) * u
			draw_texture_rect(icon, Rect2(rect.get_center() - Vector2(side, side) * 0.5, Vector2(side, side)), false,
					Color.WHITE if painted else READY)
		else:
			# (None drawn for it yet: its initials, as big.)
			var initials := ""
			for word in name.split(" ", false):
				initials += word.left(1).to_upper()
			text("gamefont_medium", initials.left(2), Vector2(rect.get_center().x,
					rect.get_center().y - art.line_height("gamefont_medium", u) * 0.5), "Center", READY)
		var cd := float(s.get("cooldown", 0.0))
		var total := maxf(0.001, float(s.get("total", 1.0)))
		if cd > 0.05:
			var share := clampf(cd / total, 0.0, 1.0)
			var shade := rect.grow(-2.0 * u) if skin != null else rect  # (inside Galaxies' rounded rim)
			draw_rect(Rect2(shade.position.x, shade.position.y + shade.size.y * (1.0 - share), shade.size.x, shade.size.y * share),
					ui(COOLING))
			text("gamefont_small", "%d" % ceili(cd), Vector2(rect.get_center().x,
					rect.get_center().y - art.line_height("gamefont_small", u) * 0.5), "Center", TEXT)
		text("gamefont_tiny", str(s.get("key", "")), Vector2(rect.position.x + 3 * u, rect.end.y - 13 * u), "Left", ACCENT, 0.8)
		# An ally ability: whom the key would reach now, just over its slot.
		var aim: Dictionary = s.get("aim", {})
		if not aim.is_empty():
			var tone := str(aim.get("tone", "self"))
			var color: Color = AIMED if tone == "ally" else DEBUFF if tone == "far" else DIM
			var label := fit_text("gamefont_tiny", str(aim.get("label", "")), rect.size.x + GAP * u, 0.8)
			text("gamefont_tiny", label, Vector2(rect.get_center().x, rect.position.y - 14 * u), "Center", color, 0.8)
			if tone == "ally" and skin != null:
				skin.draw_toolbar_mark(self, rect, AIMED)
			elif tone == "ally":
				draw_rect(rect, ui(AIMED), false, maxf(1.0, 1.5 * u))
	_paint_ally_mark()
	# Effects, at the top right: pills side by side in a row leftward from the
	# radar (MAP_CENTER_X/MAP_EDGE), wrapping to a further row where they run
	# out of room (bug report 351: a column of them ran down over the quest
	# tracker). Clear of what's in keep_left and keep_right.
	# Debuffs first, nearest the radar: the ones to act on.
	var listed := effects.filter(func(e: Dictionary) -> bool: return EffectIcons.is_debuff(e, EffectIcons.describe(e))) \
			+ effects.filter(func(e: Dictionary) -> bool: return not EffectIcons.is_debuff(e, EffectIcons.describe(e)))
	effects_compact = false
	var pills := _layout_effects(listed)
	if pills.any(func(p: Dictionary) -> bool: return (p["rect"] as Rect2).end.y > size.y * EFFECTS_BOTTOM):
		# Too many for their full height: every pill on one line, its name
		# alone (request 295); what each does is told in its tooltip.
		effects_compact = true
		pills = _layout_effects(listed)
	effect_rects.clear()
	effects_cover = 0.0
	for i in pills.size():
		var e: Dictionary = listed[i]
		var pill: Rect2 = pills[i]["rect"]
		var described := EffectIcons.describe(e)
		effect_rects.append(pill)
		if pill.position.x < size.x * 0.6 and pill.position.y < size.y * 0.07:
			effects_cover = maxf(effects_cover, pill.end.y)
		region(pill, "effect:%d" % i)
		var tone: Color = DEBUFF if EffectIcons.is_debuff(e, described) else BUFF
		if skin != null:
			skin.draw_effect_pill(self, pill, tone)
		else:
			draw_rect(pill, Color(tone.r * 0.2, tone.g * 0.2, tone.b * 0.2, 0.8))
			draw_rect(pill, tone, false, 1.0)
		var lead := EffectIcons.texture(EffectIcons.lead_icon(e, described))
		if lead != null:
			draw_texture_rect(lead, Rect2(pill.position.x + 5 * u, pill.position.y + 2.5 * u, 13 * u, 13 * u), false, tone)
		var y := pill.position.y + 2 * u
		for line: String in pills[i]["name"]:
			text("gamefont_tiny", line, Vector2(pill.position.x + (23 if lead != null else 7) * u, y), "Left", tone, 0.9)
			y += NAME_LINE * u
		y += 3 * u
		for row: Array in pills[i]["parts"]:
			_paint_effect_parts(row, Vector2(pill.position.x + 7 * u, y))
			y += PART_LINE * u
	if _hover.begins_with("effect:") and Input.mouse_mode != Input.MOUSE_MODE_CAPTURED:
		var at := int(_hover.substr(7))
		if at < listed.size() and at < effect_rects.size():
			_paint_effect_tip(listed[at], effect_rects[at])
	# "Performing" just over the bar, or over the "Press E to ..." bar when
	# that's up (it sits where this would).
	var perform_y := size.y - 120 * u if prompt_up else top - 30 * u
	var hint_base := top - 48 * u
	if scanning and cover_top > 0.0:
		# Over the scanner's panels instead (and the "Press E" bar over them).
		var ceiling := cover_top - (32 * u if prompt_up else 0.0)
		perform_y = ceiling - 30 * u
		hint_base = ceiling - 22 * u
	# A channel's bar stands low in the middle, just over the slots (and their
	# "You" label), the "Press E" bar or the scanner's panels, whichever is
	# highest; the hints go over it.
	channel_rect = Rect2()
	var channel_bar := Rect2()
	if not channel.is_empty():
		var status_h: float = art.line_height("gamefont_tiny", u)
		var below := (CHANNEL_H + CHANNEL_STATUS_BELOW) * u + status_h  # the bar's top to the share's end
		var channel_floor := top - (AIM_LABEL_RISE + CHANNEL_CLEAR) * u
		if scanning and cover_top > 0.0:
			channel_floor = cover_top - (32 * u + CHANNEL_CLEAR * u if prompt_up else CHANNEL_CLEAR * u)
		elif prompt_up:
			channel_floor = minf(channel_floor, size.y - (PROMPT_BAR_TOP + CHANNEL_CLEAR) * u)
		channel_bar = Rect2(size.x * 0.5 - CHANNEL_W * 0.5 * u, channel_floor - below, CHANNEL_W * u, CHANNEL_H * u)
		var channel_top := channel_bar.position.y - CHANNEL_NAME_ABOVE * u
		channel_rect = Rect2(channel_bar.position.x - 4 * u, channel_top, channel_bar.size.x + 8 * u, channel_floor - channel_top)
		perform_y = minf(perform_y, channel_top - 24 * u)
		hint_base = minf(hint_base, channel_top - 18 * u)
	if performing:
		text("gamefont_small", "Performing", Vector2(size.x * 0.5, perform_y), "Center", ACCENT)
	# Fielded companions (two with The Pack), at the left over the player's status stack: the weapon names, panels
	# and health bars (bug report 256). As wide as the health bar, the first just over the weapon names and the
	# second over it; small while the resource scanner is out. With no HUD stack to stand over, at the bottom left.
	pet_rect = Rect2()
	pet_rects.clear()
	var pets: Array[Dictionary] = []
	for c: Dictionary in [companion, companion2]:
		if not c.is_empty():
			pets.append(c)
	var stacked := status_stack.has_area()
	var stack_x := status_stack.position.x if stacked else PET_LEFT * u
	var stack_w := status_stack.size.x if stacked else PET_W * u
	var stack_y := (status_stack.position.y if stacked else bottom) - PET_CLEAR * u
	for pet: Dictionary in pets:
		var box_h := (PET_H_SMALL if scanning else SLOT) * u
		var box := Rect2(stack_x, stack_y - box_h, (PET_W_SMALL * u) if scanning else stack_w, box_h)
		stack_y = box.position.y - PET_GAP * u
		pet_rects.append(box)
		pet_rect = box if not pet_rect.has_area() else pet_rect.merge(box)
		frame(box, PANEL_STYLE)  # the loadout box's and the quest tracker's translucent grey, not "border_popup"'s black (bug report 253)
		var cooldown := float(pet.get("cooldown", 0.0))
		var inner := box.size.x - 14 * u
		if str(pet.get("name", "")) != "":
			var name_scale := 0.8 if scanning else 0.9
			text("gamefont_tiny", fit_text("gamefont_tiny", str(pet["name"]), inner, name_scale),
					Vector2(box.position.x + 7 * u, box.position.y + 3 * u), "Left", TEXT, name_scale)
			var hp := clampf(float(pet.get("health", 0.0)) / maxf(1.0, float(pet.get("max_health", 1.0))), 0.0, 1.0)
			var bar := Rect2(box.position.x + 7 * u, box.position.y + 16 * u, inner, 4 * u) if scanning \
					else Rect2(box.position.x + 7 * u, box.position.y + 18 * u, inner, 5 * u)
			draw_rect(bar, ui(Color(0.2, 0.05, 0.05, 0.9)))
			draw_rect(Rect2(bar.position, Vector2(bar.size.x * hp, bar.size.y)), ui(Color(0.35, 0.9, 0.4)))
			if not scanning:
				text("gamefont_tiny", fit_text("gamefont_tiny", str(pet.get("mode", "")), inner, 0.75),
						Vector2(box.position.x + 7 * u, box.position.y + 25 * u), "Left", DIM, 0.75)
		elif cooldown > 0:
			var wait_scale := 0.75 if scanning else 0.85
			text("gamefont_tiny", fit_text("gamefont_tiny", "Companion recovering %ds" % ceili(cooldown), inner, wait_scale),
					Vector2(box.position.x + 7 * u, box.position.y + (7 if scanning else 13) * u), "Left", DIM, wait_scale)
	# A channel, in the middle: a progress bar filling left to right, the
	# share done and the seconds left beside it.
	if not channel.is_empty():
		var done := clampf(float(channel.get("progress", 0.0)), 0.0, 1.0)
		var bar := channel_bar
		frame(bar.grow(4 * u), PANEL_STYLE)  # (not "border_popup"'s black: bug report 255)
		draw_rect(bar, ui(BAR_TRACK))
		var fill := Rect2(bar.position, Vector2(bar.size.x * done, bar.size.y))
		if fill.size.x > 0.0:
			draw_rect(fill, READY.darkened(0.35))
			draw_rect(Rect2(fill.position, Vector2(fill.size.x, fill.size.y * 0.45)), ui(READY))  # its lit top
			draw_rect(Rect2(fill.end.x - 2 * u, fill.position.y, 2 * u, fill.size.y), Color.WHITE)  # its leading edge
		for i in range(1, 10):  # tenths
			var tick_x := bar.position.x + bar.size.x * i / 10.0
			draw_line(Vector2(tick_x, bar.end.y - 4 * u), Vector2(tick_x, bar.end.y), ui(Color(0, 0, 0, 0.5)), 1.0)
		text("gamefont_small", str(channel.get("name", "")), Vector2(size.x * 0.5, bar.position.y - CHANNEL_NAME_ABOVE * u), "Center", TEXT)
		var status := "%d%%" % int(round(done * 100.0))
		if channel.has("left"):
			status += "   %.1fs" % float(channel["left"])
		text("gamefont_tiny", status, Vector2(size.x * 0.5, bar.end.y + CHANNEL_STATUS_BELOW * u), "Center", DIM)
	if hint != "":
		var hint_y := minf(hint_base, perform_y - 24 * u) if performing else hint_base
		text("gamefont_tiny", hint, Vector2(size.x * 0.5, hint_y), "Center", DIM)


# An effect's words: its name, and the time left on it ("" for a medal's
# bonus, which lasts the life: awards.h award_effect_seconds).
func _effect_words(e: Dictionary) -> PackedStringArray:
	var left := float(e.get("remaining", 0.0))
	return PackedStringArray([str(e.get("name", "")), "" if left > 86400.0 else "%ds" % ceili(left)])


# A pill's lead: the room left of its name for the condition's icon.
func _effect_lead(e: Dictionary) -> float:
	return (23.0 if EffectIcons.texture(EffectIcons.lead_icon(e, EffectIcons.describe(e))) != null else 7.0) * u


# A pill's width with nothing wrapped.
func _effect_width(e: Dictionary) -> float:
	var words := _effect_words(e)
	var label := (words[0] + " " + words[1]).strip_edges()
	var w: float = art.text_width("gamefont_tiny", label, u * 0.9) + _effect_lead(e) + 7 * u
	if not effects_compact:
		w = maxf(w, _effect_parts_width(EffectIcons.describe(e)) + 14 * u)
	return w


# A pill `width` wide: its name's lines (wrapped, the time kept whole; one,
# the name cut, when compact), its changes' rows, and its height.
func _effect_content(e: Dictionary, width: float) -> Dictionary:
	var words := _effect_words(e)
	var name_w := width - _effect_lead(e) - 7 * u + 0.5
	var names := PackedStringArray()
	if effects_compact:
		var time := "" if words[1] == "" else " " + words[1]
		names.append(fit_text("gamefont_tiny", words[0], name_w - art.text_width("gamefont_tiny", time, u * 0.9), 0.9) + time)
	else:
		for line in wrap_lines("gamefont_tiny", (words[0] + " " + words[1]).strip_edges(), name_w, 0.9):
			names.append(fit_text("gamefont_tiny", line, name_w, 0.9))
	var rows: Array = []
	var parts := [] if effects_compact else EffectIcons.describe(e)
	var inner := width - 14 * u + 0.5
	if not parts.is_empty() and _effect_parts_width(parts) <= inner:
		rows.append(parts)
	else:
		# One change a row, its words wrapped beside its icon.
		var words_w := inner - (PART_ICON + 2.0) * u
		for p: Dictionary in parts:
			var first := true
			for line in wrap_lines("gamefont_tiny", str(p["text"]), words_w, PART_SCALE):
				rows.append([{"icon": str(p["icon"]) if first else "", "good": p.get("good", true),
						"text": fit_text("gamefont_tiny", line, words_w, PART_SCALE)}])
				first = false
	var height := (18.0 + (names.size() - 1) * NAME_LINE + rows.size() * PART_LINE) * u
	return {"name": names, "parts": rows, "height": height}


# The room a row of pills `height` tall at `y` has: (left, right), pixels.
func _effect_span(y: float, height: float, from_right: float) -> Vector2:
	var right := from_right
	for r in keep_right:
		if r.position.y < y + height and r.end.y > y:
			right = minf(right, r.position.x - EFFECT_CLEAR * u)
	var left := EFFECT_CLEAR * u
	for r in keep_left:
		if r.position.y < y + height and r.end.y > y and r.position.x < right:
			left = maxf(left, r.end.x + EFFECT_CLEAR * u)
	return Vector2(left, right)


# Where each of `listed`'s pills goes, in order: [{rect, name, parts}]. Rows
# run leftward from the radar; a row takes as many as fit at EFFECT_MIN_W or
# their own width, the widest narrowed (their words wrapping) to fit.
func _layout_effects(listed: Array) -> Array:
	var map_f: float = Bf2Art.ui_factor_at(size.y)  # (the radar's scaled about the screen's right edge: Bf2Hud)
	var col_right := size.x - (size.x * (1.0 - MAP_CENTER_X) + size.y * MAP_EDGE) * map_f - EFFECT_CLEAR * u
	var gap := EFFECT_GAP * u
	var narrowest := EFFECT_MIN_W * u
	var out: Array = []
	var y := 10 * u
	var i := 0
	var tall := 31.0 * u  # (the row's height, as far as it's known)
	var tries := 0
	while i < listed.size():
		var span := _effect_span(y, tall, col_right)
		var room := span.y - span.x
		if room < narrowest and y < size.y * 0.5:
			y += 8 * u
			continue
		room = maxf(room, narrowest)
		var naturals: Array = []
		var least := -gap
		while i + naturals.size() < listed.size():
			var w := _effect_width(listed[i + naturals.size()])
			if not naturals.is_empty() and least + gap + minf(w, narrowest) > room:
				break
			least += gap + minf(w, narrowest)
			naturals.append(w)
		# The widest a pill may be for the row to fit.
		var sorted := naturals.duplicate()
		sorted.sort()
		var left_room := room - gap * (naturals.size() - 1)
		var cap := left_room
		for k in sorted.size():
			var share := left_room / (sorted.size() - k)
			if float(sorted[k]) > share:
				cap = share
				break
			left_room -= float(sorted[k])
		var row: Array = []
		var height := 0.0
		for k in naturals.size():
			var content := _effect_content(listed[i + k], minf(float(naturals[k]), cap))
			content["width"] = minf(float(naturals[k]), cap)
			height = maxf(height, float(content["height"]))
			row.append(content)
		if height > tall + 0.5 and tries < 3:
			tall = height  # (taller than looked for: its room may be less)
			tries += 1
			continue
		var x := span.y
		for content: Dictionary in row:
			var w := float(content["width"])
			out.append({"rect": Rect2(x - w, y, w, height), "name": content["name"], "parts": content["parts"]})
			x -= w + gap
		y += height + gap
		i += row.size()
		tall = 31.0 * u
		tries = 0
	return out


# An effect's changes in a row (EffectIcons.describe): each its icon, tinted
# green for good and red for bad, and its words.
const PART_ICON := 10.0
const PART_GAP := 7.0
const PART_SCALE := 0.75


# An effect's pill under the cursor: its name and, a line each, what it does.
func _paint_effect_tip(e: Dictionary, pill: Rect2) -> void:
	var parts := EffectIcons.describe(e)
	var tone: Color = DEBUFF if EffectIcons.is_debuff(e, parts) else BUFF
	var title := str(e.get("name", ""))
	var w: float = art.text_width("gamefont_small", title, u)
	for p: Dictionary in parts:
		w = maxf(w, art.text_width("gamefont_tiny", str(p["text"]), u))
	var lh: float = art.line_height("gamefont_tiny", u) + 2 * u
	var tip := Rect2(Vector2(pill.end.x - w - 24 * u, pill.end.y + 6 * u), Vector2(w + 24 * u, (26 + 4) * u + parts.size() * lh))
	tip.position.x = maxf(4 * u, tip.position.x)
	if tip.end.y > size.y:
		tip.position.y = pill.position.y - 6 * u - tip.size.y
	draw_rect(tip, ui(Color(0.04, 0.05, 0.07, 0.92)))
	frame(tip)
	text("gamefont_small", title, tip.position + Vector2(12, 5) * u, "Left", tone)
	var y := tip.position.y + 24 * u
	for p: Dictionary in parts:
		text("gamefont_tiny", str(p["text"]), Vector2(tip.position.x + 12 * u, y), "Left",
				(BUFF if bool(p.get("good", true)) else DEBUFF).lerp(TEXT, 0.35))
		y += lh


func _effect_parts_width(parts: Array) -> float:
	var w := 0.0
	for p: Dictionary in parts:
		w += (PART_ICON + 2.0) * u + art.text_width("gamefont_tiny", str(p["text"]), u * PART_SCALE) + PART_GAP * u
	return maxf(0.0, w - PART_GAP * u)


func _paint_effect_parts(parts: Array, at: Vector2) -> void:
	var x := at.x
	for p: Dictionary in parts:
		var color: Color = BUFF if bool(p.get("good", true)) else DEBUFF
		var icon := EffectIcons.texture(str(p["icon"])) if str(p["icon"]) != "" else null
		if icon != null:
			draw_texture_rect(icon, Rect2(x, at.y + 0.5 * u, PART_ICON * u, PART_ICON * u), false, color)
		x += (PART_ICON + 2.0) * u
		var words := str(p["text"])
		text("gamefont_tiny", words, Vector2(x, at.y), "Left", color.lerp(TEXT, 0.35), PART_SCALE)
		x += art.text_width("gamefont_tiny", words, u * PART_SCALE) + PART_GAP * u


# Over the ally the crosshair is on (an ally ability's target): corner
# brackets round them, their name over and their health under, so a Doctor
# sees whom the key will reach and how hurt they are.
func _paint_ally_mark() -> void:
	if ally_mark.is_empty():
		return
	var at: Vector2 = ally_mark.get("at", Vector2.ZERO)
	var half := 16.0 * u
	var arm := 7.0 * u
	var width := maxf(1.0, 2.0 * u)
	var skin: Variant = art.skin() if art != null else null
	if skin != null:
		skin.draw_toolbar_mark(self, Rect2(at - Vector2(half, half), Vector2(half, half) * 2.0), AIMED)
	else:
		for corner: Vector2 in [Vector2(-1, -1), Vector2(1, -1), Vector2(-1, 1), Vector2(1, 1)]:
			var c := at + corner * half
			draw_line(c, c - Vector2(corner.x * arm, 0), ui(AIMED), width)
			draw_line(c, c - Vector2(0, corner.y * arm), ui(AIMED), width)
	var name := str(ally_mark.get("name", ""))
	if bool(ally_mark.get("down", false)):
		name += " (down)"
	text("gamefont_tiny", name, Vector2(at.x, at.y - half - 16 * u), "Center", AIMED, 0.9)
	var health := clampf(float(ally_mark.get("health", 1.0)), 0.0, 1.0)
	var bar := Rect2(at.x - half, at.y + half + 4 * u, half * 2.0, 4 * u)
	if skin != null:
		skin.draw_ham_bar(self, bar.grow_individual(0, 0, 0, u), "health", health)
		return
	draw_rect(bar, ui(Color(0.2, 0.05, 0.05, 0.9)))
	draw_rect(Rect2(bar.position, Vector2(bar.size.x * health, bar.size.y)), ui(Color(0.35, 0.9, 0.4)))
