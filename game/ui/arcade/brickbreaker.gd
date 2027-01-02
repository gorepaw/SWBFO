# Brickbreaker, the arcade's first game (arcade_game.gd has the rules all of
# them keep). A wall of bricks, a paddle and a ball. Bricks broken before
# the ball next touches the paddle are worth more and more. Riveted bricks
# take two hits. Some bricks drop a capsule, lettered in Aurebesh (CAPSULES;
# core's name for its kind in brackets):
#   Wesk  [W]  a wider paddle for a while
#   Senth [S]  slower balls for a while
#   Mern  [M]  every ball becomes three
#   Esk   [+]  another ball in hand
#
# The rules are core's (core/arcade.h, SwbfoBrickbreaker), since the server
# plays the same game to know its score; this is the player's hands, and
# what's drawn and heard. With nobody playing, it plays itself under its
# title, in turn with the high scores.
extends "res://ui/arcade/arcade_game.gd"

const COLS := 13
const PITCH := Vector2i(12, 5)    # from one brick to the next, in pixels (core/arcade.h's)
const BRICK := Vector2i(11, 4)
const WALL_X := 2                 # the first brick's corner
const WALL_Y := 18
const TOP := 10                   # the field's ceiling
const LEFT := 1.0
const RIGHT := 159.0
const PADDLE_Y := 112
const PADDLE_H := 3
const PADDLE_W := 24
const BALL := 3
const WALL_BONUS := 250
const PADDLE_SPEED := 170.0       # pixels a second, by the keys
const DEMO_SECONDS := 12.0        # the title's own game, then each board
const BOARD_SECONDS := 6.0
const CAPSULE := 9                # a falling capsule, square
# The letter on each kind of capsule: Aurebesh, after Galaxies' own lettering,
# cut to 5 x 5 (ArcadeField.art's rows).
const CAPSULES := {
	"W": ["#####", "#...#", "#...#", "#...#", "#####"],  # Wesk
	"S": ["#...#", ".#..#", "..#.#", "#..##", ".#..#"],  # Senth
	"M": ["..###", "..#..", ".#...", "#....", "#####"],  # Mern
	"+": ["#.###", "#.#.#", "#.#.#", "#.#.#", ".#..#"],  # Esk
}
const CUES := {
	SwbfoBrickbreaker.HIT_WALL: &"wall", SwbfoBrickbreaker.HIT_PADDLE: &"paddle",
	SwbfoBrickbreaker.BRICK: &"brick", SwbfoBrickbreaker.CRACK: &"crack",
	SwbfoBrickbreaker.LAUNCH: &"launch", SwbfoBrickbreaker.POWER: &"power",
	SwbfoBrickbreaker.LIFE: &"life", SwbfoBrickbreaker.BALL_LOST: &"lost",
	SwbfoBrickbreaker.CLEAR: &"clear", SwbfoBrickbreaker.GAME_OVER: &"over",
}

enum {TITLE, SERVE, PLAY, LOST, CLEARED, OVER}

var phase := TITLE
var sim := SwbfoBrickbreaker.new()
var sparks: Array = []         # {at, v, life}
var want := 80.0               # where the player has the paddle's middle
var chain_pitch := 1.0         # how high the next brick sounds

var _press := false            # a launch for the next step
var _clock := 0.0
var _phase_at := 0.0
var _aim := 0.0                # where on the paddle the title's own player means to hit
var _back := ArcadeField.new() # the frame, score and bricks: redrawn when they change
var _stale := true


func _init() -> void:
	rng.randomize()
	to_title()


func title() -> String:
	return "Brickbreaker"


# Amber, an old terminal's, a little toward brick.
func phosphor() -> Color:
	return Color(1.0, 0.56, 0.16)


func controls() -> Array:
	return [["Mouse, A / D", "Move"], ["Space", "Launch, pause"]]


# The side panel's key to the capsules: [letter, what it gives] rows.
func capsules() -> Array:
	return [[CAPSULES["W"], "Wide paddle"], [CAPSULES["S"], "Slow balls"], [CAPSULES["M"], "Three balls"],
			[CAPSULES["+"], "Extra ball"]]


func playing() -> bool:
	return phase != TITLE and phase != OVER


func serving() -> bool:
	return phase == SERVE


func to_title() -> void:
	score = 0
	paused = false
	_demo()
	_enter(TITLE)


func begin(play_seed: int) -> void:
	score = 0
	paused = false
	taken.clear()
	sparks.clear()
	_press = false
	sim.start(play_seed)
	cues.append(&"start")
	_enter(SERVE)


func press() -> void:
	if paused:
		paused = false
		return
	match phase:
		TITLE:
			wants_play = true
		OVER:
			if _since() > 0.8:  # (not by the press that lost the last ball)
				wants_play = true
		SERVE:
			_press = true
		PLAY:
			paused = true


func _since() -> float:
	return _clock - _phase_at


func _enter(next: int) -> void:
	phase = next
	_phase_at = _clock
	_stale = true


# The title's own game, from its start.
func _demo() -> void:
	sim.start(rng.randi())
	_stale = true


func step(move: float, pointer: float) -> void:
	if paused:
		return
	_clock += STEP
	_step_sparks()
	if phase == TITLE:
		_play_itself()
		return
	if phase == OVER:
		return
	if pointer >= 0.0:
		want = pointer
	var half := sim.paddle_width() * 0.5
	want = clampf(want + move * PADDLE_SPEED * STEP, LEFT + half, RIGHT - half)
	taken.append(sim.step(want, _press))
	_press = false
	_hear(false)
	score = sim.score()
	var now := sim.phase() + SERVE  # (core's phases are these after TITLE, in order)
	if now != phase:
		_enter(now)


func _play_itself() -> void:
	var lowest := Vector3(0, -1, 0)
	for b in sim.balls():
		if absf(b.z) > 90.0 and b.y > lowest.y:
			lowest = b
	var to := sim.paddle()
	if lowest.y >= 0.0:
		to = move_toward(to, lowest.x + BALL * 0.5 + _aim * sim.paddle_width() * 0.5, PADDLE_SPEED * STEP)
	sim.step(to, true)
	_hear(true)
	if sim.phase() > SwbfoBrickbreaker.PLAY:
		_demo()


# What has just happened in the game, as sounds and sparks (the title's: no sound).
func _hear(silent: bool) -> void:
	var events := sim.take_events()
	for i in range(0, events.size(), 2):
		var what := events[i]
		if not silent:
			cues.append(CUES[what])
		match what:
			SwbfoBrickbreaker.BRICK:
				_stale = true
				chain_pitch = pow(2.0, float(sim.chain() - 1) / 7.0)
				var at := events[i + 1]
				var corner := Vector2(WALL_X + (at % COLS) * PITCH.x, WALL_Y + (at / COLS) * PITCH.y)
				for k in 7:
					sparks.append({"at": corner + Vector2(rng.randf() * BRICK.x, rng.randf() * BRICK.y),
							"v": Vector2(rng.randf_range(-38, 38), rng.randf_range(-45, 15)),
							"life": rng.randf_range(0.2, 0.5)})
			SwbfoBrickbreaker.CRACK, SwbfoBrickbreaker.LIFE, SwbfoBrickbreaker.CLEAR:
				_stale = true
			SwbfoBrickbreaker.HIT_PADDLE:
				chain_pitch = 1.0
				_aim = rng.randf_range(-0.8, 0.8)
			SwbfoBrickbreaker.BALL_LOST, SwbfoBrickbreaker.GAME_OVER:
				if silent:
					continue
				jolt = 1.0
				for k in 24:
					sparks.append({"at": Vector2(sim.paddle() + rng.randf_range(-12, 12), PADDLE_Y),
							"v": Vector2(rng.randf_range(-60, 60), rng.randf_range(-80, 0)),
							"life": rng.randf_range(0.3, 0.9)})


func _step_sparks() -> void:
	var lit: Array = []
	for s: Dictionary in sparks:
		s["life"] -= STEP
		if s["life"] > 0.0:
			s["v"] += Vector2(0, 110.0 * STEP)
			s["at"] += s["v"] * STEP
			lit.append(s)
	sparks = lit


# --- drawing --------------------------------------------------------------

func paint(field: ArcadeField) -> void:
	if phase == TITLE and _paint_scores(field):
		return
	if _stale:
		_paint_back()
		_stale = false
	field.copy_from(_back)
	for s: Dictionary in sparks:
		var p := Vector2i((s["at"] as Vector2).floor())
		if p.y > TOP:
			field.box(p.x, p.y, 1, 1)
	for d: Array in sim.drops():
		var p := Vector2i((d[1] as Vector2).round())
		field.box(p.x, p.y, CAPSULE, CAPSULE, false)
		field.outline(p.x, p.y, CAPSULE, CAPSULE)
		field.art(CAPSULES[d[0]], p.x + 2, p.y + 2)
	for b in sim.balls():
		field.box(roundi(b.x), roundi(b.y), BALL, BALL)
	if phase != LOST and phase != OVER:
		_paint_paddle(field)
	var blink := fmod(_clock, 0.9) < 0.6
	match phase:
		TITLE:
			field.label("BRICKBREAKER", 80, 72, 2)
			if waiting or blink:
				field.label("ONE MOMENT" if waiting else "PRESS SPACE", 80, 92)
		SERVE:
			field.label("WALL %d" % (sim.wall() + 1), 80, 78)
			field.label(SwbfoBrickbreaker.wall_name(sim.wall()), 80, 87)
			if blink:
				field.label("SPACE TO LAUNCH", 80, 99)
		CLEARED:
			field.label("WALL DOWN", 80, 72, 2)
			field.label("+%d" % (WALL_BONUS * (sim.wall() + 1)), 80, 90)
		OVER:
			field.label("GAME OVER", 80, 66, 2)
			for i in mini(2, placings.size()):
				field.label(placings[i], 80, 82 + i * 8)
			if (waiting or blink) and _since() > 0.8:
				field.label("ONE MOMENT" if waiting else "PRESS SPACE", 80, 101)
	if paused:
		field.label("PAUSED", 80, 74, 2)
		field.label("SPACE TO GO ON", 80, 92)


# The title's turn for a board: false when it's the demo's.
func _paint_scores(field: ArcadeField) -> bool:
	var shown := boards.filter(func(b: Array) -> bool: return not (b[1] as Array).is_empty())
	if shown.is_empty():
		return false
	var at := fmod(_since(), DEMO_SECONDS + BOARD_SECONDS * shown.size()) - DEMO_SECONDS
	if at < 0.0:
		return false
	var board: Array = shown[int(at / BOARD_SECONDS)]
	field.clear()
	field.label(str(board[0]).to_upper(), 80, 6, 1)
	field.box(20, 15, 120, 1)
	var y := 20
	for i in (board[1] as Array).size():
		var row: Array = board[1][i]
		field.text("%d" % (i + 1), 28, y, 1, 1)
		field.text(ArcadeField.fitted(str(row[0]).to_upper(), 76), 33, y)
		field.text(str(row[1]), 140, y, 1, 1)
		y += 8
	if waiting or fmod(_clock, 0.9) < 0.6:
		field.label("ONE MOMENT" if waiting else "PRESS SPACE", 80, 108)
	return true


func _paint_paddle(field: ArcadeField) -> void:
	var w := roundi(sim.paddle_width())
	# A wide paddle about to shrink blinks back to its own width.
	var wide := sim.wide_seconds()
	if wide > 0.0 and wide < 2.0 and fmod(wide, 0.3) < 0.12:
		w = PADDLE_W
	var x := roundi(sim.paddle() - w * 0.5)
	field.box(x + 1, PADDLE_Y, w - 2, 1)
	field.box(x, PADDLE_Y + 1, w, PADDLE_H - 1)


func _paint_back() -> void:
	_back.clear()
	_back.text("%06d" % score, 2, 2)
	_back.text("WALL %d" % (sim.wall() + 1), 80, 2, 1, 0)
	for i in maxi(0, sim.lives() - (1 if phase in [SERVE, PLAY, TITLE] else 0)):
		_back.box(155 - i * 7, 4, 4, 1)  # a small paddle for each ball in hand
		_back.box(154 - i * 7, 5, 6, 1)
	_back.box(0, TOP - 1, ArcadeField.W, 1)
	_back.box(0, TOP - 1, 1, ArcadeField.H)
	_back.box(ArcadeField.W - 1, TOP - 1, 1, ArcadeField.H)
	var bricks := sim.bricks()
	var riveted := sim.riveted()
	for i in bricks.size():
		if bricks[i] == 0:
			continue
		var x := WALL_X + (i % COLS) * PITCH.x
		var y := WALL_Y + (i / COLS) * PITCH.y
		if riveted[i] == 1 and bricks[i] == 1:
			_back.outline(x, y, BRICK.x, BRICK.y)  # cracked
			continue
		_back.box(x, y, BRICK.x, BRICK.y)
		if riveted[i] == 1:
			_back.box(x + 2, y + 1, 2, 2, false)
			_back.box(x + 7, y + 1, 2, 2, false)
