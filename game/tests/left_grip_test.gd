# The left hand holds the rifle's fore-grip from under it (bug reports 113,
# 140): on a Battlefront body (the B1, a clone), Galaxies' droid and a
# species body, with a carbine and a long rifle, in third and first person,
# the palm ends up against the gun's underside (within 2 cm of the line along
# it there), between the right hand and the fore-grip: a long rifle's out of
# the arm's reach slides the hand back along it, not off it.
#
#   godot --headless --path game --script res://tests/left_grip_test.gd
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const BODIES := [
	"characters/cis_inf_bdroid/cis_inf_bdroid.gltf",
	"characters/rep_inf_ep3trooper/rep_inf_ep3trooper.gltf",
	"characters/swg_battle_droid/swg_battle_droid.gltf",
	"species/human_male/human_male.gltf",
]
const WEAPONS := ["weapons/wp_carbine_laser/wp_carbine_laser.gltf", "weapons/wp_rifle_dlt20a/wp_rifle_dlt20a.gltf"]
const SETTLE := 0.6  # s posed before it's measured

var _cases: Array = []  # [body, weapon, first person]
var _index := -1
var _soldier: Soldier
var _model: Node3D
var _wrist: BoneAttachment3D
var _hold_left: BoneAttachment3D
var _hold_right: BoneAttachment3D
var _time := 0.0
var _failed := 0


func _initialize() -> void:
	for body: String in BODIES:
		for weapon: String in WEAPONS:
			for first: bool in [false, true]:
				_cases.append([body, weapon, first])
	_next()


func _attach(skeleton: Skeleton3D, bone: String) -> BoneAttachment3D:
	if skeleton.find_bone(bone) < 0:
		return null
	var attachment := BoneAttachment3D.new()
	attachment.bone_name = bone
	skeleton.add_child(attachment)
	return attachment


func _next() -> void:
	if _model != null:
		_model.queue_free()
	_index += 1
	_time = 0.0
	if _index >= _cases.size():
		print("left_grip_test: ", "all passed" if _failed == 0 else "%d failed" % _failed)
		quit(1 if _failed > 0 else 0)
		return
	var path := "res://imported_assets/" + str(_cases[_index][0])
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(ProjectSettings.globalize_path(path), state) != OK:
		print("FAIL  no export at ", path)
		_failed += 1
		_next()
		return
	_model = document.generate_scene(state)
	_model.set_meta(&"swbfo_gltf", path)
	root.add_child(_model)
	_soldier = Soldier.new(_model)
	_soldier.set_weapon(str(_cases[_index][1]))
	_soldier.first_person = bool(_cases[_index][2])
	var skeleton := _model.find_child("Skeleton3D", true, false) as Skeleton3D
	_wrist = _attach(skeleton, "lWrist")
	_hold_left = _attach(skeleton, "hold_l")
	_hold_right = _attach(skeleton, "hold_r")


func _process(delta: float) -> bool:
	if _index >= _cases.size() or _soldier == null:
		return false
	_time += delta
	_soldier.pose({"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0, "alive": true,
			"reloading": false, "crouched": false}, delta)
	if _time < SETTLE:
		return false
	var what := "%s, %s, %s" % [str(_cases[_index][0]).get_file().get_basename(),
			str(_cases[_index][1]).get_file().get_basename(), "first person" if _cases[_index][2] else "third person"]
	var aimer = _soldier._aimer
	if aimer == null or aimer.grip == null:
		print("FAIL  %s: no fore-grip" % what)
		_failed += 1
		_next()
		return false
	var grip: Vector3 = aimer.grip
	var palm: Vector3
	if _hold_left != null:
		palm = _hold_left.global_position
	else:
		palm = _wrist.global_transform * (aimer._palm_left as Vector3)
	# The palm in the gun's frame (+Z along the barrel from the right hand).
	var local: Vector3 = _hold_right.global_transform.affine_inverse() * palm
	var off_line := Vector2(local.x, local.y - grip.y).length()
	var ok := off_line < 0.02 and local.z > 0.0 and local.z < grip.z + 0.02
	print("%s  %s: palm %.1f cm off the gun's underside, %.0f cm along it (fore-grip %.0f cm)" % [
			"ok   " if ok else "FAIL ", what, off_line * 100.0, local.z * 100.0, grip.z * 100.0])
	# The fore-grip's height is the gun's underside there: below the muzzle.
	var under_ok: bool = grip.y < _soldier._muzzle.position.y
	if not under_ok:
		print("FAIL  %s: fore-grip %.3f not under the muzzle's %.3f" % [what, grip.y, _soldier._muzzle.position.y])
	if not ok or not under_ok:
		_failed += 1
	_next()
	return false
