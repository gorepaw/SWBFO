# Renders the sky and a lit test scene through Lighting at several hours and
# weathers, saving PNGs (a look, not a pass/fail): godot --path game --script
# res://tests/lighting_smoke.gd -- <out_dir>
extends SceneTree

const Lighting = preload("res://rendering/lighting.gd")
const SKY = preload("res://rendering/tatooine_sky.gdshader")
const TERRAIN = preload("res://rendering/swg_terrain.gdshader")
const PERSON = preload("res://rendering/swg_person.gdshader")

var _out := ""
var _world: Node3D
var _env: Environment
var _sun: DirectionalLight3D
var _sky_mat: ShaderMaterial
var _camera: Camera3D
var _cases := [["15h", 15.0, 0.0], ["0730", 7.5, 0.0], ["1840", 18.65, 0.0], ["night", 23.0, 0.0],
		["rain", 15.0, 1.0]]
var _case := -1
var _wait := 0


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_out = args[0] if args.size() > 0 else "user://"
	Lighting.set_quality(Lighting.HIGH)
	_world = Node3D.new()
	root.add_child(_world)
	_env = Environment.new()
	_sky_mat = ShaderMaterial.new()
	_sky_mat.shader = SKY
	var sky := Sky.new()
	sky.sky_material = _sky_mat
	_env.sky = sky
	_env.background_mode = Environment.BG_SKY
	_env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	_env.ambient_light_sky_contribution = 0.75
	_env.ambient_light_color = Color(0.5, 0.5, 0.55)
	_env.fog_light_color = Color(0.86, 0.77, 0.63)
	var we := WorldEnvironment.new()
	we.environment = _env
	_world.add_child(we)
	_sun = DirectionalLight3D.new()
	_sun.rotation_degrees = Vector3(-34, -42, 0)
	_sun.light_color = Color(1.0, 0.95, 0.86)
	_sun.light_energy = 1.45
	_world.add_child(_sun)
	# Ground (the terrain shader with no map: its "none" grey) and a person.
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(400, 400)
	ground.mesh = plane
	var terrain := ShaderMaterial.new()
	terrain.shader = TERRAIN
	ground.material_override = terrain
	_world.add_child(ground)
	for i in 3:
		var body := MeshInstance3D.new()
		var capsule := CapsuleMesh.new()
		body.mesh = capsule
		var person := ShaderMaterial.new()
		person.shader = PERSON
		person.set_shader_parameter("main_color", Vector3(0.7, 0.3, 0.2))
		body.material_override = person
		body.position = Vector3(-3 + i * 3, 1, -8)
		_world.add_child(body)
	var box := MeshInstance3D.new()
	box.mesh = BoxMesh.new()
	box.scale = Vector3(4, 6, 4)
	box.position = Vector3(6, 3, -14)
	_world.add_child(box)
	_camera = Camera3D.new()
	_camera.position = Vector3(0, 2, 4)
	_camera.rotation_degrees = Vector3(4, 25, 0)
	_camera.far = 4000
	_world.add_child(_camera)
	DisplayServer.window_set_size(Vector2i(960, 540))


func _process(_delta: float) -> bool:
	if _wait > 0:
		_wait -= 1
		return false
	if _case >= 0:
		var image := root.get_viewport().get_texture().get_image()
		image.save_png(_out.path_join("sky_%s.png" % _cases[_case][0]))
		print("wrote ", _cases[_case][0], " hour ", Lighting.hour())
	_case += 1
	if _case >= _cases.size():
		return true
	var c: Array = _cases[_case]
	Lighting.setup_swg(_env, _sun, {}, _world, "tatooine", _sky_mat, float(c[1]))
	if float(c[2]) > 0.0:
		Lighting.set_weather_haze(0.0016, Color(0.52, 0.57, 0.63), 0.0012, 0.0, Color(0, 0, 0), _world,
				0.7, 0.85, true)
		Lighting.set_weather_strength(float(c[2]))
		for i in 200:
			Lighting.update(0.5)  # (soaked)
	Lighting.update(1.0)
	_wait = 30
	return false
