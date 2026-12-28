# Every body a player can wear whole (a bodysuit: game/items/swg_catalog.ini's
# Kind = bodysuit, Battlefront's soldiers, heroes and droids, a droideka, an
# astromech, a Wookiee, a wampa, Ewoks, Jawas) is seen from its own head in
# first person, and its own body doesn't block the view (bug report 333,
# 2026-12-27, as a droideka: "first person is a little messed up for
# droidekas"; its head shell filled the view from right behind it). Each
# body, an E-11 in hand, is posed in first person looking level and 45
# degrees down; the camera goes where game_session puts it
# (Soldier.view_point). Its body, all but its arms, hands and guns (the view
# model, meant to be seen), is posed on the CPU and laid on a 64 x 36 grid of
# the view at fov 65 (the report's): a body fails if it covers over
# COVER_LIMIT of the view nearer than CLOSE, or anything of it is drawn
# nearer than NEAR. The camera must also be in the head: inside the head's
# drawn bounds (its triangles skinned mostly to the head bone, as the head
# stands, unshrunk; else to the nearest bone up from it that has some) give
# or take HEAD_MARGIN. Only triangles facing the camera count (or of a
# material drawn from both sides): from inside a closed shell (a B2's chest,
# which its head is skinned to) nothing of it is drawn.
#
# Each body is also posed in third person, standing: its head must sit on
# top of it, the top of the head's drawn bounds within TOP_MARGIN of the
# top of the whole body's (arms left out), and its joint 5 cm or more above
# its chest's.
# General Grievous's head was drawn sunk 0.5 m in his chest (he played the
# human clips as they are, a human head's short step from its neck taken
# from his chest: he has no neck); he plays his own bank's clips now, and
# the human ones retargeted onto his bones (bf2tool export-character), and
# his clips, his gun in his right front hand and his own melee file are
# checked too.
#
# A droideka curled into its ball (rolling) is seen from behind: it asks for
# third person (Soldier.wants_third_person) until it unfolds.
#
#   godot --headless --path game --script res://tests/first_person_bodysuit_test.gd
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const PlayerAppearance = preload("res://rendering/player_appearance.gd")
const CATALOG := "res://items/swg_catalog.ini"
const SETTLE := 0.8
const FOV := 65.0
const ASPECT := 16.0 / 9.0
const GW := 64
const GH := 36
const NEAR := 0.1          # m: nothing of the body (but arms) in view this near the eye
const CLOSE := 0.5         # m
const COVER_LIMIT := 3.0   # % of the view the body (but arms) may cover nearer than CLOSE
const HEAD_MARGIN := 0.15  # m (the camera sits Soldier.FIRST_PERSON_FORWARD, 12 cm, ahead of the eyes)
const WEAPON := "weapons/wp_rifle_e11/wp_rifle_e11.gltf"
const DROIDEKA := "characters/cis_inf_droideka/cis_inf_droideka.gltf"
const TOP_MARGIN := 0.25    # m the head's top may be under the body's
const GRIEVOUS := "characters/cis_inf_generalgrevious/cis_inf_generalgrevious.gltf"
# Bones whose skin is the view model: arms, hands, a droid's claws, a
# droideka's arm guns (lower case, contained in the bone's name).
const ARM_BONES := ["clav", "arm", "ulna", "wrist", "index", "ring", "thumb", "pinky", "middle", "knuckle",
		"hold_", "gun", "shock", "shoulder"]

var _cases: Array = []  # [model path, pitch, rolling, third person]
var _index := -1
var _character: Dictionary
var _soldier: Soldier
var _model: Node3D
var _skeleton: Skeleton3D
var _time := 0.0
var _waiting := false
var _failed := 0


func _initialize() -> void:
	Engine.time_scale = 2.0  # (SETTLE is the game's time: half as long to wait)
	var models: Array[String] = []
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
			if not models.has(path):
				models.append(path)
	_check(models.has(DROIDEKA), "%d bodysuits, the droideka's among them" % models.size())
	for path: String in models:
		if not FileAccess.file_exists("res://imported_assets/" + path):
			continue  # (not exported here)
		for pitch: float in [0.0, -PI / 4.0]:
			_cases.append([path, pitch, false, false])
		_cases.append([path, 0.0, false, true])
	_check(models.has(GRIEVOUS), "General Grievous is a bodysuit")
	_cases.append([DROIDEKA, 0.0, true, false])
	_next()


func _check(ok: bool, what: String) -> void:
	print("%s  %s" % ["ok   " if ok else "FAIL ", what])
	if not ok:
		_failed += 1


func _name(c: Array) -> String:
	return "%s, %d deg%s%s" % [str(c[0]).get_file().get_basename(), roundi(rad_to_deg(float(c[1]))),
			", rolling" if c[2] else "", ", third person" if c[3] else ""]


func _next() -> void:
	_index += 1
	_time = 0.0
	# The same body looking elsewhere: posed again, not loaded again.
	if _model != null and _index < _cases.size() and _cases[_index][0] == _cases[_index - 1][0] \
			and _cases[_index][2] == _cases[_index - 1][2] and _cases[_index][3] == _cases[_index - 1][3]:
		_waiting = true
		return
	if _model != null:
		_model.queue_free()
		_model = null
	if _index >= _cases.size():
		_check(_cases.size() > 2, "%d cases" % _cases.size())
		print("first_person_bodysuit_test: ", "all passed" if _failed == 0 else "%d failed" % _failed)
		quit(1 if _failed > 0 else 0)
		return
	var c: Array = _cases[_index]
	_character = PlayerAppearance.load_character("human", "male", "", "", c[0])
	if _character.is_empty() or _character.get("soldier") == null:
		_check(false, _name(c) + ": no body")
		_next()
		return
	_model = _character["model"]
	root.add_child(_model)
	_soldier = _character["soldier"]
	_soldier.set_anim_set("rifle")
	_soldier.set_weapon(WEAPON)
	PlayerAppearance.set_first_person(_character, not c[3])
	_skeleton = _model.find_child("Skeleton3D", true, false) as Skeleton3D
	_waiting = true
	if not _skeleton.skeleton_updated.is_connected(_measure):
		_skeleton.skeleton_updated.connect(_measure)


func _process(delta: float) -> bool:
	if _soldier == null or _model == null:
		return false
	_time += delta
	var c: Array = _cases[_index]
	var velocity := Vector3(0.0, 0.0, -6.0) if c[2] else Vector3.ZERO
	_soldier.pose({"position": Vector3.ZERO, "velocity": velocity, "yaw": 0.0, "pitch": float(c[1]),
			"alive": true, "reloading": false, "crouched": false}, delta)
	return false


func _is_arm(bone: int) -> bool:
	var bone_name := _skeleton.get_bone_name(bone).to_lower()
	for part: String in ARM_BONES:
		if bone_name.contains(part):
			return true
	return false


func _head_bone() -> int:
	for bone_name: String in ["Head", "am_head"]:
		var bone := _skeleton.find_bone(bone_name)
		if bone >= 0:
			return bone
	return -1


func _measure() -> void:
	if not _waiting or _time < SETTLE:
		return
	_waiting = false
	var c: Array = _cases[_index]
	if c[2]:
		_check(_soldier.wants_third_person(), _name(c) + ": seen from behind while it rolls")
		_next.call_deferred()
		return
	if c[3]:
		_third_person(c)
		_next.call_deferred()
		return
	var look := Basis(Vector3.RIGHT, float(c[1]))
	var camera := Transform3D(look, _soldier.view_point(look))
	var to_camera := camera.affine_inverse()
	var tris: Array = []
	var boxes := {}
	for node: Node in _model.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		if mi.mesh == null or mi.skin == null or not mi.is_visible_in_tree() \
				or mi.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY:
			continue
		_gather(mi, to_camera, tris, boxes)
	var res := _coverage(tris)
	var what := "%s: eyes %.2f m up, %.1f%% of the view within %.1f m (%s), nearest %.3f m" % [
			_name(c), camera.origin.y, res[0], CLOSE, ", ".join((res[2] as Dictionary).keys()), res[1]]
	_check(float(res[1]) >= NEAR and float(res[0]) <= COVER_LIMIT, what)
	if float(c[1]) == 0.0:
		# The head's drawn bounds: its bone's skin, else the nearest bone up
		# from it that has some (a Gamorrean's head is skinned to its neck,
		# a B2's to its chest).
		var bone := _head_bone()
		while bone >= 0 and not boxes.has(bone):
			bone = _skeleton.get_bone_parent(bone)
		var eye := camera.origin
		var inside: bool = bone >= 0 and (boxes[bone] as AABB).grow(HEAD_MARGIN).has_point(eye)
		_check(inside, "%s: the camera %s is in the head (%s: %s)" % [_name(c), eye,
				_skeleton.get_bone_name(bone) if bone >= 0 else "none", boxes[bone] if bone >= 0 else "none found"])
	_next.call_deferred()


# Standing, seen from outside: the head on top of the body, its joint above
# its chest's (General Grievous's, played on the human clips, was in his
# chest). And for Grievous, what his own clips give him.
func _third_person(c: Array) -> void:
	var boxes := {}
	for node: Node in _model.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		if mi.mesh == null or mi.skin == null or not mi.is_visible_in_tree() \
				or mi.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY:
			continue
		_gather(mi, Transform3D(), [], boxes)
	var head := _head_bone()
	var bone := head
	while bone >= 0 and not boxes.has(bone):
		bone = _skeleton.get_bone_parent(bone)
	var top := -INF
	for b: int in boxes:
		if not _is_arm(b):
			top = maxf(top, (boxes[b] as AABB).end.y)
	if head < 0 or bone < 0:
		_check(false, "%s: a head drawn (none found)" % _name(c))
		return
	var head_top := (boxes[bone] as AABB).end.y
	_check(head_top >= top - TOP_MARGIN, "%s: the head's top %.2f m up, the body's %.2f m (%s)" % [
			_name(c), head_top, top, _skeleton.get_bone_name(bone)])
	# (Its chest: past a neck, which may be short: a Jawa's head sits 4 cm over its.)
	var chest := _skeleton.get_bone_parent(head)
	while chest >= 0 and _skeleton.get_bone_name(chest).to_lower().contains("neck"):
		chest = _skeleton.get_bone_parent(chest)
	if chest >= 0:
		var head_at := _skeleton.get_bone_global_pose(head).origin
		var chest_at := _skeleton.get_bone_global_pose(chest).origin
		_check(head_at.y > chest_at.y + 0.05, "%s: the head's joint %.2f m up, over its %s's %.2f m" % [
				_name(c), head_at.y, _skeleton.get_bone_name(chest), chest_at.y])
	if c[0] != GRIEVOUS:
		return
	for clip: String in [Soldier.IDLE, Soldier.RUN, Soldier.RUN_BACK, Soldier.CROUCH_IDLE, Soldier.CROUCH_WALK,
			Soldier.SHOOT, Soldier.RELOAD, Soldier.ROLL, Soldier.DEATHS[0], Soldier.DEATHS[1],
			"human_rifle_jump", "human_rifle_fall", "human_rifle_landsoft", "all_b_loc_jog"]:
		_check(_soldier.has_clip(clip), "%s: has %s" % [_name(c), clip])
	for bone_name: String in ["hold_r", "rArm", "rWrist", "lWrist", "spine1", "spine3", "Head"]:
		_check(_skeleton.find_bone(bone_name) >= 0, "%s: has its %s" % [_name(c), bone_name])
	var wrist := _skeleton.find_bone("rWrist")
	if wrist >= 0:
		var hand := _skeleton.global_transform * _skeleton.get_bone_global_pose(wrist).origin
		var muzzle := _soldier.muzzle()
		_check(muzzle.distance_to(hand) < 0.8, "%s: the E-11's muzzle %s by his right front hand %s" % [
				_name(c), muzzle, hand])
	var melee := "res://imported_assets/" + GRIEVOUS.trim_suffix(".gltf") + "_melee.gltf"
	_check(FileAccess.file_exists(melee), "%s: his own melee file" % _name(c))


# A skinned mesh's triangles as posed (on the CPU), in the camera's frame:
# only those near the eye, facing it (or of a material drawn from both
# sides), and not the arms' or hands'. `boxes` (bone -> AABB, world space)
# grows by the vertices skinned mostly to each bone, posed with the bones
# unshrunk.
func _gather(mi: MeshInstance3D, to_camera: Transform3D, into: Array, boxes: Dictionary) -> void:
	var binds: Array[int] = []
	for i in mi.skin.get_bind_count():
		var bind_name := mi.skin.get_bind_name(i)
		binds.append(_skeleton.find_bone(bind_name) if bind_name != "" else mi.skin.get_bind_bone(i))
	var to_view := to_camera * _skeleton.global_transform
	var poses: Array[Transform3D] = []
	var standing: Array[Transform3D] = []  # (world space, unshrunk)
	var arm: Array[bool] = []
	for i in binds.size():
		if binds[i] < 0:
			poses.append(to_view)
			standing.append(_skeleton.global_transform)
			arm.append(false)
			continue
		var pose := _skeleton.get_bone_global_pose(binds[i])
		poses.append(to_view * pose * mi.skin.get_bind_pose(i))
		pose.basis = pose.basis.orthonormalized()
		standing.append(_skeleton.global_transform * pose * mi.skin.get_bind_pose(i))
		arm.append(_is_arm(binds[i]))
	for surface in mi.mesh.get_surface_count():
		var material := mi.get_active_material(surface)
		if material != null and material == PlayerAppearance._invisible():
			continue
		var both_sides := material is BaseMaterial3D and (material as BaseMaterial3D).cull_mode == BaseMaterial3D.CULL_DISABLED
		var arrays := mi.mesh.surface_get_arrays(surface)
		if arrays[Mesh.ARRAY_BONES] == null or arrays[Mesh.ARRAY_WEIGHTS] == null:
			continue
		var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL] if arrays[Mesh.ARRAY_NORMAL] != null else PackedVector3Array()
		var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
		var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
		var per := bones.size() / vertices.size()
		var posed := PackedVector3Array()
		posed.resize(vertices.size())
		var turned := PackedVector3Array()
		turned.resize(vertices.size())
		var near := PackedByteArray()
		near.resize(vertices.size())
		var on_arm := PackedByteArray()
		on_arm.resize(vertices.size())
		for v in vertices.size():
			var p := Vector3.ZERO
			var n := Vector3.ZERO
			var arm_weight := 0.0
			var best := 0
			for k in per:
				var w := weights[v * per + k]
				if w > weights[v * per + best]:
					best = k
				if w <= 0.0:
					continue
				var bind := bones[v * per + k]
				p += w * (poses[bind] * vertices[v])
				if not normals.is_empty():
					n += w * (poses[bind].basis * normals[v])
				if arm[bind]:
					arm_weight += w
			posed[v] = p
			turned[v] = n
			near[v] = 1 if p.length() < CLOSE * 1.5 else 0
			on_arm[v] = 1 if arm_weight > 0.5 else 0
			var top := bones[v * per + best]
			if top < binds.size() and binds[top] >= 0:
				var at := standing[top] * vertices[v]
				boxes[binds[top]] = (boxes[binds[top]] as AABB).expand(at) if boxes.has(binds[top]) else AABB(at, Vector3.ZERO)
		var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX] if arrays[Mesh.ARRAY_INDEX] != null else PackedInt32Array()
		var count := indices.size() if not indices.is_empty() else vertices.size()
		for t in range(0, count - 2, 3):
			var a := indices[t] if not indices.is_empty() else t
			var b := indices[t + 1] if not indices.is_empty() else t + 1
			var d := indices[t + 2] if not indices.is_empty() else t + 2
			if near[a] + near[b] + near[d] == 0 or on_arm[a] + on_arm[b] + on_arm[d] >= 2:
				continue
			# Facing the camera (at the origin): a closed shell the camera
			# is inside isn't drawn (back faces culled).
			if not both_sides and not normals.is_empty():
				var middle := (posed[a] + posed[b] + posed[d]) / 3.0
				if (turned[a] + turned[b] + turned[d]).dot(-middle) <= 0.0:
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
