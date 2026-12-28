# A city hall's terminal (game/ui/structure_screen.gd; docs/HOUSING.md, H8a),
# fed StructureReplys as SwbfoClient.take_structure_reply() gives them:
# 1. The mayor at a founding city's hall: it opens on its City page (rank
#    Founding, citizens of those needed, time left, limits), and Name the
#    city sends StructureRequest city_rename (25) with the name typed.
# 2. A visitor at a Village's hall: its City page beside the terminal, no
#    renaming; its civic buildings, one no longer supported (H8b) and when
#    it's packed up.
#    Its Treasury page (H8c): the balance and weekly upkeep, its taxes, and
#    Deposit buttons that send city_deposit (26); no tax setting.
# 3. The mayor's Treasury page: Set sends city_tax (27) with the tax's name
#    and the number typed; Register sends city_register (28). Her Election
#    page (H8d): the ballot and votes, Vote sends city_vote (30); her
#    Militia page: Add sends city_militia_add (31), a ban's Remove
#    city_ban_remove (34), Ban city_ban_add (33). Her Zoning page (H8e):
#    Unzone it sends city_zoning (35) with 0, Permit city_permit_add (36),
#    a permit's Remove city_permit_remove (37). Her Specialty page (H8f):
#    Choose sends city_specialize (38) with the id, Give it up with "".
#    Her Ledger page from the Treasury page (after H9): the week's totals and
#    the last 30 days' lines, newest first, paged Older and Newer; not a
#    visitor's. Her Perks page (H12): a perk's tier button sends city_perk
#    (46) with the perk and the tier.
# 4. A civic building's terminal: why it isn't working (H8b).
# 5. A house in the city says it's in it.
# 6. H11: a house's Villager page: Declare (pressed twice) sends
#    settlement_declare (42) with the side; Give to a villager (twice)
#    villager_house (43); with a villager, Appeal to the Senate opens a form
#    whose File appeal sends senate_appeal (44) with the reason and the
#    argument as its note; a ruling's Pay sends appeal_pay (45) with its
#    credits. A settlement's first house opens on its City page, without a
#    hall's politics.
# Pass a path prefix as the first user argument to save screenshots
# (<prefix>_mayor.png, <prefix>_visitor.png, <prefix>_visitor_treasury.png,
# <prefix>_treasury.png, <prefix>_election.png, <prefix>_militia.png,
# <prefix>_zoning.png, <prefix>_specialty.png, <prefix>_perks.png, <prefix>_ledger.png, <prefix>_doors.png,
# <prefix>_civic.png, <prefix>_villager.png, <prefix>_appeal.png, <prefix>_settlement.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const StructureScreen = preload("res://ui/structure_screen.gd")


class FakeClient extends RefCounted:
	var asked: Array = []
	var replies: Array = []

	func structure_request(id: int, action: int, text: String, amount: int, note := "") -> void:
		asked.append([id, action, text, amount] if note == "" else [id, action, text, amount, note])

	func take_structure_reply() -> Dictionary:
		return replies.pop_front() if not replies.is_empty() else {}

	func get_player_status() -> Dictionary:
		return {"credits": 5000}


var _screen: StructureScreen
var _client := FakeClient.new()
var _shot := ""
var _frames := 0
var _step := 0


func _detail(id: int, kind: String, manage: bool, hall: Dictionary, city := "", type_name := "Small House",
		note := "") -> Dictionary:
	var d := {"id": id, "name": "", "type_name": "Tatooine City Hall" if not hall.is_empty() else type_name,
			"kind": kind, "owner": "Mara", "can_manage": manage, "is_owner": manage, "state": "standing",
			"building": true, "is_public": true, "residence": false, "condition": 100, "maintenance": 40.0,
			"pool": 5000.0, "repair": 0, "installation": false, "entry": PackedStringArray(),
			"bans": PackedStringArray(), "admins": PackedStringArray(), "city": city,
			"civic_note": note, "is_city_hall": not hall.is_empty()}
	if not hall.is_empty():
		d["city_hall"] = hall
	return d


func _hall(rank: int, mayor: bool) -> Dictionary:
	return {"id": 3, "name": "Dune Sea Haven", "mayor": "Mara", "is_mayor": mayor, "rank": rank,
			"rank_name": "Founding" if rank == 0 else "Village", "citizens": 1 if rank == 0 else 7,
			"next_citizens": 3 if rank == 0 else 11, "radius": 150.0 if rank == 0 else 200.0,
			"deadline_in": 20 * 3600 if rank == 0 else 0, "update_in": 0 if rank == 0 else 3 * 86400,
			"citizen_names": PackedStringArray(["Ann"]) if rank == 0 else PackedStringArray(["Ann", "Bo", "Cy"]),
			"civic": [] if rank == 0 else [{"name": "Small Tatooine Garden", "problem": ""},
				{"name": "Tatooine Bank", "problem": ""},
				{"name": "Tatooine Cantina", "problem": "Dune Sea Haven must be a Village to keep a cantina"}],
			"warning_in": 0 if rank == 0 else 5 * 86400 + 3 * 3600,
			"treasury": 0 if rank == 0 else 48250, "income_tax": 0 if rank == 0 else 100,
			"property_tax": 0 if rank == 0 else 10, "sales_tax": 0, "travel_fee": 0 if rank == 0 else 25,
			"registered": false, "weekly_upkeep": 0 if rank == 0 else 2428,
			"ballot": [{"name": "Mara", "votes": 2}, {"name": "Ann", "votes": 3}], "term_in": 9 * 86400 + 4 * 3600,
			"my_vote": "", "is_citizen": mayor, "standing": false, "may_stand": false, "is_militia": false,
			"militia": PackedStringArray(["Bo"]), "bans": PackedStringArray(["Pell"]),
			"zoned": true, "may_build": true, "permits": PackedStringArray(["Kel", "Tam"]),
			"perk_sales": 4, "perk_travel": 0, "perk_build": 6, "my_standing": 4 if mayor else 2,
			"specialization": "research_center", "specialize_in": 0, "specialization_rank": 2,
			"specializations": [
				{"id": "sample_rich", "name": "Sample Rich", "effect": "Hand extraction yields 20% more.", "upkeep": 1500, "known": true},
				{"id": "medical_center", "name": "Medical Center", "effect": "Doctors heal 10% more.", "upkeep": 1500, "known": false},
				{"id": "entertainment_district", "name": "Entertainment District", "effect": "Entertainers heal and inspire 10% more.", "upkeep": 1500, "known": false},
				{"id": "manufacturing_center", "name": "Manufacturing Center", "effect": "Crafting at stations and factories takes 10% fewer materials.", "upkeep": 1500, "known": false},
				{"id": "research_center", "name": "Research Center", "effect": "Crafts roll their grades 0.1 better.", "upkeep": 1500, "known": true},
				{"id": "clone_lab", "name": "Clone Lab", "effect": "Clone kept here: wild deaths cost 8%, not 10%.", "upkeep": 1500, "known": true},
				{"id": "stronghold", "name": "Stronghold", "effect": "Its side has 50% more reinforcements defending its command posts.", "upkeep": 1500, "known": false}],
			"ledger": _ledger() if mayor else []}


# Twenty-odd lines over a fortnight, the oldest first (as the server sends them).
func _ledger() -> Array:
	var lines: Array = []
	for d in range(14, -1, -1):
		lines.append({"days_ago": d, "kind": "upkeep", "who": "Tatooine City Hall", "amount": -71})
		if d % 7 == 0:
			lines.append({"days_ago": d, "kind": "income_tax", "who": "Ann", "amount": 100})
		if d % 5 == 0:
			lines.append({"days_ago": d, "kind": "property_tax", "who": "Bo", "amount": 112})
	lines.append({"days_ago": 0, "kind": "deposit", "who": "Pell", "amount": 3000})
	lines.append({"days_ago": 0, "kind": "sales_tax", "who": "Cy", "amount": 45})
	lines.append({"days_ago": 0, "kind": "travel_fee", "who": "Ann", "amount": 25})
	return lines


func _reply(detail: Dictionary) -> Dictionary:
	return {"serial": 1, "ok": true, "message": "", "lots_used": 0, "lots": 10, "structures": [detail]}


func _has_region(id: String) -> bool:
	for r: Dictionary in _screen._regions:
		if str(r["id"]) == id:
			return true
	return false


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	_screen = StructureScreen.new(art)
	_screen.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(_screen)
	_screen.open_structure(_client, 7, "City Hall")
	assert(_client.asked == [[7, 0, "", 0]], "asked: %s" % [_client.asked])
	_client.replies.append(_reply(_detail(7, "civic", true, _hall(0, true))))
	_screen.step(_client, 0.1)
	assert(_screen._list == "civic", "opened on %s" % _screen._list)


func _save(name: String) -> void:
	if _shot == "":
		return
	var image := root.get_texture().get_image()
	image.save_png("%s_%s.png" % [_shot, name])


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames > 600:
		printerr("city_page: FAIL timed out at step %d" % _step)
		quit(1)
		return true
	if _frames % 5 != 0:
		return false
	match _step:
		0:
			# The mayor's page: Name the city, and what's typed goes as action 25.
			if not _has_region("city_rename"):
				return false
			_save("mayor")
			_screen._on_click("city_rename", Vector2.ZERO)
			assert(_screen._editing == "city_rename")
			_screen._on_submitted("Dune Sea Haven")
			assert(_client.asked[-1] == [7, 25, "Dune Sea Haven", 0], "asked: %s" % [_client.asked[-1]])
			# A visitor at a Village's hall: its page, no renaming.
			_screen.open_structure(_client, 8, "City Hall")
			_client.replies.append(_reply(_detail(8, "civic", false, _hall(2, false))))
			_screen.step(_client, 0.1)
			_screen.queue_redraw()
			_step = 1
		1:
			if _screen.detail.is_empty() or not _has_region("close"):
				return false
			assert(not _has_region("city_rename"), "a visitor may rename it")
			_save("visitor")
			# Its treasury: anyone deposits.
			_screen._on_click("list:treasury", Vector2.ZERO)
			_screen.queue_redraw()
			_step = 4
		4:
			if not _has_region("deposit:1000"):
				return false
			assert(not _has_region("tax:income") and not _has_region("city_register"), "a visitor may tax")
			assert(not _has_region("list:ledger"), "a visitor sees its ledger")
			_save("visitor_treasury")
			_screen._on_click("deposit:1000", Vector2.ZERO)
			assert(_client.asked[-1] == [8, 26, "", 1000], "asked: %s" % [_client.asked[-1]])
			# The mayor's treasury.
			_screen.open_structure(_client, 7, "City Hall")
			_client.replies.append(_reply(_detail(7, "civic", true, _hall(2, true))))
			_screen.step(_client, 0.1)
			_screen._on_click("list:treasury", Vector2.ZERO)
			_screen.queue_redraw()
			_step = 5
		5:
			if not _has_region("tax:income") or not _has_region("city_register"):
				return false
			_save("treasury")
			_screen._on_click("tax:sales", Vector2.ZERO)
			assert(_screen._editing == "tax:sales")
			_screen._on_submitted("12")
			assert(_client.asked[-1] == [7, 27, "sales", 12], "asked: %s" % [_client.asked[-1]])
			_screen._on_click("city_register", Vector2.ZERO)
			assert(_client.asked[-1] == [7, 28, "", 1], "asked: %s" % [_client.asked[-1]])
			_screen._on_click("list:election", Vector2.ZERO)
			_screen.queue_redraw()
			_step = 6
		6:
			if not _has_region("vote:Ann"):
				return false
			assert(not _has_region("stand"), "the mayor may stand")
			_save("election")
			_screen._on_click("vote:Ann", Vector2.ZERO)
			assert(_client.asked[-1] == [7, 30, "Ann", 0], "asked: %s" % [_client.asked[-1]])
			_screen._on_click("list:militia", Vector2.ZERO)
			_screen.queue_redraw()
			_step = 7
		7:
			if not _has_region("militia_add") or not _has_region("ban_remove:Pell"):
				return false
			_save("militia")
			_screen._on_click("militia_add", Vector2.ZERO)
			assert(_screen._editing == "militia")
			_screen._on_submitted("Cy")
			assert(_client.asked[-1] == [7, 31, "Cy", 0], "asked: %s" % [_client.asked[-1]])
			_screen._on_click("ban_remove:Pell", Vector2.ZERO)
			assert(_client.asked[-1] == [7, 34, "Pell", 0], "asked: %s" % [_client.asked[-1]])
			_screen._on_click("ban_add", Vector2.ZERO)
			_screen._on_submitted("Vel")
			assert(_client.asked[-1] == [7, 33, "Vel", 0], "asked: %s" % [_client.asked[-1]])
			_screen._on_click("list:zoning", Vector2.ZERO)
			_screen.queue_redraw()
			_step = 9
		9:
			if not _has_region("city_zoning") or not _has_region("permit_remove:Kel"):
				return false
			_save("zoning")
			_screen._on_click("city_zoning", Vector2.ZERO)
			assert(_client.asked[-1] == [7, 35, "", 0], "asked: %s" % [_client.asked[-1]])
			_screen._on_click("permit_add", Vector2.ZERO)
			assert(_screen._editing == "city_permits")
			_screen._on_submitted("Vel")
			assert(_client.asked[-1] == [7, 36, "Vel", 0], "asked: %s" % [_client.asked[-1]])
			_screen._on_click("permit_remove:Kel", Vector2.ZERO)
			assert(_client.asked[-1] == [7, 37, "Kel", 0], "asked: %s" % [_client.asked[-1]])
			_screen._on_click("list:specialty", Vector2.ZERO)
			_screen.queue_redraw()
			_step = 10
		10:
			if not _has_region("specialize:clone_lab"):
				return false
			assert(not _has_region("specialize:medical_center"), "a perk she doesn't know")
			assert(not _has_region("specialize:research_center"), "its own")
			_save("specialty")
			_screen._on_click("specialize:clone_lab", Vector2.ZERO)
			assert(_client.asked[-1] == [7, 38, "clone_lab", 0], "asked: %s" % [_client.asked[-1]])
			_screen._on_click("specialize:", Vector2.ZERO)
			assert(_client.asked[-1] == [7, 38, "", 0], "asked: %s" % [_client.asked[-1]])
			_screen._on_click("list:perks", Vector2.ZERO)
			_screen.queue_redraw()
			_step = 101
		101:
			# Her Perks page (H12): a tier's button sends city_perk (46).
			if not _has_region("perk:sales:4") or not _has_region("perk:build:0"):
				return false
			_save("perks")
			_screen._on_click("perk:travel:5", Vector2.ZERO)
			assert(_client.asked[-1] == [7, 46, "travel", 5], "asked: %s" % [_client.asked[-1]])
			_screen._on_click("perk:build:0", Vector2.ZERO)
			assert(_client.asked[-1] == [7, 46, "build", 0], "asked: %s" % [_client.asked[-1]])
			# Her ledger, from her Treasury page.
			_screen._on_click("list:treasury", Vector2.ZERO)
			_screen.queue_redraw()
			_step = 12
		12:
			if not _has_region("list:ledger"):
				return false
			_screen._on_click("list:ledger", Vector2.ZERO)
			_screen.queue_redraw()
			_step = 11
		11:
			if not _has_region("ledger_older"):
				return false
			assert(_screen._ledger_from == 0)
			_save("ledger")
			_screen._on_click("ledger_older", Vector2.ZERO)
			assert(_screen._ledger_from == 8)
			_screen._on_click("ledger_newer", Vector2.ZERO)
			assert(_screen._ledger_from == 0)
			# Its doors' lists, from the left.
			_screen._on_click("list:entry", Vector2.ZERO)
			_screen.queue_redraw()
			_step = 8
		8:
			if not _has_region("add") or not _has_region("list:admins"):
				return false
			_save("doors")
			# A civic building that isn't working.
			_screen.open_structure(_client, 10, "Tatooine Cantina")
			_client.replies.append(_reply(_detail(10, "civic", true, {}, "Dune Sea Haven", "Tatooine Cantina",
					"Not working: Dune Sea Haven must be a Village to keep a cantina. Packed up in 5 days unless the city supports it again.")))
			_screen.step(_client, 0.1)
			_screen.queue_redraw()
			_step = 3
		3:
			if _screen.detail.is_empty() or int(_screen.detail["id"]) != 10 or not _has_region("close"):
				return false
			_save("civic")
			# A house in the city.
			_screen.open_structure(_client, 9, "House")
			_client.replies.append(_reply(_detail(9, "house", true, {}, "Dune Sea Haven")))
			_screen.step(_client, 0.1)
			_screen.queue_redraw()
			assert(_screen._list == "entry", "a house opened on %s" % _screen._list)
			_step = 2
		2:
			if not _has_region("residence"):
				return false
			# H11: a house of hers that may be a settlement's heart.
			var settle := _detail(11, "house", true, {}, "")
			settle["may_settle"] = true
			_screen.open_structure(_client, 11, "House")
			_client.replies.append(_reply(settle))
			_screen.step(_client, 0.1)
			_screen._on_click("list:settle", Vector2.ZERO)
			_screen.queue_redraw()
			_step = 13
		13:
			if not _has_region("declare:empire") or not _has_region("declare:sanctuary"):
				return false
			_screen._on_click("declare:empire", Vector2.ZERO)
			assert(_client.asked[-1][1] == 0, "declared at once: %s" % [_client.asked[-1]])
			_screen._on_click("declare:empire", Vector2.ZERO)
			assert(_client.asked[-1] == [11, 42, "empire", 0], "asked: %s" % [_client.asked[-1]])
			# One she may give to a villager.
			var give := _detail(12, "house", true, {}, "Dune Rest")
			give["may_house_villager"] = true
			_screen.open_structure(_client, 12, "House")
			_client.replies.append(_reply(give))
			_screen.step(_client, 0.1)
			_screen._on_click("list:settle", Vector2.ZERO)
			_screen.queue_redraw()
			_step = 14
		14:
			if not _has_region("villager_house"):
				return false
			_screen._on_click("villager_house", Vector2.ZERO)
			_screen._on_click("villager_house", Vector2.ZERO)
			assert(_client.asked[-1] == [12, 43, "", 0], "asked: %s" % [_client.asked[-1]])
			# Given: its villager, and the Senate.
			var lived := _detail(12, "house", true, {}, "Dune Rest")
			lived["villager"] = "Tarvo Senn"
			lived["villager_faction"] = "empire"
			lived["appeal"] = ""
			lived["appeal_cost"] = -1
			lived["appeal_wait"] = 0
			lived["maintenance"] = 8.0
			_client.replies.append(_reply(lived))
			_screen.step(_client, 0.1)
			_screen.queue_redraw()
			_step = 15
		15:
			if not _has_region("appeal_open"):
				return false
			_save("villager")
			_screen._on_click("appeal_open", Vector2.ZERO)
			_screen._reason.text = "I need the room"
			_screen._argument.text = "My workshop goes here.\nThey never pay rent!"
			_screen.queue_redraw()
			_step = 16
		16:
			if not _has_region("appeal_send"):
				return false
			assert(_screen._reason.visible and _screen._argument.visible)
			_save("appeal")
			_screen._on_click("appeal_send", Vector2.ZERO)
			assert(_client.asked[-1] == [12, 44, "I need the room", 0, "My workshop goes here.\nThey never pay rent!"],
					"asked: %s" % [_client.asked[-1]])
			assert(not _screen._reason.visible and not _screen._argument.visible)
			# The Senate ruled a cost.
			var ruled := _detail(12, "house", true, {}, "Dune Rest")
			ruled["villager"] = "Tarvo Senn"
			ruled["villager_faction"] = "empire"
			ruled["appeal"] = "The Galactic Senate ruled on appeal #1: evicting Tarvo Senn costs 4000 credits."
			ruled["appeal_cost"] = 4000
			ruled["appeal_wait"] = 6 * 86400
			_client.replies.append(_reply(ruled))
			_screen.step(_client, 0.1)
			_screen.queue_redraw()
			_step = 17
		17:
			if not _has_region("appeal_pay"):
				return false
			assert(not _has_region("appeal_open"))
			_screen._on_click("appeal_pay", Vector2.ZERO)
			assert(_client.asked[-1] == [12, 45, "", 4000], "asked: %s" % [_client.asked[-1]])
			# A settlement's first house: its City page, no hall's politics.
			var town := {"id": 4, "name": "Dune Rest", "mayor": "Mara", "is_mayor": true, "rank": 0,
					"rank_name": "Settlement", "citizens": 3, "next_citizens": 3, "radius": 75.0,
					"deadline_in": 0, "update_in": 6 * 86400, "citizen_names": PackedStringArray(["Mara"]),
					"civic": [], "warning_in": 0, "settlement": true, "faction": "empire",
					"villagers": PackedStringArray(["Tarvo Senn", "Jessa Varn"])}
			var heart := _detail(13, "house", true, town, "")
			heart["type_name"] = "Small House"
			_screen.open_structure(_client, 13, "House")
			_client.replies.append(_reply(heart))
			_screen.step(_client, 0.1)
			_screen.queue_redraw()
			_step = 18
		18:
			if not _has_region("city_rename"):
				return false
			assert(_screen._list == "civic", "opened on %s" % _screen._list)
			assert(not _has_region("list:treasury") and not _has_region("list:election"), "a settlement's politics")
			assert(_has_region("list:settle") and _has_region("list:entry"), "its house's pages")
			_save("settlement")
			print("city_page: all passed")
			quit(0)
			return true
	return false
