# Quartermaster screen in Battlefront II's style, a faction's (its requisitions:
# blueprints, looks and the ship chassis for Faction Points, everything else
# for credits) or a town's (or guild's, for credits): its blueprints, the
# finished gear they teach (Standard, at the buyer's Mk, always for credits:
# docs/CRAFTING.md, Finished gear) and its other wares. Category tabs, then filters (gear or
# blueprints, a weapon's type or an armor's class, hide what's locked, sort),
# and a search by name. Listed from the lowest standing up by default. Compare
# stats with what's equipped via ItemTooltip, and buy.
extends "res://ui/bf2_screen.gd"

const ItemTooltip = preload("res://ui/item_tooltip.gd")
const ItemGrade = preload("res://ui/item_grade.gd")

signal item_bought(def_id: String, use_fp: bool)
signal fp_donated(amount: int)  # Faction Points given for standing (ServiceRequest donate_faction_points)
signal closed
signal pvp_requested(flag: bool)  # Flag (ServiceRequest pvp_flag) or Unflag (pvp_unflag) here

const FP_STEP := 100  # given in hundreds, 100 FP for 100 standing (net::fp_donation_step)

# What a ware is (a blueprint by the item it teaches), named as the
# inventory's tabs are. Only those a quartermaster stocks are shown.
const CATEGORIES := [
	["all", "All"],
	["weapon", "Weapons"],
	["armor", "Armor"],
	["deflector_shield", "Shields"],
	["clothing", "Clothing"],
	["bodysuit", "Bodysuits"],
	["vehicle", "Mounts"],
	["ship", "Ships"],
	["jewelry", "Jewelry"],
	["instrument", "Instruments"],
	["sabacc_card", "Sabacc"],
	["decor", "Decor"],
	["dye", "Dyes"],
	["misc", "Other"],
]
const TOWN_CATEGORIES := CATEGORIES  # (a city quartermaster's: the same tabs)
# A tab's second filter: a weapon's type (its profession, item_tooltip.gd's
# WEAPON_TYPES), an armor's class.
const SUBFILTERS := {
	"weapon": [["pistols", "Pistols"], ["carbines", "Carbines"], ["rifles", "Rifles"],
			["heavy", "Heavy"], ["melee", "Melee"], ["thrown", "Grenades"]],
	"armor": [["light", "Light"], ["medium", "Medium"], ["heavy", "Heavy"]],
}
const WEAPON_SUB := {"Pistols": "pistols", "Carbines": "carbines", "Rifles": "rifles",
		"Heavy Weapons": "heavy", "Melee": "melee"}
const FORMS := [["all", "Both"], ["gear", "Gear"], ["blueprint", "Blueprints"]]
const SORTS := [["standing", "Standing"], ["name", "Name"], ["price", "Price"]]

const REP_THRESHOLDS := [
	["Hated", -42000],
	["Unfriendly", -3000],
	["Neutral", 0],
	["Friendly", 3000],
	["Honored", 9000],
	["Revered", 21000],
	["Exalted", 42000],
]

var title := "Quartermaster"
var faction := "neutral"
# A city quartermaster's town (its id, "anchorhead"; a guild's, "group:<id>";
# empty: a faction's): it sells that town's wares for credits, each at a
# standing with the town.
var town := ""
var town_name := ""
var known: PackedStringArray = []  # schematics learned (a blueprint all known is "Learned")
var professions: Array = []        # SwbfoClient.get_professions(): the Mk finished gear is sold at
var faction_points := 0
var credits := 0
var gm := false  # a Game Master (docs/GM.md): anything here, for nothing
# Your PvP flag (docs/CITY_BATTLES.md; the status's): {side, kind, unflag_in}.
# A faction's quartermaster flags you for its side.
var pvp: Dictionary = {}
var reputation: Dictionary = {}    # faction_id -> int rep
var catalog: Array = []          # from SwbfoCharacterStore.get_catalog()
var inventory: Array = []        # owned items
var active_loadout: Dictionary = {}
var store: Object = null
var feedback := ""

var _category := "all"
var _form := "all"       # FORMS
var _sub := ""           # SUBFILTERS of the tab ("": any)
var _hide_locked := false
var _sort := "standing"  # SORTS
var _scroll := 0
var _rows_visible := 9
var _hover_def: Dictionary = {}
var _mouse_pos := Vector2.ZERO
var _filtered: Array = []
var _wares: Array = []           # this quartermaster's (_build_wares), each a catalog entry and its "_" keys
var _wares_key := ""             # what they were built for
var _by_id: Dictionary = {}      # catalog id -> entry
var _by_id_n := -1
var _donate := FP_STEP           # Faction Points the Give button gives
var _search_edit: LineEdit       # filters the list by name as it's typed


func _init(shared_art: RefCounted = null) -> void:
	super(shared_art)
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


# Opened at a quartermaster: its first tab, no filters, the list at the top.
func reset_view() -> void:
	_category = "all"
	_form = "all"
	_sub = ""
	_scroll = 0
	feedback = ""
	if _search_edit != null:
		_search_edit.text = ""
		_search_edit.release_focus()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseMotion:
		_mouse_pos = event.position
	elif event is InputEventMouseButton and event.pressed:
		if event.button_index == MOUSE_BUTTON_WHEEL_UP:
			_scroll = maxi(0, _scroll - 1)
			queue_redraw()
			accept_event()
			return
		elif event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			_scroll = mini(maxi(0, _filtered.size() - _rows_visible), _scroll + 1)
			queue_redraw()
			accept_event()
			return
	super._gui_input(event)


# A token quartermaster (docs/DUNGEONS.md, E5: town "tokens:<id>"): its wares
# cost heroic tokens (and credits), at no standing.
func _tokens() -> bool:
	return town.begins_with("tokens:")


# A ware's token price as the row says it ("2 Axkva Min, 2 Mos Espa"), and
# whether `held` (def id: count) covers it.
func _token_price(w: Dictionary, held: Dictionary) -> Array:
	var parts: PackedStringArray = []
	var ok := true
	for t: Dictionary in w.get("cost_tokens", []):
		parts.append("%d %s" % [int(t.get("count", 0)), str(t.get("name", "")).trim_suffix(" Token of Heroism")])
		ok = ok and int(held.get(str(t.get("id", "")), 0)) >= int(t.get("count", 0))
	return [", ".join(parts), ok]


func _def(id: String) -> Dictionary:
	if _by_id_n != catalog.size():
		_by_id.clear()
		for d: Dictionary in catalog:
			_by_id[str(d.get("id", ""))] = d
		_by_id_n = catalog.size()
	return _by_id.get(id, {})


# What a faction quartermaster sells, neutral or its side's: for Faction Points,
# or a ware of its own for credits (Quartermaster = yes: a war faction's Sabacc
# emblems, the flight jacket; the owner, 2026-12-28).
func _on_sale(def: Dictionary) -> bool:
	if int(def.get("cost_fp", 0)) <= 0 and not bool(def.get("quartermaster_ware", false)):
		return false
	var df := str(def.get("faction", "neutral"))
	return df == "neutral" or faction == "neutral" or df == faction


# The blueprint whose quartermaster sells this finished ({}: none).
func _gear_blueprint(def: Dictionary) -> Dictionary:
	var bp_id := str(def.get("sold_with_blueprint", ""))
	return {} if bp_id == "" else _def(bp_id)


# Whether this quartermaster sells finished gear its blueprint `bp` teaches.
func _sells_gear_of(bp: Dictionary) -> bool:
	if bp.is_empty():
		return false
	if town != "":
		return str(bp.get("town", "")) == town
	var bf := str(bp.get("faction", "neutral"))
	return str(bp.get("town", "")) == "" and bf != "neutral" and (faction == "neutral" or bf == faction)


# What this city quartermaster sells: its town's blueprints and other wares,
# the Sabacc cards and the like it offers (at the offer's standing and price),
# and the finished gear its blueprints teach.
func _town_wares() -> Array:
	var out: Array = []
	for def: Dictionary in catalog:
		if str(def.get("town", "")) == town:
			out.append(def)
			continue
		if _sells_gear_of(_gear_blueprint(def)):
			out.append(def)
			continue
		for offer: Dictionary in def.get("offers", []):
			if str(offer.get("town", "")) == town:
				var sold := def.duplicate()
				sold.merge(offer, true)
				out.append(sold)
				break
	return out


# A faction quartermaster's: what it sells (_on_sale), and the finished gear
# of its blueprints.
func _faction_wares() -> Array:
	var out: Array = []
	for def: Dictionary in catalog:
		if _on_sale(def) or _sells_gear_of(_gear_blueprint(def)):
			out.append(def)
	return out


# This quartermaster's wares, each with what the list needs: _cat (its
# CATEGORIES id), _sub (its SUBFILTERS id), _form (gear, blueprint, other),
# _rep and _rank (the standing it needs), _cost and _fp (its price), _mark and
# _name (finished gear's, at the buyer's Mk), _group (a blueprint and the gear
# it teaches sort together). Rebuilt when the quartermaster, the catalog or
# the professions (so the Mk) change.
func _build_wares() -> void:
	var key := "%s|%s|%d|%s" % [town, faction, catalog.size(), str(professions)]
	if key == _wares_key:
		return
	_wares_key = key
	_wares.clear()
	for def: Dictionary in (_town_wares() if town != "" else _faction_wares()):
		var w := def.duplicate()
		var teaches := str(def.get("teaches", "")).split(",", false)
		var bp := _gear_blueprint(def)
		var gear := _sells_gear_of(bp)
		var shown := def  # (a blueprint's: the item it teaches)
		if teaches.size() > 0 and not teaches[0].begins_with("dye:"):
			shown = _taught_def(teaches)
		w["_cat"] = _ware_category_of(def)
		w["_sub"] = _subfilter_of(shown)
		w["_form"] = "gear" if gear else "blueprint" if teaches.size() > 0 else "other"
		w["_name"] = str(def.get("name", def.get("id", "")))
		w["_mark"] = 0
		if gear:
			w["_rep"] = int(bp.get("required_rep", 0))
			w["_rank"] = str(bp.get("required_rank", "Neutral"))
			var offer: Dictionary = store.quartermaster_gear(str(def["id"]), professions) \
					if store != null and store.has_method("quartermaster_gear") else {}
			w["_mark"] = int(offer.get("mark", 0))
			w["_cost"] = int(offer.get("cost", 0))
			w["_fp"] = bool(offer.get("fp", false))  # (credits at every quartermaster)
			w["_name"] = str(offer.get("name", w["_name"]))
			w["_group"] = str(bp.get("name", "")).trim_prefix("Blueprint: ")
		else:
			w["_rep"] = int(def.get("required_rep", 0))
			w["_rank"] = str(def.get("required_rank", "Neutral"))
			# A faction's for Faction Points, but its own wares for credits alone.
			w["_fp"] = town == "" and not bool(def.get("quartermaster_ware", false))
			w["_cost"] = int(def.get("cost_fp", 0)) if w["_fp"] else int(def.get("cost_credits", 0))
			# Credits as well as the points (a faction chassis: docs/SHIPS.md Part 1).
			w["_cr"] = int(def.get("cost_credits", 0)) if w["_fp"] else 0
			w["_group"] = str(w["_name"]).trim_prefix("Blueprint: ")
			if _tokens():
				w["_rep"] = 0
				w["_rank"] = ""
				w["_group"] = ""
		_wares.append(w)


# A city ware's CATEGORIES id (kept for the tests' name): a blueprint's is
# the item it teaches'.
func _ware_category(def: Dictionary) -> String:
	return _ware_category_of(def)


func _ware_category_of(def: Dictionary) -> String:
	if str(def.get("teaches", "")).begins_with("dye:"):
		return "dye"  # a Dye Formula (docs/CRAFTING.md, Dyes)
	var teaches := str(def.get("teaches", "")).split(",", false)
	var kind := str((_taught_def(teaches) if teaches.size() > 0 else def).get("kind", ""))
	if kind == "ship_chassis" or kind == "ship_part":
		return "ship"
	if kind == "sabacc_emblem":
		return "sabacc_card"  # (a Sabacc emblem, with the cards: docs/SABACC.md, Emblems)
	for cat: Array in CATEGORIES:
		if cat[0] == kind and kind != "all":
			return kind
	return "misc"


# An item's SUBFILTERS id: a weapon's type, an armor's class ("" for none).
func _subfilter_of(def: Dictionary) -> String:
	match str(def.get("kind", "")):
		"weapon":
			var pair: Array = ItemTooltip.WEAPON_TYPES.get(str(def.get("archetype", "")), ["", ""])
			return WEAPON_SUB.get(str(pair[1]), "thrown")
		"armor":
			return str(def.get("armor_class", ""))
	return ""


# The wares the tabs, filters and search leave, sorted: by standing (the
# default; then by kind, a blueprint just ahead of the gear it teaches), by
# name or by price.
func _filter_wares(cur_rep: int) -> Array:
	var needle := _search_edit.text.strip_edges().to_lower() if _search_edit != null else ""
	var out: Array = []
	for w: Dictionary in _wares:
		if _category != "all" and w["_cat"] != _category:
			continue
		if _form != "all" and w["_form"] != _form and not (_form == "gear" and w["_form"] == "other"):
			continue
		if _sub != "" and w["_sub"] != _sub:
			continue
		if _hide_locked and not gm and cur_rep < int(w["_rep"]):
			continue
		if needle != "" and not str(w["_name"]).to_lower().contains(needle):
			continue
		out.append(w)
	var cat_index := {}
	for i in CATEGORIES.size():
		cat_index[CATEGORIES[i][0]] = i
	out.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		match _sort:
			"name":
				if a["_name"] != b["_name"]:
					return str(a["_name"]).naturalnocasecmp_to(str(b["_name"])) < 0
			"price":
				if a["_cost"] != b["_cost"]:
					return int(a["_cost"]) < int(b["_cost"])
		if a["_rep"] != b["_rep"]:
			return int(a["_rep"]) < int(b["_rep"])
		if a["_cat"] != b["_cat"]:
			return int(cat_index.get(a["_cat"], 99)) < int(cat_index.get(b["_cat"], 99))
		if a["_group"] != b["_group"]:
			return str(a["_group"]).naturalnocasecmp_to(str(b["_group"])) < 0
		if a["_form"] != b["_form"]:
			return a["_form"] == "blueprint"
		return str(a["_name"]).naturalnocasecmp_to(str(b["_name"])) < 0)
	return out


func _rep_info(fac: String) -> Dictionary:
	var val := int(reputation.get(fac.to_lower(), 0))
	var idx := 0
	for i in REP_THRESHOLDS.size():
		if val >= int(REP_THRESHOLDS[i][1]):
			idx = i
	var tier_name := str(REP_THRESHOLDS[idx][0])
	var floor_v := int(REP_THRESHOLDS[idx][1])
	var next_v := int(REP_THRESHOLDS[idx + 1][1]) if idx + 1 < REP_THRESHOLDS.size() else 42000
	var next_name := str(REP_THRESHOLDS[idx + 1][0]) if idx + 1 < REP_THRESHOLDS.size() else "Max"
	var frac := 1.0 if idx + 1 >= REP_THRESHOLDS.size() else clampf(float(val - floor_v) / maxf(1.0, float(next_v - floor_v)), 0.0, 1.0)
	return {"val": val, "tier": tier_name, "next_v": next_v, "next_name": next_name, "frac": frac}


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := centered(780, 540, Vector2(0, 22))
	text("gamefont_large", title, Vector2(size.x * 0.5, box.position.y - 42 * u), "Center", ACCENT)
	frame(box)
	_build_wares()
	var x := box.position.x + 18 * u
	var y := box.position.y + 14 * u
	var rinfo: Dictionary
	# Close is at the header's top right; the credits, Faction Points and their
	# giver sit left of it (bug report 93: that frees the tab row for Dyes).
	var close_rect := Rect2(box.end.x - 110 * u, y - 6 * u, 92 * u, 28 * u)
	var head_right := close_rect.position.x - 8 * u
	if _tokens():
		rinfo = {"val": 0, "tier": "", "next_v": 0, "next_name": "", "frac": 0.0}
		text("gamefont_medium", town_name, Vector2(x, y), "Left", TEXT)
		text("gamefont_medium", "%d Cr" % credits, Vector2(head_right, y), "Right", ACCENT)
	elif town != "":
		rinfo = _rep_info(town if town.begins_with("group:") else "town:" + town)  # (a guild faction's: its key)
		var purse := "%d Cr   |   %d FP" % [credits, faction_points]
		var purse_right := _paint_donate(head_right, y) - 10 * u
		# The town's name gives way (shortened) to the purse beside it.
		var standing := "   [%s: %d]" % [rinfo["tier"], int(rinfo["val"])]
		var name_room: float = purse_right - art.text_width("gamefont_medium", purse, u) - 14 * u - x \
				- art.text_width("gamefont_medium", standing, u)
		text("gamefont_medium", fit_text("gamefont_medium", town_name, name_room) + standing, Vector2(x, y), "Left", TEXT)
		text("gamefont_medium", purse, Vector2(purse_right, y), "Right", ACCENT)
	else:
		rinfo = _rep_info(faction)
		text("gamefont_medium", "Faction: %s   [%s: %d]" % [faction.capitalize(), rinfo["tier"], int(rinfo["val"])],
				Vector2(x, y), "Left", TEXT)
		if faction == "neutral":
			text("gamefont_medium", "%d FP   |   Requisitions" % faction_points,
					Vector2(head_right, y), "Right", ACCENT)
		else:
			text("gamefont_medium", "%d FP" % faction_points, Vector2(_paint_donate(head_right, y) - 10 * u, y),
					"Right", ACCENT)
	y += 24 * u
	if _tokens():
		y += 10 * u
		text("gamefont_tiny", "Each heroic pays its Token of Heroism once a run. Tokens and what they buy are No Trade.",
				Vector2(x, y), "Left", DIM)
	else:
		var rep_bar := Rect2(x, y, box.size.x - 36 * u, 6 * u)
		draw_rect(rep_bar, ui(Color(0.08, 0.1, 0.14, 0.9)))
		draw_rect(Rect2(rep_bar.position, Vector2(rep_bar.size.x * float(rinfo["frac"]), rep_bar.size.y)), ui(Color(0.35, 0.78, 0.98, 0.9)))
		y += 10 * u
		var earn := "The town's quests and mission terminals raise your standing, as do Faction Points given here." \
				if town != "" else "Battles and missions for your side raise your standing."
		text("gamefont_tiny", fit_text("gamefont_tiny", "Next: %s at %d.  %s  Gear is Standard, at the Mk your level allows." % [
				rinfo["next_name"], int(rinfo["next_v"]), earn], box.size.x - 36 * u), Vector2(x, y), "Left", DIM)
	y += 16 * u
	button(close_rect, "Close", "close", false, true)
	var has_pvp := town == "" and PVP_SIDES.has(faction)
	if has_pvp:
		_paint_pvp(Rect2(box.end.x - 148 * u, y, 130 * u, 28 * u))

	# Tabs: only categories this quartermaster stocks; a chosen one it doesn't
	# falls back to All.
	var shown_cats: Array = []
	for cat: Array in CATEGORIES:
		if cat[0] == "all" or _wares.any(func(w: Dictionary) -> bool: return w["_cat"] == cat[0]):
			shown_cats.append(cat)
	if not shown_cats.any(func(c: Array) -> bool: return c[0] == _category):
		_category = "all"
	var cx := x
	# One row if they fit before the PvP flag, the tabs narrowed (to 70%) if
	# need be; else as many to a row as fit, the rest on the next.
	var tabs_limit := box.end.x - (156 if has_pvp else 18) * u
	var tabs_w := 0.0
	for cat: Array in shown_cats:
		tabs_w += (96.0 if cat[0] != "instrument" else 112.0) * u + 8 * u
	tabs_w -= 8 * u
	var tab_scale := 1.0
	if x + tabs_w > tabs_limit:
		var fixed := 8 * u * (shown_cats.size() - 1)
		tab_scale = maxf(0.7, (tabs_limit - x - fixed) / maxf(1.0, tabs_w - fixed))
	for cat: Array in shown_cats:
		var bw := (96.0 if cat[0] != "instrument" else 112.0) * u * tab_scale
		if cx + bw > tabs_limit + 0.5 and cx > x:
			cx = x
			y += 32 * u
		button(Rect2(cx, y, bw, 28 * u), cat[1], "cat:" + cat[0], _category == cat[0])
		cx += bw + 8 * u
	y += 34 * u

	# Filters: gear or blueprints (where the tab has both), and the tab's own
	# (a weapon's type, an armor's class: those stocked); a row only if any.
	var in_tab := _wares.filter(func(w: Dictionary) -> bool: return _category == "all" or w["_cat"] == _category)
	cx = x
	var fh := 24.0 * u
	var has_gear := in_tab.any(func(w: Dictionary) -> bool: return w["_form"] != "blueprint")
	var has_bp := in_tab.any(func(w: Dictionary) -> bool: return w["_form"] == "blueprint")
	if not (has_gear and has_bp):
		_form = "all"
	else:
		for f: Array in FORMS:
			var bw := (96.0 if f[0] == "blueprint" else 64.0) * u
			button(Rect2(cx, y, bw, fh), f[1], "form:" + f[0], _form == f[0])
			cx += bw + 4 * u
		cx += 14 * u
	var subs: Array = []
	for s: Array in SUBFILTERS.get(_category, []):
		if in_tab.any(func(w: Dictionary) -> bool: return w["_sub"] == s[0]):
			subs.append(s)
	if not subs.any(func(s: Array) -> bool: return s[0] == _sub):
		_sub = ""
	if subs.size() > 1:
		for s: Array in subs:
			var bw := 72.0 * u
			button(Rect2(cx, y, bw, fh), s[1], "sub:" + s[0], _sub == s[0])
			cx += bw + 4 * u
	if cx > x:
		y += fh + 6 * u
	# Then the search, how many it leaves, Hide Locked and the sorts.
	var rx := box.end.x - 18 * u
	for s_i in range(SORTS.size() - 1, -1, -1):
		var s: Array = SORTS[s_i]
		var bw := 104.0 * u if s[0] == "standing" else 64.0 * u
		rx -= bw
		button(Rect2(rx, y, bw, fh), "Sort: " + s[1] if s[0] == "standing" else s[1], "sort:" + s[0], _sort == s[0])
		rx -= 4 * u
	var hl_w := 108.0 * u
	rx -= hl_w + 8 * u
	button(Rect2(rx, y, hl_w, fh), "Hide Locked", "locked", _hide_locked)
	_search_edit.visible = true
	_search_edit.position = Vector2(x, y)
	_search_edit.size = Vector2(280 * u, 24 * u)
	var search_font: Font = art.godot_font("gamefont_small") if art != null else null
	if search_font != null:
		if not _search_edit.has_theme_font_override("font"):
			_search_edit.add_theme_font_override("font", search_font)
		_search_edit.add_theme_font_size_override("font_size", roundi(art.line_height("gamefont_small", u)))
	else:
		_search_edit.add_theme_font_size_override("font_size", roundi(13 * u))
	var cur_rep := int(rinfo["val"])
	_filtered = _filter_wares(cur_rep)
	text("gamefont_tiny", "%d of %d" % [_filtered.size(), _wares.size()], Vector2(x + 290 * u, y + 6 * u), "Left", DIM)
	y += 30 * u

	var row_h := 36.0 * u
	_rows_visible = maxi(3, int((box.end.y - 50 * u - y) / (row_h + 4 * u)))
	var owned_counts := {}
	for inst: Dictionary in inventory:
		var did := str(inst.get("def_id", ""))
		owned_counts[did] = int(owned_counts.get(did, 0)) + 1
	_scroll = clampi(_scroll, 0, maxi(0, _filtered.size() - _rows_visible))
	_hover_def = {}
	var hover_inst := {}
	var hover_name := ""
	var list_w := box.size.x - 36 * u
	for row_i in _rows_visible:
		var idx := _scroll + row_i
		if idx >= _filtered.size():
			break
		var w: Dictionary = _filtered[idx]
		var ry := y + row_i * (row_h + 4 * u)
		var row_rect := Rect2(x, ry, list_w, row_h)
		var did := str(w.get("id", ""))
		var teaches := str(w.get("teaches", "")).split(",", false)
		var gear: bool = w["_form"] == "gear"
		var hovered := row_rect.has_point(_mouse_pos)
		if hovered:
			hover_name = str(w["_name"])
			_hover_def = w
			if gear:
				hover_inst = {"grade": 1, "mark": int(w["_mark"])}  # (Standard, at its Mk)
			elif teaches.size() > 0 and not teaches[0].begins_with("dye:"):
				_hover_def = _taught_def(teaches)  # what it makes (a set's first piece)
		frame(row_rect, "border_3_pieces", Color(0.75, 0.88, 1.0) if hovered else Color(0.85, 0.85, 0.9))
		var owned_n := int(owned_counts.get(did, 0))
		var learned := _learned(teaches)
		var name_str := str(w["_name"])
		if teaches.size() > 1:
			name_str += " (%d pieces)" % teaches.size()
		if learned:
			name_str += "  [Learned]"
		elif owned_n > 0:
			name_str += "  [Owned x%d]" % owned_n if owned_n > 1 else "  [Owned]"
		var name_color := ACCENT if learned or owned_n > 0 else TEXT
		if gear:
			name_color = ItemGrade.color_of(1)  # Standard
		text("gamefont_small", fit_text("gamefont_small", name_str, 340 * u), Vector2(x + 12 * u, ry + 8 * u),
				"Left", name_color)
		var rank_ok := cur_rep >= int(w["_rep"])
		var kind_label := _kind_label(w, teaches)
		var cost := int(w["_cost"])
		var fp: bool = w["_fp"]
		var cr_too := int(w.get("_cr", 0)) if fp else 0  # (Credits on top of the FP)
		var can := gm or (rank_ok and (faction_points if fp else credits) >= cost and credits >= cr_too)
		if _tokens():
			var price: Array = _token_price(w, owned_counts)
			text("gamefont_tiny", fit_text("gamefont_tiny", "%s  |  %s" % [kind_label, price[0]], 250 * u),
					Vector2(x + 360 * u, ry + 11 * u), "Left", DIM if bool(price[1]) else Color(1.0, 0.45, 0.35))
			can = gm or (bool(price[1]) and credits >= cost)
			button(Rect2(box.end.x - 168 * u, ry + 4 * u, 140 * u, 28 * u),
					"Take (GM)" if gm else ("Buy %d Cr" % cost if cost > 0 else "Buy"), "buy_cr:" + did, false, false, can)
			continue
		_paint_row_info(Vector2(x + 360 * u, ry + 11 * u), box.end.x - 176 * u - (x + 360 * u),
				_row_segments(kind_label, str(w["_rank"]), cost if fp else 0, cr_too, rank_ok,
				gm or faction_points >= cost, gm or credits >= cr_too))
		var btn_label := "Take (GM)" if gm else ("Buy %s %s" % [_thousands(cost), "FP" if fp else "Cr"]) if rank_ok \
				else ("Need %s" % w["_rank"])
		if not gm and rank_ok and credits < cr_too:
			btn_label = "Need Credits"  # (the points alone don't buy it; the row says how many)
		button(Rect2(box.end.x - 168 * u, ry + 4 * u, 140 * u, 28 * u), btn_label,
				("buy_fp:" if fp else "buy_cr:") + did, false, false, can)
	if _filtered.is_empty():
		text("gamefont_small", "Nothing to sell yet." if _wares.is_empty() else "Nothing matches.",
				Vector2(box.get_center().x, y + 20 * u), "Center", DIM)
	scrollbar(Rect2(x + list_w + 5 * u, y, 8 * u, _rows_visible * (row_h + 4 * u) - 4 * u), "_scroll",
			_rows_visible, _filtered.size())
	if _filtered.size() > _rows_visible:
		text("gamefont_tiny", "Scroll mouse wheel (%d-%d of %d)" % [_scroll + 1, mini(_scroll + _rows_visible, _filtered.size()), _filtered.size()],
				Vector2(box.get_center().x, box.end.y - 22 * u), "Center", DIM)
	if feedback != "":
		feedback_text("gamefont_small", feedback, Vector2(box.get_center().x, box.end.y - 40 * u), "Center", ACCENT, box.size.x - 24 * u)
	if not _hover_def.is_empty():
		var eq := _find_equipped(_hover_def)
		var lines := ItemTooltip.build_lines(_hover_def, hover_inst, store, eq.get("def", {}), eq.get("inst", {}))
		ItemTooltip.draw(self, _mouse_pos, hover_name, lines)


# A row's info line as segments, each [text, unmet]: its kind, the standing it
# needs and, for a faction chassis that costs both, each price as its own
# segment ("Chassis  |  Req: Friendly  |  3,000 FP  |  100,000 Cr"; never joined
# by a "+"). The points are here too because the button says "Need Credits" or
# "Need <rank>" until it's affordable, and the points' price was nowhere else
# on the row then. Only what the buyer falls short of is unmet (red): the kind
# never is (admin report 290).
static func _row_segments(kind_label: String, rank: String, fp_cost: int, cr_cost: int,
		rank_ok := true, fp_ok := true, cr_ok := true) -> Array:
	var out: Array = [[kind_label, false], ["Req: %s" % rank, not rank_ok]]
	if fp_cost > 0 and cr_cost > 0:
		out.append(["%s FP" % _thousands(fp_cost), not fp_ok])
	if cr_cost > 0:
		out.append(["%s Cr" % _thousands(cr_cost), not cr_ok])
	return out


static func _row_info(kind_label: String, rank: String, fp_cost: int, cr_cost: int) -> String:
	var parts: PackedStringArray = []
	for seg: Array in _row_segments(kind_label, rank, fp_cost, cr_cost):
		parts.append(str(seg[0]))
	return "  |  ".join(parts)


# Paints a row's segments left to right, the unmet ones red, in `max_width`
# pixels (the kind is cut short first when they don't fit).
func _paint_row_info(at: Vector2, max_width: float, segs: Array) -> void:
	const SEP := "  |  "
	var font := "gamefont_tiny"
	var rest := 0.0
	for i in range(1, segs.size()):
		rest += art.text_width(font, SEP + str(segs[i][0]), u)
	var head := fit_text(font, str(segs[0][0]), maxf(0.0, max_width - rest))
	var cx := at.x
	for i in segs.size():
		var piece := head if i == 0 else SEP + str(segs[i][0])
		if i > 0:
			text(font, SEP, Vector2(cx, at.y), "Left", DIM)
			cx += art.text_width(font, SEP, u)
			piece = str(segs[i][0])
		text(font, piece, Vector2(cx, at.y), "Left", Color(1.0, 0.45, 0.35) if bool(segs[i][1]) else DIM)
		cx += art.text_width(font, piece, u)


# A price with thousands separators (1,000,000): a faction ship's run to millions.
static func _thousands(value: int) -> String:
	var digits := str(absi(value))
	var out := ""
	while digits.length() > 3:
		out = "," + digits.right(3) + out
		digits = digits.left(digits.length() - 3)
	return ("-" if value < 0 else "") + digits + out


# A row's kind: "Blueprint", "Dye Formula", a weapon's type ("Sniper Rifle
# (Rifles)"), else its slot's name.
func _kind_label(w: Dictionary, teaches: PackedStringArray) -> String:
	if teaches.size() > 0:
		return "Dye Formula" if teaches[0].begins_with("dye:") else "Blueprint"
	if str(w.get("kind", "")) == "weapon":
		var label := ItemTooltip.weapon_type_label(str(w.get("archetype", "")))
		if label != "":
			return label
	if str(w.get("kind", "")) == "sabacc_emblem":
		return "Sabacc Emblem"  # (no gear slot: bug report 291)
	return ItemTooltip.slot_label(str(w.get("slot", "")))


# The header's Faction Points giver, right-aligned at `right`: - (fewer), Give,
# + (more); a shift-click steps ten times as far. Returns its left edge.
# The PvP flag's button, left of Close: flag for this side (or switch to it,
# or call an unflag off: its countdown on it), or unflag. Flags change sides
# or go after 5 minutes, and a battle's flag holds until its battle's over.
const PVP_SIDES := ["rebellion", "empire", "republic", "separatists"]  # pvp.h's order


func _paint_pvp(rect: Rect2) -> void:
	var mine := PVP_SIDES.find(faction)
	var side := int(pvp.get("side", -1))
	var kind := int(pvp.get("kind", 0))  # 1 a quartermaster's flag, 2 a battle's
	var unflag_in := int(pvp.get("unflag_in", 0))
	var label := "Flag for PvP"
	var flag := true
	if side == mine and kind == 1 and unflag_in > 0:
		label = "Stay Flagged %d:%02d" % [unflag_in / 60, unflag_in % 60]
	elif side == mine:
		label = "Unflag"
		flag = false
	elif side >= 0:
		label = "Switch Sides"
	button(rect, label, "pvp_flag" if flag else "pvp_unflag")


func _paint_donate(right: float, y: float) -> float:
	_donate = clampi(_donate, FP_STEP, maxi(FP_STEP, faction_points / FP_STEP * FP_STEP))
	var h := 24.0 * u
	var bw := 26.0 * u
	var gw := 136.0 * u
	var x := right - bw
	button(Rect2(x, y - 4 * u, bw, h), "+", "fp_more")
	x -= gw + 4 * u
	button(Rect2(x, y - 4 * u, gw, h), "Give %d FP" % _donate, "fp_give", false, false, faction_points >= _donate)
	x -= bw + 4 * u
	button(Rect2(x, y - 4 * u, bw, h), "-", "fp_less")
	return x


# Whether every schematic a blueprint teaches is known (false: not a blueprint).
func _learned(teaches: PackedStringArray) -> bool:
	if teaches.is_empty():
		return false
	for sid in teaches:
		if not known.has(sid.strip_edges()):
			return false
	return true


# What a blueprint makes (a set's first piece), to compare with what's worn.
func _taught_def(teaches: PackedStringArray) -> Dictionary:
	return _def(teaches[0].strip_edges().trim_prefix("sch_"))


func _find_equipped(def: Dictionary) -> Dictionary:
	var slot := str(def.get("slot", ""))
	var kind := str(def.get("kind", ""))
	var target_id := 0
	if kind == "sabacc_emblem" or kind == "sabacc_card":
		return {}  # (not worn: nothing to compare against)
	if kind == "weapon":
		if slot == "primary": target_id = int(active_loadout.get("primary_id", 0))
		elif slot == "sidearm": target_id = int(active_loadout.get("sidearm_id", 0))
		elif slot == "secondary": target_id = int(active_loadout.get("secondary_id", 0))
	elif kind == "bodysuit":  # (worn only in the Cosmetic Override)
		target_id = int((active_loadout.get("appearance_ids", {}) as Dictionary).get(slot, 0))
	else:
		target_id = int((active_loadout.get("gear_ids", {}) as Dictionary).get(slot, 0))
	if target_id <= 0:
		return {}
	for inst: Dictionary in inventory:
		if int(inst.get("id", 0)) == target_id:
			var cd := _def(str(inst.get("def_id", "")))
			if not cd.is_empty():
				return {"def": cd, "inst": inst}
	return {}


func _on_click(id: String, _at: Vector2) -> void:
	if id.begins_with("cat:"):
		_category = id.substr(4)
		_sub = ""
		_scroll = 0
	elif id.begins_with("form:"):
		_form = id.substr(5)
		_scroll = 0
	elif id.begins_with("sub:"):
		var s := id.substr(4)
		_sub = "" if _sub == s else s  # (again: any)
		_scroll = 0
	elif id.begins_with("sort:"):
		_sort = id.substr(5)
		_scroll = 0
	elif id == "locked":
		_hide_locked = not _hide_locked
		_scroll = 0
	elif id.begins_with("buy_fp:"):
		item_bought.emit(id.substr(7), true)
	elif id.begins_with("buy_cr:"):  # a city quartermaster's
		item_bought.emit(id.substr(7), false)
	elif id == "fp_more" or id == "fp_less":
		var step := FP_STEP * (10 if Input.is_key_pressed(KEY_SHIFT) else 1)
		_donate += step if id == "fp_more" else -step
	elif id == "fp_give":
		fp_donated.emit(_donate)
	elif id == "pvp_flag" or id == "pvp_unflag":
		pvp_requested.emit(id == "pvp_flag")
	elif id == "close":
		closed.emit()
