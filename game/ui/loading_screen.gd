# Battlefront II's loading screen: obscures world/map loads between
# Main Menu -> Hub, Hub -> Battle Match, and Battle Match -> Hub.
#
# Its art is Battlefront's own (bf2tool export-loadscreens, in
# imported_assets/loadscreens/): a backdrop from the map's load file (tat2's
# mos_1 ... mos_4), load.lvl's tip box and blinking "loading" light, and in
# battles its common tips. load.lvl's config says which load file each map
# uses (spa1 ... spa9 share spa); a planet uses the map of its own (Tatooine
# Mos Eisley's, Naboo Theed's), else Battlefront's title backdrop.
extends "res://ui/bf2_screen.gd"

const LOAD_DIR := "res://imported_assets/loadscreens"
# Galaxies planets with a Battlefront map of their own.
const PLANET_MAPS := {"tatooine": "tat2", "naboo": "nab2", "yavin": "yav1", "endor": "end1"}
# Common tips about what this game hasn't got.
const TIP_SKIP := ["hero", "jedi", "lightsaber", "galactic conquest", "campaign", "force power"]
const TIP_COUNT := 54  # level.common.tips.1 ... 54
const BOX_TINT := Color8(155, 171, 207, 210)  # load.lvl's tip box colour
const TIP_TEXT := Color8(200, 200, 200)

static var pending: Dictionary = {}
static var _data: Dictionary = {}       # loadscreens.json, once read ({} if not exported)
static var _map_loads: Dictionary = {}  # map -> load file stem, from load.lvl's config
static var _battlefield_maps: Dictionary = {}  # battlefield Name (lowercase) -> map folder
static var _last_pick := {}  # {file, name, at}: the main menu's backdrop kept by the session's screen

var title := "MOS EISLEY"
var subtitle := "Loading world..."
const DEFAULT_TIP := "Tip: Use your Multi-Scanner (G) outside Mos Eisley to find mineral, chemical, and gas veins."
var tip := DEFAULT_TIP
var tip_header := ""
var icon_name := "hud_flag_icon"
var backdrop: Texture2D
var progress := 0.0
var sweep := false  # a bar sweeping to and fro under the subtitle (ui/exit_screen.gd: work with no known end)

var _elapsed := 0.0
var _textures := {}
var _tip_box: StyleBoxTexture


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	mouse_filter = Control.MOUSE_FILTER_STOP


# `where`: the battlefield's name, a Battlefront map (tat2) or a planet
# (Tatooine); empty: guessed from the title. A battle's tip is one of
# Battlefront's; elsewhere `new_tip`, or ours.
func show_loading(new_title: String, new_subtitle: String, new_icon := "hud_flag_icon", new_tip := "",
		where := "", battle := false) -> void:
	title = new_title
	subtitle = new_subtitle
	icon_name = new_icon if new_icon != "" else "hud_flag_icon"
	var load_file := load_file_for(where if where != "" else new_title)
	backdrop = _pick_backdrop(load_file)
	tip_header = ""
	tip = new_tip if new_tip != "" else DEFAULT_TIP
	if new_tip == "" and battle:
		_pick_battle_tip()
	progress = 0.25
	_elapsed = 0.0
	visible = true
	queue_redraw()


func _process(delta: float) -> void:
	if not visible:
		return
	_elapsed += delta
	progress = minf(0.95, 0.25 + _elapsed * 0.35)
	queue_redraw()


# The load file (load/<stem>.lvl) whose backdrops cover `where`: a
# battlefield's name, a map, a planet or a title naming one; "common" (the
# title backdrop) for anything else.
static func load_file_for(where: String) -> String:
	_read_data()
	var key := where.to_lower().strip_edges()
	var map := battlefield_map(where)
	if map == "":
		map = key
		for planet: String in PLANET_MAPS:
			if key.contains(planet):
				map = PLANET_MAPS[planet]
				break
	var maps: Dictionary = _data.get("maps", {})
	var stem := str(_map_loads.get(map, map))
	return stem if maps.has(stem) else "common"


# The Battlefront map (tat2) of the battlefield named `name`, from its
# game/battlefields file's Map line; "" if none is named so.
static func battlefield_map(name: String) -> String:
	if _battlefield_maps.is_empty():
		var dir := DirAccess.open("res://battlefields")
		if dir != null:
			for file in dir.get_files():
				if not file.ends_with(".ini"):
					continue
				var bf_name := ""
				var map := ""
				for line in FileAccess.get_file_as_string("res://battlefields/" + file).split("\n"):
					line = line.strip_edges()
					if bf_name == "" and line.begins_with("Name") and line.contains("="):
						bf_name = line.get_slice("=", 1).strip_edges().to_lower()
					elif map == "" and line.begins_with("Map") and line.contains("="):
						map = line.get_slice("=", 1).strip_edges().get_base_dir().get_file().to_lower()
				if bf_name != "" and map != "" and not _battlefield_maps.has(bf_name):
					_battlefield_maps[bf_name] = map
		if _battlefield_maps.is_empty():
			_battlefield_maps[""] = ""
	return str(_battlefield_maps.get(name.to_lower().strip_edges(), ""))


static func _read_data() -> void:
	if not _data.is_empty():
		return
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(LOAD_DIR.path_join("loadscreens.json")))
	_data = parsed if parsed is Dictionary else {"maps": {}}
	# load.lvl's Map records: a map's name, then its load file ("load\tat2").
	for record: Dictionary in _data.get("layout", []):
		if str(record.get("keyword", "")) != "Map":
			continue
		for child: Dictionary in record.get("children", []):
			var value := str(child.get("text", ""))
			if value.to_lower().begins_with("load\\"):
				_map_loads[str(record.get("text", "")).to_lower()] = value.substr(5).to_lower()


func _texture(name: String) -> Texture2D:
	if not _textures.has(name):
		var path := ProjectSettings.globalize_path(LOAD_DIR.path_join("textures").path_join(name + ".png"))
		var image := Image.load_from_file(path) if FileAccess.file_exists(path) else null
		_textures[name] = ImageTexture.create_from_image(image) if image != null else null
	return _textures[name]


func _pick_backdrop(load_file: String) -> Texture2D:
	var names: Array = _data.get("maps", {}).get(load_file, [])
	if names.is_empty():
		return null
	var name := str(names[randi() % names.size()])
	if _last_pick.get("file", "") == load_file and Time.get_ticks_msec() - int(_last_pick.get("at", 0)) < 15000:
		name = str(_last_pick["name"])
	_last_pick = {"file": load_file, "name": name, "at": Time.get_ticks_msec()}
	return _texture(name)


# One of Battlefront's common tips ("Tips and Tricks:    ..."), its header
# apart.
func _pick_battle_tip() -> void:
	if art == null:
		return
	var order := range(1, TIP_COUNT + 1)
	order.shuffle()
	for i: int in order:
		var key := "level.common.tips.%d" % i
		var text: String = art.localize(key)
		if text == key:
			continue
		var lower := text.to_lower()
		if TIP_SKIP.any(func(word: String) -> bool: return lower.contains(word)):
			continue
		text = text.replace("�", " ").replace(" ", " ")
		var colon := text.find(":")
		if colon >= 0 and colon < 24:
			tip_header = text.substr(0, colon + 1).strip_edges()
			text = text.substr(colon + 1)
		while text.contains("  "):
			text = text.replace("  ", " ")
		tip = text.strip_edges()
		return


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color.BLACK)
	if backdrop != null:
		# The art is 16:9 squeezed into the texture's middle three quarters
		# (letterboxed on a 4:3 screen): that band, covering the window.
		var band := Rect2(0.0, backdrop.get_height() * 0.125, backdrop.get_width(), backdrop.get_height() * 0.75)
		var aspect := 16.0 / 9.0
		var screen_aspect := size.x / maxf(1.0, size.y)
		var src := band
		if screen_aspect > aspect:
			src.size.y = band.size.y * aspect / screen_aspect
			src.position.y += (band.size.y - src.size.y) * 0.5
		else:
			src.size.x = band.size.x * screen_aspect / aspect
			src.position.x += (band.size.x - src.size.x) * 0.5
		draw_texture_rect_region(backdrop, Rect2(Vector2.ZERO, size), src)
	else:
		draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0.02, 0.03, 0.06, 1.0)))

	# The tip box, at the bottom.
	var box_w := minf(size.x - 40.0 * u, 640.0 * u)
	var max_w := box_w - 36.0 * u
	var lines := _wrap(tip, "gamefont_tiny", max_w)
	var line_h: float = art.line_height("gamefont_tiny", u) + 2.0 * u
	var header_h: float = art.line_height("gamefont_small", u) + 4.0 * u if tip_header != "" else 0.0
	var box_h: float = 22.0 * u + header_h + lines.size() * line_h
	var box := Rect2(Vector2((size.x - box_w) * 0.5, size.y - box_h - 26.0 * u), Vector2(box_w, box_h))

	# Where to, above the box at its left.
	var title_y: float = box.position.y - art.line_height("gamefont_large", u) - art.line_height("gamefont_small", u) - 10.0 * u
	text("gamefont_large", title.to_upper(), Vector2(box.position.x + 4.0 * u, title_y), "Left", ACCENT)
	text("gamefont_small", subtitle, Vector2(box.position.x + 6.0 * u,
			title_y + art.line_height("gamefont_large", u) + 2.0 * u), "Left", TEXT)
	if sweep:
		var bar := Rect2(Vector2(box.position.x + 6.0 * u, box.position.y - 6.0 * u), Vector2(box_w * 0.5, 3.0 * u))
		draw_rect(bar, ui(BAR_TRACK))
		var part := bar.size.x * 0.3
		var along := pingpong(_elapsed * 0.9, 1.0)
		draw_rect(Rect2(bar.position + Vector2((bar.size.x - part) * along, 0.0), Vector2(part, bar.size.y)), ui(ACCENT))

	draw_rect(box.grow(-4.0 * u), ui(Color(0.0, 0.0, 0.0, 0.35)))  # the tip legible over a bright backdrop
	var style := _tip_style()
	if style != null:
		draw_style_box(style, box)
	else:
		frame(box, "border_3_pieces")
	var ty := box.position.y + 11.0 * u
	if tip_header != "":
		text("gamefont_small", tip_header, Vector2(box.get_center().x, ty), "Center", ACCENT)
		ty += header_h
	for ln in lines:
		text("gamefont_tiny", ln, Vector2(box.get_center().x, ty), "Center", TIP_TEXT)
		ty += line_h

	# The blinking light, at the bottom right.
	var light := _texture("loading")
	if light != null:
		var glow := 0.55 + 0.45 * sin(_elapsed * TAU * 1.2)
		var s := 24.0 * u
		draw_texture_rect(light, Rect2(Vector2(size.x - s - 14.0 * u, size.y - s - 14.0 * u), Vector2(s, s)),
				false, Color(1, 1, 1, glow))


func _tip_style() -> StyleBoxTexture:
	if _tip_box == null:
		var t := _texture("loadtipsbox_pieces")
		if t == null:
			return null
		_tip_box = StyleBoxTexture.new()
		_tip_box.texture = t
		for side in [SIDE_LEFT, SIDE_TOP, SIDE_RIGHT, SIDE_BOTTOM]:
			_tip_box.set_texture_margin(side, 12.0)  # load.lvl: its pieces 12 x 12
		_tip_box.modulate_color = BOX_TINT
	return _tip_box


func _wrap(value: String, font: String, max_w: float) -> PackedStringArray:
	var lines := PackedStringArray()
	var line := ""
	for w in value.split(" ", false):
		var cand := w if line == "" else line + " " + w
		if line != "" and art.text_width(font, cand, u) > max_w:
			lines.append(line)
			line = w
		else:
			line = cand
	if line != "":
		lines.append(line)
	return lines
