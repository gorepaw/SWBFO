# Force Lightning's arcs (docs/JEDI.md, J5b). Battlefront II draws its
# lightning as jagged blue-white bolts from the user's hand into each one it
# strikes; these are drawn the same way, as camera-facing ribbons, a wide dim
# glow under a narrow bright core, with a thinner branch beside, re-jagged as
# they flicker. The server strikes every 0.25 s (a force event each time:
# game_session notes it); an arc lives a moment past its last strike.
#
#   var arcs := ForceLightning.new(world_root)
#   arcs.strike(user_id, victim_id)
#   arcs.update(delta, hand_of, chest_of, camera_pos)   # entity -> Vector3 (or null)
class_name ForceLightning
extends RefCounted

const LIFE := 0.35          # s an arc lasts past its last strike
const FLICKER := 0.05       # s between re-jaggings
const SEGMENTS := 10
const JITTER := 0.3         # m off the straight line, at most (mid-arc)
const CORE_WIDTH := 0.035
const GLOW_WIDTH := 0.16
const BRANCH_WIDTH := 0.02
const CORE := Color(0.85, 0.9, 1.0)
const GLOW := Color(0.35, 0.5, 1.0, 0.45)

var _mesh := ImmediateMesh.new()
var _node := MeshInstance3D.new()
var _arcs := {}  # Vector2i(user, victim) -> {"life", "flicker", "main", "branch"}


func _init(root: Node3D) -> void:
	_node.mesh = _mesh
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	material.vertex_color_use_as_albedo = true
	material.no_depth_test = false
	_node.material_override = material
	_node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root.add_child(_node)


func strike(user: int, victim: int) -> void:
	var key := Vector2i(user, victim)
	var arc: Dictionary = _arcs.get(key, {"flicker": 0.0})
	arc["life"] = LIFE
	_arcs[key] = arc


func busy() -> bool:
	return not _arcs.is_empty()


func clear() -> void:
	_arcs.clear()
	_mesh.clear_surfaces()


# `hand_of` and `chest_of`: entity -> where (Vector3), or null if it isn't there.
func update(delta: float, hand_of: Callable, chest_of: Callable, camera_pos: Vector3) -> void:
	_mesh.clear_surfaces()
	if _arcs.is_empty():
		return
	var strips: Array = []  # [points, width, color]
	for key: Vector2i in _arcs.keys():
		var arc: Dictionary = _arcs[key]
		arc["life"] = float(arc["life"]) - delta
		var from: Variant = hand_of.call(key.x)
		var to: Variant = chest_of.call(key.y)
		if float(arc["life"]) <= 0.0 or not from is Vector3 or not to is Vector3:
			_arcs.erase(key)
			continue
		arc["flicker"] = float(arc["flicker"]) - delta
		if float(arc["flicker"]) <= 0.0 or not arc.has("main"):
			arc["flicker"] = FLICKER
			arc["main"] = _jag()
			arc["branch"] = _jag()
		var fade := clampf(float(arc["life"]) / LIFE * 1.5, 0.0, 1.0)
		var main := _points(from, to, arc["main"], 1.0)
		strips.append([main, GLOW_WIDTH, Color(GLOW.r, GLOW.g, GLOW.b, GLOW.a * fade)])
		strips.append([main, CORE_WIDTH, Color(CORE.r, CORE.g, CORE.b, fade)])
		strips.append([_points(from, to, arc["branch"], 0.7), BRANCH_WIDTH, Color(CORE.r, CORE.g, CORE.b, 0.7 * fade)])
	if strips.is_empty():
		return
	_mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
	for s: Array in strips:
		_strip(s[0], float(s[1]), s[2], camera_pos)
	_mesh.surface_end()


# Each inner point's offset off the line (two random numbers, -1..1).
static func _jag() -> PackedVector2Array:
	var out := PackedVector2Array()
	for i in SEGMENTS - 1:
		out.append(Vector2(randf_range(-1.0, 1.0), randf_range(-1.0, 1.0)))
	return out


# The arc's points from `from` to `to`, off the line by `offsets` (most
# mid-arc), `scale` of JITTER.
static func _points(from: Vector3, to: Vector3, offsets: PackedVector2Array, scale: float) -> PackedVector3Array:
	var axis := (to - from).normalized()
	var side := axis.cross(Vector3.UP)
	if side.length_squared() < 1e-4:
		side = axis.cross(Vector3.RIGHT)
	side = side.normalized()
	var up := side.cross(axis).normalized()
	var out := PackedVector3Array([from])
	for i in range(1, SEGMENTS):
		var t := float(i) / SEGMENTS
		var o: Vector2 = offsets[i - 1] if i - 1 < offsets.size() else Vector2.ZERO
		var swing := sin(PI * t) * JITTER * scale
		out.append(from.lerp(to, t) + side * o.x * swing + up * o.y * swing)
	out.append(to)
	return out


# A ribbon along `points` facing the camera.
func _strip(points: PackedVector3Array, width: float, color: Color, camera_pos: Vector3) -> void:
	for i in points.size() - 1:
		var a := points[i]
		var b := points[i + 1]
		var across := (b - a).cross(camera_pos - a)
		if across.length_squared() < 1e-8:
			continue
		across = across.normalized() * width * 0.5
		_mesh.surface_set_color(color)
		_mesh.surface_add_vertex(a - across)
		_mesh.surface_set_color(color)
		_mesh.surface_add_vertex(a + across)
		_mesh.surface_set_color(color)
		_mesh.surface_add_vertex(b + across)
		_mesh.surface_set_color(color)
		_mesh.surface_add_vertex(a - across)
		_mesh.surface_set_color(color)
		_mesh.surface_add_vertex(b + across)
		_mesh.surface_set_color(color)
		_mesh.surface_add_vertex(b - across)
