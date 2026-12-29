# MMO-style Inventory, 3D Equipment Paperdoll, and 3-Loadout editor in
# Battlefront II's style: drag-to-equip, sort, filter, destroy with confirm,
# species-blocked slot indicators, and full stat tooltips with comparisons.
# Its Ships mode edits the five ship loadouts (docs/SHIPS.md): a chassis and
# a Shipwright's part in each ship slot.
extends "res://ui/bf2_screen.gd"

const CharacterStage = preload("res://rendering/character_stage.gd")
const ItemTooltip = preload("res://ui/item_tooltip.gd")
const ItemGrade = preload("res://ui/item_grade.gd")
const LoadoutNames = preload("res://ui/loadout_names.gd")
const ItemSort = preload("res://ui/item_sort.gd")

signal loadout_saved(slot_index: int, loadout: Dictionary)
signal ship_loadout_saved(loadout: Dictionary)  # {slot_index, name, chassis_id, part_ids}
signal loadout_activated(slot_index: int)
signal loadout_copied(from_slot: int, to_slot: int)  # every slot of one into another (bug report 187)
signal item_destroyed(item_id: int)
signal item_salvaged(item_id: int)
signal augment_fit_requested(item_id: int, augment_id: int, socket: int)  # docs/AUGMENTS.md
signal item_used(item_id: int)
signal deed_used(item_id: int, structure: String)  # a deed to place (docs/HOUSING.md)
signal decor_used(item_id: int, def_id: String)  # decor to place in a structure (docs/HOUSING.md, Part 2)
signal vault_requested  # its Material Vault page
signal beacon_bind_requested  # the rescue beacon's Bind Here (admin report 275)
signal closed

const GEAR_SLOTS := [
	["primary", "Primary"],
	["sidearm", "Sidearm"],
	["secondary", "Tactical"],
	["deflector_shield", "Deflector Shield"],
	["helmet", "Helmet"],
	["chest", "Chest"],
	["biceps", "Biceps"],
	["bracers", "Bracers"],
	["gloves", "Gloves"],
	["belt", "Belt"],
	["leggings", "Leggings"],
	["boots", "Boots"],
	["back", "Back"],
	["ammo_standard", "Std Ammo"],
	["ammo_heavy", "Heavy Ammo"],
	["mount", "Mount / Speeder"],
	["neck", "Neck"],
	["wrist", "Wrist"],
	["ring1", "Ring"],
	["ring2", "Ring"],
	["instrument", "Instrument"],
	# The loadout's companion (bug report 309): one of the datapad's, not an
	# item; the one the companion key fields (the datapad's Equip sets the
	# same thing, for the active loadout).
	["companion", "Companion"],
]

# The cosmetic override: the same worn slots, shown over the gear. Any armor
# or clothing goes in either; here it's only seen. And a Bodysuit, the one
# look-only item, shown in place of everything.
const WORN_SLOTS := ["helmet", "chest", "biceps", "bracers", "gloves", "belt", "leggings", "boots", "back"]
const APPEARANCE_SLOTS := [
	["helmet", "Helmet"],
	["chest", "Chest"],
	["biceps", "Biceps"],
	["bracers", "Bracers"],
	["gloves", "Gloves"],
	["belt", "Belt"],
	["leggings", "Leggings"],
	["boots", "Boots"],
	["back", "Back"],
	["full_body", "Bodysuit"],
]

# A ship loadout's slots (docs/SHIPS.md): the chassis, then core
# ship_part_slots in order.
const SHIP_SLOTS := [
	["chassis", "Chassis"],
	["weapon", "Guns"],
	["ordnance", "Ordnance"],
	["engine", "Engine"],
	["booster", "Booster"],
	["shield", "Shield"],
	["armor", "Hull Plating"],
	["turret", "Turrets"],
]
const SHIP_ROLES := {"fighter": "Fighter", "interceptor": "Interceptor", "bomber": "Bomber", "transport": "Transport"}

# Bug reports 307-309: shields and jewelry are armor slots, so under Armor;
# instruments and ammo under Weapons; Junk and Medical apart; and the
# datapad's companions under their own tab.
const CATEGORIES := [
	["all", "All"],
	["weapon", "Weapons"],
	["armor", "Armor"],
	["clothing", "Clothing"],
	["vehicle", "Mounts"],
	["companion", "Companions"],
	["ship", "Ships"],
	["sabacc_card", "Sabacc"],
	["housing", "Deeds/Decor"],
	["junk", "Junk"],
	["medical", "Medical"],
	["other", "Misc"],  # whatever no other tab takes (tab_of)
]
# Always at the top of every list it's in, whatever the sort: the Rescue
# Beacon everyone carries (the way home when you're stuck).
const PINNED := ["rescue_beacon"]
# Where the rescue beacon goes until it's bound elsewhere (core starports.h).
const BEACON_DEFAULT := "Mos Eisley Starport"

var species := "human"
var gender := "male"
var appearance_json := "{}"
var credits := 0
var faction_points := 0
var active_loadout_idx := 0
var catalog: Array = []
var inventory: Array = []
var loadouts: Array = []
var ship_loadouts: Array = []  # [{slot_index, name, chassis_id, part_ids}]
var store: Object = null
var field_workshop := false  # wears a Field Workshop belt: the vault button opens a workbench
var at_bench := false        # within reach of a crafting station (HubUI.at_workbench): Salvage is offered
# The rescue beacon (admin report 275; SwbfoClient.get_beacon): {planet, starport}
# it takes you to, and "here", the starport you stand in ("" none: Bind Here greyed out).
var beacon: Dictionary = {}
# Its footer buttons as last painted (Teleport, Bind Here), for their tooltips.
var beacon_use_rect := Rect2()
var beacon_bind_rect := Rect2()

var _edit_slot := 0
var _ship_slot := 0            # the ship loadout being edited (Ships mode)
var _paperdoll_mode := "gear"  # "gear", "appearance" or "ships"
var _category := "all"
# The list's sort (bug report 307): [[field, dir]], most important first
# (ItemSort; empty: by name).
var sort_keys: Array = []
# The datapad's companions (SwbfoClient.get_specialist()["companions"]) and
# the specialist book (names of their kinds), for the Companions tab and the
# Companion slot (bug report 309).
var companions: Array = []
var companion_book: Dictionary = {}
var _companion_rows: Array = []  # the Companions tab's companions as last listed (before its items)
var _hover_comp: Dictionary = {}  # the companion row under the mouse
var _drag_companion := 0          # a companion being dragged (its datapad id)
var sort_button_rects: Array[Rect2] = []  # the sort buttons as last drawn (game/tests/inventory_tabs_test.gd)
var _scroll := 0
var _rows_visible := 8
var _selected_item_id := 0
var _confirm_destroy_id := 0
var _dragging_inst: Dictionary = {}
var _drag_origin := Vector2.ZERO
var _drag_active := false
var _mouse_pos := Vector2.ZERO
var _hover_inst: Dictionary = {}
var _slot_rects: Array = []    # [{rect, slot, is_app, item_id}] (item_id: what's in it, 0 for nothing)
## The socket diamonds last painted, on item list rows and gear slots (bug report 271):
## [{kind "row"|"slot", id, area (its row or slot), rects, flags, text_end (x its text ends at)}]
var socket_marks: Array = []
var _filtered: Array = []
var _def_by_id: Dictionary = {}
var _hidden_slots: PackedStringArray = []  # worn, but not shown on this species
# Copy From (bug report 187): "" closed, "pick" choosing the loadout to copy
# from, "confirm" asking before it overwrites; the one picked; the line
# saying it's done, and until when (msec) it shows.
var _copy_step := ""
var _copy_from := -1
var _copy_note := ""
var _copy_note_until := 0
var copy_button_rect := Rect2()  # where Copy From... was last drawn (game/tests/loadout_copy_layout_test.gd)
var copy_popup_rect := Rect2()   # and its chooser, while open
# Salvage's question (2026-12-21): the item asked about (0: none open), for a
# blue or better one (ItemGrade.salvage_asks); where it was last drawn.
var _salvage_ask_id := 0
var salvage_popup_rect := Rect2()
# Fitting an augment (docs/AUGMENTS.md): the augment being fitted (0: not
# fitting; the list shows only what it fits that has sockets), the item
# picked (its sockets asked), and a filled socket picked (asked first: its
# augment is destroyed; -1 none). Where the chooser was last drawn.
var _fit_aug_id := 0
var _fit_item_id := 0
var _fit_socket := -1
var fit_popup_rect := Rect2()
var bottom_line_rects: Array[Rect2] = []  # the left panel's foot lines as last drawn
# The item tooltip as last drawn (the list's, or an equipped slot's: bug
# report 203), and its title; empty when none showed
# (game/tests/slot_tooltip_test.gd).
var tooltip_rect := Rect2()
var tooltip_title := ""
const COPY_LABEL := "Copy From..."
const HIDE_W := 30.0                              # a Cosmetic Override slot's Hide toggle, units wide (bug report 318)
const HIDDEN_LOOK := Color(0.45, 0.48, 0.55)      # "(Hidden)" in a hidden override slot: dimmer than DIM
const STATS_LINE_STEP := 18.0    # the second stats line under the first

var _viewport: SubViewport
var _stage: CharacterStage
var _stage_camera: Camera3D
var _stage_key := ""
var _stage_worn_key := ""
var _stage_rect := Rect2()
var _rotating := false
var _name_edit: LineEdit       # a loadout's new name, while renaming
var _search_edit: LineEdit     # filters the list by name as it's typed


func _ready() -> void:
	_name_edit = LineEdit.new()
	_name_edit.visible = false
	_name_edit.max_length = 20
	_name_edit.placeholder_text = "Loadout name, then Enter"
	_name_edit.text_submitted.connect(_on_rename_submitted)
	_name_edit.gui_input.connect(func(event: InputEvent) -> void:
		if event is InputEventKey and event.pressed and (event as InputEventKey).physical_keycode == KEY_ESCAPE:
			_name_edit.visible = false  # (Escape: not renamed after all)
			_name_edit.release_focus()
			queue_redraw())
	add_child(_name_edit)
	_search_edit = LineEdit.new()
	_search_edit.visible = false
	_search_edit.max_length = 40
	_search_edit.placeholder_text = "Search by name"
	_search_edit.clear_button_enabled = true
	_search_edit.text_changed.connect(func(_t: String) -> void:
		_scroll = 0
		queue_redraw())
	_search_edit.gui_input.connect(func(event: InputEvent) -> void:
		if event is InputEventKey and event.pressed and (event as InputEventKey).physical_keycode == KEY_ESCAPE:
			_search_edit.release_focus()  # (Escape: back to the screen; again closes it)
			_search_edit.accept_event())
	add_child(_search_edit)
	if not DisplayServer.get_name().to_lower().contains("headless"):
		_setup_viewport()


# Names the loadout being edited (blank: unnamed, its primary weapon's name
# shows: LoadoutNames).
func _on_rename_submitted(new_name: String) -> void:
	_name_edit.visible = false
	_name_edit.release_focus()
	if _paperdoll_mode == "ships":
		var ship := _current_ship().duplicate(true)
		ship["name"] = new_name.strip_edges()  # (blank: unnamed, its chassis names it)
		_save_ship(ship)
		return
	var lo := _current_loadout().duplicate(true)
	var cleaned := new_name.strip_edges()
	lo["name"] = cleaned if cleaned != "" else "Loadout %d" % (_edit_slot + 1)
	for i in loadouts.size():  # shown at once; the server's copy follows
		if int((loadouts[i] as Dictionary).get("slot_index", -1)) == _edit_slot:
			loadouts[i] = lo
	loadout_saved.emit(_edit_slot, lo)
	queue_redraw()


# A loadout's name for its tab: its shown name (loadout_names), as much of it
# as fits beside the active mark.
func _tab_label(slot: int, names: Dictionary) -> String:
	var suffix := " *" if slot == active_loadout_idx else ""
	var room: float = 88.0 * u - art.text_width("gamefont_small", suffix, u)
	return fit_text("gamefont_small", str(names.get(slot, "")), room) + suffix


# The five ground loadouts' names as shown, {slot: name} (admin report 292): the
# player's name, else the primary weapon's ("DLT-20A Longblaster", a second
# "... 2"), else "Empty Loadout". No slot numbers.
func loadout_names() -> Dictionary:
	var all: Array = []
	for slot in 5:
		all.append(_loadout_at(slot))
	return LoadoutNames.character_names(all, inventory, _item_base_name)


# An item's name without its Mk, for a loadout named after its weapon.
func _item_base_name(def_id: String) -> String:
	if store != null and store.has_method("item_display_name"):
		return str(store.item_display_name(def_id, 0))
	return str((ItemTooltip.def_or_retired(_def_by_id, def_id) as Dictionary).get("name", def_id))


# A ship loadout's name for its tab: its shown name (ship_names), as much
# of it as fits.
func _ship_tab_label(slot: int, names: Dictionary) -> String:
	return fit_text("gamefont_small", str(names.get(slot, "")), 112.0 * u)


# The five ship loadouts' names as shown, {slot: name} (admin report 279):
# core ship_loadout_names, the player's name, else the chassis's ("Vulture
# Droid", a second "Vulture Droid 2"), else "Empty Ship". No slot numbers.
func ship_names() -> Dictionary:
	var all: Array = []
	for slot in 5:
		all.append(_ship_at(slot))
	if store != null and store.has_method("ship_loadout_names"):
		return store.ship_loadout_names(all, inventory)
	var out := {}  # (no store, as in a bare test: the saved names)
	for lo: Dictionary in all:
		out[int(lo.get("slot_index", 0))] = str(lo.get("name", ""))
	return out


func _current_ship() -> Dictionary:
	return _ship_at(_ship_slot)


func _ship_at(slot: int) -> Dictionary:
	for lo: Dictionary in ship_loadouts:
		if int(lo.get("slot_index", -1)) == slot:
			return lo
	return {"slot_index": slot, "name": "", "chassis_id": 0, "part_ids": {}}


# Sent to the server, and shown at once (its copy follows).
func _save_ship(ship: Dictionary) -> void:
	var found := false
	for i in ship_loadouts.size():
		if int((ship_loadouts[i] as Dictionary).get("slot_index", -1)) == int(ship.get("slot_index", -1)):
			ship_loadouts[i] = ship
			found = true
	if not found:
		ship_loadouts.append(ship)
	ship_loadout_saved.emit(ship)
	queue_redraw()


func _ship_item_in(ship: Dictionary, slot: String) -> int:
	if slot == "chassis":
		return int(ship.get("chassis_id", 0))
	return int((ship.get("part_ids", {}) as Dictionary).get(slot, 0))


func _setup_viewport() -> void:
	_viewport = SubViewport.new()
	_viewport.own_world_3d = true
	_viewport.transparent_bg = true
	_viewport.size = Vector2i(260, 320)
	_viewport.render_target_update_mode = SubViewport.UPDATE_DISABLED
	add_child(_viewport)

	var env := Environment.new()
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.7, 0.72, 0.78)
	var we := WorldEnvironment.new()
	we.environment = env
	_viewport.add_child(we)

	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-35, 30, 0)
	light.light_energy = 1.4
	_viewport.add_child(light)

	_stage_camera = Camera3D.new()
	_stage_camera.fov = 42.0
	_stage_camera.position = Vector3(0.0, 1.05, 2.75)
	_stage_camera.look_at(Vector3(0.0, 0.92, 0.0), Vector3.UP)
	_viewport.add_child(_stage_camera)

	_stage = CharacterStage.new()
	_viewport.add_child(_stage)


func open_screen() -> void:
	_edit_slot = clampi(active_loadout_idx, 0, 4)
	_confirm_destroy_id = 0
	_dragging_inst = {}
	_drag_companion = 0
	_drag_active = false
	_copy_step = ""
	_copy_note = ""
	_salvage_ask_id = 0
	_rebuild_lookup()
	_sync_stage()
	if _viewport != null:
		_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	visible = true
	queue_redraw()


func close_screen() -> void:
	visible = false
	if _name_edit != null:
		_name_edit.visible = false
	if _search_edit != null:
		_search_edit.release_focus()
	_dragging_inst = {}
	_drag_companion = 0
	_drag_active = false
	_copy_step = ""
	_salvage_ask_id = 0
	if _viewport != null:
		_viewport.render_target_update_mode = SubViewport.UPDATE_DISABLED


func refresh_data() -> void:
	_rebuild_lookup()
	if visible:
		_sync_stage()
		queue_redraw()


# The catalog's definitions by id and the species' hidden slots: built again
# only for another catalog or species (it's asked every frame, with new
# data, and the catalog is thousands of items).
var _lookup_catalog: Array = []
var _lookup_size := -1
var _lookup_species := "?"


func _rebuild_lookup() -> void:
	if is_same(catalog, _lookup_catalog) and catalog.size() == _lookup_size and species == _lookup_species:
		return
	_lookup_catalog = catalog
	_lookup_size = catalog.size()
	_lookup_species = species
	_def_by_id.clear()
	for def: Dictionary in catalog:
		_def_by_id[str(def.get("id", ""))] = def
	_hidden_slots = PackedStringArray()
	if ClassDB.class_exists("SwbfoCharacterStore"):
		for sp: Dictionary in SwbfoCharacterStore.get_species_list():
			if str(sp.get("id", "")) == species:
				_hidden_slots = sp.get("hidden_slots", PackedStringArray())
				break


func _current_loadout() -> Dictionary:
	return _loadout_at(_edit_slot)


func _loadout_at(slot: int) -> Dictionary:
	for lo: Dictionary in loadouts:
		if int(lo.get("slot_index", -1)) == slot:
			return lo
	return {
		"slot_index": slot,
		"name": "Loadout %d" % (slot + 1),
		"primary_id": 0,
		"sidearm_id": 0,
		"secondary_id": 0,
		"gear_ids": {},
		"appearance_ids": {},
		"appearance_hidden": [],
	}


# A loadout's hidden Cosmetic Override slots (bug report 318: core
# CharacterLoadout::appearance_hidden): nothing is drawn in one, neither the
# gear's piece nor the override's, and what's under shows. An Array of slots.
static func hidden_looks(lo: Dictionary) -> Array:
	var v: Variant = lo.get("appearance_hidden", [])
	if v is PackedStringArray:
		return Array(v as PackedStringArray)
	return v as Array if v is Array else []


# `lo` (a copy) with its override slot `slot` hidden or not.
static func with_look_hidden(lo: Dictionary, slot: String, hide: bool) -> Dictionary:
	var out := lo.duplicate(true)
	var hidden := hidden_looks(lo).duplicate()
	hidden.erase(slot)
	if hide:
		hidden.append(slot)
	out["appearance_hidden"] = hidden
	return out


# A loadout's name in full, as shown (loadout_names).
func _loadout_name(slot: int) -> String:
	return str(loadout_names().get(slot, ""))


# How many slots a loadout fills, gear and cosmetic override together.
static func loadout_item_count(lo: Dictionary) -> int:
	var n := 0
	for key in ["primary_id", "sidearm_id", "secondary_id"]:
		if int(lo.get(key, 0)) > 0:
			n += 1
	for panel in ["gear_ids", "appearance_ids"]:
		for v: Variant in (lo.get(panel, {}) as Dictionary).values():
			if int(v) > 0:
				n += 1
	return n


# Loadout `source`'s every slot as loadout `target` (its slot and name kept), as
# the server copies it (GameServer::copy_character_loadout): the same items,
# which any number of loadouts can hold at once.
static func copied_loadout(source: Dictionary, target: Dictionary) -> Dictionary:
	var out := source.duplicate(true)
	out["slot_index"] = int(target.get("slot_index", 0))
	out["name"] = str(target.get("name", "Loadout %d" % (int(target.get("slot_index", 0)) + 1)))
	return out


# "Sniper's", "Rockets'".
static func _possessive(who: String) -> String:
	return who + ("'" if who.ends_with("s") else "'s")


# Copies the chosen loadout into the one being edited: asked of the server,
# and shown at once (its copy follows, as a rename's does).
func _copy_into_current(from_slot: int) -> void:
	if from_slot < 0 or from_slot > 4 or from_slot == _edit_slot:
		return
	var from_name := _loadout_name(from_slot)
	var to_name := _loadout_name(_edit_slot)
	var copied := copied_loadout(_loadout_at(from_slot), _current_loadout())
	var found := false
	for i in loadouts.size():
		if int((loadouts[i] as Dictionary).get("slot_index", -1)) == _edit_slot:
			loadouts[i] = copied
			found = true
	if not found:
		loadouts.append(copied)
	loadout_copied.emit(from_slot, _edit_slot)
	_copy_note = "Copied %s gear into %s." % [_possessive(from_name), to_name]
	_copy_note_until = Time.get_ticks_msec() + 5000
	_sync_stage()


# The Copy From chooser over the left panel, below its header row: first
# the other four loadouts to copy from, then the question before it
# overwrites. A click anywhere off it cancels.
func _paint_copy_popup(left: Rect2) -> void:
	region(Rect2(Vector2.ZERO, size), "copy:cancel")
	draw_rect(left, ui(Color(0, 0, 0, 0.55)))
	var pad := 14.0 * u
	var w := minf(left.size.x - 40 * u, 330 * u)
	var x0 := left.get_center().x - w * 0.5
	var top := left.position.y + 48 * u  # (under Rename, Ships, Gear and Cosmetic Override)
	var row_h := 26.0 * u
	var gap := 6.0 * u
	var title_h: float = art.line_height("gamefont_small", u) + 2 * u
	var tiny_h: float = art.line_height("gamefont_tiny", u) + 2 * u
	var target := _loadout_name(_edit_slot)
	if _copy_step == "pick":
		var h := pad + title_h + gap + 4 * (row_h + gap) + gap + row_h + pad
		copy_popup_rect = Rect2(x0, top, w, h)
		draw_rect(copy_popup_rect, ui(Color(0.02, 0.03, 0.06, 0.96)))
		frame(copy_popup_rect, "border_popup")
		region(copy_popup_rect, "copy:panel")
		text("gamefont_small", fit_text("gamefont_small", "Copy into %s from:" % target, w - pad * 2),
				Vector2(copy_popup_rect.get_center().x, top + pad), "Center", ACCENT)
		var by := top + pad + title_h + gap
		# (A button's label is drawn at its height over 40: Bf2Art.draw_button.)
		var label_scale := row_h / 40.0 / u
		for s in 5:
			if s == _edit_slot:
				continue
			var label := _loadout_name(s) + ("  (empty)" if loadout_item_count(_loadout_at(s)) == 0 else "")
			button(Rect2(x0 + pad, by, w - pad * 2, row_h),
					fit_text("gamefont_small", label, w - pad * 2 - row_h - 8 * u, label_scale), "copy:from:%d" % s)
			by += row_h + gap
		button(Rect2(copy_popup_rect.get_center().x - 60 * u, by + gap, 120 * u, row_h), "Cancel", "copy:cancel")
	elif _copy_step == "confirm":
		var source := _loadout_name(_copy_from)
		var title := wrap_lines("gamefont_small", "Copy %s gear into %s?" % [_possessive(source), target], w - pad * 2)
		var body := wrap_lines("gamefont_tiny",
				"This replaces everything in %s: its gear and Cosmetic Override. %s keeps its own (loadouts share items)."
				% [target, source], w - pad * 2)
		var h := pad + title.size() * title_h + gap + body.size() * tiny_h + gap * 2 + row_h + pad
		copy_popup_rect = Rect2(x0, top, w, h)
		draw_rect(copy_popup_rect, ui(Color(0.02, 0.03, 0.06, 0.96)))
		frame(copy_popup_rect, "border_popup")
		region(copy_popup_rect, "copy:panel")
		var ty := top + pad
		for line in title:
			text("gamefont_small", line, Vector2(copy_popup_rect.get_center().x, ty), "Center", ACCENT)
			ty += title_h
		ty += gap
		for line in body:
			text("gamefont_tiny", line, Vector2(copy_popup_rect.get_center().x, ty), "Center", TEXT)
			ty += tiny_h
		var bw := minf(120 * u, (w - pad * 2 - gap) * 0.5)
		var by := copy_popup_rect.end.y - pad - row_h
		button(Rect2(copy_popup_rect.get_center().x - gap * 0.5 - bw, by, bw, row_h), "Copy", "copy:yes")
		button(Rect2(copy_popup_rect.get_center().x + gap * 0.5, by, bw, row_h), "Cancel", "copy:cancel")


# Closes the Copy From chooser or Salvage's question if one is open
# (Escape, or a panel key: it goes before the screen does). True if it was.
func close_popup() -> bool:
	if _copy_step == "" and _salvage_ask_id == 0 and _fit_aug_id == 0:
		return false
	_copy_step = ""
	_copy_from = -1
	_salvage_ask_id = 0
	_stop_fitting()
	queue_redraw()
	return true


# Whether a chooser or question is open over the screen. (Picking the item
# an augment goes in isn't: that's the list.)
func _popup_open() -> bool:
	return _copy_step != "" or _salvage_ask_id != 0 or _fit_item_id != 0


func _stop_fitting() -> void:
	_fit_aug_id = 0
	_fit_item_id = 0
	_fit_socket = -1


## Whether an item definition is an augment, fitted into gear's sockets from
## here (docs/AUGMENTS.md); droid modules and the Stim Additive aren't.
static func is_augment(def: Dictionary) -> bool:
	return is_emblem(def) or (str(def.get("kind", "")) == "enhancement" \
			and str(def.get("module_for", "")) in ["ranged", "melee", "armor", "shield"])


# A Sabacc emblem (docs/SABACC.md, Emblems): fitted to a card's emblem slot
# the way an augment is to a socket.
static func is_emblem(def: Dictionary) -> bool:
	return str(def.get("kind", "")) == "sabacc_emblem"


# An item's sockets and the augments in them, in order: [count, names].
func _sockets_of(inst: Dictionary) -> Array:
	if store == null or inst.is_empty():
		return [0, PackedStringArray()]
	var stats: Dictionary = store.resolve_item_stats(str(inst.get("def_id", "")), int(inst.get("grade", 1)),
			int(inst.get("mark", 0)), str(inst.get("color_json", "{}")))
	return [int(stats.get("sockets", 0)), stats.get("modules", PackedStringArray())]


# The socket chooser over the item list: "Fit <augment> into <item>", a
# button a socket ("Socket 2: Heat Sink"), Cancel. A filled one asks first
# (fit_ask, as Salvage's question). Gone if the augment or item is.
func _paint_fit_popup(right: Rect2) -> void:
	var aug := _inst_by_id(_fit_aug_id)
	var inst := _inst_by_id(_fit_item_id)
	if aug.is_empty() or inst.is_empty():
		_stop_fitting()
		return
	var adef: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(aug.get("def_id", "")))
	var idef: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(inst.get("def_id", "")))
	var held := _sockets_of(inst)
	var count := int(held[0])
	var names: PackedStringArray = held[1]
	# (An emblem goes in a card's slot: docs/SABACC.md, Emblems.)
	var slot_word := "slot" if is_emblem(adef) else "socket"
	if _fit_socket >= 0 and _fit_socket < names.size():
		fit_popup_rect = confirm_popup(right, "Destroy the %s?" % names[_fit_socket],
				"Fitting the %s into %s %d of the %s destroys the %s in it, for good."
				% [ItemTooltip.item_name(adef, aug), slot_word, _fit_socket + 1, ItemTooltip.item_name(idef, inst),
				names[_fit_socket]], "Fit", "fit_ask")
		return
	_fit_socket = -1
	region(Rect2(Vector2.ZERO, size), "fit:cancel")
	draw_rect(right, ui(Color(0, 0, 0, 0.55)))
	var pad := 14.0 * u
	var w := minf(right.size.x - 40 * u, 330 * u)
	var row_h := 26.0 * u
	var gap := 6.0 * u
	var title_h: float = art.line_height("gamefont_small", u) + 2 * u
	var tiny_h: float = art.line_height("gamefont_tiny", u) + 2 * u
	var title_lines := wrap_lines("gamefont_small", "Fit the %s into the %s"
			% [ItemTooltip.item_name(adef, aug), ItemTooltip.item_name(idef, inst)], w - pad * 2)
	var body_lines := wrap_lines("gamefont_tiny", "Pick a slot. Fitting over an emblem destroys it. One voice emblem to a card."
			if is_emblem(adef) else "Pick a socket. Fitting over an augment destroys it.", w - pad * 2)
	var h := pad + title_lines.size() * title_h + gap + body_lines.size() * tiny_h + gap * 2 \
			+ (count + 1) * (row_h + gap) + pad
	var box := Rect2(right.get_center().x - w * 0.5, right.get_center().y - h * 0.5, w, h)
	draw_rect(box, ui(Color(0.02, 0.03, 0.06, 0.96)))
	frame(box, "border_popup")
	region(box, "fit:panel")
	fit_popup_rect = box
	var ty := box.position.y + pad
	for line in title_lines:
		text("gamefont_small", line, Vector2(box.get_center().x, ty), "Center", ACCENT)
		ty += title_h
	ty += gap
	for line in body_lines:
		text("gamefont_tiny", line, Vector2(box.get_center().x, ty), "Center", TEXT)
		ty += tiny_h
	ty += gap * 2
	for i in count:
		var label := "%s %d: %s" % [slot_word.capitalize(), i + 1, names[i] if i < names.size() else "empty"]
		button(Rect2(box.position.x + pad, ty, w - pad * 2, row_h), label, "fit:socket:%d" % i)
		ty += row_h + gap
	button(Rect2(box.get_center().x - 60 * u, ty, 120 * u, row_h), "Cancel", "fit:cancel")


# Fits the augment into a socket of the item picked, and stops fitting.
func _fit_into(socket: int) -> void:
	if _fit_aug_id > 0 and _fit_item_id > 0 and socket >= 0:
		augment_fit_requested.emit(_fit_item_id, _fit_aug_id, socket)
		_selected_item_id = _fit_item_id
	_stop_fitting()


# Salvage's question over the item list: "Salvage <item>?", Salvage and
# Cancel, as Copy From...'s asks. Gone if the item is.
func _paint_salvage_popup(right: Rect2) -> void:
	var inst := _inst_by_id(_salvage_ask_id)
	if inst.is_empty():
		_salvage_ask_id = 0
		return
	var def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(inst.get("def_id", "")))
	var grade := ItemGrade.label(def, inst)
	salvage_popup_rect = confirm_popup(right, "Salvage %s?" % ItemTooltip.item_name(def, inst),
			"This %s item is broken down into some of its materials, and it's gone for good."
			% (grade if grade != "" else "graded"), "Salvage", "salvage_ask")


## Whether the Destroy Item button is offered for an item definition: not for
## one marked NoDestroy (the rescue beacon; the id is the fallback for a
## client library built before the flag was exported).
static func can_destroy_def(def: Dictionary) -> bool:
	return not bool(def.get("no_destroy", false)) and str(def.get("id", "")) != "rescue_beacon"


## Whether the inventory offers Salvage for an item definition (bug report 191):
## at a crafting station (or wearing a Field Workshop), something that has
## anything in it to break down (core salvageable, exported as "salvageable":
## never the rescue beacon, quest items, drinks, medicine, deeds or decor), and
## not in a loadout (the server asks for it unequipped).
static func can_salvage(def: Dictionary, at_station: bool, in_loadout: bool) -> bool:
	return at_station and not in_loadout and bool(def.get("salvageable", false)) \
			and str(def.get("id", "")) != "rescue_beacon"


# The slot under the mouse and the item in it, as last painted: {rect, inst},
# or {} over an empty slot or none.
func _hovered_slot_item() -> Dictionary:
	for sr: Dictionary in _slot_rects:
		if (sr["rect"] as Rect2).has_point(_mouse_pos):
			var inst := _inst_by_id(int(sr.get("item_id", 0)))
			return {} if inst.is_empty() else {"rect": sr["rect"], "inst": inst}
	return {}


# The Companion slot under the mouse with a companion in it: {rect, companion}, or {}.
func _hovered_slot_companion() -> Dictionary:
	for sr: Dictionary in _slot_rects:
		if int(sr.get("companion", 0)) != 0 and (sr["rect"] as Rect2).has_point(_mouse_pos):
			var c := _companion_by_id(int(sr["companion"]))
			return {} if c.is_empty() else {"rect": sr["rect"], "companion": c}
	return {}


func _inst_by_id(id: int) -> Dictionary:
	if id <= 0:
		return {}
	for inst: Dictionary in inventory:
		if int(inst.get("id", 0)) == id:
			return inst
	return {}


# What the preview shows of the loadout being edited, as the world shows it
# (core resolve_worn_models): its gear and cosmetic override, a bodysuit in
# place of everything, a Wookiee's or Ithorian's own armor, nothing in a
# hidden override slot (bug report 318). "" without a store.
func preview_worn_csv() -> String:
	if store != null and store.has_method("worn_models"):
		return str(store.worn_models(species, gender, _current_loadout(), inventory))
	return ""


func _sync_stage() -> void:
	if _stage == null:
		return
	var lo := _current_loadout()
	var worn_csv := preview_worn_csv()
	var ov_rel := worn_csv.trim_prefix("override:") if worn_csv.begins_with("override:") else ""
	var key := "%s|%s|%s|%s" % [species, gender, appearance_json, ov_rel]
	if key != _stage_key:
		_stage_key = key
		if ov_rel != "":
			_stage.load_override(ov_rel)
		else:
			_stage.load_species(species, gender)
			var app: Dictionary = {}
			var parsed: Variant = JSON.parse_string(appearance_json)
			if parsed is Dictionary:
				app = parsed
			_stage.apply_appearance(app, 0.88, 1.12, 1.78)
			var hair_id := str(app.get("hair", ""))
			if hair_id != "":
				_stage.set_hair("hairs/" + hair_id + ".gltf", app.get("colors", {}))
		_stage_worn_key = ""

	var worn: Array = [] if ov_rel != "" else Array(worn_csv.split(",", false))
	# In the hand: the primary, else the sidearm (as the world draws a real
	# weapon first); neither, empty hands.
	var weapon_model := ""
	var anim_set := "rifle"
	for hand_key in ["primary_id", "sidearm_id"]:
		var held := _inst_by_id(int(lo.get(hand_key, 0)))
		if not held.is_empty():
			var def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(held.get("def_id", "")))
			weapon_model = str(def.get("model", ""))
			anim_set = str(def.get("anim_set", "rifle"))  # (a launcher's bazooka stance)
			break
	if weapon_model == "none":
		weapon_model = ""
	var wkey := "|".join(worn) + "::" + weapon_model + "::" + anim_set
	if wkey != _stage_worn_key:
		_stage_worn_key = wkey
		_stage.set_worn_models(worn, weapon_model, anim_set)


func _gui_input(event: InputEvent) -> void:
	# The Copy From chooser or Salvage's question open: only its buttons (a
	# left click; anywhere off it cancels). No dragging, turning the preview
	# or scrolling under it.
	if _popup_open():
		if event is InputEventMouseButton and (event as InputEventMouseButton).button_index != MOUSE_BUTTON_LEFT:
			accept_event()
			return
		if event is InputEventMouseMotion:
			_mouse_pos = event.position
		_rotating = false
		super._gui_input(event)
		return
	if event is InputEventMouseMotion:
		_mouse_pos = event.position
		if _rotating and _stage != null:
			_stage.rotate_by(event.relative.x * 0.012)
			accept_event()
			return
		if (not _dragging_inst.is_empty() or _drag_companion != 0) and _mouse_pos.distance_to(_drag_origin) > 6.0 * u:
			_drag_active = true
		queue_redraw()
	elif event is InputEventMouseButton:
		if event.button_index == MOUSE_BUTTON_WHEEL_UP and event.pressed:
			_scroll = maxi(0, _scroll - 1)
			queue_redraw()
			accept_event()
			return
		elif event.button_index == MOUSE_BUTTON_WHEEL_DOWN and event.pressed:
			_scroll = mini(maxi(0, _list_count() - _rows_visible), _scroll + 1)
			queue_redraw()
			accept_event()
			return
		elif event.button_index == MOUSE_BUTTON_RIGHT and event.pressed:
			for sr: Dictionary in _slot_rects:
				if (sr["rect"] as Rect2).has_point(event.position):
					_unequip_slot(str(sr["slot"]), bool(sr["is_app"]))
					accept_event()
					return
		elif event.button_index == MOUSE_BUTTON_LEFT:
			if event.pressed:
				if _stage_rect.has_point(event.position):
					_rotating = true
					accept_event()
					return
				if not _hover_inst.is_empty() and _fit_aug_id != 0:
					# Fitting an augment: the item it goes in; its sockets asked.
					_fit_item_id = int(_hover_inst.get("id", 0))
					_fit_socket = -1
					queue_redraw()
					accept_event()
					return
				if not _hover_inst.is_empty():
					_dragging_inst = _hover_inst
					_drag_origin = event.position
					_drag_active = false
					_selected_item_id = int(_hover_inst.get("id", 0))
					_confirm_destroy_id = 0
					if event.double_click:
						_quick_equip(_hover_inst)
						_dragging_inst = {}
						accept_event()
						return
				if not _hover_comp.is_empty():
					# A companion (bug report 309): dragged onto the Companion
					# slot, or double-clicked, it's this loadout's.
					_drag_companion = int(_hover_comp.get("id", 0))
					_drag_origin = event.position
					_drag_active = false
					if event.double_click:
						_paperdoll_mode = "gear"
						_set_companion(_drag_companion)
						_drag_companion = 0
						accept_event()
						return
			else:
				_rotating = false
				if _drag_companion != 0:
					var dropped := _drag_companion
					var was_drag := _drag_active
					_drag_companion = 0
					_drag_active = false
					if was_drag:
						for sr: Dictionary in _slot_rects:
							if (sr["rect"] as Rect2).has_point(event.position) and str(sr["slot"]) == "companion":
								_set_companion(dropped)
								break
						queue_redraw()
						accept_event()
						return
				if _drag_active and not _dragging_inst.is_empty():
					for sr: Dictionary in _slot_rects:
						if (sr["rect"] as Rect2).has_point(event.position):
							_try_equip_into(_dragging_inst, str(sr["slot"]), bool(sr["is_app"]))
							break
					_dragging_inst = {}
					_drag_active = false
					queue_redraw()
					accept_event()
					return
				_dragging_inst = {}
				_drag_active = false
	super._gui_input(event)


func _paint() -> void:
	socket_marks.clear()
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.6)))
	var box := centered(920, 540, Vector2(0, 8))
	text("gamefont_large", "GEAR & LOADOUTS", Vector2(size.x * 0.5, box.position.y - 38 * u), "Center", ACCENT)
	frame(box)

	var x := box.position.x + 16 * u
	var y := box.position.y + 12 * u
	var ships := _paperdoll_mode == "ships"
	var names := ship_names() if ships else loadout_names()
	for s in 5:
		if ships:  # (wider: a ship's tab shows its name, "Vulture Droid 2", not "S2")
			button(Rect2(x + s * 128 * u, y, 122 * u, 28 * u), _ship_tab_label(s, names), "stab:%d" % s, _ship_slot == s)
		else:  # (wider than "L1" was: its tab shows its name, cut short if long; Activate sits after them)
			button(Rect2(x + s * 100 * u, y, 96 * u, 28 * u), _tab_label(s, names), "tab:%d" % s, _edit_slot == s)

	if not ships:
		button(Rect2(x + 504 * u, y, 134 * u, 28 * u),
				"Active" if _edit_slot == active_loadout_idx else "Activate Loadout",
				"activate", false, false, _edit_slot != active_loadout_idx)
	text("gamefont_small", "%d FP  |  %d Cr" % [faction_points, credits],
			Vector2(box.end.x - 8 * u, box.position.y - 22 * u), "Right", ACCENT)
	button(Rect2(box.end.x - 254 * u, y, 142 * u, 28 * u), "Field Workshop" if field_workshop else "Material Vault", "vault")
	button(Rect2(box.end.x - 104 * u, y, 88 * u, 28 * u), "Close", "close", false, true)

	var left := Rect2(x, y + 38 * u, 468 * u, box.size.y - 62 * u)
	var right := Rect2(left.end.x + 12 * u, y + 38 * u, box.end.x - left.end.x - 28 * u, box.size.y - 62 * u)
	_paint_paperdoll(left)
	_paint_inventory(right)

	tooltip_rect = Rect2()
	tooltip_title = ""
	var beacon_tip := _beacon_tip_at(_mouse_pos)
	var slot_hover := _hovered_slot_item()
	if _drag_active and not _dragging_inst.is_empty():
		# (The ghost, and no tooltip.)
		var ddef: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(_dragging_inst.get("def_id", "")))
		var ghost := Rect2(_mouse_pos + Vector2(10, 10) * u, Vector2(180, 26) * u)
		frame(ghost, "border_popup")
		text("gamefont_tiny", ItemTooltip.item_name(ddef, _dragging_inst), ghost.position + Vector2(8, 6) * u, "Left",
				ItemTooltip.name_color(ddef, _dragging_inst))
	elif _drag_active and _drag_companion != 0:
		var dc := _companion_by_id(_drag_companion)
		var cghost := Rect2(_mouse_pos + Vector2(10, 10) * u, Vector2(180, 26) * u)
		frame(cghost, "border_popup")
		text("gamefont_tiny", companion_name(dc, companion_book), cghost.position + Vector2(8, 6) * u, "Left",
				ItemGrade.color_of(int(dc.get("grade", 1))))
	elif _popup_open():
		pass  # (nor under a chooser or question)
	elif not beacon_tip.is_empty():
		# The rescue beacon's Teleport or Bind Here (admin report 275), greyed out or not.
		tooltip_title = str(beacon_tip["title"])
		tooltip_rect = ItemTooltip.draw(self, _mouse_pos, tooltip_title, [{"text": beacon_tip["text"], "color": TEXT}],
				ACCENT, beacon_tip["rect"])
	elif not slot_hover.is_empty():
		# An equipped slot (bug report 203): the list's tooltip for what's in
		# it, beside the slot. It is the equipped one, so nothing to compare.
		var sinst: Dictionary = slot_hover["inst"]
		var sdef: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(sinst.get("def_id", "")))
		tooltip_title = ItemTooltip.item_name(sdef, sinst)
		tooltip_rect = ItemTooltip.draw(self, _mouse_pos, tooltip_title, ItemTooltip.build_lines(sdef, sinst, store),
				ItemTooltip.name_color(sdef, sinst), slot_hover["rect"])
	elif not _hover_comp.is_empty() or not _hovered_slot_companion().is_empty():
		# A companion (its row, or the Companion slot): its Mk, grade, lean and the rest.
		var hc := _hover_comp
		var anchor := Rect2()
		if hc.is_empty():
			var hs := _hovered_slot_companion()
			hc = hs["companion"]
			anchor = hs["rect"]
		tooltip_title = companion_name(hc, companion_book)
		var tpl: Dictionary = (companion_book.get("companions", {}) as Dictionary).get(str(hc.get("template", "")), {})
		var clines := ItemTooltip.companion_lines(hc.merged({"droid": str(tpl.get("kind", "")) == "droid"}))
		clines.append({"text": "Drag onto the Companion slot (or Equip): the one the companion key fields with this loadout",
				"color": DIM})
		tooltip_rect = ItemTooltip.draw(self, _mouse_pos, tooltip_title, clines,
				ItemGrade.color_of(int(hc.get("grade", 1))), anchor)
	elif not _hover_inst.is_empty():
		var hdef: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(_hover_inst.get("def_id", "")))
		var eq := _find_equipped_for_def(hdef)
		var lines := ItemTooltip.build_lines(hdef, _hover_inst, store, eq.get("def", {}), eq.get("inst", {}))
		tooltip_title = ItemTooltip.item_name(hdef, _hover_inst)
		tooltip_rect = ItemTooltip.draw(self, _mouse_pos, tooltip_title, lines, ItemTooltip.name_color(hdef, _hover_inst))
	# Over everything, and its clicks before anything under it.
	if _copy_step != "" and not ships:
		_paint_copy_popup(left)
	if _salvage_ask_id != 0:
		_paint_salvage_popup(right)
	if _fit_item_id != 0:
		_paint_fit_popup(right)


func _paint_paperdoll(box: Rect2) -> void:
	frame(box)
	var x := box.position.x + 10 * u
	var y := box.position.y + 10 * u
	var lo := _current_loadout()
	var shown_name := str(ship_names().get(_ship_slot, "")) if _paperdoll_mode == "ships" \
			else str(loadout_names().get(_edit_slot, ""))
	if _name_edit.visible:
		_name_edit.position = Vector2(x, y)
		_name_edit.size = Vector2(box.size.x - 414 * u, 24 * u)
	else:
		text("gamefont_small", fit_text("gamefont_small", shown_name, box.size.x - 420 * u), Vector2(x, y + 4 * u),
				"Left", ACCENT)
	button(Rect2(box.end.x - 394 * u, y, 68 * u, 24 * u), "Rename", "rename", _name_edit.visible)
	button(Rect2(box.end.x - 320 * u, y, 70 * u, 24 * u), "Ships", "pmode:ships", _paperdoll_mode == "ships")
	button(Rect2(box.end.x - 246 * u, y, 108 * u, 24 * u), "Gear (Combat)", "pmode:gear", _paperdoll_mode == "gear")
	button(Rect2(box.end.x - 134 * u, y, 130 * u, 24 * u), "Cosmetic Override", "pmode:appearance", _paperdoll_mode == "appearance")

	var slots_y := y + 32 * u
	if _paperdoll_mode == "ships":
		_paint_ship(box, x, slots_y)
		return
	_slot_rects.clear()
	var slot_list := GEAR_SLOTS if _paperdoll_mode == "gear" else APPEARANCE_SLOTS
	var col_w := 148.0 * u
	var row_count := (slot_list.size() + 1) / 2
	var avail_h := (box.end.y - 110 * u) - slots_y
	var is_app := _paperdoll_mode == "appearance"
	# Gear slots hold one line (the item, or the slot's name when empty), so
	# they're shorter; the cosmetic override keeps its two-line slots.
	var step := minf((46.0 if is_app else 32.0) * u, avail_h / float(maxi(1, row_count)))
	var slot_h := minf((40.0 if is_app else 27.0) * u, step - 5.0 * u)

	_stage_rect = Rect2(x + col_w + 6 * u, slots_y, box.size.x - col_w * 2 - 32 * u, 280 * u)
	# The preview renders at its box's own size and shape: drawn into a box
	# of another shape, the character came out squeezed thin (tall-looking).
	var want := Vector2i(maxi(16, roundi(_stage_rect.size.x)), maxi(16, roundi(_stage_rect.size.y)))
	if _viewport != null and _viewport.size != want:
		_viewport.size = want
	if _viewport != null and _viewport.get_texture() != null:
		draw_texture_rect(_viewport.get_texture(), _stage_rect, false)
	else:
		draw_rect(_stage_rect, ui(Color(0.08, 0.1, 0.14, 0.7)))
		text("gamefont_tiny", "3D Preview", _stage_rect.get_center(), "Center", DIM)

	var drag_def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(_dragging_inst.get("def_id", ""))) if _drag_active else {}
	for i in slot_list.size():
		var s_id: String = slot_list[i][0]
		var s_lbl: String = slot_list[i][1]
		var left_col := i < row_count
		var row := i if left_col else i - row_count
		var sx := x if left_col else box.end.x - col_w - 10 * u
		var sy := slots_y + row * step
		var r := Rect2(sx, sy, col_w, slot_h)
		var hidden := _hidden_slots.has(s_id)
		var valid_drop := _drag_active and (s_id == "companion" if _drag_companion != 0
				else _is_compatible(drag_def, s_id, is_app))
		var tint := Color(0.65, 1.0, 0.7) if valid_drop else Color.WHITE
		frame(r, "border_3_pieces", tint)
		var is_comp := s_id == "companion" and not is_app
		var eq_id := 0 if is_comp else _equipped_id_in_slot(lo, s_id, is_app)
		var comp := _companion_by_id(_loadout_companion(lo)) if is_comp else {}
		_slot_rects.append({"rect": r, "slot": s_id, "is_app": is_app, "item_id": eq_id,
				"companion": int(comp.get("id", 0))})
		var eq_inst := _inst_by_id(eq_id)
		var eq_name := "(Empty)"
		var eq_color := DIM
		var eq_flags: Array = []  # (its sockets, as diamonds: gear only, a look has none)
		if not comp.is_empty():
			# The loadout's companion (bug report 309): the datapad's, by name.
			eq_name = companion_name(comp, companion_book)
			eq_color = ItemGrade.color_of(int(comp.get("grade", 1)))
		elif not eq_inst.is_empty():
			var edef: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(eq_inst.get("def_id", "")))
			# (Clothing cut for this species shows where the rest doesn't.)
			hidden = hidden and not (edef.get("species", PackedStringArray()) as PackedStringArray).has(species)
			eq_name = ItemTooltip.item_name(edef, eq_inst)
			eq_color = ItemTooltip.name_color(edef, eq_inst)  # its quality's, as in the list
			if not is_app:
				eq_flags = ItemTooltip.socket_flags(store, eq_inst)
		var slot_name := s_lbl + (" (not shown)" if hidden else "")
		# A hidden override slot (bug report 318) shows nothing, whatever's in
		# it: "(Hidden)", dimmed; its [x] clears it to Empty.
		var look_hidden := is_app and hidden_looks(lo).has(s_id)
		if look_hidden:
			eq_name = "(Hidden)"
			eq_color = HIDDEN_LOOK
		# Within the slot (and clear of its [x]): a long name with a Mk is cut short.
		var filled := not eq_inst.is_empty() or not comp.is_empty()
		var has_x := eq_id > 0 or not comp.is_empty() or look_hidden  # (its [x])
		var name_w := col_w - (32.0 if has_x else 12.0) * u
		var pip_px := 7.0 * u
		var pips_w := ItemTooltip.socket_pips_width(eq_flags.size(), pip_px, u)
		if pips_w > 0.0:
			name_w -= pips_w + 4.0 * u  # (the diamonds sit between the name and its [x])
		if is_app:
			# Its two rows centred in the slot (slots shrink when there are many).
			var pad := maxf(2.0 * u, (slot_h - 30.0 * u) * 0.5)
			# (Its name clear of the Hide toggle and [x] beside it.)
			text("gamefont_tiny", fit_text("gamefont_tiny", slot_name, col_w - (34.0 + HIDE_W) * u),
					Vector2(sx + 6 * u, sy + pad), "Left", DIM)
			text("gamefont_tiny", fit_text("gamefont_tiny", eq_name, name_w),
					Vector2(sx + 6 * u, sy + pad + 15 * u), "Left", eq_color)
		else:
			# One line, centred: the item when there is one, else the slot's name.
			var line := fit_text("gamefont_tiny", eq_name if filled else slot_name, name_w)
			var line_y: float = sy + (slot_h - art.line_height("gamefont_tiny", u)) * 0.5
			text("gamefont_tiny", line, Vector2(sx + 6 * u, line_y), "Left", eq_color if filled else DIM)
		if pips_w > 0.0:
			var pip_at := Vector2(r.end.x - 24.0 * u - pips_w, sy + (slot_h - pip_px) * 0.5)
			socket_marks.append({"kind": "slot", "id": eq_id, "area": r, "flags": eq_flags,
					"rects": ItemTooltip.draw_socket_pips(self, pip_at, eq_flags, pip_px),
					"text_end": sx + 6 * u + art.text_width("gamefont_tiny", fit_text("gamefont_tiny", eq_name, name_w), u)})
		if has_x:
			var clear_y := sy + maxf(2.0 * u, (slot_h - 30.0 * u) * 0.5)  # beside the slot's name
			if not is_app:
				clear_y = sy + (slot_h - 16.0 * u) * 0.5  # centred, with the one line
			var clear_r := Rect2(r.end.x - 20 * u, clear_y, 16 * u, 16 * u)
			button(clear_r, "x", "unequip:%s:%s" % ["app" if is_app else "gear", s_id])
		if is_app:
			# Its Hide toggle (bug report 318), left of where its [x] goes,
			# beside the slot's name; lit while hidden.
			var hide_y := sy + maxf(2.0 * u, (slot_h - 30.0 * u) * 0.5)
			var hide_r := Rect2(r.end.x - (24.0 + HIDE_W) * u, hide_y, HIDE_W * u, 16 * u)
			button(hide_r, "Hide", "apphide:" + s_id, look_hidden)

	# Bottom stats summary
	bottom_line_rects.clear()
	var stats_y := _stats_top(box)
	var st: Dictionary = store.compute_loadout_stats(species, lo, inventory) if store != null else {}
	if not st.is_empty():
		# Worn as: the class most pieces are (clothing is Unarmored), the
		# armor profession taking hits levels.
		_bottom_line("Health: %.0f   |   Run: %.1f m/s   |   Energy: %.0f   |   Worn as: %s" % [
				float(st.get("max_health", 400)), float(st.get("run_speed", 6.5)), float(st.get("max_energy", 100)),
				ItemTooltip.armor_class_label(str(st.get("armor_class", "none")))],
				Vector2(x, stats_y), TEXT)
		_bottom_line("Armor: %d%%   |   Laser: %d%%   |   Ballistic: %d%%   |   Explosive: %d%%" % [
				roundi(float(st.get("mitigation", 0)) * 100),
				roundi(float(st.get("mitigation_laser", 0)) * 100),
				roundi(float(st.get("mitigation_ballistic", 0)) * 100),
				roundi(float(st.get("mitigation_explosive", 0)) * 100)],
				Vector2(x, stats_y + STATS_LINE_STEP * u), DIM)
	# Two lines: as one it ran past the panel's right edge.
	_bottom_line("Drag items onto slots (or double-click). Right-click or [x] unequips.",
			Vector2(x, _help_top(box)), DIM)
	_bottom_line("Cosmetic Override: worn only for its look.", Vector2(x, box.end.y - 24 * u), DIM)

	# Copy From... (bug report 187): in the gap between the stats lines and
	# the help lines, at the panel's right; what was last copied beside it
	# for a few seconds.
	copy_button_rect = copy_button_rect_in(box)
	button(copy_button_rect, COPY_LABEL, "copy:open", _copy_step != "")
	if _copy_note != "" and Time.get_ticks_msec() < _copy_note_until:
		var note_y: float = copy_button_rect.get_center().y - art.line_height("gamefont_tiny", u) * 0.5
		_bottom_line(fit_text("gamefont_tiny", _copy_note, copy_button_rect.position.x - 10 * u - x),
				Vector2(x, note_y), ACCENT)


# A line of the left panel's foot, kept in bottom_line_rects.
func _bottom_line(value: String, at: Vector2, color: Color) -> void:
	text("gamefont_tiny", value, at, "Left", color)
	bottom_line_rects.append(Rect2(at, Vector2(art.text_width("gamefont_tiny", value, u),
			art.line_height("gamefont_tiny", u))))


# The left panel's foot: the two stats lines from _stats_top, a step apart,
# the two help lines from _help_top.
func _stats_top(box: Rect2) -> float:
	return box.end.y - 104 * u


func _help_top(box: Rect2) -> float:
	return box.end.y - 42 * u


# Copy From...: between the second stats line's foot and the first help
# line, centred in that gap (at most 22 tall), lined up with the right
# slot column's edge above it, and wide enough for its label.
func copy_button_rect_in(box: Rect2) -> Rect2:
	var top: float = _stats_top(box) + STATS_LINE_STEP * u + art.line_height("gamefont_tiny", u) + 3 * u
	var bottom := _help_top(box) - 3 * u
	var h := minf(22 * u, bottom - top)
	# (A button's label is drawn at its height over 40: Bf2Art.draw_button.)
	var w := maxf(110 * u, art.text_width("gamefont_small", COPY_LABEL, h / 40.0) + h + 16 * u)
	return Rect2(box.end.x - 10 * u - w, top + (bottom - top - h) * 0.5, w, h)


# Ships mode: the ship loadout's slots down the left, what it makes of its
# chassis beside them.
func _paint_ship(box: Rect2, x: float, top: float) -> void:
	_slot_rects.clear()
	_stage_rect = Rect2()
	var ship := _current_ship()
	var col_w := 170.0 * u
	var step := minf(40.0 * u, (box.end.y - 70 * u - top) / float(SHIP_SLOTS.size()))
	var slot_h := step - 6.0 * u
	var drag_def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(_dragging_inst.get("def_id", ""))) if _drag_active else {}
	for i in SHIP_SLOTS.size():
		var s_id: String = SHIP_SLOTS[i][0]
		var r := Rect2(x, top + i * step, col_w, slot_h)
		var tint := Color(0.65, 1.0, 0.7) if _drag_active and _is_compatible(drag_def, "ship:" + s_id, false) \
				else Color.WHITE
		frame(r, "border_3_pieces", tint)
		_slot_rects.append({"rect": r, "slot": "ship:" + s_id, "is_app": false, "item_id": _ship_item_in(ship, s_id)})
		var eq_inst := _inst_by_id(_ship_item_in(ship, s_id))
		var pad := maxf(2.0 * u, (slot_h - 30.0 * u) * 0.5)
		text("gamefont_tiny", SHIP_SLOTS[i][1], Vector2(r.position.x + 6 * u, r.position.y + pad), "Left", DIM)
		if eq_inst.is_empty():
			text("gamefont_tiny", "(None)" if s_id != "chassis" else "(Empty)",
					Vector2(r.position.x + 6 * u, r.position.y + pad + 15 * u), "Left", DIM)
		else:
			var edef: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(eq_inst.get("def_id", "")))
			text("gamefont_tiny", fit_text("gamefont_tiny", ItemTooltip.item_name(edef, eq_inst), col_w - 32 * u),
					Vector2(r.position.x + 6 * u, r.position.y + pad + 15 * u), "Left",
					ItemTooltip.name_color(edef, eq_inst))
			button(Rect2(r.end.x - 20 * u, r.position.y + pad, 16 * u, 16 * u), "x", "sunequip:" + s_id)

	# What it flies as.
	var sx := x + col_w + 16 * u
	var sw := box.end.x - sx - 10 * u
	var sy := top
	var line_h := 18.0 * u
	var stats: Dictionary = store.ship_loadout_stats(ship, inventory) \
			if store != null and store.has_method("ship_loadout_stats") else {}
	if stats.is_empty():
		text("gamefont_small", "No chassis", Vector2(sx, sy), "Left", DIM)
		for i in 5:
			var hint: String = [
				"A chassis is a ship's frame and its stats: a faction",
				"quartermaster sells them. It flies only for its side.",
				"Parts come from a Shipwright. Without Guns or",
				"Ordnance a ship has none; a Shield part puts a",
				"shield over its hull.",
			][i]
			text("gamefont_tiny", hint, Vector2(sx, sy + (i + 1.5) * line_h), "Left", DIM)
	else:
		var chassis_def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(_inst_by_id(_ship_item_in(ship, "chassis")).get("def_id", "")))
		text("gamefont_small", fit_text("gamefont_small", str(chassis_def.get("name", "Chassis")), sw), Vector2(sx, sy),
				"Left", ACCENT)
		text("gamefont_tiny", "%s  |  flies for the %s" % [SHIP_ROLES.get(str(stats.get("role", "")), "Ship"),
				str(stats.get("faction", "")).capitalize()], Vector2(sx, sy + line_h), "Left", TEXT)
		var m: Dictionary = stats.get("mods", {})
		var lines: Array = []
		if bool(m.get("cannons", false)):
			lines.append(["Guns", "damage %s, fire rate %s" % [_pct(m, "damage"), _pct(m, "fire_rate")]])
		else:
			lines.append(["Guns", "none fitted"])
		var heat := ship_heat_text(m)
		if heat != "":
			lines.append(["Heat", heat])
		if bool(m.get("ordnance", false)):
			var rounds := int(m.get("rounds", 0))
			lines.append(["Ordnance", "damage %s, reload %s%s" % [_pct(m, "ordnance_damage"), _pct(m, "ordnance_reload"),
					(", +%d rounds" % rounds) if rounds > 0 else ""]])
		else:
			lines.append(["Ordnance", "none fitted"])
		lines.append(["Engine", "speed %s, turning %s" % [_pct(m, "speed"), _pct(m, "turn")]])
		lines.append(["Booster", "boost %s, energy %s" % [_pct(m, "boost"), _pct(m, "energy")]])
		var shield := float(m.get("shield", 0.0))
		lines.append(["Shield", ("%d%% of the hull, recharge %s" % [roundi(shield * 100.0), _pct(m, "shield_recharge")])
				if shield > 0.0 else "none"])
		lines.append(["Hull", _pct(m, "hull")])
		# Gunner seats: a transport's turrets, the TIE Bomber's tail gun.
		var turret_bits := []
		for key: Array in [["turret_damage", "damage"], ["turret_fire_rate", "fire rate"]]:
			if _pct(m, key[0]) != "stock":
				turret_bits.append("%s %s" % [key[1], _pct(m, key[0])])
		lines.append(["Turrets", ", ".join(turret_bits) + " (gunner seats)" if not turret_bits.is_empty()
				else "stock (gunner seats)"])
		for i in lines.size():
			var ly := sy + (i + 2.5) * line_h
			text("gamefont_tiny", str(lines[i][0]), Vector2(sx, ly), "Left", DIM)
			text("gamefont_tiny", fit_text("gamefont_tiny", str(lines[i][1]), sw - 80 * u), Vector2(sx + 80 * u, ly),
					"Left", TEXT)
	text("gamefont_tiny", "Drag a chassis and parts onto the slots (or double-click).",
			Vector2(x, box.end.y - 42 * u), "Left", DIM)
	text("gamefont_tiny", "In a space battle, stand on a summon pad and press the Mount key.",
			Vector2(x, box.end.y - 24 * u), "Left", DIM)


# A modifier as a change from stock: "+5%", "-15%", "stock". A part's heat
# shows as its guns' shots before overheating, as the tooltip has it
# (ItemTooltip.ship_stat_shown: heat 1.15, -13%).
static func _pct(m: Dictionary, key: String) -> String:
	var d := roundi((ItemTooltip.ship_stat_shown(m, key) - 1.0) * 100.0)
	return "stock" if d == 0 else ("%+d%%" % d)


# The ship view's Heat line: its guns' and turrets' shots before overheating
# against stock ("shots before overheating: guns -13%"); "" when no guns are
# fitted and the turrets are stock.
static func ship_heat_text(m: Dictionary) -> String:
	var bits := []
	if bool(m.get("cannons", false)):
		bits.append("guns " + _pct(m, "heat"))
	if _pct(m, "turret_heat") != "stock":
		bits.append("turrets " + _pct(m, "turret_heat"))
	return "" if bits.is_empty() else "shots before overheating: " + ", ".join(bits)


# The tab (CATEGORIES' id) an item is listed under; "" for none of them,
# which Misc ("other") lists: quest items, blueprints and dye formulas,
# camp kits, augments, the rescue beacon.
static func tab_of(def: Dictionary) -> String:
	var kind := str(def.get("kind", ""))
	match kind:
		"weapon", "instrument", "ammo":
			return "weapon"  # (what you play and what you load, with the guns: bug reports 307, 308)
		"armor", "deflector_shield", "jewelry":
			return "armor"  # (other armor slots: bug report 307)
		"clothing", "bodysuit":
			return "clothing"
		"sabacc_card", "sabacc_emblem":
			return "sabacc_card"
		"vehicle":
			return "vehicle"
		"ship_chassis", "ship_part":
			return "ship"
		"deed", "decor":
			return "housing"
		"junk":
			return "junk"
		"supply":
			var id := str(def.get("id", ""))
			# Eggs, droids, carriers and familiars: with the companions they become.
			if bool(def.get("companion_item", false)) or id.begins_with("creature_carrier"):
				return "companion"
			if str(def.get("teaches", "")) != "" or bool(def.get("structure_kit", false)) or id in PINNED:
				return ""
			return "medical"  # (stims, medicine, food and drink, repair kits)
	return ""


# Rows in the list: the Companions tab's companions, then the items.
func _list_count() -> int:
	return _companion_rows.size() + _filtered.size()


## A companion's shown name: the one given it, else its kind's (the book's).
static func companion_name(c: Dictionary, book: Dictionary) -> String:
	var given := str(c.get("name", ""))
	if given != "":
		return given
	var tpl: Dictionary = (book.get("companions", {}) as Dictionary).get(str(c.get("template", "")), {})
	return str(tpl.get("name", str(c.get("template", "Companion")).capitalize()))


## The Companions tab's companions (bug report 309): those whose name or kind
## has `needle` in it, sorted as the list is (ItemSort: by name, Mk, grade, kind
## or newest; slot and value don't tell them apart).
static func companion_rows(list: Array, book: Dictionary, needle: String, keys: Array) -> Array:
	var entries: Array = []
	var templates: Dictionary = book.get("companions", {})
	for c: Dictionary in list:
		var tpl: Dictionary = templates.get(str(c.get("template", "")), {})
		var shown := companion_name(c, book)
		var kind_name := str(tpl.get("name", c.get("template", "")))
		if needle != "" and not shown.to_lower().contains(needle) and not kind_name.to_lower().contains(needle):
			continue
		entries.append({"c": c, "def": {"name": shown, "kind": kind_name, "graded": true},
				"inst": {"id": int(c.get("id", 0)), "mark": int(c.get("mark", 0)), "grade": int(c.get("grade", 1))}})
	ItemSort.sort_entries(entries, keys)
	return entries.map(func(e: Dictionary) -> Dictionary: return e["c"])


# The datapad id of a loadout's companion (0: none).
static func _loadout_companion(lo: Dictionary) -> int:
	return str(lo.get("companion", "")).to_int()


# Puts a companion (0: none) in the loadout being edited's Companion slot, as
# its other slots are saved; the server keeps only one of the datapad's. On
# the active loadout it's the datapad's Equip (the one the companion key fields).
func _set_companion(cid: int) -> void:
	var lo := _current_loadout().duplicate(true)
	lo["companion"] = str(cid) if cid > 0 else ""
	for i in loadouts.size():  # (shown at once; the server's copy follows)
		if int((loadouts[i] as Dictionary).get("slot_index", -1)) == _edit_slot:
			loadouts[i] = lo
	loadout_saved.emit(_edit_slot, lo)
	queue_redraw()


func _companion_by_id(cid: int) -> Dictionary:
	if cid <= 0:
		return {}
	for c: Dictionary in companions:
		if int(c.get("id", 0)) == cid:
			return c
	return {}


# Which loadouts have a companion in their Companion slot ("[L1,L3]").
func _companion_badges(cid: int) -> String:
	var tags: PackedStringArray = []
	for lo: Dictionary in loadouts:
		if _loadout_companion(lo) == cid:
			tags.append("L%d" % (int(lo.get("slot_index", 0)) + 1))
	return ("[" + ",".join(tags) + "]") if not tags.is_empty() else ""


# A Companions tab row: its name (in its grade's colour), Mk, grade and kind,
# the loadouts it's in, and Equip (Equipped: this loadout's; a click takes it out).
func _paint_companion_row(c: Dictionary, r: Rect2) -> void:
	var cid := int(c.get("id", 0))
	var hovered := r.has_point(_mouse_pos) and not _drag_active
	if hovered:
		_hover_comp = c
	frame(r, "border_3_pieces", Color(0.75, 0.88, 1.0) if hovered else Color(0.85, 0.85, 0.9))
	var equipped := _loadout_companion(_current_loadout()) == cid
	var bw := 84.0 * u
	var br := Rect2(r.end.x - bw - 8 * u, r.position.y + (r.size.y - 22 * u) * 0.5, bw, 22 * u)
	var name_w := br.position.x - r.position.x - 16 * u
	text("gamefont_small", fit_text("gamefont_small", companion_name(c, companion_book), name_w),
			Vector2(r.position.x + 8 * u, r.position.y + 5 * u), "Left", ItemGrade.color_of(int(c.get("grade", 1))))
	var tpl: Dictionary = (companion_book.get("companions", {}) as Dictionary).get(str(c.get("template", "")), {})
	var mark := clampi(int(c.get("mark", 0)), 0, 10)
	var bits := PackedStringArray(["Companion"])
	var kind_name := str(tpl.get("name", ""))
	if kind_name != "" and kind_name != companion_name(c, companion_book):
		bits.append(kind_name)
	bits.append("Mk %s" % (ItemTooltip.MARK_NUMERALS[mark] if mark > 0 else "0"))
	bits.append(str(c.get("grade_name", ItemGrade.NAMES[clampi(int(c.get("grade", 1)), 0, 4)])))
	text("gamefont_tiny", fit_text("gamefont_tiny", " | ".join(bits) + " " + _companion_badges(cid), name_w),
			Vector2(r.position.x + 8 * u, r.position.y + 20 * u), "Left", DIM)
	button(br, "Equipped" if equipped else "Equip", "cequip:%d" % cid, equipped)


func _paint_inventory(box: Rect2) -> void:
	frame(box)
	var x := box.position.x + 10 * u
	var y := box.position.y + 10 * u
	var row_w := box.size.x - 20 * u
	# The categories in two rows (one doesn't have the room for them all).
	@warning_ignore("integer_division")
	var per_row := (CATEGORIES.size() + 1) / 2
	var cat_bw := (row_w - float(per_row - 1) * 3.0 * u) / float(per_row)
	for i in CATEGORIES.size():
		var cat: Array = CATEGORIES[i]
		button(Rect2(x + (i % per_row) * (cat_bw + 3 * u), y + (i / per_row) * 24 * u, cat_bw, 22 * u),
				cat[1], "icat:" + cat[0], _category == cat[0])
	y += 50 * u
	# The sort (bug report 307): a button a field, several at once (ItemSort).
	sort_button_rects = ItemSort.paint(self, Rect2(x, y, row_w, 22 * u), sort_keys, "sort:")
	y += 30 * u
	_search_edit.visible = true
	_search_edit.position = Vector2(x, y)
	_search_edit.size = Vector2(row_w, 24 * u)
	# Typed in Battlefront's own font, like the item names under it.
	var search_font: Font = art.godot_font("gamefont_small") if art != null else null
	if search_font != null:
		if not _search_edit.has_theme_font_override("font"):
			_search_edit.add_theme_font_override("font", search_font)
		_search_edit.add_theme_font_size_override("font_size", roundi(art.line_height("gamefont_small", u)))
	else:
		_search_edit.add_theme_font_size_override("font_size", roundi(13 * u))
	y += 30 * u
	var needle := _search_edit.text.strip_edges().to_lower()

	_filtered.clear()
	# Fitting an augment: only what it fits, with sockets (docs/AUGMENTS.md).
	var fit_def_id := str(_inst_by_id(_fit_aug_id).get("def_id", "")) if _fit_aug_id != 0 else ""
	if _fit_aug_id != 0 and (fit_def_id == "" or store == null):
		_stop_fitting()
	for inst: Dictionary in inventory:
		var def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(inst.get("def_id", "")))
		var k := str(def.get("kind", ""))
		if needle != "" and not ItemTooltip.item_name(def, inst).to_lower().contains(needle) \
				and not str(inst.get("custom_name", "")).to_lower().contains(needle):
			continue
		if _fit_aug_id != 0:
			var did := str(inst.get("def_id", ""))
			if store.augment_fits(fit_def_id, did) and store.item_sockets(did, str(inst.get("color_json", "{}"))) > 0:
				_filtered.append(inst)
			continue
		if _category == "other":
			if tab_of(def) != "":
				continue
		elif _category != "all" and tab_of(def) != _category:
			continue
		_filtered.append(inst)

	var entries: Array = _filtered.map(func(inst: Dictionary) -> Dictionary:
		return {"inst": inst, "def": ItemTooltip.def_or_retired(_def_by_id, str(inst.get("def_id", "")))})
	ItemSort.sort_entries(entries, sort_keys, store, PINNED)
	_filtered = entries.map(func(e: Dictionary) -> Dictionary: return e["inst"])
	# The Companions tab: the datapad's companions first, then the eggs and
	# droids carried (bug report 309).
	_companion_rows = companion_rows(companions, companion_book, needle, sort_keys) \
			if _category == "companion" and _fit_aug_id == 0 else []
	var n_comp := _companion_rows.size()
	var total := _list_count()

	_scroll = clampi(_scroll, 0, maxi(0, total - _rows_visible))
	_hover_inst = {}
	_hover_comp = {}
	var row_h := 36.0 * u
	scrollbar(Rect2(x + row_w - 8 * u, y, 8 * u, _rows_visible * (row_h + 4 * u) - 4 * u), "_scroll",
			_rows_visible, total)
	if total > _rows_visible:
		row_w -= 14 * u  # (room for the scroll bar)
	if _filtered.is_empty() and _fit_aug_id != 0:
		text("gamefont_small", "Nothing carried has a socket this fits.", Vector2(x + row_w * 0.5, y + 30 * u), "Center", DIM)
	elif total == 0 and needle != "":
		text("gamefont_small", "Nothing carried matches \"%s\"." % needle, Vector2(x + row_w * 0.5, y + 30 * u), "Center", DIM)
	elif total == 0 and _category == "companion":
		text("gamefont_small", "No companions yet: hatch an egg or register a droid.", Vector2(x + row_w * 0.5, y + 30 * u),
				"Center", DIM)
	for row_i in _rows_visible:
		var idx := _scroll + row_i
		if idx >= total:
			break
		if idx < n_comp:
			_paint_companion_row(_companion_rows[idx], Rect2(x, y + row_i * (row_h + 4 * u), row_w, row_h))
			continue
		var inst: Dictionary = _filtered[idx - n_comp]
		var iid := int(inst.get("id", 0))
		var def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(inst.get("def_id", "")))
		var ry := y + row_i * (row_h + 4 * u)
		var r := Rect2(x, ry, row_w, row_h)
		var hovered := r.has_point(_mouse_pos) and not _drag_active
		if hovered:
			_hover_inst = inst
		var selected := iid == _selected_item_id
		frame(r, "border_3_pieces", Color(0.75, 0.88, 1.0) if (hovered or selected) else Color(0.85, 0.85, 0.9))
		var used_in := _loadout_badges(iid)
		var kind := str(def.get("kind", ""))
		text("gamefont_small", ItemTooltip.item_name(def, inst), Vector2(x + 8 * u, ry + 5 * u),
				"Left", ItemTooltip.name_color(def, inst))
		var sub_txt := ""
		if kind == "junk":
			sub_txt = "Junk | Sell: %d Cr" % int(def.get("sell_value", 0))
		elif kind == "supply" and str(def.get("teaches", "")).begins_with("dye:"):
			sub_txt = "Dye Formula | Use to learn its color"
		elif kind == "supply" and str(def.get("teaches", "")) != "":
			sub_txt = "Blueprint | Use to learn its schematic"
		elif kind == "supply" and str(def.get("id", "")) == "rescue_beacon":
			sub_txt = "Teleport: %s | 10 min recharge" % beacon_destination(beacon)
		elif kind == "supply" and float(def.get("heal_amount", 0.0)) > 0.0:
			sub_txt = "Supply | +%d HP" % roundi(float(def.get("heal_amount", 0.0)))
		elif kind == "supply":
			sub_txt = "Supply"
		elif kind == "ammo":
			var cap := int(def.get("ammo_cap", 99 if str(def.get("ammo_class", "")) == "heavy" else 9999))
			sub_txt = "Ammo | %d / %d rounds %s" % [int(inst.get("quantity", 1)), cap, used_in]
		elif kind == "quest":
			sub_txt = "Quest item"
		elif kind == "sabacc_card":
			sub_txt = "Sabacc card %s | Put it in your side deck at a Sabacc table" % str(def.get("card_label", ""))
		elif kind == "sabacc_emblem":
			sub_txt = "Sabacc emblem | FP and %s standing as its card is played%s" \
					% [str(def.get("reputation_name", "")), " | Voice" if bool(def.get("voice", false)) else
					(" | Flourish" if bool(def.get("flourish", false)) else "")]
		elif kind == "vehicle":
			sub_txt = "Vehicle | Use to call it, again to put it away"
		elif kind == "ship_chassis":
			sub_txt = "Ship chassis | %s | %s %s" % [SHIP_ROLES.get(str(def.get("ship_role", "")), "Ship"),
					str(def.get("faction", "")).capitalize(), used_in]
		elif kind == "ship_part":
			var part_grade := ItemGrade.label(def, inst)
			var part_slot := str(def.get("slot", ""))
			for entry: Array in SHIP_SLOTS:
				if entry[0] == part_slot:
					part_slot = entry[1]
			sub_txt = "Ship part | %s%s %s" % [part_slot, " | " + part_grade if part_grade != "" else "", used_in]
		elif kind == "deed":
			sub_txt = "Deed | Use to choose where it stands"
		elif kind == "decor":
			var job := ""
			if int(def.get("container", 0)) > 0:
				job = " | Storage, %d items" % int(def.get("container", 0))
			elif str(def.get("station", "")) != "":
				job = " | Crafting station"
			sub_txt = "Decor%s | Place it inside a structure of yours" % job
		else:
			var grade_label := ItemGrade.label(def, inst)
			sub_txt = "%s%s %s" % [ItemTooltip.slot_label(str(def.get("slot", ""))),
					" | " + grade_label if grade_label != "" else "", used_in]
		text("gamefont_tiny", sub_txt, Vector2(x + 8 * u, ry + 20 * u), "Left", DIM)
		# Its augment sockets, a diamond each at the row's right end on the name's line
		# (solid: an augment fitted; outline: empty): bug report 271.
		var row_flags := ItemTooltip.socket_flags(store, inst)
		if not row_flags.is_empty():
			var row_px := 9.0 * u
			var row_pips_w := ItemTooltip.socket_pips_width(row_flags.size(), row_px, u)
			var row_at := Vector2(r.end.x - 10.0 * u - row_pips_w,
					ry + 5.0 * u + (art.line_height("gamefont_small", u) - row_px) * 0.5)
			socket_marks.append({"kind": "row", "id": iid, "area": r, "flags": row_flags,
					"rects": ItemTooltip.draw_socket_pips(self, row_at, row_flags, row_px),
					"text_end": x + 8 * u + art.text_width("gamefont_small", ItemTooltip.item_name(def, inst), u)})

	var foot_y := box.end.y - 36 * u
	# The footer's buttons run left to right from x, each after the last: Destroy
	# Item (not for a NoDestroy item), Salvage (at a crafting station, for what
	# can be broken down), then the item's own action. foot_right is where they end.
	var foot_right := x
	var foot_gap := 8.0 * u
	beacon_use_rect = Rect2()
	beacon_bind_rect = Rect2()
	if _fit_aug_id != 0:
		# Fitting an augment: what's asked, and a way out.
		button(Rect2(x, foot_y, 88 * u, 26 * u), "Stop", "fit:stop")
		var fit_def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, fit_def_id)
		text("gamefont_tiny", "Fitting the %s: pick the item it goes in."
				% ItemTooltip.item_name(fit_def, _inst_by_id(_fit_aug_id)),
				Vector2(x + 96 * u, foot_y + 7 * u), "Left", ACCENT)
		foot_right = box.end.x
	elif _selected_item_id > 0:
		var sel_inst := _inst_by_id(_selected_item_id)
		var sel_def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(sel_inst.get("def_id", "")))
		var can_destroy := can_destroy_def(sel_def)
		var confirming := can_destroy and _confirm_destroy_id == _selected_item_id
		var bx := x
		if can_destroy:
			button(Rect2(bx, foot_y, 134 * u, 26 * u),
					"Confirm Destroy" if confirming else "Destroy Item", "destroy", confirming, confirming)
			bx += 134 * u + foot_gap
			foot_right = bx - foot_gap
		if can_salvage(sel_def, at_bench or field_workshop, _loadout_badges(_selected_item_id) != ""):
			button(Rect2(bx, foot_y, 88 * u, 26 * u), "Salvage", "salvage", _salvage_ask_id == _selected_item_id)
			bx += 88 * u + foot_gap
			foot_right = bx - foot_gap
		if is_augment(sel_def) and store != null:
			button(Rect2(bx, foot_y, 112 * u, 26 * u), "Fit Emblem" if is_emblem(sel_def) else "Fit Augment", "fit:open")
			bx += 112 * u + foot_gap
			foot_right = bx - foot_gap
		var in_loadouts := _loadout_badges(_selected_item_id).strip_edges()
		if confirming and in_loadouts != "":
			text("gamefont_tiny", "In a loadout %s: destroying it takes it out" % in_loadouts,
					Vector2(x, foot_y - 16 * u), "Left", Color(1.0, 0.6, 0.35))
		var sel_kind := str(sel_def.get("kind", ""))
		if sel_kind in ["supply", "vehicle", "deed", "decor"]:
			# The verb for what it does (ItemTooltip.use_label); a mount's is the longer one.
			var use_w := (150 if sel_kind == "vehicle" else 112) * u
			button(Rect2(bx, foot_y, use_w, 26 * u), ItemTooltip.use_label(sel_def), "use_supply")
			foot_right = bx + use_w
			if str(sel_def.get("id", "")) == "rescue_beacon":
				# Bind Here beside it: only in a starport (the server's word, in "here").
				beacon_use_rect = Rect2(bx, foot_y, use_w, 26 * u)
				beacon_bind_rect = Rect2(foot_right + foot_gap, foot_y, 104 * u, 26 * u)
				button(beacon_bind_rect, "Bind Here", "beacon_bind", false, false, beacon_bind_enabled(beacon))
				foot_right = beacon_bind_rect.end.x
	# (The count is left out when the buttons run under it.)
	if _list_count() > _rows_visible and foot_right < box.end.x - 100 * u:
		text("gamefont_tiny", "%d-%d of %d" % [_scroll + 1, mini(_scroll + _rows_visible, _list_count()), _list_count()],
				Vector2(box.end.x - 16 * u, foot_y + 6 * u), "Right", DIM)


## The starport the rescue beacon takes you to (Mos Eisley's unless bound elsewhere).
static func beacon_destination(state: Dictionary) -> String:
	var name := str(state.get("starport", ""))
	return name if name != "" else BEACON_DEFAULT


## Whether Bind Here works: only standing in a starport (the server says which).
static func beacon_bind_enabled(state: Dictionary) -> bool:
	return str(state.get("here", "")) != ""


## The Teleport button's tooltip (admin report 275).
static func beacon_teleport_tip(state: Dictionary) -> String:
	var planet := str(state.get("planet", ""))
	return "Takes you to %s%s, from any planet. 10 minutes to recharge after each use. To change where it goes, use Bind Here in another starport." \
			% [beacon_destination(state), " on " + planet if planet != "" else ""]


## The Bind Here button's tooltip: what it does, and why it's greyed out.
static func beacon_bind_tip(state: Dictionary) -> String:
	var here := str(state.get("here", ""))
	var dest := beacon_destination(state)
	if here == "":
		return "In a starport, makes it your rescue beacon's destination instead of %s. Greyed out: you're not in a starport. Any planet's starport works." % dest
	if here == dest:
		return "Your rescue beacon already takes you to %s." % here
	return "Makes %s your rescue beacon's destination instead of %s." % [here, dest]


## The beacon tooltip for a point over its Teleport or Bind Here button ({} none):
## {title, text, rect}.
func _beacon_tip_at(at: Vector2) -> Dictionary:
	var sel_def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(_inst_by_id(_selected_item_id).get("def_id", ""))) \
			if _selected_item_id > 0 else {}
	if str(sel_def.get("id", "")) != "rescue_beacon" or _fit_aug_id != 0:
		return {}
	if beacon_use_rect.has_point(at):
		return {"title": "Teleport", "text": beacon_teleport_tip(beacon), "rect": beacon_use_rect}
	if beacon_bind_rect.has_point(at):
		return {"title": "Bind Here", "text": beacon_bind_tip(beacon), "rect": beacon_bind_rect}
	return {}


func _loadout_badges(item_id: int) -> String:
	var tags: PackedStringArray = []
	for lo: Dictionary in loadouts:
		var s := int(lo.get("slot_index", 0)) + 1
		var used := int(lo.get("primary_id", 0)) == item_id or int(lo.get("sidearm_id", 0)) == item_id \
				or int(lo.get("secondary_id", 0)) == item_id
		if not used:
			for v: Variant in (lo.get("gear_ids", {}) as Dictionary).values():
				if int(v) == item_id:
					used = true
					break
		if not used:
			for v: Variant in (lo.get("appearance_ids", {}) as Dictionary).values():
				if int(v) == item_id:
					used = true
					break
		if used:
			tags.append("L%d" % s)
	for ship: Dictionary in ship_loadouts:
		var used_ship := int(ship.get("chassis_id", 0)) == item_id
		for v: Variant in (ship.get("part_ids", {}) as Dictionary).values():
			used_ship = used_ship or int(v) == item_id
		if used_ship:
			tags.append("S%d" % (int(ship.get("slot_index", 0)) + 1))
	return ("[" + ",".join(tags) + "]") if not tags.is_empty() else ""


func _equipped_id_in_slot(lo: Dictionary, slot: String, is_app: bool) -> int:
	if is_app:
		return int((lo.get("appearance_ids", {}) as Dictionary).get(slot, 0))
	if slot == "primary": return int(lo.get("primary_id", 0))
	if slot == "sidearm": return int(lo.get("sidearm_id", 0))
	if slot == "secondary": return int(lo.get("secondary_id", 0))
	return int((lo.get("gear_ids", {}) as Dictionary).get(slot, 0))


func _is_compatible(def: Dictionary, slot: String, is_app: bool) -> bool:
	if def.is_empty():
		return false
	# As core item_fits_slot: armor and clothing in either panel, the rest
	# only in the gear.
	var kind := str(def.get("kind", ""))
	var dslot := str(def.get("slot", ""))
	if slot.begins_with("ship:"):
		var ship_slot := slot.substr(5)
		if ship_slot == "chassis":
			return kind == "ship_chassis"
		return kind == "ship_part" and dslot == ship_slot
	if kind == "ship_chassis" or kind == "ship_part":
		return false
	if kind == "armor" or kind == "clothing":
		return WORN_SLOTS.has(slot) and dslot == slot
	if kind == "bodysuit":  # the one look-only item
		return is_app and slot == "full_body"
	if is_app:
		return false
	if kind == "weapon":
		# A species weapon: only its species' hands.
		var only: PackedStringArray = def.get("species", PackedStringArray())
		return dslot == slot and (only.is_empty() or only.has(species))
	if kind == "deflector_shield" or kind == "ammo":
		return dslot == slot
	if kind == "vehicle":
		return slot == "mount"
	if kind == "jewelry":  # (gear only: jewelry isn't drawn)
		return dslot == slot or (dslot == "ring" and (slot == "ring1" or slot == "ring2"))
	if kind == "instrument":  # (what a Musician plays when they perform)
		return slot == "instrument"
	return false


func _try_equip_into(inst: Dictionary, slot: String, is_app: bool) -> void:
	var def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(inst.get("def_id", "")))
	if not _is_compatible(def, slot, is_app):
		return
	if slot.begins_with("ship:"):
		var ship := _current_ship().duplicate(true)
		var ship_slot := slot.substr(5)
		if ship_slot == "chassis":
			ship["chassis_id"] = int(inst.get("id", 0))
		else:
			var parts: Dictionary = (ship.get("part_ids", {}) as Dictionary).duplicate()
			parts[ship_slot] = int(inst.get("id", 0))
			ship["part_ids"] = parts
		_save_ship(ship)
		return
	var lo := _current_loadout().duplicate(true)
	var iid := int(inst.get("id", 0))
	if str(def.get("kind", "")) == "jewelry" and str(def.get("slot", "")) == "ring":
		# A ring moved to the other hand leaves the first.
		var worn: Dictionary = (lo.get("gear_ids", {}) as Dictionary).duplicate()
		for hand in ["ring1", "ring2"]:
			if hand != slot and int(worn.get(hand, 0)) == iid:
				worn.erase(hand)
		lo["gear_ids"] = worn
	if is_app:
		var app: Dictionary = (lo.get("appearance_ids", {}) as Dictionary).duplicate()
		app[slot] = iid
		lo["appearance_ids"] = app
	elif slot == "primary":
		lo["primary_id"] = iid
	elif slot == "sidearm":
		lo["sidearm_id"] = iid
	elif slot == "secondary":
		lo["secondary_id"] = iid
	else:
		var gear: Dictionary = (lo.get("gear_ids", {}) as Dictionary).duplicate()
		gear[slot] = iid
		lo["gear_ids"] = gear
	loadout_saved.emit(_edit_slot, lo)


func _quick_equip(inst: Dictionary) -> void:
	var def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(inst.get("def_id", "")))
	if def.is_empty():
		return
	var kind := str(def.get("kind", ""))
	var slot := str(def.get("slot", ""))
	if kind == "supply":
		item_used.emit(int(inst.get("id", 0)))
		return
	if kind == "deed":
		deed_used.emit(int(inst.get("id", 0)), str(def.get("deed", "")))
		return
	if kind == "decor":
		decor_used.emit(int(inst.get("id", 0)), str(def.get("id", "")))
		return
	if kind == "vehicle":
		_paperdoll_mode = "gear"
		_try_equip_into(inst, "mount", false)
		return
	if kind == "ship_chassis" or kind == "ship_part":
		_paperdoll_mode = "ships"
		_try_equip_into(inst, "ship:" + ("chassis" if kind == "ship_chassis" else slot), false)
		return
	if kind == "instrument":
		_paperdoll_mode = "gear"
		_try_equip_into(inst, "instrument", false)
		return
	if kind == "jewelry":
		_paperdoll_mode = "gear"
		if slot == "ring":
			# The first free hand (else the first), and not both with one ring.
			var gear: Dictionary = _current_loadout().get("gear_ids", {})
			var iid := int(inst.get("id", 0))
			if int(gear.get("ring1", 0)) == iid or int(gear.get("ring2", 0)) == iid:
				return
			slot = "ring2" if int(gear.get("ring1", 0)) > 0 and int(gear.get("ring2", 0)) == 0 else "ring1"
		_try_equip_into(inst, slot, false)
		return
	if kind == "junk" or kind == "quest" or kind == "sabacc_card" or kind == "sabacc_emblem":
		return
	# Into the panel that's open, if it fits there: worn things go in either,
	# a bodysuit only in the Cosmetic Override.
	if (_paperdoll_mode == "appearance" or kind == "bodysuit") and _is_compatible(def, slot, true):
		_paperdoll_mode = "appearance"
		_try_equip_into(inst, slot, true)
	else:
		_paperdoll_mode = "gear"
		_try_equip_into(inst, slot, false)


func _unequip_slot(slot: String, is_app: bool) -> void:
	if slot.begins_with("ship:"):
		var ship := _current_ship().duplicate(true)
		var ship_slot := slot.substr(5)
		if ship_slot == "chassis":
			ship["chassis_id"] = 0
		else:
			var parts: Dictionary = (ship.get("part_ids", {}) as Dictionary).duplicate()
			parts.erase(ship_slot)
			ship["part_ids"] = parts
		_save_ship(ship)
		return
	if slot == "companion" and not is_app:
		if _loadout_companion(_current_loadout()) != 0:
			_set_companion(0)
		return
	var lo := _current_loadout().duplicate(true)
	if is_app:
		var app: Dictionary = (lo.get("appearance_ids", {}) as Dictionary).duplicate()
		app.erase(slot)
		lo["appearance_ids"] = app
		lo = with_look_hidden(lo, slot, false)  # (cleared to Empty: shown again, bug report 318)
	elif slot == "primary":
		lo["primary_id"] = 0
	elif slot == "sidearm":
		lo["sidearm_id"] = 0
	elif slot == "secondary":
		lo["secondary_id"] = 0
	else:
		var gear: Dictionary = (lo.get("gear_ids", {}) as Dictionary).duplicate()
		gear.erase(slot)
		lo["gear_ids"] = gear
	loadout_saved.emit(_edit_slot, lo)


# A Cosmetic Override slot's Hide toggle (bug report 318): hidden, nothing
# shows there (whatever's in it stays); again, it shows. Saved with the
# loadout, as an equip is, and shown at once in the preview.
func toggle_look_hidden(slot: String) -> void:
	if not APPEARANCE_SLOTS.any(func(s: Array) -> bool: return s[0] == slot):
		return
	var lo := with_look_hidden(_current_loadout(), slot, not hidden_looks(_current_loadout()).has(slot))
	var found := false
	for i in loadouts.size():
		if int((loadouts[i] as Dictionary).get("slot_index", -1)) == _edit_slot:
			loadouts[i] = lo
			found = true
	if not found:
		loadouts.append(lo)
	loadout_saved.emit(_edit_slot, lo)
	_sync_stage()
	queue_redraw()


func _find_equipped_for_def(def: Dictionary) -> Dictionary:
	var lo := _current_loadout()
	var is_app := _paperdoll_mode == "appearance" and _is_compatible(def, str(def.get("slot", "")), true)
	var slot := str(def.get("slot", ""))
	var eq_id := _equipped_id_in_slot(lo, slot, is_app)
	if eq_id <= 0:
		return {}
	var inst := _inst_by_id(eq_id)
	if inst.is_empty():
		return {}
	return {"def": ItemTooltip.def_or_retired(_def_by_id, str(inst.get("def_id", ""))), "inst": inst}


func _on_click(id: String, _at: Vector2) -> void:
	if id == "rename":
		if _paperdoll_mode == "ships":
			_name_edit.text = str(_current_ship().get("name", ""))
		else:  # (only what the player typed: an unnamed loadout's box starts blank)
			_name_edit.text = LoadoutNames.typed(_edit_slot, str(_current_loadout().get("name", "")))
		# (An unnamed ship's chassis names it: left blank, it stays so.)
		_name_edit.placeholder_text = "Ship name, then Enter (blank: its chassis's)" if _paperdoll_mode == "ships" \
				else "Loadout name, then Enter (blank: its weapon's)"
		_name_edit.visible = true
		_name_edit.grab_focus()
		_name_edit.select_all()
	elif id.begins_with("tab:"):
		_edit_slot = int(id.substr(4))
		_confirm_destroy_id = 0
		_name_edit.visible = false
		_sync_stage()
	elif id.begins_with("stab:"):
		_ship_slot = int(id.substr(5))
		_name_edit.visible = false
	elif id.begins_with("sunequip:"):
		_unequip_slot("ship:" + id.substr(9), false)
	elif id.begins_with("pmode:"):
		_paperdoll_mode = id.substr(6)
		_name_edit.visible = false
	elif id.begins_with("icat:"):
		_category = id.substr(5)
		_scroll = 0
	elif id.begins_with("sort:"):
		sort_keys = ItemSort.on_click(sort_keys, id.substr(5))
	elif id.begins_with("cequip:"):
		# A companion row's Equip / Equipped (bug report 309).
		var cid := int(id.substr(7))
		_set_companion(0 if _loadout_companion(_current_loadout()) == cid else cid)
	elif id.begins_with("unequip:"):
		var parts := id.split(":")
		if parts.size() == 3:
			_unequip_slot(parts[2], parts[1] == "app")
	elif id.begins_with("apphide:"):
		toggle_look_hidden(id.substr(8))
	elif id == "activate":
		loadout_activated.emit(_edit_slot)
	elif id == "copy:open":
		# (Again while it's open: put away.)
		_copy_step = "" if _copy_step != "" else "pick"
		_copy_from = -1
		_name_edit.visible = false
		_confirm_destroy_id = 0
		_dragging_inst = {}
		_drag_active = false
	elif id.begins_with("copy:from:"):
		var from_slot := int(id.substr(10))
		if from_slot >= 0 and from_slot <= 4 and from_slot != _edit_slot:
			_copy_from = from_slot
			_copy_step = "confirm"
	elif id == "copy:yes":
		var from_slot := _copy_from
		close_popup()
		_copy_into_current(from_slot)
	elif id == "copy:cancel":
		close_popup()
	elif id == "beacon_bind":
		beacon_bind_requested.emit()
	elif id == "use_supply" and _selected_item_id > 0:
		var sel_def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(_inst_by_id(_selected_item_id).get("def_id", "")))
		if str(sel_def.get("kind", "")) == "deed":
			deed_used.emit(_selected_item_id, str(sel_def.get("deed", "")))
		elif str(sel_def.get("kind", "")) == "decor":
			decor_used.emit(_selected_item_id, str(sel_def.get("id", "")))
		else:
			item_used.emit(_selected_item_id)
	elif id == "salvage" and _selected_item_id > 0:
		# The workbench's own request. A blue or better item asks first
		# (report 328), as the workbench's Salvage tab does; others go.
		var salv_inst := _inst_by_id(_selected_item_id)
		var salv_def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(salv_inst.get("def_id", "")))
		_confirm_destroy_id = 0
		if can_salvage(salv_def, at_bench or field_workshop, _loadout_badges(_selected_item_id) != ""):
			if ItemGrade.salvage_asks(salv_def, salv_inst):
				_salvage_ask_id = _selected_item_id
				_copy_step = ""
				_name_edit.visible = false
				_dragging_inst = {}
				_drag_active = false
			else:
				item_salvaged.emit(_selected_item_id)
				_selected_item_id = 0
	elif id == "salvage_ask:yes":
		var ask_id := _salvage_ask_id
		_salvage_ask_id = 0
		var ask_def: Dictionary = ItemTooltip.def_or_retired(_def_by_id, str(_inst_by_id(ask_id).get("def_id", "")))
		if ask_id > 0 and can_salvage(ask_def, at_bench or field_workshop, _loadout_badges(ask_id) != ""):
			item_salvaged.emit(ask_id)
			if _selected_item_id == ask_id:
				_selected_item_id = 0
	elif id == "salvage_ask:cancel":
		_salvage_ask_id = 0
	elif id == "fit:open" and _selected_item_id > 0:
		if is_augment(ItemTooltip.def_or_retired(_def_by_id, str(_inst_by_id(_selected_item_id).get("def_id", "")))):
			_fit_aug_id = _selected_item_id
			_fit_item_id = 0
			_fit_socket = -1
			_scroll = 0
			_confirm_destroy_id = 0
			_copy_step = ""
			_name_edit.visible = false
	elif id == "fit:stop":
		_stop_fitting()
	elif id == "fit:cancel":
		_fit_item_id = 0
		_fit_socket = -1
	elif id.begins_with("fit:socket:"):
		var socket := int(id.substr(11))
		var names: PackedStringArray = _sockets_of(_inst_by_id(_fit_item_id))[1]
		if socket < names.size():
			_fit_socket = socket  # (filled: asked first)
		else:
			_fit_into(socket)
	elif id == "fit_ask:yes":
		_fit_into(_fit_socket)
	elif id == "fit_ask:cancel":
		_fit_socket = -1
	elif id == "destroy" and _selected_item_id > 0:
		if not can_destroy_def(ItemTooltip.def_or_retired(_def_by_id, str(_inst_by_id(_selected_item_id).get("def_id", "")))):
			_confirm_destroy_id = 0
		elif _confirm_destroy_id == _selected_item_id:
			item_destroyed.emit(_selected_item_id)
			_confirm_destroy_id = 0
			_selected_item_id = 0
		else:
			_confirm_destroy_id = _selected_item_id
	elif id == "vault":
		vault_requested.emit()
	elif id == "close":
		closed.emit()
