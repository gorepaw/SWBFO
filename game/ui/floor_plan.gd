# A building's floor plan on the radar and the map (M) while you're inside it
# (admin report 374: "it was very hard to find my way out of here. we need to
# look into some sort of mapping solution for complex interiors"), as
# Galaxies' radar showed the cell you were in: drawn from what the building
# already has (swgtool export-building), nothing exported anew.
#
# - Its rooms are its cells' floors (<cell>_floor, Galaxies' own floor
#   meshes) and its walls the walls you walk into (<cell>_walls: vertical
#   pieces along the floors' uncrossable edges), seen from above. Doorways
#   between rooms are gaps in them, as they are in the walls.
# - Your floor: the rooms whose floors lie within LEVEL_REACH m of your feet
#   (and yours, a stair's whole flight with it), drawn bright, their walls
#   light; the building's other floors faint beneath.
# - The room you're in outlined in gold; the ways out (doorways to the
#   outside, cell 0) marked in green; and the shortest walk out through the
#   doorways (the portals between cells, Galaxies' passable ones: not a
#   window), a green line from you, the far end held on the radar's rim.
#
# Each building's plan (plan_of: its own space) is worked out once, the first
# time someone stands in it, kept on it as a meta; its picture (a floor's
# rooms and walls, north up, in the world's axes) is drawn once in a
# SubViewport of its own and kept (the last KEEP), so the radar draws one
# textured disc a frame as it draws the ground. Only the gold outline, the
# route and the exits are drawn each frame, a few dozen lines.
#
#   var plan := FloorPlan.new(); add_child(plan)
#   plan.update(near_buildings, own_position)   # (every RoomLights look: 0.1 s)
#   plan.view   # {} outdoors; else {texture, left_x, top_z, right_x, bottom_z,
#               #  center (Vector3), extent (m across), outline (PackedVector2Array
#               #  pairs, world x z), route (points, world x z, from you), exits}
extends Node

const SwgBuilding = preload("res://rendering/swg_building.gd")

const PLAN := &"swg_floor_plan"   # a building's plan_of, kept on it
const LEVEL_REACH := 2.5          # m over or under your feet a room's floor may lie and be on your floor
const MIN_WALL := 0.6             # m: a lower wall piece (a ledge's lip, a step's riser) isn't drawn
const MARGIN := 6.0               # m of backdrop round the rooms on the picture
const MAX_PIXELS := 1536
const MAX_PER_METER := 8.0
const KEEP := 4                   # pictures kept (a building's floors, or the last buildings')

# In Battlefront II's map colors (its tan1_map's blue-grey lines on dark).
const BACKDROP := Color(0.04, 0.05, 0.07)
const FLOOR := Color(0.33, 0.39, 0.46)
const FLOOR_OTHER := Color(0.2, 0.24, 0.29)
const WALL := Color(0.82, 0.9, 1.0)
const WALL_OTHER := Color(0.4, 0.46, 0.54)
const CURRENT := Color(1.0, 0.85, 0.4)   # the room you're in (the HUD's gold)
const ROUTE := Color(0.45, 1.0, 0.55)    # the way out
const EXIT := Color(0.45, 1.0, 0.55)

var view := {}

var _building: Node3D
var _cell := -1
var _key := ""
var _pictures := {}       # key -> {viewport, texture, center, extent}
var _order: Array = []    # their keys, oldest first


# Where `at` (global, the feet) is among `buildings` (those whose rooms we
# could be in), and the view for it: worked out again when the building, the
# room or the floor changes.
func update(buildings: Array[Node3D], at: Vector3) -> void:
	var found: Node3D = null
	var room := -1
	for building in buildings:
		if is_instance_valid(building):
			room = SwgBuilding.room_at(building, at + Vector3.UP * 0.3)
			if room >= 0:
				found = building
				break
	var plan := plan_of(found) if found != null else {}
	var room_cells: PackedInt32Array = plan.get("room_cells", PackedInt32Array())
	if found == null or room >= room_cells.size():
		view = {}
		_building = null
		_cell = -1
		_key = ""
		return
	var cell := room_cells[room]
	var local := found.global_transform.affine_inverse() * at
	var level := level_of(plan, local.y)
	if not level.has(cell):
		level.append(cell)
	var key := "%d:%s" % [found.get_instance_id(), str(level)]
	if found == _building and cell == _cell and key == _key:
		return
	_building = found
	_cell = cell
	_key = key
	var to_world := flat(found.global_transform)
	var picture := _picture(key, plan, level, to_world)
	var center: Vector2 = picture["center"]
	var extent := float(picture["extent"])
	var outline := PackedVector2Array()
	for p: Vector2 in (plan["cells"][cell] as Dictionary)["walls"]:
		outline.append(to_world * p)
	var route := PackedVector2Array()
	for p in route_out(plan, cell, local):
		route.append(to_world * Vector2(p.x, p.z))
	var exits := PackedVector2Array()
	var centres: Array = plan["centres"]
	for exit: Array in plan["exits"]:
		var c: Vector3 = centres[int(exit[0])]
		exits.append(to_world * Vector2(c.x, c.z))
	view = {"texture": picture["texture"], "left_x": center.x + extent * 0.5, "top_z": center.y + extent * 0.5,
			"right_x": center.x - extent * 0.5, "bottom_z": center.y - extent * 0.5,
			"center": Vector3(center.x, at.y, center.y), "extent": extent,
			"outline": outline, "route": route, "exits": exits}


# A building's placing seen from above: its own (x, z) to the world's.
static func flat(xf: Transform3D) -> Transform2D:
	return Transform2D(Vector2(xf.basis.x.x, xf.basis.x.z), Vector2(xf.basis.z.x, xf.basis.z.z),
			Vector2(xf.origin.x, xf.origin.z))


# A building's plan, in its own space (load_lit's metas: its sidecar, its
# rooms' floors), worked out once and kept on it:
#   cells: by the sidecar's cell index (0, the outside, left empty): {floor:
#     its floor's triangles seen from above (x, z, three points each), lo, hi:
#     its floor's lowest and highest, walls: its wall pieces at least MIN_WALL
#     high, seen from above (pairs of points, each once)}
#   room_cells: by SwgBuilding.room_at's room, its cell
#   links: by cell, its passable portals: [[portal, the cell it leads to], ...]
#   any_links: the same with the portals that aren't (bars, grates)
#   centres: by portal, its outline's middle
#   exits: the doorways out: [[portal, the cell inside], ...]
static func plan_of(building: Node3D) -> Dictionary:
	if building.has_meta(PLAN):
		return building.get_meta(PLAN)
	var layout: Dictionary = building.get_meta(SwgBuilding.LAYOUT, {})
	var cells: Array = layout.get("cells", [])
	var portals: Array = layout.get("portals", [])
	var floors: Array = building.get_meta(SwgBuilding.FLOORS, [])
	var out_cells: Array = []
	var room_cells := PackedInt32Array()
	for i in cells.size():
		var entry := {"floor": PackedVector2Array(), "lo": INF, "hi": -INF, "walls": PackedVector2Array()}
		out_cells.append(entry)
		var cell_name := str((cells[i] as Dictionary).get("name", ""))
		# (A room as load_lit counts them: an inside cell with a mesh.)
		if i == 0 or building.find_child(cell_name + "_mesh", true, false) == null:
			continue
		var room := room_cells.size()
		room_cells.append(i)
		var floor: PackedVector3Array = floors[room] if room < floors.size() else PackedVector3Array()
		var flat_floor := PackedVector2Array()
		for p in floor:
			flat_floor.append(Vector2(p.x, p.z))
			entry["lo"] = minf(float(entry["lo"]), p.y)
			entry["hi"] = maxf(float(entry["hi"]), p.y)
		entry["floor"] = flat_floor
		entry["walls"] = _walls_of(building, cell_name)
	var centres: Array[Vector3] = []
	for portal: Array in portals:
		var sum := Vector3.ZERO
		for v: Array in portal:
			sum += SwgBuilding.vec3(v)
		centres.append(sum / maxf(1.0, portal.size()))
	var links: Array = []
	var any_links: Array = []
	var exits: Array = []
	for i in cells.size():
		var own: Array = []
		var any: Array = []
		for p: Dictionary in (cells[i] as Dictionary).get("portals", []):
			var index := int(p.get("portal", -1))
			var target := int(p.get("target_cell", -1))
			if index < 0 or index >= centres.size() or target < 0 or target >= cells.size():
				continue
			any.append([index, target])
			if not bool(p.get("passable", true)):
				continue
			own.append([index, target])
			if i > 0 and target == 0 and room_cells.has(i):
				exits.append([index, i])
		links.append(own)
		any_links.append(any)
	var plan := {"cells": out_cells, "room_cells": room_cells, "links": links, "any_links": any_links,
			"centres": centres, "exits": exits}
	building.set_meta(PLAN, plan)
	return plan


# A cell's walls (its <cell>_walls mesh: vertical quads, both ways round, in
# pieces as high as the floor over them lets them rise) seen from above, each
# piece MIN_WALL m high or more once.
static func _walls_of(building: Node3D, cell: String) -> PackedVector2Array:
	var out := PackedVector2Array()
	var node := building.find_child(cell + "_walls", true, false) as MeshInstance3D
	if node == null or node.mesh == null:
		return out
	var xf := SwgBuilding._in_building(building, node)
	var faces := node.mesh.get_faces()
	var seen := {}
	for t in range(0, faces.size() - 2, 3):
		var a := xf * faces[t]
		var b := xf * faces[t + 1]
		var c := xf * faces[t + 2]
		if maxf(a.y, maxf(b.y, c.y)) - minf(a.y, minf(b.y, c.y)) < MIN_WALL:
			continue
		# Its ends seen from above: the two of its corners farthest apart (a
		# quad's triangle stands two of them on one point).
		var p := Vector2(a.x, a.z)
		var q := Vector2(b.x, b.z)
		var r := Vector2(c.x, c.z)
		var ends := [p, q]
		var longest := p.distance_squared_to(q)
		if q.distance_squared_to(r) > longest:
			ends = [q, r]
			longest = q.distance_squared_to(r)
		if r.distance_squared_to(p) > longest:
			ends = [r, p]
			longest = r.distance_squared_to(p)
		if longest < 0.0004:
			continue
		var e0: Vector2 = ends[0]
		var e1: Vector2 = ends[1]
		if e0.x > e1.x or (e0.x == e1.x and e0.y > e1.y):
			var swap := e0
			e0 = e1
			e1 = swap
		var key := Vector4i(roundi(e0.x * 50.0), roundi(e0.y * 50.0), roundi(e1.x * 50.0), roundi(e1.y * 50.0))
		if seen.has(key):
			continue
		seen[key] = true
		out.append(e0)
		out.append(e1)
	return out


# The cells on the floor of feet at `y` (the building's space): those with a
# floor reaching within LEVEL_REACH m of it.
static func level_of(plan: Dictionary, y: float) -> PackedInt32Array:
	var out := PackedInt32Array()
	var cells: Array = plan.get("cells", [])
	for i in cells.size():
		var cell: Dictionary = cells[i]
		if (cell["floor"] as PackedVector2Array).is_empty():
			continue
		if float(cell["lo"]) <= y + LEVEL_REACH and float(cell["hi"]) >= y - LEVEL_REACH:
			out.append(i)
	return out


# The shortest walk out of the building from `from` in `cell` (its space),
# through its passable doorways (portals) to the outside: the doorways'
# middles, in order, the last a way out; empty if there's none. Shut in
# behind bars (Jabba's cells, his rancor pit: their only portals aren't
# passable), the way out past them.
static func route_out(plan: Dictionary, cell: int, from: Vector3) -> PackedVector3Array:
	var out := _route(plan.get("links", []), plan.get("centres", []), cell, from)
	return out if not out.is_empty() else _route(plan.get("any_links", []), plan.get("centres", []), cell, from)


static func _route(links: Array, centres: Array, cell: int, from: Vector3) -> PackedVector3Array:
	if cell <= 0 or cell >= links.size():
		return PackedVector3Array()
	# Each step a doorway and the cell it goes into: (portal, cell).
	var cost := {}
	var back := {}
	var open: Array[Vector2i] = []
	for link: Array in links[cell]:
		var step := Vector2i(int(link[0]), int(link[1]))
		var c := from.distance_to(centres[step.x])
		if c < float(cost.get(step, INF)):
			cost[step] = c
			back[step] = Vector2i(-1, -1)
			open.append(step)
	var done := {}
	while not open.is_empty():
		var k := 0
		for j in open.size():
			if float(cost[open[j]]) < float(cost[open[k]]):
				k = j
		var step: Vector2i = open[k]
		open.remove_at(k)
		if done.has(step):
			continue
		done[step] = true
		if step.y == 0:
			var out := PackedVector3Array()
			var at := step
			while at.x >= 0:
				out.insert(0, centres[at.x])
				at = back[at]
			return out
		for link: Array in links[step.y]:
			var next := Vector2i(int(link[0]), int(link[1]))
			if next.x == step.x or done.has(next):
				continue  # (not back through the doorway it came by)
			var c := float(cost[step]) + (centres[step.x] as Vector3).distance_to(centres[next.x])
			if c < float(cost.get(next, INF)):
				cost[next] = c
				back[next] = step
				open.append(next)
	return PackedVector3Array()


# The picture of a floor (`level`'s cells bright, the rest faint), north up,
# east right (game -x) as the map's overhead picture is: drawn once, kept.
func _picture(key: String, plan: Dictionary, level: PackedInt32Array, to_world: Transform2D) -> Dictionary:
	if _pictures.has(key):
		_order.erase(key)
		_order.append(key)
		return _pictures[key]
	var lo := Vector2(INF, INF)
	var hi := -lo
	for cell: Dictionary in plan["cells"]:
		for p: Vector2 in cell["floor"]:
			var w := to_world * p
			lo = lo.min(w)
			hi = hi.max(w)
	if not lo.is_finite():
		lo = to_world.origin
		hi = to_world.origin
	var center := (lo + hi) * 0.5
	var extent := maxf(hi.x - lo.x, hi.y - lo.y) + MARGIN * 2.0
	var per_meter := minf(MAX_PER_METER, MAX_PIXELS / extent)
	var pixels := clampi(ceili(extent * per_meter), 16, MAX_PIXELS)
	# World (x, z) to the picture's pixels: its left edge the largest x
	# (east is -x), its top the largest z (north).
	var left := center.x + extent * 0.5
	var top := center.y + extent * 0.5
	var to_pixel := Transform2D(Vector2(-per_meter, 0), Vector2(0, -per_meter), Vector2(left, top) * per_meter) * to_world
	var viewport := SubViewport.new()
	viewport.size = Vector2i(pixels, pixels)
	viewport.disable_3d = true
	viewport.transparent_bg = false
	viewport.render_target_update_mode = SubViewport.UPDATE_ONCE
	var canvas := Node2D.new()
	canvas.draw.connect(_paint.bind(canvas, plan, level, to_pixel, per_meter, pixels))
	viewport.add_child(canvas)
	add_child(viewport)
	var picture := {"viewport": viewport, "texture": viewport.get_texture(), "center": center, "extent": extent}
	_pictures[key] = picture
	_order.append(key)
	while _order.size() > KEEP:
		var old: Dictionary = _pictures[_order[0]]
		(old["viewport"] as Node).queue_free()
		_pictures.erase(_order[0])
		_order.remove_at(0)
	return picture


func _paint(canvas: Node2D, plan: Dictionary, level: PackedInt32Array, to_pixel: Transform2D,
		per_meter: float, pixels: int) -> void:
	canvas.draw_rect(Rect2(0, 0, pixels, pixels), BACKDROP)
	canvas.draw_set_transform_matrix(to_pixel)  # (all else in the building's own x, z)
	var cells: Array = plan["cells"]
	var floor_other := PackedVector2Array()  # the building's other floors'
	var floor_mine := PackedVector2Array()   # and yours
	var walls_other := PackedVector2Array()
	var walls_mine := PackedVector2Array()
	for i in cells.size():
		var cell: Dictionary = cells[i]
		if level.has(i):
			floor_mine.append_array(cell["floor"])
			walls_mine.append_array(cell["walls"])
		else:
			floor_other.append_array(cell["floor"])
			walls_other.append_array(cell["walls"])
	var width := maxf(1.6 / per_meter, 0.2)  # m (drawn through to_pixel)
	_triangles(canvas, floor_other, FLOOR_OTHER)
	if walls_other.size() >= 2:
		canvas.draw_multiline(walls_other, WALL_OTHER, width * 0.6)
	_triangles(canvas, floor_mine, FLOOR)
	if walls_mine.size() >= 2:
		canvas.draw_multiline(walls_mine, WALL, width)


# Triangles (three points each) in one color, as one list on `canvas`.
static func _triangles(canvas: Node2D, points: PackedVector2Array, color: Color) -> void:
	if points.size() < 3:
		return
	var indices := PackedInt32Array()
	indices.resize(points.size() - points.size() % 3)
	for n in indices.size():
		indices[n] = n
	RenderingServer.canvas_item_add_triangle_array(canvas.get_canvas_item(), indices, points, PackedColorArray([color]))


# The part of a-b within `radius` of the origin: its two ends, or none.
static func clip_to_disc(a: Vector2, b: Vector2, radius: float) -> PackedVector2Array:
	var d := b - a
	var qa := d.dot(d)
	if qa < 1e-9:
		return PackedVector2Array([a, b]) if a.length() <= radius else PackedVector2Array()
	var qb := 2.0 * a.dot(d)
	var qc := a.dot(a) - radius * radius
	var disc := qb * qb - 4.0 * qa * qc
	if disc <= 0.0:
		return PackedVector2Array()
	var s := sqrt(disc)
	var t0 := maxf(0.0, (-qb - s) / (2.0 * qa))
	var t1 := minf(1.0, (-qb + s) / (2.0 * qa))
	if t0 >= t1:
		return PackedVector2Array()
	return PackedVector2Array([a + d * t0, a + d * t1])


# The part of a-b inside `rect` (Liang-Barsky): its two ends, or none.
static func clip_to_rect(a: Vector2, b: Vector2, rect: Rect2) -> PackedVector2Array:
	var d := b - a
	var t0 := 0.0
	var t1 := 1.0
	for side: Array in [[-d.x, a.x - rect.position.x], [d.x, rect.end.x - a.x],
			[-d.y, a.y - rect.position.y], [d.y, rect.end.y - a.y]]:
		var p := float(side[0])
		var q := float(side[1])
		if absf(p) < 1e-9:
			if q < 0.0:
				return PackedVector2Array()
			continue
		var t := q / p
		if p < 0.0:
			t0 = maxf(t0, t)
		else:
			t1 = minf(t1, t)
		if t0 > t1:
			return PackedVector2Array()
	return PackedVector2Array([a + d * t0, a + d * t1])


# The overlay for a map: the room you're in outlined, the way out from
# `from`, and the exits, each point put through `to_map` (world x z -> the
# map's pixels) and clipped by `clip` (a, b -> the part of a-b shown, or
# none). {outline, route: PackedVector2Array pairs, exits: [[at, the way
# out's]]}. `rim` (a point beyond what's shown -> where on its edge), for the
# way out's exit when it's further than the map shows; else it's left off.
static func overlay(plan_view: Dictionary, from: Vector2, to_map: Callable, clip: Callable,
		shown: Callable, rim: Callable) -> Dictionary:
	var outline := PackedVector2Array()
	var corners: PackedVector2Array = plan_view.get("outline", PackedVector2Array())
	for i in range(0, corners.size() - 1, 2):
		outline.append_array(clip.call(to_map.call(corners[i]), to_map.call(corners[i + 1])))
	var route := PackedVector2Array()
	var way: PackedVector2Array = plan_view.get("route", PackedVector2Array())
	var last: Vector2 = to_map.call(from)
	for p in way:
		var next: Vector2 = to_map.call(p)
		route.append_array(clip.call(last, next))
		last = next
	var exits: Array = []
	var goal: Vector2 = way[way.size() - 1] if not way.is_empty() else Vector2.INF
	for e: Vector2 in plan_view.get("exits", PackedVector2Array()):
		var at: Vector2 = to_map.call(e)
		var the_way := goal.is_finite() and e.distance_squared_to(goal) < 0.01
		if shown.call(at):
			exits.append([at, the_way])
		elif the_way:
			exits.append([rim.call(at), true])
	return {"outline": outline, "route": route, "exits": exits}
