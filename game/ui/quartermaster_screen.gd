# Faction Quartermaster screen in Battlefront II's style: browse the faction's
# requisitions (its armor, suits, clothing, blueprints and the rest it sells
# for Faction Points), compare stats with what's equipped via ItemTooltip, and buy.
extends "res://ui/bf2_screen.gd"

const ItemTooltip = preload("res://ui/item_tooltip.gd")

signal item_bought(def_id: String, use_fp: bool)
signal fp_donated(amount: int)  # Faction Points given for standing (ServiceRequest donate_faction_points)
signal closed

const FP_STEP := 100  # given in hundreds, 100 FP for 100 standing (net::fp_donation_step)

const CATEGORIES := [
	["all", "All"],
	["full_body", "Bodysuits"],
	["helmet", "Helmets"],
	["body", "Armor & Clothing"],
	["blueprint", "Blueprints"],
]
# A city quartermaster's: nearly all its wares are blueprints, so they're
# filed by what they give you (a blueprint by the item it teaches), named as
# the inventory's tabs are.
const TOWN_CATEGORIES := [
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
# A city quartermaster's town (its id, "anchorhead"; empty: a faction's): it
# sells that town's blueprints for credits, each at a standing with the town.
var town := ""
var town_name := ""
var known: PackedStringArray = []  # schematics learned (a blueprint all known is "Learned")
var faction_points := 0
var credits := 0
var gm := false  # a Game Master (docs/GM.md): anything here, for nothing
var reputation: Dictionary = {}    # faction_id -> int rep
var catalog: Array = []          # from SwbfoCharacterStore.get_catalog()
var inventory: Array = []        # owned items
var active_loadout: Dictionary = {}
var store: Object = null
var feedback := ""

var _category := "all"
var _scroll := 0
var _rows_visible := 9
var _hover_def: Dictionary = {}
var _mouse_pos := Vector2.ZERO
var _filtered: Array = []
var _ware_cats: Dictionary = {}  # ware id -> its TOWN_CATEGORIES id (a catalog scan each)
var _ware_cats_n := -1           # the catalog size they're for
var _donate := FP_STEP           # Faction Points the Give button gives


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


# What this (faction) quartermaster sells: FP-priced, neutral or its side's.
func _on_sale(def: Dictionary) -> bool:
	if int(def.get("cost_fp", 0)) <= 0:
		return false
	var df := str(def.get("faction", "neutral"))
	return df == "neutral" or faction == "neutral" or df == faction


func _in_category(def: Dictionary, cat: String) -> bool:
	var slot := str(def.get("slot", ""))
	match cat:
		"full_body":
			return slot == "full_body"
		"helmet":
			return slot == "helmet"
		"body":
			return not slot in ["full_body", "helmet"] and str(def.get("kind", "")) in ["armor", "clothing"]
		"blueprint":
			return str(def.get("teaches", "")) != ""
	return true


# CATEGORIES with at least one item on sale (All always).
func _stocked_categories() -> Array:
	var out: Array = []
	for cat: Array in CATEGORIES:
		if cat[0] == "all" or catalog.any(func(d: Dictionary) -> bool: return _on_sale(d) and _in_category(d, cat[0])):
			out.append(cat)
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
	draw_rect(Rect2(Vector2.ZERO, size), Color(0, 0, 0, 0.55))
	var box := centered(780, 515, Vector2(0, 10))
	text("gamefont_large", title, Vector2(size.x * 0.5, box.position.y - 42 * u), "Center", ACCENT)
	frame(box)

	if town != "":
		_paint_town(box)
		return
	_rows_visible = 9
	var x := box.position.x + 18 * u
	var y := box.position.y + 14 * u
	var rinfo := _rep_info(faction)
	text("gamefont_medium", "Faction: %s   [%s: %d]" % [faction.capitalize(), rinfo["tier"], int(rinfo["val"])],
			Vector2(x, y), "Left", TEXT)
	if faction == "neutral":
		text("gamefont_medium", "%d FP   |   Requisitions" % faction_points,
				Vector2(box.end.x - 18 * u, y), "Right", ACCENT)
	else:
		text("gamefont_medium", "%d FP" % faction_points, Vector2(_paint_donate(box.end.x - 18 * u, y) - 10 * u, y),
				"Right", ACCENT)
	y += 24 * u
	var rep_bar := Rect2(x, y, box.size.x - 36 * u, 6 * u)
	draw_rect(rep_bar, Color(0.08, 0.1, 0.14, 0.9))
	draw_rect(Rect2(rep_bar.position, Vector2(rep_bar.size.x * float(rinfo["frac"]), rep_bar.size.y)), Color(0.35, 0.78, 0.98, 0.9))
	y += 14 * u
	var cx := x
	button(Rect2(box.end.x - 110 * u, y, 92 * u, 28 * u), "Close", "close", false, true)
	# Only categories with something on sale (stock changes never leave an
	# empty heading); a chosen category that emptied falls back to All.
	var shown_cats := _stocked_categories()
	if not shown_cats.any(func(c: Array) -> bool: return c[0] == _category):
		_category = "all"
	for cat: Array in shown_cats:
		var bw := 142.0 * u if cat[0] == "body" else 112.0 * u
		# As many to a row as fit before Close; the rest on the next.
		if cx + bw > box.end.x - 118 * u and cx > x:
			cx = x
			y += 34 * u
		button(Rect2(cx, y, bw, 28 * u), cat[1], "cat:" + cat[0], _category == cat[0])
		cx += bw + 8 * u

	y += 40 * u
	_filtered.clear()
	var owned_counts := {}
	for inst: Dictionary in inventory:
		var did := str(inst.get("def_id", ""))
		owned_counts[did] = int(owned_counts.get(did, 0)) + 1

	for def: Dictionary in catalog:
		if _on_sale(def) and _in_category(def, _category):
			_filtered.append(def)

	_scroll = clampi(_scroll, 0, maxi(0, _filtered.size() - _rows_visible))
	_hover_def = {}
	var hover_name := ""

	var list_w := box.size.x - 36 * u
	var row_h := 36.0 * u
	var cur_rep := int(rinfo["val"])
	for row_i in _rows_visible:
		var idx := _scroll + row_i
		if idx >= _filtered.size():
			break
		var def: Dictionary = _filtered[idx]
		var ry := y + row_i * (row_h + 4 * u)
		var row_rect := Rect2(x, ry, list_w, row_h)
		var hovered := row_rect.has_point(_mouse_pos)
		var teaches := str(def.get("teaches", "")).split(",", false)
		if hovered:
			_hover_def = def
			hover_name = str(def.get("name", ""))
			if teaches.size() > 0 and not teaches[0].begins_with("dye:"):  # a blueprint: what it makes (a set's first piece)
				_hover_def = _taught_def(teaches)
		frame(row_rect, "border_3_pieces", Color(0.75, 0.88, 1.0) if hovered else Color(0.85, 0.85, 0.9))
		var did := str(def.get("id", ""))
		var owned_n := int(owned_counts.get(did, 0))
		var name_str := str(def.get("name", did))
		var learned := _learned(teaches)
		if teaches.size() > 1:
			name_str += " (%d pieces)" % teaches.size()
		if learned:
			name_str += "  [Learned]"
		elif owned_n > 0:
			name_str += "  [Owned x%d]" % owned_n
		text("gamefont_small", name_str, Vector2(x + 12 * u, ry + 8 * u), "Left", ACCENT if owned_n > 0 or learned else TEXT)
		var req_rank := str(def.get("required_rank", "Neutral"))
		var req_rep := int(def.get("required_rep", 0))
		var rank_ok := cur_rep >= req_rep
		var slot_label := ("Dye Formula" if teaches[0].begins_with("dye:") else "Blueprint") if teaches.size() > 0 \
				else ItemTooltip.slot_label(str(def.get("slot", "")))
		text("gamefont_tiny", "%s  |  Req: %s" % [slot_label, req_rank],
				Vector2(x + 370 * u, ry + 11 * u), "Left", DIM if rank_ok else Color(1.0, 0.45, 0.35))

		var cost_fp := int(def.get("cost_fp", 0))
		var can_fp := gm or (rank_ok and faction_points >= cost_fp)
		var btn_label := "Take (GM)" if gm else ("Buy %d FP" % cost_fp) if rank_ok else ("Need %s" % req_rank)
		button(Rect2(box.end.x - 168 * u, ry + 4 * u, 140 * u, 28 * u),
				btn_label, "buy_fp:" + did, false, false, can_fp)

	scrollbar(Rect2(x + list_w + 5 * u, y, 8 * u, _rows_visible * (row_h + 4 * u) - 4 * u), "_scroll",
			_rows_visible, _filtered.size())
	if _filtered.size() > _rows_visible:
		text("gamefont_tiny", "Scroll mouse wheel (%d-%d of %d)" % [_scroll + 1, mini(_scroll + _rows_visible, _filtered.size()), _filtered.size()],
				Vector2(box.get_center().x, box.end.y - 26 * u), "Center", DIM)
	if feedback != "":
		feedback_text("gamefont_small", feedback, Vector2(box.get_center().x, box.end.y - 46 * u), "Center", ACCENT, box.size.x - 24 * u)

	if not _hover_def.is_empty():
		var eq := _find_equipped(_hover_def)
		var lines := ItemTooltip.build_lines(_hover_def, {}, store, eq.get("def", {}), eq.get("inst", {}))
		ItemTooltip.draw(self, _mouse_pos, hover_name, lines)


# A city quartermaster: the town's blueprints, lowest standing first, with the
# player's standing with the town (earned by its quests and missions).
func _paint_town(box: Rect2) -> void:
	var x := box.position.x + 18 * u
	var y := box.position.y + 14 * u
	var rinfo := _rep_info(town if town.begins_with("group:") else "town:" + town)  # (a guild faction's: its key)
	text("gamefont_medium", "%s   [%s: %d]" % [town_name, rinfo["tier"], int(rinfo["val"])],
			Vector2(x, y), "Left", TEXT)
	text("gamefont_medium", "%d Cr   |   %d FP" % [credits, faction_points],
			Vector2(_paint_donate(box.end.x - 18 * u, y) - 10 * u, y), "Right", ACCENT)
	y += 24 * u
	var rep_bar := Rect2(x, y, box.size.x - 36 * u, 6 * u)
	draw_rect(rep_bar, Color(0.08, 0.1, 0.14, 0.9))
	draw_rect(Rect2(rep_bar.position, Vector2(rep_bar.size.x * float(rinfo["frac"]), rep_bar.size.y)), Color(0.35, 0.78, 0.98, 0.9))
	y += 10 * u
	text("gamefont_tiny", "Next: %s at %d.  The town's quests and mission terminals raise your standing, as do Faction Points given here." % [
			rinfo["next_name"], int(rinfo["next_v"])], Vector2(x, y), "Left", DIM)
	y += 16 * u
	button(Rect2(box.end.x - 110 * u, y, 92 * u, 28 * u), "Close", "close", false, true)
	var wares := _town_wares()
	# Only categories this town stocks; a chosen one it doesn't falls back to All.
	var shown_cats: Array = []
	for cat: Array in TOWN_CATEGORIES:
		if cat[0] == "all" or wares.any(func(d: Dictionary) -> bool: return _ware_category(d) == cat[0]):
			shown_cats.append(cat)
	if not shown_cats.any(func(c: Array) -> bool: return c[0] == _category):
		_category = "all"
	var cx := x
	var rows := 1
	for cat: Array in shown_cats:
		var bw := 96.0 * u if cat[0] != "instrument" else 112.0 * u
		# As many to a row as fit before Close; the rest on the next.
		if cx + bw > box.end.x - 118 * u and cx > x:
			cx = x
			y += 34 * u
			rows += 1
		button(Rect2(cx, y, bw, 28 * u), cat[1], "cat:" + cat[0], _category == cat[0])
		cx += bw + 8 * u
	y += 40 * u
	_rows_visible = 10 - rows  # (each further row of tabs: one list row fewer)

	_filtered.clear()
	for def: Dictionary in wares:
		if _category == "all" or _ware_category(def) == _category:
			_filtered.append(def)
	_filtered.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return int(a.get("required_rep", 0)) < int(b.get("required_rep", 0)))
	var owned_counts := {}
	for inst: Dictionary in inventory:
		var did := str(inst.get("def_id", ""))
		owned_counts[did] = int(owned_counts.get(did, 0)) + 1
	_scroll = clampi(_scroll, 0, maxi(0, _filtered.size() - _rows_visible))
	_hover_def = {}
	var hover_name := ""
	var list_w := box.size.x - 36 * u
	var row_h := 36.0 * u
	var cur_rep := int(rinfo["val"])
	for row_i in _rows_visible:
		var idx := _scroll + row_i
		if idx >= _filtered.size():
			break
		var def: Dictionary = _filtered[idx]
		var ry := y + row_i * (row_h + 4 * u)
		var row_rect := Rect2(x, ry, list_w, row_h)
		var did := str(def.get("id", ""))
		var teaches := str(def.get("teaches", "")).split(",", false)
		var learned := _learned(teaches)
		var hovered := row_rect.has_point(_mouse_pos)
		if hovered and teaches.size() > 0:
			# What it teaches (a set's first piece), compared with what's worn.
			_hover_def = _taught_def(teaches)
			hover_name = str(def.get("name", did))
		frame(row_rect, "border_3_pieces", Color(0.75, 0.88, 1.0) if hovered else Color(0.85, 0.85, 0.9))
		var name_str := str(def.get("name", did))  # ("Blueprint: Ubese Armor")
		if teaches.size() > 1:
			name_str += " (%d pieces)" % teaches.size()
		if learned:
			name_str += "  [Learned]"
		elif int(owned_counts.get(did, 0)) > 0:
			name_str += "  [Owned]"
		text("gamefont_small", name_str, Vector2(x + 12 * u, ry + 8 * u), "Left", ACCENT if learned else TEXT)
		var req_rank := str(def.get("required_rank", "Neutral"))
		var rank_ok := cur_rep >= int(def.get("required_rep", 0))
		text("gamefont_tiny", "Req: %s" % req_rank, Vector2(x + 400 * u, ry + 11 * u), "Left",
				DIM if rank_ok else Color(1.0, 0.45, 0.35))
		var cost := int(def.get("cost_credits", 0))
		var btn_label := "Take (GM)" if gm else ("Buy %d Cr" % cost) if rank_ok else ("Need %s" % req_rank)
		button(Rect2(box.end.x - 168 * u, ry + 4 * u, 140 * u, 28 * u),
				btn_label, "buy_cr:" + did, false, false, gm or (rank_ok and credits >= cost))
	if _filtered.is_empty():
		text("gamefont_small", "Nothing to sell yet.", Vector2(box.get_center().x, y + 20 * u), "Center", DIM)
	scrollbar(Rect2(x + list_w + 5 * u, y, 8 * u, _rows_visible * (row_h + 4 * u) - 4 * u), "_scroll",
			_rows_visible, _filtered.size())
	if _filtered.size() > _rows_visible:
		text("gamefont_tiny", "Scroll mouse wheel (%d-%d of %d)" % [_scroll + 1, mini(_scroll + _rows_visible, _filtered.size()), _filtered.size()],
				Vector2(box.get_center().x, box.end.y - 26 * u), "Center", DIM)
	if feedback != "":
		feedback_text("gamefont_small", feedback, Vector2(box.get_center().x, box.end.y - 46 * u), "Center", ACCENT, box.size.x - 24 * u)
	if not _hover_def.is_empty():
		var eq := _find_equipped(_hover_def)
		var lines := ItemTooltip.build_lines(_hover_def, {}, store, eq.get("def", {}), eq.get("inst", {}))
		ItemTooltip.draw(self, _mouse_pos, hover_name, lines)


# The header's Faction Points giver, right-aligned at `right`: - (fewer), Give,
# + (more); a shift-click steps ten times as far. Returns its left edge.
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


# What this city quartermaster sells: its town's blueprints and other wares,
# and the Sabacc cards it offers (at the offer's standing and price).
func _town_wares() -> Array:
	var out: Array = []
	for def: Dictionary in catalog:
		if str(def.get("town", "")) == town:
			out.append(def)
			continue
		for offer: Dictionary in def.get("offers", []):
			if str(offer.get("town", "")) == town:
				var sold := def.duplicate()
				sold.merge(offer, true)
				out.append(sold)
				break
	return out


# A city ware's TOWN_CATEGORIES id: a blueprint's is the item it teaches'.
func _ware_category(def: Dictionary) -> String:
	if _ware_cats_n != catalog.size():
		_ware_cats.clear()
		_ware_cats_n = catalog.size()
	var did := str(def.get("id", ""))
	if not _ware_cats.has(did):
		_ware_cats[did] = _ware_category_of(def)
	return _ware_cats[did]


func _ware_category_of(def: Dictionary) -> String:
	if str(def.get("teaches", "")).begins_with("dye:"):
		return "dye"  # a Dye Formula (docs/CRAFTING.md, Dyes)
	var teaches := str(def.get("teaches", "")).split(",", false)
	var kind := str((_taught_def(teaches) if teaches.size() > 0 else def).get("kind", ""))
	if kind == "ship_chassis" or kind == "ship_part":
		return "ship"
	for cat: Array in TOWN_CATEGORIES:
		if cat[0] == kind and kind != "all":
			return kind
	return "misc"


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
	var out_id := teaches[0].strip_edges().trim_prefix("sch_")
	for cd: Dictionary in catalog:
		if str(cd.get("id", "")) == out_id:
			return cd
	return {}


func _find_equipped(def: Dictionary) -> Dictionary:
	var slot := str(def.get("slot", ""))
	var kind := str(def.get("kind", ""))
	var target_id := 0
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
			var did := str(inst.get("def_id", ""))
			for cd: Dictionary in catalog:
				if str(cd.get("id", "")) == did:
					return {"def": cd, "inst": inst}
	return {}


func _on_click(id: String, _at: Vector2) -> void:
	if id.begins_with("cat:"):
		_category = id.substr(4)
		_scroll = 0
	elif id.begins_with("buy_fp:"):
		item_bought.emit(id.substr(7), true)
	elif id.begins_with("buy_cr:"):  # a city quartermaster's blueprint
		item_bought.emit(id.substr(7), false)
	elif id == "fp_more" or id == "fp_less":
		var step := FP_STEP * (10 if Input.is_key_pressed(KEY_SHIFT) else 1)
		_donate += step if id == "fp_more" else -step
	elif id == "fp_give":
		fp_donated.emit(_donate)
	elif id == "close":
		closed.emit()
