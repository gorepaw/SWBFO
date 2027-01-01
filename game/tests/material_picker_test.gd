# The workbench's material picker: a slot clicked opens a list of what the
# vault holds of its type (a class's material too, as extraction gives it),
# best match first; a row clicked fills the slot. Pass `-- <prefix>` (not
# headless) for screenshots.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")

var _screen: WorkbenchScreen
var _shot := ""
var _frames := 0


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	assert(store.load_professions(ProjectSettings.globalize_path("res://professions/professions.ini")) == OK)
	assert(store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK)
	assert(store.load_crafting(ProjectSettings.globalize_path("res://crafting/resources.ini"),
			ProjectSettings.globalize_path("res://crafting/schematics.ini")) == OK)
	var res: Array = store.get_resources()
	# Culsion as the server describes it (get_known_resources).
	res.append({"id": "gas_inert_culsion", "name": "Culsion Inert Gas", "category": "gas", "category_label": "Gas",
			"stats": {"quality": 640, "conductivity": 610, "toughness": 500, "malleability": 500, "purity": 300}})
	res.append({"id": "gas_reactive_eleton", "name": "Eleton Reactive Gas", "category": "gas", "category_label": "Gas",
			"stats": {"quality": 600, "conductivity": 580, "toughness": 500, "malleability": 500, "purity": 400}})
	_screen = WorkbenchScreen.new(art)
	root.add_child(_screen)
	_screen.store = store
	_screen.catalog = store.get_catalog()
	_screen.resources = res
	_screen.schematics = store.get_schematics()
	_screen.materials = [{"resource_id": "min_tatooine_durasteel", "amount": 21},
			{"resource_id": "gas_inert_argon", "amount": 2}, {"resource_id": "gas_inert_culsion", "amount": 31},
			{"resource_id": "gas_tibanna_pocket", "amount": 1}, {"resource_id": "gas_reactive_eleton", "amount": 31},
			{"resource_id": "salv_electronics", "amount": 20}, {"resource_id": "gas_not_told_yet", "amount": 5}]
	_screen.open_screen("weapon", "Weapon Crafting Station")
	# The Workbench's search narrows the list to the names holding what's
	# typed (any case); opening the station again clears it.
	var every := _screen._filtered_schematics().size()
	_screen._search_edit.text = "DLT"
	var found := _screen._filtered_schematics()
	assert(not found.is_empty() and found.size() < every and found.all(func(s: Dictionary) -> bool:
			return str(s.get("name", "")).to_lower().contains("dlt")), "search: %d of %d" % [found.size(), every])
	_screen._search_edit.text = "no such schematic"
	assert(_screen._filtered_schematics().is_empty())
	_screen.open_screen("weapon", "Weapon Crafting Station")
	assert(_screen._search_edit.text == "" and _screen._filtered_schematics().size() == every)
	_screen._select_schematic("sch_wp_rifle_dlt20a")
	var sch := _screen._current_schematic()
	# Its experience shown (docs/XP_BALANCE.md, Crafting): BaseXP x (1 + 0.25
	# a Mk) plain, and with Experimentation Focus x the materials it takes over
	# a plain craft's, as the server pays it (the owner, 2027-01-01: "you
	# shouldnt get less exp for using your mats on experimentation").
	var plain_xp := _screen._craft_xp(sch, 2)
	assert(plain_xp == roundi(int(sch["base_xp"]) * 1.5), "Mk II experience: %d" % plain_xp)
	_screen._exp_quality_pct = 50
	var used := 0
	var plain := 0
	for sl in sch["slots"]:
		used += _screen._slot_need(sch, int((sl as Dictionary)["amount"]), 2)
		plain += _screen._slot_need(sch, int((sl as Dictionary)["amount"]), 2, 0)
	assert(used > plain * 5 and _screen._craft_xp(sch, 2) == roundi(plain_xp * float(used) / plain),
			"50%% focus: %d XP for %d materials, %d XP for %d plain" % [_screen._craft_xp(sch, 2), used, plain_xp, plain])
	_screen._exp_quality_pct = 0
	# Slots name resource types (docs/MATERIALS.md): the third is reactive gas.
	assert(str((sch["slots"][2] as Dictionary)["type"]) == "gas_reactive" and str((sch["slots"][2] as Dictionary)["category"]) == "gas",
			"the sniper rifle's third slot is reactive gas")
	# Auto-Fill takes the class's reactive gas (Tibanna's 1 is too few).
	assert(_screen._slot_resources[2] == "gas_reactive_eleton", "auto-fill: %s" % [_screen._slot_resources])

	# The slot clicked opens the picker on it; its choices are the vault's reactive gases,
	# not the inert ones (Argon, Culsion).
	_screen._on_click("cslot:2", Vector2.ZERO)
	assert(_screen._picking == 2, "the picker didn't open")
	var choices := _screen._slot_choices(sch, 2)
	var ids: Array = choices.map(func(c: Dictionary) -> String: return c["id"])
	ids.sort()
	assert(ids == ["gas_reactive_eleton", "gas_tibanna_pocket"], "choices: %s" % [ids])
	_screen._on_click("pick:gas_tibanna_pocket", Vector2.ZERO)
	assert(_screen._picking == -1 and _screen._slot_resources[2] == "gas_tibanna_pocket", "pick: %s" % [_screen._slot_resources])
	_screen._on_click("cslot:2", Vector2.ZERO)
	_screen._on_click("pick:gas_reactive_eleton", Vector2.ZERO)
	assert(_screen._slot_resources[2] == "gas_reactive_eleton")
	# Again, and Cancel leaves it as it was; the slot clicked twice closes it too.
	_screen._on_click("cslot:2", Vector2.ZERO)
	_screen._on_click("pick:cancel", Vector2.ZERO)
	assert(_screen._picking == -1 and _screen._slot_resources[2] == "gas_reactive_eleton")
	_screen._on_click("cslot:0", Vector2.ZERO)
	_screen._on_click("cslot:0", Vector2.ZERO)
	assert(_screen._picking == -1)
	# Another schematic closes it.
	_screen._on_click("cslot:2", Vector2.ZERO)
	_screen._select_schematic("sch_wp_pistol_d18")
	assert(_screen._picking == -1)
	_screen._select_schematic("sch_wp_rifle_dlt20a")
	_screen._on_click("cslot:2", Vector2.ZERO)
	_screen.queue_redraw()


func _save(name: String) -> void:
	if _shot == "":
		return
	root.get_texture().get_image().save_png("%s_%s.png" % [_shot, name])


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 4:
		# (Drawn: its rows are clickable regions.)
		var ids: Array = _screen._regions.map(func(r: Dictionary) -> String: return r["id"])
		if not ids.has("pick:gas_reactive_eleton") or not ids.has("pick:cancel"):
			printerr("material_picker: FAIL the picker's rows weren't drawn: %s" % [ids.filter(
					func(i: String) -> bool: return i.begins_with("pick"))])
			quit(1)
			return true
		_save("gas")
		# A slot with nothing to put in it says so.
		_screen.materials = [{"resource_id": "min_tatooine_durasteel", "amount": 21}]
		_screen.queue_redraw()
	if _frames == 7:
		_save("empty")
		print("material_picker: OK")
		quit(0)
		return true
	return false
