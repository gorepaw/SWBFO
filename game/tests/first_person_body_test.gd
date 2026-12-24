# Our own body doesn't fill the view in first person (bug report 268: "when
# wookie wears his hevy armor 1st person gets a little clippy"). First person
# draws our own body with the camera in its head (Soldier.view_point); the
# head (and a helmet, hair) is shrunk away, the rest is drawn. Each case is a
# species' body, at a height, in an armor set (a Wookiee's or an Ithorian's
# own sets, docs/ARMOR.md; the heavy sets on the others), an E-11 raised,
# posed in first person looking level, 45 degrees down and as far down as
# first person lets you (game_session: 1.38 rad). The body's skin and worn
# pieces, all but the arms and hands (triangles skinned mostly to the arm
# bones: the view model, meant to be seen), are posed on the CPU and laid
# on a 64 x 36 grid of the 1920 x 1080 view at fov 65 (the report's). A case
# fails if any of them is drawn nearer the eye than NEAR in view, or covers
# over COVER_LIMIT of the view nearer than CLOSE.
#
# Before the fix, the camera sat at the head's joint (the foot of the skull)
# plus 12 cm along the look, so looking down put it 12 cm under the joint, in
# the throat: a tall male Wookiee's Kashyyykian Hunting chest plate covered
# 32% of the view from 3.6 cm, and 5% at 60 degrees down. After it, the eyes
# sit their own height over the joint and turn with the look (the plate's
# shoulder still showed in the corner from 1.3 cm, 0.5% of the view, until
# the head leaned out over the chest looking down: Aimer.look_down_lean).
#
# It also checks the gun sits in the view as it did: the arms are carried up
# with the camera, so the muzzle, seen from the camera, is where it was with
# the camera at the joint's height (Aimer.eye_rise and look_down_lean 0),
# within 2 mm.
#
#   godot --headless --path game --script res://tests/first_person_body_test.gd
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const PlayerAppearance = preload("res://rendering/player_appearance.gd")
const SETTLE := 0.8
const FOV := 65.0
const ASPECT := 16.0 / 9.0
const GW := 64
const GH := 36
const NEAR := 0.1          # m: nothing of the body (but arms) in view this near the eye
const CLOSE := 0.3         # m
const COVER_LIMIT := 2.0   # % of the view the body (but arms) may cover nearer than CLOSE
const LOWEST := -1.38      # rad: as far down as first person looks (game_session)
const MUZZLE_LIMIT := 0.002
const WEAPON := "weapons/wp_rifle_e11/wp_rifle_e11.gltf"
const ARM_BONES := ["Clav", "Arm", "Ulna", "Wrist", "Index", "Ring", "Thumb", "Pinky", "Middle", "hold_"]
const WOOKIEE_SETS := ["kashyyykian_ceremonial", "kashyyykian_black_mountain", "kashyyykian_hunting"]
const ITHORIAN_SETS := ["ithorian_sentinel", "ithorian_guardian", "ithorian_defender"]
const HEAVY_SETS := ["composite", "mandalorian", "marauder_warlord", "rebel_assault", "shocktrooper"]
const PIECES := ["helmet", "chest", "bicep_l", "bicep_r", "bracer_l", "bracer_r", "belt", "leggings", "gloves"]

var _cases: Array = []  # [species, gender, height 0..1, armor set ("" none), pitch, eye rise off]
var _index := -1
var _character: Dictionary
var _soldier: Soldier
var _model: Node3D
var _skeleton: Skeleton3D
var _time := 0.0
var _waiting := false
var _failed := 0
var _muzzles := {}  # case without its pitch and rise -> the muzzle in the camera's frame


func _initialize() -> void:
	var bodies: Array = []
	for g: String in ["male", "female"]:
		for set_name: String in [""] + WOOKIEE_SETS:
			bodies.append(["wookiee", g, 1.0, set_name])
		bodies.append(["wookiee", g, 0.0, "kashyyykian_hunting"])
		for set_name: String in ITHORIAN_SETS:
			bodies.append(["ithorian", g, 1.0, set_name])
		for set_name: String in HEAVY_SETS:
			bodies.append(["human", g, 1.0, set_name])
	for sp: Array in [["trandoshan", "male"], ["twilek", "female"], ["zabrak", "male"], ["bothan", "male"],
			["rodian", "male"], ["moncal", "male"], ["sullustan", "female"]]:
		for set_name: String in ["composite", "marauder_warlord"]:
			bodies.append([sp[0], sp[1], 1.0, set_name])
	for body: Array in bodies:
		for pitch: float in [0.0, -PI / 4.0, LOWEST]:
			_cases.append(body + [pitch, false])
	# The gun in the view, with the camera at the joint's height as before.
	for body: Array in [["wookiee", "male", 1.0, "kashyyykian_hunting"], ["human", "male", 1.0, "composite"],
			["ithorian", "female", 1.0, "ithorian_defender"]]:
		for pitch: float in [0.0, LOWEST]:
			_cases.append(body + [pitch, true])
	_next()


func _check(ok: bool, what: String) -> void:
	print("%s  %s" % ["ok   " if ok else "FAIL ", what])
	if not ok:
		_failed += 1


func _worn(species: String, gender: String, set_name: String) -> String:
	if set_name == "":
		return ""
	var g := "f" if gender == "female" else "m"
	var paths := PackedStringArray()
	for piece: String in PIECES:
		var rel := "armor/%s/%s_%s.gltf" % [set_name, piece, g]
		if FileAccess.file_exists("res://imported_assets/" + rel):
			paths.append(rel)
	return ",".join(paths)


func _name(c: Array) -> String:
	return "%s %s h%.1f %s, %d deg%s" % [c[0], c[1], c[2], c[3] if str(c[3]) != "" else "bare",
			roundi(rad_to_deg(float(c[4]))), " (camera at the joint's height)" if c[5] else ""]


func _next() -> void:
	if _model != null:
		_model.queue_free()
		_model = null
	_index += 1
	_time = 0.0
	if _index >= _cases.size():
		_check(_cases.size() > 0, "%d cases" % _cases.size())
		print("first_person_body_test: ", "all passed" if _failed == 0 else "%d failed" % _failed)
		quit(1 if _failed > 0 else 0)
		return
	var c: Array = _cases[_index]
	_character = PlayerAppearance.load_character(c[0], c[1], JSON.stringify({"height": c[2]}))
	if _character.is_empty():
		_check(false, _name(c) + ": no body")
		_next()
		return
	_model = _character["model"]
	root.add_child(_model)
	_soldier = _character["soldier"]
	_soldier.set_anim_set("rifle")
	_soldier.set_weapon(WEAPON)
	var worn := _worn(c[0], c[1], c[3])
	if str(c[3]) != "" and worn == "":
		_check(false, _name(c) + ": no pieces of the set exported")
	PlayerAppearance.set_worn_models(_character, worn)
	PlayerAppearance.set_first_person(_character, true)
	if c[5]:  # (the camera where it was before bug report 268: at the joint's height)
		_soldier._aimer.eye_rise = 0.0
		_soldier._aimer.look_down_lean = 0.0
	_skeleton = _model.find_child("Skeleton3D", true, false) as Skeleton3D
	_waiting = true
	if not _skeleton.skeleton_updated.is_connected(_measure):
		_skeleton.skeleton_updated.connect(_measure)


func _process(delta: float) -> bool:
	if _soldier == null or _model == null:
		return false
	_time += delta
	_soldier.pose({"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": float(_cases[_index][4]),
			"alive": true, "reloading": false, "crouched": false}, delta)
	return false


func _is_arm(bone: int) -> bool:
	var bone_name := _skeleton.get_bone_name(bone)
	for part: String in ARM_BONES:
		if bone_name.contains(part):
			return true
	return false


func _measure() -> void:
	if not _waiting or _time < SETTLE:
		return
	_waiting = false
	var c: Array = _cases[_index]
	# The camera as game_session puts it (yaw 0 looks along -Z).
	var look := Basis(Vector3.RIGHT, float(c[4]))
	var camera := Transform3D(look, _soldier.view_point(look))
	var to_camera := camera.affine_inverse()
	var weapon: Node3D = _soldier._weapon
	# The gun in the view: the same with the camera at the eyes as at the joint's height.
	if weapon != null and _soldier._muzzle != null:
		var key := "%s %s %.1f %s %.2f" % [c[0], c[1], c[2], c[3], c[4]]
		var muzzle := to_camera * _soldier._muzzle.global_position
		if c[5]:
			if _muzzles.has(key):
				var moved: float = (muzzle - (_muzzles[key] as Vector3)).length()
				_check(moved <= MUZZLE_LIMIT, "%s: the muzzle sits %.1f mm from where it does from the eyes" % [
						_name(c), moved * 1000.0])
			else:
				_check(false, _name(c) + ": no case from the eyes to compare with")
			_next.call_deferred()
			return
		_muzzles[key] = muzzle
	var tris: Array = []  # [a, b, c, mesh] in the camera's frame
	for node: Node in _model.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		if mi.mesh == null or mi.skin == null or not mi.is_visible_in_tree() \
				or (weapon != null and weapon.is_ancestor_of(mi)) \
				or mi.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY:
			continue
		_gather(mi, to_camera, tris)
	var res := _coverage(tris)
	var what := "%s: eyes %.2f m up, %.1f%% of the view within %.1f m (%s), nearest %.3f m" % [
			_name(c), camera.origin.y, res[0], CLOSE, ", ".join((res[2] as Dictionary).keys()), res[1]]
	_check(float(res[1]) >= NEAR and float(res[0]) <= COVER_LIMIT, what)
	_next.call_deferred()


# A skinned mesh's triangles as posed (on the CPU), in the camera's frame;
# only those near the eye, and not the arms' or hands'.
func _gather(mi: MeshInstance3D, to_camera: Transform3D, into: Array) -> void:
	var binds: Array[int] = []
	for i in mi.skin.get_bind_count():
		var bind_name := mi.skin.get_bind_name(i)
		binds.append(_skeleton.find_bone(bind_name) if bind_name != "" else mi.skin.get_bind_bone(i))
	var to_view := to_camera * _skeleton.global_transform
	var poses: Array[Transform3D] = []
	var arm: Array[bool] = []
	for i in binds.size():
		if binds[i] < 0:  # (a bone this body hasn't: as the piece was made)
			poses.append(to_view)
			arm.append(false)
			continue
		poses.append(to_view * _skeleton.get_bone_global_pose(binds[i]) * mi.skin.get_bind_pose(i))
		arm.append(_is_arm(binds[i]))
	for surface in mi.mesh.get_surface_count():
		var material := mi.get_active_material(surface)
		if material != null and material == PlayerAppearance._invisible():
			continue  # (a Wookiee's fur under its armor)
		var arrays := mi.mesh.surface_get_arrays(surface)
		if arrays[Mesh.ARRAY_BONES] == null or arrays[Mesh.ARRAY_WEIGHTS] == null:
			continue
		var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
		var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
		var per := bones.size() / vertices.size()
		var posed := PackedVector3Array()
		posed.resize(vertices.size())
		var near := PackedByteArray()
		near.resize(vertices.size())
		var on_arm := PackedByteArray()
		on_arm.resize(vertices.size())
		for v in vertices.size():
			var p := Vector3.ZERO
			var arm_weight := 0.0
			for k in per:
				var w := weights[v * per + k]
				if w <= 0.0:
					continue
				var bind := bones[v * per + k]
				p += w * (poses[bind] * vertices[v])
				if arm[bind]:
					arm_weight += w
			posed[v] = p
			near[v] = 1 if p.length() < CLOSE * 1.5 else 0
			on_arm[v] = 1 if arm_weight > 0.5 else 0
		var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX] if arrays[Mesh.ARRAY_INDEX] != null else PackedInt32Array()
		var count := indices.size() if not indices.is_empty() else vertices.size()
		for t in range(0, count - 2, 3):
			var a := indices[t] if not indices.is_empty() else t
			var b := indices[t + 1] if not indices.is_empty() else t + 1
			var d := indices[t + 2] if not indices.is_empty() else t + 2
			if near[a] + near[b] + near[d] == 0 or on_arm[a] + on_arm[b] + on_arm[d] >= 2:
				continue
			into.append([posed[a], posed[b], posed[d], str(mi.name)])


# [% of the view covered nearer than CLOSE, the nearest distance drawn in
# view, {mesh: true} for those covering it].
static func _coverage(tris: Array) -> Array:
	var ty := tan(deg_to_rad(FOV) * 0.5)
	var tx := ty * ASPECT
	var cells := {}
	var nearest := INF
	var by := {}
	for tri: Array in tris:
		var pts: Array[Vector2] = []
		var depth := INF
		var behind := 0
		for i in 3:
			var q: Vector3 = tri[i]
			if -q.z < 0.01:
				behind += 1
				continue
			depth = minf(depth, -q.z)
			pts.append(Vector2(q.x / -q.z / tx, q.y / -q.z / ty))
		if behind == 3 or depth > CLOSE:
			continue
		if behind > 0:
			# Through the eye's plane: it's drawn from right in front of the
			# eye if the part ahead of it is in view.
			for s: Vector2 in pts:
				if absf(s.x) <= 1.0 and absf(s.y) <= 1.0:
					nearest = 0.0
					by[tri[3]] = true
			continue
		var lo := pts[0].min(pts[1]).min(pts[2])
		var hi := pts[0].max(pts[1]).max(pts[2])
		if hi.x < -1 or lo.x > 1 or hi.y < -1 or lo.y > 1:
			continue
		var x0 := clampi(int(floor((lo.x + 1) * 0.5 * GW)), 0, GW - 1)
		var x1 := clampi(int(floor((hi.x + 1) * 0.5 * GW)), 0, GW - 1)
		var y0 := clampi(int(floor((lo.y + 1) * 0.5 * GH)), 0, GH - 1)
		var y1 := clampi(int(floor((hi.y + 1) * 0.5 * GH)), 0, GH - 1)
		for x in range(x0, x1 + 1):
			for y in range(y0, y1 + 1):
				var s := Vector2((x + 0.5) / GW * 2 - 1, (y + 0.5) / GH * 2 - 1)
				if Geometry2D.point_is_inside_triangle(s, pts[0], pts[1], pts[2]):
					nearest = minf(nearest, depth)
					if not cells.has(x * 100 + y):
						cells[x * 100 + y] = true
						by[tri[3]] = true
	return [100.0 * cells.size() / (GW * GH), nearest, by]
