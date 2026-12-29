# Stage 12: a bazaar terminal (shared_terminal_bazaar.iff), in Battlefront
# II's frame. Left: everyone's listings, searched, cheapest first, with price
# trends for a Merchant with Market Analytics. Right: your listings, and what
# you carry to list at a price (a Merchant's shop slots and fees apply).
# Players' vendors' stock (H9) shows among the listings with the vendor's
# place: it's bought at the vendor, so its button sets a waypoint there.
# An admin account's character (docs/GM.md) lists without a limit, and with
# "As Galactic Supply" on lists in the general store's name (paid to them)
# and buys with the server's credits; a Game Master takes the store's own
# stock for nothing.
extends "res://ui/bf2_screen.gd"

signal request(action: int, id: String, target: int, position: Vector3, amount: int, item_id: int, text: String)
signal waypoint(position: Vector3, name: String)
signal closed

const ItemTooltip = preload("res://ui/item_tooltip.gd")
const ItemGrade = preload("res://ui/item_grade.gd")

const BROWSE := 15
const LIST := 16
const BUY := 17
const CANCEL := 18
const ROWS := 10
const STORE_LISTING_BASE := 1 << 62  # the general store's standing listings' ids (general_store_listing_base)

var title := "Galactic Bazaar"
var spec := {}           # SwbfoClient.get_specialist()
var items: Array = []    # what you carry
var equipped := {}       # item id -> true, for what's in a loadout (listed only once confirmed)
var _confirm_list := -1  # the item in a loadout whose listing waits on a second click
var catalog: Array = []
# The catalog store (SwbfoCharacterStore): an item's sockets on its row, and
# a listing's tooltip on hover (docs/AUGMENTS.md). None: neither.
var store: Object = null
var credits := 0
var merchant_level := 0
var merchant_perks: Array = []  # the Merchant perks known (professions.ini: listings, fees)
var feedback := ""
var admin := false       # an admin account's character (PlayerStatus)
var gm := false          # a Game Master character
var _as_store := false   # acting as the general store (admins)

var _scroll := 0
var _scroll_right := 0
var _selected := -1
var _search: LineEdit
var _price: LineEdit
var _defs := {}
var tooltip_rect := Rect2()  # the listing tooltip as last drawn (empty: none)
var _mouse_pos := Vector2.ZERO


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	_search = LineEdit.new()
	_search.placeholder_text = "Search: name, shop, seller"
	_search.text_submitted.connect(func(_t: String) -> void: _browse())
	add_child(_search)
	_price = LineEdit.new()
	_price.placeholder_text = "Price (credits)"
	add_child(_price)


func open_bazaar(terminal_name: String) -> void:
	title = terminal_name
	feedback = ""
	_selected = -1
	visible = true
	_browse()
	queue_redraw()


func _browse() -> void:
	request.emit(BROWSE, "", 0, Vector3.ZERO, 0, 0, _search.text.strip_edges())


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseMotion:
		_mouse_pos = event.position
		if not listing_hovered().is_empty():
			queue_redraw()  # (a listing's tooltip follows the mouse)
	if event is InputEventMouseButton and event.pressed \
			and (event as InputEventMouseButton).button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
		var step := -1 if (event as InputEventMouseButton).button_index == MOUSE_BUTTON_WHEEL_UP else 1
		if (event as InputEventMouseButton).position.x < size.x * 0.5:
			_scroll = maxi(0, _scroll + step)
		else:
			_scroll_right = maxi(0, _scroll_right + step)
		queue_redraw()
		accept_event()
		return
	super._gui_input(event)


func _def(def_id: String) -> Dictionary:
	if _defs.size() != catalog.size():
		_defs.clear()
		for d: Dictionary in catalog:
			_defs[str(d.get("id", ""))] = d
	return ItemTooltip.def_or_retired(_defs, def_id)


# A row's tags after its name: its grade and its sockets ("Fine, 2 sockets").
func _tags(def: Dictionary, item: Dictionary) -> String:
	var tags := PackedStringArray()
	var grade := ItemGrade.label(def, item)
	if grade != "":
		tags.append(grade)
	var sockets := ItemTooltip.socket_note(store, item)
	if sockets != "":
		tags.append(sockets)
	return ", ".join(tags)


func _name(def_id: String, custom := "", mark := 0) -> String:
	if custom != "":
		return custom
	var def := _def(def_id)
	return ItemTooltip.item_name(def if not def.is_empty() else {"name": def_id}, {"mark": mark})


# Typed in Battlefront's own font, like the listings beside it (as the
# inventory's search box does).
func _game_font(edit: LineEdit) -> void:
	var font: Font = art.godot_font("gamefont_small") if art != null else null
	if font != null:
		if not edit.has_theme_font_override("font"):
			edit.add_theme_font_override("font", font)
		edit.add_theme_font_size_override("font_size", roundi(art.line_height("gamefont_small", u)))
	else:
		edit.add_theme_font_size_override("font_size", roundi(13 * u))


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := centered(900, 520, Vector2(0, 12))
	text("gamefont_large", title, Vector2(size.x * 0.5, box.position.y - 44 * u), "Center", ACCENT)
	draw_rect(box, ui(Color(0.04, 0.05, 0.07, 0.92)))
	frame(box)
	button(Rect2(box.end.x - 104 * u, box.position.y + 10 * u, 88 * u, 26 * u), "Close", "close", false, true)
	var half := (box.size.x - 54 * u) * 0.5
	var lx := box.position.x + 18 * u
	var rx := lx + half + 18 * u
	var y := box.position.y + 44 * u
	# Search.
	_search.position = Vector2(lx, y)
	_search.size = Vector2(half - 110 * u, 26 * u)
	button(Rect2(lx + half - 100 * u, y, 100 * u, 26 * u), "Search", "search")
	text("gamefont_small", "%d Cr" % credits, Vector2(rx, y + 2 * u), "Left", TEXT)
	# As the server works them out (bazaar_listing_limit, bazaar_fee) with the perks.
	var limit := 10 + clampi(merchant_level, 0, 100) / 5
	if "mer_perk_shopkeeper" in merchant_perks:
		limit += 5
	if "mer_perk_trade_empire" in merchant_perks:
		limit += 15
	var fee := 6.0 - 4.0 * clampi(merchant_level, 0, 100) / 100.0
	if "mer_perk_trader" in merchant_perks:
		fee = maxf(0.0, fee - 2.0)
	if "mer_perk_tycoon" in merchant_perks:
		fee *= 0.5
	if admin and _as_store:
		text("gamefont_tiny", "As Galactic Supply: no fee, the server pays for what you buy",
				Vector2(rx + half, y + 5 * u), "Right", ACCENT, 0.9)
	else:
		text("gamefont_tiny", "Merchant %d: %s shop slots, %.1f%% fee on sales" % [merchant_level,
				"unlimited" if admin else str(limit), fee], Vector2(rx + half, y + 5 * u), "Right", DIM, 0.9)
	y += 36 * u
	# Everyone's listings.
	var listings: Array = spec.get("bazaar", [])
	var prices := {}
	for p: Dictionary in spec.get("prices", []):
		prices[str(p["def_id"])] = p
	_scroll = clampi(_scroll, 0, maxi(0, listings.size() - ROWS))
	if listings.is_empty():
		text("gamefont_small", "Nothing listed that matches.", Vector2(lx + half * 0.5, y + 40 * u), "Center", DIM)
	for i in mini(ROWS, listings.size() - _scroll):
		var l: Dictionary = listings[_scroll + i]
		var rect := Rect2(lx, y + i * 38 * u, half, 36 * u)
		draw_rect(rect, ui(Color(0.18, 0.22, 0.3, 0.5) if _hover == "buy:%d" % int(l["id"]) else Color(0.1, 0.13, 0.18, 0.4)))
		var ldef := _def(str(l["def_id"]))
		region(rect, "row:%d" % int(l["id"]))  # (hovered: its tooltip; its button over it)
		var ltags := _tags(ldef, l)
		text("gamefont_tiny", "%s%s" % [_name(str(l["def_id"]), str(l.get("custom_name", "")), int(l.get("mark", 0))),
				"  (" + ltags + ")" if ltags != "" else ""],
				Vector2(rect.position.x + 8 * u, rect.position.y + 3 * u), "Left", ItemGrade.color(ldef, l))
		var who := str(l.get("shop", "")) if str(l.get("shop", "")) != "" else str(l.get("seller", ""))
		var at_vendor := int(l.get("vendor", 0)) != 0
		if at_vendor:
			who = "At " + str(l.get("place", who))
		var trend := ""
		if prices.has(str(l["def_id"])):
			var p: Dictionary = prices[str(l["def_id"])]
			trend = "  ·  sold %d, avg %d (%d-%d)" % [int(p["count"]), int(p["average"]), int(p["low"]), int(p["high"])] \
					if int(p["count"]) > 0 else "  ·  no sales yet"
		text("gamefont_tiny", who + trend, Vector2(rect.position.x + 8 * u, rect.position.y + 20 * u), "Left", DIM, 0.85)
		# The server pays for an admin acting as the store; the store's own
		# stock is free to a Game Master.
		var affordable := credits >= int(l["price"]) or (admin and _as_store) \
				or (gm and int(l["id"]) >= STORE_LISTING_BASE)
		if at_vendor:
			# Bought there: its price, and a waypoint to it (this planet's).
			text("gamefont_tiny", "%d Cr" % int(l["price"]), Vector2(rect.end.x - 126 * u, rect.position.y + 3 * u), "Right", TEXT)
			var here := not bool(l.get("other_planet", false))
			button(Rect2(rect.end.x - 120 * u, rect.position.y + 5 * u, 114 * u, 26 * u), "Waypoint" if here else "Off-world",
					"way:%d" % int(l["id"]), false, false, here)
		else:
			button(Rect2(rect.end.x - 120 * u, rect.position.y + 5 * u, 114 * u, 26 * u), "%d Cr" % int(l["price"]),
					"buy:%d" % int(l["id"]), false, false, affordable)
	scrollbar(Rect2(lx + half + 5 * u, y, 8 * u, ROWS * 38 * u - 2 * u), "_scroll", ROWS, listings.size())
	# Your listings and what you carry.
	var ry := box.position.y + 80 * u
	var mine: Array = spec.get("my_listings", [])
	text("gamefont_small", "Your listings (%d)" % mine.size() if admin else "Your listings (%d of %d)" % [mine.size(), limit],
			Vector2(rx, ry), "Left", TEXT)
	if admin:
		button(Rect2(rx + half - 190 * u, ry - 4 * u, 190 * u, 24 * u),
				"As Galactic Supply: On" if _as_store else "As Galactic Supply: Off", "as_store", _as_store)
	ry += 24 * u
	for l: Dictionary in mine:
		if ry > box.position.y + 230 * u:
			break
		var rect := Rect2(rx, ry, half, 28 * u)
		draw_rect(rect, ui(Color(0.1, 0.13, 0.18, 0.4)))
		var mtags := _tags(_def(str(l["def_id"])), l)
		text("gamefont_tiny", "%s%s  ·  %d Cr" % [_name(str(l["def_id"]), str(l.get("custom_name", "")), int(l.get("mark", 0))),
				"  (" + mtags + ")" if mtags != "" else "", int(l["price"])],
				Vector2(rect.position.x + 8 * u, ry + 7 * u), "Left", ItemGrade.color(_def(str(l["def_id"])), l))
		button(Rect2(rect.end.x - 96 * u, ry + 1 * u, 90 * u, 26 * u), "Take back", "cancel:%d" % int(l["id"]))
		ry += 30 * u
	ry = box.position.y + 240 * u
	text("gamefont_small", "List something", Vector2(rx, ry), "Left", TEXT)
	ry += 24 * u
	var listable: Array = []
	for item: Dictionary in items:
		if str(item.get("def_id", "")) != "rescue_beacon" \
				and not bool(_def(str(item.get("def_id", ""))).get("no_trade", false)):
			listable.append(item)
	_scroll_right = clampi(_scroll_right, 0, maxi(0, listable.size() - 5))
	for i in mini(5, listable.size() - _scroll_right):
		var item: Dictionary = listable[_scroll_right + i]
		var rect := Rect2(rx, ry, half, 26 * u)
		var iid := int(item["id"])
		draw_rect(rect, ui(Color(0.2, 0.25, 0.35, 0.6) if iid == _selected or _hover == "pick:%d" % iid else Color(0.1, 0.13, 0.18, 0.4)))
		# Its grade's color, as in the listings; the one picked shows by its row's highlight.
		var isock := ItemTooltip.socket_note(store, item)
		text("gamefont_tiny", _name(str(item["def_id"]), str(item.get("custom_name", "")), int(item.get("mark", 0)))
				+ ("  (" + isock + ")" if isock != "" else ""), Vector2(rect.position.x + 8 * u, ry + 6 * u),
				"Left", ItemGrade.color(_def(str(item["def_id"])), item))
		if equipped.has(iid):
			text("gamefont_tiny", "in a loadout", Vector2(rect.end.x - 8 * u, ry + 6 * u), "Right", DIM)
		region(rect, "pick:%d" % iid)
		ry += 28 * u
	scrollbar(Rect2(rx + half + 5 * u, box.position.y + 264 * u, 8 * u, 5 * 28 * u - 2 * u), "_scroll_right", 5, listable.size())
	_price.position = Vector2(rx, box.end.y - 70 * u)
	_price.size = Vector2(half - 130 * u, 26 * u)
	_game_font(_search)
	_game_font(_price)
	var confirming := _confirm_list >= 0 and _confirm_list == _selected
	button(Rect2(rx + half - 120 * u, box.end.y - 70 * u, 120 * u, 26 * u), "Confirm List" if confirming else "List it",
			"list", confirming, false, _selected >= 0)
	if feedback != "":
		feedback_text("gamefont_small", feedback, Vector2(box.get_center().x, box.end.y - 30 * u), "Center", ACCENT, box.size.x - 24 * u)
	# The listing under the mouse (its row or its button): the item tooltip,
	# its stats and its sockets with what's fitted ("Augments: Heat Sink, empty").
	tooltip_rect = Rect2()
	var tip := listing_hovered()
	if not tip.is_empty() and store != null:
		var tdef := _def(str(tip.get("def_id", "")))
		tooltip_rect = ItemTooltip.draw(self, _mouse_pos, ItemTooltip.item_name(tdef, tip),
				ItemTooltip.build_lines(tdef, tip, store), ItemTooltip.name_color(tdef, tip))


## The listing whose row or button (Buy, or a vendor's Waypoint) is hovered
## ({} for none).
func listing_hovered() -> Dictionary:
	var id := -1
	for prefix: String in ["row:", "buy:", "way:"]:
		if _hover.begins_with(prefix):
			id = int(_hover.substr(prefix.length()))
	if id < 0:
		return {}
	for l: Dictionary in spec.get("bazaar", []):
		if int(l["id"]) == id:
			return l
	return {}


func _on_click(id: String, _at: Vector2) -> void:
	feedback = ""
	if id == "close":
		closed.emit()
	elif id == "search":
		_browse()
	elif id == "as_store":
		_as_store = admin and not _as_store
	elif id.begins_with("buy:"):
		request.emit(BUY, "", 0, Vector3.ZERO, int(id.substr(4)), 0, "as_store" if admin and _as_store else "")
	elif id.begins_with("way:"):
		for l: Dictionary in spec.get("bazaar", []):
			if int(l.get("vendor", 0)) != 0 and int(l["id"]) == int(id.substr(4)):
				var place := str(l.get("place", "Vendor"))
				waypoint.emit(l["position"], place)
				feedback = "Waypoint set: %s" % place
	elif id.begins_with("cancel:"):
		request.emit(CANCEL, "", 0, Vector3.ZERO, int(id.substr(7)), 0, "")
	elif id.begins_with("pick:"):
		_selected = int(id.substr(5))
		_confirm_list = -1
	elif id == "list":
		var price := int(_price.text.strip_edges())
		if price <= 0:
			feedback = "Set a price first"
		elif equipped.has(_selected) and _confirm_list != _selected:
			# In a loadout: warn, and list it on a second click.
			_confirm_list = _selected
			feedback = "That's in a loadout: listing it takes it out of your loadouts. Click Confirm List."
		else:
			var flags := PackedStringArray()
			if equipped.has(_selected):
				flags.append("from_loadout")
			if admin and _as_store:
				flags.append("as_store")
			request.emit(LIST, "", 0, Vector3.ZERO, price, _selected, ",".join(flags))
			_selected = -1
			_confirm_list = -1
	queue_redraw()
