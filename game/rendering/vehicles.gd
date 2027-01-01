# A match's vehicles, drawn: each class's model (bf2tool export-vehicle's
# glTF) where the server says the vehicle is. A driven vehicle is drawn
# where its driver is drawn (the own one where it's predicted, others'
# where they're shown, a little in the past), so the rider and the vehicle
# move together; an empty one eases to where it is. Models face +z; a yaw of
# 0 faces -z, so they turn by yaw + PI.
# A walker steps as it goes (its export's clips, in place): a start, then
# its two strides in turn at its speed (StrideSpeed is theirs), and a stop
# from whichever pose it's in; it idles, turns on the spot, and falls when
# destroyed.
# A gunner's turret (the hover tank's, the combat speeder's missile pod)
# turns and tilts on the model with the gunner's aim (its seat's TurretNode
# and PitchNode), about the vehicle's own up and right.
# Its wheels and treads (the Hailfire's hoops, the snail tank's treads) roll
# as it goes, as Battlefront II has them: their textures scroll by its speed
# and turn as drawn (its class's "wheels": spin_wheels), its own and others'.
# Hurt, a vehicle smokes, sparks and burns as its class's damage effects say;
# a hover vehicle on the move trails its wake (dust).
# Its engine runs while someone drives it (its class's EngineSound: loops
# whose pitch and gain follow its speed, acceleration, health and how long
# it's been on or off), and a walker's feet stomp as they land. A
# starfighter's engine shifts as it speeds up and slows (BoostSound: the
# highest going into a boost), and its wingtips trail contrails that grow as
# it boosts (ContrailEffect). Its takeoff clip (its S-foils, landing gear,
# hatches) plays as it lifts off and back as it lands (_takeoff_pose).
# Destroyed (seen to go: not one already gone when first seen), it ends as
# its class has it: its explosion where it goes off and the sound it dies
# with; a walker (or a creature) falls (its death clip), a walker's last
# explosion as it lands; then it flies apart into its chunks (Bf2Map's,
# drifting in space), a turret leaving its wreck standing. A Galaxies
# vehicle plays its client effect instead (SwgExplosion), and badly hurt
# plays another now and then (SwgDamageEffect: its thruster sparking).
extends RefCounted

const Bf2Map = preload("res://rendering/bf2_map.gd")
const GalaxiesShips = preload("res://rendering/galaxies_ships.gd")
const PerfSwitches = preload("res://rendering/perf_switches.gd")  # admin report 258's A/B

const EASE := 12.0  # 1/s: how fast an empty vehicle's drawn place catches up
const WALKING := 0.4  # m/s: a walker going slower is standing
const TURNING := 0.35  # rad/s: a standing walker turning faster turns on the spot
const ENGINE_OFF := 4.0  # s: an engine turned off this long is silent
const ENGINE_BAND := 0.03  # of top speed: a change in speed smaller than this doesn't move an engine's pitch
const ENGINE_EASE := 6.0  # 1/s: how fast an engine's pitch follows its speed
const SWG_EFFECTS := "res://imported_assets/effects/swg_vehicles/"  # swgtool export-effects
const SPARK_BELOW := 50.0  # % health: a Galaxies vehicle under it sparks (ASSUMPTION)
const SPARK_WAIT := Vector2(1.5, 4.0)  # s between its sparks (ASSUMPTION)
const SWG_BLAST_TIME := 1.5  # s its explosion's fireball keeps coming (its effect says 20: a lair's; ASSUMPTION)
const SWG_SPARK_TIME := 0.6  # s each spark burst keeps coming (ASSUMPTION)
const FALLEN_LINGER := 10.0  # s one fallen without a wreck or chunks lies there (a tauntaun; ASSUMPTION)
const WRECK_CLEARED := 2.5  # m: a vehicle put this near a wreck (its turret back) takes it away
const WALKER_RIDER_BONE := "bone_root"  # an open walker's pilot node (walker_rider_seat)
# A FollowGround vehicle (Galaxies' speeders) is drawn pitched and rolled with
# the ground under its hull, at most this far (ASSUMPTION: past it the ground
# is a cliff face), and level once it's this much further off the ground than
# it rides (off a crest, on a floor, over deep water). Bug report 77: drawn
# level on a hillside, one side was in the slope and the other over 2 m up.
const TILT_MAX := deg_to_rad(40.0)
const TILT_FADE := Vector2(0.3, 1.3)  # m off its ride height: tilted up to x, level from y
const WHEEL_EASE := 10.0  # 1/s: how fast the speed and turn its wheels roll by follow what's drawn
const WHEEL_JUMP := 150.0  # m/s: drawn moving faster (put somewhere new), it didn't roll there
# A starfighter's contrails are drawn within CONTRAIL_NEAR m of the camera
# and stop past CONTRAIL_FAR (their puffs are under 0.5 m: past that a pixel
# or two; a space battle's dozens of ships each trailed 4 to 8).
const CONTRAIL_NEAR := 250.0
const CONTRAIL_FAR := 300.0
const CONTRAIL_KEYS: Array[String] = ["contrail0", "contrail1", "contrail2", "contrail3", "contrail4", "contrail5",
		"contrail6", "contrail7", "contrail8", "contrail9", "contrail10", "contrail11"]
const BOOST_SOUND_GAP := 0.4  # s: one of its boost sounds plays at most this often
# A vehicle further than FAR_FROM m from the camera has its effects and
# engine worked out every FAR_STRIDE-th frame, staggered, with the time
# gone by since (PerfSwitches.far_vehicles); nearer, every frame.
const FAR_FROM := 150.0
const FAR_STRIDE := 4
const LAID := &"laid"  # an entry's: its effects and engine worked out once
# A flyer's takeoff clip, by its name: Battlefront II's "takeoff" (its
# AnimationName bank's), as bf2tool export-vehicle names it, or by its hash
# (as exports before it knew the name have it).
const TAKEOFF_CLIPS: Array[String] = ["takeoff", "2e85b141"]
# An effect on a flyer is held to the bone of its model's surface nearest it
# within this many m (_holder): Battlefront's engines' glow sits 0.15-0.55 m
# behind its nozzles.
const ANCHOR_REACH := 1.5
const _NONE: Array = []

var classes: Array = []      # the battlefield's "vehicles" (SwbfoClient.get_battlefield)
var _root: Node3D
var _effects: RefCounted     # the game's Bf2Effects (null: none)
var _audio: RefCounted       # the game's Bf2Audio (null: none)
var derived := {}            # a summoned ship's class index -> the class it's built on (SwbfoClient.get_ship_classes)
var ship_looks := {}         # a summoned ship's class index -> what its parts show (SwbfoClient.get_ship_class_looks)
var cockpit_of := 0          # the pilot (entity id) whose ship is seen from its cockpit (a Galaxies one's drawn, GalaxiesShips)
var _templates := {}         # class index -> Node3D (a loaded model, kept out of the tree)
var _nodes := {}             # vehicle id -> {node, class, alive}
var _cables := {}            # Stage 11: snowspeeder id -> its tow cable's MeshInstance3D
var looks: RefCounted        # the game's ActionLooks (null: none), for Galaxies' client effects
var space := false           # a space battle: chunks drift, and nothing scorches
# An explosion's shake of the view (the session's add_shake: at, amount,
# length, radius; unset: none), a vehicle's own as it blows up (admin report 358).
var shake := Callable()
var exploded := 0            # vehicles seen blown up so far
var _dying: Array = []       # fallen, falling: {node, class, age, until, landed, velocity}
var _frame := 0             # update()s so far (FAR_STRIDE's stagger)
var _wrecks: Array = []      # turrets' wrecks left standing: Node3D
var _wreck_templates := {}   # file -> Node3D (null: it failed)
var _anchor_bones := {}      # "<class>|<point>" -> the bone an effect there rides on, "<class>" -> its surface (_anchor_bone)
var _clock := 0.0
var _view := Vector3.ZERO     # the camera's place this frame (contrails' reach)
var _view_known := false
# The drawn terrain's height at game (x, z), NAN where there's none (the
# session's SwbfoTerrain; not set: nothing is tilted to the ground).
var ground_height: Callable


func setup(root: Node3D, vehicle_classes: Array, effects: RefCounted = null, audio: RefCounted = null) -> void:
	clear()
	_root = root
	classes = vehicle_classes
	_effects = effects
	_audio = audio


func clear() -> void:
	for entry: Dictionary in _nodes.values():
		var node: Node = entry["node"]
		if is_instance_valid(node):
			node.queue_free()
	_nodes.clear()
	for cable: Node in _cables.values():
		if is_instance_valid(cable):
			cable.queue_free()
	_cables.clear()
	for template: Node in _templates.values():
		if is_instance_valid(template):
			template.free()
	_templates.clear()
	for d: Dictionary in _dying:
		if is_instance_valid(d["node"]):
			(d["node"] as Node).queue_free()
	_dying.clear()
	for wreck: Variant in _wrecks:
		if is_instance_valid(wreck):
			(wreck as Node).queue_free()
	_wrecks.clear()
	for template: Variant in _wreck_templates.values():
		if template != null and is_instance_valid(template):
			(template as Node).free()
	_wreck_templates.clear()
	_anchor_bones.clear()


# A summoned ship (docs/SHIPS.md) is drawn, seated and viewed as the class
# it's built on; its stats are the server's and the client's own.
func class_of(index: int) -> Dictionary:
	index = int(derived.get(index, index))
	return classes[index] if index >= 0 and index < classes.size() else {}


# A point in a vehicle's model space (+z forward) in the world, for a vehicle
# at `position` with heading `yaw`.
static func to_world(position: Vector3, yaw: float, local: Vector3) -> Vector3:
	return position + Basis(Vector3.UP, yaw + PI) * local


# How a FollowGround vehicle of class `index` at `position` heading `yaw` is
# drawn tilted (applied over its heading, about its middle at the ground): the
# ground's slope across its hull, along and across it, as the drawn terrain
# has it. Identity for any other, and level off the terrain (TILT_FADE). The
# server keeps it level: its box, its guns and its handling don't tilt.
func ground_tilt(index: int, position: Vector3, yaw: float) -> Quaternion:
	var c := class_of(index)
	if not bool(c.get("follow_ground", false)) or not ground_height.is_valid():
		return Quaternion.IDENTITY
	var under := _ground_y(position)
	if is_nan(under):
		return Quaternion.IDENTITY
	var off := absf(position.y - float(c.get("altitude", 0.0)) - under)
	var weight := 1.0 - clampf((off - TILT_FADE.x) / (TILT_FADE.y - TILT_FADE.x), 0.0, 1.0)
	if weight <= 0.0:
		return Quaternion.IDENTITY
	var lo: Vector3 = c.get("bounds_min", Vector3(-0.5, 0.0, -1.0))
	var hi: Vector3 = c.get("bounds_max", Vector3(0.5, 1.0, 1.0))
	var turn := Basis(Vector3.UP, yaw + PI)
	var middle := position + turn * Vector3((lo.x + hi.x) * 0.5, 0.0, (lo.z + hi.z) * 0.5)
	var along := turn * Vector3(0.0, 0.0, maxf(0.5, (hi.z - lo.z) * 0.45))
	var across := turn * Vector3(maxf(0.3, (hi.x - lo.x) * 0.45), 0.0, 0.0)
	var heights := [_ground_y(middle + along), _ground_y(middle - along),
			_ground_y(middle + across), _ground_y(middle - across)]
	for h: float in heights:
		if is_nan(h):
			return Quaternion.IDENTITY
	var t1 := along * 2.0 + Vector3.UP * (float(heights[0]) - float(heights[1]))
	var t2 := across * 2.0 + Vector3.UP * (float(heights[2]) - float(heights[3]))
	var normal := t1.cross(t2).normalized()
	if normal.y < 0.0:
		normal = -normal
	var angle := acos(clampf(normal.y, -1.0, 1.0))
	if angle < 1e-4:
		return Quaternion.IDENTITY
	var tilt := Quaternion(Vector3.UP, normal)
	if angle > TILT_MAX:
		tilt = Quaternion.IDENTITY.slerp(tilt, TILT_MAX / angle)
	return Quaternion.IDENTITY.slerp(tilt, weight)


func _ground_y(at: Vector3) -> float:
	return float(ground_height.call(at.x, at.z))


# A vehicle's drawn model (null: not drawn, or its end under way).
func node_of(id: int) -> Node3D:
	var entry: Dictionary = _nodes.get(id, {})
	return entry["node"] if not entry.is_empty() and is_instance_valid(entry["node"]) else null


# Where a shot that struck a vehicle goes off (an impact's or explosion's
# "vehicle" and "offset", admin report 357): {position, node}: on the vehicle as
# it's drawn now, and its model (the burst rides on it); else, or not on one,
# where the server says, and null. The server's spot is the vehicle where its
# shooter saw it: a starfighter's 20 m and more behind it as its pilot sees it.
func struck(event: Dictionary) -> Dictionary:
	var node: Node3D = node_of(int(event.get("vehicle", 0))) if event.has("vehicle") else null
	if node == null:
		return {"position": event["position"], "node": null}
	return {"position": node.global_position + (event.get("offset", Vector3.ZERO) as Vector3), "node": node}


# Every vehicle drawn, those going down too (ShipLights: those inside a
# capital ship are lit by its own light).
func drawn() -> Array[Node3D]:
	var out: Array[Node3D] = []
	for entry: Dictionary in _nodes.values():
		if is_instance_valid(entry["node"]):
			out.append(entry["node"])
	for d: Dictionary in _dying:
		if is_instance_valid(d["node"]):
			out.append(d["node"])
	return out


func _template(index: int) -> Node3D:
	index = int(derived.get(index, index))
	if _templates.has(index):
		return _templates[index]
	var node := _load(str(class_of(index).get("model", "")))
	hold_aimers(node)
	_templates[index] = node
	return node


# Admin report 368 ("that walkers head is messed up"): Battlefront II poses a
# vehicle's aimers and barrels (its AimerNodeName, BarrelNodeName and
# TurretNodeName nodes) by aim, never by its clips, and the walkers' clips
# hold some of them in a frame of their own, not the one the model is skinned
# in. The AT-AT's every clip turned its head half a turn about a slanted axis
# (on its side, upside down, its chin and side guns left hanging ahead of it),
# an AT-ST turning on the spot did the same to its ear guns and chin guns,
# and the AT-TE's cannon sat 3.9 m ahead of its mount. Each clip's tracks on
# a bone named aimer* or barrel*, and on the bones under it, are taken out,
# so those parts rest as modelled on what carries them (the AT-AT's head
# still rides its body's sway), and a gunner's turret turns by its aim alone
# (_aim_turrets), the clip no longer setting it back each frame. Returns the
# tracks taken out.
static func hold_aimers(node: Node3D) -> int:
	if node == null:
		return 0
	var skeletons := node.find_children("*", "Skeleton3D", true, false)
	if skeletons.is_empty():
		return 0
	var skeleton: Skeleton3D = skeletons[0]
	var held := {}  # bone index -> true
	for bone in skeleton.get_bone_count():
		var at: int = bone
		while at >= 0:
			var bone_name := skeleton.get_bone_name(at).to_lower()
			if bone_name.begins_with("aimer") or bone_name.begins_with("barrel"):
				held[bone] = true
				break
			at = skeleton.get_bone_parent(at)
	if held.is_empty():
		return 0
	var taken := 0
	for player: AnimationPlayer in node.find_children("*", "AnimationPlayer", true, false):
		for clip: String in player.get_animation_list():
			var anim := player.get_animation(clip)
			for t in range(anim.get_track_count() - 1, -1, -1):
				var path := anim.track_get_path(t)
				if path.get_subname_count() == 0:
					continue
				if held.has(skeleton.find_bone(str(path.get_subname(0)))):
					anim.remove_track(t)
					taken += 1
	return taken


func _load(model: String) -> Node3D:
	if model == "" or not FileAccess.file_exists(model):
		return null
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(model, state) != OK:
		return null
	var scene := document.generate_scene(state) as Node3D
	Bf2Map.show_baked_colors(scene)
	return scene


# `vehicles`: SwbfoClient.get_vehicles(); `shown`: entity id -> its drawn
# {position, yaw} (the own character's predicted state, others' presented
# ones), for driven vehicles.
func update(vehicles: Array, shown: Dictionary, delta: float) -> void:
	_clock += delta
	var camera := _root.get_viewport().get_camera_3d() if _root != null and _root.is_inside_tree() else null
	_view_known = camera != null
	_view = camera.global_position if camera != null else Vector3.ZERO
	_update_dying(delta)
	_frame += 1
	var seen := {}
	for v: Dictionary in vehicles:
		var id := int(v["id"])
		seen[id] = true
		var index := int(v["vehicle"])
		if not _nodes.has(id):
			if not bool(v["alive"]):
				continue  # gone before it was seen (or its end is under way: _dying)
			_clear_wrecks(v["position"])
			var template := _template(index)
			var node: Node3D = template.duplicate() if template != null else _stand_in(index)
			_root.add_child(node)
			node.position = v["position"]
			node.rotation.y = float(v["yaw"]) + PI
			var players := node.find_children("*", "AnimationPlayer", true, false)
			_nodes[id] = {"node": node, "class": index, "walk": {
				"player": players[0] if not players.is_empty() else null, "state": "", "next": "a",
				"last": node.position, "yaw": node.rotation.y, "speed": 0.0, "turn": 0.0},
				"turrets": _find_turrets(node, index),
				"wheels": find_wheels(node, class_of(index).get("wheels", []))}
		var entry: Dictionary = _nodes[id]
		entry["state"] = v
		if not bool(v["alive"]):
			_die(id, entry, v)
			continue
		var node: Node3D = entry["node"]
		node.visible = true
		var driver := int(v["driver"])
		var flyer := str(class_of(index).get("kind", "")) == "flyer"
		if GalaxiesShips.is_galaxies(class_of(index)):
			# Its parts' pieces, and its cockpit from inside (docs/SHIPS.md Part 7).
			var model := str(class_of(index).get("model", ""))
			GalaxiesShips.dress(entry, model, ship_looks.get(index, {}), class_of(index).get("seats", []))
			GalaxiesShips.set_cockpit(entry, model, cockpit_of != 0 and driver == cockpit_of, _load)
			GalaxiesShips.fold_wings(entry, model, flyer and landed_pose(class_of(index), v), delta)
		# Its heading as drawn, kept apart from the node's rotation, which
		# a FollowGround vehicle's tilt mixes into.
		var heading := float(entry.get("heading", node.rotation.y))
		if driver != 0 and shown.has(driver):
			var at: Dictionary = shown[driver]
			node.position = at["position"]
			heading = float(at["yaw"]) + PI
			node.rotation.y = heading
			if flyer:
				node.rotation.x = -float(at.get("pitch", 0.0))  # its nose, up or down
				node.rotation.z = float(at.get("roll", 0.0))
			else:
				node.rotation.x = 0.0
				node.rotation.z = 0.0
		else:
			var t := minf(1.0, EASE * delta)
			node.position = node.position.lerp(v["position"], t)
			heading = lerp_angle(heading, float(v["yaw"]) + PI, t)
			node.rotation.y = heading
			if flyer:
				node.rotation.x = lerp_angle(node.rotation.x, -float(v.get("pitch", 0.0)), t)
				node.rotation.z = lerp_angle(node.rotation.z, float(v.get("bank", 0.0)), t)
			else:
				node.rotation.x = 0.0
				node.rotation.z = 0.0
		entry["heading"] = heading
		entry.erase("tilt")
		if not flyer:
			var tilt := ground_tilt(index, node.position, heading - PI)
			if tilt != Quaternion.IDENTITY:
				node.quaternion = tilt * Quaternion(Vector3.UP, heading)
				entry["tilt"] = tilt
		if str(class_of(index).get("kind", "")) == "walker":
			_step(entry, bool(v["alive"]), delta)
		elif flyer:
			_takeoff_pose(entry, v, delta)
		elif entry["walk"]["player"] != null and (entry["walk"]["player"] as AnimationPlayer).has_animation("walk"):
			_gait(entry, bool(v["alive"]), delta)  # Stage 12: a creature mount
		_aim_turrets(entry, v, shown)
		spin_wheels(entry, delta)
		var step := float(entry.get("owed", 0.0)) + delta
		if PerfSwitches.far_vehicles and _view_known and entry.has(LAID) \
				and posmod(_frame + id, FAR_STRIDE) != 0 \
				and node.global_position.distance_squared_to(_view) > FAR_FROM * FAR_FROM:
			entry["owed"] = step  # (far off: its turn comes)
			continue
		entry["owed"] = 0.0
		_update_effects(entry, v)
		_update_sparks(entry, v)
		_update_engine(entry, v, step)
		entry[LAID] = true
	_update_cables(vehicles)
	for id: int in _nodes.keys():
		if not seen.has(id):
			if _audio != null and not entry_engine(_nodes[id]).is_empty():
				_audio.stop_engine(entry_engine(_nodes[id]))
			(_nodes[id]["node"] as Node).queue_free()
			_nodes.erase(id)


# Stage 11: each snowspeeder's tow cable, from under its tail to the walker
# it holds, sagging a little: a thin dark line, redrawn each frame.
func _update_cables(vehicles: Array) -> void:
	var towing := {}
	for v: Dictionary in vehicles:
		var target := int(v.get("towing", 0))
		var id := int(v["id"])
		if target == 0 or not _nodes.has(id) or not _nodes.has(target) or not bool(v["alive"]):
			continue
		towing[id] = true
		if not _cables.has(id):
			var line := MeshInstance3D.new()
			line.mesh = ImmediateMesh.new()
			var material := StandardMaterial3D.new()
			material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
			material.albedo_color = Color(0.12, 0.12, 0.12)
			line.material_override = material
			line.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			_root.add_child(line)
			_cables[id] = line
		var from: Vector3 = (_nodes[id]["node"] as Node3D).global_position
		var walker: Node3D = _nodes[target]["node"]
		# Round its legs: wound low on the walker, a few meters up.
		var to := walker.global_position + Vector3.UP * 3.0
		var mesh: ImmediateMesh = (_cables[id] as MeshInstance3D).mesh
		mesh.clear_surfaces()
		mesh.surface_begin(Mesh.PRIMITIVE_LINE_STRIP)
		const SEGMENTS := 16
		for i in SEGMENTS + 1:
			var t := float(i) / SEGMENTS
			var p := from.lerp(to, t)
			p.y -= sin(t * PI) * minf(6.0, from.distance_to(to) * 0.06)
			mesh.surface_add_vertex(p)
		mesh.surface_end()
	for id: int in _cables.keys():
		if not towing.has(id):
			(_cables[id] as Node).queue_free()
			_cables.erase(id)


# Its damage effects for its health, and its wake while it moves (a hover
# vehicle's, from under it).
func _update_effects(entry: Dictionary, v: Dictionary) -> void:
	if _effects == null:
		return
	var node: Node3D = entry["node"]
	var c := class_of(int(entry["class"]))
	var running: Dictionary = entry.get("effects", {})
	# A Galaxies ship's pieces changed (GalaxiesShips.dress): its glow and
	# contrails move to the shown pieces' (lit again below).
	var spots_rev := int(entry.get("swg_spots_rev", 0))
	if int(entry.get("spots_rev", 0)) != spots_rev:
		entry["spots_rev"] = spots_rev
		for key: String in running.keys():
			if key.begins_with("thrust"):
				var old: Variant = running[key]
				running.erase(key)
				if is_instance_valid(old):
					(old as Node).queue_free()
			elif key.begins_with("contrail"):
				_run(node, running, key, "", Vector3.ZERO, false)
	var percent := 100.0 * float(v["health"]) / maxf(1.0, float(v["max_health"]))
	var list: Array = c.get("damage_effects", [])
	for i in list.size():
		var e: Dictionary = list[i]
		_run(node, running, "damage%d" % i, str(e["effect"]), e["at"],
				bool(v["alive"]) and percent <= float(e["start"]) and percent > float(e["stop"]), entry)
	var wake := str(c.get("wake_effect", ""))
	if wake != "":
		var moving := (v["velocity"] as Vector3).length() > 3.0 and bool(v["alive"])
		_run(node, running, "wake", wake, Vector3(0, -float(c.get("altitude", 0.0)), 0), moving)
	var contrails: Array = c.get("contrails", _NONE)
	var contrail := str(c.get("contrail_effect", ""))
	if not contrails.is_empty() or contrail != "":
		var speed := (v["velocity"] as Vector3).length()
		var flying := bool(v["alive"]) and not bool(v.get("grounded", false)) and speed > 15.0
		if contrails.is_empty():
			# (A class written without them: one, at its tail.)
			var bmin: Vector3 = c.get("bounds_min", Vector3.ZERO)
			_run(node, running, "contrail", contrail, Vector3(0, 0, bmin.z * 0.85), flying)
		else:
			_update_contrails(entry, node, running, c, contrails, speed, flying)
	# A starfighter's engines' glow while it's flown, swelling from its least
	# speed to boosting (Battlefront's ThrustEffect, Min/MaxScale).
	var thrusts: Array = c.get("thrusts", [])
	if not thrusts.is_empty():
		var lit := bool(v["alive"]) and int(v.get("driver", 0)) != 0
		var least := float(c.get("min_speed", 0.0))
		var most := maxf(least + 1.0, maxf(float(c.get("boost_speed", 0.0)), float(c.get("top_speed", 1.0))))
		var t := clampf(((v["velocity"] as Vector3).length() - least) / (most - least), 0.0, 1.0)
		# A Galaxies ship's: at its shown engines' exhausts (GalaxiesShips.effect_spots).
		var spots: Array = entry.get("swg_exhausts", _NONE)
		for i in (spots.size() if not spots.is_empty() else thrusts.size()):
			var th: Dictionary = thrusts[mini(i, thrusts.size() - 1)]
			var key := "thrust%d" % i
			if lit and not running.has(key):
				var spot: Node3D = spots[i] if i < spots.size() else null
				running[key] = _thrust_node(entry, str(th["effect"]), th["at"], spot)
			elif not lit and running.has(key):
				var old: Node3D = running[key]
				running.erase(key)
				if is_instance_valid(old):
					old.queue_free()
			if running.has(key) and is_instance_valid(running[key]):
				var size := lerpf(float(th.get("min_scale", 1.0)), float(th.get("max_scale", 1.0)), t)
				(running[key] as Node3D).scale = Vector3.ONE * maxf(0.05, size)
	entry["effects"] = running


# A starfighter's contrails, Battlefront's (bug report 218): thin and thick
# ones at each wingtip (its ContrailEffect sets), each from its least speed
# (min_speed, of its boosted speed), growing from its min_scale there to its
# max_scale boosting flat out. ASSUMPTION: Battlefront's files give no speed
# for the thin ones; they show from a standstill too (the thick ones' 0), and
# the growth is on the boosted speed, as its engine's Speed is (engine_top).
# Drawn near the camera only (CONTRAIL_NEAR, off past CONTRAIL_FAR).
func _update_contrails(entry: Dictionary, node: Node3D, running: Dictionary, c: Dictionary, contrails: Array,
		speed: float, flying: bool) -> void:
	var near := not _view_known
	if _view_known:
		var reach := CONTRAIL_FAR if bool(entry.get("contrails_near", false)) else CONTRAIL_NEAR
		near = node.global_position.distance_squared_to(_view) < reach * reach
	entry["contrails_near"] = near
	var fraction := speed / engine_top(c)
	# A Galaxies ship's: at its shown guns' contrail points (GalaxiesShips.effect_spots).
	var spots: Array = entry.get("swg_contrails", _NONE)
	for i in mini(spots.size() if not spots.is_empty() else contrails.size(), CONTRAIL_KEYS.size()):
		var e: Dictionary = contrails[mini(i, contrails.size() - 1)]
		var key: String = CONTRAIL_KEYS[i]
		var least := float(e.get("min_speed", 0.0))
		var on := flying and near and fraction >= least
		var spot: Node3D = spots[i] if i < spots.size() else null
		_run(node, running, key, str(e["effect"]), e["at"], on, entry, spot)
		if on and running.has(key) and is_instance_valid(running[key]):
			var t := clampf((fraction - least) / maxf(0.01, 1.0 - least), 0.0, 1.0)
			var size := lerpf(float(e.get("min_scale", 1.0)), float(e.get("max_scale", 1.0)), t)
			(running[key] as Node3D).scale = Vector3.ONE * maxf(0.05, size)


# An engine's glow: its effect held to the engine (its particles go with
# the ship, not left behind it at speed), streaming back out of it.
func _thrust_node(entry: Dictionary, effect: String, at: Vector3, spot: Node3D = null) -> Node3D:
	# Its effect's up: back, out of the engine (models face +z).
	var holder := _holder(entry, Transform3D(Basis.from_euler(Vector3(-PI * 0.5, 0, 0)), at), spot)
	var glow: Node3D = _effects.attach_trail(holder, effect)
	if glow != null:
		for p: Node in glow.get_children():
			if p is CPUParticles3D:
				(p as CPUParticles3D).local_coords = true
	return holder


# A holder for an effect at `place` (in its model's space as the model
# rests: Battlefront's hardpoints, as export-vehicle writes them), on
# `entry`'s vehicle. On a flyer whose takeoff clip moves its parts (bug
# report 316), it's held to the part it's on: the bone the model's surface
# nearest it is skinned to (_anchor_bone), through a BoneAttachment3D, so it
# goes where that part is drawn: the X-wing's engines and wingtips on its
# S-foils, opened 15 degrees in flight (its contrails were a metre off its
# wingtips), the Belbullab-22's engines set down with its body landed. Any
# other: under the vehicle's node, as before. Given a `spot` (a Galaxies
# ship's hardpoint node: GalaxiesShips.effect_spots), there instead, turned
# as `place` is in the vehicle's space (it goes where the spot goes: on a
# wing, as it folds).
func _holder(entry: Dictionary, place: Transform3D, spot: Node3D = null) -> Node3D:
	var node: Node3D = entry["node"]
	var holder := Node3D.new()
	if spot != null:
		holder.transform = Transform3D(space_of(node, spot).basis.orthonormalized().inverse() * place.basis, Vector3.ZERO)
		spot.add_child(holder)
		return holder
	holder.transform = place
	var bone_name := ""
	if str(entry.get("takeoff_clip", "")) != "":
		bone_name = _anchor_bone(entry, place.origin)
	var skeleton: Skeleton3D = null
	if bone_name != "":
		var skeletons: Array = node.find_children("*", "Skeleton3D", true, false)
		if not skeletons.is_empty():
			skeleton = skeletons[0]
	var bone: int = skeleton.find_bone(bone_name) if skeleton != null else -1
	if bone < 0:
		node.add_child(holder)
		return holder
	var attachments: Dictionary = entry.get("attachments", {})
	var attachment: BoneAttachment3D = null
	var made: Variant = attachments.get(bone, null)
	if is_instance_valid(made):
		attachment = made
	if attachment == null:
		attachment = BoneAttachment3D.new()
		attachment.bone_name = bone_name
		skeleton.add_child(attachment)
		attachment.transform = skeleton.get_bone_global_pose(bone)  # (where it is till the skeleton next updates)
		attachments[bone] = attachment
		entry["attachments"] = attachments
	# Where `place` is in the bone's own space, the model at rest: the
	# attachment carries it as the bone moves.
	holder.transform = skeleton.get_bone_global_rest(bone).affine_inverse() \
			* space_of(node, skeleton).affine_inverse() * place
	attachment.add_child(holder)
	return holder


# `child`'s transform in `ancestor`'s space (identity if it isn't under it).
static func space_of(ancestor: Node, child: Node) -> Transform3D:
	var out := Transform3D.IDENTITY
	var at := child
	while at != null and at != ancestor:
		if at is Node3D:
			out = (at as Node3D).transform * out
		at = at.get_parent()
	return out if at == ancestor else Transform3D.IDENTITY


# The bone an effect at `at` (its model's space, at rest) rides on, for
# `entry`'s class: found once per class and point (nearest_bone), its model's
# surface read once per class (rest_surface), "" for none.
func _anchor_bone(entry: Dictionary, at: Vector3) -> String:
	var key := "%d|%s" % [int(entry["class"]), str(at)]
	if not _anchor_bones.has(key):
		var surface_key := "%d" % int(entry["class"])
		if not _anchor_bones.has(surface_key):
			_anchor_bones[surface_key] = rest_surface(entry["node"])
		_anchor_bones[key] = nearest_bone(_anchor_bones[surface_key], at)
	return str(_anchor_bones[key])


# `node`'s skinned model's surface as it rests, in `node`'s space: each
# vertex's place and the bone it's skinned to most, by name ({points:
# PackedVector3Array, bones: PackedStringArray}; empty with no skinned mesh).
# (Battlefront's models are one skinned mesh, each part's surface on its
# part's bone alone.)
static func rest_surface(node: Node3D) -> Dictionary:
	var out := {"points": PackedVector3Array(), "bones": PackedStringArray()}
	var out_points: PackedVector3Array = out["points"]
	var out_bones: PackedStringArray = out["bones"]
	for mi: MeshInstance3D in node.find_children("*", "MeshInstance3D", true, false):
		if mi.mesh == null or mi.skin == null:
			continue
		var skeleton: Skeleton3D = null
		if not mi.skeleton.is_empty():
			skeleton = mi.get_node_or_null(mi.skeleton) as Skeleton3D
		if skeleton == null:
			skeleton = mi.get_parent() as Skeleton3D
		if skeleton == null:
			continue
		var skin := mi.skin
		var to_node := space_of(node, skeleton)
		# Each bind's bone and where it puts a vertex at rest (rest * bind *
		# vertex, in the skeleton's space), into `node`'s.
		var bind_names := PackedStringArray()
		var bind_rests: Array[Transform3D] = []
		for b in skin.get_bind_count():
			var bone := skin.get_bind_bone(b)
			if bone < 0:
				bone = skeleton.find_bone(String(skin.get_bind_name(b)))
			bind_names.append(skeleton.get_bone_name(bone) if bone >= 0 else "")
			bind_rests.append(to_node * skeleton.get_bone_global_rest(bone) * skin.get_bind_pose(b) if bone >= 0
					else Transform3D.IDENTITY)
		for s in mi.mesh.get_surface_count():
			var arrays := mi.mesh.surface_get_arrays(s)
			var points: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			if arrays[Mesh.ARRAY_BONES] == null or arrays[Mesh.ARRAY_WEIGHTS] == null or points.is_empty():
				continue
			var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
			var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
			var per := bones.size() / points.size()
			if per < 1 or weights.size() != bones.size():
				continue
			for i in points.size():
				var most := i * per
				for k in range(i * per + 1, i * per + per):
					if weights[k] > weights[most]:
						most = k
				var bind := bones[most]
				if bind < 0 or bind >= bind_names.size() or bind_names[bind] == "":
					continue
				out_points.append(bind_rests[bind] * points[i])
				out_bones.append(bind_names[bind])
	out["points"] = out_points
	out["bones"] = out_bones
	return out


# The bone of `surface` (rest_surface's) nearest `at`, by name: "" if none of
# it is within ANCHOR_REACH m.
static func nearest_bone(surface: Dictionary, at: Vector3) -> String:
	var points: PackedVector3Array = surface.get("points", PackedVector3Array())
	var bones: PackedStringArray = surface.get("bones", PackedStringArray())
	var best := ANCHOR_REACH * ANCHOR_REACH
	var found := ""
	for i in mini(points.size(), bones.size()):
		var d := points[i].distance_squared_to(at)
		if d < best:
			best = d
			found = bones[i]
	return found


# Its engine: on while it's driven (rising over TurnOnTime), off once it's
# left (dying away over TurnOffTime), its loops set by how it goes.
# ASSUMPTION: its acceleration is how fast its speed (of its top speed) is
# changing, twice over a second, smoothed.
func _update_engine(entry: Dictionary, v: Dictionary, delta: float) -> void:
	var c := class_of(int(entry["class"]))
	var sound := str(c.get("engine_sound", ""))
	if _audio == null or sound == "" or delta <= 0:
		return
	var state: Dictionary = entry.get("engine_state", {"on": false, "on_time": 99.0, "off_time": 99.0,
			"speed": 0.0, "acceleration": 0.0})
	entry["engine_state"] = state
	var running := int(v["driver"]) != 0 and bool(v["alive"])
	if running and not bool(state["on"]):
		state["on"] = true
		state["on_time"] = 0.0
	elif not running and bool(state["on"]):
		state["on"] = false
		state["off_time"] = 0.0
	if bool(state["on"]):
		state["on_time"] = float(state["on_time"]) + delta
	else:
		state["off_time"] = float(state["off_time"]) + delta
	var engine := entry_engine(entry)
	if not bool(state["on"]) and float(state["off_time"]) > ENGINE_OFF:
		if not engine.is_empty():
			_audio.stop_engine(engine)
		return
	if engine.is_empty():
		engine = _audio.start_engine(sound, entry["node"])
		entry["engine"] = engine
		if engine.is_empty():
			return
	var node: Node3D = entry["node"]
	var raw := (v["velocity"] as Vector3).dot(node.global_basis.z.normalized()) / engine_top(c)  # models face +z
	var heard := state.has("held")  # (not the first frame it's heard: no shifts up from 0 as one comes in sight)
	var was := float(state.get("eased", raw))
	var speed := engine_speed(state, raw, delta)
	if heard and bool(state["on"]):
		_boost_sounds(entry, c, node, was, speed)
	var change := clampf((speed - float(state["speed"])) / delta * 2.0, -1.0, 1.0)
	state["acceleration"] = lerpf(float(state["acceleration"]), change, minf(1.0, 4.0 * delta))
	state["speed"] = speed
	_audio.update_engine(engine, {
		"speed": speed,
		"acceleration": float(state["acceleration"]),
		"turn_on_time": float(state["on_time"]) if bool(state["on"]) else 99.0,
		"turn_off_time": 0.0 if bool(state["on"]) else float(state["off_time"]),
		"health": float(v["health"]) / maxf(1.0, float(v["max_health"])),
	})


# What an engine's speed is of, Battlefront's: a starfighter's boosted speed
# (its graphs' knees are at its cruise, the X-wing's 0.63 its 95 of 150, the
# gunships' 0.6 their 60 of 100, so boosting raises its pitch: bug report
# 218), anything else's top speed ahead (theirs go on past 1 boosting).
static func engine_top(c: Dictionary) -> float:
	var top := float(c.get("top_speed", 20.0))
	if str(c.get("kind", "")) == "flyer":
		top = maxf(top, float(c.get("boost_speed", 0.0)))
	return maxf(1.0, top)


# Its boost sounds (Battlefront's BoostSound): each as its engine's speed
# (of its boosted speed, smoothed: engine_speed) passes the speed it's
# for, going up or down as it's for: the highest going up kicks in its
# boost. Each at most every BOOST_SOUND_GAP s.
func _boost_sounds(entry: Dictionary, c: Dictionary, node: Node3D, was: float, now: float) -> void:
	var list: Array = c.get("boost_sounds", _NONE)
	if list.is_empty() or is_equal_approx(was, now):
		return
	for i in list.size():
		var b: Dictionary = list[i]
		var at := float(b["at"])
		var passed := (was < at and now >= at) if bool(b["up"]) else (was > at and now <= at)
		if not passed:
			continue
		var last: Dictionary = entry.get("boost_played", {})
		if _clock - float(last.get(i, -99.0)) < BOOST_SOUND_GAP:
			continue
		last[i] = _clock
		entry["boost_played"] = last
		_audio.play_3d(str(b["sound"]), node.global_position, _view if _view_known else node.global_position)


# The speed (of top speed) an engine's pitch follows: the real one with its
# jitter taken out. A dead band (ENGINE_BAND) holds it level while the real
# speed wobbles within it (snapshots, turning against a velocity a moment
# old), so a craft at its top speed holds its top pitch; a real change moves
# it, and it eases (ENGINE_EASE a second) so speeding up and slowing down
# ramp the pitch and never step it. Its state is `state`'s "held" and "eased".
func engine_speed(state: Dictionary, raw: float, delta: float) -> float:
	if not state.has("held"):
		state["held"] = raw
		state["eased"] = raw
		return raw
	var held := float(state["held"])
	if raw > held + ENGINE_BAND:
		held = raw - ENGINE_BAND
	elif raw < held - ENGINE_BAND:
		held = raw + ENGINE_BAND
	state["held"] = held
	var eased := lerpf(float(state["eased"]), held, 1.0 - exp(-ENGINE_EASE * delta))
	state["eased"] = eased
	return eased


func entry_engine(entry: Dictionary) -> Dictionary:
	return entry.get("engine", {})


# A walker's foot landing: its stomp (dust) and its step's sound, under the
# foot that came down (its feet in turn; under the walker if its bones
# aren't found).
func _footfall(entry: Dictionary) -> void:
	var c := class_of(int(entry["class"]))
	var node: Node3D = entry["node"]
	var walk: Dictionary = entry["walk"]
	var feet: Array = walk.get("feet", [])
	if not walk.has("feet"):
		var skeletons := node.find_children("*", "Skeleton3D", true, false)
		if not skeletons.is_empty():
			var skeleton: Skeleton3D = skeletons[0]
			for i in skeleton.get_bone_count():
				var bone := skeleton.get_bone_name(i).to_lower()
				if bone.ends_with("_foot") and (bone.contains("_l_") or bone.contains("_r_")):
					feet.append([skeleton, i])
		walk["feet"] = feet
	var at := node.global_position
	if not feet.is_empty():
		var k := int(walk.get("foot", 0)) % feet.size()
		walk["foot"] = int(walk.get("foot", 0)) + 1  # (its footfalls so far)
		var skeleton: Skeleton3D = feet[k][0]
		at = skeleton.global_transform * skeleton.get_bone_global_pose(int(feet[k][1])).origin
		at.y = node.global_position.y
	if _effects != null and str(c.get("stomp_effect", "")) != "":
		_effects.spawn_burst(str(c["stomp_effect"]), at)
	if _audio != null and str(c.get("step_sound", "")) != "":
		var camera := _root.get_viewport().get_camera_3d()
		_audio.play_3d(str(c["step_sound"]), at, camera.global_position if camera != null else at)


# An effect trailing from a point on the vehicle while `on`; off, it fades
# out where it was. With its `entry`, held to the part of its model it's on
# (_holder); without, to the vehicle (its wake: the ground under it).
func _run(node: Node3D, running: Dictionary, key: String, effect: String, at: Vector3, on: bool,
		entry: Dictionary = {}, spot: Node3D = null) -> void:
	if on and not running.has(key):
		var holder: Node3D
		if entry.is_empty() and spot == null:
			holder = Node3D.new()
			holder.position = at
			node.add_child(holder)
		else:
			holder = _holder(entry, Transform3D(Basis.IDENTITY, at), spot)
		var trail: Node3D = _effects.attach_trail(holder, effect)
		running[key] = trail if trail != null else holder
	elif not on and running.has(key):
		var trail: Node3D = running[key]
		running.erase(key)
		if is_instance_valid(trail) and trail.get_parent() != null and trail.name == "Trail":
			var holder := trail.get_parent()
			_effects.detach_trail(trail)
			holder.queue_free()
		elif is_instance_valid(trail):
			trail.queue_free()


# Each seat's turret on a new vehicle's model: its nodes (a skeleton's bones
# or plain nodes) and where they rest, in the vehicle's own space.
func _find_turrets(node: Node3D, index: int) -> Array:
	var out := []
	var seats: Array = class_of(index).get("seats", [])
	var skeletons := node.find_children("*", "Skeleton3D", true, false)
	var skeleton: Skeleton3D = skeletons[0] if not skeletons.is_empty() else null
	for k in seats.size():
		var seat: Dictionary = seats[k]
		var parts := []
		for key in ["turret_node", "pitch_node"]:
			parts.append(_find_part(node, skeleton, str(seat.get(key, ""))))
		out.append({"seat": k, "turret": parts[0], "pitch": parts[1], "yaw": 0.0, "tilt": 0.0})
	return out


func _find_part(root: Node3D, skeleton: Skeleton3D, part_name: String) -> Dictionary:
	if part_name == "":
		return {}
	if skeleton != null:
		var bone := skeleton.find_bone(part_name)
		if bone >= 0:
			return {"bone": bone, "skeleton": skeleton, "rest": skeleton.get_bone_pose(bone),
					"parent_rest": skeleton.get_bone_global_pose(skeleton.get_bone_parent(bone))
							if skeleton.get_bone_parent(bone) >= 0 else Transform3D()}
	var found := root.find_child(part_name, true, false) as Node3D
	if found == null:
		return {}
	return {"node": found, "rest": found.transform}


# Turned by each gunner's aim: its yaw from the vehicle's heading about the
# vehicle's up, its pitch about its right (after the yaw). A seat no one sits
# in keeps where it was left.
func _aim_turrets(entry: Dictionary, v: Dictionary, shown: Dictionary) -> void:
	var gunners: Array = v.get("gunners", [])
	var node: Node3D = entry["node"]
	for turret: Dictionary in entry.get("turrets", []):
		var k := int(turret["seat"])
		if k < gunners.size() and int(gunners[k]) != 0 and shown.has(int(gunners[k])):
			var aim: Dictionary = shown[int(gunners[k])]
			turret["yaw"] = angle_difference(node.rotation.y - PI, float(aim.get("aim_yaw", 0.0)))
			turret["tilt"] = float(aim.get("pitch", 0.0))
		var turn := Basis(Vector3.UP, float(turret["yaw"]))
		_pose_part(node, turret["turret"], turn)
		_pose_part(node, turret["pitch"], turn * Basis(Vector3(-1, 0, 0), float(turret["tilt"])))


# A part turned by `turn` (in the vehicle's space) from where it rests.
func _pose_part(root: Node3D, part: Dictionary, turn: Basis) -> void:
	if part.is_empty():
		return
	if part.has("node"):
		var n: Node3D = part["node"]
		var parent := n.get_parent() as Node3D
		# The turn in its parent's space: turned the same about the same axis.
		var to_parent := (root.global_transform.affine_inverse() * parent.global_transform).basis.orthonormalized()
		var rest: Transform3D = part["rest"]
		n.transform = Transform3D(to_parent.inverse() * turn * to_parent * rest.basis, rest.origin)
		return
	var skeleton: Skeleton3D = part["skeleton"]
	var bone := int(part["bone"])
	var to_skeleton := (root.global_transform.affine_inverse() * skeleton.global_transform).basis.orthonormalized()
	var parent_rest: Transform3D = part["parent_rest"]
	var to_parent := to_skeleton * parent_rest.basis.orthonormalized()
	var rest: Transform3D = part["rest"]
	var local := to_parent.inverse() * turn * to_parent * rest.basis
	skeleton.set_bone_pose_rotation(bone, local.get_rotation_quaternion())


# --- wheels and treads ---------------------------------------------------------
# Battlefront II's wheels and treads don't turn: the texture of what a model
# node draws scrolls (its class's "wheels", from export-vehicle's [wheel]s:
# Battlefront's WheelSection, WheelTexture, WheelVelocToU/V, WheelOmegaToU/V),
# its coordinates moving each second by veloc_to_u/v for each m/s it goes
# ahead (backing up, the other way) and omega_to_u/v for each radian a second
# it turns (positive to the left; the Hailfire's hoops, -1.1 and +1.1, run
# against each other turning on the spot). The speed and turn are the drawn
# model's, so the own vehicle rolls as it's predicted and others' as they're
# shown. Only the Hailfire and the snail tank have them; a class exported
# before them has none, and nothing scrolls.

# A new vehicle model's wheels: for each of `wheels`, the surfaces it scrolls
# (the meshes of its node, a MeshInstance3D so named or held by a
# BoneAttachment3D so named; none such, the surfaces whose material is one of
# its "materials" that no wheel before has), each given its own copy of its
# material, so it scrolls on this vehicle alone. [{wheel, materials, offset}];
# a wheel with nothing to scroll is left out.
static func find_wheels(node: Node3D, wheels: Array) -> Array:
	var out := []
	if wheels.is_empty() or node == null:
		return out
	var meshes := node.find_children("*", "MeshInstance3D", true, false)
	var claimed := {}  # "<instance id>:<surface>" -> true
	var picked := []   # per wheel: [[MeshInstance3D, surface], ...]
	for w: Variant in wheels:
		var surfaces := []
		var want := str((w as Dictionary).get("node", "")).to_lower() if w is Dictionary else ""
		if want != "":
			for mi: MeshInstance3D in meshes:
				if mi.mesh == null or not _is_wheel_node(mi, want):
					continue
				for s in mi.mesh.get_surface_count():
					_claim(mi, s, surfaces, claimed)
		picked.append(surfaces)
	for i in wheels.size():
		var w: Variant = wheels[i]
		if not (w is Dictionary) or not (picked[i] as Array).is_empty():
			continue
		var names := {}
		for m: Variant in (w as Dictionary).get("materials", []):
			names[str(m).to_lower()] = true
		if names.is_empty():
			continue
		for mi: MeshInstance3D in meshes:
			if mi.mesh == null:
				continue
			for s in mi.mesh.get_surface_count():
				var material := mi.mesh.surface_get_material(s)
				if material != null and names.has(material.resource_name.to_lower()):
					_claim(mi, s, picked[i], claimed)
	for i in wheels.size():
		var copies := []
		var bases := []  # each copy's own offset, which the scroll is added to
		for pair: Array in picked[i]:
			var mi: MeshInstance3D = pair[0]
			var s := int(pair[1])
			var base := mi.get_surface_override_material(s)
			if base == null:
				base = mi.mesh.surface_get_material(s)
			if not (base is BaseMaterial3D):
				continue
			var copy := (base as BaseMaterial3D).duplicate() as BaseMaterial3D
			mi.set_surface_override_material(s, copy)
			copies.append(copy)
			bases.append(copy.uv1_offset)
		if not copies.is_empty():
			out.append({"wheel": wheels[i], "materials": copies, "bases": bases, "offset": Vector2.ZERO})
	return out


static func _is_wheel_node(mi: MeshInstance3D, want: String) -> bool:
	if str(mi.name).to_lower() == want:
		return true
	var parent := mi.get_parent()
	if parent is BoneAttachment3D:
		return str(parent.name).to_lower() == want or str((parent as BoneAttachment3D).bone_name).to_lower() == want
	return false


static func _claim(mi: MeshInstance3D, s: int, surfaces: Array, claimed: Dictionary) -> void:
	var key := "%d:%d" % [mi.get_instance_id(), s]
	if claimed.has(key) or mi.material_override != null:
		return
	claimed[key] = true
	surfaces.append([mi, s])


# A wheel's texture offset after `delta` s going `speed` m/s ahead (negative
# backing up) and turning `turn` radians a second (positive to the left),
# kept within 0..1 (its texture repeats).
static func wheel_scroll(offset: Vector2, wheel: Dictionary, speed: float, turn: float, delta: float) -> Vector2:
	var rate := Vector2(
			float(wheel.get("veloc_to_u", 0.0)) * speed + float(wheel.get("omega_to_u", 0.0)) * turn,
			float(wheel.get("veloc_to_v", 0.0)) * speed + float(wheel.get("omega_to_v", 0.0)) * turn)
	return Vector2(fposmod(offset.x + rate.x * delta, 1.0), fposmod(offset.y + rate.y * delta, 1.0))


# Rolls a drawn vehicle's wheels by how its model moved since last frame: its
# speed along its nose (models face +z) and its heading's turn, eased
# (WHEEL_EASE) so a snapshot's wobble doesn't jerk them; put somewhere new
# (faster than WHEEL_JUMP), it didn't roll.
func spin_wheels(entry: Dictionary, delta: float) -> void:
	var wheels: Array = entry.get("wheels", [])
	if wheels.is_empty() or delta <= 0.0:
		return
	var node: Node3D = entry["node"]
	var heading := float(entry.get("heading", node.rotation.y))
	var state: Dictionary = entry.get("wheel_state", {})
	if state.is_empty():
		entry["wheel_state"] = {"last": node.global_position, "heading": heading, "speed": 0.0, "turn": 0.0}
		return
	var last: Vector3 = state["last"]
	var moved := node.global_position - last
	var speed := moved.dot(node.global_basis.z.normalized()) / delta
	var turn := angle_difference(float(state["heading"]), heading) / delta
	if moved.length() / delta > WHEEL_JUMP:
		speed = 0.0
		turn = 0.0
	state["last"] = node.global_position
	state["heading"] = heading
	var t := 1.0 - exp(-WHEEL_EASE * delta)
	state["speed"] = lerpf(float(state["speed"]), speed, t)
	state["turn"] = lerpf(float(state["turn"]), turn, t)
	for w: Dictionary in wheels:
		var offset := wheel_scroll(w["offset"], w["wheel"], float(state["speed"]), float(state["turn"]), delta)
		w["offset"] = offset
		var materials: Array = w["materials"]
		var bases: Array = w["bases"]
		for k in materials.size():
			(materials[k] as BaseMaterial3D).uv1_offset = (bases[k] as Vector3) + Vector3(offset.x, offset.y, 0.0)


# A starfighter's takeoff clip, Battlefront II's (bug report 262): its
# AnimationName bank's "takeoff", the only clip a flyer's bank holds, and
# no key in its ODF but that bank's name (none for boosting or firing). Its
# first frame is the landed pose and its last the flying one: the ARC-170's
# and V-wing's wings folded, then open; the X-wing's, Y-wing's and others'
# gear down and hatches open, then shut; the gunships' doors. Battlefront
# plays it as the flyer takes off and back as it lands. Here: off the
# ground it plays on (at the clip's own speed) to its last frame and stays
# there, boosting or not; coming down to land (landed_pose) and on the
# ground it plays back to its first. First seen, it's posed as it is,
# nothing played. By the server's grounded flag and the vehicle's velocity,
# so everyone sees it the same. Before, nothing played it: every flyer was
# drawn in its first frame, flying with its wings shut and its gear down.
func _takeoff_pose(entry: Dictionary, v: Dictionary, delta: float) -> void:
	var player: AnimationPlayer = entry["walk"]["player"]
	if player == null:
		return
	if not entry.has("takeoff_clip"):
		var found := takeoff_clip(player)
		entry["takeoff_clip"] = found
		if found != "":
			player.get_animation(found).loop_mode = Animation.LOOP_NONE  # (held at its last frame)
			hold_root(player.get_animation(found), entry["node"])
	var clip := str(entry["takeoff_clip"])
	if clip == "":
		return
	var length := player.get_animation(clip).length
	var target := 0.0 if landed_pose(class_of(int(entry["class"])), v) else length
	var was := float(entry.get("takeoff_at", -1.0))
	var at := target if was < 0.0 else move_toward(was, target, maxf(0.0, delta))
	if at == was and player.assigned_animation == clip:
		return
	entry["takeoff_at"] = at
	if player.assigned_animation != clip:
		player.assigned_animation = clip
	player.seek(at, true)


# Bug report 316: the X-wing's and Y-wing's takeoff clips lift the whole
# model (dummyroot, Battlefront's whole-model bone) by its landed height in
# every frame, 1.792 m and 1.330 m: Battlefront's origin for them is on the
# ground under their gear. Ours is the model's own as it rests (the server
# sets a landed one down on its lowest point, the X-wing's 1.784 m under it),
# and everything placed on it is in that space: its engines' glow, its
# contrails and smoke, its guns, its box. Since the clip has played (bug
# report 262) the drawn ship hung that far above all of them: parked in a
# hangar it floated over the deck, its engines' glow under its nozzles. The
# clip's moves of dummyroot are held where it rests (the server places the
# ship); its parts' moves play as before. Returns the tracks held.
static func hold_root(anim: Animation, node: Node3D) -> int:
	if anim == null or node == null:
		return 0
	var skeletons := node.find_children("*", "Skeleton3D", true, false)
	if skeletons.is_empty():
		return 0
	var skeleton: Skeleton3D = skeletons[0]
	var held := 0
	for t in anim.get_track_count():
		var path := anim.track_get_path(t)
		if anim.track_get_type(t) != Animation.TYPE_POSITION_3D or path.get_subname_count() == 0:
			continue
		var bone := skeleton.find_bone(str(path.get_subname(0)))
		if bone < 0 or skeleton.get_bone_name(bone).to_lower() != "dummyroot":
			continue
		var rest := skeleton.get_bone_rest(bone).origin
		for k in anim.track_get_key_count(t):
			anim.track_set_key_value(t, k, rest)
		held += 1
	return held


# The takeoff clip `player` holds (TAKEOFF_CLIPS), or "" for none.
static func takeoff_clip(player: AnimationPlayer) -> String:
	if player == null:
		return ""
	for clip: String in TAKEOFF_CLIPS:
		if player.has_animation(clip):
			return clip
	return ""


# Whether a flyer of class `c` in vehicle state `v` (SwbfoClient.get_vehicles')
# takes its landed pose: on the ground, or coming down slower than it ever
# flies (under its MinSpeed: setting down, or empty and settling). Taking
# off (straight up), boosting, diving: its flying pose.
static func landed_pose(c: Dictionary, v: Dictionary) -> bool:
	if bool(v.get("grounded", false)):
		return true
	var velocity: Vector3 = v.get("velocity", Vector3.ZERO)
	return velocity.y < -0.5 and velocity.length() < 0.9 * float(c.get("min_speed", 0.0))


# Stage 12: a creature mount's gait (a Galaxies creature's idle, walk and
# run clips, as `swgtool export-people` exports them), by how fast it moves.
func _gait(entry: Dictionary, alive: bool, delta: float) -> void:
	var walk: Dictionary = entry["walk"]
	var player: AnimationPlayer = walk["player"]
	var node: Node3D = entry["node"]
	if player == null or delta <= 0:
		return
	var moved: Vector3 = node.position - (walk["last"] as Vector3)
	walk["last"] = node.position
	walk["speed"] = lerpf(float(walk["speed"]), Vector2(moved.x, moved.z).length() / delta, minf(1.0, 8.0 * delta))
	var speed := float(walk["speed"])
	var clip := "idle"
	var rate := 1.0
	if not alive and player.has_animation("die"):
		clip = "die"
	elif speed > 5.0 and player.has_animation("run"):
		clip = "run"
		rate = clampf(speed / 7.0, 0.7, 1.8)
	elif speed > 0.4:
		clip = "walk"
		rate = clampf(speed / 2.5, 0.6, 1.8)
	if not player.has_animation(clip):
		return
	if player.current_animation != clip:
		var anim := player.get_animation(clip)
		anim.loop_mode = Animation.LOOP_NONE if clip == "die" else Animation.LOOP_LINEAR
		player.play(clip, 0.2)
	player.speed_scale = rate


# A walker's legs: what it's doing from how its drawn self moved this frame.
func _step(entry: Dictionary, alive: bool, delta: float) -> void:
	var walk: Dictionary = entry["walk"]
	var player: AnimationPlayer = walk["player"]
	var node: Node3D = entry["node"]
	if player == null or delta <= 0:
		return
	var moved: Vector3 = node.position - (walk["last"] as Vector3)
	var forward := node.basis.z  # models face +z
	var speed := Vector2(moved.x, moved.z).length() / delta * signf(moved.dot(forward) + 1e-4)
	var turn := angle_difference(float(walk["yaw"]), node.rotation.y) / delta
	walk["last"] = node.position
	walk["yaw"] = node.rotation.y
	# Smoothed: drawn positions step with the snapshots.
	walk["speed"] = lerpf(float(walk["speed"]), speed, minf(1.0, 8.0 * delta))
	walk["turn"] = lerpf(float(walk["turn"]), turn, minf(1.0, 8.0 * delta))
	speed = float(walk["speed"])
	var state := str(walk["state"])
	if not alive:
		if state != "dead":
			_play(walk, "death01", 1.0)
			walk["state"] = "dead"
		return
	var stride := float(class_of(int(entry["class"])).get("stride_speed", 0.0))
	var rate := clampf(absf(speed) / stride, 0.35, 2.0) if stride > 0 else 1.0
	var backward := speed < 0
	var done := not player.is_playing()
	if absf(speed) > WALKING:
		if state in ["", "idle", "turn"] or (state == "stop" and done):
			_play(walk, "walkstart_" + str(walk["next"]), rate, backward)
			walk["state"] = "start"
		elif state in ["start", "walk"] and done:
			_footfall(entry)
			_play(walk, "walk_" + str(walk["next"]), rate, backward)
			walk["next"] = "b" if walk["next"] == "a" else "a"
			walk["state"] = "walk"
		elif state in ["start", "walk"]:
			player.speed_scale = rate
	elif state in ["start", "walk"]:
		if done:
			# Each stride ends where the other starts.
			_footfall(entry)
			_play(walk, "walkstop_" + str(walk["next"]), 1.0)
			walk["state"] = "stop"
			walk["stopped"] = false
	elif state == "stop" and done and not bool(walk.get("stopped", true)):
		_footfall(entry)
		walk["stopped"] = true
	elif state != "stop" or done:
		var turning := absf(float(walk["turn"])) > TURNING
		if turning:
			var clip := "turnl" if float(walk["turn"]) > 0 else "turnr"
			if state != "turn" or done or player.current_animation != clip:
				_play(walk, clip, 1.0)
			walk["state"] = "turn"
		elif state != "idle" or done:
			_play(walk, "idle", 1.0)
			walk["state"] = "idle"


func _play(walk: Dictionary, clip: String, rate: float, backward := false) -> void:
	var player: AnimationPlayer = walk["player"]
	if not player.has_animation(clip):
		return
	player.speed_scale = rate
	if backward:
		player.play_backwards(clip)
	else:
		player.play(clip)


# Where the vehicle `entity` drives or gunners is drawn: {position, yaw,
# seat (0 driving)}, or {} if it rides in none.
func riding(entity: int) -> Dictionary:
	for entry: Dictionary in _nodes.values():
		var v: Dictionary = entry.get("state", {})
		if not bool(v.get("alive", true)):
			continue  # a wreck's last state may still name its pilot
		var seat := -1
		if int(v.get("driver", 0)) == entity:
			seat = 0
		else:
			var gunners: Array = v.get("gunners", [])
			if gunners.has(entity):
				seat = gunners.find(entity) + 1
		if seat >= 0:
			var node: Node3D = entry["node"]
			return {"position": node.position, "yaw": node.rotation.y - PI, "seat": seat, "class": entry["class"],
					"node": node}
	return {}


# Where along a..b (0..1) it first enters a vehicle's box as it's drawn
# (tilted as a flyer is), or -1: what the reticle and our own drawn bolts
# stop at, as the server's bolts hit them (bug report 19). Not the vehicle
# `entity` rides in, nor its side's (shots pass through them).
# `from_outside` (the reticle's line): not a box `a` is in. Admin report
# 388: standing under a landed droid starfighter, in its landed box (its
# body 5-8 m up on its folded wings, the space between its legs inside
# it), the reticle stopped where its line began, beside the eyes; aimed
# there, our yaw swung out to that side, and walking straight on between
# the legs turned us aside, as if into a wall.
# As core's vehicle_lets_bolt_by and the server's bolts (its follow-up):
# not one `entity` called (`owner`: our own ship, landed, in the open world
# where our team is -1), nor one someone in `group` (their group's
# entities) drives or called; and a parked one's box (no driver) lets out a
# step that starts in it, as fired from under a landed ship.
func segment_hit(a: Vector3, b: Vector3, entity: int, team: int, from_outside := false,
		group: Array = []) -> float:
	var best := -1.0
	for entry: Dictionary in _nodes.values():
		var v: Dictionary = entry.get("state", {})
		if v.is_empty() or not bool(v.get("alive", true)):
			continue
		if lets_bolt_by(v, entity, group):
			continue
		if team >= 0 and int(v.get("team", -1)) == team:
			continue
		var cls := class_of(int(entry["class"]))
		if not cls.has("bounds_min") or not cls.has("bounds_max"):
			continue
		var node: Node3D = entry["node"]
		var drawn := node.global_transform
		if entry.has("tilt"):  # (its box as the server has it: level)
			drawn.basis = Basis((entry["tilt"] as Quaternion).inverse()) * drawn.basis
		var to_local := drawn.affine_inverse()
		var box := box_of(cls, v)
		var la := to_local * a
		if (from_outside or int(v.get("driver", 0)) == 0) and _in_box(la, box[0], box[1]):
			continue
		var t := _box_hit(la, to_local * b, box[0], box[1])
		if t >= 0.0 and (best < 0.0 or t < best):
			best = t
	return best


# Whether vehicle state `v` lets a bolt of `entity`'s by, as core's
# vehicle_lets_bolt_by: theirs (driving it, at a gun, or its owner), or
# driven or called by someone in `group`.
static func lets_bolt_by(v: Dictionary, entity: int, group: Array = []) -> bool:
	if entity == 0:
		return false
	var driver := int(v.get("driver", 0))
	var owner := int(v.get("owner", 0))
	if driver == entity or owner == entity or (v.get("gunners", []) as Array).has(entity):
		return true
	return (driver != 0 and group.has(driver)) or (owner != 0 and group.has(owner))


# A vehicle's box [lo, hi] (its model's space) in vehicle state `v`
# (get_vehicles'), as core's VehicleClass::box: a flyer on the ground, its
# landed pose's (landed_bounds_*: the droid starfighter stands on its folded
# wings, its body 5 m up; admin report 375), else its bounds.
static func box_of(c: Dictionary, v: Dictionary) -> Array:
	if str(c.get("kind", "")) == "flyer" and bool(v.get("grounded", false)) and c.has("landed_bounds_min"):
		return [c["landed_bounds_min"], c["landed_bounds_max"]]
	return [c.get("bounds_min", Vector3.ZERO), c.get("bounds_max", Vector3.ZERO)]


# Slab test: where along la..lb (0..1) it enters the box lo..hi, or -1.
static func _in_box(p: Vector3, lo: Vector3, hi: Vector3) -> bool:
	return p.x > lo.x and p.x < hi.x and p.y > lo.y and p.y < hi.y and p.z > lo.z and p.z < hi.z


static func _box_hit(la: Vector3, lb: Vector3, lo: Vector3, hi: Vector3) -> float:
	var d := lb - la
	var t0 := 0.0
	var t1 := 1.0
	for k in 3:
		if absf(d[k]) < 1e-9:
			if la[k] < lo[k] or la[k] > hi[k]:
				return -1.0
			continue
		var near := (lo[k] - la[k]) / d[k]
		var far := (hi[k] - la[k]) / d[k]
		if near > far:
			var swap := near
			near = far
			far = swap
		t0 = maxf(t0, near)
		t1 = minf(t1, far)
		if t0 > t1:
			return -1.0
	return t0


# World position for a turret operator so their model stays visible at the gun:
# its gunner's hardpoint, else its class's RiderSeat (the exporter's copy of
# hp_active), in the drum behind the gun. A skinned turret's hardpoints are
# its skeleton's bones, not nodes: Mos Eisley's minigun turrets put their
# gunner outside the wall, 1.2 m back, while they were only looked for as nodes.
# A hardpoint can sit below the gun: the barge turrets on Mos Eisley's CP7
# platform put their gunner's feet on its floor, a metre under the gun.
func turret_gunner_pos(entity: int, fallback_pos: Vector3, fallback_yaw: float) -> Vector3:
	for entry: Dictionary in _nodes.values():
		var v: Dictionary = entry.get("state", {})
		if int(v.get("driver", 0)) == entity:
			var node: Node3D = entry["node"]
			for hp_name: String in ["hp_main_gunner", "hp_active", "hp_active_01"]:
				var hp: Variant = _hardpoint_position(node, hp_name)
				if hp != null:
					return hp
			var seat: Variant = class_of(int(entry["class"])).get("rider_seat")
			if seat is Vector3:
				return node.global_transform * (seat as Vector3)
			return to_world(node.position, node.rotation.y - PI, Vector3(0.0, 0.0, -1.2))
	return to_world(fallback_pos, fallback_yaw, Vector3(0.0, 0.0, -1.2))


# Where the rider of an open walker `entity` drives (an AT-RT, a tauntaun),
# in its model's space as it's drawn: Battlefront puts its pilot on its
# body's bone (both name bone_root in their ODFs), which rises and falls as
# it strides. null: not drawn, or no such bone (its RiderSeat then).
func walker_rider_seat(entity: int) -> Variant:
	if entity == 0:
		return null
	for entry: Dictionary in _nodes.values():
		var v: Dictionary = entry.get("state", {})
		if int(v.get("driver", 0)) != entity:
			continue
		var node: Node3D = entry["node"]
		if not is_instance_valid(node):
			return null
		if not entry.has("rider_bone"):
			entry["rider_bone"] = []
			for skeleton: Skeleton3D in node.find_children("*", "Skeleton3D", true, false):
				var bone := skeleton.find_bone(WALKER_RIDER_BONE)
				if bone >= 0:
					entry["rider_bone"] = [skeleton, bone]
					break
		var found: Array = entry["rider_bone"]
		if found.is_empty() or not is_instance_valid(found[0]):
			return null
		var skeleton := found[0] as Skeleton3D
		var at := skeleton.global_transform * skeleton.get_bone_global_pose(int(found[1])).origin
		return node.global_transform.affine_inverse() * at
	return null


# Where a model's hardpoint is in the world (a plain node, or a bone of a
# skinned model's skeleton), or null if it has none by that name.
func _hardpoint_position(root: Node3D, hp_name: String) -> Variant:
	var found := root.find_child(hp_name, true, false) as Node3D
	if found != null:
		return found.global_position
	for skeleton: Skeleton3D in root.find_children("*", "Skeleton3D", true, false):
		var bone := skeleton.find_bone(hp_name)
		if bone >= 0:
			return skeleton.global_transform * skeleton.get_bone_global_pose(bone).origin
	return null


# Where a vehicle gun's shot is drawn leaving (bug report 265: the server
# fires from the vehicle's eye, so the ARC-170's lasers came out of its nose):
# the `muzzle`th in turn (the shot's, which the server sends: everyone sees
# the same barrel) of the hardpoints its class names for its gun (FirePoints,
# bf2tool's from Battlefront II's aimers: wing to wing), on the vehicle the
# shooter `owner` drives (seat 0) or gunners, its weapon `slot`. null: it
# rides in none, or its gun names none its model has (fire_point then).
func muzzle_point(owner: int, slot: int, muzzle: int) -> Variant:
	if owner == 0:
		return null
	for entry: Dictionary in _nodes.values():
		var v: Dictionary = entry.get("state", {})
		if not bool(v.get("alive", true)):
			continue  # a wreck's last state may still name its pilot
		var seat := -1
		if int(v.get("driver", 0)) == owner:
			seat = 0
		else:
			var gunners: Array = v.get("gunners", [])
			if gunners.has(owner):
				seat = gunners.find(owner) + 1
		if seat < 0:
			continue
		if not is_instance_valid(entry["node"]):
			return null
		return _gun_point(entry, seat, slot, muzzle)
	return null


# The drawn vehicle `owner` drives or gunners (alive), or null: what a muzzle
# flash of its guns moves with (Bf2Effects.spawn_muzzle_flash's anchor).
func ridden_node(owner: int) -> Node3D:
	if owner == 0:
		return null
	for entry: Dictionary in _nodes.values():
		var v: Dictionary = entry.get("state", {})
		if not bool(v.get("alive", true)):
			continue
		if int(v.get("driver", 0)) == owner or (v.get("gunners", []) as Array).has(owner):
			var node: Variant = entry["node"]
			return node as Node3D if is_instance_valid(node) else null
	return null


# The `muzzle`th in turn of a vehicle's gun's fire points (`entry` its
# _nodes', the gun its `seat`'s weapon `slot`), or null with none named.
func _gun_point(entry: Dictionary, seat: int, slot: int, muzzle: int) -> Variant:
	var points := _gun_points(entry, seat, slot)
	var count := points.size()
	if count <= 0:
		return null
	var point: Array = points[posmod(muzzle, count)]
	return _fire_point_position(point)


# A vehicle's gun's fire points on its model ([node] or [skeleton, bone], as
# _find_fire_points), in firing order: its class's names for it (any case:
# Battlefront's files and models disagree, the A-wing's hp_fireL), less any
# its model hasn't. Kept with its entry.
func _gun_points(entry: Dictionary, seat: int, slot: int) -> Array:
	if not entry.has("gun_points"):
		entry["gun_points"] = {}
	var cache: Dictionary = entry["gun_points"]
	var key := seat * 16 + slot
	if cache.has(key):
		return cache[key]
	var names := PackedStringArray()
	for gun: Dictionary in class_of(int(entry["class"])).get("guns", []):
		if int(gun.get("seat", -1)) == seat and int(gun.get("slot", -1)) == slot:
			names = gun.get("fire_points", PackedStringArray())
			break
	var points := []
	if not names.is_empty():
		var found := _hardpoints_by_name(entry)
		for hp_name: String in names:
			var hp: Variant = found.get(hp_name.to_lower())
			if hp != null:
				points.append(hp)
	cache[key] = points
	return points


# A vehicle's model's nodes and bones by lowercase name: [node] or
# [skeleton, bone]. Kept with its entry.
func _hardpoints_by_name(entry: Dictionary) -> Dictionary:
	if entry.has("hardpoints"):
		return entry["hardpoints"]
	var found := {}
	var root: Node3D = entry["node"]
	for child: Node in root.find_children("*", "Node3D", true, false):
		var key := String(child.name).to_lower()
		if not found.has(key):
			found[key] = [child]
	for skeleton: Skeleton3D in root.find_children("*", "Skeleton3D", true, false):
		for bone in skeleton.get_bone_count():
			var key := skeleton.get_bone_name(bone).to_lower()
			if not found.has(key):
				found[key] = [skeleton, bone]
	entry["hardpoints"] = found
	return found


# Where a vehicle's gun fired a bolt first seen at `at`, going `velocity`,
# from (bug report 31: the server fires from its eye, so it was drawn
# leaving a capital ship turret's middle): a model's fire point
# (_find_fire_points) within `reach` m of the bolt's path back, of the vehicle
# with the nearest within 80 m, taking turns among its points that near
# (a twin gun's barrels); or null. For a shooter that rides in none (an
# automated turret's): given its `muzzle` (>= 0), the vehicle's own gun's
# (weapon `slot`) fire points by it (muzzle_point), if its class names any.
func fire_point(at: Vector3, velocity: Vector3, reach := 6.0, muzzle := -1, slot := 0) -> Variant:
	if velocity.length_squared() < 1e-6:
		return null
	var back := -velocity.normalized()
	var best_entry := {}
	var best_d := reach
	var near := []
	for entry: Dictionary in _nodes.values():
		var node: Node3D = entry["node"]
		if not is_instance_valid(node) or not node.visible:
			continue
		if not entry.has("fire_points"):
			entry["fire_points"] = _find_fire_points(node)
			entry["fire_spread"] = _fire_spread(entry["fire_points"])
		# (A big gun's barrels stand far from its eye, where the server fires
		# from: the space maps' ship turrets', 15 m out to each side, 57 m ahead.)
		var spread := float(entry["fire_spread"])
		var within := reach + spread
		if (entry["fire_points"] as Array).is_empty() or node.global_position.distance_to(at) > 80.0 + 2.0 * spread:
			continue
		var points := []
		var nearest := within
		for point: Array in entry["fire_points"]:
			var p := _fire_point_position(point)
			var t := (p - at).dot(back)
			if t < -2.0:
				continue  # ahead of the bolt: not its gun
			var d := (p - (at + back * maxf(t, 0.0))).length()
			if d < within:
				points.append(p)
				nearest = minf(nearest, d - spread)
		if not points.is_empty() and nearest < best_d:
			best_d = nearest
			best_entry = entry
			near = points
	if near.is_empty():
		return null
	if muzzle >= 0:
		var named: Variant = _gun_point(best_entry, 0, slot, muzzle)
		if named != null:
			return named
	var turn := int(best_entry.get("fire_turn", 0))
	best_entry["fire_turn"] = turn + 1
	return near[turn % near.size()]


# A model's fire points: [node] or [skeleton, bone]. Most are hp_fire,
# hp_fire1...; some guns' are hp_gun_r and hp_gun_l (the Mon Calamari
# round turret's) or hp_rgun and hp_lgun (the space maps' ship turrets').
func _find_fire_points(root: Node3D) -> Array:
	var out := []
	for found: Node in root.find_children("hp_*", "Node3D", true, false):
		if _is_fire_point(found.name):
			out.append([found])
	for skeleton: Skeleton3D in root.find_children("*", "Skeleton3D", true, false):
		for bone in skeleton.get_bone_count():
			if _is_fire_point(skeleton.get_bone_name(bone)):
				out.append([skeleton, bone])
	return out


static func _is_fire_point(hp_name: String) -> bool:
	if hp_name.begins_with("hp_fire"):
		return true
	return hp_name.begins_with("hp_") and not hp_name.contains("gunner") and \
			(hp_name.ends_with("gun") or hp_name.contains("gun_"))


# How far a model's fire points stand from their middle, at most (at rest).
func _fire_spread(points: Array) -> float:
	if points.is_empty():
		return 0.0
	var middle := Vector3.ZERO
	for point: Array in points:
		middle += _fire_point_position(point)
	middle /= points.size()
	var most := 0.0
	for point: Array in points:
		most = maxf(most, _fire_point_position(point).distance_to(middle))
	return most


func _fire_point_position(point: Array) -> Vector3:
	if point.size() == 1:
		return (point[0] as Node3D).global_position
	var skeleton: Skeleton3D = point[0]
	return skeleton.global_transform * skeleton.get_bone_global_pose(int(point[1])).origin


# The ship (a starship of our own, `me`: its state) that using a mount item
# (the Mount key, or the inventory's Call / Put Away) would put away, as the
# server's call_vehicle has it: our own mount or speeder out goes first, so
# none then; {} with no ship of ours out. Calling the ship again needs a
# landing pad, so the session asks first (bug report 178).
func ship_to_put_away(vehicles: Array, me: int) -> Dictionary:
	var ship := {}
	for v: Dictionary in vehicles:
		if me == 0 or int(v.get("owner", 0)) != me:
			continue
		if str(class_of(int(v.get("vehicle", -1))).get("kind", "")) != "flyer":
			return {}  # a mount or speeder (even its wreck, a moment): that goes
		if ship.is_empty() and bool(v.get("alive", true)):
			ship = v
	return ship


# The seat a soldier of `team` would get in the nearest vehicle within reach
# (as the server reckons it: 2.5 m from its body, ASSUMPTION a little less
# to be sure): {vehicle: its state, seat: 0 the driver's, 1.. a gunner's},
# or {}. A gunner's seat only beside one's own side; in the world, only
# one's own (`me`). With `city` (the open world: no match), one no one owns
# is a city battle's: a fighter's alone (`city_side`, their side; -1 none, or
# spectating), its sides those (bug report 47: as the server reckons it).
func enterable(vehicles: Array, position: Vector3, team := -1, me := 0, is_space := false, city := false,
		city_side := -1, server_reach := false) -> Dictionary:
	var best := {}
	var best_d := 4.0 if server_reach else 2.2
	var chest := position + Vector3.UP
	for v: Dictionary in vehicles:
		if not bool(v["alive"]):
			continue
		if is_space and str(class_of(int(v.get("vehicle", -1))).get("kind", "")) == "turret":
			continue
		if int(v.get("owner", 0)) != 0 and int(v["owner"]) != me:
			continue  # in the world, someone else's
		var own_team := team
		if city and int(v.get("owner", 0)) == 0:
			if city_side < 0 or str(class_of(int(v.get("vehicle", -1))).get("kind", "")) == "turret":
				continue  # (a capital ship's guns: automated, no one's seat)
			own_team = city_side
		var seat := -1
		var gunners: Array = v.get("gunners", [])
		var aboard := int(v["driver"]) != 0 or gunners.any(func(g: int) -> bool: return g != 0)
		if int(v["driver"]) == 0 and not (aboard and int(v["team"]) != own_team):
			seat = 0
		elif int(v["team"]) == own_team and gunners.has(0):
			seat = gunners.find(0) + 1
		if seat < 0:
			continue
		var c := class_of(int(v["vehicle"]))
		if c.is_empty():
			continue
		var local: Vector3 = Basis(Vector3.UP, float(v["yaw"]) + PI).inverse() * (chest - (v["position"] as Vector3))
		var box := box_of(c, v)
		var lo: Vector3 = box[0]
		var hi: Vector3 = box[1]
		var d := Vector3(maxf(maxf(lo.x - local.x, 0.0), local.x - hi.x), maxf(maxf(lo.y - local.y, 0.0), local.y - hi.y),
				maxf(maxf(lo.z - local.z, 0.0), local.z - hi.z)).length()
		# (core use_vehicle: enter_reach, a flyer's 1.5 m more.)
		if server_reach and d > (4.0 if str(c.get("kind", "")) == "flyer" else 2.5):
			continue
		if d <= best_d:
			best_d = d
			best = {"vehicle": v, "seat": seat}
	return best


# Without its model: a box its size.
func _stand_in(index: int) -> Node3D:
	var c := class_of(index)
	var lo: Vector3 = c.get("bounds_min", Vector3(-0.5, 0, -1.5))
	var hi: Vector3 = c.get("bounds_max", Vector3(0.5, 1.2, 1.5))
	var root := Node3D.new()
	var box := MeshInstance3D.new()
	var mesh := BoxMesh.new()
	mesh.size = hi - lo
	box.mesh = mesh
	box.position = (hi + lo) * 0.5
	root.add_child(box)
	return root


# --- its end -----------------------------------------------------------------

# A vehicle seen destroyed just now: its smoke, glow and engine stop, and its
# end plays out on its own (the server lists it a moment longer; its node is
# no longer the vehicle's).
func _die(id: int, entry: Dictionary, v: Dictionary) -> void:
	_update_effects(entry, v)  # (not alive: its smoke left to fade, its glow off)
	if _audio != null and not entry_engine(entry).is_empty():
		_audio.stop_engine(entry_engine(entry))
	_nodes.erase(id)
	exploded += 1
	var node: Node3D = entry["node"]
	var c := class_of(int(entry["class"]))
	var middle := node.global_transform * _middle(c)
	var camera := _camera_position(middle)
	# A Galaxies vehicle: its client effect, and it's gone (Battlefront's
	# small explosion if that effect isn't exported).
	var swg := str(c.get("swg_explosion", ""))
	if swg != "":
		if looks == null or not looks.play_at(swg, middle, camera, _audio, SWG_EFFECTS, SWG_BLAST_TIME):
			if _effects != null:
				_effects.spawn_explosion(middle, Vector3.UP, 2.0, "com_sfx_explosion_sm", Color(1.0, 0.7, 0.3), 6.0, false)
			if _audio != null:
				_audio.play_3d("com_weap_obj_small_exp", middle, camera)
		node.queue_free()
		return
	var explodes := str(c.get("explosion_effect", "")) != "" or not (c.get("chunks", []) as Array).is_empty()
	var at := node.global_transform * (c.get("explosion_offset", _middle(c)) as Vector3)
	var radius := maxf(2.0, float(c.get("explosion_radius", 0.0)))
	if explodes and _effects != null:
		_effects.spawn_explosion(at, Vector3.UP, radius, str(c.get("explosion_effect", "")), Color(1.0, 0.7, 0.3),
				maxf(8.0, radius * 2.0), false)
		var flying := str(c.get("kind", "")) == "flyer" and not bool(v.get("grounded", false))
		if not space and not flying:
			var ground: Vector3 = node.global_position - Vector3.UP * float(c.get("altitude", 0.0)) \
					if str(c.get("kind", "")) == "hover" else node.global_position
			_effects.spawn_scorch(ground, Vector3.UP, clampf(radius * 0.45, 0.7, 2.8))
	var sound := str(c.get("death_sound", ""))
	if sound == "":
		sound = str(c.get("explosion_sound", ""))
	if sound == "" and explodes:
		sound = "com_weap_obj_large_exp"
	if sound != "" and _audio != null:
		_audio.play_3d(sound, at, camera)
	# (Its pilot's too: their view's held where it was, admin report 357.)
	if float(c.get("explosion_shake", 0.0)) > 0.0 and shake.is_valid():
		shake.call(at, float(c["explosion_shake"]), float(c.get("explosion_shake_length", 1.0)),
				float(c.get("explosion_shake_radius", 0.0)))
	# A walker (or a creature) falls first.
	var player: AnimationPlayer = entry["walk"]["player"]
	for clip: String in ["death01", "die"]:
		if player != null and player.has_animation(clip):
			player.speed_scale = 1.0
			player.play(clip)
			_dying.append({"node": node, "class": c, "age": 0.0, "until": player.get_animation(clip).length,
					"landed": false, "velocity": Vector3.ZERO})
			return
	if not _break_up(node, c, v["velocity"]):
		_dying.append({"node": node, "class": c, "age": 0.0, "until": 0.0, "landed": true, "velocity": Vector3.ZERO})


# Its end after any fall: a walker's last explosion (where it lies), its
# chunks flung out, a turret's wreck left in its place. Returns whether its
# model is gone (else it lies there a while: a creature, a tauntaun).
func _break_up(node: Node3D, c: Dictionary, velocity: Vector3) -> bool:
	var final_effect := str(c.get("final_explosion_effect", ""))
	if final_effect != "":
		var at := node.global_transform * (c.get("final_explosion_offset", Vector3.ZERO) as Vector3)
		var radius := maxf(2.0, float(c.get("explosion_radius", 0.0)))
		if _effects != null:
			_effects.spawn_explosion(at, Vector3.UP, radius, final_effect, Color(1.0, 0.7, 0.3), maxf(8.0, radius * 2.0),
					false)
		var final_sound := str(c.get("final_explosion_sound", ""))
		if final_sound != "" and _audio != null:
			_audio.play_3d(final_sound, at, _camera_position(at))
	var chunks: Array = c.get("chunks", [])
	if not chunks.is_empty():
		Bf2Map.spawn_vehicle_chunks(_root, chunks, node.global_transform, velocity, not space, _effects)
	var wreck: Node3D = null
	var wreck_file := str(c.get("destroyed_model", ""))
	if wreck_file != "":
		if not _wreck_templates.has(wreck_file):
			_wreck_templates[wreck_file] = _load(wreck_file)
		if _wreck_templates[wreck_file] != null:
			wreck = (_wreck_templates[wreck_file] as Node3D).duplicate() as Node3D
			_root.add_child(wreck)
			wreck.global_transform = node.global_transform
			_wrecks.append(wreck)
	if wreck != null or not chunks.is_empty() or final_effect != "" or str(c.get("explosion_effect", "")) != "":
		node.queue_free()
		return true
	return false


# Falling, then lying there: each in turn breaks up as its fall ends.
func _update_dying(delta: float) -> void:
	for i in range(_dying.size() - 1, -1, -1):
		var d: Dictionary = _dying[i]
		var held: Variant = d["node"]
		d["age"] = float(d["age"]) + delta
		if not is_instance_valid(held):
			_dying.remove_at(i)
			continue
		var node: Node3D = held
		if not bool(d["landed"]) and float(d["age"]) >= float(d["until"]):
			d["landed"] = true
			if _break_up(node, d["class"], d["velocity"]):
				_dying.remove_at(i)
				continue
		if bool(d["landed"]) and float(d["age"]) >= float(d["until"]) + FALLEN_LINGER:
			node.queue_free()
			_dying.remove_at(i)


# A vehicle put where a wreck stands (a turret back): the wreck goes.
func _clear_wrecks(position: Vector3) -> void:
	for i in range(_wrecks.size() - 1, -1, -1):
		var wreck: Variant = _wrecks[i]
		if not is_instance_valid(wreck):
			_wrecks.remove_at(i)
		elif (wreck as Node3D).global_position.distance_to(position) < WRECK_CLEARED:
			(wreck as Node).queue_free()
			_wrecks.remove_at(i)


# The wrecks where `inside(point)` says, gone (what they stood on is gone: a
# city battle's capital ship blown up, bug report 88).
func clear_wrecks_where(inside: Callable) -> void:
	for i in range(_wrecks.size() - 1, -1, -1):
		var wreck: Variant = _wrecks[i]
		if not is_instance_valid(wreck):
			_wrecks.remove_at(i)
		elif bool(inside.call((wreck as Node3D).global_position)):
			(wreck as Node).queue_free()
			_wrecks.remove_at(i)


# A Galaxies vehicle badly hurt: its damage effect (SwgDamageEffect) now and
# then, from its back (its thruster: models face +z).
func _update_sparks(entry: Dictionary, v: Dictionary) -> void:
	var c := class_of(int(entry["class"]))
	var effect := str(c.get("swg_damage_effect", ""))
	if effect == "" or looks == null:
		return
	var percent := 100.0 * float(v["health"]) / maxf(1.0, float(v["max_health"]))
	if percent >= SPARK_BELOW:
		entry.erase("spark_at")
		return
	if not entry.has("spark_at"):
		entry["spark_at"] = _clock + randf_range(0.0, SPARK_WAIT.x)
	if _clock < float(entry["spark_at"]):
		return
	entry["spark_at"] = _clock + randf_range(SPARK_WAIT.x, SPARK_WAIT.y)
	var lo: Vector3 = c.get("bounds_min", Vector3.ZERO)
	var hi: Vector3 = c.get("bounds_max", Vector3.ZERO)
	var node: Node3D = entry["node"]
	var at := node.global_transform * Vector3(0.0, (lo.y + hi.y) * 0.5, lo.z * 0.8)
	looks.play_at(effect, at, _camera_position(at), _audio, SWG_EFFECTS, SWG_SPARK_TIME)


# The middle of its body (its model's space).
static func _middle(c: Dictionary) -> Vector3:
	var lo: Vector3 = c.get("bounds_min", Vector3.ZERO)
	var hi: Vector3 = c.get("bounds_max", Vector3(0, 1, 0))
	return (lo + hi) * 0.5


func _camera_position(fallback: Vector3) -> Vector3:
	var camera := _root.get_viewport().get_camera_3d() if _root != null and _root.is_inside_tree() else null
	return camera.global_position if camera != null else fallback
