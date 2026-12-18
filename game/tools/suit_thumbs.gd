# Dev tool: a picture of each bodysuit, standing, for the Roster Editor's
# looks (tools/roster). Made from Battlefront II's models, so the pictures are
# written outside the repository (the editor keeps them in
# %LOCALAPPDATA%\swbfo_roster\thumbs) and never committed.
#
#   godot --path game --script res://tools/suit_thumbs.gd -- <listing.txt> <output_dir>
#
# The listing has a line per suit: its item id, a tab, its model (relative to
# game/imported_assets/). Writes <output_dir>/<id>.png, 184 x 264. Needs a
# real window.
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const SIZE := Vector2i(368, 528)
const SETTLE := 0.6

var _jobs: Array = []  # [id, model path]
var _out := ""
var _index := -1
var _time := 0.0
var _model: Node3D
var _soldier: Soldier
var _camera: Camera3D


func _init() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() < 2:
		printerr("usage: -- <listing.txt> <output_dir>")
		quit(2)
		return
	_out = args[1]
	DirAccess.make_dir_recursive_absolute(_out)
	var listing := FileAccess.get_file_as_string(args[0])
	for line in listing.split("\n", false):
		var parts := line.strip_edges().split("\t")
		if parts.size() == 2:
			_jobs.append([parts[0], parts[1]])

	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.043, 0.086, 0.141)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.5, 0.55, 0.62)
	var world := WorldEnvironment.new()
	world.environment = environment
	root.add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 25, 0)
	root.add_child(sun)
	var rim := DirectionalLight3D.new()
	rim.rotation_degrees = Vector3(-10, 200, 0)
	rim.light_color = Color(0.45, 0.8, 1.0)
	rim.light_energy = 0.6
	root.add_child(rim)
	_camera = Camera3D.new()
	_camera.fov = 30
	root.add_child(_camera)
	DisplayServer.window_set_size(SIZE)
	_next()


func _process(delta: float) -> bool:
	if _index >= _jobs.size():
		return true
	if _soldier != null:
		_soldier.pose({"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0,
				"alive": true, "reloading": false}, delta)
	_time += delta
	if _time >= SETTLE:
		_frame()
		if _time >= SETTLE + 0.1:
			var image := root.get_texture().get_image()
			image.resize(SIZE.x / 2, SIZE.y / 2, Image.INTERPOLATE_LANCZOS)
			var path: String = _out.path_join(str(_jobs[_index][0]) + ".png")
			if image.save_png(path) == OK:
				print("wrote ", path)
			else:
				printerr("cannot write ", path)
			_next()
	return false


# The camera on the model's bounds: the whole figure, from its front left.
func _frame() -> void:
	if _model == null:
		return
	var box := AABB()
	var first := true
	for mesh in _model.find_children("*", "MeshInstance3D", true, false):
		var m := mesh as MeshInstance3D
		var b: AABB = m.global_transform * m.get_aabb()
		box = b if first else box.merge(b)
		first = false
	if first:
		box = AABB(Vector3(-0.4, 0, -0.4), Vector3(0.8, 1.8, 0.8))
	var center := box.get_center()
	var tall := maxf(box.size.y, maxf(box.size.x, box.size.z) * 0.75)
	var distance := tall * 0.5 / tan(deg_to_rad(_camera.fov * 0.5)) * 1.12
	# (The soldier faces -Z.)
	var from := center + Vector3(-0.45, 0.12, -1.0).normalized() * distance
	_camera.look_at_from_position(from, center)


func _next() -> void:
	if _model != null:
		_model.queue_free()
		_model = null
		_soldier = null
	_index += 1
	_time = 0.0
	while _index < _jobs.size():
		var file := ProjectSettings.globalize_path("res://imported_assets/" + str(_jobs[_index][1]))
		var document := GLTFDocument.new()
		var state := GLTFState.new()
		if document.append_from_file(file, state) == OK:
			_model = document.generate_scene(state)
			root.add_child(_model)
			_soldier = Soldier.new(_model)
			return
		printerr("cannot load ", file)
		_index += 1
	quit(0)
