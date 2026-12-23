# 3D turntable stage for the Character Creator: loads any exported species
# glTF, attaches hair glTFs to its Skeleton3D, drives blend shapes, height
# scaling, and SwgColors.apply_custom(), and plays the idle animation.
class_name CharacterStage
extends Node3D

const SPECIES_DIR := "res://imported_assets/species"
const SwgOcclusion = preload("res://rendering/swg_occlusion.gd")
const Soldier = preload("res://rendering/soldier.gd")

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


func set_worn_models(worn_paths: Array, weapon_model: String, anim_set := "rifle") -> void:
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
