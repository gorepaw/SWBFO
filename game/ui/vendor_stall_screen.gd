# A player's vendor placed in a structure (docs/HOUSING.md, Part 7, H9), in
# Battlefront II's frame. Left: what it sells, at its owner's prices (the
# city's sales tax on top); anyone buys with a click. Right, for its owner:
# what they carry to stock at a price, what's taken back, its maintenance
# pool paid into, and its name. A city quartermaster (H12: a vendor its
# city's mayor owns) sells some pieces only to those whose standing with the
# city meets the tier its owner sets on each. The server keeps it (SwbfoClient.
# vendor_request): it asks again every 2 s while open, and closes if you
# walk off.
#
#   screen.open_vendor(client, structure, piece, name)
#   screen.step(client, delta)   # each frame while open
#   screen.catalog = [...]  # item defs, for names
extends "res://ui/bf2_screen.gd"

signal closed

const ItemTooltip = preload("res://ui/item_tooltip.gd")

const OPEN := 0
const STOCK := 1
const UNSTOCK := 2
const BUY := 3
const PAY := 4
const RENAME := 5
const LOOK := 6  # (after H9: another vendor item's look, `text` its id)
const STOCK_FACTORY := 7  # (after H9: what the owner's factories made, each at `amount`)
const SET_TIER := 8  # (H12: a quartermaster's stocked `item` for those at `tier` or better)
# H12: the standings a quartermaster's piece may ask, in turn (RepTier values;
# 0 anyone), and every standing's name.
const TIERS := [0, 3, 4, 5, 6]
const STANDING_NAMES := ["Hated", "Unfriendly", "Neutral", "Friendly", "Honored", "Revered", "Exalted"]
const ROWS := 9
const CARRIED_ROWS := 5
const ASK_EVERY := 2.0
const WALK_OFF := 6.0  # meters from where it was opened

var title := "Vendor"
var catalog: Array = []
var inventory: Array = []
var credits := 0
var vendor := {}       # take_vendor_sync()'s last good answer
var feedback := ""
var structure := 0
var piece := 0

var _client: Object = null
var _opened_at := Vector3.ZERO
var _ask_cd := 0.0
var _scroll := 0
var _scroll_carried := 0
var _selected := -1
var _defs := {}
var _price: LineEdit
var _pay: LineEdit
var _rename: LineEdit


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	_price = LineEdit.new()
	_price.placeholder_text = "Price (credits)"
	add_child(_price)
	_pay = LineEdit.new()
	_pay.placeholder_text = "Credits"
	add_child(_pay)
	_rename = LineEdit.new()
	_rename.placeholder_text = "Its name"
	_rename.max_length = 40
	add_child(_rename)


func open_vendor(client: Object, structure_id: int, piece_id: int, name: String) -> void:
	_client = client
	structure = structure_id
	piece = piece_id
	title = name
	vendor = {}
	feedback = "Opening..."
	_scroll = 0
	_scroll_carried = 0
	_selected = -1
	_price.text = ""
	_pay.text = ""
	_rename.text = ""
	_opened_at = client.get_presented()["position"] if client.is_spawned() else Vector3.ZERO
	_ask_cd = ASK_EVERY
	client.vendor_request(structure, piece, OPEN, 0, 0, "")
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
	var sync: Dictionary = _client.take_vendor_sync()
	if not sync.is_empty() and int(sync.get("piece", 0)) == piece:
		if bool(sync.get("ok", false)) or str(sync.get("name", "")) != "":
			vendor = sync
			title = str(sync.get("name", title))
		feedback = str(sync.get("message", ""))
		queue_redraw()
	inventory = _client.get_inventory()
	credits = int(_client.get_player_status().get("credits", credits))
	_ask_cd -= delta
	if _ask_cd <= 0.0:
		_ask_cd = ASK_EVERY
		_client.vendor_request(structure, piece, OPEN, 0, 0, "")
	if _client.is_spawned():
		var own: Vector3 = _client.get_presented()["position"]
		if own.distance_to(_opened_at) > WALK_OFF:
			closed.emit()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed \
			and (event as InputEventMouseButton).button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
		var step := -1 if (event as InputEventMouseButton).button_index == MOUSE_BUTTON_WHEEL_UP else 1
		if (event as InputEventMouseButton).position.x < size.x * 0.5:
			_scroll = maxi(0, _scroll + step)
		else:
			_scroll_carried = maxi(0, _scroll_carried + step)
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


# What its owner carries that may be stocked: not a quest item or the rescue beacon.
func _carried() -> Array:
	var out: Array = []
	for item: Dictionary in inventory:
		var def: Dictionary = _defs.get(str(item.get("def_id", "")), {})
		if str(def.get("kind", "")) == "quest" or bool(def.get("no_trade", false)) \
				or str(item.get("def_id", "")) == "rescue_beacon":
			continue
		out.append(item)
	return out


# Typed in Battlefront's own font, as the bazaar's fields are.
func _game_font(edit: LineEdit) -> void:
	var font: Font = art.godot_font("gamefont_small") if art != null else null
	if font != null:
		if not edit.has_theme_font_override("font"):
			edit.add_theme_font_override("font", font)
		edit.add_theme_font_size_override("font_size", roundi(art.line_height("gamefont_small", u)))
	else:
		edit.add_theme_font_size_override("font_size", roundi(13 * u))


func _paint() -> void:
	_name_of({})  # (builds the lookup)
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := centered(860, 500, Vector2(0, 10))
	text("gamefont_large", title, Vector2(size.x * 0.5, box.position.y - 42 * u), "Center", ACCENT)
	draw_rect(box, ui(Color(0.04, 0.05, 0.07, 0.92)))
	frame(box)
	button(Rect2(box.end.x - 104 * u, box.position.y + 10 * u, 88 * u, 26 * u), "Close", "close", false, true)
	var mine := bool(vendor.get("mine", false))
	var selling := bool(vendor.get("selling", false))
	var tax := int(vendor.get("sales_tax", 0))
	var stock: Array = vendor.get("stock", [])
	var half := (box.size.x - 54 * u) * 0.5
	var lx := box.position.x + 18 * u
	var rx := lx + half + 18 * u
	var y := box.position.y + 14 * u
	# Who sells, and whether it does.
	var owner := str(vendor.get("owner", ""))
	var quartermaster := bool(vendor.get("quartermaster", false))
	var standing := clampi(int(vendor.get("my_standing", 2)), 0, STANDING_NAMES.size() - 1)
	var seller := "Sold by %s" % owner if owner != "" else "For sale"
	if quartermaster:
		seller += ", %s's quartermaster" % str(vendor.get("city", ""))
	text("gamefont_medium", fit_text("gamefont_medium", seller, box.size.x - 260 * u), Vector2(lx, y), "Left", TEXT)
	text("gamefont_small", "%d Cr" % credits, Vector2(box.end.x - 116 * u, y + 3 * u), "Right", TEXT)
	y += 26 * u
	var status := "Open" if selling else "Closed: its maintenance has run out"
	if tax > 0:
		status += "   ·   the city's %d%% sales tax on top" % tax
	if quartermaster and not mine:
		status += "   ·   you're %s" % STANDING_NAMES[standing]
	text("gamefont_tiny", fit_text("gamefont_tiny", status, half - 60 * u), Vector2(lx, y), "Left",
			ACCENT if selling else Color(1.0, 0.55, 0.45), 0.9)
	text("gamefont_tiny", "%d / %d" % [stock.size(), int(vendor.get("capacity", 0))], Vector2(lx + half, y), "Right", DIM, 0.9)
	y += 24 * u
	# Its stock.
	var row_h := 34.0 * u
	_scroll = clampi(_scroll, 0, maxi(0, stock.size() - ROWS))
	if stock.is_empty() and not vendor.is_empty():
		text("gamefont_small", "Nothing for sale.", Vector2(lx + half * 0.5, y + 40 * u), "Center", DIM)
	for i in mini(ROWS, stock.size() - _scroll):
		var s: Dictionary = stock[_scroll + i]
		var sid := int(s["id"])
		var rect := Rect2(lx, y + i * (row_h + 2 * u), half, row_h)
		draw_rect(rect, ui(Color(0.18, 0.22, 0.3, 0.5) if _hover.ends_with(":%d" % sid) else Color(0.1, 0.13, 0.18, 0.4)))
		var tier := int(s.get("tier", 0)) if quartermaster else 0
		var name_y := rect.position.y + (3 if tier > 0 else 10) * u
		text("gamefont_tiny", _name_of(s), Vector2(rect.position.x + 8 * u, name_y), "Left",
				ItemTooltip.name_color(_defs.get(str(s.get("def_id", "")), {}), s))
		var allowed := tier == 0 or mine or standing >= tier
		if tier > 0:
			text("gamefont_tiny", "%s or better" % STANDING_NAMES[clampi(tier, 0, 6)],
					Vector2(rect.position.x + 8 * u, rect.position.y + 18 * u), "Left", ACCENT if allowed else DIM, 0.85)
		var price := int(s.get("price", 0))
		var cost := price + (ceili(price * tax / 100.0) if tax > 0 else 0)
		if mine:
			var price_x := rect.end.x - (112 + (84 if quartermaster else 0)) * u
			text("gamefont_tiny", "%d Cr" % price, Vector2(price_x, rect.position.y + 10 * u), "Right", TEXT)
			if quartermaster:
				button(Rect2(rect.end.x - 188 * u, rect.position.y + 4 * u, 80 * u, 26 * u),
						"Anyone" if tier == 0 else STANDING_NAMES[clampi(tier, 0, 6)], "tier:%d" % sid)
			button(Rect2(rect.end.x - 104 * u, rect.position.y + 4 * u, 98 * u, 26 * u), "Take back", "unstock:%d" % sid)
		else:
			button(Rect2(rect.end.x - 124 * u, rect.position.y + 4 * u, 118 * u, 26 * u), "%d Cr" % cost,
					"buy:%d" % sid, false, false, selling and credits >= cost and allowed)
	scrollbar(Rect2(lx + half + 5 * u, y, 8 * u, ROWS * (row_h + 2 * u) - 2 * u), "_scroll", ROWS, stock.size())
	# Its owner's side.
	for edit: LineEdit in [_price, _pay, _rename]:
		edit.visible = mine
		_game_font(edit)
	var ry := box.position.y + 64 * u
	if not mine:
		text("gamefont_small", "Bought here: the bazaar's search finds", Vector2(rx, ry), "Left", DIM)
		text("gamefont_small", "what vendors sell, and where.", Vector2(rx, ry + 22 * u), "Left", DIM)
	else:
		text("gamefont_small", "Stock it", Vector2(rx, ry), "Left", TEXT)
		ry += 24 * u
		var carried := _carried()
		_scroll_carried = clampi(_scroll_carried, 0, maxi(0, carried.size() - CARRIED_ROWS))
		if carried.is_empty():
			text("gamefont_tiny", "You carry nothing to sell.", Vector2(rx + 8 * u, ry + 6 * u), "Left", DIM)
		for i in mini(CARRIED_ROWS, carried.size() - _scroll_carried):
			var item: Dictionary = carried[_scroll_carried + i]
			var iid := int(item["id"])
			var rect := Rect2(rx, ry + i * 28 * u, half, 26 * u)
			draw_rect(rect, ui(Color(0.2, 0.25, 0.35, 0.6) if iid == _selected or _hover == "pick:%d" % iid else Color(0.1, 0.13, 0.18, 0.4)))
			text("gamefont_tiny", _name_of(item), Vector2(rect.position.x + 8 * u, rect.position.y + 6 * u), "Left",
					ACCENT if iid == _selected else TEXT)
			region(rect, "pick:%d" % iid)
		scrollbar(Rect2(rx + half + 5 * u, ry, 8 * u, CARRIED_ROWS * 28 * u - 2 * u), "_scroll_carried", CARRIED_ROWS, carried.size())
		ry += CARRIED_ROWS * 28 * u + 6 * u
		_price.position = Vector2(rx, ry)
		_price.size = Vector2(half - 252 * u, 26 * u)
		button(Rect2(rx + half - 246 * u, ry, 120 * u, 26 * u), "Stock it", "stock", false, false, _selected >= 0)
		button(Rect2(rx + half - 120 * u, ry, 120 * u, 26 * u), "Factories'", "stock_factory")
		ry += 44 * u
		var pool := int(vendor.get("pool", 0))
		var upkeep := maxf(0.01, float(vendor.get("upkeep", 1.0)))
		text("gamefont_small", "Maintenance", Vector2(rx, ry), "Left", TEXT)
		text("gamefont_tiny", "%d Cr in its pool: about %d hours at %d Cr an hour" % [pool, floori(pool / upkeep), roundi(upkeep)],
				Vector2(rx + half, ry + 3 * u), "Right", DIM, 0.9)
		ry += 24 * u
		_pay.position = Vector2(rx, ry)
		_pay.size = Vector2(half - 126 * u, 26 * u)
		button(Rect2(rx + half - 120 * u, ry, 120 * u, 26 * u), "Pay in", "pay")
		ry += 44 * u
		text("gamefont_small", "Its name", Vector2(rx, ry), "Left", TEXT)
		ry += 24 * u
		_rename.position = Vector2(rx, ry)
		_rename.size = Vector2(half - 126 * u, 26 * u)
		button(Rect2(rx + half - 120 * u, ry, 120 * u, 26 * u), "Name it", "rename")
		# Its look: Galaxies' vendor terminals, in turn.
		ry += 38 * u
		var look := str(vendor.get("look", ""))
		var look_name := str(_defs.get(look, {}).get("name", look))
		text("gamefont_small", "Its look", Vector2(rx, ry + 4 * u), "Left", TEXT)
		text("gamefont_tiny", look_name, Vector2(rx + 90 * u, ry + 7 * u), "Left", DIM, 0.9)
		button(Rect2(rx + half - 120 * u, ry, 120 * u, 26 * u), "Change", "look", false, false, looks().size() > 1)
	if feedback != "":
		feedback_text("gamefont_small", feedback, Vector2(box.get_center().x, box.end.y - 26 * u), "Center", ACCENT, box.size.x - 24 * u)


# The vendor items' ids (their catalog's Terminal = vendor), its looks.
func looks() -> Array:
	var out: Array = []
	for d: Dictionary in catalog:
		if str(d.get("terminal", "")) == "vendor":
			out.append(str(d["id"]))
	return out


func _on_click(id: String, _at: Vector2) -> void:
	if _client == null:
		return
	if id == "close":
		closed.emit()
		return
	feedback = ""
	if id.begins_with("buy:"):
		_client.vendor_request(structure, piece, BUY, int(id.substr(4)), 0, "")
	elif id.begins_with("unstock:"):
		_client.vendor_request(structure, piece, UNSTOCK, int(id.substr(8)), 0, "")
	elif id.begins_with("tier:"):
		# The next standing for it, in turn.
		var sid := int(id.substr(5))
		for s: Dictionary in vendor.get("stock", []):
			if int(s["id"]) == sid:
				var next: int = TIERS[(TIERS.find(int(s.get("tier", 0))) + 1) % TIERS.size()]
				_client.vendor_request(structure, piece, SET_TIER, sid, 0, "", next)
	elif id.begins_with("pick:"):
		_selected = int(id.substr(5))
	elif id == "stock":
		var price := int(_price.text.strip_edges())
		if price <= 0:
			feedback = "Set a price first"
		else:
			_client.vendor_request(structure, piece, STOCK, _selected, price, "")
			_selected = -1
	elif id == "stock_factory":
		var each := int(_price.text.strip_edges())
		if each <= 0:
			feedback = "Set a price first"
		else:
			_client.vendor_request(structure, piece, STOCK_FACTORY, 0, each, "")
	elif id == "pay":
		var amount := int(_pay.text.strip_edges())
		if amount <= 0:
			feedback = "How many credits?"
		else:
			_client.vendor_request(structure, piece, PAY, 0, amount, "")
			_pay.text = ""
	elif id == "rename":
		_client.vendor_request(structure, piece, RENAME, 0, 0, _rename.text.strip_edges())
	elif id == "look":
		var all := looks()
		if all.size() > 1:
			var next: String = all[(all.find(str(vendor.get("look", ""))) + 1) % all.size()]
			_client.vendor_request(structure, piece, LOOK, 0, 0, next)
	_ask_cd = ASK_EVERY
	queue_redraw()
