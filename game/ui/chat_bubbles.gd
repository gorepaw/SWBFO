# What players say aloud (/say, /yell: the chat's lines that name who said
# them, core ChatKind) shown over their heads a while, in Battlefront's frame
# and font: a box with a tail down to the speaker, a yell's in the accent's
# orange. A speaker's newest line replaces their last. The game feeds it the
# lines (add) and, each frame, where heads are and the camera (tick); the
# chat window still has every line.
extends "res://ui/bf2_screen.gd"

const WIDTH := 150.0         # units: the widest a bubble's text runs
const MAX_ROWS := 4          # rows shown (a longer line's end cut, "...")
const LINGER := 4.0          # s a bubble shows, at least...
const PER_CHAR := 0.07       # ...and this much more per character (to read it)
const MOST := 12.0           # s at most
const FADE := 0.6            # s it fades out over
const REACH := 100.0         # m: farther, not drawn (a yell's reach)
const SAY_COLOR := Color(1.0, 1.0, 1.0)
const YELL_COLOR := Color(1.0, 0.66, 0.32)

var _bubbles := {}  # entity -> {"text", "yell", "age", "life"}
var _anchors := {}  # entity -> Vector3: over its head (this frame's)
var _camera: Camera3D


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	focus_mode = Control.FOCUS_NONE


# Lines from the client (SwbfoClient.take_chat): those said aloud become
# bubbles over who said them.
func add(lines: Array) -> void:
	for line: Dictionary in lines:
		var kind := str(line.get("kind", ""))
		var entity := int(line.get("entity", 0))
		if entity == 0 or not (kind == "say" or kind == "yell"):
			continue
		var text := str(line.get("text", ""))
		_bubbles[entity] = {"text": text, "yell": kind == "yell", "age": 0.0,
				"life": minf(MOST, LINGER + PER_CHAR * text.length())}


# The entities with a bubble up (whose heads tick wants).
func speakers() -> Array:
	return _bubbles.keys()


func has_bubble(entity: int) -> bool:
	return _bubbles.has(entity)


# `anchors`: entity -> where over its head its bubble points (those not in
# it, out of sight, aren't drawn).
func tick(delta: float, camera: Camera3D, anchors: Dictionary) -> void:
	_camera = camera
	_anchors = anchors
	for entity: int in _bubbles.keys():
		var b: Dictionary = _bubbles[entity]
		b["age"] = float(b["age"]) + delta
		if float(b["age"]) >= float(b["life"]) + FADE:
			_bubbles.erase(entity)
	queue_redraw()


func _paint() -> void:
	if _camera == null or _bubbles.is_empty():
		return
	var from := _camera.global_position
	# The farthest first: nearer bubbles over them.
	var shown: Array = []
	for entity: int in _bubbles:
		if not _anchors.has(entity):
			continue
		var at: Vector3 = _anchors[entity]
		var distance := from.distance_to(at)
		if distance > REACH or distance < 1.5 or _camera.is_position_behind(at):
			continue  # (too far, or your own seen from inside your head)
		shown.append([distance, entity, at])
	shown.sort_custom(func(a: Array, b: Array) -> bool: return float(a[0]) > float(b[0]))
	var lh: float = art.line_height("gamefont_tiny", u) + 2 * u
	var skin: Variant = art.skin()  # the Galaxies skin's bubbles, if it's on
	for item: Array in shown:
		var b: Dictionary = _bubbles[int(item[1])]
		var yell := bool(b["yell"])
		var alpha := 1.0 - clampf((float(b["age"]) - float(b["life"])) / FADE, 0.0, 1.0)
		alpha *= 1.0 - clampf((float(item[0]) - REACH * 0.7) / (REACH * 0.3), 0.0, 0.6)
		var rows := _wrap(str(b["text"]), WIDTH * u)
		if rows.size() > MAX_ROWS:
			rows = rows.slice(0, MAX_ROWS)
			rows[MAX_ROWS - 1] = fit_text("gamefont_tiny", rows[MAX_ROWS - 1] + " ...", WIDTH * u)
		var widest := 0.0
		for row: String in rows:
			widest = maxf(widest, art.text_width("gamefont_tiny", row, u))
		# Room round the text: [left, top, right, bottom].
		var room: Array = skin.bubble_margins(self, yell) if skin != null else [13 * u, 6 * u, 13 * u, 6 * u]
		var size_box := Vector2(widest + room[0] + room[2], rows.size() * lh + room[1] + room[3])
		var tip := _camera.unproject_position(item[2])
		var tail: float = skin.bubble_tail(self, yell) if skin != null else 9 * u
		var box := Rect2(Vector2(tip.x - size_box.x * 0.5, tip.y - tail - size_box.y), size_box)
		# Kept on the screen (its tail still points at the head).
		box.position.x = clampf(box.position.x, 4 * u, maxf(4 * u, size.x - size_box.x - 4 * u))
		box.position.y = clampf(box.position.y, 4 * u, maxf(4 * u, size.y - size_box.y - tail - 4 * u))
		var base_x := clampf(tip.x, box.position.x + 12 * u, box.end.x - 12 * u)
		var color: Color = YELL_COLOR if yell else SAY_COLOR
		if skin != null:
			skin.draw_chat_bubble(self, box, base_x, yell, alpha)
			color = skin.bubble_text_color(yell)
		else:
			var fill := Color(0.02, 0.03, 0.05, 0.72 * alpha)
			draw_rect(box.grow(-2 * u), fill)
			frame(box, "border_3_pieces", Color(1, 1, 1, alpha))
			# Its tail, down from the frame to the head.
			var tail_points := PackedVector2Array([Vector2(base_x - 6 * u, box.end.y - 1 * u),
					Vector2(base_x + 6 * u, box.end.y - 1 * u), Vector2(base_x, box.end.y + tail)])
			draw_colored_polygon(tail_points, ui(Color(0.02, 0.03, 0.05, 0.85 * alpha)))
			tail_points.append(tail_points[0])
			draw_polyline(tail_points.slice(1), ui(Color(DIM, 0.9 * alpha)), maxf(1.0, u))
		var y: float = box.position.y + room[1]
		for row: String in rows:
			text("gamefont_tiny", row, Vector2(box.get_center().x, y), "Center", Color(color, alpha))
			y += lh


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
