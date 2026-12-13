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
# HAZE_MAX at HAZE_REACH times its end. From inside a hangar, none.

const Bf2Map = preload("res://rendering/bf2_map.gd")

const HAZE_MAX := 0.6     # ASSUMPTION: far ships still read as ships, not sky
const HAZE_REACH := 4.0   # ASSUMPTION: k is HAZE_MAX this many fog ends away
const HAZE_STEP := 0.02   # k changes smaller than this aren't worth repainting

var _root: Node3D = null
var _ships: Array[Dictionary] = []  # {box: AABB (space map's), inverse: Transform3D, materials: Array, k}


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
				"materials": _hazed_materials(holder), "k": -1.0})
	return _ships.size()


func clear() -> void:
	if _root != null and is_instance_valid(_root):
		_root.queue_free()
	_root = null
	_ships.clear()


# Whether `point` (game space) is aboard a ship: inside its box, moved.
func aboard(point: Vector3) -> bool:
	for ship: Dictionary in _ships:
		if (ship["box"] as AABB).has_point((ship["inverse"] as Transform3D) * point):
			return true
	return false


# Each frame: the haze on each ship for the camera at `camera`, under
# `environment`'s fog.
func update(camera: Vector3, environment: Environment) -> void:
	if _ships.is_empty():
		return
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
			k = HAZE_MAX * clampf((d - begin) / (reach - begin), 0.0, 1.0)
		if absf(k - float(ship["k"])) < HAZE_STEP:
			continue
		ship["k"] = k
		for entry: Dictionary in ship["materials"]:
			var m: BaseMaterial3D = entry["material"]
			var base: Color = entry["albedo"]
			m.albedo_color = Color(base.r * (1.0 - k), base.g * (1.0 - k), base.b * (1.0 - k), base.a)
			if bool(entry["hazes"]):
				m.emission = Color(fog.r * k, fog.g * k, fog.b * k)


# The ship's materials, each once: copies out of the scene's fog, with what
# they started as ({material, albedo, hazes: whether its emission is ours}).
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
				copies[original] = {"material": copy, "albedo": copy.albedo_color, "hazes": hazes}
			mesh.set_surface_override_material(surface, (copies[original] as Dictionary)["material"])
	return copies.values()
