# Dev tool: screenshots a character's animation clips at a few moments, side
# by side from the side and the front, to check how they move (Galaxies'
# own clips, swgtool export-character --swg-anim, or retargeted ones).
#
#   godot --path game --script res://tools/pose_clips.gd -- <character.gltf> <output_prefix> [--varied] [--face]
#         [--clips-from <clips.gltf>] [clip...]
#
# Writes <output_prefix><clip>.png: four moments through the clip in a row
# (the side view), and the same under them from the front. All clips when
# none are named. In the character's own colors (its .colors.json, if any),
# or with --varied, each in colors varied as a hub's crowd's are. --face
# looks closely at the four front views' faces instead. --clips-from takes
# the clips from another file of the same skeleton (a species'
# <species>_melee.gltf or _emotes.gltf, which have no body). Needs a real
# window.
extends SceneTree

const MOMENTS := 4

var _out := ""
var _clips: PackedStringArray = []
var _index := -1
var _frames := 0
var _models: Array[Node3D] = []
var _players: Array[AnimationPlayer] = []


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() < 2:
		printerr("usage: -- <character.gltf> <output_prefix> [clip...]")
		quit(2)
		return
	_out = args[1]
	var varied := args.has("--varied")
	args.erase("--varied")
	var face := args.has("--face")
	args.erase("--face")
	var clips_from := ""
	var at := args.find("--clips-from")
	if at >= 0 and at + 1 < args.size():
		clips_from = args[at + 1]
		args.remove_at(at + 1)
		args.remove_at(at)
	var colors := SwgColors.load_colors(args[0])
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.35, 0.38, 0.42)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.6, 0.6, 0.6)
	var world := WorldEnvironment.new()
	world.environment = environment
	root.add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 30, 0)
	root.add_child(sun)
	# Two rows of four: the side (turned 90 degrees) above, the front below.
	for row in 2:
		for i in MOMENTS:
			var document := GLTFDocument.new()
			var state := GLTFState.new()
			if document.append_from_file(args[0], state) != OK:
				printerr("cannot load ", args[0])
				quit(1)
				return
			var model: Node3D = document.generate_scene(state)
			model.position = Vector3((i - (MOMENTS - 1) / 2.0) * 1.6, 2.4 - row * 2.4, 0)
			model.rotation.y = PI / 2 if row == 0 else 0.0
			SwgColors.apply(model, colors, 1 + row * MOMENTS + i if varied else 0)
			root.add_child(model)
			_models.append(model)
			_players.append(model.find_child("AnimationPlayer", true, false) as AnimationPlayer)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 1.4, 9.5)
	camera.fov = 50
	if face:  # the front row's heads, about 1.65 m up
		camera.position = Vector3(0, 1.62, 3.2)
		camera.fov = 22
	root.add_child(camera)
	if clips_from != "":
		var borrowed := _borrow(clips_from)
		if borrowed.is_empty():
			printerr("no clips in ", clips_from)
			quit(1)
			return
		for i in _players.size():
			_give(_models[i], _players[i], borrowed)
		_clips = args.slice(2) if args.size() > 2 else PackedStringArray(borrowed.keys())
	else:
		_clips = args.slice(2) if args.size() > 2 else _players[0].get_animation_list()
	_next()


# Another file's clips, by name.
func _borrow(path: String) -> Dictionary:
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(path, state) != OK:
		return {}
	var scene: Node = document.generate_scene(state)
	var player := scene.find_child("AnimationPlayer", true, false) as AnimationPlayer
	var out := {}
	if player != null:
		for name in player.get_animation_list():
			out[name] = player.get_animation(name)
	scene.free()
	return out


# The clips onto `model`'s skeleton (their tracks name the other file's
# "<root>/Skeleton3D:<bone>"), as game/rendering/emote_clips.gd gives them.
func _give(model: Node3D, player: AnimationPlayer, clips: Dictionary) -> void:
	if player == null:
		return
	var root := player.get_node_or_null(player.root_node)
	var found := root.find_children("*", "Skeleton3D", true, false) if root != null else []
	if found.is_empty():
		return
	var to := str(root.get_path_to(found[0]))
	var library := player.get_animation_library(&"")
	for name: StringName in clips:
		var animation := (clips[name] as Animation).duplicate() as Animation
		for t in animation.get_track_count():
			animation.track_set_path(t, NodePath("%s:%s" % [to, animation.track_get_path(t).get_concatenated_subnames()]))
		if library.has_animation(name):
			library.remove_animation(name)
		library.add_animation(name, animation)


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames < 4:
		return false
	var path := "%s%s.png" % [_out, _clips[_index]]
	root.get_texture().get_image().save_png(path)
	print("wrote ", path)
	_next()
	return false


func _next() -> void:
	_index += 1
	_frames = 0
	if _index >= _clips.size():
		quit(0)
		return
	for i in _players.size():
		var player := _players[i]
		var clip := _clips[_index]
		if player == null or not player.has_animation(clip):
			continue
		player.play(clip)
		var length := player.get_animation(clip).length
		player.seek(length * float(i % MOMENTS) / MOMENTS, true)
		player.pause()
