# Ground loadout names as shown (admin report 292: "when i had us get rid of
# the number next to the loadout for ships lets do that for our ground
# loadouts too"; ships: core ship_loadout_names). Display only: the saved
# name is never rewritten.
#
# A name the player typed is shown exactly. An unnamed loadout (blank, or still
# its own slot's auto name "Loadout N") shows its primary weapon's name (its
# sidearm's with no primary), or "Empty Loadout" with neither. Two unnamed
# on one weapon, or one whose weapon a typed name already uses, are told apart
# by slot order: the later is "<weapon> 2" (the lowest free number from 2).
extends RefCounted

const EMPTY := "Empty Loadout"


# What the player typed for loadout `slot`, "" if it is unnamed.
static func typed(slot: int, saved_name: String) -> String:
	var n := saved_name.strip_edges()
	return "" if n == "" or n == "Loadout %d" % (slot + 1) else n


# `entries`: [{slot_index, name (as saved), weapon (its primary's name, "" if none)}].
# Returns {slot_index: shown name}.
static func names(entries: Array) -> Dictionary:
	var order: Array = entries.duplicate()
	order.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["slot_index"]) < int(b["slot_index"]))
	var out := {}
	var taken: Array[String] = []
	for e: Dictionary in order:  # (the player's names first: taken wherever they are)
		var t := typed(int(e["slot_index"]), str(e.get("name", "")))
		if t != "":
			out[int(e["slot_index"])] = t
			taken.append(t)
	for e: Dictionary in order:
		var slot := int(e["slot_index"])
		if out.has(slot):
			continue
		var base := str(e.get("weapon", ""))
		if base == "":
			out[slot] = EMPTY  # (nothing to tell apart)
			continue
		var shown := base
		var n := 2
		while taken.has(shown):
			shown = "%s %d" % [base, n]
			n += 1
		taken.append(shown)
		out[slot] = shown
	return out


# The five character loadouts `loadouts` (the client's get_character_loadouts)
# as shown, over the inventory `items`; `item_name` takes an item's def id and
# returns its name. Slots with no saved loadout count as empty and unnamed.
static func character_names(loadouts: Array, items: Array, item_name: Callable) -> Dictionary:
	var def_of := {}
	for inst: Dictionary in items:
		def_of[int(inst.get("id", 0))] = str(inst.get("def_id", ""))
	var entries: Array = []
	var seen := {}
	for lo: Dictionary in loadouts:
		var slot := int(lo.get("slot_index", 0))
		seen[slot] = true
		var weapon := ""
		for key in ["primary_id", "sidearm_id"]:
			var id := int(lo.get(key, 0))
			if id > 0 and def_of.has(id):
				weapon = str(item_name.call(def_of[id]))
				break
		entries.append({"slot_index": slot, "name": str(lo.get("name", "")), "weapon": weapon})
	for slot in 5:
		if not seen.has(slot):
			entries.append({"slot_index": slot, "name": "", "weapon": ""})
	return names(entries)
