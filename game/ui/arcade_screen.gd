# An arcade cabinet: a "gambling" service whose Name contains "Arcade", at
# one of the casinos' slot machine terminals. It runs the one of the GAMES
# its Name gives ("Arcade: Brickbreaker") in Battlefront II's frame: the
# picture at the left, a field of lit and dark pixels (arcade/arcade_field.gd) shown on a
# one-colour CRT (rendering/arcade_crt.gdshader); the best score and the
# controls at the right.
#
# Free to play, and it pays nothing: the game runs here, not on the server,
# so its score is only this player's own. The best is kept on this computer
# (BEST_FILE).
#
#   screen.open_cabinet(name, detail)
#   signal closed
#
# Leaving in the middle of a game pauses it; the next visit to a cabinet of
# that game goes on with it.
extends "res://ui/bf2_screen.gd"

signal closed

const ArcadeField = preload("res://ui/arcade/arcade_field.gd")
const ArcadeGame = preload("res://ui/arcade/arcade_game.gd")
const ArcadeSounds = preload("res://ui/arcade/arcade_sounds.gd")
const CRT := preload("res://rendering/arcade_crt.gdshader")
const GAMES := {
	"brickbreaker": preload("res://ui/arcade/brickbreaker.gd"),
}
const BEST_FILE := "user://arcade.cfg"
const MOST_STEPS := 12      # a frame: a long hitch slows the game rather than skipping it on
const TRAIL_SECONDS := 1.0 / 60.0  # between the pictures the phosphor remembers
const WARM_UP := 0.55       # s for the picture to open
const JOLT_SECONDS := 0.45

var detail := ""            # whose cabinet it is, as the service says
var game: ArcadeGame
var best := 0
var best_file := BEST_FILE  # (a test's own)

var _id := ""
var _games := {}            # id -> its ArcadeGame, kept between visits
var _field := ArcadeField.new()
var _frames: Array[ImageTexture] = []  # the last four pictures, newest first
var _tube: ColorRect
var _crt: ShaderMaterial
var _sounds: ArcadeSounds
var _owed := 0.0            # seconds not stepped yet
var _trail_owed := 0.0
var _pointer := -1.0        # where the mouse moved to across the field, until a step takes it
var _power := 1.0
var _jolt := 0.0
var _shown := ""            # what the side panel last showed


func _init(shared_art: RefCounted = null) -> void:
	super(shared_art)
	_crt = ShaderMaterial.new()
	_crt.shader = CRT
	_crt.set_shader_parameter("field_size", Vector2(ArcadeField.W, ArcadeField.H))
	for i in 4:
		_frames.append(ImageTexture.create_from_image(_field.image))
	_tube = ColorRect.new()
	_tube.material = _crt
	_tube.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(_tube)
	_sounds = ArcadeSounds.new()
	add_child(_sounds)
	visibility_changed.connect(_on_visibility)
	_insert("brickbreaker")


# The game `id` is put in the cabinet (unknown: the first there is).
func _insert(id: String) -> void:
	_id = id if GAMES.has(id) else str(GAMES.keys()[0])
	if not _games.has(_id):
		_games[_id] = GAMES[_id].new()
	game = _games[_id]
	_crt.set_shader_parameter("phosphor", game.phosphor())


func open_cabinet(p_name: String, p_detail: String) -> void:
	detail = p_detail
	var id := ""
	for known: String in GAMES:
		if p_name.to_lower().contains(known):
			id = known
	_insert(id)
	game.cues.clear()
	best = _load_best()
	_owed = 0.0
	_pointer = -1.0
	_power = 0.0
	_jolt = 0.0
	_shown = ""
	_field.clear()
	for t in _frames:
		t.update(_field.image)
	visible = true
	if is_inside_tree():
		grab_focus()
	queue_redraw()


func _on_visibility() -> void:
	if visible or game == null:
		return
	if game.playing():
		game.paused = true
	_sounds.stop()
	_keep_best()


func _load_best() -> int:
	var file := ConfigFile.new()
	return int(file.get_value(_id, "best", 0)) if file.load(best_file) == OK else 0


func _keep_best() -> void:
	if game.score <= best:
		return
	best = game.score
	var file := ConfigFile.new()
	file.load(best_file)  # (the other games' stay)
	file.set_value(_id, "best", best)
	file.save(best_file)


func _process(delta: float) -> void:
	if not visible or game == null:
		return
	# The chat had the keys and let them go: they're the cabinet's again.
	# While it has them, the game waits.
	var holder := get_viewport().gui_get_focus_owner()
	if holder == null:
		grab_focus()
	elif holder != self and game.playing():
		game.paused = true
	_advance(delta, _keys() if holder == self else 0.0)
	_power = minf(1.0, _power + delta / WARM_UP)
	_jolt = maxf(game.jolt, _jolt - delta / JOLT_SECONDS)
	game.jolt = 0.0
	_crt.set_shader_parameter("power", _power)
	_crt.set_shader_parameter("jolt", _jolt)
	for cue in game.cues:
		_sounds.play(cue, game.get("chain_pitch") if cue == &"brick" else 1.0)
	game.cues.clear()
	if not game.playing() and game.score > best:
		_keep_best()
	# (The panel's only painted again when something on it changes.)
	var showing := "%d %d %s %s" % [game.score, best, game.playing(), game.paused]
	if showing != _shown:
		_shown = showing
		queue_redraw()


func _keys() -> float:
	var right := Input.is_physical_key_pressed(KEY_D) or Input.is_physical_key_pressed(KEY_RIGHT)
	var left := Input.is_physical_key_pressed(KEY_A) or Input.is_physical_key_pressed(KEY_LEFT)
	return float(right) - float(left)


func _advance(delta: float, move: float) -> void:
	_owed = minf(_owed + delta, MOST_STEPS * ArcadeGame.STEP)
	while _owed >= ArcadeGame.STEP:
		_owed -= ArcadeGame.STEP
		game.step(move, _pointer)
		_pointer = -1.0
	_trail_owed += delta
	if _trail_owed < TRAIL_SECONDS * 0.9:
		return  # (a faster screen than the tube's 60 pictures a second)
	_trail_owed = 0.0
	game.paint(_field)
	_frames.push_front(_frames.pop_back())
	_frames[0].update(_field.image)
	for i in 4:
		_crt.set_shader_parameter(["field", "past1", "past2", "past3"][i], _frames[i])


# --- painting -------------------------------------------------------------

func _line(font: String) -> float:
	return float(art.line_height(font, u))


# Where the parts go, in pixels at this size (u).
func _layout() -> Dictionary:
	var box := placed(780, 470, Vector2(0, 14))
	var tube := Rect2(box.position + Vector2(20, 50) * u, Vector2(536, 402) * u)
	var side := Rect2(tube.end.x + 18 * u, tube.position.y, box.end.x - tube.end.x - 38 * u, tube.size.y)
	return {"box": box, "tube": tube, "side": side}


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var lay := _layout()
	var box: Rect2 = lay["box"]
	var tube: Rect2 = lay["tube"]
	var side: Rect2 = lay["side"]
	text("gamefont_large", game.title().to_upper(), Vector2(box.get_center().x, box.position.y - 42 * u), "Center", ACCENT)
	draw_rect(box, ui(Color(0.04, 0.05, 0.07, 1.0)))
	frame(box)
	text("gamefont_medium", fit_text("gamefont_medium", detail if detail != "" else "Arcade", box.size.x - 160 * u),
			box.position + Vector2(22, 14) * u, "Left", TEXT)
	button(Rect2(box.end.x - 110 * u, box.position.y + 12 * u, 92 * u, 28 * u), "Close", "close", false, true)

	# The picture, in Battlefront's border.
	_tube.position = tube.position
	_tube.size = tube.size
	_crt.set_shader_parameter("aspect", tube.size.x / tube.size.y)
	frame(tube.grow(3 * u), "border_popup")
	region(tube, "tube")

	# The side panel.
	draw_rect(side, ui(Color(0.06, 0.08, 0.11, 1.0)))
	frame(side, "border_popup")
	var x := side.position.x + 12 * u
	var right := side.end.x - 12 * u
	var y := side.position.y + 12 * u
	for row: Array in [["Score", game.score], ["Best", maxi(best, game.score)]]:
		text("gamefont_small", row[0], Vector2(x, y), "Left", DIM)
		text("gamefont_small", _grouped(row[1]), Vector2(right, y), "Right",
				ACCENT if game.score > best and game.score > 0 else TEXT)
		y += 22 * u
	y += 12 * u
	for row: Array in game.controls():
		text("gamefont_tiny", row[0], Vector2(x, y), "Left", TEXT)
		text("gamefont_tiny", row[1], Vector2(right, y), "Right", DIM)
		y += 18 * u
	if game.has_method("capsules"):
		y += 14 * u
		text("gamefont_small", "Capsules", Vector2(x, y), "Left", ACCENT)
		y += 24 * u
		for row: Array in game.call("capsules"):
			text("gamefont_tiny", row[0], Vector2(x + 6 * u, y), "Center", TEXT)
			text("gamefont_tiny", row[1], Vector2(x + 22 * u, y), "Left", DIM)
			y += 18 * u
	var go := Rect2(x, side.end.y - 50 * u, right - x, 38 * u)
	text("gamefont_tiny", "Free to play", Vector2(side.get_center().x, go.position.y - 20 * u), "Center", DIM)
	var label := "Play"
	if game.playing():
		label = "Resume" if game.paused else "Pause"
	button(go, label, "go", false, true)


static func _grouped(n: int) -> String:
	var digits := str(n)
	var out := ""
	while digits.length() > 3:
		out = "," + digits.right(3) + out
		digits = digits.left(digits.length() - 3)
	return digits + out


# --- input ----------------------------------------------------------------

func _on_click(id: String, _at: Vector2) -> void:
	match id:
		"close":
			closed.emit()
		"tube":
			# (A click in play isn't a pause: too easy to do by mistake.)
			if not game.playing() or game.paused or game.get("phase") == game.get("SERVE"):
				game.press()
		"go":
			if game.playing() and not game.paused:
				game.paused = true
			else:
				game.press()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventKey:
		var key := (event as InputEventKey).physical_keycode
		if key == KEY_SPACE and event.pressed and not event.echo:
			game.press()
		if key in [KEY_SPACE, KEY_LEFT, KEY_RIGHT, KEY_A, KEY_D]:
			accept_event()  # (the arrows would move the keyboard focus)
		return
	if event is InputEventMouseMotion and _tube.size.x > 0.0:
		# The picture fills all but the bezel and its margin (arcade_crt.gdshader).
		var across := ((event as InputEventMouseMotion).position.x - _tube.position.x) / _tube.size.x
		_pointer = clampf(((across - 0.5) / 0.93 * 1.045 + 0.5) * ArcadeField.W, 0.0, float(ArcadeField.W))
	super._gui_input(event)
