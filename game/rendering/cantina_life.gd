# The scenery of a cantina, a hotel's bar or a casino (docs/CANTINAS.md):
# patrons at tables and the bar, pairs talking and arguing, dancers, their
# tables and chairs and the room's hubbub, laid out in the building's own space
# (cantinas/<venue>.ini, a file a venue, its spots mostly places named in
# cantinas/plans/; cantinas/README.md). Each client builds it for itself: no server
# entity, no collision, nothing to click.
#
# It's built while the camera is near the building and freed once it's far,
# its models and clips loaded on a thread of their own, drawn (and animated)
# only while the camera's in one of the building's rooms. Nothing here runs
# per frame: one timer steps who does what, and the engine plays the clips.
#
# Also the house band on the stage and the barman (scenery too: he has nothing
# to sell), and what they say: now and then someone near the camera has a line,
# or a group a short talk, over their heads as chat bubbles (ui/chat_bubbles.gd;
# never in the chat log).
#
#   CantinaLife.hang(building, model, dir)  # a town's building (swg_city.gd)
#   CantinaLife.hear(client)                # who's performing (game_session.gd)
#   CantinaLife.lit(tree)                   # what the room's lights light
#   CantinaLife.take_said()                 # [[speaker, line]], once each
#   CantinaLife.head(speaker)               # where its bubble points (null: gone)
extends Node3D

const WorkerTasks = preload("res://rendering/worker_tasks.gd")
const SwgBuilding = preload("res://rendering/swg_building.gd")
const GigAudience = preload("res://rendering/gig_audience.gd")
const ClientLists = preload("res://scenes/client_lists.gd")
const Soldier = preload("res://rendering/soldier.gd")  # the instruments, and how they're held and played

const CantinaLights = preload("res://rendering/cantina_lights.gd")

const LAYOUTS := "res://cantinas/"           # a venue a file
const PLANS := "res://cantinas/plans/"       # and the places in each kind of building
const FURNITURE := "res://imported_assets/terrain/tatooine_city"  # what a planet's own export lacks
const AMBIENCE := "res://imported_assets/audio/swg/amb_cantina_medium_lp.wav"
const GROUP := &"cantina_life"       # these nodes
const CAP := 20                      # people built, at most
const BUILD_NEAR := 45.0             # m from the building (or its `middle`) the camera is before it's built
const FREE_FAR := 80.0               # m before it's freed again
const TICK := 0.5                    # s between the timer's steps
const AMBIENCE_DB := -12.0
const HEAR := 16.0                   # m a patron notices a performer
const SEAT_HIPS := 0.5               # m: the sit clip's hips for a full-sized body on a chair
const SEAT_BACK := 0.08              # m a sitter is set back from its chair's origin
const TABLE_MODELS: Array = ["thm_frn_table_s01", "thm_frn_table_s02", "thm_frn_table_s03"]  # in turn
const CHAIR_MODEL := "thm_frn_chair_s01"
const TABLE_LAMP := "frn_all_glow_lantern_s2"  # on the tables that always stand (read_lamps)
const TABLE_TOP := 0.75              # m: the tables' height
const EMOTE := "all_b_emt_"
# What a talker and one arguing do now and then (none raises a straight arm).
const TALK: Array[String] = ["nod_head_multiple", "shrug_hands", "laugh", "nod_head_once", "belly_laugh",
		"rub_chin_thoughtful"]
const ARGUE: Array[String] = ["point_accusingly", "shake_head_no", "shrug_shoulders", "shake_head_disgust"]
const DANCES: Array[String] = ["all_b_dnc_bowie_loop", "all_b_dnc_tatooine_jazz_loop", "all_b_dnc_jazz1_loop"]
# The barman's, now and then.
const BARMAN: Array[String] = ["nod_head_once", "rub_chin_thoughtful", "shrug_shoulders", "shake_head_no"]
# Someone at a machine's, now and then.
const PLAY: Array[String] = ["nod_head_once", "shake_head_disgust", "rub_chin_thoughtful", "shrug_shoulders",
		"laugh", "shake_head_no"]
const WALK_SPEED := 1.1              # m/s along a route
const SPEAK_NEAR := 11.0             # m from the camera someone's line is heard (shown)
const SPEAK_FIRST := 4.0             # s in the room before the first
const SPEAK_GAP := 13.0              # s between one's line (or a group's talk) and the next, and up to SPEAK_MORE more
const SPEAK_MORE := 9.0
const LINE_TIME := 2.6               # s before a talk's next line, and LINE_CHAR more a letter
const LINE_CHAR := 0.055
# Drinking: the glass held, and a sip (<species>_social.gltf). Sitting, its
# arms and head over the sit clip's legs and back (a standing back leant a
# sitter into the chair).
const HOLD := "all_b_idl_drink"
const SIP := "all_b_idl_drink_ambient_01"
const SEATED_HOLD := "seated_hold"
const SEATED_SIP := "seated_sip"
const SITS: Array[StringName] = [&"root", &"lThigh", &"lShin", &"lAnkle", &"lToe", &"rThigh", &"rShin",
		&"rAnkle", &"rToe", &"spine1", &"spine2", &"spine3"]
const GLASS_MODEL := "edb_con_glass_s2_full"  # in a drinker's left hand
const GLASS_GRIP := 0.09                      # m up the glass it's held
# The people's hold_r, from the right wrist, as the sax loop turns it.
const WRIST_HOLD := Transform3D(Quaternion(0.9871337, 0.0608438, 0.0557389, 0.1369609),
		Vector3(-0.014557571, 0.092809536, -0.023874816))
const CUP_MODEL := "edb_con_tato_cup_s1"      # on the table by the others (modeled at table height)
const CUP_REACH := 0.55                       # m from a sitter toward the table

static var performing: Array = []    # [{at: Vector3, style: String}]: players performing now
static var _venues: Array[Dictionary] = []  # {file, ini, plan}: the layouts, read once
static var _said: Array = []         # [speaker, line]: for the chat bubbles

var spots: Array[Dictionary] = []    # the layout's, each with its body once built
var _building: Node3D
var _venue: Dictionary               # its layout (_venues)
var _dir := ""                       # the town export the models come from ("<bake>_city")
var _holder: Node3D                  # what's built (null: not)
var _rooms: Array[Node3D] = []       # under it, one a room: what RoomLights lights
var _ambience: AudioStreamPlayer
var _task := -1
var _done := false                   # everyone's in
var _loading := {}
var _clock := 0.0
var _next := {}                      # a group -> when it next gestures
var _turn := {}                      # a group -> whose gesture it is
var _speak_at := SPEAK_FIRST         # when someone next speaks
var _spoken := {}                    # who or which talk -> when it was last said
var _talk: Array = []                # the lines of a talk still to say: [spot, line]


# Every venue's layout.
static func venues() -> Array[Dictionary]:
	if _venues.is_empty():
		var plans := {}
		for file: String in DirAccess.get_files_at(LAYOUTS):
			var ini := ConfigFile.new()
			if file.get_extension() != "ini" or ini.load(LAYOUTS + file) != OK or not ini.has_section_key("cantina", "model"):
				continue  # (lighting.ini)
			var plan := str(ini.get_value("cantina", "plan", ""))
			if plan != "" and not plans.has(plan):
				plans[plan] = ConfigFile.new()
				if (plans[plan] as ConfigFile).load(PLANS + plan + ".ini") != OK:
					printerr("cannot read ", PLANS + plan + ".ini")
			_venues.append({"file": file, "ini": ini, "plan": plans.get(plan, ConfigFile.new())})
	return _venues


# The layout of the building of that `model` ("tatooine_city/thm_tato_cantina.gltf")
# standing at `at` (the world's x z), {} if none's for it.
static func venue_of(model: String, city: String, at: Vector2) -> Dictionary:
	for venue in venues():
		var ini: ConfigFile = venue["ini"]
		if model.get_file().get_basename() == str(ini.get_value("cantina", "model", "")) \
				and city == str(ini.get_value("cantina", "bake", "?")) + "_city" \
				and Vector2(-at.x, at.y).distance_to(ini.get_value("cantina", "at", Vector2.INF)) < 5.0:
			return venue  # (the layout's x z are the hub inis': x the other way round)
	return {}


# Hangs it in `building` if a layout is for it (its model's file, the town it
# stands in and where). As add_objects has them: `model` is the export's file
# ("tatooine_city/thm_tato_cantina.gltf"), `dir` the folder it's named from.
static func hang(building: Node3D, model: String, dir: String) -> void:
	var city := dir.path_join(model).get_base_dir()
	var venue := venue_of(model, city.get_file(), Vector2(building.position.x, building.position.z))
	if venue.is_empty():
		return
	var life: Node3D = (load("res://rendering/cantina_life.gd") as GDScript).new()
	life.name = "cantina_life"
	life._building = building
	life._venue = venue
	life._dir = city if city.is_absolute_path() else "res://" + city
	building.add_child(life)
	if read_spots(venue).any(func(spot: Dictionary) -> bool: return spot["role"] == "band"):
		building.set_meta(CantinaLights.CANTINA, true)  # (its music's the cantina band's)


# What's been said since it was last asked: [speaker, line], a speaker a number
# no entity has.
static func take_said() -> Array:
	var out := _said
	_said = []
	return out


# Over a speaker's head, null once it's gone or not drawn.
static func head(speaker: int) -> Variant:
	var body := instance_from_id(-speaker) as Node3D
	if body == null or not body.is_visible_in_tree():
		return null
	var skeletons := body.find_children("*", "Skeleton3D", true, false)
	if not skeletons.is_empty():
		var skeleton := skeletons[0] as Skeleton3D
		var bone := maxi(skeleton.find_bone("Head"), skeleton.find_bone("head"))
		if bone >= 0:
			return skeleton.global_transform * skeleton.get_bone_global_pose(bone).origin + Vector3.UP * 0.45
	return body.global_position + Vector3.UP * 1.9


# Who's performing and where, for the patrons to notice.
static func hear(client: Object) -> void:
	performing = []
	if client == null or not client.is_spawned():
		return
	var found: Variant = client.get_field().get("performers", {})
	if not found is Dictionary or (found as Dictionary).is_empty():
		return
	var at := {client.get_entity_id(): client.get_presented()["position"]}
	for remote: Dictionary in ClientLists.of(client, &"get_remotes"):
		at[int(remote["id"])] = remote["position"]
	for entity: int in (found as Dictionary):
		if at.has(entity):
			performing.append({"at": at[entity], "style": str((found as Dictionary)[entity].get("style", "dance"))})


# What's built and drawn, a node a room (rendering/room_lights.gd).
static func lit(tree: SceneTree) -> Array[Node3D]:
	var out: Array[Node3D] = []
	for life: Node in tree.get_nodes_in_group(GROUP):
		if life._holder != null and life._holder.visible:
			out.append_array(life._rooms)
	return out


func _ready() -> void:
	add_to_group(GROUP)
	var timer := Timer.new()
	timer.wait_time = TICK
	timer.autostart = true
	timer.timeout.connect(step.bind(TICK))
	add_child(timer)


func _exit_tree() -> void:
	if _task >= 0:
		WorkerTasks.finish_loading(_task)
		_task = -1
	_drop_loaded()


# One step of it all, `delta` s on.
func step(delta: float) -> void:
	_clock += delta
	var camera := get_viewport().get_camera_3d()
	if camera == null or _building == null:
		return
	var eye := camera.global_position
	# (From its people: Jabba's are 45 m from the middle of his palace.)
	var far := eye.distance_to(_building.global_transform
			* ((_venue["ini"] as ConfigFile).get_value("cantina", "middle", Vector3.ZERO) as Vector3))
	if _holder == null:
		if _task >= 0:
			if WorkerTasks.is_loaded(_task):
				WorkerTasks.finish_loading(_task)
				_task = -1
				_build()
		elif far < BUILD_NEAR:
			_load()
		return
	if far > FREE_FAR:
		free_scenery()
		return
	var inside := SwgBuilding.room_at(_building, eye) >= 0 or (_holder.visible and _in_bounds(eye))
	if inside != _holder.visible:
		_holder.visible = inside
		_holder.process_mode = Node.PROCESS_MODE_INHERIT if inside else Node.PROCESS_MODE_DISABLED
		_sound(inside)
	if inside:
		_act()
		_speak(eye)


# Within a room's bounds: over the bar, say, there's no floor for room_at, and a
# camera that came from inside hasn't left.
func _in_bounds(at: Vector3) -> bool:
	var local := _building.global_transform.affine_inverse() * at
	return (_building.get_meta(SwgBuilding.ROOMS, []) as Array).any(func(room: AABB) -> bool:
		return room.grow(0.25).has_point(local))


func free_scenery() -> void:
	_done = false
	_drop_loaded()  # (if it's freed half built)
	if _holder != null:
		_holder.queue_free()
		_holder = null
	if _ambience != null:
		_ambience.queue_free()
		_ambience = null
	_rooms.clear()
	spots.clear()
	_next.clear()
	_talk.clear()


func is_built() -> bool:
	return _done


# A venue's spots, people past CAP left out. A spot's `place` is its plan's
# (its keys there, those of its own over them).
static func read_spots(venue: Dictionary) -> Array[Dictionary]:
	var ini: ConfigFile = venue["ini"]
	var plan: ConfigFile = venue["plan"]
	var out: Array[Dictionary] = []
	var people := 0
	var floor_y := float(ini.get_value("cantina", "floor", plan.get_value("plan", "floor", 0.0)))
	var names := Array(ini.get_sections())
	names.sort()
	for section: String in names:
		if not section.begins_with("spot"):
			continue
		var place := str(ini.get_value(section, "place", ""))
		if place != "" and not plan.has_section(place):
			printerr("%s: no place %s (%s)" % [venue["file"], place, section])
			continue
		var value := func(key: String, default: Variant) -> Variant:
			return ini.get_value(section, key, plan.get_value(place, key, default) if place != "" else default)
		var spot := {"id": section, "role": str(value.call("role", "stand")),
				"at": value.call("at", Vector2.ZERO), "face": value.call("face", Vector2.ZERO),
				"group": str(value.call("group", "")), "look": str(value.call("look", "")),
				"drink": bool(value.call("drink", false)),
				"instrument": str(value.call("instrument", "")),
				"table": str(value.call("table", "")), "chair": bool(value.call("chair", true)),
				"seat": float(value.call("seat", ini.get_value("cantina", "seat", SEAT_HIPS))),
				"route": value.call("route", []), "pause": float(value.call("pause", 4.0)),
				"says": value.call("says", []), "floor": floor_y,
				"clip": str(value.call("clip", "")), "idle": str(value.call("idle", "idle")),
				"moves": value.call("moves", []), "colors": value.call("colors", {})}
		if spot["at"] is Vector3:  # (a room whose floor isn't the layout's)
			spot["floor"] = (spot["at"] as Vector3).y
			spot["at"] = Vector2((spot["at"] as Vector3).x, (spot["at"] as Vector3).z)
		if str(spot["look"]) != "":
			if people >= CAP:
				continue
			people += 1
		out.append(spot)
	# The plan's tables that stand in every such building, a chair at each side
	# of those nobody sits at.
	for table: String in _always(venue):
		if out.any(func(spot: Dictionary) -> bool: return spot["table"] == table):
			continue
		for side: String in ["_w", "_e"]:
			var chair := {"id": table + side, "role": "chair", "at": plan.get_value(table + side, "at"),
					"face": plan.get_value(table + side, "face"), "group": "", "look": "", "drink": false,
					"instrument": "", "table": table, "chair": true, "seat": SEAT_HIPS, "route": [],
					"pause": 4.0, "says": [], "floor": floor_y, "clip": "", "idle": "idle", "moves": [], "colors": {}}
			if chair["at"] is Vector3:
				chair["floor"] = (chair["at"] as Vector3).y
				chair["at"] = Vector2((chair["at"] as Vector3).x, (chair["at"] as Vector3).z)
			out.append(chair)
	return out


# The tables that always stand, a lamp on each (the plan's `always`; none
# where Galaxies furnished the building: the venue's `furnished`).
static func _always(venue: Dictionary) -> Array:
	if (venue["ini"] as ConfigFile).get_value("cantina", "furnished", false):
		return []
	return (venue["plan"] as ConfigFile).get_value("plan", "always", [])


# Its lamps: [[model, where it stands]]. The light each gives is the building's
# own (cantinas/lighting.ini), so it lights the walls too. The plan's [lamps]
# (but the venue's `without`), the venue's, and one on each table that always
# stands.
static func read_lamps(venue: Dictionary) -> Array:
	var out: Array = []
	var ini: ConfigFile = venue["ini"]
	var plan: ConfigFile = venue["plan"]
	for from: ConfigFile in [plan, ini]:
		if from.has_section("lamps"):
			for lamp: String in from.get_section_keys("lamps"):
				if not (ini.get_value("cantina", "without", []) as Array).has(lamp):
					out.append(from.get_value("lamps", lamp))
	for table: String in _always(venue):
		var at: Variant = ini.get_value("tables", table, plan.get_value("tables", table))
		if at is Vector2:
			at = Vector3(at.x, float(ini.get_value("cantina", "floor", plan.get_value("plan", "floor", 0.0))), at.y)
		out.append([TABLE_LAMP, (at as Vector3) + Vector3(0.0, TABLE_TOP, 0.0)])
	return out


# Its gaming machines: [[model, where it stands, the way it faces in degrees
# (0: +z)]], the plan's [machines] (but the venue's `without`) and the venue's.
# Only the models: what each plays is a [service] of the town's hub file there.
static func read_machines(venue: Dictionary) -> Array:
	var out: Array = []
	var without: Array = (venue["ini"] as ConfigFile).get_value("cantina", "without", [])
	for from: ConfigFile in [venue["plan"], venue["ini"]]:
		if from.has_section("machines"):
			for machine: String in from.get_section_keys("machines"):
				if not without.has(machine):
					out.append(from.get_value("machines", machine))
	return out


# The tables its spots sit at (and those it has of its own): name -> where.
static func read_tables(venue: Dictionary, of_spots: Array[Dictionary]) -> Dictionary:
	var out := {}
	var plan: ConfigFile = venue["plan"]
	var ini: ConfigFile = venue["ini"]
	if ini.has_section("tables"):
		for table: String in ini.get_section_keys("tables"):
			out[table] = ini.get_value("tables", table)
	for spot in of_spots:
		var table: String = spot["table"]
		if table != "" and not out.has(table):
			if not plan.has_section_key("tables", table):
				printerr("%s: no table %s (%s)" % [venue["file"], table, spot["id"]])
				continue
			out[table] = plan.get_value("tables", table)
	for table: String in out:
		if out[table] is Vector2:
			out[table] = Vector3(out[table].x, float(ini.get_value("cantina", "floor",
					plan.get_value("plan", "floor", 0.0))), out[table].y)
	return out


# The species file a look borrows clips from: "" dances and music, "_emotes"
# emotes, "_social" drinking.
static func clip_file(look: String, kind: String) -> String:
	var emotes := GigAudience.species_file(look + ".iff")
	return emotes if emotes == "" else emotes.replace("_emotes.gltf", kind + ".gltf")


static func _wanted_clips(spot: Dictionary) -> Dictionary:
	var out := {}  # file -> [clip names]
	var look: String = spot["look"]
	var emotes: Array[String] = []
	var dances: Array[String] = []
	var group: String = spot["group"]
	if spot["role"] == "dance" or spot["role"] == "watch":
		dances = DANCES
	var drinks: bool = spot["drink"]
	if drinks:
		out[clip_file(look, "_social")] = [HOLD, SIP]
	if not (spot["moves"] as Array).is_empty() or spot["clip"] != "":
		return out  # (its own skeleton's, in its own file)
	if spot["role"] == "barman":
		emotes = BARMAN.duplicate()
	if spot["role"] == "play":
		emotes = PLAY.duplicate()
	if spot["role"] == "band":
		var perform := str(Soldier.instrument_of(spot["instrument"])[1])
		out[clip_file(look, "")] = [str(Soldier.MUSIC_CLIPS.get(perform, Soldier.MUSIC))]
	if (spot["role"] == "stand" and not drinks) or spot["role"] == "watch":
		emotes = ["applause_polite", "applause_excited"]
		if group.begins_with("argue"):
			emotes = emotes + ARGUE
		elif group != "":
			emotes = emotes + TALK
	if not emotes.is_empty():
		out[clip_file(look, "_emotes")] = emotes.map(func(e: String) -> String: return EMOTE + e)
	if not dances.is_empty():
		out[clip_file(look, "")] = dances.duplicate()
	return out


# Everything it's built from, on a thread: the people (with the species' clips
# already on them: on the main thread that stalled a frame), the furniture and
# the ambience.
func _load() -> void:
	spots = read_spots(_venue)
	var looks := {}
	var clips := {}
	for spot in spots:
		if str(spot["look"]) == "":
			continue
		looks[spot["look"]] = true
		spot["wanted"] = _wanted_clips(spot)  # (here: instruments are read on the main thread)
		var wanted: Dictionary = spot["wanted"]
		for file: String in wanted:
			if file == "":
				continue
			if not clips.has(file):
				clips[file] = {}
			for clip: String in wanted[file]:
				clips[file][clip] = true
	var furniture := [_chair(), GLASS_MODEL, CUP_MODEL]
	for thing: Array in read_lamps(_venue) + read_machines(_venue):
		if not furniture.has(thing[0]):
			furniture.append(thing[0])
	var instruments := {}  # an instrument's item id -> its model's file
	for spot in spots:
		var id: String = spot["instrument"]
		if id != "":
			instruments[id] = "res://imported_assets/" + str(Soldier.instrument_of(id)[0])
	var tables := _table_models()
	for i in mini(tables.size(), read_tables(_venue, spots).size()):
		if not furniture.has(tables[i]):
			furniture.append(tables[i])
	_loading = {}
	var holder := _loading
	var dir := _dir
	var bake := _dir.substr(0, _dir.length() - "_city".length()).trim_prefix("res://")
	var session: GDScript = load("res://scenes/game_session.gd")
	var who := spots.duplicate(true)
	_task = WorkerTasks.start_loading(func() -> void:
		var people := {}
		for look: String in looks:
			people[look] = session._load_person_file(look, bake)
		var props := {}
		for name: String in furniture:
			var own := dir.path_join(name + ".gltf")
			props[name] = _load_gltf(own if FileAccess.file_exists(own) else FURNITURE.path_join(name + ".gltf"))
		for id: String in instruments:
			props[id] = _load_gltf(instruments[id])
		var found := {}
		for file: String in clips:
			found[file] = _load_clips(file, clips[file])
		for spot: Dictionary in who:
			var model: Node3D = (people.get(spot["look"], {}) as Dictionary).get("model")
			if model != null:
				_borrow(model, spot, found)
		var wav: AudioStreamWAV = null
		if FileAccess.file_exists(AMBIENCE):
			wav = AudioStreamWAV.load_from_file(ProjectSettings.globalize_path(AMBIENCE))
		holder["people"] = people
		holder["props"] = props
		holder["wav"] = wav)


func _chair() -> String:
	return str((_venue["ini"] as ConfigFile).get_value("cantina", "chair", CHAIR_MODEL))


func _table_models() -> Array:
	return (_venue["ini"] as ConfigFile).get_value("cantina", "tables", TABLE_MODELS)


static func _load_gltf(path: String) -> Node3D:
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(ProjectSettings.globalize_path(path), state) != OK:
		return null
	return document.generate_scene(state) as Node3D


# The clips named of a species file, and where its hips rest.
static func _load_clips(file: String, names: Dictionary) -> Dictionary:
	var out := {"clips": {}, "hips": Vector3.ZERO}
	var scene := _load_gltf(file)
	if scene == null:
		return out
	var player := scene.find_child("AnimationPlayer", true, false) as AnimationPlayer
	if player != null:
		for clip: String in names:
			if player.has_animation(clip):
				out["clips"][clip] = player.get_animation(clip)
	var found := scene.find_children("*", "Skeleton3D", true, false)
	if not found.is_empty():
		var skeleton := found[0] as Skeleton3D
		var hips := skeleton.find_bone("root")
		if hips >= 0:
			out["hips"] = skeleton.get_bone_rest(hips).origin
	scene.free()
	return out


func _drop_loaded() -> void:
	for person: Variant in (_loading.get("people", {}) as Dictionary).values():
		if (person as Dictionary).get("model") != null:
			(person["model"] as Node).free()
	for prop: Variant in (_loading.get("props", {}) as Dictionary).values():
		if prop != null:
			(prop as Node).free()
	_loading = {}


# One person a frame: all at once stalled a frame for a tenth of a second.
func _build() -> void:
	var ini: ConfigFile = _venue["ini"]
	var props: Dictionary = _loading.get("props", {})
	var people: Dictionary = _loading.get("people", {})
	_holder = Node3D.new()
	_holder.name = "scenery"
	_holder.visible = false
	_holder.process_mode = Node.PROCESS_MODE_DISABLED
	add_child(_holder)
	var tables := read_tables(_venue, spots)
	var models := _table_models()
	var n := 0
	for name: String in tables:
		var table: Node3D = props.get(models[n % models.size()])
		n += 1
		if table != null:
			_place(table.duplicate() as Node3D, tables[name], 0.0)
	for lamp: Array in read_lamps(_venue):
		var model: Node3D = props.get(lamp[0])
		if model != null:
			_place(model.duplicate() as Node3D, lamp[1], 0.0)
	for machine: Array in read_machines(_venue):
		var model: Node3D = props.get(machine[0])
		if model != null:
			_place(model.duplicate() as Node3D, machine[1], deg_to_rad(float(machine[2])))
	var seed_value := 101
	var mine := _holder
	for spot in spots:
		var at: Vector2 = spot["at"]
		var face: Vector2 = spot["face"]
		var yaw := atan2(face.x - at.x, face.y - at.y)  # (models face +z)
		var floor_y: float = spot["floor"]
		var spot_at := Vector3(at.x, floor_y, at.y)
		spot["yaw"] = yaw
		if spot["role"] == "sit" or spot["role"] == "chair":
			var chair: Node3D = props.get(_chair())
			if chair != null and spot["chair"]:  # (false: on one of the building's own)
				spot["chair"] = _place(chair.duplicate() as Node3D, spot_at, yaw)
		var loaded: Dictionary = people.get(spot["look"], {})
		if loaded.get("model") == null:
			continue
		var body := (loaded["model"] as Node3D).duplicate() as Node3D
		seed_value += 977
		var colors: Dictionary = loaded.get("colors", {})
		if not (spot["colors"] as Dictionary).is_empty():  # (as PeopleLooks fixes them: Max Rebo's blue)
			colors = colors.merged({"fixed": spot["colors"]}, true)
		SwgColors.apply(body, colors, seed_value)
		var player := body.find_child("AnimationPlayer", true, false) as AnimationPlayer
		if player == null:
			body.free()
			continue
		var base: String = spot["idle"]
		var sip := ""
		if spot["role"] == "sit":
			base = "sit" if player.has_animation("sit") else base
			if player.has_animation(SEATED_HOLD):
				base = SEATED_HOLD
				sip = SEATED_SIP
			spot_at -= Vector3(sin(yaw), 0.0, cos(yaw)) * SEAT_BACK
			spot_at.y += float(spot["seat"]) - _hips_height(player, base)
		elif spot["role"] == "dance":
			base = _dance(player, int(seed_value / 977))
		elif spot["drink"] and player.has_animation(HOLD):
			base = HOLD
			sip = SIP
		if spot["role"] == "band":
			var perform := str(Soldier.instrument_of(spot["instrument"])[1])
			spot["play"] = spot["clip"] if spot["clip"] != "" else str(Soldier.MUSIC_CLIPS.get(perform, Soldier.MUSIC))
			if player.has_animation(spot["play"]):
				player.get_animation(spot["play"]).loop_mode = Animation.LOOP_LINEAR
		for name: String in [base, spot["idle"]]:
			if player.has_animation(name):
				player.get_animation(name).loop_mode = Animation.LOOP_LINEAR
		_place(body, spot_at, yaw)
		spot["body"] = body
		spot["player"] = player
		spot["base"] = base
		spot["rest"] = base
		if player.has_animation(base):
			player.play(base)
			player.seek(player.get_animation(base).length * fposmod(float(seed_value) * 0.618034, 1.0), true)
		if sip != "" and player.has_animation(sip):
			spot["sip"] = sip
			spot["glass"] = _give_glass(body, player, props.get(GLASS_MODEL))
		elif spot["role"] == "sit" and str(spot["table"]) != "":
			var cup: Node3D = props.get(CUP_MODEL)
			if cup != null:
				_place(cup.duplicate() as Node3D, Vector3(at.x + sin(yaw) * CUP_REACH, floor_y,
						at.y + cos(yaw) * CUP_REACH), 0.0)
		if spot["role"] == "walk":
			_walk(spot)
		if spot["instrument"] != "":
			spot["held"] = _give_instrument(body, spot["instrument"], props.get(spot["instrument"]))
		await get_tree().process_frame
		if _holder != mine:
			return
	var wav: AudioStreamWAV = _loading.get("wav")
	var loud := float(ini.get_value("cantina", "ambience", AMBIENCE_DB))
	if wav != null and loud > -60.0:
		wav.loop_mode = AudioStreamWAV.LOOP_FORWARD
		wav.loop_end = int(wav.get_length() * wav.mix_rate)
		_ambience = AudioStreamPlayer.new()
		_ambience.stream = wav
		_ambience.bus = &"SFX" if AudioServer.get_bus_index("SFX") >= 0 else &"Master"
		_ambience.volume_db = loud
		add_child(_ambience)
		if _holder.visible:
			_sound(true)
	_drop_loaded()
	_done = true


# On a body's hold point (null: it has none).
static func _hold(body: Node3D, bone: String) -> BoneAttachment3D:
	var found := body.find_children("*", "Skeleton3D", true, false)
	if found.is_empty() or (found[0] as Skeleton3D).find_bone(bone) < 0:
		return null
	var point := BoneAttachment3D.new()
	(found[0] as Skeleton3D).add_child(point)
	point.bone_name = bone
	return point


# A glass in the left hand, upright as the hand holds it now (it tips with it).
static func _give_glass(body: Node3D, player: AnimationPlayer, model: Variant) -> Node3D:
	var point := _hold(body, "hold_l")
	if point == null or model == null:
		return null
	player.advance(0.0)
	var skeleton := point.get_parent() as Skeleton3D
	var held := skeleton.get_bone_global_pose(skeleton.find_bone("hold_l")).basis.orthonormalized()
	var glass := (model as Node3D).duplicate() as Node3D
	point.add_child(glass)
	glass.transform = Transform3D(held.inverse(), held.inverse() * Vector3(0.0, -GLASS_GRIP, 0.0))
	_no_shadow(glass)
	return glass


# A player's instrument as a soldier shows it (soldier.gd): in the right hand,
# or stood before them.
static func _give_instrument(body: Node3D, id: String, model: Variant) -> Node3D:
	if model == null:
		return null
	var info := Soldier.instrument_of(id)
	var parent: Node3D = body if bool(info[2]) else _hold(body, "hold_r")
	var held := Transform3D.IDENTITY
	if parent == null:  # (Droopy McCool's hand has no hold point: where the others' is)
		parent = _hold(body, "rWrist")
		held = WRIST_HOLD
	if parent == null:
		return null
	var instrument := (model as Node3D).duplicate() as Node3D
	parent.add_child(instrument)
	if not bool(info[2]):
		instrument.transform = held * Transform3D(Soldier.HELD_TURNS.get(str(info[1]), Soldier.HELD_TURNS["sax"]))
	_no_shadow(instrument)
	return instrument


# (No shadows: none show indoors, and casting them doubled the draws.)
static func _no_shadow(node: Node) -> void:
	if node is GeometryInstance3D:
		(node as GeometryInstance3D).cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	for child in node.get_children():
		_no_shadow(child)


# Into its room's node (made the first time, where its first thing stands).
func _place(node: Node3D, at: Vector3, yaw: float) -> Node3D:
	var room := SwgBuilding.room_at(_building, _building.global_transform * (at + Vector3.UP * 0.9))
	if room < 0:  # (no floor there: behind the bar)
		var rooms: Array = _building.get_meta(SwgBuilding.ROOMS, [])
		for made in _rooms:
			var index := int(made.get_meta("room"))
			if index >= 0 and (rooms[index] as AABB).has_point(at + Vector3.UP * 0.9):
				room = index
	var under: Node3D = null
	for made in _rooms:
		if int(made.get_meta("room")) == room:
			under = made
	if under == null:
		under = Node3D.new()
		under.name = "room%d" % room
		under.set_meta("room", room)
		under.position = at
		_holder.add_child(under)
		_rooms.append(under)
	node.position = at - under.position
	node.rotation.y = yaw
	_no_shadow(node)
	under.add_child(node)
	return node


# Where the hips are in a clip (its first key), over the feet.
static func _hips_height(player: AnimationPlayer, clip: String) -> float:
	if not player.has_animation(clip):
		return SEAT_HIPS
	var animation := player.get_animation(clip)
	for t in animation.get_track_count():
		if animation.track_get_type(t) == Animation.TYPE_POSITION_3D \
				and animation.track_get_path(t).get_concatenated_subnames() == &"root" \
				and animation.track_get_key_count(t) > 0:
			return (animation.track_get_key_value(t, 0) as Vector3).y
	return SEAT_HIPS


# The spot's clips from its species' files (`files`: _load_clips' by file), onto
# this model's skeleton: its tracks renamed, those for bones it lacks left out,
# its hips where this model's rest.
static func _borrow(body: Node3D, spot: Dictionary, files: Dictionary) -> void:
	var found := body.find_children("*", "Skeleton3D", true, false)
	var player := body.find_child("AnimationPlayer", true, false) as AnimationPlayer
	if found.is_empty() or player == null or not player.has_animation_library(&""):
		return
	var root := player.get_node_or_null(player.root_node)
	if root == null:
		return
	var skeleton := found[0] as Skeleton3D
	var to := str(root.get_path_to(skeleton))
	var library := player.get_animation_library(&"").duplicate() as AnimationLibrary
	player.remove_animation_library(&"")
	player.add_animation_library(&"", library)  # (its own: the look's is shared)
	var wanted: Dictionary = spot["wanted"]
	for file: String in wanted:
		var source: Dictionary = files.get(file, {})
		var hips := skeleton.find_bone("root")
		var shift := Vector3.ZERO
		if hips >= 0 and source.has("hips"):
			shift = skeleton.get_bone_rest(hips).origin - (source["hips"] as Vector3)
		for clip: String in wanted[file]:
			var animation: Animation = (source.get("clips", {}) as Dictionary).get(clip)
			if animation == null or library.has_animation(clip):
				continue
			animation = animation.duplicate(true) as Animation
			for t in range(animation.get_track_count() - 1, -1, -1):
				var bone := animation.track_get_path(t).get_concatenated_subnames()
				if skeleton.find_bone(bone) < 0:
					animation.remove_track(t)
					continue
				animation.track_set_path(t, NodePath("%s:%s" % [to, bone]))
				if bone == &"root" and animation.track_get_type(t) == Animation.TYPE_POSITION_3D:
					for k in animation.track_get_key_count(t):
						animation.track_set_key_value(t, k, (animation.track_get_key_value(t, k) as Vector3) + shift)
			library.add_animation(clip, animation)
	if spot["drink"] and spot["role"] == "sit":
		_seat(library, HOLD, SEATED_HOLD)
		_seat(library, SIP, SEATED_SIP)


# A standing clip made a sitter's: its arms and head, and the sit clip's first
# pose for the rest (SITS).
static func _seat(library: AnimationLibrary, from: String, to: String) -> void:
	if not library.has_animation(from) or not library.has_animation(&"sit") or library.has_animation(to):
		return
	var out := library.get_animation(from).duplicate(true) as Animation
	for t in range(out.get_track_count() - 1, -1, -1):
		if SITS.has(StringName(out.track_get_path(t).get_concatenated_subnames())):
			out.remove_track(t)
	var sit := library.get_animation(&"sit")
	for t in sit.get_track_count():
		var path := sit.track_get_path(t)
		if not SITS.has(StringName(path.get_concatenated_subnames())) or sit.track_get_key_count(t) == 0:
			continue
		var track := out.add_track(sit.track_get_type(t))
		out.track_set_path(track, path)
		out.track_insert_key(track, 0.0, sit.track_get_key_value(t, 0))
	library.add_animation(to, out)


# The nth dance this body has, else its idle.
static func _dance(player: AnimationPlayer, n: int) -> String:
	for i in DANCES.size():
		var clip: String = DANCES[(n + i) % DANCES.size()]
		if player.has_animation(clip):
			return clip
	return "idle"


func _sound(on: bool) -> void:
	if _ambience == null:
		return
	if on and not _ambience.playing:
		_ambience.play(fposmod(Time.get_unix_time_from_system(), _ambience.stream.get_length()))
	elif not on:
		_ambience.stop()


# Who does what now.
func _act() -> void:
	var dancing := performing.any(func(p: Dictionary) -> bool:
		return p["style"] == "dance" and SwgBuilding.room_at(_building, (p["at"] as Vector3) + Vector3.UP) >= 0)
	var playing := _band_plays()
	var groups := {}
	var watching := {}  # a spot's id -> the performer it watches
	var step_number := int(_clock / 30.0)
	for i in spots.size():
		var spot := spots[i]
		if not spot.has("player"):
			continue
		var role: String = spot["role"]
		if role == "band":
			_rest(spot, spot["play"] if playing else spot["idle"])
			continue
		var own: Array = spot["moves"]
		if not own.is_empty():  # (a droid's or a monkey-lizard's)
			if _clock >= float(spot.get("move", 3.0 + float(i % 4))):
				var nth := int(spot.get("turn", 0))
				_gesture(spot, str(own[nth % own.size()]))
				spot["turn"] = nth + 1
				spot["move"] = _clock + 7.0 + float(nth % 3) * 3.0
			continue
		if role == "barman" or role == "play":
			if _clock >= float(spot.get("move", 4.0 + float(i % 5))):
				var moves := BARMAN if role == "barman" else PLAY
				var turn := int(spot.get("turn", i))
				_gesture(spot, EMOTE + moves[turn % moves.size()])
				spot["turn"] = turn + 1
				spot["move"] = _clock + 9.0 + float(turn % 3) * 3.0
			continue
		if spot.has("sip") and _clock >= float(spot.get("drunk", 2.0 + float(i % 7))):
			_gesture(spot, spot["sip"])
			spot["drunk"] = _clock + 8.0 + float((i * 3) % 7)
		if role == "dance":
			_rest(spot, _dance(spot["player"], i + step_number))
			continue
		if role == "watch" and dancing:
			_turn_to(spot, float(spot["yaw"]))
			_rest(spot, _dance(spot["player"], i + step_number))
			continue
		if role != "stand" and role != "watch":
			continue
		var performer: Variant = _performer_near(spot)
		if spot["drink"]:  # (turns to watch, glass in hand: no clapping)
			var yaw: float = spot["yaw"]
			if performer != null:
				var seen: Vector3 = _building.global_transform.affine_inverse() * (performer as Vector3)
				var from: Vector2 = spot["at"]
				yaw = atan2(seen.x - from.x, seen.z - from.y)
			_turn_to(spot, yaw)
			continue
		if performer != null:
			watching[spot["id"]] = performer
			continue
		_rest(spot, "idle")
		_turn_to(spot, float(spot["yaw"]))
		if str(spot["group"]) != "":
			if not groups.has(spot["group"]):
				groups[spot["group"]] = []
			groups[spot["group"]].append(spot)
	var n := 0
	for spot in spots:
		if watching.has(spot["id"]):
			n += 1
			var local: Vector3 = _building.global_transform.affine_inverse() * (watching[spot["id"]] as Vector3)
			var at: Vector2 = spot["at"]
			_turn_to(spot, atan2(local.x - at.x, local.z - at.y))
			if _clock >= float(spot.get("clap", 0.0)):
				var player: AnimationPlayer = spot["player"]
				if spot.has("clap"):  # (a moment's watching first, then in turn)
					_gesture(spot, EMOTE + ("applause_polite" if (n + int(_clock)) % 3 else "applause_excited"))
				var clip := player.current_animation
				var length := player.get_animation(clip).length if clip != "" and player.has_animation(clip) else 3.0
				spot["clap"] = _clock + length + 2.0 + float(n % 4) * 1.3
		else:
			spot.erase("clap")
	for group: String in groups:
		var members: Array = groups[group]
		if members.size() < 2 or _clock < float(_next.get(group, 0.0)):
			continue
		var argue := group.begins_with("argue")
		var turn := int(_turn.get(group, 0))
		var moves := ARGUE if argue else TALK
		var clip := EMOTE + moves[(turn * 3 + turn / 2) % moves.size()]
		_gesture(members[turn % members.size()], clip)
		var player: AnimationPlayer = members[turn % members.size()]["player"]
		var length := player.get_animation(clip).length if player.has_animation(clip) else 2.0
		_turn[group] = turn + 1
		_next[group] = _clock + length + (0.2 if argue else 1.5 + float(turn % 3))


# Back and forth along its route, stopping at each end and corner. (Tweens:
# nothing of ours runs while it walks.)
func _walk(spot: Dictionary) -> void:
	var body: Node3D = spot["body"]
	var player: AnimationPlayer = spot["player"]
	var under := (body.get_parent() as Node3D).position
	var points: Array = [spot["at"]]
	points.append_array(spot["route"])
	for i in range(points.size() - 2, 0, -1):
		points.append(points[i])
	if points.size() < 2:
		return
	if player.has_animation("walk"):
		player.get_animation("walk").loop_mode = Animation.LOOP_LINEAR
	var tween := body.create_tween().set_loops()
	for i in points.size():
		var from: Vector2 = points[i]
		var to: Vector2 = points[(i + 1) % points.size()]
		tween.tween_interval(float(spot["pause"]))
		tween.tween_callback(_turn_to.bind(spot, atan2(to.x - from.x, to.y - from.y)))
		tween.tween_interval(0.4)
		tween.tween_callback(_rest.bind(spot, "walk"))
		tween.tween_property(body, "position", Vector3(to.x - under.x, body.position.y, to.y - under.z),
				from.distance_to(to) / WALK_SPEED)
		tween.tween_callback(_rest.bind(spot, "idle"))


# Who says what now: someone within SPEAK_NEAR of `eye` has one of its lines
# (`says`), or a group its talk ([talk*]: `group`, `lines`, said in turn), the
# one not heard for longest. One bubble at a time, with quiet between.
func _speak(eye: Vector3) -> void:
	if _clock < _speak_at or not _done:
		return
	if _talk.is_empty():
		_talk = _next_lines(eye)
		if _talk.is_empty():
			_speak_at = _clock + 2.0
			return
	var line: Array = _talk.pop_front()
	var text := str(line[1])
	_said.append([-(line[0]["body"] as Node3D).get_instance_id(), text])
	_speak_at = _clock + LINE_TIME + LINE_CHAR * text.length()
	if _talk.is_empty():
		_speak_at += SPEAK_GAP + randf() * SPEAK_MORE


func _next_lines(eye: Vector3) -> Array:
	var best: Array = []
	var oldest := INF
	var near := func(spot: Dictionary) -> bool:
		return spot.has("body") and (spot["body"] as Node3D).global_position.distance_to(eye) < SPEAK_NEAR
	for spot in spots:
		var says: Array = spot["says"]
		var last := float(_spoken.get(spot["id"], -1000.0 - randf() * 100.0))
		if not says.is_empty() and last < oldest and near.call(spot):
			oldest = last
			var n := int(spot.get("line", randi() % says.size()))
			best = [[spot, says[n % says.size()]]]
	var ini: ConfigFile = _venue["ini"]
	var talk := ""
	for section: String in ini.get_sections():
		if not section.begins_with("talk"):
			continue
		var last := float(_spoken.get(section, -1000.0 - randf() * 100.0))
		var group := str(ini.get_value(section, "group", ""))
		var members := spots.filter(func(s: Dictionary) -> bool: return s["group"] == group and near.call(s))
		if last < oldest and members.size() >= 2:
			oldest = last
			talk = section
			best = []
			var lines: Array = ini.get_value(section, "lines", [])
			for i in lines.size():
				best.append([members[i % members.size()], lines[i]])
	if best.is_empty():
		return best
	if talk != "":
		_spoken[talk] = _clock
	else:
		var spot: Dictionary = best[0][0]
		_spoken[spot["id"]] = _clock
		spot["line"] = (spot["says"] as Array).find(best[0][1]) + 1
	return best


# The band plays with the cantina's music: while one of its pieces is on, and
# no player's playing here.
func _band_plays() -> bool:
	var music := get_tree().root.get_node_or_null(^"SwbfoMusic")
	if music == null or bool(music.get("paused")) or float(music.get("duck")) > 0.3 \
			or str((music.call("get_context") as Dictionary).get("kind", "")) != "cantina" \
			or not ((music.call("current") as Dictionary).get("tags", []) as Array).has("cantina"):
		return false
	return not performing.any(func(p: Dictionary) -> bool:
		return p["style"] == "music" and SwgBuilding.room_at(_building, (p["at"] as Vector3) + Vector3.UP) >= 0)


func _performer_near(spot: Dictionary) -> Variant:
	if performing.is_empty():
		return null
	var here := (spot["body"] as Node3D).global_position
	var best: Variant = null
	var nearest := HEAR * HEAR
	for performer: Dictionary in performing:
		var d := here.distance_squared_to(performer["at"])
		if d < nearest:
			nearest = d
			best = performer["at"]
	return best


# Its lasting clip (idle, sit or a dance), crossfaded to when it changes.
func _rest(spot: Dictionary, clip: String) -> void:
	if spot["rest"] == clip:
		return
	spot["rest"] = clip
	var player: AnimationPlayer = spot["player"]
	if player.has_animation(clip):
		player.get_animation(clip).loop_mode = Animation.LOOP_LINEAR
		player.clear_queue()
		player.play(clip, 0.5)


# A gesture once, then back to its lasting clip.
func _gesture(spot: Dictionary, clip: String) -> void:
	var player: AnimationPlayer = spot["player"]
	if not player.has_animation(clip):
		return
	player.get_animation(clip).loop_mode = Animation.LOOP_NONE
	player.clear_queue()
	player.play(clip, 0.3)
	player.queue(str(spot["rest"]))


func _turn_to(spot: Dictionary, yaw: float) -> void:
	var body: Node3D = spot["body"]
	var from := body.rotation.y
	var to := from + wrapf(yaw - from, -PI, PI)
	if absf(to - from) < 0.05:
		return
	body.create_tween().tween_property(body, "rotation:y", to, 0.4)
