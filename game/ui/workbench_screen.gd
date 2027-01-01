# A crafting station's screen (docs/PROFESSIONS.md, docs/CRAFTING.md) in
# Battlefront II's frames, fonts and colors: its schematics, the Material
# Vault, salvage, and dye (at a clothing station, where dyeing is done). The
# vault alone is also the inventory's second page (open_vault).
#
# A Droid Engineer's droids are schematics like the rest (docs/CRAFTING.md,
# Droids): a chassis's materials, and the droid modules (crafted first) in
# its bays, its enhancement slots. With Refit, the same schematic changes the
# modules of a droid of its chassis carried.
# The Gene Lab tab, at a Food & Chemical station (the server holds to it), is
# a Bio-Engineer's eggs from DNA samples, and the eggs carried, hatched there
# (admin report 250) as from the datapad's Lab, anywhere. Registering a droid
# stays the datapad's.
extends "res://ui/bf2_screen.gd"

signal craft_requested(schematic_id: String, resource_ids: PackedStringArray, enhancement_ids: PackedInt64Array, exp_quality_pct: int, batch_count: int, mark: int)
signal dye_requested(item_id: int, dye: String)
signal preset_saved(name: String, schematic_id: String, resource_ids: PackedStringArray, enhancement_defs: PackedStringArray, exp_quality_pct: int, mark: int)
signal preset_deleted(name: String)
signal item_salvaged(item_id: int)
# The Salvage tab's "Salvage All Junk" (admin request 269): one request, the
# server checking each item (net::GatherRequest::salvage_junk).
signal junk_salvaged(item_ids: PackedInt64Array)
signal inventory_requested  # the vault page's "Inventory & Loadouts" tab
# An egg engineered or hatched, or a droid refitted (net::SpecialistRequest).
signal specialist_requested(action: int, id: String, amount: int, item_id: int, text: String)
signal closed

const TABS := [
	["workbench", "Workbench"],
	["vault", "Material Vault"],
	["salvage", "Salvage"],
	["dye", "Dye"],
	["lab", "Gene Lab"],
]
# The stations each of those two is at (as core's station_for: a "general" one does all).
const TAB_STATIONS := {"dye": ["clothing", "general"], "lab": ["food", "general"]}
# net::SpecialistRequest::Action
const ENGINEER_EGG := 7
const HATCH_EGG := 8  # the datapad Lab's request: the same rules either way
const REFIT := 31
const MAX_SAMPLES := 100   # server_specialists.cpp max_samples: the Lab's sample case
const NUMERALS := ["", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X"]
const DYE_SWATCHES := 96  # a palette's first entries offered (its plain colors, then dyes)
const CRAFTERS := [
	["weaponsmith", "Weaponsmith"],
	["droid_engineer", "Droid Engineer"],
	["shipwright", "Shipwright"],
	["armorsmith", "Armorsmith"],
	["tailor", "Tailor"],
	["chef", "Chef"],
	["doctor", "Doctor"],
	["bio_engineer", "Bio-Engineer"],
	["architect", "Architect"],
]
# What each kind of station makes (as core's station_makes: Galaxies'
# stations each made their own professions' schematics); a "general" one
# everything. The server holds to it.
const STATION_MAKES := {
	"weapon": ["weaponsmith", "droid_engineer"],
	"clothing": ["armorsmith", "tailor"],
	"food": ["chef", "doctor", "bio_engineer"],
	"structure": ["architect", "shipwright"],
}
const VAULT_CATS := [
	["all", "All"],
	["mineral", "Mineral"],
	["chemical", "Chemical"],
	["gas", "Gas"],
	["flora", "Flora"],
	["water", "Water"],
	["organic", "Organic"],
	["salvage", "Salvage"],
	["energy", "Energy"],
]
const STAT_SORTS := [
	["quality", "Quality"],
	["conductivity", "Conductivity"],
	["toughness", "Toughness"],
	["malleability", "Malleability"],
	["purity", "Purity"],
	["amount", "Amount"],
]
const VAULT_COUNT_W := 72.0  # a vault row's count, before its stats ("x2000" and a gap)
const ItemGrade = preload("res://ui/item_grade.gd")
const ItemTooltip = preload("res://ui/item_tooltip.gd")
const ItemSort = preload("res://ui/item_sort.gd")
const GOOD := Color(0.45, 0.9, 0.5)
const WARN := Color(0.95, 0.72, 0.25)
const BAD := Color(0.95, 0.4, 0.35)

var store: Object
var catalog: Array = []
var resources: Array = []
var schematics: Array = []
var materials: Array = []
var presets: Array = []
var blueprints: PackedStringArray = []  # `Blueprint = yes` schematics learned (the rest stay hidden), and dyes ("dye:<id>")
var dyes: Array = []  # the dye colors (SwbfoCharacterStore.get_dyes): a swatch is locked until its color is known
var inventory: Array = []
var loadouts: Array = []
var professions: Dictionary = {}
var perks: Dictionary = {}  # profession id -> PackedStringArray of the perks known in it
var feedback := ""
var station_kind := "general"  # a station's kind; "none" away from one (nothing is made)
var station_title := ""
var vault_only := false  # the inventory's Material Vault page: the vault, nothing else
var spec := {}  # SwbfoClient.get_specialist(): the DNA samples
var book := {}  # SwbfoClient.get_specialist_book(): chassis and modules

# The Gene Lab tab.
var _sample_a := -1
var _sample_b := -1
var _lab_scroll := 0
# A droid's schematic with Refit: a carried droid of its chassis whose
# modules are changed (its item id; 0: a new droid assembled). Its bays then
# hold its own modules (their ids, Strings) beside module items (ids, ints).
var _refit := 0

var _tab := "workbench"
var _prof_filter := "all"
var _selected_schematic := ""
var _pinned: Dictionary = {}
var _slot_resources: Array = []       # resource_id per schematic slot
var _picking := -1  # the slot whose material is being chosen in the picker (-1: none open)
var _pick_scroll := 0
var _slot_enhancements: Array = []    # item_id (int) per enhancement slot (refitting: a fitted module's id, a String)
var _exp_quality_pct := 0  # Experimentation Focus: better grade odds for up to 10x the materials
var _sch_scroll := 0
var _slot_scroll := 0       # the first of the recipe's rows shown (material and module slots)
var _recipe_rect := Rect2() # the recipe column as painted: the wheel over it scrolls its rows
var _group := ""  # the schematics' group shown ("" every group)
var _mark := -1   # the Mk chosen (-1: the highest the crafter may make)
var _dye_item := 0
var _dye_choice: Dictionary = {}  # variable -> palette entry
var _dye_scroll := 0
var _dye_colors: Dictionary = {}  # model path -> SwgColors.load_colors
var _vault_cat := "all"
var _vault_sort := "quality"
var _vault_scroll := 0
var _salvage_scroll := 0
# The Salvage tab's sort (bug report 310): [[field, dir]], as the
# inventory's (ItemSort; empty: by name); where its buttons were last drawn.
var salvage_sort: Array = []
var salvage_sort_rects: Array[Rect2] = []
# The Salvage tab's question (2026-12-21): the item asked about (0: none
# open), a blue or better one (ItemGrade.salvage_asks); where it was drawn.
var _salvage_ask_id := 0
var salvage_popup_rect := Rect2()
# "Salvage All Junk"'s question open (admin request 269), and the ids it
# named when last drawn (what goes on its Salvage).
var _junk_ask := false
var _junk_ask_ids := PackedInt64Array()
var junk_button_rect := Rect2()  # where "Salvage All Junk" was last drawn (empty: not shown)
const JUNK_NAMES_SHOWN := 3  # the question's names before "+N more"
var _mouse := Vector2.ZERO  # the cursor, for a schematic's tooltip
var _res_by_id: Dictionary = {}
var _cat_by_id: Dictionary = {}
# The Workbench's search (docs/CRAFTING.md): narrows the schematics list to
# the names holding what's typed, within the profession and type chips.
var _search_edit: LineEdit


func _init(shared_art: RefCounted = null) -> void:
	super(shared_art)
	_search_edit = LineEdit.new()
	_search_edit.visible = false
	_search_edit.max_length = 40
	_search_edit.placeholder_text = "Search schematics"
	_search_edit.clear_button_enabled = true
	_search_edit.text_changed.connect(func(_t: String) -> void:
		_sch_scroll = 0
		queue_redraw())
	_search_edit.gui_input.connect(func(event: InputEvent) -> void:
		if event is InputEventKey and event.pressed and (event as InputEventKey).physical_keycode == KEY_ESCAPE:
			_search_edit.release_focus()  # (Escape: back to the screen; again closes it)
			_search_edit.accept_event())
	add_child(_search_edit)


# The Material Vault alone, as the inventory's second page.
func open_vault() -> void:
	_salvage_ask_id = 0
	_junk_ask = false
	vault_only = true
	station_kind = "none"
	station_title = "Material Vault"
	_tab = "vault"
	_rebuild_lookups()
	visible = true
	queue_redraw()


# The tabs shown: a station's own (Dye and the Gene Lab only where
# that's done), or the vault page's two (back to the inventory, the vault).
func _tabs() -> Array:
	if vault_only:
		return [["inventory", "Inventory & Loadouts"], ["vault", "Material Vault"]]
	var out: Array = []
	for tab: Array in TABS:
		if TAB_STATIONS.has(tab[0]) and not station_kind in TAB_STATIONS[tab[0]]:
			continue
		out.append(tab)
	return out


func open_screen(kind := "general", title := "") -> void:
	_salvage_ask_id = 0
	_junk_ask = false
	vault_only = false
	if not _tabs().any(func(t: Array) -> bool: return t[0] == _tab):
		_tab = "workbench"
	station_kind = kind
	station_title = title
	_prof_filter = "all"
	_group = ""
	_sch_scroll = 0
	if _search_edit != null:
		_search_edit.text = ""
		if _search_edit.is_inside_tree():
			_search_edit.release_focus()
	_rebuild_lookups()
	var list := _filtered_schematics()
	_select_schematic(str(list[0].get("id", "")) if not list.is_empty() else "")
	visible = true
	queue_redraw()


func _rebuild_lookups() -> void:
	_res_by_id.clear()
	for r: Dictionary in resources:
		_res_by_id[str(r.get("id", ""))] = r
	_cat_by_id.clear()
	for d: Dictionary in catalog:
		_cat_by_id[str(d.get("id", ""))] = d


# A crafting profession's perks' fewer materials, each in turn (as the server).
func _material_mult(prof: String) -> float:
	var mult := 1.0
	if store == null:
		return mult
	for id: String in perks.get(prof, PackedStringArray()):
		mult *= clampf(1.0 - float(store.perk_bonus(PackedStringArray([id]), "materials")), 0.0, 1.0)
	return mult


# A crafting profession's perks' bonus by key (core perk_bonus): Efficient
# Tooling's mark_cost, Focused Experimentation's focus_cost, Ahead of the
# Curve's mark_above.
func _bonus(prof: String, key: String) -> float:
	return float(store.perk_bonus(perks.get(prof, PackedStringArray()), key)) if store != null else 0.0


# What a slot takes with its mark, focus (-1: the one chosen) and the
# crafter's perks.
func _slot_need(sch: Dictionary, amount: int, mark: int, focus: int = -1) -> int:
	var prof := str(sch.get("profession", ""))
	return maxi(1, ceili(_craft_amount(amount, mark, _focus(sch) if focus < 0 else focus,
			maxf(0.0, 0.25 - _bonus(prof, "mark_cost")), clampf(1.0 - _bonus(prof, "focus_cost"), 0.0, 1.0))
			* _material_mult(prof) - 0.000001))


# A craft's experience, as the server pays it before the level gap: BaseXP x
# (1 + 0.25 a Mk), x the materials it takes over the same craft at no focus
# (core mark_craft_xp, craft_xp_material_mult), so Experimentation Focus pays
# the same experience per material as plain crafts.
func _craft_xp(sch: Dictionary, mark: int) -> int:
	var xp := roundf(int(sch.get("base_xp", 264)) * (1.0 + 0.25 * clampi(mark, 0, NUMERALS.size() - 1)))
	if _focus(sch) <= 0:
		return int(xp)
	var used := 0
	var plain := 0
	for sl in sch.get("slots", []):
		var amount := int((sl as Dictionary).get("amount", 1))
		used += _slot_need(sch, amount, mark)
		plain += _slot_need(sch, amount, mark, 0)
	return roundi(xp * used / plain) if plain > 0 and used > plain else int(xp)


# The level a schematic takes (a Lining Specialist's Armor-Weave Lining: 25).
func _req_level(sch: Dictionary) -> int:
	var req := int(sch.get("required_level", 1))
	if str(sch.get("output_item", "")) == "mod_armor_weave" and _bonus(str(sch.get("profession", "")), "lining") > 0.0:
		req = mini(req, 25)
	return req


# The highest Mk a profession can craft (an Ahead of the Curve's one more).
func _prof_top_mark(prof: String) -> int:
	return _top_mark(_prof_level(prof), roundi(_bonus(prof, "mark_above")))


func _prof_level(id: String) -> int:
	if store == null:
		return 1
	return int(store.profession_level(int(professions.get(id, 0))).get("level", 1))


func _vault_amount(rid: String) -> int:
	for m: Dictionary in materials:
		if str(m.get("resource_id", "")) == rid:
			return int(m.get("amount", 0))
	return 0


func _equipped_ids() -> Dictionary:
	var out := {}
	for lo: Dictionary in loadouts:
		for k in ["primary_id", "sidearm_id", "secondary_id"]:
			var id := int(lo.get(k, 0))
			if id > 0:
				out[id] = true
		for map_k in ["gear_ids", "appearance_ids"]:
			var d: Dictionary = lo.get(map_k, {})
			for v in d.values():
				if int(v) > 0:
					out[int(v)] = true
	return out


# Whether this station makes a profession's schematics.
func _makes(profession: String) -> bool:
	var makes: Array = STATION_MAKES.get(station_kind, [])
	return makes.is_empty() or makes.has(profession)


# Where the rest are made: "Others at the Armor & Clothing, Food & Chemical...
# stations".
func _elsewhere_note() -> String:
	var names := {"weapon": "Weapon & Droid", "clothing": "Armor & Clothing", "food": "Food & Chemical",
			"structure": "Structure & Machinery"}
	var others := PackedStringArray()
	for kind: String in STATION_MAKES:
		if kind != station_kind:
			others.append(names[kind])
	return "Others at the %s stations" % ", ".join(others)


# The station a profession's schematics are made at, by name.
static func _station_name_for(profession: String) -> String:
	for kind: String in STATION_MAKES:
		if (STATION_MAKES[kind] as Array).has(profession):
			return {"weapon": "Weapon & Droid", "clothing": "Armor & Clothing", "food": "Food & Chemical",
					"structure": "Structure & Machinery"}[kind] + " Crafting Station"
	return "crafting station"


# The professions' filter chips this station shows: "All", then each it makes.
func _crafters() -> Array:
	var out: Array = [["all", "All"]]
	for chip: Array in CRAFTERS:
		if _makes(str(chip[0])):
			out.append(chip)
	return out


# Whether the crafter knows a schematic: all do, but a blueprint's must be learned.
func _known(s: Dictionary) -> bool:
	return not bool(s.get("blueprint", false)) or blueprints.has(str(s.get("id", "")))


# The groups of the schematics this station and profession filter show, in
# file order.
func _groups() -> Array:
	var out: Array = []
	for s: Dictionary in schematics:
		if not _known(s):
			continue
		var prof := str(s.get("profession", ""))
		var g := str(s.get("group", ""))
		if _makes(prof) and (_prof_filter == "all" or prof == _prof_filter) and g != "" and not out.has(g):
			out.append(g)
	return out


func _filtered_schematics() -> Array:
	var needle := _search_edit.text.strip_edges().to_lower() if _search_edit != null else ""
	var out := schematics.filter(func(s: Dictionary) -> bool:
		var prof := str(s.get("profession", ""))
		return _known(s) and _makes(prof) and (_prof_filter == "all" or prof == _prof_filter) \
				and (_group == "" or str(s.get("group", "")) == _group) \
				and (needle == "" or str(s.get("name", s.get("id", ""))).to_lower().contains(needle)))
	out.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		var pa := bool(_pinned.get(str(a.get("id", "")), false))
		var pb := bool(_pinned.get(str(b.get("id", "")), false))
		if pa != pb:
			return pa
		return int(a.get("required_level", 1)) < int(b.get("required_level", 1)))
	return out


func _current_schematic() -> Dictionary:
	for s: Dictionary in schematics:
		if str(s.get("id", "")) == _selected_schematic:
			return s
	return {}


# Mk tiers (core crafting.h): up to the crafter's level's (and `above`), a
# quarter more materials a mark (per_mark, less with Efficient Tooling).
static func _top_mark(level: int, above: int = 0) -> int:
	return clampi(level / 10 + maxi(0, above), 0, NUMERALS.size() - 1)


static func _mark_amount(amount: int, mark: int, per_mark: float = 0.25) -> int:
	return ceili(amount * (1.0 + per_mark * mark) - 0.000001)


# A slot's materials at a mark and Experimentation Focus (core
# craft_material_amount): focus takes up to 10x (focus_scale of the extra).
static func _craft_amount(amount: int, mark: int, focus: int, per_mark: float = 0.25, focus_scale: float = 1.0) -> int:
	return ceili(_mark_amount(amount, mark, per_mark) * (1.0 + 9.0 * focus_scale * clampi(focus, 0, 100) / 100.0) - 0.000001)


# The focus a craft uses: none for an output without a grade to better (the
# server ignores it there too). A new droid's grade and sockets are gear's
# (docs/COMPANIONS.md, 2); a refit makes nothing.
func _focus(sch: Dictionary) -> int:
	if _is_droid(sch):
		return _exp_quality_pct if _refit == 0 else 0
	var output: Dictionary = _cat_by_id.get(str(sch.get("output_item", "")), {})
	return _exp_quality_pct if bool(output.get("graded", false)) and int(output.get("grade", -1)) < 0 else 0


static func _mark_name(mark: int) -> String:
	return "Mk 0" if mark <= 0 else "Mk " + NUMERALS[mini(mark, NUMERALS.size() - 1)]


func _current_mark(sch: Dictionary) -> int:
	if not bool(sch.get("marks", false)):
		return 0
	var top := _prof_top_mark(str(sch.get("profession", "")))
	return top if _mark < 0 else mini(_mark, top)


## The workbench's socket odds line: "Sockets: 1 10%, 2 5%, 3 1%" (the
## odds of exactly 1, 2 and 3; none is the rest).
static func socket_odds_text(odds: PackedFloat64Array, label := "Sockets") -> String:
	var parts := PackedStringArray()
	for n in range(1, 4):
		var p := (float(odds[n]) if n < odds.size() else 0.0) * 100.0
		var shown := str(roundi(p)) if p >= 10.0 or absf(p - roundf(p)) < 0.05 else "%.1f" % p
		parts.append("%d %s%%" % [n, shown])
	return label + ": " + ", ".join(parts)


# Whether a module tunes an item (core module_fits); one for nothing in
# particular (a medicine's) goes in anything.
static func _module_fits(module: Dictionary, item: Dictionary) -> bool:
	var f := str(module.get("module_for", ""))
	if f == "":
		return true
	match str(item.get("kind", "")):
		"armor":
			return f == "armor"
		"deflector_shield":
			return f == "shield"
		"weapon":
			return f == ("melee" if str(item.get("archetype", "")) in ["melee", "melee_2h"] else "ranged")
	return false


func _select_schematic(id: String) -> void:
	_selected_schematic = id
	_mark = -1
	_picking = -1
	_refit = 0
	var sch := _current_schematic()
	var slots: Array = sch.get("slots", [])
	_slot_scroll = 0
	_slot_resources.resize(slots.size())
	for i in slots.size():
		_slot_resources[i] = ""
	_clear_enhancements()
	_auto_fill("best_stat")


func _clear_enhancements() -> void:
	var enh_n := _enh_slots(_current_schematic())
	_slot_enhancements.resize(enh_n)
	for i in enh_n:
		_slot_enhancements[i] = 0


# A schematic's module slots: a droid's one bay, its primary function
# (docs/COMPANIONS.md, 4: the rest are augments, fitted from the datapad).
func _enh_slots(sch: Dictionary) -> int:
	return 1 if _is_droid(sch) else int(sch.get("enhancement_slots", 0))


func _is_droid(sch: Dictionary) -> bool:
	return str(sch.get("droid", "")) != ""


func _de_perk(id: String) -> bool:
	return perks.get("droid_engineer", PackedStringArray()).has(id)


# The droids of a schematic's chassis carried, to refit (with Refit).
func _refittable(sch: Dictionary) -> Array:
	var out: Array = []
	if not _is_droid(sch) or not _de_perk("de_perk_refit"):
		return out
	for item: Dictionary in inventory:
		if str(item.get("def_id", "")) != "companion_droid":
			continue
		var record := _droid_record(item)
		if record.size() > 9 and record[1] == str(sch.get("droid", "")):
			out.append(item)
	return out


# A carried droid's record (_droid_record), by its item id (none: empty).
func _droid_record_of(item_id: int) -> PackedStringArray:
	for item: Dictionary in inventory:
		if item_id != 0 and int(item.get("id", 0)) == item_id:
			return _droid_record(item)
	return PackedStringArray()


# Refit a carried droid (0: back to a new droid): its bays hold its own modules.
func _choose_refit(item_id: int) -> void:
	_refit = item_id
	var record := _droid_record_of(item_id)
	var fitted := record[9].split(",", false) if record.size() > 9 else PackedStringArray()
	_clear_enhancements()
	for i in mini(fitted.size(), _slot_enhancements.size()):
		_slot_enhancements[i] = fitted[i]


# A droid module's book entry (its bay, level and what it does).
func _droid_module(id: String) -> Dictionary:
	for m: Dictionary in book.get("modules", []):
		if str(m.get("id", "")) == id:
			return m
	return {}


# What's in an enhancement slot: [name, description] (a module item's, or
# a refitted droid's own module's).
func _slot_entry(v: Variant) -> Array:
	if v is String:
		var m := _droid_module(str(v))
		return [str(m.get("name", v)) + " (fitted)", "%s bay. %s" % [str(m.get("bay", "")).capitalize(),
				str(m.get("description", ""))]]
	if int(v) <= 0:
		return []
	for entry: Dictionary in _enhancement_items():
		if int((entry["inst"] as Dictionary).get("id", 0)) == int(v):
			var def: Dictionary = entry["def"]
			return [str(def.get("name", "Module")), str(def.get("description", ""))]
	return []


func _auto_fill(mode: String) -> void:
	var sch := _current_schematic()
	if store == null or sch.is_empty():
		return
	var filled: PackedStringArray = store.auto_fill_schematic(str(sch["id"]), materials, mode, _current_mark(sch),
			_focus(sch))
	for i in mini(filled.size(), _slot_resources.size()):
		_slot_resources[i] = filled[i]


# The unequipped modules that go in the current schematic's output (a
# droid's: droid modules, and only they). None for gear: its augments go in
# its sockets afterwards, from the inventory (docs/AUGMENTS.md).
func _enhancement_items() -> Array:
	var eq := _equipped_ids()
	var sch := _current_schematic()
	if bool(sch.get("sockets", false)):
		return []
	var output: Dictionary = _cat_by_id.get(str(sch.get("output_item", "")), {})
	var out: Array = []
	for inst: Dictionary in inventory:
		var iid := int(inst.get("id", 0))
		if eq.has(iid):
			continue
		var def: Dictionary = _cat_by_id.get(str(inst.get("def_id", "")), {})
		if str(def.get("kind", "")) != "enhancement":
			continue
		var droid_module := str(def.get("module_for", "")) == "droid"
		if droid_module if _is_droid(sch) else (not droid_module and _module_fits(def, output)):
			out.append({"inst": inst, "def": def})
	return out


func _paint() -> void:
	_rebuild_lookups()
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	# Low enough that the title above it stays on screen (its top was at -12),
	# with tighter margins inside so the body keeps its 470 units.
	var box := centered(940, 526, Vector2(0, 7))
	var hdr := station_title if station_title != "" else "Crafting Station"
	text("gamefont_large", hdr, Vector2(size.x * 0.5, box.position.y - 38 * u), "Center", ACCENT)
	frame(box)
	var x := box.position.x + 16 * u
	var y := box.position.y + 10 * u
	var tx := x
	if not vault_only and not _tabs().any(func(t: Array) -> bool: return t[0] == _tab):
		_tab = "workbench"
	for tab: Array in _tabs():
		var w: float = art.text_width("gamefont_small", tab[1], u) + 28 * u
		button(Rect2(tx, y, w, 28 * u), tab[1], "tab:" + str(tab[0]), _tab == tab[0])
		tx += w + 6 * u
	button(Rect2(box.end.x - 108 * u, y, 92 * u, 28 * u), "Close", "close", false, true)
	# Salvage All Junk (admin request 269), beside Close on the Salvage tab.
	junk_button_rect = Rect2()
	if not vault_only and _tab == "salvage":
		var label := junk_button_label()
		var jw: float = art.text_width("gamefont_small", label, u) + 28 * u
		junk_button_rect = Rect2(box.end.x - 114 * u - jw, y, jw, 28 * u)
		button(junk_button_rect, label, "salvage_junk", _junk_ask, false, not junk_items().is_empty())
	y += 34 * u

	# The search shows on the Workbench tab only. It mustn't be hidden and shown
	# again on every repaint (the snapshot refresh redraws constantly): a hidden
	# control drops its focus, so clicking into it never held (bug report 243).
	if _search_edit != null and _tab != "workbench":
		_search_edit.visible = false
	var body := Rect2(x, y, box.size.x - 32 * u, box.end.y - y - 12 * u)
	match _tab:
		"workbench":
			_paint_workbench(body)
		"vault":
			_paint_vault(body)
		"salvage":
			_paint_salvage(body)
		"dye":
			_paint_dye(body)
		"lab":
			_paint_lab(body)
	if feedback != "":
		var fb_y := box.end.y + 6 * u
		var max_w := box.size.x - 24 * u
		var line := ""
		for w in feedback.split(" ", false):
			var cand := w if line == "" else line + " " + w
			if line != "" and art.text_width("gamefont_tiny", cand, u) > max_w:
				text("gamefont_tiny", line, Vector2(size.x * 0.5, fb_y), "Center", ACCENT)
				fb_y += art.line_height("gamefont_tiny", u) + 2 * u
				line = w
			else:
				line = cand
		if line != "":
			text("gamefont_tiny", line, Vector2(size.x * 0.5, fb_y), "Center", ACCENT)
	if _tab == "workbench" and _picking < 0 and _hover.begins_with("sch:"):
		_paint_schematic_tooltip(_hover.substr(4))


# What a schematic makes, by the cursor (bug report 130): the item's tooltip,
# as a shop's or the inventory's, at Standard and the Mk it would be made at.
func _paint_schematic_tooltip(sid: String) -> void:
	var sch := {}
	for s: Dictionary in schematics:
		if str(s.get("id", "")) == sid:
			sch = s
			break
	var def: Dictionary = _cat_by_id.get(str(sch.get("output_item", "")), {})
	if def.is_empty():
		return
	var mark := 0
	if bool(sch.get("marks", false)):
		mark = _current_mark(sch) if sid == _selected_schematic else _prof_top_mark(str(sch.get("profession", "")))
	var inst := {"def_id": str(def.get("id", "")), "grade": 1, "mark": mark}
	var lines := ItemTooltip.build_lines(def, inst, store)
	if bool(def.get("graded", false)) and int(def.get("grade", -1)) < 0:
		lines.append({"text": "Shown at Standard: its grade is rolled when it's made", "color": DIM})
	ItemTooltip.draw(self, _mouse, ItemTooltip.item_name(def, inst), lines, ItemTooltip.name_color(def, inst))


func _paint_workbench(rect: Rect2) -> void:
	var px := rect.position.x
	for chip: Array in _crafters():
		var cw: float = art.text_width("gamefont_tiny", chip[1], u) + 20 * u
		button(Rect2(px, rect.position.y, cw, 22 * u), chip[1], "pfilter:" + str(chip[0]), _prof_filter == chip[0])
		px += cw + 5 * u
	if STATION_MAKES.has(station_kind):
		text("gamefont_tiny", _elsewhere_note(), Vector2(rect.end.x, rect.position.y + 4 * u), "Right", DIM)
	elif station_kind == "none":
		text("gamefont_tiny", "Craft at a crafting station", Vector2(rect.end.x, rect.position.y + 4 * u), "Right", WARN)
	var y := rect.position.y + 30 * u
	# The type filter: a chip for each group this station and profession show
	# (weapon types, armor classes, clothing, modules...), wrapping as needed.
	var groups := _groups()
	if _group != "" and not groups.has(_group):
		_group = ""
	var gx := rect.position.x
	for g: String in [""] + groups:
		var label := "All types" if g == "" else g
		var gw: float = art.text_width("gamefont_tiny", label, u) + 16 * u
		if gx + gw > rect.end.x and gx > rect.position.x:
			gx = rect.position.x
			y += 24 * u
		button(Rect2(gx, y, gw, 20 * u), label, "gpick:" + g, _group == g)
		gx += gw + 4 * u
	y += 28 * u
	var col_h := rect.end.y - y

	# Left column: Schematics
	var left := Rect2(rect.position.x, y, 270 * u, col_h)
	draw_rect(left, ui(Color(0.04, 0.06, 0.09, 0.65)))
	# Its group (every group, or one), then its schematics, wheel-scrolled.
	var list := _filtered_schematics()
	button(Rect2(left.position.x + 4 * u, left.position.y + 4 * u, 26 * u, 22 * u), "<", "group:-1")
	button(Rect2(left.end.x - 30 * u, left.position.y + 4 * u, 26 * u, 22 * u), ">", "group:+1")
	text("gamefont_tiny", "%s (%d)" % [_group if _group != "" else "All groups", list.size()],
			Vector2(left.get_center().x, left.position.y + 8 * u), "Center", ACCENT)
	# The search, under the group: a name typed narrows the list.
	_search_edit.visible = true
	_search_edit.position = Vector2(left.position.x + 4 * u, left.position.y + 30 * u)
	_search_edit.size = Vector2(left.size.x - 8 * u, 22 * u)
	var search_font: Font = art.godot_font("gamefont_tiny") if art != null else null
	if search_font != null:
		if not _search_edit.has_theme_font_override("font"):
			_search_edit.add_theme_font_override("font", search_font)
		_search_edit.add_theme_font_size_override("font_size", roundi(art.line_height("gamefont_tiny", u)))
	else:
		_search_edit.add_theme_font_size_override("font_size", roundi(11 * u))
	var list_top := left.position.y + 56 * u
	if list.is_empty():
		text("gamefont_tiny", "No schematics match" if _search_edit.text.strip_edges() != "" else "No schematics here",
				Vector2(left.get_center().x, list_top + 8 * u), "Center", DIM)
	var rows := clampi(floori((left.end.y - list_top - 4 * u) / (34.0 * u)), 4, 10)
	var row_h := (left.end.y - list_top - 4 * u) / rows
	_sch_scroll = clampi(_sch_scroll, 0, maxi(0, list.size() - rows))
	scrollbar(Rect2(left.end.x - 10 * u, list_top, 7 * u, rows * row_h - 3 * u), "_sch_scroll", rows, list.size())
	for i in range(_sch_scroll, mini(list.size(), _sch_scroll + rows)):
		var s: Dictionary = list[i]
		var sid := str(s.get("id", ""))
		var row := Rect2(left.position.x + 4 * u, list_top + (i - _sch_scroll) * row_h,
				left.size.x - (19.0 if list.size() > rows else 8.0) * u, row_h - 3 * u)
		var sel := sid == _selected_schematic
		draw_rect(row, ui(Color(0.25, 0.34, 0.48, 0.6) if sel else Color(0.1, 0.13, 0.18, 0.45)))
		var pin_r := Rect2(row.position.x + 4 * u, row.position.y + 4 * u, 22 * u, row.size.y - 8 * u)
		var pinned := bool(_pinned.get(sid, false))
		button(pin_r, "*" if pinned else "-", "pin:" + sid, pinned)
		var main_r := Rect2(pin_r.end.x + 4 * u, row.position.y, row.size.x - 32 * u, row.size.y)
		region(main_r, "sch:" + sid)
		var req := _req_level(s)
		var lv := _prof_level(str(s.get("profession", "")))
		text("gamefont_tiny", str(s.get("name", sid)), main_r.position + Vector2(4, 3) * u, "Left",
				ACCENT if sel else (TEXT if lv >= req else DIM))
		text("gamefont_tiny", "%s Lv %d" % [str(s.get("profession", "")).capitalize(), req],
				main_r.position + Vector2(4, 18) * u, "Left", GOOD if lv >= req else BAD)

	# Center column: 1-step slots + enhancements + auto-fill
	var center := Rect2(left.end.x + 12 * u, y, 300 * u, col_h)
	draw_rect(center, ui(Color(0.04, 0.06, 0.09, 0.65)))
	_recipe_rect = center
	var sch := _current_schematic()
	if sch.is_empty():
		return
	var cx := center.position.x + 12 * u
	var cy := center.position.y + 10 * u
	text("gamefont_medium", str(sch.get("name", "")), Vector2(cx, cy), "Left", ACCENT)
	cy += 24 * u
	var prof := str(sch.get("profession", ""))
	var req := _req_level(sch)
	var lv := _prof_level(prof)
	var mark := _current_mark(sch)
	text("gamefont_tiny", "%s (Lv %d / Req %d)   +%d XP" % [prof.capitalize(), lv, req, _craft_xp(sch, mark)],
			Vector2(cx, cy), "Left", GOOD if lv >= req else BAD)
	cy += 18 * u
	if station_kind == "none":
		text("gamefont_tiny", "Made at a " + _station_name_for(prof), Vector2(cx, cy), "Left", WARN)
		cy += 18 * u
	if bool(sch.get("marks", false)):
		var top := _prof_top_mark(prof)
		text("gamefont_tiny", "Tier:", Vector2(cx, cy + 3 * u), "Left", DIM)
		button(Rect2(cx + 40 * u, cy, 24 * u, 20 * u), "-", "mark:-1", false, false, mark > 0)
		text("gamefont_small", _mark_name(mark), Vector2(cx + 100 * u, cy + 1 * u), "Center", ACCENT)
		button(Rect2(cx + 136 * u, cy, 24 * u, 20 * u), "+", "mark:+1", false, false, mark < top)
		text("gamefont_tiny", "Lv %d, up to %s" % [maxi(1, mark * 10), _mark_name(top)], Vector2(cx + 168 * u, cy + 3 * u),
				"Left", DIM)
		cy += 24 * u
	cy += 4 * u
	# A droid (its chassis's materials and bays, up to 4 and 5: its rows are
	# a line each, to fit), or (Refit) a carried one of it changed.
	var droid := _is_droid(sch)
	var refitting := droid and _refit != 0
	var slots: Array = [] if refitting else sch.get("slots", [])
	if refitting:
		text("gamefont_tiny", "No materials: new modules are fitted,", Vector2(cx, cy), "Left", DIM)
		text("gamefont_tiny", "the ones taken out come back as items.", Vector2(cx, cy + 16 * u), "Left", DIM)
		cy += 38 * u
	else:
		text("gamefont_tiny", "Auto-Fill:", Vector2(cx, cy + 4 * u), "Left", DIM)
		button(Rect2(cx + 68 * u, cy, 68 * u, 22 * u), "Quality", "fill:best_quality")
		button(Rect2(cx + 140 * u, cy, 68 * u, 22 * u), "Best Stat", "fill:best_stat")
		button(Rect2(cx + 212 * u, cy, 64 * u, 22 * u), "Cheapest", "fill:cheapest")
		cy += 30 * u

	_paint_recipe_rows(Rect2(cx, cy, center.end.x - cx - 12 * u, center.end.y - cy - 4 * u), sch, slots, mark, droid)

	# Right column: Stat weights, Experimentation odds, Presets & Craft
	var right := Rect2(center.end.x + 12 * u, y, rect.end.x - center.end.x - 12 * u, col_h)
	draw_rect(right, ui(Color(0.04, 0.06, 0.09, 0.65)))
	var rx := right.position.x + 12 * u
	var ry := right.position.y + 10 * u
	text("gamefont_small", "Preview" if droid else "Preview & Experimentation", Vector2(rx, ry), "Left", ACCENT)
	ry += 24 * u
	# A Droid Engineer's Refit: a new droid, or one of this chassis carried.
	var carried := _refittable(sch)
	if not carried.is_empty():
		var label := "A new droid"
		for item: Dictionary in carried:
			if int(item.get("id", 0)) == _refit:
				label = "Refit " + _item_name(item)
		text("gamefont_tiny", "Make:", Vector2(rx, ry + 3 * u), "Left", DIM)
		button(Rect2(rx + 44 * u, ry, right.size.x - 68 * u, 22 * u), label, "refitpick", _refit != 0)
		ry += 28 * u
	var wparts := PackedStringArray()
	for w: Dictionary in sch.get("weights", []):
		wparts.append("%s %d%%" % [str(w.get("label", "")), roundi(float(w.get("weight", 0.0)) * 100.0)])
	text("gamefont_tiny", "Weights: " + ", ".join(wparts), Vector2(rx, ry), "Left", DIM)
	ry += 20 * u

	var enh_count := 0
	for eid in _slot_enhancements:
		if eid is int and int(eid) > 0:
			enh_count += 1
	var output_def: Dictionary = _cat_by_id.get(str(sch.get("output_item", "")), {})
	var graded := (bool(output_def.get("graded", false)) and int(output_def.get("grade", -1)) < 0) \
			or (droid and not refitting)
	var focus := _focus(sch)
	var prev: Dictionary = store.preview_craft(str(sch.get("id", "")), PackedStringArray(_slot_resources),
			enh_count, lv, focus, perks.get(prof, PackedStringArray())) if store != null and graded else {}
	if not prev.is_empty():
		text("gamefont_small", "Materials: %d%%" % roundi(float(prev["material_score"]) * 100.0),
				Vector2(rx, ry), "Left", TEXT)
		ry += 22 * u
		# The grade odds, each in its grade's color.
		var ox := rx
		for g in 4:
			var key: String = ["flawed", "standard", "fine", "exceptional"][g]
			var part := "%s %d%%" % [ItemGrade.NAMES[g], roundi(float(prev[key]) * 100.0)]
			text("gamefont_tiny", part, Vector2(ox, ry), "Left", ItemGrade.COLORS[g])
			ox += art.text_width("gamefont_tiny", part, u) + 10 * u
		ry += 20 * u
		# Decor's quality, in its grade's band (docs/HOUSING.md, Quality).
		if bool(prev.get("quality", false)):
			text("gamefont_tiny", "Quality: Flawed 1+, Standard 26+, Fine 51+, Exceptional 76+", Vector2(rx, ry), "Left", TEXT)
			ry += 18 * u
			text("gamefont_tiny", "Better materials land higher in the grade's range", Vector2(rx, ry), "Left", DIM)
			ry += 20 * u
		# Gear's augment sockets, rolled apart from the grade (docs/AUGMENTS.md):
		# focus raises them, three the most.
		if bool(prev.get("sockets", false)) or droid:
			text("gamefont_tiny", socket_odds_text(prev.get("socket_odds", PackedFloat64Array()), "Enhancement Slots" if droid else "Sockets"),
					Vector2(rx, ry), "Left", TEXT)
			ry += 20 * u
		ry += 4 * u
		text("gamefont_tiny", "Experimentation Focus: %d%%" % _exp_quality_pct, Vector2(rx, ry), "Left", TEXT)
		button(Rect2(rx + 210 * u, ry - 2 * u, 28 * u, 20 * u), "-", "exp:-10", false, false, _exp_quality_pct > 0)
		button(Rect2(rx + 242 * u, ry - 2 * u, 28 * u, 20 * u), "+", "exp:+10", false, false, _exp_quality_pct < 100)
		ry += 18 * u
		text("gamefont_tiny", "Materials x%.1f" % float(prev["material_mult"]), Vector2(rx, ry), "Left",
				WARN if focus > 0 else DIM)
		ry += 22 * u
	elif str(sch.get("component", "")) != "":
		# A component (docs/MATERIALS.md): into the vault, its quality its
		# materials', its crafter's skill and a little luck.
		var cprev: Dictionary = store.preview_craft(str(sch.get("id", "")), PackedStringArray(_slot_resources),
				0, lv, 0, perks.get(prof, PackedStringArray())) if store != null else {}
		var low := int(cprev.get("component_low", 0))
		var high := int(cprev.get("component_high", 0))
		text("gamefont_tiny", "Makes %d %s, to your Material Vault" % [int(sch.get("output_count", 1)),
				str(sch.get("component_name", ""))], Vector2(rx, ry), "Left", TEXT)
		ry += 18 * u
		text("gamefont_tiny", ("Quality %d to %d: materials, skill and luck" % [low, high]) if low != high
				else "Quality %d: materials, skill and luck" % low, Vector2(rx, ry), "Left", DIM)
		ry += 24 * u
	elif refitting:
		# A refit keeps the droid's own grade and sockets.
		text("gamefont_tiny", "Its grade and Enhancement Slots stay its own.", Vector2(rx, ry), "Left", DIM)
		ry += 24 * u
	elif not output_def.is_empty():
		var fixed := int(output_def.get("grade", -1))
		text("gamefont_tiny", "Always %s." % ItemGrade.NAMES[fixed] if fixed >= 0
				else "Ungraded: Experimentation Focus doesn't apply.", Vector2(rx, ry), "Left", DIM)
		ry += 24 * u
		# Ammunition: better materials, more rounds.
		if str(output_def.get("kind", "")) == "ammo" and store != null:
			var aprev: Dictionary = store.preview_craft(str(sch.get("id", "")), PackedStringArray(_slot_resources),
					0, lv, 0, perks.get(prof, PackedStringArray()))
			text("gamefont_tiny", "Makes %d rounds (better materials, more rounds)" % int(aprev.get("rounds", 0)),
					Vector2(rx, ry), "Left", TEXT)
			ry += 24 * u

	text("gamefont_tiny", "Recipe Presets:", Vector2(rx, ry + 3 * u), "Left", ACCENT)
	button(Rect2(rx + 158 * u, ry, 112 * u, 22 * u), "Save Preset", "save_preset")
	ry += 26 * u
	for pi in mini(presets.size(), 4):
		var pr: Dictionary = presets[pi]
		var pname := str(pr.get("name", ""))
		button(Rect2(rx, ry, 236 * u, 22 * u), "%s (%s)" % [pname, str(pr.get("schematic_id", ""))], "load_preset:%d" % pi)
		button(Rect2(rx + 240 * u, ry, 30 * u, 22 * u), "X", "del_preset:" + pname)
		ry += 25 * u

	var ready := lv >= req and station_kind != "none"
	for i in slots.size():
		var rid := str(_slot_resources[i]) if i < _slot_resources.size() else ""
		if rid == "" or _vault_amount(rid) < _slot_need(sch, int((slots[i] as Dictionary).get("amount", 1)), mark):
			ready = false
	var by := right.end.y - 42 * u
	if droid:
		# One at a time: each takes its own modules.
		button(Rect2(rx, by, 178 * u, 30 * u), "Refit" if refitting else "Assemble", "craft:1", false, true, ready)
	else:
		button(Rect2(rx, by, 86 * u, 30 * u), "Craft x1", "craft:1", false, true, ready)
		button(Rect2(rx + 92 * u, by, 86 * u, 30 * u), "Craft x3", "craft:3", false, false, ready)
		button(Rect2(rx + 184 * u, by, 86 * u, 30 * u), "Craft x5", "craft:5", false, false, ready)
	_paint_picker(right, sch, mark)


# What the vault holds for a schematic's slot: [{id, r, have, match}], the
# best match for the schematic's weighted stats first (as Auto-Fill's Best
# Stat scores them, out of 1000).
func _slot_choices(sch: Dictionary, idx: int) -> Array:
	var slots: Array = sch.get("slots", [])
	if idx < 0 or idx >= slots.size():
		return []
	var sl: Dictionary = slots[idx]
	var out: Array = []
	for m: Dictionary in materials:
		var rid := str(m.get("resource_id", ""))
		var r: Dictionary = _res_by_id.get(rid, {})
		if int(m.get("amount", 0)) <= 0 or r.is_empty() or not _fills(sl, r):
			continue
		out.append({"id": rid, "r": r, "have": int(m.get("amount", 0)), "match": _match(sch, r)})
	out.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return a["match"] > b["match"] if a["match"] != b["match"] else a["have"] > b["have"])
	return out


# Whether a resource fills a slot (docs/MATERIALS.md): the slot's type is one
# of the resource's ("steel", "hide_wooly", "metal_fasteners", "mineral").
func _fills(sl: Dictionary, r: Dictionary) -> bool:
	var want := str(sl.get("type", sl.get("category", "")))
	if store == null or not store.has_method("resource_types"):
		return str(r.get("category", "")) == want
	if not r.has("_types"):
		r["_types"] = store.resource_types(r)
	return want in (r["_types"] as PackedStringArray)


# What recipes take a resource as (docs/MATERIALS.md): "Copper / Non-Ferrous
# Metal / Metal"; its category's label without the store.
func _type_line(r: Dictionary) -> String:
	if store == null or not store.has_method("resource_type_line"):
		return str(r.get("category_label", ""))
	if not r.has("_type_line"):
		r["_type_line"] = str(store.resource_type_line(r))
	return str(r["_type_line"])


# Where a slot's type comes from, for a slot the vault has nothing for.
static func _type_source(sl: Dictionary) -> String:
	var label := str(sl.get("category_label", ""))
	match str(sl.get("category", "")):
		"mineral", "chemical", "gas", "water":
			return "Surveying: Multi-Scanner in %s mode; the spawns list says what each is, pin one marked %s." % [
					str(sl.get("category", "")).capitalize(), label]
		"flora":
			return "Foraging: Multi-Scanner in Flora mode; pin a spawn marked %s." % label
		"organic":
			return "Foraging: harvest creatures' remains (each kind gives its own meat, hide and bone)."
		"component":
			return "Crafted: the Components group at a workbench, or salvaged from gear and droids."
		"energy":
			return "Surveying: Multi-Scanner in Energy mode."
	return ""


static func _match(sch: Dictionary, r: Dictionary) -> float:
	var stats: Dictionary = r.get("stats", {})
	var total := 0.0
	var wsum := 0.0
	for w: Dictionary in sch.get("weights", []):
		total += float(stats.get(str(w.get("stat", "")), 0)) * float(w.get("weight", 0.0))
		wsum += float(w.get("weight", 0.0))
	return clampf((total / wsum if wsum > 0.0 else float(stats.get("quality", 0))) / 1000.0, 0.0, 1.0)


# The recipe's rows in `area`: a row per material slot, then the module slots
# under their heading. What doesn't fit scrolls (whole rows; the wheel over
# the column, or the scroll bar).
func _paint_recipe_rows(area: Rect2, sch: Dictionary, slots: Array, mark: int, droid: bool) -> void:
	var heights: Array[float] = []
	for i in slots.size():
		heights.append((32.0 if droid else 48.0) * u)
	var enh_n := _slot_enhancements.size()
	if enh_n > 0:
		heights.append(22.0 * u)  # (the module slots' heading)
		for ei in enh_n:
			heights.append(40.0 * u)
	# The last first row: from it, everything under fits (each row's last 4-6
	# units are its gap, which may hang over).
	var last := heights.size()
	var used := -6.0 * u
	while last > 0 and used + heights[last - 1] <= area.size.y:
		last -= 1
		used += heights[last]
	last = mini(last, maxi(0, heights.size() - 1))
	_slot_scroll = clampi(_slot_scroll, 0, last)
	var wide := area.size.x
	if last > 0:
		wide -= 10.0 * u
		scrollbar(Rect2(area.end.x - 2 * u, area.position.y, 7 * u, area.size.y), "_slot_scroll",
				heights.size() - last, heights.size())
	var cy := area.position.y
	for row in range(_slot_scroll, heights.size()):
		if cy + heights[row] - 6 * u > area.end.y:
			break
		var at := Vector2(area.position.x, cy)
		cy += heights[row]
		if row < slots.size():
			_paint_slot_row(at, wide, sch, slots[row], row, mark, droid)
		elif row == slots.size():
			var bays_label := "Optional Enhancement Slots (%d):" % enh_n
			if droid:
				var chassis: Dictionary = (book.get("companions", {}) as Dictionary).get(str(sch["droid"]), {})
				bays_label = "%s droid: its primary function (enhancements go in from the datapad)" % \
						str(chassis.get("role", "")).capitalize()
			text("gamefont_tiny", fit_text("gamefont_tiny", bays_label, wide), at + Vector2(0, 4) * u, "Left", ACCENT)
		else:
			_paint_module_row(Rect2(at, Vector2(wide, 34 * u)), row - slots.size() - 1, droid)


func _paint_slot_row(at: Vector2, wide: float, sch: Dictionary, sl: Dictionary, i: int, mark: int, droid: bool) -> void:
	var rid := str(_slot_resources[i]) if i < _slot_resources.size() else ""
	var r: Dictionary = _res_by_id.get(rid, {})
	var have := _vault_amount(rid) if rid != "" else 0
	var need := _slot_need(sch, int(sl.get("amount", 1)), mark)
	var sr := Rect2(at, Vector2(wide, (28 if droid else 42) * u))
	frame(sr, "border_3_pieces", ACCENT if _picking == i else Color(1, 1, 1, 0.85))
	region(sr, "cslot:%d" % i)
	var pick_hot := _picking == i or _hover == "cslot:%d" % i
	if droid:
		var dlabel := "%s %d: %s" % [str(sl.get("category_label", "")), need,
				"%s (%d)" % [str(r.get("name", rid)), have] if rid != "" else "choose"]
		while dlabel.length() > 8 and art.text_width("gamefont_tiny", dlabel, u) > sr.size.x - 16 * u:
			dlabel = dlabel.left(dlabel.length() - 4) + "..."
		text("gamefont_tiny", dlabel, sr.position + Vector2(8, 7) * u, "Left",
				ACCENT if pick_hot else (GOOD if have >= need else (BAD if rid != "" else WARN)))
		return
	text("gamefont_tiny", "%s (%d needed)" % [str(sl.get("category_label", "")), need],
			sr.position + Vector2(8, 4) * u, "Left", DIM)
	text("gamefont_tiny", "Change" if rid != "" else "Choose", sr.end - Vector2(8, 38) * u, "Right",
			ACCENT if pick_hot else DIM)
	var rlabel := "%s (%d in vault)" % [str(r.get("name", rid)), have] if rid != "" else "Click to choose material"
	text("gamefont_tiny", rlabel, sr.position + Vector2(8, 21) * u, "Left",
			GOOD if have >= need else (BAD if rid != "" else WARN))


func _paint_module_row(er: Rect2, ei: int, droid: bool) -> void:
	var entry := _slot_entry(_slot_enhancements[ei])
	frame(er, "border_3_pieces", Color(0.7, 0.85, 1.0, 0.7))
	region(er, "eslot:%d" % ei)
	var elabel := ("Empty bay (click to fit a primary function)" if droid else "Empty module slot (click to attach)") \
			if entry.is_empty() else str(entry[0])
	var edesc := "" if entry.is_empty() else str(entry[1])
	text("gamefont_tiny", elabel, er.position + Vector2(8, 3 if edesc != "" else 10) * u, "Left",
			DIM if entry.is_empty() else TEXT)
	if edesc != "":
		var shown := edesc
		while shown.length() > 8 and art.text_width("gamefont_tiny", shown, u * 0.8) > er.size.x - 16 * u:
			shown = shown.left(shown.length() - 4) + "..."
		text("gamefont_tiny", shown, er.position + Vector2(8, 18) * u, "Left", DIM, 0.8)


# The material picker: a slot clicked lists what the vault holds of its
# kind, its amount, the stats the schematic weighs and how well it matches;
# a row clicked fills the slot.
func _paint_picker(area: Rect2, sch: Dictionary, mark: int) -> void:
	var slots: Array = sch.get("slots", [])
	if _picking < 0 or _picking >= slots.size():
		_picking = -1
		return
	var sl: Dictionary = slots[_picking]
	var label := str(sl.get("category_label", ""))
	var need := _slot_need(sch, int(sl.get("amount", 1)), mark)
	draw_rect(area, ui(Color(0.03, 0.045, 0.07)))
	frame(area, "border_3_pieces", ACCENT)
	region(area, "pick:none")  # (what's under it isn't clicked through it)
	var x := area.position.x + 12 * u
	var y := area.position.y + 10 * u
	text("gamefont_small", "Choose %s" % label, Vector2(x, y), "Left", ACCENT)
	button(Rect2(area.end.x - 80 * u, y - 2 * u, 68 * u, 22 * u), "Cancel", "pick:cancel")
	y += 22 * u
	text("gamefont_tiny", "%d needed. Best match for this schematic first." % need, Vector2(x, y),
			"Left", DIM)
	y += 20 * u
	var choices := _slot_choices(sch, _picking)
	var unknown := 0
	for m: Dictionary in materials:
		if int(m.get("amount", 0)) > 0 and not _res_by_id.has(str(m.get("resource_id", ""))):
			unknown += 1
	if choices.is_empty():
		text("gamefont_tiny", "No %s in your Material Vault." % label.to_lower(), Vector2(x, y + 6 * u), "Left", WARN)
		var source := _type_source(sl)
		if source != "":
			text("gamefont_tiny", fit_text("gamefont_tiny", source, area.size.x - 24 * u), Vector2(x, y + 24 * u),
					"Left", TEXT)
		if unknown > 0:
			text("gamefont_tiny", "(%d of its materials are still being looked up.)" % unknown, Vector2(x, y + 42 * u),
					"Left", DIM)
		return
	var row_h := 40.0 * u
	var rows := maxi(1, floori((area.end.y - y - 8 * u) / row_h))
	_pick_scroll = clampi(_pick_scroll, 0, maxi(0, choices.size() - rows))
	var wide := area.size.x - (34.0 if choices.size() > rows else 24.0) * u
	if choices.size() > rows:
		scrollbar(Rect2(area.end.x - 18 * u, y, 7 * u, rows * row_h - 3 * u), "_pick_scroll", rows, choices.size())
	var current := str(_slot_resources[_picking]) if _picking < _slot_resources.size() else ""
	for i in range(_pick_scroll, mini(choices.size(), _pick_scroll + rows)):
		var c: Dictionary = choices[i]
		var r: Dictionary = c["r"]
		var row := Rect2(x - 4 * u, y + (i - _pick_scroll) * row_h, wide, row_h - 4 * u)
		var id := "pick:" + str(c["id"])
		var lit := _hover == id
		draw_rect(row, ui(Color(0.25, 0.34, 0.48, 0.6) if str(c["id"]) == current
				else (Color(0.18, 0.24, 0.33, 0.6) if lit else Color(0.1, 0.13, 0.18, 0.45))))
		region(row, id)
		var have := int(c["have"])
		text("gamefont_tiny", fit_text("gamefont_tiny", "%s  (%s)" % [str(r.get("name", c["id"])), _type_line(r)],
				row.size.x - 100 * u), row.position + Vector2(6, 3) * u, "Left", ACCENT if lit else TEXT)
		text("gamefont_tiny", "%d in vault" % have, Vector2(row.end.x - 6 * u, row.position.y + 3 * u), "Right",
				GOOD if have >= need else BAD)
		var parts := PackedStringArray()
		var stats: Dictionary = r.get("stats", {})
		for w: Dictionary in sch.get("weights", []):
			parts.append("%s %d" % [str(w.get("label", "")).left(4), int(stats.get(str(w.get("stat", "")), 0))])
		text("gamefont_tiny", "  ".join(parts), row.position + Vector2(6, 19) * u, "Left", DIM, 0.9)
		text("gamefont_tiny", "Match %d%%" % roundi(float(c["match"]) * 100.0),
				Vector2(row.end.x - 6 * u, row.position.y + 19 * u), "Right", ACCENT, 0.9)


func _paint_vault(rect: Rect2) -> void:
	var px := rect.position.x
	for cat: Array in VAULT_CATS:
		var w: float = art.text_width("gamefont_tiny", cat[1], u) + 18 * u
		button(Rect2(px, rect.position.y, w, 22 * u), cat[1], "vcat:" + str(cat[0]), _vault_cat == cat[0])
		px += w + 4 * u
	var sy := rect.position.y + 28 * u
	text("gamefont_tiny", "Sort by:", Vector2(rect.position.x, sy + 4 * u), "Left", DIM)
	var sx := rect.position.x + 62 * u
	for st: Array in STAT_SORTS:
		var w: float = art.text_width("gamefont_tiny", st[1], u) + 18 * u
		button(Rect2(sx, sy, w, 22 * u), st[1], "vsort:" + str(st[0]), _vault_sort == st[0])
		sx += w + 4 * u

	var rows_data: Array = []
	for m: Dictionary in materials:
		var rid := str(m.get("resource_id", ""))
		var amt := int(m.get("amount", 0))
		if amt <= 0:
			continue
		var r: Dictionary = _res_by_id.get(rid, {})
		if _vault_cat != "all" and str(r.get("category", "")) != _vault_cat:
			continue
		rows_data.append({"id": rid, "amount": amt, "def": r})
	rows_data.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		if _vault_sort == "amount":
			return int(a["amount"]) > int(b["amount"])
		var sa: Dictionary = (a["def"] as Dictionary).get("stats", {})
		var sb: Dictionary = (b["def"] as Dictionary).get("stats", {})
		return int(sa.get(_vault_sort, 0)) > int(sb.get(_vault_sort, 0)))

	var list_r := Rect2(rect.position.x, sy + 30 * u, rect.size.x, rect.end.y - sy - 30 * u)
	draw_rect(list_r, ui(Color(0.04, 0.06, 0.09, 0.65)))
	var rows := 10
	var row_h := (list_r.size.y - 8 * u) / rows
	_vault_scroll = clampi(_vault_scroll, 0, maxi(0, rows_data.size() - rows))
	if rows_data.is_empty():
		text("gamefont_small", "Material Vault is empty. Use the Multi-Scanner (G) outside Mos Eisley!",
				list_r.get_center(), "Center", DIM)
		return
	scrollbar(Rect2(list_r.end.x - 10 * u, list_r.position.y + 4 * u, 7 * u, rows * row_h - 3 * u), "_vault_scroll",
			rows, rows_data.size())
	for i in range(_vault_scroll, mini(rows_data.size(), _vault_scroll + rows)):
		var entry: Dictionary = rows_data[i]
		var r: Dictionary = entry["def"]
		var stats: Dictionary = r.get("stats", {})
		var ry := list_r.position.y + 4 * u + (i - _vault_scroll) * row_h
		var row := Rect2(list_r.position.x + 6 * u, ry, list_r.size.x - (22.0 if rows_data.size() > rows else 12.0) * u, row_h - 3 * u)
		draw_rect(row, ui(Color(0.1, 0.14, 0.2, 0.5)))
		# The stats at the row's right, the count before them, and the name in
		# what's left (bug report 109: a long one ran under the count).
		var line := "Qual %d | Cond %d | Tough %d | Mall %d | Purity %d" % [
				int(stats.get("quality", 0)), int(stats.get("conductivity", 0)), int(stats.get("toughness", 0)),
				int(stats.get("malleability", 0)), int(stats.get("purity", 0))]
		var stats_x: float = row.end.x - 12 * u - art.text_width("gamefont_tiny", line, u)
		var count_x := stats_x - VAULT_COUNT_W * u
		text("gamefont_small", fit_text("gamefont_small", "%s  (%s)" % [str(r.get("name", entry["id"])),
				_type_line(r)], count_x - row.position.x - 22 * u),
				row.position + Vector2(10, 6) * u, "Left", ACCENT)
		text("gamefont_small", "x%d" % int(entry["amount"]), Vector2(count_x, row.position.y + 6 * u), "Left", GOOD)
		text("gamefont_tiny", line, Vector2(stats_x, row.position.y + 9 * u), "Left", TEXT)


# What the Salvage tab lists: [{inst, def}] carried, unequipped, with
# something in it to salvage.
func _salvage_list() -> Array:
	var eq := _equipped_ids()
	var list: Array = []
	for inst: Dictionary in inventory:
		var iid := int(inst.get("id", 0))
		if eq.has(iid):
			continue
		var def: Dictionary = _cat_by_id.get(str(inst.get("def_id", "")), {})
		# What has something in it to salvage (core salvage_parts): never the
		# rescue beacon, quest items, paper, drinks, medicine, deeds or decor.
		if bool(def.get("salvageable", false)):
			list.append({"inst": inst, "def": def})
	return list


# The Salvage tab's rows: _salvage_list in its sort (bug report 310).
func salvage_rows() -> Array:
	var list := _salvage_list()
	ItemSort.sort_entries(list, salvage_sort, store)
	return list


# What "Salvage All Junk" takes (admin request 269; core salvage_junk): of
# the Salvage tab's list, junk (a junk dealer's) that's white, no grade or
# Flawed (green and better ask before they're salvaged, 2026-12-21). The
# server checks each again, and leaves what a quest still wants.
func junk_items() -> Array:
	var out: Array = []
	for entry: Dictionary in _salvage_list():
		var def: Dictionary = entry["def"]
		if str(def.get("kind", "")) == "junk" and ItemGrade.shown(def, entry["inst"]) < 1:
			out.append(entry)
	return out


func junk_button_label() -> String:
	return "Salvage All Junk (%d)" % junk_items().size()


# The question before it: how many, and the first few by name.
func junk_confirm_text(entries: Array) -> String:
	var names := PackedStringArray()
	for i in mini(entries.size(), JUNK_NAMES_SHOWN):
		var entry: Dictionary = entries[i]
		names.append(ItemTooltip.item_name(entry["def"], entry["inst"]))
	var more := entries.size() - names.size()
	return "%d item%s: %s%s. Each is broken down into its materials and gone for good." % [entries.size(),
			"" if entries.size() == 1 else "s", ", ".join(names), " +%d more" % more if more > 0 else ""]


func _paint_salvage(body: Rect2) -> void:
	# The sort across the top (bug report 310: "especially Mk and Grade"),
	# the list under it.
	salvage_sort_rects = ItemSort.paint(self, Rect2(body.position.x + 10 * u, body.position.y, body.size.x - 20 * u, 22 * u),
			salvage_sort, "ssort:")
	var rect := Rect2(body.position.x, body.position.y + 28 * u, body.size.x, body.size.y - 28 * u)
	draw_rect(rect, ui(Color(0.04, 0.06, 0.09, 0.65)))
	var list := salvage_rows()
	var rows := 9
	var row_h := (rect.size.y - 12 * u) / rows
	_salvage_scroll = clampi(_salvage_scroll, 0, maxi(0, list.size() - rows))
	if list.is_empty():
		_salvage_ask_id = 0
		_junk_ask = false
		text("gamefont_small", "Nothing unequipped with anything in it to salvage.", rect.get_center(), "Center", DIM)
		return
	scrollbar(Rect2(rect.end.x - 9 * u, rect.position.y + 6 * u, 7 * u, rows * row_h - 4 * u), "_salvage_scroll", rows, list.size())
	for i in range(_salvage_scroll, mini(list.size(), _salvage_scroll + rows)):
		var entry: Dictionary = list[i]
		var inst: Dictionary = entry["inst"]
		var def: Dictionary = entry["def"]
		var row := Rect2(rect.position.x + 10 * u, rect.position.y + 6 * u + (i - _salvage_scroll) * row_h,
				rect.size.x - 20 * u, row_h - 4 * u)
		frame(row, "border_3_pieces", Color(0.85, 0.85, 0.9))
		var grade_label := ItemGrade.label(def, inst)
		# With its Mk (bug report 135: two of a part at different Mks read the same).
		text("gamefont_small", "%s%s" % [ItemTooltip.item_name(def, inst),
				"  (" + grade_label + ")" if grade_label != "" else ""], row.position + Vector2(12, 10) * u, "Left",
				ItemGrade.color(def, inst))
		button(Rect2(row.end.x - 116 * u, row.position.y + 6 * u, 102 * u, row.size.y - 12 * u),
				"Salvage", "salvage:%d" % int(inst.get("id", 0)), int(inst.get("id", 0)) == _salvage_ask_id)
	# A blue or better item's question, over the list (gone with the item).
	if _salvage_ask_id != 0:
		var asked: Dictionary = {}
		for entry: Dictionary in list:
			if int((entry["inst"] as Dictionary).get("id", 0)) == _salvage_ask_id:
				asked = entry
				break
		if asked.is_empty():
			_salvage_ask_id = 0
		else:
			var grade := ItemGrade.label(asked["def"], asked["inst"])
			salvage_popup_rect = confirm_popup(rect, "Salvage %s?" % ItemTooltip.item_name(asked["def"], asked["inst"]),
					"This %s item is broken down into some of its materials, and it's gone for good."
					% (grade if grade != "" else "graded"), "Salvage", "salvage_ask")
	# Salvage All Junk's question: what's junk now, named.
	if _junk_ask:
		var junk := junk_items()
		_junk_ask_ids = PackedInt64Array()
		for entry: Dictionary in junk:
			_junk_ask_ids.append(int((entry["inst"] as Dictionary).get("id", 0)))
		if junk.is_empty():
			_junk_ask = false
		else:
			salvage_popup_rect = confirm_popup(rect, "Salvage all junk?", junk_confirm_text(junk), "Salvage",
					"junk_ask")


# Closes the Salvage tab's question if it's open (Escape: it goes before the
# screen does). True if it was.
func close_popup() -> bool:
	if _salvage_ask_id == 0 and not _junk_ask:
		return false
	_salvage_ask_id = 0
	_junk_ask = false
	queue_redraw()
	return true


# What can be dyed: owned clothing, armor and bodysuits.
func _dyeable() -> Array:
	var out: Array = []
	for inst: Dictionary in inventory:
		var def: Dictionary = _cat_by_id.get(str(inst.get("def_id", "")), {})
		if str(def.get("kind", "")) in ["clothing", "armor", "bodysuit"] and str(def.get("model", "")) != "":
			out.append({"inst": inst, "def": def})
	return out


func _dye_entry() -> Dictionary:
	for entry: Dictionary in _dyeable():
		if int((entry["inst"] as Dictionary).get("id", 0)) == _dye_item:
			return entry
	return {}


# A piece's dye now: its color_json's "dye" ({variable: entry}).
static func _dye_of(inst: Dictionary) -> Dictionary:
	var out := {}
	var data: Variant = JSON.parse_string(str(inst.get("color_json", "{}")))
	if data is Dictionary:
		for pair: String in str((data as Dictionary).get("dye", "")).split("&", false):
			var kv := pair.split("=")
			if kv.size() == 2:
				out[kv[0]] = int(kv[1])
	return out


# A model's own colors to choose from: each of its variables (not the
# body's), with its palette and default.
func _dye_variables(def: Dictionary) -> Array:
	var model := str(def.get("model", "")).split(",")[0].replace("{g}", "m")
	if not _dye_colors.has(model):
		_dye_colors[model] = SwgColors.load_colors(ProjectSettings.globalize_path("res://imported_assets/" + model))
	var colors: Dictionary = _dye_colors[model]
	var out: Array = []
	if colors.is_empty():
		return out
	var seen := {}
	for entry: Dictionary in (colors["materials"] as Dictionary).values():
		for key: String in ["MAIN", "HUEB"]:
			var factor: Variant = entry.get(key)
			if not factor is Dictionary or bool(factor.get("shared", false)):
				continue
			var variable := str(factor["variable"])
			if seen.has(variable):
				continue
			seen[variable] = true
			out.append({"variable": variable, "default": int(factor.get("index", 0)),
					"palette": (colors["palettes"] as Dictionary).get(str(factor["palette"]), PackedByteArray()),
					"colors": (def.get("dye_colors", {}) as Dictionary).get(variable, PackedStringArray())})
	return out


# A dye color (dyes' entry) by id; {} if it's none.
func _dye_color(id: String) -> Dictionary:
	for d: Dictionary in dyes:
		if str(d.get("id", "")) == id:
			return d
	return {}


# Whether a variable's palette entry may be dyed with: the piece's own color,
# an entry of no color, or a color every dyer knows or this one has learned
# (its Dye Formula: docs/CRAFTING.md, Dyes). The server checks the same.
func _swatch_open(v: Dictionary, i: int) -> bool:
	var ids: PackedStringArray = v.get("colors", PackedStringArray())
	if i == int(v["default"]) or i >= ids.size():
		return true
	var d := _dye_color(ids[i])
	return d.is_empty() or bool(d.get("known", false)) or blueprints.has(str(d.get("learned_id", "")))


func _paint_dye(rect: Rect2) -> void:
	var left := Rect2(rect.position.x, rect.position.y, 300 * u, rect.size.y)
	draw_rect(left, ui(Color(0.04, 0.06, 0.09, 0.65)))
	var list := _dyeable()
	var rows := 11
	var row_h := (left.size.y - 8 * u) / rows
	_dye_scroll = clampi(_dye_scroll, 0, maxi(0, list.size() - rows))
	if list.is_empty():
		text("gamefont_tiny", "No clothing or armor to dye.", left.get_center(), "Center", DIM)
	scrollbar(Rect2(left.end.x - 10 * u, left.position.y + 4 * u, 7 * u, rows * row_h - 3 * u), "_dye_scroll", rows, list.size())
	for i in range(_dye_scroll, mini(list.size(), _dye_scroll + rows)):
		var inst: Dictionary = list[i]["inst"]
		var def: Dictionary = list[i]["def"]
		var iid := int(inst.get("id", 0))
		var row := Rect2(left.position.x + 4 * u, left.position.y + 4 * u + (i - _dye_scroll) * row_h,
				left.size.x - (19.0 if list.size() > rows else 8.0) * u, row_h - 3 * u)
		draw_rect(row, ui(Color(0.25, 0.34, 0.48, 0.6) if iid == _dye_item else Color(0.1, 0.13, 0.18, 0.45)))
		region(row, "dyeitem:%d" % iid)
		text("gamefont_tiny", str(def.get("name", "")), row.position + Vector2(6, 3) * u, "Left",
				ACCENT if iid == _dye_item else TEXT)
		var who := "Armorsmith" if str(def.get("kind", "")) == "armor" else "Tailor"
		text("gamefont_tiny", who + ("   (dyed)" if not _dye_of(inst).is_empty() else ""),
				row.position + Vector2(6, 18) * u, "Left", DIM)

	var right := Rect2(left.end.x + 12 * u, rect.position.y, rect.end.x - left.end.x - 12 * u, rect.size.y)
	draw_rect(right, ui(Color(0.04, 0.06, 0.09, 0.65)))
	var entry := _dye_entry()
	var rx := right.position.x + 12 * u
	var ry := right.position.y + 10 * u
	if entry.is_empty():
		text("gamefont_small", "Choose a piece to dye", right.get_center(), "Center", DIM)
		return
	var def: Dictionary = entry["def"]
	var profession := "armorsmith" if str(def.get("kind", "")) == "armor" else "tailor"
	text("gamefont_medium", str(def.get("name", "")), Vector2(rx, ry), "Left", ACCENT)
	ry += 26 * u
	text("gamefont_tiny", "Dyed by a %s at an Armor & Clothing station, for %d Chemical." % [
			profession.capitalize(), 2], Vector2(rx, ry), "Left", DIM)
	ry += 22 * u
	var variables := _dye_variables(def)
	if variables.is_empty():
		text("gamefont_small", "This piece has no colors to dye.", Vector2(rx, ry), "Left", WARN)
		return
	var sw := 17 * u
	var per_row := maxi(8, int((right.size.x - 24 * u) / sw))
	for vi in variables.size():
		var v: Dictionary = variables[vi]
		var palette: PackedByteArray = v["palette"]
		var count := mini(palette.size() / 3, DYE_SWATCHES)
		var chosen := int(_dye_choice.get(str(v["variable"]), v["default"]))
		var ids: PackedStringArray = v.get("colors", PackedStringArray())
		var named := _dye_color(ids[chosen]) if chosen < ids.size() else {}
		text("gamefont_tiny", "Color %d%s" % [vi + 1, ("   " + str(named.get("name", ""))) if not named.is_empty() else ""],
				Vector2(rx, ry), "Left", TEXT)
		ry += 16 * u
		for i in count:
			var at := Rect2(rx + (i % per_row) * sw, ry + (i / per_row) * sw, sw - 2 * u, sw - 2 * u)
			if i == chosen:
				draw_rect(at.grow(1.5 * u), ui(ACCENT))
			draw_rect(at, Color8(palette[3 * i], palette[3 * i + 1], palette[3 * i + 2]))
			if _swatch_open(v, i):
				region(at, "swatch:%d:%d" % [vi, i])
			else:
				# Locked: its color's Dye Formula isn't known.
				draw_rect(at, ui(Color(0.02, 0.03, 0.05, 0.72)))
				draw_line(at.position + Vector2(3, 3) * u, at.end - Vector2(3, 3) * u, ui(DIM), maxf(1.0, u))
		ry += ceili(float(count) / per_row) * sw + 8 * u
	if not dyes.is_empty():
		var learned := dyes.filter(func(d: Dictionary) -> bool:
				return bool(d.get("known", false)) or blueprints.has(str(d.get("learned_id", "")))).size()
		text("gamefont_tiny", "%d of %d dye colors known; a crossed-out swatch needs its Dye Formula." % [
				learned, dyes.size()], Vector2(rx, ry), "Left", DIM)
	var can := station_kind in ["clothing", "general"]
	var by := right.end.y - 42 * u
	button(Rect2(rx, by, 150 * u, 30 * u), "Apply Dye", "dye:apply", false, true, can and not _dye_choice.is_empty())
	button(Rect2(rx + 158 * u, by, 130 * u, 30 * u), "Remove Dye", "dye:clear", false, false,
			can and not _dye_of(entry["inst"]).is_empty())
	if not can:
		text("gamefont_tiny", "Dye at an Armor & Clothing station", Vector2(rx + 300 * u, by + 8 * u), "Left", WARN)


# A companion template (a creature, or a droid chassis) from the book.
func _companion_template(id: String) -> Dictionary:
	return (book.get("companions", {}) as Dictionary).get(id, {})


func _item_name(item: Dictionary) -> String:
	var custom := str(item.get("custom_name", ""))
	if custom != "":
		return custom
	return str((_cat_by_id.get(str(item.get("def_id", "")), {}) as Dictionary).get("name", item.get("def_id", "?")))


func _pick_row(rect: Rect2, id: String, selected := false) -> void:
	var hot := _hover == id or selected
	draw_rect(rect, ui(Color(0.18, 0.22, 0.3, 0.55) if hot else Color(0.1, 0.13, 0.18, 0.4)))
	if id != "":
		region(rect, id)


# The Gene Lab (a Food & Chemical station): a Bio-Engineer engineers an egg
# from a DNA sample (A), another's toughness spliced in (B, optional).
func _paint_lab(body: Rect2) -> void:
	var samples: Array = spec.get("samples", [])
	var half := (body.size.x - 18 * u) * 0.5
	var x := body.position.x
	var y := body.position.y
	text("gamefont_small", "DNA samples %d/%d (Bio-Engineer %d)" % [samples.size(), MAX_SAMPLES, _prof_level("bio_engineer")],
			Vector2(x, y), "Left", TEXT)
	y += 26 * u
	# The case holds up to MAX_SAMPLES: as many rows as fit above the odds and
	# the button, the wheel scrolls.
	var list_top := y
	var shown := maxi(1, int((body.end.y - 104 * u - list_top) / (30 * u)))
	_lab_scroll = clampi(_lab_scroll, 0, maxi(0, samples.size() - shown))
	for i in mini(shown, samples.size() - _lab_scroll):
		var s: Dictionary = samples[_lab_scroll + i]
		var sid := int(s["id"])
		var tpl := _companion_template(str(s.get("template", "")))
		var rect := Rect2(x, y, half, 28 * u)
		var tag := " [A]" if sid == _sample_a else (" [B]" if sid == _sample_b else "")
		_pick_row(rect, "sample:%d" % sid, tag != "")
		text("gamefont_tiny", "%s  Q%d%s" % [str(tpl.get("name", s.get("template", ""))), roundi(float(s.get("quality", 0.0)) * 100), tag],
				Vector2(rect.position.x + 8 * u, y + 7 * u), "Left", ACCENT if tag != "" else TEXT)
		y += 30 * u
	if samples.is_empty():
		text("gamefont_tiny", "Sample creatures with your kit's Sample DNA.", Vector2(x + 8 * u, y + 6 * u), "Left", DIM)
	elif samples.size() > shown:
		scrollbar(Rect2(x + half + 5 * u, list_top, 8 * u, shown * 30 * u - 2 * u), "_lab_scroll", shown, samples.size())
	var by := body.end.y - 34 * u
	button(Rect2(x, by, 150 * u, 28 * u), "Engineer egg", "egg", false, false, _sample_a >= 0)
	text("gamefont_tiny", "Click a sample for A, another for B (optional: splices in its toughness).",
			Vector2(x, by - 20 * u), "Left", DIM, 0.85)
	# The egg's odds from the samples picked (docs/COMPANIONS.md, 2 and 4): the
	# better the samples, the better its grade and the more Enhancement Slots.
	if _sample_a >= 0:
		var bio: PackedStringArray = perks.get("bio_engineer", PackedStringArray())
		var odds := SwbfoCharacterStore.preview_egg(_sample_quality(_sample_a), _sample_quality(_sample_b),
				_prof_level("bio_engineer"), bio.has("bio_perk_splicer"), bio.has("bio_perk_master"))
		var ox := x
		for g in 4:
			var key: String = ["flawed", "standard", "fine", "exceptional"][g]
			var part := "%s %s%%" % [ItemGrade.NAMES[g], _odds_pct(float(odds[key]))]
			text("gamefont_tiny", part, Vector2(ox, by - 62 * u), "Left", ItemGrade.COLORS[g])
			ox += art.text_width("gamefont_tiny", part, u) + 10 * u
		text("gamefont_tiny", socket_odds_text(odds.get("socket_odds", PackedFloat64Array()), "Enhancement Slots"),
				Vector2(x, by - 42 * u), "Left", TEXT)
	# The eggs carried, each hatched here (admin report 250): the datapad
	# Lab's request, so its rules (Creature Handler, a free datapad slot,
	# Breeder) are the server's either way.
	x += half + 18 * u
	y = body.position.y
	text("gamefont_small", "Eggs you carry", Vector2(x, y), "Left", TEXT)
	y += 26 * u
	var eggs := _lab_eggs()
	for item: Dictionary in eggs:
		var rect := Rect2(x, y, half, 28 * u)
		_pick_row(rect, "")
		text("gamefont_tiny", _item_name(item), Vector2(x + 8 * u, y + 7 * u), "Left", TEXT)
		button(Rect2(rect.end.x - 86 * u, y + 2 * u, 80 * u, 24 * u), "Hatch", "lab_hatch:%d" % int(item["id"]))
		y += 30 * u
		if y > body.end.y - 60 * u:
			break
	if eggs.is_empty():
		text("gamefont_tiny", "None yet.", Vector2(x + 8 * u, y + 6 * u), "Left", DIM)
	text("gamefont_tiny", "A Creature Handler hatches them here, or from the datapad's Lab.", Vector2(x, body.end.y - 26 * u), "Left", DIM, 0.9)


# The eggs carried, for the Gene Lab's list: Bio-Engineered ones and the
# catalog's own (UseLabel = Hatch, Yarsa's), as the datapad's Lab lists them.
func _lab_eggs() -> Array:
	var out: Array = []
	for item: Dictionary in inventory:
		var def_id := str(item.get("def_id", ""))
		if def_id == "bio_creature_egg" or str((_cat_by_id.get(def_id, {}) as Dictionary).get("use_label", "")) == "Hatch":
			out.append(item)
	return out


# A DNA sample's quality, by its id (-1: none picked).
func _sample_quality(sid: int) -> float:
	for s: Dictionary in spec.get("samples", []):
		if int(s.get("id", 0)) == sid:
			return float(s.get("quality", 0.0))
	return -1.0


# A percentage for odds: whole, or to a tenth under 10 ("1.4").
static func _odds_pct(p: float) -> String:
	return "%d" % roundi(p * 100.0) if p >= 0.095 else "%.1f" % (p * 100.0)


# A droid item's companion record, split: [id, template, name, origin,
# grade, health, damage, speed, colors, modules, mount, tactical, extra_bay, hardened].
func _droid_record(item: Dictionary) -> PackedStringArray:
	var parsed: Variant = JSON.parse_string(str(item.get("color_json", "")))
	if not parsed is Dictionary:
		return PackedStringArray()
	return str((parsed as Dictionary).get("companion", "")).split("|")


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseMotion:
		_mouse = (event as InputEventMouseMotion).position
		if _hover.begins_with("sch:"):
			queue_redraw()  # (its tooltip follows the cursor)
	# Salvage's question open: only its buttons (a left click; anywhere off
	# it cancels), no scrolling under it.
	if (_salvage_ask_id != 0 or _junk_ask) and event is InputEventMouseButton \
			and (event as InputEventMouseButton).button_index != MOUSE_BUTTON_LEFT:
		accept_event()
		return
	# The wheel scrolls the tab's list.
	if event is InputEventMouseButton and event.pressed \
			and (event as InputEventMouseButton).button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
		var step := -1 if (event as InputEventMouseButton).button_index == MOUSE_BUTTON_WHEEL_UP else 1
		match _tab:
			"workbench":
				if _picking >= 0:
					_pick_scroll = maxi(0, _pick_scroll + step)
				elif _recipe_rect.has_point((event as InputEventMouseButton).position):
					_slot_scroll = maxi(0, _slot_scroll + step)
				else:
					_sch_scroll = maxi(0, _sch_scroll + step)
			"vault":
				_vault_scroll = maxi(0, _vault_scroll + step)
			"salvage":
				_salvage_scroll = maxi(0, _salvage_scroll + step)
			"dye":
				_dye_scroll = maxi(0, _dye_scroll + step)
			"lab":
				_lab_scroll = maxi(0, _lab_scroll + step)
		queue_redraw()
		accept_event()
		return
	super._gui_input(event)


func _on_click(id: String, _at: Vector2) -> void:
	if id == "close":
		_salvage_ask_id = 0
		_junk_ask = false
		closed.emit()
	elif id.begins_with("tab:"):
		_salvage_ask_id = 0
		_junk_ask = false
		if id == "tab:inventory":
			inventory_requested.emit()
			return
		_tab = id.substr(4)
		_picking = -1
	elif id.begins_with("pfilter:"):
		_prof_filter = id.substr(8)
		_group = ""
		_sch_scroll = 0
	elif id.begins_with("gpick:"):
		# A type chip: weapon type, armor class, or any other group ("" all).
		_group = id.substr(6)
		_sch_scroll = 0
		var picked := _filtered_schematics()
		if not picked.is_empty() and not picked.any(func(s: Dictionary) -> bool:
				return str(s.get("id", "")) == _selected_schematic):
			_select_schematic(str(picked[0].get("id", "")))
	elif id.begins_with("group:"):
		var groups: Array = [""] + _groups()
		var at := groups.find(_group)
		_group = groups[(at + int(id.substr(6)) + groups.size()) % groups.size()]
		_sch_scroll = 0
	elif id.begins_with("mark:"):
		var sch := _current_schematic()
		var top := _prof_top_mark(str(sch.get("profession", "")))
		_mark = clampi(_current_mark(sch) + int(id.substr(5)), 0, top)
		_auto_fill("best_stat")
	elif id.begins_with("dyeitem:"):
		_dye_item = int(id.substr(8))
		_dye_choice = _dye_of(_dye_entry().get("inst", {}))
	elif id.begins_with("swatch:"):
		var parts := id.split(":")
		var variables := _dye_variables(_dye_entry().get("def", {}))
		if int(parts[1]) < variables.size() and _swatch_open(variables[int(parts[1])], int(parts[2])):
			_dye_choice[str((variables[int(parts[1])] as Dictionary)["variable"])] = int(parts[2])
	elif id == "dye:apply" or id == "dye:clear":
		var pairs := PackedStringArray()
		if id == "dye:apply":
			for variable: String in _dye_choice:
				pairs.append("%s=%d" % [variable, int(_dye_choice[variable])])
		else:
			_dye_choice.clear()
		dye_requested.emit(_dye_item, "&".join(pairs))
	elif id.begins_with("pin:"):
		var sid := id.substr(4)
		_pinned[sid] = not bool(_pinned.get(sid, false))
	elif id.begins_with("sch:"):
		_select_schematic(id.substr(4))
	elif id.begins_with("fill:"):
		_auto_fill(id.substr(5))
	elif id.begins_with("cslot:"):
		var idx := int(id.substr(6))
		_picking = -1 if _picking == idx else idx
		_pick_scroll = 0
	elif id == "pick:cancel":
		_picking = -1
	elif id == "pick:none":
		pass
	elif id.begins_with("pick:"):
		if _picking >= 0 and _picking < _slot_resources.size():
			_slot_resources[_picking] = id.substr(5)
		_picking = -1
	elif id.begins_with("eslot:"):
		# The next of what can go in it: nothing, a refitted droid's own
		# modules, then the module items carried (none already in another slot).
		var ei := int(id.substr(6))
		var choices: Array = [0]
		var record := _droid_record_of(_refit)
		if record.size() > 9:
			for m: String in record[9].split(",", false):
				choices.append(m)
		for entry: Dictionary in _enhancement_items():
			choices.append(int((entry["inst"] as Dictionary).get("id", 0)))
		var others: Array = _slot_enhancements.duplicate()
		others.remove_at(ei)
		choices = choices.filter(func(c: Variant) -> bool:
			return (c is int and int(c) == 0) or not others.any(func(o: Variant) -> bool: return typeof(o) == typeof(c) and o == c))
		var cur := -1
		for k in choices.size():
			if typeof(choices[k]) == typeof(_slot_enhancements[ei]) and choices[k] == _slot_enhancements[ei]:
				cur = k
		_slot_enhancements[ei] = choices[(cur + 1) % choices.size()]
	elif id == "refitpick":
		# New droid, then each carried droid of its chassis in turn.
		var ids: Array = [0]
		for item: Dictionary in _refittable(_current_schematic()):
			ids.append(int(item.get("id", 0)))
		_choose_refit(ids[(ids.find(_refit) + 1) % ids.size()])
	elif id == "exp:-10":
		_exp_quality_pct = clampi(_exp_quality_pct - 10, 0, 100)
	elif id == "exp:+10":
		_exp_quality_pct = clampi(_exp_quality_pct + 10, 0, 100)
	elif id == "save_preset":
		var sch := _current_schematic()
		if not sch.is_empty():
			var pname := "%s Preset" % str(sch.get("name", "Craft"))
			# Its modules (by kind) and Mk too: a factory's run takes them (docs/HOUSING.md, H7).
			var edefs := PackedStringArray()
			for eid in _slot_enhancements:
				for inst: Dictionary in inventory:
					if eid is int and int(eid) != 0 and int(inst.get("id", 0)) == int(eid):
						edefs.append(str(inst.get("def_id", "")))
			preset_saved.emit(pname, str(sch["id"]), PackedStringArray(_slot_resources), edefs, _exp_quality_pct, _mark)
	elif id.begins_with("load_preset:"):
		var pi := int(id.substr(12))
		if pi >= 0 and pi < presets.size():
			var pr: Dictionary = presets[pi]
			_select_schematic(str(pr.get("schematic_id", "")))
			var rids: PackedStringArray = pr.get("resource_ids", PackedStringArray())
			for i in mini(rids.size(), _slot_resources.size()):
				_slot_resources[i] = rids[i]
			_exp_quality_pct = int(pr.get("exp_quality_pct", 0))
			_mark = int(pr.get("mark", -1))
			# Its modules: one of each kind it names from what we hold, if we hold it.
			var used := {}
			var edefs: PackedStringArray = pr.get("enhancement_defs", PackedStringArray())
			for ei in mini(edefs.size(), _slot_enhancements.size()):
				for entry: Dictionary in _enhancement_items():
					var inst: Dictionary = entry["inst"]
					if str(inst.get("def_id", "")) == edefs[ei] and not used.has(int(inst["id"])):
						_slot_enhancements[ei] = int(inst["id"])
						used[int(inst["id"])] = true
						break
	elif id.begins_with("del_preset:"):
		preset_deleted.emit(id.substr(11))
	elif id.begins_with("craft:"):
		var sch := _current_schematic()
		if not sch.is_empty() and _is_droid(sch) and _refit != 0:
			# Refit: the modules it's to have, its own kept and the items fitted.
			var modules := PackedStringArray()
			for v: Variant in _slot_enhancements:
				if v is String:
					modules.append(str(v))
				elif int(v) > 0:
					for inst: Dictionary in inventory:
						if int(inst.get("id", 0)) == int(v):
							modules.append(str(inst.get("def_id", "")))
			specialist_requested.emit(REFIT, "", 0, _refit, ",".join(modules))
		elif not sch.is_empty():
			var eids := PackedInt64Array()
			for eid in _slot_enhancements:
				if eid is int and int(eid) > 0:
					eids.append(int(eid))
			craft_requested.emit(str(sch["id"]), PackedStringArray(_slot_resources), eids,
					_exp_quality_pct, 1 if _is_droid(sch) else int(id.substr(6)), _current_mark(sch))
			if _is_droid(sch):
				_clear_enhancements()
	elif id.begins_with("vcat:"):
		_vault_cat = id.substr(5)
		_vault_scroll = 0
	elif id.begins_with("vsort:"):
		_vault_sort = id.substr(6)
	elif id.begins_with("ssort:"):
		salvage_sort = ItemSort.on_click(salvage_sort, id.substr(6))
	elif id.begins_with("salvage:"):
		# A blue or better item asks first (report 328); others go.
		var sid := int(id.substr(8))
		var sinst: Dictionary = {}
		for inst: Dictionary in inventory:
			if int(inst.get("id", 0)) == sid:
				sinst = inst
				break
		if ItemGrade.salvage_asks(_cat_by_id.get(str(sinst.get("def_id", "")), {}), sinst):
			_salvage_ask_id = sid
		else:
			item_salvaged.emit(sid)
	elif id == "salvage_ask:yes":
		var ask_id := _salvage_ask_id
		_salvage_ask_id = 0
		if ask_id > 0:
			item_salvaged.emit(ask_id)
	elif id == "salvage_ask:cancel":
		_salvage_ask_id = 0
	elif id == "salvage_junk":
		_salvage_ask_id = 0
		_junk_ask = not junk_items().is_empty()
	elif id == "junk_ask:yes":
		var ids := _junk_ask_ids
		_junk_ask = false
		_junk_ask_ids = PackedInt64Array()
		if not ids.is_empty():
			junk_salvaged.emit(ids)
	elif id == "junk_ask:cancel":
		_junk_ask = false
	elif id.begins_with("sample:"):
		var sid := int(id.substr(7))
		if _sample_a == sid:
			_sample_a = -1
		elif _sample_b == sid:
			_sample_b = -1
		elif _sample_a < 0:
			_sample_a = sid
		else:
			_sample_b = sid
	elif id == "egg":
		specialist_requested.emit(ENGINEER_EGG, "", _sample_a, maxi(0, _sample_b), "")
		_sample_a = -1
		_sample_b = -1
	elif id.begins_with("lab_hatch:"):
		specialist_requested.emit(HATCH_EGG, "", 0, int(id.substr(10)), "")
	queue_redraw()
