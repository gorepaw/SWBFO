# The survey tools built as a datapad (held_props.ini, Hold = both: the gas,
# flora, water and energy modes') are held in both hands, raised before the
# eyes and looked at, not pointed one-handed as a scanner gun (bug report
# 301, the owner: "this thing im holding is a datapad, not a scanner. hes
# supposed to hold one handle with each hand and look at it, not point it
# like a scanner gun"). On every species' body with the gas tool (the
# report's), and a human's with each, in third and first person: the right
# hand's hold point is on the right handle and the left palm within NEAR of
# the left handle; the handles' middle is ahead of the head's joint and under
# it, the right handle on the body's right; the screen faces the eyes; in
# first person the tool's middle is in the view's lower half (65 degrees
# high, 16:9) and both hands in the view, or (the flora tool's grip, under
# it) just under its lower edge. The mineral probe is still held
# one-handed. Before the fix the gas tool was held as a pistol, pointed
# ahead, its left handle nowhere near the left hand.
#
#   godot --headless --path game --script res://tests/held_tablet_test.gd
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const EmoteClips = preload("res://rendering/emote_clips.gd")
const MultiScanner = preload("res://rendering/multi_scanner.gd")
const TOOLS := ["survey_tool_gas", "survey_tool_lumber", "survey_tool_moisture", "survey_tool_solar"]
const SETTLE := 0.6  # s posed before it's measured
const NEAR := 0.03   # m the left palm may be off its handle
const FOV := 65.0    # degrees, the view's height (settings.gd's default)
const ASPECT := 16.0 / 9.0
# A hand may be this far under the view's lower edge (radians): the flora
# tool's grip hangs under its screen, the fist just out of sight below it.
const BELOW_EDGE := deg_to_rad(12.0)

var _cases: Array = []  # [species dir, prop id, first person]
var _index := -1
var _soldier: Soldier
var _model: Node3D
var _skeleton: Skeleton3D
var _head: BoneAttachment3D
var _wrist: BoneAttachment3D
var _hold_left: BoneAttachment3D
var _hold_right: BoneAttachment3D
var _time := 0.0
var _failed := 0


func _check(ok: bool, what: String) -> void:
	print("%s  %s" % ["ok   " if ok else "FAIL ", what])
	if not ok:
		_failed += 1


func _initialize() -> void:
	for id: String in TOOLS:
		_check(bool((Soldier.props().get(id, {}) as Dictionary).get("both", false)), "%s is held in both hands" % id)
	_check(not bool((Soldier.props().get("survey_tool_mineral", {}) as Dictionary).get("both", false)),
			"the mineral probe isn't")
	for species: String in DirAccess.get_directories_at("res://imported_assets/species"):
		for first: bool in [false, true]:
			_cases.append([species, "survey_tool_gas", first])
	for id: String in TOOLS + ["survey_tool_mineral"]:
		if id != "survey_tool_gas":
			for first: bool in [false, true]:
				_cases.append(["human_male", id, first])
	_next()


func _attach(bone: String) -> BoneAttachment3D:
	if _skeleton.find_bone(bone) < 0:
		return null
	var attachment := BoneAttachment3D.new()
	attachment.bone_name = bone
	_skeleton.add_child(attachment)
	return attachment


func _next() -> void:
	if _model != null:
		_model.queue_free()
		_model = null
	_index += 1
	_time = 0.0
	if _index >= _cases.size():
		_check(_cases.size() > 10, "%d cases (species bodies exported)" % _cases.size())
		print("held_tablet_test: ", "all passed" if _failed == 0 else "%d failed" % _failed)
		quit(1 if _failed > 0 else 0)
		return
	var c: Array = _cases[_index]
	var path := "res://imported_assets/species/%s/%s.gltf" % [c[0], c[0]]
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(ProjectSettings.globalize_path(path), state) != OK:
		_check(false, "no export at " + path)
		_next()
		return
	_model = document.generate_scene(state)
	_model.set_meta(EmoteClips.MODEL_META, path)
	root.add_child(_model)
	_soldier = Soldier.new(_model)
	_soldier.first_person = bool(c[2])
	_skeleton = _model.find_child("Skeleton3D", true, false) as Skeleton3D
	_head = _attach("Head")
	_wrist = _attach("lWrist")
	_hold_left = _attach("hold_l")
	_hold_right = _attach("hold_r")


func _process(delta: float) -> bool:
	if _index >= _cases.size() or _soldier == null or _model == null:
		return false
	var c: Array = _cases[_index]
	var id: String = c[1]
	var info: Dictionary = Soldier.props()[id]
	_time += delta
	_soldier.pose({"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0, "alive": true,
			"scanner": MultiScanner.MODES.find(str(info["scanner"])) + 1}, delta)
	if _time < SETTLE:
		return false
	var what := "%s, %s, %s" % [c[0], id, "first person" if c[2] else "third person"]
	var prop: Node3D = _soldier._prop
	if prop == null or _hold_right == null or _head == null:
		_check(false, "%s: no tool in hand" % what)
		_next()
		return false
	if not bool(info.get("both", false)):
		_check(not _soldier._front.active and _soldier._aimer.grip == null,
				"%s: held in the right hand alone" % what)
		_next()
		return false
	_check(_soldier._front.active, "%s: held in both hands" % what)
	var turn: Basis = info["turn"]
	var right: Vector3 = prop.global_transform * (info["right"] as Vector3)
	var left: Vector3 = prop.global_transform * (info["left"] as Vector3)
	_check(_hold_right.global_position.distance_to(right) < 0.01,
			"%s: the right hand holds the right handle (%.1f cm off)" % [what, _hold_right.global_position.distance_to(right) * 100.0])
	var palm: Vector3
	if _hold_left != null:
		palm = _hold_left.global_position
	else:
		palm = _wrist.global_transform * (_soldier._aimer.palm_left as Vector3)
	_check(palm.distance_to(left) < NEAR, "%s: the left hand holds the left handle (%.1f cm off)" % [
			what, palm.distance_to(left) * 100.0])
	# In the body's own frame (+Z ahead, +Y up, -X its right).
	var body := _skeleton.global_transform.affine_inverse()
	var middle := (right + left) * 0.5
	var from_head := body * middle - body * _head.global_position
	_check(from_head.z > 0.2 and from_head.y < -0.1,
			"%s: it's before the body, %.0f cm ahead of the head's joint and %.0f cm under it" % [
			what, from_head.z * 100.0, -from_head.y * 100.0])
	_check((body * right).x < (body * left).x, "%s: its right handle is on the body's right" % what)
	var eyes := _soldier.view_point(Basis())  # (yaw 0: it looks along -Z)
	var screen := (prop.global_basis * (turn.inverse() * Vector3.BACK)).normalized()
	var facing := screen.dot((eyes - middle).normalized())
	_check(facing > 0.9, "%s: its screen faces the eyes (%.2f)" % [what, facing])
	if c[2]:
		var tan_v := tan(deg_to_rad(FOV) * 0.5)
		var tan_h := tan_v * ASPECT
		for point: Array in [["its middle", middle], ["the right hand", right], ["the left hand", palm]]:
			var v: Vector3 = point[1] - eyes
			var depth := -v.z
			var across := absf(v.x) / maxf(depth, 1e-3)
			var down := -v.y / maxf(depth, 1e-3)
			var middle_in: bool = point[0] != "its middle" or (down > 0.0 and down < tan_v)
			_check(depth > 0.2 and across < tan_h and atan(down) < deg_to_rad(FOV * 0.5) + BELOW_EDGE and middle_in,
					"%s: %s is in the view (%.0f cm ahead, %.0f degrees aside, %.0f down)" % [
					what, point[0], depth * 100.0, rad_to_deg(atan(across)), rad_to_deg(atan(down))])
	_next()
	return false
