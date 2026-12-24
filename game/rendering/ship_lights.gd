# What's inside a capital ship drawn over a planet (CapitalShips: a city
# battle's fleet, Orbital Assault's) is lit by the ship's own light, as its
# walls are (bug report 224). A ship's insides (its hangars, halls, rooms)
# are Battlefront's baked lighting, unlit and already final (bf2tool's
# KHR_materials_unlit with the light in the vertex colors); vehicles,
# people and the props that aren't baked are lit by Godot's lights, and up
# there those were the planet's sun, shut out by the hull, and its ambient:
# at night TIE fighters in a lit hangar stood near black.
#
# So, as RoomLights does for Galaxies' rooms, what's inside a ship is moved
# off the world's render layer onto one of RoomLights.SHIP_SLOTS layers of
# its own, which the sun, moon, street lamps and lightning don't light
# (RoomLights.OUTDOOR_LIGHTS), and the ship's light is made on that layer
# alone: its space map's (the one it's drawn from) ambient as a reflection
# probe's over its box, and its second global light ("back", Bf2Map's on a
# space battle's soldiers and ships) as a shadowless directional light,
# turned with the ship. Its sun isn't: it's outside the hull. Both are
# scaled so a surface lit by the ambient and half the back light comes out
# as bright as the ships' baked insides are (INTERIOR_LIGHT).
#
# Inside is within a ship's box with its decks close above and below
# (REACH: a ray each way hits the ship's collision); a fighter flying past
# the hull, under its belly or over its top is outside, lit as the planet
# has it. The ship's own props that take Godot's light (doors, terminals,
# the health droid) are judged once each, where they stand.
#
#   var ship_lights := ShipLights.new()
#   ship_lights.update(interiors, models, camera_position, raycast)  # a few times a second
#   ship_lights.clear()                                               # the world's gone
#
# `interiors`: CapitalShips.interiors() (each drawn ship's rig, made by
# make_rig, its box and props); `raycast`: SwbfoClient.raycast's (from, to)
# -> the hit's fraction or < 0.
extends RefCounted

const Bf2Map = preload("res://rendering/bf2_map.gd")
const RoomLights = preload("res://rendering/room_lights.gd")

const SLOTS := RoomLights.SHIP_SLOTS
const REACH := 100.0  # m: a deck this near above and below is inside (ASSUMPTION: hangars are lower; the ships hang far higher over the ground)
const LIFT := 1.5     # m over a model's origin the rays start (off the floor it stands on)
# The baked light of the ships' insides (the vertex colors' mean, by area,
# over their hall models: the Star Destroyer's 0.42, the Mon Calamari
# cruiser's 0.36, the Acclamator's 0.39, the Providence's 0.34).
const INTERIOR_LIGHT := 0.38
const LIGHT_ENERGY := 1.5  # Bf2Map.setup_environment's, for a map's global lights
const GAIN_LEAST := 0.5
const GAIN_MOST := 3.0
const PROP_MOST := 25.0  # m: a ship's model smaller than this, taking Godot's light, is a prop (the hull isn't)
const DEFAULT_AMBIENT := Color(0.3, 0.3, 0.3)

static var _environments := {}  # a space map's bake prefix -> its "environment" ({} none)

var _slots: Array[int] = []  # each slot's rig (instance id; 0 free)
var _lit := {}               # a model's instance id -> it, while on a slot's layer
var _fixed := {}             # a prop's instance id -> whether it's inside (once a ray met the ship round it)


func _init() -> void:
	_slots.resize(SLOTS)
	_slots.fill(0)


# Puts each of `models`, and the ships' props, inside a ship on its ship's
# layer (or back on the world's), the ships nearest `camera` with something
# inside lit.
func update(interiors: Array, models: Array[Node3D], camera: Vector3, raycast: Callable) -> void:
	_drop_gone()
	var inside: Array = []  # [model, rig, where it's judged]
	var rigs := {}          # a rig's instance id -> it
	var nearest := {}       # a rig's instance id -> distance² from the camera of its nearest one inside
	for model in models:
		if not is_instance_valid(model) or not model.is_inside_tree():
			continue
		var rig := interior_at(interiors, model.global_position, raycast)
		if rig != null:
			inside.append([model, rig, model.global_position])
	for interior: Dictionary in interiors:
		for prop: Dictionary in interior.get("props", []):
			if not is_instance_valid(prop["node"]) or not (prop["node"] as Node3D).is_inside_tree():
				continue
			var node: Node3D = prop["node"]
			var at: Vector3 = (node.get_parent() as Node3D).global_transform * (prop["middle"] as Vector3)
			if _prop_inside(node, at, raycast):
				inside.append([node, interior["rig"], at])
	for entry: Array in inside:
		var id := (entry[1] as Node).get_instance_id()
		rigs[id] = entry[1]
		nearest[id] = minf(float(nearest.get(id, INF)), (entry[2] as Vector3).distance_squared_to(camera))
	var order: Array = nearest.keys()
	order.sort_custom(func(a: int, b: int) -> bool: return nearest[a] < nearest[b])
	var chosen := order.slice(0, SLOTS)
	for slot in SLOTS:
		if _slots[slot] != 0 and not chosen.has(_slots[slot]):
			var gone := instance_from_id(_slots[slot]) as Node3D
			if gone != null:
				light_rig(gone, -1)
			_slots[slot] = 0
	for id: int in chosen:
		if not _slots.has(id):
			var slot := _slots.find(0)
			_slots[slot] = id
			light_rig(rigs[id], slot)
	var placed := {}
	for entry: Array in inside:
		var slot := _slots.find((entry[1] as Node).get_instance_id())
		if slot < 0:
			continue
		var model: Node3D = entry[0]
		# (Every time: what's put on later, a weapon drawn, comes on the
		# world's layer.)
		RoomLights.set_layers(model, 1 << (RoomLights.FIRST_SHIP_SLOT + slot))
		_lit[model.get_instance_id()] = model
		placed[model.get_instance_id()] = true
	for id: int in _lit.keys():
		if not placed.has(id):
			if is_instance_valid(_lit[id]):
				RoomLights.set_layers(_lit[id] as Node, RoomLights.WORLD_LAYER)
			_lit.erase(id)


# Everything back on the world's layer and every ship's light off.
func clear() -> void:
	for model: Variant in _lit.values():
		if is_instance_valid(model):
			RoomLights.set_layers(model as Node, RoomLights.WORLD_LAYER)
	_lit.clear()
	for slot in SLOTS:
		if _slots[slot] != 0 and is_instance_id_valid(_slots[slot]):
			light_rig(instance_from_id(_slots[slot]) as Node3D, -1)
	_slots.fill(0)
	_fixed.clear()


# The rig of the ship `point` (game space) is inside, or null.
static func interior_at(interiors: Array, point: Vector3, raycast: Callable) -> Node3D:
	for interior: Dictionary in interiors:
		if not is_instance_valid(interior["rig"]):
			continue
		if not (interior["box"] as AABB).has_point((interior["inverse"] as Transform3D) * point):
			continue
		var hits := decks(point, raycast)
		if hits[0] and hits[1]:
			return interior["rig"]
	return null


# Whether the ship's collision is within REACH over `point` and under it.
static func decks(point: Vector3, raycast: Callable) -> Array[bool]:
	var from := point + Vector3.UP * LIFT
	var above := float(raycast.call(from, from + Vector3.UP * REACH)) >= 0.0
	var below := float(raycast.call(from, from + Vector3.DOWN * (REACH + LIFT))) >= 0.0
	return [above, below]


func _prop_inside(prop: Node3D, at: Vector3, raycast: Callable) -> bool:
	var id := prop.get_instance_id()
	if _fixed.has(id):
		return _fixed[id]
	var hits := decks(at, raycast)
	if hits[0] or hits[1]:  # (neither: the ship's collision isn't in yet, or it's off on its own: asked again)
		_fixed[id] = hits[0] and hits[1]
	return hits[0] and hits[1]


# Rigs gone (their ships cleared, sunk or left) free their slots; props and
# models freed leave the lists.
func _drop_gone() -> void:
	for slot in SLOTS:
		if _slots[slot] != 0 and not is_instance_id_valid(_slots[slot]):
			_slots[slot] = 0
	for id: int in _lit.keys():
		if not is_instance_valid(_lit[id]):
			_lit.erase(id)
	for id: int in _fixed.keys():
		if not is_instance_id_valid(id):
			_fixed.erase(id)


# Turns a ship's light onto `slot`'s layer, or off (-1).
static func light_rig(rig: Node3D, slot: int) -> void:
	var layer := (1 << (RoomLights.FIRST_SHIP_SLOT + slot)) if slot >= 0 else 0
	for node in rig.get_children():
		if node is ReflectionProbe:
			(node as ReflectionProbe).reflection_mask = layer
		elif node is Light3D:
			(node as Light3D).light_cull_mask = layer
			(node as Light3D).visible = slot >= 0


# A ship's light, in its holder's space (its space map's), lighting nothing
# until light_rig gives it a layer: `box` the ship's (CapitalShips'),
# `environment` its space map's (environment_of).
static func make_rig(box: AABB, environment: Dictionary) -> Node3D:
	var rig := Node3D.new()
	rig.name = "ShipLights"
	var ambient := DEFAULT_AMBIENT
	if environment.has("ambient_top") and environment.has("ambient_bottom"):
		ambient = _color(environment["ambient_top"]).lerp(_color(environment["ambient_bottom"]), 0.5)  # (as Bf2Map has it)
	var back: Dictionary = environment.get("back", {})
	var back_color := _color(back["color"]) if back.has("color") else Color.BLACK
	var g := gain(ambient, back_color)

	var probe := ReflectionProbe.new()
	probe.name = "Ambient"
	probe.position = box.get_center()
	probe.size = box.size
	probe.interior = true          # (its ambient instead of the sky's)
	probe.update_mode = ReflectionProbe.UPDATE_ONCE
	probe.cull_mask = 0            # (draws nothing: the box is the whole ship)
	probe.reflection_mask = 0
	probe.blend_distance = 1.0
	probe.ambient_mode = ReflectionProbe.AMBIENT_COLOR
	probe.ambient_color = ambient
	probe.ambient_color_energy = g
	rig.add_child(probe)

	if back.has("direction") and back_color.get_luminance() > 0.0:
		var along := Vector3(back["direction"][0], back["direction"][1], back["direction"][2]).normalized()
		if not along.is_zero_approx():
			var light := DirectionalLight3D.new()
			light.name = "Back"
			light.basis = Basis.looking_at(along, Vector3.UP if absf(along.y) < 0.99 else Vector3.FORWARD)
			light.light_color = back_color
			light.light_energy = LIGHT_ENERGY * g
			light.shadow_enabled = false
			light.sky_mode = DirectionalLight3D.SKY_MODE_LIGHT_ONLY  # (the sky's first light stays the sun)
			light.light_volumetric_fog_energy = 0.0                  # (the cull mask doesn't keep it out of the haze)
			light.light_cull_mask = 0
			light.visible = false
			rig.add_child(light)
	return rig


# How much a ship's light is scaled by so a surface lit by its ambient and
# half its back light is as bright as the ships' baked insides.
static func gain(ambient: Color, back: Color) -> float:
	var typical := ambient.srgb_to_linear() + back.srgb_to_linear() * (LIGHT_ENERGY * 0.5)
	var have := maxf(typical.r, maxf(typical.g, typical.b))
	return clampf(INTERIOR_LIGHT / have, GAIN_LEAST, GAIN_MOST) if have > 0.0001 else 1.0


# The ship's models under `holder` that take Godot's light and are small
# enough to be props (not its hull), each with its middle in holder's space:
# [{node, middle}].
static func props_of(holder: Node3D) -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for child in holder.get_children():
		var node := child as Node3D
		if node == null or node.name == "ShipLights":
			continue
		var lit := false
		for mesh: MeshInstance3D in node.find_children("*", "MeshInstance3D", true, false):
			if mesh.mesh == null:
				continue
			for surface in mesh.mesh.get_surface_count():
				var material := mesh.get_active_material(surface) as BaseMaterial3D
				if material == null or material.shading_mode != BaseMaterial3D.SHADING_MODE_UNSHADED:
					lit = true
					break
			if lit:
				break
		if not lit:
			continue
		var box := Bf2Map._model_box(node)
		if box.size.length() > PROP_MOST:
			continue
		out.append({"node": node, "middle": box.get_center()})
	return out


# A space map's "environment" (its bake prefix's .json), read once.
static func environment_of(prefix: String) -> Dictionary:
	if _environments.has(prefix):
		return _environments[prefix]
	var meta: Variant = JSON.parse_string(FileAccess.get_file_as_string(prefix + ".json"))
	var environment: Dictionary = (meta as Dictionary).get("environment", {}) if meta is Dictionary else {}
	_environments[prefix] = environment
	return environment


static func _color(values: Array) -> Color:
	return Color(values[0], values[1], values[2])
