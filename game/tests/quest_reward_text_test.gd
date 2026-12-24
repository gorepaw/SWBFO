# Checks a quest's reward line names a repeated item once with its count
# (admin report 274): Tilla Ferrow's two portions of kaadu roast read
# "Kaadu Roast x2", not "Kaadu Roast, Kaadu Roast" (QuestScreen.counted_names,
# the quest screen's offers and log and the reward choice popup's "besides").
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const QuestScreen = preload("res://ui/quest_screen.gd")
const RewardChoiceScreen = preload("res://ui/reward_choice_screen.gd")


func _fail(message: String) -> void:
	print("FAIL: " + message)
	quit(1)


func _initialize() -> void:
	var cases := [
		[[], []],
		[["Kaadu Roast"], ["Kaadu Roast"]],
		[["Kaadu Roast", "Kaadu Roast"], ["Kaadu Roast x2"]],
		[["Filled Pastry", "Bacta Stimpack", "Filled Pastry", "Filled Pastry"], ["Filled Pastry x3", "Bacta Stimpack"]],
	]
	for c: Array in cases:
		var got := QuestScreen.counted_names(c[0])
		if got != PackedStringArray(c[1]):
			_fail("counted_names(%s) = %s, expected %s" % [str(c[0]), str(got), str(c[1])])
			return
	# The popup's "what comes with it", from item ids through the catalog.
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		_fail("missing hud art")
		return
	var popup := RewardChoiceScreen.new(art)
	root.add_child(popup)
	popup.catalog = [{"id": "q_kaadu_roast", "name": "Kaadu Roast", "kind": "supply", "description": "A roast."},
			{"id": "supply_bacta_stim", "name": "Bacta Stimpack", "kind": "supply", "description": "Heals."}]
	popup.open_for({"id": "theed_kitchen_hides", "title": "Hides for the Kitchen", "credits": 910, "experience": 1780,
			"items": ["q_kaadu_roast", "q_kaadu_roast"], "choices": PackedStringArray(["supply_bacta_stim"])})
	if popup.besides != "910 Credits, 1780 XP, Kaadu Roast x2":
		_fail("the popup's besides: " + popup.besides)
		return
	# The quest screen's offer and log draw the line (a few frames, below).
	var quest := {"id": "theed_kitchen_hides", "title": "Hides for the Kitchen", "giver": "Tilla Ferrow",
			"summary": "Kaadu hides.", "steps": ["Take kaadu hides", "Bring the hides"], "level": 19,
			"credits": 910, "experience": 1780, "items": ["q_kaadu_roast", "q_kaadu_roast"], "mission": false}
	_screen = QuestScreen.new(art)
	root.add_child(_screen)
	_screen.catalog = popup.catalog
	_screen.open_offers("Tilla Ferrow")
	_screen.waiting = false
	_screen.offers = [quest]
	_screen.queue_redraw()


var _screen: QuestScreen
var _frames := 0


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 3:
		_screen.active = [_screen.offers[0]]
		_screen.open_log()
		_screen.queue_redraw()
	if _frames >= 6:
		print("quest_reward_text_test: all passed")
		quit(0)
	return false
