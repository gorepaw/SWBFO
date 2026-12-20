extends RefCounted
# Orbital Assault's capital ships over a ground battle (docs/ORBITAL_ASSAULT.md):
# each drawn from its space map's objects inside its box, turned and moved as
# the server's load-time cut has them (the battlefield's "capital_ships"), its
# destructibles and doors renumbered so the match's state reaches them.
#
# A ground map's fog ends a few hundred meters out (Yavin's at 350 m), and the
# ships hang 0.5 to 2 km away: under it they'd be flat fog. Their materials
# leave the scene's fog out and take a haze of their own instead, by the
# camera's distance from each ship: the albedo dimmed by k and the fog's color
# times k added as emission, k rising from nothing at the fog's start to
# HAZE_MAX at HAZE_REACH times its end. From inside a hangar, none. What
# glows takes it too (bug report 35: engines and lit systems stood out of
# the hazed hull): an unlit surface's color goes toward the fog's, an
# additive one's fades, a lit one's own glow goes toward the fog's.
#
# A city battle's ships hang over the fight: from inside its area, or aboard
# or beside one of its ships (within HAZE_SHIP_RANGE of its middle), they're
# hazed far less (HAZE_MAX_IN_BATTLE), their hulls' detail showing, the haze
# back to HAZE_MAX over HAZE_BATTLE_FADE farther out.

const Bf2Map = preload("res://rendering/bf2_map.gd")
const WorkerTasks = preload("res://rendering/worker_tasks.gd")

const HAZE_MAX := 0.6     # ASSUMPTION: far ships still read as ships, not sky
const HAZE_REACH := 4.0   # ASSUMPTION: k is HAZE_MAX this many fog ends away
const HAZE_STEP := 0.02   # k changes smaller than this aren't worth repainting
const HAZE_MAX_IN_BATTLE := 0.15  # ASSUMPTION: a hint of distance, the hull's detail plain
const HAZE_BATTLE_FADE := 300.0   # meters past a city battle's area to HAZE_MAX
const HAZE_SHIP_RANGE := 1000.0   # ASSUMPTION: aboard or around a ship (a Star Destroyer is 1.6 km long)

var _root: Node3D = null
var _ships: Array[Dictionary] = []  # {box: AABB (space map's), inverse: Transform3D, materials: Array, k, holder}

# sink's ships going up (bug report 88): {ship, started (ms), next (ms),
# bursts left, effects, audio, gone: called with the ship's inside once it's
# hidden}.
var _sinking: Array[Dictionary] = []

const SINK_BURSTS := 40      # ASSUMPTION: enough to read as the whole ship going
const SINK_FINALE := 12      # and these at once as it goes
const SINK_SECONDS := 4.0    # the bursts spread over this; then it's hidden
const SINK_EFFECTS := ["spa_sfx_frigate_exp_1", "spa_sfx_frigate_exp_2", "spa_sfx_frigate_exp_3",
		"spa_sfx_frigate_exp_4", "spa_sfx_frigate_exp_5"]

# build_async's: the models loading on a worker thread (-1: none), what it
# fills (prefix -> Bf2Map.load_objects), the ships still to draw from it, one
# a frame ({holder, prefix, cut, ship}), and the loads of builds cleared
# before they finished ([task, loaded]), freed once they do.
var _task := -1
var _loaded := {}
var _pending: Array[Dictionary] = []
var _stale: Array = []


# Draws the battlefield's capital ships under `parent` (the world); `path_of`
# turns a bake prefix as the server names it into one the game loads.
# Returns how many ships.
func build(parent: Node3D, battlefield: Dictionary, path_of: Callable) -> int:
	clear()
	var ships: Array = battlefield.get("capital_ships", [])
	if ships.is_empty():
		return 0
	_root = Node3D.new()
	_root.name = "CapitalShips"
	parent.add_child(_root)
	for ship: Dictionary in ships:
		var anchor: Vector3 = ship["anchor"]
		var xform := Transform3D(Basis(Vector3.UP, float(ship["yaw"])), ship["at"]) * Transform3D(Basis(), -anchor)
		var holder := Node3D.new()
		holder.name = "Team%d" % int(ship["team"])
		holder.transform = xform
		_root.add_child(holder)
		var cut := {"box_min": ship["box_min"], "box_max": ship["box_max"], "xform": xform,
				"destructibles": ship.get("destructibles", PackedInt32Array()),
				"doors": ship.get("doors", PackedInt32Array())}
		Bf2Map.add_objects(holder, str(path_of.call(str(ship["source"]))), cut)
		var box_min: Vector3 = ship["box_min"]
		_ships.append({"box": AABB(box_min, (ship["box_max"] as Vector3) - box_min), "inverse": xform.affine_inverse(),
				"materials": _hazed_materials(holder), "k": -1.0, "holder": holder, "sunk": false})
	return _ships.size()


# As build, but nothing heavy on the main thread (a city battle's ships come
# mid-game, docs/CITY_BATTLES.md, Part 6): the models load on a worker thread
# and each ship is drawn a frame after they're in (update). Their boxes, for
# aboard, are there at once. Returns how many ships.
func build_async(parent: Node3D, battlefield: Dictionary, path_of: Callable) -> int:
	clear()
	var ships: Array = battlefield.get("capital_ships", [])
	if ships.is_empty():
		return 0
	_root = Node3D.new()
	_root.name = "CapitalShips"
	parent.add_child(_root)
	var cuts := {}  # prefix -> cuts
	for ship: Dictionary in ships:
		var anchor: Vector3 = ship["anchor"]
		var xform := Transform3D(Basis(Vector3.UP, float(ship["yaw"])), ship["at"]) * Transform3D(Basis(), -anchor)
		var holder := Node3D.new()
		holder.name = "Team%d" % int(ship["team"])
		holder.transform = xform
		_root.add_child(holder)
		var cut := {"box_min": ship["box_min"], "box_max": ship["box_max"], "xform": xform,
				"destructibles": ship.get("destructibles", PackedInt32Array()),
				"doors": ship.get("doors", PackedInt32Array())}
		var prefix := str(path_of.call(str(ship["source"])))
		if not cuts.has(prefix):
			cuts[prefix] = []
		(cuts[prefix] as Array).append(cut)
		var box_min: Vector3 = ship["box_min"]
		_ships.append({"box": AABB(box_min, (ship["box_max"] as Vector3) - box_min), "inverse": xform.affine_inverse(),
				"materials": [], "k": -1.0, "holder": holder, "sunk": false})
		_pending.append({"holder": holder, "prefix": prefix, "cut": cut, "ship": _ships.size() - 1})
	var loaded := {}
	_loaded = loaded
	_task = WorkerThreadPool.add_task(func() -> void: _load(loaded, cuts), false, "capital ships")
	return _ships.size()


static func _load(into: Dictionary, cuts: Dictionary) -> void:
	for prefix: String in cuts:
		into[prefix] = Bf2Map.load_objects(prefix, cuts[prefix])


# Each frame while build_async's ships aren't all drawn: the next one, once
# the models are in.
func _draw_pending() -> void:
	_free_stale(false)
	if _task < 0 or not WorkerThreadPool.is_task_completed(_task):
		return
	if _pending.is_empty():
		WorkerThreadPool.wait_for_task_completion(_task)
		_task = -1
		_free_loaded(_loaded)
		_loaded = {}
		return
	var next: Dictionary = _pending.pop_front()
	var holder: Node3D = next["holder"]
	if is_instance_valid(holder):
		Bf2Map.add_objects(holder, str(next["prefix"]), next["cut"], _loaded.get(next["prefix"], {}))
		var ship: Dictionary = _ships[int(next["ship"])]
		ship["materials"] = _hazed_materials(holder)
		ship["k"] = -1.0
		if bool(ship["sunk"]) and not _sinking.any(func(e: Dictionary) -> bool: return int(e["ship"]) == int(next["ship"])):
			_hide(ship)  # (gone before it was drawn: nothing stood on it)


static func _free_loaded(loaded: Dictionary) -> void:
	for entry: Dictionary in loaded.values():
		Bf2Map.free_models(entry)
	loaded.clear()


# The loads of cleared builds, freed once their tasks are done (all: waiting
# for them).
func _free_stale(all: bool) -> void:
	for stale: Array in _stale.duplicate():
		if all or WorkerThreadPool.is_task_completed(int(stale[0])):
			WorkerTasks.finish(int(stale[0]))
			_free_loaded(stale[1])
			_stale.erase(stale)


func clear() -> void:
	if _task >= 0:
		_stale.append([_task, _loaded])
	_task = -1
	_loaded = {}
	_pending.clear()
	_free_stale(false)
	if _root != null and is_instance_valid(_root):
		_root.queue_free()
	_root = null
	_ships.clear()
	_sinking.clear()


# (Inline: no methods of its own can be called as it goes.)
func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE:
		if _task >= 0:
			_stale.append([_task, _loaded])
		for stale: Array in _stale:
			WorkerTasks.finish(int(stale[0]))  # (not waiting outright: that hung, freed while loading)
			for entry: Dictionary in (stale[1] as Dictionary).values():
				Bf2Map.free_models(entry)
		_stale.clear()


# Whether `point` (game space) is aboard a ship: inside its box, moved (not
# one that's been sunk).
func aboard(point: Vector3) -> bool:
	for ship: Dictionary in _ships:
		if not bool(ship["sunk"]) and (ship["box"] as AABB).has_point((ship["inverse"] as Transform3D) * point):
			return true
	return false


# Blows ship `index` up (a city battle's, its side knocked out: bug report
# 88): space battles' frigate explosions all over it for SINK_SECONDS, then
# it's gone. Once; `quiet` (one already gone as the battle's joined) hides it
# at once. `gone(inside: Callable)`, if given, clears what else stood on it
# once it's hidden (turrets' wrecks).
func sink(index: int, effects: Object, audio: Object, quiet := false, gone := Callable()) -> void:
	if index < 0 or index >= _ships.size() or bool(_ships[index]["sunk"]):
		return
	var ship: Dictionary = _ships[index]
	ship["sunk"] = true
	# Its parts left as they stand till it's gone: the server destroys them
	# all at once with it, and a part's own end (some hulls are parts) would
	# take it apart in the air before the bursts.
	var holder: Node3D = ship.get("holder")
	if holder != null and is_instance_valid(holder):
		for node: Node in holder.find_children("*", "Node3D", true, false):
			if node.is_in_group(Bf2Map.DESTRUCTIBLES):
				node.remove_from_group(Bf2Map.DESTRUCTIBLES)
	if quiet or effects == null:
		_hide(ship, gone)
		return
	var now := Time.get_ticks_msec()
	_sinking.append({"ship": index, "started": now, "next": now, "left": SINK_BURSTS,
			"effects": effects, "audio": audio, "gone": gone})


func _hide(ship: Dictionary, gone := Callable()) -> void:
	var holder: Node3D = ship.get("holder")
	if holder != null and is_instance_valid(holder):
		holder.visible = false
		holder.process_mode = Node.PROCESS_MODE_DISABLED
	# What lay on it (debris come to rest on its decks) goes with it.
	var box: AABB = (ship["box"] as AABB).grow(20.0)
	var inverse: Transform3D = ship["inverse"]
	var inside := func(point: Vector3) -> bool: return box.has_point(inverse * point)
	Bf2Map.clear_chunks_where(inside)
	if gone.is_valid():
		gone.call(inside)


# One of sink's bursts, somewhere in the ship's box.
func _burst(ship: Dictionary, entry: Dictionary, camera: Vector3, sound: bool) -> void:
	var box: AABB = ship["box"]
	var at := (ship["inverse"] as Transform3D).affine_inverse() * (box.position + Vector3(randf(), randf(), randf()) * box.size)
	var radius := clampf(box.size.length() * 0.08, 8.0, 40.0)
	entry["effects"].spawn_explosion(at, Vector3.UP, radius, SINK_EFFECTS[randi() % SINK_EFFECTS.size()],
			Color(1.0, 0.65, 0.3), radius * 3.0, false)
	if sound and entry["audio"] != null:
		entry["audio"].play_3d("com_weap_obj_large_exp", at, camera)


# Each frame: the sinking ships' next bursts, and those done hidden.
func _update_sinking(camera: Vector3) -> void:
	var now := Time.get_ticks_msec()
	for entry: Dictionary in _sinking.duplicate():
		var ship: Dictionary = _ships[int(entry["ship"])]
		while int(entry["left"]) > 0 and now >= int(entry["next"]):
			entry["left"] = int(entry["left"]) - 1
			_burst(ship, entry, camera, int(entry["left"]) % 4 == 0)
			entry["next"] = int(entry["next"]) + int(SINK_SECONDS * 1000.0 / SINK_BURSTS)
		if now - int(entry["started"]) >= int(SINK_SECONDS * 1000.0) + 300:
			for i in SINK_FINALE:
				_burst(ship, entry, camera, i < 2)
			_hide(ship, entry["gone"])
			_sinking.erase(entry)


# The most haze for a camera at `camera`, a city battle's area being `radius`
# about `center` (flat distance) and its ships' middles `ships` (each "at"):
# HAZE_MAX_IN_BATTLE inside the area or within HAZE_SHIP_RANGE of a ship
# (in its own hangar, the battle's in range too), rising to HAZE_MAX over
# HAZE_BATTLE_FADE farther out.
static func battle_haze_max(camera: Vector3, center: Vector3, radius: float, ships: Array = []) -> float:
	var out := Vector2(camera.x - center.x, camera.z - center.z).length() - radius
	for ship: Dictionary in ships:
		if not bool(ship.get("gone", false)) and ship.get("at") is Vector3:
			out = minf(out, camera.distance_to(ship["at"]) - HAZE_SHIP_RANGE)
	return lerpf(HAZE_MAX_IN_BATTLE, HAZE_MAX, clampf(out / HAZE_BATTLE_FADE, 0.0, 1.0))


# Each frame: the haze on each ship for the camera at `camera`, under
# `environment`'s fog, at most `most` (battle_haze_max's, for a city battle).
func update(camera: Vector3, environment: Environment, most := HAZE_MAX) -> void:
	if _task >= 0 or not _stale.is_empty():
		_draw_pending()
	if _ships.is_empty():
		return
	if not _sinking.is_empty():
		_update_sinking(camera)
	var fogged := environment != null and environment.fog_enabled
	var fog := environment.fog_light_color if fogged else Color.BLACK
	var begin := environment.fog_depth_begin if fogged else 0.0
	var reach := maxf(begin + 1.0, environment.fog_depth_end * HAZE_REACH) if fogged else 1.0
	for ship: Dictionary in _ships:
		var k := 0.0
		if fogged:
			var local := (ship["inverse"] as Transform3D) * camera
			var box: AABB = ship["box"]
			var d := local.distance_to(local.clamp(box.position, box.end))
			k = most * clampf((d - begin) / (reach - begin), 0.0, 1.0)
		if absf(k - float(ship["k"])) < HAZE_STEP:
			continue
		ship["k"] = k
		for entry: Dictionary in ship["materials"]:
			var m: BaseMaterial3D = entry["material"]
			var base: Color = entry["albedo"]
			match str(entry["look"]):
				"unlit":
					var c := base.lerp(fog, k)
					m.albedo_color = Color(c.r, c.g, c.b, base.a)
				"add":
					m.albedo_color = Color(base.r * (1.0 - k), base.g * (1.0 - k), base.b * (1.0 - k), base.a)
				_:
					m.albedo_color = Color(base.r * (1.0 - k), base.g * (1.0 - k), base.b * (1.0 - k), base.a)
					if bool(entry["hazes"]):
						m.emission = Color(fog.r * k, fog.g * k, fog.b * k)
					else:
						var glow: Color = entry["emission"]
						m.emission = glow.lerp(fog, k)
						m.emission_energy_multiplier = lerpf(float(entry["energy"]), 1.0, k)


# The ship's materials, each once: copies out of the scene's fog, with what
# they started as ({material, albedo, look: "lit", "unlit" or "add", hazes:
# whether its emission is ours, else emission and energy: its own glow's}).
func _hazed_materials(holder: Node3D) -> Array:
	var copies := {}  # original -> entry
	for mesh: MeshInstance3D in holder.find_children("*", "MeshInstance3D", true, false):
		if mesh.mesh == null:
			continue
		for surface in mesh.mesh.get_surface_count():
			var original := mesh.get_active_material(surface) as BaseMaterial3D
			if original == null:
				continue
			if not copies.has(original):
				var copy := original.duplicate() as BaseMaterial3D
				copy.disable_fog = true
				# Its own glow (lit windows, engines) stays; others glow the haze.
				var hazes := not copy.emission_enabled
				if hazes:
					copy.emission_enabled = true
					copy.emission = Color.BLACK
					copy.emission_energy_multiplier = 1.0
				var look := "lit"
				if copy.blend_mode == BaseMaterial3D.BLEND_MODE_ADD:
					look = "add"
				elif copy.shading_mode == BaseMaterial3D.SHADING_MODE_UNSHADED:
					look = "unlit"
				copies[original] = {"material": copy, "albedo": copy.albedo_color, "look": look, "hazes": hazes,
						"emission": copy.emission, "energy": copy.emission_energy_multiplier}
			mesh.set_surface_override_material(surface, (copies[original] as Dictionary)["material"])
	return copies.values()
