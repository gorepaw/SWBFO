# Placing a structure from its deed (docs/HOUSING.md, Deeds and placement):
# a see-through ghost of its outside stands in front of the player, its
# ground outlined green where it may go and red where it may not, with why
# ("too close to Anchorhead") over it. The server decides: while the ghost
# moves it's asked (SwbfoClient.place_structure, check_only) a few times a
# second, and a click puts it up. R turns it a quarter turn (Galaxies'
# footprints are grids), the wheel moves it nearer or farther, Escape or the
# right button gives up.
extends RefCounted

const SwgCity = preload("res://rendering/swg_city.gd")
const EXPORT_DIR := "res://imported_assets/structures/"
const ASK_EVERY := 0.25  # seconds between checks while it moves
const GREEN := Color(0.3, 1.0, 0.45, 0.35)
const RED := Color(1.0, 0.3, 0.25, 0.35)

var _item_id := 0
var _type: Dictionary = {}
var _root: Node3D = null
var _ghost: Node3D = null
var _ground: MeshInstance3D = null
var _label: Label3D = null
var _material: StandardMaterial3D = null
var _quarter := 0
var _distance := 0.0
var _min_distance := 0.0
var _at := Vector3.ZERO
var _asked_at := Vector3(INF, INF, INF)
var _asked_quarter := -1
var _ask_cd := 0.0
var _ok := false
var _reason := "Checking..."
var _waiting_place := false


func active() -> bool:
	return _root != null


# Starts placing `item_id`, the deed for `type` (SwbfoClient.get_structure_type),
# under `parent` (the world). The player faces `yaw`.
func begin(parent: Node3D, item_id: int, type: Dictionary, yaw: float) -> void:
	cancel()
	if type.is_empty():
		return
	_item_id = item_id
	_type = type
	var reach := maxf(maxf(-float(type["min_x"]), float(type["max_x"])), maxf(-float(type["min_z"]), float(type["max_z"])))
	_min_distance = reach + 2.0
	_distance = reach + 4.0
	# Its +Z side (its door, mostly) toward the player.
	_quarter = posmod(int(round(yaw / (PI / 2.0))), 4)
	_root = Node3D.new()
	_root.name = "PlacementGhost"
	parent.add_child(_root)
	_ghost = Node3D.new()
	_root.add_child(_ghost)
	var prefix := EXPORT_DIR + str(type["id"])
	if SwgCity.has_city(prefix):
		SwgCity.add_objects(_ghost, prefix, false, Vector2.ZERO, -1.0, true)
		_see_through(_ghost)
	# Its ground, outlined.
	_material = StandardMaterial3D.new()
	_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	_material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	_material.cull_mode = BaseMaterial3D.CULL_DISABLED
	_material.albedo_color = RED
	var box := BoxMesh.new()
	box.size = Vector3(float(type["max_x"]) - float(type["min_x"]), 0.6, float(type["max_z"]) - float(type["min_z"]))
	_ground = MeshInstance3D.new()
	_ground.mesh = box
	_ground.material_override = _material
	_ground.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	_ground.position = Vector3((float(type["min_x"]) + float(type["max_x"])) * 0.5, 0.2,
			(float(type["min_z"]) + float(type["max_z"])) * 0.5)
	_root.add_child(_ground)
	_label = Label3D.new()
	_label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	_label.no_depth_test = true
	_label.fixed_size = true
	_label.pixel_size = 0.0015
	_label.font_size = 28
	_label.outline_size = 8
	_label.position = Vector3(0, maxf(4.0, float(type.get("top", 4.0)) + 1.5), 0)
	_root.add_child(_label)
	_ok = false
	_reason = "Checking..."
	_asked_quarter = -1
	_waiting_place = false


func cancel() -> void:
	if _root != null:
		_root.queue_free()
	_root = null
	_ghost = null
	_ground = null
	_label = null
	_item_id = 0
	_waiting_place = false


func turn() -> void:
	_quarter = (_quarter + 1) % 4


func push(meters: float) -> void:
	_distance = clampf(_distance + meters, _min_distance, _min_distance + 40.0)


# Asks for it to go up where the ghost stands (if the last answer was yes).
# Returns why not, or "".
func confirm(client: Object) -> String:
	if not active() or _waiting_place:
		return ""
	if not _ok:
		return _reason
	client.place_structure(_item_id, _at, _quarter, false)
	_waiting_place = true
	return ""


# Each frame: follows the player (at `from`, facing `yaw`), asks the server,
# and shows its answer. Returns what to tell the player once placed or
# refused on the click ("" otherwise); it's over when active() is false.
func update(delta: float, client: Object, terrain: Object, from: Vector3, yaw: float) -> String:
	if not active():
		return ""
	var ahead := Vector3(-sin(yaw), 0.0, -cos(yaw)) * _distance
	_at = Vector3(roundf(from.x + ahead.x), 0.0, roundf(from.z + ahead.z))
	_at.y = float(terrain.height_at(_at.x, _at.z)) if terrain != null else from.y
	_root.global_transform = Transform3D(Basis(Vector3.UP, _quarter * PI / 2.0), _at)
	var said := ""
	var reply: Dictionary = client.take_place_reply()
	if not reply.is_empty():
		if _waiting_place:
			_waiting_place = false
			if bool(reply.get("placed", false)):
				said = "%s: going up." % str(_type.get("name", "Structure"))
				cancel()
				return said
			said = "Can't place it here: %s." % str(reply.get("reason", ""))
		_ok = bool(reply.get("ok", false))
		_reason = str(reply.get("reason", ""))
	_ask_cd -= delta
	var moved := _at.distance_to(_asked_at) > 0.5 or _quarter != _asked_quarter
	if moved and _ask_cd <= 0.0 and not _waiting_place:
		_ask_cd = ASK_EVERY
		_asked_at = _at
		_asked_quarter = _quarter
		client.place_structure(_item_id, _at, _quarter, true)
	_material.albedo_color = GREEN if _ok else RED
	var name := str(_type.get("name", "Structure"))
	var lots := int(_type.get("lots", 1))
	_label.modulate = Color(0.75, 1.0, 0.8) if _ok else Color(1.0, 0.6, 0.55)
	_label.text = "%s (%d lot%s)\n%s\nClick: place   R: turn   Wheel: nearer/farther   Esc: cancel" % [
			name, lots, "" if lots == 1 else "s",
			"Here is fine." if _ok else ("Can't place: " + _reason if _reason != "" else "Checking...")]
	return said


static func _see_through(node: Node) -> void:
	if node is GeometryInstance3D:
		(node as GeometryInstance3D).transparency = 0.55
		(node as GeometryInstance3D).cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	for child in node.get_children():
		_see_through(child)
