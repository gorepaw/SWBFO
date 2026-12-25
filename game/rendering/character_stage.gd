# 3D turntable stage for the Character Creator: loads any exported species
# glTF, attaches hair glTFs to its Skeleton3D, drives blend shapes, height
# scaling, and SwgColors.apply_custom(), and plays the idle animation.
class_name CharacterStage
extends Node3D

const SPECIES_DIR := "res://imported_assets/species"
const SwgOcclusion = preload("res://rendering/swg_occlusion.gd")
const Soldier = preload("res://rendering/soldier.gd")
const OverheadStack = preload("res://rendering/overhead_stack.gd")
const FRAMING_MEASURE_MS := 250  # framing()'s drawn top measured again this often
const SOLE_REACH := 0.03  # m: a mesh's vertices this near its lowest at rest are its soles (_sole_vertices)
const SOLE_POINTS := 40  # the most of them followed every frame, a surface (_lowest_sole)
const HEAD_ZONES := ["skull", "face", "sideburn_l", "sideburn_r"]  # SwgOcclusion's zones of the head (_bare_head)
const HEAD_RIDE := 0.5  # a worn vertex this much on the head's bones rides the head (_bare_head)

var model: Node3D
var hair_node: Node3D
var worn_node: Node3D
var weapon_node: Node3D
var colors_data: Dictionary = {}
var hair_colors_data: Dictionary = {}
var species_meta: Dictionary = {}
var yaw := 0.0
var _has_helmet := false
var _skeleton: Skeleton3D
var _meshes: Array[MeshInstance3D] = []
var _blend_indices: Dictionary = {}  # blend_name -> Array[{mesh: MeshInstance3D, idx: int}]
var _measure: Dictionary = {}        # framing()'s OverheadStack.measure_body of the model
var _measure_id := 0                 # ... which model it was (its instance id)
var _measured_at := 0
var _remeasure_frame := 0            # ... and again from this frame on (what's worn or the hair changed)
var _soles: Array = []               # _find_soles': the vertices lowest as drawn ([mesh instance, vertex, bones, weights])
static var _sole_cache := {}         # _sole_vertices': "<mesh id>:<surface>" -> its soles


func load_species(species_id: String, gender: String) -> Dictionary:
	clear()
	var sg := "%s_%s" % [species_id, gender]
	var dir := SPECIES_DIR.path_join(sg)
	var meta_path := dir.path_join(sg + ".species.json")
	if FileAccess.file_exists(meta_path):
		var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(meta_path))
		if parsed is Dictionary:
			species_meta = parsed
	var gltf_path := dir.path_join(sg + ".gltf")
	if not FileAccess.file_exists(gltf_path):
		return species_meta
	var doc := GLTFDocument.new()
	var state := GLTFState.new()
	if doc.append_from_file(ProjectSettings.globalize_path(gltf_path), state) != OK:
		return species_meta
	model = doc.generate_scene(state) as Node3D
	if model == null:
		return species_meta
	SwgOcclusion.tag(model, gltf_path)
	model.rotation.y = yaw
	add_child(model)
	colors_data = SwgColors.load_colors(ProjectSettings.globalize_path(gltf_path))
	_skeleton = model.find_child("Skeleton3D", true, false) as Skeleton3D
	_index_meshes()
	_play_idle()
	return species_meta


# A bodysuit, in its paint (core resolve_worn_models: "<gltf>?index_texture_1=3&...").
func load_override(rel_gltf: String) -> void:
	clear()
	var painted := SwgColors.split_painted(rel_gltf)
	var gltf_path := "res://imported_assets/" + str(painted[0])
	if not FileAccess.file_exists(gltf_path):
		return
	var doc := GLTFDocument.new()
	var state := GLTFState.new()
	if doc.append_from_file(ProjectSettings.globalize_path(gltf_path), state) != OK:
		return
	model = doc.generate_scene(state) as Node3D
	if model == null:
		return
	SwgOcclusion.tag(model, gltf_path)
	model.rotation.y = yaw
	add_child(model)
	colors_data = SwgColors.load_colors(ProjectSettings.globalize_path(gltf_path))
	if not colors_data.is_empty():
		SwgColors.apply_custom(model, colors_data, painted[1])
	_skeleton = model.find_child("Skeleton3D", true, false) as Skeleton3D
	_index_meshes()
	_play_idle()


func set_hair(hair_rel_gltf: String, color_overrides: Dictionary) -> void:
	_remeasure_frame = Engine.get_process_frames() + 1  # (framing: what's replaced is gone by then)
	if hair_node != null and is_instance_valid(hair_node):
		hair_node.queue_free()
		hair_node = null
	hair_colors_data.clear()
	if hair_rel_gltf == "" or model == null:
		if model != null:
			PlayerAppearance.hide_replaced_head_parts(model, "")
			_apply_occlusion()
		return
	var sg := "%s_%s" % [str(species_meta.get("species", "human")), str(species_meta.get("gender", "male"))]
	var gltf_path := SPECIES_DIR.path_join(sg).path_join(hair_rel_gltf)
	if not FileAccess.file_exists(gltf_path):
		return
	PlayerAppearance.hide_replaced_head_parts(model, gltf_path)
	var doc := GLTFDocument.new()
	var state := GLTFState.new()
	if doc.append_from_file(ProjectSettings.globalize_path(gltf_path), state) != OK:
		return
	var scene := doc.generate_scene(state) as Node3D
	if scene == null:
		return
	SwgOcclusion.tag(scene, gltf_path)
	# Attach hair MeshInstance3D nodes onto the main character's Skeleton3D so
	# they animate and scale with the head.
	var hair_meshes := scene.find_children("*", "MeshInstance3D", true, false)
	if _skeleton != null and not hair_meshes.is_empty():
		var holder := Node3D.new()
		holder.name = "HairAttachment"
		for m in hair_meshes:
			var mi := m as MeshInstance3D
			PlayerAppearance.name_binds(mi)
			mi.get_parent().remove_child(mi)
			holder.add_child(mi)
		_skeleton.add_child(holder)
		for child in holder.get_children():
			if child is MeshInstance3D:
				(child as MeshInstance3D).skeleton = NodePath("../..")
		hair_node = holder
		scene.queue_free()
	else:
		model.add_child(scene)
		hair_node = scene
	hair_colors_data = SwgColors.load_colors(ProjectSettings.globalize_path(gltf_path))
	if hair_node != null and not hair_colors_data.is_empty():
		SwgColors.apply_custom(hair_node, hair_colors_data, color_overrides)
	_apply_occlusion()


# What's worn hides what it covers (SwgOcclusion); a hair style under a
# helmet, nothing.
func _apply_occlusion() -> void:
	if model != null:
		SwgOcclusion.apply(model, [hair_node] if _has_helmet and hair_node != null else [])


func apply_appearance(appearance: Dictionary, scale_min: float, scale_max: float, body_height: float = 1.78) -> void:
	if model == null:
		return
	var height_t := clampf(float(appearance.get("height", 0.5)), 0.0, 1.0)
	var bounds: Dictionary = species_meta.get("bounds", {})
	var b_min: Array = bounds.get("min", [0.0, 0.0, 0.0])
	var b_max: Array = bounds.get("max", [0.0, 1.8, 0.0])
	var mesh_height := maxf(1.2, float(b_max[1]) - float(b_min[1]))
	var s := (body_height * lerpf(scale_min, scale_max, height_t)) / mesh_height
	model.scale = Vector3.ONE * s

	var blends: Dictionary = appearance.get("blends", {})
	for blend_name: String in _blend_indices:
		var val := clampf(float(blends.get(blend_name, 0.0)), 0.0, 1.0)
		for entry: Dictionary in _blend_indices[blend_name]:
			(entry["mesh"] as MeshInstance3D).set_blend_shape_value(int(entry["idx"]), val)
	# What's worn follows the body's shape.
	if worn_node != null and is_instance_valid(worn_node):
		for m: Node in worn_node.get_children():
			var mi := m as MeshInstance3D
			if mi == null or mi.mesh == null:
				continue
			for i in mi.mesh.get_blend_shape_count():
				var bname := String(mi.mesh.get_blend_shape_name(i))
				if blends.has(bname):
					mi.set_blend_shape_value(i, clampf(float(blends[bname]), 0.0, 1.0))

	var color_overrides: Dictionary = appearance.get("colors", {})
	if not colors_data.is_empty():
		SwgColors.apply_custom(model, colors_data, color_overrides)
	if hair_node != null and is_instance_valid(hair_node) and not hair_colors_data.is_empty():
		SwgColors.apply_custom(hair_node, hair_colors_data, color_overrides)


func rotate_by(delta_yaw: float) -> void:
	yaw += delta_yaw
	if model != null:
		model.rotation.y = yaw


func eye_y() -> float:
	var base_eye := float(species_meta.get("eye_height", 1.55))
	return base_eye * (model.scale.y if model != null else 1.0)


# Where the head is as posed now, for the creator's camera (main_menu.gd):
# {head: the head's middle (world; at its bone's height), chin: its neck's
# height, top: the top of the head (hair included)}; {} with no body. Not the
# species' eye_height: that's the bind pose's, and the idle stance stands
# lower (a human's eyes 0.2 m), on a body sized by Height and the species.
func framing() -> Dictionary:
	if model == null or not is_instance_valid(model):
		return {}
	_remeasure()
	var scale_y := model.global_basis.y.length()
	var top := float(_measure.get("top", 1.8)) * scale_y + model.global_position.y
	if _skeleton != null and is_instance_valid(_skeleton):
		var head := _skeleton.find_bone("Head")
		if head < 0:
			for bone_name: String in OverheadStack.HEAD_BONES:
				head = maxi(head, _skeleton.find_bone(bone_name))
		if head >= 0:
			var at := _skeleton.global_transform * _skeleton.get_bone_global_pose(head).origin
			# (The bone's at the back of the skull: the head's middle is halfway
			# to the eyes, or to an Ithorian's hammerhead, seen from the side.)
			var front := Vector3.ZERO
			var marks := 0
			for bone_name: String in ["rEye", "lEye", "up_head"]:
				var b := _skeleton.find_bone(bone_name)
				if b >= 0 and (marks == 0 or bone_name != "up_head"):
					front += _skeleton.global_transform * _skeleton.get_bone_global_pose(b).origin
					marks += 1
			if marks > 0:
				var middle := (at + front / marks) * 0.5
				at = Vector3(middle.x, at.y, middle.z)
			var rise := float(_measure.get("rise", 0.18))
			var neck := _skeleton.get_bone_parent(head)
			var chin := at.y - 0.08 * scale_y
			if neck >= 0:
				chin = (_skeleton.global_transform * _skeleton.get_bone_global_pose(neck).origin).y
			return {"head": at, "chin": chin, "top": at.y + rise * scale_y}
	# (No head bone: by the drawn top.)
	return {"head": Vector3(model.global_position.x, top - 0.15 * scale_y, model.global_position.z),
			"chin": top - 0.3 * scale_y, "top": top}


# The model's measures: OverheadStack's (its top, its head's rise) again
# every FRAMING_MEASURE_MS, and with it, for a new body or once what's worn
# or the hair changed, the vertices its soles are (_find_soles).
func _remeasure() -> void:
	var now := Time.get_ticks_msec()
	var frame := Engine.get_process_frames()
	var changed := _measure_id != model.get_instance_id() or (_remeasure_frame > 0 and frame >= _remeasure_frame)
	if not changed and now - _measured_at <= FRAMING_MEASURE_MS:
		return
	_remeasure_frame = 0
	_measure = OverheadStack.measure_body(model)  # (hair and what's worn come and go)
	_measure_id = model.get_instance_id()
	_measured_at = now
	if changed:
		_find_soles()  # (a few ms: only for a new body, or new boots)


# The vertices the soles are, followed by _lowest_sole: [[mesh instance,
# vertex, bones, weights]], from the body's and what's worn's (boots) skinned
# meshes, not what's held: each near-the-floor surface's soles at rest
# (_sole_vertices), those within SOLE_REACH of the lowest. (What's replaced
# is gone by now: set_worn_models' _remeasure_frame.)
func _find_soles() -> void:
	var found: Array = []  # [[mesh instance, its surface's soles]]
	var lowest := INF
	for node: Node in model.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		if mi.mesh == null or mi.skin == null or not mi.is_visible_in_tree() \
				or (weapon_node != null and is_instance_valid(weapon_node) and weapon_node.is_ancestor_of(mi)):
			continue
		for surface in mi.mesh.get_surface_count():
			var soles := _sole_vertices(mi.mesh, surface)
			if not (soles["points"] as Array).is_empty():
				found.append([mi, soles])
				lowest = minf(lowest, float(soles["low"]))
	_soles.clear()
	for entry: Array in found:
		if float(entry[1]["low"]) <= lowest + SOLE_REACH:
			for point: Array in entry[1]["points"]:
				_soles.append([entry[0], point[0], point[1], point[2]])


# `mi`'s bind poses as its skeleton's posed now, into body space; [] with no
# skeleton.
func _skin_poses(mi: MeshInstance3D) -> Array[Transform3D]:
	var poses: Array[Transform3D] = []
	var skeleton := mi.get_node_or_null(mi.skeleton) as Skeleton3D
	if skeleton == null:
		return poses
	var to_bones := model.global_transform.affine_inverse() * skeleton.global_transform
	for i in mi.skin.get_bind_count():
		var bind_name := mi.skin.get_bind_name(i)
		var bone := skeleton.find_bone(bind_name) if bind_name != &"" else mi.skin.get_bind_bone(i)
		poses.append(to_bones * skeleton.get_bone_global_pose(maxi(bone, 0)) * mi.skin.get_bind_pose(i))
	return poses


static func _skinned(poses: Array[Transform3D], v: Vector3, bones: PackedInt32Array, weights: PackedFloat32Array) -> Vector3:
	var at := Vector3.ZERO
	for k in bones.size():
		if bones[k] < poses.size():
			at += (poses[bones[k]] * v) * weights[k]
	return at


# The lowest sole as drawn now (body space): _find_soles' vertices, skinned.
func _lowest_sole() -> float:
	var low := INF
	var poses_of := {}
	for point: Array in _soles:
		var mi: Variant = point[0]
		if not is_instance_valid(mi):
			continue
		if not poses_of.has(mi):
			poses_of[mi] = _skin_poses(mi)
		low = minf(low, _skinned(poses_of[mi], point[1], point[2], point[3]).y)
	return low


# A mesh surface's soles at rest: {low: its lowest vertex's height, points:
# [[vertex, bones, weights]] of its vertices within SOLE_REACH of that, at
# most SOLE_POINTS of them, spread over the lot}; kept per mesh.
static func _sole_vertices(mesh: Mesh, surface: int) -> Dictionary:
	var key := "%d:%d" % [mesh.get_instance_id(), surface]
	if _sole_cache.has(key):
		return _sole_cache[key]
	var out := {"low": INF, "points": []}
	var arrays := mesh.surface_get_arrays(surface)
	var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX] if arrays[Mesh.ARRAY_VERTEX] != null else PackedVector3Array()
	var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES] if arrays[Mesh.ARRAY_BONES] != null else PackedInt32Array()
	var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS] if arrays[Mesh.ARRAY_WEIGHTS] != null \
			else PackedFloat32Array()
	if not verts.is_empty() and bones.size() == weights.size() and bones.size() >= verts.size():
		var per := bones.size() / verts.size()
		var low := INF
		for v in verts:
			low = minf(low, v.y)
		var near := PackedInt32Array()
		for i in verts.size():
			if verts[i].y <= low + SOLE_REACH:
				near.append(i)
		var step := maxf(1.0, float(near.size()) / SOLE_POINTS)
		var points: Array = []
		var at := 0.0
		while int(at) < near.size():
			var i := near[int(at)]
			var used := PackedInt32Array()
			var share := PackedFloat32Array()
			for k in per:
				if weights[i * per + k] > 0.0:
					used.append(bones[i * per + k])
					share.append(weights[i * per + k])
			points.append([verts[i], used, share])
			at += step
		out = {"low": low, "points": points}
	if _sole_cache.size() > 256:
		_sole_cache.clear()
	_sole_cache[key] = out
	return out


# The soles on the floor (the plinth's top, y 0), as the game keeps a body's
# feet out of the ground (Soldier.Grounder): the idle clips drop the hips
# further than the legs bend, and the stage, played without the Soldier,
# stood a human's boots 13 cm into the plinth. By the lowest sole as posed
# now (_lowest_sole), whatever the species, Height and boots.
func _ground() -> void:
	if model == null or not is_instance_valid(model):
		return
	_remeasure()
	var low := _lowest_sole()
	if is_finite(low):
		model.position.y = -low * model.scale.y


func _process(_delta: float) -> void:
	_ground()


# `bare_head`: nothing worn on the head (the creator's face view, as the
# helmet comes off there): what a worn piece carries on the head not drawn
# (_bare_head: a Wookiee's chest plates carry their helmet, hood or headdress).
func set_worn_models(worn_paths: Array, weapon_model: String, anim_set := "rifle", bare_head := false) -> void:
	_remeasure_frame = Engine.get_process_frames() + 1  # (framing: what's replaced is gone by then)
	if worn_node != null and is_instance_valid(worn_node):
		worn_node.queue_free()
		worn_node = null
	if weapon_node != null and is_instance_valid(weapon_node):
		weapon_node.queue_free()
		weapon_node = null
	if model == null or _skeleton == null:
		return
	_play_idle(weapon_model, anim_set)  # (bug reports 74, 176: held as the soldier holds it)
	# A jetpack's model on the back ("prop:<id>"), apart from what's worn.
	var split := PlayerAppearance.split_back_props(PackedStringArray(worn_paths.map(func(p: Variant) -> String: return str(p))))
	worn_paths = Array(split[0])
	var back_ids: Array = split[1]

	var sp_id := str(species_meta.get("species", "human"))
	var has_helmet := false
	if model != null:
		for mi: MeshInstance3D in _meshes:
			if mi.mesh == null:
				continue
			for surface in mi.mesh.get_surface_count():
				var src := mi.mesh.surface_get_material(surface)
				if src != null and src.resource_name.begins_with("wke_alpha"):
					mi.set_surface_override_material(surface, null)
		if sp_id == "wookiee" and not worn_paths.is_empty():
			var invis := StandardMaterial3D.new()
			invis.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
			invis.albedo_color = Color(1, 1, 1, 0)
			for mi: MeshInstance3D in _meshes:
				if mi.mesh == null:
					continue
				for surface in mi.mesh.get_surface_count():
					var src := mi.mesh.surface_get_material(surface)
					if src != null and src.resource_name.begins_with("wke_alpha"):
						mi.set_surface_override_material(surface, invis)
	if not worn_paths.is_empty():
		var body_blends := {}
		for mi: MeshInstance3D in _meshes:
			if mi.mesh == null:
				continue
			for i in mi.mesh.get_blend_shape_count():
				var bname := String(mi.mesh.get_blend_shape_name(i))
				if bname in ["blend_muscle", "blend_fat", "blend_skinny"]:
					body_blends[bname] = mi.get_blend_shape_value(i)
		# The body's own material, for a worn piece's skin (as player_appearance).
		var body_material: Material = null
		for mi: MeshInstance3D in _meshes:
			if mi.mesh == null or body_material != null:
				continue
			for surface in mi.mesh.get_surface_count():
				var src := mi.mesh.surface_get_material(surface)
				if src != null and src.resource_name.ends_with("_body"):
					body_material = mi.get_active_material(surface)
					break
		var head_bones := _head_bones() if bare_head else {}
		var holder := Node3D.new()
		holder.name = "StageWorn"
		_skeleton.add_child(holder)
		worn_node = holder
		for raw_rel: Variant in worn_paths:
			var painted := SwgColors.split_painted(str(raw_rel).strip_edges())  # (a painted piece's paint)
			var rel: String = painted[0]
			if rel == "":
				continue
			var gltf_path := "res://imported_assets/" + rel
			if not FileAccess.file_exists(gltf_path):
				continue
			var doc := GLTFDocument.new()
			var state := GLTFState.new()
			if doc.append_from_file(ProjectSettings.globalize_path(gltf_path), state) != OK:
				continue
			var scene := doc.generate_scene(state) as Node3D
			if scene == null:
				continue
			var cdata := SwgColors.load_colors(ProjectSettings.globalize_path(gltf_path))
			if not cdata.is_empty():
				SwgColors.apply_custom(scene, cdata, painted[1])
			SwgOcclusion.tag(scene, gltf_path)
			if rel.contains("helmet"):
				has_helmet = true
			for m: Node in scene.find_children("*", "MeshInstance3D", true, false):
				var mi := m as MeshInstance3D
				PlayerAppearance.name_binds(mi)
				mi.get_parent().remove_child(mi)
				mi.owner = null
				holder.add_child(mi)
				mi.skeleton = NodePath("../..")
				if bare_head:
					_bare_head(mi, head_bones)
				if mi.mesh != null and body_material != null:
					for surface in mi.mesh.get_surface_count():
						var worn_mat := mi.mesh.surface_get_material(surface)
						if worn_mat != null and worn_mat.resource_name.begins_with("skin_body"):
							mi.set_surface_override_material(surface, body_material)
				if mi.mesh != null and not body_blends.is_empty():
					for i in mi.mesh.get_blend_shape_count():
						var bname := String(mi.mesh.get_blend_shape_name(i))
						if body_blends.has(bname):
							mi.set_blend_shape_value(i, float(body_blends[bname]))
			scene.queue_free()

	if not back_ids.is_empty():
		if worn_node == null:
			worn_node = Node3D.new()
			worn_node.name = "StageWorn"
			_skeleton.add_child(worn_node)
		for id: String in back_ids:
			PlayerAppearance.Soldier.attach_back_prop(id, _skeleton, worn_node)

	if hair_node != null and is_instance_valid(hair_node):
		hair_node.visible = not has_helmet
	_has_helmet = has_helmet
	_apply_occlusion()

	if weapon_model != "":
		var wpath := "res://imported_assets/" + weapon_model
		if FileAccess.file_exists(wpath):
			var doc := GLTFDocument.new()
			var state := GLTFState.new()
			if doc.append_from_file(ProjectSettings.globalize_path(wpath), state) == OK:
				var wscene := doc.generate_scene(state) as Node3D
				if wscene != null:
					var bone_idx := _skeleton.find_bone("hold_r")
					if bone_idx >= 0:
						var attach := BoneAttachment3D.new()
						attach.bone_idx = bone_idx
						_skeleton.add_child(attach)
						attach.add_child(wscene)
						weapon_node = attach
					else:
						wscene.queue_free()


# The skeleton's head bones: {name: true} for the head's bone (OverheadStack's
# HEAD_BONES) and every bone under it (eyes, jaw, an Ithorian's hammerhead).
func _head_bones() -> Dictionary:
	var out := {}
	if _skeleton == null:
		return out
	var head := -1
	for bone_name: String in OverheadStack.HEAD_BONES:
		head = _skeleton.find_bone(bone_name)
		if head >= 0:
			break
	if head < 0:
		return out
	for b in _skeleton.get_bone_count():
		var at := b
		while at >= 0 and at != head:
			at = _skeleton.get_bone_parent(at)
		if at == head:
			out[_skeleton.get_bone_name(b)] = true
	return out


# A worn mesh with nothing on the head (set_worn_models' bare_head): its
# triangles whose corners all ride the head (HEAD_RIDE of their weight or
# more on `head_bones`) not drawn, nor kept (the drawn top, OverheadStack's,
# is the head's again), and it hides none of the head's own zones
# (HEAD_ZONES: the skull it covered shows again). A Wookiee's Black Mountain
# chest plate carries its helmet, its Hunting one a hood and feathers, its
# Ceremonial one a headdress: no helmet to take off.
static func _bare_head(mi: MeshInstance3D, head_bones: Dictionary) -> void:
	if mi.has_meta(SwgOcclusion.META):
		var entry: Dictionary = (mi.get_meta(SwgOcclusion.META) as Dictionary).duplicate()
		var kept_zones: Array = []
		for zone: String in entry.get("occludes", []):
			if not HEAD_ZONES.has(zone):
				kept_zones.append(zone)
		entry["occludes"] = kept_zones
		mi.set_meta(SwgOcclusion.META, entry)
	var mesh := mi.mesh as ArrayMesh
	if mesh == null or mi.skin == null or head_bones.is_empty():
		return
	var on_head := PackedByteArray()  # per bind: 1 if a head bone
	on_head.resize(mi.skin.get_bind_count())
	for i in mi.skin.get_bind_count():
		on_head[i] = 1 if head_bones.has(String(mi.skin.get_bind_name(i))) else 0
	if not on_head.has(1):
		return
	var out := ArrayMesh.new()
	out.resource_name = mesh.resource_name
	out.blend_shape_mode = mesh.blend_shape_mode
	for b in mesh.get_blend_shape_count():
		out.add_blend_shape(mesh.get_blend_shape_name(b))
	var changed := false
	for s in mesh.get_surface_count():
		var arrays := mesh.surface_get_arrays(s)
		var blends := mesh.surface_get_blend_shape_arrays(s)
		var flags := mesh.surface_get_format(s) & Mesh.ARRAY_FLAG_USE_8_BONE_WEIGHTS
		var bared := _bared_surface(arrays, blends, on_head)
		if not bared.is_empty():
			arrays = bared[0]
			blends.assign(bared[1])
			changed = true
		out.add_surface_from_arrays(mesh.surface_get_primitive_type(s), arrays, blends, {}, flags)
		out.surface_set_material(s, mesh.surface_get_material(s))
		out.surface_set_name(s, mesh.surface_get_name(s))
	if not changed:
		return
	if mi.has_meta(SwgOcclusion.META):
		var entry: Dictionary = mi.get_meta(SwgOcclusion.META)
		entry["surfaces"] = []  # (its per-triangle zones are the whole mesh's)
	SwgOcclusion._set_mesh(mi, out)


# A surface's arrays and blend shape arrays without its triangles on the
# head and the vertices only they used: [arrays, blend arrays], or [] with
# none on the head. A surface all on the head keeps one triangle on its
# lowest vertex, drawn as nothing, so the surfaces (and their colors) stay.
static func _bared_surface(arrays: Array, blends: Array[Array], on_head: PackedByteArray) -> Array:
	var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX] if arrays[Mesh.ARRAY_VERTEX] != null else PackedVector3Array()
	var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX] if arrays[Mesh.ARRAY_INDEX] != null else PackedInt32Array()
	var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES] if arrays[Mesh.ARRAY_BONES] != null else PackedInt32Array()
	var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS] if arrays[Mesh.ARRAY_WEIGHTS] != null \
			else PackedFloat32Array()
	if verts.is_empty() or indices.is_empty() or bones.size() != weights.size() or bones.size() < verts.size():
		return []
	var per := bones.size() / verts.size()
	var rides := PackedByteArray()
	rides.resize(verts.size())
	for v in verts.size():
		var share := 0.0
		for k in per:
			var bone := bones[v * per + k]
			if bone < on_head.size() and on_head[bone] == 1:
				share += weights[v * per + k]
		rides[v] = 1 if share >= HEAD_RIDE else 0
	if not rides.has(1):
		return []
	var kept := PackedInt32Array()
	for t in indices.size() / 3:
		var a := indices[3 * t]
		var b := indices[3 * t + 1]
		var c := indices[3 * t + 2]
		if rides[a] == 0 or rides[b] == 0 or rides[c] == 0:
			kept.append(a)
			kept.append(b)
			kept.append(c)
	if kept.size() == indices.size():
		return []
	if kept.is_empty():
		var lowest := 0
		for v in verts.size():
			if verts[v].y < verts[lowest].y:
				lowest = v
		kept = PackedInt32Array([lowest, lowest, lowest])
	# The vertices still used, renumbered.
	var remap := PackedInt32Array()
	remap.resize(verts.size())
	remap.fill(-1)
	var order := PackedInt32Array()
	for i in kept.size():
		var v := kept[i]
		if remap[v] < 0:
			remap[v] = order.size()
			order.append(v)
		kept[i] = remap[v]
	var out := _picked(arrays, order, verts.size())
	out[Mesh.ARRAY_INDEX] = kept
	var out_blends: Array = []
	for shape: Variant in blends:
		out_blends.append(_picked(shape as Array, order, verts.size()))
	return [out, out_blends]


# `arrays` (a surface's or a blend shape's) with only the vertices `order`
# names, in that order: each per-vertex array (as many elements a vertex
# as it has over `count`, the vertex count), the rest as they are.
static func _picked(arrays: Array, order: PackedInt32Array, count: int) -> Array:
	var out := arrays.duplicate()
	for i in arrays.size():
		var a: Variant = arrays[i]
		if i == Mesh.ARRAY_INDEX or a == null or not (a is PackedVector3Array or a is PackedVector2Array \
				or a is PackedFloat32Array or a is PackedInt32Array or a is PackedColorArray or a is PackedByteArray):
			continue
		var n: int = a.size()
		if n == 0 or n % count != 0:
			continue
		var k := n / count
		var picked: Variant = a.duplicate()
		picked.resize(order.size() * k)
		for j in order.size():
			for c in k:
				picked[j * k + c] = a[order[j] * k + c]
		out[i] = picked
	return out


func clear() -> void:
	_meshes.clear()
	_blend_indices.clear()
	_skeleton = null
	colors_data.clear()
	hair_colors_data.clear()
	species_meta.clear()
	if worn_node != null and is_instance_valid(worn_node):
		worn_node.queue_free()
	worn_node = null
	if weapon_node != null and is_instance_valid(weapon_node):
		weapon_node.queue_free()
	weapon_node = null
	if hair_node != null and is_instance_valid(hair_node):
		hair_node.queue_free()
	hair_node = null
	if model != null and is_instance_valid(model):
		model.queue_free()
	model = null


func _index_meshes() -> void:
	for node in model.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		# The E-11 every species was exported holding (soldier.gd's baked
		# weapon): never shown here; set_worn_models attaches the loadout's
		# own weapon, and an empty hand holds nothing.
		if str(mi.name).begins_with("wp_"):
			mi.visible = false
			continue
		if mi.mesh == null:
			continue
		_meshes.append(mi)
		for i in mi.mesh.get_blend_shape_count():
			var bname := String(mi.mesh.get_blend_shape_name(i))
			if not _blend_indices.has(bname):
				_blend_indices[bname] = []
			(_blend_indices[bname] as Array).append({"mesh": mi, "idx": i})


func _play_idle(weapon_model := "", anim_set := "rifle") -> void:
	var player := model.find_child("AnimationPlayer", true, false) as AnimationPlayer
	if player == null:
		return
	var clip := str(Soldier.idle_clip_for(weapon_model, player.has_animation, anim_set))
	if player.has_animation(clip):
		player.get_animation(clip).loop_mode = Animation.LOOP_LINEAR
		player.play(clip)
