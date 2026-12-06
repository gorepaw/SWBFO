# Dev tool: screenshots a soldier (rendering/soldier.gd) playing each of the
# catalog's instruments (game/items/instruments.ini), seen from the front and
# a little to its right, to check the model sits in the hands (or on the
# floor before it) and the loop suits it.
#
#   godot --path game --script res://tools/pose_instruments.gd -- <character.gltf> <output_prefix> [close]
#
# ("close": the upper body, near.) Writes <output_prefix><instrument id>.png for each. Needs a real window.
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const SETTLE := 1.6  # seconds each instrument plays before its shot

var _soldier: Soldier
var _ids: Array[String] = []
var _prefix := ""
var _index := -1
var _time := 0.0


func _init() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() < 2:
		printerr("usage: -- <character.gltf> <output_prefix>")
		quit(2)
		return
	_prefix = args[1]
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(args[0], state) != OK:
		printerr("cannot load ", args[0])
		quit(1)
		return
	var model: Node3D = document.generate_scene(state)
	root.add_child(model)
	_soldier = Soldier.new(model)
	var file := FileAccess.open("res://items/instruments.ini", FileAccess.READ)
	for line: String in file.get_as_text().split("\n"):
		if line.begins_with("Id ="):
			_ids.append(line.get_slice("=", 1).strip_edges())

	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.32, 0.34, 0.38)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.55, 0.55, 0.6)
	var world := WorldEnvironment.new()
	world.environment = environment
	root.add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 30, 0)
	root.add_child(sun)
	var camera := Camera3D.new()
	camera.fov = 45
	root.add_child(camera)
	# The soldier faces -Z: seen from in front of it, off to its right.
	if args.size() > 2 and args[2] == "close":
		camera.look_at_from_position(Vector3(-0.9, 1.6, -1.5), Vector3(0, 1.25, 0))
	else:
		camera.look_at_from_position(Vector3(-2.2, 2.0, -4.2), Vector3(0, 0.9, 0))
	DisplayServer.window_set_size(Vector2i(640, 640))
	_next()


func _process(delta: float) -> bool:
	if _index >= _ids.size():
		return true
	_time += delta
	_soldier.pose({"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0, "alive": true,
			"performing": "music", "instrument": _ids[_index]}, delta)
	if _time >= SETTLE:
		var path: String = _prefix + _ids[_index] + ".png"
		root.get_texture().get_image().save_png(path)
		print("wrote ", path)
		_next()
	return false


func _next() -> void:
	_index += 1
	_time = 0.0
	if _index >= _ids.size():
		quit(0)
