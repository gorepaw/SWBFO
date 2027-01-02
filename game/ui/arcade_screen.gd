# An arcade cabinet: a "gambling" service whose Name contains "Arcade", at
# one of the casinos' slot machine terminals. It runs the one of the GAMES
# its Name gives ("Arcade: Brickbreaker") in Battlefront II's frame: the
# picture at the left, a field of lit and dark pixels (arcade/arcade_field.gd) shown on a
# one-colour CRT (rendering/arcade_crt.gdshader); the score, the high scores
# and the controls at the right.
#
# A play costs a few credits and pays nothing but a place on the high scores:
# this cabinet's, and the galaxy's. Space asks the server for one; the game
# it starts is played here at once, and the server plays it again from the
# steps it's told (arcade_steps) to know the score.
#
#   screen.open_cabinet(name, detail)
#   screen.credits = ...; screen.state = client.get_arcade()   (each frame)
#   client.arcade_steps(screen.playing_now(), screen.take_steps())   (each frame)
#   signal closed
#   signal service_requested(action, id, amount, item_id)
#
# Leaving in the middle of a game pauses it; coming back to that cabinet
# goes on with it.
extends "res://ui/bf2_screen.gd"

signal closed
signal service_requested(action: int, id: String, amount: int, item_id: int)

const ArcadeField = preload("res://ui/arcade/arcade_field.gd")
const ArcadeGame = preload("res://ui/arcade/arcade_game.gd")
const ArcadeSounds = preload("res://ui/arcade/arcade_sounds.gd")
const CRT := preload("res://rendering/arcade_crt.gdshader")
const GAMES := {
	"brickbreaker": preload("res://ui/arcade/brickbreaker.gd"),
}
const ARCADE_OPEN := 33     # ServiceRequest::arcade_open, arcade_play
const ARCADE_PLAY := 34
const ASK_SECONDS := 0.7    # between askings, until the server answers
const PATIENCE := 6.0       # s without an answer before giving up
const MOST_STEPS := 12      # a frame: a long hitch slows the game rather than skipping it on
const TRAIL_SECONDS := 1.0 / 60.0  # between the pictures the phosphor remembers
const WARM_UP := 0.55       # s for the picture to open
const JOLT_SECONDS := 0.45
const BOARD_ROWS := 5       # of each high score board, on the side panel

var detail := ""            # whose cabinet it is, as the service says
var game: ArcadeGame
var credits := 0
var state := {}             # SwbfoClient.get_arcade()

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
var _known := false         # the server has told this visit's high scores
var _since_revision := 0    # the state's when asked
var _asking := 0            # what's asked of it (ARCADE_*; 0: nothing)
var _asked := 0.0           # s since it was last asked, and since it first was
var _waited := 0.0
var _serial := 0            # the play being played here, and its seed
var _seed := 0
var _said := ""             # why there's no play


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
	_known = false
	_said = ""
	_ask(ARCADE_OPEN)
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
	game.wants_play = false
	game.waiting = false
	_asking = 0
	_sounds.stop()


# --- the server -----------------------------------------------------------

func _ask(action: int) -> void:
	_asking = action
	_since_revision = int(state.get("revision", 0))
	_asked = 0.0
	_waited = 0.0
	service_requested.emit(action, _id, int(state.get("game", 0)), 0)


func _listen(delta: float) -> void:
	if _asking != 0:
		_asked += delta
		_waited += delta
		if int(state.get("revision", 0)) > _since_revision:
			_asking = 0
			_known = true
			_said = str(state.get("note", ""))
		elif _waited > PATIENCE:
			_said = "The machine doesn't answer."
			_asking = 0
		elif _asked >= ASK_SECONDS:
			_asked = 0.0
			service_requested.emit(_asking, _id, int(state.get("game", 0)), 0)
	if state.is_empty():
		return
	var serial := int(state.get("game", 0))
	if serial != _serial or int(state.get("seed", 0)) != _seed:
		_serial = serial
		_seed = int(state.get("seed", 0))
		if serial != 0 and not bool(state.get("over", false)):
			game.begin(_seed)
		else:
			game.to_title()  # (another server's: a play on the last one is over)
	elif _known and game.playing() and str(state.get("here", "")) != str(state.get("cabinet", "")):
		game.to_title()  # (left at another cabinet)
	game.boards = [["This cabinet", state.get("here_scores", [])], ["The galaxy", state.get("galaxy_scores", [])]]
	game.placings.clear()
	if bool(state.get("over", false)):
		if int(state.get("here_place", 0)) > 0:
			game.placings.append("%s AT THIS CABINET" % place(int(state["here_place"])))
		if int(state.get("galaxy_place", 0)) > 0:
			game.placings.append("%s IN THE GALAXY" % place(int(state["galaxy_place"])))


# The play being played here (its number, as the server knows it), and its
# steps since this was last asked, for the server.
func playing_now() -> int:
	return _serial


func take_steps() -> PackedInt32Array:
	if game.taken.is_empty():
		return game.taken
	var steps := game.taken
	game.taken = PackedInt32Array()
	return steps


static func place(n: int) -> String:
	return ["1ST", "2ND", "3RD"][n - 1] if n <= 3 else "%dTH" % n


func best() -> int:
	return maxi(int(state.get("best", 0)), game.score)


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
	_listen(delta)
	_advance(delta, _keys() if holder == self else 0.0)
	if game.wants_play:
		game.wants_play = false
		if _asking == 0:
			_said = ""
			_ask(ARCADE_PLAY)
	game.waiting = _asking == ARCADE_PLAY
	_power = minf(1.0, _power + delta / WARM_UP)
	_jolt = maxf(game.jolt, _jolt - delta / JOLT_SECONDS)
	game.jolt = 0.0
	_crt.set_shader_parameter("power", _power)
	_crt.set_shader_parameter("jolt", _jolt)
	for cue in game.cues:
		_sounds.play(cue, game.get("chain_pitch") if cue == &"brick" else 1.0)
	game.cues.clear()
	# (The panel's only painted again when something on it changes.)
	var showing := "%d %d %s %s %s %s %s" % [game.score, credits, game.playing(), game.paused, game.waiting, _said,
			state.get("revision", 0)]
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
	var record: bool = game.score > 0 and game.score >= best()
	for row: Array in [["Score", _grouped(game.score)], ["Your best", _grouped(best())],
			["Credits", _grouped(credits)]]:
		text("gamefont_small", row[0], Vector2(x, y), "Left", DIM)
		text("gamefont_small", row[1], Vector2(right, y), "Right", ACCENT if record and row[0] != "Credits" else TEXT)
		y += 21 * u
	y += 8 * u
	if not game.playing():
		y = _paint_boards(x, right, y)
	for row: Array in game.controls():
		text("gamefont_tiny", row[0], Vector2(x, y), "Left", TEXT)
		text("gamefont_tiny", row[1], Vector2(right, y), "Right", DIM)
		y += 18 * u
	if game.playing() and game.has_method("capsules"):
		y += 14 * u
		text("gamefont_small", "Capsules", Vector2(x, y), "Left", ACCENT)
		y += 24 * u
		for row: Array in game.call("capsules"):
			_pixels(row[0], Vector2(x + 6 * u, y + _line("gamefont_tiny") * 0.5))
			text("gamefont_tiny", row[1], Vector2(x + 22 * u, y), "Left", DIM)
			y += 18 * u
	var go := Rect2(x, side.end.y - 50 * u, right - x, 38 * u)
	if _said != "":
		var lines := wrap_lines("gamefont_tiny", _said, right - x)
		for i in lines.size():
			text("gamefont_tiny", lines[i], Vector2(side.get_center().x, go.position.y - (8 + 15 * (lines.size() - i)) * u),
					"Center", ACCENT)
	var label := "Play: %d Cr" % int(state.get("cost", 5))
	if game.playing():
		label = "Resume" if game.paused else "Pause"
	elif game.waiting:
		label = "One moment..."
	button(go, label, "go", false, true)


# A game's own lettering (ArcadeField.art's rows), centred on `at`, its
# pixels whole ones so they stay sharp.
func _pixels(rows: Array, at: Vector2) -> void:
	var cell := maxf(1.0, roundf(2.0 * u))
	var from := (at - Vector2(str(rows[0]).length(), rows.size()) * cell * 0.5).round()
	for j in rows.size():
		for i in str(rows[j]).length():
			if rows[j][i] == "#":
				draw_rect(Rect2(from + Vector2(i, j) * cell, Vector2(cell, cell)), ui(TEXT))


# Both high score boards, as far as there's room (the title's screen has them
# whole). Where the next line goes.
func _paint_boards(x: float, right: float, y: float) -> float:
	for board: Array in [["This cabinet", "here_scores", "here_place"], ["The galaxy", "galaxy_scores", "galaxy_place"]]:
		text("gamefont_small", board[0], Vector2(x, y), "Left", ACCENT)
		y += 20 * u
		var rows: Array = state.get(board[1], [])
		var mine := int(state.get(board[2], 0)) if bool(state.get("over", false)) else 0
		for i in BOARD_ROWS:
			if i < rows.size():
				var points := _grouped(int(rows[i][1]))
				var room: float = right - x - 18 * u - art.text_width("gamefont_tiny", points, u) - 6 * u
				var color := ACCENT if i + 1 == mine else TEXT
				text("gamefont_tiny", str(i + 1), Vector2(x + 10 * u, y), "Right", DIM)
				text("gamefont_tiny", fit_text("gamefont_tiny", str(rows[i][0]), room), Vector2(x + 16 * u, y), "Left", color)
				text("gamefont_tiny", points, Vector2(right, y), "Right", color)
			elif i == 0:
				text("gamefont_tiny", "No one yet", Vector2(x, y), "Left", DIM)
			y += 15 * u
		y += 6 * u
	return y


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
			if not game.playing() or game.paused or game.serving():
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
