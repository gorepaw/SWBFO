# The Galaxies UI skin (docs/GALAXIES_UI_SKIN.md): Galaxies' own window
# art, fonts and colours (swgtool export-ui-skin: imported_assets/ui/swg_skin)
# in place of Battlefront's, in the screens Bf2Art paints. The layouts stay
# Battlefront's: only the look changes. Bf2Art hands its frames, buttons,
# scroll bars, text and a few textures to the skin while it's on
# (Bf2Art.ui_skin, set from the settings' UI Skin).
#
#   var skin := SwgSkin.load_from()        # null if not exported
#   skin.set_scheme("rebel")
#   skin.draw_style(canvas, "styles.new.buttons.hud.default.rs", rect)
extends RefCounted

const DIR := "res://imported_assets/ui/swg_skin"
# The colour schemes offered: four of Galaxies' 15 palettes, [name, shown
# as], picked by eye (Imperial's blue buttons sat badly in its teal frames).
# The first is Galaxies' own default (ui_root.ui's palette).
const SCHEMES := [["alpha_blue", "Galaxies"], ["destroyer", "Destroyer"], ["rebel", "Rebel"], ["hutt", "Hutt"]]
# Galaxies' UI was drawn for a 1024 x 768 screen: its art's pixels are this
# share of the screen's height (and Battlefront's units are of 600).
const DESIGN_HEIGHT := 768.0
const Bf2Art = preload("res://ui/bf2_art.gd")  # (its UI Scale: art_scale)
# Battlefront's fonts as Galaxies faces: [face, share of Battlefront's line
# its text is drawn at]. Verdana runs wider than Battlefront's fonts (a
# line's text 10% wider, bold 20%), so it's drawn a little smaller to keep
# to the widths the layouts give it.
const FONT_FACES := {
	"gamefont_super_tiny": ["verdana", 0.9],
	"gamefont_tiny": ["verdana", 0.9],
	"gamefont_small": ["verdana", 0.92],
	"gamefont_medium": ["verdana_bold", 0.84],
	"gamefont_large": ["verdana_bold", 0.84],
}
# Battlefront's frames as Galaxies' rectangle styles, drawn one over the
# other: [style, palette colour (or ""), opacity, brightness (1 if left
# out)].
const FRAMES := {
	"border_3_pieces": [["styles.new.whitebox_palw.rs_default", "back5", 0.9, 0.6],
			["styles.new.whiteoutline_palw.rs_default", "outline4", 0.85]],
	"border_popup": [["styles.new.whitebox_palw.rs_default", "box1", 0.96, 0.6],
			["styles.new.fullframeglow.rs_default", "", 1.0]],
	"border_3a_pieces": [["styles.new.whitebox_palw.rs_default", "#5a1010", 0.92],
			["styles.new.whiteoutline_palw.rs_default", "contrast2", 0.85]],
	"listbox_hilight": [["styles.new.whiteoutline_palw.rs_default", "highlight", 1.0]],
}
# The button's looks: Galaxies' HUD buttons, and the tabbed frame for
# Battlefront's header buttons.
const BUTTON := "styles.new.buttons.hud"
const HEADER_BUTTON := "styles.new.buttons.newinframe3"
const SCROLL_TRACK := "styles.scrollbar.default.vhud4.track.rs"
const SCROLL_THUMB := "styles.scrollbar.default.vhud4.thumb.default.rs"
# Battlefront's colours the screens pass, as palette colours: its text
# (Bf2Screen.TEXT), dimmed text (DIM) and gold accent (ACCENT), and the
# HUD tooltip's pale cyan.
const COLOR_ROLES := [
	[Color(0.85, 0.9, 1.0), "text1"],
	[Color(0.6, 0.66, 0.78), "accentlight"],
	[Color(1.0, 0.8, 0.35), "textmed"],
	[Color8(192, 224, 224), "header"],
]

var scheme := "alpha_blue"
var _styles := {}       # tag -> path -> {attributes}
var _palettes := {}     # name -> {key: "#rrggbb"}
var _palette := {}      # this scheme's: key -> Color
var _fonts := {}        # "verdana_12" -> {line, pages, glyphs, placed}
var _faces := {}        # "verdana" -> [[leading, font name]...] by leading
var _textures := {}
var _pieces := {}       # rectangle style path -> its pieces (_style_pieces)
var _remap := {}        # Color.to_rgba32() of a Battlefront colour -> palette key
var _hue := 0.0         # this scheme's window hue (back5): Battlefront's steel blues turn to it (tint)


static func load_from(directory := DIR) -> RefCounted:
	var path := directory.path_join("skin.json")
	if not FileAccess.file_exists(path):
		return null
	var data: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	if not data is Dictionary:
		return null
	var skin: RefCounted = load("res://ui/swg_skin.gd").new()
	skin._load(directory, data)
	return skin


func _load(directory: String, data: Dictionary) -> void:
	_styles = data.get("styles", {})
	_palettes = data.get("palettes", {})
	for name: String in data.get("fonts", {}):
		var font: Dictionary = data["fonts"][name]
		var pages: Array[Texture2D] = []
		for page: String in font["pages"]:
			pages.append(_texture(directory, page))
		var glyphs := {}
		for glyph: Array in font["glyphs"]:
			glyphs[int(glyph[0])] = glyph
		_fonts[name] = {"line": float(font["line_height"]), "pages": pages, "glyphs": glyphs, "placed": {}}
		var cut := name.rfind("_")
		var face := name.left(cut)
		if not _faces.has(face):
			_faces[face] = []
		_faces[face].append([float(font["line_height"]), name])
	for face: String in _faces:
		_faces[face].sort_custom(func(a: Array, b: Array) -> bool: return a[0] < b[0])
	set_meta("dir", directory)
	for pair: Array in COLOR_ROLES:
		_remap[(pair[0] as Color).to_rgba32() | 0xff] = pair[1]
	set_scheme(scheme)


# The colour scheme: one of Galaxies' palettes (SCHEMES' names; another
# falls back to the first).
func set_scheme(name: String) -> void:
	scheme = name if _palettes.has(name) else SCHEMES[0][0]
	_palette.clear()
	var keys: Dictionary = _palettes.get(scheme, {})
	for key: String in keys:
		var value := str(keys[key])
		if value.begins_with("#"):
			_palette[key] = Color.html(value)
	_hue = color("back5", Color(0.0, 0.27, 0.33)).h


# The scheme's colour for a palette key ("text1", "back5"), a "#rrggbb", or
# `fallback`.
func color(key: String, fallback := Color.WHITE) -> Color:
	if key.begins_with("#"):
		return Color.html(key)
	return _palette.get(key.to_lower(), fallback)


# A colour a screen passes, as the skin shows it: Battlefront's text, dim
# and accent colours become the scheme's (keeping their alpha); any other
# is tinted (below).
func remap(c: Color) -> Color:
	var key: Variant = _remap.get(Color(c.r, c.g, c.b, 1.0).to_rgba32())
	if key == null:
		return tint(c)
	var to := color(key, c)
	to.a = c.a
	return to


# Battlefront's steel blues (the screens' panel, row, hover and selection
# fills, light-blue text) in the scheme's hue, their brightness, saturation
# and alpha kept. Greys, vivid colours (team blues) and other hues (status
# reds, greens, golds; item colours) stay as they are.
const TINT_HUES := Vector2(195.0 / 360.0, 235.0 / 360.0)
const TINT_SATURATION := Vector2(0.05, 0.6)

func tint(c: Color) -> Color:
	if c.h < TINT_HUES.x or c.h > TINT_HUES.y or c.s <= TINT_SATURATION.x or c.s > TINT_SATURATION.y:
		return c
	return Color.from_hsv(_hue, c.s, c.v, c.a)


# Screen pixels per Galaxies art pixel, for a canvas on this screen (art
# drawn for 768 lines high; never below its own size).
static func art_scale(canvas: CanvasItem) -> float:
	var tall := canvas.get_viewport_rect().size.y
	return maxf(1.0, tall / DESIGN_HEIGHT * Bf2Art.ui_factor_at(tall))  # (at the UI Scale)


func _texture(directory: String, name: String) -> Texture2D:
	if not _textures.has(name):
		var path := ProjectSettings.globalize_path(directory.path_join("textures").path_join(name + ".png"))
		var image := Image.load_from_file(path) if FileAccess.file_exists(path) else null
		_textures[name] = ImageTexture.create_from_image(image) if image != null else null
	return _textures[name]


# ---- Rectangle styles ----

func has_style(path: String) -> bool:
	return _styles.get("rectanglestyle", {}).has(path)


# A style's (or an image's) own colour: its Color, or its PalColor from the
# scheme, at its Opacity.
func _own_color(style: Dictionary) -> Color:
	var c := Color.WHITE
	if style.has("color"):
		c = Color.html(str(style["color"]))
	if style.has("palcolor"):
		c = color(str(style["palcolor"]), c)
	if style.has("opacity"):
		c.a = float(style["opacity"])
	return c


# A rectangle style's pieces: {key: [texture, region, colour]} for those it
# has of nw n ne w c e sw s se (Galaxies' northwest ... center).
const PIECE_KEYS := {"nw": "northwest", "n": "north", "ne": "northeast", "w": "west", "c": "center",
		"e": "east", "sw": "southwest", "s": "south", "se": "southeast"}


func _style_pieces(path: String) -> Dictionary:
	if _pieces.has(path):
		return _pieces[path]
	var pieces := {}
	var style: Dictionary = _styles.get("rectanglestyle", {}).get(path, {})
	var images: Dictionary = _styles.get("imagestyle", {})
	for key: String in PIECE_KEYS:
		var image: Dictionary = images.get(str(style.get(PIECE_KEYS[key], "")), {})
		if not image.has("source") or not image.has("sourcerect"):
			continue
		var t := _texture(str(get_meta("dir")), str(image["source"]))
		var r: Array = image["sourcerect"]
		if t == null or r.size() < 4 or float(r[2]) == float(r[0]) or float(r[3]) <= float(r[1]):
			continue
		var region := Rect2(minf(float(r[0]), float(r[2])), float(r[1]), absf(float(r[2]) - float(r[0])),
				float(r[3]) - float(r[1]))
		# A right-to-left source (x0 > x1) is the piece mirrored: Galaxies cut
		# one end of a bar and used it for both (ham_new.bar's west). Godot
		# draws nothing into a rect of negative width, so it's flipped once
		# into a texture of its own.
		if float(r[2]) < float(r[0]):
			var cut := t.get_image().get_region(Rect2i(region))
			cut.flip_x()
			t = ImageTexture.create_from_image(cut)
			region = Rect2(Vector2.ZERO, region.size)
		pieces[key] = [t, region, _own_color(image)]
	_pieces[path] = pieces
	return pieces


# A rectangle style over `rect`: its corners at their size (times `scale`,
# screen pixels per art pixel; less where the rect is too small), its edges
# and middle stretched between them, tinted by its own colour and `tint`
# (`tint` alone if not `own_color`: a style recoloured, its palette colour
# set aside).
func draw_style(canvas: CanvasItem, path: String, rect: Rect2, tint := Color.WHITE, scale := 1.0,
		own_color := true) -> void:
	var pieces := _style_pieces(path)
	if pieces.is_empty() or rect.size.x <= 0.0 or rect.size.y <= 0.0:
		return
	var base := _own_color(_styles["rectanglestyle"].get(path, {})) * tint if own_color else tint
	var size_of := func(key: String) -> Vector2:
		return (pieces[key][1] as Rect2).size * scale if pieces.has(key) else Vector2.ZERO
	var left := maxf(maxf(size_of.call("nw").x, size_of.call("w").x), size_of.call("sw").x)
	var right := maxf(maxf(size_of.call("ne").x, size_of.call("e").x), size_of.call("se").x)
	var top := maxf(maxf(size_of.call("nw").y, size_of.call("n").y), size_of.call("ne").y)
	var bottom := maxf(maxf(size_of.call("sw").y, size_of.call("s").y), size_of.call("se").y)
	# Too small for its corners: they shrink to fit.
	var fit := minf(1.0, minf(rect.size.x / maxf(1.0, left + right), rect.size.y / maxf(1.0, top + bottom)))
	left *= fit
	right *= fit
	top *= fit
	bottom *= fit
	var x0 := rect.position.x
	var x1 := x0 + left
	var x2 := rect.end.x - right
	var y0 := rect.position.y
	var y1 := y0 + top
	var y2 := rect.end.y - bottom
	var cells := {
		"nw": Rect2(x0, y0, left, top), "n": Rect2(x1, y0, x2 - x1, top), "ne": Rect2(x2, y0, right, top),
		"w": Rect2(x0, y1, left, y2 - y1), "c": Rect2(x1, y1, x2 - x1, y2 - y1), "e": Rect2(x2, y1, right, y2 - y1),
		"sw": Rect2(x0, y2, left, bottom), "s": Rect2(x1, y2, x2 - x1, bottom), "se": Rect2(x2, y2, right, bottom),
	}
	for key: String in ["c", "n", "s", "w", "e", "nw", "ne", "sw", "se"]:
		if not pieces.has(key):
			continue
		var cell: Rect2 = cells[key]
		if cell.size.x <= 0.0 or cell.size.y <= 0.0:
			continue
		var piece: Array = pieces[key]
		canvas.draw_texture_rect_region(piece[0], cell, piece[1], base * (piece[2] as Color))


# Layers of styles, each [style, palette colour or "#rrggbb" or "", opacity,
# brightness (optional)].
func draw_layers(canvas: CanvasItem, layers: Array, rect: Rect2, tint := Color.WHITE) -> void:
	var scale := art_scale(canvas)
	for layer: Array in layers:
		var c := Color.WHITE if str(layer[1]) == "" else color(str(layer[1]))
		if layer.size() > 3:
			c = Color(c.r * float(layer[3]), c.g * float(layer[3]), c.b * float(layer[3]), c.a)
		c.a *= float(layer[2])
		draw_style(canvas, str(layer[0]), rect, c * tint, scale)


# ---- The open-world HUD (Tier 2; queued battles keep Battlefront's) ----

# Galaxies' status box (ui_ground_hud_mfd_status): its plate behind the
# bars, the corner ornament at its top right; each bar its rounded body
# dark, the body again in the bar's colour as far as it's full, and the
# status bars' glossy strip over that.
const HAM_PLATE := "styles.window.mfd.mfd_back.rs_default"
const HAM_CORNER := "styles.new.corner_tool.rs_default"
const HAM_STRIP := "styles.mfd.statusbars_small.current.rs_default"
const HAM_BODY := "styles.ham_new.bar.rs_default"
# Which bar takes which of the scheme's colours: Galaxies' Health, Action
# (its palettes' "stamina") and Mind; the Deflector Shield in Mind's place,
# the Force in the Jedi box's fourth bar (no palette colour of its own).
const HAM_COLORS := {"health": "health", "stamina": "stamina", "shield": "mind", "force": "#9e80ff"}


func draw_ham_plate(canvas: CanvasItem, rect: Rect2, ornament := true) -> void:
	var scale := art_scale(canvas)
	draw_layers(canvas, [[HAM_PLATE, "", 0.92, 0.38]], rect)
	if not ornament:
		return
	var corner := Vector2(14, 14) * scale
	draw_style(canvas, HAM_CORNER, Rect2(Vector2(rect.end.x - corner.x, rect.position.y), corner), Color.WHITE, scale)


# One bar: `kind` a key of HAM_COLORS, `fraction` 0..1.
func draw_ham_bar(canvas: CanvasItem, rect: Rect2, kind: String, fraction: float) -> void:
	var scale := art_scale(canvas)
	var tone := color(str(HAM_COLORS.get(kind, "health")))
	draw_style(canvas, HAM_BODY, rect, Color(tone.r * 0.25, tone.g * 0.25, tone.b * 0.25, 0.9), scale)
	var full := clampf(fraction, 0.0, 1.0)
	if full > 0.0:
		var filled := Rect2(rect.position, Vector2(maxf(rect.size.x * full, minf(rect.size.x, rect.size.y)), rect.size.y))
		draw_style(canvas, HAM_BODY, filled, tone, scale)
		draw_style(canvas, HAM_STRIP, filled.grow_individual(0, -rect.size.y * 0.15, 0, -rect.size.y * 0.15),
				Color(1, 1, 1, 0.3), scale)


# Galaxies' planetary map pictures (ui_map_<planet>: its planetary map
# screen's), each all of a ground planet, 16384 m across round its middle,
# north up and east right as the world map draws (checked against our
# terrain: their edges line up unturned, unscaled, centred): by the planet's
# name as the end of the map's title says it ("Mos Eisley, Tatooine").
const PLANET_MAPS := ["corellia", "dantooine", "dathomir", "endor", "lok", "naboo", "rori", "talus", "tatooine",
		"yavin4"]
const PLANET_MAP_EXTENT := 16384.0


func planet_map(title: String) -> Texture2D:
	var key := ""
	for c: String in title.to_lower():
		if (c >= "a" and c <= "z") or (c >= "0" and c <= "9"):
			key += c
	for planet: String in PLANET_MAPS:
		if key.ends_with(planet):
			return _texture(str(get_meta("dir")), "ui_map_" + planet)
	return null


# Galaxies' radar blips (ui_ground_hud_radar's own images.blips, cut from
# ui_rebel_final), by our markers' kinds: [cut, its longest side in
# Galaxies' radar pixels (its map was 128 across)]. People are its dot,
# quest givers its ring, places (terminals, shops, workbenches) its
# structure square, a waypoint its triangle, a friend its group brackets.
# Drawn at BLIP_SHARE of Galaxies' size: a town's radar here has a hundred
# places, and at Galaxies' size they crowded it.
const BLIP_SOURCE := "ui_rebel_final"
const BLIP_SHARE := 0.6
const BLIPS := {"dot": [Rect2(400, 39, 8, 7), 8.0], "ring": [Rect2(455, 283, 15, 15), 11.0],
		"structure": [Rect2(401, 47, 8, 7), 8.0], "waypoint": [Rect2(400, 62, 8, 8), 9.0],
		"bracket": [Rect2(399, 99, 9, 8), 10.0], "corpse": [Rect2(400, 55, 8, 7), 8.0]}
const BLIP_KINDS := {"giver": "ring", "quest": "ring", "terminal": "structure", "shop": "structure",
		"service": "structure", "craft": "structure", "battle": "structure", "cantina": "structure",
		"dungeon": "structure", "waypoint": "waypoint", "friend": "bracket"}


# A marker's blip on a radar of `radius` pixels: [texture, region, size
# (pixels)], or [] if there's none.
func radar_blip(kind: String, radius: float) -> Array:
	var t := _texture(str(get_meta("dir")), BLIP_SOURCE)
	if t == null:
		return []
	var blip: Array = BLIPS[str(BLIP_KINDS.get(kind, "dot"))]
	var region: Rect2 = blip[0]
	var size := region.size * (float(blip[1]) / maxf(region.size.x, region.size.y)) * radius / 64.0 * BLIP_SHARE
	return [t, region, size]


# Galaxies' radar ring (ui_ground_hud_radar's compass: ui_radar_2, a
# texture only that layout uses, exported for this), in the scheme's radar
# colour: [texture, region, its half-width for a disc of `radius` (its
# inner edge, RADAR_INNER of the half-width, just over the disc's), colour].
const RADAR_RING := ["ui_radar_2", Rect2(31, 37, 175, 175)]
const RADAR_INNER := 72.0 / 87.5


func radar_ring(radius: float) -> Array:
	var t := _texture(str(get_meta("dir")), str(RADAR_RING[0]))
	if t == null:
		return []
	var tone := color("radar", Color(0.0, 0.55, 0.66))
	return [t, RADAR_RING[1], radius * 0.97 / RADAR_INNER, tone.lightened(0.35)]


# A toolbar slot (ui_ground_hud_toolbar's: Icon.neutral's background and
# rim), and its current-action brackets (an ally ability's target in reach,
# in `tint`).
const TOOLBAR_SLOT := [["styles.icon.neutral.background_default", "", 0.92, 0.7],
		["styles.icon.neutral.rs_default", "", 1.0]]
const TOOLBAR_MARK := "styles.uiv2.toolbar.action.rs_current"


func draw_toolbar_slot(canvas: CanvasItem, rect: Rect2) -> void:
	draw_layers(canvas, TOOLBAR_SLOT, rect)


func draw_toolbar_mark(canvas: CanvasItem, rect: Rect2, tint: Color) -> void:
	draw_style(canvas, TOOLBAR_MARK, rect, tint, art_scale(canvas))


# A buff's or debuff's pill: the toolbar slot's background and rim in its
# colour (`tone`: green or red, as Battlefront's look shows them).
func draw_effect_pill(canvas: CanvasItem, rect: Rect2, tone: Color) -> void:
	var scale := art_scale(canvas)
	draw_style(canvas, TOOLBAR_SLOT[0][0], rect, Color(tone.r * 0.3, tone.g * 0.3, tone.b * 0.3, 0.85), scale, false)
	draw_style(canvas, TOOLBAR_SLOT[1][0], rect, tone, scale, false)


# ---- What Bf2Art hands over ----

# Chat bubbles (Galaxies' over the head, ui_rebel_chat_bubbles): what's
# said is its plain rounded bubble, a yell its scream's burst, each with its
# spout down to the speaker; the text dark on their white, a yell's a dark
# orange. [bubble, spout, art pixels of the spout over the bubble's bottom
# edge (to its rim: the burst's spikes leave room under it)] by whether it's
# a yell.
const BUBBLES := {false: ["styles.chatbubbles.rect.default.rs", "styles.chatbubbles.spout.default", 3.0],
		true: ["styles.chatbubbles.rect.scream.rs", "styles.chatbubbles.spout.shout", 11.0]}
const BUBBLE_TEXT := Color(0.07, 0.07, 0.09)
const BUBBLE_YELL_TEXT := Color(0.6, 0.2, 0.04)
const BUBBLE_ROOM := Vector2(4, 1)  # art pixels round the text, inside the bubble's own margin


# Room round a bubble's text, in pixels: [left, top, right, bottom] (the
# bubble style's margin and BUBBLE_ROOM).
func bubble_margins(canvas: CanvasItem, yell: bool) -> Array:
	var scale := art_scale(canvas)
	var style: Dictionary = _styles.get("rectanglestyle", {}).get(BUBBLES[yell][0], {})
	var m: Array = style.get("margin", [5, 5, 5, 5])
	return [(float(m[0]) + BUBBLE_ROOM.x) * scale, (float(m[1]) + BUBBLE_ROOM.y) * scale,
			(float(m[2]) + BUBBLE_ROOM.x) * scale, (float(m[3]) + BUBBLE_ROOM.y) * scale]


# How far a bubble's spout reaches under it, in pixels.
func bubble_tail(canvas: CanvasItem, yell: bool) -> float:
	var spout := image_atlas(BUBBLES[yell][1])
	return (spout.region.size.y - float(BUBBLES[yell][2])) * art_scale(canvas) if spout != null else 0.0


func bubble_text_color(yell: bool) -> Color:
	return BUBBLE_YELL_TEXT if yell else BUBBLE_TEXT


# A bubble over `box`, its spout down from its bottom edge at `spout_x`.
func draw_chat_bubble(canvas: CanvasItem, box: Rect2, spout_x: float, yell: bool, alpha: float) -> void:
	var scale := art_scale(canvas)
	var tint := Color(1, 1, 1, alpha)
	draw_style(canvas, BUBBLES[yell][0], box, tint, scale)
	var spout := image_atlas(BUBBLES[yell][1])
	if spout != null:
		var size := spout.region.size * scale
		canvas.draw_texture_rect(spout, Rect2(Vector2(spout_x - size.x * 0.5, box.end.y - float(BUBBLES[yell][2]) * scale), size),
				false, tint)


# A frame in place of Battlefront's `style`: true if the skin drew it (false
# for a style it has no stand-in for: Bf2Art draws Battlefront's).
func draw_frame(canvas: CanvasItem, rect: Rect2, style: String, tint: Color) -> bool:
	var layers: Array = FRAMES.get(style, [])
	if layers.is_empty():
		return false
	draw_layers(canvas, layers, rect, tint)
	return true


# A button: Galaxies' HUD button in its state (disabled, hovered, selected,
# or not), its label in the button style's colour for that state.
func draw_button(canvas: CanvasItem, rect: Rect2, label: String, highlighted: bool, header: bool,
		font_name: String, enabled: bool, hovered: bool, bf2_line: float, max_width := -1.0) -> void:
	var family := HEADER_BUTTON if header else BUTTON
	var state := "default"
	if not enabled:
		state = "disabled"
	elif hovered:
		state = "hover"
	elif highlighted:
		state = "selected"
	var path := "%s.%s.rs" % [family, state]
	if not has_style(path):
		path = "%s.default.rs" % family
	draw_style(canvas, path, rect, Color.WHITE, art_scale(canvas))
	var button: Dictionary = _styles.get("buttonstyle", {}).get(BUTTON + ".style", {})
	var text_key: String = {"default": "normaltextcolor", "disabled": "disabledtextcolor", "hover": "mouseovertextcolor",
			"selected": "selectedtextcolor"}[state]
	var pal_key: String = {"default": "palnormaltext", "disabled": "paldisabledtext", "hover": "palhovertext",
			"selected": "palselectedtext"}[state]
	var tone := Color.html(str(button.get(text_key, "#2FF4FF")))
	if button.has(pal_key):
		tone = color(str(button[pal_key]), tone)
	var scale := rect.size.y / 40.0
	draw_text(canvas, font_name, bf2_line, label,
			Vector2(rect.get_center().x, rect.get_center().y - bf2_line * scale * 0.5), scale, "Center", tone, false, max_width)


# A list's scroll bar: Galaxies' HUD scroll track and thumb.
func draw_scrollbar(canvas: CanvasItem, track: Rect2, thumb: Rect2) -> void:
	var scale := art_scale(canvas)
	draw_style(canvas, SCROLL_TRACK, track, Color.WHITE, scale)
	draw_style(canvas, SCROLL_THUMB, thumb, Color.WHITE, scale)


# ---- Text ----

# The Galaxies font Battlefront's `font_name` is drawn in at `scale` (its
# line `bf2_line` units): [font, scale of its glyphs, how far down the line
# its glyphs start].
func _pick(font_name: String, bf2_line: float, scale: float) -> Array:
	var face: Array = FONT_FACES.get(font_name, ["verdana", 0.9])
	var sizes: Array = _faces.get(face[0], _faces.get("verdana", []))
	if sizes.is_empty():
		return []
	var line := bf2_line * scale
	var target := line * float(face[1])
	# The tallest no taller (drawn up, never down: Verdana's one-pixel l, i
	# and ' vanish drawn under a pixel wide), or the smallest.
	var pick: Array = sizes[0]
	for entry: Array in sizes:
		if float(entry[0]) <= target:
			pick = entry
	var font: Dictionary = _fonts[pick[1]]
	var sub := target / float(font["line"])
	return [font, sub, (line - target) * 0.5]


# How wide text is, squeezed to `max_width` if one is given (squeeze).
func text_width(font_name: String, bf2_line: float, text: String, scale: float, max_width := -1.0) -> float:
	var width := _natural_width(font_name, bf2_line, text, scale)
	return width * squeeze(width, max_width)


func _natural_width(font_name: String, bf2_line: float, text: String, scale: float) -> float:
	var picked := _pick(font_name, bf2_line, scale)
	if picked.is_empty():
		return 0.0
	var glyphs: Dictionary = picked[0]["glyphs"]
	var width := 0.0
	for c in text:
		var glyph: Array = glyphs.get(c.unicode_at(0), [])
		width += float(glyph[2]) if not glyph.is_empty() else 0.0
	return width * float(picked[1])


# Text wider in Verdana than in Battlefront's font (`max_width`: its width
# there) is narrowed to it, so the skin's text fits wherever Battlefront's
# does (the screens' layouts are Battlefront's). Verdana runs up to about 6%
# wider on 99 in 100 of the game's strings (14% on short codes like DS-10-9);
# never past SQUEEZE_MOST (characters Battlefront's font lacks count nothing
# there).
const SQUEEZE_MOST := 0.85

static func squeeze(width: float, max_width: float) -> float:
	if max_width < 0.0 or width <= max_width or width <= 0.0:
		return 1.0
	return maxf(SQUEEZE_MOST, max_width / width)


# Text in Galaxies' font for Battlefront's `font_name`, in the same line
# box Battlefront's text would fill (its top at `at.y`), aligned on `at.x`.
# Galaxies' text had no drop shadow; `shadow` gives it a faint one.
func draw_text(canvas: CanvasItem, font_name: String, bf2_line: float, text: String, at: Vector2, scale: float,
		align := "Left", tone := Color.WHITE, shadow := false, max_width := -1.0) -> void:
	var picked := _pick(font_name, bf2_line, scale)
	if picked.is_empty():
		return
	var font: Dictionary = picked[0]
	var sub: float = picked[1]
	var natural := _natural_width(font_name, bf2_line, text, scale)
	var narrow := squeeze(natural, max_width)
	var across := Vector2(sub * narrow, sub)
	var width := natural * narrow
	var x := at.x - (width * 0.5 if align == "Center" else (width if align == "Right" else 0.0))
	var y := at.y + float(picked[2])
	var placed: Dictionary = font["placed"]
	for pass_index in (2 if shadow else 1):
		var offset := Vector2(1, 1) * maxf(1.0, sub) if shadow and pass_index == 0 else Vector2.ZERO
		var c := Color(0, 0, 0, tone.a * 0.5) if shadow and pass_index == 0 else tone
		var pen := x
		for ch in text:
			var code := ch.unicode_at(0)
			var found: Variant = placed.get(code)
			if found == null:
				found = _placed_glyph(font, code)
				placed[code] = found
			var glyph: Array = found
			if glyph.is_empty():
				continue
			var region: Rect2 = glyph[1]
			# (On whole pixels: a glyph between two blurs.)
			var spot := (Vector2(pen + float(glyph[2]) * across.x, y + float(glyph[3]) * sub) + offset).round()
			canvas.draw_texture_rect_region(glyph[0], Rect2(spot, (region.size * across).round().max(Vector2.ONE)), region, c)
			pen += float(glyph[4]) * across.x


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


# Galaxies' font for Battlefront's `font_name` as a Godot Font, for Labels
# and the like, set up as Bf2Art.godot_font's are: at a font_size of
# `bf2_line` it's the size Battlefront's would be (its glyphs from the
# Galaxies size nearest twice that, for crisper text on a big screen).
func godot_font(font_name: String, bf2_line: float) -> Font:
	var face: Array = FONT_FACES.get(font_name, ["verdana", 0.9])
	var sizes: Array = _faces.get(face[0], [])
	if sizes.is_empty():
		return null
	var want := bf2_line * float(face[1]) * 2.0
	var pick: Array = sizes[0]
	for entry: Array in sizes:
		if absf(float(entry[0]) - want) < absf(float(pick[0]) - want):
			pick = entry
	var font: Dictionary = _fonts[pick[1]]
	var sub := bf2_line * float(face[1]) / float(font["line"])
	var line := int(bf2_line)
	var file := FontFile.new()
	file.fixed_size = line
	file.fixed_size_scale_mode = TextServer.FIXED_SIZE_SCALE_ENABLED
	var cache_size := Vector2i(line, 0)
	var top := (bf2_line - bf2_line * float(face[1])) * 0.5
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
		var placed := _placed_glyph(font, code)
		if placed.is_empty():
			continue
		var glyph: Array = font["glyphs"][code]
		var region: Rect2 = placed[1]
		file.set_glyph_advance(0, line, code, Vector2(float(glyph[2]) * sub, 0))
		file.set_glyph_offset(0, cache_size, code, Vector2(float(glyph[3]) * sub, top + float(glyph[5]) * sub - ascent))
		file.set_glyph_size(0, cache_size, code, region.size * sub)
		file.set_glyph_uv_rect(0, cache_size, code, region)
		file.set_glyph_texture_idx(0, cache_size, code, int(glyph[1]))
	return file


# ---- Textures and the cursor ----

# Battlefront's textures the screens ask for by name, as Galaxies' images
# (image style paths): none for the rest.
# Galaxies' are white, tinted at use: [image style, palette colour].
const TEXTURES := {
	"bf2_radiobutton_on": ["styles.new.radiobutton.checkedimage", "icondefault"],
	"bf2_radiobutton_off": ["styles.new.radiobutton.uncheckedimage", "icondisabled"],
}


# Galaxies' image for one of Battlefront's texture names, in the scheme's
# colour; null where the skin has none.
func texture_for(name: String) -> Texture2D:
	var key := "tex:%s:%s" % [scheme, name]
	if _textures.has(key):
		return _textures[key]
	var stand_in: Array = TEXTURES.get(name, [])
	var tinted: Texture2D = null
	var atlas: AtlasTexture = image_atlas(stand_in[0]) if not stand_in.is_empty() else null
	if atlas != null:
		var image := atlas.atlas.get_image().get_region(Rect2i(atlas.region))
		if image.is_compressed():
			image.decompress()
		var tone := color(stand_in[1])
		for y in image.get_height():
			for x in image.get_width():
				image.set_pixel(x, y, image.get_pixel(x, y) * tone)
		tinted = ImageTexture.create_from_image(image)
	_textures[key] = tinted
	return tinted


# A slider: Galaxies' horizontal slider groove down `track`, lit up to
# `fraction`, its thumb there. Returns the thumb.
const SLIDER := "styles.new.slider.default.horizontal"


func draw_slider(canvas: CanvasItem, track: Rect2, fraction: float) -> Rect2:
	var scale := art_scale(canvas)
	var fill := clampf(fraction, 0.0, 1.0)
	draw_style(canvas, SLIDER + ".track.rs", track, Color.WHITE, scale)
	draw_style(canvas, SLIDER + ".overlay.rs", Rect2(track.position, Vector2(track.size.x * fill, track.size.y)),
			Color.WHITE, scale)
	var thumb_size := Vector2(minf(13.0 * scale, track.size.x * 0.25), track.size.y + 8.0 * scale)
	var thumb := Rect2(Vector2(track.position.x + track.size.x * fill - thumb_size.x * 0.5,
			track.get_center().y - thumb_size.y * 0.5), thumb_size)
	draw_style(canvas, SLIDER + ".thumb.default.rs", thumb, Color.WHITE, scale)
	return thumb


# An image style as an AtlasTexture of its texture's region; null if none.
func image_atlas(path: String) -> AtlasTexture:
	var image: Dictionary = _styles.get("imagestyle", {}).get(path, {})
	if not image.has("source") or not image.has("sourcerect"):
		return null
	var t := _texture(str(get_meta("dir")), str(image["source"]))
	var r: Array = image["sourcerect"]
	if t == null or r.size() < 4:
		return null
	var atlas := AtlasTexture.new()
	atlas.atlas = t
	atlas.region = Rect2(float(r[0]), float(r[1]), float(r[2]) - float(r[0]), float(r[3]) - float(r[1]))
	return atlas


# Galaxies' pointer: [image, hot spot], or [] if there's none.
func cursor() -> Array:
	var style: Dictionary = _styles.get("cursor", {}).get("styles.cursors.default", {})
	var atlas := image_atlas(str(style.get("imagestyle", "")))
	if atlas == null:
		return []
	var hot: Array = style.get("hotspot", [0, 0])
	return [atlas, Vector2(float(hot[0]), float(hot[1])) if hot.size() >= 2 else Vector2.ZERO]
