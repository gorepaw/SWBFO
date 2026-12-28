# Every Battlefront body a player can wear whole (a bodysuit: game/items/
# swg_catalog.ini's Kind = bodysuit whose skeleton is Battlefront's, with its
# dummyroot) keeps its own proportions as it moves (the owner, 2026-12-28:
# "yes fix the body proportions for all of them"). Battlefront's soldier
# clips carried a human's bone lengths, and every body played them as they
# were: Yoda ran on human-length legs, an Ewok's feet hung 0.33 m under its
# ankles, a Wookiee's arms and legs were a human's, a B1's head sat 0.15 m
# off its neck. bf2tool export-character now gives each body the clips'
# turns on its own bones, its hips moved as far as its legs fold, its feet
# on the floor (bf2::fit_clip_to_body).
#
# Each body, an E-11 in hand, is posed by Soldier (as the game poses it)
# standing, crouched and running (sampled through a stride), and each pose
# must have:
# - every bone (but the whole body's, the hips' and the hold points, which
#   clips move) its own rest length from its parent, within LENGTH_SLACK;
# - its lowest foot (ankle or toe) within FOOT_SLACK of its rest height
#   standing and crouched, and running, the lowest of the stride's frames
#   within FOOT_SLACK of it and none under it by more;
# - its head's joint over its shoulders (higher than both upper arms'
#   joints, and within HEAD_REACH of their middle across the ground).
# General Grievous plays his own bank's clips (his skeleton isn't a
# human's): he's checked the same.
#
#   godot --headless --path game --script res://tests/body_proportion_test.gd
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const PlayerAppearance = preload("res://rendering/player_appearance.gd")
const CATALOG := "res://items/swg_catalog.ini"
const WEAPON := "weapons/wp_rifle_e11/wp_rifle_e11.gltf"
const SETTLE := 0.8         # s (the game's) before a pose is measured
const RUN_SAMPLES := 10     # poses measured through a run, RUN_GAP apart
const RUN_GAP := 0.07       # s (the game's)
const LENGTH_SLACK := 0.001 # m
const FOOT_SLACK := 0.03    # m
const HEAD_REACH := 0.35    # m
const LOOSE := ["dummyroot", "root", "hold_r", "hold_l"]  # bones the clips move, not only turn
# General Grievous's own bank moves his head out from his ribcage and back,
# and his four wrists along his forearms, as Battlefront has him.
const GRIEVOUS := "characters/cis_inf_generalgrevious/cis_inf_generalgrevious.gltf"
const OWN_MOVES := {GRIEVOUS: ["Head", "bone_lf_wrist", "bone_rf_wrist", "bone_lb_wrist", "bone_rb_wrist"]}
const FEET := ["lAnkle", "rAnkle", "lToe", "rToe"]
const STATES := ["standing", "crouched", "running"]

var _models: Array[String] = []
var _model_index := -1
var _state := 0
var _character: Dictionary
var _soldier: Soldier
var _model: Node3D
var _skeleton: Skeleton3D
var _time := 0.0
var _samples: Array[float] = []  # running: each sample's lowest foot
var _failed := 0
var _checked := 0


func _initialize() -> void:
	Engine.time_scale = 2.0  # (the times above are the game's: half as long to wait)
	var file := FileAccess.open(CATALOG, FileAccess.READ)
	var kind := ""
	while file != null and not file.eof_reached():
		var line := file.get_line().strip_edges()
		if line.begins_with("["):
			kind = ""
		elif line.begins_with("Kind ="):
			kind = line.split("=", true, 1)[1].strip_edges()
		elif line.begins_with("Model =") and kind == "bodysuit":
			var path := line.split("=", true, 1)[1].strip_edges()
			if not _models.has(path) and FileAccess.file_exists("res://imported_assets/" + path):
				_models.append(path)
	_next_model()


func _check(ok: bool, what: String) -> void:
	_checked += 1
	if not ok:
		print("FAIL  ", what)
		_failed += 1


func _next_model() -> void:
	if _model != null:
		_model.queue_free()
		_model = null
	_model_index += 1
	_state = 0
	if _model_index >= _models.size():
		_finish()
		return
	var path := _models[_model_index]
	_character = PlayerAppearance.load_character("human", "male", "", "", path)
	if _character.is_empty() or _character.get("soldier") == null:
		_check(false, "%s: no body" % path)
		_next_model.call_deferred()
		return
	_model = _character["model"]
	root.add_child(_model)
	_skeleton = _model.find_child("Skeleton3D", true, false) as Skeleton3D
	# A Battlefront body with legs (not Galaxies' bodies; not the droideka, a
	# walker on its own clips, or the astromech, which rolls).
	if _skeleton == null or _skeleton.find_bone("dummyroot") < 0 or _skeleton.find_bone("lThigh") < 0:
		_next_model.call_deferred()
		return
	_soldier = _character["soldier"]
	_soldier.set_anim_set("rifle")
	_soldier.set_weapon(WEAPON)
	_start_state()


func _start_state() -> void:
	_time = 0.0
	_samples.clear()
	if not _skeleton.skeleton_updated.is_connected(_measure):
		_skeleton.skeleton_updated.connect(_measure)


func _process(delta: float) -> bool:
	if _soldier == null or _model == null or _state >= STATES.size():
		return false
	_time += delta
	var running: bool = STATES[_state] == "running"
	_soldier.pose({"position": Vector3.ZERO, "velocity": Vector3(0.0, 0.0, -6.0) if running else Vector3.ZERO,
			"yaw": 0.0, "pitch": 0.0, "alive": true, "reloading": false,
			"crouched": STATES[_state] == "crouched"}, delta)
	return false


func _name() -> String:
	return "%s %s" % [_models[_model_index].get_file().get_basename(), STATES[_state]]


func _measure() -> void:
	if _model == null or _state >= STATES.size() or _time < SETTLE:
		return
	var running: bool = STATES[_state] == "running"
	if running and _time < SETTLE + _samples.size() * RUN_GAP:
		return
	_check_lengths()
	_check_head()
	var lowest := _lowest_foot(false)
	var floor_at := _lowest_foot(true)
	if running:
		_samples.append(lowest)
		if _samples.size() < RUN_SAMPLES:
			return
		var low: float = _samples.min()
		_check(absf(low - floor_at) <= FOOT_SLACK,
				"%s: the lowest foot over a stride %.3f m up, its rest %.3f m" % [_name(), low, floor_at])
	else:
		_check(absf(lowest - floor_at) <= FOOT_SLACK,
				"%s: the lowest foot %.3f m up, its rest %.3f m" % [_name(), lowest, floor_at])
	_state += 1
	if _state >= STATES.size():
		_next_model.call_deferred()
	else:
		_start_state()


# Each bone its own rest length from its parent (the first one off, once a pose).
func _check_lengths() -> void:
	for bone in _skeleton.get_bone_count():
		var parent := _skeleton.get_bone_parent(bone)
		var bone_name := _skeleton.get_bone_name(bone)
		if parent < 0 or LOOSE.has(bone_name) or (OWN_MOVES.get(_models[_model_index], []) as Array).has(bone_name):
			continue
		var posed := _skeleton.get_bone_global_pose(bone).origin.distance_to(
				_skeleton.get_bone_global_pose(parent).origin)
		var rest := _skeleton.get_bone_global_rest(bone).origin.distance_to(
				_skeleton.get_bone_global_rest(parent).origin)
		if absf(posed - rest) > LENGTH_SLACK:
			_check(false, "%s: %s %.3f m from its %s, its own length %.3f m" % [_name(),
					bone_name, posed, _skeleton.get_bone_name(parent), rest])
			return
	_check(true, "")


# The head's joint over the shoulders.
func _check_head() -> void:
	var head := _skeleton.find_bone("Head")
	var arms: Array[Vector3] = []
	for bone_name: String in ["rArm", "lArm"]:
		var bone := _skeleton.find_bone(bone_name)
		if bone >= 0:
			arms.append(_skeleton.get_bone_global_pose(bone).origin)
	if head < 0 or arms.size() < 2:
		_check(false, "%s: a head and two upper arms" % _name())
		return
	var at := _skeleton.get_bone_global_pose(head).origin
	var middle := (arms[0] + arms[1]) * 0.5
	var across := Vector2(at.x - middle.x, at.z - middle.z).length()
	_check(at.y > maxf(arms[0].y, arms[1].y) and across <= HEAD_REACH,
			"%s: the head's joint %s over the shoulders' %s and %s" % [_name(), at, arms[0], arms[1]])


# The lowest foot joint's height: posed, or at rest.
func _lowest_foot(at_rest: bool) -> float:
	var low := INF
	for bone_name: String in FEET:
		var bone := _skeleton.find_bone(bone_name)
		if bone >= 0:
			var at := _skeleton.get_bone_global_rest(bone) if at_rest else _skeleton.get_bone_global_pose(bone)
			low = minf(low, at.origin.y)
	return low


func _finish() -> void:
	_check(_checked > 100, "%d checks" % _checked)
	print("body_proportion_test: ", "all passed (%d checks)" % _checked if _failed == 0 else "%d failed" % _failed)
	quit(1 if _failed > 0 else 0)
