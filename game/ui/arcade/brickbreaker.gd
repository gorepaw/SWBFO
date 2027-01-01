# Brickbreaker, the arcade's first game (arcade_game.gd has the rules all of
# them keep). A wall of bricks, a paddle and a ball. Bricks broken before
# the ball next touches the paddle are worth more and more (CHAIN). Riveted
# bricks take two hits. Some bricks drop a capsule:
#   W  a wider paddle for a while
#   S  slower balls for a while
#   M  every ball becomes three
#   +  another ball in hand
# With nobody playing, it plays itself under its title.
extends "res://ui/arcade/arcade_game.gd"

const COLS := 13
const PITCH := Vector2i(12, 5)    # from one brick to the next, in pixels
const BRICK := Vector2i(11, 4)
const WALL_X := 2                 # the first brick's corner
const WALL_Y := 18
const TOP := 10.0                 # the field's ceiling
const LEFT := 1.0
const RIGHT := 159.0
const PADDLE_Y := 112.0
const PADDLE_H := 3
const PADDLE_W := 24.0
const WIDE_W := 38.0
const PADDLE_SPEED := 170.0       # pixels a second, by the keys
const BALL := 3.0
const BASE_SPEED := 74.0          # pixels a second on the first wall
const LEVEL_SPEED := 5.0          # more for each wall after
const RAMP := 3.0                 # and for every RAMP_HITS bricks since the serve
const RAMP_HITS := 8
const TOP_SPEED := 150.0
const SLOW := 0.62
const STEEPEST := 1.05            # radians off straight up at the paddle's very end
const LIVES := 3
const CHAIN := 8                  # a chain's bricks are worth 10, 20 ... 80
const WALL_BONUS := 250
const EXTRA_LIFE := 5000          # points for each ball more in hand
const MOST_LIVES := 6
const MOST_BALLS := 9
const DROP_CHANCE := 0.13
const DROP_SPEED := 32.0
const WIDE_SECONDS := 16.0
const SLOW_SECONDS := 10.0
# Drops, each as likely as it's listed.
const DROPS := ["W", "W", "W", "S", "S", "M", "M", "+"]

# The walls, COLS across: "#" a brick, "X" a riveted one.
const WALLS := [
	{"name": "THE WALL", "rows": [
		"#############",
		"#############",
		"#############",
		"#############",
		"#############",
		"#############"]},
	{"name": "TIE FIGHTER", "rows": [
		"X...........X",
		"X...........X",
		"X....###....X",
		"X...#XXX#...X",
		"#####XXX#####",
		"X...#XXX#...X",
		"X....###....X",
		"X...........X",
		"X...........X"]},
	{"name": "CHECKPOINT", "rows": [
		"#.#.#.#.#.#.#",
		".X.X.X.X.X.X.",
		"#.#.#.#.#.#.#",
		".#.#.#.#.#.#.",
		"#.#.#.#.#.#.#",
		".X.X.X.X.X.X.",
		"#.#.#.#.#.#.#"]},
	{"name": "STAR DESTROYER", "rows": [
		"......X......",
		".....###.....",
		".....#X#.....",
		"....##X##....",
		"...###X###...",
		"..####X####..",
		".#####X#####.",
		"XXXXXXXXXXXXX",
		"...##...##..."]},
	{"name": "WALKER", "rows": [
		"...#########.",
		"XX.#########.",
		"XXXXXXXXXXXX.",
		"XX.#########.",
		"...##.....##.",
		"...#.......#.",
		"...#.......#.",
		"..##......##."]},
	{"name": "X-WING", "rows": [
		"X...........X",
		".##.......##.",
		"...##...##...",
		".....XXX.....",
		"#####XXX#####",
		".....XXX.....",
		"...##...##...",
		".##.......##.",
		"X...........X"]},
	{"name": "BATTLE STATION", "rows": [
		"....#####....",
		"..####..###..",
		".####....###.",
		".#####..####.",
		"XXXXXXXXXXXXX",
		".###########.",
		".###########.",
		"..#########..",
		"....#####...."]},
	{"name": "BLAST DOOR", "rows": [
		"XXXXXXXXXXXXX",
		"X#####.#####X",
		"X####...####X",
		"X###..X..###X",
		"X##..XXX..##X",
		"X###..X..###X",
		"X####...####X",
		"X#####.#####X"]},
]

enum {TITLE, SERVE, PLAY, LOST, CLEARED, OVER}

var phase := TITLE
var wall := 0                  # walls broken through so far; it's WALLS[wall % size]
var lives := LIVES
var bricks := PackedByteArray()   # hits left, COLS to a row
var riveted := PackedByteArray()  # 1: it began with two
var left := 0                  # bricks standing
var balls: Array = []          # {at: Vector2 (its corner), dir: Vector2}
var drops: Array = []          # {at: Vector2, kind: String}
var sparks: Array = []         # {at, v, life}
var paddle := 80.0             # its middle
var wide := 0.0                # seconds left of each
var slow := 0.0
var chain := 0
var hits := 0                  # bricks since the serve
var chain_pitch := 1.0         # how high the next brick sounds

var _clock := 0.0
var _phase_at := 0.0
var _aim := 0.0                # where on the paddle the title's own player means to hit
var _back := ArcadeField.new() # the frame, score and bricks: redrawn when they change
var _stale := true


func _init() -> void:
	rng.randomize()
	_title()


func title() -> String:
	return "Brickbreaker"


# Amber, an old terminal's, a little toward brick.
func phosphor() -> Color:
	return Color(1.0, 0.56, 0.16)


func controls() -> Array:
	return [["Mouse, A / D", "Move"], ["Space", "Launch, pause"]]


func capsules() -> Array:
	return [["W", "Wide paddle"], ["S", "Slow balls"], ["M", "Three balls"], ["+", "Extra ball"]]


func playing() -> bool:
	return phase != TITLE and phase != OVER


func press() -> void:
	if paused:
		paused = false
		return
	match phase:
		TITLE:
			_start()
		OVER:
			if _since() > 0.8:  # (not by the press that lost the last ball)
				_start()
		SERVE:
			_launch()
		PLAY:
			paused = true


func speed() -> float:
	var s := minf(TOP_SPEED, BASE_SPEED + wall * LEVEL_SPEED + float(hits / RAMP_HITS) * RAMP)
	return s * (SLOW if slow > 0.0 else 1.0)


func paddle_width() -> float:
	return WIDE_W if wide > 0.0 else PADDLE_W


func rows() -> int:
	return bricks.size() / COLS


func _since() -> float:
	return _clock - _phase_at


func _enter(next: int) -> void:
	phase = next
	_phase_at = _clock
	_stale = true


func _title() -> void:
	score = 0
	lives = LIVES
	wall = 0
	_build()
	_serve()
	_launch()
	cues.clear()
	_enter(TITLE)


func _start() -> void:
	score = 0
	lives = LIVES
	wall = 0
	paused = false
	_build()
	_serve()
	cues.append(&"start")


func _build() -> void:
	bricks.clear()
	riveted.clear()
	left = 0
	for row: String in WALLS[wall % WALLS.size()]["rows"]:
		for c in row:
			var n := 2 if c == "X" else (1 if c == "#" else 0)
			bricks.append(n)
			riveted.append(1 if n == 2 else 0)
			left += 1 if n > 0 else 0
	_stale = true


func _serve() -> void:
	balls = [{"at": Vector2(paddle - BALL * 0.5, PADDLE_Y - BALL), "dir": Vector2.ZERO}]
	drops.clear()
	wide = 0.0
	slow = 0.0
	chain = 0
	hits = 0
	_enter(SERVE)


func _launch() -> void:
	var angle := rng.randf_range(0.2, 0.5) * (1.0 if rng.randf() < 0.5 else -1.0)
	balls[0]["dir"] = Vector2(sin(angle), -cos(angle))
	cues.append(&"launch")
	_enter(PLAY)


func step(move: float, pointer: float) -> void:
	if paused:
		return
	_clock += STEP
	_step_sparks()
	if phase == TITLE:
		_play_itself()
	elif phase != OVER:
		if pointer >= 0.0:
			paddle = pointer
		paddle += move * PADDLE_SPEED * STEP
	var half := paddle_width() * 0.5
	paddle = clampf(paddle, LEFT + half, RIGHT - half)
	match phase:
		SERVE:
			balls[0]["at"] = Vector2(paddle - BALL * 0.5, PADDLE_Y - BALL)
		TITLE, PLAY:
			wide = maxf(0.0, wide - STEP)
			slow = maxf(0.0, slow - STEP)
			_step_drops()
			_step_balls()
		LOST:
			if _since() > 0.9:
				_serve()
		CLEARED:
			if _since() > 1.8:
				wall += 1
				_build()
				_serve()


func _play_itself() -> void:
	var lowest: Dictionary = {}
	for b: Dictionary in balls:
		if (b["dir"] as Vector2).y > 0.0 and (lowest.is_empty() or b["at"].y > lowest["at"].y):
			lowest = b
	if not lowest.is_empty():
		var want: float = lowest["at"].x + BALL * 0.5 + _aim * paddle_width() * 0.5
		paddle = move_toward(paddle, want, PADDLE_SPEED * STEP)


func _step_balls() -> void:
	var travel := speed() * STEP
	for b: Dictionary in balls:
		_step_ball(b, travel)
		if left == 0:
			break
	balls = balls.filter(func(b: Dictionary) -> bool: return b["at"].y < ArcadeField.H)
	if left == 0:
		_cleared()
	elif balls.is_empty():
		_ball_lost()


# One axis, then the other: what it runs into turns that axis back. (A step
# is at most TOP_SPEED / 120, under two pixels: it can't pass through a brick.)
func _step_ball(b: Dictionary, travel: float) -> void:
	var at: Vector2 = b["at"]
	var dir: Vector2 = b["dir"]
	var x := at.x + dir.x * travel
	if x < LEFT or x > RIGHT - BALL:
		dir.x = absf(dir.x) if x < LEFT else -absf(dir.x)
		x = clampf(x, LEFT, RIGHT - BALL)
		cues.append(&"wall")
	elif _strike(Vector2(x, at.y)):
		dir.x = -dir.x
		x = at.x
	var y := at.y + dir.y * travel
	if y < TOP:
		dir.y = absf(dir.y)
		y = TOP
		cues.append(&"wall")
	elif _strike(Vector2(x, y)):
		dir.y = -dir.y
		y = at.y
	var half := paddle_width() * 0.5
	if dir.y > 0.0 and at.y + BALL <= PADDLE_Y + PADDLE_H and y + BALL >= PADDLE_Y \
			and x + BALL > paddle - half and x < paddle + half:
		# Where it meets the paddle sets the way it leaves.
		var off := clampf((x + BALL * 0.5 - paddle) / half, -1.0, 1.0)
		var angle := off * STEEPEST
		dir = Vector2(sin(angle), -cos(angle))
		y = PADDLE_Y - BALL
		chain = 0
		chain_pitch = 1.0
		_aim = rng.randf_range(-0.8, 0.8)
		cues.append(&"paddle")
	b["at"] = Vector2(x, y)
	b["dir"] = dir


# The brick a ball at `at` overlaps, if any, takes a hit.
func _strike(at: Vector2) -> bool:
	for corner: Vector2 in [Vector2.ZERO, Vector2(BALL, 0), Vector2(0, BALL), Vector2(BALL, BALL)]:
		var p := Vector2i((at + corner * 0.999).floor()) - Vector2i(WALL_X, WALL_Y)
		if p.x < 0 or p.y < 0 or p.x % PITCH.x >= BRICK.x or p.y % PITCH.y >= BRICK.y:
			continue
		var col := p.x / PITCH.x
		var row := p.y / PITCH.y
		if col >= COLS or row >= rows() or bricks[row * COLS + col] == 0:
			continue
		_hit(row * COLS + col)
		return true
	return false


func _hit(i: int) -> void:
	bricks[i] -= 1
	_stale = true
	if bricks[i] > 0:
		cues.append(&"crack")
		return
	left -= 1
	hits += 1
	chain = mini(chain + 1, CHAIN)
	chain_pitch = pow(2.0, float(chain - 1) / 7.0)
	cues.append(&"brick")
	var corner := Vector2(WALL_X + (i % COLS) * PITCH.x, WALL_Y + (i / COLS) * PITCH.y)
	for k in 7:
		sparks.append({"at": corner + Vector2(rng.randf() * BRICK.x, rng.randf() * BRICK.y),
				"v": Vector2(rng.randf_range(-38, 38), rng.randf_range(-45, 15)), "life": rng.randf_range(0.2, 0.5)})
	if phase == TITLE:
		return
	_add_score(10 * chain)
	if drops.size() < 2 and left > 0 and rng.randf() < DROP_CHANCE:
		drops.append({"at": corner + Vector2(1, 0), "kind": DROPS[rng.randi() % DROPS.size()]})


func _add_score(points: int) -> void:
	var before := score / EXTRA_LIFE
	score += points
	_stale = true
	if score / EXTRA_LIFE > before and lives < MOST_LIVES:
		lives += 1
		cues.append(&"life")


func _step_drops() -> void:
	var half := paddle_width() * 0.5
	var falling: Array = []
	for d: Dictionary in drops:
		d["at"] += Vector2(0, DROP_SPEED * STEP)
		var at: Vector2 = d["at"]
		if at.y + 9.0 >= PADDLE_Y and at.y < PADDLE_Y + PADDLE_H and at.x + 9.0 > paddle - half and at.x < paddle + half:
			_caught(str(d["kind"]))
		elif at.y < ArcadeField.H:
			falling.append(d)
	drops = falling


func _caught(kind: String) -> void:
	match kind:
		"W":
			wide = WIDE_SECONDS
		"S":
			slow = SLOW_SECONDS
		"M":
			var more: Array = []
			for b: Dictionary in balls:
				for turn: float in [-0.35, 0.35]:
					if balls.size() + more.size() < MOST_BALLS:
						more.append({"at": b["at"], "dir": _steep((b["dir"] as Vector2).rotated(turn))})
			balls.append_array(more)
		"+":
			lives = mini(lives + 1, MOST_LIVES)
			_stale = true
	cues.append(&"life" if kind == "+" else &"power")


# A direction never so flat that the ball takes an age to come down.
func _steep(dir: Vector2) -> Vector2:
	var least := cos(STEEPEST)
	if absf(dir.y) < least:
		dir = Vector2(signf(dir.x) * sin(STEEPEST), least if dir.y > 0.0 else -least)
	return dir.normalized()


func _ball_lost() -> void:
	if phase == TITLE:
		_title()
		return
	lives -= 1
	jolt = 1.0
	for k in 24:
		sparks.append({"at": Vector2(paddle + rng.randf_range(-12, 12), PADDLE_Y),
				"v": Vector2(rng.randf_range(-60, 60), rng.randf_range(-80, 0)), "life": rng.randf_range(0.3, 0.9)})
	cues.append(&"over" if lives <= 0 else &"lost")
	_enter(OVER if lives <= 0 else LOST)


func _cleared() -> void:
	if phase == TITLE:
		_title()
		return
	balls.clear()
	drops.clear()
	_add_score(WALL_BONUS * (wall + 1))
	cues.append(&"clear")
	_enter(CLEARED)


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
	if _stale:
		_paint_back()
		_stale = false
	field.copy_from(_back)
	for s: Dictionary in sparks:
		var p := Vector2i((s["at"] as Vector2).floor())
		if p.y > int(TOP):
			field.box(p.x, p.y, 1, 1)
	for d: Dictionary in drops:
		var p := Vector2i((d["at"] as Vector2).round())
		field.box(p.x, p.y, 9, 9, false)
		field.outline(p.x, p.y, 9, 9)
		var w := ArcadeField.text_width(d["kind"])
		field.text(d["kind"], p.x + (9 - w) / 2, p.y + 2)
	for b: Dictionary in balls:
		var p := Vector2i((b["at"] as Vector2).round())
		field.box(p.x, p.y, int(BALL), int(BALL))
	if phase != LOST and phase != OVER:
		_paint_paddle(field)
	var blink := fmod(_clock, 0.9) < 0.6
	match phase:
		TITLE:
			field.label("BRICKBREAKER", 80, 72, 2)
			if blink:
				field.label("PRESS SPACE", 80, 92)
		SERVE:
			field.label("WALL %d" % (wall + 1), 80, 78)
			field.label(str(WALLS[wall % WALLS.size()]["name"]), 80, 87)
			if blink:
				field.label("SPACE TO LAUNCH", 80, 99)
		CLEARED:
			field.label("WALL DOWN", 80, 72, 2)
			field.label("+%d" % (WALL_BONUS * (wall + 1)), 80, 90)
		OVER:
			field.label("GAME OVER", 80, 72, 2)
			if blink and _since() > 0.8:
				field.label("PRESS SPACE", 80, 92)
	if paused:
		field.label("PAUSED", 80, 74, 2)
		field.label("SPACE TO GO ON", 80, 92)


func _paint_paddle(field: ArcadeField) -> void:
	var w := roundi(paddle_width())
	# A wide paddle about to shrink blinks back to its own width.
	if wide > 0.0 and wide < 2.0 and fmod(wide, 0.3) < 0.12:
		w = roundi(PADDLE_W)
	var x := roundi(paddle - w * 0.5)
	field.box(x + 1, int(PADDLE_Y), w - 2, 1)
	field.box(x, int(PADDLE_Y) + 1, w, PADDLE_H - 1)


func _paint_back() -> void:
	_back.clear()
	_back.text("%06d" % score, 2, 2)
	_back.text("WALL %d" % (wall + 1), 80, 2, 1, 0)
	for i in maxi(0, lives - (1 if phase in [SERVE, PLAY, TITLE] else 0)):
		_back.box(155 - i * 7, 4, 4, 1)  # a small paddle for each ball in hand
		_back.box(154 - i * 7, 5, 6, 1)
	_back.box(0, int(TOP) - 1, ArcadeField.W, 1)
	_back.box(0, int(TOP) - 1, 1, ArcadeField.H)
	_back.box(ArcadeField.W - 1, int(TOP) - 1, 1, ArcadeField.H)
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
