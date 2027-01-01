extends SceneTree

# Someone standing in a building's room is lit by that room's own lights
# (RoomLights): moved onto a room layer the sun doesn't light, the room's
# probe, spots and omnis lighting that layer alone; out of the room, back on
# the world's layer. Needs the imported Mos Eisley city. Run:
#   godot --headless --path game --script res://tests/room_lights_test.gd

const SwgBuilding = preload("res://rendering/swg_building.gd")
const RoomLights = preload("res://rendering/room_lights.gd")
const Lighting = preload("res://rendering/lighting.gd")
const FILE := "res://imported_assets/terrain/tatooine_mos_eisley_city/mun_tato_cloning_s01.gltf"

var _failures := 0


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failures += 1


# How many of a room's surfaces have their second pass.
func _passes(surfaces: Array) -> int:
	return surfaces.filter(func(m: ShaderMaterial) -> bool:
			return m.next_pass != null and (m.next_pass as ShaderMaterial).shader == SwgBuilding.LIGHTS_SHADERS[m.shader]).size()


func _process(_delta: float) -> bool:
	var building := SwgBuilding.load_lit(FILE)
	root.add_child(building)
	var floors: Array = building.get_meta(SwgBuilding.FLOORS)
	var lights: Array = building.get_meta(SwgBuilding.ROOM_LIGHTS)
	_check(lights.size() == floors.size(), "every room has its cell's lights")
	var list: Array[Node3D] = [building]

	# A body (a mesh, and a team tag on its own layer) over the spawn room's floor.
	var body := Node3D.new()
	var mesh := MeshInstance3D.new()
	mesh.mesh = CapsuleMesh.new()
	body.add_child(mesh)
	var tag := MeshInstance3D.new()
	tag.layers = 2
	body.add_child(tag)
	root.add_child(body)
	var f: PackedVector3Array = floors[3]
	body.global_position = building.global_transform * ((f[0] + f[1] + f[2]) / 3.0)
	var models: Array[Node3D] = [body]
	var room_lights := RoomLights.new()
	room_lights.update(list, models, body.global_position)
	var layer := mesh.layers
	_check(layer & RoomLights.ALL_SLOTS != 0 and layer & RoomLights.WORLD_LAYER == 0,
			"in the room: on a room layer, off the world's")
	_check(tag.layers == 2, "its team tag stays on its own layer")
	_check(layer & RoomLights.OUTDOOR_LIGHTS == 0, "the outside's lights don't light it")
	var rig := building.get_node_or_null("RoomLights3")
	_check(rig != null, "the room's lights are made")
	var probes := 0
	var lit := 0
	if rig != null:
		for node in rig.get_children():
			if node is ReflectionProbe:
				probes += 1
				_check((node as ReflectionProbe).reflection_mask == layer, "its probe's ambient on that layer")
				_check((node as ReflectionProbe).ambient_color_energy >= 1.0, "its ambient at least Galaxies' own")
			elif node is Light3D:
				lit += 1
				_check((node as Light3D).light_cull_mask == layer and (node as Light3D).visible,
						"%s lights that layer alone" % node.get_class())
	var cell_lights := 0
	for light: Dictionary in lights[3]:
		if light["kind"] != "ambient":
			cell_lights += 1
	_check(probes == 1 and lit == cell_lights, "a probe and a light for each of the cell's (%d)" % cell_lights)

	# A weapon drawn later comes on the world's layer; the next look moves it.
	var weapon := MeshInstance3D.new()
	mesh.add_child(weapon)
	room_lights.update(list, models, body.global_position)
	_check(weapon.layers == layer, "what's put on later joins its layer")

	# Out of the building: back on the world's layer, the room's lights off.
	body.global_position = building.global_transform * Vector3(2.5, 0.08, 40.0)
	room_lights.update(list, models, body.global_position)
	_check(mesh.layers == RoomLights.WORLD_LAYER and weapon.layers == RoomLights.WORLD_LAYER,
			"outside: back on the world's layer")
	if rig != null:
		for node in rig.get_children():
			if node is Light3D:
				_check(not (node as Light3D).visible, "%s off with no one in" % node.get_class())
				break

	# Galaxies' falloffs fitted: 1/d is d^-2.2 in linear light, 1/d^2 d^-4.4.
	var linear: Array = RoomLights._falloff(Vector3(0, 1, 0), 20.0, 2.0)
	_check(absf(float(linear[1]) - 2.2) < 0.01 and absf(float(linear[0]) - 1.0) < 0.01,
			"1/d falls as d^-2.2 (%.3f, x%.3f)" % [linear[1], linear[0]])
	var square: Array = RoomLights._falloff(Vector3(0, 0, 1), 20.0, 2.0)
	_check(absf(float(square[1]) - 4.4) < 0.01, "1/d^2 falls as d^-4.4 (%.3f)" % square[1])

	# A sun given to Lighting leaves the rooms' layers alone.
	var sun := DirectionalLight3D.new()
	Lighting._register(Environment.new(), sun, Lighting.Kind.SWG)
	_check(sun.light_cull_mask == RoomLights.OUTDOOR_LIGHTS, "the sun doesn't light the rooms' people")
	# The rooms themselves: on their own layer, off the sun's.
	var cells := 0
	var apart := 0
	for part: MeshInstance3D in building.find_children("*", "MeshInstance3D", true, false):
		for s in part.mesh.get_surface_count():
			var cell := part.get_surface_override_material(s) as ShaderMaterial
			if cell != null and SwgBuilding.LIGHTS_SHADERS.has(cell.shader):
				cells += 1
				apart += int(part.layers == SwgBuilding.INTERIOR_LAYER)
	_check(cells > 0 and apart == cells, "the rooms' surfaces (%d) are on their own layer" % cells)
	_check(SwgBuilding.INTERIOR_LAYER & RoomLights.OUTDOOR_LIGHTS == 0, "the sun doesn't light the rooms")
	var blast := OmniLight3D.new()  # (as Bf2Effects makes one)
	_check(blast.light_cull_mask & SwgBuilding.INTERIOR_LAYER != 0, "a blast's light does")
	# It's drawn on the rooms it reaches, with the surface's own texture, and
	# on no others; not once it has gone.
	blast.omni_range = 0.5
	blast.add_to_group(RoomLights.MOVING)
	root.add_child(blast)
	blast.global_position = building.global_transform * ((f[0] + f[1] + f[2]) / 3.0 + Vector3.UP)
	var by_room: Array = building.get_meta(SwgBuilding.SURFACES)
	_check(_passes(by_room[3]) == 0, "a room no light reaches is drawn once")
	room_lights.light_rooms(list, self, 0.016)
	_check(by_room[3].size() > 0 and _passes(by_room[3]) == by_room[3].size(), "a blast lights its room's surfaces")
	var first: ShaderMaterial = by_room[3][0]
	_check(first.next_pass.get_shader_parameter("albedo_texture") == first.get_shader_parameter("albedo_texture"),
			"in their own texture")
	var others := 0
	for room in by_room.size():
		if not (building.get_meta(SwgBuilding.ROOMS)[room] as AABB).grow(0.5).has_point(
				building.global_transform.affine_inverse() * blast.global_position):
			others += _passes(by_room[room])
	_check(others == 0, "and no farther room's")
	blast.visible = false
	room_lights.light_rooms(list, self, 0.5)
	_check(_passes(by_room[3]) > 0, "it's kept a moment past the blast")
	room_lights.light_rooms(list, self, 0.6)
	_check(_passes(by_room[3]) == 0, "then drawn once again")
	blast.visible = true
	room_lights.light_rooms(list, self, 0.016)
	room_lights.clear()
	_check(_passes(by_room[3]) == 0, "and when the world's gone")
	blast.free()
	sun.free()

	room_lights.clear()
	_check(mesh.layers == RoomLights.WORLD_LAYER and building.get_node_or_null("RoomLights3") == null
			or building.get_node("RoomLights3").is_queued_for_deletion(), "cleared: all back, the lights gone")
	print("room lights: %s" % ("PASS" if _failures == 0 else "%d FAILED" % _failures))
	quit(1 if _failures > 0 else 0)
	return true
