# Bug report 196: the slot machine screen (game/ui/slot_machine_screen.gd)
# shows the character's lifetime record under the pay table, and nothing on
# it overlaps.
# 1. SwbfoClient.get_slot_spin() carries the lifetime record (none yet).
# 2. At each window size, docked or centered, with the longest figures and
#    result lines: no two of the reels, the credits row's two halves, the
#    bets, the lever, the pay table, the lifetime record and the result line
#    overlap, and all lie inside the box (and the box on the screen).
# 3. The record's own texts don't overlap and stay inside it, and they say
#    the pulls, what was paid and the net.
# 4. The record shown waits for the reels: a pull's answer doesn't change it
#    until they come to rest.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const SlotMachineScreen = preload("res://ui/slot_machine_screen.gd")
const SIZES := [Vector2(1920, 1080), Vector2(1600, 900), Vector2(1366, 768), Vector2(1280, 720), Vector2(1024, 768)]
const MESSAGES := [
	"Place your bet and pull.",
	"No luck this time.",
	"Rolling...",
	"* JACKPOT *   Three Holocrons pays 50,000 Cr!",
	"* WINNER *   Three emblems of one war pays 400 Cr.",
	"Three Thermal Detonators: your bet back.",
	"You need 100 Cr on you to bet that.",
	"The machine didn't take the bet.",
]
const PARTS := ["reels", "on_you", "this_pull", "bets", "lever", "pays", "record", "message"]

var _passed := false


func _initialize() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var client: Object = ClassDB.instantiate("SwbfoClient")
	var rules: Dictionary = client.get_slot_machine()
	var empty: Dictionary = client.get_slot_spin()
	assert(empty.has("lifetime_pulls") and empty.has("lifetime_staked") and empty.has("lifetime_paid"),
			"get_slot_spin: %s" % [empty])
	assert(int(empty["lifetime_pulls"]) == 0 and int(empty["lifetime_paid"]) == 0)

	var screen := SlotMachineScreen.new(art)
	root.add_child(screen)
	screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	# The longest figures it might show.
	var record := {"serial": 0, "lifetime_pulls": 1234567, "lifetime_staked": 98765430, "lifetime_paid": 12345678}
	screen.open_machine("Slot Machine", "Lucky Despot Lugjack", rules, record)
	screen.credits = 99999999
	screen._win_target = 50000
	screen._win_shown = 50000.0

	var checked := 0
	for s: Vector2 in SIZES:
		for docked in [false, true]:
			screen.dock_left = docked
			screen.size = s
			screen.u = s.y / Bf2Art.FONT_REFERENCE
			for m: String in MESSAGES:
				screen._message = m
				var lay: Dictionary = screen._layout()
				var box: Rect2 = lay["box"]
				var where := "%dx%d%s, \"%s\"" % [int(s.x), int(s.y), " docked" if docked else "", m]
				assert(Rect2(Vector2.ZERO, s).encloses(box), "the box off the screen at %s: %s" % [where, box])
				for i in PARTS.size():
					var a: Rect2 = lay[PARTS[i]]
					assert(a.size.x > 0.0 and a.size.y > 0.0, "%s empty at %s" % [PARTS[i], where])
					assert(box.encloses(a), "%s outside the box at %s: %s in %s" % [PARTS[i], where, a, box])
					for j in range(i + 1, PARTS.size()):
						var b: Rect2 = lay[PARTS[j]]
						assert(not a.intersects(b), "%s overlaps %s at %s: %s, %s" % [PARTS[i], PARTS[j], where, a, b])
				# The bet buttons: inside their row, after the "Bet" label. (The
				# last ends at the row's right edge, and summing the buttons'
				# steps there can come out a rounding past it, 1e-13 px at
				# 1366x768: a hundredth of a pixel is allowed.)
				var bets: Rect2 = lay["bets"]
				var bet_label_end: float = bets.position.x + art.text_width("gamefont_small", "Bet", screen.u)
				for r: Rect2 in lay["bet_buttons"]:
					assert(bets.grow(0.01).encloses(r) and r.position.x > bet_label_end, "a bet button at %s: %s in %s" % [where, r, bets])
				# The record's own texts.
				var area: Rect2 = lay["record"]
				var texts: Array = screen._record_texts(area)
				assert(texts.size() == 6)
				for i in texts.size():
					var a: Rect2 = texts[i][4]
					assert(area.grow(0.5).encloses(a), "\"%s\" outside the record at %s: %s in %s" % [texts[i][0], where, a, area])
					for j in range(i + 1, texts.size()):
						var b: Rect2 = texts[j][4]
						assert(not a.intersects(b), "\"%s\" overlaps \"%s\" at %s" % [texts[i][0], texts[j][0], where])
				checked += 1
	var said := ""
	for t: Array in screen._record_texts(Rect2(0, 0, 400, 60)):
		said += str(t[0]) + "|"
	assert(said.contains("1,234,567 pulls") and said.contains("12,345,678 Cr") and said.contains("-86,419,752 Cr"),
			said)

	# The record waits for the reels: an answer mid-pull leaves it as it was.
	screen.open_machine("Slot Machine", "Lucky Despot Lugjack", rules,
			{"serial": 0, "lifetime_pulls": 4, "lifetime_staked": 40, "lifetime_paid": 30})
	screen.credits = 1000
	screen._pull()
	assert(screen._spinning)
	screen.last_spin = {"serial": 1, "reels": [6, 6, 6], "bet": 10, "payout": 5000,
			"lifetime_pulls": 5, "lifetime_staked": 50, "lifetime_paid": 5030}
	screen._process(0.1)
	assert(int(screen._record.get("lifetime_pulls", 0)) == 4, "the record gave the pull away")
	for _k in 100:  # (10 s: well past the reels' stops)
		screen._process(0.1)
	assert(not screen._spinning, "the reels never came to rest")
	assert(int(screen._record.get("lifetime_pulls", 0)) == 5 and int(screen._record.get("lifetime_paid", 0)) == 5030)

	print("slot_machine_layout_test: all passed (%d layouts)" % checked)
	_passed = true
	quit(0)


# A failed assert stops _initialize short of its quit, and the test would run
# on with nothing to do: it ends here, failed.
func _process(_delta: float) -> bool:
	if not _passed:
		print("slot_machine_layout_test: FAILED (see the error above)")
		quit(1)
	return true
