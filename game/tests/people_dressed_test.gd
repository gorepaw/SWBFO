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
# And each walks with the walk for its sex (export-people's walks_as_woman):
# a body whose meshes say a woman ("hum_f_head", "aqualish_f_01", not its
# hair or clothes) with the women's walk, as long as Kaja Or'Zee's (hum_f),
# a man's with the men's, as long as Huff Darklighter's (hum_m). WOMEN are on
# bodies of their own, whose names don't say; MEN and their WOMEN_TAGGED_MALE
# opposites are those Galaxies' templates mis-tag, whose bodies decide.
#
#   godot --headless --path game --script res://tests/people_dressed_test.gd
extends SceneTree

const TERRAIN := "res://imported_assets/terrain/"
const PERSON_SECTIONS := ["npc", "crowd", "bandit_type", "ward_type"]
const COVERED_BY_BODY := ["wke_"]  # a Wookiee's fur
# The owner, 2026-12-31: "give those five women the women's walk" (they
# walked as men: Mara Jade, Leia Organa, Mon Mothma, the Aqualish women and
# Bela Vistal's marksman trainer, an Aqualish woman).
const WOMEN := ["mara_jade", "leia_organa", "mon_mothma", "charal", "gethzerion"]  # bodies of their own
const FIVE_WOMEN := ["object/mobile/shared_mara_jade.iff", "object/mobile/shared_leia_organa.iff",
		"object/mobile/shared_mon_mothma.iff", "object/mobile/shared_dressed_commoner_tatooine_aqualish_female_01.iff",
		"object/mobile/shared_dressed_marksman_trainer_03.iff"]
# Tagged female in Galaxies' templates, on men's bodies (bith_m, nikto_m).
const TAGGED_FEMALE_MEN := ["object/mobile/shared_dressed_commoner_tatooine_bith_male_01.iff",
		"object/mobile/shared_dressed_rebel_trooper_bith_m_01.iff", "object/mobile/shared_dressed_artisan_trainer_03.iff"]
# Tagged male, on women's bodies (hum_f, marauder_f, rod_f).
const TAGGED_MALE_WOMEN := ["object/mobile/shared_dressed_cantina_girl.iff",
		"object/mobile/shared_dressed_sayormi_witch_01.iff", "object/mobile/shared_dressed_deathstar_debris_cultist_rod_f_01.iff"]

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


# Its "walk" clip's length in seconds, -1 if none.
func _walk(gltf: Dictionary) -> float:
	for animation: Dictionary in gltf.get("animations", []):
		if str(animation.get("name", "")) != "walk":
			continue
		var length := 0.0
		for sampler: Dictionary in animation.get("samplers", []):
			var times: Dictionary = gltf["accessors"][int(sampler["input"])]
			length = maxf(length, float(times.get("max", [0.0])[0]))
		return length
	return -1.0


# "f" or "m" by its body's meshes (or WOMEN), "" if they don't say.
func _sex(stem: String, gltf: Dictionary) -> String:
	if stem in WOMEN:
		return "f"
	var sexed := RegEx.create_from_string("^[a-z]+_([fm])(_|$)")
	var found := {}
	for mesh: Dictionary in gltf.get("meshes", []):
		var mesh_name := str(mesh.get("name", ""))
		if mesh_name.contains("hair"):
			continue
		var m := sexed.search(mesh_name)
		if m != null:
			found[m.get_string(1)] = true
	return found.keys()[0] if found.size() == 1 else ""


func _read(path: String) -> Dictionary:
	var gltf: Variant = JSON.parse_string(FileAccess.get_file_as_string(path)) if not path.is_empty() else null
	return gltf if gltf is Dictionary else {}


func _init() -> void:
	var files: Array = []
	_ini_files("res://hubs", files)
	var people := _people(files)
	_check(people.size() > 100, "the hub files place people: %d" % people.size())
	var planets := DirAccess.get_directories_at(TERRAIN)
	var checked := 0
	var walks := 0
	var woman_walk := _walk(_read(_model("object/mobile/shared_kaja_orzee.iff", planets)))
	var man_walk := _walk(_read(_model("object/mobile/shared_huff_darklighter.iff", planets)))
	_check(woman_walk > 0 and man_walk > 0 and absf(woman_walk - man_walk) > 0.01,
			"the women's and men's walks tell apart: %.4f, %.4f s" % [woman_walk, man_walk])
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
		var sex := _sex(path.get_file().get_basename(), gltf)
		var walk := _walk(gltf)
		var person_joints := {}
		for node: Dictionary in gltf.get("nodes", []):
			person_joints[str(node.get("name", ""))] = true
		if sex.is_empty() or walk < 0 or not (person_joints.has("lThigh") and person_joints.has("spine1")):
			continue
		walks += 1
		var expected := woman_walk if sex == "f" else man_walk
		_check(absf(walk - expected) < 0.001, "%s (%s) walks as a %s: its walk is %.4f s, not %.4f (walks_as_woman)"
				% [template, people[template].trim_prefix("res://"), "woman" if sex == "f" else "man", walk, expected])
	_check(checked > 100, "people's models found: %d (run rebuild_imported_assets.py)" % checked)
	_check(walks > 100, "people's walks checked: %d" % walks)
	# By name: the five women, and the mis-tagged templates their bodies decide.
	for group: Array in [[FIVE_WOMEN, woman_walk, "woman"], [TAGGED_MALE_WOMEN, woman_walk, "woman"],
			[TAGGED_FEMALE_MEN, man_walk, "man"]]:
		for template: String in group[0]:
			var walk := _walk(_read(_model(template, planets)))
			_check(absf(walk - float(group[1])) < 0.001, "%s walks as a %s: %.4f s" % [template, group[2], walk])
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
	_check(_sex("leia_organa", {"meshes": [{"name": "leia_l0"}, {"name": "dress_s07_f_l0"}]}) == "f", "Leia is a woman")
	_check(_sex("x", {"meshes": [{"name": "aqualish_f_01_l0"}, {"name": "shirt_s24_f_l0"}]}) == "f",
			"an Aqualish woman's body says so")
	_check(_sex("x", {"meshes": [{"name": "rod_m_head_l0"}, {"name": "armor_padded_s01_boots_f_l0"}]}) == "m",
			"a Rodian man in women's armor is a man")
	_check(_sex("x", {"meshes": [{"name": "twk_f_head_l0"}, {"name": "twk_m_hair_s02_l0"}, {"name": "robe_s12_m_l0"}]}) == "f",
			"a Twi'lek woman in men's hair and robe is a woman")
	_check(_sex("x", {"meshes": [{"name": "bib_fortuna_l0"}]}) == "", "a one-off body doesn't say")
	print("people_dressed_test: %d people checked (%d walks), " % [checked, walks], "FAILED %d" % _failures if _failures else "ok")
	quit(1 if _failures else 0)
