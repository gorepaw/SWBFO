# Checks a gig's audience (bug reports 114 and 115, gig_audience.gd):
# 1. A town person's look borrows its species' emotes file (a playable
#    species of its sex, else a human's).
# 2. A town person from the city export (an Aqualish, with only idle, walk,
#    sit and dead) is given Galaxies' applause clips onto its own skeleton
#    and plays them in turn, polite then excited, watching in between.
# 3. A body the clips don't fit (a battle droid's) just watches.
# Pass a path as the first user argument to save a screenshot mid-applause.
extends SceneTree

const GigAudience = preload("res://rendering/gig_audience.gd")
const PEOPLE := "res://imported_assets/terrain/tatooine_city/people/"
const AQUALISH := "object/mobile/shared_dressed_commoner_tatooine_aqualish_male_01.iff"
const DROID := "object/mobile/shared_battle_droid.iff"

var _person := {}
var _model: Node3D
var _player: AnimationPlayer
var _droid := {}
var _droid_model: Node3D
var _droid_player: AnimationPlayer
var _shot := ""
var _frames := 0
var _seen := {}  # clip -> true: what the cheer played


func _load(look: String) -> Node3D:
	var path := PEOPLE + look.get_file().get_basename().trim_prefix("shared_") + ".gltf"
	assert(FileAccess.file_exists(path), "no person exported: " + path)
	var doc := GLTFDocument.new()
	var state := GLTFState.new()
	assert(doc.append_from_file(ProjectSettings.globalize_path(path), state) == OK)
	return doc.generate_scene(state) as Node3D


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(960, 720))
	assert(GigAudience.species_file(AQUALISH) == "res://imported_assets/species/human_male/human_male_emotes.gltf")
	assert(GigAudience.species_file("object/mobile/shared_dressed_commoner_tatooine_rodian_female_01.iff")
			== "res://imported_assets/species/rodian_female/rodian_female_emotes.gltf")
	assert(GigAudience.species_file("object/mobile/shared_dressed_noble_human_female_02.iff")
			== "res://imported_assets/species/human_female/human_female_emotes.gltf")
	_model = _load(AQUALISH)
	_player = _model.find_child("AnimationPlayer", true, false) as AnimationPlayer
	assert(_player != null and _player.has_animation("idle") and not _player.has_animation(GigAudience.CLIPS[0]))
	_droid_model = _load(DROID)
	_droid_player = _droid_model.find_child("AnimationPlayer", true, false) as AnimationPlayer
	var world := Node3D.new()
	root.add_child(world)
	world.add_child(_model)
	world.add_child(_droid_model)
	_droid_model.position = Vector3(1.5, 0, 0)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.look_at_from_position(Vector3(0.3, 1.4, 2.6), Vector3(0, 1.0, 0))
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


func _process(delta: float) -> bool:
	_frames += 1
	# (Seconds a frame, whatever the frame took: the cycle runs ahead quickly;
	# in time while a screenshot waits for the applause to be well under way.)
	var step := 0.1 if _shot == "" else delta
	var clip := GigAudience.cheer(_person, _model, _player, AQUALISH, step)
	if _droid_player != null:
		assert(GigAudience.cheer(_droid, _droid_model, _droid_player, DROID, step) == "")
	if clip != "":
		_seen[clip] = true
		if _player.current_animation != clip:
			_player.play(clip, 0.2)
		if _shot != "" and _seen.size() == 1 and _player.current_animation_position > 2.0:
			root.get_viewport().get_texture().get_image().save_png(_shot)
			print("saved ", _shot)
			_shot = ""
	if _seen.size() == 2 and _shot == "":
		assert(bool(_person.get("cheer_fits", false)))
		assert(_person.has("cheer_t"))
		GigAudience.stop(_person)
		assert(not _person.has("cheer_t") and not _person.has("cheer_round"))
		if _droid_player != null and _droid_player.has_animation(GigAudience.CLIPS[0]):
			assert(_droid.get("cheer_fits", true) == false, "the clips fit a droid")
		print("gig_audience_test: all passed")
		quit(0)
		return true
	if _frames > 3000:
		push_error("no applause after %d frames (seen %s, fits %s)" % [_frames, _seen.keys(), _person.get("cheer_fits")])
		quit(1)
		return true
	return false
