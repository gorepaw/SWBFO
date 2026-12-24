# Sabacc at a casino's table (a "gambling" service named "Sabacc Table"), in
# Battlefront II's frame: Knights of the Old Republic II's Pazaak, played to
# 23 (docs/SABACC.md, core/include/swbfo/core/sabacc.h). Neither game's art
# has cards, so these are drawn here in Battlefront's palette: green table
# cards, blue plus cards, red minus cards, split flip cards, gold specials.
# A card's finer copies (its item's grade, docs/SABACC.md) shine: Silvered
# (Standard) with a silver sweep, Gilded (Fine) gold with glints, Prismatic
# (Exceptional) in every colour.
#
# Emblems (docs/SABACC.md, Emblems): a card's emblem slots show as diamonds
# along its foot, each filled one in its emblem's colour (an Exalted one's
# ringed). A card with slots is its own tile in your cards (and "#<item id>"
# in your deck); plain copies stay counted together. As an emblem card is
# played, each of its emblems stamps over it, an Exalted one large, with
# sparks; the table's show for everyone else is the world's (a FieldAction).
#
# Two views: at the table (your side deck of 10 from the cards you own, a
# stake, the house or a player waiting there, a practice hand) and the match
# (both boards, the totals, the sets won, your hand). The server runs it all
# (server_sabacc.cpp); this screen sends your moves and shows its SabaccSync.
#
#   screen.open_table(name)       # then each frame:
#   screen.state = client.get_sabacc(); screen.inventory = [...]; screen.catalog = [...]
#   signal service_requested(action, id, amount, item_id)   # ServiceRequest::sabacc_*
extends "res://ui/bf2_screen.gd"

signal service_requested(action: int, id: String, amount: int, item_id: int)
signal closed

# net::ServiceRequest's Sabacc actions.
const OPEN := 14
const DECK := 15
const HOUSE := 16
const SEEK := 17
const JOIN := 18
const CANCEL := 19
const PLAY := 20
const END_TURN := 21
const STAND := 22
const FORFEIT := 23
const LEAVE := 24

# The keys (handle_key): the number row and the keypad's, left to right in your hand.
const HAND_KEYS := [KEY_1, KEY_2, KEY_3, KEY_4]
const PAD_KEYS := [KEY_KP_1, KEY_KP_2, KEY_KP_3, KEY_KP_4]

const DECK_SIZE := 10
const PHASE_TURN := 0
const PHASE_SET_OVER := 1
const PHASE_MATCH_OVER := 2
const SET_ENDS := ["", "scores", "bust", "nine_cards", "tiebreaker", "push", "forfeit"]

# The cards' colours (Battlefront's HUD blues, reds and golds).
const GREEN := Color(0.16, 0.5, 0.24)
const BLUE := Color(0.16, 0.38, 0.72)
const RED := Color(0.66, 0.16, 0.14)
const GOLD := Color(0.72, 0.56, 0.16)
const BACK := Color(0.13, 0.16, 0.22)
const STEEL := Color(0.55, 0.6, 0.68)
# The finer copies' shines (grade 1 Silvered, 2 Gilded; 3 Prismatic is every hue).
const SILVER := Color(0.86, 0.9, 0.97)
const GILT := Color(1.0, 0.82, 0.36)
const SHINE_PERIOD := 2.6   # s between one sweep across a card and the next
const STAMP_TIME := 1.5     # s an emblem's stamp shows as its card is played

var title := "Sabacc Table"
var state := {}           # SwbfoClient.get_sabacc()
var inventory: Array = []
var catalog: Array = []
var audio: RefCounted = null  # Bf2Audio

var _stake_index := 0
var _selected := -1       # the hand card chosen to play
var _choice := 0          # how it's to be played
var _defs := {}           # card def id -> catalog entry
var _emblem_defs := {}    # emblem def id -> catalog entry
var _stamps: Array = []   # emblem cards just played: {side, index, emblems, t}
var _last := {}           # the state last seen (for its sounds)
var _clock := 0.0


func open_table(table_name: String) -> void:
	title = table_name
	_selected = -1
	_choice = 0
	_last = {}
	visible = true
	if is_inside_tree():
		grab_focus()
	service_requested.emit(OPEN, "", 0, 0)
	queue_redraw()


# Getting up from the table (a match under way is forfeited): the hub
# calls it as it closes the screen.
func close_table() -> void:
	service_requested.emit(LEAVE, "", 0, 0)


func _sound(sound_name: String) -> void:
	if audio != null:
		audio.play_2d(sound_name)


func _process(delta: float) -> void:
	if not visible:
		return
	_clock += delta
	_listen()
	queue_redraw()


# Sounds for what changed since the last state: a card dealt or played, a
# set or the match won or lost.
func _listen() -> void:
	if state.is_empty():
		return
	var game := int(state.get("game", 0))
	if not _last.is_empty() and game != 0 and int(_last.get("game", 0)) == game:
		var you := int(state.get("you", 0))
		var cards_now := 0
		var cards_before := 0
		for p in 2:
			cards_now += (state["boards"][p] as Array).size()
			cards_before += (_last["boards"][p] as Array).size()
		if cards_now > cards_before:
			_sound("com_weap_inf_equip_sm")
		# An emblem card played: its emblems stamp over it.
		for p in 2:
			var board: Array = state["boards"][p]
			if board.size() > (_last["boards"][p] as Array).size() and not board.is_empty():
				var c: Dictionary = board[board.size() - 1]
				var emblems: Array = c.get("emblems", [])
				if bool(c.get("from_hand", false)) and not emblems.is_empty():
					_stamps.append({"side": p, "index": board.size() - 1, "emblems": emblems, "t": _clock})
		var phase := int(state.get("phase", 0))
		if phase != int(_last.get("phase", 0)):
			var winner := int(state.get("winner", -1)) if phase == PHASE_MATCH_OVER else int(state.get("set_winner", -1))
			if phase == PHASE_MATCH_OVER:
				_sound("com_blg_commandpost_capture" if winner == you else "com_blg_commandpost_lost")
			elif phase == PHASE_SET_OVER:
				_sound("com_weap_powerup_pickup" if winner == you else "com_weap_inf_weapon_empty")
		if int(state.get("turn", 0)) != int(_last.get("turn", 0)) or int(state.get("set_number", 0)) != int(_last.get("set_number", 0)):
			_selected = -1
	_last = state.duplicate(true)
	_stamps = _stamps.filter(func(st: Dictionary) -> bool: return _clock - float(st["t"]) < STAMP_TIME)


func _stakes() -> Array:
	var stakes: Array = state.get("stakes", [])
	return stakes if not stakes.is_empty() else [20, 40, 100, 200]


func _stake() -> int:
	return int(_stakes()[clampi(_stake_index, 0, _stakes().size() - 1)])


func _def(id: String) -> Dictionary:
	if _defs.is_empty() or _defs.size() > catalog.size():
		_defs.clear()
		for d: Dictionary in catalog:
			if str(d.get("kind", "")) == "sabacc_card":
				_defs[str(d.get("id", ""))] = d
	return _defs.get(id, {})


func _emblem(id: String) -> Dictionary:
	if _emblem_defs.is_empty() or _emblem_defs.size() > catalog.size():
		_emblem_defs.clear()
		for d: Dictionary in catalog:
			if str(d.get("kind", "")) == "sabacc_emblem":
				_emblem_defs[str(d.get("id", ""))] = d
	return _emblem_defs.get(id, {})


# A card item's emblem slots and the emblems in them (its color_json's
# "sockets" and "mods", as an augment's sockets are kept).
static func _slots_of(item: Dictionary) -> Dictionary:
	var parsed: Variant = JSON.parse_string(str(item.get("color_json", "{}")))
	var d: Dictionary = parsed if parsed is Dictionary else {}
	var mods := Array(str(d.get("mods", "")).split(",", false))
	var n := clampi(maxi(int(str(d.get("sockets", "0"))), mods.size()), 0, 3)
	return {"slots": n, "emblems": mods}


# The plain cards you own (no emblem slots), def id -> how many.
func _owned() -> Dictionary:
	var out := {}
	for item: Dictionary in inventory:
		var id := str(item.get("def_id", ""))
		if not _def(id).is_empty() and int(_slots_of(item)["slots"]) == 0:
			out[id] = int(out.get(id, 0)) + maxi(1, int(item.get("quantity", 1)))
	return out


# The cards you own with emblem slots, each its own: {id, def_id, slots, emblems}.
func _slotted() -> Array:
	var out: Array = []
	for item: Dictionary in inventory:
		var id := str(item.get("def_id", ""))
		if _def(id).is_empty():
			continue
		var slots := _slots_of(item)
		if int(slots["slots"]) > 0:
			out.append({"id": int(item.get("id", 0)), "def_id": id, "slots": slots["slots"], "emblems": slots["emblems"]})
	return out


# A deck entry's card: "#<item id>" a card with slots, else a card id.
func _entry(entry: String) -> Dictionary:
	if entry.begins_with("#"):
		var want := int(entry.substr(1))
		for c: Dictionary in _slotted():
			if int(c["id"]) == want:
				return c
		return {"id": want, "def_id": "", "slots": 0, "emblems": []}
	return {"id": 0, "def_id": entry, "slots": 0, "emblems": []}


func _deck() -> PackedStringArray:
	return state.get("deck", PackedStringArray())


static func _cr(n: int) -> String:
	var digits := str(absi(n))
	var out := ""
	while digits.length() > 3:
		out = "," + digits.right(3) + out
		digits = digits.left(digits.length() - 3)
	return ("-" if n < 0 else "") + digits + out


# --- painting -------------------------------------------------------------

func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := placed(820, 520, Vector2(0, 14))
	text("gamefont_large", title.to_upper(), Vector2(box.get_center().x, box.position.y - 42 * u), "Center", ACCENT)
	draw_rect(box, ui(Color(0.04, 0.05, 0.07, 1.0)))
	frame(box)
	var in_match := int(state.get("game", 0)) != 0
	var over := int(state.get("phase", 0)) == PHASE_MATCH_OVER
	button(Rect2(box.end.x - 150 * u, box.position.y + 12 * u, 132 * u, 28 * u),
			"Forfeit & Leave" if in_match and not over else "Leave Table", "close", false, true)
	if in_match:
		_paint_match(box)
	else:
		_paint_lobby(box)
	var note := str(state.get("note", ""))
	if note != "":
		text("gamefont_small", note, Vector2(box.get_center().x, box.end.y - 30 * u), "Center", ACCENT)


func _paint_lobby(box: Rect2) -> void:
	var x := box.position.x + 22 * u
	var y := box.position.y + 14 * u
	text("gamefont_medium", "Sabacc  -  played to 23", Vector2(x, y), "Left", TEXT)
	text("gamefont_tiny", "A table card each turn; play one of your 4 hand cards; end your turn or stand. Over 23, you bust. " +
			"Exactly -23 counts as 23. First to 3 sets.", Vector2(x, y + 26 * u), "Left", DIM)
	# Your side deck (click a card to take it out) and the cards you own (click to put one in).
	y += 54 * u
	var deck := _deck()
	text("gamefont_small", "Side deck  %d / %d" % [deck.size(), DECK_SIZE], Vector2(x, y), "Left",
			ACCENT if deck.size() == DECK_SIZE else Color(1.0, 0.55, 0.4))
	y += 24 * u
	var card := Vector2(46, 64) * u
	for i in DECK_SIZE:
		var r := Rect2(Vector2(x + i * (card.x + 6 * u), y), card)
		if i < deck.size():
			var entry := _entry(deck[i])
			var def := _def(str(entry["def_id"]))
			_draw_card(r, str(def.get("card", "")), str(def.get("card_label", "?")), _hover == "out:%d" % i, false,
					_grade(def), int(entry["slots"]), entry["emblems"])
			region(r, "out:%d" % i)
		else:
			draw_rect(r, ui(Color(0.08, 0.1, 0.14, 0.9)))
			draw_rect(r, ui(Color(STEEL, 0.4)), false, 1.0 * u)
	y += card.y + 18 * u
	text("gamefont_small", "Your cards", Vector2(x, y), "Left", TEXT)
	text("gamefont_tiny", "Quartermasters across the galaxy sell them, each a few. Shining ones drop from outlaws and troopers.",
			Vector2(x + 110 * u, y + 4 * u), "Left", DIM)
	y += 24 * u
	var owned := _owned()
	var spare := owned.duplicate()
	for id in deck:
		if not id.begins_with("#"):
			spare[id] = int(spare.get(id, 0)) - 1
	# Tiles: each plain card's copies together, then each card with emblem slots.
	var tiles: Array = []
	for id: String in owned.keys():
		tiles.append({"key": "in:" + id, "def_id": id, "left": int(spare.get(id, 0)), "slots": 0, "emblems": []})
	for c: Dictionary in _slotted():
		var key := "#%d" % int(c["id"])
		tiles.append({"key": "item:%d" % int(c["id"]), "def_id": c["def_id"], "left": 0 if key in deck else 1,
				"slots": c["slots"], "emblems": c["emblems"], "single": true})
	tiles.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		var oa := _card_order(str(a["def_id"]))
		var ob := _card_order(str(b["def_id"]))
		return oa < ob if oa != ob else int(a["slots"]) < int(b["slots"]))
	var ids := tiles
	if ids.is_empty():
		text("gamefont_small", "You have no Sabacc cards yet. Ask the dealer about learning the game.",
				Vector2(x, y + 10 * u), "Left", DIM)
	# As big as they fit above the stakes (with every finer copy there can be
	# a hundred kinds).
	var room := Vector2(box.size.x - 44 * u, box.end.y - 156 * u - y)
	var fit := 1.0
	var per_row := 15
	while fit > 0.45:
		per_row = maxi(1, floori((room.x + 8 * u) / ((40 * fit + 8) * u)))
		if ceili(ids.size() / float(per_row)) * (56 * fit + 18) * u <= room.y:
			break
		fit -= 0.05
	var small := Vector2(40, 56) * fit * u
	for i in ids.size():
		var tile: Dictionary = ids[i]
		var key := str(tile["key"])
		var r := Rect2(Vector2(x + (i % per_row) * (small.x + 8 * u), y + (i / per_row) * (small.y + 18 * u)), small)
		var def := _def(str(tile["def_id"]))
		var left := int(tile["left"])
		_draw_card(r, str(def.get("card", "")), str(def.get("card_label", "?")), _hover == key, left <= 0,
				_grade(def), int(tile["slots"]), tile["emblems"])
		var under := ("in deck" if left <= 0 else "%d slot%s" % [int(tile["slots"]), "" if int(tile["slots"]) == 1 else "s"]) \
				if tile.has("single") else "x%d" % left
		text("gamefont_super_tiny", under, Vector2(r.get_center().x, r.end.y + 2 * u), "Center", DIM if left <= 0 else TEXT)
		if left > 0 and deck.size() < DECK_SIZE:
			region(r, key)
	# The stake, and who to play.
	var by := box.end.y - 150 * u
	text("gamefont_small", "Stake", Vector2(x, by + 5 * u), "Left", DIM)
	var stakes := _stakes()
	for i in stakes.size():
		button(Rect2(x + 70 * u + i * 72 * u, by, 64 * u, 28 * u), "%d" % int(stakes[i]), "stake:%d" % i, i == _stake_index)
	var seeking := int(state.get("seeking", 0))
	var seekers: Array = state.get("seekers", [])
	by += 40 * u
	button(Rect2(x, by, 200 * u, 34 * u), "Play the House (%d Cr)" % _stake(), "house", false, true, seeking == 0)
	if seeking > 0:
		button(Rect2(x + 212 * u, by, 200 * u, 34 * u), "Stop Waiting (%d Cr)" % seeking, "cancel", false, false)
	else:
		button(Rect2(x + 212 * u, by, 200 * u, 34 * u), "Wait for a Player", "seek", false, false)
	button(Rect2(x + 424 * u, by, 150 * u, 34 * u), "Practice Hand", "practice", false, false, seeking == 0)
	# Players waiting here.
	var lx := box.end.x - 210 * u
	var ly := box.end.y - 150 * u
	text("gamefont_small", "Waiting to play", Vector2(lx, ly + 5 * u), "Left", DIM)
	ly += 30 * u
	var shown := 0
	for sk: Dictionary in seekers:
		if shown >= 3:
			break
		button(Rect2(lx, ly + shown * 32 * u, 190 * u, 28 * u), "%s  (%d Cr)" % [str(sk.get("name", "")), int(sk.get("stake", 0))],
				"join:%d" % int(sk.get("entity", 0)))
		shown += 1
	if shown == 0:
		text("gamefont_tiny", "No one yet.", Vector2(lx, ly + 4 * u), "Left", DIM)


# By kind and value, a card's finer copies after it.
func _card_order(id: String) -> int:
	var def := _def(id)
	if def.is_empty():
		return 1 << 20
	var spec := str(def.get("card", ""))
	var kinds := ["plus", "minus", "flip", "tiebreaker", "variable", "double", "flip_2_4", "flip_3_6", "flip_5_7"]
	var kind := spec.get_slice(" ", 0)
	var order := kinds.find(kind) * 10 + int(spec.get_slice(" ", 1)) if " " in spec else kinds.find(kind) * 10
	return order * 4 + _grade(def)


# A card item's grade (0 Flawed ... 3 Exceptional): how it shines.
static func _grade(def: Dictionary) -> int:
	return clampi(int(def.get("grade", 0)), 0, 3)


func _paint_match(box: Rect2) -> void:
	var you := int(state.get("you", 0))
	var them := 1 - you
	var phase := int(state.get("phase", 0))
	var my_turn := phase == PHASE_TURN and int(state.get("turn", 0)) == you
	var x := box.position.x + 22 * u
	var y := box.position.y + 14 * u
	var stake := int(state.get("stake", 0))
	var what := "Practice hand" if bool(state.get("practice", false)) else "%s Cr a side" % _cr(stake)
	text("gamefont_medium", "Set %d   -   %s" % [int(state.get("set_number", 1)), what], Vector2(x, y), "Left", TEXT)
	var timer := float(state.get("turn_left", 0.0))
	if timer > 0.0:
		text("gamefont_small", "%ds" % int(ceil(timer)), Vector2(box.end.x - 170 * u, y + 4 * u), "Right",
				Color(1.0, 0.45, 0.35) if timer < 10.0 else DIM)
	# The two sides: theirs above, yours below.
	var card := Vector2(44, 62) * u
	_paint_side(Vector2(x, y + 36 * u), them, str(state.get("opponent", "")), card, phase == PHASE_TURN and int(state.get("turn", 0)) == them)
	_paint_side(Vector2(x, y + 214 * u), you, "You", card, my_turn)
	# Your hand, and what to do.
	var hx := box.position.x + 470 * u
	var hy := y + 214 * u
	text("gamefont_small", "Your hand", Vector2(hx, hy), "Left", TEXT)
	var hand: Array = state.get("hand", [])
	var hcard := Vector2(56, 78) * u
	for i in hand.size():
		var c: Dictionary = hand[i]
		var r := Rect2(Vector2(hx + i * (hcard.x + 10 * u), hy + 24 * u), hcard)
		if i == _selected:
			r.position.y -= 8 * u
		_draw_card_state(r, c, _hover == "hand:%d" % i or i == _selected)
		if my_turn and not bool(state.get("played", false)):
			region(r, "hand:%d" % i)
			if i < HAND_KEYS.size() and not _choosing():  # (its key: 1-4, left to right)
				text("gamefont_super_tiny", "[%d]" % (i + 1), Vector2(r.get_center().x, hy + 24 * u + hcard.y + 2 * u),
						"Center", DIM)
	var ay := hy + 24 * u + hcard.y + 14 * u
	if _selected >= 0 and _selected < hand.size() and my_turn:
		var c: Dictionary = hand[_selected]
		var choices := int(c.get("choices", 1))
		var labels := _choice_labels(c)
		var bx := hx
		if choices > 1:  # (how to play it: + or -, or the Variable's four; a key each plays it that way)
			for k in choices:
				button(Rect2(bx, ay, 52 * u, 26 * u), labels[k], "choice:%d" % k, k == _choice)
				text("gamefont_super_tiny", "[%d]" % (k + 1), Vector2(bx + 26 * u, ay + 27 * u), "Center", DIM)
				bx += 58 * u
			bx += 6 * u
		button(Rect2(bx, ay, 110 * u, 26 * u), "Play Card", "play", false, false)
		if choices > 1:
			text("gamefont_super_tiny", "[Backspace] back", Vector2(bx + 55 * u, ay + 27 * u), "Center", DIM)
	ay += 38 * u
	button(Rect2(hx, ay, 150 * u, 34 * u), "End Turn", "end_turn", false, false, my_turn)
	button(Rect2(hx + 160 * u, ay, 150 * u, 34 * u), "Stand", "stand", false, true, my_turn)
	if my_turn:  # (the keys: Space ends the turn, Enter stands)
		text("gamefont_super_tiny", "[Space]", Vector2(hx + 75 * u, ay + 36 * u), "Center", DIM)
		text("gamefont_super_tiny", "[Enter]", Vector2(hx + 235 * u, ay + 36 * u), "Center", DIM)
	# How the set or match ended.
	var banner := _banner()
	if banner != "":
		var br := Rect2(box.position.x + 120 * u, box.position.y + 186 * u, 340 * u, 36 * u)
		draw_rect(br, ui(Color(0.02, 0.03, 0.05, 0.92)))
		frame(br, "border_popup")
		text("gamefont_medium", banner, Vector2(br.get_center().x, br.position.y + 8 * u), "Center", ACCENT)
	elif bool(state.get("practice", false)):
		_paint_tips(Vector2(hx, box.position.y + 50 * u), my_turn)


# A side: its name and sets won, its board of nine, its total.
func _paint_side(at: Vector2, side: int, who: String, card: Vector2, to_play: bool) -> void:
	var sets := int((state.get("sets", [0, 0]) as Array)[side])
	var need := int(state.get("sets_to_win", 3))
	text("gamefont_small", who, at, "Left", ACCENT if to_play else TEXT)
	for k in need:
		var c := at + Vector2(160 * u + k * 18 * u, 9 * u)
		draw_circle(c, 6 * u, ui(ACCENT if k < sets else Color(0.15, 0.18, 0.24)))
		draw_arc(c, 6 * u, 0, TAU, 16, ui(STEEL), 1.0 * u, true)
	if side != int(state.get("you", 0)):
		var n := int(state.get("their_hand", 0))
		for k in n:
			_draw_back(Rect2(at + Vector2(240 * u + k * 22 * u, -2 * u), Vector2(18, 24) * u))
	elif int(state.get("next_draw", 0)) > 0:
		# A Card Sharp's gloves: the house's next table card shows.
		text("gamefont_small", "Next from the table: %d" % int(state.get("next_draw", 0)),
				at + Vector2(240 * u, 0), "Left", GILT)
	var board: Array = (state.get("boards", [[], []]) as Array)[side]
	var top := at + Vector2(0, 24 * u)
	for i in 9:
		var r := Rect2(top + Vector2((i % 9) * (card.x + 4 * u), 0), card)
		if i < board.size():
			_draw_card_state(r, board[i], false, true)
			for st: Dictionary in _stamps:
				if int(st["side"]) == side and int(st["index"]) == i:
					_draw_stamp(r, st["emblems"], (_clock - float(st["t"])) / STAMP_TIME)
		else:
			draw_rect(r, ui(Color(0.07, 0.09, 0.12, 0.9)))
			draw_rect(r, ui(Color(STEEL, 0.25)), false, 1.0 * u)
	var total := int((state.get("totals", [0, 0]) as Array)[side])
	var standing := bool((state.get("standing", [false, false]) as Array)[side])
	var tx := top.x
	var ty := top.y + card.y + 8 * u
	var tone := Color(1.0, 0.4, 0.3) if total > 23 else (ACCENT if total == 23 or total == -23 else TEXT)
	text("gamefont_large", str(total), Vector2(tx, ty), "Left", tone)
	var tags := []
	if standing:
		tags.append("STANDING")
	if bool((state.get("tiebreaker", [false, false]) as Array)[side]):
		tags.append("TIEBREAKER")
	if total == -23:
		tags.append("-23: PERFECT")
	text("gamefont_small", "   ".join(tags), Vector2(tx + 70 * u, ty + 8 * u), "Left", DIM)


func _banner() -> String:
	var you := int(state.get("you", 0))
	var phase := int(state.get("phase", 0))
	if phase == PHASE_MATCH_OVER:
		var w := int(state.get("winner", -1))
		var pay := int(state.get("payout", 0))
		if w < 0:
			return "A drawn match"
		if w == you:
			return "You win the match" + ("  +%s Cr" % _cr(pay) if pay > 0 else "")
		return "%s wins the match" % str(state.get("opponent", ""))
	if phase == PHASE_SET_OVER:
		var w := int(state.get("set_winner", -1))
		var how: String = SET_ENDS[clampi(int(state.get("set_end", 0)), 0, SET_ENDS.size() - 1)]
		if w < 0:
			return "A tie: the set is pushed"
		var who := "You win the set" if w == you else "%s wins the set" % str(state.get("opponent", ""))
		match how:
			"bust": return who + " (a bust)"
			"nine_cards": return who + " (nine cards)"
			"tiebreaker": return who + " (the Tiebreaker)"
		return who
	return ""


# A practice hand's hints, for what you can do now.
func _paint_tips(at: Vector2, my_turn: bool) -> void:
	var you := int(state.get("you", 0))
	var total := int((state.get("totals", [0, 0]) as Array)[you])
	var tips: Array = []
	if not my_turn:
		tips = ["The house is playing.", "It stands on a good total, or plays a card to reach one."]
	elif total > 23:
		tips = ["You're over 23: you'll bust when your turn ends.", "Play a red minus card from your hand to come back under."]
	elif total >= 20:
		tips = ["%d is a strong total: Stand to keep it." % total, "Or play a card to make exactly 23."]
	else:
		tips = ["A table card was dealt to your board: you're on %d." % total,
				"End Turn to take another next turn, or play a hand card first."]
	tips.append("Closest to 23 without going over wins the set.")
	for i in tips.size():
		text("gamefont_tiny", str(tips[i]), at + Vector2(0, i * 18 * u), "Left", DIM if i > 0 else TEXT)


func _choice_labels(card: Dictionary) -> Array:
	var kind := str(card.get("kind", ""))
	var v := int(card.get("value", 0))
	if kind == "variable":
		return ["+1", "-1", "+2", "-2"]
	if kind == "flip" or kind == "tiebreaker":
		return ["+%d" % v, "-%d" % v]
	return [""]


# --- the cards --------------------------------------------------------------

func _draw_card_state(r: Rect2, c: Dictionary, lit: bool, on_board := false) -> void:
	var kind := str(c.get("kind", "table"))
	var label := str(c.get("label", "?"))
	# On a board a card shows what it counts for: a flip card as it was
	# played, the Double what it copied, any card a gold flip turned over.
	var counted := int(c.get("counted", 0))
	if on_board and kind in ["flip", "tiebreaker", "variable", "double"] and (kind != "double" or counted != 0):
		label = ("+%d" % counted) if counted > 0 else str(counted)
	elif on_board and kind in ["table", "plus", "minus"] and counted != 0 and absi(counted) == int(c.get("value", 0)) \
			and (counted < 0) != (kind == "minus"):
		label = ("+%d" % counted) if kind != "table" and counted > 0 else str(counted)  # turned over
	var emblems: Array = c.get("emblems", [])
	_draw_card(r, kind if kind != "table" else "table", label, lit, false, clampi(int(c.get("grade", 0)), 0, 3),
			emblems.size(), emblems)


# A card's face: its colour by what it is, a steel edge, its label; a finer
# copy's shine (`grade` 1-3) over it; its emblem slots along its foot.
func _draw_card(r: Rect2, spec: String, label: String, lit := false, faded := false, grade := 0,
		slots := 0, emblems: Array = []) -> void:
	var kind := spec.get_slice(" ", 0)
	var fill := GREEN
	match kind:
		"plus": fill = BLUE
		"minus": fill = RED
		"flip", "tiebreaker", "variable": fill = BLUE
		"flip_2_4", "flip_3_6", "flip_5_7", "double": fill = GOLD
	if kind == "tiebreaker" or kind == "variable":
		fill = GOLD
	var a := 0.4 if faded else 1.0
	draw_rect(r, Color(fill.darkened(0.35), a))
	draw_rect(r.grow(-3 * u), Color(fill, a))
	if kind == "flip":
		# Half blue, half red, corner to corner.
		var inner := r.grow(-3 * u)
		draw_colored_polygon(PackedVector2Array([inner.position + Vector2(inner.size.x, 0), inner.end,
				inner.position + Vector2(0, inner.size.y)]), ui(Color(RED, a)))
	# A sheen across the top.
	draw_rect(Rect2(r.position + Vector2(3, 3) * u, Vector2(r.size.x - 6 * u, r.size.y * 0.22)), ui(Color(1, 1, 1, 0.1 * a)))
	if grade > 0:
		_draw_shine(r, grade, a)
	draw_rect(r, ui(Color(ACCENT, a) if lit else Color(STEEL, 0.9 * a)), false, (2.0 if lit else 1.0) * u)
	var font := "gamefont_medium" if label.length() <= 3 else "gamefont_small"
	if r.size.x < 36 * u:  # (shrunk to fit a long list)
		font = "gamefont_small" if label.length() <= 2 else "gamefont_tiny" if label.length() <= 3 else "gamefont_super_tiny"
	text(font, label, Vector2(r.get_center().x, r.get_center().y - art.line_height(font, u) * 0.5), "Center",
			Color(1, 1, 1, a))
	if slots > 0:
		_draw_pips(r, slots, emblems, a)


func _emblem_color(id: String) -> Color:
	var c: Variant = _emblem(id).get("emblem_color", Color(0.9, 0.85, 0.6))
	return c if c is Color else Color(0.9, 0.85, 0.6)


static func _diamond(c: Vector2, h: float) -> PackedVector2Array:
	return PackedVector2Array([c + Vector2(0, -h), c + Vector2(h * 0.75, 0), c + Vector2(0, h), c + Vector2(-h * 0.75, 0)])


# A card's emblem slots: a diamond each along its foot, filled in its
# emblem's colour (an Exalted one's ringed in white), else hollow.
func _draw_pips(r: Rect2, slots: int, emblems: Array, a: float) -> void:
	var h := clampf(r.size.x * 0.09, 2.5 * u, 5.0 * u)
	var gap := h * 1.9
	var y := r.end.y - h - 4 * u
	var x0 := r.get_center().x - gap * (slots - 1) * 0.5
	for k in slots:
		var c := Vector2(x0 + gap * k, y)
		var pts := _diamond(c, h)
		var outline := pts.duplicate()
		outline.append(pts[0])
		if k < emblems.size():
			var id := str(emblems[k])
			draw_colored_polygon(pts, Color(_emblem_color(id), a))
			var exalted := bool(_emblem(id).get("flourish", false))
			draw_polyline(outline, ui(Color(1, 1, 1, a) if exalted else Color(0, 0, 0, 0.6 * a)), (1.5 if exalted else 1.0) * u)
		else:
			draw_colored_polygon(pts, ui(Color(0, 0, 0, 0.45 * a)))
			draw_polyline(outline, ui(Color(STEEL, 0.9 * a)), 1.0 * u)


# An emblem card just played (`f` 0..1 through STAMP_TIME): each emblem's
# diamond comes down onto it, an Exalted one large with a ring of sparks
# and a glow round the card; a reputation one smaller, with a ring.
func _draw_stamp(r: Rect2, emblems: Array, f: float) -> void:
	var c := r.get_center()
	var fade := clampf(1.0 - (f - 0.55) / 0.45, 0.0, 1.0)
	var land := clampf(f / 0.3, 0.0, 1.0)
	for k in emblems.size():
		var id := str(emblems[k])
		var col := _emblem_color(id)
		var at := c + Vector2((k - (emblems.size() - 1) * 0.5) * r.size.x * 0.34, 0)
		if bool(_emblem(id).get("flourish", false)):
			draw_rect(r.grow(3 * u + 4 * u * land), Color(col, 0.5 * fade * (1.0 - land * 0.5)), false, 2.0 * u)
			var h := lerpf(r.size.x * 1.1, r.size.x * 0.32, ease(land, 0.4))
			draw_colored_polygon(_diamond(at, h), Color(col, 0.85 * fade))
			var ring := _diamond(at, h)
			ring.append(ring[0])
			draw_polyline(ring, ui(Color(1, 1, 1, fade)), 2.0 * u)
			if land >= 1.0:
				var spread := (f - 0.3) / 0.7
				for n in 10:
					var dir := Vector2.from_angle(TAU * n / 10.0 + k * 0.3)
					var p0 := at + dir * (r.size.x * 0.3 + r.size.x * 0.9 * spread)
					draw_line(p0, p0 + dir * r.size.x * 0.18, Color(col.lightened(0.4), fade), 1.5 * u)
		else:
			var h := lerpf(r.size.x * 0.5, r.size.x * 0.2, ease(land, 0.5))
			draw_colored_polygon(_diamond(at, h), Color(col, 0.8 * fade))
			draw_arc(at, r.size.x * (0.2 + 0.5 * f), 0, TAU, 20, Color(col, 0.7 * fade), 1.5 * u, true)


# A finer card's shine: a band of light sweeping corner to corner (each
# card on its own beat), and an inner edge in its metal. Silvered: a silver
# sweep. Gilded: a gold one, and glints. Prismatic: every hue, turning.
func _draw_shine(r: Rect2, grade: int, a: float) -> void:
	var inner := r.grow(-3 * u)
	var beat := fposmod(r.position.x * 0.0131 + r.position.y * 0.0071, 1.0)
	var t := fposmod(_clock / SHINE_PERIOD + beat, 1.0)
	if grade >= 3:
		# A faint tint turning through the hues.
		draw_rect(inner, Color.from_hsv(fposmod(_clock * 0.15 + beat, 1.0), 0.6, 1.0, 0.16 * a))
	# The sweep: a slanted band from past the left edge to past the right.
	var w := inner.size.x * (0.22 if grade == 1 else 0.3)
	var slant := inner.size.y * 0.55
	var x0 := lerpf(inner.position.x - w - slant, inner.end.x, t)
	var strips := 4 if grade >= 3 else 1
	for s in strips:
		var sx := x0 + w * s / strips
		var band := PackedVector2Array([Vector2(sx + slant, inner.position.y), Vector2(sx + slant + w / strips, inner.position.y),
				Vector2(sx + w / strips, inner.end.y), Vector2(sx, inner.end.y)])
		var col := Color(SILVER, 0.34 * a) if grade == 1 else Color(GILT, 0.38 * a)
		if grade >= 3:
			col = Color.from_hsv(fposmod(_clock * 0.4 + float(s) / strips, 1.0), 0.75, 1.0, 0.42 * a)
		for piece in Geometry2D.intersect_polygons(_rect_points(inner), band):
			draw_colored_polygon(piece, col)
	# The inner edge.
	if grade >= 3:
		var pts := _rect_points(inner.grow(-1 * u))
		pts.append(pts[0])
		var steps := 24
		for i in steps:
			var f0 := float(i) / steps
			var f1 := float(i + 1) / steps
			draw_line(_along(pts, f0), _along(pts, f1),
					Color.from_hsv(fposmod(f0 - _clock * 0.35, 1.0), 0.7, 1.0, 0.95 * a), 1.5 * u)
	else:
		draw_rect(inner.grow(-1 * u), Color(SILVER if grade == 1 else GILT, 0.85 * a), false, 1.5 * u)
	# Glints: small four-pointed stars that come and go.
	if grade >= 2:
		for k in 3:
			var phase := fposmod(_clock * 0.7 + beat * 3.0 + k * 0.37, 1.0)
			var glow := sin(phase * PI)
			if glow < 0.2:
				continue
			var spot := float(k) * 12.9898 + beat * 78.233
			var p := inner.position + Vector2(fposmod(sin(spot) * 43758.5, 1.0), fposmod(sin(spot * 1.7) * 24634.6, 1.0)) * inner.size
			var arm := (2.0 + 3.0 * glow) * u
			var gc := Color(1, 1, 1, glow * a) if grade == 2 else Color.from_hsv(fposmod(phase + k * 0.3, 1.0), 0.4, 1.0, glow * a)
			draw_line(p - Vector2(arm, 0), p + Vector2(arm, 0), gc, 1.0 * u)
			draw_line(p - Vector2(0, arm), p + Vector2(0, arm), gc, 1.0 * u)


static func _rect_points(r: Rect2) -> PackedVector2Array:
	return PackedVector2Array([r.position, Vector2(r.end.x, r.position.y), r.end, Vector2(r.position.x, r.end.y)])


# The point `f` (0..1) of the way round a closed outline's points.
static func _along(pts: PackedVector2Array, f: float) -> Vector2:
	var total := 0.0
	for i in pts.size() - 1:
		total += pts[i].distance_to(pts[i + 1])
	var want := f * total
	for i in pts.size() - 1:
		var seg := pts[i].distance_to(pts[i + 1])
		if want <= seg or i == pts.size() - 2:
			return pts[i].lerp(pts[i + 1], clampf(want / maxf(seg, 0.001), 0.0, 1.0))
		want -= seg
	return pts[0]


func _draw_back(r: Rect2) -> void:
	draw_rect(r, ui(BACK))
	draw_rect(r.grow(-2 * u), BACK.lightened(0.08))
	draw_rect(r, ui(STEEL), false, 1.0 * u)
	draw_line(r.position + Vector2(3, 3) * u, r.end - Vector2(3, 3) * u, ui(Color(STEEL, 0.4)), 1.0 * u)
	draw_line(Vector2(r.end.x - 3 * u, r.position.y + 3 * u), Vector2(r.position.x + 3 * u, r.end.y - 3 * u), ui(Color(STEEL, 0.4)), 1.0 * u)


# --- input ---------------------------------------------------------------

# In a match and it's your turn to play (the End Turn and Stand buttons are live).
func _my_turn() -> bool:
	return int(state.get("game", 0)) != 0 and int(state.get("phase", 0)) == PHASE_TURN \
			and int(state.get("turn", 0)) == int(state.get("you", 0))


# A hand card with a sign to pick (a flip card's + or -, the Variable's four)
# is chosen: its choice buttons are showing.
func _choosing() -> bool:
	var hand: Array = state.get("hand", [])
	return _my_turn() and _selected >= 0 and _selected < hand.size() and int((hand[_selected] as Dictionary).get("choices", 1)) > 1


# The keyboard, while the table is up (the hub hands every key here first, ahead
# of the chat's Enter; a focused screen gets them as _gui_input). Each does what
# clicking its button or card does:
#   Space      End Turn            Enter / keypad Enter   Stand
#   1-4        play the 1st-4th card of your hand, left to right as drawn. A card with
#              a sign to pick (flip, Tiebreaker, Variable) is only chosen, like a click on
#              it, and its choice buttons show: then 1-4 pick the choice (1 = the first
#              button, "+3") and play the card that way. Backspace puts it back.
# Returns true if the key is Sabacc's, so the caller consumes it. Space and 1-4 are
# always Sabacc's while the table is up (nothing else uses them there; they do
# something only on your turn, with a card in that slot, before you've played
# one). Enter is Sabacc's on your turn, to Stand: otherwise it's left to the chat.
func handle_key(event: InputEvent) -> bool:
	if not visible or not (event is InputEventKey):
		return false
	var key := event as InputEventKey
	if key.ctrl_pressed or key.alt_pressed or key.meta_pressed:
		return false
	var code: int = key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode
	var slot := HAND_KEYS.find(code)
	if slot < 0:
		slot = PAD_KEYS.find(code)
	var act := key.pressed and not key.echo
	if code == KEY_SPACE:
		if act and _my_turn():
			_key_click("end_turn")
		return true
	if code == KEY_ENTER or code == KEY_KP_ENTER:
		if not _my_turn():
			return false  # (the chat's)
		if act:
			_key_click("stand")
		return true
	if slot >= 0:
		if act and _my_turn() and not bool(state.get("played", false)):
			_play_slot(slot)
		return true
	if code == KEY_BACKSPACE and _choosing():
		if act:
			_selected = -1
			_choice = 0
			queue_redraw()
		return true
	return false


# A click on `id`'s button, from the keyboard.
func _key_click(id: String) -> void:
	UiSounds.play(click_cue)
	_on_click(id, Vector2.ZERO)
	clicked.emit(id)
	queue_redraw()


# Key `slot` (0-3): that hand card, or, with a card's sign choice open, that choice.
func _play_slot(slot: int) -> void:
	var hand: Array = state.get("hand", [])
	if _choosing():
		var choices := int((hand[_selected] as Dictionary).get("choices", 1))
		if slot < choices:
			_key_click("choice:%d" % slot)
			_key_click("play")
		return
	if slot >= hand.size():
		return  # (no card there)
	_selected = -1  # (not a second click on a chosen card, which would put it back)
	_key_click("hand:%d" % slot)
	if int((hand[slot] as Dictionary).get("choices", 1)) <= 1:
		_key_click("play")


func _gui_input(event: InputEvent) -> void:
	if handle_key(event):
		accept_event()
		return
	super._gui_input(event)


func _on_click(id: String, _at: Vector2) -> void:
	var deck := _deck()
	if id == "close":
		closed.emit()  # (the hub gets you up: close_table)
	elif id.begins_with("stake:"):
		_stake_index = int(id.substr(6))
		_sound("shell_select_unit")
	elif id == "house":
		service_requested.emit(HOUSE, "", _stake(), 0)
	elif id == "practice":
		service_requested.emit(HOUSE, "", 0, 0)
	elif id == "seek":
		service_requested.emit(SEEK, "", _stake(), 0)
	elif id == "cancel":
		service_requested.emit(CANCEL, "", 0, 0)
	elif id.begins_with("join:"):
		service_requested.emit(JOIN, "", 0, int(id.substr(5)))
	elif id.begins_with("in:") or id.begins_with("item:"):
		var ids := Array(deck)
		ids.append(id.substr(3) if id.begins_with("in:") else "#" + id.substr(5))
		service_requested.emit(DECK, ",".join(PackedStringArray(ids)), 0, 0)
		_sound("shell_select_unit")
	elif id.begins_with("out:"):
		var ids := Array(deck)
		ids.remove_at(int(id.substr(4)))
		service_requested.emit(DECK, ",".join(PackedStringArray(ids)), 0, 0)
		_sound("shell_select_unit")
	elif id.begins_with("hand:"):
		var i := int(id.substr(5))
		_selected = -1 if _selected == i else i
		_choice = 0
		_sound("shell_select_unit")
	elif id.begins_with("choice:"):
		_choice = int(id.substr(7))
	elif id == "play" and _selected >= 0:
		service_requested.emit(PLAY, "", _selected, _choice)
		_selected = -1
	elif id == "end_turn":
		service_requested.emit(END_TURN, "", 0, 0)
		_selected = -1
	elif id == "stand":
		service_requested.emit(STAND, "", 0, 0)
		_selected = -1
		_sound("com_weap_inf_reload_med")
