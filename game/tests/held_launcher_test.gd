# The basic Rocket Launcher (wp_heavy_shoulder_launcher, Galaxies' model) is
# held in both hands, as a rifle (admin report 278: on Battlefront's bazooka
# hold, one hand far out in front, its short tube hung before the face; the
# owner: "that particular rocket launcher model doesnt have a componet that
# sits back and rests on the shoulder, so it needs supported by a second
# hand"). Its catalog stance is the rifle's, and the character creator's
# Starting Gear look holds it so; its model has a muzzle at the tube's front
# end (ModelMuzzle = front: Galaxies' has no hardpoint, so its rockets left
# from the chest); and on a human, a Wookiee, a Sullustan and an Ithorian,
# standing and crouched, in third and first person, the right hand holds the
# grip and the left hand's palm is against the underside forward of it
# (within 2.5 cm of the line along the underside there), the fore-grip under
# the muzzle, its shots from the muzzle.
#
#   godot --headless --path game --script res://tests/held_launcher_test.gd
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const EmoteClips = preload("res://rendering/emote_clips.gd")
const CharacterLooks = preload("res://ui/character_looks.gd")
const LAUNCHER := "wp_heavy_shoulder_launcher"
const BODIES := ["human_male", "wookiee_male", "sullustan_female", "ithorian_male"]
const SETTLE := 0.6  # s posed before it's measured
const NEAR := 0.025  # m the palm may be off the underside's line

var _model_path := ""
var _anim_set := ""
var _cases: Array = []  # [body, crouched, first person]
var _index := -1
var _soldier: Soldier
var _model: Node3D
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
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	var db := OS.get_user_data_dir().path_join("held_launcher_test.sqlite")
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(db + suffix):
			DirAccess.remove_absolute(db + suffix)
	_check(store.open(db) == OK, "the store opens")
	_check(store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK, "the catalog loads")
	for def: Dictionary in store.get_catalog():
		if str(def.get("id", "")) == LAUNCHER:
			_model_path = str(def.get("model", ""))
			_anim_set = str(def.get("anim_set", ""))
	_check(_model_path != "", "%s is in the catalog with a model (%s)" % [LAUNCHER, _model_path])
	_check(_anim_set == "rifle", "it's held as a rifle, in both hands (anim set %s)" % _anim_set)
	var look := CharacterLooks.starter_look(store, "human", "male",
			{"primary": "launcher", "armor": "unarmored", "sidearm": "pistol"})
	_check(str(look.get("weapon", "")) == _model_path and str(look.get("anim_set", "")) == "rifle",
			"the creator's Starting Gear look holds it as a rifle (%s, %s)" % [look.get("weapon", ""), look.get("anim_set", "")])
	_check_muzzle()
	for body: String in BODIES:
		for crouched: bool in [false, true]:
			for first: bool in [false, true]:
				_cases.append([body, crouched, first])
	_next()


# The model's muzzle: at its front end (the frontmost 3 cm), up by the tube.
func _check_muzzle() -> void:
	var path := "res://imported_assets/" + _model_path
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(ProjectSettings.globalize_path(path), state) != OK:
		_check(false, "no export at " + path)
		return
	var scene := document.generate_scene(state)
	var muzzle := scene.find_child("hp_muzzle", true, false) as Node3D
	var front := -INF
	for node: Node in scene.find_children("*", "MeshInstance3D", true, false):
		var box := (node as MeshInstance3D).get_aabb()
		front = maxf(front, box.end.z)
	_check(muzzle != null, "the model has a muzzle")
	if muzzle != null:
		_check(muzzle.position.z > front - 0.03 and muzzle.position.z > 0.4 and muzzle.position.y > 0.0,
				"the muzzle is at the tube's front end (%s, the model's front %.3f)" % [muzzle.position, front])
	scene.free()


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
		_model = null
	_index += 1
	_time = 0.0
	if _index >= _cases.size():
		print("held_launcher_test: ", "all passed" if _failed == 0 else "%d failed" % _failed)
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
	_soldier.set_anim_set(_anim_set)
	_soldier.set_weapon(_model_path)
	_soldier.first_person = bool(c[2])
	var skeleton := _model.find_child("Skeleton3D", true, false) as Skeleton3D
	_wrist = _attach(skeleton, "lWrist")
	_hold_left = _attach(skeleton, "hold_l")
	_hold_right = _attach(skeleton, "hold_r")


func _process(delta: float) -> bool:
	if _index >= _cases.size() or _soldier == null or _model == null:
		return false
	var c: Array = _cases[_index]
	_time += delta
	_soldier.pose({"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0, "alive": true,
			"reloading": false, "crouched": c[1]}, delta)
	if _time < SETTLE:
		return false
	var what := "%s, %s, %s" % [c[0], "crouched" if c[1] else "standing", "first person" if c[2] else "third person"]
	var aimer = _soldier._aimer
	var muzzle: Node3D = _soldier._muzzle
	if aimer == null or aimer.grip == null or muzzle == null or _soldier._weapon == null:
		_check(false, "%s: no fore-grip or muzzle" % what)
		_next()
		return false
	var grip: Vector3 = aimer.grip
	# Its shots leave the launcher's own muzzle, not the body's fallback.
	_check(_soldier._weapon.is_ancestor_of(muzzle),
			"%s: the muzzle is the launcher's" % what)
	var palm: Vector3
	if _hold_left != null:
		palm = _hold_left.global_position
	else:
		palm = _wrist.global_transform * (aimer.palm_left as Vector3)
	# The palm in the launcher's frame (+Z along the tube from the right hand).
	var local: Vector3 = _hold_right.global_transform.affine_inverse() * palm
	var off_line := Vector2(local.x - grip.x, local.y - grip.y).length()
	_check(off_line < NEAR and local.z > 0.1 and local.z < grip.z + 0.02,
			"%s: left palm %.1f cm off the underside, %.0f cm forward of the grip (fore-grip %.0f cm)" % [
			what, off_line * 100.0, local.z * 100.0, grip.z * 100.0])
	var muzzle_at: Vector3 = _soldier._weapon.transform * muzzle.position
	_check(grip.y < muzzle_at.y and grip.z < muzzle_at.z,
			"%s: the fore-grip %s is under and behind the muzzle %s" % [what, grip, muzzle_at])
	_next()
	return false
