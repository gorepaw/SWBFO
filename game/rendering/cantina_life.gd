# A cantina's scenery (docs/CANTINAS.md): patrons at tables and the bar, pairs
# talking and arguing, dancers, their tables and chairs and the room's hubbub,
# laid out in the building's own space (cantinas/cantina.ini). Each client
# builds it for itself: no server entity, no collision, nothing to click.
#
# It's built while the camera is near the building and freed once it's far,
# its models and clips loaded on a thread of their own, drawn (and animated)
# only while the camera's in one of the building's rooms. Nothing here runs
# per frame: one timer steps who does what, and the engine plays the clips.
#
#   CantinaLife.hang(building, model, dir)  # a town's building (swg_city.gd)
#   CantinaLife.hear(client)                # who's performing (game_session.gd)
#   CantinaLife.lit(tree)                   # what the room's lights light
extends Node3D

const WorkerTasks = preload("res://rendering/worker_tasks.gd")
const SwgBuilding = preload("res://rendering/swg_building.gd")
const GigAudience = preload("res://rendering/gig_audience.gd")
const ClientLists = preload("res://scenes/client_lists.gd")

const LAYOUT := "res://cantinas/cantina.ini"
const AMBIENCE := "res://imported_assets/audio/swg/amb_cantina_medium_lp.wav"
const GROUP := &"cantina_life"       # these nodes
const CAP := 20                      # people built, at most
const BUILD_NEAR := 45.0             # m from the building the camera is before it's built
const FREE_FAR := 80.0               # m before it's freed again
const TICK := 0.5                    # s between the timer's steps
const AMBIENCE_DB := -12.0
const HEAR := 16.0                   # m a patron notices a performer
const SEAT_HIPS := 0.5               # m: the sit clip's hips for a full-sized body on a chair
const SEAT_BACK := 0.08              # m a sitter is set back from its chair's origin
const TABLE_MODEL := "thm_frn_table_s0%d"
const CHAIR_MODEL := "thm_frn_chair_s01"
const EMOTE := "all_b_emt_"
# What a talker and one arguing do now and then (none raises a straight arm).
const TALK: Array[String] = ["nod_head_multiple", "shrug_hands", "laugh", "nod_head_once", "belly_laugh",
		"rub_chin_thoughtful"]
const ARGUE: Array[String] = ["point_accusingly", "shake_head_no", "shrug_shoulders", "shake_head_disgust"]
# (Not all_b_dnc_tatooine_jazz_loop: it holds one straight arm up and out.)
const DANCES: Array[String] = ["all_b_dnc_bowie_loop", "all_b_dnc_jazz1_loop"]

static var performing: Array = []    # [{at: Vector3, style: String}]: players performing now
static var _layout: ConfigFile

var spots: Array[Dictionary] = []    # the layout's, each with its body once built
var _building: Node3D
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


static func layout() -> ConfigFile:
	if _layout == null:
		_layout = ConfigFile.new()
		if _layout.load(LAYOUT) != OK:
			printerr("cannot read ", LAYOUT)
	return _layout


# Hangs it in `building` if the layout is for it (its model's file, the town it
# stands in and where). As add_objects has them: `model` is the export's file
# ("tatooine_city/thm_tato_cantina.gltf"), `dir` the folder it's named from.
static func hang(building: Node3D, model: String, dir: String) -> void:
	var ini := layout()
	var city := dir.path_join(model).get_base_dir()
	if model.get_file().get_basename() != str(ini.get_value("cantina", "model", "")) \
			or city.get_file() != str(ini.get_value("cantina", "bake", "?")) + "_city":
		return
	# (The layout's x z are the hub inis': x the other way round.)
	var at: Vector2 = ini.get_value("cantina", "at", Vector2.ZERO)
	if Vector2(-building.position.x, building.position.z).distance_to(at) > 5.0:
		return
	var life: Node3D = (load("res://rendering/cantina_life.gd") as GDScript).new()
	life.name = "cantina_life"
	life._building = building
	life._dir = city if city.is_absolute_path() else "res://" + city
	building.add_child(life)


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
	var far := eye.distance_to(_building.global_position)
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


func is_built() -> bool:
	return _done


# The layout's spots, people past CAP left out.
static func read_spots() -> Array[Dictionary]:
	var ini := layout()
	var out: Array[Dictionary] = []
	var people := 0
	var names := Array(ini.get_sections())
	names.sort()
	for section: String in names:
		if not section.begins_with("spot"):
			continue
		var spot := {"id": section, "role": str(ini.get_value(section, "role", "stand")),
				"at": ini.get_value(section, "at", Vector2.ZERO), "face": ini.get_value(section, "face", Vector2.ZERO),
				"group": str(ini.get_value(section, "group", "")), "look": str(ini.get_value(section, "look", ""))}
		if str(spot["look"]) != "":
			if people >= CAP:
				continue
			people += 1
		out.append(spot)
	return out


# The species file a look borrows clips from: "" dances, "_emotes" emotes.
static func clip_file(look: String, kind: String) -> String:
	var emotes := GigAudience.species_file(look + ".iff")
	return emotes if kind == "_emotes" or emotes == "" else emotes.replace("_emotes.gltf", ".gltf")


static func _wanted_clips(spot: Dictionary) -> Dictionary:
	var out := {}  # file -> [clip names]
	var look: String = spot["look"]
	var emotes: Array[String] = []
	var dances: Array[String] = []
	var group: String = spot["group"]
	if spot["role"] == "dance" or spot["role"] == "watch":
		dances = DANCES
	if spot["role"] == "stand" or spot["role"] == "watch":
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
	spots = read_spots()
	var looks := {}
	var clips := {}
	for spot in spots:
		if str(spot["look"]) == "":
			continue
		looks[spot["look"]] = true
		var wanted := _wanted_clips(spot)
		for file: String in wanted:
			if file == "":
				continue
			if not clips.has(file):
				clips[file] = {}
			for clip: String in wanted[file]:
				clips[file][clip] = true
	var furniture := [CHAIR_MODEL]
	var tables: Array = layout().get_section_keys("tables")
	for i in tables.size():
		var model := TABLE_MODEL % (i % 3 + 1)
		if not furniture.has(model):
			furniture.append(model)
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
			props[name] = _load_gltf(dir.path_join(name + ".gltf"))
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
	var ini := layout()
	var floor_y := float(ini.get_value("cantina", "floor", 0.0))
	var props: Dictionary = _loading.get("props", {})
	var people: Dictionary = _loading.get("people", {})
	_holder = Node3D.new()
	_holder.name = "scenery"
	_holder.visible = false
	_holder.process_mode = Node.PROCESS_MODE_DISABLED
	add_child(_holder)
	var tables: Array = ini.get_section_keys("tables")
	for i in tables.size():
		var at: Vector2 = ini.get_value("tables", tables[i])
		var table: Node3D = props.get(TABLE_MODEL % (i % 3 + 1))
		if table != null:
			_place(table.duplicate() as Node3D, Vector3(at.x, floor_y, at.y), 0.0)
	var seed_value := 101
	var mine := _holder
	for spot in spots:
		var at: Vector2 = spot["at"]
		var face: Vector2 = spot["face"]
		var yaw := atan2(face.x - at.x, face.y - at.y)  # (models face +z)
		var spot_at := Vector3(at.x, floor_y, at.y)
		spot["yaw"] = yaw
		if spot["role"] == "sit" or spot["role"] == "chair":
			var chair: Node3D = props.get(CHAIR_MODEL)
			if chair != null:
				spot["chair"] = _place(chair.duplicate() as Node3D, spot_at, yaw)
		var loaded: Dictionary = people.get(spot["look"], {})
		if loaded.get("model") == null:
			continue
		var body := (loaded["model"] as Node3D).duplicate() as Node3D
		seed_value += 977
		SwgColors.apply(body, loaded.get("colors", {}), seed_value)
		var player := body.find_child("AnimationPlayer", true, false) as AnimationPlayer
		if player == null:
			body.free()
			continue
		var base := "idle"
		if spot["role"] == "sit":
			base = "sit" if player.has_animation("sit") else "idle"
			spot_at -= Vector3(sin(yaw), 0.0, cos(yaw)) * SEAT_BACK
			spot_at.y += SEAT_HIPS - _hips_height(player, base)
		elif spot["role"] == "dance":
			base = _dance(player, int(seed_value / 977))
		for name: String in [base, "idle"]:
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
		await get_tree().process_frame
		if _holder != mine:
			return
	var wav: AudioStreamWAV = _loading.get("wav")
	if wav != null:
		wav.loop_mode = AudioStreamWAV.LOOP_FORWARD
		wav.loop_end = int(wav.get_length() * wav.mix_rate)
		_ambience = AudioStreamPlayer.new()
		_ambience.stream = wav
		_ambience.bus = &"SFX" if AudioServer.get_bus_index("SFX") >= 0 else &"Master"
		_ambience.volume_db = AMBIENCE_DB
		add_child(_ambience)
		if _holder.visible:
			_sound(true)
	_drop_loaded()
	_done = true


# Into its room's node (made the first time, where its first thing stands).
func _place(node: Node3D, at: Vector3, yaw: float) -> Node3D:
	var room := SwgBuilding.room_at(_building, _building.global_transform * (at + Vector3.UP * 0.9))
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
	# (No shadows: none show indoors, and casting them doubled the draws.)
	for mesh: Node in node.find_children("*", "GeometryInstance3D", true, false):
		(mesh as GeometryInstance3D).cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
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
	var wanted := _wanted_clips(spot)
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
	var groups := {}
	var watching := {}  # a spot's id -> the performer it watches
	var step_number := int(_clock / 30.0)
	for i in spots.size():
		var spot := spots[i]
		if not spot.has("player"):
			continue
		var role: String = spot["role"]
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
