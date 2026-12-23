# The Lugjack: a town's slot machine (a "gambling" service named "Slot
# Machine"; Galaxies called its slot machine the Standard Lugjack), in
# Battlefront II's frame. Three reels of Battlefront's HUD art turning on
# drums, one payline, four bets, and the pay table beside them.
#
# The server spins (ServiceRequest::slot_spin) and says what came up
# (SwbfoClient.get_slot_spin()); the reels turn until it answers, then come
# to rest on it one by one. The odds and pays are the server's
# (core/include/swbfo/core/slots.h, SwbfoClient.get_slot_machine()).
# Under the pay table, the character's lifetime record at the Lugjacks
# (bug report 196: the spin's lifetime_pulls, _staked and _paid, which the
# server keeps), brought up to date as each pull's reels come to rest.
#
#   screen.open_machine(name, detail, client.get_slot_machine(), client.get_slot_spin())
#   screen.credits = ...; screen.last_spin = client.get_slot_spin()   # each frame
#   screen.audio = bf2_audio                                          # optional
#   signal service_requested(SLOT_SPIN, "", bet, 0)
extends "res://ui/bf2_screen.gd"

signal service_requested(action: int, id: String, amount: int, item_id: int)
signal closed

const SLOT_SPIN := 12  # net::ServiceRequest::slot_spin

# The symbols, in SlotSymbol order: each one's Battlefront II HUD texture
# and tint (the emblems are white masks).
const DETONATOR := 0
const SABER := 5
const HOLOCRON := 6
const SYMBOLS := [
	{"name": "Thermal Detonator", "icon": "hud_thermaldetonator", "tint": Color(1, 1, 1)},
	{"name": "Rebel Alliance", "icon": "all_icon", "tint": Color(1.0, 0.58, 0.28)},
	{"name": "Galactic Empire", "icon": "imp_icon", "tint": Color(0.82, 0.86, 0.95)},
	{"name": "Galactic Republic", "icon": "rep_icon", "tint": Color(0.98, 0.4, 0.32)},
	{"name": "Separatist Alliance", "icon": "cis_icon", "tint": Color(0.45, 0.68, 1.0)},
	{"name": "Lightsaber", "icon": "hud_herobar_saberhilt", "tint": Color(1, 1, 1)},
	{"name": "Holocron", "icon": "cor1_prop_holocron", "tint": Color(0.7, 0.88, 1.0)},
]
const DEFAULT_WEIGHTS := [24, 8, 8, 8, 8, 5, 3]  # (slots.h, if the rules haven't come)
const DEFAULT_BETS := [10, 25, 50, 100]
const BLADE := Color(0.45, 0.78, 1.0)  # the lightsaber symbol's blade

# The reels' show.
const SPIN_SPEED := 16.0  # stops a second at full spin
const SPIN_UP := 0.25     # s to get up to it
const FIRST_STOP := 0.75  # s from the pull before the first reel slows
const STOP_GAP := 0.38    # s between the reels slowing
const TEASE := 0.7        # s more for the last reel when the first two promise a big line
const SLOW := 0.55        # s a reel takes from full spin to rest
const SETTLE := 0.16      # s of its rock back on the stop
const NO_ANSWER := 3.0    # s to wait for the server's spin
# A drum: each stop this many radians round from the next; rows past a
# quarter turn are out of sight.
const STOP_ANGLE := 0.62
const PULL_LABEL := "This pull"  # what the last pull paid, counting up
const RECORD_ROW := 22.0          # u from the lifetime record's first row to its second
const LOSS := Color(1.0, 0.45, 0.35)

var title := "Slot Machine"
var detail := ""
var credits := 0
var last_spin := {}
var audio: RefCounted = null  # Bf2Audio, for the machine's sounds

var _rules := {}
var _bet_index := 0
var _reels: Array = []    # per reel: {pos, strip: {stop -> symbol}, state, from, to, t0, dur, stop_at, symbol}
var _spinning := false    # from the pull until the reels rest
var _awaiting := false    # pulled, the server's spin not here yet
var _asked_serial := 0
var _asked_at := -100.0
var _clock := 0.0
var _spin_credits := 0    # what you had less the bet, shown while the reels turn
var _result := {}         # the spin the reels stop on
var _message := ""
var _message_color := TEXT
var _win_shown := 0.0     # the winnings, counting up
var _win_target := 0
var _flash := 0.0         # s left of the win's flash
var _win_row := -1        # the pay table's row that paid (-1: none)
var _win_mask := [false, false, false]
var _rng := RandomNumberGenerator.new()
var _record := {}         # the lifetime record shown: last_spin's, as of the last pull to come to rest


func open_machine(p_title: String, p_detail: String, rules: Dictionary, spin: Dictionary) -> void:
	title = p_title
	detail = p_detail
	_rules = rules
	last_spin = spin
	_record = spin
	_asked_serial = int(spin.get("serial", 0))
	_bet_index = clampi(_bet_index, 0, _bets().size() - 1)
	_spinning = false
	_awaiting = false
	_result = {}
	_win_row = -1
	_win_mask = [false, false, false]
	_win_target = 0
	_win_shown = 0.0
	_flash = 0.0
	_message = "Place your bet and pull."
	_message_color = DIM
	_rng.randomize()
	_reels.clear()
	for i in 3:
		var reel := {"pos": float(_rng.randi_range(0, 63)), "strip": {}, "state": "rest", "from": 0.0, "to": 0.0,
				"t0": 0.0, "dur": 1.0, "stop_at": -1.0, "symbol": -1}
		_reels.append(reel)
	visible = true
	if is_inside_tree():
		grab_focus()  # (the space bar pulls)
	queue_redraw()


func _bets() -> Array:
	var bets: Array = _rules.get("bets", [])
	return bets if not bets.is_empty() else DEFAULT_BETS


func _bet() -> int:
	return int(_bets()[clampi(_bet_index, 0, _bets().size() - 1)])


func _random_symbol() -> int:
	var weights: Array = _rules.get("weights", [])
	if weights.size() != SYMBOLS.size():
		weights = DEFAULT_WEIGHTS
	var total := 0
	for w in weights:
		total += int(w)
	var pick := _rng.randi_range(0, maxi(0, total - 1))
	for i in weights.size():
		pick -= int(weights[i])
		if pick < 0:
			return i
	return DETONATOR


# The symbol at a reel's stop: made up as it comes into sight, but for the
# stop the server's spin lands on.
func _symbol_at(reel: Dictionary, stop: int) -> int:
	var strip: Dictionary = reel["strip"]
	if not strip.has(stop):
		strip[stop] = _random_symbol()
	return int(strip[stop])


func _sound(sound_name: String) -> void:
	if audio != null:
		audio.play_2d(sound_name)


# --- the play -------------------------------------------------------------

func _pull() -> void:
	if _spinning:
		return
	var bet := _bet()
	if _clock - _asked_at < float(_rules.get("interval", 2.0)):
		return
	if credits < bet:
		_message = "You need %s Cr on you to bet that." % _cr(bet)
		_message_color = Color(1.0, 0.45, 0.35)
		_sound("com_weap_inf_weapon_empty")
		return
	service_requested.emit(SLOT_SPIN, "", bet, 0)
	_spinning = true
	_awaiting = true
	_asked_serial = int(last_spin.get("serial", 0))
	_asked_at = _clock
	_spin_credits = credits - bet
	_result = {}
	_win_row = -1
	_win_mask = [false, false, false]
	_win_target = 0
	_win_shown = 0.0
	_flash = 0.0
	_message = "Rolling..."
	_message_color = TEXT
	for i in _reels.size():
		var reel: Dictionary = _reels[i]
		# (What's out of sight is forgotten: the strip starts afresh.)
		var keep := {}
		var at := int(floor(float(reel["pos"])))
		for stop in range(at - 3, at + 4):
			if (reel["strip"] as Dictionary).has(stop):
				keep[stop] = reel["strip"][stop]
		reel["strip"] = keep
		reel["state"] = "spin"
		reel["t0"] = _clock + i * 0.07
		reel["stop_at"] = -1.0
		reel["symbol"] = -1
	_sound("com_weap_inf_reload_med")


func _process(delta: float) -> void:
	if not visible:
		return
	_clock += delta
	if _awaiting:
		if int(last_spin.get("serial", 0)) != _asked_serial:
			_awaiting = false
			_asked_serial = int(last_spin.get("serial", 0))
			_result = last_spin.duplicate(true)
			_schedule_stops()
		elif _clock - _asked_at > NO_ANSWER:
			# No answer: the bet wasn't taken (the server says why, if it did).
			_awaiting = false
			for reel: Dictionary in _reels:
				reel["stop_at"] = _clock
				reel["symbol"] = -1
			_message = "The machine didn't take the bet."
			_message_color = Color(1.0, 0.45, 0.35)
	elif not _spinning and int(last_spin.get("serial", 0)) != _asked_serial:
		# An answer after we'd given up on it: the reels show what it came up.
		_asked_serial = int(last_spin.get("serial", 0))
		_result = last_spin.duplicate(true)
		var reels: Array = _result.get("reels", [])
		for i in mini(reels.size(), _reels.size()):
			var reel: Dictionary = _reels[i]
			reel["pos"] = roundf(float(reel["pos"]))
			(reel["strip"] as Dictionary)[int(reel["pos"])] = int(reels[i])
		_spinning = true  # (settled below: the reels are at rest)
	for reel: Dictionary in _reels:
		_turn(reel)
	if _spinning and _all_resting():
		_settle()
	if not _spinning and not _awaiting:
		# (Not while the reels turn: the record would give the pull away.)
		_record = last_spin
	if _flash > 0.0:
		_flash = maxf(0.0, _flash - delta)
	if _win_shown < float(_win_target):
		_win_shown = minf(float(_win_target), _win_shown + maxf(float(_win_target), 1.0) * delta * 1.1)
	queue_redraw()  # (the reels, the flash, the credits as they change)


func _schedule_stops() -> void:
	var reels: Array = _result.get("reels", [])
	var first := maxf(_clock, _asked_at + FIRST_STOP)
	for i in _reels.size():
		var reel: Dictionary = _reels[i]
		reel["symbol"] = int(reels[i]) if i < reels.size() else -1
		reel["stop_at"] = first + i * STOP_GAP
	# Two Holocrons or two Lightsabers up: the last reel takes its time.
	if reels.size() == 3 and int(reels[0]) == int(reels[1]) and int(reels[0]) in [SABER, HOLOCRON]:
		_reels[2]["stop_at"] = float(_reels[2]["stop_at"]) + TEASE


# A reel's motion this frame: spinning, slowing onto its stop, rocking back.
func _turn(reel: Dictionary) -> void:
	match str(reel["state"]):
		"spin":
			var since := _clock - float(reel["t0"])
			if since < 0.0:
				return
			var speed := SPIN_SPEED * clampf(since / SPIN_UP, 0.0, 1.0)
			reel["pos"] = float(reel["pos"]) + speed * get_process_delta_time()
			var stop_at := float(reel["stop_at"])
			if stop_at >= 0.0 and _clock >= stop_at and since >= SPIN_UP:
				# Ease out from full speed onto the next stop far enough on to
				# slow into (cubic: it starts at this speed).
				var pos := float(reel["pos"])
				var target := ceilf(pos + SPIN_SPEED * SLOW / 3.0)
				if int(reel["symbol"]) >= 0:
					(reel["strip"] as Dictionary)[int(target)] = int(reel["symbol"])
				reel["from"] = pos
				reel["to"] = target
				reel["dur"] = 3.0 * (target - pos) / SPIN_SPEED
				reel["t0"] = _clock
				reel["state"] = "slow"
		"slow":
			var t := clampf((_clock - float(reel["t0"])) / maxf(0.01, float(reel["dur"])), 0.0, 1.0)
			reel["pos"] = lerpf(float(reel["from"]), float(reel["to"]), 1.0 - pow(1.0 - t, 3.0))
			if t >= 1.0:
				reel["pos"] = float(reel["to"])
				reel["state"] = "settle"
				reel["t0"] = _clock
				_sound("com_weap_inf_equip_sm")
		"settle":
			var t := clampf((_clock - float(reel["t0"])) / SETTLE, 0.0, 1.0)
			reel["pos"] = float(reel["to"]) + 0.09 * sin(PI * t) * (1.0 - t)
			if t >= 1.0:
				reel["pos"] = float(reel["to"])
				reel["state"] = "rest"


func _all_resting() -> bool:
	for reel: Dictionary in _reels:
		if str(reel["state"]) != "rest":
			return false
	return not _awaiting


# The reels at rest: what the line paid.
func _settle() -> void:
	_spinning = false
	if _result.is_empty():
		return
	var bet := int(_result.get("bet", 0))
	var payout := int(_result.get("payout", 0))
	var times := payout / bet if bet > 0 else 0
	var reels: Array = _result.get("reels", [])
	_win_row = -1
	var pays: Array = _rules.get("pays", [])
	for i in pays.size():
		if int((pays[i] as Dictionary).get("multiplier", 0)) == times:
			_win_row = i
			break
	var line := str((pays[_win_row] as Dictionary).get("name", "")) if _win_row >= 0 else ""
	# Which symbols made the line: the Holocrons or Lightsabers of an "any"
	# line, else all three.
	var only := -1
	if line.begins_with("Any"):
		only = HOLOCRON if line.contains("Holocron") else SABER
	for i in 3:
		_win_mask[i] = payout > 0 and (only < 0 or (i < reels.size() and int(reels[i]) == only))
	_win_target = payout
	_win_shown = 0.0
	if payout <= 0:
		_message = "No luck this time."
		_message_color = DIM
	elif times == 1:
		_message = "%s: your bet back." % line
		_message_color = TEXT
		_flash = 0.8
		_sound("com_weap_ammo_pickup")
	elif times >= 100:
		_message = "* JACKPOT *   %s pays %s Cr!" % [line, _cr(payout)]
		_message_color = ACCENT
		_flash = 4.0
		_sound("com_blg_commandpost_capture")
		_sound("com_inf_saber_on")
	elif times >= 10:
		_message = "* WINNER *   %s pays %s Cr!" % [line, _cr(payout)]
		_message_color = ACCENT
		_flash = 2.5
		_sound("com_blg_commandpost_capture")
	else:
		_message = "* WINNER *   %s pays %s Cr." % [line, _cr(payout)]
		_message_color = ACCENT
		_flash = 1.6
		_sound("com_weap_powerup_pickup")


# --- painting -------------------------------------------------------------

func _line(font: String) -> float:
	return float(art.line_height(font, u)) if art != null else 16.0 * u


func _width(font: String, value: String) -> float:
	return float(art.text_width(font, value, u)) if art != null else 0.0


# The most one pull can pay: the biggest bet on the best line.
func _max_payout() -> int:
	var best := 0
	for row in _rules.get("pays", []):
		best = maxi(best, int((row as Dictionary).get("multiplier", 0)))
	var most := 0
	for bet in _bets():
		most = maxi(most, int(bet))
	return most * (best if best > 0 else 500)


# Where each part of the screen goes, in pixels at this size (u): the box,
# the reels, the credits row, the bets, the lever, the pay table, the
# lifetime record under it and the result line. _paint draws from it, and
# game/tests/slot_machine_layout_test.gd checks that no two parts overlap.
func _layout() -> Dictionary:
	var lay := {}
	var small_h := _line("gamefont_small")
	var box := placed(780, 470, Vector2(0, 14))
	lay["box"] = box
	# The reels.
	var cell := 74.0 * u
	var radius := cell * 1.3
	var reel_w := 96.0 * u
	var gap := 8.0 * u
	var window := Rect2(box.position.x + 60 * u, box.position.y + 78 * u, 3 * reel_w + 2 * gap, 2 * radius)
	lay["cell"] = cell
	lay["radius"] = radius
	lay["reel_w"] = reel_w
	lay["gap"] = gap
	lay["window"] = window
	lay["reels"] = window.grow(12 * u)  # (with their frame)
	var left := window.position.x - 12 * u
	var right := window.end.x + 12 * u
	lay["left"] = left
	lay["right"] = right
	# The credits row: what's on you at the left; what this pull paid at the
	# right, in a column as wide as the machine's biggest pay, and its label
	# left of that. What's on you is cut short before it would reach them.
	var below := window.end.y + 24 * u
	lay["below"] = below
	var pull_w := maxf(_width("gamefont_small", "%s Cr" % _cr(int(_win_shown))),
			_width("gamefont_small", "%s Cr" % _cr(_max_payout())))
	var pull_label_right := right - pull_w - 10 * u
	var pull_label_left := pull_label_right - _width("gamefont_small", PULL_LABEL)
	lay["pull_label_right"] = pull_label_right
	lay["this_pull"] = Rect2(pull_label_left, below, right - pull_label_left, small_h)
	var on_you_x := left + maxf(64 * u, _width("gamefont_small", "On you") + 10 * u)
	var shown := _spin_credits if _spinning else credits
	var on_you_value := fit_text("gamefont_small", "%s Cr" % _cr(shown), pull_label_left - 12 * u - on_you_x)
	lay["on_you_x"] = on_you_x
	lay["on_you_value"] = on_you_value
	lay["on_you"] = Rect2(left, below, on_you_x + _width("gamefont_small", on_you_value) - left, small_h)
	# The bets, right-aligned after their label, and the lever.
	var bet_y := below + 32 * u
	lay["bet_y"] = bet_y
	var bets := _bets()
	var bw := 60.0 * u
	var buttons: Array[Rect2] = []
	for i in bets.size():
		buttons.append(Rect2(right - (bets.size() - i) * (bw + 8 * u) + 8 * u, bet_y, bw, 28 * u))
	lay["bet_buttons"] = buttons
	lay["bets"] = Rect2(left, bet_y, right - left, 28 * u)
	lay["lever"] = Rect2(left, bet_y + 42 * u, right - left, 40 * u)
	# The pay table, as tall as its rows, and the lifetime record under it.
	var rows := maxi((_rules.get("pays", []) as Array).size(), 1)
	var pays := Rect2(right + 26 * u, window.position.y - 12 * u, box.end.x - right - 48 * u, (46.0 + rows * 31.0) * u)
	lay["pays"] = pays
	lay["record"] = Rect2(pays.position.x + 12 * u, pays.end.y + 10 * u, pays.size.x - 26 * u, RECORD_ROW * u + small_h)
	# The result line, centered near the box's foot.
	var message_at := Vector2(box.get_center().x, box.end.y - 34 * u)
	var message_w := _width("gamefont_small", _message)
	lay["message_at"] = message_at
	lay["message"] = Rect2(message_at.x - message_w * 0.5, message_at.y, message_w, small_h)
	return lay


# The lifetime record's texts in `area`: [text, at, align, color, rect]
# each. "Lifetime" and the pulls over what the machines have paid and the
# net (paid less bet), the paid figure cut short before it reaches the net.
func _record_texts(area: Rect2) -> Array:
	var pulls := int(_record.get("lifetime_pulls", 0))
	var staked := int(_record.get("lifetime_staked", 0))
	var paid := int(_record.get("lifetime_paid", 0))
	var net := paid - staked
	var h := _line("gamefont_small")
	var top := area.position.y
	var second := top + RECORD_ROW * u
	var out: Array = []
	var add := func(value: String, at: Vector2, align: String, color: Color) -> void:
		var w := _width("gamefont_small", value)
		var x := at.x - (w if align == "Right" else 0.0)
		out.append([value, at, align, color, Rect2(x, at.y, w, h)])
	add.call("Lifetime", area.position, "Left", DIM)
	add.call("%s pull%s" % [_cr(pulls), "" if pulls == 1 else "s"], Vector2(area.end.x, top), "Right", TEXT)
	var net_value := "%s%s Cr" % ["+" if net > 0 else "", _cr(net)]
	var net_label_right := area.end.x - _width("gamefont_small", net_value) - 8 * u
	add.call(net_value, Vector2(area.end.x, second), "Right", ACCENT if net > 0 else (LOSS if net < 0 else TEXT))
	add.call("Net", Vector2(net_label_right, second), "Right", DIM)
	add.call("Won", Vector2(area.position.x, second), "Left", DIM)
	var paid_x := area.position.x + _width("gamefont_small", "Won") + 10 * u
	var room := net_label_right - _width("gamefont_small", "Net") - 16 * u - paid_x
	add.call(fit_text("gamefont_small", "%s Cr" % _cr(paid), room), Vector2(paid_x, second), "Left", TEXT)
	return out


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var lay := _layout()
	var box: Rect2 = lay["box"]
	text("gamefont_large", title.to_upper(), Vector2(box.get_center().x, box.position.y - 42 * u), "Center", ACCENT)
	draw_rect(box, ui(Color(0.04, 0.05, 0.07, 1.0)))
	frame(box)
	button(Rect2(box.end.x - 110 * u, box.position.y + 12 * u, 92 * u, 28 * u), "Close", "close", false, true)
	var x0 := box.position.x + 22 * u
	text("gamefont_medium", detail if detail != "" else "Standard Lugjack", Vector2(x0, box.position.y + 14 * u), "Left", TEXT)
	text("gamefont_tiny", "Standard Lugjack  -  three reels, one line  -  +1 standing with this town a pull", Vector2(x0, box.position.y + 40 * u), "Left", DIM)

	# The reels.
	var window: Rect2 = lay["window"]
	var reel_w: float = lay["reel_w"]
	var gap: float = lay["gap"]
	frame(lay["reels"])
	for i in 3:
		var r := Rect2(window.position.x + i * (reel_w + gap), window.position.y, reel_w, window.size.y)
		_paint_reel(i, r, lay["cell"], lay["radius"])
	_paint_payline(window)

	# Credits, what this pull paid, the bet, the lever.
	var below: float = lay["below"]
	var left: float = lay["left"]
	var right: float = lay["right"]
	var on_you_x: float = lay["on_you_x"]
	var pull_label_right: float = lay["pull_label_right"]
	text("gamefont_small", "On you", Vector2(left, below), "Left", DIM)
	text("gamefont_small", str(lay["on_you_value"]), Vector2(on_you_x, below), "Left", TEXT)
	text("gamefont_small", PULL_LABEL, Vector2(pull_label_right, below), "Right", DIM)
	text("gamefont_small", "%s Cr" % _cr(int(_win_shown)), Vector2(right, below), "Right",
			ACCENT if _win_target > 0 else DIM)
	var bet_y: float = lay["bet_y"]
	text("gamefont_small", "Bet", Vector2(left, bet_y + 5 * u), "Left", DIM)
	var bets := _bets()
	var buttons: Array = lay["bet_buttons"]
	for i in buttons.size():
		button(buttons[i], str(bets[i]), "bet:%d" % i, i == _bet_index, false, not _spinning)
	button(lay["lever"], "Rolling..." if _spinning else "Pull  (%s Cr)" % _cr(_bet()), "pull", false, true, not _spinning)

	# The pay table, and the lifetime record under it.
	_paint_pay_table(lay["pays"])
	for t: Array in _record_texts(lay["record"]):
		var at: Vector2 = t[1]
		var tone: Color = t[3]
		text("gamefont_small", str(t[0]), at, str(t[2]), tone)

	if _message != "":
		var pulse := 1.0
		if _flash > 0.0 and _message_color == ACCENT:
			pulse = 0.75 + 0.25 * sin(_clock * 12.0)
		var message_at: Vector2 = lay["message_at"]
		text("gamefont_small", _message, message_at, "Center",
				Color(_message_color, _message_color.a * pulse))


# A reel: its drum, and the stops in sight on it (squashed and darkened
# toward the drum's top and bottom).
func _paint_reel(index: int, rect: Rect2, cell: float, radius: float) -> void:
	var mid := Color(0.17, 0.2, 0.27)
	var edge := Color(0.02, 0.025, 0.035)
	var top := rect.position
	var bottom := rect.position + Vector2(0, rect.size.y)
	var center_y := rect.position.y + rect.size.y * 0.5
	draw_polygon(PackedVector2Array([top, top + Vector2(rect.size.x, 0), Vector2(rect.end.x, center_y),
			Vector2(rect.position.x, center_y)]), PackedColorArray([edge, edge, mid, mid]))
	draw_polygon(PackedVector2Array([Vector2(rect.position.x, center_y), Vector2(rect.end.x, center_y),
			rect.end, bottom]), PackedColorArray([mid, mid, edge, edge]))
	if index >= _reels.size():
		return
	var reel: Dictionary = _reels[index]
	var pos := float(reel["pos"])
	var resting := str(reel["state"]) == "rest"
	var base := int(floor(pos))
	for stop in range(base - 3, base + 4):
		var angle := (pos - float(stop)) * STOP_ANGLE
		if absf(angle) >= PI * 0.5 - 0.05:
			continue
		var squash := cos(angle)
		var y := center_y + sin(angle) * radius
		var shade := clampf(squash * 1.15 - 0.1, 0.0, 1.0)
		var win: bool = resting and _win_mask[index] and absf(pos - float(stop)) < 0.01 and _flash > 0.0
		draw_set_transform_matrix(Transform2D.IDENTITY)
		if win:
			var glow := 0.55 + 0.45 * sin(_clock * 10.0)
			art.draw_icon(self, "lightglow", Rect2(Vector2(rect.get_center().x, y) - Vector2(cell, cell) * 0.75,
					Vector2(cell, cell) * 1.5), Color(ACCENT, glow))
		var at := Transform2D(0.0, Vector2(1.0, squash), 0.0, Vector2(rect.get_center().x, y))
		_draw_symbol(_symbol_at(reel, stop), at, cell * 0.78, shade)
	draw_set_transform_matrix(Transform2D.IDENTITY)


# The payline: Battlefront's arrows at either side, lit gold while a win shows.
func _paint_payline(window: Rect2) -> void:
	var y := window.get_center().y
	var lit := _flash > 0.0 and _win_row >= 0
	var tone := Color(ACCENT, 0.6 + 0.4 * sin(_clock * 12.0)) if lit else Color(1, 1, 1, 0.85)
	if lit:
		draw_rect(Rect2(window.position.x, y - 1.5 * u, window.size.x, 3 * u), ui(Color(ACCENT, 0.35 + 0.25 * sin(_clock * 12.0))))
	var arrow := Vector2(26, 14) * u
	art.draw_icon(self, "small_arrow", Rect2(Vector2(window.position.x - 14 * u - arrow.x, y - arrow.y * 0.5), arrow), tone)
	draw_set_transform(Vector2(window.end.x + 14 * u + arrow.x, y), 0.0, Vector2(-1, 1))
	art.draw_icon(self, "small_arrow", Rect2(Vector2(0, -arrow.y * 0.5), arrow), tone)
	draw_set_transform_matrix(Transform2D.IDENTITY)


func _paint_pay_table(area: Rect2) -> void:
	draw_rect(area, ui(Color(0.06, 0.08, 0.11, 1.0)))
	frame(area, "border_popup")
	var x := area.position.x + 12 * u
	text("gamefont_small", "Pays  (times the bet)", Vector2(x, area.position.y + 10 * u), "Left", ACCENT)
	var pays: Array = _rules.get("pays", [])
	if pays.is_empty():
		text("gamefont_tiny", "The machine's pay table hasn't loaded.", Vector2(x, area.position.y + 40 * u), "Left", DIM)
		return
	var row_h := 31.0 * u
	var icon := 22.0 * u
	for i in pays.size():
		var row: Dictionary = pays[i]
		var ry := area.position.y + 38 * u + i * row_h
		var row_rect := Rect2(area.position.x + 6 * u, ry, area.size.x - 12 * u, row_h - 3 * u)
		if i == _win_row and _flash > 0.0:
			draw_rect(row_rect, ui(Color(ACCENT, 0.18 + 0.12 * sin(_clock * 12.0))))
		elif i % 2 == 0:
			draw_rect(row_rect, ui(Color(0.1, 0.13, 0.18, 0.45)))
		var shows: Array = row.get("shows", [])
		for k in shows.size():
			var c := Vector2(x + icon * 0.5 + k * (icon + 3 * u), ry + (row_h - 3 * u) * 0.5)
			var symbol := int(shows[k])
			if symbol < 0:
				draw_rect(Rect2(c - Vector2(icon, icon) * 0.4, Vector2(icon, icon) * 0.8), ui(Color(0.25, 0.3, 0.38, 0.5)), false, 1.0)
				text("gamefont_super_tiny", "any", Vector2(c.x, c.y - 5 * u), "Center", DIM)
			else:
				_draw_symbol(symbol, Transform2D(0.0, c), icon, 1.0)
				draw_set_transform_matrix(Transform2D.IDENTITY)
		var label := fit_text("gamefont_tiny", str(row.get("name", "")), area.size.x - 3 * (icon + 3 * u) - 70 * u)
		text("gamefont_tiny", label, Vector2(x + 3 * (icon + 3 * u) + 6 * u, ry + 6 * u), "Left", TEXT)
		text("gamefont_small", "x%d" % int(row.get("multiplier", 0)), Vector2(area.end.x - 14 * u, ry + 3 * u), "Right",
				ACCENT if i == _win_row and _flash > 0.0 else TEXT)


# A symbol `size` across, centered on `at`'s origin (which may squash it,
# a drum's row), shaded down to `shade` (1: full).
func _draw_symbol(index: int, at: Transform2D, size_px: float, shade: float) -> void:
	if index < 0 or index >= SYMBOLS.size():
		return
	var s: Dictionary = SYMBOLS[index]
	var tint: Color = s["tint"]
	tint = Color(tint.r * shade, tint.g * shade, tint.b * shade, 1.0)
	var half := size_px * 0.5
	match index:
		DETONATOR:
			# The detonator's texture fills its square: a disc cut from it.
			var tex: Texture2D = art.texture(str(s["icon"]))
			draw_set_transform_matrix(at)
			var points := PackedVector2Array()
			var uvs := PackedVector2Array()
			for k in 28:
				var a := TAU * k / 28.0
				var dir := Vector2(cos(a), sin(a))
				points.append(dir * half * 0.86)
				uvs.append(Vector2(0.5, 0.5) + dir * 0.46)
			if tex != null:
				draw_colored_polygon(points, tint, uvs, tex)
			else:
				draw_colored_polygon(points, Color(0.5, 0.5, 0.5) * shade)
		SABER:
			_draw_saber(at, size_px, shade)
		_:
			draw_set_transform_matrix(at)
			art.draw_icon(self, str(s["icon"]), Rect2(-half, -half, size_px, size_px), tint)


# The lightsaber: the hero bar's hilt with its blade glowing, laid
# corner to corner.
func _draw_saber(at: Transform2D, size_px: float, shade: float) -> void:
	draw_set_transform_matrix(at * Transform2D(-PI * 0.25, Vector2.ZERO))
	var length := size_px * 1.45
	var hilt_len := length * 0.42
	var hilt_h := hilt_len * 0.25
	var x0 := -length * 0.5
	var blade_x := x0 + hilt_len * 0.94
	var blade := Rect2(blade_x, -hilt_h * 0.55, length * 0.5 - blade_x, hilt_h * 1.1)
	art.draw_icon(self, "hud_herobar_saberglow", blade, Color(BLADE.r * shade, BLADE.g * shade, BLADE.b * shade, 0.95))
	art.draw_icon(self, "hud_herobar_saberglow", Rect2(blade_x, -hilt_h * 0.18, blade.size.x * 0.97, hilt_h * 0.36),
			Color(shade, shade, shade, 1.0))
	art.draw_icon(self, "hud_herobar_saberhilt", Rect2(x0, -hilt_h * 0.5, hilt_len, hilt_h), Color(shade, shade, shade, 1.0))


static func _cr(n: int) -> String:
	var digits := str(absi(n))
	var out := ""
	while digits.length() > 3:
		out = "," + digits.right(3) + out
		digits = digits.left(digits.length() - 3)
	return ("-" if n < 0 else "") + digits + out


func _on_click(id: String, _at: Vector2) -> void:
	if id == "close":
		closed.emit()
	elif id == "pull":
		_pull()
	elif id.begins_with("bet:") and not _spinning:
		_bet_index = int(id.substr(4))
		_sound("shell_select_unit")


func _gui_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo \
			and (event as InputEventKey).keycode == KEY_SPACE:  # (Enter: the chat)
		_pull()
		queue_redraw()
		accept_event()
		return
	super._gui_input(event)
