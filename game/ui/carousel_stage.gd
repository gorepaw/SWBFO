# The 3D turntable behind the BF2-style carousels (spawn_screen.gd's loadouts,
# ship_picker.gd's ships): its own small world in a SubViewport, slowly
# turning what it shows, as Battlefront II's unit select did. The screen that
# owns it draws `texture()` where it wants the model, and calls `show_*` when
# the carousel moves; a model already loaded isn't loaded again.
extends SubViewport

const CharacterStage = preload("res://rendering/character_stage.gd")
const TURN_SPEED := 0.6  # radians a second

var turning := true      # off while the player drags it round
var _camera: Camera3D
var _stage: CharacterStage
var _ship_root: Node3D
var _ship: Node3D
var _key := ""
var _worn_key := ""
var _ships := {}         # model path -> Node3D (null: it failed), loaded once


func _init() -> void:
	own_world_3d = true
	transparent_bg = true
	size = Vector2i(360, 440)
	msaa_3d = Viewport.MSAA_4X
	render_target_update_mode = SubViewport.UPDATE_DISABLED
	var env := Environment.new()
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.7, 0.72, 0.78)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var key := DirectionalLight3D.new()
	key.rotation_degrees = Vector3(-35, 30, 0)
	key.light_energy = 1.4
	add_child(key)
	var rim := DirectionalLight3D.new()
	rim.rotation_degrees = Vector3(-20, 200, 0)
	rim.light_energy = 0.6
	rim.light_color = Color(0.6, 0.75, 1.0)
	add_child(rim)
	_camera = Camera3D.new()
	add_child(_camera)
	_stage = CharacterStage.new()
	add_child(_stage)
	_ship_root = Node3D.new()
	add_child(_ship_root)


func set_active(on: bool) -> void:
	render_target_update_mode = SubViewport.UPDATE_ALWAYS if on else SubViewport.UPDATE_DISABLED


func _process(delta: float) -> void:
	if not turning or render_target_update_mode == SubViewport.UPDATE_DISABLED:
		return
	rotate_by(TURN_SPEED * delta)


func rotate_by(radians: float) -> void:
	if _stage.visible:
		_stage.rotate_by(radians)
	_ship_root.rotation.y += radians


# A character in a loadout: `look` {species, gender, appearance (JSON),
# worn (core resolve_worn_models' csv, or "override:<gltf>"), weapon (its
# primary's model; anim_set, its stance: a launcher's bazooka). Empty: nothing
# (a Battlefront test loadout).
func show_character(look: Dictionary) -> void:
	_ship_root.visible = false
	_stage.visible = not look.is_empty()
	if _key.begins_with("res://"):
		_key = ""  # (a ship was showing)
	if look.is_empty():
		return
	var worn_csv := str(look.get("worn", ""))
	var ov_rel := worn_csv.trim_prefix("override:") if worn_csv.begins_with("override:") else ""
	var species := str(look.get("species", "human"))
	var gender := str(look.get("gender", "male"))
	var appearance := str(look.get("appearance", "{}"))
	var key := "%s|%s|%s|%s" % [species, gender, appearance, ov_rel]
	if key != _key:
		_key = key
		_worn_key = ""
		if ov_rel != "":
			_stage.load_override(ov_rel)
		else:
			_stage.load_species(species, gender)
			var app: Dictionary = {}
			var parsed: Variant = JSON.parse_string(appearance)
			if parsed is Dictionary:
				app = parsed
			_stage.apply_appearance(app, 0.88, 1.12, 1.78)
			var hair_id := str(app.get("hair", ""))
			if hair_id != "":
				_stage.set_hair("hairs/" + hair_id + ".gltf", app.get("colors", {}))
	var worn: Array = [] if ov_rel != "" else Array(worn_csv.split(",", false))
	var weapon := str(look.get("weapon", ""))
	var anim_set := str(look.get("anim_set", "rifle"))
	var wkey := "|".join(worn) + "::" + weapon + "::" + anim_set
	if wkey != _worn_key:
		_worn_key = wkey
		_stage.set_worn_models(worn, weapon, anim_set)
	_camera.fov = 40.0
	_camera.position = Vector3(0.0, 1.05, 3.0)
	_camera.look_at(Vector3(0.0, 0.9, 0.0), Vector3.UP)


# A ship: its glTF (res:// path), framed to fit whatever its size.
func show_ship(model: String) -> void:
	_stage.visible = false
	_ship_root.visible = true
	var key := "%s|%s" % [model, size]
	if key == _key:
		return
	_key = key
	_worn_key = ""
	if _ship != null and is_instance_valid(_ship):
		_ship_root.remove_child(_ship)
	_ship = _ship_model(model)
	if _ship == null:
		return
	_ship_root.add_child(_ship)
	var bounds := _bounds(_ship)
	_ship.position = -bounds.get_center()
	# Fit it turning: its footprint's diagonal across, its height up.
	var across := maxf(Vector2(bounds.size.x, bounds.size.z).length() * 0.5, 0.5)
	_camera.fov = 35.0
	var half_v := tan(deg_to_rad(_camera.fov * 0.5))
	var half_h := half_v * float(size.x) / maxf(1.0, float(size.y))
	var distance := across + maxf(across / half_h, (bounds.size.y * 0.5 + across * 0.3) / half_v) * 1.05
	_camera.position = Vector3(0.0, distance * 0.3, distance)
	_camera.look_at(Vector3.ZERO, Vector3.UP)


func texture() -> Texture2D:
	return get_texture()


# A Battlefront vehicle's model (res:// glTF), from its export's ini (its
# first Model); "" if it has none.
static func vehicle_model(vehicle: String) -> String:
	var dir := "res://imported_assets/vehicles/" + vehicle
	var ini := FileAccess.open(dir.path_join(vehicle + ".ini"), FileAccess.READ) if vehicle != "" else null
	while ini != null and not ini.eof_reached():
		var line := ini.get_line().strip_edges()
		if line.begins_with("Model") and line.contains("="):
			return dir.path_join(line.get_slice("=", 1).strip_edges())
	return ""


func _ship_model(model: String) -> Node3D:
	if _ships.has(model):
		return _ships[model]
	var node: Node3D = null
	if model != "" and FileAccess.file_exists(model):
		var document := GLTFDocument.new()
		var state := GLTFState.new()
		if document.append_from_file(ProjectSettings.globalize_path(model), state) == OK:
			node = document.generate_scene(state) as Node3D
	_ships[model] = node
	return node


func _exit_tree() -> void:
	for node: Variant in _ships.values():
		if node != null and is_instance_valid(node) and (node as Node).get_parent() == null:
			(node as Node).free()
	_ships.clear()


# Its meshes' box, in the space of `root`'s parent (root not yet moved).
static func _bounds(root: Node3D) -> AABB:
	var out := AABB()
	var first := true
	var stack: Array[Node] = [root]
	while not stack.is_empty():
		var node: Node = stack.pop_back()
		stack.append_array(node.get_children())
		if node is MeshInstance3D and (node as MeshInstance3D).mesh != null:
			var mi := node as MeshInstance3D
			var to_root := Transform3D.IDENTITY
			var walk: Node = mi
			while walk != null and walk != root:
				if walk is Node3D:
					to_root = (walk as Node3D).transform * to_root
				walk = walk.get_parent()
			var box := to_root * mi.mesh.get_aabb()
			out = box if first else out.merge(box)
			first = false
	return out
