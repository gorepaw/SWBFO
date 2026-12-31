# No named person or outlaw is drawn as a bare body (admin reports 371 and
# 385: Porcellus at Jabba's and Barada at Wayfar stood naked). Galaxies'
# server dressed its theme-park people, so a template can be only a body:
# a species' (hum_m.sat) or one of its own (barada.sat: his head, arms and
# body, bare skin). export-people dresses them from its named_npc_outfit
# (tools/swg/city_export.cpp). This reads every person the hub files place
# ([npc], [crowd], [bandit_type], [ward_type] Templates and quest Followers,
# game/hubs/ and below) in its exported model (any planet's people/) and
# fails on a humanoid one whose meshes are all its body's (a "<x>_body" mesh,
# the rest "<x>..." or hair). A Wookiee's body is his fur, so he isn't bare.
#
#   godot --headless --path game --script res://tests/people_dressed_test.gd
extends SceneTree

const TERRAIN := "res://imported_assets/terrain/"
const PERSON_SECTIONS := ["npc", "crowd", "bandit_type", "ward_type"]
const COVERED_BY_BODY := ["wke_"]  # a Wookiee's fur

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


# Every .ini under `dir`.
func _ini_files(dir: String, out: Array) -> void:
	var d := DirAccess.open(dir)
	if d == null:
		return
	for sub in d.get_directories():
		_ini_files(dir.path_join(sub), out)
	for file in d.get_files():
		if file.ends_with(".ini"):
			out.append(dir.path_join(file))


# template -> the first file that places it.
func _people(files: Array) -> Dictionary:
	var out := {}
	for path: String in files:
		var section := ""
		for raw in FileAccess.get_file_as_string(path).split("\n"):
			var line := raw.strip_edges()
			if line.begins_with("["):
				section = line.trim_prefix("[").trim_suffix("]")
				continue
			var eq := line.find("=")
			if line.begins_with(";") or eq < 0:
				continue
			var key := line.substr(0, eq).strip_edges()
			var value := line.substr(eq + 1).strip_edges()
			if not value.begins_with("object/"):
				continue
			if (key == "Template" and section in PERSON_SECTIONS) or key == "Follower":
				if not out.has(value):
					out[value] = path
	return out


# A template's exported model on any planet, "" if none.
func _model(template: String, planets: PackedStringArray) -> String:
	var stem := template.get_file().get_basename().trim_prefix("shared_")
	for planet in planets:
		var path := TERRAIN.path_join(planet).path_join("people").path_join(stem + ".gltf")
		if FileAccess.file_exists(path):
			return path
	return ""


# The body's meshes alone ("" if dressed, not humanoid or covered by its body),
# else their names.
func _bare(gltf: Dictionary) -> String:
	var joints := {}
	for node: Dictionary in gltf.get("nodes", []):
		joints[str(node.get("name", ""))] = true
	if not (joints.has("lThigh") and joints.has("spine1")):
		return ""  # a creature, a droid
	var names: Array = []
	for mesh: Dictionary in gltf.get("meshes", []):
		var mesh_name := str(mesh.get("name", ""))
		var lod := mesh_name.rfind("_l")
		if lod > 0 and mesh_name.substr(lod + 2).is_valid_int():
			mesh_name = mesh_name.substr(0, lod)
		names.append(mesh_name)
	var body := ""
	for mesh_name: String in names:
		if mesh_name.ends_with("_body"):
			body = mesh_name.trim_suffix("_body")
	if body.is_empty():
		return ""  # one mesh that is the whole look (Bib Fortuna), or dressed (the body hidden)
	for covered: String in COVERED_BY_BODY:
		if body.begins_with(covered):
			return ""
	for mesh_name: String in names:
		if not mesh_name.begins_with(body) and not mesh_name.contains("hair"):
			return ""
	return " ".join(names)


func _init() -> void:
	var files: Array = []
	_ini_files("res://hubs", files)
	var people := _people(files)
	_check(people.size() > 100, "the hub files place people: %d" % people.size())
	var planets := DirAccess.get_directories_at(TERRAIN)
	var checked := 0
	for template: String in people:
		var path := _model(template, planets)
		if path.is_empty():
			continue
		var gltf: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
		if not (gltf is Dictionary):
			_check(false, "%s: can't read %s" % [template, path])
			continue
		checked += 1
		var bare := _bare(gltf)
		_check(bare.is_empty(), "%s (%s) is drawn bare: %s (%s; give it an outfit in named_npc_outfit)"
				% [template, people[template].trim_prefix("res://"), bare, path.trim_prefix("res://")])
	_check(checked > 100, "people's models found: %d (run rebuild_imported_assets.py)" % checked)
	_check(_model("object/mobile/shared_barada.iff", planets) != "", "Barada's model is exported (Tatooine's people)")
	# The rule itself, on models as export-people writes them.
	var joints := [{"name": "root"}, {"name": "lThigh"}, {"name": "spine1"}]
	var bare_body := {"nodes": joints, "meshes": [{"name": "barada_l0"}, {"name": "barada_arms_l0"}, {"name": "barada_body_l0"}]}
	_check(not _bare(bare_body).is_empty(), "Barada's body alone is bare")
	var hair_only := {"nodes": joints, "meshes": [{"name": "hum_m_body_l0"}, {"name": "hum_m_head_l0"}, {"name": "hum_m_hair_s23_l0"}]}
	_check(not _bare(hair_only).is_empty(), "a body with only hair is bare")
	var dressed := {"nodes": joints, "meshes": [{"name": "barada_l0"}, {"name": "shirt_s16_m_l0"}, {"name": "pants_s08_m_l0"}]}
	_check(_bare(dressed).is_empty(), "Barada dressed isn't")
	var underwear := {"nodes": joints, "meshes": [{"name": "hum_m_body_l0"}, {"name": "underwear_top_m_l0"}]}
	_check(_bare(underwear).is_empty(), "a body with something worn isn't")
	var wookiee := {"nodes": joints, "meshes": [{"name": "wke_m_body_l0"}, {"name": "wke_m_head_l0"}]}
	_check(_bare(wookiee).is_empty(), "a Wookiee's fur covers him")
	var whole := {"nodes": joints, "meshes": [{"name": "bib_fortuna_l0"}]}
	_check(_bare(whole).is_empty(), "one mesh that is the whole look isn't bare")
	var creature := {"nodes": [{"name": "root"}], "meshes": [{"name": "bantha_body_l0"}]}
	_check(_bare(creature).is_empty(), "a creature isn't a person")
	print("people_dressed_test: %d people checked, " % checked, "FAILED %d" % _failures if _failures else "ok")
	quit(1 if _failures else 0)
