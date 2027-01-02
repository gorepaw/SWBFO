# Base for screens in Battlefront II's style (pause, options, scores, spawn):
# a full-window Control that paints itself with Battlefront's art (Bf2Art)
# and turns clicks on the regions it painted into `clicked(id)`. Sizes are
# in units of a 600-pixel-high screen (`u`), as Battlefront's menus were,
# times the player's UI Scale (Bf2Art.unit), unless the window is too narrow
# for what the screen paints (a 4:3 or 5:4 one is 800 or 750 units across,
# and the widest screens are 900-940), or a bigger UI Scale leaves it too
# short for a centered box: then a unit is smaller, so that it fits
# (fit_width, fit_height).
extends Control

signal clicked(id: String)

const Bf2Art = preload("res://ui/bf2_art.gd")
const UiSounds = preload("res://audio/ui_sounds.gd")
const TEXT := Color(0.85, 0.9, 1.0)
const DIM := Color(0.6, 0.66, 0.78)
const ACCENT := Color(1.0, 0.8, 0.35)
# The empty part of a HUD progress bar (a channel, a loadout switch, the scanner, a loot roll's timer):
# translucent dark grey, the "Press E" bar's, never black (bug report 255).
const BAR_TRACK := Color(0.1, 0.1, 0.1, 0.8)
const FIT_MARGIN := 8.0   # units kept clear at either side of a box as wide as the window (fit_width)
# A gambling table placed while dock_left: centered in the room left of the
# chat docked at the right (bug report 402), with at least (DOCK_LEFT +
# DOCK_GAP) / 2 units clear at either side. The docked chat is CHAT_LEAST to
# CHAT_MOST full-height units wide (dock_chat_units) plus CHAT_MARGIN at its
# right: at least DOCK_CHAT in all.
const DOCK_LEFT := 14.0
const DOCK_GAP := 24.0
const DOCK_TABLE := 820.0   # the widest gambling table, in units
const CHAT_LEAST := 180.0
const CHAT_MOST := 330.0    # (ChatPanel.WIDTH)
const CHAT_MARGIN := 14.0
const DOCK_CHAT := CHAT_LEAST + CHAT_MARGIN

var art: RefCounted
var u := 1.0              # pixels per unit (screen height / 600 x the UI Scale, or less where it doesn't fit: fit_width)
var dock_left := false    # placed() boxes beside the chat docked at the right
var _regions: Array = []  # [{rect, id}] painted this frame
var _hover := ""
var _pressed := ""        # held since a press (sliders drag)
var _scrollbars := {}     # first-row property -> {track, shown, total} painted this frame
var _grab := 0.0          # where on a dragged thumb the press landed (pixels from its top)
var click_cue := &"click"  # what a click on a region sounds like (UiSounds; &"": silent)
var _buttons := {}        # button() ids painted this frame: the highlight ticks moving onto one
var _dead_buttons: Array[Rect2] = []  # disabled buttons painted this frame: a click on one is refused
var painted_frames: Array[Rect2] = []  # the frames (panels) painted this frame
var painted_styles: Array[String] = []  # ... and the style each was drawn in (the same order)
var _fits: Array[Vector2] = []  # what fit_width was asked this frame: [units across, full-height units beside]
var _fits_h: Array[float] = []  # what fit_height was asked this frame: units high
var _painting := false
# Every screen: redrawn when the UI skin changes (Settings.apply_ui_skin).
const SKINNED_GROUP := &"ui_skinned"


func _init(shared_art: RefCounted = null) -> void:
	art = shared_art
	add_to_group(SKINNED_GROUP)
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_STOP
	focus_mode = Control.FOCUS_ALL


func _draw() -> void:
	var tall: float = Bf2Art.unit(size.y)
	# At the unit last frame's boxes fit; if this frame's need another (the
	# first frame, or a page as wide as the window replaced by a wider one),
	# it's painted again at that one, so nothing ever shows cut off.
	u = _fitted(tall)
	_paint_pass()
	var fit := _fitted(tall)
	if absf(fit - u) > tall * 1e-4:
		RenderingServer.canvas_item_clear(get_canvas_item())
		u = fit
		_paint_pass()


func _paint_pass() -> void:
	_regions.clear()
	_scrollbars.clear()
	_buttons.clear()
	_dead_buttons.clear()
	painted_frames.clear()
	painted_styles.clear()
	_fits.clear()
	_fits_h.clear()
	if art != null:
		_painting = true
		_paint()
		_painting = false


# Pixels per unit for a window `tall` pixels per unit high: that, or less
# where the window is too narrow for what fit_width was last asked.
func _fitted(tall: float) -> float:
	var fit := tall
	for need: Vector2 in _fits:
		fit = minf(fit, (size.x - need.y * tall) / need.x)
	for high: float in _fits_h:
		fit = minf(fit, size.y / high)
	return maxf(fit, tall * 0.25)


# The screen paints something `w` units across, with FIT_MARGIN units clear
# at either side: in a window narrower than that, units shrink until it fits
# (the whole screen, so its layout holds, only smaller). `beside` is room
# kept at its right in full-height units, for something that doesn't shrink
# with it (the docked chat). centered() and placed() ask it for their boxes;
# a screen laid out from the window's edges asks it itself.
func fit_width(w: float, beside := 0.0) -> void:
	if _painting:
		_fits.append(Vector2(w + 2.0 * FIT_MARGIN, beside))


# The screen paints something `h` units high, with FIT_MARGIN units clear
# above and below (none added with `margins` false: a screen laid out from
# the window's top and bottom, whose `h` has its own): in a window shorter
# than that (a big UI Scale), units shrink until it fits. centered() and
# placed() ask it for their boxes.
func fit_height(h: float, margins := true) -> void:
	if _painting:
		_fits_h.append(h + (2.0 * FIT_MARGIN if margins else 0.0))


# Subclasses paint here, registering clickable regions.
func _paint() -> void:
	pass


# Subclasses react to clicks (and drags on `_pressed`) here.
func _on_click(_id: String, _at: Vector2) -> void:
	pass


func _on_drag(_id: String, _at: Vector2) -> void:
	pass


# The press on region `_id` let go (a slider applies what was dragged to).
func _on_release(_id: String, _at: Vector2) -> void:
	pass


func region(rect: Rect2, id: String) -> void:
	_regions.append({"rect": rect, "id": id})


func button(rect: Rect2, label: String, id: String, selected := false, header := false, enabled := true) -> void:
	var hovered := enabled and _hover == id
	art.draw_button(self, rect, label, selected or hovered, header, "gamefont_small", enabled, hovered)
	if enabled:
		region(rect, id)
		_buttons[id] = true
	else:
		_dead_buttons.append(rect)


# A scroll bar down `track` for a list showing `shown` of `total` rows from
# `property`'s row (the screen's first-row variable, e.g. "_scroll"):
# dragging the thumb, or clicking the trough, sets that variable. Nothing
# when the whole list fits. A track 0 wide takes the default width (8 u),
# ending at its x.
func scrollbar(track: Rect2, property: String, shown: int, total: int) -> void:
	if art == null or shown <= 0 or total <= shown:
		return
	if track.size.x <= 0.0:
		track = Rect2(track.position.x - 8.0 * u, track.position.y, 8.0 * u, track.size.y)
	var first := clampi(int(get(property)), 0, total - shown)
	art.draw_scrollbar(self, track, first, shown, total)
	_scrollbars[property] = {"track": track, "shown": shown, "total": total}
	region(track.grow_individual(3.0 * u, 0, 3.0 * u, 0), "scrollbar:" + property)


# A first-row variable's value for the pointer at `at` on its bar.
func _scroll_drag(property: String, at: Vector2, press: bool) -> void:
	var bar: Dictionary = _scrollbars.get(property, {})
	if bar.is_empty():
		return
	var track: Rect2 = bar["track"]
	var shown: int = bar["shown"]
	var total: int = bar["total"]
	var thumb: Rect2 = Bf2Art.scrollbar_thumb(track, clampi(int(get(property)), 0, total - shown), shown, total)
	if press:
		# On the thumb: drag it from where it was held; on the trough: jump there, held in its middle.
		_grab = at.y - thumb.position.y if thumb.grow(2.0 * u).has_point(at) else thumb.size.y * 0.5
	var travel := track.size.y - thumb.size.y
	var fraction := clampf((at.y - _grab - track.position.y) / travel, 0.0, 1.0) if travel > 0.0 else 0.0
	set(property, roundi(fraction * (total - shown)))
	queue_redraw()


# A colour this screen fills or lines something with, as the UI skin shows
# it (SwgSkin.remap: Battlefront's text colours and steel blues in the
# scheme's); unchanged with Battlefront's look.
func ui(color: Color) -> Color:
	var skin: Variant = art.skin() if art != null else null
	return skin.remap(color) if skin != null else color


func text(font: String, value: String, at: Vector2, align := "Left", color := TEXT, scale := 1.0) -> void:
	art.draw_text(self, font, value, at, u * scale, align, color, true)


# A notice (a screen's feedback line) wrapped to `max_width` pixels (the
# box's width by default), its last line at `at` and the rest above it: a
# long one ran off the screen's edges.
func feedback_text(font: String, value: String, at: Vector2, align := "Center", color := ACCENT,
		max_width := -1.0) -> void:
	var width := max_width if max_width > 0.0 else size.x - 40.0 * u
	if align == "Center":
		width = minf(width, 2.0 * minf(at.x, size.x - at.x) - 16.0 * u)
	else:
		width = minf(width, size.x - at.x - 16.0 * u)
	var lines := wrap_lines(font, value, width)
	var lh: float = art.line_height(font, u) + 2.0 * u
	var y := at.y - (lines.size() - 1) * lh
	for l in lines:
		text(font, l, Vector2(at.x, y), align, color)
		y += lh


# `value` in lines at most `width` pixels wide in `font` (a word longer than
# that on a line of its own).
func wrap_lines(font: String, value: String, width: float, scale := 1.0) -> PackedStringArray:
	var lines := PackedStringArray()
	var line := ""
	for word in value.split(" ", false):
		var candidate := word if line == "" else line + " " + word
		if line != "" and art.text_width(font, candidate, u * scale) > width:
			lines.append(line)
			line = word
		else:
			line = candidate
	if line != "":
		lines.append(line)
	return lines


# `value` wrapped to `width` pixels from `at` down; returns the y below its
# last line.
func wrapped_text(font: String, value: String, at: Vector2, width: float, color := TEXT,
		gap := 2.0) -> float:
	var lh: float = art.line_height(font, u) + gap * u
	var y := at.y
	for l in wrap_lines(font, value, width):
		text(font, l, Vector2(at.x, y), "Left", color)
		y += lh
	return y


# `value`, cut short with ".." if it's wider than `max_width` pixels.
func fit_text(font: String, value: String, max_width: float, scale := 1.0) -> String:
	if art == null or art.text_width(font, value, u * scale) <= max_width:
		return value
	var cut := value
	while cut.length() > 1 and art.text_width(font, cut + "..", u * scale) > max_width:
		cut = cut.left(cut.length() - 1)
	return cut.strip_edges() + ".."


func frame(rect: Rect2, style := "border_3_pieces", tint := Color.WHITE, margin := 18.0) -> void:
	painted_frames.append(rect)
	painted_styles.append(style)
	art.draw_frame(self, rect, style, tint, margin)


# A question over `area`, in the style of the inventory's Copy From...
# question: the area dimmed, a bordered box in its middle with `title` and
# `body` and two buttons, `yes_label` ("<prefix>:yes") and Cancel
# ("<prefix>:cancel"). A click anywhere off the box is Cancel too; the box
# itself is "<prefix>:panel". Paint it last, so its clicks come first.
# Returns the box.
func confirm_popup(area: Rect2, title: String, body: String, yes_label: String, prefix: String) -> Rect2:
	region(Rect2(Vector2.ZERO, size), prefix + ":cancel")
	draw_rect(area, Color(0, 0, 0, 0.55))
	var pad := 14.0 * u
	var w := minf(area.size.x - 40 * u, 330 * u)
	var row_h := 26.0 * u
	var gap := 6.0 * u
	var title_h: float = art.line_height("gamefont_small", u) + 2 * u
	var tiny_h: float = art.line_height("gamefont_tiny", u) + 2 * u
	var title_lines := wrap_lines("gamefont_small", title, w - pad * 2)
	var body_lines := wrap_lines("gamefont_tiny", body, w - pad * 2)
	var h := pad + title_lines.size() * title_h + gap + body_lines.size() * tiny_h + gap * 2 + row_h + pad
	var box := Rect2(area.get_center().x - w * 0.5, area.get_center().y - h * 0.5, w, h)
	draw_rect(box, Color(0.02, 0.03, 0.06, 0.96))
	frame(box, "border_popup")
	region(box, prefix + ":panel")
	var ty := box.position.y + pad
	for line in title_lines:
		text("gamefont_small", line, Vector2(box.get_center().x, ty), "Center", ACCENT)
		ty += title_h
	ty += gap
	for line in body_lines:
		text("gamefont_tiny", line, Vector2(box.get_center().x, ty), "Center", TEXT)
		ty += tiny_h
	var bw := minf(120 * u, (w - pad * 2 - gap) * 0.5)
	var by := box.end.y - pad - row_h
	button(Rect2(box.get_center().x - gap * 0.5 - bw, by, bw, row_h), yes_label, prefix + ":yes")
	button(Rect2(box.get_center().x + gap * 0.5, by, bw, row_h), "Cancel", prefix + ":cancel")
	return box


# How wide the chat docked beside a gambling table is in a `window` this
# size, in full-height units: the room the widest table leaves, within
# CHAT_LEAST and CHAT_MOST.
static func dock_chat_units(window: Vector2) -> float:
	var across: float = window.x / Bf2Art.unit(window.y)
	return clampf(across - CHAT_MARGIN - DOCK_LEFT - DOCK_TABLE - DOCK_GAP, CHAT_LEAST, CHAT_MOST)


# A box as centered() places it, or while dock_left (a gambling table beside
# the chat) centered between the screen's left edge and the docked chat's.
func placed(w: float, h: float, offset := Vector2.ZERO) -> Rect2:
	var r := centered(w, h, offset)
	if dock_left:
		if _painting:
			_fits.append(Vector2(DOCK_LEFT + w + DOCK_GAP, DOCK_CHAT))
		var chat_left: float = size.x - (dock_chat_units(size) + CHAT_MARGIN) * Bf2Art.unit(size.y)
		r.position.x = maxf(0.0, (chat_left - r.size.x) * 0.5)
	return r


# A centered rectangle `w` x `h` units, offset by `offset` units (and the
# window's units small enough for it to fit: fit_width).
func centered(w: float, h: float, offset := Vector2.ZERO) -> Rect2:
	fit_width(w + 2.0 * absf(offset.x))
	fit_height(h + 2.0 * absf(offset.y))
	var s := Vector2(w, h) * u
	return Rect2((size - s) * 0.5 + offset * u, s)


# A carousel's name row across `row` (Battlefront II's unit select): the
# chosen entry's `label` between a back and a forward arrow, clickable as
# "<id>:prev" and "<id>:next" when there's more than one.
func carousel_row(row: Rect2, label: String, id: String, count: int, color := TEXT) -> void:
	var arrow: Texture2D = art.texture("small_arrow")
	var aw := row.size.y * 1.1
	var left := Rect2(row.position, Vector2(aw, row.size.y))
	var right := Rect2(row.end.x - aw, row.position.y, aw, row.size.y)
	if count > 1:
		for side: Array in [[left, ":prev", true], [right, ":next", false]]:
			var r: Rect2 = side[0]
			var tint := Color.WHITE if _hover == id + side[1] else Color(1, 1, 1, 0.7)
			var at := Rect2(r.position + Vector2(0, r.size.y * 0.2), Vector2(r.size.x, r.size.y * 0.6))
			if arrow == null:
				text("gamefont_medium", "<" if side[2] else ">", r.get_center() - Vector2(0, 8 * u), "Center", ACCENT)
			elif side[2]:
				# Mirrored: a negative width flips the texture in place (Godot keeps
				# the rect's x), so the arrow stays over its click region.
				draw_texture_rect(arrow, Rect2(at.position, Vector2(-at.size.x, at.size.y)), false, tint)
			else:
				draw_texture_rect(arrow, at, false, tint)
			region(r, id + side[1])
	text("gamefont_medium", fit_text("gamefont_medium", label, row.size.x - aw * 2.2),
			Vector2(row.get_center().x, row.position.y + (row.size.y - 18 * u) * 0.5), "Center", color)


# A carousel's place: a pip per entry under `center`, the chosen one lit,
# each clickable as "<id>:pip:<n>".
func carousel_pips(center: Vector2, id: String, count: int, chosen: int, dimmed: Array = []) -> void:
	var step := 16.0 * u
	var x0 := center.x - step * (count - 1) * 0.5
	for i in count:
		var at := Vector2(x0 + i * step, center.y)
		var lit := i == chosen
		var color := ACCENT if lit else (DIM.darkened(0.45) if dimmed.has(i) else DIM)
		draw_circle(at, (4.5 if lit else 3.0) * u, color)
		region(Rect2(at - Vector2(step, step) * 0.5, Vector2(step, step)), "%s:pip:%d" % [id, i])


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseMotion:
		var id := _region_at(event.position)
		if id != _hover:
			_hover = id
			if _buttons.has(id):
				UiSounds.play(&"hover")
			queue_redraw()
		if _pressed.begins_with("scrollbar:"):
			_scroll_drag(_pressed.substr(10), event.position, false)
		elif _pressed != "":
			_on_drag(_pressed, event.position)
			queue_redraw()
	elif event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT:
		if event.pressed:
			_pressed = _region_at(event.position)
			if _pressed.begins_with("scrollbar:"):
				_scroll_drag(_pressed.substr(10), event.position, true)
			elif _pressed != "":
				if click_cue != &"":
					UiSounds.play(click_cue)
				_on_click(_pressed, event.position)
				clicked.emit(_pressed)
				queue_redraw()
			elif _dead_buttons.any(func(r: Rect2) -> bool: return r.has_point(event.position)):
				UiSounds.play(&"error")
		else:
			var held := _pressed
			_pressed = ""
			if held != "" and not held.begins_with("scrollbar:"):
				_on_release(held, event.position)
		accept_event()


func _region_at(at: Vector2) -> String:
	for i in range(_regions.size() - 1, -1, -1):
		if (_regions[i]["rect"] as Rect2).has_point(at):
			return _regions[i]["id"]
	return ""
