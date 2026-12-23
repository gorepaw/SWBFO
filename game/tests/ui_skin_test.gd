# The Galaxies UI skin (docs/GALAXIES_UI_SKIN.md, game/ui/swg_skin.gd):
# everything it names is in the export (swgtool export-ui-skin), every
# colour scheme it offers has the palette colours it uses, the screens' art
# follows the skin while the HUD's stays Battlefront's, text keeps
# Battlefront's line heights and about its widths (so the layouts hold),
# and the settings turn it on and off with its sounds.
#
#   godot --headless --path game --script res://tests/ui_skin_test.gd
extends SceneTree

const SwgSkin = preload("res://ui/swg_skin.gd")
const Bf2Art = preload("res://ui/bf2_art.gd")
const Settings = preload("res://ui/settings.gd")
const UiSounds = preload("res://audio/ui_sounds.gd")
const HUD_DIR := "res://imported_assets/hud"
const SAMPLE := "Fine Carbine, 2 sockets (Mk III): 1,250 credits"

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


func _initialize() -> void:
	var skin: RefCounted = SwgSkin.load_from()
	_check(skin != null, "the skin is exported (imported_assets/ui/swg_skin/skin.json)")
	var art: RefCounted = Bf2Art.load_from(HUD_DIR)
	_check(art != null, "Battlefront's UI is exported")
	if skin == null or art == null:
		_finish()
		return
	_check_names(skin)
	_check_schemes(skin)
	_check_art(skin, art)
	_check_settings()
	_finish()


# Every style, image and font the skin draws with is in the export.
func _check_names(skin: RefCounted) -> void:
	for style: String in SwgSkin.FRAMES:
		for layer: Array in SwgSkin.FRAMES[style]:
			_check(skin.has_style(layer[0]), "%s's %s is exported" % [style, layer[0]])
			_check(not skin._style_pieces(layer[0]).is_empty(), "%s has pieces with textures" % layer[0])
	for family: String in [SwgSkin.BUTTON, SwgSkin.HEADER_BUTTON]:
		_check(skin.has_style(family + ".default.rs"), family + "'s default look is exported")
	for state in ["hover", "selected", "disabled"]:
		_check(skin.has_style("%s.%s.rs" % [SwgSkin.BUTTON, state]), "the button's %s look is exported" % state)
	_check(skin._styles.get("buttonstyle", {}).has(SwgSkin.BUTTON + ".style"), "the button's text colours are exported")
	for path: String in [SwgSkin.SCROLL_TRACK, SwgSkin.SCROLL_THUMB, SwgSkin.SLIDER + ".track.rs",
			SwgSkin.SLIDER + ".overlay.rs", SwgSkin.SLIDER + ".thumb.default.rs"]:
		_check(skin.has_style(path), path + " is exported")
	for name: String in SwgSkin.TEXTURES:
		_check(skin.texture_for(name) != null, "Battlefront's %s has its Galaxies stand-in" % name)
	_check(not skin.cursor().is_empty(), "Galaxies' pointer is exported")
	# The open-world HUD's status box (Tier 2), its bars' rounded ends (one
	# of them a mirrored piece) both there.
	for path: String in [SwgSkin.HAM_PLATE, SwgSkin.HAM_CORNER, SwgSkin.HAM_STRIP, SwgSkin.HAM_BODY]:
		_check(skin.has_style(path), path + " is exported")
	var ends: Dictionary = skin._style_pieces(SwgSkin.HAM_BODY)
	_check(ends.has("w") and ends.has("e") and (ends["w"][1] as Rect2).size == (ends["e"][1] as Rect2).size,
			"a HAM bar's left end is its right end mirrored")
	var ring: Array = skin.radar_ring(50.0)
	_check(not ring.is_empty() and ring[0] != null, "the radar's ring is exported (ui_radar_2, a HUD layout's texture)")
	for kind: String in ["soldier", "giver", "terminal", "waypoint", "friend"]:
		var blip: Array = skin.radar_blip(kind, 64.0)
		_check(not blip.is_empty() and (blip[2] as Vector2).x > 0.0, "the radar's %s blip is there (ui_rebel_final)" % kind)
	for planet: String in SwgSkin.PLANET_MAPS:
		_check(skin.planet_map("Somewhere, " + planet.capitalize()) != null,
				"Galaxies' planetary map of %s is exported (ui_map_%s)" % [planet, planet])
	_check(skin.planet_map("Mos Eisley, Tatooine") == skin.planet_map("Tatooine")
			and skin.planet_map("Dungeon1") == null, "a planet's map by the map's title's end; none for a dungeon")
	for yell: bool in [false, true]:
		var bubble: Array = SwgSkin.BUBBLES[yell]
		_check(skin.has_style(bubble[0]) and skin.image_atlas(bubble[1]) != null,
				"the chat bubble and its spout are exported (%s)" % bubble[0])
	for font: String in SwgSkin.FONT_FACES:
		_check(not skin._pick(font, 16.0, 1.0).is_empty(), "%s has a Galaxies face" % font)


# Every scheme offered is a palette with the colours the skin asks for.
func _check_schemes(skin: RefCounted) -> void:
	var keys := ["text1", "header", "highlight"]
	for pair: Array in SwgSkin.COLOR_ROLES:
		keys.append(pair[1])
	for style: String in SwgSkin.FRAMES:
		for layer: Array in SwgSkin.FRAMES[style]:
			if str(layer[1]) != "" and not str(layer[1]).begins_with("#"):
				keys.append(layer[1])
	for name: String in SwgSkin.TEXTURES:
		keys.append(SwgSkin.TEXTURES[name][1])
	for kind: String in SwgSkin.HAM_COLORS:
		if not str(SwgSkin.HAM_COLORS[kind]).begins_with("#"):
			keys.append(SwgSkin.HAM_COLORS[kind])
	for scheme: Array in SwgSkin.SCHEMES:
		_check(skin._palettes.has(scheme[0]), "the %s scheme is a Galaxies palette" % scheme[0])
		skin.set_scheme(scheme[0])
		for key: String in keys:
			_check(skin._palette.has(key), "%s has %s" % [scheme[0], key])
	skin.set_scheme(SwgSkin.SCHEMES[0][0])
	# Battlefront's text colour becomes the scheme's, keeping its alpha.
	var text := skin.remap(Color(0.85, 0.9, 1.0, 0.5)) as Color
	_check(text.is_equal_approx(Color(skin.color("text1"), 0.5)), "Battlefront's text colour becomes text1 (%s)" % text)
	_check(skin.remap(Color.RED) == Color.RED, "another colour stays")
	# The screens' steel-blue fills take each scheme's window hue, keeping
	# their brightness and alpha; greys, vivid team blues and other hues stay.
	var panel := Color(0.04, 0.06, 0.09, 0.6)
	for scheme: Array in SwgSkin.SCHEMES:
		skin.set_scheme(scheme[0])
		var tinted := skin.remap(panel) as Color
		_check(is_equal_approx(tinted.h, skin.color("back5").h) and is_equal_approx(tinted.v, panel.v)
				and is_equal_approx(tinted.a, panel.a), "%s tints a panel fill to its window hue (%s)" % [scheme[0], tinted])
	skin.set_scheme(SwgSkin.SCHEMES[0][0])
	for kept: Color in [Color(0, 0, 0, 0.55), Color(0.5, 0.5, 0.5), Color(0.2, 0.45, 1.0), Color(1.0, 0.45, 0.35), Color(0.45, 0.85, 0.5)]:
		_check(skin.remap(kept) == kept, "%s stays" % kept)


# The screens' view follows the skin; the HUD's art doesn't.
func _check_art(skin: RefCounted, art: RefCounted) -> void:
	var view: RefCounted = art.ui_view()
	_check(view != art and view.skinnable and not art.skinnable, "the screens get a skinnable view of the HUD's art")
	_check(view.ui_view() == view and art.ui_view() == view, "the view is made once")
	var widths := {}
	for font: String in SwgSkin.FONT_FACES:
		widths[font] = art.text_width(font, SAMPLE, 1.8)
	Bf2Art.set_ui_skin(skin)
	_check(view.skin() == skin and art.skin() == null, "only the view follows the skin")
	for font: String in SwgSkin.FONT_FACES:
		_check(is_equal_approx(view.line_height(font, 1.8), art.line_height(font, 1.8)),
				"%s keeps Battlefront's line height" % font)
		var ratio: float = view.text_width(font, SAMPLE, 1.8) / maxf(1.0, widths[font])
		_check(ratio > 0.8 and ratio < 1.15, "%s's text is about Battlefront's width (%.2f of it)" % [font, ratio])
		# Never wider than Battlefront's (the layouts are Battlefront's): text
		# Verdana runs wider is narrowed to it, at any scale.
		for scale: float in [1.2, 1.28, 1.8, 2.4]:
			for sample: String in [SAMPLE, "DS-10-9", "IG-88", "Weed III", "...And Found", "WWWWMMMM"]:
				Bf2Art.set_ui_skin(null)
				var bf2: float = view.text_width(font, sample, scale)
				Bf2Art.set_ui_skin(skin)
				_check(view.text_width(font, sample, scale) <= bf2 + 0.01,
						"%s's \"%s\" at %.2f is no wider than Battlefront's" % [font, sample, scale])
		_check(is_equal_approx(art.text_width(font, SAMPLE, 1.8), widths[font]), "the HUD's %s stays Battlefront's" % font)
	_check(view.godot_font("gamefont_small") != null and view.godot_font("gamefont_small") != art.godot_font("gamefont_small"),
			"Labels get Galaxies' font from the view")
	_check(view.texture("bf2_radiobutton_on") != art.texture("bf2_radiobutton_on"), "a radio button is Galaxies'")
	_check(view.texture("hud_objective_icon") == art.texture("hud_objective_icon"), "a texture with no stand-in stays")
	Bf2Art.set_ui_skin(null)
	_check(view.skin() == null and is_equal_approx(view.text_width("gamefont_small", SAMPLE, 1.8), widths["gamefont_small"]),
			"with the skin off the view is Battlefront's again")


# The settings turn the skin on and off, with its sounds.
func _check_settings() -> void:
	var settings := Settings.new()
	settings.ui_skin = Settings.SKIN_GALAXIES
	settings.ui_scheme = 2
	settings.apply_ui_skin()
	_check(Bf2Art.ui_skin != null and UiSounds.galaxies, "Galaxies turns the skin and its sounds on")
	if Bf2Art.ui_skin != null:
		_check(Bf2Art.ui_skin.scheme == SwgSkin.SCHEMES[2][0], "in the scheme chosen")
	settings.ui_skin = Settings.SKIN_BF2
	settings.apply_ui_skin()
	_check(Bf2Art.ui_skin == null and not UiSounds.galaxies, "Battlefront II turns them off")


func _finish() -> void:
	print("ui_skin_test: ", "PASS" if _failures == 0 else "%d FAILED" % _failures)
	quit(1 if _failures > 0 else 0)
