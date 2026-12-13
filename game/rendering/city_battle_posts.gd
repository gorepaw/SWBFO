# A city battle's command posts in the open world (docs/CITY_BATTLES.md):
# Battlefront II's control zone model at each, a ring on the ground its
# capture radius across in its owner's color (white while nobody holds it,
# its holder's brightening as the charge fills, flashing while contested),
# and its owner's insignia over it (the hub's holograms: green for yours, red
# for the others'). Made when a battle shows up, freed when it's gone.
#
# While one is on, the Galaxies terminals in its area (swg_city.gd's group)
# are hidden, as the server hides the town's people.
extends Node3D

const CityBattleHud = preload("res://ui/city_battle_hud.gd")
const SwgCity = preload("res://rendering/swg_city.gd")

# Any battlefield's copy will do: they're all the one model.
const MODEL_DIRS := ["res://imported_assets/maps/cor1/models", "res://imported_assets/maps/dag1/models",
		"res://imported_assets/maps/dea1/models"]
const MODEL_FILE := "com_bldg_controlzone.gltf"
const HOLO_ID_BASE := -7_000_000  # hologram ids no entity uses
const HOLO_HEIGHT := 6.5

var hub_ui: Object  # hub_ui.gd: the holograms (null: none)

var _template: Node3D
var _template_tried := false
var _posts: Array = []         # [{root, ring, material}] by the battle's post index
var _town := ""
var _hidden_terminals: Array = []
var _time := 0.0


func _init() -> void:
	top_level = true  # (the posts' positions are the world's, whatever it hangs under)


func _exit_tree() -> void:
	_clear()
	if _template != null:
		_template.free()
		_template = null
		_template_tried = false


func update(battle: Dictionary, own_side: int, delta: float) -> void:
	_time += delta
	if battle.is_empty():
		if not _posts.is_empty() or not _hidden_terminals.is_empty():
			_clear()
		return
	var posts: Array = battle.get("posts", [])
	if str(battle.get("town", "")) != _town or posts.size() != _posts.size():
		_clear()
		_town = str(battle.get("town", ""))
		_build(posts)
		_hide_terminals(battle["center"], float(battle["area_radius"]))
	for i in posts.size():
		_show_post(i, posts[i], own_side)


func _build(posts: Array) -> void:
	for p: Dictionary in posts:
		var root := Node3D.new()
		root.name = "CityPost"
		root.position = p["position"]
		add_child(root)
		var model := _model()
		if model != null:
			root.add_child(model)
		var material := StandardMaterial3D.new()
		material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		material.cull_mode = BaseMaterial3D.CULL_DISABLED
		var ring_mesh := TorusMesh.new()
		var radius := float(p.get("radius", 8.0))
		ring_mesh.inner_radius = radius - 0.15
		ring_mesh.outer_radius = radius + 0.15
		ring_mesh.rings = 48
		ring_mesh.ring_segments = 6
		var ring := MeshInstance3D.new()
		ring.mesh = ring_mesh
		ring.material_override = material
		ring.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		ring.position = Vector3.UP * 0.25
		root.add_child(ring)
		_posts.append({"root": root, "ring": ring, "material": material})


func _show_post(i: int, p: Dictionary, own_side: int) -> void:
	var post: Dictionary = _posts[i]
	var owner := int(p.get("owner", -1))
	var holder := int(p.get("holder", -1))
	var color := Color(0.9, 0.9, 0.9, 0.55)
	if owner >= 0:
		color = Color(CityBattleHud.side_color(owner), 0.75)
	elif holder >= 0:
		color = Color(0.9, 0.9, 0.9, 0.55).lerp(Color(CityBattleHud.side_color(holder), 0.75),
				clampf(float(p.get("charge", 0.0)), 0.0, 1.0))
	if bool(p.get("contested", false)) and fmod(_time, 0.6) < 0.3:
		color = Color(1, 1, 1, 0.9)
	(post["material"] as StandardMaterial3D).albedo_color = color
	if hub_ui != null:
		hub_ui.show_combat_hologram(HOLO_ID_BASE - i, post["root"], CityBattleHud.insignia(owner),
				owner >= 0 and owner == own_side, true, HOLO_HEIGHT)


func _model() -> Node3D:
	if not _template_tried:
		_template_tried = true
		for dir: String in MODEL_DIRS:
			var path := dir.path_join(MODEL_FILE)
			if not FileAccess.file_exists(path):
				continue
			var document := GLTFDocument.new()
			var state := GLTFState.new()
			if document.append_from_file(ProjectSettings.globalize_path(path), state) == OK:
				_template = document.generate_scene(state) as Node3D
				break
	return _template.duplicate() as Node3D if _template != null else null


func _hide_terminals(center: Vector3, radius: float) -> void:
	if not is_inside_tree():
		return
	for node: Node in get_tree().get_nodes_in_group(SwgCity.TERMINALS_GROUP):
		var n := node as Node3D
		if n == null or not n.visible:
			continue
		var at := n.global_position
		if Vector2(at.x - center.x, at.z - center.z).length() <= radius:
			n.visible = false
			_hidden_terminals.append(n)


func _clear() -> void:
	for i in _posts.size():
		if hub_ui != null:
			hub_ui.forget_hologram(HOLO_ID_BASE - i)
		var root: Variant = _posts[i]["root"]
		if is_instance_valid(root):
			(root as Node).queue_free()
	_posts.clear()
	for n: Variant in _hidden_terminals:
		if is_instance_valid(n):
			(n as Node3D).visible = true
	_hidden_terminals.clear()
	_town = ""
