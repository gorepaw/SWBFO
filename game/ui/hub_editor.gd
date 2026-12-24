# The placement editor (docs/HUB_EDITOR.md): /edit on a local game (no
# accounts, an admin, its hub files a git checkout's). Every placed thing of
# the hub within 150 m is marked where it stands: a post coloured by kind and
# a label with its name, its file and line. Aim at one and click to pick it
# up; it follows the crosshair (onto a building's floor too), Q and E turn a
# person (15 degrees; Shift: 1), and a click puts it down: the server writes
# its section's Position (and Height, Yaw) in its file, every other line as
# it was, and moves it in the running game. Right click or Escape puts it
# back; with nothing held they leave the editor.
extends RefCounted

const PlacementMode = preload("res://ui/placement_mode.gd")
const REACH := 300.0         # the server's edit_reach
const REFRESH_EVERY := 3.0   # seconds between lists while nothing's held
const REFRESH_MOVED := 30.0  # or once we've walked this far
const FINE_TURN := PI / 12.0
const KIND_COLORS := {
	"npc": Color(0.35, 0.8, 1.0),
	"vendor": Color(1.0, 0.85, 0.3),
	"mission_terminal": Color(0.6, 1.0, 0.45),
	"workbench": Color(1.0, 0.55, 0.25),
	"quartermaster": Color(0.85, 0.5, 1.0),
	"recruiter": Color(1.0, 0.35, 0.35),
	"lair": Color(0.65, 0.45, 0.3),
	"camp": Color(0.75, 0.75, 0.75),
}
const HOVER := Color(1.0, 1.0, 1.0)

var _root: Node3D = null
var _entries: Array = []
var _markers := {}           # "kind:index" -> Node3D
var _hovered: Dictionary = {}
var _held: Dictionary = {}
var _ghost: Node3D = null
var _ghost_label: Label3D = null
var _at := Vector3.ZERO
var _yaw := 0.0
var _aimed := false
var _refresh_cd := 0.0
var _listed_at := Vector3(INF, INF, INF)
var _waiting := false        # a list or move asked, not yet answered
var _first := true           # its first answer: says what it is, or why not


func active() -> bool:
	return _root != null


func holding() -> bool:
	return not _held.is_empty()


func begin(parent: Node3D, client: Object) -> void:
	end()
	_root = Node3D.new()
	_root.name = "HubEditor"
	parent.add_child(_root)
	_first = true
	_ask_list(client)


func end() -> void:
	if _root != null:
		_root.queue_free()
	_root = null
	_ghost = null
	_ghost_label = null
	_markers.clear()
	_entries.clear()
	_hovered = {}
	_held = {}
	_waiting = false


# Each frame: the answers, the markers, what's aimed at, the held one.
# Returns something to say, or "".
func update(delta: float, client: Object, terrain: Object, from: Vector3, camera: Camera3D) -> String:
	if not active():
		return ""
	var said := ""
	var reply: Dictionary = client.take_hub_edit_reply()
	if not reply.is_empty():
		_waiting = false
		if not bool(reply["ok"]) and _first:
			end()
			return str(reply["message"])
		if _first:
			_first = false
			said = "Placement editor: aim at a marker and click to pick it up; /edit again to leave."
		if str(reply["message"]) != "":
			said = str(reply["message"])
		_entries = reply["entries"]
		_rebuild_markers()
	_refresh_cd -= delta
	if not holding() and not _waiting and (_refresh_cd <= 0.0 or from.distance_to(_listed_at) > REFRESH_MOVED):
		_ask_list(client)
	if holding():
		var aim: Variant = aim_point(camera, client, terrain, from, REACH)
		_aimed = aim != null
		if _aimed:
			_at = aim
		if _ghost != null:
			_ghost.position = _at
			_ghost.rotation = Vector3(0, _yaw, 0)
			_ghost.visible = _aimed
		if _ghost_label != null:
			_ghost_label.text = "%s\n%.2f %.2f%s" % [str(_held["name"]), -_at.x, _at.z,
					"  (%.0f°)" % rad_to_deg(fposmod(PI - _yaw, TAU)) if bool(_held["has_yaw"]) else ""]
	else:
		_set_hovered(_pick(camera))
	return said


# A click: picks up what's aimed at, or puts down what's held. Returns
# something to say, or "".
func click(client: Object) -> String:
	if not active() or _waiting:
		return ""
	if not holding():
		if _hovered.is_empty():
			return "Aim at a marker to pick it up."
		_take(_hovered)
		return "Moving %s (%s line %d): click where it goes, right click to leave it." % [
				str(_held["name"]), str(_held["file"]), int(_held["line"])]
	if not _aimed:
		return "Aim at the ground (or a floor) within %d m." % int(REACH)
	client.request_hub_edit({"action": "move", "kind": int(_held["kind_id"]), "index": int(_held["index"]),
			"at": _at, "yaw": _yaw})
	_waiting = true
	_drop()
	return ""


# Right click or Escape: puts back what's held (true), or nothing held (false).
func put_back() -> bool:
	if not holding():
		return false
	_drop()
	return true


# Q and E: turns a person `steps` of 15 degrees (`fine`: of 1).
func turn(steps: int, fine: bool) -> void:
	if holding() and bool(_held["has_yaw"]):
		_yaw = fposmod(_yaw + steps * (deg_to_rad(1.0) if fine else FINE_TURN), TAU)


# Where the crosshair meets the ground or a building (the world's collision),
# the nearer, within `reach` of `from`; or nothing.
static func aim_point(camera: Camera3D, client: Object, terrain: Object, from: Vector3, reach: float) -> Variant:
	if camera == null:
		return null
	var origin := camera.global_position
	var forward := -camera.global_basis.z
	var far := reach + origin.distance_to(from)
	var best: Variant = PlacementMode.crosshair_ground(camera, terrain, from, reach)
	var t: float = client.raycast(origin, origin + forward * far)
	if t >= 0.0:
		var hit := origin + forward * (far * t)
		if Vector2(hit.x - from.x, hit.z - from.z).length() <= reach \
				and (best == null or origin.distance_to(hit) < origin.distance_to(best)):
			best = hit
	return best


func _ask_list(client: Object) -> void:
	if client.request_hub_edit({"action": "list"}) != 0:
		_waiting = true
	_refresh_cd = REFRESH_EVERY
	var me: Dictionary = client.get_presented()
	_listed_at = me.get("position", Vector3.ZERO)


func _take(entry: Dictionary) -> void:
	_held = entry
	_yaw = float(entry["yaw"])
	_at = entry["position"]
	_aimed = false
	var marker: Node3D = _markers.get(_key(entry))
	if marker != null:
		marker.visible = false
	_ghost = _post(KIND_COLORS.get(str(entry["kind"]), HOVER), true)
	_ghost_label = _label(_ghost, "", HOVER)
	_root.add_child(_ghost)


func _drop() -> void:
	if _ghost != null:
		_ghost.queue_free()
	_ghost = null
	_ghost_label = null
	var marker: Node3D = _markers.get(_key(_held)) if not _held.is_empty() else null
	if marker != null:
		marker.visible = true
	_held = {}


func _key(entry: Dictionary) -> String:
	return "%d:%d" % [int(entry["kind_id"]), int(entry["index"])]


# The markers made again from the list (what's held keeps its ghost).
func _rebuild_markers() -> void:
	for m: Node3D in _markers.values():
		m.queue_free()
	_markers.clear()
	_hovered = {}
	for entry: Dictionary in _entries:
		var color: Color = KIND_COLORS.get(str(entry["kind"]), HOVER)
		var marker := _post(color, bool(entry["has_yaw"]))
		marker.position = entry["position"]
		marker.rotation = Vector3(0, float(entry["yaw"]), 0)
		var label := _label(marker, "%s\n[%s] %s:%d" % [str(entry["name"]), str(entry["kind"]),
				str(entry["file"]), int(entry["line"])], color)
		label.set_meta("color", color)
		marker.set_meta("label", label)
		marker.visible = holding() == false or _key(entry) != _key(_held)
		_root.add_child(marker)
		_markers[_key(entry)] = marker


# The entry nearest the crosshair's line (within a margin growing with
# distance), or {}.
func _pick(camera: Camera3D) -> Dictionary:
	if camera == null:
		return {}
	var origin := camera.global_position
	var forward := -camera.global_basis.z
	var best: Dictionary = {}
	var best_score := 1.0
	for entry: Dictionary in _entries:
		var p: Vector3 = entry["position"] + Vector3(0, 1.0, 0)
		var v := p - origin
		var along := v.dot(forward)
		if along <= 0.0 or along > 160.0:
			continue
		var off := (v - forward * along).length()
		var score := off / (0.7 + along * 0.02)
		if score < best_score:
			best_score = score
			best = entry
	return best


func _set_hovered(entry: Dictionary) -> void:
	if not _hovered.is_empty() and not entry.is_empty() and _key(_hovered) == _key(entry):
		return
	for e: Dictionary in [_hovered, entry]:
		if e.is_empty():
			continue
		var marker: Node3D = _markers.get(_key(e))
		if marker == null:
			continue
		var label: Label3D = marker.get_meta("label")
		var on := e == entry
		label.modulate = HOVER if on else label.get_meta("color")
		label.font_size = 34 if on else 26
	_hovered = entry


# A post where it stands (2 m), with a pointer the way it faces.
static func _post(color: Color, facing: bool) -> Node3D:
	var node := Node3D.new()
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.albedo_color = color
	material.no_depth_test = true
	var stick := CylinderMesh.new()
	stick.top_radius = 0.06
	stick.bottom_radius = 0.06
	stick.height = 2.0
	var post := MeshInstance3D.new()
	post.mesh = stick
	post.position = Vector3(0, 1.0, 0)
	post.material_override = material
	post.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	node.add_child(post)
	if facing:
		# The game's yaw 0 faces -Z.
		var arrow := BoxMesh.new()
		arrow.size = Vector3(0.08, 0.08, 0.9)
		var pointer := MeshInstance3D.new()
		pointer.mesh = arrow
		pointer.position = Vector3(0, 1.6, -0.45)
		pointer.material_override = material
		pointer.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		node.add_child(pointer)
	return node


static func _label(parent: Node3D, text: String, color: Color) -> Label3D:
	var label := Label3D.new()
	label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	label.no_depth_test = true
	label.fixed_size = true
	label.pixel_size = 0.0012
	label.font_size = 26
	label.outline_size = 8
	label.modulate = color
	label.text = text
	label.position = Vector3(0, 2.4, 0)
	parent.add_child(label)
	return label
