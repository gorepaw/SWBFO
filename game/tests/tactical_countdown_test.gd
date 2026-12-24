# Bug report 220 ("it seems like sometimes if i mash Q the cooldown on my
# tactical will go up instead of down for a sec, never enough to stop it from
# decreasing overall though"): the open world's tactical refill ring and its
# seconds (BattleUI.tactical_countdown, from the status's tactical_next: the
# server's wait rounded up to whole seconds, a snapshot and half a round trip
# late).
# 1. A frame at a time: first seen from the middle of the server's second, a
#    new wait from its top, brought down to the server's seconds when above
#    them, held at the second under theirs when run ahead of them (it was put
#    back up to the middle of their second), none when there's no wait.
# 2. Played out against a server ticking at 30 a second, its snapshots ~50 ms
#    late and jittered, the client at ~19 frames a second with hitches, a
#    charge thrown as soon as it's in (Q mashed), from 40 starting points:
#    within a wait the ring and its seconds never go up, the seconds are the
#    server's or the one under, and the ring is within a second (and the lag)
#    of the real wait. The old rule, played out the same, did go up (the
#    report), so the run is one that shows it.
extends SceneTree

const BattleUIScript = preload("res://scenes/battle_ui.gd")
const RECHARGE := 20.0  # core tactical_recharge_seconds
const TICK := 1.0 / 30.0


func _fail(msg: String) -> void:
	push_error("tactical_countdown_test: " + msg)
	quit(1)


# The rule before bug report 220's fix.
static func _old_countdown(left: float, next: int, delta: float) -> float:
	left = maxf(0.0, left - delta)
	if absf(left - float(next) + 0.5) > 0.75:
		left = float(next) - 0.5
	return left


func _tc(left: float, followed: int, next: int, delta: float) -> float:
	return BattleUIScript.tactical_countdown(left, followed, next, delta)


func _near(a: float, b: float) -> bool:
	return absf(a - b) < 1e-5


# Plays one run out: returns {"ups": upward steps within a wait, "error": a
# failure ("" none)}.
func _play(seed_value: int, use_old: bool) -> Dictionary:
	var rng := RandomNumberGenerator.new()
	rng.seed = seed_value
	# The server: a one-charge tactical, empty, part way into its wait.
	var timer := rng.randf_range(0.0, RECHARGE)
	var charges := 0
	var server_time := 0.0
	var sent: Array = []  # [arrives at, tick, tactical_next, real wait left, built at]
	var tick := 0
	# The client.
	var now := 0.0
	var newest_tick := -1
	var next := 0
	var real := 0.0  # the real wait when that status was built
	var built := 0.0  # and when
	var left := 0.0
	var followed := 0
	var shown := -1
	var shown_left := INF
	var ups := 0
	var throw_at := INF
	while now < 90.0:
		var delta := 1.0 / 19.0 + rng.randf_range(-0.012, 0.03)
		if rng.randf() < 0.02:
			delta += rng.randf_range(0.15, 0.3)  # a hitch
		now += delta
		# The server's ticks up to now (tactical_recharge_seconds' rule, and
		# the status's whole seconds, as core/src/server.cpp has them).
		while server_time + TICK <= now:
			server_time += TICK
			tick += 1
			if server_time >= throw_at and charges > 0:
				charges = 0  # thrown (Q mashed)
				throw_at = INF
			if charges < 1:
				timer += TICK
				if timer >= RECHARGE:
					timer -= RECHARGE
					charges = 1
					throw_at = server_time + 0.1 + rng.randf_range(0.0, 0.3)  # seen, and Q's already down
			else:
				timer = 0.0
			var status := clampi(ceili(RECHARGE - timer), 1, 255) if charges < 1 else 0
			if rng.randf() < 0.97:  # (some lost)
				sent.append([server_time + 0.05 + rng.randf_range(0.0, 0.06), tick, status, RECHARGE - timer, server_time])
		# The snapshots in by now: only the newest counts (GameClient::take_snapshot).
		var keep: Array = []
		for s: Array in sent:
			if float(s[0]) <= now:
				if int(s[1]) > newest_tick:
					newest_tick = int(s[1])
					next = int(s[2])
					real = float(s[3])
					built = float(s[4])
			else:
				keep.append(s)
		sent = keep
		var age := now - built
		var real_now := real - age  # (that wait's, run on)
		# The HUD's frame (BattleUI._update_bf2_hud).
		if next <= 0:
			left = 0.0
			followed = 0
			shown = -1
			shown_left = INF
			continue
		var new_wait := next > followed
		left = _old_countdown(left, next, delta) if use_old else _tc(left, followed, next, delta)
		followed = next
		var seconds := ceili(left)
		if new_wait:
			shown = seconds
			shown_left = left
			continue
		if seconds > shown or left > shown_left + 1e-6:
			ups += 1
			if not use_old:
				return {"ups": ups, "error": "seed %d at %.2f s: went up from %d (%.3f) to %d (%.3f), the server's %d" % [
						seed_value, now, shown, shown_left, seconds, left, next]}
		if not use_old:
			if seconds != next and seconds != next - 1:
				return {"ups": ups, "error": "seed %d at %.2f s: shows %d, the server's %d" % [seed_value, now, seconds, next]}
			if left - real_now > 1.0 + age + 1e-4 or real_now - left > 1.0 + 1e-4:
				return {"ups": ups, "error": "seed %d at %.2f s: shows %.3f, the real wait %.3f (%.3f s late)" % [
						seed_value, now, left, real_now, age]}
		shown = seconds
		shown_left = left
	return {"ups": ups, "error": ""}


func _initialize() -> void:
	# 1. A frame at a time.
	if not _near(_tc(0.0, 0, 18, 0.05), 17.5):
		return _fail("first seen: %f, wanted the middle of its second" % _tc(0.0, 0, 18, 0.05))
	if not _near(_tc(0.3, 1, 20, 0.05), 20.0):
		return _fail("a new wait begun: %f, wanted its top" % _tc(0.3, 1, 20, 0.05))
	if not _near(_tc(17.9, 17, 17, 0.05), 17.0):
		return _fail("above the server's seconds: %f, wanted them" % _tc(17.9, 17, 17, 0.05))
	if not _near(_tc(16.5, 17, 17, 0.05), 16.45):
		return _fail("within the server's second: %f, wanted it run down" % _tc(16.5, 17, 17, 0.05))
	if not _near(_tc(16.02, 17, 17, 0.05), 16.0):
		return _fail("run ahead of the server's seconds: %f, wanted the second under theirs" % _tc(16.02, 17, 17, 0.05))
	# The report's frame: ahead of the server's late 17 (15.78), the old rule
	# put it back up to 16.5 (the 16 shown went to 17); now it holds.
	if not _near(_old_countdown(15.78, 17, 0.053), 16.5):
		return _fail("the old rule's frame isn't the report's")
	var held := _tc(15.78, 17, 17, 0.053)
	if held > 15.78 or ceili(held) > 16:
		return _fail("ahead of the server's seconds it went up: %f" % held)
	if _tc(4.0, 5, 0, 0.05) != 0.0:
		return _fail("no wait, yet a countdown")

	# 2. Played out.
	var old_ups := 0
	for seed_value in 40:
		var run := _play(1000 + seed_value, false)
		if str(run["error"]) != "":
			return _fail(str(run["error"]))
		old_ups += int(_play(1000 + seed_value, true)["ups"])
	if old_ups == 0:
		return _fail("the old rule never went up in these runs: they don't show the report")
	print("tactical_countdown_test: all passed (the old rule went up %d times in the same runs)" % old_ups)
	quit(0)
