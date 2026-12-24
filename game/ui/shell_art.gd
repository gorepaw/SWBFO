# Battlefront II's front end, for the title and character select: shell.lvl's
# own textures (bf2tool export-shell, imported_assets/shell/textures: the
# interface's blueprint backdrop iface_bg_1, star_flare, the planet halo,
# the four sides' seals), each with a stand-in from the HUD's export
# (imported_assets/hud) where an install hasn't exported the shell yet; and
# the shell's glowing title bar (common.lvl's titlebar_l and titlebar_r).
extends RefCounted

const SHELL_DIR := "res://imported_assets/shell/textures"
const HUD_DIR := "res://imported_assets/hud/textures"
const STAND_INS := {"star_flare": "lightglow", "planetgraphic_halo": "whitecircle", "seal_all": "all_icon",
		"seal_imp": "imp_icon", "seal_rep": "rep_icon", "seal_cis": "cis_icon"}
# iface_bg_1's blueprint as a share of the texture: below its black band and
# above the logo in its lower left corner, which isn't ours to show.
const BLUEPRINT := Rect2(0.0, 0.11, 1.0, 0.58)
const TITLE_TEXT := Color(0.85, 0.9, 1.0)  # (Bf2Screen.TEXT)

static var _textures := {}


# A shell texture by name ("seal_imp"), its HUD stand-in if it isn't
# exported (STAND_INS), or null.
static func texture(name: String) -> Texture2D:
	var t := _load(SHELL_DIR, name)
	if t == null and STAND_INS.has(name):
		t = _load(HUD_DIR, STAND_INS[name])
	return t


static func hud_texture(name: String) -> Texture2D:
	return _load(HUD_DIR, name)


static func _load(dir: String, name: String) -> Texture2D:
	var key := dir + "/" + name
	if not _textures.has(key):
		var path := ProjectSettings.globalize_path(dir.path_join(name + ".png"))
		var image := Image.load_from_file(path) if FileAccess.file_exists(path) else null
		_textures[key] = ImageTexture.create_from_image(image) if image != null else null
	return _textures[key]


# The shell's title bar across `rect` (as tall as it's drawn): titlebar_l's
# left end, titlebar_r's right, the bar between them stretched from
# titlebar_r's plain run, and `label` in its middle. A frame where the HUD
# isn't exported. `screen` is a Bf2Screen.
static func draw_titlebar(screen: Control, rect: Rect2, label: String) -> void:
	var art: RefCounted = screen.art
	var left: Texture2D = art.texture("titlebar_l") if art != null else null
	var right: Texture2D = art.texture("titlebar_r") if art != null else null
	var h := rect.size.y
	if left == null or right == null or rect.size.x < h * 4.0:
		screen.frame(rect, "border_popup")
	else:
		var cap := h * float(left.get_width()) / maxf(1.0, float(left.get_height()))
		var tex_h := float(right.get_height())
		var run := Rect2(right.get_width() * 0.06, 0.0, right.get_width() * 0.25, tex_h)
		screen.draw_rect(rect.grow_individual(-cap * 0.3, -h * 0.18, -cap * 0.3, -h * 0.18), Color(0.0, 0.02, 0.06, 0.75))
		screen.draw_texture_rect(left, Rect2(rect.position, Vector2(cap, h)), false)
		screen.draw_texture_rect_region(right, Rect2(rect.position.x + cap, rect.position.y, rect.size.x - cap * 2.0, h), run)
		screen.draw_texture_rect(right, Rect2(rect.end.x - cap, rect.position.y, cap, h), false)
	var u: float = screen.u
	screen.text("gamefont_medium", label, Vector2(rect.get_center().x, rect.get_center().y - art.line_height("gamefont_medium", u) * 0.5),
			"Center", TITLE_TEXT)


# iface_bg_1's blueprint (an AT-ST's plans) filling `rect`, cut to its
# shape from BLUEPRINT's middle, in `tint`. False if it isn't exported.
static func draw_blueprint(screen: Control, rect: Rect2, tint: Color) -> bool:
	var t := texture("iface_bg_1")
	if t == null or rect.size.y <= 0.0:
		return false
	var full := Vector2(t.get_size())
	var src := Rect2(BLUEPRINT.position * full, BLUEPRINT.size * full)
	var aspect := rect.size.x / rect.size.y
	var w := minf(src.size.x, src.size.y * aspect)
	var h := w / aspect
	src = Rect2(src.position + (src.size - Vector2(w, h)) * 0.5, Vector2(w, h))
	screen.draw_texture_rect_region(t, rect, src, tint)
	return true
