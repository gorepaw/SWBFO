# Decorating a structure (docs/HOUSING.md, Part 2, Decorate mode): a
# see-through ghost of the piece stands on the floor where the crosshair
# meets it. The wheel lifts or lowers it, R turns it (Shift: back), T tips
# it forward and Y rolls it (pitch and roll, as Galaxies' rotate commands
# allowed), G snaps (0.25 m, 15 degrees) on or off, F drops it to the floor,
# a click puts it there. With nothing held, the piece the crosshair is on
# is outlined: a click picks it up to move it, X takes it back into the
# inventory. Escape or the right button lets go of what's held, then leaves.
# The server decides (SwbfoClient.decor_edit): an admin, inside, in a room,
# under the decor limit.
extends RefCounted

const DecorView = preload("res://rendering/decor_view.gd")
const SNAP_STEP := 0.25
const SNAP_TURN := PI / 12.0  # 15 degrees
const FREE_TURN := PI / 36.0  # 5 degrees a press without snapping
const LIFT_STEP := 0.05
const REACH := 8.0            # meters to the ghost at most
const PICK_REACH := 8.0       # meters to a piece the crosshair picks
const WALL_GAP := 0.4         # meters the ghost stands off a wall the crosshair meets

enum Hold { NONE, NEW, MOVE }

var _root: Node3D = null       # the ghost's parent (the world)
var _structure := 0
var _placed_at := Transform3D.IDENTITY  # its structure's
var _hold := Hold.NONE
var _item_id := 0               # an inventory item to place (NEW)
var _piece := 0                 # a placed piece moved (MOVE)
var _def_id := ""
var _ghost: Node3D = null
var _label: Label3D = null
var _marker: Label3D = null      # over the piece the crosshair is on (nothing held)
var _aimed := 0                  # that piece
var _lift := 0.0
var _yaw := 0.0
var _pitch := 0.0
var _roll := 0.0
var _snap := true
var _local := Vector3.ZERO       # where the ghost stands, its structure's space
var _cell := -1
var _waiting := 0                # a DecorEdit's serial, until it's answered
var _waiting_action := -1
var _hidden: Node3D = null       # the moved piece's own node, hidden while its ghost is held


func active() -> bool:
	return _structure != 0


func holding() -> bool:
	return _hold != Hold.NONE


func structure() -> int:
	return _structure


# The structure the player at `at` stands inside (its id; 0 if none).
static func structure_at(client: Object, at: Vector3) -> int:
	for s: Dictionary in client.get_structures():
		if Vector2(at.x - s["position"].x, at.z - s["position"].z).length() > 60.0:
			continue
		var p: Dictionary = client.decor_point(int(s["id"]), at + Vector3.UP * 0.1)
		if not p.is_empty() and int(p["cell"]) >= 0:
			return int(s["id"])
	return 0


# Starts decorating `structure` (under `parent`, the world): with an
# inventory item to place (`item_id`, its item `def_id`), or nothing held.
func begin(parent: Node3D, client: Object, structure_id: int, item_id := 0, def_id := "", facing := 0.0) -> void:
	cancel()
	for s: Dictionary in client.get_structures():
		if int(s["id"]) == structure_id:
			_placed_at = Transform3D(Basis(Vector3.UP, float(s["yaw"])), s["position"])
	_root = parent
	_structure = structure_id
	_marker = _make_label(26)
	_marker.visible = false
	_root.add_child(_marker)
	if item_id != 0:
		_hold_new(item_id, def_id, facing)


func _hold_new(item_id: int, def_id: String, facing: float) -> void:
	_drop_ghost()
	_hold = Hold.NEW
	_item_id = item_id
	_def_id = def_id
	_lift = 0.0
	# Facing the player.
	_yaw = _snap_angle(wrapf(facing - _placed_at.basis.get_euler().y + PI, -PI, PI)) if _snap else facing
	_pitch = 0.0
	_roll = 0.0
	_make_ghost()


func _hold_piece(piece: Dictionary, node: Node3D, floor: float) -> void:
	_drop_ghost()
	_hold = Hold.MOVE
	_piece = int(piece["id"])
	_def_id = str(piece["def_id"])
	_lift = maxf(0.0, (piece["local"] as Vector3).y - floor)
	_yaw = float(piece["yaw"])
	_pitch = float(piece["pitch"])
	_roll = float(piece["roll"])
	_hidden = node
	if _hidden != null:
		_hidden.visible = false
	_make_ghost()


func _make_ghost() -> void:
	_ghost = DecorView.make_piece(_def_id)
	if _ghost == null:
		_ghost = Node3D.new()  # (not exported: the label alone shows where)
	var holder := Node3D.new()
	holder.name = "DecorGhost"
	holder.add_child(_ghost)
	_see_through(_ghost)
	_root.add_child(holder)
	_label = _make_label(24)
	holder.add_child(_label)
	_ghost = holder


func _drop_ghost() -> void:
	if _ghost != null:
		_ghost.queue_free()
	_ghost = null
	_label = null
	if _hidden != null and is_instance_valid(_hidden):
		_hidden.visible = true
	_hidden = null
	_hold = Hold.NONE
	_item_id = 0
	_piece = 0


# Lets go of what's held; with nothing held, stops decorating.
func back_out() -> void:
	if holding():
		_drop_ghost()
	else:
		cancel()


func cancel() -> void:
	_drop_ghost()
	if _marker != null:
		_marker.queue_free()
	_marker = null
	_structure = 0
	_waiting = 0
	_aimed = 0


func toggle_snap() -> String:
	_snap = not _snap
	if _snap:
		_yaw = _snap_angle(_yaw)
		_pitch = _snap_angle(_pitch)
		_roll = _snap_angle(_roll)
		_lift = snappedf(_lift, SNAP_STEP)
	return "Snapping %s." % ("on (0.25 m, 15 degrees)" if _snap else "off")


func turn(axis: int, back: bool) -> void:
	var step := (SNAP_TURN if _snap else FREE_TURN) * (-1.0 if back else 1.0)
	match axis:
		0: _yaw = wrapf(_yaw + step, -PI, PI)
		1: _pitch = wrapf(_pitch + step, -PI, PI)
		2: _roll = wrapf(_roll + step, -PI, PI)


func lift(up: bool) -> void:
	var step := (SNAP_STEP if _snap else LIFT_STEP) * (1.0 if up else -1.0)
	_lift = clampf(_lift + step, 0.0, 3.5)


func drop_to_floor() -> void:
	_lift = 0.0


# A click: puts the held piece down, or picks up the one aimed at to move
# it. Returns what to tell the player ("" for nothing).
func click(client: Object, decor_view: Object) -> String:
	if not active() or _waiting != 0:
		return ""
	if holding():
		if _cell < 0:
			return "Not there: decor stands inside the rooms."
		_waiting_action = 0 if _hold == Hold.NEW else 1
		_waiting = int(client.decor_edit(_structure, _waiting_action, _item_id if _hold == Hold.NEW else _piece,
				_local, _yaw, _pitch, _roll))
		return ""
	var piece := _piece_by_id(client, _aimed)
	if piece.is_empty():
		return "Aim at a piece to move it, or place one from your inventory's Decor tab."
	var floor_at: Dictionary = client.decor_point(_structure, _placed_at * (piece["local"] as Vector3) + Vector3.UP * 0.05)
	_hold_piece(piece, decor_view.node_of(_aimed), float(floor_at.get("floor", (piece["local"] as Vector3).y)))
	return ""


# X: the held (moved) piece, or the one aimed at, back into the inventory.
func pick_up(client: Object) -> String:
	if not active() or _waiting != 0:
		return ""
	var id := _piece if _hold == Hold.MOVE else (_aimed if not holding() else 0)
	if id == 0:
		return "Aim at a piece to pick it up."
	_waiting_action = 2
	_waiting = int(client.decor_edit(_structure, 2, id, Vector3.ZERO, 0.0, 0.0, 0.0))
	return ""


# Each frame: the ghost follows the crosshair (`camera`), the piece aimed
# at is marked, and the server's answer comes in. Returns what to tell the
# player ("" for nothing).
func update(client: Object, camera: Camera3D, own: Vector3) -> String:
	if not active():
		return ""
	var said := ""
	var reply: Dictionary = client.take_decor_reply()
	if not reply.is_empty() and int(reply.get("serial", 0)) == _waiting:
		_waiting = 0
		said = str(reply.get("message", ""))
		if bool(reply.get("ok", false)):
			if _waiting_action != 0 or _hold == Hold.NEW:
				_hidden = null  # (moved or taken: the view draws it anew, or not at all)
			_drop_ghost()
		elif said == "":
			said = "That can't go there."
	var origin := camera.global_position
	var forward := -camera.global_basis.z
	var own_floor: Dictionary = client.decor_point(_structure, own + Vector3.UP * 0.1)
	var floor_y := _placed_at.origin.y + float(own_floor.get("floor", own.y - _placed_at.origin.y))
	if holding() and _ghost != null:
		# Where the crosshair meets the floor we stand on, within reach.
		var at := origin + forward * 3.0
		if forward.y < -0.05:
			at = origin + forward * ((floor_y - origin.y) / forward.y)
		at = _short_of_walls(client, origin, at, floor_y)
		var flat := Vector2(at.x - own.x, at.z - own.z)
		if flat.length() > REACH:
			flat = flat.normalized() * REACH
		at = Vector3(own.x + flat.x, floor_y, own.z + flat.y)
		var local := _placed_at.affine_inverse() * at
		if _snap:
			local.x = snappedf(local.x, SNAP_STEP)
			local.z = snappedf(local.z, SNAP_STEP)
		var p: Dictionary = client.decor_point(_structure, _placed_at * Vector3(local.x, local.y + 0.2, local.z))
		_cell = int(p.get("cell", -1))
		if _cell >= 0:
			local.y = float(p["floor"])
		_local = Vector3(local.x, local.y + _lift, local.z)
		var turn := Basis.from_euler(Vector3(_pitch, _yaw, _roll))
		_ghost.global_transform = _placed_at * Transform3D(turn, _local)
		if _label != null:
			_label.position = turn.inverse() * Vector3(0, 1.6, 0)
			_label.modulate = Color(0.75, 1.0, 0.8) if _cell >= 0 else Color(1.0, 0.6, 0.55)
			_label.text = "%s\nClick: put it here   Wheel: lift %.2f m   R/T/Y: turn   F: floor   G: snap %s   %sEsc: let go" % [
					"Here is fine." if _cell >= 0 else "Not here: outside the rooms.", _lift,
					"on" if _snap else "off", "X: pick up   " if _hold == Hold.MOVE else ""]
		if _marker != null:
			_marker.visible = false
		return said
	# Nothing held: the piece most nearly under the crosshair.
	_aimed = 0
	var best := 0.35  # radians off the crosshair at most
	var best_at := Vector3.ZERO
	var best_quality := 0
	for s: Dictionary in client.get_decor():
		if int(s["structure"]) != _structure:
			continue
		for piece: Dictionary in s["pieces"]:
			var at: Vector3 = piece["position"] + Vector3.UP * 0.5
			var to := at - origin
			var d := to.length()
			if d > PICK_REACH or d < 0.1:
				continue
			var off := acos(clampf(forward.dot(to / d), -1.0, 1.0))
			if off < best:
				best = off
				_aimed = int(piece["id"])
				best_at = at
				best_quality = int(piece.get("quality", 0))
	if _marker != null:
		_marker.visible = _aimed != 0
		if _aimed != 0:
			_marker.global_position = best_at + Vector3.UP * 0.8
			_marker.text = ("Quality %d\n" % best_quality if best_quality > 0 else "") \
					+ "Click: move   X: pick up   Esc: done decorating"
	return said


# The crosshair's line from `origin` to `at` (where it meets the floor, or
# 3 m out), stopped at the first wall it meets on the way, the ghost on the
# floor just this side of it. In third person, at the usual slight look down,
# the camera's line meets the floor 12 m out: through the room's walls, into
# the next room or out of the house (structures_decor_test, run with the
# default third-person view: the chest went down 8 m off, in another room).
static func _short_of_walls(client: Object, origin: Vector3, at: Vector3, floor_y: float) -> Vector3:
	var to := Vector3(at.x, maxf(at.y, floor_y + 0.1), at.z)  # (just over the floor: not the floor itself)
	var t := float(client.raycast(origin, to))
	if t < 0.0 or t >= 1.0:
		return at
	var hit := origin.lerp(to, t)
	var back := Vector3(origin.x - hit.x, 0.0, origin.z - hit.z)
	if back.length() > WALL_GAP:
		hit += back.normalized() * WALL_GAP
	else:
		hit = Vector3(origin.x, hit.y, origin.z)
	return Vector3(hit.x, floor_y, hit.z)


func _piece_by_id(client: Object, id: int) -> Dictionary:
	if id == 0:
		return {}
	for s: Dictionary in client.get_decor():
		if int(s["structure"]) != _structure:
			continue
		for piece: Dictionary in s["pieces"]:
			if int(piece["id"]) == id:
				return piece
	return {}


func _snap_angle(a: float) -> float:
	return wrapf(snappedf(a, SNAP_TURN), -PI, PI)


static func _make_label(size: int) -> Label3D:
	var label := Label3D.new()
	label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	label.no_depth_test = true
	label.fixed_size = true
	label.pixel_size = 0.0012
	label.font_size = size
	label.outline_size = 8
	return label


static func _see_through(node: Node) -> void:
	if node is GeometryInstance3D:
		(node as GeometryInstance3D).transparency = 0.45
		(node as GeometryInstance3D).cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	for child in node.get_children():
		_see_through(child)
