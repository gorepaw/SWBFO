# Load Character screen (Character Select): Battlefront II's shell title
# bar over two panels, the saved characters (SwbfoCharacterStore: name,
# species, gender, location) at the left, and at the right the one selected,
# standing in 3D on a lit plinth before the shell's blueprint backdrop
# (character_preview.gd: its body, height, colours and hair as the game
# makes them, in what it last wore: character_looks.gd), turning slowly or
# dragged round. Enter the world (a double click or Enter too), delete a
# character (its name typed out to confirm), or go to New Character.
extends "res://ui/bf2_screen.gd"

signal character_selected(record: Dictionary)
signal new_requested
signal closed

const CharacterPreview = preload("res://ui/character_preview.gd")
const CharacterLooks = preload("res://ui/character_looks.gd")
const ShellArt = preload("res://ui/shell_art.gd")

# The server the character will join ("" playing here): which server's
# remembered looks the preview shows first (main_menu sets it).
var server_key := ""
var _store: Object
var _characters: Array = []
var _selected := 0
var _confirm_delete := false
var _scroll := 0
var _rows := 7               # rows the list shows (as painted)
var _delete_name: LineEdit   # the selected character's name, typed to delete it
var _caret := 0.0
var _preview: CharacterPreview
var _preview_rect := Rect2()  # where the 3D preview was drawn (drags there turn it)
var _dragging := false
var _look_source := ""       # where the shown look came from (CharacterLooks.look_for)

# Layout, in units (Bf2Screen): 768 across fits a 4:3 window's 800.
const MIN_WIDTH := 768.0
const MARGIN := 24.0
const TITLE_Y := 14.0
const TITLE_H := 32.0
const PANEL_Y := 60.0
const PANEL_BOTTOM := 512.0
const BAR_Y := 526.0
const BAR_H := 36.0
const LIST_W := 320.0
const GAP := 14.0
const ROW_H := 50.0
const PLATE_H := 64.0        # the name plate under the preview
const CONFIRM_H := 64.0      # the delete prompt and its field, at the list's foot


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
	_preview = CharacterPreview.new()
	add_child(_preview)
	visibility_changed.connect(_activate_preview)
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
	_show_selected()
	queue_redraw()


func _has_selection() -> bool:
	return _selected >= 0 and _selected < _characters.size()


# The preview shows the selected character (nothing with none).
func _show_selected() -> void:
	if _preview == null:
		return
	if not _has_selection():
		_look_source = ""
		_preview.show_character({}, {})
	else:
		var rec: Dictionary = _characters[_selected]
		var look := CharacterLooks.look_for(_store, rec, server_key)
		_look_source = str(look.get("source", ""))
		_preview.show_character(rec, look)
	_activate_preview()


func _activate_preview() -> void:
	if _preview != null:
		_preview.set_active(is_visible_in_tree() and _has_selection())


func _select(index: int) -> void:
	if index == _selected or index < 0 or index >= _characters.size():
		return
	_selected = index
	_cancel_delete()
	# Kept in view.
	_scroll = clampi(_scroll, maxi(0, _selected - _rows + 1), _selected)
	_show_selected()
	queue_redraw()


func _paint() -> void:
	fit_width(MIN_WIDTH)
	fit_height(BAR_Y + BAR_H + FIT_MARGIN, false)  # (from the top: the bottom bar and a margin under it)
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0.02, 0.03, 0.06, 0.55)))
	ShellArt.draw_titlebar(self, Rect2((size.x - 380 * u) * 0.5, TITLE_Y * u, 380 * u, TITLE_H * u), "Character Select")
	_paint_list(Rect2(MARGIN * u, PANEL_Y * u, LIST_W * u, (PANEL_BOTTOM - PANEL_Y) * u))
	var px := (MARGIN + LIST_W + GAP) * u
	_paint_preview(Rect2(px, PANEL_Y * u, size.x - MARGIN * u - px, (PANEL_BOTTOM - PANEL_Y) * u))
	_paint_bar()


func _paint_list(list: Rect2) -> void:
	frame(list)
	text("gamefont_small", "Your Characters", list.position + Vector2(18, 16) * u, "Left", ACCENT)
	if not _characters.is_empty():
		text("gamefont_small", str(_characters.size()), Vector2(list.end.x - 18 * u, list.position.y + 16 * u), "Right", DIM)
	var top := list.position.y + 44 * u
	var bottom := list.end.y - 14 * u - (CONFIRM_H * u if _confirm_delete and _has_selection() else 0.0)
	var row_h := ROW_H * u
	_rows = maxi(1, int((bottom - top) / row_h))
	if _characters.is_empty():
		text("gamefont_small", "No saved characters yet.", Vector2(list.get_center().x, top + 20 * u), "Center", DIM)
	else:
		_scroll = clampi(_scroll, 0, maxi(0, _characters.size() - _rows))
		var overflow := _characters.size() > _rows
		scrollbar(Rect2(list.end.x - 12 * u, top, 8 * u, _rows * row_h - 6 * u), "_scroll", _rows, _characters.size())
		for i in range(_scroll, mini(_characters.size(), _scroll + _rows)):
			var rec: Dictionary = _characters[i]
			var row := Rect2(list.position.x + 12 * u, top + (i - _scroll) * row_h,
					list.size.x - (40.0 if overflow else 24.0) * u, row_h - 6 * u)
			var sel := i == _selected
			if sel or _hover == "char:%d" % i:
				draw_rect(row, ui(Color(0.2, 0.45, 0.85, 0.42 if sel else 0.2)))
			region(row, "char:%d" % i)
			var gm := bool(rec.get("gm", false))
			var name_room := row.size.x - (58.0 if gm else 24.0) * u
			text("gamefont_medium", fit_text("gamefont_medium", str(rec["name"]), name_room), row.position + Vector2(12, 5) * u,
					"Left", ACCENT if sel else TEXT)
			if gm:
				text("gamefont_small", "GM", Vector2(row.end.x - 12 * u, row.position.y + 8 * u), "Right", ACCENT)  # (docs/GM.md)
			text("gamefont_tiny", fit_text("gamefont_tiny", _describe(rec), row.size.x - 24 * u),
					row.position + Vector2(12, 27) * u, "Left", DIM)
	if _confirm_delete and _has_selection():
		_paint_confirm(Rect2(list.position.x + 18 * u, list.end.y - 14 * u - CONFIRM_H * u + 6 * u, list.size.x - 36 * u,
				CONFIRM_H * u - 6 * u))
	else:
		_delete_name.visible = false
		set_process(false)


# "Human Male  -  Mos Eisley".
func _describe(rec: Dictionary) -> String:
	return "%s %s  -  %s" % [str(rec.get("species", "")).capitalize(), str(rec.get("gender", "")).capitalize(),
			str(rec.get("location", ""))]


# Deleting can't be undone: the name, typed out, unlocks it.
func _paint_confirm(area: Rect2) -> void:
	var matches := _typed_matches()
	var bare := art.text_width("gamefont_small", "Type \"\" to delete it for good:", u) as float
	var doomed := fit_text("gamefont_small", str(_characters[_selected]["name"]), area.size.x - bare)
	var prompt := "Type \"%s\" to delete it for good:" % doomed
	text("gamefont_small", prompt, area.position, "Left", Color(1.0, 0.55, 0.4))
	var field := Rect2(area.position.x, area.position.y + 24 * u, area.size.x, 26 * u)
	var lh := art.line_height("gamefont_small", u) as float
	var text_y := field.position.y + (field.size.y - lh) * 0.5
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
		text("gamefont_small", typed + caret, Vector2(field.position.x + 8 * u, text_y), "Left", ACCENT if matches else TEXT)
	_delete_name.visible = true
	_delete_name.position = field.position
	_delete_name.size = field.size
	set_process(true)


# A soft round glow, made once (centred, unlike the HUD's lightglow).
static var _pool_texture: GradientTexture2D
static func _pool() -> Texture2D:
	if _pool_texture == null:
		var g := Gradient.new()
		g.set_color(0, Color(1, 1, 1, 1))
		g.set_color(1, Color(1, 1, 1, 0))
		_pool_texture = GradientTexture2D.new()
		_pool_texture.gradient = g
		_pool_texture.fill = GradientTexture2D.FILL_RADIAL
		_pool_texture.fill_from = Vector2(0.5, 0.5)
		_pool_texture.fill_to = Vector2(0.5, 0.0)
		_pool_texture.width = 128
		_pool_texture.height = 128
	return _pool_texture


func _paint_preview(panel: Rect2) -> void:
	frame(panel)
	var inner := panel.grow(-12 * u)
	draw_rect(inner, ui(Color(0.02, 0.04, 0.08, 0.92)))
	ShellArt.draw_blueprint(self, inner, ui(Color(0.5, 0.68, 1.0, 0.3)))
	var view := Rect2(inner.position, Vector2(inner.size.x, inner.size.y - PLATE_H * u))
	# A pool of light behind the plinth.
	var d := minf(view.size.x, view.size.y) * 1.2
	draw_texture_rect(_pool(), Rect2(Vector2(view.get_center().x - d * 0.5, view.end.y - d * 0.75), Vector2(d, d)), false,
			ui(Color(0.4, 0.62, 1.0, 0.3)))
	_preview_rect = view
	if not _has_selection():
		text("gamefont_medium", "No character selected", view.get_center() - Vector2(0, 16 * u), "Center", DIM)
		text("gamefont_small", "Make one with New Character.", view.get_center() + Vector2(0, 10 * u), "Center", DIM)
	elif _preview != null:
		var wanted := Vector2i(maxi(16, int(view.size.x)), maxi(16, int(view.size.y)))
		if _preview.size != wanted:
			_preview.set_deferred("size", wanted)
		draw_texture_rect(_preview.texture(), view, false)
		text("gamefont_tiny", "Drag to turn", Vector2(view.end.x - 10 * u, view.position.y + 8 * u), "Right", DIM)
		if _look_source == "starter":
			text("gamefont_tiny", fit_text("gamefont_tiny", "In starting clothes until it's next played",
					view.size.x - 110 * u), view.position + Vector2(10, 8) * u, "Left", DIM)
	# The name plate.
	var plate := Rect2(inner.position.x, view.end.y, inner.size.x, PLATE_H * u)
	draw_rect(plate, ui(Color(0.0, 0.02, 0.06, 0.72)))
	draw_line(plate.position, Vector2(plate.end.x, plate.position.y), ui(Color(0.35, 0.6, 1.0, 0.8)), maxf(1.0, u))
	if _has_selection():
		var rec: Dictionary = _characters[_selected]
		text("gamefont_large", fit_text("gamefont_large", str(rec["name"]), plate.size.x - 24 * u),
				Vector2(plate.get_center().x, plate.position.y + 7 * u), "Center", ACCENT)
		var info := _describe(rec)
		if bool(rec.get("gm", false)):
			info = "Game Master  -  " + info
		text("gamefont_small", fit_text("gamefont_small", info, plate.size.x - 24 * u),
				Vector2(plate.get_center().x, plate.position.y + 39 * u), "Center", DIM)


func _paint_bar() -> void:
	var by := BAR_Y * u
	var h := BAR_H * u
	var left := MARGIN * u
	var has_sel := _has_selection()
	button(Rect2(left, by, 180 * u, h), "Enter World", "enter", has_sel, false, has_sel)
	var delete_label := "Delete"
	if _confirm_delete and has_sel:
		delete_label = "Delete Forever" if _typed_matches() else "Cancel Delete"
	button(Rect2(left + 192 * u, by, 130 * u, h), delete_label, "delete", _confirm_delete and _typed_matches(), true, has_sel)
	button(Rect2(left + 334 * u, by, 170 * u, h), "New Character", "new")
	button(Rect2(size.x - left - 130 * u, by, 130 * u, h), art.localize("common.back"), "back")


# The name in the box is the selected character's (case and spaces at the ends aside).
func _typed_matches() -> bool:
	if not _has_selection() or _delete_name == null:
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


func _enter() -> void:
	if _has_selection():
		_cancel_delete()
		visible = false
		character_selected.emit(_characters[_selected])


func _on_click(id: String, _at: Vector2) -> void:
	if id.begins_with("char:"):
		_select(int(id.substr(5)))
		return
	match id:
		"enter":
			_enter()
		"delete":
			if _has_selection():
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
						CharacterLooks.forget(str(rec["name"]))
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
	if event is InputEventMouseButton:
		var mb := event as InputEventMouseButton
		if mb.pressed and mb.button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
			_scroll = maxi(0, _scroll + (-1 if mb.button_index == MOUSE_BUTTON_WHEEL_UP else 1))
			queue_redraw()
			accept_event()
			return
		if mb.button_index == MOUSE_BUTTON_LEFT:
			var on := _region_at(mb.position)
			if mb.pressed and mb.double_click and on.begins_with("char:"):
				_select(int(on.substr(5)))
				_enter()
				accept_event()
				return
			# A drag on the preview turns the character.
			if mb.pressed and on == "" and _preview_rect.has_point(mb.position) and _has_selection():
				_dragging = true
				accept_event()
				return
			if not mb.pressed and _dragging:
				_dragging = false
				accept_event()
				return
	elif event is InputEventMouseMotion and _dragging:
		if _preview != null:
			_preview.rotate_by((event as InputEventMouseMotion).relative.x * 0.012)
		accept_event()
		return
	elif event is InputEventKey and event.pressed:
		match (event as InputEventKey).physical_keycode:
			KEY_ESCAPE:
				_cancel_delete()
				visible = false
				closed.emit()
				accept_event()
				return
			KEY_UP, KEY_DOWN:
				if not _characters.is_empty():
					var step := -1 if (event as InputEventKey).physical_keycode == KEY_UP else 1
					_select(clampi(_selected + step, 0, _characters.size() - 1))
				accept_event()
				return
			KEY_ENTER, KEY_KP_ENTER:
				_enter()
				accept_event()
				return
	super._gui_input(event)
