# Standard ammo is counted again (bug report 189). Checks the HUD's ammo
# readout (BattleUI.ammo_readout: the count up to 9,999, the infinity sign over
# it, "" meaning the sign, and the sign on backup power: report 342), the
# empty-trigger rule (GameSession._out_of_ammo: no click for standard guns),
# the backup-power notice once (GameSession.next_backup_notice),
# the Swap Ammo key (Settings.ACTIONS: swap_ammo on U, no other action on U,
# not F12 or End) and the swap order (GameSession.next_standard_ammo: plain
# cells first, then the special cells by name, one stack per kind, back round).
extends SceneTree

const BattleUI = preload("res://scenes/battle_ui.gd")
const GameSession = preload("res://scenes/game_session.gd")
const Settings = preload("res://ui/settings.gd")


func _fail(msg: String) -> void:
	push_error("ammo_hud_test: " + msg)
	quit(1)


func _initialize() -> void:
	var heat := {"projectile": "bolt", "rounds_per_clip": 0, "ammo_class": "standard"}
	var clip := {"projectile": "bolt", "rounds_per_clip": 30, "ammo_class": "standard"}
	var blade := {"projectile": "melee"}
	var heavy := {"projectile": "bolt", "rounds_per_clip": 1, "ammo_class": "heavy"}

	# The readout: a count up to 9,999 (a stack's most), the sign over it
	# (the owner, 2026-12-27: a 2,000-round stack showed as unlimited).
	if BattleUI.ammo_readout(heat, 0, 999) != "999":
		return _fail("999 rounds should read 999, got " + BattleUI.ammo_readout(heat, 0, 999))
	if BattleUI.ammo_readout(heat, 0, 2000) != "2000":
		return _fail("a new character's 2000 rounds should read 2000, got " + BattleUI.ammo_readout(heat, 0, 2000))
	if BattleUI.ammo_readout(heat, 0, 9999) != "9999":
		return _fail("a full 9999-round stack should read 9999")
	if BattleUI.ammo_readout(heat, 0, 10000) != "":
		return _fail("over 9999 rounds should show the infinity sign")
	# Run dry, a standard gun fires on backup power: the infinity sign, not 0
	# (the owner, 2026-12-28, report 342). A heavy one has no backup: 0.
	if BattleUI.ammo_readout(heat, 0, 0) != "":
		return _fail("a standard heat gun run dry is on backup power: the infinity sign")
	if BattleUI.ammo_readout(clip, 0, 0) != "":
		return _fail("a standard clip gun run dry is on backup power: the infinity sign")
	if BattleUI.ammo_readout(clip, 5, 0) != "0":
		return _fail("a standard clip gun on its last clip reads 0 spare (the clip is the ticks)")
	if BattleUI.ammo_readout(heavy, 0, 0) != "0":
		return _fail("a heavy launcher run dry should read 0, got " + BattleUI.ammo_readout(heavy, 0, 0))
	if not BattleUI.on_backup_power(heat, 0, 0) or not BattleUI.on_backup_power(clip, 0, 0):
		return _fail("a standard gun run dry is on backup power")
	if BattleUI.on_backup_power(heat, 0, -1) or BattleUI.on_backup_power(heat, 0, 3) \
			or BattleUI.on_backup_power(clip, 4, 0) or BattleUI.on_backup_power(heavy, 0, 0) \
			or BattleUI.on_backup_power(blade, 0, 0) or BattleUI.on_backup_power({}, 0, 0):
		return _fail("only a counted standard gun with nothing left is on backup power")
	if BattleUI.ammo_readout(heat, 0, -1) != "":
		return _fail("an uncounted gun should show the infinity sign")
	if BattleUI.ammo_readout(clip, 30, 170) != "170":
		return _fail("a clip gun with 200 rounds should read 170 (its spare; the clip is the ticks), got " + BattleUI.ammo_readout(clip, 30, 170))
	if BattleUI.ammo_readout(clip, 30, 9969) != "9969":
		return _fail("a clip gun with 9999 rounds should read its count")
	if BattleUI.ammo_readout(clip, 30, 9970) != "":
		return _fail("a clip gun with 10000 rounds should show the infinity sign")
	if BattleUI.ammo_readout(clip, 12, -1) != "":
		return _fail("an uncounted clip gun shows the infinity icon (no clip number)")
	if BattleUI.ammo_readout(blade, 0, 0) != "":
		return _fail("a blade has no count")

	# The empty trigger (its click): never a standard gun, which fires on
	# backup power (report 342); a heavy one still clicks run dry.
	if GameSession._out_of_ammo(heat, 0, 0) or GameSession._out_of_ammo(clip, 0, 0):
		return _fail("a standard gun run dry fires on backup power: no empty click")
	if GameSession._out_of_ammo(heat, 0, 5) or GameSession._out_of_ammo(heat, 0, -1):
		return _fail("a heat gun with rounds, or uncounted, isn't out")
	if GameSession._out_of_ammo({"projectile": "bolt", "rounds_per_clip": 0}, 0, 0):
		return _fail("a Battlefront gun on heat (no ammo class) is never out")
	var heavy_heat := {"projectile": "bolt", "rounds_per_clip": 0, "ammo_class": "heavy"}
	if not GameSession._out_of_ammo(heavy, 0, 0) or not GameSession._out_of_ammo(heavy_heat, 0, 0):
		return _fail("a heavy weapon run dry is out (clicks)")
	if GameSession._out_of_ammo(heavy, 1, 0):
		return _fail("a heavy weapon with a round loaded isn't out")
	if GameSession._out_of_ammo(blade, 0, 0):
		return _fail("a blade is never out")

	# The backup-power notice: once, on the first shot on backup power, not
	# every trigger pull (report 342: shown twice in a row); due again only
	# after the gun has had rounds.
	var st := GameSession.next_backup_notice(false, heat, 0, 0, false)
	if bool(st["show"]) or bool(st["shown"]):
		return _fail("on backup power without firing, nothing is said yet")
	st = GameSession.next_backup_notice(false, heat, 0, 0, true)
	if not bool(st["show"]) or not bool(st["shown"]):
		return _fail("the first shot on backup power should say so")
	for i in 5:
		st = GameSession.next_backup_notice(bool(st["shown"]), heat, 0, 0, true)
		if bool(st["show"]):
			return _fail("further shots on backup power shouldn't say it again")
	st = GameSession.next_backup_notice(bool(st["shown"]), clip, 0, 0, true)
	if bool(st["show"]):
		return _fail("switching to another standard gun on backup power shouldn't say it again")
	st = GameSession.next_backup_notice(bool(st["shown"]), heavy, 0, 0, true)
	if bool(st["show"]) or not bool(st["shown"]):
		return _fail("a heavy gun leaves the notice as it was")
	st = GameSession.next_backup_notice(bool(st["shown"]), heat, 0, -1, true)
	if bool(st["show"]) or not bool(st["shown"]):
		return _fail("an uncounted gun leaves the notice as it was")
	st = GameSession.next_backup_notice(bool(st["shown"]), heat, 0, 50, false)
	if bool(st["show"]) or bool(st["shown"]):
		return _fail("restocked rounds make the notice due again")
	st = GameSession.next_backup_notice(bool(st["shown"]), heat, 0, 0, true)
	if not bool(st["show"]):
		return _fail("run dry again, the first shot on backup power says so again")

	# The key: U, shown in the controls menu, nothing else on it.
	var found := false
	for action: Array in Settings.ACTIONS:
		if str(action[0]) == "swap_ammo":
			found = true
			if int(action[2]) != KEY_U:
				return _fail("Swap Ammo should default to U")
			if int(action[2]) == KEY_F12 or int(action[2]) == KEY_END:
				return _fail("Swap Ammo can't be F12 or End")
			if str(action[1]).is_empty():
				return _fail("Swap Ammo needs a label for the controls menu")
		elif action.size() > 2 and typeof(action[2]) == TYPE_INT and int(action[2]) == KEY_U:
			return _fail("U is also bound to " + str(action[0]))
	if not found:
		return _fail("no swap_ammo action in the controls")

	# The swap order.
	var defs := {
		"ammo_tibanna_standard": {"name": "Standard Tibanna Cells", "generic_ammo": true},
		"ammo_tibanna_burning": {"name": "Burning Tibanna Cells"},
		"ammo_tibanna_cryo": {"name": "Cryo Tibanna Cells"},
	}
	var inv := [
		{"id": 1, "def_id": "ammo_tibanna_standard", "quantity": 2000},
		{"id": 2, "def_id": "ammo_tibanna_cryo", "quantity": 40},
		{"id": 3, "def_id": "ammo_tibanna_burning", "quantity": 10},
		{"id": 4, "def_id": "ammo_tibanna_burning", "quantity": 90},
		{"id": 5, "def_id": "pistol_dl44", "quantity": 1},
		{"id": 6, "def_id": "ammo_tibanna_cryo", "quantity": 0},
	]
	if GameSession.next_standard_ammo(1, inv, defs) != 4:
		return _fail("plain cells should swap to the biggest Burning stack")
	if GameSession.next_standard_ammo(4, inv, defs) != 2:
		return _fail("Burning should swap to Cryo")
	if GameSession.next_standard_ammo(3, inv, defs) != 2:
		return _fail("a smaller Burning stack should swap to Cryo too")
	if GameSession.next_standard_ammo(2, inv, defs) != 1:
		return _fail("Cryo should swap back round to the plain cells")
	if GameSession.next_standard_ammo(0, inv, defs) != 1:
		return _fail("an empty slot should take the plain cells first")
	if GameSession.next_standard_ammo(1, [inv[0]], defs) != 0:
		return _fail("with one kind there's nothing to swap to")
	if GameSession.next_standard_ammo(0, [], defs) != 0:
		return _fail("with no ammo there's nothing to swap to")
	# A vehicle weapon's bar (BattleUI.refire_or_heat): its heat, or with no
	# heat and a refire of a second or more (the spider droid's beam, 2 s),
	# its own refire left, full just fired and empty when it's ready.
	var beam := {"projectile": "bolt", "rounds_per_clip": 0, "heat_per_shot": 0.0, "shot_delay": 2.0}
	var cannon := {"projectile": "bolt", "rounds_per_clip": 0, "heat_per_shot": 0.15, "shot_delay": 0.25}
	var quick := {"projectile": "bolt", "rounds_per_clip": 0, "heat_per_shot": 0.0, "shot_delay": 0.5}
	if not is_equal_approx(BattleUI.refire_or_heat(beam, 0.0, 2.0), 1.0):
		return _fail("a beam just fired should show a full bar")
	if not is_equal_approx(BattleUI.refire_or_heat(beam, 0.0, 0.5), 0.25):
		return _fail("a beam with 0.5 s of its 2 s left should show a quarter")
	if BattleUI.refire_or_heat(beam, 0.0, 0.0) != 0.0:
		return _fail("a ready beam should show an empty bar")
	if not is_equal_approx(BattleUI.refire_or_heat(cannon, 0.6, 0.2), 0.6):
		return _fail("a gun with heat should show its heat, not its refire")
	if BattleUI.refire_or_heat(quick, 0.0, 0.4) != 0.0:
		return _fail("a quick heatless gun's refire shouldn't flicker on the bar")
	# The ticks round the reticle: a clip's share left, backup power's (under
	# 0) alike, from -135 to 135 degrees; and the refire's two arcs of three,
	# meeting at the bottom.
	var e11 := {"projectile": "bolt", "rounds_per_clip": 50, "reload_time": 1.5, "shot_delay": 0.166, "ammo_class": "standard"}
	var sniper := {"projectile": "bolt", "rounds_per_clip": 8, "reload_time": 2.0, "shot_delay": 0.8}
	if not is_equal_approx(BattleUI.clip_fraction(e11, 25), 0.5) or not is_equal_approx(BattleUI.clip_fraction(e11, -10), 0.2) \
			or BattleUI.clip_fraction(e11, 0) != 0.0:
		return _fail("the clip's ticks should show what's left in it")
	if BattleUI.ammo_readout(e11, -50, 0) != "" or not BattleUI.on_backup_power(e11, -50, 0):
		return _fail("a clip of backup power reads as the infinity icon")
	var hud := BattleUI.Bf2Hud
	if absf(hud.segment_angle(-135.297, 144.796, 30, 0) + 135.297) > 0.01 \
			or absf(hud.segment_angle(-135.297, 144.796, 30, 29) - 135.46) > 0.01:
		return _fail("the clip's ticks should run evenly either side of the top")
	if absf(hud.segment_angle(-180, -140, 3, 0) + 180.0) > 0.01:
		return _fail("the refire's two arcs should meet at the bottom")
	# The red dots: a reload's time left; a slow gun's wait between shots; not a quick one's.
	if not is_equal_approx(BattleUI.refire_dots(e11, 0.75, 0.0), 0.5) or BattleUI.refire_dots(e11, 0.0, 0.1) != 0.0:
		return _fail("a rifle's dots show its reload, not its refire")
	if not is_equal_approx(BattleUI.refire_dots(sniper, 0.0, 0.4), 0.5) or BattleUI.refire_dots(sniper, 0.0, 0.0) != 0.0:
		return _fail("a sniper rifle's dots show its wait between shots")
	# Untouched 6.03 s, the clip's ring blinks 1.02 s and fades in 0.5 s.
	if hud.bar_fade(5.0, 6.03, 1.02, 0.5) != 1.0 or hud.bar_fade(6.1, 6.03, 1.02, 0.5) >= 1.0 \
			or absf(hud.bar_fade(7.3, 6.03, 1.02, 0.5) - 0.5) > 0.01 or hud.bar_fade(8.0, 6.03, 1.02, 0.5) != 0.0:
		return _fail("the clip's ring should hold, blink, then fade")
	if hud.bar_fade(100.0, 0.0, 0.0, 0.0) != 1.0:
		return _fail("a bar with no hold time stays")
	print("ammo_hud_test: all passed")
	quit(0)
