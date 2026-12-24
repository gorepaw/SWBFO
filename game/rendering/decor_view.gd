# Decor in player structures (docs/HOUSING.md, Part 2) as the server sends
# it (SwbfoClient.get_decor): each piece drawn from its export
# (imported_assets/decor/<item id>.objects.json, swgtool export-decor),
# where it stands in its structure, lit by its room's lights as the town's
# furniture is (SwgCity._light_furniture, with the building
# structures_view drew). Decor has no collision: nothing here stops anyone.
extends RefCounted

const SwgCity = preload("res://rendering/swg_city.gd")
const ModelTemplates = preload("res://rendering/model_templates.gd")
const EXPORT_DIR := "res://imported_assets/decor/"
const DRAW_DISTANCE := 150.0  # as furniture in a town's rooms
const PIECE := &"decor_piece"  # a drawn piece's meta: its id

var _revision := -1
var _drawn := {}  # piece id -> {node, key}
var _cells := {}  # a building's file -> its cells (SwgCity._light_furniture's)
static var _models := {}  # item id -> {model (Node3D template, or null), transform (its object's)}


# Brings the drawn decor in step with the client's, under `world`. Returns
# whether any changed.
func update(client: Object, world: Node3D) -> bool:
	var revision := int(client.get_decor_revision())
	if revision == _revision:
		return false
	_revision = revision
	var seen := {}
	for structure: Dictionary in client.get_decor():
		var placed_at := Transform3D(Basis(Vector3.UP, float(structure["yaw"])), structure["position"])
		var building := _building_of(world, str(structure["structure"]))
		for piece: Dictionary in structure["pieces"]:
			var id := int(piece["id"])
			seen[id] = true
			var key := "%s|%s|%s|%s|%s|%s|%s" % [piece["def_id"], piece["local"], piece["yaw"], piece["pitch"],
					piece["roll"], structure["position"], structure["yaw"]]
			if _drawn.has(id) and str(_drawn[id]["key"]) == key and is_instance_valid(_drawn[id]["node"]):
				continue
			_free(id)
			var node := make_piece(str(piece["def_id"]))
			if node == null:
				_drawn[id] = {"node": null, "key": key}
				continue
			node.transform = placed_at * piece_transform(piece) * node.transform
			node.set_meta(PIECE, id)
			world.add_child(node)
			if building != null:
				SwgCity._light_furniture(node, building, str(building.get_meta(SwgCity.BUILDING_FILE)),
						int(piece["cell"]), _cells)
			_drawn[id] = {"node": node, "key": key}
	for id: int in _drawn.keys():
		if not seen.has(id):
			_free(id)
	return true


# A piece's turn and place in its structure's space.
static func piece_transform(piece: Dictionary) -> Transform3D:
	var turn := Basis.from_euler(Vector3(float(piece["pitch"]), float(piece["yaw"]), float(piece["roll"])))
	return Transform3D(turn, piece["local"])


# A new copy of an item's look (its export's transform already on it), or
# null if it has none.
static func make_piece(def_id: String) -> Node3D:
	if not _models.has(def_id):
		_models[def_id] = _load(def_id)
	var entry: Dictionary = _models[def_id]
	if entry["model"] == null:
		return null
	var node := (entry["model"] as Node3D).duplicate() as Node3D
	node.transform = entry["transform"]
	return node


static func _load(def_id: String) -> Dictionary:
	var path := EXPORT_DIR + def_id + ".objects.json"
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(path)) if FileAccess.file_exists(path) else null
	if not parsed is Dictionary or (parsed["objects"] as Array).is_empty():
		printerr("decor ", def_id, " isn't exported (tools/assets/rebuild_imported_assets.py)")
		return {"model": null, "transform": Transform3D.IDENTITY}
	# One object: the piece (several only for a piece made of parts).
	var holder := Node3D.new()
	for object: Dictionary in parsed["objects"]:
		var model := SwgCity._load_model(EXPORT_DIR.path_join(str(object["model"])))
		if model == null:
			continue
		var b: Array = object["basis"]
		var p: Array = object["position"]
		model.transform = Transform3D(Basis(Vector3(b[0], b[3], b[6]), Vector3(b[1], b[4], b[7]), Vector3(b[2], b[5], b[8])),
				Vector3(p[0], p[1], p[2]))
		holder.add_child(model)
	if holder.get_child_count() == 0:
		holder.free()
		return {"model": null, "transform": Transform3D.IDENTITY}
	SwgCity._set_draw_distance(holder, DRAW_DISTANCE)
	return {"model": ModelTemplates.keep(holder), "transform": Transform3D.IDENTITY}


static func _building_of(world: Node3D, structure: String) -> Node3D:
	for node: Node in world.get_children():
		if node.has_meta(SwgCity.BUILDING_FILE) and str(node.get_meta(SwgCity.STRUCTURE, "")) == structure \
				and not node.is_queued_for_deletion():
			return node as Node3D
	return null


# The piece drawn for an id (null if none).
func node_of(id: int) -> Node3D:
	var entry: Variant = _drawn.get(id)
	if entry == null or not is_instance_valid(entry["node"]):
		return null
	return entry["node"]


func _free(id: int) -> void:
	var entry: Variant = _drawn.get(id)
	if entry != null and entry["node"] != null and is_instance_valid(entry["node"]):
		(entry["node"] as Node).queue_free()
	_drawn.erase(id)


# Forgets what it drew (a new world: its nodes went with the old).
func reset() -> void:
	_revision = -1
	_drawn.clear()
	_cells.clear()
