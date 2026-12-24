# The flags of Battlefront II's flag modes (Capture the Flag, 1-Flag CTF):
# Battlefront's own flags (bf2tool export-hud's com_icon_<side>_flag and
# their cloth banners: each side's flag in 2-flag, the neutral one in
# 1-flag), standing at home or where their carrier fell, and while carried
# its carried model sticking out of the carrier's back, at com_item_flag's
# CarriedOffset; and each capture region a ring on the ground in the color
# of the side that scores there. Without the export, a drawn pole and cloth
# in its side's color (yours blue, theirs red, the 1-flag neutral gold)
# carried over the carrier's head. The server says where each flag is
# (get_match()["flags"]).
extends RefCounted

const FRIEND := Color(0.35, 0.6, 1.0)
const ENEMY := Color(1.0, 0.3, 0.25)
const NEUTRAL := Color(1.0, 0.8, 0.3)
const MARKER := Color(1.0, 0.85, 0.1)  # the maps' flag and capture markers (Battlefront's YELLOW)
const MODELS := "res://imported_assets/hud/models/"
# com_item_flag's CarriedOffset, in the carrier's model space (+z ahead).
const CARRIED_OFFSET := Vector3(0.0, 1.5, -0.5)
# Battlefront's standing flag model stands about its middle (its pole runs
# from -0.78 to 0.55): up off the ground by this much.
const STANDING_LIFT := 0.78
# Each side's flag models by the side code battle_ui gives a team.
const SIDE_MODEL := {"all": "alliance", "imp": "imperial", "rep": "republic", "cis": "cis"}

# [{root, standing, carried (or null), cloth (fallback's material), owner}]
var _flags: Array = []
var _rings: Array = []   # [{node, material, team}]
var _cache: Dictionary = {}  # model name -> loaded scene (or null)


# `sides`: each team's side code ("rep", "cis", ...), for its flag's look.
func build(root: Node3D, battlefield: Dictionary, sides: Array = []) -> void:
	clear()
	if root == null:
		return
	for flag: Dictionary in battlefield.get("flags", []):
		var owner := int(flag["owner"])
		var side := "neutral"
		if owner >= 0 and owner < sides.size():
			side = str(SIDE_MODEL.get(str(sides[owner]), "neutral"))
		var holder := Node3D.new()
		holder.position = flag["home"]
		root.add_child(holder)
		var entry := {"root": holder, "standing": null, "carried": null, "cloth": null, "owner": owner}
		var standing := _bf2_flag(side, false)
		var carried := _bf2_flag(side, true)
		if standing != null and carried != null:
			standing.position = Vector3.UP * STANDING_LIFT
			holder.add_child(standing)
			carried.visible = false
			root.add_child(carried)
			entry["standing"] = standing
			entry["carried"] = carried
		else:
			if standing != null:
				standing.free()
			if carried != null:
				carried.free()
			_drawn_flag(holder, entry)
		_flags.append(entry)
	for capture: Dictionary in battlefield.get("flag_captures", []):
		var ring := MeshInstance3D.new()
		var torus := TorusMesh.new()
		var radius := maxf(1.0, float(capture["radius"]))
		torus.outer_radius = radius
		torus.inner_radius = radius - 0.2
		ring.mesh = torus
		var material := StandardMaterial3D.new()
		material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		ring.material_override = material
		ring.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		var at: Vector3 = capture["position"]
		ring.position = at + Vector3.UP * 0.1
		root.add_child(ring)
		_rings.append({"node": ring, "material": material, "team": int(capture["team"])})


func clear() -> void:
	for flag: Dictionary in _flags:
		for key: String in ["root", "carried"]:
			if flag[key] != null and is_instance_valid(flag[key]):
				(flag[key] as Node).queue_free()
	for ring: Dictionary in _rings:
		if is_instance_valid(ring["node"]):
			(ring["node"] as Node).queue_free()
	_flags.clear()
	_rings.clear()


# `carrier_model`: a soldier's id -> their drawn model (Node3D), or null.
func update(game: Dictionary, own_team: int, elapsed: float, carrier_model: Callable = Callable()) -> void:
	var states: Array = game.get("flags", [])
	for i in mini(_flags.size(), states.size()):
		var flag: Dictionary = _flags[i]
		var state: Dictionary = states[i]
		var holder: Node3D = flag["root"]
		var at: Vector3 = state["position"]
		var carrier := int(state.get("carrier", 0))
		var model: Node3D = null
		if carrier != 0 and carrier_model.is_valid():
			model = carrier_model.call(carrier) as Node3D
		var carried: Node3D = flag["carried"]
		if carried != null and is_instance_valid(carried):
			# Battlefront's: out of the carrier's back, else standing.
			var on_back := model != null and is_instance_valid(model) and model.is_inside_tree()
			carried.visible = on_back
			holder.visible = not on_back
			if on_back:
				carried.global_transform = model.global_transform * Transform3D(Basis(), CARRIED_OFFSET)
			holder.position = at
			holder.rotation.y = 0.0
			continue
		# The drawn one: over the carrier's head, or on the ground turning.
		var is_carried := carrier != 0
		holder.position = at + (Vector3.UP * 1.2 if is_carried else Vector3.ZERO)
		holder.rotation.y = elapsed * (0.0 if is_carried else 0.6)
		var owner := int(flag["owner"])
		var color := NEUTRAL if owner < 0 else (FRIEND if owner == own_team else ENEMY)
		var cloth: StandardMaterial3D = flag["cloth"]
		cloth.albedo_color = color
		cloth.emission = color
	for ring: Dictionary in _rings:
		var color: Color = FRIEND if int(ring["team"]) == own_team else ENEMY
		(ring["material"] as StandardMaterial3D).albedo_color = Color(color, 0.6)


# Where each flag is and the capture regions it can be scored at, for the
# maps (Battlefront's: each flag its flag_icon in yellow; a capture region the
# objective circle in yellow while your side carries a flag):
# [{position: Vector2(x, z), color, kind, icon}]. `team_of`: a soldier's id
# -> their team (-1 if not known).
func map_markers(game: Dictionary, own_team: int, battlefield: Dictionary, team_of: Callable) -> Array:
	var out: Array = []
	var scoring := false
	for state: Dictionary in game.get("flags", []):
		var at: Vector3 = state["position"]
		out.append({"position": Vector2(at.x, at.z), "color": MARKER, "kind": "flag", "icon": "flag_icon"})
		var carrier := int(state.get("carrier", 0))
		if carrier != 0 and team_of.is_valid() and int(team_of.call(carrier)) == own_team:
			scoring = true
	if scoring:
		for capture: Dictionary in battlefield.get("flag_captures", []):
			if int(capture["team"]) == own_team:
				var at: Vector3 = capture["position"]
				out.append({"position": Vector2(at.x, at.z), "color": MARKER, "kind": "capture",
						"icon": "hud_objective_icon_circle"})
	return out


# Battlefront's flag of `side` ("neutral", "republic", ...): its pole model
# and its cloth banner together, standing or as carried; null if either
# wasn't exported.
func _bf2_flag(side: String, carried: bool) -> Node3D:
	var pole_name := "com_icon_%s_flag%s" % [side, "_carried" if carried else ""]
	var cloth_name := "com_icon_%s%s_cloth" % [side, "_carried" if carried else ""]
	var pole := _load(pole_name)
	var cloth := _load(cloth_name)
	if pole == null or cloth == null:
		return null
	var node := Node3D.new()
	node.name = pole_name
	node.add_child(pole.duplicate())
	node.add_child(cloth.duplicate())
	for mesh: Node in node.find_children("*", "GeometryInstance3D", true, false):
		(mesh as GeometryInstance3D).cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON
	return node


# The flags' models (out of the tree, copied for each flag) go with this:
# nodes left at exit crash the release build's shutdown
# (rendering/model_templates.gd).
func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE:
		for scene: Variant in _cache.values():
			if scene != null and is_instance_valid(scene):
				(scene as Node).free()
		_cache.clear()


func _load(name: String) -> Node3D:
	if _cache.has(name):
		return _cache[name]
	_cache[name] = null
	var path := ProjectSettings.globalize_path(MODELS + name + ".gltf")
	if not FileAccess.file_exists(path):
		return null
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(path, state) != OK:
		return null
	var scene := document.generate_scene(state) as Node3D
	_cache[name] = scene
	return scene


# Without Battlefront's models: a drawn pole and cloth.
func _drawn_flag(holder: Node3D, entry: Dictionary) -> void:
	var pole := MeshInstance3D.new()
	var pole_mesh := CylinderMesh.new()
	pole_mesh.top_radius = 0.03
	pole_mesh.bottom_radius = 0.03
	pole_mesh.height = 2.4
	pole.mesh = pole_mesh
	pole.position = Vector3(0, 1.2, 0)
	var metal := StandardMaterial3D.new()
	metal.albedo_color = Color(0.7, 0.7, 0.72)
	metal.metallic = 0.8
	pole.material_override = metal
	holder.add_child(pole)
	var cloth := MeshInstance3D.new()
	var cloth_mesh := BoxMesh.new()
	cloth_mesh.size = Vector3(0.9, 0.55, 0.02)
	cloth.mesh = cloth_mesh
	cloth.position = Vector3(0.47, 2.1, 0)
	var cloth_material := StandardMaterial3D.new()
	cloth_material.emission_enabled = true
	cloth_material.emission_energy_multiplier = 0.6
	cloth.material_override = cloth_material
	holder.add_child(cloth)
	entry["cloth"] = cloth_material
