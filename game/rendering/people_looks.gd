extends RefCounted
# Civilians' fixed colours (game/hubs/people_looks.ini, edited in the Roster
# Editor's Civilians tab, tools/roster): a planet's look (a Galaxies mobile
# template) can fix some of its customization variables, each to one entry of
# its palette, instead of the random roll each person gets (SwgColors.apply's
# seed). A variable every material of the body shares (its skin) is named as
# it is ("index_color_skin"); one a worn piece has of its own, by the piece's
# material and the variable ("shirt_s27_hsb14/index_color_1"). What isn't
# fixed still varies.
#
#   [people_look]
#   Planet = tatooine        ; its terrain bake's name (galaxy.ini Bake)
#   Template = object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff
#   Colors = index_color_skin=3 shirt_s27_hsb14/index_color_1=124

const PATH := "res://hubs/people_looks.ini"

static var _mutex := Mutex.new()
static var _table := {}  # "planet|template" -> {key: index}
static var _read := false


# The fixed colours of `template` on the planet whose bake is `bake`
# ("imported_assets/terrain/tatooine", or its last part): {} if none.
static func fixed(bake: String, template: String) -> Dictionary:
	_mutex.lock()
	if not _read:
		_table = parse(FileAccess.get_file_as_string(PATH) if FileAccess.file_exists(PATH) else "")
		_read = true
	var found: Dictionary = _table.get(bake.get_file().to_lower() + "|" + template, {})
	_mutex.unlock()
	return found


# The file's text as {"planet|template": {key: index}}.
static func parse(text: String) -> Dictionary:
	var out := {}
	var section := {}
	var sections: Array[Dictionary] = []
	for raw: String in text.split("\n"):
		var line := raw.strip_edges()
		if line.is_empty() or line.begins_with(";") or line.begins_with("#"):
			continue
		if line.begins_with("["):
			section = {"kind": line.trim_prefix("[").trim_suffix("]").strip_edges()}
			sections.append(section)
			continue
		var at := line.find("=")
		if at > 0 and not section.is_empty():
			section[line.substr(0, at).strip_edges()] = line.substr(at + 1).strip_edges()
	for s: Dictionary in sections:
		if s.get("kind") != "people_look" or not s.has("Planet") or not s.has("Template"):
			continue
		var colors := {}
		for pair: String in String(s.get("Colors", "")).split(" ", false):
			var kv := pair.split("=")
			if kv.size() == 2 and kv[1].is_valid_int():
				colors[kv[0]] = int(kv[1])
		out[String(s["Planet"]).to_lower() + "|" + String(s["Template"])] = colors
	return out
