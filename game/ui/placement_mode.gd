# Placing a structure (docs/HOUSING.md, Deeds and placement; Placement
# overhaul): a see-through ghost of its outside stands where the crosshair
# meets the ground, its ground outlined green where it may go and red where
# it may not, with why ("too close to Anchorhead") over it and what's in the
# way marked (a ring round a keepout, a post on a spot). The server decides:
# while the ghost moves it's asked (SwbfoClient.request_placement,
# check_only) a few times a second, and a click does it.
#
# Three ways in: a deed used from the inventory (begin), a placed structure
# moved (begin_move: its owner's house, or anything for a Game Master), and
# a Game Master's build without a deed (begin_build). R turns it a quarter
# turn (Galaxies' footprints are grids); a Game Master also turns it freely,
# Q and E by 15 degrees (Shift: 1). The wheel stops following the crosshair
# and moves it nearer or farther in front instead; T follows the crosshair
# again. Escape or the right button gives up.
extends RefCounted

const SwgCity = preload("res://rendering/swg_city.gd")
const EXPORT_DIR := "res://imported_assets/structures/"
const ASK_EVERY := 0.25  # seconds between checks while it moves
const GREEN := Color(0.3, 1.0, 0.45, 0.35)
const RED := Color(1.0, 0.3, 0.25, 0.35)
const MARK := Color(1.0, 0.45, 0.2, 0.85)
const REACH := 64.0          # the server's place_reach: a player's
const BUILDER_REACH := 300.0 # a Game Master's (builder_reach)
const FINE_TURN := PI / 12.0 # Q and E, a Game Master's (15 degrees; Shift: 1)

var _item_id := 0
var _move_id := 0
var _build_type := ""
var _owner := ""
var _builder := false  # a Game Master's: turns freely, reaches far
var _type: Dictionary = {}
var _root: Node3D = null
var _ghost: Node3D = null
var _ground: MeshInstance3D = null
var _label: Label3D = null
var _material: StandardMaterial3D = null
var _marker: Node3D = null
var _marker_ring: MeshInstance3D = null
var _marker_post: MeshInstance3D = null
var _yaw := 0.0
var _quarter := 0  # (_yaw in quarter turns, for the tests that read it)
var _distance := 0.0
var _min_distance := 0.0
var _follow_crosshair := true
var _at := Vector3.ZERO
var _asked_at := Vector3(INF, INF, INF)
var _asked_yaw := INF
var _ask_cd := 0.0
var _ok := false
var _reason := "Checking..."
var _waiting_place := false


func active() -> bool:
	return _root != null


# Starts placing `item_id`, the deed for `type` (SwbfoClient.get_structure_type),
# under `parent` (the world). The player faces `yaw`.
func begin(parent: Node3D, item_id: int, type: Dictionary, yaw: float) -> void:
	_start(parent, type, yaw)
	_item_id = item_id


# Starts moving structure `id` (of `type`), standing at `at` facing `facing`;
# `builder`: a Game Master's move (any angle, far).
func begin_move(parent: Node3D, id: int, type: Dictionary, at: Vector3, facing: float, builder: bool) -> void:
	_start(parent, type, facing, builder)
	if not active():
		return
	_move_id = id
	_yaw = facing
	_at = at
	_follow_crosshair = true


# Starts a Game Master's build of `type`, given to `owner` (a player's name;
# "" the world's).
func begin_build(parent: Node3D, type: Dictionary, owner: String, yaw: float) -> void:
	_start(parent, type, yaw, true)
	if not active():
		return
	_build_type = str(type["id"])
	_owner = owner


func _start(parent: Node3D, type: Dictionary, yaw: float, builder := false) -> void:
	cancel()
	if type.is_empty():
		return
	_type = type
	_builder = builder
	var reach := maxf(maxf(-float(type["min_x"]), float(type["max_x"])), maxf(-float(type["min_z"]), float(type["max_z"])))
	_min_distance = reach + 2.0
	_distance = reach + 4.0
	# A city ship floats (docs/CITY_BATTLES.md Part 8): it goes up over you,
	# its ground outlined under it, in the server's reach.
	var lift := float(type.get("float_height", 0.0))
	if lift > 0.0:
		_min_distance = 8.0
		_distance = 16.0
	# Its +Z side (its door, mostly) toward the player.
	_quarter = posmod(int(round(yaw / (PI / 2.0))), 4)
	_yaw = _quarter * PI / 2.0
	_follow_crosshair = true
	_root = Node3D.new()
	_root.name = "PlacementGhost"
	parent.add_child(_root)
	_ghost = Node3D.new()
	_root.add_child(_ghost)
	var prefix := EXPORT_DIR + str(type["id"])
	if str(type.get("model", "")) != "":
		# A Battlefront II model (a command post): no Galaxies export.
		var prop := preload("res://rendering/bf2_props.gd").model(str(type["model"]))
		if prop != null:
			_ghost.add_child(prop)
			_see_through(_ghost)
	elif SwgCity.has_city(prefix):
		SwgCity.add_objects(_ghost, prefix, false, Vector2.ZERO, -1.0, true)
		_see_through(_ghost)
	_ghost.position.y = lift
	# Its ground, outlined.
	_material = _flat_material(RED)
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
	_label.position = Vector3(0, maxf(4.0, float(type.get("top", 4.0)) + 1.5) + lift, 0)
	_root.add_child(_label)
	# What's in the way, when the server says where: a ring round a keepout,
	# a post on a spot. In the world, not under the ghost.
	_marker = Node3D.new()
	_marker.name = "PlacementBlocker"
	_marker.visible = false
	parent.add_child(_marker)
	var ring := TorusMesh.new()
	ring.inner_radius = 0.96
	ring.outer_radius = 1.0
	ring.rings = 64
	_marker_ring = MeshInstance3D.new()
	_marker_ring.mesh = ring
	_marker_ring.material_override = _flat_material(MARK)
	_marker_ring.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	_marker.add_child(_marker_ring)
	var post := CylinderMesh.new()
	post.top_radius = 0.25
	post.bottom_radius = 0.25
	post.height = 12.0
	_marker_post = MeshInstance3D.new()
	_marker_post.mesh = post
	_marker_post.position = Vector3(0, 6.0, 0)
	_marker_post.material_override = _flat_material(MARK)
	_marker_post.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	_marker.add_child(_marker_post)
	_ok = false
	_reason = "Checking..."
	_asked_yaw = INF
	_waiting_place = false


func cancel() -> void:
	if _root != null:
		_root.queue_free()
	if _marker != null:
		_marker.queue_free()
	_root = null
	_ghost = null
	_ground = null
	_label = null
	_marker = null
	_item_id = 0
	_move_id = 0
	_build_type = ""
	_owner = ""
	_builder = false
	_waiting_place = false


# R: a quarter turn.
func turn() -> void:
	_yaw = fposmod(snappedf(_yaw, PI / 2.0) + PI / 2.0, TAU)
	_quarter = posmod(int(round(_yaw / (PI / 2.0))), 4)


# Q and E (a Game Master's): `steps` of 15 degrees, or of 1 with `fine`.
func turn_freely(steps: int, fine: bool) -> void:
	if not _builder:
		turn()
		return
	_yaw = fposmod(_yaw + steps * (deg_to_rad(1.0) if fine else FINE_TURN), TAU)
	_quarter = posmod(int(round(_yaw / (PI / 2.0))), 4)


func builder() -> bool:
	return _builder


# The wheel: in front of the player, nearer or farther (no longer at the crosshair).
func push(meters: float) -> void:
	_follow_crosshair = false
	var most := BUILDER_REACH - 2.0 if _builder else minf(_min_distance + 40.0, REACH - 2.0)
	_distance = clampf(_distance + meters, _min_distance, maxf(_min_distance, most))


# T: at the crosshair again.
func follow_crosshair() -> void:
	_follow_crosshair = true


# Asks for it to be done where the ghost stands (if the last answer was yes).
# Returns why not, or "".
func confirm(client: Object) -> String:
	if not active() or _waiting_place:
		return ""
	if not _ok:
		return _reason
	client.request_placement(_request(false))
	_waiting_place = true
	return ""


func _request(check_only: bool) -> Dictionary:
	return {"item_id": _item_id, "move": _move_id, "type": _build_type, "owner": _owner,
			"at": _at, "yaw": _yaw, "check_only": check_only}


# Where the crosshair (`camera`'s middle) meets the ground, within `reach` of
# `from`; or nothing (looking up, or past the reach).
static func crosshair_ground(camera: Camera3D, terrain: Object, from: Vector3, reach: float) -> Variant:
	if camera == null or terrain == null:
		return null
	var origin := camera.global_position
	var forward := -camera.global_basis.z
	var far := reach + origin.distance_to(from) + 20.0
	var step := 1.0
	var last := 0.0
	var t := step
	while t <= far:
		var p := origin + forward * t
		if p.y <= float(terrain.height_at(p.x, p.z)):
			# Narrowed down between the last step above and this one below.
			var lo := last
			var hi := t
			for i in 12:
				var mid := (lo + hi) * 0.5
				var q := origin + forward * mid
				if q.y <= float(terrain.height_at(q.x, q.z)):
					hi = mid
				else:
					lo = mid
			var hit := origin + forward * hi
			if Vector2(hit.x - from.x, hit.z - from.z).length() > reach:
				return null
			return hit
		last = t
		t += step
	return null


# Each frame: follows the crosshair (or the player, at `from` facing `yaw`),
# asks the server, and shows its answer. Returns what to tell the player once
# done or refused on the click ("" otherwise); it's over when active() is false.
func update(delta: float, client: Object, terrain: Object, from: Vector3, yaw: float, camera: Camera3D = null) -> String:
	if not active():
		return ""
	var reach := (BUILDER_REACH if _builder else REACH) - 1.0
	var aimed: Variant = crosshair_ground(camera, terrain, from, reach) if _follow_crosshair else null
	if aimed != null:
		_at = Vector3(roundf((aimed as Vector3).x), 0.0, roundf((aimed as Vector3).z))
	else:
		var ahead := Vector3(-sin(yaw), 0.0, -cos(yaw)) * _distance
		_at = Vector3(roundf(from.x + ahead.x), 0.0, roundf(from.z + ahead.z))
	_at.y = float(terrain.height_at(_at.x, _at.z)) if terrain != null else from.y
	_root.global_transform = Transform3D(Basis(Vector3.UP, _yaw), _at)
	var said := ""
	var reply: Dictionary = client.take_place_reply()
	if not reply.is_empty():
		if _waiting_place:
			_waiting_place = false
			if bool(reply.get("placed", false)):
				said = _done_text()
				cancel()
				return said
			said = "Can't place it here: %s." % str(reply.get("reason", ""))
		_ok = bool(reply.get("ok", false))
		_reason = str(reply.get("reason", ""))
		_show_blocker(reply)
	_ask_cd -= delta
	var moved := _at.distance_to(_asked_at) > 0.5 or not is_equal_approx(_yaw, _asked_yaw)
	if moved and _ask_cd <= 0.0 and not _waiting_place:
		_ask_cd = ASK_EVERY
		_asked_at = _at
		_asked_yaw = _yaw
		client.request_placement(_request(true))
	_material.albedo_color = GREEN if _ok else RED
	if _ok and _marker != null:
		_marker.visible = false
	_label.modulate = Color(0.75, 1.0, 0.8) if _ok else Color(1.0, 0.6, 0.55)
	_label.text = "%s\n%s\n%s" % [_title(),
			"Here is fine." if _ok else ("Can't place: " + _reason if _reason != "" else "Checking..."), _keys()]
	return said


func _title() -> String:
	var name := str(_type.get("name", "Structure"))
	if _move_id != 0:
		return "Moving %s" % name
	if _build_type != "":
		return "%s (Game Master: %s)" % [name, _owner if _owner != "" else "the world's"]
	var lots := int(_type.get("lots", 1))
	return "%s (%d lot%s)" % [name, lots, "" if lots == 1 else "s"]


func _keys() -> String:
	var turning := "R: quarter turn   Q/E: 15 deg (Shift: 1)" if _builder else "R: turn"
	var aiming := "Wheel: in front, nearer/farther" if _follow_crosshair else "T: follow the crosshair   Wheel: nearer/farther"
	return "Click: %s   %s   %s   Esc: cancel" % ["move" if _move_id != 0 else "place", turning, aiming]


func _done_text() -> String:
	var name := str(_type.get("name", "Structure"))
	if _move_id != 0:
		return "%s moved." % name
	if _build_type != "":
		return "%s built%s." % [name, (" for " + _owner) if _owner != "" else ""]
	return "%s: going up." % name


func _show_blocker(reply: Dictionary) -> void:
	if _marker == null:
		return
	if bool(reply.get("ok", false)) or not reply.has("blocker"):
		_marker.visible = false
		return
	var at: Vector3 = reply["blocker"]
	var radius := float(reply.get("blocker_radius", 0.0))
	_marker.visible = true
	_marker.global_position = at
	_marker_ring.visible = radius > 0.0
	if radius > 0.0:
		_marker_ring.scale = Vector3(radius, 1.0, radius)
	_marker_post.visible = radius <= 0.0 or radius < 400.0  # (a town's ring is enough)


static func _flat_material(color: Color) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	m.cull_mode = BaseMaterial3D.CULL_DISABLED
	m.albedo_color = color
	return m


static func _see_through(node: Node) -> void:
	if node is GeometryInstance3D:
		(node as GeometryInstance3D).transparency = 0.55
		(node as GeometryInstance3D).cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	for child in node.get_children():
		_see_through(child)
