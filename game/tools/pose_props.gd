# Dev tool: screenshots a soldier (rendering/soldier.gd) holding each of the
# held props (game/items/held_props.ini): the scanner's survey tools with the
# scanner out in their mode, standing; a prop held for a clip while that clip
# plays. Seen from the front and a little to its right, to set each one's
# Turn by eye so it sits in the hand.
#
#   godot --path game --script res://tools/pose_props.gd -- <character.gltf> <output_prefix> [close]
#
# ("close": the upper body, near; "hand": the hand holding it, nearer.) Writes <output_prefix><prop id>.png for each. Needs a real window.
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const MultiScanner = preload("res://rendering/multi_scanner.gd")
const SETTLE := 1.6  # seconds each prop is held before its shot

var _soldier: Soldier
var _ids: Array = []
var _prefix := ""
var _index := -1
var _time := 0.0
var _camera: Camera3D
var _hand := false


func _init() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() < 2:
		printerr("usage: -- <character.gltf> <output_prefix> [close]")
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
	_ids = Soldier.props().keys().filter(func(id: String) -> bool: return not Soldier.props()[id].get("worn", false))  # (back props: pose_back.gd)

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
	_camera = camera
	_hand = args.size() > 2 and args[2] == "hand"
	camera.fov = 45
	root.add_child(camera)
	# The soldier faces -Z: seen from in front of it, off to its right.
	if args.size() > 2 and args[2] == "close":
		camera.look_at_from_position(Vector3(-0.9, 1.4, -1.3), Vector3(0, 1.0, 0))
	else:
		camera.look_at_from_position(Vector3(-2.2, 2.0, -4.2), Vector3(0, 0.9, 0))
	DisplayServer.window_set_size(Vector2i(640, 640))
	_next()


func _process(delta: float) -> bool:
	if _index >= _ids.size():
		return true
	_time += delta
	var id: String = _ids[_index]
	var prop: Dictionary = Soldier.props()[id]
	var state := {"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0, "alive": true}
	if prop.has("scanner"):
		state["scanner"] = MultiScanner.MODES.find(str(prop["scanner"])) + 1
	elif prop.has("clip"):
		state["action_clip"] = str(prop["clip"])
		state["action_ongoing"] = true
	_soldier.pose(state, delta)
	if _hand and _soldier._prop != null:
		var at := _soldier._prop.global_position
		_camera.look_at_from_position(at + Vector3(-0.45, 0.25, -0.45), at)
	if _time >= SETTLE:
		var path: String = _prefix + id + ".png"
		root.get_texture().get_image().save_png(path)
		print("wrote ", path)
		_next()
	return false


func _next() -> void:
	_index += 1
	_time = 0.0
	if _index >= _ids.size():
		quit(0)
