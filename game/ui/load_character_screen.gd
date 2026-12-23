# Load Character screen: lists saved characters from SwbfoCharacterStore
# (name, species, gender, location), lets the player enter the world, delete
# a character (its name typed out to confirm), or jump to New Character.
extends "res://ui/bf2_screen.gd"

signal character_selected(record: Dictionary)
signal new_requested
signal closed

var _store: Object
var _characters: Array = []
var _selected := 0
var _confirm_delete := false
var _scroll := 0
var _delete_name: LineEdit  # the selected character's name, typed to delete it
var _caret := 0.0

const ROWS := 7


func _ready() -> void:
	# A LineEdit for the keys (and the clipboard), unseen; the field and what's
	# typed are drawn in Battlefront's font in _paint, as the chat line is.
	_delete_name = LineEdit.new()
	_delete_name.visible = false
	_delete_name.modulate = Color(1, 1, 1, 0)
	_delete_name.context_menu_enabled = false
	_delete_name.max_length = 40
	_delete_name.text_changed.connect(func(_t: String) -> void: queue_redraw())
	_delete_name.text_submitted.connect(func(_t: String) -> void: _on_click("delete", Vector2.ZERO))
	_delete_name.gui_input.connect(func(event: InputEvent) -> void:
		if event is InputEventKey and event.pressed and (event as InputEventKey).physical_keycode == KEY_ESCAPE:
			_cancel_delete()
			_delete_name.accept_event())
	add_child(_delete_name)
	set_process(false)


# Blinks the caret while the name is being typed.
func _process(delta: float) -> void:
	var was := fmod(_caret, 1.0) < 0.6
	_caret += delta
	if (fmod(_caret, 1.0) < 0.6) != was:
		queue_redraw()


func open(store: Object) -> void:
	_store = store
	_cancel_delete()
	refresh()
	visible = true
	grab_focus()
	queue_redraw()


func refresh() -> void:
	_characters = _store.list_characters() if _store != null else []
	if _characters.is_empty():
		_selected = -1
	else:
		_selected = clampi(_selected, 0, _characters.size() - 1)
	queue_redraw()


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0.02, 0.03, 0.06, 0.72)))
	var box := centered(660, 440)
	frame(box)
	text("gamefont_large", "Load Character", Vector2(box.get_center().x, box.position.y + 18 * u), "Center", ACCENT)

	var list_rect := Rect2(box.position + Vector2(28, 66) * u, Vector2(box.size.x - 56 * u, 280 * u))
	draw_rect(list_rect, ui(Color(0.03, 0.04, 0.08, 0.85)))
	draw_rect(list_rect, ui(Color(0.3, 0.36, 0.5, 0.8)), false, maxf(1.0, u))

	if _characters.is_empty():
		text("gamefont_medium", "No saved characters yet.", list_rect.get_center() - Vector2(0, 12 * u), "Center", DIM)
	else:
		var row_h := 38.0 * u
		_scroll = clampi(_scroll, 0, maxi(0, _characters.size() - ROWS))
		var overflow := _characters.size() > ROWS
		scrollbar(Rect2(list_rect.end.x - 12 * u, list_rect.position.y + 6 * u, 8 * u, ROWS * row_h - 4 * u), "_scroll",
				ROWS, _characters.size())
		for i in range(_scroll, mini(_characters.size(), _scroll + ROWS)):
			var rec: Dictionary = _characters[i]
			var row := Rect2(list_rect.position + Vector2(8 * u, (6 + (i - _scroll) * 38) * u),
					Vector2(list_rect.size.x - (28.0 if overflow else 16.0) * u, row_h - 4 * u))
			var sel := i == _selected
			if sel or _hover == "char:%d" % i:
				draw_rect(row, ui(Color(0.2, 0.45, 0.85, 0.45 if sel else 0.22)))
			region(row, "char:%d" % i)
			text("gamefont_medium", str(rec["name"]), row.position + Vector2(12, 7) * u, "Left",
					ACCENT if sel else TEXT)
			var info := "%s %s  -  %s" % [str(rec["species"]).capitalize(), str(rec["gender"]).capitalize(),
					str(rec["location"])]
			if bool(rec.get("gm", false)):
				info = "Game Master  -  " + info  # (docs/GM.md)
			text("gamefont_small", info, Vector2(row.end.x - 12 * u, row.position.y + 10 * u), "Right", DIM)

	var by := box.end.y - 56 * u
	var has_sel := _selected >= 0 and _selected < _characters.size()
	button(Rect2(Vector2(box.position.x + 28 * u, by), Vector2(160, 34) * u), "Enter World", "enter", false, false, has_sel)
	if _confirm_delete and has_sel:
		# Deleting can't be undone: the name, typed out, unlocks it.
		var matches := _typed_matches()
		# The prompt, then the field in the room left after it (the name cut
		# short if a long one would leave the field too narrow).
		var left := box.position.x + 28 * u
		var right := box.end.x - 28 * u
		var min_field := 170.0 * u
		var bare := art.text_width("gamefont_small", "Type \"\" to delete it for good:", u) as float
		var doomed := fit_text("gamefont_small", str(_characters[_selected]["name"]),
				right - left - min_field - 10 * u - bare)
		var prompt := "Type \"%s\" to delete it for good:" % doomed
		var field := Rect2(left + art.text_width("gamefont_small", prompt, u) + 10 * u, by - 36 * u, 0, 26 * u)
		field.size.x = right - field.position.x
		var lh := art.line_height("gamefont_small", u) as float
		var text_y := field.position.y + (field.size.y - lh) * 0.5
		text("gamefont_small", prompt, Vector2(left, text_y), "Left", Color(1.0, 0.55, 0.4))
		draw_rect(field, ui(Color(0.03, 0.04, 0.08, 0.85)))
		draw_rect(field, ui(Color(0.3, 0.36, 0.5, 0.8) if not _delete_name.has_focus() else Color(0.55, 0.65, 0.85, 0.9)),
				false, maxf(1.0, u))
		var room := field.size.x - 16 * u
		var typed := _delete_name.text
		var caret := "_" if _delete_name.has_focus() and fmod(_caret, 1.0) < 0.6 else ""
		while typed != "" and art.text_width("gamefont_small", typed + "_", u) > room:
			typed = typed.substr(1)
		if typed == "" and caret == "" and not _delete_name.has_focus():
			text("gamefont_small", "Character's name", Vector2(field.position.x + 8 * u, text_y), "Left", DIM)
		else:
			text("gamefont_small", typed + caret, Vector2(field.position.x + 8 * u, text_y), "Left",
					ACCENT if matches else TEXT)
		_delete_name.visible = true
		_delete_name.position = field.position
		_delete_name.size = field.size
		set_process(true)
		button(Rect2(Vector2(box.position.x + 200 * u, by), Vector2(140, 34) * u),
				"Delete Forever" if matches else "Cancel Delete", "delete", matches, true, true)
	else:
		_delete_name.visible = false
		set_process(false)
		button(Rect2(Vector2(box.position.x + 200 * u, by), Vector2(140, 34) * u), "Delete", "delete", false, true, has_sel)
	button(Rect2(Vector2(box.position.x + 352 * u, by), Vector2(140, 34) * u), "New Character", "new")
	button(Rect2(Vector2(box.end.x - 148 * u, by), Vector2(120, 34) * u), art.localize("common.back"), "back")


# The name in the box is the selected character's (case and spaces at the ends aside).
func _typed_matches() -> bool:
	if _selected < 0 or _selected >= _characters.size() or _delete_name == null:
		return false
	var want := str(_characters[_selected]["name"]).strip_edges().to_lower()
	return want != "" and _delete_name.text.strip_edges().to_lower() == want


func _cancel_delete() -> void:
	_confirm_delete = false
	if _delete_name != null:
		_delete_name.text = ""
		_delete_name.visible = false
		_delete_name.release_focus()
	queue_redraw()


func _on_click(id: String, _at: Vector2) -> void:
	if id.begins_with("char:"):
		_selected = int(id.substr(5))
		_cancel_delete()
		return
	match id:
		"enter":
			if _selected >= 0 and _selected < _characters.size():
				_cancel_delete()
				visible = false
				character_selected.emit(_characters[_selected])
		"delete":
			if _selected >= 0 and _selected < _characters.size():
				if not _confirm_delete:
					_confirm_delete = true
					_delete_name.text = ""
					queue_redraw()
					_delete_name.call_deferred("grab_focus")
				elif not _typed_matches():
					_cancel_delete()
				else:
					var rec: Dictionary = _characters[_selected]
					if _store != null and _store.delete_character(int(rec["id"])):
						_cancel_delete()
						refresh()
		"new":
			_cancel_delete()
			visible = false
			new_requested.emit()
		"back":
			_cancel_delete()
			visible = false
			closed.emit()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed \
			and (event as InputEventMouseButton).button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
		_scroll = maxi(0, _scroll + (-1 if (event as InputEventMouseButton).button_index == MOUSE_BUTTON_WHEEL_UP else 1))
		queue_redraw()
		accept_event()
		return
	if event is InputEventKey and event.pressed and (event as InputEventKey).physical_keycode == KEY_ESCAPE:
		_cancel_delete()
		visible = false
		closed.emit()
		accept_event()
		return
	super._gui_input(event)
