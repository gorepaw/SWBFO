# Checks fitting an augment from the inventory (docs/AUGMENTS.md):
# game/ui/inventory_screen.gd's Fit Augment, the tooltip's sockets line
# (ItemTooltip.socket_text) and the workbench's socket odds line
# (WorkbenchScreen.socket_odds_text), and a drop's sockets in the loot window
# and group rolls (ItemTooltip.socket_count_text, sockets_json), and in the
# bazaar's rows and listing tooltips (ItemTooltip.socket_note).
# 1. The text helpers, and a dropped rifle's tooltip as the loot window asks
#    for it: its sockets, empty.
# 2. The flow, as clicks: Fit Augment on an augment shows only what it fits
#    with sockets (not armor, not a rifle without sockets); an item picked
#    asks for a socket; an empty one fits at once, a filled one asks first
#    (Cancel goes back to the sockets); Stop and close_popup stop fitting.
# 3. At 1920x1080 and smaller windows, the socket chooser and its question
#    stay inside the item list's panel, their buttons inside them and apart.
# 4. The bazaar: a socketed listing's row says "2 sockets, 1 filled", and
#    hovering it draws its tooltip.
# Pass a path prefix as the first user argument to save a screenshot of
# each size (<prefix>_fit_<w>x<h>.png).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")
const BazaarScreen = preload("res://ui/bazaar_screen.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")
const ItemTooltip = preload("res://ui/item_tooltip.gd")

const SIZES := [Vector2(1920, 1080), Vector2(1600, 900), Vector2(1280, 720), Vector2(1024, 768), Vector2(800, 600)]
const CATALOG := [
	{"id": "mod_heat_sink", "name": "Heat Sink", "kind": "enhancement", "slot": "enhancement", "module_for": "ranged"},
	{"id": "bio_stim_additive", "name": "Stim Additive", "kind": "enhancement", "slot": "enhancement", "module_for": ""},
	{"id": "wp_rifle_e11", "name": "E-11 Blaster Rifle", "kind": "weapon", "slot": "primary"},
	{"id": "arm_chest", "name": "Padded Chest", "kind": "armor", "slot": "chest"},
]
const INVENTORY := [
	{"id": 1, "def_id": "mod_heat_sink", "grade": 1, "quantity": 2},
	{"id": 2, "def_id": "wp_rifle_e11", "grade": 1, "quantity": 1,
			"color_json": "{\"mods\":\"mod_precision_barrel\",\"sockets\":\"2\"}"},  # a socket filled, one empty
	{"id": 3, "def_id": "wp_rifle_e11", "grade": 3, "quantity": 1, "color_json": "{}"},  # no sockets
	{"id": 4, "def_id": "arm_chest", "grade": 1, "quantity": 1, "color_json": "{\"sockets\":\"3\"}"},  # wrong kind
	{"id": 5, "def_id": "bio_stim_additive", "quantity": 1},
]


# The core's rules as far as this test needs them (the real ones are
# core item_sockets and module_fits, through SwbfoCharacterStore).
class StubStore extends RefCounted:
	func compute_loadout_stats(_species: String, _lo: Dictionary, _inv: Array, _resolved: bool) -> Dictionary:
		return {"max_health": 415.0, "run_speed": 7.0, "max_energy": 100.0, "armor_class": "none",
				"mitigation": 0.0, "mitigation_laser": 0.0, "mitigation_ballistic": 0.0, "mitigation_explosive": 0.0}

	func item_sockets(def_id: String, color_json: String) -> int:
		if def_id == "mod_heat_sink" or def_id == "bio_stim_additive":
			return 0
		var d: Variant = JSON.parse_string(color_json if color_json != "" else "{}")
		if not d is Dictionary:
			return 0
		var mods: String = str((d as Dictionary).get("mods", ""))
		return clampi(maxi(int((d as Dictionary).get("sockets", "0")), 0 if mods == "" else mods.split(",").size()), 0, 3)

	func augment_fits(augment_def_id: String, item_def_id: String) -> bool:
		return augment_def_id == "mod_heat_sink" and item_def_id == "wp_rifle_e11"

	func resolve_item_stats(def_id: String, _grade := 1, _mark := 0, color_json := "{}") -> Dictionary:
		var names := PackedStringArray()
		if color_json.contains("mod_precision_barrel"):
			names.append("Precision Barrel")
		return {"modules": names, "sockets": item_sockets(def_id, color_json)}


var _inv: InventoryScreen
var _baz: BazaarScreen
var _art: RefCounted
const LISTING := {"id": 7, "seller": "Wex", "shop": "", "def_id": "wp_rifle_e11", "grade": 1, "mark": 0, "quantity": 1,
		"custom_name": "", "color_json": "{\"mods\":\"mod_precision_barrel\",\"sockets\":\"2\"}", "price": 900,
		"vendor": 0}
var _shot := ""
var _frames := 0
var _fitted: Array = []


func _fail(msg: String) -> void:
	push_error("augment_fit_test: " + msg)
	quit(1)


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	var why := _check_text()
	if why != "":
		return _fail(why)
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		return _fail("missing hud art")
	_art = art
	_inv = InventoryScreen.new(art)
	root.add_child(_inv)
	_inv.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_inv.position = Vector2.ZERO
	_inv.store = StubStore.new()
	_inv.catalog = CATALOG.duplicate(true)
	_inv.inventory = INVENTORY.duplicate(true)
	_inv.loadouts = [{"slot_index": 0, "name": "Loadout 1", "primary_id": 0, "sidearm_id": 0, "secondary_id": 0,
			"gear_ids": {}, "appearance_ids": {}}]
	_inv.augment_fit_requested.connect(func(item: int, aug: int, socket: int) -> void: _fitted.append([item, aug, socket]))
	_inv.open_screen()


func _check_text() -> String:
	var t := ItemTooltip.socket_text(PackedStringArray(["Heat Sink"]), 3)
	if t != "Augments: Heat Sink, empty, empty":
		return "socket_text: \"%s\"" % t
	t = WorkbenchScreen.socket_odds_text(PackedFloat64Array([0.84, 0.10, 0.05, 0.01]))
	if t != "Sockets: 1 10%, 2 5%, 3 1%":
		return "socket_odds_text at no focus: \"%s\"" % t
	t = WorkbenchScreen.socket_odds_text(PackedFloat64Array([0.494, 0.081, 0.225, 0.2]))
	if t != "Sockets: 1 8.1%, 2 23%, 3 20%":
		return "socket_odds_text at full focus: \"%s\"" % t
	if ItemTooltip.socket_count_text(0) != "" or ItemTooltip.socket_count_text(1) != "1 socket" \
			or ItemTooltip.socket_count_text(2) != "2 sockets":
		return "socket_count_text: \"%s\", \"%s\"" % [ItemTooltip.socket_count_text(1), ItemTooltip.socket_count_text(2)]
	if ItemTooltip.sockets_json(0) != "{}":
		return "sockets_json(0): %s" % ItemTooltip.sockets_json(0)
	var drop := {"def_id": "wp_rifle_e11", "grade": 1, "mark": 0, "color_json": ItemTooltip.sockets_json(2)}
	var seen := false
	for line: Dictionary in ItemTooltip.build_lines(CATALOG[2], drop, StubStore.new()):
		seen = seen or str(line.get("text", "")) == "Augments: empty, empty"
	if not seen:
		return "a dropped rifle with 2 sockets (%s): its tooltip doesn't say \"Augments: empty, empty\"" % drop["color_json"]
	var note := ItemTooltip.socket_note(StubStore.new(), LISTING)
	if note != "2 sockets, 1 filled":
		return "socket_note for a listing with 2 sockets, 1 filled: \"%s\"" % note
	if ItemTooltip.socket_note(StubStore.new(), INVENTORY[2]) != "" or ItemTooltip.socket_note(null, LISTING) != "":
		return "socket_note: something for no sockets, or with no store"
	if not InventoryScreen.is_augment(CATALOG[0]) or InventoryScreen.is_augment(CATALOG[1]) \
			or InventoryScreen.is_augment(CATALOG[2]):
		return "is_augment: a Heat Sink is one; a Stim Additive and a rifle aren't"
	return ""


# The item list's rows' ids, as last painted.
func _listed() -> Array:
	return _inv._filtered.map(func(i: Dictionary) -> int: return int(i.get("id", 0)))


func _check_flow() -> String:
	_fitted.clear()
	_inv._selected_item_id = 1
	_inv._on_click("fit:open", Vector2.ZERO)
	if _inv._fit_aug_id != 1 or _inv._popup_open():
		return "Fit Augment didn't start fitting the Heat Sink (or opened a question)"
	return ""


func _check_flow_after_paint() -> String:
	if _listed() != [2]:
		return "fitting a Heat Sink lists %s, not just the rifle with sockets [2]" % [_listed()]
	_inv._fit_item_id = 2  # (a click on its row)
	_inv._on_click("fit:socket:1", Vector2.ZERO)
	if _fitted != [[2, 1, 1]] or _inv._fit_aug_id != 0 or _inv._fit_item_id != 0:
		return "an empty socket didn't fit at once: %s" % [_fitted]
	if _inv._selected_item_id != 2:
		return "after fitting, the rifle isn't the item selected"
	# A filled socket asks; Cancel goes back to the sockets; Fit fits.
	_inv._selected_item_id = 1
	_inv._on_click("fit:open", Vector2.ZERO)
	_inv._fit_item_id = 2
	_inv._on_click("fit:socket:0", Vector2.ZERO)
	if _inv._fit_socket != 0 or _fitted.size() != 1:
		return "a filled socket didn't ask first"
	_inv._on_click("fit_ask:cancel", Vector2.ZERO)
	if _inv._fit_socket != -1 or _inv._fit_item_id != 2 or _fitted.size() != 1:
		return "Cancel on the question didn't go back to the sockets"
	_inv._on_click("fit:socket:0", Vector2.ZERO)
	_inv._on_click("fit_ask:yes", Vector2.ZERO)
	if _fitted != [[2, 1, 1], [2, 1, 0]] or _inv._fit_aug_id != 0:
		return "Fit on the question sent %s" % [_fitted]
	# Cancel on the sockets: back to picking; Stop: done; close_popup: once.
	_inv._selected_item_id = 1
	_inv._on_click("fit:open", Vector2.ZERO)
	_inv._fit_item_id = 2
	_inv._on_click("fit:cancel", Vector2.ZERO)
	if _inv._fit_item_id != 0 or _inv._fit_aug_id != 1:
		return "Cancel on the sockets didn't go back to picking the item"
	_inv._on_click("fit:stop", Vector2.ZERO)
	if _inv._fit_aug_id != 0:
		return "Stop didn't stop fitting"
	_inv._on_click("fit:open", Vector2.ZERO)
	if not _inv.close_popup() or _inv.close_popup() or _inv._fit_aug_id != 0:
		return "close_popup didn't stop fitting just once"
	# Not for a Stim Additive.
	_inv._selected_item_id = 5
	_inv._on_click("fit:open", Vector2.ZERO)
	if _inv._fit_aug_id != 0:
		return "a Stim Additive started fitting"
	if _fitted.size() != 2:
		return "stray fits: %s" % [_fitted]
	return ""


# The inventory's item list, as _paint lays it out.
func _inv_right() -> Rect2:
	var u := _inv.u
	var box := _inv.centered(920, 540, Vector2(0, 8))
	var x := box.position.x + 16 * u
	var y := box.position.y + 12 * u
	var left := Rect2(x, y + 38 * u, 468 * u, box.size.y - 62 * u)
	return Rect2(left.end.x + 12 * u, y + 38 * u, box.end.x - left.end.x - 28 * u, box.size.y - 62 * u)


func _check_layout(label: String, ids: Array, want: int) -> String:
	var popup: Rect2 = _inv.fit_popup_rect
	var area := _inv_right()
	if popup.size.x <= 0.0 or not area.encloses(popup):
		return "%s: the chooser %s isn't inside the item list %s" % [label, popup, area]
	var buttons: Array[Rect2] = []
	for reg: Dictionary in _inv._regions:
		var id := str(reg["id"])
		var r: Rect2 = reg["rect"]
		if r.size == _inv.size or not ids.any(func(p: String) -> bool: return id.begins_with(p)):
			continue
		if not popup.encloses(r):
			return "%s: %s at %s is outside the chooser %s" % [label, id, r, popup]
		for other: Rect2 in buttons:
			if other.intersects(r):
				return "%s: the chooser's buttons overlap" % label
		buttons.append(r)
	if buttons.size() != want:
		return "%s: %d buttons, not %d" % [label, buttons.size(), want]
	return ""


func _process(_delta: float) -> bool:
	if _inv == null:
		quit(1)  # (setup failed: see the error above)
		return true
	_frames += 1
	if _frames == 1:
		var why := _check_flow()
		if why != "":
			_fail(why)
			return true
		_inv.size = SIZES[0]
		_inv.queue_redraw()
		return false
	if _frames == 3:
		var why := _check_flow_after_paint()
		if why != "":
			_fail(why)
			return true
		return false
	# Each size twice: the sockets (two and Cancel), then a filled one's question.
	var i := (_frames - 4) / 2
	if i < SIZES.size() * 2:
		var s: Vector2 = SIZES[i / 2]
		var asking := i % 2 == 1
		if _frames % 2 == 0:
			_inv.size = s
			_inv._selected_item_id = 1
			_inv._fit_aug_id = 1
			_inv._fit_item_id = 2
			_inv._fit_socket = 0 if asking else -1
			_inv.queue_redraw()
			return false
		var label := "%dx%d%s" % [int(s.x), int(s.y), " (asking)" if asking else ""]
		var why := _check_layout(label, ["fit_ask:yes", "fit_ask:cancel"] if asking
				else ["fit:socket:", "fit:cancel"], 2 if asking else 3)
		if why != "":
			_fail(why)
			return true
		if _shot != "":
			root.get_texture().get_image().save_png("%s_fit_%dx%d%s.png" % [_shot, int(s.x), int(s.y),
					"_ask" if asking else ""])
		return false
	# 4. The bazaar, a listing hovered.
	if _baz == null:
		_inv.visible = false
		_baz = BazaarScreen.new(_art)
		root.add_child(_baz)
		_baz.set_anchors_preset(Control.PRESET_TOP_LEFT)
		_baz.position = Vector2.ZERO
		_baz.size = SIZES[2]
		_baz.store = StubStore.new()
		_baz.catalog = CATALOG.duplicate(true)
		_baz.spec = {"bazaar": [LISTING.duplicate(true)], "my_listings": []}
		_baz.visible = true
		_baz.queue_redraw()
		return false
	if _baz._hover == "":
		var tags := _baz._tags(CATALOG[2], LISTING)
		if not tags.ends_with("2 sockets, 1 filled"):
			_fail("the bazaar row's tags: \"%s\"" % tags)
			return true
		_baz._hover = "row:7"
		_baz._mouse_pos = Vector2(_baz.size.x * 0.3, _baz.size.y * 0.3)
		_baz.queue_redraw()
		return false
	if _frames % 2 == 1:
		return false  # (a frame to paint it)
	if _baz.listing_hovered().is_empty() or _baz.tooltip_rect.size.x <= 0.0 \
			or not Rect2(Vector2.ZERO, _baz.size).encloses(_baz.tooltip_rect):
		_fail("hovering a bazaar listing drew no tooltip on screen (%s)" % _baz.tooltip_rect)
		return true
	if _shot != "":
		root.get_texture().get_image().save_png("%s_bazaar.png" % _shot)
	print("augment_fit_test: all passed")
	quit(0)
	return true
