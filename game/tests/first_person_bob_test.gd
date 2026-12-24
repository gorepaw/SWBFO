# How far the held weapon bobs on screen in first person (bug report 200:
# "tone down gun bobbing up and down running"). A soldier's own body is the
# first-person view model: the camera sits in its head (Soldier.eye) and the
# gun is in its hands, so whatever moves the hands and not the camera moves
# the gun across the view. Each case poses a body walking, running,
# sprinting, strafing or backing up with a weapon raised, the way
# game_session does it: pose, then the camera put at Soldier.view_point (the eyes
# as the skeleton last drew them), then the skeleton's update. It records the
# weapon's tip (its muzzle; a blade 40 cm out from the hand) in the camera's
# frame from the final pose (on skeleton_updated) over two seconds of moving,
# and reports how far the tip swings on a 1080-pixel-high screen at fov 65
# (the report's), up and down and side to side. A case fails if the swing is
# over LIMIT_PX up and down or LIMIT_SIDE_PX sideways. Before the fix a run
# swung the tip 130 to 350 px up and down; after it, 5 px at most.
#
# Third person, it checks that the hips are never drawn below where the
# clip puts them (Soldier's Grounder only lifts a body out of the floor,
# except a B1's crouch), which is what pulled a running body down onto its
# lowest foot every stride.
#
# The animation and the skeleton's modifiers are advanced by hand at a fixed
# 40 frames a second (the report's), so runs repeat exactly.
#
#   godot --headless --path game --script res://tests/first_person_bob_test.gd [-- dump|compare <file>]
#
# "dump" writes every third-person case's final bone poses to <file>;
# "compare" checks them against such a file (a Galaxies melee weapon's
# running cases don't repeat exactly: its clips load in the background).
# BOB_ONLY=<text> in the environment runs only the cases whose names
# contain it.
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const EmoteClips = preload("res://rendering/emote_clips.gd")
const DT := 1.0 / 40.0
const SETTLE := 1.5     # s posed before it's measured
const MEASURE := 2.0    # s measured (five or more run cycles)
const FOV := 65.0
const HEIGHT_PX := 1080.0
const LIMIT_PX := 6.0       # the swing allowed up and down (peak to peak)
const LIMIT_SIDE_PX := 8.0  # and sideways
const BODIES := [
	"species/human_male/human_male.gltf",
	"species/wookiee_male/wookiee_male.gltf",
	"species/twilek_female/twilek_female.gltf",
	"characters/rep_inf_ep3trooper/rep_inf_ep3trooper.gltf",
	"characters/cis_inf_bdroid/cis_inf_bdroid.gltf",
]
# A Galaxies two-handed axe is seen from behind (Soldier.wants_third_person):
# skipped in first person, kept for third person.
const WEAPONS := [
	["weapons/wp_carbine_laser/wp_carbine_laser.gltf", "rifle"],
	["weapons/wp_rifle_dlt20a/wp_rifle_dlt20a.gltf", "rifle"],
	["weapons/wp_pistol_dl44/wp_pistol_dl44.gltf", "pistol"],
	["weapons/wp_heavy_rocket_launcher/wp_heavy_rocket_launcher.gltf", "bazooka"],
	["weapons/bf2/all_weap_inf_lightsabre.gltf", "melee"],
	["weapons/wp_melee_2h_axe/wp_melee_2h_axe.gltf", "melee_2h"],
]
# name, velocity (+X the soldier's right, -Z ahead: yaw 0 faces -Z)
const MOTIONS := [
	["walk", Vector3(0, 0, -3.0)],
	["run", Vector3(0, 0, -7.0)],
	["sprint", Vector3(0, 0, -10.5)],
	["strafe", Vector3(7.0, 0, 0)],
	["back", Vector3(0, 0, 7.0)],
]

var _cases: Array = []  # [body, weapon, anim set, motion, velocity, first person]
var _index := -1
var _soldier: Soldier
var _model: Node3D
var _skeleton: Skeleton3D
var _root_bone := -1
var _tip: Node3D        # on the weapon, where its tip is
var _time := 0.0
var _camera := Transform3D()
var _clip_hips := 0.0   # m the clip puts the hips at this frame (before the modifiers)
var _pulled := 0.0      # m the hips were drawn below that at most
var _ys: PackedFloat64Array = []
var _xs: PackedFloat64Array = []
var _eye_ys: PackedFloat64Array = []
var _failed := 0
var _mode := ""
var _file := ""
var _dump := {}
var _reference := {}
var _poses: Array = []  # this case's final poses (third person)


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() >= 2:
		_mode = args[0]
		_file = args[1]
		if _mode == "compare":
			var text := FileAccess.get_file_as_string(_file)
			_reference = JSON.parse_string(text) if text != "" else {}
	for body: String in BODIES:
		for weapon: Array in WEAPONS:
			for motion: Array in MOTIONS:
				_cases.append([body, weapon[0], weapon[1], motion[0], motion[1], true])
		# Third person: each weapon running and strafing.
		for weapon: Array in WEAPONS:
			for motion: Array in [MOTIONS[1], MOTIONS[3]]:
				_cases.append([body, weapon[0], weapon[1], motion[0], motion[1], false])
	_next()


func _name() -> String:
	var c: Array = _cases[_index]
	return "%s %s %s %s" % [str(c[0]).get_file().get_basename(), str(c[1]).get_file().get_basename(),
			c[3], "1st" if c[5] else "3rd"]


func _next() -> void:
	if _model != null:
		_model.queue_free()
		_model = null
	_soldier = null
	_index += 1
	_time = 0.0
	_pulled = 0.0
	_ys.clear()
	_xs.clear()
	_eye_ys.clear()
	_poses.clear()
	if _index >= _cases.size():
		_finish()
		return
	var c: Array = _cases[_index]
	var only := OS.get_environment("BOB_ONLY")
	if only != "" and not _name().contains(only):
		_next()
		return
	var path := "res://imported_assets/" + str(c[0])
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(ProjectSettings.globalize_path(path), state) != OK:
		print("FAIL  no export at ", path)
		_failed += 1
		_next()
		return
	_model = document.generate_scene(state)
	_model.set_meta(EmoteClips.MODEL_META, path)
	root.add_child(_model)
	_soldier = Soldier.new(_model)
	_soldier.set_anim_set(str(c[2]))
	_soldier.set_weapon(str(c[1]))
	_soldier.first_person = bool(c[5])
	if bool(c[5]) and _soldier.wants_third_person():
		print("skip   %s: seen from behind (a Galaxies melee weapon)" % _name())
		_next()
		return
	_skeleton = _model.find_child("Skeleton3D", true, false) as Skeleton3D
	_root_bone = _skeleton.find_bone("root")
	if _soldier._tree != null:
		_soldier._tree.callback_mode_process = AnimationMixer.ANIMATION_CALLBACK_MODE_PROCESS_MANUAL
	_skeleton.modifier_callback_mode_process = Skeleton3D.MODIFIER_CALLBACK_MODE_PROCESS_MANUAL
	_skeleton.skeleton_updated.connect(_on_updated)
	_tip = null


# Where the weapon's tip is: its muzzle, else 40 cm out along it (a melee
# weapon lies along +Z from the hand).
func _make_tip() -> void:
	var holder: Node3D = _soldier._weapon if _soldier._weapon != null else _soldier._baked_weapon()
	if holder == null:
		return
	_tip = Node3D.new()
	var muzzle := holder.find_child("hp_muzzle", true, false) as Node3D
	if muzzle != null:
		muzzle.add_child(_tip)
	else:
		holder.add_child(_tip)
		_tip.position = Vector3(0, 0, 0.4)


func _attachment_of(node: Node) -> BoneAttachment3D:
	while node != null and not node is BoneAttachment3D:
		node = node.get_parent()
	return node as BoneAttachment3D


func _on_updated() -> void:
	if _soldier == null or _time < SETTLE:
		return
	var c: Array = _cases[_index]
	if not bool(c[5]):
		if _root_bone >= 0:
			_pulled = maxf(_pulled, _clip_hips - _skeleton.get_bone_global_pose(_root_bone).origin.y)
		if _mode != "":
			var pose := []
			for b in _skeleton.get_bone_count():
				var t := _skeleton.get_bone_global_pose(b)
				pose.append([t.origin.x, t.origin.y, t.origin.z, t.basis.x.x, t.basis.y.y, t.basis.z.z, t.basis.x.y])
			_poses.append(pose)
		return
	if _tip == null or not _tip.is_inside_tree():
		return
	var attachment := _attachment_of(_tip)
	if attachment == null:
		return
	var bone := _skeleton.find_bone(attachment.bone_name)
	# The tip from the final pose: the weapon is rigid under its attachment.
	var rel := attachment.global_transform.affine_inverse() * _tip.global_transform
	var tip := _skeleton.global_transform * _skeleton.get_bone_global_pose(bone) * rel
	var local := _camera.affine_inverse() * tip.origin
	if local.z > -0.01:
		return
	var focal := HEIGHT_PX * 0.5 / tan(deg_to_rad(FOV * 0.5))
	_ys.append(focal * local.y / -local.z)
	_xs.append(focal * local.x / -local.z)
	_eye_ys.append(_camera.origin.y)


func _process(_delta: float) -> bool:
	if _soldier == null:
		return false
	var c: Array = _cases[_index]
	if _time >= SETTLE + MEASURE:
		_report()
		_next()
		return false
	_time += DT
	_soldier.pose({"position": Vector3.ZERO, "velocity": c[4], "yaw": 0.0, "pitch": 0.0, "alive": true,
			"reloading": false, "crouched": false}, DT)
	if _tip == null:
		_make_tip()
	# The camera as game_session puts it: at the eyes as last drawn, a little
	# forward, looking along the aim (yaw 0, level: -Z).
	_camera = Transform3D(Basis(), _soldier.view_point(Basis()))
	if _soldier._tree != null:
		_soldier._tree.advance(DT)
	if _root_bone >= 0:
		_clip_hips = _skeleton.get_bone_global_pose(_root_bone).origin.y
	_skeleton.advance(DT)
	return false


static func _span(values: PackedFloat64Array) -> float:
	if values.is_empty():
		return 0.0
	var lo := INF
	var hi := -INF
	for v in values:
		lo = minf(lo, v)
		hi = maxf(hi, v)
	return hi - lo


func _report() -> void:
	var c: Array = _cases[_index]
	if not bool(c[5]):
		var ok := _pulled < 0.001
		print("%s  %-58s hips drawn at most %.1f cm below the clip's" % [
				"ok   " if ok else "FAIL ", _name(), maxf(0.0, _pulled) * 100.0])
		if not ok:
			_failed += 1
		if _mode == "dump":
			_dump[_name()] = _poses.duplicate()
		elif _mode == "compare":
			var ref: Array = _reference.get(_name(), [])
			var worst := 0.0
			for f in mini(ref.size(), _poses.size()):
				for b in mini((ref[f] as Array).size(), (_poses[f] as Array).size()):
					for k in 7:
						worst = maxf(worst, absf(float(ref[f][b][k]) - float(_poses[f][b][k])))
			var same := not ref.is_empty() and ref.size() == _poses.size() and worst < 1e-4
			print("%s  %s: third-person pose differs by at most %.4f" % ["ok   " if same else "FAIL ", _name(), worst])
			if not same:
				_failed += 1
		return
	var up := _span(_ys)
	var side := _span(_xs)
	var ok := not _ys.is_empty() and up <= LIMIT_PX and side <= LIMIT_SIDE_PX
	print("%s  %-58s tip swings %5.1f px up/down, %5.1f px sideways; eyes bob %4.1f cm" % [
			"ok   " if ok else "FAIL ", _name(), up, side, _span(_eye_ys) * 100.0])
	if not ok:
		_failed += 1


func _finish() -> void:
	if _mode == "dump":
		var file := FileAccess.open(_file, FileAccess.WRITE)
		file.store_string(JSON.stringify(_dump))
		file.close()
		print("dumped %d third-person cases to %s" % [_dump.size(), _file])
	print("first_person_bob_test: ", "all passed" if _failed == 0 else "%d failed" % _failed)
	quit(1 if _failed > 0 else 0)
