# Player structures (docs/HOUSING.md) as the server sends them
# (SwbfoClient.get_structures): each drawn from its export
# (imported_assets/structures/<type>.objects.json, swgtool export-structures)
# with the town's buildings (SwgCity.add_objects, moved to where it stands),
# the terrain under it flattened (SwgTerrainStreamer.apply_patches) and the
# flora in its clear circle gone (SwgFlora.set_clearings). What it stops is
# the core's (structures.h: the client's World has it as the server's does),
# so nothing here collides.
extends RefCounted

const SwgCity = preload("res://rendering/swg_city.gd")
const EXPORT_DIR := "res://imported_assets/structures/"

var _revision := -1
var _drawn := {}  # structure id (String) -> true


# Brings the drawn structures in step with the client's, under `world`.
# Returns whether any changed (the session gathers its doors and rooms
# again).
func update(client: Object, world: Node3D, streamer: Object, flora: Object) -> bool:
	var revision := int(client.get_structure_revision())
	if revision == _revision:
		return false
	_revision = revision
	var standing := {}
	var clearings: Array[Vector3] = []
	for s: Dictionary in client.get_structures():
		var id := str(s["id"])
		var at: Vector3 = s["position"]
		standing[id] = true
		if float(s["clear_radius"]) > 0.0:
			clearings.append(Vector3(at.x, at.z, float(s["clear_radius"])))
		if _drawn.has(id):
			continue
		_drawn[id] = true
		var prefix := EXPORT_DIR + str(s["type"])
		if not SwgCity.has_city(prefix):
			printerr("structure ", s["type"], " isn't exported (tools/assets/rebuild_imported_assets.py)")
			continue
		var placed_at := Transform3D(Basis(Vector3.UP, float(s["yaw"])), at)
		SwgCity.add_objects(world, prefix, true, Vector2.ZERO, -1.0, false, placed_at, id)
	var gone := {}
	for id: String in _drawn.keys():
		if not standing.has(id):
			gone[id] = true
			_drawn.erase(id)
	if not gone.is_empty():
		for node: Node in world.get_children():
			if node.has_meta(SwgCity.STRUCTURE) and gone.has(str(node.get_meta(SwgCity.STRUCTURE))):
				node.queue_free()
	var changed := Rect2()
	if streamer != null:
		changed = streamer.apply_patches(client.get_terrain_patches())
	if flora != null:
		flora.set_clearings(clearings, changed)
	return true


# Forgets what it drew (a new world: its nodes went with the old).
func reset() -> void:
	_revision = -1
	_drawn.clear()
