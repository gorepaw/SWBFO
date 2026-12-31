# A player structure's terminal (docs/HOUSING.md, Ownership), in Battlefront
# II's frame: what it is and whose, its upkeep (maintenance pool, condition,
# repairs), and for its owner and admins its door lists, its sign, paying
# in, and for its owner its admins, home, handing over and redeeding. An
# installation's (H5) adds what it harvests, its hopper and power
# (ui/installation_panel.gd) and its Hopper list ("Collectors"). A city
# hall's (H8a) opens on its City page: the city's rank, citizens, limits and
# what's next, for anyone, and its name for the mayor to give; its Treasury
# page (H8c) its balance, upkeep and taxes, deposits from anyone, and the
# mayor's taxes and registration; its Election page (H8d) the race for
# mayor, citizens' votes and standing; its Militia page the mayor's militia
# and the visitors it bans from the city's services; its Zoning page (H8e)
# whether only citizens and its permit list build within its limits; its
# Specialty page (H8f) the specialization its mayor chose, of the perks
# they know. A house's Villager page (H11), for its owner: a settlement
# declared there (a faction city or a sanctuary), the house given to a
# villager, and an appeal to the Galactic Senate to evict them (its ruling
# paid here). A settlement's first house shows its City page, without a
# hall's politics.
#
#   screen.open_structure(client, id, sign)   # at one of its doors
#   screen.step(client, delta)                # each frame while open: its answers, a fresh look every 2 s
#
# It asks the server itself (SwbfoClient.structure_request); the server's
# StructureReply fills it in.
extends "res://ui/bf2_screen.gd"

signal closed
signal decorate_requested(structure: int)  # its Decorate button (docs/HOUSING.md, Part 2)
signal move_requested(structure: int)  # its Move button (docs/HOUSING.md, Placement overhaul)

# net::StructureRequest's actions.
const INFO := 0
const RENAME := 2
const SET_PUBLIC := 3
const SET_PRIVATE := 4
const ENTRY_ADD := 5
const ENTRY_REMOVE := 6
const BAN_ADD := 7
const BAN_REMOVE := 8
const ADMIN_ADD := 9
const ADMIN_REMOVE := 10
const TRANSFER := 11
const RESIDENCE := 12
const PAY := 13
const REDEED := 14
const HOPPER_ADD := 20
const HOPPER_REMOVE := 21
const VENDOR_ADD := 39     # H9: its Vendor list (who besides its owner and admins puts a vendor in it)
const VENDOR_REMOVE := 40
const GM_PACK_UP := 41      # a Game Master packs it up (docs/HOUSING.md, Placement overhaul)
const CITY_RENAME := 25
const CITY_DEPOSIT := 26
const CITY_TAX := 27
const CITY_REGISTER := 28
const CITY_STAND := 29
const CITY_VOTE := 30
const CITY_MILITIA_ADD := 31
const CITY_MILITIA_REMOVE := 32
const CITY_BAN_ADD := 33
const CITY_BAN_REMOVE := 34
const CITY_ZONING := 35
const CITY_PERMIT_ADD := 36
const CITY_PERMIT_REMOVE := 37
const CITY_SPECIALIZE := 38
const SETTLEMENT_DECLARE := 42  # H11: a settlement here, its villagers `text`'s faction ("sanctuary": any)
const VILLAGER_HOUSE := 43      # given up to a villager
const SENATE_APPEAL := 44       # `text` the reason, `note` the argument
const APPEAL_PAY := 45          # the Senate's ruling, `amount` its credits
const CITY_PERK := 46           # H12: perk `text` ("sales", "travel", "build") from standing `amount` (0 none)
const CITY_LIST_ROWS := 5  # each Militia (and Zoning) page list's rows (the latest)

const REFRESH_SECONDS := 2.0
const ROWS := 8
const LISTS := ["entry", "bans", "admins"]
const BUILDING_LISTS := ["entry", "bans", "admins", "vendors"]  # (a building's: its Vendor list too, H9)
const INSTALLATION_TABS := ["harvest", "hopper", "hoppers", "admins"]
const LIST_TITLES := {"entry": "Entry", "bans": "Banned", "admins": "Admins", "harvest": "Harvest",
		"hopper": "Hopper", "hoppers": "Collectors", "civic": "City", "treasury": "Treasury",
		"election": "Election", "militia": "Militia", "zoning": "Zoning", "specialty": "Special", "perks": "Perks",
		"vendors": "Vendors", "ledger": "Ledger", "settle": "Villager"}
# A settlement's sides (H11): the server's names and the buttons'.
const SETTLEMENT_SIDES := [["rebellion", "Rebellion"], ["empire", "Empire"], ["republic", "Republic"],
		["separatists", "Separatists"], ["sanctuary", "Sanctuary"]]
const SIDE_NAMES := {"rebellion": "the Rebellion", "empire": "the Empire", "republic": "the Republic",
		"separatists": "the Separatists", "sanctuary": "a sanctuary"}
const CITY_TABS := ["civic", "treasury", "election", "militia", "zoning", "specialty", "perks"]
# H12: a mayor's perks (the server's names, what each gives) and the
# standings one may ask (RepTier values; 0 none).
const CITY_PERKS := [["sales", "No sales tax at its vendors"], ["travel", "No travel fee at its shuttleport"],
		["build", "Building within its limits while it's zoned"]]
const PERK_TIERS := [[0, "None"], [3, "Friendly"], [4, "Honored"], [5, "Revered"], [6, "Exalted"]]
const STANDING_NAMES := ["Hated", "Unfriendly", "Neutral", "Friendly", "Honored", "Revered", "Exalted"]
# A ledger line's kind as the page names it.
const LEDGER_KINDS := {"deposit": "Deposit", "income_tax": "Income tax", "property_tax": "Property tax",
		"sales_tax": "Sales tax", "travel_fee": "Travel fee", "upkeep": "Upkeep", "repairs": "Repairs"}
# The taxes a mayor sets (H8c): the server's names, what each is, its unit.
const TAXES := [["income", "Income tax", " Cr a citizen a week"], ["property", "Property tax", "% on homes' upkeep"],
		["sales", "Sales tax", "% at its vendors"], ["travel", "Travel fee", " Cr a shuttle ticket"]]
const LIST_ADD := {"entry": ENTRY_ADD, "bans": BAN_ADD, "admins": ADMIN_ADD, "hoppers": HOPPER_ADD,
		"vendors": VENDOR_ADD}
const LIST_REMOVE := {"entry": ENTRY_REMOVE, "bans": BAN_REMOVE, "admins": ADMIN_REMOVE, "hoppers": HOPPER_REMOVE,
		"vendors": VENDOR_REMOVE}
const FACTORY_TITLES := {"harvest": "Run", "hopper": "Output"}  # (a factory's pages, H7)
const InstallationPanel := preload("res://ui/installation_panel.gd")

var structure_id := 0
var _quality := {}  # its decor's Quality Score ({quality_total, quality_pieces, quality_average})
var _quality_key := []
var detail: Dictionary = {}   # take_structure_reply()'s structure, once one has come
var lots_used := 0
var lots := 10
var credits := 0              # ours (the session's player status)
var feedback := ""

var _client: Object
var _sign := ""               # what to call it until its detail comes
var _list := "entry"
var _ledger_from := 0  # the Ledger page's first line shown (0: the newest)
var _scroll := 0
var _since := 0.0
var _edit: LineEdit           # a name being typed: for _editing
var _editing := ""            # "rename", "transfer", "city_rename", "tax:<name>", "militia", "city_bans", "city_permits", or a list's name ("entry", ...)
var _confirm_redeed := false  # the first press asks; the second does it
var _confirm_pack_up := false  # a Game Master's Pack up: the same
var _city_opened := false     # a city hall's City page shown first, once
var _confirm_declare := ""     # H11: the side pressed once (the second press declares)
var _confirm_villager := false  # Give to a villager: the first press asks
var _appealing := false        # the Senate appeal's form open
var _reason: LineEdit          # its reason
var _argument: TextEdit        # its argument
var _panel := InstallationPanel.new()


func _ready() -> void:
	_edit = LineEdit.new()
	_edit.visible = false
	_edit.max_length = 24
	_edit.text_submitted.connect(_on_submitted)
	_edit.gui_input.connect(func(event: InputEvent) -> void:
		if event is InputEventKey and event.pressed and (event as InputEventKey).physical_keycode == KEY_ESCAPE:
			_stop_editing()  # (Escape: back to the terminal; again closes it)
			_edit.accept_event())
	add_child(_edit)
	# A Senate appeal's form (H11): a line's reason, a page's argument.
	_reason = LineEdit.new()
	_reason.visible = false
	_reason.max_length = 120
	_reason.placeholder_text = "Your reason, in a line"
	add_child(_reason)
	_argument = TextEdit.new()
	_argument.visible = false
	_argument.placeholder_text = "Your argument to the Senate"
	_argument.wrap_mode = TextEdit.LINE_WRAPPING_BOUNDARY
	_argument.text_changed.connect(func() -> void:
		if _argument.text.length() > 2000:
			_argument.text = _argument.text.left(2000)
			_argument.set_caret_column(_argument.get_line(_argument.get_line_count() - 1).length())
			_argument.set_caret_line(_argument.get_line_count() - 1))
	add_child(_argument)


func open_structure(client: Object, id: int, sign: String) -> void:
	_client = client
	structure_id = id
	_sign = sign
	detail = {}
	feedback = ""
	_list = "entry"
	_scroll = 0
	_confirm_redeed = false
	_confirm_pack_up = false
	_city_opened = false
	_confirm_declare = ""
	_confirm_villager = false
	_close_appeal()
	_stop_editing()
	visible = true
	_ask(INFO)
	queue_redraw()


func close_screen() -> void:
	_stop_editing()
	_close_appeal()
	visible = false


func is_typing() -> bool:
	for field: Control in [_edit, _reason, _argument]:
		if field != null and field.visible and field.has_focus():
			return true
	return false


func _close_appeal() -> void:
	_appealing = false
	for field: Control in [_reason, _argument]:
		if field != null:
			field.visible = false
			field.release_focus()


func step(client: Object, delta: float) -> void:
	if not visible or client == null:
		return
	_client = client
	_learn_quality()
	credits = int(client.get_player_status().get("credits", 0))
	var reply: Dictionary = client.take_structure_reply()
	if not reply.is_empty():
		_panel.learn(reply)
		if client.has_method("get_materials"):
			_panel.vault = client.get_materials()
		lots_used = int(reply.get("lots_used", 0))
		lots = int(reply.get("lots", 10))
		if str(reply.get("message", "")) != "":
			feedback = str(reply["message"])
		var found := false
		for s: Dictionary in reply.get("structures", []):
			if int(s["id"]) == structure_id:
				detail = s
				found = true
				if bool(s.get("installation", false)) and not _list in INSTALLATION_TABS:
					_list = "harvest" if bool(s.get("can_manage", false)) else "hopper"
				if bool(s.get("is_city_hall", false)) and not _city_opened:
					_city_opened = true
					_list = "civic"
		if not found and bool(reply.get("ok", false)) and not detail.is_empty():
			detail = {}  # redeeded (or given up): nothing left to show
			_sign = ""
		queue_redraw()
	_since += delta
	if _since >= REFRESH_SECONDS and not detail.is_empty():
		_ask(INFO)


# "4,210, average 61.2 (69 pieces)": a house's Quality Score (get_decor's keys).
static func quality_text(score: Dictionary) -> String:
	var pieces := int(score.get("quality_pieces", 0))
	if pieces <= 0:
		return "No decor placed yet"
	return "%s, average %.1f (%d piece%s)" % [_credits(int(score["quality_total"])), float(score["quality_average"]),
			pieces, "" if pieces == 1 else "s"]


# The structure's Quality Score, looked up again when any decor changes.
func _learn_quality() -> void:
	if _client == null or not _client.has_method("get_decor_revision"):
		return
	var key := [structure_id, int(_client.get_decor_revision())]
	if key == _quality_key:
		return
	_quality_key = key
	_quality = {}
	for s: Dictionary in _client.get_decor():
		if int(s.get("structure", 0)) == structure_id:
			_quality = {"quality_total": s.get("quality_total", 0), "quality_pieces": s.get("quality_pieces", 0),
					"quality_average": s.get("quality_average", 0.0)}
	queue_redraw()


func _ask(action: int, text_value := "", amount := 0, note := "") -> void:
	_since = 0.0
	if _client != null and _client.has_method("structure_request"):
		if note != "":
			_client.structure_request(structure_id, action, text_value, amount, note)
		else:
			_client.structure_request(structure_id, action, text_value, amount)


func _stop_editing() -> void:
	_editing = ""
	if _edit != null:
		_edit.visible = false
		_edit.release_focus()


func _start_editing(what: String, placeholder: String, initial := "") -> void:
	_editing = what
	_edit.placeholder_text = placeholder
	_edit.text = initial
	_edit.visible = true
	_edit.grab_focus()
	_edit.select_all()
	queue_redraw()


func _on_submitted(value: String) -> void:
	var what := _editing
	_stop_editing()
	var cleaned := value.strip_edges()
	match what:
		"rename":
			_ask(RENAME, cleaned)
		"city_rename":
			if cleaned != "":
				_ask(CITY_RENAME, cleaned)
		"militia":
			if cleaned != "":
				_ask(CITY_MILITIA_ADD, cleaned)
		"city_bans":
			if cleaned != "":
				_ask(CITY_BAN_ADD, cleaned)
		"city_permits":
			if cleaned != "":
				_ask(CITY_PERMIT_ADD, cleaned)
		"tax:income", "tax:property", "tax:sales", "tax:travel":
			if cleaned.is_valid_int():
				_ask(CITY_TAX, what.substr(4), int(cleaned))
		"transfer":
			if cleaned != "":
				_ask(TRANSFER, cleaned)
		_:
			if cleaned != "" and LIST_ADD.has(what):
				_ask(int(LIST_ADD[what]), cleaned)
	queue_redraw()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed \
			and (event as InputEventMouseButton).button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
		var step_by := -1 if (event as InputEventMouseButton).button_index == MOUSE_BUTTON_WHEEL_UP else 1
		_scroll = clampi(_scroll + step_by, 0, maxi(0, (detail.get(_list, []) as Array).size() - ROWS))
		queue_redraw()
		accept_event()
		return
	super._gui_input(event)


static func _credits(n: float) -> String:
	var s := str(int(n))
	var out := ""
	while s.length() > 3:
		out = "," + s.right(3) + out
		s = s.left(s.length() - 3)
	return s + out


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := centered(760, 470, Vector2(0, 10))
	var sign := _sign
	if not detail.is_empty():
		sign = str(detail["name"]) if str(detail["name"]) != "" else str(detail["type_name"])
	text("gamefont_large", sign if sign != "" else "Structure", Vector2(size.x * 0.5, box.position.y - 42 * u), "Center", ACCENT)
	draw_rect(box, ui(Color(0.04, 0.05, 0.07, 0.9)))
	frame(box)
	button(Rect2(box.end.x - 110 * u, box.position.y + 10 * u, 92 * u, 28 * u), "Close", "close", false, true)
	var left_x := box.position.x + 20 * u
	var y := box.position.y + 16 * u
	if detail.is_empty():
		text("gamefont_small", "Reading its terminal..." if _sign != "" else "Nothing stands here now.",
				Vector2(box.get_center().x, box.get_center().y), "Center", DIM)
		if feedback != "":
			feedback_text("gamefont_small", feedback, Vector2(box.get_center().x, box.end.y - 30 * u), "Center", ACCENT, box.size.x - 24 * u)
		return
	var manage := bool(detail["can_manage"])
	var owner := bool(detail["is_owner"])
	var state := str(detail["state"])
	# What it is and whose.
	var whose := "Owned by %s" % str(detail["owner"]) if str(detail["owner"]) != "" else "Nobody's"
	text("gamefont_medium", "%s   %s" % [str(detail["type_name"]), whose], Vector2(left_x, y), "Left", TEXT)
	y += 28 * u
	var facts := []
	if bool(detail["building"]):
		facts.append("Open to everyone" if bool(detail["is_public"]) else "Private")
	if bool(detail["residence"]):
		facts.append("%s's home" % str(detail["owner"]))
	if str(detail.get("city", "")) != "" and not bool(detail.get("is_city_hall", false)):
		facts.append("In %s" % str(detail["city"]))
	if str(detail.get("villager", "")) != "":
		facts.append("%s's home" % str(detail["villager"]))  # (H11: a villager's)
	if owner:
		facts.append("Your lots: %d of %d" % [lots_used, lots])
	text("gamefont_small", "   ".join(facts), Vector2(left_x, y), "Left", DIM)
	y += 30 * u
	# A civic building's job for its city, or why it isn't doing it (H8b).
	var note := str(detail.get("civic_note", ""))
	if note != "":
		var broken := note.begins_with("Not working")
		y = _paragraph(note, Vector2(left_x, y - 8 * u), 330 * u, Color(1.0, 0.45, 0.35) if broken else ACCENT) + 14 * u
	# Upkeep.
	var col_w := 330.0 * u
	var state_color := Color(1.0, 0.45, 0.35) if state == "condemned" else (ACCENT if state == "building" else TEXT)
	var state_text := str({"building": "Under construction", "standing": "Standing", "condemned": "Condemned: locked"}.get(state, state))
	text("gamefont_small", "State", Vector2(left_x, y), "Left", DIM)
	var condition := int(detail["condition"])
	if state == "standing" and condition < 100:
		state_color = Color(1.0, 0.6, 0.35)
	text("gamefont_small", "%s, condition %d%%" % [state_text, condition], Vector2(left_x + 130 * u, y), "Left", state_color)
	y += 22 * u
	# Its decor's Quality Score (docs/HOUSING.md, Quality).
	if str(detail.get("kind", "")) in ["house", "guildhall"]:
		text("gamefont_small", "Quality", Vector2(left_x, y), "Left", DIM)
		text("gamefont_small", quality_text(_quality), Vector2(left_x + 130 * u, y), "Left",
				TEXT if int(_quality.get("quality_pieces", 0)) > 0 else DIM)
		y += 22 * u
	var rate := float(detail["maintenance"])
	var pool := float(detail["pool"])
	if manage:
		text("gamefont_small", "Maintenance", Vector2(left_x, y), "Left", DIM)
		text("gamefont_small", "%s Cr an hour" % _credits(rate), Vector2(left_x + 130 * u, y), "Left", TEXT)
		y += 22 * u
		text("gamefont_small", "Pool", Vector2(left_x, y), "Left", DIM)
		var left := ""
		if rate > 0.0:
			var hours := pool / rate
			left = "  (%d days, %d hours)" % [int(hours / 24.0), int(hours) % 24]
		text("gamefont_small", "%s Cr%s" % [_credits(pool), left], Vector2(left_x + 130 * u, y), "Left",
				TEXT if pool >= rate * 24.0 or rate <= 0.0 else Color(1.0, 0.6, 0.35))
		y += 22 * u
		if int(detail["repair"]) > 0:
			text("gamefont_small", "Repairs", Vector2(left_x, y), "Left", DIM)
			text("gamefont_small", "%s Cr to make it whole" % _credits(int(detail["repair"])), Vector2(left_x + 130 * u, y), "Left", Color(1.0, 0.6, 0.35))
		y += 30 * u
		# Paying in (repairs come out first).
		text("gamefont_small", "Pay in   (you carry %s Cr)" % _credits(credits), Vector2(left_x, y), "Left", DIM)
		y += 22 * u
		var bw := 74.0 * u
		var amounts := [1000, 10000, 100000]
		for i in amounts.size():
			button(Rect2(left_x + i * (bw + 6 * u), y, bw, 26 * u), _credits(amounts[i]), "pay:%d" % amounts[i],
					false, false, credits > 0)
		var week := int(ceil(rate * 24.0 * 7.0)) + int(detail["repair"])
		if week > 0:
			button(Rect2(left_x + 3 * (bw + 6 * u), y, bw + 20 * u, 26 * u), "A week", "pay:%d" % week, false, false, credits > 0)
		y += 40 * u
		# Its doors, its sign.
		var aw := 104.0 * u
		if bool(detail["building"]):
			button(Rect2(left_x, y, aw, 26 * u), "Make private" if bool(detail["is_public"]) else "Make public",
					"privacy", false, false, state != "condemned")
		button(Rect2(left_x + aw + 6 * u, y, aw, 26 * u), "Rename", "rename", _editing == "rename")
		if bool(detail["building"]):
			button(Rect2(left_x + 2 * (aw + 6 * u), y, aw, 26 * u), "Decorate", "decorate", false, false,
					state == "standing")
		y += 32 * u
		if owner:
			# (A villager's house is theirs to live in, its deed given up: H11.)
			var given := str(detail.get("villager", "")) != ""
			var home_ok := str(detail["kind"]) in ["house", "guildhall"] and not bool(detail["residence"]) and not given
			button(Rect2(left_x, y, aw, 26 * u), "Live here", "residence", false, false, home_ok)
			button(Rect2(left_x + aw + 6 * u, y, aw, 26 * u), "Give away", "transfer", _editing == "transfer", false, not given)
			button(Rect2(left_x + 2 * (aw + 6 * u), y, aw, 26 * u), "Sure?" if _confirm_redeed else "Redeed",
					"redeed", _confirm_redeed, false, state != "condemned" and not given)
			y += 32 * u
		# Moving it, decor and all; a Game Master's packing it up (docs/HOUSING.md,
		# Placement overhaul).
		if bool(detail.get("can_move", false)) or bool(detail.get("gm", false)):
			if bool(detail.get("can_move", false)):
				button(Rect2(left_x, y, aw, 26 * u), "Move", "move", false)
			if bool(detail.get("gm", false)):
				button(Rect2(left_x + aw + 6 * u, y, aw, 26 * u), "Sure?" if _confirm_pack_up else "GM: Pack up",
						"gm_pack_up", _confirm_pack_up)
			y += 32 * u
		if _editing == "rename" or _editing == "transfer":
			_edit.position = Vector2(left_x, y)
			_edit.size = Vector2(col_w, 26 * u)
	else:
		y += 10 * u
		text("gamefont_small", "Only its owner and admins manage it.", Vector2(left_x, y), "Left", DIM)
	# Its lists, on the right: who comes in, who's kept out, who manages it;
	# an installation's harvest, hopper and collectors.
	var installation := bool(detail.get("installation", false))
	var hall := bool(detail.get("is_city_hall", false))
	# A settlement's first house (H11): its City page, but a house's lists.
	var anchor := hall and bool((detail.get("city_hall", {}) as Dictionary).get("settlement", false))
	hall = hall and not anchor
	var settles := owner and str(detail.get("kind", "")) in ["house", "guildhall"]
	if anchor and not manage:
		var ax := box.position.x + box.size.x * 0.5 + 20 * u
		_list = "civic"
		_paint_city(Rect2(ax, box.position.y + 74 * u, box.end.x - 20 * u - ax, box.end.y - 124 * u - box.position.y))
	if hall and not manage:
		var vx := box.position.x + box.size.x * 0.5 + 20 * u
		var vy := box.position.y + 74 * u
		var vw := box.end.x - 20 * u - vx
		if not _city_page(_list):
			_list = "civic"
		var vtw := (vw - 3 * u * (CITY_TABS.size() - 1)) / float(CITY_TABS.size())
		for i in CITY_TABS.size():
			button(Rect2(vx + i * (vtw + 3 * u), vy, vtw, 26 * u), LIST_TITLES[CITY_TABS[i]], "list:" + CITY_TABS[i],
					_list == CITY_TABS[i] or (CITY_TABS[i] == "treasury" and _list == "ledger"))
		vy += 34 * u
		_paint_city_page(Rect2(vx, vy, vw, box.end.y - 50 * u - vy))
	if installation and not manage and bool(detail.get("can_collect", false)):
		var cx := box.position.x + box.size.x * 0.5 + 20 * u
		_panel.paint(self, Rect2(cx, box.position.y + 74 * u, box.end.x - 20 * u - cx, 320 * u), detail, "hopper", true, _client)
	if manage:
		var right_x := box.position.x + box.size.x * 0.5 + 20 * u
		var right_w := box.end.x - 20 * u - right_x
		var ly := box.position.y + 74 * u
		var tabs: Array = INSTALLATION_TABS if installation else (CITY_TABS if hall 				else (BUILDING_LISTS if bool(detail.get("building", false)) else LISTS))
		if anchor:
			tabs = ["civic"] + tabs
		if settles and not hall:
			tabs = tabs + ["settle"]
		if not _list in tabs and not (hall and _city_page(_list)) and not (hall and _list in LISTS):
			_list = tabs[0]
		var gap := (3 if tabs.size() > 6 else 6) * u  # (a hall's seven tabs, H12)
		var tw := (right_w - gap * (tabs.size() - 1)) / float(tabs.size())
		for i in tabs.size():
			var l: String = tabs[i]
			button(Rect2(right_x + i * (tw + gap), ly, tw, 26 * u), _tab_label(l), "list:" + l,
					_list == l or (l == "treasury" and _list == "ledger"))
		ly += 34 * u
		# A hall's door lists (H8d): on the left, below its own buttons; shown on the right.
		if hall:
			var dy := box.end.y - 84 * u
			var dw := (col_w - 12 * u) / 3.0
			text("gamefont_small", "Its doors", Vector2(left_x, dy - 24 * u), "Left", DIM)
			for i in LISTS.size():
				button(Rect2(left_x + i * (dw + 6 * u), dy, dw, 26 * u), _tab_label(LISTS[i]), "list:" + LISTS[i], _list == LISTS[i])
		if (hall and _city_page(_list)) or (anchor and _list == "civic") or _list == "settle":
			var page := Rect2(right_x, ly, right_w, box.end.y - 50 * u - ly)
			if _list == "settle":
				_paint_settle(page)
			elif anchor:
				_paint_city(page)
			else:
				_paint_city_page(page)
			if feedback != "":
				feedback_text("gamefont_small", feedback, Vector2(box.get_center().x, box.end.y - 22 * u), "Center", ACCENT, box.size.x - 24 * u)
			return
		if _list == "harvest" or _list == "hopper":
			_panel.paint(self, Rect2(right_x, ly, right_w, box.end.y - 50 * u - ly), detail, _list, true, _client)
			if feedback != "":
				feedback_text("gamefont_small", feedback, Vector2(box.get_center().x, box.end.y - 22 * u), "Center", ACCENT, box.size.x - 24 * u)
			return
		var names: Array = Array(detail.get(_list, []))
		_scroll = clampi(_scroll, 0, maxi(0, names.size() - ROWS))
		var row_h := 26.0 * u
		if names.is_empty():
			text("gamefont_small", {"entry": "Nobody listed: only its owner and admins come in." if not bool(detail["is_public"]) else "Nobody listed (it's public).",
					"bans": "Nobody banned.", "admins": "No admins but its owner.",
					"hoppers": "Nobody else collects from it.",
					"vendors": "Nobody else puts a vendor in it."}[_list],
					Vector2(right_x, ly + 6 * u), "Left", DIM)
		var may_change := owner or _list != "admins"
		for i in ROWS:
			if _scroll + i >= names.size():
				break
			var who := str(names[_scroll + i])
			var r := Rect2(right_x, ly + i * (row_h + 2 * u), right_w - 14 * u, row_h)
			draw_rect(r, ui(Color(0.1, 0.13, 0.18, 0.4)))
			text("gamefont_tiny", who, Vector2(r.position.x + 8 * u, r.position.y + 6 * u), "Left", TEXT)
			if may_change:
				button(Rect2(r.end.x - 70 * u, r.position.y + 2 * u, 66 * u, row_h - 4 * u), "Remove", "remove:" + who)
		scrollbar(Rect2(right_x + right_w - 8 * u, ly, 8 * u, ROWS * (row_h + 2 * u)), "_scroll", ROWS, names.size())
		ly += ROWS * (row_h + 2 * u) + 8 * u
		if may_change:
			button(Rect2(right_x, ly, 90 * u, 26 * u), "Add", "add", _editing == _list)
			if _editing == _list:
				_edit.position = Vector2(right_x + 96 * u, ly)
				_edit.size = Vector2(right_w - 96 * u, 26 * u)
	if feedback != "":
		feedback_text("gamefont_small", feedback, Vector2(box.get_center().x, box.end.y - 22 * u), "Center", ACCENT, box.size.x - 24 * u)


# A city hall's city (docs/HOUSING.md, Part 6): its rank, citizens, limits,
# what's next, and the mayor's Rename.
func _paint_city(rect: Rect2) -> void:
	var c: Dictionary = detail.get("city_hall", {})
	if c.is_empty():
		return
	var x := rect.position.x
	var y := rect.position.y
	var w := rect.size.x
	text("gamefont_medium", fit_text("gamefont_medium", str(c["name"]), w), Vector2(x, y), "Left", ACCENT)
	y += 28 * u
	if bool(c.get("settlement", false)):
		_paint_settlement_city(c, Vector2(x, y), w)
		return
	var founding := int(c["rank"]) == 0
	var rows := [["Rank", str(c["rank_name"])], ["Mayor", str(c["mayor"])]]
	if founding:
		rows.append(["Citizens", "%d of %d needed" % [int(c["citizens"]), int(c["next_citizens"])]])
		rows.append(["Time left", InstallationPanel.duration(int(c["deadline_in"]))])
	else:
		var next := int(c["next_citizens"])
		rows.append(["Citizens", "%d%s" % [int(c["citizens"]), "   (%d for the next rank)" % next if next > 0 else ""]])
		rows.append(["Next update", "in " + InstallationPanel.duration(int(c["update_in"]))])
	rows.append(["Limits", "%d m round its hall" % int(c["radius"])])
	var spec := _specialization_name(c, str(c.get("specialization", "")))
	if spec != "":
		rows.append(["Specialty", spec])
	for row: Array in rows:
		text("gamefont_small", str(row[0]), Vector2(x, y), "Left", DIM)
		text("gamefont_small", fit_text("gamefont_small", str(row[1]), w - 120 * u), Vector2(x + 120 * u, y), "Left", TEXT)
		y += 22 * u
	y += 30 * u  # (feedback_text's lines centre on y)
	var hint := "Its first citizens found it: characters who make a house within its limits their home." if founding \
			else "A citizen lives in a house within its limits. Its rank moves one step a week, as its citizens allow."
	feedback_text("gamefont_tiny", hint, Vector2(x + w * 0.5, y), "Center", DIM, w)
	y += 44 * u
	var names: Array = Array(c.get("citizen_names", []))
	if not names.is_empty():
		var shown := ", ".join(names.slice(0, 12))
		if names.size() > 12:
			shown += ", and %d more" % (names.size() - 12)
		feedback_text("gamefont_tiny", "Citizens: " + shown, Vector2(x + w * 0.5, y), "Center", TEXT, w)
		y += 40 * u
	# Its civic buildings (H8b), and those it no longer supports: packed up
	# when the warning's time is out, unless it supports them again.
	var civic: Array = c.get("civic", [])
	if not civic.is_empty():
		var working: Array = []
		var broken: Array = []
		for b: Dictionary in civic:
			if str(b["problem"]) == "":
				working.append(str(b["name"]))
			else:
				broken.append("%s (%s)" % [str(b["name"]), str(b["problem"])])
		y -= 12 * u  # (the citizens' line above sat on y)
		if not working.is_empty():
			y = _paragraph("Civic buildings: " + ", ".join(working), Vector2(x, y), w, TEXT) + 8 * u
		if not broken.is_empty():
			var when := int(c.get("warning_in", 0))
			var tail := " Packed up in %s unless it supports them again." % InstallationPanel.duration(when) if when > 0 else ""
			y = _paragraph("No longer supported: " + "; ".join(broken) + "." + tail, Vector2(x, y), w,
					Color(1.0, 0.45, 0.35)) + 8 * u
		y += 12 * u
	elif bool(c.get("is_mayor", false)) and not founding:
		y = _paragraph("Put up its civic buildings from their deeds, within its limits, as its rank allows.",
				Vector2(x, y - 12 * u), w, DIM) + 20 * u
	if bool(c.get("is_mayor", false)):
		button(Rect2(x, y, 130 * u, 26 * u), "Name the city", "city_rename", _editing == "city_rename")
		if _editing == "city_rename":
			_edit.position = Vector2(x + 136 * u, y)
			_edit.size = Vector2(w - 136 * u, 26 * u)


# A settlement's City page (H11): its side, citizens and villagers, its
# limits, and how it becomes an Outpost.
func _paint_settlement_city(c: Dictionary, at: Vector2, w: float) -> void:
	var x := at.x
	var y := at.y
	var faction := str(c.get("faction", ""))
	var side := "Sanctuary: villagers from every side" if faction == "sanctuary" \
			else "Faction city of %s" % str(SIDE_NAMES.get(faction, faction))
	var villagers: Array = Array(c.get("villagers", []))
	var rows := [["Rank", str(c["rank_name"])], ["Mayor", str(c["mayor"])], ["Side", side],
			["Citizens", "%d with villagers   (Outpost: %d)" % [int(c["citizens"]), int(c["next_citizens"])]],
			["Limits", "%d m round its first house" % int(c["radius"])]]
	for row: Array in rows:
		text("gamefont_small", str(row[0]), Vector2(x, y), "Left", DIM)
		text("gamefont_small", fit_text("gamefont_small", str(row[1]), w - 120 * u), Vector2(x + 120 * u, y), "Left", TEXT)
		y += 22 * u
	y += 8 * u
	y = _paragraph("Its mayor gives houses within its limits to villagers (at each house's Villager page). A city hall "
			+ "put up within its limits makes it an Outpost, once its citizens and villagers are enough for one.",
			Vector2(x, y), w, DIM) + 8 * u
	var names: Array = Array(c.get("citizen_names", []))
	if not names.is_empty():
		y = _paragraph("Citizens: " + ", ".join(names.slice(0, 12)), Vector2(x, y), w, TEXT) + 6 * u
	if not villagers.is_empty():
		var shown := ", ".join(villagers.slice(0, 12))
		if villagers.size() > 12:
			shown += ", and %d more" % (villagers.size() - 12)
		y = _paragraph("Villagers: " + shown, Vector2(x, y), w, TEXT) + 6 * u
	if bool(c.get("is_mayor", false)):
		y += 6 * u
		button(Rect2(x, y, 130 * u, 26 * u), "Name it", "city_rename", _editing == "city_rename")
		if _editing == "city_rename":
			_edit.position = Vector2(x + 136 * u, y)
			_edit.size = Vector2(w - 136 * u, 26 * u)


# A house's Villager page (H11), for its owner: its villager and the Senate,
# or a settlement to declare, or the house to give to a villager.
func _paint_settle(rect: Rect2) -> void:
	var x := rect.position.x
	var y := rect.position.y
	var w := rect.size.x
	var villager := str(detail.get("villager", ""))
	if villager != "":
		_close_form_unless(true)
		text("gamefont_medium", fit_text("gamefont_medium", "%s lives here" % villager, w), Vector2(x, y), "Left", ACCENT)
		y += 26 * u
		var side := str(detail.get("villager_faction", ""))
		if side != "":
			text("gamefont_small", "Of %s" % str(SIDE_NAMES.get(side, side)), Vector2(x, y), "Left", DIM)
			y += 24 * u
		y = _paragraph("Its upkeep is a fifth of a house's, and its deed is given up: it isn't redeeded, moved, given "
				+ "away or lived in. Only the Galactic Senate evicts a villager, on your appeal (one an account a week).",
				Vector2(x, y), w, DIM) + 10 * u
		var appeal := str(detail.get("appeal", ""))
		var cost := int(detail.get("appeal_cost", -1))
		if appeal != "":
			y = _paragraph(appeal, Vector2(x, y), w, ACCENT) + 8 * u
		if cost > 0:
			button(Rect2(x, y, 170 * u, 26 * u), "Pay %s Cr" % _credits(cost), "appeal_pay", false, false, credits >= cost)
			return
		if appeal != "":
			return
		var wait := int(detail.get("appeal_wait", 0))
		if wait > 0 and not _appealing:
			_paragraph("Your account may appeal to the Senate again in %s." % InstallationPanel.duration(wait),
					Vector2(x, y), w, DIM)
			return
		if not _appealing:
			button(Rect2(x, y, 190 * u, 26 * u), "Appeal to the Senate", "appeal_open")
			return
		# The form: a reason, an argument, and File or Cancel.
		text("gamefont_small", "Reason", Vector2(x, y), "Left", DIM)
		y += 20 * u
		_reason.visible = true
		_reason.position = Vector2(x, y)
		_reason.size = Vector2(w, 26 * u)
		y += 32 * u
		text("gamefont_small", "Argument   (%d of 2,000)" % _argument.text.length(), Vector2(x, y), "Left", DIM)
		y += 20 * u
		var arg_h := maxf(60.0 * u, rect.end.y - y - 40 * u)
		_argument.visible = true
		_argument.position = Vector2(x, y)
		_argument.size = Vector2(w, arg_h)
		y += arg_h + 8 * u
		var ready := _reason.text.strip_edges() != "" and _argument.text.strip_edges() != ""
		button(Rect2(x, y, 120 * u, 26 * u), "File appeal", "appeal_send", false, false, ready)
		button(Rect2(x + 126 * u, y, 90 * u, 26 * u), "Cancel", "appeal_cancel")
		return
	_close_form_unless(false)
	var any := false
	if bool(detail.get("may_settle", false)):
		any = true
		text("gamefont_medium", "Declare a settlement", Vector2(x, y), "Left", ACCENT)
		y += 26 * u
		y = _paragraph("With three of your houses within 75 m, this one at its heart. A faction city's villagers are "
				+ "all its side's; a sanctuary takes villagers from every side.", Vector2(x, y), w, DIM) + 8 * u
		var bw := (w - 12 * u) / 3.0
		for i in SETTLEMENT_SIDES.size():
			var id := str(SETTLEMENT_SIDES[i][0])
			var label := "Sure?" if _confirm_declare == id else str(SETTLEMENT_SIDES[i][1])
			button(Rect2(x + (i % 3) * (bw + 6 * u), y + floori(i / 3.0) * 32 * u, bw, 26 * u), label, "declare:" + id,
					_confirm_declare == id)
		y += 74 * u
	if bool(detail.get("may_house_villager", false)):
		any = true
		text("gamefont_medium", "Give it to a villager", Vector2(x, y), "Left", ACCENT)
		y += 26 * u
		y = _paragraph("One of your city's side moves in and stands inside: a fifth of a citizen, for a fifth of its "
				+ "upkeep. Its deed is given up, and only the Galactic Senate evicts them.", Vector2(x, y), w, DIM) + 8 * u
		button(Rect2(x, y, 170 * u, 26 * u), "Sure?" if _confirm_villager else "Give to a villager", "villager_house",
				_confirm_villager)
		y += 34 * u
	if not any:
		_paragraph("A Politician declares a settlement at one of three of their houses within 75 m of each other. "
				+ "Its mayor gives houses within its limits (but their own home) to villagers here.",
				Vector2(x, y), w, DIM)


# Hides the appeal's form unless it belongs (its house still has a villager).
func _close_form_unless(keep: bool) -> void:
	if not keep and _appealing:
		_close_appeal()


# A tab's label: a list's with its count.
func _tab_label(l: String) -> String:
	var label: String = LIST_TITLES[l]
	if bool(detail.get("factory", false)) and FACTORY_TITLES.has(l):
		label = FACTORY_TITLES[l]
	if LIST_ADD.has(l):
		label = "%s (%d)" % [label, (detail.get(l, []) as Array).size()]
	return label


# A city hall's page: _list's.
func _paint_city_page(rect: Rect2) -> void:
	match _list:
		"treasury":
			_paint_treasury(rect)
		"election":
			_paint_election(rect)
		"militia":
			_paint_militia(rect)
		"zoning":
			_paint_zoning(rect)
		"specialty":
			_paint_specialty(rect)
		"perks":
			_paint_perks(rect)
		"ledger":
			_paint_ledger(rect)
		_:
			_paint_city(rect)


# A city hall's pages: its tabs', and its Ledger (from the Treasury page) for
# its mayor and militia (after H9).
func _city_page(l: String) -> bool:
	return l in CITY_TABS or (l == "ledger" and _sees_ledger())


func _sees_ledger() -> bool:
	var c: Dictionary = detail.get("city_hall", {})
	return bool(c.get("is_mayor", false)) or bool(c.get("is_militia", false))


# A city's ledger (after H9): what came into its treasury and went out over
# the last 30 days, a line a day for each kind and whose, the newest first;
# the week's totals above. Its mayor's and militia's.
func _paint_ledger(rect: Rect2) -> void:
	var c: Dictionary = detail.get("city_hall", {})
	if c.is_empty():
		return
	var x := rect.position.x
	var y := rect.position.y
	var w := rect.size.x
	text("gamefont_medium", fit_text("gamefont_medium", "%s's ledger" % str(c["name"]), w - 110 * u), Vector2(x, y), "Left", ACCENT)
	button(Rect2(x + w - 104 * u, y - 2 * u, 104 * u, 24 * u), "Treasury", "list:treasury")
	y += 28 * u
	var lines: Array = (c.get("ledger", []) as Array).duplicate()
	lines.reverse()
	var week_in := 0
	var week_out := 0
	for l: Dictionary in lines:
		if int(l["days_ago"]) < 7:
			if int(l["amount"]) > 0:
				week_in += int(l["amount"])
			else:
				week_out -= int(l["amount"])
	text("gamefont_small", "This week", Vector2(x, y), "Left", DIM)
	text("gamefont_small", fit_text("gamefont_small", "+%s Cr in,  -%s Cr out" % [_credits(week_in), _credits(week_out)], w - 120 * u),
			Vector2(x + 120 * u, y), "Left", TEXT)
	y += 28 * u
	if lines.is_empty():
		_paragraph("Nothing in or out yet.", Vector2(x, y), w, DIM)
		return
	var row_h := 22.0 * u
	var rows := maxi(1, int((rect.end.y - 40 * u - y) / (row_h + 2 * u)))
	_ledger_from = clampi(_ledger_from, 0, maxi(0, lines.size() - rows))
	for i in range(_ledger_from, mini(lines.size(), _ledger_from + rows)):
		var l: Dictionary = lines[i]
		var r := Rect2(x, y, w, row_h)
		draw_rect(r, ui(Color(0.1, 0.13, 0.18, 0.4)))
		var days := int(l["days_ago"])
		var when := "Today" if days == 0 else ("Yesterday" if days == 1 else "%d days ago" % days)
		text("gamefont_tiny", when, Vector2(x + 6 * u, y + 4 * u), "Left", DIM)
		var kind := str(LEDGER_KINDS.get(str(l["kind"]), str(l["kind"]).capitalize()))
		text("gamefont_tiny", kind, Vector2(x + 88 * u, y + 4 * u), "Left", TEXT)
		var amount := int(l["amount"])
		var shown := ("+" if amount > 0 else "-") + _credits(absi(amount)) + " Cr"
		text("gamefont_tiny", fit_text("gamefont_tiny", str(l["who"]), w - 270 * u), Vector2(x + 184 * u, y + 4 * u), "Left", TEXT)
		text("gamefont_tiny", shown, Vector2(r.end.x - 8 * u, y + 4 * u), "Right",
				Color(0.55, 0.9, 0.55) if amount > 0 else Color(1.0, 0.6, 0.35))
		y += row_h + 2 * u
	if lines.size() > rows:
		var bw := 80.0 * u
		var by := rect.end.y - 30 * u
		button(Rect2(x, by, bw, 24 * u), "Newer", "ledger_newer", false, false, _ledger_from > 0)
		button(Rect2(x + bw + 6 * u, by, bw, 24 * u), "Older", "ledger_older", false, false, _ledger_from + rows < lines.size())
		text("gamefont_tiny", "%d-%d of %d" % [_ledger_from + 1, mini(lines.size(), _ledger_from + rows), lines.size()],
				Vector2(x + w, by + 5 * u), "Right", DIM)


# A city's race for mayor (H8d): who stands and their votes so far, the
# count's time; citizens vote (and change it), and stand or withdraw.
func _paint_election(rect: Rect2) -> void:
	var c: Dictionary = detail.get("city_hall", {})
	if c.is_empty():
		return
	var x := rect.position.x
	var y := rect.position.y
	var w := rect.size.x
	text("gamefont_medium", fit_text("gamefont_medium", "%s's election" % str(c["name"]), w), Vector2(x, y), "Left", ACCENT)
	y += 28 * u
	if int(c["rank"]) == 0:
		_paragraph("Its first election begins once its first citizens come.", Vector2(x, y), w, DIM)
		return
	text("gamefont_small", "Counted", Vector2(x, y), "Left", DIM)
	text("gamefont_small", "in " + InstallationPanel.duration(int(c.get("term_in", 0))), Vector2(x + 120 * u, y), "Left", TEXT)
	y += 26 * u
	var citizen := bool(c.get("is_citizen", false))
	var mine := str(c.get("my_vote", ""))
	var row_h := 24.0 * u
	var ballot: Array = c.get("ballot", [])
	for i in ballot.size():
		var b: Dictionary = ballot[i]
		var who := str(b["name"])
		var r := Rect2(x, y, w, row_h)
		draw_rect(r, ui(Color(0.1, 0.13, 0.18, 0.4)))
		var label := who + ("   (mayor)" if i == 0 else "")
		text("gamefont_tiny", fit_text("gamefont_tiny", label, w - 190 * u), Vector2(x + 8 * u, y + 5 * u), "Left",
				ACCENT if who == mine else TEXT)
		var votes := int(b["votes"])
		text("gamefont_tiny", "%d vote%s" % [votes, "" if votes == 1 else "s"], Vector2(x + w - 170 * u, y + 5 * u), "Left", DIM)
		if citizen:
			button(Rect2(r.end.x - 70 * u, y + 2 * u, 66 * u, row_h - 4 * u), "Voted" if who == mine else "Vote",
					"vote:" + who, who == mine)
		y += row_h + 2 * u
		if y > rect.end.y - 110 * u:
			break
	y += 8 * u
	if bool(c.get("standing", false)):
		button(Rect2(x, y, 150 * u, 26 * u), "Withdraw", "withdraw")
		y += 34 * u
	elif bool(c.get("may_stand", false)):
		button(Rect2(x, y, 150 * u, 26 * u), "Stand for mayor", "stand")
		y += 34 * u
	var hint := "Citizens vote, and may change their vote until the count. Its mayor stands always; any citizen with the Politician licence may stand. Whoever leads at the count is mayor for the next term (a tie keeps the mayor), and a new race begins."
	if not citizen:
		hint = "Only its citizens vote. " + hint
	_paragraph(hint, Vector2(x, y), w, DIM)


# A city's militia (H8d): the citizens its mayor names, and the visitors it
# or the mayor bans from the city's services (its terminals refuse them).
func _paint_militia(rect: Rect2) -> void:
	var c: Dictionary = detail.get("city_hall", {})
	if c.is_empty():
		return
	var x := rect.position.x
	var y := rect.position.y
	var w := rect.size.x
	var mayor := bool(c.get("is_mayor", false))
	var banning := mayor or bool(c.get("is_militia", false))
	text("gamefont_medium", fit_text("gamefont_medium", "%s's militia" % str(c["name"]), w), Vector2(x, y), "Left", ACCENT)
	y += 28 * u
	y = _city_list(Array(c.get("militia", [])), "Nobody in its militia.", mayor, "militia", Vector2(x, y), w)
	if mayor:
		button(Rect2(x, y, 90 * u, 24 * u), "Add", "militia_add", _editing == "militia")
		if _editing == "militia":
			_edit.position = Vector2(x + 96 * u, y)
			_edit.size = Vector2(w - 96 * u, 24 * u)
		y += 30 * u
	y += 6 * u
	text("gamefont_small", "Banned from its services", Vector2(x, y), "Left", DIM)
	y += 24 * u
	y = _city_list(Array(c.get("bans", [])), "Nobody banned.", banning, "ban", Vector2(x, y), w)
	if banning:
		button(Rect2(x, y, 90 * u, 24 * u), "Ban", "ban_add", _editing == "city_bans")
		if _editing == "city_bans":
			_edit.position = Vector2(x + 96 * u, y)
			_edit.size = Vector2(w - 96 * u, 24 * u)
		y += 30 * u
	_paragraph("Its mayor names citizens to its militia. They and the mayor may ban visitors from the city's services: its bank, clinic, cloning, shuttleport, garage and Sabacc table refuse them.",
			Vector2(x, y + 4 * u), w, DIM)


# A city's zoning (H8e): zoned (the mayor's choice), only its mayor,
# citizens and those on its permit list (by the mayor or militia) put up
# structures within its limits.
func _paint_zoning(rect: Rect2) -> void:
	var c: Dictionary = detail.get("city_hall", {})
	if c.is_empty():
		return
	var x := rect.position.x
	var y := rect.position.y
	var w := rect.size.x
	var mayor := bool(c.get("is_mayor", false))
	var permitting := mayor or bool(c.get("is_militia", false))
	var zoned := bool(c.get("zoned", false))
	text("gamefont_medium", fit_text("gamefont_medium", "%s's zoning" % str(c["name"]), w), Vector2(x, y), "Left", ACCENT)
	y += 28 * u
	text("gamefont_small", "Zoned", Vector2(x, y), "Left", DIM)
	text("gamefont_small", "Yes" if zoned else "No", Vector2(x + 120 * u, y), "Left", ACCENT if zoned else TEXT)
	if mayor:
		button(Rect2(x + w - 130 * u, y - 2 * u, 130 * u, 24 * u), "Unzone it" if zoned else "Zone it", "city_zoning")
	y += 26 * u
	text("gamefont_small", "You", Vector2(x, y), "Left", DIM)
	var may := bool(c.get("may_build", true))
	text("gamefont_small", "may build here" if may else "may not build here", Vector2(x + 120 * u, y), "Left", TEXT if may else ACCENT)
	y += 32 * u
	text("gamefont_small", "Permits", Vector2(x, y), "Left", DIM)
	y += 24 * u
	y = _city_list(Array(c.get("permits", [])), "Nobody holds a permit.", permitting, "permit", Vector2(x, y), w)
	if permitting:
		button(Rect2(x, y, 90 * u, 24 * u), "Permit", "permit_add", _editing == "city_permits")
		if _editing == "city_permits":
			_edit.position = Vector2(x + 96 * u, y)
			_edit.size = Vector2(w - 96 * u, 24 * u)
		y += 30 * u
	_paragraph("Zoned, only its mayor, its citizens and those on its permit list put up structures within its limits; what stands already stays. The mayor zones it; the mayor and militia give permits.",
			Vector2(x, y + 4 * u), w, DIM)


# A specialization's name by id ("" for none).
func _specialization_name(c: Dictionary, id: String) -> String:
	if id == "":
		return ""
	for s: Dictionary in c.get("specializations", []):
		if str(s["id"]) == id:
			return str(s["name"])
	return id


# A city's specialization (H8f): what it is, and what there is; its mayor
# chooses one whose Politician perk they know (from its rank, one at a
# time, changed again after a cooldown), or gives it up.
# A city's perks (H12): what its mayor gives those whose standing with the
# city (earned at its City Quest Terminals) meets a tier.
func _paint_perks(rect: Rect2) -> void:
	var c: Dictionary = detail.get("city_hall", {})
	if c.is_empty():
		return
	var x := rect.position.x
	var y := rect.position.y
	var w := rect.size.x
	var mayor := bool(c.get("is_mayor", false))
	text("gamefont_medium", fit_text("gamefont_medium", "%s's perks" % str(c["name"]), w), Vector2(x, y), "Left", ACCENT)
	y += 28 * u
	var mine := clampi(int(c.get("my_standing", 2)), 0, STANDING_NAMES.size() - 1)
	text("gamefont_small", "Your standing", Vector2(x, y), "Left", DIM)
	text("gamefont_small", STANDING_NAMES[mine], Vector2(x + 140 * u, y), "Left", ACCENT)
	y += 30 * u
	for perk: Array in CITY_PERKS:
		var tier := int(c.get("perk_" + str(perk[0]), 0))
		var r := Rect2(x, y, w, (56 if mayor else 34) * u)
		draw_rect(r, ui(Color(0.1, 0.13, 0.18, 0.4)))
		text("gamefont_tiny", fit_text("gamefont_tiny", str(perk[1]), w - 16 * u), Vector2(x + 8 * u, y + 3 * u), "Left", TEXT)
		var given := "Nobody" if tier == 0 else "%s or better" % STANDING_NAMES[clampi(tier, 0, 6)]
		var yours := tier != 0 and mine >= tier
		text("gamefont_tiny", fit_text("gamefont_tiny", given + ("  (you)" if yours else ""), w - 16 * u),
				Vector2(x + 8 * u, y + 17 * u), "Left", ACCENT if yours else DIM)
		if mayor:
			var bw := (w - 16 * u - 4 * u * (PERK_TIERS.size() - 1)) / float(PERK_TIERS.size())
			for i in PERK_TIERS.size():
				var t: Array = PERK_TIERS[i]
				button(Rect2(x + 8 * u + i * (bw + 4 * u), y + 32 * u, bw, 20 * u), str(t[1]),
						"perk:%s:%d" % [str(perk[0]), int(t[0])], int(t[0]) == tier)
		y += r.size.y + 4 * u
	_paragraph("Standing with the city comes from its citizens' quests at its City Quest Terminals, and from its battles. Its mayor chooses who each perk is for; what it waives is the city's own income.",
			Vector2(x, y + 4 * u), w, DIM)


func _paint_specialty(rect: Rect2) -> void:
	var c: Dictionary = detail.get("city_hall", {})
	if c.is_empty():
		return
	var x := rect.position.x
	var y := rect.position.y
	var w := rect.size.x
	var mayor := bool(c.get("is_mayor", false))
	var current := str(c.get("specialization", ""))
	var need := int(c.get("specialization_rank", 0))
	var ranked := int(c["rank"]) >= need and int(c["rank"]) > 0
	var wait := int(c.get("specialize_in", 0))
	text("gamefont_medium", fit_text("gamefont_medium", "%s's specialty" % str(c["name"]), w), Vector2(x, y), "Left", ACCENT)
	y += 28 * u
	var giving_up := mayor and current != ""
	text("gamefont_small", "Now", Vector2(x, y), "Left", DIM)
	text("gamefont_small", fit_text("gamefont_small", _specialization_name(c, current) if current != "" else "None",
			w - (210 if giving_up else 100) * u), Vector2(x + 90 * u, y), "Left", ACCENT if current != "" else TEXT)
	if giving_up:
		button(Rect2(x + w - 110 * u, y - 2 * u, 110 * u, 24 * u), "Give it up", "specialize:")
	y += 26 * u
	var note := "Each works within its limits, and adds to its upkeep."
	if not ranked:
		note = "It takes a specialization from rank %d." % need
	elif wait > 0:
		note = "It can change again in %s." % InstallationPanel.duration(wait)
	text("gamefont_tiny", fit_text("gamefont_tiny", note, w), Vector2(x, y), "Left", DIM)
	y += 20 * u
	var row_h := 31.0 * u
	for s: Dictionary in c.get("specializations", []):
		var id := str(s["id"])
		var known := bool(s.get("known", false))
		var r := Rect2(x, y, w, row_h)
		draw_rect(r, ui(Color(0.1, 0.13, 0.18, 0.4)))
		var choosing := mayor and known and id != current and ranked and wait == 0
		var tw := w - (90 if choosing else 16) * u
		var label := "%s   +%s Cr a week" % [str(s["name"]), _credits(int(s["upkeep"]))]
		text("gamefont_tiny", fit_text("gamefont_tiny", label, tw), Vector2(x + 8 * u, y + 3 * u), "Left",
				ACCENT if id == current else (TEXT if known else DIM))
		text("gamefont_tiny", fit_text("gamefont_tiny", str(s["effect"]), tw), Vector2(x + 8 * u, y + 16 * u), "Left", DIM)
		if choosing:
			button(Rect2(r.end.x - 76 * u, y + 4 * u, 72 * u, row_h - 8 * u), "Choose", "specialize:" + id)
		y += row_h + 2 * u
		if y > rect.end.y - row_h:
			break
	if y < rect.end.y - 14 * u:
		text("gamefont_tiny", fit_text("gamefont_tiny", "Brighter: the Politician perks its mayor knows.", w), Vector2(x, y + 4 * u),
				"Left", DIM)


# The latest CITY_LIST_ROWS of a Militia page list, each with Remove for
# those who may change it (ids "<kind>_remove:<name>"); where the next goes.
func _city_list(names: Array, empty: String, may_change: bool, kind: String, at: Vector2, w: float) -> float:
	var y := at.y
	var row_h := 24.0 * u
	if names.is_empty():
		text("gamefont_tiny", empty, Vector2(at.x, y + 4 * u), "Left", DIM)
		return y + row_h + 4 * u
	var shown := names.slice(maxi(0, names.size() - CITY_LIST_ROWS))
	for who: Variant in shown:
		var r := Rect2(at.x, y, w, row_h)
		draw_rect(r, ui(Color(0.1, 0.13, 0.18, 0.4)))
		text("gamefont_tiny", str(who), Vector2(r.position.x + 8 * u, y + 5 * u), "Left", TEXT)
		if may_change:
			button(Rect2(r.end.x - 70 * u, y + 2 * u, 66 * u, row_h - 4 * u), "Remove", "%s_remove:%s" % [kind, str(who)])
		y += row_h + 2 * u
	if names.size() > shown.size():
		text("gamefont_tiny", "and %d earlier" % (names.size() - shown.size()), Vector2(at.x, y + 2 * u), "Left", DIM)
		y += 20 * u
	return y + 4 * u


# A city's treasury (H8c): its balance and what comes out of it each week,
# its taxes and registration (the mayor's to set), and deposits from anyone.
func _paint_treasury(rect: Rect2) -> void:
	var c: Dictionary = detail.get("city_hall", {})
	if c.is_empty():
		return
	var x := rect.position.x
	var y := rect.position.y
	var w := rect.size.x
	var mayor := bool(c.get("is_mayor", false))
	var balance := int(c.get("treasury", 0))
	var upkeep := int(c.get("weekly_upkeep", 0))
	var ledger := _sees_ledger()
	text("gamefont_medium", fit_text("gamefont_medium", "%s's treasury" % str(c["name"]), w - (110 * u if ledger else 0.0)),
			Vector2(x, y), "Left", ACCENT)
	if ledger:
		button(Rect2(x + w - 104 * u, y - 2 * u, 104 * u, 24 * u), "Ledger", "list:ledger")
	y += 28 * u
	var lasts := ""
	if upkeep > 0:
		var weeks := float(balance) / float(upkeep)
		lasts = "   (%s)" % ("short: its buildings decay" if balance <= 0 else "%.1f weeks" % weeks if weeks < 52.0 else "over a year")
	var rows := [["Balance", "%s Cr" % _credits(balance)], ["Upkeep", "%s Cr a week%s" % [_credits(upkeep), lasts]]]
	for row: Array in rows:
		text("gamefont_small", str(row[0]), Vector2(x, y), "Left", DIM)
		text("gamefont_small", fit_text("gamefont_small", str(row[1]), w - 120 * u), Vector2(x + 120 * u, y), "Left",
				Color(1.0, 0.6, 0.35) if str(row[0]) == "Upkeep" and upkeep > balance else TEXT)
		y += 22 * u
	y += 6 * u
	var set_w := 56.0 * u
	for tax: Array in TAXES:
		var value := int(c.get(str(tax[0]) + ("_fee" if tax[0] == "travel" else "_tax"), 0))
		text("gamefont_small", str(tax[1]), Vector2(x, y), "Left", DIM)
		var shown := "None" if value == 0 else (_credits(value) if str(tax[2]).begins_with(" Cr") else str(value)) + str(tax[2])
		text("gamefont_small", fit_text("gamefont_small", shown, w - 120 * u - (set_w + 6 * u if mayor else 0.0)),
				Vector2(x + 120 * u, y), "Left", TEXT)
		if mayor:
			var editing_this := _editing == "tax:" + str(tax[0])
			button(Rect2(x + w - set_w, y - 3 * u, set_w, 22 * u), "Set", "tax:" + str(tax[0]), editing_this)
			if editing_this:
				_edit.position = Vector2(x + 120 * u, y - 3 * u)
				_edit.size = Vector2(w - 126 * u - set_w, 22 * u)
		y += 24 * u
	var registered := bool(c.get("registered", false))
	text("gamefont_small", "Registered", Vector2(x, y), "Left", DIM)
	text("gamefont_small", "Yes: on the planetary map" if registered else "No", Vector2(x + 120 * u, y), "Left", TEXT)
	if mayor:
		button(Rect2(x + w - 110 * u, y - 3 * u, 110 * u, 22 * u), "Unregister" if registered else "Register",
				"city_register", false, false, int(c["rank"]) > 0)
	y += 32 * u
	# Deposits: anyone's.
	text("gamefont_small", "Deposit   (you carry %s Cr)" % _credits(credits), Vector2(x, y), "Left", DIM)
	y += 22 * u
	var bw := (w - 12 * u) / 3.0
	var amounts := [1000, 10000, 100000]
	for i in amounts.size():
		button(Rect2(x + i * (bw + 6 * u), y, bw, 26 * u), _credits(amounts[i]), "deposit:%d" % amounts[i],
				false, false, credits > 0)
	y += 34 * u
	var hint := "Anyone may deposit; nothing comes out but upkeep. The city's own upkeep and its civic buildings' are paid from here: short, they decay until it can pay for their repairs."
	if mayor:
		hint += " Its taxes pay in: income tax from each citizen each week, property tax with its homes' upkeep, sales tax at its vendors, and the travel fee."
	_paragraph(hint, Vector2(x, y), w, DIM)


# Small text wrapped to `width`, from `at` down (feedback_text grows up from
# its last line); where the next line goes.
func _paragraph(value: String, at: Vector2, width: float, color: Color) -> float:
	var lh: float = art.line_height("gamefont_tiny", u) + 2.0 * u
	var y := at.y
	for line: String in wrap_lines("gamefont_tiny", value, width):
		text("gamefont_tiny", line, Vector2(at.x, y), "Left", color)
		y += lh
	return y


func _on_click(id: String, _at: Vector2) -> void:
	if id != "redeed":
		_confirm_redeed = false
	if id != "gm_pack_up":
		_confirm_pack_up = false
	if not id.begins_with("declare:"):
		_confirm_declare = ""
	if id != "villager_house":
		_confirm_villager = false
	if id.begins_with("list:") and id != "list:settle":
		_close_appeal()
	if id == "close":
		closed.emit()
	elif id == "move":
		move_requested.emit(structure_id)
	elif id == "gm_pack_up":
		if _confirm_pack_up:
			_confirm_pack_up = false
			_ask(GM_PACK_UP)
		else:
			_confirm_pack_up = true
			feedback = "Its deed, decor and storage back to its owner (a world one's just gone): press again to pack it up."
	elif id.begins_with("declare:"):
		var side := id.substr(8)
		if _confirm_declare == side:
			_confirm_declare = ""
			_ask(SETTLEMENT_DECLARE, side)
		else:
			_confirm_declare = side
			feedback = "A settlement here, %s: press again to declare it." % str(SIDE_NAMES.get(side, side)) \
					if side == "sanctuary" else "A faction city of %s here: press again to declare it." % str(SIDE_NAMES.get(side, side))
	elif id == "villager_house":
		if _confirm_villager:
			_confirm_villager = false
			_ask(VILLAGER_HOUSE)
		else:
			_confirm_villager = true
			feedback = "Its deed is given up for good (only the Senate evicts a villager): press again to give it."
	elif id == "appeal_open":
		_appealing = true
		_reason.text = ""
		_argument.text = ""
		_reason.grab_focus()
	elif id == "appeal_cancel":
		_close_appeal()
	elif id == "appeal_send":
		var reason := _reason.text.strip_edges()
		var argument := _argument.text.strip_edges()
		if reason != "" and argument != "":
			_ask(SENATE_APPEAL, reason, 0, argument)
			_close_appeal()
	elif id == "appeal_pay":
		_ask(APPEAL_PAY, "", int(detail.get("appeal_cost", 0)))
	elif id.begins_with("inst:"):
		var ask := _panel.click(id, detail)
		if not ask.is_empty():
			_ask(int(ask[0]), str(ask[1]), int(ask[2]))
	elif id.begins_with("pay:"):
		_ask(PAY, "", int(id.substr(4)))
	elif id == "privacy":
		_ask(SET_PRIVATE if bool(detail.get("is_public", false)) else SET_PUBLIC)
	elif id == "decorate":
		decorate_requested.emit(structure_id)
	elif id == "rename":
		_start_editing("rename", "Its sign (blank: its kind), then Enter", str(detail.get("name", "")))
	elif id == "residence":
		_ask(RESIDENCE)
	elif id == "ledger_newer":
		_ledger_from = maxi(0, _ledger_from - 8)
	elif id == "ledger_older":
		_ledger_from += 8
	elif id.begins_with("vote:"):
		_ask(CITY_VOTE, id.substr(5))
	elif id == "stand" or id == "withdraw":
		_ask(CITY_STAND, "", 1 if id == "stand" else 0)
	elif id == "militia_add":
		_start_editing("militia", "A citizen's name, then Enter")
	elif id == "ban_add":
		_start_editing("city_bans", "A visitor's name, then Enter")
	elif id.begins_with("militia_remove:"):
		_ask(CITY_MILITIA_REMOVE, id.substr(15))
	elif id.begins_with("ban_remove:"):
		_ask(CITY_BAN_REMOVE, id.substr(11))
	elif id.begins_with("specialize:"):
		_ask(CITY_SPECIALIZE, id.substr(11))
	elif id.begins_with("perk:"):
		var parts := id.split(":")
		_ask(CITY_PERK, parts[1], int(parts[2]))
	elif id == "city_zoning":
		_ask(CITY_ZONING, "", 0 if bool((detail.get("city_hall", {}) as Dictionary).get("zoned", false)) else 1)
	elif id == "permit_add":
		_start_editing("city_permits", "A player's name, then Enter")
	elif id.begins_with("permit_remove:"):
		_ask(CITY_PERMIT_REMOVE, id.substr(14))
	elif id.begins_with("deposit:"):
		_ask(CITY_DEPOSIT, "", int(id.substr(8)))
	elif id.begins_with("tax:"):
		for tax: Array in TAXES:
			if "tax:" + str(tax[0]) == id:
				_start_editing(id, "%s: a number (%s), then Enter" % [str(tax[1]), str(tax[2]).strip_edges()])
	elif id == "city_register":
		_ask(CITY_REGISTER, "", 0 if bool((detail.get("city_hall", {}) as Dictionary).get("registered", false)) else 1)
	elif id == "city_rename":
		_start_editing("city_rename", "The city's name, then Enter", str((detail.get("city_hall", {}) as Dictionary).get("name", "")))
	elif id == "transfer":
		_start_editing("transfer", "Give it to (a player's name), then Enter")
	elif id == "redeed":
		if _confirm_redeed:
			_confirm_redeed = false
			_ask(REDEED)
		else:
			_confirm_redeed = true
			feedback = "Back to its deed, its pool to your credits: press again to redeed it."
	elif id.begins_with("list:"):
		_list = id.substr(5)
		_scroll = 0
		if LIST_ADD.has(_editing) or _editing.begins_with("tax:") or _editing in ["city_rename", "militia", "city_bans", "city_permits"]:
			_stop_editing()
	elif id == "add":
		_start_editing(_list, "A player's name, then Enter")
	elif id.begins_with("remove:"):
		_ask(int(LIST_REMOVE[_list]), id.substr(7))
