# Galaxies lights whoever stands in a building's room by that room's own
# lights (its cell's ambient, parallel and point lights, from the building's
# sidecar), as it lights the room's walls. The walls do it in their shader
# (swg_cell.gdshader, unshaded; laser fire, lightsabers and explosions are
# added by swg_cell_lights.gdshader); people, their gear and creatures are lit by
# Godot's lights, and indoors those were the sun, shadowed by the roof, and
# the sky's ambient: they stood near black in rooms drawn bright round them.
#
# So someone in a room is moved off the world's render layer onto one of
# SLOTS layers of their own, which the sun, moon and street lamps don't light
# (Lighting, SwgCity: OUTDOOR_LIGHTS), and that room's lights are made as
# Godot lights on that layer alone: its ambient as a reflection probe's (in
# its bounds it takes the place of the sky's), each parallel light as a spot
# from far off (so its rays come in all but parallel), each point light as an
# omni with Galaxies' falloff. A layer a room, so no room's lights reach into
# the next one's people; the rooms nearest the camera get them, and past
# SLOTS rooms with someone in, the rest's people are lit as outside.
#
# Galaxies adds its lights up in sRGB and Godot in linear light, which lit
# people a good deal darker than the walls round them: each room's lights are
# scaled so a typically lit surface comes out as bright as Galaxies had it.
#
#   var room_lights := RoomLights.new()
#   room_lights.update(near_buildings, models, camera_position)  # a few times a second
#   room_lights.light_rooms(near_buildings, tree, delta)          # every frame
#   room_lights.clear()                                           # the world's gone
#
# The rooms themselves take the world's moving lights (laser fire, muzzle
# flashes, lightsabers, explosions, performers: whoever makes one puts it in
# MOVING) as a second pass over their surfaces, drawn only while one of them
# reaches the room (light_rooms).
extends RefCounted

const SwgBuilding = preload("res://rendering/swg_building.gd")

const WORLD_LAYER := 1
const FIRST_SLOT := 12  # the slots are layers 13..20 (bits 12..19)
const SLOTS := 8
const ALL_SLOTS := ((1 << SLOTS) - 1) << FIRST_SLOT
# ShipLights' layers, the same way for what's inside a capital ship: layers
# 9..12 (bits 8..11).
const FIRST_SHIP_SLOT := 8
const SHIP_SLOTS := 4
const ALL_SHIP_SLOTS := ((1 << SHIP_SLOTS) - 1) << FIRST_SHIP_SLOT
# What the outside's lights light (the sun, the moon, street lamps): all but
# the rooms, their people and what's inside the capital ships.
const OUTDOOR_LIGHTS := 0xFFFFF & ~ALL_SLOTS & ~ALL_SHIP_SLOTS & ~SwgBuilding.INTERIOR_LAYER
# The layers set_layers moves a model between.
const MOVABLE := WORLD_LAYER | ALL_SLOTS | ALL_SHIP_SLOTS
const PARALLEL_FAR := 60.0   # m a parallel light's spot stands back from its room's middle
const POINT_FAINT := 0.02    # a point light reaches as far as it adds this much (sRGB)
const MOVING := &"moving_lights"  # the group of the lights rooms take
const LIT_HOLD := 1.0        # s a room keeps its second pass past the last of them
const BODY_MIDDLE := 0.9     # m over someone's feet that's tested for the room they're in

var _slots: Array[String] = []   # each slot's room ("" free)
var _rooms := {}                 # a room's key -> [building, room index]
var _rigs := {}                  # a room's key -> its lights (a Node3D in its building)
var _reached := {}               # a room's key -> [s since a moving light reached it, its surfaces]
var _lit := {}                   # a model's instance id -> it, while on a slot's layer


func _init() -> void:
	_slots.resize(SLOTS)
	_slots.fill("")


# Puts each of `models` on its room's layer (or back on the world's), the
# rooms nearest `camera` with someone in them lit. `buildings`: those with
# rooms near enough to be in (game_session's _near_rooms).
func update(buildings: Array[Node3D], models: Array[Node3D], camera: Vector3) -> void:
	_drop_gone(buildings)
	var room_of := {}  # a model -> its room's key
	var nearest := {}  # a room's key -> distance² from the camera of its nearest one in it
	if not buildings.is_empty():
		for model in models:
			var feet := model.global_position
			for building in buildings:
				var room := SwgBuilding.room_at(building, feet + Vector3.UP * BODY_MIDDLE)
				if room < 0:
					continue
				var key := "%d:%d" % [building.get_instance_id(), room]
				_rooms[key] = [building, room]
				room_of[model] = key
				nearest[key] = minf(float(nearest.get(key, INF)), feet.distance_squared_to(camera))
				break
	var order: Array = nearest.keys()
	order.sort_custom(func(a: String, b: String) -> bool: return nearest[a] < nearest[b])
	var chosen := order.slice(0, SLOTS)
	for slot in SLOTS:
		if _slots[slot] != "" and not chosen.has(_slots[slot]):
			_light_room(_slots[slot], -1)
			_slots[slot] = ""
	for key: String in chosen:
		if not _slots.has(key):
			var slot := _slots.find("")
			_slots[slot] = key
			_light_room(key, slot)
	for model in models:
		var slot := _slots.find(room_of.get(model, "")) if room_of.has(model) else -1
		var id := model.get_instance_id()
		if slot >= 0:
			# (Every time: what's put on later, a weapon drawn, comes on the
			# world's layer.)
			set_layers(model, 1 << (FIRST_SLOT + slot))
			_lit[id] = model
		elif _lit.has(id):
			set_layers(model, WORLD_LAYER)
			_lit.erase(id)


# Draws the rooms of `buildings` that a moving light reaches with what it adds
# to them, and those none has for LIT_HOLD s without.
func light_rooms(buildings: Array[Node3D], tree: SceneTree, delta: float) -> void:
	for key: String in _reached:
		_reached[key][0] += delta
	if not buildings.is_empty():
		for node: Node in tree.get_nodes_in_group(MOVING):
			var light := node as Light3D
			if light == null or light.light_energy < 0.01 or not light.is_visible_in_tree():
				continue
			var reach := light.get_param(Light3D.PARAM_RANGE)
			for building in buildings:
				var far := float(building.get_meta(SwgBuilding.ROOMS_REACH, INF)) + reach
				if building.global_position.distance_squared_to(light.global_position) > far * far:
					continue
				var at := building.global_transform.affine_inverse() * light.global_position
				var rooms: Array = building.get_meta(SwgBuilding.ROOMS)
				for room in rooms.size():
					if (rooms[room] as AABB).grow(reach).has_point(at):
						_reach(building, room)
	for key: String in _reached.keys():
		if float(_reached[key][0]) > LIT_HOLD:
			_take_lights(key, false)
			_reached.erase(key)


func _reach(building: Node3D, room: int) -> void:
	var key := "%d:%d" % [building.get_instance_id(), room]
	if _reached.has(key):
		_reached[key][0] = 0.0
		return
	var surfaces: Array = (building.get_meta(SwgBuilding.SURFACES) as Array)[room].duplicate()
	var cell: int = (building.get_meta(SwgBuilding.ROOM_CELLS) as Array)[room]
	surfaces.append_array((building.get_meta(SwgBuilding.FURNITURE, {}) as Dictionary).get(cell, []))
	_reached[key] = [0.0, surfaces]
	_take_lights(key, true)


# (Copies of a building share their materials: one's drawn with its lights
# while any of them is reached.)
func _take_lights(key: String, on: bool) -> void:
	for material: ShaderMaterial in _reached[key][1]:
		var users := int(material.get_meta(&"lit_rooms", 0)) + (1 if on else -1)
		material.set_meta(&"lit_rooms", users)
		if users == (1 if on else 0):
			SwgBuilding.light_surface(material, on)


# Everyone back on the world's layer and every room's lights gone.
func clear() -> void:
	for key: String in _reached:
		_take_lights(key, false)
	_reached.clear()
	for model: Variant in _lit.values():
		if is_instance_valid(model):
			set_layers(model as Node, WORLD_LAYER)
	_lit.clear()
	for rig: Variant in _rigs.values():
		if is_instance_valid(rig):
			(rig as Node).queue_free()
	_rigs.clear()
	_rooms.clear()
	_slots.fill("")


# Moves what's drawn of `node` and under it from the world's layer or a
# slot's (a room's or a ship's: MOVABLE) to `layer` (what's on other layers,
# the team tags, stays).
#
# Each is hidden from the renderer while its layers change. Forward+ doesn't
# unpair a mesh from the lights touching it when its layers change, and
# later unpairs it only if the light's cull mask takes its new layers: a
# light it was paired with stays in its list, and once that light is freed
# (a room's rig, a muzzle flash), the mesh's next move reads it and the game
# crashes (an access violation in RendererSceneCull::_update_instance, in
# release only; the dev build prints "BUG, indexing did not unpair
# geometries from light"). Hidden, it's unpaired under its old layers;
# shown, paired again under its new ones.
#
# (What's drawn is found by the engine, not by going through every node here:
# a model's are mostly its bones' attachments, and everyone aboard a ship or
# in a room is gone through a few times a second.)
static func set_layers(node: Node, layer: int) -> void:
	if node is VisualInstance3D:
		_set_layer(node as VisualInstance3D, layer)
	for visual: VisualInstance3D in node.find_children("*", "VisualInstance3D", true, false):
		_set_layer(visual, layer)


static func _set_layer(visual: VisualInstance3D, layer: int) -> void:
	var layers := visual.layers
	if layers & MOVABLE == 0:
		return
	var want := (layers & ~MOVABLE) | layer
	if want == layers:
		return
	var shown := visual.is_visible_in_tree()
	if shown:
		RenderingServer.instance_set_visible(visual.get_instance(), false)
	visual.layers = want
	if shown:
		RenderingServer.instance_set_visible(visual.get_instance(), true)


# The rooms of buildings no longer near (or gone with their world) lose their
# lights and slots; the models freed leave the list.
func _drop_gone(buildings: Array[Node3D]) -> void:
	for key: String in _rooms.keys():
		var building: Variant = _rooms[key][0]
		if is_instance_valid(building) and buildings.has(building):
			continue
		var slot := _slots.find(key)
		if slot >= 0:
			_slots[slot] = ""
		var rig: Variant = _rigs.get(key)
		if is_instance_valid(rig):
			(rig as Node).queue_free()
		_rigs.erase(key)
		_rooms.erase(key)
	for id: int in _lit.keys():
		if not is_instance_valid(_lit[id]):
			_lit.erase(id)


# Turns a room's lights onto `slot`'s layer, or off (-1). They're made the
# first time and kept while its building's near (its probe draws the room
# once, when it's made).
func _light_room(key: String, slot: int) -> void:
	var rig: Node3D = _rigs.get(key)
	if not is_instance_valid(rig):
		if slot < 0:
			return
		var building: Node3D = _rooms[key][0]
		var room: int = _rooms[key][1]
		var lights: Array = building.get_meta(SwgBuilding.ROOM_LIGHTS, [])
		rig = make_rig(building.get_meta(SwgBuilding.ROOMS)[room], lights[room] if room < lights.size() else [])
		rig.name = "RoomLights%d" % room
		building.add_child(rig)
		_rigs[key] = rig
	var layer := (1 << (FIRST_SLOT + slot)) if slot >= 0 else 0
	for node in rig.get_children():
		if node is ReflectionProbe:
			(node as ReflectionProbe).reflection_mask = layer  # (hidden, it'd be drawn again when shown)
		elif node is Light3D:
			(node as Light3D).light_cull_mask = layer
			(node as Light3D).visible = slot >= 0


# A room's lights (`lights`: its cell's, the sidecar's), in its building's
# space, lighting nothing until _light_room gives them a layer.
static func make_rig(bounds: AABB, lights: Array) -> Node3D:
	var rig := Node3D.new()
	var ambient := Vector3.ZERO
	var parallels: Array = []  # [direction, color]
	var points: Array = []     # [position, color, attenuation]
	for light: Dictionary in lights:
		var color := SwgBuilding.vec3(light["color"])
		match str(light["kind"]):
			"ambient":
				# (A dim room's is brighter on people than on its walls: RoomMood.)
				ambient += SwgBuilding.vec3(light[SwgBuilding.RoomMood.PEOPLE]) \
						if light.has(SwgBuilding.RoomMood.PEOPLE) else color
			"parallel":
				parallels.append([SwgBuilding.vec3(light["direction"]), color])
			"point":
				points.append([SwgBuilding.vec3(light["position"]), color,
						SwgBuilding.vec3(light["attenuation"])])
	var gain := _gain(ambient, parallels)

	var probe := ReflectionProbe.new()
	probe.position = bounds.get_center()
	probe.size = bounds.size + Vector3.ONE * 0.5
	probe.interior = true
	probe.box_projection = true
	probe.blend_distance = 0.25
	probe.update_mode = ReflectionProbe.UPDATE_ONCE
	probe.cull_mask = WORLD_LAYER | SwgBuilding.INTERIOR_LAYER  # (what it reflects: the room)
	probe.reflection_mask = 0
	probe.ambient_mode = ReflectionProbe.AMBIENT_COLOR
	var ambient_color := _color_energy(ambient)
	probe.ambient_color = ambient_color[0]
	probe.ambient_color_energy = float(ambient_color[1]) * gain
	rig.add_child(probe)

	var middle := bounds.get_center()
	var radius := bounds.size.length() * 0.5
	for parallel: Array in parallels:
		var direction: Vector3 = (parallel[0] as Vector3).normalized()  # the way it travels
		if direction.is_zero_approx():
			continue
		var spot := SpotLight3D.new()
		spot.position = middle - direction * PARALLEL_FAR
		var up := Vector3.UP if absf(direction.y) < 0.99 else Vector3.FORWARD
		spot.basis = Basis.looking_at(direction, up)
		spot.spot_range = (PARALLEL_FAR + radius) * 2.0
		spot.spot_angle = rad_to_deg(atan((radius + 1.0) / PARALLEL_FAR)) + 2.0
		spot.spot_angle_attenuation = 8.0  # (flat to near its edge)
		spot.spot_attenuation = 0.0        # (parallel: no falloff)
		var fade := 1.0 - pow(PARALLEL_FAR / spot.spot_range, 4.0)  # Godot's range fade, there
		var color := _color_energy(parallel[1])
		spot.light_color = color[0]
		spot.light_energy = float(color[1]) * gain / (fade * fade)
		_quiet(spot)
		rig.add_child(spot)

	for point: Array in points:
		var omni := OmniLight3D.new()
		omni.position = point[0]
		var srgb: Vector3 = point[1]
		var color := _color_energy(srgb)
		var fit := _falloff(point[2], maxf(radius * 2.0, 4.0), maxf(srgb.x, maxf(srgb.y, srgb.z)))
		omni.light_color = color[0]
		omni.light_energy = float(color[1]) * gain * float(fit[0])
		omni.omni_attenuation = fit[1]
		omni.omni_range = fit[2]
		_quiet(omni)
		rig.add_child(omni)
	return rig


static func _quiet(light: Light3D) -> void:
	light.shadow_enabled = false
	light.light_specular = 0.3
	light.light_cull_mask = 0
	light.visible = false


# An sRGB color (its channels may pass 1) as a Color and an energy for it.
static func _color_energy(srgb: Vector3) -> Array:
	var most := maxf(srgb.x, maxf(srgb.y, srgb.z))
	if most <= 1.0:
		return [Color(srgb.x, srgb.y, srgb.z), 1.0]
	return [Color(srgb.x / most, srgb.y / most, srgb.z / most), _linear(most)]


static func _linear(srgb: float) -> float:
	return srgb / 12.92 if srgb < 0.04045 else pow((srgb + 0.055) / 1.055, 2.4)


# How much a room's lights are scaled by so a surface lit by its ambient and
# half its parallel lights (about what a body standing in it shows the
# camera) is as bright as Galaxies' sRGB sum made it.
static func _gain(ambient: Vector3, parallels: Array) -> float:
	var srgb := ambient
	var linear := Vector3(_linear(ambient.x), _linear(ambient.y), _linear(ambient.z))
	for parallel: Array in parallels:
		var color: Vector3 = parallel[1]
		srgb += color * 0.5
		linear += Vector3(_linear(color.x), _linear(color.y), _linear(color.z)) * 0.5
	var want := _linear(minf(maxf(srgb.x, maxf(srgb.y, srgb.z)), 1.0))
	var have := maxf(linear.x, maxf(linear.y, linear.z))
	return clampf(want / have, 1.0, 4.0) if have > 0.0001 else 1.0


# Galaxies' point light falls off as 1 / (constant + linear d + quadratic d²),
# in sRGB: about that to the 2.2 in linear light. Fitted to Godot's omni,
# scale * d^-decay, over where it adds more than POINT_FAINT (at most `most`
# m). Returns [scale, decay, range].
static func _falloff(attenuation: Vector3, most: float, brightest: float) -> Array:
	var reach := 0.5
	while reach < most and brightest * _fall(attenuation, reach) > POINT_FAINT:
		reach += 0.25
	reach = maxf(reach, 1.0)
	# Least squares on log(f^2.2) = log(scale) - decay log(d).
	var n := 0
	var sx := 0.0
	var sy := 0.0
	var sxx := 0.0
	var sxy := 0.0
	var d := 0.5
	while d <= reach:
		var x := log(d)
		var y := 2.2 * log(maxf(_fall(attenuation, d), 1e-6))
		sx += x
		sy += y
		sxx += x * x
		sxy += x * y
		n += 1
		d += 0.25
	var decay := 0.0
	var offset := sy / maxf(n, 1)
	if n > 1 and absf(n * sxx - sx * sx) > 1e-6:
		decay = -(n * sxy - sx * sy) / (n * sxx - sx * sx)
		offset = (sy + decay * sx) / n
	decay = clampf(decay, 0.0, 5.0)
	return [exp(offset), decay, reach * 1.25]


static func _fall(attenuation: Vector3, d: float) -> float:
	return 1.0 / maxf(attenuation.x + attenuation.y * d + attenuation.z * d * d, 0.001)
