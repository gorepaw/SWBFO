# Checks Report Bug's keys (game/ui/pause_menu.gd, admin report 273), with key presses pushed through the
# viewport as a player's would come:
# 1. Enter with no text sends nothing, adds no line and keeps the page open.
# 2. Shift+Enter adds a new line where the caret is, and sends nothing.
# 3. Enter sends the text (as Send does) and closes the menu (resumed); the text isn't changed by it.
# 4. The keypad's Enter does the same.
# 5. While a report waits for its answer, Enter sends nothing more; a held Enter's echo sends nothing.
# 6. Typing still goes in; none of these Enters reaches the game (no _unhandled_input: no chat opening).
# 7. Send's button still sends without closing; a failed send's answer stays when the page is opened again.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const PauseMenu = preload("res://ui/pause_menu.gd")
const Settings = preload("res://ui/settings.gd")


class FakeClient:
	extends RefCounted
	func get_player_status() -> Dictionary: return {"notice": "", "notice_id": 1}


# Counts the Enter presses no one took (the game's chat opens on those).
class Leak:
	extends Node
	var enters := 0
	func _unhandled_input(event: InputEvent) -> void:
		if event is InputEventKey and event.pressed \
				and (event as InputEventKey).keycode in [KEY_ENTER, KEY_KP_ENTER]:
			enters += 1


var _menu: PauseMenu
var _leak := Leak.new()
var _asked: Array = []
var _resumed := 0
var _frames := 0
var _failed := false
var _ran := false  # (_run got to its end: a script error would stop it short)


func _initialize() -> void:
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		_fail("missing hud art")
		return
	var settings := Settings.new()
	for action: Array in Settings.ACTIONS:
		settings.bindings[action[0]] = action[2]
	settings.apply()
	root.add_child(_leak)
	var layer := CanvasLayer.new()
	root.add_child(layer)
	_menu = PauseMenu.new(art)
	_menu.settings = settings
	layer.add_child(_menu)
	_menu.bug_report_requested.connect(func(text: String) -> void: _asked.append(text))
	_menu.resumed.connect(func() -> void: _resumed += 1)


func _check(ok: bool, what: String) -> void:
	if not ok and not _failed:
		_fail(what)


func _fail(what: String) -> void:
	_failed = true
	print("FAIL: bug_report_keys_test: ", what)


func _key(code: Key, shift := false, echo := false, unicode := 0) -> void:
	for pressed: bool in [true, false]:
		var key := InputEventKey.new()
		key.keycode = code
		key.physical_keycode = code
		key.pressed = pressed
		key.echo = echo and pressed
		key.shift_pressed = shift
		key.unicode = unicode if pressed else 0
		root.push_input(key)


func _open(text: String) -> void:
	_menu.open_bug_report(PackedByteArray())
	_menu._bug_edit.text = text
	var last := _menu._bug_edit.get_line_count() - 1
	_menu._bug_edit.set_caret_line(last)
	_menu._bug_edit.set_caret_column(_menu._bug_edit.get_line(last).length())


func _run() -> void:
	# 1. Empty: nothing sent, no line added, still open.
	_open("")
	_check(root.gui_get_focus_owner() == _menu._bug_edit, "the text box has the keys")
	_key(KEY_ENTER)
	_check(_asked.is_empty() and _menu.visible and _menu._page == "bug" and _menu._bug_edit.text == "",
			"empty Enter: asked %s, visible %s, text %s" % [_asked, _menu.visible, _menu._bug_edit.text.c_escape()])

	# 2. Shift+Enter: a new line, nothing sent.
	_open("The door won't open")
	_key(KEY_ENTER, true)
	_check(_menu._bug_edit.text == "The door won't open\n" and _asked.is_empty() and _menu.visible,
			"Shift+Enter: text %s, asked %s" % [_menu._bug_edit.text.c_escape(), _asked])
	# 6. Typing still goes in, after the new line.
	_key(KEY_A, false, false, "a".unicode_at(0))
	_check(_menu._bug_edit.text == "The door won't open\na", "typed: %s" % _menu._bug_edit.text.c_escape())
	_menu._bug_edit.insert_text_at_caret("t the bank")

	# 3. Enter: sent as Send sends it, the menu closed; the text as it was.
	_key(KEY_ENTER)
	_check(_asked == ["The door won't open\nat the bank"], "Enter sent: %s" % [_asked])
	_check(not _menu.visible and _resumed == 1, "Enter closed: visible %s, resumed %d" % [_menu.visible, _resumed])
	_check(_menu._bug_edit.text == "The door won't open\nat the bank", "Enter left the text: %s" % _menu._bug_edit.text.c_escape())
	_check(_leak.enters == 0, "Enter reached the game")

	# 4. The keypad's Enter.
	_menu.bug_report_done("Bug report sent.")
	_open("Fell through the floor")
	_key(KEY_KP_ENTER)
	_check(_asked.size() == 2 and _asked[1] == "Fell through the floor" and not _menu.visible and _resumed == 2,
			"keypad Enter: asked %s, visible %s" % [_asked, _menu.visible])
	_menu._bug_edit.text = ""
	_open("Keypad newline")
	_key(KEY_KP_ENTER, true)
	_check(_menu._bug_edit.text == "Keypad newline\n" and _asked.size() == 2, "Shift+keypad Enter: a new line")

	# 5. Waiting for an answer: no second send (the page stays); a held Enter's echo sends nothing.
	_menu.bug_report_sent(FakeClient.new())
	_open("Again")
	_key(KEY_ENTER)
	_check(_asked.size() == 2 and _menu.visible and _menu._bug_edit.text == "Again", "Enter while waiting sent again")
	_menu.bug_report_done("No answer from the server. Your text is still here: try again in a moment.", false)
	_open("Echo")
	_key(KEY_ENTER, false, true)
	_check(_asked.size() == 2 and _menu.visible and _menu._bug_edit.text == "Echo", "an echo Enter sent")
	_check(_leak.enters == 0, "an Enter reached the game: %d" % _leak.enters)

	# 7. Send's button: sends, stays open. A failed send's answer is still there on opening again.
	_resumed = 0
	_menu._on_click("bug_send", Vector2.ZERO)
	_check(_asked.size() == 3 and _asked[2] == "Echo" and _menu.visible and _resumed == 0, "Send: %s" % [_asked])
	_menu.bug_report_done("No answer from the server. Your text is still here: try again in a moment.", false)
	_menu.visible = false
	_menu.open_bug_report(PackedByteArray())
	_check(_menu._bug_feedback.begins_with("No answer") and _menu._bug_edit.text == "Echo", "failed answer kept")
	_menu.bug_report_done("Bug report sent.")
	_menu.visible = false
	_menu.open_bug_report(PackedByteArray())
	_check(_menu._bug_feedback == "" and _menu._bug_edit.text == "", "sent: cleared on opening again")
	_ran = true


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 2 and not _failed:
		_run()
	if _frames < 4:
		return false
	if not _ran and not _failed:
		_fail("the checks didn't all run")
	if _failed:
		quit(1)
	else:
		print("bug_report_keys_test: all passed")
		quit(0)
	return true
