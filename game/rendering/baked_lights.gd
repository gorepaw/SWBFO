# Laser fire, muzzle flashes, lightsabers and explosions on what Battlefront
# II baked the light of: its maps' ground (bf2_terrain.gdshader) and the
# buildings and props whose vertices hold their lighting, its capital ships'
# hulls and decks among them. Those are drawn unshaded, so Godot's lights did
# nothing to them. What one of the world's moving lights (RoomLights.MOVING)
# reaches is drawn a second time, adding those lights alone; the rest, and all
# of it with none near, is drawn once, as Battlefront lit it to the pixel.
# (RoomLights does the same for Galaxies' rooms.)
#
#   BakedLights.mark(model)                     # a map's model, as it's loaded (Bf2Map)
#   var baked_lights := BakedLights.new()
#   BakedLights.warm(camera)                    # the first world's made
#   baked_lights.update(world_3d, tree, delta)  # every frame
#   baked_lights.clear()                        # the world's gone
#
# What glows (lit panels, engines: unshaded with no baked colors) takes none.
extends RefCounted

const RoomLights = preload("res://rendering/room_lights.gd")
const TERRAIN_SHADER = preload("res://rendering/bf2_terrain.gdshader")
const TERRAIN_LIGHTS = preload("res://rendering/bf2_terrain_lights.gdshader")
const BAKED := &"baked_light"       # a mesh with baked surfaces (meta)
const PASS := &"baked_light_pass"   # a material's second pass (meta), once it's had one
const HOLD := 1.0                   # s something keeps its second pass past the last light on it
const FAINT := 0.01                 # a light under this energy lights nothing
const LOOKS := 8                    # lights looked round a frame, in turn (a battle's 30 cost 1 ms at once)
const WARM_SIZE := 0.0005           # m across, the specks warm() draws
const WARM_TIME := 1.0              # s it draws them
const KNOWN_MOST := 4000            # drawn things remembered before starting over (every bolt's a new one)

static var _marked := false         # the world has something of these (Galaxies' mostly don't)
static var _warmed := false
static var _shaders := {}           # render modes and define -> Shader

var _materials_of := {}  # a drawn thing's instance id -> its baked materials (Array[Material])
var _turn := 0           # whose turn it is among the moving lights
var _lit := {}           # a material drawn with its second pass -> s since a light reached it


# Notes which of a Battlefront model's meshes have baked lighting; copies of
# the model keep the note.
static func mark(model: Node) -> void:
	if model == null:
		return
	for mesh: MeshInstance3D in model.find_children("*", "MeshInstance3D", true, false):
		if mesh.mesh == null:
			continue
		for surface in mesh.mesh.get_surface_count():
			if is_baked(mesh, surface):
				mesh.set_meta(BAKED, true)
				_marked = true
				break


# Whether Battlefront baked a surface's lighting into its vertices' colors.
# (By the mesh: Godot's glTF loader doesn't set vertex_color_use_as_albedo on
# a model's first surface with them.)
static func is_baked(mesh: MeshInstance3D, surface: int) -> bool:
	var base := mesh.get_active_material(surface) as BaseMaterial3D
	return base != null and base.shading_mode == BaseMaterial3D.SHADING_MODE_UNSHADED \
			and base.blend_mode == BaseMaterial3D.BLEND_MODE_MIX \
			and mesh.mesh is ArrayMesh \
			and (mesh.mesh as ArrayMesh).surface_get_format(surface) & Mesh.ARRAY_FORMAT_COLOR != 0


# Draws what a moving light reaches with what it adds, and stops for what none
# has for HOLD s.
func update(world: World3D, tree: SceneTree, delta: float) -> void:
	for material: Material in _lit:
		_lit[material] += delta
	if _marked and world != null:
		if _materials_of.size() > KNOWN_MOST:
			_materials_of.clear()
		var lights := tree.get_nodes_in_group(RoomLights.MOVING)
		var looks := 0
		for i in lights.size():
			var light := lights[(_turn + i) % lights.size()] as Light3D
			if light == null or light.light_energy < FAINT or not light.is_visible_in_tree():
				continue
			if looks == LOOKS:
				_turn = (_turn + i) % lights.size()
				break
			looks += 1
			_light_round(light, world)
	for material: Material in _lit.keys():
		if float(_lit[material]) > HOLD:
			material.next_pass = null
			_lit.erase(material)


# Draws a speck of every shader that adds moving lights (these and Galaxies'
# rooms') in front of `camera` for a moment, once, under the first loading
# screen: compiled at the first shot fired near something, each stopped the
# game for a quarter of a second or more. (The driver keeps them for the next
# launch. Hidden or out of view, they don't compile.)
static func warm(camera: Camera3D) -> void:
	if _warmed or camera == null or not camera.is_inside_tree():
		return
	_warmed = true
	var shaders: Array = RoomLights.SwgBuilding.LIGHTS_SHADERS.values()
	shaders.append(TERRAIN_LIGHTS)
	for cull: int in [BaseMaterial3D.CULL_BACK, BaseMaterial3D.CULL_DISABLED]:
		for transparency: int in [BaseMaterial3D.TRANSPARENCY_DISABLED, BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR,
				BaseMaterial3D.TRANSPARENCY_ALPHA_DEPTH_PRE_PASS]:
			var kind := StandardMaterial3D.new()
			kind.cull_mode = cull as BaseMaterial3D.CullMode
			kind.transparency = transparency as BaseMaterial3D.Transparency
			shaders.append(_prop_shader(kind))
	var tool := SurfaceTool.new()
	tool.begin(Mesh.PRIMITIVE_TRIANGLES)
	for corner: Vector3 in [Vector3(-1, 0, 0), Vector3(0, 1, 0), Vector3(1, 0, 0)]:
		tool.set_color(Color.WHITE)
		tool.set_uv(Vector2.ZERO)
		tool.set_normal(Vector3.BACK)
		tool.add_vertex(corner * WARM_SIZE)
	var speck := tool.commit()
	var specks := Node3D.new()
	specks.name = "LightShaders"
	specks.position = Vector3(0, 0, -1)
	for shader: Shader in shaders:
		var material := ShaderMaterial.new()
		material.shader = shader
		var mesh := MeshInstance3D.new()
		mesh.mesh = speck
		mesh.material_override = material
		mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		specks.add_child(mesh)
	camera.add_child(specks)
	camera.get_tree().create_timer(WARM_TIME).timeout.connect(specks.queue_free)


func _light_round(light: Light3D, world: World3D) -> void:
	var box := AABB(light.global_position, Vector3.ZERO).grow(light.get_param(Light3D.PARAM_RANGE))
	for id in _drawn_in(box, world):
		var materials: Variant = _materials_of.get(id)
		if materials == null:
			materials = _baked_materials(id)
			_materials_of[id] = materials
		for material: Material in materials:
			if not _lit.has(material):
				_take_lights(material, world.environment)
			_lit[material] = 0.0


# The instance ids of what's drawn in `box` (the renderer's own index of it;
# a headless run has none: the test gives its own).
func _drawn_in(box: AABB, world: World3D) -> PackedInt64Array:
	return RenderingServer.instances_cull_aabb(box, world.scenario)


# The world's gone: nothing drawn twice, and the next one starts unmarked.
func clear() -> void:
	for material: Material in _lit:
		material.next_pass = null
	_lit.clear()
	_materials_of.clear()
	_marked = false


static func _baked_materials(id: int) -> Array[Material]:
	var out: Array[Material] = []
	var mesh := instance_from_id(id) as MeshInstance3D
	if mesh == null or mesh.mesh == null:
		return out
	var ground := mesh.material_override as ShaderMaterial
	if ground != null and ground.shader == TERRAIN_SHADER:
		out.append(ground)
	elif mesh.has_meta(BAKED):
		for surface in mesh.mesh.get_surface_count():
			var material := mesh.get_active_material(surface)
			if is_baked(mesh, surface) and not out.has(material):
				out.append(material)
	return out


static func _take_lights(material: Material, environment: Environment) -> void:
	if not material.has_meta(PASS):
		material.set_meta(PASS, _make_pass(material))
	var lights: ShaderMaterial = material.get_meta(PASS)
	var base := material as BaseMaterial3D
	if environment != null and environment.fog_enabled and environment.fog_mode == Environment.FOG_MODE_DEPTH \
			and not (base != null and base.disable_fog):
		lights.set_shader_parameter("fog_begin", environment.fog_depth_begin)
		lights.set_shader_parameter("fog_end", environment.fog_depth_end)
		lights.set_shader_parameter("fog_curve", environment.fog_depth_curve)
		lights.set_shader_parameter("fog_density", environment.fog_density)
	material.next_pass = lights


static func _make_pass(material: Material) -> ShaderMaterial:
	var lights := ShaderMaterial.new()
	lights.render_priority = Material.RENDER_PRIORITY_MIN  # (before smoke, glass and water over it)
	if material is ShaderMaterial:
		var ground := material as ShaderMaterial
		lights.shader = TERRAIN_LIGHTS
		for uniform: Dictionary in ground.shader.get_shader_uniform_list():
			var value: Variant = ground.get_shader_parameter(uniform["name"])
			if value != null:
				lights.set_shader_parameter(uniform["name"], value)
		return lights
	var base := material as BaseMaterial3D
	lights.shader = _prop_shader(base)
	lights.set_shader_parameter("albedo_texture", base.albedo_texture)
	lights.set_shader_parameter("albedo_color", base.albedo_color)
	if _see_through(base):
		lights.render_priority = mini(base.render_priority + 1, Material.RENDER_PRIORITY_MAX)  # (over it, not under)
	return lights


# (glTF's "BLEND" loads as the second: the Death Star's shining floors.)
static func _see_through(base: BaseMaterial3D) -> bool:
	return base.transparency == BaseMaterial3D.TRANSPARENCY_ALPHA \
			or base.transparency == BaseMaterial3D.TRANSPARENCY_ALPHA_DEPTH_PRE_PASS


static func _prop_shader(base: BaseMaterial3D) -> Shader:
	var cull := "cull_back"
	if base.cull_mode == BaseMaterial3D.CULL_DISABLED:
		cull = "cull_disabled"
	elif base.cull_mode == BaseMaterial3D.CULL_FRONT:
		cull = "cull_front"
	var define := ""
	if _see_through(base):
		define = "#define SEE_THROUGH\n"
	elif base.transparency != BaseMaterial3D.TRANSPARENCY_DISABLED:
		define = "#define CUTOUT\n"
	var key := cull + define
	if not _shaders.has(key):
		var shader := Shader.new()
		shader.code = "shader_type spatial;\nrender_mode blend_add, depth_draw_never, ambient_light_disabled, " \
				+ "specular_disabled, shadows_disabled, fog_disabled, " + cull + ";\n" + define \
				+ "#include \"res://rendering/bf2_prop_lights.gdshaderinc\"\n"
		_shaders[key] = shader
	return _shaders[key]
