# The Jubilee Wheel: a town's roulette wheel (a "gambling" service named
# "Roulette Wheel"; Galaxies called its roulette the Jubilee Wheel), in
# Battlefront II's frame. The wheel is Galaxies' own (its numbered ring from
# texture/ui_gambling.dds, game/ui/swg_ui_files.txt), turning in a bowl drawn
# to match; the betting table beside it is in Battlefront's style. One bet a
# spin: a number, a colour, odd or even, low or high, a dozen or a column.
#
# The server spins (ServiceRequest::roulette_spin) and says where the ball
# fell (SwbfoClient.get_roulette_spin()); the ball rolls until it answers,
# then drops into that pocket. The odds and pays are the server's
# (core/include/swbfo/core/roulette.h, SwbfoClient.get_roulette_wheel()).
# Under the spin button, the character's lifetime record at the wheels
# (the spin's lifetime_spins, _staked and _paid, which the server keeps),
# brought up to date as each ball comes to rest.
#
#   screen.open_wheel(name, detail, client.get_roulette_wheel(), client.get_roulette_spin())
#   screen.credits = ...; screen.last_spin = client.get_roulette_spin()   # each frame
#   screen.audio = bf2_audio                                              # optional
#   signal service_requested(ROULETTE_SPIN, spot, stake, 0)
extends "res://ui/bf2_screen.gd"

signal service_requested(action: int, id: String, amount: int, item_id: int)
signal closed

const ROULETTE_SPIN := 13  # net::ServiceRequest::roulette_spin
const WHEEL_TEXTURE := "res://imported_assets/ui/swg/ui_gambling.dds"

# Galaxies' wheel in its texture (measured): the numbered ring's centre and
# radii in pixels of the 512 square, and the zero's angle (y down).
const RING_CENTER := Vector2(242.41, 264.18)
const RING_INNER := 188.0
const RING_OUTER := 245.0
const POCKET_RADIUS := 195.0   # where a ball sits: the ring's inner band
const ZERO_ANGLE := -2.15810   # -123.65 degrees
const TEXTURE_SIZE := 512.0

# Its colours, for the table (sampled from the ring).
const BLUE := Color(0.07, 0.72, 0.74)
const ORANGE := Color(0.62, 0.2, 0.02)
const GREEN := Color(0.14, 0.58, 0.22)

const DEFAULT_WHEEL := [0, 32, 15, 19, 4, 21, 2, 25, 17, 34, 6, 27, 13, 36, 11, 30, 8, 23, 10,
		5, 24, 16, 33, 1, 20, 14, 31, 9, 22, 18, 29, 7, 28, 12, 35, 3, 26]
const DEFAULT_STAKES := [10, 20, 50, 100]

# The show.
const IDLE_SPEED := 0.12     # rad/s the wheel turns at rest
const SPIN_SPEED := 2.4      # rad/s when spun
const WHEEL_SLOWING := 4.0   # s, the wheel's slowing (exponential)
const BALL_SPEED := -12.0    # rad/s round the wheel (against it) when thrown
const MIN_ROLL := 1.6        # s the ball rolls before it starts to fall
const FALL := 4.2            # s (about) from then to its pocket
const SETTLE := 0.45         # s of rattling in the pocket
const NO_ANSWER := 3.5       # s to wait for the server's spin
const HISTORY := 12          # past numbers shown
const RECORD_ROW := 22.0     # u from the lifetime record's first row to its second

var title := "Roulette Wheel"
var detail := ""
var credits := 0
var last_spin := {}
var audio: RefCounted = null  # Bf2Audio, for the wheel's sounds

var _rules := {}
var _wheel_texture: Texture2D
var _stake_index := 0
var _spot := "blue"
var _phi := 0.0               # the wheel's turn (rad, clockwise)
var _omega := IDLE_SPEED
var _spun_at := -100.0
var _ball := 0.0              # the ball's angle on the wheel (rad, the texture's)
var _ball_r := POCKET_RADIUS  # its distance from the hub (texture pixels)
var _ball_state := "rest"     # rest, roll, fall, settle
var _ball_speed := 0.0
var _fall_from := 0.0
var _fall_to := 0.0
var _fall_t0 := 0.0
var _fall_dur := 1.0
var _bounces := 0
var _spinning := false
var _awaiting := false
var _asked_serial := 0
var _asked_at := -100.0
var _clock := 0.0
var _spin_credits := 0
var _result := {}
var _history: Array = []      # past pockets, newest first
var _message := ""
var _message_color := TEXT
var _flash := 0.0
var _win_shown := 0.0
var _win_target := 0
var _rng := RandomNumberGenerator.new()
var _record := {}             # the lifetime record shown: last_spin's, as of the last ball to come to rest


func open_wheel(p_title: String, p_detail: String, rules: Dictionary, spin: Dictionary) -> void:
	title = p_title
	detail = p_detail
	_rules = rules
	last_spin = spin
	_record = spin
	_asked_serial = int(spin.get("serial", 0))
	_stake_index = clampi(_stake_index, 0, _stakes().size() - 1)
	_spinning = false
	_awaiting = false
	_result = {}
	_flash = 0.0
	_win_target = 0
	_win_shown = 0.0
	_omega = IDLE_SPEED
	_ball_state = "rest"
	_ball_r = POCKET_RADIUS
	if int(spin.get("serial", 0)) > 0:
		_ball = _pocket_angle(int(spin.get("pocket", 0)))
	_message = "Place your bet and spin."
	_message_color = DIM
	_rng.randomize()
	if _wheel_texture == null and FileAccess.file_exists(WHEEL_TEXTURE):
		var image := Image.new()
		if image.load_dds_from_buffer(FileAccess.get_file_as_bytes(WHEEL_TEXTURE)) == OK and not image.is_empty():
			if image.is_compressed():
				image.decompress()
			_wheel_texture = ImageTexture.create_from_image(image)
	visible = true
	if is_inside_tree():
		grab_focus()  # (the space bar spins)
	queue_redraw()


func _stakes() -> Array:
	var stakes: Array = _rules.get("stakes", [])
	return stakes if not stakes.is_empty() else DEFAULT_STAKES


func _stake() -> int:
	return int(_stakes()[clampi(_stake_index, 0, _stakes().size() - 1)])


func _wheel() -> Array:
	var wheel: Array = _rules.get("wheel", [])
	return wheel if wheel.size() == 37 else DEFAULT_WHEEL


func _is_blue(n: int) -> bool:
	var blue: Array = _rules.get("blue", [])
	if blue.size() == 37:
		return bool(blue[n])
	return n in [1, 3, 5, 7, 9, 12, 14, 16, 18, 19, 21, 23, 25, 27, 30, 32, 34, 36]


func _color_of(n: int) -> Color:
	return GREEN if n == 0 else (BLUE if _is_blue(n) else ORANGE)


func _color_name(n: int) -> String:
	return "Jubilee" if n == 0 else ("Blue" if _is_blue(n) else "Orange")


# A pocket's angle on the wheel (the texture's, y down).
func _pocket_angle(n: int) -> float:
	return ZERO_ANGLE + _wheel().find(n) * TAU / 37.0


static func spot_name(spot: String) -> String:
	if spot.begins_with("n"):
		return spot.substr(1)
	match spot:
		"blue": return "Blue"
		"orange": return "Orange"
		"odd": return "Odd"
		"even": return "Even"
		"low": return "1 to 18"
		"high": return "19 to 36"
		"d1": return "1st 12"
		"d2": return "2nd 12"
		"d3": return "3rd 12"
		"c1": return "Column of 1"
		"c2": return "Column of 2"
		"c3": return "Column of 3"
	return spot


func _spot_pays(spot: String) -> String:
	if spot.begins_with("n"):
		return "a number pays 37 to 1"
	if spot.begins_with("d") or spot.begins_with("c"):
		return "pays 2 to 1; on the zero, the stake and a tenth back"
	return "pays 1 to 1; on the zero, the stake and a tenth back"


# Whether `spot` wins on `n` (for the table's lights; the server decides pays).
func _spot_wins(spot: String, n: int) -> bool:
	if spot.begins_with("n"):
		return int(spot.substr(1)) == n
	if n == 0:
		return false
	match spot:
		"blue": return _is_blue(n)
		"orange": return not _is_blue(n)
		"odd": return n % 2 == 1
		"even": return n % 2 == 0
		"low": return n <= 18
		"high": return n >= 19
	if spot.length() == 2:
		var which := int(spot.substr(1)) - 1
		return (n - 1) / 12 == which if spot.begins_with("d") else (n - 1) % 3 == which
	return false


func _sound(sound_name: String) -> void:
	if audio != null:
		audio.play_2d(sound_name)


# --- the play -------------------------------------------------------------

func _spin() -> void:
	if _spinning:
		return
	var stake := _stake()
	if _clock - _asked_at < float(_rules.get("interval", 6.0)):
		return
	if credits < stake:
		_message = "You need %s Cr on you to bet that." % _cr(stake)
		_message_color = Color(1.0, 0.45, 0.35)
		_sound("com_weap_inf_weapon_empty")
		return
	service_requested.emit(ROULETTE_SPIN, _spot, stake, 0)
	_spinning = true
	_awaiting = true
	_asked_serial = int(last_spin.get("serial", 0))
	_asked_at = _clock
	_spun_at = _clock
	_spin_credits = credits - stake
	_result = {}
	_flash = 0.0
	_win_target = 0
	_win_shown = 0.0
	_ball_state = "roll"
	_ball_r = RING_OUTER * 1.1
	_ball_speed = BALL_SPEED
	_bounces = 0
	_message = "The wheel begins to spin..."
	_message_color = TEXT
	_sound("com_weap_throw")


func _process(delta: float) -> void:
	if not visible:
		return
	_clock += delta
	# The wheel: spun up, then slowing back to its drift.
	var since := _clock - _spun_at
	_omega = IDLE_SPEED + (SPIN_SPEED - IDLE_SPEED) * exp(-maxf(0.0, since) / WHEEL_SLOWING) if since >= 0.0 else IDLE_SPEED
	_phi = fmod(_phi + _omega * delta, TAU)
	if _awaiting:
		if int(last_spin.get("serial", 0)) != _asked_serial:
			_awaiting = false
			_asked_serial = int(last_spin.get("serial", 0))
			_result = last_spin.duplicate(true)
		elif _clock - _asked_at > NO_ANSWER:
			_awaiting = false
			_spinning = false
			_ball_state = "rest"
			_ball_r = POCKET_RADIUS
			_message = "The wheel didn't take the bet."
			_message_color = Color(1.0, 0.45, 0.35)
	elif not _spinning and int(last_spin.get("serial", 0)) != _asked_serial:
		# An answer after we'd given up on it: the ball lies where it fell.
		_asked_serial = int(last_spin.get("serial", 0))
		_result = last_spin.duplicate(true)
		_ball = _pocket_angle(int(_result.get("pocket", 0)))
		_ball_r = POCKET_RADIUS
		_spinning = true
		_settle()
	_roll(delta)
	if not _spinning and not _awaiting:
		# (Not while the ball rolls: the record would give the spin away.)
		_record = last_spin
	if _flash > 0.0:
		_flash = maxf(0.0, _flash - delta)
	if _win_shown < float(_win_target):
		_win_shown = minf(float(_win_target), _win_shown + maxf(float(_win_target), 1.0) * delta * 1.1)
	queue_redraw()


# The ball: rolling round the bowl against the wheel, then (the answer in,
# its time up) slowing and dropping onto its pocket, then rattling still.
func _roll(delta: float) -> void:
	match _ball_state:
		"roll":
			var since := _clock - _spun_at
			# (Its speed on the wheel: its own against the wheel's, both slowing.)
			_ball_speed = BALL_SPEED * (0.55 + 0.45 * exp(-since / 2.0)) - _omega
			_ball = fmod(_ball + _ball_speed * delta, TAU)
			if not _result.is_empty() and since >= MIN_ROLL:
				# Ease out from this speed onto the pocket, far enough round
				# (cubic: it starts at this speed).
				var target := _pocket_angle(int(_result.get("pocket", 0)))
				var direction := signf(_ball_speed)
				var at_least := absf(_ball_speed) * FALL / 3.0
				var gap := fposmod((target - _ball) * direction, TAU)
				while gap < at_least:
					gap += TAU
				_fall_from = _ball
				_fall_to = _ball + direction * gap
				_fall_dur = 3.0 * gap / absf(_ball_speed)
				_fall_t0 = _clock
				_ball_state = "fall"
				_message = "The wheel slows down..."
		"fall":
			var t := clampf((_clock - _fall_t0) / maxf(0.01, _fall_dur), 0.0, 1.0)
			_ball = lerpf(_fall_from, _fall_to, 1.0 - pow(1.0 - t, 3.0))
			# Off the track and down into the pockets over the middle of its
			# fall, hopping as it goes.
			var drop := clampf((t - 0.45) / 0.4, 0.0, 1.0)
			var hop := sin(drop * PI * 3.0) * (1.0 - drop) * 10.0 if drop > 0.0 and drop < 1.0 else 0.0
			_ball_r = lerpf(RING_OUTER * 1.1, POCKET_RADIUS, smoothstep(0.0, 1.0, drop)) + absf(hop)
			var bounces := int(drop * 3.0)
			if drop > 0.0 and bounces > _bounces and bounces <= 3:
				_bounces = bounces
				_sound("com_weap_inf_grenade_bounce")
			if t >= 1.0:
				_ball = fposmod(_fall_to, TAU)
				_ball_r = POCKET_RADIUS
				_ball_state = "settle"
				_fall_t0 = _clock
				_sound("com_weap_mine_land")
		"settle":
			var t := clampf((_clock - _fall_t0) / SETTLE, 0.0, 1.0)
			_ball = fposmod(_fall_to, TAU) + 0.03 * sin(t * PI * 4.0) * (1.0 - t)
			if t >= 1.0:
				_ball = fposmod(_fall_to, TAU)
				_ball_state = "rest"
				_settle()


# The ball at rest: what the bet paid.
func _settle() -> void:
	_spinning = false
	if _result.is_empty():
		return
	var pocket := int(_result.get("pocket", 0))
	var spot := str(_result.get("spot", ""))
	var stake := int(_result.get("stake", 0))
	var payout := int(_result.get("payout", 0))
	_history.push_front(pocket)
	if _history.size() > HISTORY:
		_history.resize(HISTORY)
	_win_target = payout
	_win_shown = 0.0
	var fell := "%d %s." % [pocket, _color_name(pocket)] if pocket != 0 else "0, the Jubilee."
	if payout <= 0:
		_message = "%s  No luck on %s." % [fell, spot_name(spot)]
		_message_color = DIM
	elif pocket == 0 and not spot.begins_with("n"):
		_message = "%s  %s comes back with a tenth on top: %s Cr." % [fell, spot_name(spot), _cr(payout)]
		_message_color = ACCENT
		_flash = 1.6
		_sound("com_weap_ammo_pickup")
	elif spot.begins_with("n"):
		_message = "* WINNER *   %s  %s pays %s Cr!" % [fell, spot_name(spot), _cr(payout)]
		_message_color = ACCENT
		_flash = 3.5
		_sound("com_blg_commandpost_capture")
	else:
		_message = "* WINNER *   %s  %s pays %s Cr." % [fell, spot_name(spot), _cr(payout)]
		_message_color = ACCENT
		_flash = 2.0
		_sound("com_weap_powerup_pickup")
	if stake > 0 and payout > stake * 10:
		_sound("com_inf_saber_on")


# --- painting -------------------------------------------------------------

func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := placed(820, 520, Vector2(0, 14))
	text("gamefont_large", title.to_upper(), Vector2(box.get_center().x, box.position.y - 42 * u), "Center", ACCENT)
	draw_rect(box, ui(Color(0.04, 0.05, 0.07, 1.0)))
	frame(box)
	button(Rect2(box.end.x - 110 * u, box.position.y + 12 * u, 92 * u, 28 * u), "Close", "close", false, true)
	var x0 := box.position.x + 22 * u
	text("gamefont_medium", detail if detail != "" else "Jubilee Wheel", Vector2(x0, box.position.y + 14 * u), "Left", TEXT)
	text("gamefont_tiny", "Jubilee Wheel  -  single zero, one bet a spin  -  +1 standing with this town a spin", Vector2(x0, box.position.y + 40 * u), "Left", DIM)

	var hub := Vector2(box.position.x + 196 * u, box.position.y + 242 * u)
	_paint_wheel(hub, 140.0 * u)
	_paint_history(Vector2(box.position.x + 30 * u, box.position.y + 446 * u), 330.0 * u)

	var table := Rect2(box.position.x + 388 * u, box.position.y + 70 * u, box.end.x - box.position.x - 410 * u, 168 * u)
	_paint_table(table)

	# The bet, the stake, the spin.
	var y := table.end.y + 22 * u
	var left := table.position.x
	var right := table.end.x
	var shown := _spin_credits if _spinning else credits
	text("gamefont_small", "On you", Vector2(left, y), "Left", DIM)
	text("gamefont_small", "%s Cr" % _cr(shown), Vector2(left + 64 * u, y), "Left", TEXT)
	text("gamefont_small", "This spin", Vector2(right - 120 * u, y), "Right", DIM)
	text("gamefont_small", "%s Cr" % _cr(int(_win_shown)), Vector2(right, y), "Right", ACCENT if _win_target > 0 else DIM)
	y += 30 * u
	text("gamefont_small", "Bet", Vector2(left, y + 2 * u), "Left", DIM)
	text("gamefont_small", spot_name(_spot), Vector2(left + 64 * u, y + 2 * u), "Left", ACCENT)
	text("gamefont_tiny", _spot_pays(_spot), Vector2(left + 64 * u, y + 24 * u), "Left", DIM)
	y += 50 * u
	text("gamefont_small", "Stake", Vector2(left, y + 5 * u), "Left", DIM)
	var stakes := _stakes()
	var bw := 64.0 * u
	for i in stakes.size():
		var bx := right - (stakes.size() - i) * (bw + 8 * u) + 8 * u
		button(Rect2(bx, y, bw, 28 * u), str(stakes[i]), "stake:%d" % i, i == _stake_index, false, not _spinning)
	y += 42 * u
	button(Rect2(left, y, right - left, 40 * u),
			"Rolling..." if _spinning else "Spin  (%s Cr on %s)" % [_cr(_stake()), spot_name(_spot)],
			"spin", false, true, not _spinning)
	# The lifetime record, between the spin button and the result line.
	_paint_record(Rect2(left, y + 54 * u, right - left, RECORD_ROW * u + art.line_height("gamefont_small", u)))

	if _message != "":
		var pulse := 1.0
		if _flash > 0.0 and _message_color == ACCENT:
			pulse = 0.75 + 0.25 * sin(_clock * 12.0)
		text("gamefont_small", _message, Vector2(box.get_center().x, box.end.y - 32 * u), "Center",
				Color(_message_color, _message_color.a * pulse))


# The lifetime record in `area`, two rows: "Lifetime" and the spins over
# what the wheels have paid and the net (paid less staked), the paid figure
# cut short before it reaches the net.
func _paint_record(area: Rect2) -> void:
	var spins := int(_record.get("lifetime_spins", 0))
	var staked := int(_record.get("lifetime_staked", 0))
	var paid := int(_record.get("lifetime_paid", 0))
	var net := paid - staked
	var second := area.position.y + RECORD_ROW * u
	text("gamefont_small", "Lifetime", area.position, "Left", DIM)
	text("gamefont_small", "%s spin%s" % [_cr(spins), "" if spins == 1 else "s"], Vector2(area.end.x, area.position.y),
			"Right", TEXT)
	var net_value := "%s%s Cr" % ["+" if net > 0 else "", _cr(net)]
	var net_label_right: float = area.end.x - art.text_width("gamefont_small", net_value, u) - 8 * u
	text("gamefont_small", net_value, Vector2(area.end.x, second), "Right",
			ACCENT if net > 0 else (Color(1.0, 0.45, 0.35) if net < 0 else TEXT))
	text("gamefont_small", "Net", Vector2(net_label_right, second), "Right", DIM)
	text("gamefont_small", "Won", Vector2(area.position.x, second), "Left", DIM)
	var paid_x: float = area.position.x + art.text_width("gamefont_small", "Won", u) + 10 * u
	var room: float = net_label_right - art.text_width("gamefont_small", "Net", u) - 16 * u - paid_x
	text("gamefont_small", fit_text("gamefont_small", "%s Cr" % _cr(paid), room), Vector2(paid_x, second), "Left", TEXT)


# The wheel in its bowl, `radius` to its numbers' outer edge, and the ball.
func _paint_wheel(hub: Vector2, radius: float) -> void:
	var px := radius / RING_OUTER  # screen per texture pixel
	# The bowl: a steel rim, the ball's track, a shadowed slope to the ring.
	draw_circle(hub, radius * 1.24, ui(Color(0.2, 0.23, 0.29)))
	draw_circle(hub, radius * 1.2, ui(Color(0.07, 0.08, 0.11)))
	draw_arc(hub, radius * 1.2, 0, TAU, 96, ui(Color(0.42, 0.46, 0.54)), 2.0 * u, true)
	draw_circle(hub, radius * 1.15, ui(Color(0.11, 0.12, 0.16)))
	draw_arc(hub, radius * 1.02, 0, TAU, 96, ui(Color(0, 0, 0, 0.6)), 4.0 * u, true)
	# The turning part: Galaxies' numbered ring, and the cone and spokes inside.
	draw_set_transform(hub, _phi, Vector2.ONE)
	var inner := RING_INNER * px
	if _wheel_texture != null:
		var segments := 74
		var center_uv := RING_CENTER / TEXTURE_SIZE
		for k in segments:
			var a0 := TAU * k / segments
			var a1 := TAU * (k + 1) / segments
			var d0 := Vector2(cos(a0), sin(a0))
			var d1 := Vector2(cos(a1), sin(a1))
			var points := PackedVector2Array([d0 * inner, d0 * radius, d1 * radius, d1 * inner])
			var uvs := PackedVector2Array([center_uv + d0 * RING_INNER / TEXTURE_SIZE, center_uv + d0 * RING_OUTER / TEXTURE_SIZE,
					center_uv + d1 * RING_OUTER / TEXTURE_SIZE, center_uv + d1 * RING_INNER / TEXTURE_SIZE])
			draw_colored_polygon(points, Color.WHITE, uvs, _wheel_texture)
	else:
		# (Galaxies' wheel not exported: its pockets drawn plainly.)
		var wheel := _wheel()
		for i in 37:
			var a0 := ZERO_ANGLE + (i - 0.5) * TAU / 37.0
			var a1 := a0 + TAU / 37.0
			var n := int(wheel[i])
			var points := PackedVector2Array([Vector2(cos(a0), sin(a0)) * inner, Vector2(cos(a0), sin(a0)) * radius,
					Vector2(cos(a1), sin(a1)) * radius, Vector2(cos(a1), sin(a1)) * inner])
			draw_colored_polygon(points, _color_of(n).darkened(0.1))
			var mid := (a0 + a1) * 0.5
			text("gamefont_super_tiny", str(n), Vector2(cos(mid), sin(mid)) * (inner + radius) * 0.5 - Vector2(0, 5 * u), "Center", TEXT)
	draw_circle(Vector2.ZERO, inner, ui(Color(0.13, 0.15, 0.2)))
	draw_circle(Vector2.ZERO, inner * 0.78, ui(Color(0.17, 0.2, 0.26)))
	draw_arc(Vector2.ZERO, inner, 0, TAU, 72, ui(Color(0.45, 0.5, 0.58)), 2.0 * u, true)
	for k in 4:
		var a := TAU * k / 4.0
		var d := Vector2(cos(a), sin(a))
		draw_line(d * inner * 0.16, d * inner * 0.62, ui(Color(0.55, 0.6, 0.68)), 5.0 * u, true)
		draw_circle(d * inner * 0.62, 5.0 * u, ui(Color(0.75, 0.62, 0.3)))
	draw_circle(Vector2.ZERO, inner * 0.2, ui(Color(0.28, 0.32, 0.4)))
	draw_circle(Vector2.ZERO, inner * 0.12, ui(Color(0.75, 0.62, 0.3)))
	draw_set_transform_matrix(Transform2D.IDENTITY)
	# The pocket the ball lies in, lit while its win shows.
	if _flash > 0.0 and not _result.is_empty() and _ball_state == "rest":
		var at := hub + Vector2(cos(_phi + _ball), sin(_phi + _ball)) * ((RING_INNER + RING_OUTER) * 0.5 * px)
		art.draw_icon(self, "lightglow", Rect2(at - Vector2(30, 30) * u, Vector2(60, 60) * u),
				Color(ACCENT, 0.5 + 0.4 * sin(_clock * 10.0)))
	# The ball.
	var ball := hub + Vector2(cos(_phi + _ball), sin(_phi + _ball)) * (_ball_r * px)
	var ball_size := 7.0 * u
	draw_circle(ball + Vector2(1.5, 2.0) * u, ball_size, ui(Color(0, 0, 0, 0.45)))
	draw_circle(ball, ball_size, ui(Color(0.86, 0.88, 0.9)))
	draw_circle(ball - Vector2(2.2, 2.2) * u, ball_size * 0.42, ui(Color(1, 1, 1)))


func _paint_history(at: Vector2, width: float) -> void:
	text("gamefont_tiny", "Last numbers", at - Vector2(0, 20 * u), "Left", DIM)
	var cell := minf(26.0 * u, width / HISTORY)
	for i in _history.size():
		var n := int(_history[i])
		var r := Rect2(at + Vector2(i * cell, 0), Vector2(cell - 3 * u, cell - 3 * u))
		draw_rect(r, _color_of(n).darkened(0.15) if i > 0 else _color_of(n))
		if i == 0:
			draw_rect(r, ui(ACCENT), false, 2.0 * u)
		text("gamefont_super_tiny", str(n), Vector2(r.get_center().x, r.position.y + 6 * u), "Center", TEXT)


# The betting table, Battlefront-plain: the zero, three rows of twelve
# numbers and their columns' bets, the dozens, the even-money bets.
func _paint_table(area: Rect2) -> void:
	draw_rect(area.grow(10 * u), ui(Color(0.06, 0.08, 0.11, 1.0)))
	frame(area.grow(10 * u), "border_popup")
	var zero_w := 28.0 * u
	var column_w := 34.0 * u
	var cell_w := (area.size.x - zero_w - column_w) / 12.0
	var cell_h := 30.0 * u
	var lit := -1  # the number the ball lies on, while its win shows
	if not _result.is_empty() and not _spinning and _ball_state == "rest":
		lit = int(_result.get("pocket", -1))
	var top := area.position.y
	_spot_cell(Rect2(area.position.x, top, zero_w, cell_h * 3), "n0", "0", GREEN, lit == 0)
	for col in 12:
		for row in 3:
			var n := col * 3 + (3 - row)
			var r := Rect2(area.position.x + zero_w + col * cell_w, top + row * cell_h, cell_w, cell_h)
			_spot_cell(r, "n%d" % n, str(n), _color_of(n), lit == n)
	for row in 3:
		var spot := "c%d" % (3 - row)
		_spot_cell(Rect2(area.position.x + zero_w + 12 * cell_w, top + row * cell_h, column_w, cell_h), spot, "2:1",
				Color(0.16, 0.19, 0.25), lit > 0 and _spot_wins(spot, lit))
	var dozen_y := top + 3 * cell_h
	var dozen_h := 26.0 * u
	for d in 3:
		var spot := "d%d" % (d + 1)
		_spot_cell(Rect2(area.position.x + zero_w + d * 4 * cell_w, dozen_y, 4 * cell_w, dozen_h), spot, spot_name(spot),
				Color(0.16, 0.19, 0.25), lit > 0 and _spot_wins(spot, lit))
	var even_y := dozen_y + dozen_h
	var evens := [["low", "1-18"], ["even", "Even"], ["blue", ""], ["orange", ""], ["odd", "Odd"], ["high", "19-36"]]
	for i in evens.size():
		var spot: String = evens[i][0]
		var fill := BLUE if spot == "blue" else (ORANGE if spot == "orange" else Color(0.16, 0.19, 0.25))
		_spot_cell(Rect2(area.position.x + zero_w + i * 2 * cell_w, even_y, 2 * cell_w, dozen_h), spot, str(evens[i][1]),
				fill, lit > 0 and _spot_wins(spot, lit))


func _spot_cell(r: Rect2, spot: String, label: String, fill: Color, lit: bool) -> void:
	var hovered := _hover == "spot:" + spot and not _spinning
	var tone := fill.lightened(0.18) if hovered else fill
	draw_rect(r.grow(-1.0 * u), Color(tone, 0.9))
	draw_rect(r, ui(Color(0.45, 0.5, 0.58, 0.8)), false, 1.0 * u)
	if lit and _flash > 0.0:
		draw_rect(r.grow(-1.0 * u), ui(Color(ACCENT, 0.35 + 0.25 * sin(_clock * 12.0))))
		draw_rect(r, ui(ACCENT), false, 2.0 * u)
	if label != "":
		text("gamefont_tiny", label, Vector2(r.get_center().x, r.get_center().y - 7 * u), "Center", TEXT)
	if spot == _spot:
		# The chip: a disc with the stake on it (in the corner of a
		# labelled spot, clear of its label).
		var chip := minf(10.0 * u, minf(r.size.x, r.size.y) * 0.36)
		var c := r.get_center() if label == "" else r.position + Vector2(r.size.x - chip * 0.85, chip * 0.85)
		draw_circle(c + Vector2(1, 1.5) * u, chip, ui(Color(0, 0, 0, 0.5)))
		draw_circle(c, chip, ui(ACCENT))
		draw_arc(c, chip * 0.72, 0, TAU, 24, ui(Color(1, 1, 1, 0.85)), 1.5 * u, true)
		text("gamefont_super_tiny", str(_stake()), Vector2(c.x, c.y - 5 * u), "Center", Color(0.1, 0.08, 0.02))
	if not _spinning:
		region(r, "spot:" + spot)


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
	elif id == "spin":
		_spin()
	elif id.begins_with("stake:") and not _spinning:
		_stake_index = int(id.substr(6))
		_sound("shell_select_unit")
	elif id.begins_with("spot:") and not _spinning:
		_spot = id.substr(5)
		_sound("shell_select_unit")


func _gui_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo \
			and (event as InputEventKey).keycode == KEY_SPACE:  # (Enter: the chat)
		_spin()
		queue_redraw()
		accept_event()
		return
	super._gui_input(event)
