# Sorting a list of items by several fields at once (bug reports 307 and
# 310): the inventory's item list and the crafting station's Salvage tab.
#
# The sort is an Array of [field, dir] (dir 1 lowest first, -1 highest
# first), most important first. A field's button cycles it: off -> on (its
# usual direction, after the fields already picked) -> the other way -> off.
# The x button clears them all. Nothing picked sorts by name. Each picked
# button shows its place (1, 2, 3...) and an arrow (up: A to Z or lowest
# first; down: highest first).
extends RefCounted

const ItemGrade = preload("res://ui/item_grade.gd")
const ItemTooltip = preload("res://ui/item_tooltip.gd")

const FIELDS := [
	["name", "Name"],
	["mk", "Mk"],
	["grade", "Grade"],
	["kind", "Type"],
	["slot", "Slot"],
	["value", "Value"],
	["new", "New"],
]
# Their first click's direction: names, types and slots A to Z; Mk, grade,
# value and newest highest first.
const ASCENDING := ["name", "kind", "slot"]
const INK := Color(0.05, 0.08, 0.15)


static func default_dir(field: String) -> int:
	return 1 if field in ASCENDING else -1


static func label_of(field: String) -> String:
	for f: Array in FIELDS:
		if f[0] == field:
			return f[1]
	return field


# Where `field` is in `keys` (-1: not picked).
static func index_of(keys: Array, field: String) -> int:
	for i in keys.size():
		if str((keys[i] as Array)[0]) == field:
			return i
	return -1


# `keys` after a click on `field`'s button: added last in its usual
# direction, turned the other way, or (turned already) taken out.
static func click(keys: Array, field: String) -> Array:
	var out := keys.duplicate(true)
	var at := index_of(out, field)
	if at < 0:
		out.append([field, default_dir(field)])
	elif int((out[at] as Array)[1]) == default_dir(field):
		out[at] = [field, -default_dir(field)]
	else:
		out.remove_at(at)
	return out


# One field's value for an entry ({inst, def}); `store` (optional) prices it.
static func value_of(field: String, def: Dictionary, inst: Dictionary, store: Object) -> Variant:
	match field:
		"name": return str(def.get("name", inst.get("def_id", ""))).to_lower()
		"mk": return clampi(int(inst.get("mark", 0)), 0, 10)
		"grade": return ItemGrade.shown(def, inst)
		"kind": return str(def.get("kind", ""))
		"slot": return ItemTooltip.slot_label(str(def.get("slot", ""))).to_lower()
		"value":
			if store != null and store.has_method("item_sell_value"):
				return int(store.item_sell_value(str(inst.get("def_id", def.get("id", ""))),
						int(inst.get("grade", 1)), int(inst.get("mark", 0)))) * maxi(1, int(inst.get("quantity", 1)))
			return int(def.get("sell_value", 0)) * maxi(1, int(inst.get("quantity", 1)))
		"new": return int(inst.get("id", 0))
	return 0


# Sorts `entries` ([{inst, def}]) in place by `keys`, then name, then id
# (so equal ones keep one order). What's in `pinned` (def ids) goes first.
static func sort_entries(entries: Array, keys: Array, store: Object = null, pinned: Array = []) -> void:
	var fields: Array = []
	for k: Array in keys:
		fields.append(k)
	if index_of(fields, "name") < 0:
		fields.append(["name", 1])
	# Each entry's values worked out once (a price is a call into the store).
	var rows: Array = []
	for e: Dictionary in entries:
		var def: Dictionary = e.get("def", {})
		var inst: Dictionary = e.get("inst", {})
		var vals: Array = []
		for f: Array in fields:
			vals.append(value_of(str(f[0]), def, inst, store))
		rows.append({"e": e, "v": vals, "pin": str(inst.get("def_id", "")) in pinned, "id": int(inst.get("id", 0))})
	rows.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		if bool(a["pin"]) != bool(b["pin"]):
			return bool(a["pin"])
		for i in fields.size():
			var va: Variant = a["v"][i]
			var vb: Variant = b["v"][i]
			if va != vb:
				return (va < vb) if int((fields[i] as Array)[1]) > 0 else (va > vb)
		return int(a["id"]) < int(b["id"]))
	for i in rows.size():
		entries[i] = rows[i]["e"]


# The buttons across `area` (one row): a button per field, then a narrow x
# that clears the sort (greyed out with none picked). Their ids are
# `prefix` + field, and `prefix` + "clear". Returns where each was drawn
# (FIELDS' order, then the x).
static func paint(screen: Control, area: Rect2, keys: Array, prefix: String) -> Array[Rect2]:
	var rects: Array[Rect2] = []
	var u: float = screen.u
	var gap := 3.0 * u
	var clear_w := area.size.y * 1.1
	# As wide as the room allows, but no wider than a short label needs (a
	# wide screen like the Salvage tab's keeps them small, from the left).
	var bw := minf(76.0 * u, (area.size.x - clear_w - gap * FIELDS.size()) / float(FIELDS.size()))
	var x := area.position.x
	var ink: Color = screen.ui(INK)
	for f: Array in FIELDS:
		var r := Rect2(x, area.position.y, bw, area.size.y)
		var at := index_of(keys, str(f[0]))
		screen.button(r, f[1], prefix + str(f[0]), at >= 0)
		rects.append(r)
		if at >= 0:
			# Its place, small, in the left cap; its arrow in the right one.
			if keys.size() > 1:
				screen.text("gamefont_tiny", str(at + 1), Vector2(r.position.x + r.size.y * 0.32,
						r.position.y + (r.size.y - screen.art.line_height("gamefont_tiny", u * 0.8)) * 0.5),
						"Center", ink, 0.8)
			var cx := r.end.x - r.size.y * 0.34
			var cy := r.get_center().y
			var s := r.size.y * 0.16
			var up := int((keys[at] as Array)[1]) > 0  # (up: A to Z, lowest first)
			var pts := PackedVector2Array([Vector2(cx - s, cy + s * 0.6), Vector2(cx + s, cy + s * 0.6), Vector2(cx, cy - s * 0.8)]) \
					if up else PackedVector2Array([Vector2(cx - s, cy - s * 0.6), Vector2(cx + s, cy - s * 0.6), Vector2(cx, cy + s * 0.8)])
			screen.draw_colored_polygon(pts, ink)
		x += bw + gap
	var clear := Rect2(x, area.position.y, clear_w, area.size.y)
	screen.button(clear, "x", prefix + "clear", false, false, not keys.is_empty())
	rects.append(clear)
	return rects


# A click on one of paint()'s buttons (`id` without the prefix): the new keys.
static func on_click(keys: Array, id: String) -> Array:
	if id == "clear":
		return []
	return click(keys, id)

