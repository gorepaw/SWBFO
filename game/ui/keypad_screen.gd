# A door's keypad (docs/DUNGEONS.md, D2: the Geonosian Bio-Lab), in
# Battlefront II's frame: up to eight digits, typed or clicked, then Enter;
# Keycard tries the door with what you carry instead (a keycard, a quest).
#
#   screen.open_keypad("gate:3", "Engineering Door")
#   screen.entered.connect(func(id, code): ...)  # code 0: the Keycard button
extends "res://ui/bf2_screen.gd"

signal entered(quest_id: String, code: int)
signal closed

const MAX_DIGITS := 8

var title := "Keypad"
var digits := ""
var _quest_id := ""


func open_keypad(quest_id: String, door_name: String) -> void:
	_quest_id = quest_id
	title = door_name
	digits = ""
	visible = true
	if is_inside_tree():
		grab_focus()
	queue_redraw()


# A digit, Backspace, Enter or Escape from the keyboard.
func _gui_input(event: InputEvent) -> void:
	if event is InputEventKey and (event as InputEventKey).pressed and not (event as InputEventKey).echo:
		var key := (event as InputEventKey).keycode
		if key >= KEY_0 and key <= KEY_9:
			press("%d" % (key - KEY_0))
		elif key >= KEY_KP_0 and key <= KEY_KP_9:
			press("%d" % (key - KEY_KP_0))
		elif key == KEY_BACKSPACE:
			press("back")
		elif key == KEY_ENTER or key == KEY_KP_ENTER:
			press("enter")
		elif key == KEY_ESCAPE:
			press("close")
		else:
			return
		accept_event()
		return
	super._gui_input(event)


# A keypad button: a digit, "back", "clear", "enter", "keycard" or "close".
func press(id: String) -> void:
	if id.length() == 1 and id >= "0" and id <= "9":
		if digits.length() < MAX_DIGITS:
			digits += id
	elif id == "back":
		digits = digits.substr(0, maxi(0, digits.length() - 1))
	elif id == "clear":
		digits = ""
	elif id == "enter":
		if digits != "" and int(digits) > 0:
			entered.emit(_quest_id, int(digits))
			closed.emit()
		return
	elif id == "keycard":
		entered.emit(_quest_id, 0)
		closed.emit()
		return
	elif id == "close":
		closed.emit()
		return
	queue_redraw()


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := centered(300, 390, Vector2(0, 10))
	text("gamefont_large", title, Vector2(size.x * 0.5, box.position.y - 42 * u), "Center", ACCENT)
	draw_rect(box, ui(Color(0.04, 0.05, 0.07, 0.9)))
	frame(box)
	# The number so far, as a keypad's display shows it.
	var display := Rect2(box.position.x + 24 * u, box.position.y + 20 * u, box.size.x - 48 * u, 40 * u)
	draw_rect(display, ui(Color(0.02, 0.08, 0.05, 0.95)))
	text("gamefont_large", digits if digits != "" else "-", Vector2(display.get_center().x, display.position.y + 6 * u),
			"Center", Color(0.45, 1.0, 0.6) if digits != "" else DIM)
	var key_w := 70.0 * u
	var key_h := 40.0 * u
	var gap := 8.0 * u
	var left := box.get_center().x - (3 * key_w + 2 * gap) * 0.5
	var top := display.end.y + 16 * u
	var labels := ["1", "2", "3", "4", "5", "6", "7", "8", "9", "clear", "0", "back"]
	for i in labels.size():
		var at := Vector2(left + (i % 3) * (key_w + gap), top + floorf(i / 3.0) * (key_h + gap))
		var label: String = labels[i]
		var shown := "Clear" if label == "clear" else ("<" if label == "back" else label)
		button(Rect2(at, Vector2(key_w, key_h)), shown, label)
	var row := top + 4 * (key_h + gap) + 4 * u
	var wide := (3 * key_w + 2 * gap - gap) * 0.5
	button(Rect2(left, row, wide, key_h), "Enter", "enter", false, false, digits != "")
	button(Rect2(left + wide + gap, row, wide, key_h), "Keycard", "keycard")
	button(Rect2(box.end.x - 92 * u, box.end.y - 34 * u, 80 * u, 26 * u), "Close", "close", false, true)


func _on_click(id: String, _at: Vector2) -> void:
	press(id)
