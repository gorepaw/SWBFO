# The cantinas' scenery (cantinas/*.ini, rendering/cantina_life.gd): every
# venue's building stands where its file says, its places, tables and talks
# all resolve, its people have looks that are exported, no more than the cap,
# each of its lamps gives light (cantinas/lighting.ini), and every game is there
# to play, each at the machine drawn for it. Then Mos Eisley's: it
# hangs in Mos Eisley's cantina and no other; it's built near, drawn only from
# in one of the rooms, its people lit by their rooms, and freed once far;
# sitters are at chair height; a player performing is turned to and applauded
# by those standing, never those sitting, and the watcher joins a dancer;
# drinkers hold a glass and sip; the band holds its instruments and plays only
# while the cantina's music is on and no player's playing; the barman moves.
extends SceneTree

const CantinaLife = preload("res://rendering/cantina_life.gd")
const SwgBuilding = preload("res://rendering/swg_building.gd")
const RoomMood = preload("res://rendering/room_mood.gd")
const ROLES: Array[String] = ["sit", "stand", "chair", "bar", "dance", "watch", "band", "barman", "play", "walk"]
const CITY := "res://imported_assets/terrain/tatooine_city"
# (As game_session.gd gives add_objects the world: its folder, the models named
# from it.)
const WORLD := "imported_assets/terrain"
const AT := Vector3(-3432.3462, 5.0, -4818.1304)

var _building: Node3D
var _life: Node3D
var _camera: Camera3D
var _stage := 0
var _frames := 0
var _failed := false
var _music: Node                     # stands in for audio/music_player.gd


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failed = true
		print("FAIL ", what)


func _initialize() -> void:
	_check_venues()
	_check_hotel()
	_building = SwgBuilding.load_lit(ProjectSettings.globalize_path(CITY + "/thm_tato_cantina.gltf"))
	# (The town's object: its basis as the export gives it.)
	_building.transform = Transform3D(Basis(Vector3(0.7870544, 0, 0.6168836), Vector3(0, 1, 0),
			Vector3(-0.6168836, 0, 0.7870544)), AT)
	root.add_child(_building)
	CantinaLife.hang(_building, "tatooine_city/thm_tato_cantina.gltf", WORLD)
	_check(_building.get_node_or_null("cantina_life") != null, "not hung from the world's folder")
	_building.get_node("cantina_life").free()
	CantinaLife.hang(_building, "naboo_city/thm_tato_cantina.gltf", WORLD)
	_check(_building.get_node_or_null("cantina_life") == null, "hung on another planet")
	var away := _building.position
	_building.position = away + Vector3(400, 0, 0)
	CantinaLife.hang(_building, "tatooine_city/thm_tato_cantina.gltf", WORLD)
	_check(_building.get_node_or_null("cantina_life") == null, "hung in another town's cantina")
	_building.position = away
	CantinaLife.hang(_building, "tatooine_city/thm_tato_cantina.gltf", WORLD)
	_life = _building.get_node_or_null("cantina_life")
	_check(_life != null, "not hung in Mos Eisley's")
	var script := GDScript.new()
	script.source_code = """extends Node
var paused := false
var duck := 0.0
var context := {"kind": "cantina"}
var track := {"tags": ["cantina"]}
func get_context() -> Dictionary: return context
func current() -> Dictionary: return track
"""
	script.reload()
	_music = script.new()
	_music.name = "SwbfoMusic"
	root.add_child(_music)
	_camera = Camera3D.new()
	root.add_child(_camera)
	_camera.make_current()


# Every venue's file, without building it.
func _check_venues() -> void:
	var looks := {}  # every look some planet has (game_session.gd borrows)
	for city in DirAccess.get_directories_at("res://imported_assets/terrain"):
		for file in DirAccess.get_files_at("res://imported_assets/terrain/" + city + "/people"):
			if file.get_extension() == "gltf":
				looks[file.get_basename()] = true
	var objects := {}
	var games := _games()
	var venues := CantinaLife.venues()
	_check(venues.size() >= 46, "only %d venues" % venues.size())
	for venue: Dictionary in venues:
		var ini: ConfigFile = venue["ini"]
		var file: String = venue["file"]
		var bake := str(ini.get_value("cantina", "bake"))
		var model := str(ini.get_value("cantina", "model"))
		var at: Vector2 = ini.get_value("cantina", "at")
		if not objects.has(bake):
			objects[bake] = JSON.parse_string(FileAccess.get_file_as_string(
					"res://imported_assets/terrain/" + bake + ".objects.json"))["objects"]
		_check((objects[bake] as Array).any(func(o: Dictionary) -> bool:
			return str(o["model"]).get_file() == model + ".gltf" and Vector2(-float(o["position"][0]),
					float(o["position"][2])).distance_to(at) < 5.0), file + ": no such building there")
		var spots := CantinaLife.read_spots(venue)
		var groups := {}
		var ids := {}
		var people := 0
		for spot in spots:
			ids[spot["id"]] = true
			_check(ROLES.has(spot["role"]), "%s %s: role %s" % [file, spot["id"], spot["role"]])
			if spot["look"] != "":
				people += 1
				groups[spot["group"]] = int(groups.get(spot["group"], 0)) + 1
				_check(looks.has(spot["look"]), "%s: no person exported for %s" % [file, spot["look"]])
			for line: String in spot["says"]:
				_check(line.length() <= 90, file + ": a long line: " + line)
		_check(people >= 5 and people <= CantinaLife.CAP, "%s: people: %d" % [file, people])
		var tables := CantinaLife.read_tables(venue, spots)
		for section in ini.get_sections():
			if section.begins_with("spot"):
				_check(ids.has(section), "%s %s: dropped" % [file, section])
			elif section.begins_with("talk"):
				_check(int(groups.get(ini.get_value(section, "group"), 0)) >= 2, "%s %s: nobody to say it" % [file, section])
				for line: String in ini.get_value(section, "lines"):
					_check(line.length() <= 90, file + ": a long line: " + line)
		for spot in spots:
			_check(spot["table"] == "" or tables.has(spot["table"]), "%s %s: no table" % [file, spot["id"]])
		var lights: Array = RoomMood.of(model).get(RoomMood.LAMPS, [])
		_check(not RoomMood.of(model).is_empty(), file + ": no lighting for " + model)
		for lamp: Array in CantinaLife.read_lamps(venue):
			var stands: Vector3 = lamp[1]
			_check(lights.any(func(l: Dictionary) -> bool: return (l["at"] as Vector3).distance_to(
					Vector3(stands.x, (l["at"] as Vector3).y, stands.z)) < 0.3), "%s: a lamp at %s lights nothing" % [file, stands])
		# (The messes have no room for a wheel.)
		var near: Array = games.filter(func(g: Array) -> bool: return (g[1] as Vector2).distance_to(at) < 60.0)
		for game: String in ["Sabacc", "Slot", "Arcade"] + ([] if file.contains("mess") else ["Roulette"]):
			_check(near.any(func(g: Array) -> bool: return str(g[0]).begins_with(game)), "%s: no %s" % [file, game])
		for building: Dictionary in objects[bake]:
			if str(building["model"]).get_file() == model + ".gltf" and Vector2(-float(building["position"][0]),
					float(building["position"][2])).distance_to(at) < 5.0:
				_check_machines(venue, building, near)


# Every gambling service of the hub files: [name, ini x z, height].
func _games() -> Array:
	var out: Array = []
	for file in DirAccess.get_files_at("res://hubs"):
		if file.get_extension() != "ini":
			continue
		for section in FileAccess.get_file_as_string("res://hubs/" + file).replace("\r", "").split("\n["):
			if not section.contains("\nType = gambling"):
				continue
			var keys := {}
			for line in section.split("\n"):
				if line.contains(" = "):
					keys[line.get_slice(" = ", 0)] = line.get_slice(" = ", 1)
			var at: PackedFloat64Array = str(keys["Position"]).split_floats(" ")
			out.append([keys["Name"], Vector2(at[0], at[1]), float(keys["Height"])])
	return out


# The machines a player uses (slot1, arcade, wheel): each one's game is where it
# stands.
func _check_machines(venue: Dictionary, building: Dictionary, games: Array) -> void:
	var m: Array = building["basis"]
	var wanted := {"slot1": "Slot", "arcade": "Arcade", "wheel": "Roulette"}
	for from: ConfigFile in [venue["plan"], venue["ini"]]:
		for name: String in wanted:
			if not from.has_section_key("machines", name) or \
					((venue["ini"] as ConfigFile).get_value("cantina", "without", []) as Array).has(name):
				continue
			var at: Vector3 = from.get_value("machines", name)[1]
			var world: Array = []
			for r in 3:
				world.append(float(building["position"][r]) + m[3 * r] * at.x + m[3 * r + 1] * at.y + m[3 * r + 2] * at.z)
			_check(games.any(func(g: Array) -> bool: return str(g[0]).begins_with(wanted[name]) \
					and (g[1] as Vector2).distance_to(Vector2(-world[0], world[2])) < 0.1 and absf(g[2] - world[1]) < 0.1),
					"%s: nothing to play at its %s" % [venue["file"], name])


# A hotel's band brings the cantinas' music with it.
func _check_hotel() -> void:
	var hotel := Node3D.new()
	hotel.position = Vector3(462.0, 28.0, -4673.0)
	CantinaLife.hang(hotel, "corellia_city/mun_corl_hotel_s01.gltf", WORLD)
	_check(hotel.get_node_or_null("cantina_life") != null, "not hung in Coronet's hotel")
	_check(hotel.has_meta(CantinaLife.CantinaLights.CANTINA), "Coronet's hotel has a band and no cantina music")
	hotel.free()


func _look(local: Vector3, at: Vector3) -> void:
	_camera.look_at_from_position(_building.global_transform * local, _building.global_transform * at)


func _sitting() -> Array:
	return _life.spots.filter(func(s: Dictionary) -> bool: return s["role"] == "sit" and s.has("player"))


func _standing() -> Array:
	return _life.spots.filter(func(s: Dictionary) -> bool: return s["role"] == "stand" and s.has("player"))


func _role(role: String) -> Array:
	return _life.spots.filter(func(s: Dictionary) -> bool: return s["role"] == role and s.has("player"))


func _clip(spot: Dictionary) -> String:
	return str((spot["player"] as AnimationPlayer).current_animation)


func _process(_delta: float) -> bool:
	_frames += 1
	if _life == null or _failed or _frames > 20000:
		_check(_frames <= 20000, "stuck at stage %d" % _stage)
		quit(1)
		return true
	match _stage:
		0:
			_look(Vector3(-120, 3, 0), Vector3.ZERO)  # far off
			_life.step(0.5)
			_check(not _life.is_built() and _life._task < 0, "built from far off")
			_stage = 1
		1:
			_look(Vector3(-42, 1.0, 0), Vector3(-30, 0, 0))  # outside its rooms' reach, near
			_life.step(0.5)
			if _life.is_built():
				_stage = 2
		2:
			_look(Vector3(-60, 10, 0), Vector3.ZERO)  # out in the street
			_life.step(0.5)
			_check(not _life._holder.visible, "drawn from outside")
			_check(CantinaLife.lit(self).is_empty(), "lit while not drawn")
			_look(Vector3(-20, 1.2, 0), Vector3(0, 0, 0))
			_life.step(0.5)
			_check(_life._holder.visible, "not drawn from inside")
			_look(Vector3(7.5, 0.9, -3.9), Vector3(7.5, -0.5, -10))  # over the bar: no floor under it
			_life.step(0.5)
			_check(_life._holder.visible, "gone over the bar")
			var built: Array = _life.spots.filter(func(s: Dictionary) -> bool: return s.has("body"))
			_check(built.size() >= 14 and built.size() <= CantinaLife.CAP, "built %d" % built.size())
			_check(not CantinaLife.lit(self).is_empty() and CantinaLife.lit(self).size() <= 10, "rooms lit")
			_check(built.size() == CantinaLife.CAP, "not all %d built" % CantinaLife.CAP)
			_check(_sitting().size() >= 6, "sitting %d" % _sitting().size())
			var drinkers: Array = built.filter(func(s: Dictionary) -> bool: return s["drink"])
			_check(drinkers.size() >= 4, "drinkers %d" % drinkers.size())
			for spot: Dictionary in drinkers:
				_check(spot.get("glass") != null and spot.has("sip"), "no glass or sip " + spot["id"])
				_check(_clip(spot) == spot["base"] or _clip(spot) == spot.get("sip", "?"), "not holding it " + spot["id"])
				_check(str(spot["base"]) in ["seated_hold", "all_b_idl_drink"], "not a drinker's pose " + spot["id"])
			_check(_role("band").size() >= 4, "band %d" % _role("band").size())
			for spot: Dictionary in _role("band"):
				_check(spot.get("held") != null, "no instrument " + spot["id"])
				_check((spot["player"] as AnimationPlayer).has_animation(spot["play"]), "no loop " + spot["id"])
			_check(_role("barman").size() == 1, "no barman")
			for spot: Dictionary in _sitting():
				var hips: float = (spot["body"] as Node3D).global_position.y \
						+ CantinaLife._hips_height(spot["player"], "sit")
				_check(absf(hips - (AT.y - 0.9 + CantinaLife.SEAT_HIPS)) < 0.02, "hips off the seat " + spot["id"])
				_check(_clip(spot) == spot["base"] or _clip(spot) == spot.get("sip", "?"), "not sitting " + spot["id"])
			for spot: Dictionary in _life.spots:
				if spot["role"] == "dance":
					_check(str((spot["player"] as AnimationPlayer).current_animation).begins_with("all_b_dnc_"),
							"not dancing " + spot["id"])
				if spot["role"] == "stand" and not spot["drink"]:
					_check((spot["player"] as AnimationPlayer).has_animation("all_b_emt_applause_polite"),
							"no applause for " + spot["id"])
			# Talk: someone of a group gestures.
			_life.step(0.5)
			var talking: Array = _standing().filter(func(s: Dictionary) -> bool:
				return str((s["player"] as AnimationPlayer).current_animation).begins_with("all_b_emt_"))
			_check(talking.size() >= 2, "no one talks or argues")
			for spot: Dictionary in _role("band"):
				_check(_clip(spot) == spot["play"], "the band's not playing " + spot["id"])
			var sipped := {}
			var moved := false
			for i in 20:
				_life.step(1.0)
				for spot: Dictionary in drinkers:
					if _clip(spot) == spot["sip"]:
						sipped[spot["id"]] = true
				moved = moved or _clip(_role("barman")[0]).begins_with("all_b_emt_")
			_check(sipped.size() == drinkers.size(), "only %d sip" % sipped.size())
			_check(moved, "the barman never moves")
			_music.context = {"kind": "town"}
			_life.step(0.5)
			_check(_clip(_role("band")[0]) == "idle", "plays without the cantina's music")
			_music.context = {"kind": "cantina"}
			CantinaLife.performing = [{"at": _building.global_transform * Vector3(7.0, -0.9, -9.0), "style": "music"}]
			_life.step(0.5)
			_check(_clip(_role("band")[0]) == "idle", "plays over a player")
			CantinaLife.performing = [{"at": _building.global_transform * Vector3(7.0, -0.9, -9.0), "style": "dance"}]
			for i in 8:
				_life.step(2.0)
			var watch: Dictionary = _life.spots.filter(func(s: Dictionary) -> bool: return s["role"] == "watch")[0]
			_check(str(watch["rest"]).begins_with("all_b_dnc_"), "the watcher didn't join")
			var applauding: Array = _standing().filter(func(s: Dictionary) -> bool: return s.has("clap"))
			_check(applauding.size() >= 2, "only %d applaud" % applauding.size())
			for spot: Dictionary in _sitting():
				_check(_clip(spot) == spot["base"] or _clip(spot) == spot.get("sip", ""), "stood up " + spot["id"])
			CantinaLife.performing = []
			_life.step(0.5)
			_check(str(watch["rest"]) == "idle", "the watcher dances on")
			_check(_standing().filter(func(s: Dictionary) -> bool: return s.has("clap")).is_empty(), "still applauding")
			_stage = 3
		3:
			_look(Vector3(-120, 3, 0), Vector3.ZERO)
			_life.step(0.5)
			_check(not _life.is_built() and _life.spots.is_empty(), "not freed far off")
			if not _failed:
				print("cantina_life_test: all passed")
			quit(1 if _failed else 0)
			return true
	return false
