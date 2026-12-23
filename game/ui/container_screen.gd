# A storage container placed in a structure (docs/HOUSING.md, Part 2), in
# Battlefront II's frame: what you carry on the left, what it holds on the
# right; an item moves with a click. Its owner's and admins' to use. The
# server keeps what's in it (SwbfoClient.container_request): it asks again
# every 2 s while open, and closes if you walk off.
#
#   screen.open_container(client, structure, piece, name)
#   screen.step(client, delta)   # each frame while open
#   screen.catalog = [...]  # item defs, for names
extends "res://ui/bf2_screen.gd"

signal closed

const ItemTooltip = preload("res://ui/item_tooltip.gd")

const OPEN := 0
const PUT := 1
const TAKE := 2
const ROWS := 9
const ASK_EVERY := 2.0
const WALK_OFF := 6.0  # meters from where it was opened

var title := "Storage"
var catalog: Array = []
var inventory: Array = []
var items: Array = []
var capacity := 0
var feedback := ""
var structure := 0
var piece := 0

var _client: Object = null
var _opened_at := Vector3.ZERO
var _ask_cd := 0.0
var _scroll_left := 0
var _scroll_right := 0
var _defs := {}


func open_container(client: Object, structure_id: int, piece_id: int, name: String) -> void:
	_client = client
	structure = structure_id
	piece = piece_id
	title = name
	items = []
	capacity = 0
	feedback = "Opening..."
	_scroll_left = 0
	_scroll_right = 0
	_opened_at = client.get_presented()["position"] if client.is_spawned() else Vector3.ZERO
	_ask_cd = ASK_EVERY
	client.container_request(structure, piece, OPEN, 0)
	visible = true
	queue_redraw()


func close_screen() -> void:
	visible = false
	_client = null


# Each frame while open (hub_ui): its answers, a fresh look every 2 s.
func step(client: Object, delta: float) -> void:
	if not visible or client == null:
		return
	_client = client
	var sync: Dictionary = _client.take_container_sync()
	if not sync.is_empty() and int(sync.get("piece", 0)) == piece:
		if bool(sync.get("ok", false)) or not (sync.get("items", []) as Array).is_empty():
			items = sync.get("items", [])
			capacity = int(sync.get("capacity", capacity))
		feedback = str(sync.get("message", ""))
		if not bool(sync.get("ok", false)) and items.is_empty() and capacity == 0:
			feedback = str(sync.get("message", "It won't open."))
		queue_redraw()
	inventory = _client.get_inventory()
	_ask_cd -= delta
	if _ask_cd <= 0.0:
		_ask_cd = ASK_EVERY
		_client.container_request(structure, piece, OPEN, 0)
	if _client.is_spawned():
		var own: Vector3 = _client.get_presented()["position"]
		if own.distance_to(_opened_at) > WALK_OFF:
			closed.emit()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed \
			and (event as InputEventMouseButton).button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
		var step := -1 if (event as InputEventMouseButton).button_index == MOUSE_BUTTON_WHEEL_UP else 1
		if (event as InputEventMouseButton).position.x < size.x * 0.5:
			_scroll_left = clampi(_scroll_left + step, 0, maxi(0, _carried().size() - ROWS))
		else:
			_scroll_right = clampi(_scroll_right + step, 0, maxi(0, items.size() - ROWS))
		queue_redraw()
		accept_event()
		return
	super._gui_input(event)


func _name_of(item: Dictionary) -> String:
	if _defs.size() != catalog.size():
		_defs.clear()
		for d: Dictionary in catalog:
			_defs[str(d.get("id", ""))] = d
	var custom := str(item.get("custom_name", ""))
	if custom != "":
		return custom
	var name := ItemTooltip.item_name(_defs.get(str(item.get("def_id", "")), {}), item)
	var quantity := int(item.get("quantity", 1))
	return name if quantity <= 1 else "%s x%d" % [name, quantity]


# What you carry that may go in: not a quest item, the rescue beacon or
# another container.
func _carried() -> Array:
	var out: Array = []
	for item: Dictionary in inventory:
		var def: Dictionary = _defs.get(str(item.get("def_id", "")), {})
		if str(def.get("kind", "")) == "quest" or bool(def.get("no_trade", false)) \
				or str(item.get("def_id", "")) == "rescue_beacon":
			continue
		if str(def.get("kind", "")) == "decor" and int(def.get("container", 0)) > 0:
			continue
		out.append(item)
	return out


func _paint() -> void:
	_name_of({})  # (builds the lookup)
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := centered(780, 470, Vector2(0, 10))
	text("gamefont_large", title, Vector2(size.x * 0.5, box.position.y - 42 * u), "Center", ACCENT)
	draw_rect(box, ui(Color(0.04, 0.05, 0.07, 0.9)))
	frame(box)
	button(Rect2(box.end.x - 110 * u, box.position.y + 10 * u, 92 * u, 28 * u), "Close", "close", false, true)
	var half := (box.size.x - 54 * u) * 0.5
	var left_x := box.position.x + 18 * u
	var right_x := left_x + half + 18 * u
	var y := box.position.y + 14 * u
	text("gamefont_medium", "You carry", Vector2(left_x, y), "Left", TEXT)
	text("gamefont_medium", "Holds   %d / %d" % [items.size(), capacity], Vector2(right_x, y), "Left", ACCENT)
	y += 40 * u
	var row_h := 28.0 * u
	var carried := _carried()
	_scroll_left = clampi(_scroll_left, 0, maxi(0, carried.size() - ROWS))
	_scroll_right = clampi(_scroll_right, 0, maxi(0, items.size() - ROWS))
	if carried.is_empty():
		text("gamefont_small", "Nothing to put away.", Vector2(left_x + half * 0.5, y + 40 * u), "Center", DIM)
	if items.is_empty():
		text("gamefont_small", "It's empty.", Vector2(right_x + half * 0.5, y + 40 * u), "Center", DIM)
	for i in ROWS:
		var ry := y + i * (row_h + 2 * u)
		if _scroll_left + i < carried.size():
			var item: Dictionary = carried[_scroll_left + i]
			var rect := Rect2(left_x, ry, half, row_h)
			draw_rect(rect, ui(Color(0.18, 0.22, 0.3, 0.5) if _hover == "in:%d" % int(item["id"]) else Color(0.1, 0.13, 0.18, 0.4)))
			text("gamefont_tiny", _name_of(item), Vector2(rect.position.x + 8 * u, ry + 7 * u), "Left",
					ItemTooltip.name_color(_defs.get(str(item.get("def_id", "")), {}), item))
			text("gamefont_tiny", "put in >>", Vector2(rect.end.x - 8 * u, ry + 7 * u), "Right", DIM)
			region(rect, "in:%d" % int(item["id"]))
		if _scroll_right + i < items.size():
			var item: Dictionary = items[_scroll_right + i]
			var rect := Rect2(right_x, ry, half, row_h)
			draw_rect(rect, ui(Color(0.18, 0.22, 0.3, 0.5) if _hover == "out:%d" % int(item["id"]) else Color(0.1, 0.13, 0.18, 0.4)))
			text("gamefont_tiny", _name_of(item), Vector2(rect.position.x + 8 * u, ry + 7 * u), "Left",
					ItemTooltip.name_color(_defs.get(str(item.get("def_id", "")), {}), item))
			text("gamefont_tiny", "<< take", Vector2(rect.end.x - 8 * u, ry + 7 * u), "Right", DIM)
			region(rect, "out:%d" % int(item["id"]))
	var list_h := ROWS * (row_h + 2 * u) - 2 * u
	scrollbar(Rect2(left_x + half + 5 * u, y, 8 * u, list_h), "_scroll_left", ROWS, carried.size())
	scrollbar(Rect2(right_x + half + 5 * u, y, 8 * u, list_h), "_scroll_right", ROWS, items.size())
	if feedback != "":
		feedback_text("gamefont_small", feedback, Vector2(box.get_center().x, box.end.y - 30 * u), "Center", ACCENT, box.size.x - 24 * u)


func _on_click(id: String, _at: Vector2) -> void:
	if _client == null:
		return
	if id == "close":
		closed.emit()
	elif id.begins_with("in:"):
		_client.container_request(structure, piece, PUT, int(id.substr(3)))
		_ask_cd = ASK_EVERY
	elif id.begins_with("out:"):
		_client.container_request(structure, piece, TAKE, int(id.substr(4)))
		_ask_cd = ASK_EVERY
