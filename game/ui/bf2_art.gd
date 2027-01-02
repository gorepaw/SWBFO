# Battlefront II's UI art, fonts and strings (bf2tool export-hud), shared by
# the HUD and the screens built in its style (spawn, scores, pause, options;
# Galaxies' screens later). Draws onto any CanvasItem:
#
#   var art := Bf2Art.load_from("res://imported_assets/hud")   # null if not exported
#   art.draw_text(self, "gamefont_medium", "Rebels", Vector2(40, 30), 1.0, "Left", Color.WHITE)
#   art.draw_frame(self, Rect2(...))                  # a metal-bordered panel
#   art.draw_button(self, Rect2(...), "Spawn", hovered)
#
# Scale: Battlefront's menus were made for a 600-pixel-high screen
# (ASSUMPTION); `ui_scale(screen)` gives the factor for the current one
# (at the player's UI Scale: ui_factor).
extends RefCounted

const FONT_REFERENCE := 600.0

var dir := ""
var _textures := {}
var _fonts := {}
var _strings := {}
var _styles := {}
var _godot_fonts := {}
static var _cursor_applied := false
# The Galaxies UI skin (SwgSkin, docs/GALAXIES_UI_SKIN.md) while the
# settings' UI Skin is Galaxies, else null: a skinnable art (ui_view())
# hands its frames, buttons, scroll bars, text and some textures to it.
static var ui_skin: RefCounted = null
static var _bf2_cursor: Array = []  # Battlefront's pointer once applied: [image, hot spot]
# For tests (skin_text_fit_test): while an array, every text and button
# label painted is appended to it as {kind ("text"/"button"), font, text,
# rect (the text's, or the button's), width (the label's)}.
static var text_trace: Variant = null
static var _tracing_button := false
var skinnable := false
var _ui_view: RefCounted = null


static func apply_cursor(art: RefCounted) -> void:
	if _cursor_applied or art == null or DisplayServer.get_name().to_lower().contains("headless"):
		return
	var tex: Texture2D = art.texture("mousecursor")
	if tex == null:
		return
	var img := tex.get_image()
	if img != null and not img.is_empty():
		var scaled := img.duplicate() as Image
		scaled.resize(img.get_width() * 2, img.get_height() * 2, Image.INTERPOLATE_NEAREST)
		_bf2_cursor = [ImageTexture.create_from_image(scaled), Vector2(6, 2)]
		_cursor_applied = true
		_show_cursor()


# The UI skin (null: Battlefront's own): the screens' art follows it from
# their next redraw, and the pointer changes now.
static func set_ui_skin(skin: RefCounted) -> void:
	ui_skin = skin
	_show_cursor()


static func _show_cursor() -> void:
	if DisplayServer.get_name().to_lower().contains("headless"):
		return
	var pointer: Array = ui_skin.cursor() if ui_skin != null else []
	if not pointer.is_empty():
		var image: Image = (pointer[0] as Texture2D).get_image()
		if image != null and not image.is_empty():
			Input.set_custom_mouse_cursor(ImageTexture.create_from_image(image), Input.CURSOR_ARROW, pointer[1])
			return
	if not _bf2_cursor.is_empty():
		Input.set_custom_mouse_cursor(_bf2_cursor[0], Input.CURSOR_ARROW, _bf2_cursor[1])


static func load_from(directory: String) -> RefCounted:
	var path := directory.path_join("hud.json")
	if not FileAccess.file_exists(path):
		return null
	var data: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(path))
	var art: RefCounted = load("res://ui/bf2_art.gd").new()
	art.dir = directory
	art._strings = data.get("strings", {})
	for font_name: String in data.get("fonts", {}):
		art._fonts[font_name] = art._load_font(data["fonts"][font_name])
	art.set_meta("data", data)
	return art


static func ui_scale(screen: Vector2) -> float:
	return unit(screen.y)


# The player's UI Scale (Settings.ui_scale, set by Settings.apply_ui_scale):
# every screen's and the HUD's unit is the window's height / 600 times this.
# A small window keeps its unit at least MIN_UNIT_PX pixels (the smallest
# font, 13 a line, about 10 pixels high), so text stays legible there; the
# floor never takes the factor above 1.
const UI_SCALE_MIN := 0.5
const UI_SCALE_MAX := 1.25
const MIN_UNIT_PX := 0.8
static var ui_factor := 1.0


# Sets the UI Scale (Settings.apply_ui_scale); false if it was that already.
static func set_ui_factor(f: float) -> bool:
	f = clampf(f, UI_SCALE_MIN, UI_SCALE_MAX)
	if is_equal_approx(ui_factor, f):
		return false
	ui_factor = f
	return true


# The UI Scale as it applies in a window `height` pixels high (ui_factor,
# or more where that would make a unit smaller than MIN_UNIT_PX).
static func ui_factor_at(height: float) -> float:
	var f := clampf(ui_factor, UI_SCALE_MIN, UI_SCALE_MAX)
	if height <= 0.0:
		return f
	return maxf(f, minf(1.0, MIN_UNIT_PX * FONT_REFERENCE / height))


# Pixels per unit (a 600th of the screen's height at 100%) in a window
# `height` pixels high, at the player's UI Scale.
static func unit(height: float) -> float:
	return height / FONT_REFERENCE * ui_factor_at(height)


# This art as the screens use it: the same textures, fonts and strings, but
# following the UI skin (ui_skin). The HUD keeps the art itself, always
# Battlefront's: battles keep its HUD (docs/GALAXIES_UI_SKIN.md).
func ui_view() -> RefCounted:
	if skinnable:
		return self
	if _ui_view == null:
		var view: RefCounted = load("res://ui/bf2_art.gd").new()
		view.dir = dir
		view._textures = _textures
		view._fonts = _fonts
		view._strings = _strings
		view._styles = _styles
		view.skinnable = true
		if has_meta("data"):
			view.set_meta("data", get_meta("data"))
		_ui_view = view
	return _ui_view


func _skin() -> RefCounted:
	return ui_skin if skinnable else null


# The UI skin this art follows now (SwgSkin), or null for Battlefront's own:
# for screens that draw a control of their own (a slider) in its look.
func skin() -> RefCounted:
	return _skin()


# A Battlefront font's line height in its own pixels (16 for none).
func _line(font_name: String) -> float:
	return float(_fonts.get(font_name, {}).get("line", 16))


func texture(name: String) -> Texture2D:
	if name == "":
		return null
	var skin := _skin()
	if skin != null:
		var stand_in: Texture2D = skin.texture_for(name)
		if stand_in != null:
			return stand_in
	var key := name.to_lower()
	if not _textures.has(key):
		var path := ProjectSettings.globalize_path(dir.path_join("textures").path_join(key + ".png"))
		var image := Image.load_from_file(path) if FileAccess.file_exists(path) else null
		_textures[key] = ImageTexture.create_from_image(image) if image != null else null
	return _textures[key]


# Battlefront's text for a key (e.g. "common.victoryin" -> "Victory In"); the
# key itself if there's none.
func localize(key: String) -> String:
	var hash := 2166136261
	for byte in key.to_lower().to_utf8_buffer():
		hash = ((hash ^ byte) * 16777619) & 0xffffffff
	return str(_strings.get("%08x" % hash, key))


func has_font(font_name: String) -> bool:
	return _fonts.has(font_name)


# A Battlefront font as a Godot Font (a bitmap FontFile, built once), for
# Labels and the like: at a font_size of its line height it's its own size,
# and other sizes scale it (as the art's draw_text does). null if there's no
# such font.
func godot_font(font_name: String) -> Font:
	var skin := _skin()
	var key := font_name if skin == null else "swg:" + font_name
	if _godot_fonts.has(key):
		return _godot_fonts[key]
	var font: Dictionary = _fonts.get(font_name, {})
	if font.is_empty():
		return null
	if skin != null:
		_godot_fonts[key] = skin.godot_font(font_name, _line(font_name))
		return _godot_fonts[key]
	var line := int(font["line"])
	var file := FontFile.new()
	file.fixed_size = line
	file.fixed_size_scale_mode = TextServer.FIXED_SIZE_SCALE_ENABLED
	var cache_size := Vector2i(line, 0)
	# Its glyphs hang from their line's top; Godot's from a baseline.
	var ascent := float(line) * 0.8
	file.set_cache_ascent(0, line, ascent)
	file.set_cache_descent(0, line, float(line) - ascent)
	var pages: Array = font["pages"]
	for i in pages.size():
		var page: Texture2D = pages[i]
		if page != null:
			var image := page.get_image()
			if image.is_compressed():
				image.decompress()
			file.set_texture_image(0, cache_size, i, image)
	for code: int in font["glyphs"]:
		var glyph: Array = font["glyphs"][code]
		var page: Texture2D = pages[int(glyph[1])]
		if page == null:
			continue
		var page_size := page.get_size()
		var region := Rect2(float(glyph[7]) * page_size.x, float(glyph[9]) * page_size.y,
				(float(glyph[8]) - float(glyph[7])) * page_size.x, (float(glyph[10]) - float(glyph[9])) * page_size.y)
		file.set_glyph_advance(0, line, code, Vector2(float(glyph[2]), 0))
		file.set_glyph_offset(0, cache_size, code, Vector2(float(glyph[3]), float(glyph[5]) - ascent))
		file.set_glyph_size(0, cache_size, code, region.size)
		file.set_glyph_uv_rect(0, cache_size, code, region)
		file.set_glyph_texture_idx(0, cache_size, code, int(glyph[1]))
	_godot_fonts[font_name] = file
	return file


func line_height(font_name: String, scale := 1.0) -> float:
	return float(_fonts.get(font_name, {}).get("line", 16)) * scale


func text_width(font_name: String, text: String, scale := 1.0) -> float:
	var skin := _skin()
	if skin != null:
		return skin.text_width(font_name, _line(font_name), text, scale, _bf2_width(font_name, text, scale))
	return _bf2_width(font_name, text, scale)


const WIDTHS_KEPT := 2000  # texts a font's widths are kept for, then begun again


# How wide text is in Battlefront's font (the UI skin's text is never wider:
# SwgSkin.squeeze).
# Kept by text (unscaled): the HUD asks for the same few dozen every frame,
# and each was added up glyph by glyph.
func _bf2_width(font_name: String, text: String, scale: float) -> float:
	var font: Dictionary = _fonts.get(font_name, {})
	if font.is_empty():
		return 0.0
	var widths: Variant = font.get("widths")
	if widths == null or (widths as Dictionary).size() > WIDTHS_KEPT:
		widths = {}
		font["widths"] = widths
	var held: Variant = (widths as Dictionary).get(text)
	if held != null:
		return float(held) * scale
	var glyphs: Dictionary = font.get("glyphs", {})
	var width := 0.0
	for c in text:
		var glyph: Array = glyphs.get(c.unicode_at(0), [])
		width += float(glyph[2]) if not glyph.is_empty() else 0.0
	(widths as Dictionary)[text] = width
	return width * scale


# Text in a Battlefront font, its line's top at `at.y`; aligned on `at.x`
# ("Left", "Center", "Right"), with a drop shadow if asked.
func draw_text(canvas: CanvasItem, font_name: String, text: String, at: Vector2, scale: float, align := "Left",
		color := Color.WHITE, shadow := true) -> void:
	var font: Dictionary = _fonts.get(font_name, {})
	if font.is_empty():
		return
	if text_trace != null and not _tracing_button:
		var w := text_width(font_name, text, scale)
		var left := at.x - (w * 0.5 if align == "Center" else (w if align == "Right" else 0.0))
		text_trace.append({"kind": "text", "font": font_name, "text": text, "width": w,
				"rect": Rect2(left, at.y, w, line_height(font_name, scale))})
	var skin := _skin()
	if skin != null:
		skin.draw_text(canvas, font_name, _line(font_name), text, at, scale, align, skin.remap(color), shadow,
				_bf2_width(font_name, text, scale))
		return
	var width := text_width(font_name, text, scale)
	var x := at.x - (width * 0.5 if align == "Center" else (width if align == "Right" else 0.0))
	# Each glyph's page, region and placing, worked out once a font (bug
	# report 99: the HUD's text, every frame, worked them out glyph by glyph).
	var placed: Dictionary = font.get("placed", {})
	if placed.is_empty():
		font["placed"] = placed
	for pass_index in (2 if shadow else 1):
		var offset := Vector2(1, 1) * maxf(1.0, scale) if shadow and pass_index == 0 else Vector2.ZERO
		var tone := Color(0, 0, 0, color.a * 0.8) if shadow and pass_index == 0 else color
		var pen := x
		for c in text:
			var code := c.unicode_at(0)
			var found: Variant = placed.get(code)
			if found == null:
				found = _placed_glyph(font, code)
				placed[code] = found
			var glyph: Array = found
			if glyph.is_empty():
				continue
			var region: Rect2 = glyph[1]
			var rect := Rect2(Vector2(pen + float(glyph[2]) * scale, at.y + float(glyph[3]) * scale) + offset,
					region.size * scale)
			canvas.draw_texture_rect_region(glyph[0], rect, region, tone)
			pen += float(glyph[4]) * scale


# A glyph of `font` as draw_text draws it: [page, its region on the page, x
# offset, y offset, advance] (unscaled); [] for none (no glyph, no page).
static func _placed_glyph(font: Dictionary, code: int) -> Array:
	var glyph: Array = font["glyphs"].get(code, [])
	if glyph.is_empty():
		return []
	var page: Texture2D = font["pages"][int(glyph[1])]
	if page == null:
		return []
	var page_size := page.get_size()
	var region := Rect2(float(glyph[7]) * page_size.x, float(glyph[9]) * page_size.y,
			(float(glyph[8]) - float(glyph[7])) * page_size.x, (float(glyph[10]) - float(glyph[9])) * page_size.y)
	return [page, region, float(glyph[3]), float(glyph[5]), float(glyph[2])]


# A panel: Battlefront's metal border around a dark fill (border_3_pieces,
# 9-sliced), or another bordered texture ("border_3a_pieces" is maroon,
# "border_popup" black). `margin` is the slice width in texture pixels
# (6 for "listbox_hilight", the thin red outline around a selected row).
func draw_frame(canvas: CanvasItem, rect: Rect2, style := "border_3_pieces", tint := Color.WHITE, margin := 18.0) -> void:
	var skin := _skin()
	if skin != null and skin.draw_frame(canvas, rect, style, tint):
		return
	var box := _style(style, margin)
	if box != null:
		box.modulate_color = tint
		canvas.draw_style_box(box, rect)
	else:
		canvas.draw_rect(rect, Color(0.08, 0.09, 0.14, 0.85))


# A panel's border alone, no fill under it (the status panel's outer ring:
# request 295's double frame). Battlefront's art only: nothing in another
# skin, whose frames are its own.
func draw_border(canvas: CanvasItem, rect: Rect2, style := "border_3_pieces", tint := Color.WHITE, margin := 18.0) -> void:
	if _skin() != null:
		return
	var key := "%s@%s@hollow" % [style, margin]
	if not _styles.has(key):
		var solid := _style(style, margin)
		var hollow: StyleBoxTexture = solid.duplicate() if solid != null else null
		if hollow != null:
			hollow.draw_center = false
		_styles[key] = hollow
	var box: StyleBoxTexture = _styles[key]
	if box != null:
		box.modulate_color = tint
		canvas.draw_style_box(box, rect)


# A pill button: Battlefront's chrome caps around a label; blue when
# highlighted (hovered or selected), red for headers. `hovered` tells a
# hovered one from a selected one (the Galaxies skin shows them apart).
func draw_button(canvas: CanvasItem, rect: Rect2, label: String, highlighted := false, header := false,
		font_name := "gamefont_small", enabled := true, hovered := false) -> void:
	if text_trace != null:
		text_trace.append({"kind": "button", "font": font_name, "text": label, "rect": rect,
				"width": text_width(font_name, label, rect.size.y / 40.0)})
	var skin := _skin()
	if skin != null:
		skin.draw_button(canvas, rect, label, highlighted, header, font_name, enabled, hovered, _line(font_name),
				_bf2_width(font_name, label, rect.size.y / 40.0))
		return
	var names: Array
	if header:
		names = ["headerbuttonleft", "headerbuttonmid", "headerbuttonright"]
	elif highlighted:
		names = ["bf2_buttons_topleft", "bf2_buttons_title_center", "bf2_buttons_topright"]
	else:
		names = ["bf2_buttons_midleft", "bf2_buttons_items_center", "bf2_buttons_midright"]
	draw_pill(canvas, rect, names, Color(1, 1, 1, 1.0 if enabled else 0.5))
	var scale := rect.size.y / 40.0
	var color := Color(0.05, 0.08, 0.15) if not header else Color(1, 0.92, 0.85)
	if not enabled:
		color.a = 0.5
	_tracing_button = true
	draw_text(canvas, font_name, label, Vector2(rect.get_center().x, rect.get_center().y - line_height(font_name, scale) * 0.5),
			scale, "Center", color, header)
	_tracing_button = false


# Three textures as a horizontal pill: left cap, stretched middle, right cap
# (caps as wide as the pill is tall, cut to half their width).
func draw_pill(canvas: CanvasItem, rect: Rect2, names: Array, tint := Color.WHITE) -> void:
	var left := texture(names[0])
	var middle := texture(names[1])
	var right := texture(names[2])
	if left == null or middle == null or right == null:
		canvas.draw_rect(rect, Color(0.6, 0.65, 0.7, tint.a))
		return
	var cap := minf(rect.size.y * 0.5, rect.size.x * 0.5)
	var half := Vector2(left.get_width() * 0.5, left.get_height())
	canvas.draw_texture_rect_region(left, Rect2(rect.position, Vector2(cap, rect.size.y)), Rect2(Vector2.ZERO, half), tint)
	canvas.draw_texture_rect_region(middle, Rect2(rect.position + Vector2(cap, 0), Vector2(rect.size.x - 2 * cap, rect.size.y)),
			Rect2(Vector2(middle.get_width() * 0.25, 0), Vector2(middle.get_width() * 0.5, middle.get_height())), tint)
	canvas.draw_texture_rect_region(right, Rect2(rect.end - Vector2(cap, rect.size.y), Vector2(cap, rect.size.y)),
			Rect2(Vector2(right.get_width() * 0.5, 0), half), tint)


# A list's scroll bar: Battlefront's dark scroll box as the trough down
# `track`, its pale scroll tab as the thumb, as long as the share of the list
# showing and placed where the first row shown is. Returns the thumb.
func draw_scrollbar(canvas: CanvasItem, track: Rect2, first: int, shown: int, total: int) -> Rect2:
	var thumb := scrollbar_thumb(track, first, shown, total)
	var skin := _skin()
	if skin != null:
		skin.draw_scrollbar(canvas, track, thumb)
		return thumb
	var box := texture("bf2_buttons_scroll_box")
	var tab := texture("bf2_buttons_scroll_tab")
	if box != null:
		canvas.draw_texture_rect(box, track, false)
	else:
		canvas.draw_rect(track, Color(0.02, 0.03, 0.06, 0.9))
	if tab != null:
		canvas.draw_texture_rect(tab, thumb, false)
	else:
		canvas.draw_rect(thumb, Color(0.55, 0.7, 0.95, 0.9))
	return thumb


static func scrollbar_thumb(track: Rect2, first: int, shown: int, total: int) -> Rect2:
	var length := clampf(track.size.y * float(shown) / maxf(1.0, total), minf(track.size.x * 2.0, track.size.y), track.size.y)
	var travel := track.size.y - length
	var at := travel * float(first) / maxf(1.0, total - shown)
	return Rect2(track.position.x, track.position.y + clampf(at, 0.0, travel), track.size.x, length)


func draw_icon(canvas: CanvasItem, name: String, rect: Rect2, tint := Color.WHITE) -> void:
	var t := texture(name)
	if t != null:
		canvas.draw_texture_rect(t, rect, false, tint)


func _style(name: String, margin: float) -> StyleBoxTexture:
	var key := "%s@%s" % [name, margin]
	if not _styles.has(key):
		var t := texture(name)
		if t == null:
			_styles[key] = null
		else:
			var box := StyleBoxTexture.new()
			box.texture = t
			box.texture_margin_left = margin
			box.texture_margin_right = margin
			box.texture_margin_top = margin
			box.texture_margin_bottom = margin
			_styles[key] = box
	return _styles[key]


func _load_font(font: Dictionary) -> Dictionary:
	var pages: Array[Texture2D] = []
	for page: String in font["pages"]:
		pages.append(texture(page))
	var glyphs := {}
	for glyph: Array in font["glyphs"]:
		glyphs[int(glyph[0])] = glyph
	return {"line": font["line_height"], "pages": pages, "glyphs": glyphs}
