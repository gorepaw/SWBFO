# Standard ammo is counted again (bug report 189). Checks the HUD's ammo
# readout (BattleUI.ammo_readout: the count up to 999, the infinity sign over
# it, "" meaning the sign), the empty-trigger rule (GameSession._out_of_ammo),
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

	# The readout: a count up to 999, the sign over it.
	if BattleUI.ammo_readout(heat, 0, 999) != "999":
		return _fail("999 rounds should read 999, got " + BattleUI.ammo_readout(heat, 0, 999))
	if BattleUI.ammo_readout(heat, 0, 1000) != "":
		return _fail("1000 rounds should show the infinity sign")
	if BattleUI.ammo_readout(heat, 0, 2000) != "":
		return _fail("a new character's 2000 rounds should show the infinity sign")
	if BattleUI.ammo_readout(heat, 0, 0) != "0":
		return _fail("an empty heat gun should read 0")
	if BattleUI.ammo_readout(heat, 0, -1) != "":
		return _fail("an uncounted gun should show the infinity sign")
	if BattleUI.ammo_readout(clip, 30, 170) != "30/170":
		return _fail("a clip gun with 200 rounds should read 30/170, got " + BattleUI.ammo_readout(clip, 30, 170))
	if BattleUI.ammo_readout(clip, 30, 969) != "30/969":
		return _fail("a clip gun with 999 rounds should read its count")
	if BattleUI.ammo_readout(clip, 30, 970) != "":
		return _fail("a clip gun with 1000 rounds should show the infinity sign")
	if BattleUI.ammo_readout(clip, 12, -1) != "12":
		return _fail("an uncounted clip gun should read its clip")
	if BattleUI.ammo_readout(blade, 0, 0) != "":
		return _fail("a blade has no count")

	# The empty trigger.
	if not GameSession._out_of_ammo(heat, 0, 0):
		return _fail("a counted heat gun with 0 rounds is out")
	if GameSession._out_of_ammo(heat, 0, 5) or GameSession._out_of_ammo(heat, 0, -1):
		return _fail("a heat gun with rounds, or uncounted, isn't out")
	if GameSession._out_of_ammo({"projectile": "bolt", "rounds_per_clip": 0}, 0, 0):
		return _fail("a Battlefront gun on heat (no ammo class) is never out")
	if not GameSession._out_of_ammo(clip, 0, 0) or GameSession._out_of_ammo(clip, 3, 0):
		return _fail("a clip gun is out only with its clip and spare empty")
	if GameSession._out_of_ammo(blade, 0, 0):
		return _fail("a blade is never out")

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
	print("ammo_hud_test: all passed")
	quit(0)
