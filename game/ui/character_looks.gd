# What a character wears in the Load Character screen's preview
# (character_preview.gd): {worn (core resolve_worn_models' csv, or
# "override:<gltf>" for a bodysuit), weapon (its model under
# imported_assets), anim_set (how it's held), source}.
#
# The list on this computer has only a character's body (name, species,
# gender, appearance); a server keeps its gear, and nothing comes from a
# server before a character is chosen. So the game remembers what its own
# character wore each time that changes in the open world (game_session.gd
# calls remember), in user://character_looks.json by server and name, and
# the preview shows that ("seen"). A character never seen since, but played
# in a game hosted here, is dressed from this computer's database, which
# keeps that game's gear ("store"); one never played, in the starting gear
# picked in the creator (its appearance's "starter"), as the creator showed
# it, or plain clothes ("starter").
extends RefCounted

static var path := "user://character_looks.json"  # (a test points it elsewhere)
const LOCAL := "local"  # the server key of a game hosted on this computer

static var _last := ""          # the last look remembered (written only when it changes)
static var _catalog_models := {}  # item id -> model, from the store's catalog (loaded once)
static var _catalog_anims := {}   # item id -> how it's held (a weapon's anim_set)
static var _starter_options := {}  # SwbfoCharacterStore.starter_kit_options() (read once)


static func _server_key(server: String) -> String:
	return server if server != "" else LOCAL


static func _read() -> Dictionary:
	if not FileAccess.file_exists(path):
		return {}
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	return parsed if parsed is Dictionary else {}


static func _write(data: Dictionary) -> void:
	var file := FileAccess.open(path, FileAccess.WRITE)
	if file != null:
		file.store_string(JSON.stringify(data, "\t"))


# The character `name`, on `server` ("" for a game hosted here), wears
# `worn` and holds `weapon` (as `anim_set`). Called every frame in the open
# world; writes only when something changed. Nothing worn at all is taken
# for not knowing yet (the first frames), and no weapon (put away to swim
# or perform) keeps the one it had.
static func remember(server: String, name: String, worn: String, weapon: String, anim_set: String) -> void:
	if name == "" or worn == "":
		return
	var key := "|".join([server, name, worn, weapon, anim_set])
	if key == _last:
		return
	_last = key
	var data := _read()
	var section: Dictionary = data.get(_server_key(server), {})
	var old: Dictionary = section.get(name.to_lower(), {})
	if weapon == "" and not old.is_empty():
		weapon = str(old.get("weapon", ""))
		anim_set = str(old.get("anim_set", anim_set))
	var look := {"worn": worn, "weapon": weapon, "anim_set": anim_set}
	if old.get("worn") == look["worn"] and old.get("weapon") == look["weapon"] and old.get("anim_set") == look["anim_set"]:
		return
	look["at"] = int(Time.get_unix_time_from_system())
	section[name.to_lower()] = look
	data[_server_key(server)] = section
	_write(data)


# What `name` was last seen wearing on `server`, else on any server (the
# latest), or {}.
static func recall(server: String, name: String) -> Dictionary:
	var data := _read()
	var lname := name.to_lower()
	var exact: Dictionary = (data.get(_server_key(server), {}) as Dictionary).get(lname, {})
	if not exact.is_empty():
		return exact
	var best := {}
	for section: Variant in data.values():
		if not (section is Dictionary):
			continue
		var look: Variant = (section as Dictionary).get(lname)
		if look is Dictionary and int((look as Dictionary).get("at", 0)) >= int(best.get("at", -1)):
			best = look
	return best


# A character deleted here: its looks go too (a new one by its name starts plain).
static func forget(name: String) -> void:
	var data := _read()
	var changed := false
	for section: Variant in data.values():
		if section is Dictionary and (section as Dictionary).erase(name.to_lower()):
			changed = true
	if changed:
		_write(data)
	_last = ""


# The look to preview `record` (SwbfoCharacterStore.list_characters') in:
# remembered, else from `store`'s own gear, else a new character's clothes.
static func look_for(store: Object, record: Dictionary, server := "") -> Dictionary:
	var seen := recall(server, str(record.get("name", "")))
	if not seen.is_empty():
		seen["source"] = "seen"
		return seen
	var stored := from_store(store, record)
	if not stored.is_empty():
		stored["source"] = "store"
		return stored
	var species := str(record.get("species", "human"))
	var gender := str(record.get("gender", "male"))
	var parsed: Variant = JSON.parse_string(str(record.get("appearance", "")))
	var picked := str((parsed as Dictionary).get("starter", "")) if parsed is Dictionary else ""
	if picked != "":
		var look := starter_look(store, species, gender, parse_choice(picked))
		if str(look.get("worn", "")) != "" or str(look.get("weapon", "")) != "":
			look["source"] = "starter"
			return look
	return {"worn": starter_worn(store, species, gender), "weapon": "", "anim_set": "rifle", "source": "starter"}


# Its active loadout as this computer's database has it (a game hosted
# here): its worn models (core resolve_worn_models, through the store) and
# its primary's model. {} for a character with nothing stored.
static func from_store(store: Object, record: Dictionary) -> Dictionary:
	if store == null or not store.has_method("list_items"):
		return {}
	var id := int(record.get("id", 0))
	var items: Array = store.list_items(id)
	if items.is_empty():
		return {}
	var loadouts: Array = store.list_loadouts(id)
	var loadout: Dictionary = {}
	var active := int(record.get("active_loadout", 0))
	for lo: Dictionary in loadouts:
		if int(lo.get("slot_index", -1)) == active:
			loadout = lo
	if loadout.is_empty() and not loadouts.is_empty():
		loadout = loadouts[0]
	if loadout.is_empty():
		return {}
	_ensure_catalog(store)
	var worn := str(store.worn_models(str(record.get("species", "human")), str(record.get("gender", "male")),
			loadout, items))
	var weapon := ""
	var primary := int(loadout.get("primary_id", 0))
	for item: Dictionary in items:
		if primary != 0 and int(item.get("id", 0)) == primary:
			weapon = str(_catalog_models.get(str(item.get("def_id", "")), ""))
	if weapon != "" and not FileAccess.file_exists("res://imported_assets/" + weapon):
		weapon = ""
	if worn == "" and weapon == "":
		return {}
	return {"worn": worn, "weapon": weapon, "anim_set": "rifle"}


# The plain clothes a new character starts in (core starter_clothes, as the
# creator dresses its stage: character_creator_screen.gd's PLAIN_CLOTHES, a
# Wookiee's and an Ithorian's own), as a worn list.
static func starter_worn(store: Object, species: String, gender: String) -> String:
	if store == null or not store.has_method("get_catalog"):
		return ""
	_ensure_catalog(store)
	var creator: GDScript = load("res://ui/character_creator_screen.gd")
	var own: Dictionary = creator.SPECIES_CLOTHES.get(species, {})
	var clothes: Dictionary = own if not own.is_empty() else creator.PLAIN_CLOTHES
	var hidden: PackedStringArray = PlayerAppearance.species_info(species).get("hidden_slots", PackedStringArray())
	var g := "f" if gender == "female" else "m"
	var out := PackedStringArray()
	for id: String in clothes:
		var model := str(_catalog_models.get(id, ""))
		if model != "" and (not own.is_empty() or not hidden.has(str(clothes[id]))):
			out.append(model.replace("{g}", g))
	return ",".join(out)


# The starting-gear choices (core starter_primaries, starter_armors,
# starter_sidearms, through the store): {primary, armor, sidearm: [{id,
# label, pieces: [{slot, item}]}], unarmored_credits, credits,
# faction_points, ammo, extras}. {} without the extension.
static func starter_options() -> Dictionary:
	if _starter_options.is_empty() and ClassDB.class_exists("SwbfoCharacterStore"):
		_starter_options = SwbfoCharacterStore.starter_kit_options()
	return _starter_options


# "primary,armor,sidearm" (the appearance's "starter", as core
# parse_starter_choice reads it) as {primary, armor, sidearm}; a part left
# out or unknown takes core's default.
static func parse_choice(text: String) -> Dictionary:
	var parts := text.to_lower().replace(" ", "").split(",")
	var out := {"primary": "carbine", "armor": "unarmored", "sidearm": "pistol"}
	var keys := ["primary", "armor", "sidearm"]
	for i in mini(parts.size(), keys.size()):
		if find_option(keys[i], parts[i]).size() > 0:
			out[keys[i]] = parts[i]
	return out


static func format_choice(choice: Dictionary) -> String:
	return "%s,%s,%s" % [choice.get("primary", "carbine"), choice.get("armor", "unarmored"),
			choice.get("sidearm", "pistol")]


# The option `id` of `kind` ("primary", "armor" or "sidearm"), or {}.
static func find_option(kind: String, id: String) -> Dictionary:
	for o: Dictionary in starter_options().get(kind, []):
		if str(o.get("id", "")) == id:
			return o
	return {}


# How a new character looks in the starting gear `choice` ({primary, armor,
# sidearm}) as core's starter kit dresses them (ensure_starter_kit): plain
# clothes under the armor, worn as the world shows them (resolve_worn_models,
# through the store: a Wookiee's own set), holding the primary (or, `held`
# "sidearm", the sidearm). `hide_helmet` leaves the helmet off (the creator,
# while the face is being made). {worn, weapon, anim_set}.
static func starter_look(store: Object, species: String, gender: String, choice: Dictionary,
		held := "primary", hide_helmet := false) -> Dictionary:
	if store == null or not store.has_method("worn_models"):
		return {}
	_ensure_catalog(store)
	var creator: GDScript = load("res://ui/character_creator_screen.gd")
	var own: Dictionary = creator.SPECIES_CLOTHES.get(species, {})
	var clothes: Dictionary = own if not own.is_empty() else creator.PLAIN_CLOTHES
	var gear := {}
	for id: String in clothes:
		gear[str(clothes[id])] = id
	for piece: Dictionary in find_option("armor", str(choice.get("armor", ""))).get("pieces", []):
		gear[str(piece["slot"])] = str(piece["item"])
	if hide_helmet:
		gear.erase("helmet")
	var ids := {}
	var items: Array = []
	for slot: String in gear:
		items.append({"id": items.size() + 1, "def_id": gear[slot]})
		ids[slot] = items.size()
	var worn := str(store.worn_models(species, gender, {"gear_ids": ids}, items))
	var weapon := ""
	var anim_set := "rifle"
	var option := find_option("sidearm" if held == "sidearm" else "primary",
			str(choice.get("sidearm" if held == "sidearm" else "primary", "")))
	var pieces: Array = option.get("pieces", [])
	if not pieces.is_empty():
		var item := str((pieces[0] as Dictionary)["item"])
		weapon = str(_catalog_models.get(item, ""))
		if weapon != "" and not FileAccess.file_exists("res://imported_assets/" + weapon):
			weapon = ""
		anim_set = str(_catalog_anims.get(item, "rifle"))
	return {"worn": worn, "weapon": weapon, "anim_set": anim_set if anim_set != "" else "rifle"}


static func _ensure_catalog(store: Object) -> void:
	if not _catalog_models.is_empty():
		return
	var catalog: Array = store.get_catalog()
	if catalog.is_empty() and store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK:
		catalog = store.get_catalog()
	for def: Dictionary in catalog:
		var model := str(def.get("model", ""))
		if model != "":
			_catalog_models[str(def.get("id", ""))] = model
		if str(def.get("anim_set", "")) != "":
			_catalog_anims[str(def.get("id", ""))] = str(def["anim_set"])
