# The arcade cabinet (game/ui/arcade_screen.gd) and its first game,
# Brickbreaker (game/ui/arcade/brickbreaker.gd):
# 1. Every picture is W x H pixels, each fully lit or fully dark.
# 2. Each wall is COLS across, and a player that keeps the ball up breaks
#    all of them, one after another; the ball never leaves the field but by
#    the bottom, and the score only climbs.
# 3. Losing every ball ends the game; a chain's bricks pay more each.
# 4. The capsules do what they say.
# 5. The cabinet: Space starts, launches and pauses; leaving pauses; the
#    best score is kept; the mouse moves the paddle; taken keys pause it.
# With a window and a path as the first user argument, saves screenshots
# <path>_title.png, _play.png, _walker.png, _jolt.png and _docked.png.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const ArcadeScreen = preload("res://ui/arcade_screen.gd")
const ArcadeField = preload("res://ui/arcade/arcade_field.gd")
const Brickbreaker = preload("res://ui/arcade/brickbreaker.gd")
const TEST_BEST := "user://arcade_test_temp.cfg"

var _failed := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failed += 1
		print("FAIL: ", what)


func _initialize() -> void:
	if DisplayServer.get_name() == "headless" or OS.get_cmdline_user_args().is_empty():
		_walls()
		_game_over()
		_capsules()
	await _cabinet()
	if _failed == 0:
		print("arcade_test: all passed")
	quit(1 if _failed > 0 else 0)


func _two_tone(field: ArcadeField) -> bool:
	var data := field.image.get_data()
	return data.size() == ArcadeField.W * ArcadeField.H and data.count(0) + data.count(255) == data.size()


# Keeps the paddle under the lowest falling ball, hitting off its middle.
func _follow(game: Brickbreaker) -> float:
	var at := -1.0
	var lowest := -1.0
	for b: Dictionary in game.balls:
		if b["dir"].y > 0.0 and b["at"].y > lowest:
			lowest = b["at"].y
			at = b["at"].x + 1.5 + game._aim * 10.0
	return clampf(at, 0.0, 160.0) if at >= 0.0 else -1.0


func _walls() -> void:
	for w: Dictionary in Brickbreaker.WALLS:
		for row: String in w["rows"]:
			_check(row.length() == Brickbreaker.COLS, "%s: a row %d across" % [w["name"], row.length()])
		_check(ArcadeField.text_width(w["name"]) < 150, "%s is too long" % w["name"])
	var field := ArcadeField.new()
	var game := Brickbreaker.new()
	game.rng.seed = 7
	game.press()
	var steps := 0
	var wall_at := 0
	var last_score := 0
	var times: Array = []
	while game.wall < Brickbreaker.WALLS.size() and steps < 120 * 60 * 40:
		if game.phase == Brickbreaker.SERVE:
			game.press()
		game.lives = 3
		game.step(0.0, _follow(game))
		steps += 1
		for b: Dictionary in game.balls:
			var at: Vector2 = b["at"]
			if at.x < 1.0 or at.x > 157.0 or at.y < 10.0 \
					or absf(b["dir"].length() - 1.0) > 0.001 and game.phase == Brickbreaker.PLAY:
				_check(false, "a ball at %s going %s" % [at, b["dir"]])
				return
		if game.score < last_score:
			_check(false, "the score fell")
			return
		last_score = game.score
		if steps % 97 == 0:
			game.paint(field)
			if not _two_tone(field):
				_check(false, "a picture that isn't two-tone")
				return
		if game.wall != wall_at:
			times.append(snappedf((steps) / 120.0, 1.0))
			wall_at = game.wall
			steps = 0
	_check(game.wall == Brickbreaker.WALLS.size(), "stuck on wall %d with %d bricks left" % [game.wall + 1, game.left])
	print("walls broken in (s): ", times, ", score ", game.score)


func _game_over() -> void:
	var game := Brickbreaker.new()
	game.rng.seed = 3
	_check(not game.playing(), "the title counts as playing")
	game.press()
	_check(game.playing() and game.phase == Brickbreaker.SERVE, "Space didn't start")
	game._hit(0)
	game._hit(1)
	game._hit(2)
	_check(game.score == 10 + 20 + 30, "a chain of three paid %d" % game.score)
	for i in 120 * 60:
		if game.phase == Brickbreaker.SERVE:
			game.press()
		if game.phase == Brickbreaker.OVER:
			break
		# (The far side from the ball.)
		game.step(0.0, 0.0 if not game.balls.is_empty() and game.balls[0]["at"].x > 80.0 else 160.0)
	_check(game.phase == Brickbreaker.OVER and game.lives == 0, "the game never ended")
	_check(game.jolt == 1.0 and game.cues.has(&"over"), "no end to see or hear")


func _capsules() -> void:
	var game := Brickbreaker.new()
	game.press()
	game.press()
	_check(game.phase == Brickbreaker.PLAY, "Space didn't launch")
	var plain := game.speed()
	game._caught("S")
	_check(game.speed() < plain, "S didn't slow")
	game._caught("W")
	_check(game.paddle_width() > Brickbreaker.PADDLE_W, "W didn't widen")
	game._caught("M")
	_check(game.balls.size() == 3, "M made %d balls" % game.balls.size())
	game._caught("M")
	_check(game.balls.size() == Brickbreaker.MOST_BALLS, "M again made %d balls" % game.balls.size())
	game._caught("+")
	_check(game.lives == Brickbreaker.LIVES + 1, "+ left %d" % game.lives)
	for kind: String in Brickbreaker.DROPS:
		_check(game.capsules().any(func(row: Array) -> bool: return row[0] == kind), "%s isn't on the panel" % kind)


func _space(screen: ArcadeScreen) -> void:
	var key := InputEventKey.new()
	key.physical_keycode = KEY_SPACE
	key.pressed = true
	screen._gui_input(key)


func _wait(seconds: float) -> void:
	await create_timer(seconds).timeout


func _shot(path: String, name: String) -> void:
	if path == "":
		return
	await RenderingServer.frame_post_draw
	root.get_texture().get_image().save_png("%s_%s.png" % [path, name])


func _cabinet() -> void:
	var args := OS.get_cmdline_user_args()
	var shots: String = args[0] if args.size() > 0 and DisplayServer.get_name() != "headless" else ""
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		_check(false, "missing hud art")
		return
	DirAccess.remove_absolute(TEST_BEST)
	var screen := ArcadeScreen.new(art)
	screen.best_file = TEST_BEST
	screen.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(screen)
	screen.open_cabinet("Arcade: Brickbreaker", "Lucky Despot Arcade")
	var game: Brickbreaker = screen.game
	_check(game != null and game.title() == "Brickbreaker", "the wrong game")
	_check(screen.best == 0, "a best before any game")
	await _wait(1.5)
	await _shot(shots, "title")
	_space(screen)
	_check(game.phase == Brickbreaker.SERVE, "Space didn't start at the cabinet")
	var move := InputEventMouseMotion.new()
	move.position = screen._tube.position + Vector2(screen._tube.size.x * 0.25, 50)
	screen._gui_input(move)
	await _wait(0.1)
	_check(absf(game.paddle - 37.0) < 4.0, "the paddle went to %.1f by the mouse" % game.paddle)
	_space(screen)
	_check(game.phase == Brickbreaker.PLAY, "Space didn't launch at the cabinet")
	_space(screen)
	_check(game.paused, "Space didn't pause")
	_space(screen)
	_check(not game.paused, "Space didn't go on")
	if shots != "":
		for i in 240:
			game.step(0.0, _follow(game))
		await _wait(0.15)
		game.drops = [{"at": Vector2(60, 84), "kind": "W"}, {"at": Vector2(118, 74), "kind": "M"}]
		await _shot(shots, "play")
		game.wall = 4
		game._build()
		game._hit(14)
		game._caught("M")
		await _wait(0.35)
		await _shot(shots, "walker")
		game.jolt = 0.9
		await _wait(0.06)
		await _shot(shots, "jolt")
		screen.dock_left = true
		screen.queue_redraw()
		await _wait(0.6)
		await _shot(shots, "docked")
	# The chat takes the keys: the game waits. It lets them go: the cabinet's again.
	game.paused = false
	game._serve()
	var edit := LineEdit.new()
	root.add_child(edit)
	edit.grab_focus()
	await process_frame
	await process_frame
	_check(game.paused, "it played on while you typed")
	edit.release_focus()
	await process_frame
	await process_frame
	_check(root.gui_get_focus_owner() == screen, "the cabinet didn't get the keys back")
	# Leaving pauses, keeps the best, and coming back goes on.
	game.paused = false
	game.score = 1230
	screen.visible = false
	_check(game.paused, "leaving didn't pause")
	screen.open_cabinet("Arcade: Brickbreaker", "Lucky Despot Arcade")
	_check(screen.game == game and game.score == 1230, "coming back started over")
	_check(screen.best == 1230, "the best kept is %d" % screen.best)
	DirAccess.remove_absolute(TEST_BEST)
	screen.queue_free()
	await process_frame
