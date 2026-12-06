# Checks the emotes' Galaxies animations (swgtool export-species --emotes):
# 1. The species' own file (loaded for every character) has none of them;
#    they're in its <species>_emotes.gltf beside it.
# 2. An emote's field action ("emote:<animation>", core do_social) maps to
#    its clip (action_looks.gd); a body of the species is given the clips
#    (emote_clips.gd: loaded off the main thread, onto its own skeleton),
#    and plays it.
# Pass a path as the first user argument to save a screenshot mid-bow.
extends SceneTree

const ActionLooks = preload("res://rendering/action_looks.gd")
const EmoteClips = preload("res://rendering/emote_clips.gd")
const SPECIES := "res://imported_assets/species/human_male/human_male.gltf"

var _player: AnimationPlayer
var _model: Node3D
var _clip: StringName
var _shot := ""
var _frames := 0
var _given_at := -1


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(960, 720))
	assert(FileAccess.file_exists(SPECIES), "no species export")
	var started := Time.get_ticks_msec()
	var doc := GLTFDocument.new()
	var state := GLTFState.new()
	assert(doc.append_from_file(ProjectSettings.globalize_path(SPECIES), state) == OK)
	_model = doc.generate_scene(state) as Node3D
	print("human_male loaded in %d ms" % (Time.get_ticks_msec() - started))
	_model.set_meta(EmoteClips.MODEL_META, SPECIES)  # (as player_appearance.gd does)
	_player = _model.find_child("AnimationPlayer", true, false) as AnimationPlayer
	var own := 0  # (a few: those action_looks.ini's actions play)
	for clip: StringName in _player.get_animation_list():
		own += 1 if EmoteClips.is_emote(clip) else 0
	assert(own < 30, "%d emote clips in the species' own file" % own)
	assert(EmoteClips.file_for(_model) == "res://imported_assets/species/human_male/human_male_emotes.gltf")
	assert(FileAccess.file_exists(EmoteClips.file_for(_model)), "no emotes file (export-species --emotes)")
	var looks := ActionLooks.new(Node3D.new())
	_clip = looks.clip_for("emote:bow2")
	assert(_clip == &"all_b_emt_bow2" and not _player.has_animation(_clip))
	assert(looks.clip_for("bh_hvt") == &"all_b_int_use_datapad")  # (actions still theirs)

	var world := Node3D.new()
	root.add_child(world)
	world.add_child(_model)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.look_at_from_position(Vector3(2.2, 1.3, 2.2), Vector3(0, 0.9, 0))
	camera.make_current()
	var sun := DirectionalLight3D.new()
	world.add_child(sun)
	sun.rotation_degrees = Vector3(-40, 30, 0)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.3, 0.32, 0.36)
	env.environment.ambient_light_color = Color(0.6, 0.6, 0.6)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	world.add_child(env)


func _process(_delta: float) -> bool:
	if _player == null:
		quit(1)
		return true
	_frames += 1
	if _given_at < 0:
		# Loading off the main thread: not yet, then given.
		if EmoteClips.give(_player, _model, _clip):
			_given_at = _frames
			var emotes := 0
			for clip: StringName in _player.get_animation_list():
				emotes += 1 if EmoteClips.is_emote(clip) else 0
			print("given after %d frames: %d emote clips" % [_frames, emotes])
			assert(emotes >= 150)
			_player.play(_clip)
			_player.seek(_player.get_animation(_clip).length * 0.45, true)
			_player.pause()
		elif _frames > 600:
			push_error("the emotes never loaded")
			quit(1)
			return true
		return false
	if _frames < _given_at + 5:
		return false
	# A second body of the species: given at once, sharing the clips.
	var other := Node3D.new()
	var player2 := AnimationPlayer.new()
	other.add_child(player2)
	var doc := GLTFDocument.new()
	var state := GLTFState.new()
	doc.append_from_file(ProjectSettings.globalize_path(SPECIES), state)
	var model2 := doc.generate_scene(state) as Node3D
	model2.set_meta(EmoteClips.MODEL_META, SPECIES)
	var p2 := model2.find_child("AnimationPlayer", true, false) as AnimationPlayer
	assert(EmoteClips.give(p2, model2, _clip) and p2.get_animation(_clip) == _player.get_animation(_clip))
	model2.free()
	other.free()
	if _shot != "":
		root.get_viewport().get_texture().get_image().save_png(_shot)
		print("saved ", _shot)
	print("emote_clips_test: all passed")
	quit(0)
	return true
