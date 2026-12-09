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
	sun.free()

	room_lights.clear()
	_check(mesh.layers == RoomLights.WORLD_LAYER and building.get_node_or_null("RoomLights3") == null
			or building.get_node("RoomLights3").is_queued_for_deletion(), "cleared: all back, the lights gone")
	print("room lights: %s" % ("PASS" if _failures == 0 else "%d FAILED" % _failures))
	quit(1 if _failures > 0 else 0)
	return true
