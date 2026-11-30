# Checks for the Lugjack, the slot machine screen (game/ui/slot_machine_screen.gd):
# 1. The machine's rules come through SwbfoClient.get_slot_machine() (slots.h).
# 2. A pull asks the server for a spin at the chosen bet; the reels turn
#    until its answer comes, then rest on it, and the line it paid lights.
# 3. A losing spin, and a bet you can't cover.
# Pass a path as the first user argument to save a screenshot of the win.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const SlotMachineScreen = preload("res://ui/slot_machine_screen.gd")

var _screen: SlotMachineScreen
var _asked: Array = []
var _shot := ""
var _time := 0.0
var _phase := "jackpot"
var _phase_at := 0.0


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var client: Object = ClassDB.instantiate("SwbfoClient")
	var rules: Dictionary = client.get_slot_machine()
	assert(rules["bets"] == [10, 25, 50, 100], "bets: %s" % [rules["bets"]])
	assert((rules["weights"] as Array).size() == 7 and (rules["pays"] as Array).size() == 8)
	assert(float(rules["rtp"]) > 1.0 and float(rules["rtp"]) < 1.04, "rtp %s" % rules["rtp"])
	assert(int(rules["pays"][0]["multiplier"]) == 500 and str(rules["pays"][0]["name"]) == "Three Holocrons")
	assert(int(client.get_slot_spin()["serial"]) == 0)

	_screen = SlotMachineScreen.new(art)
	_screen.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(_screen)
	_screen.service_requested.connect(func(action: int, id: String, amount: int, item_id: int) -> void:
		_asked.append([action, id, amount, item_id]))
	_screen.open_machine("Slot Machine", "Lucky Despot Lugjack", rules, {"serial": 0})
	_screen.credits = 1000
	_screen._on_click("bet:1", Vector2.ZERO)  # 25 Cr
	_screen._pull()
	assert(_asked == [[12, "", 25, 0]], "asked: %s" % [_asked])
	assert(_screen._spinning and _screen._spin_credits == 975)
	_screen._pull()  # (again while it turns: nothing)
	assert(_asked.size() == 1)


func _process(delta: float) -> bool:
	if _screen == null:
		quit(1)  # (setup failed: see the error above)
		return true
	_time += delta
	var since := _time - _phase_at
	match _phase:
		"jackpot":
			if since > 0.3 and int(_screen.last_spin.get("serial", 0)) == 0:
				# The server's answer, a moment after the pull.
				_screen.last_spin = {"serial": 1, "reels": [6, 6, 6], "bet": 25, "payout": 12500}
				_screen.credits = 1000 - 25 + 12500
			if since > 0.5 and since < 1.5:
				assert(_screen._spinning, "the reels stopped before their time")
			if since > 4.0:
				assert(not _screen._spinning, "the reels never came to rest")
				for reel: Dictionary in _screen._reels:
					assert(_screen._symbol_at(reel, int(round(float(reel["pos"])))) == 6, "a reel off the Holocron")
				assert(_screen._win_row == 0 and _screen._message.contains("JACKPOT"), _screen._message)
				assert(_screen._win_mask == [true, true, true])
				if _shot != "":
					root.get_texture().get_image().save_png(_shot)
				_phase = "loss"
				_phase_at = _time
				_screen._pull()
				assert(_asked.size() == 2 and _asked[1] == [12, "", 25, 0])
		"loss":
			if since > 0.2 and int(_screen.last_spin.get("serial", 0)) == 1:
				_screen.last_spin = {"serial": 2, "reels": [1, 3, 0], "bet": 25, "payout": 0}
			if since > 4.0:
				assert(not _screen._spinning)
				assert(_screen._win_row == -1 and _screen._message.contains("No luck"), _screen._message)
				assert(_screen._win_mask == [false, false, false])
				# A bet you can't cover: nothing asked.
				_screen.credits = 40
				_screen._on_click("bet:2", Vector2.ZERO)  # 50 Cr
				_screen._pull()
				assert(_asked.size() == 2 and _screen._message.contains("You need 50 Cr"), _screen._message)
				print("slot_machine_test: all passed")
				quit(0)
	return false
