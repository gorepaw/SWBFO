# Leaving the game is quick and loses nothing (ui/exit_screen.gd; the owner,
# 2026-12-29: "the game takes a long time to quit/exit").
#  1. Exit to Desktop, online (a server of the test's own on Mos Eisley, the
#     session only its client): the exit screen is up at once (Battlefront's
#     loading screen, "EXITING", sweeping), the server has the Goodbye (we're
#     out of its world, long before its 5 s timeout would take us), and it's
#     done inside the cap.
#  2. The window's close button the same way: the screen, the Goodbye.
#  3. Exit to Desktop hosting (the session's own server): done inside the cap
#     with the server stopped (every world saved).
#  4. The process really ends: a child Godot holding 20,000 nodes leaves with
#     exit code 7 inside the cap (SwbfoInfo.exit_now, no teardown).
#
#   <godot> --headless --path game --script res://tests/exit_screen_test.gd
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const ExitScreen = preload("res://ui/exit_screen.gd")

const ONLINE_CAP_MS := 2000
const HOSTED_CAP_MS := 5000
const PROCESS_CAP_MS := 4000

var _failures: Array[String] = []
var _db := ""
var _exited_code := -1
var _exited_at := -1


func _initialize() -> void:
	if OS.get_cmdline_user_args().has("child"):
		_child()
		return
	_run()


func _run() -> void:
	_db = ProjectSettings.globalize_path("res://exit_screen_temp.sqlite")
	_remove_db()
	var bake := ProjectSettings.globalize_path("res://imported_assets/terrain/tatooine")
	var server: Object = ClassDB.instantiate("SwbfoServer")
	server.set_database(_db)
	if server.set_hub(ProjectSettings.globalize_path("res://hubs/mos_eisley.ini")) != OK \
			or server.start(0, bake, Vector2(3500, -4800)) != OK:
		_finish(["couldn't host Mos Eisley"])
		return
	server.run_in_background()
	var at := "127.0.0.1:%d" % server.get_port()
	ExitScreen.exit_hook = func(code: int) -> void:
		_exited_code = code
		_exited_at = Time.get_ticks_msec()

	# 1. Exit to Desktop, online.
	var session := await _session_on(server, at, bake, "Quitter")
	if session == null:
		return
	var started := Time.get_ticks_msec()
	session.call("_finish", 0, true)
	_check_screen("Exit to Desktop")
	await _wait_exit("Exit to Desktop online", started, ONLINE_CAP_MS)
	await _check_left(server, "Exit to Desktop")
	_drop(session)

	# 2. The window's close button.
	session = await _session_on(server, at, bake, "Closer")
	if session == null:
		return
	started = Time.get_ticks_msec()
	# (as the window hands its close request to each node: Node's own
	# propagate_notification holds the tree, and nothing can be added then)
	session.notification(Node.NOTIFICATION_WM_CLOSE_REQUEST)
	_check_screen("the close button")
	await _wait_exit("the close button", started, ONLINE_CAP_MS)
	await _check_left(server, "the close button")
	_drop(session)
	server.stop()

	# 3. Exit to Desktop, hosting.
	_remove_db()
	var own: Object = ClassDB.instantiate("SwbfoServer")
	own.set_database(_db)
	if own.set_hub(ProjectSettings.globalize_path("res://hubs/mos_eisley.ini")) != OK \
			or own.start(0, bake, Vector2(3500, -4800)) != OK:
		_finish(["couldn't host Mos Eisley again"])
		return
	own.run_in_background()
	session = await _session_on(own, "127.0.0.1:%d" % own.get_port(), bake, "Host")
	if session == null:
		return
	session.set("_server", own)
	started = Time.get_ticks_msec()
	session.call("_finish", 0, true)
	_check_screen("Exit to Desktop hosting")
	await _wait_exit("Exit to Desktop hosting", started, HOSTED_CAP_MS)
	if session.get("_server") != null or int(own.get_port()) != 0:
		_failures.append("hosting, the server wasn't stopped before the process would end")
	_drop(session)

	# 4. The process itself.
	var output: Array = []
	var asked := Time.get_ticks_msec()
	var code := OS.execute(OS.get_executable_path(), ["--headless", "--path", ProjectSettings.globalize_path("res://"),
			"--script", "res://tests/exit_screen_test.gd", "--", "child"], output, true)
	var text := "\n".join(output)
	var leave_at := -1
	for line in text.split("\n"):
		if line.begins_with("LEAVING "):
			leave_at = int(line.get_slice(" ", 1))
	var gone_after := int(Time.get_unix_time_from_system() * 1000.0) - leave_at
	print("child: exit code %d, gone %d ms after it began leaving (%d ms in all)" % [code, gone_after, Time.get_ticks_msec() - asked])
	if code != 7:
		_failures.append("the child ended with %d, not the 7 it left with:\n%s" % [code, text])
	elif leave_at < 0 or not text.contains("Exited in"):
		_failures.append("the child never said it was leaving and gone:\n%s" % text)
	elif gone_after > PROCESS_CAP_MS:
		_failures.append("the child took %d ms to end after it began leaving (cap %d)" % [gone_after, PROCESS_CAP_MS])
	_finish(_failures)


# A session whose client (`name`) is in `server`'s world, as the real one
# is after spawning.
func _session_on(server: Object, at: String, bake: String, name: String) -> Node:
	ExitScreen.reset()
	_exited_code = -1
	_exited_at = -1
	root.disable_3d = false
	var client: Object = ClassDB.instantiate("SwbfoClient")
	if client.start(at, bake, name) != OK:
		_finish(["%s couldn't start a client" % name])
		return null
	var before: int = server.get_client_count()
	var since := Time.get_ticks_msec()
	while client.get_status() != "connected" or server.get_client_count() <= before:
		await process_frame
		client.update()
		if Time.get_ticks_msec() - since > 60000:
			_finish(["%s never joined: %s" % [name, client.get_status()]])
			return null
	var session: Node = GameSession.new()
	session.set("_client", client)
	root.add_child(session)
	return session


func _check_screen(how: String) -> void:
	var screen: Control = ExitScreen.current
	if screen == null or not screen.is_inside_tree() or not screen.visible:
		_failures.append("%s: no exit screen up at once (%s, in the tree %s, visible %s)" % [how, screen,
				screen.is_inside_tree() if screen else false, screen.visible if screen else false])
		return
	var layer := screen.get_parent() as CanvasLayer
	if layer == null or layer.layer < 100:
		_failures.append("%s: the exit screen isn't over everything (layer %s)" % [how, layer.layer if layer else "none"])
	if str(screen.get("title")) != "EXITING" or not bool(screen.get("sweep")):
		_failures.append("%s: the screen says %s, its bar sweeping: %s" % [how, screen.get("title"), screen.get("sweep")])


func _wait_exit(how: String, started: int, cap_ms: int) -> void:
	while _exited_at < 0 and Time.get_ticks_msec() - started < cap_ms + 15000:
		await process_frame
	if _exited_at < 0:
		_failures.append("%s: never ended" % how)
		return
	var took := _exited_at - started
	print("%s: done in %d ms" % [how, took])
	if took > cap_ms:
		_failures.append("%s took %d ms (cap %d)" % [how, took, cap_ms])
	if _exited_code != 0:
		_failures.append("%s: exit code %d" % [how, _exited_code])


# The server let us go on the Goodbye (it would take 5 s to time us out).
func _check_left(server: Object, how: String) -> void:
	var since := Time.get_ticks_msec()
	while server.get_client_count() > 0 and Time.get_ticks_msec() - since < 1000:
		await process_frame
	if server.get_client_count() > 0:
		_failures.append("%s: the server still has us %d ms after we left (no Goodbye)" % [how, Time.get_ticks_msec() - since])


func _drop(session: Node) -> void:
	if ExitScreen.current != null and is_instance_valid(ExitScreen.current):
		ExitScreen.current.get_parent().queue_free()
	session.queue_free()


# The child: 20,000 nodes up, then gone with code 7 by ExitScreen.leave.
func _child() -> void:
	var holder := Node3D.new()
	root.add_child(holder)
	for i in 20000:
		var n := Node3D.new()
		n.position = Vector3(i % 100, 0, floorf(i / 100.0))
		holder.add_child(n)
	await process_frame
	print("LEAVING %d" % int(Time.get_unix_time_from_system() * 1000.0))
	ExitScreen.leave(self, 7)
	await create_timer(30.0).timeout
	print("still here")
	quit(1)


func _remove_db() -> void:
	for suffix in ["", "-shm", "-wal"]:
		if FileAccess.file_exists(_db + suffix):
			DirAccess.remove_absolute(_db + suffix)


func _finish(failures: Array) -> void:
	ExitScreen.exit_hook = Callable()
	_remove_db()
	for f: String in failures:
		print("FAIL: " + f)
	if failures.is_empty():
		print("exit_screen_test: all passed")
	quit(1 if not failures.is_empty() else 0)
