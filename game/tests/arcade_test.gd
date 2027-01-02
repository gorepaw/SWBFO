# The arcade cabinet (game/ui/arcade_screen.gd) and its first game,
# Brickbreaker (game/ui/arcade/brickbreaker.gd; its rules are core's, tested
# in core/tests/arcade_test.cpp):
# 1. Every picture is W x H pixels, each fully lit or fully dark: the title,
#    its high scores, a game to its end.
# 2. The steps the cabinet hands over are the game: played again from the
#    same seed, they come to the same score.
# 3. The capsules do what they say, each lettered with its own Aurebesh
#    letter, which fits inside it and is the one the side panel shows.
# 4. The cabinet: asks for the boards, and for a play (once); starts the one
#    the server gives; Space launches and pauses; leaving pauses, and coming
#    back to that cabinet goes on with it, but not at another; no answer and
#    no money say so; the mouse moves the paddle; taken keys pause it.
# With a window and a path as the first user argument, saves screenshots
# <path>_title.png, _scores.png, _play.png, _walker.png, _over.png and _docked.png, _three.png.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const ArcadeScreen = preload("res://ui/arcade_screen.gd")
const ArcadeField = preload("res://ui/arcade/arcade_field.gd")
const Brickbreaker = preload("res://ui/arcade/brickbreaker.gd")
const SCORES := [["Eyvarr Kresh", 21350], ["Gorepaw", 18200], ["Jyn'dara Vel", 9410], ["Tam", 4300],
		["Oola Serrat", 2980], ["Besk", 1200], ["Ruun Daal", 940], ["Kit", 610], ["Zev", 300], ["Mo", 40]]

var _failed := 0
var _asked: Array = []


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failed += 1
		print("FAIL: ", what)


func _initialize() -> void:
	if DisplayServer.get_name() == "headless" or OS.get_cmdline_user_args().is_empty():
		_whole_game()
		_capsules()
		_lettering()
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
	for b in game.sim.balls():
		if absf(b.z) > 90.0 and b.y > lowest:
			lowest = b.y
			at = b.x + 1.5 + game._aim * 10.0
	return clampf(at, 0.0, 160.0) if at >= 0.0 else -1.0


func _whole_game() -> void:
	for w in SwbfoBrickbreaker.wall_count():
		_check(ArcadeField.text_width(SwbfoBrickbreaker.wall_name(w)) < 150, "%s is too long" % SwbfoBrickbreaker.wall_name(w))
	var field := ArcadeField.new()
	var game := Brickbreaker.new()
	_check(not game.playing(), "the title counts as playing")
	game.boards = [["This cabinet", SCORES], ["The galaxy", []]]
	var boards_seen := 0
	for i in 120 * 20:
		game.step(0.0, -1.0)
		if i % 120 == 0:
			game.paint(field)
			_check(_two_tone(field), "a title that isn't two-tone")
			boards_seen += 1 if game._paint_scores(field) else 0
	_check(boards_seen >= 4, "the title never showed its high scores (%d)" % boards_seen)
	_check(game.cues.is_empty() and game.taken.is_empty() and game.score == 0, "the title made a sound, or a score")
	game.press()
	_check(game.wants_play and not game.playing(), "Space didn't ask for a play")
	# Two walls well played, then the paddle out of the way of every ball.
	game.begin(99)
	_check(game.phase == Brickbreaker.SERVE and game.cues.has(&"start"), "no game begun")
	var steps := 0
	while game.phase != Brickbreaker.OVER and steps < 120 * 60 * 30:
		if game.phase == Brickbreaker.SERVE:
			game.press()
		var to := _follow(game) if game.sim.wall() < 2 else (0.0 if game.sim.paddle() < 80.0 else 160.0)
		game.step(0.0, to)
		steps += 1
		if steps % 97 == 0:
			game.paint(field)
			if not _two_tone(field):
				_check(false, "a picture that isn't two-tone")
				return
	_check(game.phase == Brickbreaker.OVER and game.score > 1000, "the game ended at %d in phase %d" % [game.score, game.phase])
	_check(game.jolt == 1.0 and game.cues.has(&"over"), "no end to see or hear")
	_check(game.taken.size() == steps, "%d steps told of %d" % [game.taken.size(), steps])
	var again := SwbfoBrickbreaker.new()
	again.start(99)
	for value in game.taken:
		again.step((value & 0x7fff) / 8.0, (value & 0x8000) != 0)
	_check(again.score() == game.score and again.phase() == SwbfoBrickbreaker.OVER,
			"played again it came to %d, not %d" % [again.score(), game.score])
	print("a game of %d steps: %d" % [steps, game.score])


func _capsules() -> void:
	var game := Brickbreaker.new()
	game.begin(5)
	game.press()
	game.step(0.0, -1.0)
	_check(game.phase == Brickbreaker.PLAY, "Space didn't launch")
	var plain := game.sim.speed()
	game.sim.caught("S")
	_check(game.sim.speed() < plain, "S didn't slow")
	game.sim.caught("W")
	_check(game.sim.paddle_width() > Brickbreaker.PADDLE_W, "W didn't widen")
	game.sim.caught("M")
	_check(game.sim.balls().size() == 3, "M made %d balls" % game.sim.balls().size())
	var lives := game.sim.lives()
	game.sim.caught("+")
	_check(game.sim.lives() == lives + 1, "+ left %d" % game.sim.lives())


func _lettering() -> void:
	var kinds: Array = Brickbreaker.CAPSULES.keys()
	_check(kinds == ["W", "S", "M", "+"], "the capsules lettered are %s" % [kinds])
	var seen := {}
	for kind: String in kinds:
		var rows: Array = Brickbreaker.CAPSULES[kind]
		# (Inside the capsule's rim, with a dark pixel between.)
		_check(rows.size() <= Brickbreaker.CAPSULE - 4, "%s is too tall for its capsule" % kind)
		for row: String in rows:
			_check(row.length() == str(rows[0]).length() and row.length() <= Brickbreaker.CAPSULE - 4,
					"%s doesn't fit its capsule" % kind)
		_check(not "".join(rows) in seen, "%s looks like another" % kind)
		seen["".join(rows)] = kind
	var shown := Brickbreaker.new().capsules()
	_check(shown.size() == kinds.size(), "the side panel shows %d capsules" % shown.size())
	for i in mini(shown.size(), kinds.size()):
		_check(shown[i][0] == Brickbreaker.CAPSULES[kinds[i]], "the side panel letters %s otherwise" % kinds[i])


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


# What the server would answer with.
func _answer(screen: ArcadeScreen, changes: Dictionary) -> void:
	var state: Dictionary = screen.state.duplicate()
	state.merge(changes, true)
	state["revision"] = int(state.get("revision", 0)) + 1
	screen.state = state


func _cabinet() -> void:
	var args := OS.get_cmdline_user_args()
	var shots: String = args[0] if args.size() > 0 and DisplayServer.get_name() != "headless" else ""
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		_check(false, "missing hud art")
		return
	var screen := ArcadeScreen.new(art)
	screen.set_anchors_preset(Control.PRESET_FULL_RECT)
	screen.service_requested.connect(func(action: int, id: String, amount: int, _item: int) -> void:
		_asked.append([action, id, amount]))
	root.add_child(screen)
	screen.credits = 1340
	screen.state = {"revision": 0, "game": 0, "seed": 0, "cost": 5}
	screen.open_cabinet("Arcade: Brickbreaker", "Lucky Despot Arcade")
	var game: Brickbreaker = screen.game
	_check(game != null and game.title() == "Brickbreaker", "the wrong game")
	_check(_asked == [[ArcadeScreen.ARCADE_OPEN, "brickbreaker", 0]], "the boards weren't asked for: %s" % [_asked])
	_answer(screen, {"here": "a", "here_scores": SCORES.slice(1, 4), "galaxy_scores": SCORES, "best": 9410})
	await _wait(1.2)
	_check(screen._asking == 0 and screen.best() == 9410, "the answer wasn't taken")
	await _shot(shots, "title")
	if shots != "":
		game._phase_at = game._clock - Brickbreaker.DEMO_SECONDS - Brickbreaker.BOARD_SECONDS - 0.2
		await _wait(0.3)
		await _shot(shots, "scores")
		game._phase_at = game._clock
	# A play: asked for again until it's answered, always with the last game's number.
	_asked.clear()
	_space(screen)
	await _wait(1.0)
	_space(screen)  # (impatient)
	await process_frame
	await process_frame
	_check(_asked.size() in [1, 2] and _asked[0] == [ArcadeScreen.ARCADE_PLAY, "brickbreaker", 0]
			and _asked[-1] == _asked[0], "a play asked for as %s" % [_asked])
	_check(not game.playing(), "it began before the server said")
	_answer(screen, {"note": "You need 5 Cr on you to play."})
	await process_frame
	await process_frame
	_check(screen._said.contains("5 Cr") and not game.playing(), "too poor, and not told")
	_space(screen)
	await process_frame
	await process_frame
	_answer(screen, {"note": "", "game": 1, "seed": -77, "cabinet": "a"})
	await process_frame
	await process_frame
	_check(game.phase == Brickbreaker.SERVE and screen.playing_now() == 1, "the play didn't begin")
	var move := InputEventMouseMotion.new()
	move.position = screen._tube.position + Vector2(screen._tube.size.x * 0.25, 50)
	screen._gui_input(move)
	await _wait(0.1)
	_check(absf(game.sim.paddle() - 37.0) < 4.0, "the paddle went to %.1f by the mouse" % game.sim.paddle())
	_space(screen)
	await _wait(0.1)
	_check(game.phase == Brickbreaker.PLAY, "Space didn't launch at the cabinet")
	_check(screen.take_steps().size() > 5 and screen.take_steps().is_empty(), "the steps weren't handed over once")
	_space(screen)
	_check(game.paused, "Space didn't pause")
	await _wait(0.1)
	_check(screen.take_steps().is_empty(), "steps while paused")
	_space(screen)
	_check(not game.paused, "Space didn't go on")
	if shots != "":
		for i in 700:
			game.step(0.0, _follow(game))
		await _wait(0.1)
		await _shot(shots, "play")
		game.sim.caught("M")
		game.sim.caught("W")
		for i in 60:
			game.step(0.0, _follow(game))
		await _shot(shots, "three")
		screen.dock_left = true
		screen.queue_redraw()
		for i in 4:
			game.step(0.0, _follow(game))
		await _wait(0.1)
		await _shot(shots, "docked")
		screen.dock_left = false
	# The chat takes the keys: the game waits. It lets them go: the cabinet's again.
	game.begin(-77)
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
	# Leaving pauses; back at that cabinet it goes on, at another it's gone.
	game.paused = false
	screen.visible = false
	_check(game.paused, "leaving didn't pause")
	screen.open_cabinet("Arcade: Brickbreaker", "Lucky Despot Arcade")
	_answer(screen, {})
	await process_frame
	await process_frame
	_check(screen.game == game and game.playing() and game.paused, "coming back started over")
	screen.visible = false
	screen.open_cabinet("Arcade: Brickbreaker", "Another")
	_answer(screen, {"here": "b"})
	await process_frame
	await process_frame
	_check(not game.playing(), "a game went on at another cabinet")
	# The end, and the places it took.
	_answer(screen, {"here": "a", "game": 2, "seed": 5})
	await process_frame
	await process_frame
	while game.phase != Brickbreaker.OVER:
		if game.phase == Brickbreaker.SERVE:
			game.press()
		game.step(0.0, 0.0 if game.sim.paddle() < 80.0 else 160.0)
	_answer(screen, {"over": true, "score": game.score, "here_place": 2, "galaxy_place": 11})
	await _wait(1.2)
	_check(game.placings == PackedStringArray(["2ND AT THIS CABINET", "11TH IN THE GALAXY"]), "placings %s" % [game.placings])
	_check(game.phase == Brickbreaker.OVER, "the end didn't stay")
	await _shot(shots, "over")
	# No answer: said so, and it can be asked again.
	_space(screen)
	await process_frame
	await process_frame
	_check(screen._asking == ArcadeScreen.ARCADE_PLAY and game.waiting, "no second play asked for")
	screen._waited = ArcadeScreen.PATIENCE
	await process_frame
	await process_frame
	_check(screen._asking == 0 and screen._said != "" and not game.waiting, "no answer, and not told")
	screen.queue_free()
	await process_frame
