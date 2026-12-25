# A city battle's command posts in the open world (docs/CITY_BATTLES.md):
# Battlefront II's control zone model at each, with its hologram exactly as
# in a queued battle (post_hologram.gd: the owner's insignia, or the
# capturer's, turning over an inverted cone of light), in its owner's color
# (CityBattleHud.side_color: the Empire's blue to its own, red to the rest),
# white while nobody holds it or it's contested. Made when a battle shows
# up, freed when it's gone.
#
# While one is on, the Galaxies terminals in its area (swg_city.gd's group)
# are hidden, as the server hides the town's people: looked for again every
# REHIDE_SECONDS (a structure drawn after it came, the town's own shuttleport
# for one joining mid-battle). A player-owned structure's are never the
# town's (structures_view.gd's OWNED), so they stay.
extends Node3D

const CityBattleHud = preload("res://ui/city_battle_hud.gd")
const SwgCity = preload("res://rendering/swg_city.gd")
const PostHologram = preload("res://rendering/post_hologram.gd")

# Any battlefield's copy will do: they're all the one model.
const MODEL_DIRS := ["res://imported_assets/maps/cor1/models", "res://imported_assets/maps/dag1/models",
		"res://imported_assets/maps/dea1/models"]
const MODEL_FILE := "com_bldg_controlzone.gltf"
const REHIDE_SECONDS := 2.0
const StructuresView = preload("res://rendering/structures_view.gd")
const Bf2Props = preload("res://rendering/bf2_props.gd")
var hub_ui: Object  # hub_ui.gd (unused now: the posts draw their own holograms)

var _template: Node3D
var _template_tried := false
var _posts: Array = []         # [{root, hologram}] by the battle's post index
var _holo := {}                # PostHologram.any_map_spec(): {spec, dir}
var _holo_tried := false
var _town := ""
var _hidden_terminals: Array = []
var _time := 0.0
var _rehide_at := 0.0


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
		_rehide_at = _time + REHIDE_SECONDS
	elif _time >= _rehide_at:
		_hide_terminals(battle["center"], float(battle["area_radius"]))
		_drop_doubled_models()
		_rehide_at = _time + REHIDE_SECONDS
	for i in posts.size():
		_show_post(i, posts[i], own_side)


func _build(posts: Array) -> void:
	for p: Dictionary in posts:
		var root := Node3D.new()
		root.name = "CityPost"
		root.position = p["position"]
		add_child(root)
		# (A player city's command post stands there already, Part 7: its
		# model is the structure's, the hologram this one's.)
		var model: Node3D = null if _structure_post_at(root.position) else _model()
		if model != null:
			root.add_child(model)
		if not _holo_tried:
			_holo_tried = true
			_holo = PostHologram.any_map_spec()
		var hologram := PostHologram.make(root, Vector3.ZERO, _holo["spec"], _holo["dir"]) if not _holo.is_empty() else {}
		_posts.append({"root": root, "hologram": hologram, "model": model})


func _show_post(i: int, p: Dictionary, own_side: int) -> void:
	var hologram: Dictionary = _posts[i]["hologram"]
	if hologram.is_empty():
		return
	# As a queued battle's (battle_ui.gd _update_hologram), in the sides' colors.
	var owner := int(p.get("owner", -1))
	var shown := owner if owner >= 0 else int(p.get("holder", -1))
	var color := BattleUI.NEUTRAL_COLOR
	if owner >= 0:
		color = CityBattleHud.side_color(owner, own_side)
	if bool(p.get("contested", false)):
		color = BattleUI.NEUTRAL_COLOR
	PostHologram.update(hologram, CityBattleHud.insignia(shown) if shown >= 0 else "", color, _time)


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


# Whether a structure's Battlefront II prop (a player city's command post)
# stands within a meter and a half of `at`.
func _structure_post_at(at: Vector3) -> bool:
	if not is_inside_tree():
		return false
	for node: Node in get_tree().get_nodes_in_group(Bf2Props.GROUP):
		var n := node as Node3D
		if n != null and Vector2(n.global_position.x - at.x, n.global_position.z - at.z).length() < 1.5:
			return true
	return false


# A command post drawn after the battle came (joined mid-battle): this
# post's model goes, the structure's stays.
func _drop_doubled_models() -> void:
	for post: Dictionary in _posts:
		var model: Variant = post.get("model")
		if model != null and is_instance_valid(model) and _structure_post_at((post["root"] as Node3D).position):
			(model as Node).queue_free()
			post["model"] = null


func _hide_terminals(center: Vector3, radius: float) -> void:
	if not is_inside_tree():
		return
	for node: Node in get_tree().get_nodes_in_group(SwgCity.TERMINALS_GROUP):
		var n := node as Node3D
		if n == null or not n.visible or n.has_meta(StructuresView.OWNED):
			continue
		var at := n.global_position
		if Vector2(at.x - center.x, at.z - center.z).length() <= radius:
			n.visible = false
			_hidden_terminals.append(n)


func _clear() -> void:
	for i in _posts.size():
		var root: Variant = _posts[i]["root"]
		if is_instance_valid(root):
			(root as Node).queue_free()
	_posts.clear()
	for n: Variant in _hidden_terminals:
		if is_instance_valid(n):
			(n as Node3D).visible = true
	_hidden_terminals.clear()
	_town = ""
