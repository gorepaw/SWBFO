# The character creator's camera (main_menu.gd, from the screen's
# stage_camera) frames the stage in the open middle between its panels, top
# buttons and Name bar, not the middle of the screen, for every body: Human,
# Wookiee, Sullustan, Ithorian, Twi'lek and Trandoshan, both genders, Height
# 0%, 50% and 100%, on 1920x1080, 1360x768, 2560x1080 and 1024x768 screens.
# 1. View: Face: the eyes as posed now (the idle stance stands a human's
#    0.2 m under the bind pose's eye_height, which it aimed at: his face sat
#    on the Name bar in 2026.12.24.5) in the middle of that space, the head's
#    top and chin in it and the head about half its height, the stage turned
#    or not.
# 2. View: Full Body (step 1, and step 2's starting gear): the head's top
#    and the plinth's foot, front and sides, in that space, the body filling
#    over half its height (a 4:3 screen's narrow middle fits the plinth's width).
# 3. The soles on the plinth's top within 1.2 cm (the idle clips drop the
#    hips further than the legs bend: a human's boots stood 13 cm in it),
#    every one of those bodies and Heights, in the starting gear, plain
#    clothes and nothing; and on Character Select's plinth (character_preview,
#    stood by its Soldier). The soles worked out here on the CPU from the
#    skinned meshes as posed.
# Nothing drawn: the creator's own camera, the stage's skeleton as posed,
# projected (Camera3D.unproject_position) in a SubViewport the screen's size.
#
#   tools/test/run_gd_tests.sh creator_framing_test
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const CharacterCreatorScreen = preload("res://ui/character_creator_screen.gd")
const CharacterStage = preload("res://rendering/character_stage.gd")
const CharacterPreview = preload("res://ui/character_preview.gd")

const SIZES := [Vector2i(1920, 1080), Vector2i(1360, 768), Vector2i(2560, 1080), Vector2i(1024, 768)]
const SPECIES := ["human", "wookiee", "sullustan", "ithorian", "twilek", "trandoshan"]
const HEIGHTS := [0.0, 0.5, 1.0]
const FOV := 55.0  # main_menu.gd's camera

var _failures: PackedStringArray = []
var _checked := 0
var _view: SubViewport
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
	_view = SubViewport.new()
	_view.own_world_3d = true
	_view.size = SIZES[0]
	root.add_child(_view)
	_stage = CharacterStage.new()
	_view.add_child(_stage)
	_camera = Camera3D.new()
	_camera.fov = FOV
	_view.add_child(_camera)
	var layer := CanvasLayer.new()
	_view.add_child(layer)
	_screen = CharacterCreatorScreen.new(art)
	layer.add_child(_screen)
	_screen.open(store, _stage)

	var species: Array = store.get_species_list()
	for sp: String in SPECIES:
		var idx := -1
		for i in species.size():
			if str(species[i]["id"]) == sp:
				idx = i
		if idx < 0:
			_check(false, "no %s in the species list" % sp)
			continue
		for gender: String in ["male", "female"]:
			_screen._on_click("sp:%d" % idx, Vector2.ZERO)
			_screen._on_click("gender:" + gender, Vector2.ZERO)
			if _screen.is_face_camera():
				_screen._on_click("cam_toggle", Vector2.ZERO)
			await _frames(3)  # (posed by its idle, what it replaced freed)
			for size: Vector2i in SIZES:
				await _resize(size)
				for h: float in HEIGHTS:
					_check_body("%s %s, Height %d%%, %dx%d" % [sp, gender, roundi(h * 100), size.x, size.y], h)
			# 3. The soles on the plinth's top, in the starting gear (its
			#    boots), the plain clothes' boots and barefoot (Outfit cycles
			#    the three).
			for outfit in 3:
				for h: float in HEIGHTS:
					_set_height(h)
					_check_soles("%s %s in %s, Height %d%%" % [sp, gender, _screen._outfit, roundi(h * 100)])
				_screen._on_click("outfit", Vector2.ZERO)
				await _frames(2)
			_screen._on_click("cam_toggle", Vector2.ZERO)  # View: Face (the gun put away, the helmet off)
			await _frames(3)
			for size: Vector2i in SIZES:
				await _resize(size)
				for h: float in HEIGHTS:
					for turn: float in [0.0, 1.4]:
						_stage.rotate_by(turn)
						_check_face("%s %s face, Height %d%%, turned %.1f, %dx%d" % [sp, gender, roundi(h * 100),
								turn, size.x, size.y], h)
						_stage.rotate_by(-turn)
			_screen._on_click("cam_toggle", Vector2.ZERO)
	# Step 2, the starting gear, in heavy armor with a launcher: the same.
	_screen._on_click("sp:0", Vector2.ZERO)
	_screen._on_click("phase:1", Vector2.ZERO)
	_screen._on_click("gear:armor:heavy", Vector2.ZERO)
	_screen._on_click("gear:primary:launcher", Vector2.ZERO)
	await _frames(3)
	for size: Vector2i in SIZES:
		await _resize(size)
		_check_body("starting gear, %dx%d" % [size.x, size.y], 0.5)
	_check_soles("human in heavy armor with a launcher")
	await _check_select_plinth(store)
	print("creator_framing_test: %d checks, %s" % [_checked,
			"all passed" if _failures.is_empty() else "%d failed" % _failures.size()])
	quit(0 if _failures.is_empty() else 1)


func _frames(n: int) -> void:
	for i in n:
		await process_frame


func _resize(size: Vector2i) -> void:
	if _view.size != size:
		_view.size = size
		_screen.queue_redraw()
		await _frames(2)  # (painted at its size: stage_rect)


func _set_height(h: float) -> void:
	_screen._sliders["height"] = h
	_screen._apply_to_stage()
	_stage._ground()  # (as the stage's next frame does)


# The lowest point of `body` as drawn now: its skinned meshes (not what's
# held) worked out on the CPU from the skeleton's pose, the feet's vertices
# (those under 0.4 m at rest) only.
static func _posed_low(body: Node3D) -> float:
	var low := INF
	for node: Node in body.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		if mi.mesh == null or not mi.is_visible_in_tree() or mi.skin == null:
			continue
		var skeleton := mi.get_node_or_null(mi.skeleton) as Skeleton3D
		if skeleton == null or mi.get_parent() is BoneAttachment3D:
			continue
		var skin := mi.skin
		var poses: Array[Transform3D] = []
		for i in skin.get_bind_count():
			var bone := skeleton.find_bone(skin.get_bind_name(i)) if skin.get_bind_name(i) != &"" else skin.get_bind_bone(i)
			poses.append(skeleton.global_transform * skeleton.get_bone_global_pose(maxi(bone, 0)) * skin.get_bind_pose(i))
		for surface in mi.mesh.get_surface_count():
			var arrays := mi.mesh.surface_get_arrays(surface)
			var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES] if arrays[Mesh.ARRAY_BONES] != null else PackedInt32Array()
			var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS] if arrays[Mesh.ARRAY_WEIGHTS] != null else PackedFloat32Array()
			if bones.is_empty() or verts.is_empty():
				continue
			var per := bones.size() / verts.size()
			for v in verts.size():
				if verts[v].y > 0.4:
					continue
				var at := Vector3.ZERO
				for k in per:
					var w := weights[v * per + k]
					if w > 0.0:
						at += (poses[bones[v * per + k]] * verts[v]) * w
				low = minf(low, at.y)
	return low


func _check_soles(what: String) -> void:
	var low := _posed_low(_stage.model)
	_check(absf(low) < 0.012, "%s: the soles %.3f m from the plinth's top" % [what, low])


# Character Select's plinth (character_preview.gd): the body stood by its
# Soldier, as in the world (Soldier.Grounder).
func _check_select_plinth(store: Object) -> void:
	var preview := CharacterPreview.new()
	root.add_child(preview)
	preview.set_active(true)
	for sp: String in SPECIES:
		for gender: String in ["male", "female"]:
			for h: float in [0.0, 1.0]:
				for look: Dictionary in [{}, {"worn": "starter"}]:
					preview.show_character({"species": sp, "gender": gender, "appearance": JSON.stringify({"height": h})},
							look)
					await _frames(3)
					var model: Variant = preview.character.get("model")
					if not model is Node3D:
						_check(false, "Character Select: no %s %s" % [sp, gender])
						continue
					var low := _posed_low(model) - CharacterPreview.PLINTH_TOP
					_check(absf(low) < 0.012, "Character Select's %s %s%s, Height %d%%: the soles %.3f m from the plinth's top"
							% [sp, gender, " in starter clothes" if not look.is_empty() else "", roundi(h * 100), low])
	preview.queue_free()


# The creator's camera, where main_menu.gd eases it to.
func _aim() -> Rect2:
	var shot := _screen.stage_camera(FOV)
	if shot.is_empty():
		return Rect2()
	_camera.position = shot["position"]
	_camera.look_at(shot["target"], Vector3.UP)
	_camera.h_offset = float(shot["h_offset"])
	_camera.v_offset = float(shot["v_offset"])
	return _screen.stage_rect()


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


func _check_face(what: String, h: float) -> void:
	_set_height(h)
	var free := _aim()
	var at := _stage.framing()
	if free.size.y < 100.0 or at.is_empty():
		_check(false, what + ": nothing to frame")
		return
	var eyes := _bone(["rEye", "lEye"])
	if eyes.x == INF:
		eyes = _bone(["Head", "up_head"])  # (an Ithorian has no eyes' bones: its hammerhead's middle)
	var head: Vector3 = at["head"]
	var eye_px := _camera.unproject_position(eyes)
	var top_px := _camera.unproject_position(Vector3(head.x, float(at["top"]), head.z))
	var chin_px := _camera.unproject_position(Vector3(head.x, float(at["chin"]), head.z))
	var inner := free.grow_individual(-free.size.x * 0.3, -free.size.y * 0.3, -free.size.x * 0.3, -free.size.y * 0.3)
	_check(inner.has_point(eye_px), "%s: the eyes at %s, not in the middle of the open space %s" % [what, eye_px, free])
	_check(free.has_point(top_px) and free.has_point(chin_px),
			"%s: the head (top %s, chin %s) not all in the open space %s" % [what, top_px, chin_px, free])
	var share := (chin_px.y - top_px.y) / free.size.y
	_check(share > 0.38 and share < 0.62, "%s: the head %.2f of the open space's height" % [what, share])


func _check_body(what: String, h: float) -> void:
	_set_height(h)
	var free := _aim()
	var at := _stage.framing()
	if free.size.y < 100.0 or at.is_empty():
		_check(false, what + ": nothing to frame")
		return
	var head: Vector3 = at["head"]
	var top_px := _camera.unproject_position(Vector3(head.x, float(at["top"]), head.z))
	var foot := -CharacterPreview.PLINTH_TOP
	var edge := CharacterPreview.PLINTH_RADIUS + 0.08
	var plinth: Array[Vector2] = []
	for p: Vector3 in [Vector3(0, foot, edge), Vector3(-edge, foot, 0), Vector3(edge, foot, 0)]:
		plinth.append(_camera.unproject_position(p))
	_check(free.has_point(top_px), "%s: the head's top %s out of the open space %s" % [what, top_px, free])
	for p in plinth:
		_check(free.has_point(p), "%s: the plinth's foot %s out of the open space %s" % [what, p, free])
	var floor_px := _camera.unproject_position(Vector3(0, 0, 0))
	var share := (floor_px.y - top_px.y) / free.size.y
	_check(share > 0.5, "%s: the body only %.2f of the open space's height" % [what, share])
