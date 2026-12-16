# A melee weapon's Battlefront II combo, drawn (docs/JEDI.md): a body holding
# one is given its species' saber clips (<species>_melee.gltf, swgtool
# export-species --bf2-sabre, loaded off the main thread the first time), and
# plays the state the combo is in (SwbfoClient's combo_* keys) at its time,
# the whole body, or only the arms for an _upper/_lower state; back in IDLE
# its clip fades out.
#
#   godot --headless --path game --script res://tests/melee_combo_clips_test.gd [-- shot.png]
#
# Needs the species export with --bf2-sabre. Pass a path to save a
# screenshot mid-swing (not headless).
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const EmoteClips = preload("res://rendering/emote_clips.gd")
const MODEL := "res://imported_assets/species/human_male/human_male.gltf"
const SWING := &"vader_sabre_stand_attack1b_full"

var _soldier: Soldier
var _frame := 0
var _loaded_at := -1
var _failed := false
var _shot := ""
var _idle_time := 0.0


func _check(ok: bool, what: String) -> void:
	if not ok:
		printerr("FAIL: ", what)
		_failed = true


func _init() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(ProjectSettings.globalize_path(MODEL), state) != OK:
		printerr("FAIL: no species export at ", MODEL)
		quit(1)
		return
	var model: Node3D = document.generate_scene(state)
	model.set_meta(EmoteClips.MODEL_META, MODEL)  # (as player_appearance.gd does)
	root.add_child(model)
	_soldier = Soldier.new(model)
	_soldier.set_anim_set("melee")
	_check(FileAccess.file_exists(EmoteClips.file_for(model, "melee")), "no melee file (export-species --bf2-sabre)")
	_check(not _soldier._player.has_animation(SWING), "the saber clips aren't in the species' own file")
	if _shot != "":
		var camera := Camera3D.new()
		root.add_child(camera)
		camera.look_at_from_position(Vector3(2.4, 1.4, -2.4), Vector3(0, 0.9, 0))
		camera.make_current()
		var sun := DirectionalLight3D.new()
		root.add_child(sun)
		sun.rotation_degrees = Vector3(-40, 30, 0)


func _state(clip: StringName, time: float, split := false) -> Dictionary:
	return {"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0, "alive": true,
			"combo": "all_hero_luke_jedi", "combo_clip": str(clip), "combo_state": "ATTACK2",
			"combo_time": time, "combo_loop": false, "combo_split": split,
			"combo_blend_in": 0.1, "combo_blend_out": 0.15}


func _process(delta: float) -> bool:
	if _soldier == null:
		return true
	_frame += 1
	var tree := _soldier._tree
	if _loaded_at < 0:
		_soldier.pose(_state(&"", 0.0), delta)
		if _soldier._combo_on:
			_loaded_at = _frame
			print("melee clips given after %d frames" % _frame)
			_check(_soldier._player.has_animation(SWING), "the swing's clip given")
		elif _frame > 600:
			printerr("FAIL: the melee clips never loaded")
			quit(1)
		return false
	var since := _frame - _loaded_at
	var t := since * delta
	if since <= 30:
		_soldier.pose(_state(SWING, t), delta)
		if since == 30:
			_check(_soldier._combo_clip.animation == SWING, "the state's clip plays")
			_check(_soldier._combo_w == 1.0, "blended all the way in (%.2f)" % _soldier._combo_w)
			_check(absf(_soldier._combo_t - t) < 0.11, "at the combo's time")
			_check(not tree.tree_root.get_node(&"combo").filter_enabled, "the whole body plays it")
			if _shot != "":
				root.get_viewport().get_texture().get_image().save_png(_shot)
				print("saved ", _shot)
		return false
	if since <= 33:
		_soldier.pose(_state(SWING, t, true), delta)
		if since == 33:
			_check(tree.tree_root.get_node(&"combo").filter_enabled, "only the arms for an _upper/_lower state")
		return false
	# Back in IDLE: no clip, faded out.
	_soldier.pose(_state(&"", 0.0), delta)
	_idle_time += delta
	if _idle_time < 0.3 and since < 600:  # (its blend_out is 0.15 s)
		return false
	_check(_soldier._combo_w == 0.0, "faded out in IDLE (%.2f)" % _soldier._combo_w)
	# fire() doesn't swing the old way under a combo.
	_soldier.fire()
	_check(_soldier._swing == 0.0, "no procedural swing with a combo")
	if _failed:
		quit(1)
	else:
		print("melee_combo_clips_test: all passed")
		quit(0)
	return true
