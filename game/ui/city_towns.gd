extends RefCounted
# The galaxy's towns, for city reputation (the quest log's Standing tab, bug
# report 235). Read as core's load_hub reads them: each [planet] of
# game/hubs/galaxy.ini, its hub file's own town first ([hub] Name, Center or
# else Spawn, Radius 700) and then each Town = <file> in [hub] that has a
# [town] (Name, Center, Radius 400). Positions are Galaxies x z, kept in game
# space (x negated). A town's id is its file's stem, and its reputation the
# character's "town:<id>" (core::town_reputation_key), which the server sends
# with the rest of the standing (SwbfoClient.get_reputation()).

const GALAXY := "res://hubs/galaxy.ini"
const PREFIX := "town:"

static var _towns: Array = []
static var _read := false


# Every town: [{id, name, planet, bake, center: Vector2 (game x z), radius}],
# planet by planet in galaxy.ini's order, each hub's own town first.
static func all() -> Array:
	if not _read:
		_towns = read(GALAXY)
		_read = true
	return _towns


static func read(galaxy_path: String) -> Array:
	var out := []
	var dir := galaxy_path.get_base_dir()
	for planet: Dictionary in sections(_text(galaxy_path)):
		if planet["kind"] != "planet" or _first(planet, "Hub") == "":
			continue
		var planet_name := _first(planet, "Name")
		var bake := _first(planet, "Bake").get_file().to_lower()
		var hub_path := dir.path_join(_first(planet, "Hub"))
		var main := {}
		for s: Dictionary in sections(_text(hub_path)):
			if s["kind"] == "hub":
				main = s
				break
		if main.is_empty():
			continue
		var center := _first(main, "Center")
		out.append({"id": hub_path.get_file().get_basename(), "name": _first(main, "Name"), "planet": planet_name,
				"bake": bake, "center": _point(center if center != "" else _first(main, "Spawn")),
				"radius": maxf(50.0, _number(_first(main, "Radius"), 700.0))})
		for file: String in _all(main, "Town"):
			var town_path := hub_path.get_base_dir().path_join(file)
			for s: Dictionary in sections(_text(town_path)):
				if s["kind"] != "town":
					continue
				out.append({"id": town_path.get_file().get_basename(), "name": _first(s, "Name", "Town"),
						"planet": planet_name, "bake": bake, "center": _point(_first(s, "Center")),
						"radius": maxf(50.0, _number(_first(s, "Radius"), 400.0))})
				break
	return out


# The town whose ground `position` (game space) is on, on the planet whose
# terrain bake is `bake` (SwbfoClient.get_bake(): ".../tatooine"): its id,
# or "" out in the wilds (or in a match).
static func town_here(bake: String, position: Vector3) -> String:
	var world := bake.get_file().to_lower()
	var best := ""
	var best_d := INF
	for t: Dictionary in all():
		var b := str(t["bake"])
		if world == "" or (world != b and world.get_slice("_", 0) != b):
			continue
		var d := Vector2(position.x, position.z).distance_to(t["center"]) - float(t["radius"])
		if d <= 0.0 and d < best_d:
			best = str(t["id"])
			best_d = d
	return best


# The Standing tab's city rows: every town `reputation` (get_reputation()'s)
# holds any standing with, and the one you stand in (`here`'s id) even at
# none, each {id, name, planet, value, here}, by planet and then town. A
# town no planet's files name (an instance's) goes last, under "Elsewhere".
static func rows(reputation: Dictionary, here: String) -> Array:
	var by_id := {}
	for t: Dictionary in all():
		by_id[str(t["id"])] = t
	var out := []
	var seen := {}
	for key: Variant in reputation:
		var k := str(key)
		if not k.begins_with(PREFIX):
			continue
		var id := k.substr(PREFIX.length())
		var value := int(reputation[key])
		if value == 0 and id != here:
			continue
		out.append(_row(by_id, id, value, here))
		seen[id] = true
	if here != "" and not seen.has(here):
		out.append(_row(by_id, here, 0, here))
	out.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		var pa := str(a["planet"])
		var pb := str(b["planet"])
		if pa != pb:
			if pa == "" or pb == "":
				return pb == ""  # (Elsewhere last)
			return pa.naturalnocasecmp_to(pb) < 0
		return str(a["name"]).naturalnocasecmp_to(str(b["name"])) < 0)
	return out


static func _row(by_id: Dictionary, id: String, value: int, here: String) -> Dictionary:
	var t: Dictionary = by_id.get(id, {})
	return {"id": id, "name": str(t.get("name", id.replace("_", " ").capitalize())), "planet": str(t.get("planet", "")),
			"value": value, "here": id == here}


# An ini file's sections, as core's Ini reads them (whole-line ; and #
# comments): [{kind, values: [[key, value], ...]}], repeated keys kept.
static func sections(text: String) -> Array:
	var out := []
	var section := {}
	for raw: String in text.split("\n"):
		var line := raw.strip_edges()
		if line.is_empty() or line.begins_with(";") or line.begins_with("#"):
			continue
		if line.begins_with("["):
			section = {"kind": line.trim_prefix("[").trim_suffix("]").strip_edges().to_lower(), "values": []}
			out.append(section)
			continue
		var at := line.find("=")
		if at > 0 and not section.is_empty():
			(section["values"] as Array).append([line.substr(0, at).strip_edges(), line.substr(at + 1).strip_edges()])
	return out


static func _first(section: Dictionary, key: String, fallback := "") -> String:
	for kv: Array in section["values"]:
		if str(kv[0]).nocasecmp_to(key) == 0:
			return str(kv[1])
	return fallback


static func _all(section: Dictionary, key: String) -> PackedStringArray:
	var out := PackedStringArray()
	for kv: Array in section["values"]:
		if str(kv[0]).nocasecmp_to(key) == 0:
			out.append(str(kv[1]))
	return out


# "x z" (Galaxies) in game space: (-x, z).
static func _point(value: String) -> Vector2:
	var parts := value.split(" ", false)
	if parts.size() < 2 or not parts[0].is_valid_float() or not parts[1].is_valid_float():
		return Vector2.ZERO
	return Vector2(-float(parts[0]), float(parts[1]))


static func _number(value: String, fallback: float) -> float:
	return float(value) if value.is_valid_float() else fallback


static func _text(path: String) -> String:
	return FileAccess.get_file_as_string(path) if FileAccess.file_exists(path) else ""
