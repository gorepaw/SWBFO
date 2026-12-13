# A dungeon door's keypad (game/ui/keypad_screen.gd, docs/DUNGEONS.md D2):
# digits clicked or typed make the number (eight at most), Back and Clear
# take them away, Enter sends it for the door it opened on and Keycard sends
# 0 (try a keycard), both closing it; Enter with nothing typed does nothing;
# it paints with Battlefront's art. And hub_ui still loads with it.
#
#   godot --headless --path game --script res://tests/keypad_screen_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const KeypadScreen = preload("res://ui/keypad_screen.gd")
const HubUI = preload("res://scenes/hub_ui.gd")

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


func _initialize() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	var screen := KeypadScreen.new(art)
	root.add_child(screen)
	screen.set_deferred("size", Vector2(1280, 720))
	var sent: Array = []
	var closes := [0]
	screen.entered.connect(func(id: String, code: int) -> void: sent.append([id, code]))
	screen.closed.connect(func() -> void: closes[0] += 1)

	screen.open_keypad("gate:3", "Engineering Door")
	_check(screen.visible and screen.title == "Engineering Door" and screen.digits == "", "opens empty, named for its door")
	screen.press("enter")
	_check(sent.is_empty() and closes[0] == 0, "Enter with nothing typed does nothing")
	for d in "518920":
		screen.press(d)
	screen.press("back")
	_check(screen.digits == "51892", "digits and Back make 51892 (got %s)" % screen.digits)
	for d in "1234567":
		screen.press(d)
	_check(screen.digits.length() == KeypadScreen.MAX_DIGITS, "at most %d digits" % KeypadScreen.MAX_DIGITS)
	screen.press("clear")
	_check(screen.digits == "", "Clear empties it")
	# Typed on the keyboard.
	for key: int in [KEY_5, KEY_1, KEY_8, KEY_9, KEY_KP_2]:
		var event := InputEventKey.new()
		event.keycode = key as Key
		event.pressed = true
		screen._gui_input(event)
	_check(screen.digits == "51892", "typed digits (got %s)" % screen.digits)
	screen.press("enter")
	_check(sent.size() == 1 and sent[0] == ["gate:3", 51892] and closes[0] == 1, "Enter sends the number for its door")
	screen.open_keypad("gate:5", "Genetics Lab Two Door")
	screen.press("keycard")
	_check(sent.size() == 2 and sent[1] == ["gate:5", 0] and closes[0] == 2, "Keycard sends 0")
	screen.queue_redraw()
	var hub: Node = HubUI.new()
	_check(hub != null, "hub_ui loads")
	hub.free()


func _process(_delta: float) -> bool:
	print("keypad_screen_test: ", "all passed" if _failures == 0 else "%d failed" % _failures)
	quit(1 if _failures > 0 else 0)
	return true
