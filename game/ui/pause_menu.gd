# The pause menu (Esc) and its options, in Battlefront II's style: resume,
# options (OptionsView's pages: settings, keybinds), report a bug, leave, exit
# to desktop. Settings apply as they change and are saved on leaving the options.
extends "res://ui/bf2_screen.gd"

signal resumed
signal leave_requested
signal return_requested  # Leave Match: back to the world, at the terminal
signal quit_requested    # Exit to Desktop
# Report Bug's Send: the session sends it (bug_report_sent) or saves it
# (bug_report_done).
signal bug_report_requested(text: String)

const BUG_MAX_CHARS := 1500
const BUG_WAIT := 6.0  # seconds to wait for the server's answer

const Settings = preload("res://ui/settings.gd")
const OptionsView = preload("res://ui/options_view.gd")

var settings: Settings
var in_match := false        # "Leave Battle" rather than "Quit"
var can_return := false      # a match a hub sent us to: "Leave Match" goes back there
var _page := "main"         # "main", "settings" or "keybinds"
var _rebinding := ""         # action waiting for a key
var _scroll := 0             # the keybinds' first row shown
var _bug_edit: TextEdit      # Report Bug's text
var _bug_feedback := ""
var _bug_client: Object      # waiting for its server's answer (a notice), else null
var _bug_notice := 0         # the notice id when sent: a newer one is the answer
var _bug_wait := 0.0
var bug_shot := PackedByteArray()  # a screenshot to send with the report (its key's: bug report 40)


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	_bug_edit = TextEdit.new()
	_bug_edit.visible = false
	_bug_edit.wrap_mode = TextEdit.LINE_WRAPPING_BOUNDARY
	_bug_edit.placeholder_text = "What went wrong, and what were you doing when it happened?"
	_bug_edit.context_menu_enabled = false
	var box := StyleBoxFlat.new()
	box.bg_color = Color(0.03, 0.04, 0.06, 0.95)
	box.border_color = Color(0.6, 0.66, 0.78, 0.6)
	box.set_border_width_all(1)
	box.set_content_margin_all(8)
	_bug_edit.add_theme_stylebox_override("normal", box)
	_bug_edit.add_theme_stylebox_override("focus", box)
	_bug_edit.add_theme_color_override("font_color", TEXT)
	_bug_edit.text_changed.connect(func() -> void:
		if _bug_edit.text.length() > BUG_MAX_CHARS:
			_bug_edit.text = _bug_edit.text.left(BUG_MAX_CHARS)
			var last := _bug_edit.get_line_count() - 1
			_bug_edit.set_caret_line(last)
			_bug_edit.set_caret_column(_bug_edit.get_line(last).length())
		queue_redraw())
	_bug_edit.gui_input.connect(func(event: InputEvent) -> void:
		# Esc in the text: back to the menu (the session leaves typed keys alone).
		if event is InputEventKey and event.pressed and not event.echo \
				and (event as InputEventKey).physical_keycode == KEY_ESCAPE:
			_bug_edit.accept_event()
			_show_page("main"))
	add_child(_bug_edit)


func is_rebinding() -> bool:
	return _rebinding != ""


func open() -> void:
	_rebinding = ""
	visible = true
	bug_shot = PackedByteArray()
	_show_page("main")


# Report Bug straight away, with a screenshot just taken (its key).
func open_bug_report(shot: PackedByteArray) -> void:
	_rebinding = ""
	visible = true
	bug_shot = shot
	if _bug_client == null:
		_bug_feedback = ""
	_show_page("bug")


func _show_page(page: String) -> void:
	_page = page
	_rebinding = ""
	_bug_edit.visible = page == "bug"
	if page == "bug":
		_bug_edit.grab_focus()
	else:
		grab_focus()
	queue_redraw()


# The session sent the report to its server: wait for the server's notice.
func bug_report_sent(client: Object) -> void:
	_bug_client = client
	_bug_notice = int(client.get_player_status().get("notice_id", 0))
	_bug_wait = BUG_WAIT
	_bug_feedback = "Sending..."
	queue_redraw()


# The session finished with the report itself (saved it, or couldn't send it).
func bug_report_done(message: String, sent := true) -> void:
	_bug_client = null
	_bug_feedback = message
	if sent:
		_bug_edit.text = ""
		bug_shot = PackedByteArray()
	queue_redraw()


func _process(delta: float) -> void:
	if _bug_client == null:
		return
	var status: Dictionary = _bug_client.get_player_status()
	var notice := str(status.get("notice", ""))
	if int(status.get("notice_id", 0)) != _bug_notice and notice.begins_with("Bug report"):
		bug_report_done(notice, notice.begins_with("Bug report sent"))
		return
	_bug_wait -= delta
	if _bug_wait <= 0.0:
		bug_report_done("No answer from the server. Your text is still here: try again in a moment.", false)


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color(0, 0, 0, 0.45))
	if _page == "main":
		_paint_main()
	elif _page == "bug":
		_paint_bug()
	else:
		_paint_options()


func _paint_main() -> void:
	var box := centered(300, 400 if can_return else 350)
	frame(box)
	text("gamefont_large", "Paused", Vector2(box.get_center().x, box.position.y + 18 * u), "Center", ACCENT)
	var row := Rect2(box.position + Vector2(40, 70) * u, Vector2(220, 36) * u)
	button(row, art.localize("common.resume"), "resume")
	button(Rect2(row.position + Vector2(0, 50) * u, row.size), "Options", "options")
	button(Rect2(row.position + Vector2(0, 100) * u, row.size), "Report Bug", "bug")
	var next_y := 150.0
	if can_return:
		button(Rect2(row.position + Vector2(0, next_y) * u, row.size), "Leave Match", "return")
		next_y += 50.0
	button(Rect2(row.position + Vector2(0, next_y) * u, row.size),
			("Quit to Main Menu" if can_return else "Leave Battle") if in_match else art.localize("common.quit"),
			"leave", false, true)
	button(Rect2(row.position + Vector2(0, next_y + 50) * u, row.size), "Exit to Desktop", "desktop", false, true)


func _paint_bug() -> void:
	# Everything stacked from the top at its own height (the note and the
	# server's answer wrap to the box's width, so a long one pushes the rest
	# down and the box grows with it; it was fixed at 420 and the note ran
	# off both its sides, bug report 45).
	var box_width := minf(560.0 * u, size.x - 24.0 * u)
	var inner := box_width - 48.0 * u
	var note := "Your build, map, position and graphics card are added for you%s." % (
			", and the screenshot just taken" if not bug_shot.is_empty() else "")
	var note_lines := wrap_lines("gamefont_small", note, inner)
	var feedback_lines := wrap_lines("gamefont_small", _bug_feedback, inner)
	var small_h: float = art.line_height("gamefont_small", u) + 2.0 * u
	var tiny_h: float = art.line_height("gamefont_tiny", u) + 2.0 * u
	var note_y := 58.0 * u
	var edit_y := note_y + note_lines.size() * small_h + 10.0 * u
	var edit_h := 200.0 * u
	var count_y := edit_y + edit_h + 6.0 * u
	var feedback_y := count_y + tiny_h + 8.0 * u
	var buttons_y := feedback_y + maxi(feedback_lines.size(), 2) * small_h + 8.0 * u  # (room for two lines kept, so it doesn't jump)
	var box_height := buttons_y + 34.0 * u + 16.0 * u
	var box := Rect2((size - Vector2(box_width, box_height)) * 0.5, Vector2(box_width, box_height))
	frame(box)
	text("gamefont_large", "Report Bug", Vector2(box.get_center().x, box.position.y + 14 * u), "Center", ACCENT)
	var line_y := box.position.y + note_y
	for l in note_lines:
		text("gamefont_small", l, Vector2(box.get_center().x, line_y), "Center", DIM)
		line_y += small_h
	_bug_edit.position = box.position + Vector2(24.0 * u, edit_y)
	_bug_edit.size = Vector2(inner, edit_h)
	# Typed (and its placeholder) in Battlefront's own font, like the rest of the page.
	var bug_font: Font = art.godot_font("gamefont_small") if art != null else null
	if bug_font != null:
		if not _bug_edit.has_theme_font_override("font"):
			_bug_edit.add_theme_font_override("font", bug_font)
		_bug_edit.add_theme_font_size_override("font_size", roundi(art.line_height("gamefont_small", u)))
	else:
		_bug_edit.add_theme_font_size_override("font_size", roundi(14 * u))
	text("gamefont_tiny", "%d / %d" % [_bug_edit.text.length(), BUG_MAX_CHARS],
			Vector2(box.end.x - 24 * u, box.position.y + count_y), "Right", DIM)
	line_y = box.position.y + feedback_y
	for l in feedback_lines:
		text("gamefont_small", l, Vector2(box.get_center().x, line_y), "Center", ACCENT)
		line_y += small_h
	var waiting := _bug_client != null
	button(Rect2(Vector2(box.get_center().x - 170 * u, box.position.y + buttons_y), Vector2(160, 34) * u), "Send",
			"bug_send", false, false, not waiting and _bug_edit.text.strip_edges() != "")
	button(Rect2(Vector2(box.get_center().x + 10 * u, box.position.y + buttons_y), Vector2(160, 34) * u),
			art.localize("common.back"), "back")


func _paint_options() -> void:
	var box := centered(780, 580)
	frame(box)
	text("gamefont_large", "Options", Vector2(box.get_center().x, box.position.y + 14 * u), "Center", ACCENT)
	OptionsView.paint_tabs(self, box, _page)
	if _page == "keybinds":
		_scroll = OptionsView.paint_keybinds(self, box, settings, _rebinding, _scroll)
	else:
		OptionsView.paint_settings(self, box, settings)
	button(Rect2(Vector2(box.get_center().x - 80 * u, box.end.y - 50 * u), Vector2(160, 34) * u), art.localize("common.back"),
			"back")


func _on_click(id: String, at: Vector2) -> void:
	match id:
		"resume":
			visible = false
			resumed.emit()
		"options":
			_show_page("settings")
			_scroll = 0
		"bug":
			if _bug_client == null:
				_bug_feedback = ""
			_show_page("bug")
		"bug_send":
			var report := _bug_edit.text.strip_edges()
			if report != "" and _bug_client == null:
				bug_report_requested.emit(report)
		"leave":
			leave_requested.emit()
		"return":
			return_requested.emit()
		"desktop":
			quit_requested.emit()
		"back":
			if _page != "bug":
				settings.save_file()
			_show_page("main")
		_:
			if id.begins_with("page:"):
				_page = id.substr(5)
				_rebinding = ""
			elif OptionsView.click(self, id, at, settings):
				pass
			elif id.begins_with("bind:"):
				_rebinding = id.substr(5)
				grab_focus()


func _on_drag(id: String, at: Vector2) -> void:
	OptionsView.drag(self, id, at, settings)


func _gui_input(event: InputEvent) -> void:
	if _rebinding != "":
		var binding: Variant = Settings.binding_from(event)
		if binding != null:
			if not (event is InputEventKey and (event as InputEventKey).physical_keycode == KEY_ESCAPE):
				settings.bindings[_rebinding] = binding
				settings.apply()
			_rebinding = ""
			accept_event()
			queue_redraw()
			return
	if _page == "keybinds" and event is InputEventMouseButton and event.pressed:
		var wheel := (event as InputEventMouseButton).button_index
		if wheel == MOUSE_BUTTON_WHEEL_UP or wheel == MOUSE_BUTTON_WHEEL_DOWN:
			_scroll += -1 if wheel == MOUSE_BUTTON_WHEEL_UP else 1
			queue_redraw()
			accept_event()
			return
	super._gui_input(event)


func _unhandled_key_input(event: InputEvent) -> void:
	if visible and _rebinding != "":
		_gui_input(event)
