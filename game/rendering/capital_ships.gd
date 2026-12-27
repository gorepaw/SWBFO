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
# HAZE_MAX at HAZE_REACH times its end; under Galaxies' exponential fog (a
# city battle's ships), what that fog puts on the ground as far off, at most
# HAZE_MAX (haze_at). From inside a hangar, none. What
# glows takes it too (bug report 35: engines and lit systems stood out of
# the hazed hull): an unlit surface's color goes toward the fog's, an
# additive one's fades, a lit one's own glow goes toward the fog's.
#
# A city battle's ships hang over the fight: from inside its area, or aboard
# or beside one of its ships (within HAZE_SHIP_RANGE of its middle), they're
# hazed far less (HAZE_MAX_IN_BATTLE), their hulls' detail showing, the haze
# back to HAZE_MAX over HAZE_BATTLE_FADE farther out.
#
# A city battle's ships don't just go when it's over (bug report 186): they
# jump to hyperspace (depart), one after another (WARP_STAGGER apart, a
# little jitter each). Each eases back a little as it lines up (WARP_ALIGN),
# stretches out ahead to WARP_STRETCH_MOST times its length, thinning
# (WARP_STRETCH), and shoots off (WARP_GO), with a blue-white flash at its
# bow (Battlefront's com_sfx_flashball1) and a streak (com_sfx_flare1) left
# along its way, both fading (WARP_FADE). Its bow is its hull's narrower end
# (each ship lies square in its space map, along x or z; hull_shape): the
# Star Destroyer's and the Acclamator's wedges, the Providence's and the
# Rebel cruiser's noses. Ships drawn as a battle's announced come in the
# other way (build_async's `arrive`): a flash at the bow, and the ship drawn
# out behind it closing up into place, slowing (WARP_ARRIVE). Only the drawn
# ships move: nothing of the server's.

const Bf2Map = preload("res://rendering/bf2_map.gd")
const ShipLights = preload("res://rendering/ship_lights.gd")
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

# Bug report 186's jumps: each ship's ({holder, ship (its _ships entry), base
# (where it hangs), dir (its bow's way), center, length, breadth (in its
# root's space), start (s), arrive, flash, streak, shown, hidden, gone}); the
# roots of fleets that have left, freed once their ships' jumps are done;
# and whether build_async's ships come in so, and how many have.
var _warps: Array[Dictionary] = []
var _leaving: Array[Node3D] = []
var _arriving := false
var _arrivals := 0

const WARP_STAGGER := 0.4        # s between one ship's jump and the next's
const WARP_JITTER := 0.2         # and up to this more, at random
const WARP_ALIGN := 0.6          # s easing back, lining up
const WARP_SETTLE := 0.015       # of its length it eases back
const WARP_STRETCH := 0.35       # s stretching out ahead
const WARP_STRETCH_MOST := 6.0   # times its length, stretched
const WARP_THIN := 0.6           # its breadth then
const WARP_GO := 0.2             # s shooting off, then it's gone
const WARP_SHOT := 40.0          # lengths it's gone by then
const WARP_FADE := 0.5           # s the flash and streak last after
const WARP_ARRIVE := 0.6         # s closing up into place, coming in
const WARP_ARRIVE_RUN := 2.0     # lengths behind its place its bow comes in from
const WARP_END_SHARE := 0.15     # of its length each end of the hull is judged by
const WARP_SAMPLE := 3000        # hull points judged, at most
const WARP_FLASH_SHARE := 0.5    # the flash's size, of the hull's breadth
const WARP_STREAK_SHARE := 0.6   # the streak's (its texture's line is a sliver of it)
const WARP_GLOW := Color(0.75, 0.88, 1.0)
const WARP_GLOW_ENERGY := 3.0
const WARP_TEXTURES := "res://imported_assets/effects/textures"
const WARP_FLASH_TEXTURE := "com_sfx_flashball1"
const WARP_STREAK_TEXTURE := "com_sfx_flare1"
# A battle's ships are leaving (not lost to a planet change) when it was last
# seen over and this close to being taken down (its results' time_left).
const LEAVE_WINDOW := 3.0
# A battle's ships come in when it's first seen forming after this long with
# none on (a late joiner's, or one seen as the world comes in, just are).
const ARRIVE_QUIET := 2.0

static var _warp_textures := {}  # name -> Texture2D
static var _streak_mesh: ArrayMesh = null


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
		var prefix := str(path_of.call(str(ship["source"])))
		Bf2Map.add_objects(holder, prefix, cut)
		var box_min: Vector3 = ship["box_min"]
		_ships.append({"box": AABB(box_min, (ship["box_max"] as Vector3) - box_min), "inverse": xform.affine_inverse(),
				"materials": _hazed_materials(holder), "k": -1.0, "holder": holder, "sunk": false})
		_light(_ships[-1], prefix)
	return _ships.size()


# As build, but nothing heavy on the main thread (a city battle's ships come
# mid-game, docs/CITY_BATTLES.md, Part 6): the models load on a worker thread
# and each ship is drawn a frame after they're in (update). Their boxes, for
# aboard, are there at once. Returns how many ships. `arrive` (a city
# battle's, just announced: bug report 186): each comes out of hyperspace
# once it's drawn, hidden till then.
func build_async(parent: Node3D, battlefield: Dictionary, path_of: Callable, arrive := false) -> int:
	clear()
	var ships: Array = battlefield.get("capital_ships", [])
	if ships.is_empty():
		return 0
	_arriving = arrive
	_arrivals = 0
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
		holder.visible = not arrive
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
		_light(ship, str(next["prefix"]))
		if bool(ship["sunk"]) and not _sinking.any(func(e: Dictionary) -> bool: return int(e["ship"]) == int(next["ship"])):
			_hide(ship)  # (gone before it was drawn: nothing stood on it)
		elif _arriving:
			_arrive(int(next["ship"]))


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
	_arriving = false
	if _root != null and is_instance_valid(_root):
		_drop_warps(_root)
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


# A drawn ship's own light for what's inside it (bug report 224:
# ShipLights), and the props of its that take Godot's light.
static func _light(ship: Dictionary, prefix: String) -> void:
	var holder: Node3D = ship["holder"]
	var rig := ShipLights.make_rig(ship["box"], ShipLights.environment_of(prefix))
	holder.add_child(rig)
	ship["rig"] = rig
	ship["props"] = ShipLights.props_of(holder)


# Each drawn ship that's there (not sunk, not hidden) for ShipLights: {rig,
# box, inverse (game space to its box's, as it stands now), props}.
func interiors() -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for ship: Dictionary in _ships:
		if bool(ship["sunk"]) or not ship.has("rig") or not is_instance_valid(ship["rig"]):
			continue
		var holder: Node3D = ship["holder"]
		if not is_instance_valid(holder) or not holder.is_visible_in_tree():
			continue
		out.append({"rig": ship["rig"], "box": ship["box"], "inverse": holder.global_transform.affine_inverse(),
				"props": ship.get("props", [])})
	return out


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


# --- hyperspace (bug report 186) ---------------------------------------------

# Whether a city battle last seen as `was` ({phase, time_left}) and gone now
# was taken down at its end (its ships leave), not lost some other way.
static func leaving(was: Dictionary) -> bool:
	return str(was.get("phase", "")) == "ended" and float(was.get("time_left", INF)) <= LEAVE_WINDOW


# The ships jump to hyperspace, one after another, and are gone (each as it
# goes: `gone(inside: Callable)` clears what else stood on it, as sink's).
# What's left of them is no longer this fleet's: a new build or clear leaves
# them be. Returns how many jump (those not drawn yet, or sunk, just go).
func depart(gone := Callable(), now := -1.0) -> int:
	var t := _clock(now)
	if _task >= 0:
		_stale.append([_task, _loaded])
	_task = -1
	_loaded = {}
	_pending.clear()
	_free_stale(false)
	_arriving = false
	var count := 0
	if _root != null and is_instance_valid(_root):
		_drop_warps(_root)  # (any coming in, in place or not yet shown)
		for ship: Dictionary in _ships:
			var holder: Node3D = ship.get("holder")
			if holder == null or not is_instance_valid(holder):
				continue
			if bool(ship["sunk"]) or not holder.visible or holder.get_child_count() == 0:
				holder.visible = false
				continue
			var warp := _warp(ship, t + count * WARP_STAGGER + randf() * WARP_JITTER, false)
			warp["gone"] = gone
			_warps.append(warp)
			count += 1
		if count > 0:
			_leaving.append(_root)
		else:
			_root.queue_free()
	_root = null
	_ships.clear()
	_sinking.clear()
	return count


# Ship `index` (drawn, hidden) comes out of hyperspace, after those before it.
func _arrive(index: int, now := -1.0) -> void:
	var ship: Dictionary = _ships[index]
	var holder: Node3D = ship.get("holder")
	if holder == null or not is_instance_valid(holder):
		return
	_warps.append(_warp(ship, _clock(now) + _arrivals * WARP_STAGGER + randf() * WARP_JITTER, true))
	_arrivals += 1


func _warp(ship: Dictionary, start: float, arrive: bool) -> Dictionary:
	var holder: Node3D = ship["holder"]
	var base := holder.transform
	var shape := hull_shape(holder, ship["box"])
	return {"holder": holder, "ship": ship, "base": base,
			"dir": (base.basis * (shape["forward"] as Vector3)).normalized(),
			"center": base * (shape["center"] as Vector3), "length": float(shape["length"]),
			"breadth": float(shape["breadth"]), "start": start, "arrive": arrive,
			"flash": null, "streak": null, "shown": false, "hidden": false, "gone": Callable()}


static func _clock(now: float) -> float:
	return now if now >= 0.0 else Time.get_ticks_msec() / 1000.0


# Each frame (whether or not a battle's on): the ships jumping, and the
# roots of those that have all gone freed.
func animate(now := -1.0) -> void:
	if not _warps.is_empty():
		var t := _clock(now)
		for warp: Dictionary in _warps.duplicate():
			if not is_instance_valid(warp["holder"]):
				_end_warp(warp)  # (its world gone)
				continue
			var age := t - float(warp["start"])
			var over: bool = _step_arrive(warp, age) if bool(warp["arrive"]) else _step_depart(warp, age)
			if over:
				_end_warp(warp)
	for i in range(_leaving.size() - 1, -1, -1):
		var root: Variant = _leaving[i]
		if not is_instance_valid(root):
			_leaving.remove_at(i)
		elif not _jumping_from(root as Node3D):
			(root as Node3D).queue_free()
			_leaving.remove_at(i)


func _jumping_from(root: Node3D) -> bool:
	for warp: Dictionary in _warps:
		var holder: Variant = warp["holder"]
		if is_instance_valid(holder) and (holder as Node3D).get_parent() == root:
			return true
	return false


# Whether any ship is jumping.
func warping() -> bool:
	return not _warps.is_empty()


# One leaving ship, `age` s into its jump; true once it's all over.
func _step_depart(warp: Dictionary, age: float) -> bool:
	if age < 0.0:
		return false
	var holder: Node3D = warp["holder"]
	var base: Transform3D = warp["base"]
	var d: Vector3 = warp["dir"]
	var length := float(warp["length"])
	var stern: Vector3 = (warp["center"] as Vector3) - d * length * 0.5
	var back := -WARP_SETTLE * length * smoothstep(0.0, 1.0, age / WARP_ALIGN)
	var jump := age - WARP_ALIGN
	if jump < 0.0:
		holder.transform = stretched(base, d, stern, 1.0, 1.0, d * back)
		return false
	if jump < WARP_STRETCH:
		var v := jump / WARP_STRETCH
		holder.transform = stretched(base, d, stern, lerpf(1.0, WARP_STRETCH_MOST, v * v), lerpf(1.0, WARP_THIN, v), d * back)
		return false
	var gone_for := jump - WARP_STRETCH  # s since it went
	if warp["flash"] == null:
		_add_glow(warp, stern + d * (length * 0.5 + back), stern + d * back, d)
	var g := gone_for / WARP_GO
	if g < 1.0:
		holder.transform = stretched(base, d, stern, WARP_STRETCH_MOST * (1.0 + g), WARP_THIN * (1.0 - 0.5 * g),
				d * (back + WARP_SHOT * length * g * g))
	elif not bool(warp["hidden"]):
		warp["hidden"] = true
		holder.transform = base  # (where it was, for what's asked of it after)
		_hide(warp["ship"], warp["gone"])
	var life := WARP_GO + WARP_FADE
	_fade_glow(warp, gone_for / life, length * WARP_STRETCH_MOST * (1.0 + 2.0 * minf(1.0, g)))
	return gone_for >= life


# One arriving ship, `age` s from its coming in; true once it's in place.
func _step_arrive(warp: Dictionary, age: float) -> bool:
	if age < 0.0:
		return false
	var holder: Node3D = warp["holder"]
	var base: Transform3D = warp["base"]
	var ship: Dictionary = warp["ship"]
	if bool(ship["sunk"]):
		holder.transform = base  # (gone before it came: it stays hidden)
		return true
	var d: Vector3 = warp["dir"]
	var length := float(warp["length"])
	var bow: Vector3 = (warp["center"] as Vector3) + d * length * 0.5
	if not bool(warp["shown"]):
		warp["shown"] = true
		holder.visible = true
		_add_glow(warp, bow, bow, -d)
	var v := clampf(age / WARP_ARRIVE, 0.0, 1.0)
	var e := 1.0 - pow(1.0 - v, 3.0)
	holder.transform = stretched(base, d, bow, lerpf(WARP_STRETCH_MOST, 1.0, e), lerpf(WARP_THIN, 1.0, e),
			-d * length * WARP_ARRIVE_RUN * (1.0 - e))
	var life := WARP_GO + WARP_FADE
	_fade_glow(warp, age / life, length * (0.5 + WARP_STRETCH_MOST * (1.0 - e)))
	if age >= maxf(WARP_ARRIVE, life):
		holder.transform = base
		return true
	return false


# A jump done (or its ship's world gone): its glow freed; a ship coming in
# left in place, one leaving hidden.
func _end_warp(warp: Dictionary) -> void:
	_warps.erase(warp)
	for key: String in ["flash", "streak"]:
		var node: Variant = warp[key]
		if node != null and is_instance_valid(node):
			(node as Node).queue_free()
		warp[key] = null
	var holder: Variant = warp["holder"]
	if not is_instance_valid(holder):
		return
	(holder as Node3D).transform = warp["base"]
	if not bool(warp["arrive"]) and not bool(warp["hidden"]):
		warp["hidden"] = true
		_hide(warp["ship"], warp["gone"])


# The jumps of `root`'s ships ended where they stand: a ship coming in put in
# place (one not shown yet stays hidden).
func _drop_warps(root: Node3D) -> void:
	for warp: Dictionary in _warps.duplicate():
		var holder: Variant = warp["holder"]
		if not is_instance_valid(holder) or (holder as Node3D).get_parent() == root:
			warp["hidden"] = true  # (not hidden by this: its fleet's going its own way)
			_end_warp(warp)


# A ship's hull in its holder's space (its space map's): the way its bow
# points (+-x or +-z, the narrower end of the longer of the two), its
# middle, length and breadth (the wider of its width and height). From its
# meshes' points (a sample), else `box`.
static func hull_shape(holder: Node3D, box: AABB) -> Dictionary:
	var points := _hull_points(holder)
	var lo := box.position
	var hi := box.end
	if points.size() >= 8:
		lo = Vector3(INF, INF, INF)
		hi = -lo
		for p in points:
			lo = lo.min(p)
			hi = hi.max(p)
	var size := hi - lo
	var axis := 0 if size.x >= size.z else 2
	var across := 2 - axis
	var forward := Vector3.ZERO
	forward[axis] = 1.0
	if points.size() >= 8:
		var reach: float = size[axis] * WARP_END_SHARE
		var ends := [[INF, -INF, INF, -INF], [INF, -INF, INF, -INF]]  # low end, high end: across and up, least and most
		for p in points:
			var end: Array = ends[0] if p[axis] <= lo[axis] + reach else (ends[1] if p[axis] >= hi[axis] - reach else [])
			if end.is_empty():
				continue
			end[0] = minf(end[0], p[across])
			end[1] = maxf(end[1], p[across])
			end[2] = minf(end[2], p.y)
			end[3] = maxf(end[3], p.y)
		var areas: Array[float] = []
		for end: Array in ends:
			areas.append(maxf(0.0, float(end[1]) - float(end[0])) * maxf(0.0, float(end[3]) - float(end[2])))
		if areas[0] < areas[1]:
			forward[axis] = -1.0
	return {"forward": forward, "center": (lo + hi) * 0.5, "length": maxf(size[axis], 1.0),
			"breadth": maxf(maxf(size[across], size.y), 1.0)}


# Up to WARP_SAMPLE of the points of the hull's meshes under `holder`, in its
# space: those at least WARP_HULL_SHARE as long as the longest (not the rooms,
# doors and turrets inside and on it, nor read for nothing on the main thread).
const WARP_HULL_SHARE := 0.25

static func _hull_points(holder: Node3D) -> PackedVector3Array:
	var meshes: Array = []  # [mesh, transform, longest side]
	var longest := 0.0
	for node: Node in holder.find_children("*", "MeshInstance3D", true, false):
		var mesh := node as MeshInstance3D
		if mesh.mesh == null:
			continue
		var xform := _relative(mesh, holder)
		var side := (xform * mesh.mesh.get_aabb()).get_longest_axis_size()
		meshes.append([mesh, xform, side])
		longest = maxf(longest, side)
	var sets: Array = []  # [points, transform]
	var total := 0
	for entry: Array in meshes:
		if float(entry[2]) < longest * WARP_HULL_SHARE:
			continue
		var mesh: MeshInstance3D = entry[0]
		var xform: Transform3D = entry[1]
		for surface in mesh.mesh.get_surface_count():
			var arrays := mesh.mesh.surface_get_arrays(surface)
			if arrays.size() <= Mesh.ARRAY_VERTEX or not arrays[Mesh.ARRAY_VERTEX] is PackedVector3Array:
				continue
			var points: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			sets.append([points, xform])
			total += points.size()
	var every := maxi(1, ceili(float(total) / WARP_SAMPLE))
	var out := PackedVector3Array()
	var seen := 0
	for entry: Array in sets:
		var points: PackedVector3Array = entry[0]
		var xform: Transform3D = entry[1]
		var i := (every - seen % every) % every
		while i < points.size():
			out.append(xform * points[i])
			i += every
		seen += points.size()
	return out


static func _relative(node: Node3D, ancestor: Node) -> Transform3D:
	var xform := Transform3D.IDENTITY
	var at: Node = node
	while at != null and at != ancestor:
		if at is Node3D:
			xform = (at as Node3D).transform * xform
		at = at.get_parent()
	return xform


# `base` stretched `along` times along `d` (a unit direction) and `across`
# times across it, about `pivot`, then moved by `shift` (all in its parent's
# space).
static func stretched(base: Transform3D, d: Vector3, pivot: Vector3, along: float, across: float,
		shift := Vector3.ZERO) -> Transform3D:
	var k := along - across
	var m := Basis(Vector3(across, 0, 0) + d * (d.x * k), Vector3(0, across, 0) + d * (d.y * k),
			Vector3(0, 0, across) + d * (d.z * k))
	return Transform3D(m * base.basis, pivot + shift + m * (base.origin - pivot))


# A jump's flash (at `at`) and streak (from `from`, along `way`), beside its ship.
func _add_glow(warp: Dictionary, at: Vector3, from: Vector3, way: Vector3) -> void:
	var holder: Node3D = warp["holder"]
	var root := holder.get_parent() as Node3D
	if root == null:
		return
	var breadth := float(warp["breadth"])
	var flash := MeshInstance3D.new()
	flash.name = "WarpFlash"
	var quad := QuadMesh.new()
	quad.size = Vector2.ONE * breadth * WARP_FLASH_SHARE
	flash.mesh = quad
	flash.material_override = _glow_material(WARP_FLASH_TEXTURE, true)
	flash.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	flash.position = at
	root.add_child(flash)
	var streak := MeshInstance3D.new()
	streak.name = "WarpStreak"
	streak.mesh = _crossed_quads()
	streak.material_override = _glow_material(WARP_STREAK_TEXTURE, false)
	streak.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	streak.position = from
	streak.set_meta("way", way.normalized())
	root.add_child(streak)
	warp["flash"] = flash
	warp["streak"] = streak


# A jump's glow `f` (0..1) through its life: the flash swelling quickly and
# both fading, the streak `reach` m long, thinning.
func _fade_glow(warp: Dictionary, f: float, reach: float) -> void:
	var fade := clampf(1.0 - f, 0.0, 1.0)
	var bright := fade * fade
	var flash: Variant = warp["flash"]
	if flash != null and is_instance_valid(flash):
		var node := flash as MeshInstance3D
		node.scale = Vector3.ONE * lerpf(0.3, 1.0, clampf(f * 5.0, 0.0, 1.0))
		_glow_color(node, bright)
	var streak: Variant = warp["streak"]
	if streak != null and is_instance_valid(streak):
		var node := streak as MeshInstance3D
		var way: Vector3 = node.get_meta("way")
		var side := way.cross(Vector3.UP)
		if side.length_squared() < 1e-6:
			side = way.cross(Vector3.RIGHT)
		side = side.normalized()
		var up := side.cross(way).normalized()
		var thick := float(warp["breadth"]) * WARP_STREAK_SHARE * lerpf(1.0, 0.4, clampf(f, 0.0, 1.0))
		node.basis = Basis(way * maxf(reach, 1.0), up * thick, side * thick)
		_glow_color(node, bright)


static func _glow_color(node: MeshInstance3D, bright: float) -> void:
	var m := node.material_override as StandardMaterial3D
	if m != null:
		m.albedo_color = Color(WARP_GLOW.r * WARP_GLOW_ENERGY, WARP_GLOW.g * WARP_GLOW_ENERGY,
				WARP_GLOW.b * WARP_GLOW_ENERGY, clampf(bright, 0.0, 1.0))
		node.visible = bright > 0.004


# An additive glow, out of the fog (as the ships are), facing the camera or not.
static func _glow_material(texture: String, billboard: bool) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	m.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	m.depth_draw_mode = BaseMaterial3D.DEPTH_DRAW_DISABLED
	m.cull_mode = BaseMaterial3D.CULL_DISABLED
	m.disable_fog = true
	m.albedo_texture = _warp_texture(texture)
	m.albedo_color = Color(WARP_GLOW.r, WARP_GLOW.g, WARP_GLOW.b, 0.0)
	if billboard:
		m.billboard_mode = BaseMaterial3D.BILLBOARD_ENABLED
		m.billboard_keep_scale = true
	return m


# Battlefront's effect texture `name` (as Bf2Effects reads them), else a soft
# round glow.
static func _warp_texture(name: String) -> Texture2D:
	if _warp_textures.has(name):
		return _warp_textures[name]
	var texture: Texture2D = null
	var path := ProjectSettings.globalize_path(WARP_TEXTURES.path_join(name + ".png"))
	if FileAccess.file_exists(path):
		var image := Image.load_from_file(path)
		if image != null:
			image.generate_mipmaps()
			texture = ImageTexture.create_from_image(image)
	if texture == null:
		var gradient := Gradient.new()
		gradient.set_color(0, Color(1, 1, 1, 1))
		gradient.set_color(1, Color(1, 1, 1, 0))
		var soft := GradientTexture2D.new()
		soft.gradient = gradient
		soft.fill = GradientTexture2D.FILL_RADIAL
		soft.fill_from = Vector2(0.5, 0.5)
		soft.fill_to = Vector2(1.0, 0.5)
		texture = soft
	_warp_textures[name] = texture
	return texture


# Two quads crossed along +x (0 to 1), half a unit to each side: the streak,
# its texture's length along x.
static func _crossed_quads() -> ArrayMesh:
	if _streak_mesh != null:
		return _streak_mesh
	var points := PackedVector3Array([
		Vector3(0, -0.5, 0), Vector3(1, -0.5, 0), Vector3(1, 0.5, 0), Vector3(0, 0.5, 0),
		Vector3(0, 0, -0.5), Vector3(1, 0, -0.5), Vector3(1, 0, 0.5), Vector3(0, 0, 0.5)])
	var uvs := PackedVector2Array([Vector2(0, 1), Vector2(1, 1), Vector2(1, 0), Vector2(0, 0),
		Vector2(0, 1), Vector2(1, 1), Vector2(1, 0), Vector2(0, 0)])
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = points
	arrays[Mesh.ARRAY_TEX_UV] = uvs
	arrays[Mesh.ARRAY_INDEX] = PackedInt32Array([0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7])
	_streak_mesh = ArrayMesh.new()
	_streak_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return _streak_mesh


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


# The haze (k) on a ship `d` meters from the camera under `environment`'s
# fog, at most `most`. A Battlefront map's depth fog: rising from its start
# to `most` at HAZE_REACH times its end. Galaxies' exponential fog (bug report
# 300: over Tatooine the ships were flat tan up close): what the scene's fog
# puts on the ground at that distance, 1 - e^(-density d), as Godot's is; the
# depth fog's begin and end are Godot's defaults there (10 and 100 m), which
# hazed every ship past 400 m all it could be.
static func haze_at(d: float, environment: Environment, most := HAZE_MAX) -> float:
	if environment == null or not environment.fog_enabled:
		return 0.0
	if environment.fog_mode == Environment.FOG_MODE_EXPONENTIAL:
		return minf(most, 1.0 - exp(-maxf(d, 0.0) * environment.fog_density))
	var begin := environment.fog_depth_begin
	var reach := maxf(begin + 1.0, environment.fog_depth_end * HAZE_REACH)
	return most * clampf((d - begin) / (reach - begin), 0.0, 1.0)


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
	for ship: Dictionary in _ships:
		var k := 0.0
		if fogged:
			var local := (ship["inverse"] as Transform3D) * camera
			var box: AABB = ship["box"]
			k = haze_at(local.distance_to(local.clamp(box.position, box.end)), environment, most)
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
