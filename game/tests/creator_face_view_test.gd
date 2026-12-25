# The character creator's View: Face shows the face, whatever's worn: every
# species, both genders, every starting armor weight, and the plain clothes.
# The helmet comes off there (6ecb91b3), and so does what a worn piece carries
# on the head: a Wookiee's chest plates carry their helmet (Kashyyykian Black
# Mountain), a hood and feathers (Hunting) or a headdress (Ceremonial), which
# covered a Wookiee's head in View: Face in 2026.12.24.5.
# In View: Face, from the creator's own camera (stage_camera):
# 1. nothing worn between the camera and the face: the eyes, between them
#    and the forehead (an Ithorian's hammerhead and the head's middle), each
#    seen past every drawn triangle of what's worn, as far as the face's
#    skin, all skinned on the CPU as posed;
# 2. nothing worn rides the head: no drawn triangle of what's worn with all
#    its corners on the head's bones (half their weight or more), as a
#    helmet's or a hood's are;
# 3. nothing worn hides any of the head itself (SwgOcclusion): none of the
#    head's zones (skull, face, sideburns) left out of the body but those
#    the hair leaves out with nothing worn.
# And View: Full Body as it was: the helmet on, and a Wookiee's chest plate
# with what it carries on the head.
#
#   tools/test/run_gd_tests.sh creator_face_view_test
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const CharacterCreatorScreen = preload("res://ui/character_creator_screen.gd")
const CharacterStage = preload("res://rendering/character_stage.gd")
const CharacterLooks = preload("res://ui/character_looks.gd")
const OverheadStack = preload("res://rendering/overhead_stack.gd")
const SwgOcclusion = preload("res://rendering/swg_occlusion.gd")

const SIZE := Vector2i(1920, 1080)
const FOV := 55.0  # main_menu.gd's camera
const HEAD_SHARE := 0.5  # a vertex this much on the head's bones rides the head

var _failures: PackedStringArray = []
var _checked := 0
var _camera: Camera3D
var _stage: CharacterStage
var _screen: CharacterCreatorScreen


func _initialize() -> void:
	_run.call_deferred()


func _check(ok: bool, what: String) -> void:
	_checked += 1
	if not ok:
		_failures.append(what)
		printerr("FAIL: ", what)


func _run() -> void:
	if not ClassDB.class_exists("SwbfoCharacterStore"):
		printerr("FAIL: SwbfoCharacterStore not registered")
		quit(1)
		return
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		printerr("FAIL: missing hud art")
		quit(1)
		return
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	var view := SubViewport.new()
	view.own_world_3d = true
	view.size = SIZE
	root.add_child(view)
	_stage = CharacterStage.new()
	view.add_child(_stage)
	_camera = Camera3D.new()
	_camera.fov = FOV
	view.add_child(_camera)
	var layer := CanvasLayer.new()
	view.add_child(layer)
	_screen = CharacterCreatorScreen.new(art)
	layer.add_child(_screen)
	_screen.open(store, _stage)
	await _frames(2)

	var armors: Array = []
	for o: Dictionary in CharacterLooks.starter_options().get("armor", []):
		armors.append(str(o["id"]))
	_check(armors.size() >= 4, "only %d starting armors: %s" % [armors.size(), armors])
	var species: Array = store.get_species_list()
	_check(species.size() >= 10, "only %d species" % species.size())
	var wookiee_head_pieces := 0
	for idx in species.size():
		var sp := str(species[idx]["id"])
		for gender: String in ["male", "female"]:
			_screen._on_click("phase:0", Vector2.ZERO)
			_screen._on_click("sp:%d" % idx, Vector2.ZERO)
			_screen._on_click("gender:" + gender, Vector2.ZERO)
			_screen._on_click("phase:1", Vector2.ZERO)
			# Nothing worn, in View: Face: the head as whole as it's drawn.
			await _outfit("none")
			await _face(true)
			var bare := _head_zones_hidden()  # (by the hair: a scalp under it)
			await _outfit("gear")
			for armor: String in armors:
				_screen._on_click("gear:armor:" + armor, Vector2.ZERO)
				var what := "%s %s in %s armor" % [sp, gender, armor]
				# View: Full Body as it was: the helmet on, what's carried on
				# the head still there.
				await _face(false)
				var riding := _worn_riding_head()
				if armor != "unarmored" and sp not in ["wookiee", "ithorian"]:
					_check(riding > 0, what + ", View: Full Body: no helmet")
				if sp == "wookiee" and armor != "unarmored":
					wookiee_head_pieces += 1 if riding > 0 else 0
				await _face(true)
				_check_face(what, bare)
			await _outfit("clothes")
			await _face(true)
			_check_face("%s %s in plain clothes" % [sp, gender], bare)
			await _face(false)
	# (The Wookiee's three sets each carry something on the head, both genders:
	# what View: Face takes off, and View: Full Body keeps.)
	_check(wookiee_head_pieces == 6, "View: Full Body: a Wookiee's chest plate carried something on the head %d times of 6"
			% wookiee_head_pieces)
	print("creator_face_view_test: %d checks, %s" % [_checked,
			"all passed" if _failures.is_empty() else "%d failed" % _failures.size()])
	quit(0 if _failures.is_empty() else 1)


func _frames(n: int) -> void:
	for i in n:
		await process_frame


func _outfit(wanted: String) -> void:
	for i in 3:
		if _screen._outfit == wanted:
			break
		_screen._on_click("outfit", Vector2.ZERO)
	await _frames(2)  # (what it replaced freed, posed by its idle)


func _face(on: bool) -> void:
	if _screen.is_face_camera() != on:
		_screen._on_click("cam_toggle", Vector2.ZERO)
	await _frames(2)


# The skeleton's head bones: the head's (OverheadStack.HEAD_BONES) and every
# bone under it.
func _head_bones() -> Dictionary:
	var skeleton: Skeleton3D = _stage._skeleton
	var out := {}
	var head := -1
	for bone_name: String in OverheadStack.HEAD_BONES:
		head = skeleton.find_bone(bone_name)
		if head >= 0:
			break
	if head < 0:
		return out
	for b in skeleton.get_bone_count():
		var at := b
		while at >= 0 and at != head:
			at = skeleton.get_bone_parent(at)
		if at == head:
			out[skeleton.get_bone_name(b)] = true
	return out


# Every drawn triangle of `meshes` as posed now (world): [[a, b, c, rides]],
# rides: all three corners on the head's bones.
func _triangles(meshes: Array) -> Array:
	var head := _head_bones()
	var out: Array = []
	for mi: MeshInstance3D in meshes:
		if mi.mesh == null or mi.skin == null or not mi.is_visible_in_tree():
			continue
		var skeleton := mi.get_node_or_null(mi.skeleton) as Skeleton3D
		if skeleton == null:
			continue
		var poses: Array[Transform3D] = []
		var on_head := PackedByteArray()
		for i in mi.skin.get_bind_count():
			var bind_name := mi.skin.get_bind_name(i)
			var bone := skeleton.find_bone(bind_name) if bind_name != &"" else mi.skin.get_bind_bone(i)
			poses.append(skeleton.global_transform * skeleton.get_bone_global_pose(maxi(bone, 0)) * mi.skin.get_bind_pose(i))
			on_head.append(1 if bone >= 0 and head.has(skeleton.get_bone_name(bone)) else 0)
		for surface in mi.mesh.get_surface_count():
			var material := mi.get_active_material(surface)
			if material is BaseMaterial3D and (material as BaseMaterial3D).albedo_color.a <= 0.01:
				continue  # (a Wookiee's fur under armor: drawn as nothing)
			var arrays := mi.mesh.surface_get_arrays(surface)
			var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX] if arrays[Mesh.ARRAY_INDEX] != null else PackedInt32Array()
			var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES] if arrays[Mesh.ARRAY_BONES] != null else PackedInt32Array()
			var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS] if arrays[Mesh.ARRAY_WEIGHTS] != null \
					else PackedFloat32Array()
			if verts.is_empty() or bones.size() < verts.size() or indices.is_empty():
				continue
			var per := bones.size() / verts.size()
			var at := PackedVector3Array()
			at.resize(verts.size())
			var rides := PackedByteArray()
			rides.resize(verts.size())
			for v in verts.size():
				var p := Vector3.ZERO
				var share := 0.0
				for k in per:
					var w := weights[v * per + k]
					if w > 0.0:
						var bind := bones[v * per + k]
						p += (poses[bind] * verts[v]) * w
						if on_head[bind] == 1:
							share += w
				at[v] = p
				rides[v] = 1 if share >= HEAD_SHARE else 0
			for t in indices.size() / 3:
				var a := indices[3 * t]
				var b := indices[3 * t + 1]
				var c := indices[3 * t + 2]
				if a == b or b == c or a == c:
					continue  # (drawn as nothing)
				out.append([at[a], at[b], at[c], rides[a] == 1 and rides[b] == 1 and rides[c] == 1])
	return out


func _worn_meshes() -> Array:
	if _stage.worn_node == null or not is_instance_valid(_stage.worn_node):
		return []
	return _stage.worn_node.find_children("*", "MeshInstance3D", true, false)


func _worn_riding_head() -> int:
	var n := 0
	for tri: Array in _triangles(_worn_meshes()):
		if tri[3]:
			n += 1
	return n


# The head's zones (CharacterStage.HEAD_ZONES: skull, face, sideburns) the
# body is drawn without (SwgOcclusion: covered by what's worn, or the hair).
func _head_zones_hidden() -> PackedStringArray:
	var out := PackedStringArray()
	for mi: MeshInstance3D in _stage._meshes:
		for zone: String in str(mi.get_meta(SwgOcclusion.SHOWN, "")).split(",", false):
			if CharacterStage.HEAD_ZONES.has(zone) and not out.has(zone):
				out.append(zone)
	return out


func _bone(names: Array) -> Vector3:
	var skeleton: Skeleton3D = _stage._skeleton
	var sum := Vector3.ZERO
	var n := 0
	for bone_name: String in names:
		var b := skeleton.find_bone(bone_name)
		if b >= 0:
			sum += skeleton.global_transform * skeleton.get_bone_global_pose(b).origin
			n += 1
	return sum / n if n > 0 else Vector3(INF, INF, INF)


func _check_face(what: String, bare: PackedStringArray) -> void:
	var shot := _screen.stage_camera(FOV)
	var at := _stage.framing()
	if shot.is_empty() or at.is_empty():
		_check(false, what + ": nothing to frame")
		return
	_camera.position = shot["position"]
	_camera.look_at(shot["target"], Vector3.UP)
	_camera.h_offset = float(shot["h_offset"])
	_camera.v_offset = float(shot["v_offset"])
	# 1. The face seen past what's worn.
	var head: Vector3 = at["head"]
	var points := {"the forehead": head.lerp(Vector3(head.x, float(at["top"]), head.z), 0.5)}
	for bone_name: String in ["rEye", "lEye"]:
		var eye := _bone([bone_name])
		if eye.x != INF:
			points[bone_name] = eye
	if points.has("rEye") and points.has("lEye"):
		points["between the eyes"] = _bone(["rEye", "lEye"])
	else:  # (an Ithorian: no eyes' bones)
		points["the head's middle"] = head
		if _bone(["up_head"]).x != INF:
			points["the hammerhead"] = _bone(["up_head"])
	var worn := _triangles(_worn_meshes())
	var body := _triangles(_stage._meshes)
	for label: String in points:
		var target: Vector3 = points[label]
		var from := _camera.project_ray_origin(_camera.unproject_position(target))
		# (As far as the face's skin: what's inside the head isn't seen.)
		for tri: Array in body:
			var hit: Variant = Geometry3D.segment_intersects_triangle(from, target, tri[0], tri[1], tri[2])
			if hit != null:
				target = hit
		var blocked := 0
		for tri: Array in worn:
			if Geometry3D.segment_intersects_triangle(from, target, tri[0], tri[1], tri[2]) != null:
				blocked += 1
		_check(blocked == 0, "%s, View: Face: %d worn triangles between the camera and %s" % [what, blocked, label])
	# 2. Nothing worn rides the head.
	var riding := 0
	for tri: Array in worn:
		if tri[3]:
			riding += 1
	_check(riding == 0, "%s, View: Face: %d worn triangles on the head" % [what, riding])
	# 3. Nothing worn hides any of the head.
	var hidden := _head_zones_hidden()
	for zone: String in hidden:
		_check(bare.has(zone), "%s, View: Face: the head's %s hidden by what's worn" % [what, zone])
