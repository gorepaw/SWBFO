extends SceneTree

# Laser fire and the like light what Battlefront baked the light of
# (BakedLights): the ground and the buildings one reaches are drawn with a
# second pass, and drawn once again when it's gone. What glows, what's lit by
# Godot and what's out of reach never have one. Needs no imported assets. Run:
#   godot --headless --path game --script res://tests/baked_lights_test.gd

const BakedLights = preload("res://rendering/baked_lights.gd")
const Bf2Map = preload("res://rendering/bf2_map.gd")
const RoomLights = preload("res://rendering/room_lights.gd")
const TERRAIN_SHADER = preload("res://rendering/bf2_terrain.gdshader")


# (Headless, the renderer doesn't keep what's drawn where: by the meshes'
# own boxes here.)
class Lights extends BakedLights:
	var root: Node

	func _drawn_in(box: AABB, _world: World3D) -> PackedInt64Array:
		var out := PackedInt64Array()
		for mesh: MeshInstance3D in root.find_children("*", "MeshInstance3D", true, false):
			if (mesh.global_transform * mesh.mesh.get_aabb()).intersects(box):
				out.append(mesh.get_instance_id())
		return out


var _failures := 0
var _frame := 0


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failures += 1


# A 2 m panel at `x`, as bf2tool's models come: its lighting in its vertices'
# colors (`colored`), unshaded.
func _panel(x: float, colored: bool, unshaded := true, transparency := BaseMaterial3D.TRANSPARENCY_DISABLED) -> MeshInstance3D:
	var tool := SurfaceTool.new()
	tool.begin(Mesh.PRIMITIVE_TRIANGLES)
	for corner: Vector3 in [Vector3(-1, 0, 0), Vector3(0, 2, 0), Vector3(1, 0, 0)]:
		if colored:
			tool.set_color(Color(0.5, 0.5, 0.5))
		tool.set_normal(Vector3.BACK)
		tool.add_vertex(corner)
	var material := StandardMaterial3D.new()
	material.transparency = transparency
	if unshaded:
		material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	tool.set_material(material)
	var mesh := MeshInstance3D.new()
	mesh.mesh = tool.commit()
	mesh.position.x = x
	return mesh


func _pass(mesh: MeshInstance3D) -> ShaderMaterial:
	return mesh.get_active_material(0).next_pass as ShaderMaterial


func _process(_delta: float) -> bool:
	_frame += 1
	if _frame < 2:
		return false
	var world := Node3D.new()
	root.add_child(world)
	var model := Node3D.new()  # (a map's model, its copies placed: Bf2Map.add_objects)
	model.add_child(_panel(0, true))
	BakedLights.mark(model)
	var placed := model.duplicate() as Node3D
	world.add_child(placed)
	model.free()
	var wall := placed.get_child(0) as MeshInstance3D
	var others := {"glass": _panel(1, true, true, BaseMaterial3D.TRANSPARENCY_ALPHA_DEPTH_PRE_PASS),
			"glow": _panel(0, false), "lit": _panel(0, true, false), "far": _panel(100, true)}
	for panel: MeshInstance3D in others.values():
		world.add_child(panel)
		BakedLights.mark(world)
	var ground := MeshInstance3D.new()
	ground.mesh = PlaneMesh.new()
	(ground.mesh as PlaneMesh).size = Vector2(50, 50)
	var earth := ShaderMaterial.new()
	earth.shader = TERRAIN_SHADER
	earth.set_shader_parameter("layer_count", 3)
	ground.material_override = earth
	world.add_child(ground)

	var lights := Lights.new()
	lights.root = world
	lights.update(root.get_world_3d(), self, 0.1)
	_check(_pass(wall) == null and earth.next_pass == null, "with no light near, drawn once")

	var bolt := OmniLight3D.new()
	bolt.omni_range = 5.0
	bolt.add_to_group(RoomLights.MOVING)
	world.add_child(bolt)
	bolt.position = Vector3(0, 1, 1)
	lights.update(root.get_world_3d(), self, 0.1)
	_check(_pass(wall) != null, "a wall a bolt passes takes its light")
	_check(_pass(others["glass"]) != null and _pass(others["glass"]).shader != _pass(wall).shader
			and _pass(others["glass"]).shader.code.contains("SEE_THROUGH"), "and a shining floor, by its see-through pass")
	var on_ground := earth.next_pass as ShaderMaterial
	_check(on_ground != null and on_ground.shader == BakedLights.TERRAIN_LIGHTS
			and on_ground.get_shader_parameter("layer_count") == 3, "and the ground, with its own textures")
	_check(_pass(others["glow"]) == null, "what glows takes none")
	_check(_pass(others["lit"]) == null, "what Godot lights needs none")
	_check(_pass(others["far"]) == null, "what's out of reach has none")

	bolt.visible = false
	lights.update(root.get_world_3d(), self, BakedLights.HOLD * 0.5)
	_check(_pass(wall) != null, "kept a moment for the next bolt")
	lights.update(root.get_world_3d(), self, BakedLights.HOLD)
	_check(_pass(wall) == null and earth.next_pass == null, "then drawn once again")

	# More lights than are looked round in a frame: all have their turn.
	bolt.visible = true
	bolt.position = Vector3(0, 500, 0)
	for i in BakedLights.LOOKS * 2:
		var more := bolt.duplicate() as OmniLight3D
		world.add_child(more)
		more.position = Vector3(100, 1, 1) if i == BakedLights.LOOKS * 2 - 1 else Vector3(0, 500, i)
	for i in 4:
		lights.update(root.get_world_3d(), self, 0.02)
	_check(_pass(others["far"]) != null, "in a busy fight every light has its turn")

	# A map's model is drawn with its baked colors, its first surface too
	# (Godot's loader leaves that one out).
	var plain := (wall.get_active_material(0) as BaseMaterial3D).vertex_color_use_as_albedo
	Bf2Map.show_baked_colors(world)
	_check(not plain and (wall.get_active_material(0) as BaseMaterial3D).vertex_color_use_as_albedo,
			"a model's first surface is drawn with its baked colors")
	_check(not (others["glow"].get_active_material(0) as BaseMaterial3D).vertex_color_use_as_albedo,
			"one with none is left as it is")

	lights.clear()
	_check(_pass(others["far"]) == null, "the world gone, nothing's drawn twice")
	world.free()
	print("baked_lights_test: ", "PASS" if _failures == 0 else "%d FAILED" % _failures)
	quit(mini(_failures, 1))
	return true
