# Checks for the Jubilee Wheel, the roulette screen (game/ui/roulette_screen.gd):
# 1. The wheel's rules come through SwbfoClient.get_roulette_wheel() (roulette.h),
#    and Galaxies' wheel texture loads (if exported).
# 2. A spin asks the server for the chosen spot and stake; the ball rolls
#    until its answer comes, then drops into that pocket; a win lights.
# 3. The zero on an outside bet (the Jubilee), and a stake you can't cover.
# Pass a path as the first user argument to save a screenshot of the win.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const RouletteScreen = preload("res://ui/roulette_screen.gd")

var _screen: RouletteScreen
var _asked: Array = []
var _shot := ""
var _time := 0.0
var _phase := "number"
var _phase_at := 0.0


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var client: Object = ClassDB.instantiate("SwbfoClient")
	var rules: Dictionary = client.get_roulette_wheel()
	assert(rules["stakes"] == [10, 20, 50, 100], "stakes: %s" % [rules["stakes"]])
	assert((rules["wheel"] as Array).size() == 37 and int(rules["wheel"][1]) == 32)
	assert(bool(rules["blue"][32]) and not bool(rules["blue"][15]) and not bool(rules["blue"][0]))
	assert(int(rules["pays"]["n1"]["win"]) == 380 and int(rules["pays"]["blue"]["zero"]) == 11)
	assert(float(rules["pays"]["blue"]["rtp"]) > 1.0 and float(rules["pays"]["n1"]["rtp"]) < 1.03)
	assert(int(client.get_roulette_spin()["serial"]) == 0)

	_screen = RouletteScreen.new(art)
	_screen.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(_screen)
	_screen.service_requested.connect(func(action: int, id: String, amount: int, item_id: int) -> void:
		_asked.append([action, id, amount, item_id]))
	_screen.open_wheel("Roulette Wheel", "Lucky Despot Jubilee Wheel", rules, {"serial": 0})
	if FileAccess.file_exists(RouletteScreen.WHEEL_TEXTURE):
		assert(_screen._wheel_texture != null, "Galaxies' wheel didn't load")
	_screen.credits = 1000
	_screen._on_click("spot:n17", Vector2.ZERO)
	_screen._on_click("stake:2", Vector2.ZERO)  # 50 Cr
	_screen._spin()
	assert(_asked == [[13, "n17", 50, 0]], "asked: %s" % [_asked])
	assert(_screen._spinning and _screen._spin_credits == 950)
	_screen._spin()  # (again while it rolls: nothing)
	assert(_asked.size() == 1)


func _process(delta: float) -> bool:
	if _screen == null:
		quit(1)  # (setup failed: see the error above)
		return true
	_time += delta
	var since := _time - _phase_at
	match _phase:
		"number":
			if since > 0.3 and int(_screen.last_spin.get("serial", 0)) == 0:
				_screen.last_spin = {"serial": 1, "pocket": 17, "spot": "n17", "stake": 50, "payout": 1900}
				_screen.credits = 1000 - 50 + 1900
			if since > 1.0 and since < 2.0:
				assert(_screen._spinning, "the ball fell before its time")
			if since > 9.5:
				assert(not _screen._spinning, "the ball never came to rest")
				var off := absf(angle_difference(_screen._ball, _screen._pocket_angle(17)))
				assert(off < 0.01, "the ball is %f rad off its pocket" % off)
				assert(_screen._message.contains("WINNER") and _screen._message.contains("1,900"), _screen._message)
				assert(_screen._history == [17])
				if _shot != "":
					root.get_texture().get_image().save_png(_shot)
				_phase = "jubilee"
				_phase_at = _time
				_screen._on_click("spot:blue", Vector2.ZERO)
				_screen._spin()
				assert(_asked.size() == 2 and _asked[1] == [13, "blue", 50, 0], "asked: %s" % [_asked])
		"jubilee":
			if since > 0.2 and int(_screen.last_spin.get("serial", 0)) == 1:
				_screen.last_spin = {"serial": 2, "pocket": 0, "spot": "blue", "stake": 50, "payout": 55}
			if since > 9.5:
				assert(not _screen._spinning)
				assert(_screen._message.contains("tenth on top") and _screen._message.contains("55"), _screen._message)
				assert(_screen._history == [0, 17])
				# A stake you can't cover: nothing asked.
				_screen.credits = 15
				_screen._on_click("stake:1", Vector2.ZERO)  # 20 Cr
				_screen._spin()
				assert(_asked.size() == 2 and _screen._message.contains("You need 20 Cr"), _screen._message)
				print("roulette_test: all passed")
				quit(0)
	return false
