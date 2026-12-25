# Checks for the Sabacc screen (game/ui/sabacc_screen.gd), fed SabaccSync
# states as SwbfoClient.get_sabacc() gives them:
# 1. At the table: the side deck and your cards (from the catalog's
#    sabacc_card items), building the deck, the stake, the house, a player
#    waiting, a practice hand.
# 2. In a match: both boards and totals, your hand, playing a flip card as
#    minus, standing; a set's end.
# 3. The cards' finer copies (Silvered, Gilded, Prismatic: grades 1-3) in
#    the catalog, and shining at the table and in the match.
# 4. Emblems (docs/SABACC.md, Emblems): the catalog's, a card with emblem
#    slots as its own tile and "#<item id>" in the deck, its pips, and the
#    stamp as an emblem card is played.
# Pass a path prefix as the first user argument to save screenshots
# (<prefix>_table.png, <prefix>_match.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const SabaccScreen = preload("res://ui/sabacc_screen.gd")
const ItemTooltip = preload("res://ui/item_tooltip.gd")

var _screen: SabaccScreen
var _asked: Array = []
var _shot := ""
var _frames := 0


func _card(kind: String, value: int, counted: int, from_hand := false, grade := 0, emblems: Array = []) -> Dictionary:
	var label := str(value)
	var choices := 1
	match kind:
		"plus": label = "+%d" % value
		"minus": label = "-%d" % value
		"flip":
			label = "±%d" % value
			choices = 2
		"double": label = "D"
		"tiebreaker":
			label = "±1T"
			choices = 2
		"variable":
			label = "1±2"
			choices = 4
	return {"kind": kind, "value": value, "counted": counted, "from_hand": from_hand, "grade": grade, "label": label,
			"choices": choices, "emblems": emblems}


func _key(code: int, pressed := true, echo := false, ctrl := false) -> InputEventKey:
	var e := InputEventKey.new()
	e.physical_keycode = code as Key
	e.keycode = code as Key
	e.pressed = pressed
	e.echo = echo
	e.ctrl_pressed = ctrl
	return e


# The keyboard (bug report 237): Space ends the turn, Enter stands, 1-4 play your
# hand's cards left to right; a flip card is chosen first, then 1-2 pick its sign.
func _check_keys() -> void:
	var base: Dictionary = _screen.state.duplicate(true)
	var n := _asked.size()
	_screen._selected = -1
	assert(not _screen.handle_key(_key(KEY_A)), "an unrelated key isn't the table's")
	# Space: End Turn. Enter and keypad Enter: Stand.
	assert(_screen.handle_key(_key(KEY_SPACE)) and _asked[-1] == [21, "", 0, 0], "%s" % [_asked[-1]])
	assert(_screen.handle_key(_key(KEY_ENTER)) and _asked[-1] == [22, "", 0, 0], "%s" % [_asked[-1]])
	assert(_screen.handle_key(_key(KEY_KP_ENTER)) and _asked[-1] == [22, "", 0, 0])
	assert(_asked.size() == n + 3)
	# 1-4: the hand is a flip card, -2, a Double, +2. A plain card plays at once
	# (PLAY: the hand slot, its choice 0), as a click on it and on Play Card does.
	assert(_screen.handle_key(_key(KEY_2)) and _asked[-1] == [20, "", 1, 0], "%s" % [_asked[-1]])
	assert(_screen.handle_key(_key(KEY_3)) and _asked[-1] == [20, "", 2, 0], "%s" % [_asked[-1]])
	assert(_screen.handle_key(_key(KEY_4)) and _asked[-1] == [20, "", 3, 0], "%s" % [_asked[-1]])
	assert(_screen.handle_key(_key(KEY_KP_2)) and _asked[-1] == [20, "", 1, 0], "keypad 2")
	assert(_screen._selected == -1)
	n = _asked.size()
	# (A plain card clicked on first is still played by its key, not put back.)
	_screen._on_click("hand:1", Vector2.ZERO)
	assert(_screen.handle_key(_key(KEY_2)) and _asked[-1] == [20, "", 1, 0] and _asked.size() == n + 1)
	n = _asked.size()
	# A flip card is only chosen, as a click on it: its choices open and nothing is sent.
	assert(_screen.handle_key(_key(KEY_1)) and _asked.size() == n and _screen._selected == 0 and _screen._choosing())
	# Now 1 and 2 are the + and - buttons, each playing the card that way.
	assert(_screen.handle_key(_key(KEY_2)) and _asked[-1] == [20, "", 0, 1], "%s" % [_asked[-1]])  # as -3
	assert(_screen._selected == -1 and not _screen._choosing())
	assert(_screen.handle_key(_key(KEY_1)) and _screen.handle_key(_key(KEY_1)) and _asked[-1] == [20, "", 0, 0])  # as +3
	# Past the choices (3 and 4 on a two-way flip) nothing; Backspace puts the card back.
	n = _asked.size()
	assert(_screen.handle_key(_key(KEY_1)) and _screen.handle_key(_key(KEY_3)) and _asked.size() == n and _screen._selected == 0)
	assert(_screen.handle_key(_key(KEY_BACKSPACE)) and _screen._selected == -1 and _asked.size() == n)
	assert(not _screen.handle_key(_key(KEY_BACKSPACE)), "Backspace is only the table's with a choice open")
	# A held key (echo) and a key let go do nothing, and are still the table's.
	assert(_screen.handle_key(_key(KEY_SPACE, true, true)) and _screen.handle_key(_key(KEY_SPACE, false))
			and _screen.handle_key(_key(KEY_ENTER, false)) and _screen.handle_key(_key(KEY_2, true, true)))
	assert(_asked.size() == n)
	# With Ctrl (or Alt) held they're someone else's.
	assert(not _screen.handle_key(_key(KEY_SPACE, true, false, true)) and _asked.size() == n)
	# A card played this turn already: the cards' keys do nothing (Space and Enter still work).
	var played := base.duplicate(true)
	played["played"] = true
	_screen.state = played
	assert(_screen.handle_key(_key(KEY_2)) and _asked.size() == n)
	assert(_screen.handle_key(_key(KEY_SPACE)) and _asked[-1] == [21, "", 0, 0])
	n = _asked.size()
	# An empty slot (a hand of two cards): the 3rd and 4th keys do nothing.
	var two := base.duplicate(true)
	(two["hand"] as Array).resize(2)
	_screen.state = two
	assert(_screen.handle_key(_key(KEY_4)) and _screen.handle_key(_key(KEY_3)) and _asked.size() == n)
	# Not your turn (theirs, or a set over): the table keeps Space and 1-4 and sends
	# nothing; Enter isn't claimed, so it's the chat's.
	for other: Array in [[{"turn": 1}], [{"phase": 1}], [{"phase": 2}]]:
		var waiting := base.duplicate(true)
		for k: String in (other[0] as Dictionary):
			waiting[k] = other[0][k]
		_screen.state = waiting
		assert(_screen.handle_key(_key(KEY_SPACE)) and _screen.handle_key(_key(KEY_1)) and _screen.handle_key(_key(KEY_2)))
		assert(not _screen.handle_key(_key(KEY_ENTER)) and not _screen.handle_key(_key(KEY_KP_ENTER)))
		assert(_asked.size() == n, "%s: %s" % [other, _asked.slice(n)])
	# At the table (no match) and hidden: likewise nothing sent; hidden, not claimed at all.
	_screen.state = {"table": "Sabacc Table", "deck": PackedStringArray(), "seekers": [], "seeking": 0, "note": "",
			"game": 0, "stakes": [20, 40, 100, 200]}
	assert(_screen.handle_key(_key(KEY_SPACE)) and _screen.handle_key(_key(KEY_1)) and not _screen.handle_key(_key(KEY_ENTER)))
	assert(_asked.size() == n)
	_screen.state = base
	_screen.visible = false
	assert(not _screen.handle_key(_key(KEY_SPACE)) and not _screen.handle_key(_key(KEY_ENTER)) and not _screen.handle_key(_key(KEY_1)))
	assert(_asked.size() == n)
	_screen.visible = true
	# As the focused screen's input: Space and Enter are consumed on your turn; off it,
	# Space is, Enter isn't (it falls through to the chat).
	root.push_input(_key(KEY_A))  # (clears the viewport's "handled")
	assert(not root.is_input_handled())
	_screen._gui_input(_key(KEY_SPACE))
	assert(root.is_input_handled() and _asked[-1] == [21, "", 0, 0])
	root.push_input(_key(KEY_A))
	_screen._gui_input(_key(KEY_ENTER))
	assert(root.is_input_handled() and _asked[-1] == [22, "", 0, 0])
	var theirs := base.duplicate(true)
	theirs["turn"] = 1
	_screen.state = theirs
	n = _asked.size()
	root.push_input(_key(KEY_A))
	_screen._gui_input(_key(KEY_ENTER))
	assert(not root.is_input_handled() and _asked.size() == n, "Enter off your turn is left alone")
	root.push_input(_key(KEY_A))
	_screen._gui_input(_key(KEY_3))
	assert(root.is_input_handled() and _asked.size() == n)
	_screen.state = base
	_screen._selected = -1


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	var db := OS.get_user_data_dir().path_join("sabacc_screen_test.sqlite")
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(db + suffix):
			DirAccess.remove_absolute(db + suffix)
	assert(store.open(db) == OK)
	assert(store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK, store.get_last_error())
	var catalog: Array = store.get_catalog()
	var cards := catalog.filter(func(d: Dictionary) -> bool: return str(d.get("kind", "")) == "sabacc_card")
	assert(cards.size() == 27 * 4, "expected 27 Sabacc cards and their 3 finer copies each, got %d" % cards.size())
	var double: Dictionary = cards.filter(func(d: Dictionary) -> bool: return str(d["id"]) == "sabacc_double")[0]
	assert(str(double["card"]) == "double" and str(double["card_label"]) == "D" and int(double["grade"]) == 0)
	# (One quartermaster sells each card: docs/BLUEPRINT_SOURCES.md.)
	assert((double["offers"] as Array).size() == 1 and str(double["offers"][0]["town"]) != "")
	var prismatic: Dictionary = cards.filter(func(d: Dictionary) -> bool: return str(d["id"]) == "sabacc_double_prismatic")[0]
	assert(str(prismatic["card"]) == "double" and int(prismatic["grade"]) == 3 and (prismatic.get("offers", []) as Array).is_empty())
	var client: Object = ClassDB.instantiate("SwbfoClient")
	var empty: Dictionary = client.get_sabacc()
	assert(int(empty["game"]) == 0 and str(empty["table"]) == "" and (empty["stakes"] as Array).size() == 4)

	_screen = SabaccScreen.new(art)
	_screen.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(_screen)
	_screen.service_requested.connect(func(action: int, id: String, amount: int, item_id: int) -> void:
		_asked.append([action, id, amount, item_id]))
	_screen.catalog = catalog
	_screen.inventory = []
	for id in ["sabacc_plus_1", "sabacc_plus_2", "sabacc_plus_3", "sabacc_minus_1", "sabacc_minus_2",
			"sabacc_minus_3", "sabacc_minus_3", "sabacc_flip_4", "sabacc_double", "sabacc_tiebreaker",
			"sabacc_plus_3_silvered", "sabacc_flip_4_gilded", "sabacc_double_prismatic"]:
		_screen.inventory.append({"def_id": id, "quantity": 1})
	_screen.state = {"table": "Sabacc Table", "deck": PackedStringArray(["sabacc_plus_1", "sabacc_plus_2",
			"sabacc_minus_1", "sabacc_minus_3", "sabacc_plus_3_silvered", "sabacc_flip_4_gilded", "sabacc_double_prismatic"]), "seekers": [{"entity": 7, "name": "Mark", "stake": 40}],
			"seeking": 0, "note": "", "game": 0, "stakes": [20, 40, 100, 200]}
	_screen.open_table("Sabacc Table")
	assert(_asked == [[14, "", 0, 0]], "asked: %s" % [_asked])  # sat down
	# Building the deck: a card in, a card out.
	_screen._on_click("in:sabacc_flip_4", Vector2.ZERO)
	var shining := "sabacc_plus_3_silvered,sabacc_flip_4_gilded,sabacc_double_prismatic"
	assert(_asked[-1] == [15, "sabacc_plus_1,sabacc_plus_2,sabacc_minus_1,sabacc_minus_3,%s,sabacc_flip_4" % shining, 0, 0],
			"%s" % [_asked[-1]])
	_screen._on_click("out:0", Vector2.ZERO)
	assert(_asked[-1] == [15, "sabacc_plus_2,sabacc_minus_1,sabacc_minus_3," + shining, 0, 0], "%s" % [_asked[-1]])
	var owned: Dictionary = _screen._owned()
	assert(int(owned["sabacc_minus_3"]) == 2 and owned.size() == 12)
	# A card's finer copies sort after it.
	assert(_screen._card_order("sabacc_plus_3") < _screen._card_order("sabacc_plus_3_silvered"))
	assert(_screen._card_order("sabacc_plus_3_silvered") < _screen._card_order("sabacc_plus_4"))
	# The stake, the house, a player, practice.
	_screen._on_click("stake:1", Vector2.ZERO)
	_screen._on_click("house", Vector2.ZERO)
	assert(_asked[-1] == [16, "", 40, 0])
	_screen._on_click("join:7", Vector2.ZERO)
	assert(_asked[-1] == [18, "", 0, 7])
	_screen._on_click("practice", Vector2.ZERO)
	assert(_asked[-1] == [16, "", 0, 0])
	_screen._on_click("seek", Vector2.ZERO)
	assert(_asked[-1] == [17, "", 40, 0])
	# Emblems: the catalog's (one per reputation's quartermaster, and the Exalted few).
	var emblems := catalog.filter(func(d: Dictionary) -> bool: return str(d.get("kind", "")) == "sabacc_emblem")
	assert(emblems.size() == 66, "expected 66 emblems, got %d" % emblems.size())
	var crest: Dictionary = emblems.filter(func(d: Dictionary) -> bool: return str(d["id"]) == "emblem_imperial_crest")[0]
	assert(bool(crest["voice"]) and bool(crest["flourish"]) and crest["emblem_color"] is Color and str(crest["reputation"]) == "empire")
	# Not gear (admin report 291: "emblems are miscategorized as chest gear"): none has a gear
	# slot, and its tooltip names no slot and compares with nothing worn.
	for e: Dictionary in emblems:
		assert(str(e["slot"]) == "emblem", "%s has slot %s" % [e["id"], e["slot"]])
	var tip_lines: Array = ItemTooltip.build_lines(crest, {}, null)
	assert(str(tip_lines[0]["text"]) == "Sabacc Emblem | Empire", str(tip_lines[0]["text"]))
	for tl: Dictionary in tip_lines:
		assert(not str(tl["text"]).contains("Chest") and not str(tl["text"]).begins_with("Equipped"), str(tl["text"]))
	# A card with emblem slots: its own tile, and "#<item id>" in the deck.
	_screen.inventory.append({"id": 501, "def_id": "sabacc_plus_4", "quantity": 1,
			"color_json": "{\"sockets\":\"2\",\"mods\":\"emblem_mos_eisley\"}"})
	var slotted: Array = _screen._slotted()
	assert(slotted.size() == 1 and int(slotted[0]["slots"]) == 2 and slotted[0]["emblems"] == ["emblem_mos_eisley"], "%s" % [slotted])
	assert(not _screen._owned().has("sabacc_plus_4"))
	_screen._on_click("item:501", Vector2.ZERO)
	assert(str(_asked[-1][1]).ends_with("sabacc_double_prismatic,#501"), "%s" % [_asked[-1]])
	var deck: PackedStringArray = _screen.state["deck"]
	deck.append("#501")
	_screen.state["deck"] = deck
	assert(int(_screen._entry("#501")["slots"]) == 2 and str(_screen._entry("#501")["def_id"]) == "sabacc_plus_4")
	assert(str(_screen._entry("sabacc_plus_1")["def_id"]) == "sabacc_plus_1")


func _process(_delta: float) -> bool:
	if _screen == null:
		quit(1)  # (setup failed: see the error above)
		return true
	_frames += 1
	if _frames == 3:
		if _shot != "":
			root.get_texture().get_image().save_png(_shot + "_table.png")
		# A match: your turn, on 16 with a flip card in hand.
		_screen.state = {"table": "Sabacc Table", "deck": PackedStringArray(), "seekers": [], "seeking": 0, "note": "",
				"game": 3, "house": true, "practice": false, "stake": 100, "opponent": "The House", "you": 0,
				"turn": 0, "phase": 0, "set_number": 2, "sets_to_win": 3, "set_end": 0, "set_winner": -1,
				"winner": -1, "played": false,
				"boards": [[_card("table", 7, 7), _card("table", 5, 5), _card("plus", 4, 4, true, 1)],
						[_card("table", 9, 9), _card("table", 12, 12), _card("flip", 3, -3, true), _card("table", 2, 2)]],
				"totals": [16, 20], "standing": [false, true], "tiebreaker": [false, false], "sets": [1, 0],
				"hand": [_card("flip", 3, 0, true, 2), _card("minus", 2, 0, true), _card("double", 0, 0, true, 3),
						_card("plus", 2, 0, true, 0, ["emblem_imperial_crest", "emblem_mos_eisley"])],
				"their_hand": 2, "turn_left": 0.0, "payout": 0, "stakes": [20, 40, 100, 200]}
	if _frames == 4:
		_check_keys()
	if _frames == 5:
		_screen._on_click("hand:0", Vector2.ZERO)
		_screen._on_click("choice:1", Vector2.ZERO)
		_screen._on_click("play", Vector2.ZERO)
		assert(_asked[-1] == [20, "", 0, 1], "%s" % [_asked[-1]])  # the ±3 as -3
		_screen._on_click("hand:2", Vector2.ZERO)  # (selected, to show it)
	if _frames == 6:
		# An emblem card played: its emblems stamp over it.
		var played: Dictionary = _screen.state.duplicate(true)
		(played["boards"][0] as Array).append(_card("plus", 2, 2, true, 0, ["emblem_imperial_crest", "emblem_mos_eisley"]))
		(played["hand"] as Array).remove_at(3)
		played["totals"] = [18, 20]
		_screen.state = played
	if _frames == 7:
		assert(_screen._stamps.size() == 1 and int(_screen._stamps[0]["side"]) == 0 and int(_screen._stamps[0]["index"]) == 3,
				"%s" % [_screen._stamps])
	if _frames == 8:
		if _shot != "":
			root.get_texture().get_image().save_png(_shot + "_match.png")
		_screen._on_click("stand", Vector2.ZERO)
		assert(_asked[-1] == [22, "", 0, 0])
		# The set's end shows who won it.
		var over: Dictionary = _screen.state.duplicate(true)
		over["phase"] = 1
		over["set_end"] = 2
		over["set_winner"] = 1
		_screen.state = over
		assert(_screen._banner().contains("wins the set") and _screen._banner().contains("bust"))
		over["phase"] = 2
		over["winner"] = 0
		over["payout"] = 205
		_screen.state = over
		assert(_screen._banner() == "You win the match  +205 Cr", _screen._banner())
		_screen.close_table()
		assert(_asked[-1] == [24, "", 0, 0])
		print("sabacc_screen_test: all passed")
		quit(0)
	return false
