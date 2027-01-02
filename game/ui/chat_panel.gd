# The server's chat (core ChatChannel: one channel for every planet and
# battle): its latest lines at the bottom right, in Battlefront's frame and
# fonts, each fading a while after it's said; the system's (who came online
# or went offline, a command's answer) in the accent color. Lines said near
# (/say, /yell), emotes, whispers and the group's (/g) each in their own color. Enter opens it
# to type (the line under them, labeled with where it goes: everyone, near,
# a whisper...), Enter sends, Escape puts it away. The game feeds it lines
# (add) and time (tick), and sends what's typed (said; the server reads the
# commands: core parse_chat_command).
extends "res://ui/bf2_screen.gd"

signal said(text: String)
signal closed

const SHOWN := 6            # lines shown while not typing
const SHOWN_OPEN := 10      # and while typing
const KEEP := 60            # lines kept
const LINGER := 12.0        # s a line shows once said (not typing), then fades
const FADE := 2.0
const WIDTH := CHAT_MOST    # units across
const NAME_COLOR := Color(0.55, 0.85, 1.0)
const SAY_COLOR := Color(1.0, 1.0, 1.0)
const YELL_COLOR := Color(1.0, 0.66, 0.32)
const EMOTE_COLOR := Color(0.72, 0.9, 0.62)
const WHISPER_COLOR := Color(0.95, 0.62, 0.92)
const GROUP_COLOR := Color(0.55, 0.72, 1.0)

var _lines: Array = []  # {from, text, kind, age}
# Docked (beside a gambling table): the right side's whole height, every
# line that fits, none fading; `dock_width` units across.
var docked := false:
	set(value):
		if value != docked:
			docked = value
			queue_redraw()
var dock_width := WIDTH
var _edit: LineEdit
var _open := false
var _caret := 0.0
# The box as last drawn (pixels); empty when nothing was: the resource
# scanner's panels keep clear of it (bug report 149, drawn_rect()).
var _drawn := Rect2()


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	focus_mode = Control.FOCUS_NONE
	# What's typed: a LineEdit for the keys (and the clipboard), unseen; the
	# line is drawn in Battlefront's font below.
	_edit = LineEdit.new()
	_edit.max_length = 248  # a line and room for a command and a name ("/whisper Name ")
	_edit.visible = false
	_edit.modulate = Color(1, 1, 1, 0)
	_edit.size = Vector2(4, 4)
	_edit.context_menu_enabled = false
	_edit.text_submitted.connect(_submit)
	_edit.gui_input.connect(_edit_input)
	_edit.text_changed.connect(func(_t: String) -> void: queue_redraw())
	add_child(_edit)


func is_open() -> bool:
	return _open


# Where the box is on screen while it shows (not docked beside a gambling
# table, which fills the right side); empty: not shown.
func drawn_rect() -> Rect2:
	if docked or not is_visible_in_tree():
		return Rect2()
	return _drawn


func open() -> void:
	_open = true
	_edit.text = ""
	_edit.visible = true
	_edit.grab_focus()
	queue_redraw()


func close() -> void:
	if not _open:
		return
	_open = false
	_edit.release_focus()
	_edit.visible = false
	for line: Dictionary in _lines:
		line["age"] = minf(float(line["age"]), LINGER * 0.5)  # read just now: a moment longer
	queue_redraw()
	closed.emit()


# Lines from the client (SwbfoClient.take_chat: {id, from, text, kind, entity}).
func add(lines: Array) -> void:
	for line: Dictionary in lines:
		_lines.append({"from": str(line.get("from", "")), "text": str(line.get("text", "")),
				"kind": str(line.get("kind", "global")), "age": 0.0})
	while _lines.size() > KEEP:
		_lines.pop_front()
	if not lines.is_empty():
		queue_redraw()


# Who lately spoke (said aloud, yelled, emoted, whispered to us, in the group,
# or to everyone), newest first, each once, at most `most`: not `except` (us),
# not the system's lines. For the pause menu's Report Player.
func recent_speakers(except: String, most := 6) -> Array:
	var out: Array = []
	for i in range(_lines.size() - 1, -1, -1):
		var line: Dictionary = _lines[i]
		var from := str(line["from"])
		if from == "" or from == except or out.has(from) or str(line["kind"]) in ["whisper_out", "notice"]:
			continue
		out.append(from)
		if out.size() >= most:
			break
	return out


func tick(delta: float) -> void:
	var showing := _open
	for line: Dictionary in _lines:
		var was := float(line["age"])
		line["age"] = was + delta
		showing = showing or was < LINGER + FADE
	_caret += delta
	if showing:
		queue_redraw()


func _submit(value: String) -> void:
	var line := value.strip_edges()
	if line != "":
		said.emit(line)
	close()


func _edit_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and (event as InputEventKey).physical_keycode == KEY_ESCAPE:
		_edit.accept_event()
		close()


func _alpha(line: Dictionary) -> float:
	if _open or docked:
		return 1.0
	return 1.0 - clampf((float(line["age"]) - LINGER) / FADE, 0.0, 1.0)


func _paint() -> void:
	_drawn = Rect2()
	var shown: Array = []
	var most := KEEP if docked else (SHOWN_OPEN if _open else SHOWN)
	for i in range(_lines.size() - 1, -1, -1):
		var line: Dictionary = _lines[i]
		if shown.size() >= most or _alpha(line) <= 0.0:
			break
		shown.push_front(line)
	if shown.is_empty() and not _open and not docked:
		return
	var width := (dock_width if docked else WIDTH) * u
	var inner := width - 24 * u
	var lh: float = art.line_height("gamefont_tiny", u) + 3 * u
	# Each line wrapped, its speaker's name first.
	var rows: Array = []  # [{text, color, name (the first row's speaker, colored), alpha}]
	var box_alpha := 1.0 if _open else 0.0
	for line: Dictionary in shown:
		var alpha := _alpha(line)
		box_alpha = maxf(box_alpha, alpha)
		var styled := line_style(line)
		var prefix := str(styled[0])
		var full := (prefix + " " if prefix != "" else "") + str(line["text"])
		var wrapped := _wrap(full, inner)
		for k in wrapped.size():
			rows.append({"text": wrapped[k], "name": prefix if k == 0 else "",
					"color": styled[1], "alpha": alpha})
	var input_h := (lh + 10 * u) if _open else 0.0
	if docked:
		box_alpha = 1.0
		# The newest rows that fit the full height (the oldest scrolled off).
		var fit := maxi(1, int((size.y - 28 * u - 16 * u - (lh + 10 * u)) / lh))
		rows = rows.slice(maxi(0, rows.size() - fit))
		if not _open:
			rows.append({"text": "Enter: talk", "name": "", "color": DIM, "alpha": 1.0})
	var height := 16 * u + rows.size() * lh + input_h
	if docked:
		height = size.y - 28 * u
	var box := Rect2(Vector2(size.x - width - CHAT_MARGIN * u, size.y - height - 14 * u), Vector2(width, height))
	_drawn = box
	draw_rect(box.grow(-2 * u), ui(Color(0.02, 0.03, 0.05, 0.55 * box_alpha)))
	frame(box, "border_3_pieces", Color(1, 1, 1, box_alpha))
	var x := box.position.x + 12 * u
	var y := box.position.y + 8 * u
	for row: Dictionary in rows:
		var alpha := float(row["alpha"])
		var name := str(row["name"])
		if name != "":
			text("gamefont_tiny", name, Vector2(x, y), "Left", Color(NAME_COLOR, alpha))
			var rest := str(row["text"]).substr(name.length())
			text("gamefont_tiny", rest, Vector2(x + art.text_width("gamefont_tiny", name, u), y), "Left",
					Color(row["color"], alpha))
		else:
			text("gamefont_tiny", str(row["text"]), Vector2(x, y), "Left", Color(row["color"], alpha))
		y += lh
	if _open:
		var sep := box.end.y - input_h - 2 * u
		draw_line(Vector2(box.position.x + 8 * u, sep), Vector2(box.end.x - 8 * u, sep), ui(Color(DIM, 0.6)), maxf(1.0, u))
		var typed := input_shown(_edit.text)
		var label := input_label(_edit.text) + " "
		var room: float = inner - art.text_width("gamefont_tiny", label + "_", u)
		while typed != "" and art.text_width("gamefont_tiny", typed, u) > room:
			typed = typed.substr(1)  # the end of a long line, where the caret is
		var caret := "_" if fmod(_caret, 1.0) < 0.6 else ""
		text("gamefont_tiny", label, Vector2(x, sep + 6 * u), "Left", ACCENT)
		text("gamefont_tiny", typed + caret, Vector2(x + art.text_width("gamefont_tiny", label, u), sep + 6 * u),
				"Left", TEXT)


# A line's speaker as shown before it ("" none: the system's, an emote's
# whole line), and its text's color: [prefix, color].
static func line_style(line: Dictionary) -> Array:
	var from := str(line.get("from", ""))
	match str(line.get("kind", "global")):
		"say":
			return [from + " says:", SAY_COLOR]
		"yell":
			return [from + " yells:", YELL_COLOR]
		"emote":
			return ["", EMOTE_COLOR]
		"whisper_in":
			return [from + " whispers:", WHISPER_COLOR]
		"whisper_out":
			return ["To " + from + ":", WHISPER_COLOR]
		"notice":
			return ["", ACCENT]
		"group":
			return ["[Group] " + from + ":", GROUP_COLOR]
	return [from + ":", TEXT] if from != "" else ["", ACCENT]


# Where what's typed goes, by its command (core parse_chat_command's).
static func input_label(typed: String) -> String:
	var t := typed.strip_edges(true, false)
	if not t.begins_with("/"):
		return "All:"
	var words := t.substr(1).split(" ", false)
	var command := words[0].to_lower() if words.size() > 0 else ""
	match command:
		"say", "s":
			return "Say:"
		"yell", "y", "shout":
			return "Yell:"
		"reply", "r":
			return "Reply:"
		"me", "em", "emote":
			return "Emote:"
		"g", "group", "p", "party":
			return "Group:"
		"whisper", "w", "tell", "t":
			return "To %s:" % words[1] if words.size() > 1 else "Whisper:"
	return "Command:"


# What's typed as shown after its label: the line, the command (and a
# whisper's name) the label already says left out.
static func input_shown(typed: String) -> String:
	var label := input_label(typed)
	if label == "All:" or label == "Command:":
		return typed
	var t := typed.strip_edges(true, false)
	var skip := 2 if label.begins_with("To ") else 1  # (the command, and the name)
	for i in skip:
		var space := t.find(" ")
		if space < 0:
			return ""
		t = t.substr(space + 1).strip_edges(true, false)
	return t


func _wrap(value: String, width: float) -> PackedStringArray:
	var lines := PackedStringArray()
	var line := ""
	for word in value.split(" ", false):
		var candidate := word if line == "" else line + " " + word
		if line != "" and art.text_width("gamefont_tiny", candidate, u) > width:
			lines.append(line)
			line = word
		else:
			line = candidate
	lines.append(line)
	return lines
