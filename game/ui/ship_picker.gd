# The summon picker (docs/SHIPS.md, Part 4): standing on a summon pad in a
# space battle's hangar, the Mount key opens your ship loadouts as a
# carousel in Battlefront II's style, the chosen ship turning in 3D. A / D,
# the arrows, the wheel or a pip turn it; Summon (or Enter) puts that ship on
# the pad with you in the cockpit, and 1-5 (its Ships tab) summons one at
# once. Each shows by its name alone (admin report 279: no slot number; an
# unnamed one its chassis's, core ship_loadout_names). Any
# side's chassis flies for yours (its side's insignia over it in the battle).
# The server checks it all.
extends "res://ui/bf2_screen.gd"

const CarouselStage = preload("res://ui/carousel_stage.gd")

signal picked(slot: int)
signal closed

const ROLES := {"fighter": "Fighter", "interceptor": "Interceptor", "bomber": "Bomber", "transport": "Transport"}
# The footer. The number keys still summon by slot, the Ships tabs' order
# (no number shown to point at: admin report 279).
const HINT := "A / D to choose  |  Enter or 1-5 to summon  |  Esc to close"

# [{slot, name, chassis, role, faction, model (res:// glTF)}]
var choices: Array = []
var current := 0           # the one the carousel shows

var _stage: CarouselStage
var _view := Rect2()
var _spin_from := 0.0


func _ready() -> void:
	_stage = CarouselStage.new()
	add_child(_stage)
	_stage.set_active(is_visible_in_tree())


func _notification(what: int) -> void:
	if what == NOTIFICATION_VISIBILITY_CHANGED and _stage != null:
		_stage.set_active(is_visible_in_tree())


# New choices, the carousel on the first.
func set_choices(list: Array) -> void:
	choices = list
	current = 0
	queue_redraw()


func cycle(step: int) -> void:
	if choices.size() > 1:
		current = posmod(current + step, choices.size())
		queue_redraw()


func _summon(index: int) -> void:
	if index >= 0 and index < choices.size():
		picked.emit(int((choices[index] as Dictionary).get("slot", 0)))


func _paint() -> void:
	var box := centered(440, 470, Vector2(0, -20))
	frame(box)
	var x := box.position.x + 16 * u
	var w := box.size.x - 32 * u
	var y := box.position.y + 12 * u
	text("gamefont_medium", "SUMMON A SHIP", Vector2(box.get_center().x, y), "Center", ACCENT)
	y += 30 * u
	if choices.is_empty():
		text("gamefont_tiny", "No ship loadouts yet: fit a chassis in Gear & Loadouts (Ships).",
				Vector2(box.get_center().x, box.get_center().y), "Center", DIM)
		text("gamefont_tiny", "Esc to close", Vector2(box.get_center().x, box.end.y - 22 * u), "Center", DIM)
		return
	current = clampi(current, 0, choices.size() - 1)
	var c: Dictionary = choices[current]
	carousel_row(Rect2(x, y, w, 28 * u), header_text(c), "ship", choices.size(), TEXT)
	y += 34 * u
	_view = Rect2(x, y, w, 240 * u)
	draw_rect(_view, ui(Color(0, 0, 0, 0.35)))
	if _stage != null:
		var want := Vector2i(maxi(64, int(_view.size.x)), maxi(64, int(_view.size.y)))
		if _stage.size != want:
			_stage.size = want
		_stage.show_ship(str(c.get("model", "")))
		draw_texture_rect(_stage.texture(), _view, false, Color.WHITE)
	region(_view, "ship:view")
	y += _view.size.y + 10 * u
	carousel_pips(Vector2(box.get_center().x, y), "ship", choices.size(), current)
	y += 14 * u
	var sub := "%s  |  %s" % [str(c.get("chassis", "")), ROLES.get(str(c.get("role", "")), "Ship")]
	text("gamefont_small", fit_text("gamefont_small", sub, w), Vector2(box.get_center().x, y), "Center", DIM)
	button(Rect2(x, box.end.y - 84 * u, w, 36 * u), "Summon", "summon", false, true, true)
	text("gamefont_tiny", HINT, Vector2(box.get_center().x, box.end.y - 26 * u), "Center", DIM)


# The carousel's row: the ship's name, no slot number (admin report 279).
static func header_text(choice: Dictionary) -> String:
	var named := str(choice.get("name", ""))
	return named if named != "" else str(choice.get("chassis", "Ship"))


func _on_click(id: String, at: Vector2) -> void:
	if id == "ship:prev":
		cycle(-1)
	elif id == "ship:next":
		cycle(1)
	elif id.begins_with("ship:pip:"):
		current = int(id.substr(9))
	elif id == "ship:view":
		_spin_from = at.x
		if _stage != null:
			_stage.turning = false
	elif id == "summon":
		_summon(current)


func _on_drag(id: String, at: Vector2) -> void:
	if id == "ship:view" and _stage != null:
		_stage.rotate_by((at.x - _spin_from) * 0.012)
		_spin_from = at.x


func _gui_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo:
		var key := (event as InputEventKey).physical_keycode
		if key == KEY_ESCAPE:
			closed.emit()
		elif key in [KEY_A, KEY_LEFT]:
			cycle(-1)
		elif key in [KEY_D, KEY_RIGHT]:
			cycle(1)
		elif key in [KEY_ENTER, KEY_KP_ENTER, KEY_SPACE]:
			_summon(current)
		elif key >= KEY_1 and key <= KEY_5:
			var slot := int(key - KEY_1)
			for i in choices.size():
				if int((choices[i] as Dictionary).get("slot", -1)) == slot:
					_summon(i)
		accept_event()
		return
	if event is InputEventMouseButton:
		var mb := event as InputEventMouseButton
		if mb.pressed and mb.button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
			cycle(-1 if mb.button_index == MOUSE_BUTTON_WHEEL_UP else 1)
			accept_event()
			return
		if mb.button_index == MOUSE_BUTTON_LEFT and not mb.pressed and _stage != null:
			_stage.turning = true
	super._gui_input(event)
