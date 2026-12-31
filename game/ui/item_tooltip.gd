# Shared Battlefront II-styled item tooltip renderer for Inventory & Quartermaster:
# shows item name (in its grade's color), kind/slot, faction, grade, every
# stat, and color-coded deltas against the currently equipped item in the
# matching slot.
extends RefCounted


# An armor class's name for the player ("none" is clothing's: Unarmored).
# A weapon's type by its archetype, and the weapon profession it trains
# (game/professions/professions.ini's Archetypes): "" for none.
const WEAPON_TYPES := {
	"pistol": ["Pistol", "Pistols"], "scatter_pistol": ["Scatter Pistol", "Pistols"],
	"carbine_burst": ["Carbine", "Carbines"], "scatter": ["Scattergun", "Carbines"],
	"rifle_auto": ["Rifle", "Rifles"], "sniper": ["Sniper Rifle", "Rifles"], "beam": ["Beam Rifle", "Rifles"],
	"heavy_launcher": ["Launcher", "Heavy Weapons"], "beam_cannon": ["Beam Cannon", "Heavy Weapons"],
	"flamer": ["Flamethrower", "Heavy Weapons"],
	"melee": ["One-Handed Melee", "Melee"], "melee_2h": ["Two-Handed Melee", "Melee"],
	"grenade": ["Grenade", ""], "placed": ["Placed Explosive", ""], "utility": ["Utility", ""],
	"medpack": ["Medpack", ""], "jump_pack": ["Jump Pack", ""],
}


# "Sniper Rifle (Rifles)", "Carbine" (its profession's name says no more),
# "Grenade"; "" for an archetype it doesn't know.
static func weapon_type_label(archetype: String) -> String:
	if not WEAPON_TYPES.has(archetype):
		return ""
	var pair: Array = WEAPON_TYPES[archetype]
	var type := str(pair[0])
	var profession := str(pair[1])
	if profession == "" or profession == type + "s" or profession == type:
		return type
	return "%s (%s)" % [type, profession]


static func armor_class_label(armor_class: String) -> String:
	if armor_class == "none" or armor_class == "":
		return "Unarmored"
	return armor_class.capitalize() + " Armor"


## Gear's sockets as the tooltip shows them: "Augments: Heat Sink, empty"
## (docs/AUGMENTS.md); the names fill the sockets in order. A Sabacc card's
## emblem slots likewise: "Emblems: Mos Eisley Emblem, empty" (docs/SABACC.md).
static func socket_text(names: PackedStringArray, sockets: int, label := "Augments") -> String:
	var parts := PackedStringArray()
	for i in sockets:
		parts.append(names[i] if i < names.size() and names[i] != "" else "empty")
	return label + ": " + ", ".join(parts)


## Gear's sockets as the tooltip lists them (bug report 271): a heading that
## always gives the count, "Augment Sockets: 1/2" (filled/total), then each
## fitted augment on its own line ("- Heat Sink"). A Sabacc card's say "Emblem
## Slots". `names` fill the sockets in order; none for 0 sockets (the tooltip
## leaves out what an item doesn't have).
static func socket_lines(names: PackedStringArray, sockets: int, heading := "Augment Sockets") -> Array:
	var out: Array = []
	if sockets <= 0:
		return out
	var fitted := PackedStringArray()
	for i in sockets:
		if i < names.size() and names[i] != "":
			fitted.append(names[i])
	out.append("%s: %d/%d" % [heading, fitted.size(), sockets])
	for n in fitted:
		out.append("- " + n)
	return out


## An item's sockets as symbols want them: one bool a socket, true where an
## augment is fitted ([] for none, or with no store to ask). The same reading
## as socket_note's: the instance's sockets from the store, its "mods" filling
## them in order.
static func socket_flags(store: Object, inst: Dictionary) -> Array:
	var cj := str(inst.get("color_json", "{}"))
	# (Nearly every row has neither: no store call, no parse.)
	if store == null or not store.has_method("item_sockets") or not (cj.contains("sockets") or cj.contains("mods")):
		return []
	var n := clampi(int(store.item_sockets(str(inst.get("def_id", "")), cj)), 0, 3)
	var flags: Array = []
	if n <= 0:
		return flags
	var filled := 0
	var d: Variant = JSON.parse_string(cj)
	if d is Dictionary:
		var mods := str((d as Dictionary).get("mods", ""))
		filled = mini(n, 0 if mods == "" else mods.split(",").size())
	for i in n:
		flags.append(i < filled)
	return flags


## The width `flags`' symbols take at `px` pixels each (draw_socket_pips).
static func socket_pips_width(count: int, px: float, u: float) -> float:
	var k := clampi(count, 0, 3)
	return 0.0 if k == 0 else k * (px + 3.0 * u) - 3.0 * u


## A diamond per socket from `at` (its top left): solid where `flags` say an
## augment is fitted, an outline where it's empty; as the datapad's
## Enhancement Slots and a Sabacc card's emblem slots. `screen` is the
## Bf2Screen being painted. Returns each one's rect.
static func draw_socket_pips(screen: Control, at: Vector2, flags: Array, px: float) -> Array[Rect2]:
	var rects: Array[Rect2] = []
	var u: float = screen.u
	for s in clampi(flags.size(), 0, 3):
		var r := Rect2(at.x + s * (px + 3.0 * u), at.y, px, px)
		var mid := r.get_center()
		var diamond := PackedVector2Array([mid + Vector2(0, -px * 0.5), mid + Vector2(px * 0.5, 0),
				mid + Vector2(0, px * 0.5), mid + Vector2(-px * 0.5, 0)])
		if bool(flags[s]):
			screen.draw_colored_polygon(diamond, screen.ui(Bf2Screen.ACCENT))
		else:
			diamond.append(diamond[0])
			screen.draw_polyline(diamond, screen.ui(Bf2Screen.DIM), maxf(1.0, u * 0.8))
		rects.append(r)
	return rects


# A slot's name for the player: the "secondary" slot is the Tactical slot.
static func slot_label(slot: String) -> String:
	if slot == "secondary":
		return "Tactical"
	if slot == "ring" or slot == "ring1" or slot == "ring2":
		return "Ring"
	return slot.replace("_", " ").capitalize()


## A drop's empty augment sockets in a loot list ("2 sockets"; "" for none),
## and the color_json they make for its tooltip (core sockets_json):
## docs/AUGMENTS.md. A Sabacc card's (`kind` sabacc_card) are emblem slots
## ("2 emblem slots": docs/SABACC.md, Emblems).
static func socket_count_text(sockets: int, kind := "") -> String:
	var noun := "emblem slot" if kind == "sabacc_card" else "socket"
	return "" if sockets <= 0 else "%d %s%s" % [sockets, noun, "" if sockets == 1 else "s"]


static func sockets_json(sockets: int) -> String:
	return "{}" if sockets <= 0 else JSON.stringify({"sockets": str(mini(sockets, 3))})


## An owned or listed item's sockets in a list row: "2 sockets", or "2
## sockets, 1 filled" ("" for none, or with no store to ask): docs/AUGMENTS.md.
static func socket_note(store: Object, inst: Dictionary) -> String:
	if store == null or not store.has_method("item_sockets"):
		return ""
	var cj := str(inst.get("color_json", "{}"))
	var n := int(store.item_sockets(str(inst.get("def_id", "")), cj))
	if n <= 0:
		return ""
	var filled := 0
	var d: Variant = JSON.parse_string(cj if cj != "" else "{}")
	if d is Dictionary:
		var mods := str((d as Dictionary).get("mods", ""))
		filled = mini(n, 0 if mods == "" else mods.split(",").size())
	return socket_count_text(n) + (", %d filled" % filled if filled > 0 else "")


# The word on an item's inventory button, for what using it does (bug report
# 173). Every button and tooltip that names the action asks here. An item's own
# `UseLabel =` (its def's "use_label") wins; else it comes from what the use
# does, as the server's UseItemRequest handler runs it; "Use" for anything
# else (a buff stim, an egg, a droid). Mounts (kind "vehicle") keep "Call / Put
# Away", the button the inventory draws wider for it.
static func use_label(def: Dictionary) -> String:
	var own := str(def.get("use_label", ""))
	if own != "":
		return own
	match str(def.get("kind", "")):
		"vehicle":
			return "Call / Put Away"
		"deed", "decor":
			return "Place"  # (a deed or decor piece: pick where it stands)
		"supply":
			if str(def.get("teaches", "")) != "":
				return "Learn"  # (a blueprint's schematics, a dye formula's color)
			if bool(def.get("structure_kit", false)):
				return "Place"  # (an Architect's camp, barricade or rest spot)
			if float(def.get("heal_amount", 0.0)) > 0.0:
				return "Eat" if bool(def.get("meal", false)) else "Heal"
	return "Use"

const Bf2Screen = preload("res://ui/bf2_screen.gd")
const ItemGrade = preload("res://ui/item_grade.gd")
const GOOD := Color(0.45, 0.95, 0.5)
const BAD := Color(1.0, 0.4, 0.35)
const MARK_NUMERALS := ["", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X"]


# An item's name with its owned copy's Mk tier ("E-11 Blaster Rifle Mk IV").
## An item's definition from `defs` (the catalog's, by id), or, for an id
## the catalog doesn't have (an item removed from the game the server hasn't
## replaced or refunded: report 349), a stand-in shown as "Retired item
## (<id>)" under Misc, which can be destroyed. An empty `defs` (no catalog
## yet) or id gives {}.
static func def_or_retired(defs: Dictionary, def_id: String) -> Dictionary:
	var def: Dictionary = defs.get(def_id, {})
	if not def.is_empty() or def_id == "" or defs.is_empty():
		return def
	return {"id": def_id, "name": "Retired item (%s)" % def_id, "kind": "retired", "retired": true, "slot": ""}


static func item_name(def: Dictionary, inst: Dictionary = {}) -> String:
	var base := str(def.get("name", def.get("id", inst.get("def_id", "?"))))
	var mark := clampi(int(inst.get("mark", 0)), 0, 10)
	return base if mark == 0 else "%s Mk %s" % [base, MARK_NUMERALS[mark]]


# The color its name shows in: its grade's (white for an ungraded item).
static func name_color(def: Dictionary, inst: Dictionary = {}) -> Color:
	return ItemGrade.color(def, inst)


static func stat_label(stat_name: String) -> String:
	match stat_name:
		"max_health": return "Max Health"
		"run_speed": return "Run Speed"
		"strafe_speed": return "Strafe Speed"
		"sprint_factor": return "Sprint Factor"
		"sprint_strafe": return "Sprint Strafe"
		"jump_height": return "Jump Height"
		"acceleration": return "Acceleration"
		"max_energy": return "Max Energy"
		"energy_restore": return "Energy Regen"
		"energy_restore_idle": return "Idle Energy Regen"
		"energy_drain_sprint": return "Sprint Drain"
		"mitigation": return "Armor Mitigation"
		"mitigation_ballistic": return "Ballistic Resist"
		"mitigation_laser": return "Laser Resist"
		"mitigation_electro": return "Electro Resist"
		"mitigation_bio": return "Bio Resist"
		"mitigation_explosive": return "Explosive Resist"
		"mitigation_melee": return "Melee Resist"
		"shield_capacity": return "Shield Capacity"
		"shield_recharge": return "Shield Recharge /s"
		"shield_delay": return "Shield Delay"
		"explosion_push_resist": return "Blast Knockback Resist"
		"healing_received": return "Healing Received"
		"ability_cooldown": return "Ability Cooldowns"
		"effect_resistance": return "Debuff Resist"
		"stagger_resist": return "Stagger Resist"
		"slow_resist": return "Slow Resist"
		"blast_shield": return "Blast-to-Shield"
		"shield_overcharge": return "Shield Overcharge"
		"self_blast": return "Self-Blast Damage"
		"notice": return "Enemy Detection Range"
		"slide_time": return "Sprint Slide"
		"roll_chain": return "Chain Rolls"
		"charge": return "Shoulder Charge"
		"radar_quiet": return "Silent Firing (Off Radar)"
		"roll_cost": return "Roll Stamina Cost"
		"ammo_saving": return "Ammo Use"
		"xp_gain": return "Experience Gained"
		"faction_gain": return "Faction Points Gained"
		"damage_taken": return "Damage Taken"
		"max_force": return "Force Pool"
		"force_regen": return "Force Regen"
		"heal_given": return "Healing Given"
		"doctor_cooldown": return "Doctor Cooldowns"
		"force_power": return "Force Powers"
	return stat_name.replace("_", " ").capitalize()


# Stats whose additions are shares (0.08: 8%), shown as percents: before bug
# report 177 a jewel's "stagger_resist + 0.08" showed as "Stagger Resist: +0".
const SHARE_STATS := ["explosion_push_resist", "effect_resistance", "stagger_resist", "slow_resist",
		"blast_shield", "shield_overcharge"]


static func is_share_stat(raw_name: String) -> bool:
	return raw_name.begins_with("mitigation") or raw_name in SHARE_STATS


# A share or a change as a percent: "+8%", "-6%", to a tenth where it isn't
# whole ("+1.5%").
static func percent_text(fraction: float) -> String:
	var pct := fraction * 100.0
	var sgn := "+" if pct > 0.0 else ""
	if absf(pct - roundf(pct)) < 0.05:
		return "%s%d%%" % [sgn, roundi(pct)]
	return "%s%.1f%%" % [sgn, pct]


# What an addition comes to, in its stat's terms.
static func add_text(raw_name: String, add: float) -> String:
	if raw_name == "ammo_saving":  # a saving (+0.1) is less ammo used: "-10%"
		return percent_text(-add)
	if is_share_stat(raw_name):
		return percent_text(add)
	if raw_name == "shield_delay" or raw_name == "slide_time" or raw_name == "charge":
		return "%s%.2fs" % ["+" if add > 0 else "", add] if absf(add * 10.0 - roundf(add * 10.0)) > 0.05 else "%s%.1fs" % ["+" if add > 0 else "", add]
	return "%s%.0f" % ["+" if add > 0 else "", add]


static func format_modifier(m: Dictionary) -> String:
	var raw_name := str(m.get("stat_name", ""))
	var sname := stat_label(raw_name)
	var add := float(m.get("add", 0.0))
	var mult := float(m.get("multiply", 1.0))
	if raw_name == "radar_quiet" and add > 0.0:
		return sname
	var parts: PackedStringArray = []
	if absf(add) > 1e-4:
		parts.append(add_text(raw_name, add))
	if absf(mult - 1.0) > 1e-4:
		parts.append(percent_text(mult - 1.0))
	return "%s: %s" % [sname, ", ".join(parts)] if not parts.is_empty() else sname


# A ship part's modifiers (SwbfoCharacterStore.ship_part_stats, at its grade
# and Mk), each against a stock ship's: [stat, label, more is better, shown
# as its inverse]. A part's heat divides its guns' shots from cold (ships.cpp,
# tune_ship_gun), so it shows as those shots: heat 1.15, -13%.
const SHIP_STATS := [["damage", "Cannon Damage", true], ["fire_rate", "Fire Rate", true],
		["heat", "Shots Before Overheating", true, true], ["ordnance_damage", "Ordnance Damage", true],
		["ordnance_reload", "Ordnance Reload Time", false], ["speed", "Top Speed", true], ["turn", "Turning", true],
		["boost", "Boost Speed", true], ["energy", "Energy Regained", true], ["hull", "Hull", true],
		["shield_recharge", "Shield Recharge", true], ["turret_damage", "Turret Damage", true],
		["turret_fire_rate", "Turret Fire Rate", true], ["turret_heat", "Turret Shots Before Overheating", true, true]]


# A ship stat as shown, against stock (1.0): its heat as its guns' shots from
# cold (1 / heat). The tooltip and the inventory's ship view both use it.
static func ship_stat_shown(stats: Dictionary, key: String) -> float:
	var v := float(stats.get(key, 1.0))
	if v > 0.0:
		for s: Array in SHIP_STATS:
			if s[0] == key and s.size() > 3:
				return 1.0 / v
	return v


static func ship_part_lines(stats: Dictionary) -> Array:
	var lines: Array = []
	if stats.is_empty():
		return lines
	var shield := float(stats.get("shield", 0.0))
	if shield > 0.0:
		lines.append({"text": "Shield: %d%% of the hull" % roundi(shield * 100.0), "color": GOOD})
	if int(stats.get("rounds", 0)) != 0:
		lines.append({"text": "Ordnance Rounds: %+d a clip" % int(stats["rounds"]), "color": GOOD})
	for s: Array in SHIP_STATS:
		var v := ship_stat_shown(stats, s[0])
		if absf(v - 1.0) > 1e-3:
			var good: bool = (v > 1.0) == bool(s[2])
			lines.append({"text": "%s: %+d%%" % [s[1], roundi((v - 1.0) * 100.0)], "color": GOOD if good else BAD})
	if lines.is_empty():
		lines.append({"text": "Stock: as a Battlefront ship flies", "color": Bf2Screen.DIM})
	return lines


# An ammo stack's most rounds, the number the server clamps to (the store's
# ammo_cap = core::max_ammo_for: 9,999 standard, 99 heavy; bug report 229 had a
# stale 999 here). 0 when the def carries none, and the text leaves it out.
static func ammo_cap(def: Dictionary) -> int:
	return int(def.get("ammo_cap", 0))


static func ammo_stack_text(def: Dictionary, quantity: int) -> String:
	var ac := str(def.get("ammo_class", "standard")).capitalize()
	var cap := ammo_cap(def)
	if cap > 0:
		return "%s Ammo: %d / %d rounds" % [ac, quantity, cap]
	return "%s Ammo: %d rounds" % [ac, quantity]


# Where a counted ammo's rounds go (Eyvarr Kresh, 2026-12-27: "went into a
# battle with loads on ammo ... and now i have none"): every standard ammo and
# an effect heavy one is spent from the stack, out in the world and in queued
# and city battles alike (a battle's results line says how many are left).
# Run dry, standard guns fire on backup power at 80% damage, and ammo droids
# give plain cells, +50 a visit up to 200 held (0ac6777e retired the queued
# battle's 99 free rounds: the owner, 2026-12-28, report 343). Plain heavy
# warheads aren't counted: nothing to say. (core::is_counted_ammo)
static func ammo_use_lines(def: Dictionary) -> Array:
	var ac := str(def.get("ammo_class", ""))
	if ac == "standard":
		var lines := [{"text": "Your standard guns fire from this stack, in the world and in battles",
						"color": Bf2Screen.DIM},
				{"text": "Run dry: they fire on backup power, at 80% damage", "color": Bf2Screen.DIM}]
		if bool(def.get("generic_ammo", false)):
			lines.append({"text": "Ammo droids: +50 a visit, up to 200 held", "color": Bf2Screen.DIM})
		return lines
	if ac == "heavy" and not bool(def.get("generic_ammo", false)):
		return [{"text": "Your heavy weapons fire from this stack, in the world and in battles", "color": Bf2Screen.DIM}]
	return []


static func ammo_pack_text(def: Dictionary) -> String:
	var ac := str(def.get("ammo_class", "standard")).capitalize()
	var cap := ammo_cap(def)
	var text := "%s Ammo Pack: x%d" % [ac, int(def.get("ammo_batch", 100))]
	return text + (" (Max %d)" % cap if cap > 0 else "")


static func build_lines(def: Dictionary, inst: Dictionary, store: Object, equipped_def: Dictionary = {},
		equipped_inst: Dictionary = {}) -> Array:
	var lines: Array = []
	var def_id := str(def.get("id", ""))
	if bool(def.get("retired", false)):  # (def_or_retired's stand-in)
		return [{"text": "Misc | No longer in the game", "color": Bf2Screen.DIM},
				{"text": "Nothing uses it any more: destroy it to clear it out", "color": Bf2Screen.DIM}]
	var grade := int(inst.get("grade", 1)) if not inst.is_empty() else 1
	var kind := str(def.get("kind", "weapon"))
	var slot := str(def.get("slot", ""))
	var faction := str(def.get("faction", "neutral")).capitalize()
	var kind_label := kind.replace("_", " ").capitalize()
	if kind == "armor" and str(def.get("armor_class", "")) != "":
		kind_label = armor_class_label(str(def["armor_class"]))  # "Medium Armor"
	elif kind == "weapon" and weapon_type_label(str(def.get("archetype", ""))) != "":
		kind_label = weapon_type_label(str(def["archetype"]))  # "Sniper Rifle (Rifles)"
	if kind == "sabacc_emblem":  # (fitted to a card, not worn: it has no slot to show; bug report 291)
		lines.append({"text": "%s | %s" % [kind_label, faction], "color": Bf2Screen.DIM})
	else:
		lines.append({"text": "%s | %s | %s" % [kind_label, slot_label(slot), faction],
				"color": Bf2Screen.DIM})
	if kind == "clothing":
		lines.append({"text": "Clothing: counts as Unarmored", "color": Bf2Screen.DIM})
		# A Tailor's garb (docs/TAILORING.md): trade garb's effect, worn in the
		# gear; a line's stats count for its profession.
		if str(def.get("garb_name", "")) != "":
			lines.append({"text": "%s: %s" % [str(def["garb_name"]), str(def.get("garb_text", ""))], "color": GOOD})
		match str(def.get("garb_line", "")):
			"doctor": lines.append({"text": "Doctor's garb: worn in the gear", "color": Bf2Screen.ACCENT})
			"force": lines.append({"text": "Force garb: its stats count once the Force is open to you",
					"color": Bf2Screen.ACCENT})
	var grade_label := ItemGrade.label(def, inst)
	if grade_label != "":
		# Decor's quality too (docs/HOUSING.md, Quality).
		if bool(def.get("takes_quality", false)) and not inst.is_empty() and store != null and store.has_method("item_quality"):
			grade_label += ", quality %d" % int(store.item_quality(def_id, grade, str(inst.get("color_json", "{}"))))
		lines.append({"text": grade_label, "color": ItemGrade.color(def, inst)})
	if kind == "bodysuit":
		lines.append({"text": "A look only: worn in the Cosmetic Override, in place of everything",
				"color": Bf2Screen.ACCENT})
	var only: PackedStringArray = def.get("species", PackedStringArray())
	if not only.is_empty():
		var names: PackedStringArray = []
		for s: String in only:
			names.append(s.capitalize())
		lines.append({"text": "%s only" % " / ".join(names), "color": Bf2Screen.ACCENT})
	var mark := clampi(int(inst.get("mark", 0)), 0, 10)
	if mark > 0:
		var req: Dictionary = store.mark_requirement(def_id, mark) if store != null else {}
		var prof := str(req.get("profession", ""))
		lines.append({"text": "Mk %s: requires %slevel %d" % [MARK_NUMERALS[mark], prof + " " if prof != "" else "",
				int(req.get("level", mark * 10))], "color": Bf2Screen.ACCENT})
		# Its Mk health is on its Max Health line (docs/GEAR_SCALING.md); a
		# shield's is a share of the armor worn with it, shown for a medium kit.
		if kind == "deflector_shield":
			lines.append({"text": "Mk health shown over medium armor (less over light, more over heavy)",
					"color": Bf2Screen.DIM})
	if kind == "ship_part" and store != null and store.has_method("ship_part_stats"):
		lines.append_array(ship_part_lines(store.ship_part_stats(def_id, grade, mark, str(inst.get("color_json", "")))))
	if kind == "ammo":
		var ac := str(def.get("ammo_class", "standard")).capitalize()
		if not inst.is_empty():
			lines.append({"text": ammo_stack_text(def, int(inst.get("quantity", 1))), "color": Bf2Screen.ACCENT})
		else:
			lines.append({"text": ammo_pack_text(def), "color": Bf2Screen.ACCENT})
		lines.append_array(ammo_use_lines(def))
		var dt_s := str(def.get("damage_type", ""))
		if dt_s != "":
			lines.append({"text": "Damage Type: %s" % dt_s.capitalize(), "color": Bf2Screen.TEXT})
		lines.append_array(knob_lines(def))
		if def.has("hit_effect"):
			lines.append(effect_line(def["hit_effect"]))
	if kind == "instrument":
		# What a Musician plays (their gear's Instrument slot), and what it adds.
		lines.append({"text": "Played when you perform as a Musician" +
				(" (set down before you)" if bool(def.get("placed", false)) else ""), "color": Bf2Screen.DIM})
		var reach := float(def.get("audience_radius", 0.0))
		if reach > 0.0:
			lines.append({"text": "Audience Reach: +%d m" % roundi(reach), "color": GOOD})
		for bonus: Array in [["inspire_mult", "Inspiration Built"], ["tips_mult", "Tips"]]:
			var m := float(def.get(bonus[0], 1.0))
			if absf(m - 1.0) > 1e-3:
				lines.append({"text": "%s: %+d%%" % [bonus[1], roundi((m - 1.0) * 100.0)], "color": GOOD if m > 1.0 else BAD})
	if kind == "enhancement":
		lines.append_array(knob_lines(def))  # (what crafting it into a weapon does)
	if kind == "supply":
		var heal := float(def.get("heal_amount", 0.0))
		if heal > 0.0:
			lines.append({"text": "Restores %d Health (out of combat)" % roundi(heal), "color": GOOD})
		if str(inst.get("color_json", "")).contains("\"platter\""):
			lines.append({"text": "Platter: your group within 15 m shares it", "color": GOOD})
	# The companion an egg, a droid, a Creature Carrier or a dungeon familiar
	# holds (docs/COMPANIONS.md, 7 and 8): what it unpacks into.
	if bool(def.get("companion_item", false)) and store != null and store.has_method("companion_item"):
		lines.append_array(companion_lines(store.companion_item(def_id, str(inst.get("color_json", "{}")))))
	# What a vendor pays: its SellValue x its Mk x its grade (item_sell_value).
	var sell_v := int(def.get("sell_value", 0))
	if sell_v > 0 and store != null and store.has_method("item_sell_value"):
		sell_v = int(store.item_sell_value(def_id, grade, mark))
	if sell_v > 0:
		lines.append({"text": "Sell Value: %d Credits" % sell_v, "color": Bf2Screen.ACCENT})
	var desc := str(def.get("description", ""))
	if desc != "":
		lines.append({"text": desc, "color": Bf2Screen.TEXT})

	# As the modules crafted into it tune it (docs/CRAFTING.md).
	var stats: Dictionary = store.resolve_item_stats(def_id, grade, mark,
			str(inst.get("color_json", "{}"))) if store != null else {}
	var eq_stats: Dictionary = {}
	if not equipped_def.is_empty() and store != null:
		var eq_g := int(equipped_inst.get("grade", 1)) if not equipped_inst.is_empty() else 1
		eq_stats = store.resolve_item_stats(str(equipped_def.get("id", "")), eq_g,
				int(equipped_inst.get("mark", 0)), str(equipped_inst.get("color_json", "{}")))
	var modules: PackedStringArray = stats.get("modules", PackedStringArray())
	var sockets := int(stats.get("sockets", 0))
	if sockets > 0:
		# Gear's augment sockets, filled in order (docs/AUGMENTS.md); a card's emblems.
		for sl: String in socket_lines(modules, sockets, "Emblem Slots" if kind == "sabacc_card" else "Augment Sockets"):
			lines.append({"text": sl, "color": Bf2Screen.ACCENT})
	elif not modules.is_empty():
		lines.append({"text": "Modules: " + ", ".join(modules), "color": Bf2Screen.ACCENT})

	if kind == "weapon" and not stats.is_empty():
		var dmg := float(stats.get("damage", 0.0))
		var delay := _shot_time(stats, 0.2)
		var rof := 1.0 / delay
		var dtype := str(stats.get("damage_type", "laser")).capitalize()
		if str(stats.get("projectile", "")) == "heal":
			# A medpack: what it heals (at once or over time), how many a life.
			var heal := float(stats.get("heal", 0.0))
			var eq_heal := float(eq_stats.get("heal", heal)) if not eq_stats.is_empty() else heal
			var over := float(stats.get("heal_time", 0.0))
			var heal_text := "%.0f" % heal + (" over %.0f s" % over if over > 0.0 else " at once")
			lines.append(_cmp_line("Heals", heal, eq_heal, heal_text, true, not eq_stats.is_empty()))
			lines.append({"text": "Carried: %d a life" % int(stats.get("carried", 2)), "color": Bf2Screen.TEXT})
		elif str(stats.get("projectile", "")) == "jump":
			# A jump pack: how hard it lifts, how many hops a life.
			var lift := float(stats.get("jump", 0.0))
			var eq_lift := float(eq_stats.get("jump", lift)) if not eq_stats.is_empty() else lift
			lines.append(_cmp_line("Lift", lift, eq_lift, "%.0f m/s" % lift, true, not eq_stats.is_empty()))
			lines.append({"text": "Carried: %d hops a life" % int(stats.get("carried", 3)), "color": Bf2Screen.TEXT})
		elif str(stats.get("projectile", "")) == "jet":
			# A jetpack: its lift, how long a full tank holds it up (or how
			# many leaps it has), and how fast the tank refills (its grade and
			# mark in that).
			var has_eq := not eq_stats.is_empty()
			var lift := float(stats.get("jet_jump", 0.0))
			var refill := float(stats.get("jet_fuel_recharge", 0.0))
			var eq_refill := float(eq_stats.get("jet_fuel_recharge", refill)) if has_eq else refill
			var launch := maxf(0.01, float(stats.get("jet_fuel_initial", 0.25)))
			if bool(stats.get("jet_hover", false)):
				var cost := maxf(0.01, float(stats.get("jet_fuel_cost", 0.16)))
				lines.append({"text": "Lift: %.0f m/s   Hover: %.1f s on a full tank" % [lift, (1.0 - launch) / cost],
						"color": Bf2Screen.TEXT})
			else:
				lines.append({"text": "Leap: %.0f m/s   %d leaps on a full tank" % [lift, int(1.0 / launch + 0.01)],
						"color": Bf2Screen.TEXT})
			lines.append(_cmp_line("Tank Refill", refill * 100.0, eq_refill * 100.0, "%.1f%% /s" % (refill * 100.0),
					true, has_eq))
		elif str(stats.get("projectile", "")) == "melee":
			var eq_dmg := float(eq_stats.get("damage", dmg)) if not eq_stats.is_empty() else dmg
			var eq_rof := 1.0 / _shot_time(eq_stats, delay) if not eq_stats.is_empty() else rof
			var reach := float(stats.get("melee_range", 2.6))
			var eq_reach := float(eq_stats.get("melee_range", reach)) if not eq_stats.is_empty() else reach
			lines.append(_cmp_line("Damage (%s)" % dtype, dmg, eq_dmg, "%.0f" % dmg, true, not eq_stats.is_empty()))
			lines.append(_cmp_line("Swing Rate", rof, eq_rof, "%.1f /s" % rof, true, not eq_stats.is_empty()))
			lines.append(_cmp_line("Reach", reach, eq_reach, "%.1f m" % reach, true, not eq_stats.is_empty()))
			lines.append({"text": "Lunge: %.1f m/s   Stagger: %.2fs" % [float(stats.get("melee_lunge", 5.0)),
					float(stats.get("melee_stagger", 0.35))], "color": Bf2Screen.TEXT})
			lines.append({"text": "Shield Disrupt: %.1fs" % float(stats.get("shield_disrupt", 2.5)), "color": Bf2Screen.TEXT})
		else:
			var clip := int(stats.get("rounds_per_clip", 0))
			var heat := float(stats.get("heat_per_shot", 0.0))
			var spread := float(stats.get("yaw_spread", 0.0))
			var speed := float(stats.get("bolt_speed", 0.0))
			var range_m := speed * float(stats.get("bolt_life", 0.0))
			var salvo := int(stats.get("shots_per_salvo", 1))
			var exp_dmg := float(stats.get("explosion_damage", 0.0))

			var eq_dmg := float(eq_stats.get("damage", dmg)) if not eq_stats.is_empty() else dmg
			var eq_rof := 1.0 / _shot_time(eq_stats, delay) if not eq_stats.is_empty() else rof
			var eq_spread := float(eq_stats.get("yaw_spread", spread)) if not eq_stats.is_empty() else spread
			var eq_range := float(eq_stats.get("bolt_speed", speed)) * float(eq_stats.get("bolt_life", float(stats.get("bolt_life", 0.0)))) if not eq_stats.is_empty() else range_m

			lines.append(_cmp_line("Damage (%s)" % dtype, dmg, eq_dmg, "%.0f" % dmg + (" x%d" % salvo if salvo > 1 else ""), true, not eq_stats.is_empty()))
			if exp_dmg > 0:
				lines.append({"text": "Blast: %.0f dmg (%.1f m)" % [exp_dmg, float(stats.get("explosion_outer", 0.0))], "color": Bf2Screen.TEXT})
			var burst := int(stats.get("salvo_count", 1))
			lines.append(_cmp_line("Fire Rate", rof, eq_rof, "%.1f /s" % rof + (" (bursts of %d)" % burst if burst > 1 else ""),
					true, not eq_stats.is_empty()))
			lines.append(_cmp_line("Spread", spread, eq_spread, "%.2f deg" % spread, false, not eq_stats.is_empty()))
			lines.append(_cmp_line("Range", range_m, eq_range, "%.0f m" % range_m, true, not eq_stats.is_empty()))
			if clip > 0:
				lines.append({"text": "Clip: %d  (Reload %.1f s)" % [clip, float(stats.get("reload_time", 1.5))], "color": Bf2Screen.TEXT})
			elif heat > 0:
				# Shots from cold before it overheats firing non-stop (what its heat
				# per shot means, net of cooling between shots: bug report 213), and
				# how long an overheat takes to clear (its reload: a quicker reload
				# shortens it).
				var heat_shots := int(stats.get("heat_shots", 0))
				var recovery := float(stats.get("heat_recovery", 0.0))
				if heat_shots > 0 and recovery > 0:
					lines.append({"text": "Overheats after: %d shots  (Recovers %.1f s)" % [heat_shots, recovery],
							"color": Bf2Screen.TEXT})
				elif heat_shots > 0:
					lines.append({"text": "Overheats after: %d shots" % heat_shots, "color": Bf2Screen.TEXT})
				else:
					lines.append({"text": "Heat / shot: %d%%" % roundi(heat * 100.0), "color": Bf2Screen.TEXT})
		lines.append_array(_handling_lines(stats))
		if def.has("signature"):
			lines.append(signature_line(def["signature"]))

	var mods: Array = stats.get("modifiers", def.get("modifiers", []))
	var eq_map := {}
	for em: Dictionary in eq_stats.get("modifiers", []):
		eq_map[str(em.get("stat_name", ""))] = float(em.get("add", 0.0))
	for m: Dictionary in mods:
		var txt := format_modifier(m)
		var sname := str(m.get("stat_name", ""))
		var add := float(m.get("add", 0.0))
		var col := Bf2Screen.TEXT
		if not eq_stats.is_empty() and absf(add) > 1e-4:
			var diff := add - float(eq_map.get(sname, 0.0))
			if absf(diff) > 1e-4:
				txt += " (%s)" % add_text(sname, diff)
				col = GOOD if diff > 0 else BAD
		lines.append({"text": txt, "color": col})

	# A set piece (docs/DUNGEONS.md, E5): its set, its pieces and the bonuses
	# by how many are worn.
	var item_set: Dictionary = def.get("set", {})
	if not item_set.is_empty():
		var pieces: PackedStringArray = item_set.get("pieces", PackedStringArray())
		lines.append({"text": "%s set (%d pieces)" % [str(item_set.get("name", "")), pieces.size()],
				"color": Bf2Screen.ACCENT})
		for b: Dictionary in item_set.get("bonuses", []):
			lines.append({"text": "  %d worn: %s" % [int(b.get("pieces", 2)), format_modifier(b)], "color": Bf2Screen.DIM})
	if bool(def.get("no_trade", false)) and kind != "quest":
		lines.append({"text": "No Trade", "color": Bf2Screen.DIM})

	if not equipped_def.is_empty():
		lines.append({"text": "Equipped: %s" % item_name(equipped_def, equipped_inst), "color": Bf2Screen.DIM})
	return lines


# "On hit: Burning (12 laser dmg/s, -20% Run Speed) for 3s, 35% chance".
## A carried companion's lines (SwbfoCharacterStore.companion_item): its Mk,
## grade (in its color) and lean; the level fielding it needs; progress to
## its next Mk; its enhancements (and empty slots); its perk picks. docs/COMPANIONS.md, 8.
static func companion_lines(c: Dictionary) -> Array:
	var out: Array = []
	if c.is_empty():
		return out
	var mark := clampi(int(c.get("mark", 0)), 0, 10)
	var lean := str(c.get("lean", ""))
	out.append({"text": "Companion: Mk %s  ·  %s  ·  %s" % [MARK_NUMERALS[mark] if mark > 0 else "0",
			str(c.get("grade_name", "Standard")), lean if lean != "" else "its lean rolled when unpacked"],
			"color": ItemGrade.color_of(int(c.get("grade", 1)))})
	var prof := "Droid Operations" if bool(c.get("droid", false)) else "Creature Handler"
	if mark > 0:
		out.append({"text": "Fielding it needs %s %d" % [prof, mark * 10], "color": Bf2Screen.ACCENT})
	var cost := int(c.get("mark_cost", 0))
	if mark < 10 and cost > 0 and float(c.get("mark_xp", 0.0)) > 0.0:
		out.append({"text": "Toward Mk %s: %d / %d" % [MARK_NUMERALS[mark + 1], floori(float(c.get("mark_xp", 0.0))), cost],
				"color": Bf2Screen.DIM})
	var sockets := int(c.get("sockets", 0))
	if sockets > 0:
		out.append({"text": socket_text(c.get("augments", PackedStringArray()), sockets, "Enhancements"), "color": Bf2Screen.ACCENT})
	var picks := int(c.get("perks", 0))
	if picks > 0:
		out.append({"text": "Companion perks: %d picked" % picks, "color": Bf2Screen.TEXT})
	if bool(c.get("mount", false)):
		out.append({"text": "Trained as a mount already", "color": Bf2Screen.DIM})
	return out


static func effect_line(e: Dictionary) -> Dictionary:
	var parts: PackedStringArray = []
	var dps := float(e.get("damage_per_second", 0.0))
	if dps > 0.0:
		parts.append("%.0f %s dmg/s" % [dps, str(e.get("damage_type", ""))])
	for m: Dictionary in e.get("modifiers", []):
		parts.append(format_modifier(m))
	var txt := "On hit: %s" % str(e.get("name", ""))
	if not parts.is_empty():
		txt += " (%s)" % ", ".join(parts)
	txt += " for %.1fs" % float(e.get("duration", 0.0))
	var chance := float(e.get("chance", 1.0))
	if chance < 0.999:
		txt += ", %d%% chance" % roundi(chance * 100.0)
	return {"text": txt, "color": Bf2Screen.ACCENT}


# What an item tunes a weapon by (its "knobs", items.h weapon_knobs): ammo's,
# an enhancement module's. "Fire Rate: +10%"; one set outright, "Recoil: 1.5".
static func knob_lines(def: Dictionary) -> Array:
	var out: Array = []
	for k: Dictionary in def.get("knobs", []):
		var v := float(k.get("value", 1.0))
		var label := str(k.get("label", k.get("key", "")))
		if not bool(k.get("multiply", true)):
			out.append({"text": "%s: %s" % [label, String.num(v, 2)], "color": Bf2Screen.TEXT})
			continue
		var good: bool = (v > 1.0) == bool(k.get("higher_better", true))
		out.append({"text": "%s: %+d%%" % [label, roundi((v - 1.0) * 100.0)], "color": GOOD if good else BAD})
	return out


# A weapon's handling beyond damage, where it isn't standard.
static func _handling_lines(stats: Dictionary) -> Array:
	var out: Array = []
	var head := float(stats.get("headshot_multiplier", 2.0))
	if absf(head - 2.0) > 1e-3:
		out.append({"text": "Headshots: x%.2f" % head, "color": GOOD if head > 2.0 else BAD})
	var crit := float(stats.get("crit_chance", 0.0))
	if crit > 0.0:
		out.append({"text": "Critical hits: %d%% for x%.2f" % [roundi(crit * 100.0), float(stats.get("crit_multiplier", 1.5))],
				"color": GOOD})
	for entry: Array in [["vehicle_factor", "Vs Vehicles"], ["shield_factor", "Vs Shields"]]:
		var f := float(stats.get(entry[0], 1.0))
		if absf(f - 1.0) > 1e-3:
			out.append({"text": "%s: %+d%%" % [entry[1], roundi((f - 1.0) * 100.0)], "color": GOOD if f > 1.0 else BAD})
	# Against armor: in full on a whole heavy kit, less on lighter armor.
	var armor := float(stats.get("armor_factor", 1.0))
	if absf(armor - 1.0) > 1e-3:
		out.append({"text": "Vs Heavy Armor: %+d%% (less vs lighter)" % roundi((armor - 1.0) * 100.0),
				"color": GOOD if armor > 1.0 else BAD})
	var swap := float(stats.get("swap_time", 0.4))
	if absf(swap - 0.4) > 1e-3:
		out.append({"text": "Swap: %.2fs" % swap, "color": GOOD if swap < 0.4 else BAD})
	var aim := float(stats.get("aim_speed", 1.0))
	if absf(aim - 1.0) > 1e-3:
		out.append({"text": "Aim Speed: %+d%%" % roundi((aim - 1.0) * 100.0), "color": GOOD if aim > 1.0 else BAD})
	var recoil := float(stats.get("recoil", 0.0))
	if recoil > 0.0:
		out.append({"text": "Recoil: %.1f deg" % recoil, "color": Bf2Screen.TEXT})
	if stats.has("hit_effect"):
		out.append(effect_line(stats["hit_effect"]))
	return out


# A shot's time to the next, firing non-stop: a burst gun's shots within a
# burst and between two, averaged (core::full_rate_shot_time).
static func _shot_time(stats: Dictionary, fallback: float) -> float:
	return maxf(0.01, float(stats.get("shot_time", stats.get("shot_delay", fallback))))


# What a weapon alone does (docs/WEAPONS.md, Signatures).
static func signature_line(sig: Dictionary) -> Dictionary:
	return {"text": "%s: %s" % [sig.get("name", ""), sig.get("description", "")], "color": Bf2Screen.ACCENT}


static func _cmp_line(label: String, val: float, eq_val: float, val_str: String, higher_better: bool, has_eq: bool) -> Dictionary:
	var txt := "%s: %s" % [label, val_str]
	var col := Bf2Screen.TEXT
	if has_eq and absf(val - eq_val) > 0.05:
		var better := (val > eq_val) if higher_better else (val < eq_val)
		var diff := val - eq_val
		txt += " (%s%.1f)" % ["+" if diff > 0 else "", diff]
		col = GOOD if better else BAD
	return {"text": txt, "color": col}


# Draws the tooltip box: by the mouse at `at`, or, given `beside` (an
# equipped slot: bug report 203), next to that rect without covering it.
# Returns the box as drawn (an empty Rect2 when nothing was).
static func draw(screen: Control, at: Vector2, title: String, lines: Array,
		title_color: Color = Bf2Screen.ACCENT, beside: Rect2 = Rect2()) -> Rect2:
	if screen.art == null or lines.is_empty():
		return Rect2()
	var u: float = screen.u
	var w := 270.0 * u
	var line_h := 16.0 * u
	# Long lines (a description) wrap to the box's width.
	var rows: Array = []  # [text, color]
	for entry: Dictionary in lines:
		for row in wrap_rows(screen.art, "gamefont_tiny", str(entry["text"]), w - 20 * u, u):
			rows.append([row, entry["color"]])
	var title_rows := wrap_rows(screen.art, "gamefont_small", title, w - 20 * u, u)
	var title_h := 20.0 * title_rows.size() + 8.0
	var h := (title_h + 6.0 + rows.size() * 16.0) * u
	var pos: Vector2
	if beside.size != Vector2.ZERO:
		pos = place_beside(screen.size, u, beside, Vector2(w, h))
	else:
		pos = at + Vector2(14, 14) * u
		if pos.x + w > screen.size.x - 8 * u:
			pos.x = at.x - w - 10 * u
		if pos.y + h > screen.size.y - 8 * u:
			pos.y = screen.size.y - h - 8 * u
		pos.x = maxf(8 * u, pos.x)
		pos.y = maxf(8 * u, pos.y)
	var box := Rect2(pos, Vector2(w, h))
	screen.frame(box, "border_popup")
	for i in title_rows.size():
		screen.text("gamefont_small", title_rows[i], Vector2(box.position.x + 10 * u, box.position.y + (8 + 20 * i) * u),
				"Left", title_color)
	var y := box.position.y + title_h * u
	for row: Array in rows:
		screen.text("gamefont_tiny", row[0], Vector2(box.position.x + 10 * u, y), "Left", row[1])
		y += line_h
	return box


# Where a box of `box_size` goes beside `anchor` on a screen of `screen_size`
# (8 units in from its edges): to its right, else its left, top edges level
# and kept on screen; where neither side has room, under it, else over it.
# It never covers the anchor unless the screen is too small for anywhere.
static func place_beside(screen_size: Vector2, u: float, anchor: Rect2, box_size: Vector2) -> Vector2:
	var margin := 8.0 * u
	var gap := 6.0 * u
	var lo := Vector2(margin, margin)
	var hi := Vector2(maxf(margin, screen_size.x - box_size.x - margin),
			maxf(margin, screen_size.y - box_size.y - margin))
	var y := clampf(anchor.position.y, lo.y, hi.y)
	var right := anchor.end.x + gap
	if right <= hi.x:
		return Vector2(right, y)
	var left := anchor.position.x - gap - box_size.x
	if left >= lo.x:
		return Vector2(left, y)
	var x := clampf(anchor.position.x, lo.x, hi.x)
	var below := anchor.end.y + gap
	if below <= hi.y:
		return Vector2(x, below)
	return Vector2(x, clampf(anchor.position.y - gap - box_size.y, lo.y, hi.y))


# `text` broken at spaces into rows no wider than `width` (pixels) in a
# Battlefront font at `scale`.
static func wrap_rows(art: RefCounted, font: String, text: String, width: float, scale: float) -> PackedStringArray:
	var rows := PackedStringArray()
	var row := ""
	for word in text.split(" ", false):
		var candidate := word if row == "" else row + " " + word
		if row != "" and art.text_width(font, candidate, scale) > width:
			rows.append(row)
			row = word
		else:
			row = candidate
	if row != "" or rows.is_empty():
		rows.append(row)
	return rows
