# Dev tool: the Roster Editor's pictures (tools/roster). Draws a bot's
# loadout standing, as a battle shows it: in its bodysuit, or its own body in
# what it wears. Made from Battlefront II's and Galaxies' models, so the
# pictures are written outside the repository (the editor keeps them in
# %LOCALAPPDATA%\swbfo_roster\thumbs) and never committed.
#
#   godot --path game --script res://tools/roster_thumbs.gd -- <jobs_dir> <output_dir>
#
# A worker: it draws each <key>.json in jobs_dir as it appears ({"species",
# "gender", "appearance": a player's appearance JSON, "worn": core's worn
# models, "override:<gltf>" for a bodysuit}; or a town's civilian: {"person":
# its exported model (res://...gltf, or "characters/<name>" for a Battlefront
# II one), "fixed": its fixed colours, people_looks.gd's}) into
# <output_dir>/<key>.png, 184 x 264, deletes the job, and quits after
# IDLE_QUIT seconds with none.
# Needs a real window: the editor opens it off the screen.
extends SceneTree

const Appearance = preload("res://rendering/player_appearance.gd")
const SIZE := Vector2i(368, 528)
const SETTLE := 0.5
const IDLE_QUIT := 600.0
const LOOK_EVERY := 0.25

var _jobs_dir := ""
var _out := ""
var _job := ""        # the job being drawn (its key), "" between them
var _time := 0.0
var _idle := 0.0
var _since_look := 0.0
var _character: Dictionary = {}
var _camera: Camera3D


func _init() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() < 2:
		printerr("usage: -- <jobs_dir> <output_dir>")
		quit(2)
		return
	_jobs_dir = args[0]
	_out = args[1]
	DirAccess.make_dir_recursive_absolute(_out)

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
	# (Off the screen, and never taking the focus from the editor's page.)
	DisplayServer.window_set_flag(DisplayServer.WINDOW_FLAG_NO_FOCUS, true)


func _process(delta: float) -> bool:
	if _job == "":
		_since_look += delta
		_idle += delta
		if _idle >= IDLE_QUIT:
			return true
		if _since_look >= LOOK_EVERY:
			_since_look = 0.0
			_take_job()
		return false
	var soldier: Variant = _character.get("soldier")
	if soldier != null:
		soldier.pose({"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0,
				"alive": true, "reloading": false}, delta)
	_time += delta
	if _time >= SETTLE:
		_frame()
		if _time >= SETTLE + 0.1:
			_save()
			_drop()
	return false


func _take_job() -> void:
	var files := DirAccess.get_files_at(_jobs_dir)
	for file in files:
		if not file.ends_with(".json"):
			continue
		var path := _jobs_dir.path_join(file)
		var key := file.get_basename()
		var job: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
		DirAccess.remove_absolute(path)
		if not (job is Dictionary):
			printerr("not a job: ", path)
			continue
		if (job as Dictionary).has("person"):
			var person := _person(str(job["person"]), job.get("fixed", {}))
			if person.is_empty():
				printerr("cannot draw ", key)
				continue
			root.add_child(person["model"])
			_character = person
			_job = key
			_time = 0.0
			_idle = 0.0
			return
		var worn := str(job.get("worn", ""))
		var character := Appearance.load_character(str(job.get("species", "human")), str(job.get("gender", "male")),
				str(job.get("appearance", "")), "", Appearance.override_path_from_worn(worn))
		if character.is_empty():
			printerr("cannot draw ", key)
			continue
		root.add_child(character["model"])
		if not worn.begins_with("override:"):
			Appearance.set_worn_models(character, worn)
		_character = character
		_job = key
		_time = 0.0
		_idle = 0.0
		return


# A civilian's model as the hub's people are drawn (game_session.gd), in its
# fixed colours (the rest as the look's own), idling, facing +z.
func _person(look: String, fixed: Variant) -> Dictionary:
	var path := look
	var galaxies := not look.begins_with("characters/")
	if not galaxies:
		path = "res://imported_assets/%s/%s.gltf" % [look, look.get_file()]
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(path, state) != OK:
		return {}
	var model := document.generate_scene(state) as Node3D
	if model == null:
		return {}
	if galaxies:
		var colors := SwgColors.load_colors(path)
		if fixed is Dictionary and not (fixed as Dictionary).is_empty() and not colors.is_empty():
			colors["fixed"] = fixed
		SwgColors.apply(model, colors, 0)
	var player := model.find_child("AnimationPlayer", true, false) as AnimationPlayer
	if player != null:
		for clip: StringName in [&"idle", &"all_b_idl_breathe_normally"]:
			if player.has_animation(clip):
				player.play(clip)
				break
	return {"model": model, "faces_z": true}  # (a Battlefront II character drawn bare faces +z too)


func _save() -> void:
	var image := root.get_texture().get_image()
	image.resize(SIZE.x / 2, SIZE.y / 2, Image.INTERPOLATE_LANCZOS)
	# Written whole, then named: the editor never serves half a picture.
	var path := _out.path_join(_job + ".png")
	var part := path + ".part"
	if image.save_png(part) == OK and DirAccess.rename_absolute(part, path) == OK:
		print("wrote ", path)
	else:
		printerr("cannot write ", path)


func _drop() -> void:
	var model: Variant = _character.get("model")
	if model is Node and is_instance_valid(model):
		(model as Node).queue_free()
	_character = {}
	_job = ""


# The camera on the model's bounds: the whole figure, from its front left.
func _frame() -> void:
	var model: Variant = _character.get("model")
	if not (model is Node3D):
		return
	var box := AABB()
	var first := true
	for mesh in (model as Node3D).find_children("*", "MeshInstance3D", true, false):
		var m := mesh as MeshInstance3D
		if not m.is_visible_in_tree():
			continue
		var b: AABB = m.global_transform * m.get_aabb()
		box = b if first else box.merge(b)
		first = false
	if first:
		box = AABB(Vector3(-0.4, 0, -0.4), Vector3(0.8, 1.8, 0.8))
	var center := box.get_center()
	var tall := maxf(box.size.y, maxf(box.size.x, box.size.z) * 0.75)
	var distance := tall * 0.5 / tan(deg_to_rad(_camera.fov * 0.5)) * 1.12
	# (The soldier faces -Z; a Galaxies person +Z.)
	var toward := Vector3(0.45, 0.12, 1.0) if _character.get("faces_z", false) else Vector3(-0.45, 0.12, -1.0)
	var from := center + toward.normalized() * distance
	_camera.look_at_from_position(from, center)
