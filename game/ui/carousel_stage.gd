# The 3D turntable behind the BF2-style carousels (spawn_screen.gd's loadouts,
# ship_picker.gd's ships): its own small world in a SubViewport, slowly
# turning what it shows, as Battlefront II's unit select did. The screen that
# owns it draws `texture()` where it wants the model, and calls `show_*` when
# the carousel moves; a model already loaded isn't loaded again. A
# character's body is made as the game makes it (PlayerAppearance:
# species and its height, the saved height and body sliders, colours, hair),
# dressed and posed by its Soldier, as Character Select's preview is
# (character_preview.gd).
extends SubViewport

const PlayerAppearance = preload("res://rendering/player_appearance.gd")
const GalaxiesShips = preload("res://rendering/galaxies_ships.gd")
const Bf2Map = preload("res://rendering/bf2_map.gd")
const TURN_SPEED := 0.6  # radians a second
const FOV := 40.0

var turning := true      # off while the player drags it round
var character: Dictionary = {}  # the character shown (PlayerAppearance.load_character's, dressed); {} for none
var _camera: Camera3D
var _body_root: Node3D
var _yaw := 0.0          # the character's turn (0: facing the camera)
var _eye := 1.6          # the character's eye height (its framing)
var _stowed := false     # no weapon (a look without one): empty-handed, at ease
var _ship_root: Node3D
var _ship: Node3D
var _key := ""           # the character's look, or the ship's model and size, showing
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
	_body_root = Node3D.new()
	add_child(_body_root)
	_ship_root = Node3D.new()
	add_child(_ship_root)
	# (The screen sizes it to where it's drawn: the character framed again.)
	size_changed.connect(func() -> void:
		if _body_root.visible and not character.is_empty():
			_frame_character(_eye))


func set_active(on: bool) -> void:
	render_target_update_mode = SubViewport.UPDATE_ALWAYS if on else SubViewport.UPDATE_DISABLED


func _process(delta: float) -> void:
	if render_target_update_mode == SubViewport.UPDATE_DISABLED:
		return
	if turning:
		rotate_by(TURN_SPEED * delta)
	_pose(delta)


# The character standing at ease, turned by _yaw (a soldier's yaw 0 faces
# -Z; the camera looks from +Z).
func _pose(delta: float) -> void:
	var soldier: Variant = character.get("soldier")
	if soldier == null or not _body_root.visible:
		return
	soldier.pose({"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": _yaw + PI, "pitch": 0.0,
			"alive": true, "reloading": false, "stowed": _stowed}, delta)


func rotate_by(radians: float) -> void:
	if _body_root.visible:
		_yaw += radians
	_ship_root.rotation.y += radians


# A character in a loadout: `look` {species, gender, appearance (JSON),
# worn (core resolve_worn_models' csv, or "override:<gltf>"), weapon (its
# primary's model; anim_set, its stance: a launcher's bazooka). Empty: nothing
# (a Battlefront test loadout).
func show_character(look: Dictionary) -> void:
	_ship_root.visible = false
	_body_root.visible = not look.is_empty()
	if look.is_empty():
		return
	var species := str(look.get("species", "human"))
	var gender := str(look.get("gender", "male"))
	var appearance := str(look.get("appearance", ""))
	var worn := str(look.get("worn", ""))
	var weapon := str(look.get("weapon", ""))
	var anim_set := str(look.get("anim_set", "rifle"))
	var key := "body|" + "|".join([species, gender, appearance, worn, weapon, anim_set])
	if key == _key:
		return
	_key = key
	var old: Variant = character.get("model")
	if is_instance_valid(old) and old is Node:
		(old as Node).queue_free()
	character = PlayerAppearance.load_character(species, gender, appearance, "",
			PlayerAppearance.override_path_from_worn(worn))
	if character.is_empty():
		return
	_body_root.add_child(character["model"])
	if not worn.begins_with("override:"):
		PlayerAppearance.set_worn_models(character, worn)
	var soldier: Variant = character.get("soldier")
	if soldier != null:
		soldier.set_anim_set(anim_set if anim_set != "" else "rifle")
		soldier.set_weapon(weapon if weapon != "" else "none")
	_stowed = weapon == ""
	_eye = float(character.get("eye_height", 1.6))
	_frame_character(_eye)
	_pose(0.0)


# The whole body in view, whatever its height (a Wookiee's 2.3 m, a
# Sullustan's 1.5) and the viewport's shape.
func _frame_character(eye_height: float) -> void:
	var tall := eye_height / 0.9 + 0.12
	var center_y := tall * 0.5
	var half_v := tan(deg_to_rad(FOV * 0.5))
	var half_h := half_v * float(size.x) / maxf(1.0, float(size.y))
	var distance := maxf(tall * 0.5 / half_v, 0.7 / half_h) * 1.1
	var from := Vector3(0.0, center_y + distance * 0.06, distance)
	_camera.fov = FOV
	# (Its parent is the viewport: local is global, and it may not be in the tree yet.)
	_camera.transform = Transform3D(Basis.looking_at(Vector3(0.0, center_y, 0.0) - from, Vector3.UP), from)


# A ship: its glTF (res:// path), framed to fit whatever its size.
func show_ship(model: String) -> void:
	_body_root.visible = false
	_ship_root.visible = true
	var key := "ship|%s|%s" % [model, size]
	if key == _key:
		return
	_key = key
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


# A vehicle's model (res:// glTF); "" if it has none. The game's own classes
# (res://vehicles/<name>.ini: Galaxies' starships, the Clone Wars veterans)
# first, as the server reads them: its own Model (relative to that folder),
# else its Base's. Then a Battlefront export's ini (its first Model). Bug
# report 321: a Galaxies ship (the starter Z-95) showed no ship in the summon
# picker, as only Battlefront exports were looked up.
static func vehicle_model(vehicle: String, depth := 0) -> String:
	if vehicle == "" or depth > 4:
		return ""
	var own := "res://vehicles/%s.ini" % vehicle
	if FileAccess.file_exists(own):
		var base := ""
		var ini := FileAccess.open(own, FileAccess.READ)
		while ini != null and not ini.eof_reached():
			var line := ini.get_line().strip_edges()
			if line.begins_with(";") or not line.contains("="):
				continue
			var key := line.get_slice("=", 0).strip_edges()
			var value := line.get_slice("=", 1).strip_edges()
			if key == "Model" and value != "":
				return ("res://vehicles/" + value).simplify_path()
			if key == "Base":
				base = value
		return vehicle_model(base, depth + 1)
	var dir := "res://imported_assets/vehicles/" + vehicle
	var bf2 := FileAccess.open(dir.path_join(vehicle + ".ini"), FileAccess.READ)
	while bf2 != null and not bf2.eof_reached():
		var line := bf2.get_line().strip_edges()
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
			Bf2Map.show_baked_colors(node)
	# A Galaxies ship's model holds every piece its chassis can show: stock
	# ones only (its first engine and booster, Laser Cannons), as it flies.
	if node != null:
		var data := GalaxiesShips.sidecar(model)
		if not data.is_empty():
			var shown := GalaxiesShips.shown_nodes(data, {})
			for child: Node in node.find_children("piece_*", "Node3D", true, false):
				(child as Node3D).visible = shown.has(String(child.name))
	_ships[model] = node
	return node


func _exit_tree() -> void:
	for node: Variant in _ships.values():
		if node != null and is_instance_valid(node) and (node as Node).get_parent() == null:
			(node as Node).free()
	_ships.clear()


# Its shown meshes' box, in the space of `root`'s parent (root not yet moved).
static func _bounds(root: Node3D) -> AABB:
	var out := AABB()
	var first := true
	var stack: Array[Node] = [root]
	while not stack.is_empty():
		var node: Node = stack.pop_back()
		if node != root and node is Node3D and not (node as Node3D).visible:
			continue  # (a Galaxies ship's unshown pieces)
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
