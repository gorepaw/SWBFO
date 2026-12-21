# Checks for controller bindings in the keymapper (bug report 201): each
# action has a keyboard/mouse binding and a controller one (game/ui/settings.gd,
# game/ui/options_view.gd). No controller is attached: the inputs are
# synthesized InputEventJoypadButton / InputEventJoypadMotion events.
# 1. The defaults: keyboard as before, the gamepad layout beside it, both in
#    the input actions; a stick's push is analog past the deadzone.
# 2. Names: "A / Cross", "Right Trigger", "Left Stick Up", "Joystick Button 6",
#    "Axis 3+", "Unbound".
# 3. Binding on the Keybinds page (the main menu's Settings screen): a
#    button, a trigger, a stick (a small push or one from where the axis
#    already sat doesn't bind), Backspace clears, Escape cancels, a key on
#    the keyboard column as before; the page draws without errors.
# 4. Saved and loaded with the rest (to a test file, not the player's), and
#    an older settings file without controller bindings keeps its keys and
#    gets the default controller ones; one that doesn't parse is ignored.
# Pass a path as the first user argument to save a screenshot of the page.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const Settings = preload("res://ui/settings.gd")
const SettingsScreen = preload("res://ui/settings_screen.gd")

const TEST_PATH := "user://controller_bindings_test.cfg"

var _screen: SettingsScreen
var _settings: Settings
var _frames := 0
var _failed := false


func _fail(why: String) -> void:
	push_error("controller_bindings_test: " + why)
	_failed = true
	quit(1)


func _button(index: int, pressed := true) -> InputEventJoypadButton:
	var e := InputEventJoypadButton.new()
	e.device = 0
	e.button_index = index as JoyButton
	e.pressed = pressed
	return e


func _motion(axis: int, value: float) -> InputEventJoypadMotion:
	var e := InputEventJoypadMotion.new()
	e.device = 0
	e.axis = axis as JoyAxis
	e.axis_value = value
	return e


func _key(code: Key) -> InputEventKey:
	var e := InputEventKey.new()
	e.physical_keycode = code
	e.pressed = true
	return e


func _has_pad_event(action: String, event: InputEvent) -> bool:
	return InputMap.event_is_action(event, action, true)


func _initialize() -> void:
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_PATH))
	var settings := Settings.new()
	settings.path = TEST_PATH
	settings.apply()

	# 1. Defaults.
	if int(settings.bindings["move_forward"]) != KEY_W or str(settings.bindings["fire"]) != "mouse:1":
		return _fail("keyboard defaults changed")
	if settings.pad_bindings["move_forward"] != "pad:a1-" or settings.pad_bindings["fire"] != "pad:a5+" \
			or settings.pad_bindings["jump"] != "pad:b0" or settings.pad_bindings["inventory"] != "":
		return _fail("controller defaults: %s" % settings.pad_bindings)
	if not _has_pad_event("move_forward", _key(KEY_W)) or not _has_pad_event("move_forward", _motion(JOY_AXIS_LEFT_Y, -1.0)):
		return _fail("move_forward should take W and the left stick up")
	if _has_pad_event("move_forward", _motion(JOY_AXIS_LEFT_Y, 1.0)):
		return _fail("move_forward shouldn't take the left stick down")
	if not _has_pad_event("jump", _button(JOY_BUTTON_A)) or not _has_pad_event("fire", _motion(JOY_AXIS_TRIGGER_RIGHT, 1.0)):
		return _fail("jump on A, fire on the right trigger")
	if InputMap.action_get_events("look_left").size() != 1:
		return _fail("Look Left: the stick only, no key")
	# Analog: half way past the deadzone, half strength; inside it, none.
	Input.parse_input_event(_motion(JOY_AXIS_LEFT_Y, -(Settings.PAD_DEADZONE + (1.0 - Settings.PAD_DEADZONE) * 0.5)))
	Input.flush_buffered_events()
	var strength := Input.get_action_strength("move_forward")
	if absf(strength - 0.5) > 0.02:
		return _fail("move_forward's strength should be 0.5, is %.3f" % strength)
	Input.parse_input_event(_motion(JOY_AXIS_LEFT_Y, -0.1))
	Input.flush_buffered_events()
	if Input.get_action_strength("move_forward") != 0.0:
		return _fail("a stick inside the deadzone still moves")
	Input.parse_input_event(_motion(JOY_AXIS_LEFT_Y, 0.0))
	Input.flush_buffered_events()

	# 2. Names.
	var names := {"pad:b0": "A / Cross", "pad:b6": "Start / Options", "pad:a5+": "Right Trigger",
			"pad:a1-": "Left Stick Up", "pad:a2+": "Right Stick Right", "pad:b12": "D-Pad Down",
			"joy:b5": "Joystick Button 6", "joy:a2+": "Axis 3+", "joy:a0-": "Axis 1-", "": "Unbound",
			"pad:x3": "Unbound"}
	for binding: String in names:
		if Settings.binding_name(binding) != names[binding]:
			return _fail("%s is named %s, not %s" % [binding, Settings.binding_name(binding), names[binding]])
	if Settings.binding_name(KEY_W) != "W" or Settings.binding_name("mouse:2") != "Right Mouse":
		return _fail("keyboard names changed")

	_settings = settings


# 3. Binding on the page (in the tree, from the first frame).
func _bind_on_page() -> void:
	var settings := _settings
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		return _fail("missing hud art")
	var layer := CanvasLayer.new()
	root.add_child(layer)
	_screen = SettingsScreen.new(art)
	layer.add_child(_screen)
	_screen.open(settings)
	_screen._on_click("page:keybinds", Vector2.ZERO)

	# A button on the controller column (an unknown device: a joystick's).
	_screen._on_click("bind:pad:inventory", Vector2.ZERO)
	_screen._gui_input(_button(5))
	if settings.pad_bindings["inventory"] != "joy:b5" or _screen._rebinding != "":
		return _fail("binding a button: %s" % settings.pad_bindings["inventory"])
	if not _has_pad_event("inventory", _button(5)):
		return _fail("the bound button isn't in the inventory action")
	# A small push, a released button and a mouse move don't end the wait.
	_screen._on_click("bind:pad:fire", Vector2.ZERO)
	_screen._gui_input(_motion(JOY_AXIS_TRIGGER_LEFT, 0.3))
	_screen._gui_input(_button(2, false))
	if _screen._rebinding != "pad:fire":
		return _fail("a small push or a release ended the wait")
	_screen._gui_input(_motion(JOY_AXIS_TRIGGER_LEFT, 0.95))
	if settings.pad_bindings["fire"] != "joy:a4+":
		return _fail("binding a trigger: %s" % settings.pad_bindings["fire"])
	# An axis already pushed when the binding began (a throttle at its end)
	# doesn't bind where it sits, only when moved.
	_screen._on_click("bind:pad:sprint", Vector2.ZERO)
	settings.pad_rest = {"0:6": 1.0}
	_screen._gui_input(_motion(6, 0.98))
	if _screen._rebinding != "pad:sprint":
		return _fail("an axis resting where it sat bound")
	_screen._gui_input(_motion(6, -0.9))
	if settings.pad_bindings["sprint"] != "joy:a6-":
		return _fail("binding a moved axis: %s" % settings.pad_bindings["sprint"])
	# A controller input on the keyboard column sets the controller binding.
	_screen._on_click("bind:datapad", Vector2.ZERO)
	_screen._gui_input(_button(3))
	if settings.pad_bindings["datapad"] != "joy:b3" or int(settings.bindings["datapad"]) != KEY_P:
		return _fail("a button on the keyboard column")
	# Backspace clears the clicked column; Escape cancels.
	_screen._on_click("bind:pad:jump", Vector2.ZERO)
	_screen._gui_input(_key(KEY_BACKSPACE))
	if settings.pad_bindings["jump"] != "" or InputMap.action_get_events("jump").size() != 1:
		return _fail("Backspace should clear Jump's controller binding")
	_screen._on_click("bind:pad:crouch", Vector2.ZERO)
	_screen._gui_input(_key(KEY_ESCAPE))
	if settings.pad_bindings["crouch"] != "pad:b1" or _screen._rebinding != "":
		return _fail("Escape should cancel")
	# A key as before.
	_screen._on_click("bind:reload", Vector2.ZERO)
	_screen._gui_input(_key(KEY_T))
	if int(settings.bindings["reload"]) != KEY_T or settings.pad_bindings["reload"] != "pad:b2":
		return _fail("a key on the keyboard column")
	# Through the window, as a real controller's input comes: to the screen
	# with the focus.
	_screen._on_click("bind:pad:scanner", Vector2.ZERO)
	if _screen.get_viewport().gui_get_focus_owner() != _screen:
		return _fail("the screen should have the focus while a binding waits")
	_screen.get_viewport().push_input(_button(JOY_BUTTON_DPAD_LEFT))
	if settings.pad_bindings["scanner"] != "joy:b13":
		return _fail("a controller's button through the window didn't bind: %s" % settings.pad_bindings["scanner"])
	_screen._on_click("bind:pad:zoom", Vector2.ZERO)  # left waiting, to be drawn so


func _process(_delta: float) -> bool:
	if _failed:
		return true
	_frames += 1
	if _frames == 1:
		_bind_on_page()
		return _failed
	if _frames < 8:
		return false
	_finish()
	return true


func _finish() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() > 0 and DisplayServer.get_name() != "headless":
		_screen.get_viewport().get_texture().get_image().save_png(args[0])
	var settings := _screen.settings
	_screen._gui_input(_key(KEY_ESCAPE))
	# 4. Saved and loaded.
	settings.save_file()
	var loaded := Settings.new()
	loaded.path = TEST_PATH
	loaded.load_file()
	for action: Array in Settings.ACTIONS:
		var name: String = action[0]
		if loaded.pad_bindings[name] != settings.pad_bindings[name] or str(loaded.bindings[name]) != str(settings.bindings[name]):
			return _fail("%s didn't load as saved: %s / %s" % [name, loaded.bindings[name], loaded.pad_bindings[name]])
	if not _has_pad_event("inventory", _button(5)) or not _has_pad_event("fire", _motion(JOY_AXIS_TRIGGER_LEFT, 1.0)) \
			or not _has_pad_event("fire", _mouse_left()):
		return _fail("loaded bindings aren't in the actions")
	# An older file: keys only.
	var old := ConfigFile.new()
	old.set_value("controls_options", "version", Settings.CONTROLS_VERSION)
	old.set_value("controls", "move_forward", KEY_UP)
	old.set_value("controls", "fire", "mouse:2")
	old.set_value("controls_pad", "jump", "bogus")
	old.save(TEST_PATH)
	var older := Settings.new()
	older.path = TEST_PATH
	older.load_file()
	if int(older.bindings["move_forward"]) != KEY_UP or str(older.bindings["fire"]) != "mouse:2":
		return _fail("an older file's keys didn't load")
	if older.pad_bindings["move_forward"] != "pad:a1-" or older.pad_bindings["jump"] != "pad:b0":
		return _fail("an older file should get the default controller bindings")
	if older.bindings["look_up"] != "":
		return _fail("Look Up has no key by default")
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_PATH))
	print("controller_bindings_test: OK")
	quit(0)


func _mouse_left() -> InputEventMouseButton:
	var e := InputEventMouseButton.new()
	e.button_index = MOUSE_BUTTON_LEFT
	e.pressed = true
	return e
