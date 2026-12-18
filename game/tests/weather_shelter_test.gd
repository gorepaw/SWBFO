# Bug report 84: rain fell through Kamino's halls. Checks that weather
# stops under a roof: Kamino's rain shadows (its exported "rainshadow"
# regions) hold its stations' halls and not the sky over them, and, drawn,
# Kamino's rain shows in front of a wall in the open and none in front of
# the same wall under a roof (the roof height field):
# godot --path game --script res://tests/weather_shelter_test.gd [-- <out_dir> for the shots]
extends SceneTree

const Weather = preload("res://rendering/weather.gd")

var _out := ""
var _failures := 0
var _world: Node3D
var _camera: Camera3D
var _roof: MeshInstance3D
var _weather: Weather
var _frame := 0
var _open_bright := -1


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_out = args[0] if args.size() > 0 else ""
	_check_rain_shadows()
	OS.set_environment("SWBFO_WEATHER", "1")  # (Kamino's is always full: held anyway)
	_world = Node3D.new()
	root.add_child(_world)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0, 0, 0)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0, 0, 0)
	var we := WorldEnvironment.new()
	we.environment = env
	_world.add_child(we)
	# A black floor and a black wall 4 m ahead, the camera between; a roof
	# (shown only in the second half) 3 m over the camera, 16 m across.
	var black := StandardMaterial3D.new()
	black.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	black.albedo_color = Color(0, 0, 0)
	_world.add_child(_box(Vector3(0, -0.25, 0), Vector3(60, 0.5, 60), black))
	_world.add_child(_box(Vector3(0, 2.0, -4.0), Vector3(16, 4, 0.5), black))
	_roof = _box(Vector3(0, 4.7, 0), Vector3(16, 0.4, 16), black)
	_roof.visible = false
	_world.add_child(_roof)
	_camera = Camera3D.new()
	_camera.position = Vector3(0, 1.7, 0)
	_camera.fov = 60
	_world.add_child(_camera)
	_camera.make_current()
	_weather = Weather.new()
	_weather.setup(_world, "kam", null, null)
	_check(_weather.get("_shelter") != null, "Kamino's rain has a roof height field")


func _box(at: Vector3, size: Vector3, material: Material) -> MeshInstance3D:
	var mesh := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = size
	mesh.mesh = box
	mesh.material_override = material
	mesh.position = at
	return mesh


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failures += 1


func _check_rain_shadows() -> void:
	var profile := Weather._with_bf2(Weather.PROFILES["kam"], "kam")
	var shadows := Weather.rain_shadows_of(profile)
	_check(shadows.size() >= 10, "Kamino has its rain shadows (%d)" % shadows.size())
	# Its stations' halls (their sound spaces' middles: the A and B command
	# rooms, A's hub and far hall, B's labs) are in them...
	for hall: Vector3 in [Vector3(149.7, 56.4, 197.2), Vector3(-190.2, 75.0, 33.7), Vector3(89.0, 54.9, 193.7),
			Vector3(143.1, 55.2, 260.0), Vector3(155.0, 53.8, 99.0), Vector3(-137.2, 72.3, 72.3),
			Vector3(-186.5, 71.0, -64.9)]:
		_check(Weather.in_rain_shadow(shadows, hall), "a hall at %s is sheltered" % hall)
	# ...the sky over them and the open sea aren't.
	for sky: Vector3 in [Vector3(149.7, 80.0, 197.2), Vector3(-190.2, 95.0, 33.7), Vector3(-21.0, 60.0, 420.0)]:
		_check(not Weather.in_rain_shadow(shadows, sky), "the open air at %s isn't" % sky)


# Bright pixels (rain streaks on black) in the view.
func _bright() -> int:
	var image := root.get_viewport().get_texture().get_image()
	var count := 0
	for y in range(0, image.get_height(), 2):
		for x in range(0, image.get_width(), 2):
			if image.get_pixel(x, y).get_luminance() > 0.06:
				count += 1
	return count


func _process(delta: float) -> bool:
	_frame += 1
	_weather.update(_camera.global_position, delta)
	if _frame == 90:
		_open_bright = _bright()
		_shot("open")
		_roof.visible = true
		# (Drawn again: the roof is new where it stands.)
		RenderingServer.particles_collision_height_field_update((_weather.get("_shelter") as GPUParticlesCollisionHeightField3D).get_base())
	elif _frame == 180:
		var roofed := _bright()
		_shot("roofed")
		_check(_open_bright > 200, "rain shows in the open (%d bright pixels)" % _open_bright)
		_check(roofed * 20 < _open_bright, "none under the roof (%d bright pixels)" % roofed)
		print("weather_shelter_test: %s" % ("all passed" if _failures == 0 else "%d FAILED" % _failures))
		quit(1 if _failures > 0 else 0)
	return false


func _shot(name: String) -> void:
	if _out != "":
		root.get_viewport().get_texture().get_image().save_png(_out.path_join("weather_shelter_%s.png" % name))
