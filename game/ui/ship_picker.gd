# The summon picker (docs/SHIPS.md, Part 4): standing on a summon pad in a
# space battle's hangar, the Mount key opens your ship loadouts as a
# carousel in Battlefront II's style, the chosen ship turning in 3D. A / D,
# the arrows, the wheel or a pip turn it; Summon (or Enter) puts that ship on
# the pad with you in the cockpit, and its number summons one at once. Ships
# that fly for the other side are shown, dimmed. The server checks it all.
extends "res://ui/bf2_screen.gd"

const CarouselStage = preload("res://ui/carousel_stage.gd")

signal picked(slot: int)
signal closed

const ROLES := {"fighter": "Fighter", "interceptor": "Interceptor", "bomber": "Bomber", "transport": "Transport"}

# [{slot, name, chassis, role, faction, model (res:// glTF), ok}]: ok, it flies for our side.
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


# New choices, the carousel on the first that flies for our side.
func set_choices(list: Array) -> void:
	choices = list
	current = 0
	for i in choices.size():
		if bool((choices[i] as Dictionary).get("ok", false)):
			current = i
			break
	queue_redraw()


func cycle(step: int) -> void:
	if choices.size() > 1:
		current = posmod(current + step, choices.size())
		queue_redraw()


func _summon(index: int) -> void:
	if index >= 0 and index < choices.size() and bool((choices[index] as Dictionary).get("ok", false)):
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
	var ok := bool(c.get("ok", false))
	carousel_row(Rect2(x, y, w, 28 * u), "%d  %s" % [int(c.get("slot", 0)) + 1, str(c.get("name", ""))], "ship",
			choices.size(), TEXT if ok else DIM)
	y += 34 * u
	_view = Rect2(x, y, w, 240 * u)
	draw_rect(_view, Color(0, 0, 0, 0.35))
	if _stage != null:
		var want := Vector2i(maxi(64, int(_view.size.x)), maxi(64, int(_view.size.y)))
		if _stage.size != want:
			_stage.size = want
		_stage.show_ship(str(c.get("model", "")))
		draw_texture_rect(_stage.texture(), _view, false, Color.WHITE if ok else Color(1, 1, 1, 0.45))
	region(_view, "ship:view")
	y += _view.size.y + 10 * u
	var dimmed: Array = []
	for i in choices.size():
		if not bool((choices[i] as Dictionary).get("ok", false)):
			dimmed.append(i)
	carousel_pips(Vector2(box.get_center().x, y), "ship", choices.size(), current, dimmed)
	y += 14 * u
	var sub := "%s  |  %s" % [str(c.get("chassis", "")), ROLES.get(str(c.get("role", "")), "Ship")]
	text("gamefont_small", fit_text("gamefont_small", sub, w), Vector2(box.get_center().x, y), "Center", DIM)
	y += 20 * u
	if not ok:
		text("gamefont_tiny", "Flies for the %s" % str(c.get("faction", "")).capitalize(),
				Vector2(box.get_center().x, y), "Center", Color(1, 0.4, 0.35))
	button(Rect2(x, box.end.y - 84 * u, w, 36 * u), "Summon", "summon", false, true, ok)
	text("gamefont_tiny", "A / D to choose  |  Enter or its number to summon  |  Esc to close",
			Vector2(box.get_center().x, box.end.y - 26 * u), "Center", DIM)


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
