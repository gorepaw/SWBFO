extends SceneTree

# What's inside a capital ship drawn over a planet is lit by the ship's own
# light (ShipLights, bug report 224): a vehicle in its hangar is moved onto a
# ship layer the sun doesn't light, the ship's probe and back light lighting
# that layer alone, scaled to the ships' baked insides; under the hull, or
# away, it's back on the world's layer. A synthetic ship (a hangar between a
# deck at y 0 and one at y -20, in its space) under Space Yavin's light
# (needs the imported spa1 map's environment). Run:
#   godot --headless --path game --script res://tests/ship_lights_test.gd

const ShipLights = preload("res://rendering/ship_lights.gd")
const RoomLights = preload("res://rendering/room_lights.gd")
const Lighting = preload("res://rendering/lighting.gd")
const Bf2Map = preload("res://rendering/bf2_map.gd")
const SPACE_YAVIN := "imported_assets/maps/spa1/spa1"  # as CapitalShips is given it (a bake prefix)
const BOX := AABB(Vector3(-50, -60, -100), Vector3(100, 80, 200))
const DECKS := [0.0, -20.0]  # the hangar's ceiling and floor (holder space)

var _failures := 0
var _holder: Node3D


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failures += 1


# The ship's collision, as SwbfoClient.raycast answers: the fraction along
# from -> to where it first crosses a deck, else -1.
func _raycast(from: Vector3, to: Vector3) -> float:
	var inverse := _holder.global_transform.affine_inverse()
	var a := inverse * from
	var b := inverse * to
	var best := -1.0
	for deck: float in DECKS:
		if (a.y - deck) * (b.y - deck) > 0.0 or is_equal_approx(a.y, b.y):
			continue
		var t := (deck - a.y) / (b.y - a.y)
		var at := a.lerp(b, t)
		if absf(at.x) <= 50.0 and absf(at.z) <= 100.0 and (best < 0.0 or t < best):
			best = t
	return best


func _mesh_node(size: Vector3, material: Material = null) -> Node3D:
	var node := Node3D.new()
	var mesh := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = size
	box.material = material
	mesh.mesh = box
	node.add_child(mesh)
	return node


func _process(_delta: float) -> bool:
	var environment := ShipLights.environment_of(SPACE_YAVIN)
	_check(environment.has("ambient_top") and environment.has("back"), "Space Yavin's light is read")

	# The ship: turned and lifted, as CapitalShips holds one, with its rig.
	_holder = Node3D.new()
	_holder.transform = Transform3D(Basis(Vector3.UP, 0.7), Vector3(100, 600, -50))
	root.add_child(_holder)
	var hull := _mesh_node(Vector3(100, 80, 200))
	_holder.add_child(hull)
	var door := _mesh_node(Vector3(4, 6, 1))  # lit: a prop
	door.position = Vector3(10, -17, 30)
	_holder.add_child(door)
	var unlit := StandardMaterial3D.new()
	unlit.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	var baked := _mesh_node(Vector3(3, 3, 3), unlit)  # baked: drawn as it is
	_holder.add_child(baked)
	var rig := ShipLights.make_rig(BOX, environment)
	_holder.add_child(rig)
	var props := ShipLights.props_of(_holder)
	_check(props.size() == 1 and props[0]["node"] == door, "its one lit prop (not the hull, nor what's baked)")
	var interiors: Array = [{"rig": rig, "box": BOX, "inverse": _holder.global_transform.affine_inverse(),
			"props": props}]

	var probe := rig.get_node("Ambient") as ReflectionProbe
	var back := rig.get_node("Back") as DirectionalLight3D
	_check(probe != null and back != null, "a probe for its ambient, a light for its back light")
	if probe == null or back == null:
		quit(1)
		return true
	var g := probe.ambient_color_energy
	var typical := probe.ambient_color.srgb_to_linear() * g + back.light_color.srgb_to_linear() * back.light_energy * 0.5
	_check(absf(maxf(typical.r, maxf(typical.g, typical.b)) - ShipLights.INTERIOR_LIGHT) < 0.01
			or is_equal_approx(g, ShipLights.GAIN_LEAST) or is_equal_approx(g, ShipLights.GAIN_MOST),
			"a typically lit surface as bright as the baked insides (gain %.2f)" % g)
	_check(not back.shadow_enabled and back.sky_mode == DirectionalLight3D.SKY_MODE_LIGHT_ONLY
			and back.light_volumetric_fog_energy == 0.0, "the back light: shadowless, out of the sky and haze")
	var along := Vector3(environment["back"]["direction"][0], environment["back"]["direction"][1],
			environment["back"]["direction"][2]).normalized()
	_check((-back.global_basis.z).distance_to(_holder.basis * along) < 0.01, "the back light turned with the ship")
	_check(not back.visible and back.light_cull_mask == 0 and probe.reflection_mask == 0, "dark with no one inside")

	# A sun given to Lighting leaves the ships' layers alone.
	var sun := DirectionalLight3D.new()
	Lighting._register(Environment.new(), sun, Lighting.Kind.SWG)
	_check(sun.light_cull_mask & RoomLights.ALL_SHIP_SLOTS == 0, "the sun doesn't light inside the ships")
	sun.free()

	# A TIE fighter parked on the hangar's floor.
	var tie := _mesh_node(Vector3(6, 4, 6))
	var tag := MeshInstance3D.new()
	tag.layers = 2
	tie.add_child(tag)
	root.add_child(tie)
	var mesh := tie.get_child(0) as MeshInstance3D
	tie.global_position = _holder.global_transform * Vector3(0, -19, 0)
	var models: Array[Node3D] = [tie]
	var lights := ShipLights.new()
	var camera := tie.global_position + Vector3(0, 2, 8)
	lights.update(interiors, models, camera, _raycast)
	var layer := mesh.layers
	_check(layer & RoomLights.ALL_SHIP_SLOTS != 0 and layer & RoomLights.WORLD_LAYER == 0,
			"in the hangar: on a ship layer, off the world's")
	_check(layer & RoomLights.OUTDOOR_LIGHTS == 0, "the outside's lights don't light it")
	_check(tag.layers == 2, "its team tag stays on its own layer")
	_check(probe.reflection_mask == layer and back.light_cull_mask == layer and back.visible,
			"the ship's ambient and back light on that layer")
	_check((door.get_child(0) as MeshInstance3D).layers == layer, "the door in the hangar too")
	_check((hull.get_child(0) as MeshInstance3D).layers == RoomLights.WORLD_LAYER
			and (baked.get_child(0) as MeshInstance3D).layers == RoomLights.WORLD_LAYER, "the hull and baked parts stay")

	# A gun drawn later joins its layer at the next look.
	var gun := MeshInstance3D.new()
	tie.add_child(gun)
	lights.update(interiors, models, camera, _raycast)
	_check(gun.layers == layer, "what's put on later joins its layer")

	# Flying under the belly, in the ship's box: outside, lit as the planet has it.
	tie.global_position = _holder.global_transform * Vector3(0, -45, 0)
	lights.update(interiors, models, camera, _raycast)
	_check(mesh.layers == RoomLights.WORLD_LAYER and gun.layers == RoomLights.WORLD_LAYER,
			"under the hull: back on the world's layer")
	_check(back.visible and (door.get_child(0) as MeshInstance3D).layers == layer, "the door still lit inside")

	# Gone from the ships (the door gone too): the ship's light off.
	tie.global_position = Vector3(5000, 10, 5000)
	interiors[0]["props"] = []
	lights.update(interiors, models, camera, _raycast)
	_check(mesh.layers == RoomLights.WORLD_LAYER and (door.get_child(0) as MeshInstance3D).layers == RoomLights.WORLD_LAYER,
			"away: all back on the world's layer")
	_check(not back.visible and probe.reflection_mask == 0, "the ship's light off with nothing inside")

	# Cleared (the world gone): all back.
	tie.global_position = _holder.global_transform * Vector3(0, -19, 0)
	lights.update(interiors, models, camera, _raycast)
	lights.clear()
	_check(mesh.layers == RoomLights.WORLD_LAYER and not back.visible, "cleared: all back, the light off")

	# A Battlefront map's back light (Orbital Assault's ground) stays out of the ships.
	var parent := Node3D.new()
	root.add_child(parent)
	var map_sun := DirectionalLight3D.new()
	parent.add_child(map_sun)
	Bf2Map.setup_environment(parent, "nowhere/none", {"environment": {"fog": false, "fog_color": [0.1, 0.1, 0.1],
			"ambient_top": [0.3, 0.3, 0.3], "ambient_bottom": [0.3, 0.3, 0.3],
			"back": {"direction": [0.0, -1.0, 0.0], "color": [1.0, 1.0, 1.0]}}}, Environment.new(), map_sun)
	var map_back: DirectionalLight3D = null
	for child in parent.get_children():
		if child is DirectionalLight3D and child != map_sun:
			map_back = child
	_check(map_back != null and map_back.light_cull_mask & RoomLights.ALL_SHIP_SLOTS == 0,
			"the map's back light doesn't light inside the ships")

	print("ship lights: %s" % ("PASS" if _failures == 0 else "%d FAILED" % _failures))
	quit(1 if _failures > 0 else 0)
	return true
