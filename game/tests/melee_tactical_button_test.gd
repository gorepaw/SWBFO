# Bug report 331 ("dont seem to be able to use tactical with melee out"): with
# a melee weapon held, Use Tactical guarded (as Block) and threw nothing. Now:
# 1. GameSession.guard_and_tactical: Use Tactical throws with any weapon out,
#    a melee one too; Block guards only with a melee weapon; while guarding
#    nothing's thrown.
# 2. The bindings: Use Tactical (right mouse, the right bumper) isn't Block;
#    Block is Alt and, on a controller, the Left Trigger (shared with Zoom: a
#    melee weapon has no zoom).
# 3. A settings file from before (version 2) with no controller Block gets the
#    Left Trigger; one saved since keeps what the player chose (even none).
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const Settings = preload("res://ui/settings.gd")

const TEST_PATH := "user://melee_tactical_button_test.cfg"


func _fail(why: String) -> void:
	push_error("melee_tactical_button_test: " + why)
	print("FAIL melee_tactical_button_test: " + why)
	quit(1)


func _mouse(button: MouseButton) -> InputEventMouseButton:
	var e := InputEventMouseButton.new()
	e.button_index = button
	e.pressed = true
	return e


func _pad_button(index: int) -> InputEventJoypadButton:
	var e := InputEventJoypadButton.new()
	e.device = 0
	e.button_index = index as JoyButton
	e.pressed = true
	return e


func _left_trigger() -> InputEventJoypadMotion:
	var e := InputEventJoypadMotion.new()
	e.device = 0
	e.axis = JOY_AXIS_TRIGGER_LEFT
	e.axis_value = 1.0
	return e


func _key(code: Key) -> InputEventKey:
	var e := InputEventKey.new()
	e.physical_keycode = code
	e.pressed = true
	return e


func _initialize() -> void:
	# 1. The buttons to the server's.
	var hands: Dictionary = GameSession.guard_and_tactical(true, false, true)
	if not bool(hands["secondary"]) or bool(hands["block"]):
		return _fail("Use Tactical with a melee weapon out should throw, not guard: %s" % hands)
	hands = GameSession.guard_and_tactical(false, false, true)
	if not bool(hands["secondary"]) or bool(hands["block"]):
		return _fail("Use Tactical with a gun out should throw: %s" % hands)
	hands = GameSession.guard_and_tactical(true, true, false)
	if bool(hands["secondary"]) or not bool(hands["block"]):
		return _fail("Block with a melee weapon out should guard: %s" % hands)
	hands = GameSession.guard_and_tactical(true, true, true)
	if bool(hands["secondary"]) or not bool(hands["block"]):
		return _fail("guarding, nothing's thrown: %s" % hands)
	hands = GameSession.guard_and_tactical(false, true, false)
	if bool(hands["block"]) or bool(hands["secondary"]):
		return _fail("Block with a gun out does nothing: %s" % hands)

	# 2. The default bindings.
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_PATH))
	var settings := Settings.new()
	settings.path = TEST_PATH
	settings.apply()
	if int(settings.bindings["block"]) != KEY_ALT or str(settings.pad_bindings["block"]) != "pad:a4+":
		return _fail("Block should be Alt and the Left Trigger: %s / %s" % [settings.bindings["block"], settings.pad_bindings["block"]])
	if InputMap.event_is_action(_mouse(MOUSE_BUTTON_RIGHT), "block", true) \
			or InputMap.event_is_action(_pad_button(JOY_BUTTON_RIGHT_SHOULDER), "block", true):
		return _fail("Use Tactical's right mouse / right bumper shouldn't be Block")
	if not InputMap.event_is_action(_mouse(MOUSE_BUTTON_RIGHT), "grenade", true) \
			or not InputMap.event_is_action(_pad_button(JOY_BUTTON_RIGHT_SHOULDER), "grenade", true):
		return _fail("Use Tactical should be the right mouse and the right bumper")
	if not InputMap.event_is_action(_key(KEY_ALT), "block", true) \
			or not InputMap.event_is_action(_left_trigger(), "block", true) \
			or not InputMap.event_is_action(_left_trigger(), "zoom", true):
		return _fail("Block should take Alt and the Left Trigger (Zoom's too)")

	# 3. Older files.
	var old := ConfigFile.new()
	old.set_value("controls_options", "version", 2)
	old.set_value("controls", "block", KEY_V)
	old.set_value("controls_pad", "block", "")
	old.set_value("controls_pad", "jump", "pad:b3")
	old.save(TEST_PATH)
	var older := Settings.new()
	older.path = TEST_PATH
	older.load_file()
	if str(older.pad_bindings["block"]) != "pad:a4+":
		return _fail("a version 2 file should get Block on the Left Trigger: %s" % older.pad_bindings["block"])
	if int(older.bindings["block"]) != KEY_V or str(older.pad_bindings["jump"]) != "pad:b3":
		return _fail("a version 2 file's own bindings should stay: %s / %s" % [older.bindings["block"], older.pad_bindings["jump"]])
	older.save_file()
	old.load(TEST_PATH)
	if int(old.get_value("controls_options", "version", 0)) != Settings.CONTROLS_VERSION:
		return _fail("saved at the current version")
	old.set_value("controls_pad", "block", "")
	old.save(TEST_PATH)
	var newer := Settings.new()
	newer.path = TEST_PATH
	newer.load_file()
	if str(newer.pad_bindings["block"]) != "":
		return _fail("a current file's cleared Block should stay cleared: %s" % newer.pad_bindings["block"])
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_PATH))
	print("melee_tactical_button_test: OK")
	quit(0)
