# A yes-or-no question before something that can't be undone (an admin
# calling off a city battle, the End key): a title, a line or two on what
# happens, and two buttons. Yes emits confirmed, then closed; No or Esc
# only closed.
#
#   screen.open_confirm("CALL OFF THE BATTLE?", "The battle for Theed ends now.", "Call It Off")
extends "res://ui/bf2_screen.gd"

signal confirmed
signal closed

var _title := ""
var _message := ""
var _yes := "Yes"


func open_confirm(title: String, message: String, yes_label := "Yes") -> void:
	_title = title
	_message = message
	_yes = yes_label
	visible = true
	queue_redraw()


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := centered(520, 190)
	text("gamefont_large", _title, Vector2(size.x * 0.5, box.position.y - 40 * u), "Center", ACCENT)
	frame(box)
	var y := box.position.y + 24 * u
	var line_h: float = art.line_height("gamefont_small", u) + 2 * u
	for line in wrap_lines("gamefont_small", _message, box.size.x - 48 * u):
		text("gamefont_small", line, Vector2(box.get_center().x, y), "Center", TEXT)
		y += line_h
	var bottom := box.end.y - 52 * u
	button(Rect2(box.get_center().x - 170 * u, bottom, 160 * u, 32 * u), _yes, "yes")
	button(Rect2(box.get_center().x + 10 * u, bottom, 160 * u, 32 * u), "Cancel", "no")


func _on_click(id: String, _at: Vector2) -> void:
	visible = false
	if id == "yes":
		confirmed.emit()
	closed.emit()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and (event as InputEventKey).physical_keycode == KEY_ESCAPE:
		visible = false
		closed.emit()
		accept_event()
		return
	super._gui_input(event)
