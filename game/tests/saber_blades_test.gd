# Lightsabers drawn (docs/JEDI.md, J3; saber_blades.gd): a body holding a
# hilt with a blade colour gets a blade from each of the hilt's blade points
# (one on a single saber, two on a double), grown out after it's shown and
# lit in its colour; stowed, the blades go with the hilt; no colour, none.
#
#   godot --headless --path game --script res://tests/saber_blades_test.gd [-- shot.png]
#
# Needs the species export and the sabers (bf2tool export-weapon: lightsabers.ini's
# classes). Pass a path for a screenshot of a double saber mid-swing (not headless).
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const EmoteClips = preload("res://rendering/emote_clips.gd")
const MODEL := "res://imported_assets/species/human_male/human_male.gltf"
const SINGLE := "weapons/bf2/all_weap_inf_lightsabre.gltf"
const DOUBLE := "weapons/bf2/cis_weap_inf_doublesabre.gltf"
const SWING := &"human_doublesabre_stand_attack1a_full"

var _soldier: Soldier
var _frame := 0
var _failed := false
var _shot := ""
var _stage := 0
var _stage_at := 0
var _swing_t := -1.0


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
	model.set_meta(EmoteClips.MODEL_META, MODEL)
	root.add_child(model)
	_soldier = Soldier.new(model)
	_soldier.set_anim_set("melee")
	_soldier.set_weapon(SINGLE)
	var camera := Camera3D.new()
	root.add_child(camera)
	camera.look_at_from_position(Vector3(2.0, 1.4, -2.2), Vector3(0, 1.0, 0))
	camera.make_current()
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.06, 0.06, 0.08)
	env.environment.ambient_light_color = Color(0.35, 0.35, 0.4)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.glow_enabled = true
	root.add_child(env)


func _state(saber: String, extra := {}) -> Dictionary:
	var s := {"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0, "alive": true,
			"saber": saber}
	s.merge(extra)
	return s


func _blade_count() -> int:
	return _soldier._weapon.find_children("SaberBlade", "MeshInstance3D", true, false).size() \
			if _soldier._weapon != null else 0


func _next() -> void:
	_stage += 1
	_stage_at = _frame


func _process(delta: float) -> bool:
	if _soldier == null:
		return true
	_frame += 1
	var since := _frame - _stage_at
	match _stage:
		0:  # a single saber: one blade, grown out and lit
			_soldier.pose(_state("green"), delta)
			if since == 30:
				_check(_soldier._weapon != null, "the hilt in its hand")
				_check(_blade_count() == 1, "one blade (%d)" % _blade_count())
				_check(is_equal_approx(_soldier._saber._grown, 1.0), "grown out")
				var light := _soldier._weapon.find_child("SaberLight", true, false) as OmniLight3D
				_check(light != null and light.light_energy > 0.3 and light.light_color.g > 0.9, "lit green")
				_next()
		1:  # stowed: the blade with the hilt
			_soldier.pose(_state("green", {"stowed": true}), delta)
			if since == 5:
				_check(not _soldier._weapon.is_visible_in_tree() and _soldier._saber._grown == 0.0, "gone stowed")
				_next()
		2:  # no colour: no blade
			_soldier.pose(_state(""), delta)
			if since == 3:
				_check(_blade_count() == 0, "no blade without a colour")
				_soldier.set_weapon(DOUBLE)
				_next()
		3:  # a double saber: two blades, swinging (its clips once loaded, played in time)
			if _soldier._player.has_animation(SWING):
				_swing_t = maxf(_swing_t, 0.0) + delta
			_soldier.pose(_state("red", {"combo": "cis_hero_darthmaul.human_doublesabre",
					"combo_clip": str(SWING), "combo_state": "ATTACK1", "combo_time": maxf(_swing_t, 0.0)}), delta)
			if since == 3:
				_check(_blade_count() == 2, "two blades on a double (%d)" % _blade_count())
			if _swing_t >= 0.42 or since > 600:
				if _shot != "":
					root.get_viewport().get_texture().get_image().save_png(_shot)
					print("saved ", _shot)
				_next()
		_:
			if _failed:
				quit(1)
			else:
				print("saber_blades_test: all passed")
				quit(0)
			return true
	return false
