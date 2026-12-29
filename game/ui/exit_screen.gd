# Leaving the game: the title's Quit, the pause menu's Exit to Desktop, the
# window's close button or Alt+F4 (the owner, 2026-12-29: "the game takes a
# long time to quit/exit"). Battlefront II's loading screen goes up at once,
# "EXITING", its light blinking and a bar sweeping, while what must be done
# first is: the server told we've gone (hosting, the worlds saved). Then the
# process ends there and then (SwbfoInfo.exit_now). Godot's own teardown,
# freeing a world of 40,000 nodes, its servers and caches one by one, took
# 2-5 s after a session and writes nothing anyone needs.
#
# What must be done first is a node's in PREPARE_GROUP: its
# prepare_exit(screen) is awaited (a coroutine or not), the screen moving
# meanwhile. Settings, keybinds and the like are saved as they change.
extends "res://ui/loading_screen.gd"

const PREPARE_GROUP := &"exit_prepare"
const HUD_DIR := "res://imported_assets/hud"
const LAYER := 128  # (a CanvasLayer's highest: over the pause menu and every HUD)
const GIVE_UP_S := 15.0  # the process ends by then whatever is still going

static var leaving := false
static var current: Control = null  # the screen, once up
# Tests: called with the exit code in place of ending the process.
static var exit_hook := Callable()
static var _ended := false
static var _leaving_count := 0  # (a test's leaving again: an earlier one's GIVE_UP_S doesn't end this one)


# Leaves the game with exit code `code`. `shared_art`: the caller's Bf2Art,
# if it has one (else read anew).
static func leave(tree: SceneTree, code := 0, shared_art: RefCounted = null) -> void:
	if leaving:
		return
	leaving = true
	_leaving_count += 1
	var this_leaving := _leaving_count
	var started := Time.get_ticks_msec()
	var headless := DisplayServer.get_name().to_lower().contains("headless")
	if shared_art == null and not headless:
		shared_art = Bf2Art.load_from(HUD_DIR)
		if shared_art != null:
			shared_art = shared_art.ui_view()
	var layer := CanvasLayer.new()
	layer.layer = LAYER
	layer.process_mode = Node.PROCESS_MODE_ALWAYS
	tree.root.add_child(layer)
	var screen: Control = load("res://ui/exit_screen.gd").new(shared_art)
	screen.process_mode = Node.PROCESS_MODE_ALWAYS
	screen.show_exiting()
	layer.add_child(screen)
	current = screen
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
	AudioServer.set_bus_mute(0, true)  # (the Master bus: the game falls silent as it goes)
	# Whatever happens below, gone by GIVE_UP_S.
	tree.create_timer(GIVE_UP_S, true).timeout.connect(func() -> void:
		if this_leaving == _leaving_count:
			_end(tree, code, started, "gave up waiting"))
	# The screen drawn before anything slow starts; behind it the world
	# needn't be (the frames below are the screen's alone).
	await tree.process_frame
	tree.root.disable_3d = true
	await tree.process_frame
	for node: Node in tree.get_nodes_in_group(PREPARE_GROUP):
		if is_instance_valid(node) and node.has_method("prepare_exit"):
			await node.call("prepare_exit", screen)
	_end(tree, code, started, "")


static func _end(tree: SceneTree, code: int, started: int, why: String) -> void:
	if _ended:
		return
	_ended = true
	# An error line: Godot flushes its log file on those (the process ends
	# without the teardown that would close it).
	printerr("Exited in %d ms%s." % [Time.get_ticks_msec() - started, (" (%s)" % why) if why != "" else ""])
	if exit_hook.is_valid():
		exit_hook.call(code)
		return
	if ClassDB.class_exists(&"SwbfoInfo") and ClassDB.class_has_method(&"SwbfoInfo", &"exit_now"):
		ClassDB.class_call_static(&"SwbfoInfo", &"exit_now", code)
	tree.quit(code)  # (only where the extension isn't there to end it)


# Tests: ready to leave again.
static func reset() -> void:
	leaving = false
	_ended = false
	current = null


func show_exiting() -> void:
	show_loading("EXITING", "Leaving the galaxy...", "hud_flag_icon", "Your character is saved as you leave.")
	sweep = true
