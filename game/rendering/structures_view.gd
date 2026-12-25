# Player structures (docs/HOUSING.md) as the server sends them
# (SwbfoClient.get_structures): each drawn from its export
# (imported_assets/structures/<type>.objects.json, swgtool export-structures)
# with the town's buildings (SwgCity.add_objects, moved to where it stands),
# the terrain under it flattened (SwgTerrainStreamer.apply_patches) and the
# flora in its clear circle gone (SwgFlora.set_clearings). What it stops is
# the core's (structures.h: the client's World has it as the server's does),
# so nothing here collides. While one is building (H2) its construction
# site is drawn (<type>_construction, where it was exported), and the
# structure itself once it stands.
extends RefCounted

const SwgCity = preload("res://rendering/swg_city.gd")
const Bf2Props = preload("res://rendering/bf2_props.gd")
const EXPORT_DIR := "res://imported_assets/structures/"
# The meta a player-owned structure's objects carry (a town's own, its
# shuttleport, is owned by no one): a city battle never hides their
# terminals (city_battle_posts.gd).
const OWNED := &"structure_owned"

var _revision := -1
var _drawn := {}  # structure id (String) -> what's drawn: "site" or "built"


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
		var prefix := EXPORT_DIR + str(s["type"])
		var look := "built"
		if str(s.get("state", "standing")) == "building" and SwgCity.has_city(prefix + "_construction"):
			look = "site"
			prefix += "_construction"
		# Where it stands too: one moved (docs/HOUSING.md, Placement overhaul) is drawn again.
		look += "|%s|%s" % [at, s["yaw"]]
		if str(_drawn.get(id, "")) == look:
			continue
		if _drawn.has(id):
			_remove(world, {id: true})  # its site, finished, or moved
		_drawn[id] = look
		# A Battlefront II model (a command post, docs/CITY_BATTLES.md Part 7): no export.
		var type: Dictionary = client.get_structure_type(str(s["type"])) if client.has_method("get_structure_type") else {}
		# Ground alone (a city's landing pad): its marks are the world's pads'.
		if bool(type.get("ground_only", false)):
			continue
		var bf2 := str(type.get("model", ""))
		if bf2 != "":
			var prop := Bf2Props.model(bf2)
			if prop == null:
				printerr("structure ", s["type"], ": no exported map has ", bf2)
				continue
			prop.transform = Transform3D(Basis(Vector3.UP, float(s["yaw"])), at)
			prop.set_meta(SwgCity.STRUCTURE, id)
			if str(s.get("owner", "")) != "":
				prop.set_meta(OWNED, true)
			prop.add_to_group(Bf2Props.GROUP)
			world.add_child(prop)
			continue
		if not SwgCity.has_city(prefix):
			printerr("structure ", s["type"], " isn't exported (tools/assets/rebuild_imported_assets.py)")
			continue
		var placed_at := Transform3D(Basis(Vector3.UP, float(s["yaw"])), at)
		var first := world.get_child_count()
		SwgCity.add_objects(world, prefix, true, Vector2.ZERO, -1.0, false, placed_at, id)
		if str(s.get("owner", "")) != "":
			for i in range(first, world.get_child_count()):
				world.get_child(i).set_meta(OWNED, true)
	var gone := {}
	for id: String in _drawn.keys():
		if not standing.has(id):
			gone[id] = true
			_drawn.erase(id)
	if not gone.is_empty():
		_remove(world, gone)
	var changed := Rect2()
	if streamer != null:
		changed = streamer.apply_patches(client.get_terrain_patches())
	if flora != null:
		flora.set_clearings(clearings, changed)
	return true


static func _remove(world: Node3D, ids: Dictionary) -> void:
	for node: Node in world.get_children():
		if node.has_meta(SwgCity.STRUCTURE) and ids.has(str(node.get_meta(SwgCity.STRUCTURE))):
			node.queue_free()


# Forgets what it drew (a new world: its nodes went with the old).
func reset() -> void:
	_revision = -1
	_drawn.clear()
