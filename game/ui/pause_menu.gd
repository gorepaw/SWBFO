# The pause menu (Esc) and its options, in Battlefront II's style: resume,
# options (OptionsView's pages: settings, keybinds), the jukebox
# (JukeboxView), report a bug or a player, leave a match, exit to the title
# screen, exit to desktop. Settings apply as they change and are saved on
# leaving the options.
extends "res://ui/bf2_screen.gd"

signal resumed
signal leave_requested   # Exit to Title Screen
signal return_requested  # Leave Match: back to the world, at the terminal
signal quit_requested    # Exit to Desktop
# Report Bug's Send: the session sends it (bug_report_sent) or saves it
# (bug_report_done).
signal bug_report_requested(text: String)
# Report Player's Send: the session sends it (player_report_sent) or can't
# (player_report_done). `reason` is the index into REPORT_REASONS.
signal player_report_requested(target: String, reason: int, text: String)

const BUG_MAX_CHARS := 1500
const BUG_WAIT := 6.0  # seconds to wait for the server's answer
const REPORT_MAX_CHARS := 1000  # (core net::max_report_chars)
const REPORT_NAME_CHARS := 32
const REPORT_PICKS := 6  # names offered to pick
# In the order of core net::ReportReason: the number sent is the index.
const REPORT_REASONS: PackedStringArray = ["Harassment or hate speech", "Offensive name", "Cheating or exploits",
		"Bots or multiboxing", "Scamming", "Other"]

const Settings = preload("res://ui/settings.gd")
const OptionsView = preload("res://ui/options_view.gd")
const JukeboxView = preload("res://ui/jukebox_view.gd")

var settings: Settings
var music: Node              # the music player (audio/music_player.gd): the jukebox's; null, no jukebox
var in_match := false        # in a match
var can_return := false      # a match a hub sent us to: "Leave Match" goes back there
var _page := "main"         # "main", "settings", "graphics", "keybinds", "jukebox", "bug" or "report"
var _rebinding := ""         # action waiting for a key
var _scroll := 0             # the keybinds' first row shown
var _bug_edit: TextEdit      # Report Bug's text
var _bug_feedback := ""
var _bug_client: Object      # waiting for its server's answer (a notice), else null
var _bug_notice := 0         # the notice id when sent: a newer one is the answer
var _bug_wait := 0.0
var bug_shot := PackedByteArray()  # a screenshot to send with the report (its key's: bug report 40)
var _rep_name: LineEdit      # Report Player's character name
var _rep_text: TextEdit      # and its details
var _rep_reason := -1        # the reason chosen (an index into REPORT_REASONS), -1 none
var _rep_picks: Array = []   # names to pick from: whom the reticle's on, those seen in chat, those near
var _rep_feedback := ""
var _rep_client: Object      # waiting for its server's answer (a notice), else null
var _rep_notice := 0
var _rep_wait := 0.0
# The jukebox's page (JukeboxView keeps its state here).
var _jb_selected := "auto"   # the playlist shown: "auto", "group:<group>", "own:<name>"
var _jb_tab := "list"        # one of your own's: its pieces ("list"), or Galaxies' or Battlefront's to add
var _jb_scroll := 0          # the pieces' first row shown
var _jb_lists_scroll := 0    # the playlists' first row shown
var _jb_name: LineEdit       # a new playlist's name
var _jb_feedback := ""
var _jb_redraw := 0.0        # (the time played, drawn again now and then)


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	_bug_edit = TextEdit.new()
	_bug_edit.visible = false
	_bug_edit.wrap_mode = TextEdit.LINE_WRAPPING_BOUNDARY
	_bug_edit.placeholder_text = "What went wrong, and what were you doing when it happened?"
	_bug_edit.context_menu_enabled = false
	var box := _edit_box()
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
			_show_page("main")
		elif event is InputEventKey and _bug_text_key(event as InputEventKey):
			_bug_edit.accept_event())
	add_child(_bug_edit)
	_init_report_edits()
	_jb_name = LineEdit.new()
	_jb_name.visible = false
	_jb_name.max_length = 32
	_jb_name.placeholder_text = "New playlist's name"
	_jb_name.context_menu_enabled = false
	_jb_name.add_theme_stylebox_override("normal", box)
	_jb_name.add_theme_stylebox_override("focus", box)
	_jb_name.add_theme_color_override("font_color", TEXT)
	_jb_name.text_changed.connect(func(_t: String) -> void: queue_redraw())
	_jb_name.text_submitted.connect(func(_t: String) -> void: JukeboxView.click(self, "jb_make"))
	_jb_name.gui_input.connect(func(event: InputEvent) -> void:
		# Esc in the box: back to the menu (the session leaves typed keys alone).
		if event is InputEventKey and event.pressed and not event.echo \
				and (event as InputEventKey).physical_keycode == KEY_ESCAPE:
			_jb_name.accept_event()
			_show_page("main"))
	add_child(_jb_name)


# The frame of a text box on these pages.
static func _edit_box() -> StyleBoxFlat:
	var box := StyleBoxFlat.new()
	box.bg_color = Color(0.03, 0.04, 0.06, 0.95)
	box.border_color = Color(0.6, 0.66, 0.78, 0.6)
	box.set_border_width_all(1)
	box.set_content_margin_all(8)
	return box


# Enter (or the keypad's) in Report Bug's text sends it and closes the menu,
# as Send would send it (nothing while there's no text, or while one is on
# its way); Shift+Enter is a new line (admin report 273). True if the key was
# Enter's: the box (and the game: no chat opening) doesn't get it.
func _bug_text_key(key: InputEventKey) -> bool:
	if not key.pressed or not (key.physical_keycode in [KEY_ENTER, KEY_KP_ENTER] \
			or key.keycode in [KEY_ENTER, KEY_KP_ENTER]):
		return false
	if key.shift_pressed:
		_bug_edit.insert_text_at_caret("\n")
	elif not key.echo and _send_bug():
		visible = false
		resumed.emit()
	return true


# Report Bug's Send: asks the session to send what's typed. False if there's
# nothing to send, or a report is still waiting for its answer.
func _send_bug() -> bool:
	var report := _bug_edit.text.strip_edges()
	if report == "" or _bug_client != null:
		return false
	bug_report_requested.emit(report)
	return true


# Report Player's two boxes: the name (a line) and the details (a few lines).
func _init_report_edits() -> void:
	var box := _edit_box()
	_rep_name = LineEdit.new()
	_rep_name.visible = false
	_rep_name.max_length = REPORT_NAME_CHARS
	_rep_name.placeholder_text = "Character name"
	_rep_name.context_menu_enabled = false
	_rep_text = TextEdit.new()
	_rep_text.visible = false
	_rep_text.wrap_mode = TextEdit.LINE_WRAPPING_BOUNDARY
	_rep_text.placeholder_text = "What happened? Say when and where, and what was said or done."
	_rep_text.context_menu_enabled = false
	for c: Control in [_rep_name, _rep_text]:
		c.add_theme_stylebox_override("normal", box)
		c.add_theme_stylebox_override("focus", box)
		c.add_theme_color_override("font_color", TEXT)
		c.gui_input.connect(func(event: InputEvent) -> void:
			# Esc in the text: back to the menu (the session leaves typed keys alone).
			if event is InputEventKey and event.pressed and not event.echo \
					and (event as InputEventKey).physical_keycode == KEY_ESCAPE:
				c.accept_event()
				_show_page("main"))
	_rep_name.text_changed.connect(func(_t: String) -> void: queue_redraw())
	_rep_text.text_changed.connect(func() -> void:
		if _rep_text.text.length() > REPORT_MAX_CHARS:
			_rep_text.text = _rep_text.text.left(REPORT_MAX_CHARS)
			var last := _rep_text.get_line_count() - 1
			_rep_text.set_caret_line(last)
			_rep_text.set_caret_column(_rep_text.get_line(last).length())
		queue_redraw())
	add_child(_rep_name)
	add_child(_rep_text)


func is_rebinding() -> bool:
	return _rebinding != ""


# Closed from an options page (Escape resumes from any page): what was
# changed there is kept, as Back keeps it.
func _notification(what: int) -> void:
	if what == NOTIFICATION_VISIBILITY_CHANGED and not visible and settings != null \
			and _page in ["settings", "graphics", "keybinds"]:
		settings.save_file()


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
	if _bug_client == null and _bug_edit.text.strip_edges() == "":
		_bug_feedback = ""  # (a send that failed after Enter closed the menu: its answer stays, with its text)
	_show_page("bug")


func _show_page(page: String) -> void:
	_page = page
	_rebinding = ""
	_bug_edit.visible = page == "bug"
	_rep_name.visible = page == "report"
	_rep_text.visible = page == "report"
	_jb_name.visible = page == "jukebox"
	if page == "bug":
		_bug_edit.grab_focus()
	elif page == "report":
		(_rep_text if _rep_name.text.strip_edges() != "" else _rep_name).grab_focus()
	else:
		grab_focus()
	queue_redraw()


# Who Report Player offers, set by the session each time the menu opens: the
# name the reticle (or the locked target) is on ("" none; it fills the name
# box), the players near, and those lately seen in chat. At most
# REPORT_PICKS names, the aimed first, then those from chat, then the near.
func set_report_candidates(aimed: String, nearby: Array, recent: Array) -> void:
	_rep_picks = []
	var ordered: Array = [aimed] + recent.slice(0, 3) + nearby
	for n: Variant in ordered:
		var name_text := str(n).strip_edges()
		if name_text != "" and not _rep_picks.has(name_text) and _rep_picks.size() < REPORT_PICKS:
			_rep_picks.append(name_text)
	if aimed != "" and _rep_client == null:
		_rep_name.text = aimed.left(REPORT_NAME_CHARS)
	queue_redraw()


# The session sent the report to its server: wait for the server's notice.
func player_report_sent(client: Object) -> void:
	_rep_client = client
	_rep_notice = int(client.get_player_status().get("notice_id", 0))
	_rep_wait = BUG_WAIT
	_rep_feedback = "Sending..."
	queue_redraw()


# The session couldn't send it, or the server answered: `sent` clears the form.
func player_report_done(message: String, sent := true) -> void:
	_rep_client = null
	_rep_feedback = message
	if sent:
		_rep_text.text = ""
		_rep_name.text = ""
		_rep_reason = -1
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
	if visible and _page == "jukebox":
		_jb_redraw -= delta
		if _jb_redraw <= 0.0:
			_jb_redraw = 0.25
			queue_redraw()
	if _rep_client != null:
		var rep_status: Dictionary = _rep_client.get_player_status()
		var answer := str(rep_status.get("notice", ""))
		if int(rep_status.get("notice_id", 0)) != _rep_notice \
				and (answer.begins_with("Report sent") or answer.begins_with("Report not sent")):
			player_report_done(answer, answer.begins_with("Report sent"))
		else:
			_rep_wait -= delta
			if _rep_wait <= 0.0:
				player_report_done("No answer from the server. Your report is still here: try again in a moment.", false)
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
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.45)))
	if _page == "main":
		_paint_main()
	elif _page == "bug":
		_paint_bug()
	elif _page == "report":
		_paint_report()
	elif _page == "jukebox":
		_paint_jukebox()
	else:
		_paint_options()


func _paint_main() -> void:
	var box := centered(300, 500 if can_return else 450)
	frame(box)
	text("gamefont_large", "Paused", Vector2(box.get_center().x, box.position.y + 18 * u), "Center", ACCENT)
	var row := Rect2(box.position + Vector2(40, 70) * u, Vector2(220, 36) * u)
	button(row, art.localize("common.resume"), "resume")
	button(Rect2(row.position + Vector2(0, 50) * u, row.size), "Options", "options")
	button(Rect2(row.position + Vector2(0, 100) * u, row.size), "Jukebox", "jukebox", false, false, music != null)
	button(Rect2(row.position + Vector2(0, 150) * u, row.size), "Report Bug", "bug")
	button(Rect2(row.position + Vector2(0, 200) * u, row.size), "Report Player", "report")
	var next_y := 250.0
	if can_return:
		button(Rect2(row.position + Vector2(0, next_y) * u, row.size), "Leave Match", "return")
		next_y += 50.0
	# Back to the title screen (to pick another character); the next quits the game.
	button(Rect2(row.position + Vector2(0, next_y) * u, row.size), "Exit to Title Screen", "leave", false, true)
	button(Rect2(row.position + Vector2(0, next_y + 50) * u, row.size), "Exit to Desktop", "desktop", false, true)


func _paint_jukebox() -> void:
	# The name box in Battlefront's own font, like the rest of the page.
	var font: Font = art.godot_font("gamefont_small") if art != null else null
	if font != null and not _jb_name.has_theme_font_override("font"):
		_jb_name.add_theme_font_override("font", font)
	_jb_name.add_theme_font_size_override("font_size",
			roundi(art.line_height("gamefont_small", u)) if font != null else roundi(14 * u))
	JukeboxView.paint(self)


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


# Report Player: who, why (one of REPORT_REASONS), and what happened, stacked
# from the top like Report Bug's page.
func _paint_report() -> void:
	var box_width := minf(560.0 * u, size.x - 24.0 * u)
	var inner := box_width - 48.0 * u
	var gap := 8.0 * u
	var note := "The game's owner reads every report. Your name, where you are and what they lately said in chat are added for you."
	var note_lines := wrap_lines("gamefont_small", note, inner)
	var feedback_lines := wrap_lines("gamefont_small", _rep_feedback, inner)
	var small_h: float = art.line_height("gamefont_small", u) + 2.0 * u
	var tiny_h: float = art.line_height("gamefont_tiny", u) + 2.0 * u
	var name_h := 30.0 * u
	var pick_h := 26.0 * u
	var reason_h := 28.0 * u
	var note_y := 58.0 * u
	var name_y := note_y + note_lines.size() * small_h + 8.0 * u
	var picks_y := name_y + name_h + 6.0 * u
	var pick_rows := ceili(_rep_picks.size() / 3.0)
	var reasons_y := picks_y + (pick_rows * (pick_h + 4.0 * u) + 6.0 * u if pick_rows > 0 else 0.0)
	var edit_y := reasons_y + 3.0 * (reason_h + 4.0 * u) + 6.0 * u
	var edit_h := 110.0 * u
	var count_y := edit_y + edit_h + 4.0 * u
	var feedback_y := count_y + tiny_h + 6.0 * u
	var buttons_y := feedback_y + maxi(feedback_lines.size(), 2) * small_h + 8.0 * u
	var box_height := buttons_y + 34.0 * u + 16.0 * u
	var box := Rect2((size - Vector2(box_width, box_height)) * 0.5, Vector2(box_width, box_height))
	frame(box)
	text("gamefont_large", "Report Player", Vector2(box.get_center().x, box.position.y + 14 * u), "Center", ACCENT)
	var line_y := box.position.y + note_y
	for l in note_lines:
		text("gamefont_small", l, Vector2(box.get_center().x, line_y), "Center", DIM)
		line_y += small_h
	_rep_name.position = box.position + Vector2(24.0 * u, name_y)
	_rep_name.size = Vector2(inner, name_h)
	_rep_text.position = box.position + Vector2(24.0 * u, edit_y)
	_rep_text.size = Vector2(inner, edit_h)
	# Typed (and their placeholders) in Battlefront's own font, like the rest of the page.
	var rep_font: Font = art.godot_font("gamefont_small") if art != null else null
	for c: Control in [_rep_name, _rep_text]:
		if rep_font != null:
			if not c.has_theme_font_override("font"):
				c.add_theme_font_override("font", rep_font)
			c.add_theme_font_size_override("font_size", roundi(art.line_height("gamefont_small", u)))
		else:
			c.add_theme_font_size_override("font_size", roundi(14 * u))
	# Names to pick (3 across).
	var third := (inner - 2.0 * gap) / 3.0
	for i in _rep_picks.size():
		var at := Vector2(box.position.x + 24.0 * u + (i % 3) * (third + gap),
				box.position.y + picks_y + int(i / 3.0) * (pick_h + 4.0 * u))
		var picked := str(_rep_picks[i])
		button(Rect2(at, Vector2(third, pick_h)), fit_text("gamefont_small", picked, third - 24.0 * u),
				"rep_pick:%d" % i, _rep_name.text.strip_edges().to_lower() == picked.to_lower())
	# Why (2 across, three rows): the one chosen stays lit.
	var half := (inner - gap) / 2.0
	for i in REPORT_REASONS.size():
		var at := Vector2(box.position.x + 24.0 * u + (i % 2) * (half + gap),
				box.position.y + reasons_y + int(i / 2.0) * (reason_h + 4.0 * u))
		button(Rect2(at, Vector2(half, reason_h)), fit_text("gamefont_small", REPORT_REASONS[i], half - 24.0 * u),
				"rep_reason:%d" % i, _rep_reason == i)
	text("gamefont_tiny", "%d / %d" % [_rep_text.text.length(), REPORT_MAX_CHARS],
			Vector2(box.end.x - 24 * u, box.position.y + count_y), "Right", DIM)
	line_y = box.position.y + feedback_y
	for l in feedback_lines:
		text("gamefont_small", l, Vector2(box.get_center().x, line_y), "Center", ACCENT)
		line_y += small_h
	button(Rect2(Vector2(box.get_center().x - 170 * u, box.position.y + buttons_y), Vector2(160, 34) * u), "Send",
			"rep_send", false, false, _rep_client == null and report_ready())
	button(Rect2(Vector2(box.get_center().x + 10 * u, box.position.y + buttons_y), Vector2(160, 34) * u),
			art.localize("common.back"), "back")


# Whether Report Player has what it needs: a name and a reason.
func report_ready() -> bool:
	return _rep_name.text.strip_edges() != "" and _rep_reason >= 0 and _rep_reason < REPORT_REASONS.size()


func _paint_options() -> void:
	var box := centered(780, 580)
	frame(box)
	text("gamefont_large", "Options", Vector2(box.get_center().x, box.position.y + 14 * u), "Center", ACCENT)
	OptionsView.paint_tabs(self, box, _page)
	if _page == "keybinds":
		_scroll = OptionsView.paint_keybinds(self, box, settings, _rebinding, _scroll)
	elif _page == "graphics":
		OptionsView.paint_graphics(self, box, settings)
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
		"jukebox":
			if music != null:
				# Opened on what's playing.
				_jb_selected = music.playlist if music.playlist_playing() else "auto"
				_jb_tab = "list"
				_jb_scroll = 0
				_jb_feedback = ""
				_show_page("jukebox")
		"bug":
			if _bug_client == null and _bug_edit.text.strip_edges() == "":
				_bug_feedback = ""
			_show_page("bug")
		"bug_send":
			_send_bug()
		"report":
			if _rep_client == null:
				_rep_feedback = ""
			_show_page("report")
		"rep_send":
			if report_ready() and _rep_client == null:
				player_report_requested.emit(_rep_name.text.strip_edges(), _rep_reason, _rep_text.text.strip_edges())
		"leave":
			leave_requested.emit()
		"return":
			return_requested.emit()
		"desktop":
			quit_requested.emit()
		"back":
			if _page == "settings" or _page == "graphics" or _page == "keybinds":
				settings.save_file()
			_show_page("main")
		_:
			if id.begins_with("rep_pick:"):
				var picked := int(id.substr(9))
				if picked >= 0 and picked < _rep_picks.size() and _rep_client == null:
					_rep_name.text = str(_rep_picks[picked])
					queue_redraw()
			elif id.begins_with("rep_reason:"):
				var reason := int(id.substr(11))
				if reason >= 0 and reason < REPORT_REASONS.size():
					_rep_reason = reason
					queue_redraw()
			elif id.begins_with("page:"):
				_page = id.substr(5)
				_rebinding = ""
			elif JukeboxView.click(self, id):
				pass
			elif OptionsView.click(self, id, at, settings):
				pass
			elif id.begins_with("bind:"):
				_rebinding = id.substr(5)
				OptionsView.begin_rebind(settings)
				grab_focus()


func _on_drag(id: String, at: Vector2) -> void:
	OptionsView.drag(self, id, at, settings)


func _on_release(id: String, _at: Vector2) -> void:
	if settings != null:
		OptionsView.release(id, settings)
		queue_redraw()


func _gui_input(event: InputEvent) -> void:
	if _rebinding != "":
		var waiting: Variant = OptionsView.rebind(settings, _rebinding, event)
		if waiting != null:
			_rebinding = waiting
			accept_event()
			queue_redraw()
			return
	if (_page == "keybinds" or _page == "jukebox") and event is InputEventMouseButton and event.pressed:
		var wheel := (event as InputEventMouseButton).button_index
		if wheel == MOUSE_BUTTON_WHEEL_UP or wheel == MOUSE_BUTTON_WHEEL_DOWN:
			var step := -1 if wheel == MOUSE_BUTTON_WHEEL_UP else 1
			if _page == "keybinds":
				_scroll += step
			elif (event as InputEventMouseButton).position.x < JukeboxView.box(self).position.x + (24.0 + JukeboxView.LEFT) * u:
				_jb_lists_scroll += step * 3
			else:
				_jb_scroll += step * 3
			queue_redraw()
			accept_event()
			return
	super._gui_input(event)


func _unhandled_key_input(event: InputEvent) -> void:
	if visible and _rebinding != "":
		_gui_input(event)


# A controller's input while a binding waits, if it didn't reach the menu
# (bug report 201): not key input, so not in _unhandled_key_input.
func _unhandled_input(event: InputEvent) -> void:
	if visible and _rebinding != "" and (event is InputEventJoypadButton or event is InputEventJoypadMotion):
		_gui_input(event)
