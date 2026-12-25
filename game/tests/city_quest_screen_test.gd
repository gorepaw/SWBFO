# Player-made city quests (docs/HOUSING.md, H12; game/ui/city_quest_screen.gd,
# game/scenes/hub_ui.gd):
# 1. The hub finds a City Quest Terminal in reach among a structure's decor
#    (by its item's Terminal), not a vendor beside it.
# 2. The board: the city's quests, the first picked; Take it asks to take it
#    (CityQuestRequest 3), Waypoint sets the waypoint at its first place;
#    a quest of yours has Take down (2); one taken, Hand in (4).
# 3. Writing one (a citizen's): steps added (an item found by name, a place
#    from Here or your map waypoint, a creature in turn), one dropped, items
#    picked one a time, the standing it asks for in turn, and Post it
#    (CityQuestRequest 1 with all of it); posted, back to the board.
# Pass a path prefix as the first user argument to save screenshots
# (<prefix>_board.png, <prefix>_write.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const CityQuestScreen = preload("res://ui/city_quest_screen.gd")
const HubUIScript = preload("res://scenes/hub_ui.gd")

const CATALOG := [
	{"id": "decor_city_quest_terminal", "name": "City Quest Terminal", "kind": "decor", "terminal": "city_quests", "container": 0},
	{"id": "decor_vendor_terminal", "name": "Vendor Terminal", "kind": "decor", "terminal": "vendor", "container": 0},
	{"id": "hide_leathery", "name": "Leathery Hide", "kind": "resource"},
	{"id": "hide_scaly", "name": "Scaly Hide (Rough)", "kind": "resource"},
	{"id": "wp_pistol_d18", "name": "DL-18 Pistol", "kind": "weapon"},
	{"id": "quest_datadisk", "name": "Hidden Datadisk", "kind": "quest"},
	{"id": "meal", "name": "Meal", "kind": "food"}]


class FakeClient extends RefCounted:
	var requests: Array = []
	var replies: Array = []
	var citizen := true
	var mine := false
	var taken := false

	func is_spawned() -> bool:
		return true

	func get_presented() -> Dictionary:
		return {"position": Vector3(10, 5, 10), "alive": true}

	func get_decor() -> Array:
		return [{"structure": 42, "pieces": [
			{"id": 9, "def_id": "decor_vendor_terminal", "name": "Lyra's Wares", "position": Vector3(10.4, 5, 10)},
			{"id": 12, "def_id": "decor_city_quest_terminal", "name": "", "position": Vector3(11, 5, 11)}]}]

	func city_quest_request(request: Dictionary) -> int:
		requests.append(request)
		replies.append({"serial": requests.size(), "structure": 42, "piece": 12, "ok": true,
				"message": "\"Hides for the tannery\" is up in Dune Rest for 14 days." if int(request["action"]) == 1 else "",
				"city": "Dune Rest", "standing": 3450, "citizen": citizen, "mine_posted": 1, "mine_limit": 3,
				"city_posted": 2, "city_limit": 5, "xp_left": 4,
				"quests": [
					{"id": 7, "title": "Kreetles in the well", "text": "They've got into the well again. Clear them out, then bring me two hides.",
						"author": "Ann", "credits": 1500, "items": [{"id": 99, "def_id": "wp_pistol_d18", "grade": 3, "mark": 2,
							"quantity": 1, "custom_name": ""}], "times": 3, "open": 2, "tier": 3, "expires": 1999999999,
						"mine": mine, "taken": taken, "done": false, "steps": [
							{"kind": 1, "target": "kreetle", "label": "Kreetle", "count": 6, "where": Vector3(-300, 0, 200), "radius": 300.0},
							{"kind": 0, "target": "hide_leathery", "label": "Leathery Hide", "count": 2, "radius": 0.0}]},
					{"id": 8, "title": "Visit old Ressa", "text": "", "author": "Kell", "credits": 200, "items": [], "times": 1,
						"open": 0, "tier": 2, "expires": 1999999999, "mine": false, "taken": false, "done": true, "steps": [
							{"kind": 3, "target": "Ressa Vohn", "label": "Ressa Vohn", "count": 1, "where": Vector3(12, 5, 14), "radius": 6.0}]}],
				"creatures": [{"id": "kreetle", "name": "Kreetle", "level": 5}, {"id": "rill", "name": "Rill", "level": 9}],
				"villagers": [{"name": "Ressa Vohn", "where": Vector3(12, 5, 14)}]})
		return requests.size()

	func take_city_quest_sync() -> Dictionary:
		return replies.pop_front() if not replies.is_empty() else {}

	func get_inventory() -> Array:
		return [{"id": 501, "def_id": "meal", "quantity": 3, "custom_name": ""},
				{"id": 502, "def_id": "wp_pistol_d18", "quantity": 1, "custom_name": "Old Faithful"},
				{"id": 503, "def_id": "quest_datadisk", "quantity": 1, "custom_name": ""}]

	func get_player_status() -> Dictionary:
		return {"credits": 15000}


var _art: RefCounted
var _client := FakeClient.new()
var _screen: CityQuestScreen
var _shot := ""
var _frames := 0
var _waypoint := {}


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	# 1. In reach: the City Quest Terminal (not the vendor beside it).
	var hub: Node = HubUIScript.new()
	hub._catalog = CATALOG
	var found: Dictionary = hub.at_city_quest_terminal(_client)
	assert(int(found.get("piece", 0)) == 12 and int(found.get("structure", 0)) == 42, "terminal: %s" % [found])
	assert(str(found.get("name", "")) == "City Quest Terminal")
	assert(int(hub.at_player_vendor(_client).get("piece", 0)) == 9)
	hub.free()

	_art = Bf2Art.load_from("res://imported_assets/hud")
	assert(_art != null, "missing hud art")
	_screen = CityQuestScreen.new(_art)
	_screen.set_anchors_preset(Control.PRESET_FULL_RECT)
	_screen.catalog = CATALOG
	_screen.waypoint_requested.connect(func(at: Vector3, name: String) -> void: _waypoint = {"at": at, "name": name})
	root.add_child(_screen)
	_screen.open_terminal(_client, 42, 12, "City Quest Terminal")
	assert(_client.requests.size() == 1 and int(_client.requests[0]["action"]) == CityQuestScreen.OPEN)
	assert(int(_client.requests[0]["structure"]) == 42 and int(_client.requests[0]["piece"]) == 12)


func _shoot(name: String) -> void:
	if _shot != "":
		root.get_texture().get_image().save_png("%s_%s.png" % [_shot, name])


func _last() -> Dictionary:
	return _client.requests.back()


func _process(_delta: float) -> bool:
	_frames += 1
	if _screen.visible:
		_screen.step(_client, 0.0)
	match _frames:
		10:
			# 2. The board.
			assert(_screen.title == "Dune Rest Quests", _screen.title)
			assert((_screen.board.get("quests", []) as Array).size() == 2 and _screen._selected == 7)
			assert(CityQuestScreen.tier_of(3450) == 3 and CityQuestScreen.tier_of(-5000) == 0 and CityQuestScreen.tier_of(0) == 2)
			assert(CityQuestScreen.step_line({"kind": 1, "label": "Kreetle", "count": 6, "where": Vector3.ZERO}) == "Hunt 6 Kreetle near a marked place")
			assert(CityQuestScreen.step_line({"kind": 0, "label": "Leathery Hide", "count": 2}) == "Bring Leathery Hide x2 here")
			_screen._on_click("accept:7", Vector2.ZERO)
			assert(int(_last()["action"]) == CityQuestScreen.ACCEPT and int(_last()["quest"]) == 7, "accept: %s" % [_last()])
			_screen._on_click("waypoint:7", Vector2.ZERO)
			assert(_waypoint.get("at", Vector3.ZERO) == Vector3(-300, 0, 200) and _waypoint["name"] == "Kreetles in the well")
			_screen.queue_redraw()
		14:
			_shoot("board")
			_client.taken = true
			_screen._on_click("hand_in", Vector2.ZERO)
			assert(int(_last()["action"]) == CityQuestScreen.HAND_IN)
			_client.taken = false
			_client.mine = true
			_screen._on_click("withdraw:7", Vector2.ZERO)
			assert(int(_last()["action"]) == CityQuestScreen.WITHDRAW and int(_last()["quest"]) == 7)
			# 3. Writing one.
			_screen._on_click("write", Vector2.ZERO)
			assert(_screen.mode == "write")
			_screen._title.text = "Hides for the tannery"
			_screen._words.text = "Bring me hides from the dunes."
			# Bring: the item found by part of its name (not a quest item).
			_screen._target.text = "leathery"
			_screen._count.text = "4"
			_screen._on_click("add", Vector2.ZERO)
			assert(_screen._steps.size() == 1 and _screen._steps[0]["target"] == "hide_leathery" and int(_screen._steps[0]["count"]) == 4)
			_screen._target.text = "datadisk"
			_screen._on_click("add", Vector2.ZERO)
			assert(_screen._steps.size() == 1 and _screen.feedback == "No item by that name")
			# Hunt: the second creature, near my waypoint.
			_screen._on_click("kind:next", Vector2.ZERO)
			assert(_screen._kind == CityQuestScreen.HUNT)
			_screen._on_click("choice:next", Vector2.ZERO)
			_screen.waypoint = {"position": Vector3(50, 0, 60), "name": "Ridge"}
			_screen._on_click("spot:2", Vector2.ZERO)
			_screen._count.text = "5"
			_screen._on_click("add", Vector2.ZERO)
			assert(_screen._steps.size() == 2 and _screen._steps[1]["target"] == "rill" and _screen._steps[1]["where"] == Vector3(50, 0, 60))
			# Go to: needs a place; Here is where you stand.
			_screen._on_click("kind:next", Vector2.ZERO)
			assert(_screen._kind == CityQuestScreen.GO_TO)
			_screen._on_click("add", Vector2.ZERO)
			assert(_screen._steps.size() == 2 and _screen.feedback.begins_with("Mark the place"))
			_screen._on_click("spot:1", Vector2.ZERO)
			_screen._target.text = "the tannery"
			_screen._radius.text = "250"
			_screen._on_click("add", Vector2.ZERO)
			assert(_screen._steps.size() == 3 and _screen._steps[2]["where"] == Vector3(10, 5, 10) and float(_screen._steps[2]["radius"]) == 100.0)
			# Visit: a villager.
			_screen._on_click("kind:next", Vector2.ZERO)
			_screen._on_click("add", Vector2.ZERO)
			assert(_screen._steps.size() == 4 and _screen._steps[3]["target"] == "Ressa Vohn")
			_screen._on_click("drop:1", Vector2.ZERO)
			assert(_screen._steps.size() == 3 and _screen._steps[1]["kind"] == CityQuestScreen.GO_TO)
			# The reward: items one a time (not the quest item, which isn't listed).
			_screen._times.text = "1"
			_screen._credits.text = "500"
			_screen._on_click("item:502", Vector2.ZERO)
			_screen._on_click("item:501", Vector2.ZERO)
			assert(_screen._rewards == [502] and _screen.feedback.begins_with("One item each time"))
			_screen._times.text = "2"
			_screen._on_click("item:501", Vector2.ZERO)
			assert(_screen._rewards == [502, 501])
			assert(_screen._carried().size() == 2)
			_screen._on_click("tier:next", Vector2.ZERO)
			assert(_screen._tier == 3)
			_screen._on_click("tier:prev", Vector2.ZERO)
			_screen._on_click("tier:prev", Vector2.ZERO)
			assert(_screen._tier == 6, "tier wraps to Exalted: %d" % _screen._tier)
			_screen._on_click("tier:next", Vector2.ZERO)
			_screen._on_click("tier:next", Vector2.ZERO)
			_screen.queue_redraw()
		18:
			_shoot("write")
			_screen._on_click("post", Vector2.ZERO)
			var p := _last()
			assert(int(p["action"]) == CityQuestScreen.POST, "post: %s" % [p])
			assert(p["title"] == "Hides for the tannery" and p["text"] == "Bring me hides from the dunes.")
			assert(int(p["credits"]) == 500 and int(p["times"]) == 2 and int(p["tier"]) == 3 and p["items"] == [502, 501])
			assert((p["steps"] as Array).size() == 3 and int(p["steps"][0]["kind"]) == 0 and p["steps"][1]["label"] == "the tannery")
		22:
			# Posted: back on the board, the form cleared.
			assert(_screen.mode == "board" and _screen._steps.is_empty() and _screen._title.text == "")
			print("city_quest_screen: all passed")
			quit(0)
			return true
	return false
