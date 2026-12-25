# Players' vendors (docs/HOUSING.md, Part 7, H9; game/ui/vendor_stall_screen.gd,
# game/ui/bazaar_screen.gd, game/scenes/hub_ui.gd):
# 1. The hub finds a vendor in reach among a structure's decor (by its
#    item's Terminal), not a storage container, and named as the server
#    names it.
# 2. The vendor's screen for a buyer: its stock at its prices with the
#    city's sales tax on top; a click buys (VendorRequest 3).
# 3. For its owner: Take back, stocking what they carry at a price, paying
#    its pool, naming it, and Change its look to the next vendor item
#    (VendorRequest 6, after H9); Factories' stocks what their factories
#    made at the price typed (7).
# 4. The bazaar: a vendor's stock among the listings with its place, and a
#    Waypoint button (Off-world on another planet) that sets the waypoint.
# 5. H12, a city quartermaster: a piece asking more standing than the buyer
#    has can't be bought; its owner's standing button sends set_tier (8)
#    with the next standing.
# Pass a path prefix as the first user argument to save screenshots
# (<prefix>_buyer.png, <prefix>_owner.png, <prefix>_bazaar.png, <prefix>_quartermaster.png,
# <prefix>_quartermaster_owner.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const VendorStallScreen = preload("res://ui/vendor_stall_screen.gd")
const BazaarScreen = preload("res://ui/bazaar_screen.gd")
const HubUIScript = preload("res://scenes/hub_ui.gd")

const CATALOG := [
	{"id": "decor_vendor_terminal", "name": "Vendor Terminal", "kind": "decor", "terminal": "vendor", "container": 0},
	{"id": "decor_vendor_terminal_small", "name": "Small Vendor Terminal", "kind": "decor", "terminal": "vendor", "container": 0},
	{"id": "decor_all_toolchest_med_s01", "name": "Tool Chest", "kind": "decor", "terminal": "", "container": 50},
	{"id": "wp_pistol_d18", "name": "DL-18 Pistol", "kind": "weapon"},
	{"id": "meal", "name": "Meal", "kind": "food"}]


class FakeClient extends RefCounted:
	var requests: Array = []
	var replies: Array = []
	var mine := false
	var quartermaster := false  # (H12: its owner the city's mayor; the pistol asks Honored)

	func is_spawned() -> bool:
		return true

	func get_presented() -> Dictionary:
		return {"position": Vector3(10, 5, 10), "alive": true}

	func get_decor() -> Array:
		return [{"structure": 42, "pieces": [
			{"id": 7, "def_id": "decor_all_toolchest_med_s01", "name": "", "position": Vector3(10.5, 5, 10)},
			{"id": 9, "def_id": "decor_vendor_terminal", "name": "Lyra's Wares", "position": Vector3(11, 5, 11)},
			{"id": 11, "def_id": "decor_vendor_terminal", "name": "Far Vendor", "position": Vector3(40, 5, 40)}]}]

	func vendor_request(structure: int, piece: int, action: int, item: int, amount: int, text: String, tier := 0) -> int:
		requests.append([structure, piece, action, item, amount, text, tier])
		replies.append({"serial": requests.size(), "structure": structure, "piece": piece, "ok": true, "message": "",
				"name": "Lyra's Wares", "owner": "Lyra", "mine": mine, "selling": true, "sales_tax": 5,
				"pool": 360 if mine else 0, "upkeep": 4.0, "capacity": 25, "look": "decor_vendor_terminal",
				"quartermaster": quartermaster, "city": "Dune Sea Haven" if quartermaster else "", "my_standing": 3, "stock": [
					{"id": 101, "def_id": "wp_pistol_d18", "grade": 3, "mark": 2, "quantity": 1, "custom_name": "", "price": 12000,
						"tier": 4 if quartermaster else 0},
					{"id": 102, "def_id": "meal", "grade": 1, "mark": 0, "quantity": 5, "custom_name": "", "price": 90}]})
		return requests.size()

	func take_vendor_sync() -> Dictionary:
		return replies.pop_front() if not replies.is_empty() else {}

	func get_inventory() -> Array:
		return [{"id": 501, "def_id": "meal", "quantity": 3, "custom_name": ""},
				{"id": 502, "def_id": "wp_pistol_d18", "quantity": 1, "custom_name": "Old Faithful"}]

	func get_player_status() -> Dictionary:
		return {"credits": 15000}


var _art: RefCounted
var _client := FakeClient.new()
var _stall: VendorStallScreen
var _bazaar: BazaarScreen
var _shot := ""
var _frames := 0
var _waypoint := {}


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	# 1. In reach: the near vendor (not the chest beside it, nor the far one).
	var hub: Node = HubUIScript.new()
	hub._catalog = CATALOG
	var stall: Dictionary = hub.at_player_vendor(_client)
	assert(int(stall.get("piece", 0)) == 9 and int(stall.get("structure", 0)) == 42, "vendor: %s" % [stall])
	assert(str(stall.get("name", "")) == "Lyra's Wares")
	assert(int(hub.at_container(_client).get("piece", 0)) == 7)
	hub.set_waypoint(Vector3(1, 2, 3), "Lyra's Wares")
	assert(hub._own_waypoint["name"] == "Lyra's Wares")
	hub.free()

	_art = Bf2Art.load_from("res://imported_assets/hud")
	assert(_art != null, "missing hud art")
	_stall = VendorStallScreen.new(_art)
	_stall.set_anchors_preset(Control.PRESET_FULL_RECT)
	_stall.catalog = CATALOG
	root.add_child(_stall)
	_stall.open_vendor(_client, 42, 9, "Lyra's Wares")
	assert(_client.requests.size() == 1 and _client.requests[0][2] == VendorStallScreen.OPEN)


func _shoot(name: String) -> void:
	if _shot != "":
		root.get_texture().get_image().save_png("%s_%s.png" % [_shot, name])


func _process(_delta: float) -> bool:
	_frames += 1
	if _stall.visible:
		_stall.step(_client, 0.0)
	match _frames:
		10:
			# 2. A buyer: the pistol's 12,000 with 5% tax is 12,600; a click buys it.
			assert(_stall.vendor.get("stock", []).size() == 2 and not bool(_stall.vendor["mine"]))
			assert(not _stall._price.visible)
			_stall._on_click("buy:101", Vector2.ZERO)
			var last: Array = _client.requests.back()
			assert(last[2] == VendorStallScreen.BUY and last[3] == 101, "buy: %s" % [last])
			_stall.queue_redraw()
		14:
			_shoot("buyer")
			# 3. Its owner.
			_client.mine = true
			_stall._on_click("unstock:102", Vector2.ZERO)
			assert(_client.requests.back()[2] == VendorStallScreen.UNSTOCK and _client.requests.back()[3] == 102)
		18:
			assert(bool(_stall.vendor["mine"]) and _stall._price.visible)
			_stall._on_click("pick:502", Vector2.ZERO)
			_stall._on_click("stock", Vector2.ZERO)
			assert(_client.requests.back()[2] != VendorStallScreen.STOCK and _stall.feedback == "Set a price first")
			_stall._price.text = "4500"
			_stall._on_click("stock", Vector2.ZERO)
			var last: Array = _client.requests.back()
			assert(last[2] == VendorStallScreen.STOCK and last[3] == 502 and last[4] == 4500, "stock: %s" % [last])
			# What her factories made, each at the price typed (after H9).
			_stall._on_click("stock_factory", Vector2.ZERO)
			last = _client.requests.back()
			assert(last[2] == VendorStallScreen.STOCK_FACTORY and last[3] == 0 and last[4] == 4500, "factory: %s" % [last])
			_stall._pay.text = "200"
			_stall._on_click("pay", Vector2.ZERO)
			assert(_client.requests.back()[2] == VendorStallScreen.PAY and _client.requests.back()[4] == 200)
			_stall._rename.text = "Lyra's Wares"
			_stall._on_click("rename", Vector2.ZERO)
			assert(_client.requests.back()[2] == VendorStallScreen.RENAME and _client.requests.back()[5] == "Lyra's Wares")
			assert(_stall.looks() == ["decor_vendor_terminal", "decor_vendor_terminal_small"])
			_stall._on_click("look", Vector2.ZERO)
			var asked: Array = _client.requests.back()
			assert(asked[2] == VendorStallScreen.LOOK and asked[5] == "decor_vendor_terminal_small", "look: %s" % [asked])
			_stall._on_click("pick:501", Vector2.ZERO)
			_stall._price.text = "90"
			_stall.queue_redraw()
		22:
			_shoot("owner")
			_stall.close_screen()
			# 4. The bazaar's search with a vendor's stock.
			_bazaar = BazaarScreen.new(_art)
			_bazaar.set_anchors_preset(Control.PRESET_FULL_RECT)
			_bazaar.catalog = CATALOG
			_bazaar.credits = 15000
			_bazaar.spec = {"bazaar": [
				{"id": 5, "seller": "Kell", "shop": "", "def_id": "meal", "grade": 1, "mark": 0, "quantity": 1,
					"custom_name": "", "price": 80, "vendor": 0},
				{"id": 102, "seller": "Lyra", "shop": "Lyra's Wares", "def_id": "meal", "grade": 1, "mark": 0,
					"quantity": 5, "custom_name": "", "price": 90, "vendor": 9,
					"place": "Lyra's Wares, Dune Sea Haven, Tatooine", "position": Vector3(11, 5, 11), "other_planet": false},
				{"id": 103, "seller": "Bo", "shop": "Bo's Vendor", "def_id": "wp_pistol_d18", "grade": 1, "mark": 0,
					"quantity": 1, "custom_name": "", "price": 900, "vendor": 12,
					"place": "Bo's Vendor, Theed, Naboo", "position": Vector3(0, 0, 0), "other_planet": true}],
				"my_listings": [], "prices": []}
			_bazaar.waypoint.connect(func(at: Vector3, name: String) -> void: _waypoint = {"at": at, "name": name})
			root.add_child(_bazaar)
			_bazaar.open_bazaar("Bazaar Terminal")
			_bazaar._on_click("way:102", Vector2.ZERO)
			assert(_waypoint.get("name", "") == "Lyra's Wares, Dune Sea Haven, Tatooine" and _waypoint["at"] == Vector3(11, 5, 11))
		26:
			_shoot("bazaar")
			# 5. A city quartermaster (H12): the pistol asks Honored, she's
			# Friendly, so it isn't hers to buy; the meal asks nothing.
			_bazaar.queue_free()
			_client.mine = false
			_client.quartermaster = true
			_stall.open_vendor(_client, 42, 9, "Lyra's Wares")
			_stall.visible = true
		30:
			assert(bool(_stall.vendor.get("quartermaster", false)), "a quartermaster: %s" % [_stall.vendor])
			_stall.queue_redraw()
		32:
			assert(not _stall._buttons.has("buy:101") and _stall._buttons.has("buy:102"), "buttons: %s" % [_stall._buttons.keys()])
			_shoot("quartermaster")
			# Its owner, the mayor: a piece's standing button asks the next one.
			_client.mine = true
			_stall._on_click("unstock:102", Vector2.ZERO)
		36:
			_stall.queue_redraw()
		38:
			assert(_stall._buttons.has("tier:101"), "buttons: %s" % [_stall._buttons.keys()])
			_stall._on_click("tier:101", Vector2.ZERO)
			var last: Array = _client.requests.back()
			assert(last[2] == VendorStallScreen.SET_TIER and last[3] == 101 and last[6] == 5, "tier: %s" % [last])
			_stall.queue_redraw()
		40:
			_shoot("quartermaster_owner")
			print("vendor_stall: all passed")
			quit(0)
			return true
	return false
