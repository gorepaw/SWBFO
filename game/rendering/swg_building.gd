# Helpers for drawing buildings exported by `swgtool export-building`: a
# glTF with a node per cell (<cell>_mesh, plus collision-only <cell>_floor and
# <cell>_walls, and <cell>_beyond where the room reaches out past the
# building's outside: BEYOND) and a JSON sidecar with each cell's lights.
extends RefCounted

const CELL_SHADER = preload("res://rendering/swg_cell.gdshader")
const CELL_ALPHA_SHADER = preload("res://rendering/swg_cell_alpha.gdshader")
const CELL_CUTOUT_SHADER = preload("res://rendering/swg_cell_cutout.gdshader")
const ADD_SHADER = preload("res://rendering/swg_add.gdshader")
const RoomMood = preload("res://rendering/room_mood.gd")
# A room's second pass: what laser fire, lightsabers, explosions and
# performers add to it (light_surface; only while one reaches it, RoomLights'
# light_rooms: every room drawn twice cost about 1 ms a frame). By its first
# pass's shader.
const LIGHTS_SHADERS := {
	CELL_SHADER: preload("res://rendering/swg_cell_lights.gdshader"),
	CELL_ALPHA_SHADER: preload("res://rendering/swg_cell_lights_alpha.gdshader"),
	CELL_CUTOUT_SHADER: preload("res://rendering/swg_cell_lights_cutout.gdshader"),
}
const LIGHTS_PASS := "swg_lights_pass"   # meta on a surface's material: its second pass, once it's had one
const SURFACES := "swg_room_surfaces"    # meta: by room, its surfaces' materials (Array[ShaderMaterial])
const FURNITURE := "swg_room_furniture"  # meta: by cell, its furniture's (on the building placed: SwgCity)
const ROOM_CELLS := "swg_room_cells"     # meta: the cell each of ROOMS is
const INTERIOR_LAYER := 1 << 7  # what rooms are drawn on: the sun, moon and street lamps don't light it (RoomLights.OUTDOOR_LIGHTS)
const MAX_CELL_LIGHTS := 8  # parallel lights; matches the shader
const MAX_CELL_POINTS := RoomMood.MAX_POINTS  # point lights; matches the shader


# Loads a building and its sidecar, lights its interior cells with their own
# Galaxies lights, and hides the collision meshes. Returns null on failure.
static func load_lit(path: String) -> Node3D:
	var layout: Variant = JSON.parse_string(FileAccess.get_file_as_string(path.get_basename() + ".json"))
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if layout == null or document.append_from_file(path, state) != OK:
		return null
	var building: Node3D = document.generate_scene(state)
	var cells: Array = layout["cells"]
	var rooms: Array[AABB] = []  # its interior cells' bounds, in its own space
	var floors: Array[PackedVector3Array] = []  # and their floors' triangles
	var room_lights: Array = []  # and their cells' lights (RoomLights lights who's in them)
	var open_rooms: Array[bool] = []  # and whether each sees its outside (Galaxies' can_see_parent)
	var exits: Array = []  # and the planes of their doorways out to the street (Array[Plane])
	var beyond: Array[NodePath] = []  # parts of rooms out past the outside (BEYOND)
	var room_cells: Array[int] = []  # and the cell each of rooms is
	var surfaces: Array = []  # and its surfaces' materials
	var parts := cell_parts(building, cells)
	RoomMood.apply(building, layout, parts, path)  # (a dim room's: cantinas/lighting.ini)
	for i in cells.size():
		var cell: Dictionary = cells[i]
		var mesh := parts[i].get("mesh") as MeshInstance3D
		if mesh != null and i > 0:  # cell 0 is the outside, lit by the sun
			var drawn := apply_cell_lighting(mesh, cell)
			var bounds := _in_building(building, mesh) * mesh.get_aabb()
			var past := parts[i].get("beyond") as MeshInstance3D
			if past != null:
				drawn.append_array(apply_cell_lighting(past, cell))
				bounds = bounds.merge(_in_building(building, past) * past.get_aabb())  # (the room's whole)
				past.visible = false  # (until the camera's in one of its rooms: update_exteriors)
				beyond.append(building.get_path_to(past))
			rooms.append(bounds)
			room_cells.append(i)
			surfaces.append(drawn)
			floors.append(_floor_of(building, parts[i].get("floor") as MeshInstance3D))
			room_lights.append(cell["lights"])
			open_rooms.append(bool(cell.get("can_see_parent", false)))
			exits.append(_exits_of(layout, cell, floors.back(), rooms.back()))
		elif mesh != null:
			building.set_meta(EXTERIOR, building.get_path_to(mesh))
		for kind in ["floor", "walls"]:
			var collision := parts[i].get(kind) as Node3D
			if collision != null:
				collision.visible = false
	draw_additive(building)
	if not rooms.is_empty() and building.has_meta(EXTERIOR):
		building.set_meta(ROOMS, rooms)
		building.set_meta(FLOORS, floors)
		building.set_meta(ROOM_LIGHTS, room_lights)
		building.set_meta(SURFACES, surfaces)
		building.set_meta(ROOM_CELLS, room_cells)
		building.set_meta(OPEN_ROOMS, open_rooms)
		building.set_meta(ROOM_EXITS, exits)
		building.set_meta(INNER_DOORWAYS, _inner_doorways(layout))
		building.set_meta(LAYOUT, layout)  # (its plan on the maps: ui/floor_plan.gd)
		_keep_portals(building, layout)
		if not beyond.is_empty():
			building.set_meta(BEYOND, beyond)
		if str(layout.get("source", "")).get_file().contains("cave"):
			_keep_cave_rooms(building, layout, room_cells, exits, parts)
		var all := rooms[0]
		for room in rooms:
			all = all.merge(room)
		building.set_meta(ROOMS_REACH, all.get_center().length() + all.size.length() * 0.5 + 1.0)
	return building


# Each of a building's cells' nodes, in its sidecar's order: {"mesh", "floor",
# "walls", "beyond"} (its <cell>_mesh, _floor, _walls and _beyond, those it
# has). Found by the cells' order under the glTF's root, as swgtool writes
# them, not by their names: cells may share one (the research facility's
# eight halls, the small outpost's, the crimelord retreat's two elevator02s),
# and Godot makes a scene's names unique (hall, hall3, hall4...; their
# hall_mesh2, hall_mesh3...), so every hall found the first hall's mesh: it
# was lit once per hall, from the second time on with no texture (its
# material the cell shader by then, no longer the glTF's: bug report 394, the
# facility's stairway down drawn bare), and the other halls were no rooms
# (no floor to be in, their own lights never set). By name only for a glTF
# whose root doesn't hold a node per cell.
static func cell_parts(building: Node, cells: Array) -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	var root: Node = null
	var look: Array[Node] = [building]
	while not look.is_empty() and root == null:
		var at: Node = look.pop_front()
		if cells.size() > 0 and at.get_child_count() == cells.size() and _parts_of(at.get_child(0)).has("mesh"):
			root = at
		elif at.get_child_count() <= 2:  # (the scene's root over the glTF's)
			look.append_array(at.get_children())
	for i in cells.size():
		var parts := {}
		if root != null:
			parts = _parts_of(root.get_child(i))
		else:
			var name := str((cells[i] as Dictionary).get("name", ""))
			for kind: String in ["mesh", "floor", "walls", "beyond"]:
				var found := building.find_child(name + "_" + kind, true, false)
				if found != null:
					parts[kind] = found
		out.append(parts)
	return out


# A cell's node's parts by kind (cell_parts), by their names less the number
# Godot put on the end of a name met before (hall_mesh2: a mesh).
static func _parts_of(cell: Node) -> Dictionary:
	var parts := {}
	for child in cell.get_children():
		var base := str(child.name)
		while base != "" and base.right(1) >= "0" and base.right(1) <= "9":
			base = base.left(base.length() - 1)
		for kind: String in ["mesh", "floor", "walls", "beyond"]:
			if base.ends_with("_" + kind) and not parts.has(kind):
				parts[kind] = child
	return parts


const EXTERIOR := "swg_exterior"  # a building's outside cell's mesh (r0's), a NodePath from it
const ROOMS := "swg_rooms"        # its interior cells' bounds
const ROOMS_REACH := "swg_rooms_reach"  # m from its origin that all of them lie within
const FLOORS := "swg_floors"      # its interior cells' floors (triangles, in its space)
const ROOM_LIGHTS := "swg_room_lights"  # its interior cells' lights (the sidecar's), as ROOMS
const OPEN_ROOMS := "swg_open_rooms"  # whether each of ROOMS sees its outside whole (can_see_parent)
const ROOM_EXITS := "swg_room_exits"  # each of ROOMS' doorways out (portals to cell 0), planes facing out
const INNER_DOORWAYS := "swg_inner_doorways"  # its doorways between rooms ([{box, planes, normal}]: _inner_doorways)
const LAYOUT := "swg_layout"      # its sidecar as read (cells, their portals, passable or not, and the portals' outlines)
# The parts of its rooms out past its outside's walls (their <cell>_beyond
# nodes, NodePaths from it: swgtool's building patch). Galaxies draws a room
# from outside only through its portals, so they're drawn only while the
# camera's in one of its rooms: the guild theaters' backstage floor hung in
# the street past their back wall (bug report 228).
const BEYOND := "swg_beyond"
const PORTALS := "swg_portals"  # its portals' outlines (PackedVector3Array each, its space)
# A cave's rooms as they're drawn from outside (_keep_cave_rooms):
# {"mouths": its rooms with a doorway out, "deep": the rest, "plugs": the
# panels in the doorways from the first to the second}, NodePaths from it,
# and "exits": the planes of its doorways out (facing out).
const CAVE := "swg_cave"
const CELL_PORTALS := "swg_cell_portals"  # by cell (0: the outside), its portals: [[portal, target cell], ...]
const PIVOT_REACH := 30.0  # m: a camera farther than this from its pivot isn't walked to (_room_along)
const DOORWAY_DEPTH := 2.0  # m either side of an inner doorway's portal that its passage reaches
const DOORWAY_INSET := 0.02  # m in from its portal's edges (a jamb on the edge stays whole)
const DOORWAY_ACROSS := 0.75  # a face across a doorway: |cos| of its normal to the portal's, at least


# The building's doorways between two rooms (portals with no outside on
# either side), each as the passage through it: its portal's outline swept
# DOORWAY_DEPTH m either way, DOORWAY_INSET m in from its edges, as planes
# facing out (a point is in it under them all), their bounds and the
# portal's normal.
static func _inner_doorways(layout: Dictionary) -> Array:
	var out: Array = []
	var portals: Array = layout.get("portals", [])
	var cells: Array = layout.get("cells", [])
	for i in range(1, cells.size()):
		for portal: Dictionary in (cells[i] as Dictionary).get("portals", []):
			var index := int(portal.get("portal", -1))
			# Each once (from the lower cell), none to the outside (cell 0).
			if int(portal.get("target_cell", -1)) <= i or index < 0 or index >= portals.size() \
					or (portals[index] as Array).size() < 3:
				continue
			var corners := PackedVector3Array()
			for v: Array in portals[index]:
				corners.append(vec3(v))
			var normal := (corners[1] - corners[0]).cross(corners[2] - corners[0])
			if normal.is_zero_approx():
				continue
			normal = normal.normalized()
			var center := Vector3.ZERO
			for c in corners:
				center += c
			center /= corners.size()
			var planes: Array[Plane] = [Plane(normal, normal.dot(center) + DOORWAY_DEPTH),
					Plane(-normal, -normal.dot(center) + DOORWAY_DEPTH)]
			var box := AABB(corners[0], Vector3.ZERO)
			for j in corners.size():
				var a := corners[j]
				var b := corners[(j + 1) % corners.size()]
				box = box.expand(a + normal * DOORWAY_DEPTH).expand(a - normal * DOORWAY_DEPTH)
				var side := (b - a).cross(normal)
				if side.is_zero_approx():
					continue
				side = side.normalized()
				if side.dot(center - a) > 0.0:
					side = -side
				planes.append(Plane(side, side.dot(a) - DOORWAY_INSET))
			out.append({"box": box, "planes": planes, "normal": normal})
	return out


# A cave (its sidecar's source a cave's .pob) is drawn from outside as
# Galaxies draws a building's rooms, only through its doorways out: its rooms
# with a doorway out (its mouth's) only while the camera's in front of one of
# those doorways, and the rooms deeper in only while the camera's in one of
# its rooms (update_exteriors). Caves' rooms run on into their hills, and out
# of them in places, which Galaxies never drew from outside: a cave's rock
# hung in the air behind its hill or stood out of its slope (Naboo's Mummer
# cave 50 m, Lok's south of the volcano 88 m, Dathomir's in the canyon wall
# north-west of the Nightsister stronghold 76 m; admin reports 376, 377:
# "all crazy from behind"). Meanwhile a dark panel (its outline, unlit)
# stands in each doorway from a mouth room to a deeper one, so a camera
# looking in sees the dark of the tunnel on, not the sky.
static func _keep_cave_rooms(building: Node3D, layout: Dictionary, room_cells: Array[int], exits: Array,
		parts: Array[Dictionary]) -> void:
	var cells: Array = layout["cells"]
	var portals: Array = layout.get("portals", [])
	var opened := {}  # cells with a doorway out
	for i in room_cells:
		for portal: Dictionary in (cells[i] as Dictionary).get("portals", []):
			if int(portal.get("target_cell", -1)) == 0:
				opened[i] = true
	if opened.is_empty():
		return
	var mouths: Array[NodePath] = []
	var deep: Array[NodePath] = []
	var plugs: Array[NodePath] = []
	var planes: Array[Plane] = []
	var dark: StandardMaterial3D = null
	for r in room_cells.size():
		var cell: Dictionary = cells[room_cells[r]]
		var mesh := parts[room_cells[r]].get("mesh") as MeshInstance3D
		if not opened.has(room_cells[r]):
			mesh.visible = false  # (until the camera's in one of its rooms)
			deep.append(building.get_path_to(mesh))
			continue
		mouths.append(building.get_path_to(mesh))
		planes.append_array(exits[r] as Array)
		for portal: Dictionary in cell.get("portals", []):
			var target := int(portal.get("target_cell", -1))
			var index := int(portal.get("portal", -1))
			if target <= 0 or opened.has(target) or index < 0 or index >= portals.size() \
					or (portals[index] as Array).size() < 3:
				continue
			var outline := PackedVector3Array()
			for v: Array in portals[index]:
				outline.append(vec3(v))
			var fan := PackedVector3Array()
			for k in range(1, outline.size() - 1):
				fan.append_array([outline[0], outline[k], outline[k + 1]])
			var arrays := []
			arrays.resize(Mesh.ARRAY_MAX)
			arrays[Mesh.ARRAY_VERTEX] = fan
			var quad := ArrayMesh.new()
			quad.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
			if dark == null:
				dark = StandardMaterial3D.new()
				dark.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
				dark.cull_mode = BaseMaterial3D.CULL_DISABLED
				dark.albedo_color = Color.BLACK
			quad.surface_set_material(0, dark)
			var plug := MeshInstance3D.new()
			plug.name = "%s_plug_%d" % [cell["name"], index]
			plug.mesh = quad
			plug.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			building.add_child(plug)
			plug.owner = building
			plugs.append(building.get_path_to(plug))
	building.set_meta(CAVE, {"mouths": mouths, "deep": deep, "plugs": plugs, "exits": planes})


# Keeps the layout's portals (their outlines, the building's space) and which
# cell each leads to from each cell, for _room_along.
static func _keep_portals(building: Node3D, layout: Dictionary) -> void:
	var outlines: Array[PackedVector3Array] = []
	for portal: Array in layout.get("portals", []):
		var outline := PackedVector3Array()
		for v: Array in portal:
			outline.append(vec3(v))
		outlines.append(outline)
	var links: Array = []
	for cell: Dictionary in layout.get("cells", []):
		var own: Array = []
		for portal: Dictionary in cell.get("portals", []):
			var index := int(portal.get("portal", -1))
			if index >= 0 and index < outlines.size() and outlines[index].size() >= 3:
				own.append([index, int(portal.get("target_cell", -1))])
		links.append(own)
	building.set_meta(PORTALS, outlines)
	building.set_meta(CELL_PORTALS, links)


# The room (ROOMS' index) a camera at `to` is in, followed from the room its
# pivot's in (`room`, at `from`; both in the building's space) through the
# portals the line between them crosses, as Galaxies follows its camera from
# cell to cell; -1 if the line goes out a doorway to the street. Through a
# wall, with no portal, it's still in the room it was in. A rider's camera has
# no boom (vehicles keep their framing: aim feel locked), so behind a mount it
# stood in the starport's walls 7 m back, in none of its rooms, and the
# outside's shell was drawn whole: its sandstone wall across the lobby stood
# through the floor beside the ticket terminals (admin reports 319, 320).
static func _room_along(building: Node3D, room: int, from: Vector3, to: Vector3) -> int:
	var outlines: Array = building.get_meta(PORTALS, [])
	var links: Array = building.get_meta(CELL_PORTALS, [])
	var length := from.distance_to(to)
	if length < 1e-4:
		return room
	var cell := room + 1
	var done := 0.0  # how far along the line it's been followed (m)
	var last := -1  # the portal just crossed
	for _step in 32:
		if cell < 0 or cell >= links.size():
			return -1
		var next := -1
		var nearest := INF
		var crossed := -1
		for link: Array in links[cell]:
			var index: int = link[0]
			if index == last:
				continue
			var outline: PackedVector3Array = outlines[index]
			for k in range(1, outline.size() - 1):
				var hit: Variant = Geometry3D.segment_intersects_triangle(from, to, outline[0], outline[k], outline[k + 1])
				if hit == null:
					continue
				var along := from.distance_to(hit as Vector3)
				if along > done + 1e-4 and along < nearest:
					nearest = along
					next = int(link[1])
					crossed = index
				break
		if next < 0:
			break
		cell = next
		done = nearest
		last = crossed
	return cell - 1 if cell > 0 else -1


# The doorways (of `doorways`: _inner_doorways) a triangle (building space)
# stands across: it faces through the doorway (DOORWAY_ACROSS), not along it
# as a floor, a jamb or a stair does, and some of it, more than a sliver, is
# in its passage.
static func _doorways_crossed(a: Vector3, b: Vector3, c: Vector3, doorways: Array) -> Array:
	var out: Array = []
	var box := AABB(a, Vector3.ZERO).expand(b).expand(c).grow(0.01)
	var normal := (b - a).cross(c - a)
	if normal.is_zero_approx():
		return out
	normal = normal.normalized()
	for doorway: Dictionary in doorways:
		if not (doorway["box"] as AABB).intersects(box) \
				or absf(normal.dot(doorway["normal"] as Vector3)) < DOORWAY_ACROSS:
			continue
		var polygon := PackedVector3Array([a, b, c])
		for plane: Plane in doorway["planes"]:
			polygon = _clip_under(polygon, plane)
			if polygon.size() < 3:
				break
		if polygon.size() >= 3:
			var sum := Vector3.ZERO
			for k in range(1, polygon.size() - 1):
				sum += (polygon[k] - polygon[0]).cross(polygon[k + 1] - polygon[0])
			if sum.length() * 0.5 > 1e-3:
				out.append(doorway)
	return out


# Whether a triangle stands across one of `doorways` (_doorways_crossed).
static func _through_doorway(a: Vector3, b: Vector3, c: Vector3, doorways: Array) -> bool:
	return not _doorways_crossed(a, b, c, doorways).is_empty()


# What's left of a triangle (a, b, c) outside the passages of `doorways`:
# convex pieces, each a polygon of weights of its corners (a point is
# a * w.x + b * w.y + c * w.z), wound as the triangle is. Only the part in a
# doorway's outline goes: a wall the arch is cut through keeps the rest
# (bug report 197).
static func _outside_doorways(a: Vector3, b: Vector3, c: Vector3, doorways: Array) -> Array:
	var pieces: Array = [PackedVector3Array([Vector3(1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, 1)])]
	for doorway: Dictionary in doorways:
		var left: Array = []
		for piece: PackedVector3Array in pieces:
			var rest := piece
			for plane: Plane in doorway["planes"]:
				var over := _clip_weights(rest, a, b, c, -plane)  # its part outside this side
				if over.size() >= 3:
					left.append(over)
				rest = _clip_weights(rest, a, b, c, plane)
				if rest.size() < 3:
					break
			# (What's left of `rest` is in the passage: gone.)
		pieces = left
	return pieces


# _clip_under for a polygon of a triangle's weights (_outside_doorways).
static func _clip_weights(polygon: PackedVector3Array, a: Vector3, b: Vector3, c: Vector3,
		plane: Plane) -> PackedVector3Array:
	var out := PackedVector3Array()
	for i in polygon.size():
		var wa := polygon[i]
		var wb := polygon[(i + 1) % polygon.size()]
		var da := plane.distance_to(a * wa.x + b * wa.y + c * wa.z)
		var db := plane.distance_to(a * wb.x + b * wb.y + c * wb.z)
		if da <= 0.0:
			out.append(wa)
		if (da < 0.0) != (db < 0.0) and da != db:
			out.append(wa + (wb - wa) * (da / (da - db)))
	return out


# Adds vertices to a surface's arrays (surface_get_arrays), each a blend of
# three of its own (`blends`: [i, j, k, weights], weights a Vector3): its
# position, normal, tangent, colour and UVs weighted, anything else (bones,
# custom channels) the first's.
static func _blend_vertices(arrays: Array, blends: Array) -> void:
	var count := (arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array).size()
	if blends.is_empty() or count == 0:
		return
	for k in Mesh.ARRAY_MAX:
		if k == Mesh.ARRAY_INDEX or arrays[k] == null:
			continue
		var data: Variant = arrays[k]
		if data is PackedVector3Array:
			var out := (data as PackedVector3Array).duplicate()
			for blend: Array in blends:
				var w: Vector3 = blend[3]
				var v := out[blend[0]] * w.x + out[blend[1]] * w.y + out[blend[2]] * w.z
				out.append(v.normalized() if k == Mesh.ARRAY_NORMAL else v)
			arrays[k] = out
		elif data is PackedVector2Array:
			var out := (data as PackedVector2Array).duplicate()
			for blend: Array in blends:
				var w: Vector3 = blend[3]
				out.append(out[blend[0]] * w.x + out[blend[1]] * w.y + out[blend[2]] * w.z)
			arrays[k] = out
		elif data is PackedColorArray:
			var out := (data as PackedColorArray).duplicate()
			for blend: Array in blends:
				var w: Vector3 = blend[3]
				out.append(out[blend[0]] * w.x + out[blend[1]] * w.y + out[blend[2]] * w.z)
			arrays[k] = out
		elif k == Mesh.ARRAY_TANGENT and data is PackedFloat32Array and (data as PackedFloat32Array).size() == count * 4:
			var out := (data as PackedFloat32Array).duplicate()
			for blend: Array in blends:
				var w: Vector3 = blend[3]
				var t := Vector3.ZERO
				for n in 3:
					var at: int = int(blend[n]) * 4
					t += Vector3(out[at], out[at + 1], out[at + 2]) * w[n]
				t = t.normalized()
				out.append_array(PackedFloat32Array([t.x, t.y, t.z, out[int(blend[0]) * 4 + 3]]))
			arrays[k] = out
		else:
			var size: int = data.size()
			if size == 0 or size % count != 0:
				continue
			var per := size / count
			var out: Variant = data.duplicate()
			for blend: Array in blends:
				var at: int = int(blend[0]) * per
				out.append_array(data.slice(at, at + per))
			arrays[k] = out


# A convex polygon's part under `plane` (its distance_to <= 0).
static func _clip_under(polygon: PackedVector3Array, plane: Plane) -> PackedVector3Array:
	var out := PackedVector3Array()
	for i in polygon.size():
		var a := polygon[i]
		var b := polygon[(i + 1) % polygon.size()]
		var da := plane.distance_to(a)
		var db := plane.distance_to(b)
		if da <= 0.0:
			out.append(a)
		if (da < 0.0) != (db < 0.0) and da != db:
			out.append(a + (b - a) * (da / (da - db)))
	return out


# The planes of a room's portals to the outside (cell 0), in the building's
# space (the sidecar's portals are), each turned to face away from the room.
static func _exits_of(layout: Dictionary, cell: Dictionary, floor: PackedVector3Array, bounds: AABB) -> Array[Plane]:
	var out: Array[Plane] = []
	var portals: Array = layout.get("portals", [])
	# The room's middle: its floor's, by area (its bounds' if it has none).
	var middle := bounds.get_center()
	var area := 0.0
	var sum := Vector3.ZERO
	for t in range(0, floor.size() - 2, 3):
		var a := (floor[t + 1] - floor[t]).cross(floor[t + 2] - floor[t]).length()
		area += a
		sum += (floor[t] + floor[t + 1] + floor[t + 2]) * (a / 3.0)
	if area > 1e-4:
		middle = Vector3(sum.x / area, middle.y, sum.z / area)
	for portal: Dictionary in cell.get("portals", []):
		if int(portal.get("target_cell", -1)) != 0:
			continue
		var index := int(portal.get("portal", -1))
		if index < 0 or index >= portals.size() or (portals[index] as Array).size() < 3:
			continue
		var quad: Array = portals[index]
		var plane := Plane(vec3(quad[0]), vec3(quad[1]), vec3(quad[2]))
		if plane.normal.is_zero_approx():
			continue
		var room_side := _floor_side(floor, quad, plane)
		if room_side == 0:
			room_side = 1 if plane.is_point_over(middle) else -1
		out.append(-plane if room_side > 0 else plane)
	return out


# Which side of a doorway (`quad`, on `plane`) a room's floor is on just
# through it: 1 over the plane (its normal's side), -1 under, 0 if both or
# neither. The floor's middle can't say: it can lie past its own doorway,
# as the Lucky Despot's foyer wraps round the passage out to its ramp, which
# turned its door's plane round, so the passage's walls and lintel were cut
# away from inside and showed the rooms behind them (bug report 197).
static func _floor_side(floor: PackedVector3Array, quad: Array, plane: Plane) -> int:
	var centre := Vector3.ZERO
	var bottom := INF
	for v: Array in quad:
		var corner := vec3(v)
		centre += corner
		bottom = minf(bottom, corner.y)
	centre /= quad.size()
	centre.y = bottom + 0.3
	for along: float in [0.3, 0.6, 1.0]:
		var over := _over_floor(floor, centre + plane.normal * along)
		var under := _over_floor(floor, centre - plane.normal * along)
		if over != under:
			return 1 if over else -1
	return 0


# A cell's floor (its <cell>_floor collision mesh: Galaxies' own, which says
# which cell you're in; cell_parts' "floor") as triangles in the building's space.
static func _floor_of(building: Node3D, floor: MeshInstance3D) -> PackedVector3Array:
	var out := PackedVector3Array()
	if floor == null or floor.mesh == null:
		return out
	var xf := _in_building(building, floor)
	for v in floor.mesh.get_faces():
		out.append(xf * v)
	return out


# Whether `at` (in the building's space) stands over the floor: a triangle of
# it under it, seen from above, and not above it.
static func _over_floor(floor: PackedVector3Array, at: Vector3) -> bool:
	var p := Vector2(at.x, at.z)
	for t in range(0, floor.size() - 2, 3):
		var a := floor[t]
		var b := floor[t + 1]
		var c := floor[t + 2]
		if minf(a.y, minf(b.y, c.y)) > at.y + 0.5:
			continue
		if Geometry2D.point_is_inside_triangle(p, Vector2(a.x, a.z), Vector2(b.x, b.z), Vector2(c.x, c.z)):
			return true
	return false

# The buildings with rooms (load_lit's) among `parent`'s children.
static func with_rooms(parent: Node) -> Array[Node3D]:
	var out: Array[Node3D] = []
	for node: Node in parent.get_children():
		if node.has_meta(ROOMS):
			out.append(node as Node3D)
	return out


# Galaxies draws a building's outside (its r0 cell) from within only through
# the portals that lead out; drawn whole, its walls cut through the rooms
# they wrap (Mos Eisley's starport's sandstone shell through its lobby's
# doorways). So the shell of a building's outside isn't drawn while the camera
# is in one of its rooms. The rest of the outside (its stairs, patio, the dome
# by the door: what's not around a room) stays, split off the first time
# someone goes in (docs/notes.md: from inside the combat hall they vanished).
# A room Galaxies sees the outside from (its cell's can_see_parent: an
# entrance, a foyer open to the street) keeps the shell, all of it but what
# lies in the room itself: hidden, the cloning centre's foyer showed its
# corridor where its front wall and roof were, cut off at a hard edge (bug
# report 91).
# What of its rooms reaches out past its outside (BEYOND) is drawn only while
# the camera's in one of them, and a cave's rooms as _keep_cave_rooms says.
# A camera in none of a building's rooms (in a wall, over a gap in the
# floors) while its pivot (`pivot`: the head or the ridden mount it looks out
# from) is in one is in the room the line out to it reaches (_room_along).
# Returns whether the camera's in a room (Lighting: no weather in its air).
static func update_exteriors(buildings: Array[Node3D], camera: Vector3, pivot := Vector3.INF) -> bool:
	var in_any := false
	for building in buildings:
		if not is_instance_valid(building):
			continue
		var room := room_at(building, camera)
		if room < 0 and pivot.is_finite() and pivot.distance_to(camera) <= PIVOT_REACH:
			var start := room_at(building, pivot)
			if start >= 0:
				var to_local := building.global_transform.affine_inverse()
				room = _room_along(building, start, to_local * pivot, to_local * camera)
		var inside := room >= 0
		var open: Array = building.get_meta(OPEN_ROOMS, [])
		var sees_out := inside and room < open.size() and bool(open[room])
		var hidden := inside and not sees_out
		var exterior := building.get_node_or_null(building.get_meta(EXTERIOR)) as Node3D
		if inside and exterior is MeshInstance3D and not building.has_meta(SPLIT):
			_split_exterior(building, exterior as MeshInstance3D)
		if exterior is MeshInstance3D and building.has_meta(SHELL):
			var shell := _shell_seen_from(building, exterior as MeshInstance3D, room if sees_out else -1)
			if (exterior as MeshInstance3D).mesh != shell:
				(exterior as MeshInstance3D).mesh = shell
		if exterior != null and exterior.visible == hidden:
			exterior.visible = not hidden
		for path: NodePath in building.get_meta(BEYOND, []):
			var past := building.get_node_or_null(path) as Node3D
			if past != null and past.visible != inside:
				past.visible = inside
		if building.has_meta(CAVE):
			_show_cave_rooms(building, camera, inside)
		in_any = in_any or inside
	return in_any


# Caves the camera's too far from to be in (none of those update_exteriors
# is asked about: game_session's): drawn as from outside (_show_cave_rooms).
static func update_far_caves(buildings: Array[Node3D], camera: Vector3) -> void:
	for building in buildings:
		if is_instance_valid(building) and building.has_meta(CAVE):
			_show_cave_rooms(building, camera, false)


# A cave's rooms (CAVE) for a camera at `camera` (global), `inside` one of
# them or not.
static func _show_cave_rooms(building: Node3D, camera: Vector3, inside: bool) -> void:
	var cave: Dictionary = building.get_meta(CAVE)
	var front := inside
	if not front:
		var local := building.global_transform.affine_inverse() * camera
		var exits: Array = cave["exits"]
		front = exits.is_empty()
		for plane: Plane in exits:
			if plane.distance_to(local) > 0.0:
				front = true
				break
	for key: String in ["mouths", "deep", "plugs"]:
		var shown := front if key == "mouths" else (inside if key == "deep" else not inside)
		for path: NodePath in cave[key]:
			var node := building.get_node_or_null(path) as Node3D
			if node != null and node.visible != shown:
				node.visible = shown


const SHELL := "swg_shell"  # its outside's shell, whole (after _split_exterior)
const SHELL_BY_ROOM := "swg_shell_by_room"  # and without what's in each room (room index -> mesh)


# The shell as seen from a room that sees out (`room`; -1: from anywhere
# else, whole): without its triangles whose middle is in the room's bounds
# (made once a room), but for those out past one of its doorways to the
# street that reach nowhere over its floor: the doorway's own sides, lintel
# and the porch round it, which Galaxies draws through the portal. A room's
# bounds take in what's beyond its doorway where the room wraps round it:
# from the Mos Eisley starport's foyer the front door's jambs, the wall over
# it and half the porch's side wall were gone, showing the street through
# the wall (bug report 148).
# Nor is the part of a wall across a doorway between two rooms that lies in
# its outline (_inner_doorways, _outside_doorways) drawn, unless the wall's
# out past the room's doorway to the street as above. Galaxies draws the
# outside from a room under the rooms seen through its portals, so an outer
# wall that a room's arch is cut through never shows in the arch; drawn, the
# wall of the cantina's dome closed the arch from its foyer into the main
# room, which you walked through as if it were open (bug report 181,
# Wayfar). The rest of such a wall stays: cut whole, the dome's 40 m wall
# went with the arch's 7 m, as did walls of 300 to 2,000 m2 at the Corellia
# and Naboo cantinas and starports, the theatres, Theed palace, Naboo's
# medical centre and the Yavin temples (bug report 197).
static func _shell_seen_from(building: Node3D, exterior: MeshInstance3D, room: int) -> Mesh:
	var whole := building.get_meta(SHELL) as ArrayMesh
	if room < 0 or whole == null:
		return whole
	var made: Dictionary = building.get_meta(SHELL_BY_ROOM, {})
	if made.has(room):
		return made[room]
	var bounds: AABB = (building.get_meta(ROOMS) as Array)[room]
	var floors: Array = building.get_meta(FLOORS, [])
	var floor: PackedVector3Array = floors[room] if room < floors.size() else PackedVector3Array()
	var all_exits: Array = building.get_meta(ROOM_EXITS, [])
	var exits: Array = all_exits[room] if room < all_exits.size() else []
	var doorways: Array = building.get_meta(INNER_DOORWAYS, [])
	var to_building := _in_building(building, exterior)
	var out := ArrayMesh.new()
	for s in whole.get_surface_count():
		var arrays := whole.surface_get_arrays(s)
		var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
		if indices.is_empty():
			indices = PackedInt32Array(range(vertices.size()))
		var kept := PackedInt32Array()
		var blends: Array = []  # vertices added where a wall's cut round a doorway: _blend_vertices
		for t in range(0, indices.size() - 2, 3):
			var a := to_building * vertices[indices[t]]
			var b := to_building * vertices[indices[t + 1]]
			var c := to_building * vertices[indices[t + 2]]
			var middle := (a + b + c) / 3.0
			var crossed: Array = [] if bounds.has_point(middle) else _doorways_crossed(a, b, c, doorways)
			var whole_kept := not bounds.has_point(middle) and crossed.is_empty()
			if whole_kept or _out_the_door(a, b, c, exits, floor, bounds):
				kept.append(indices[t])
				kept.append(indices[t + 1])
				kept.append(indices[t + 2])
				continue
			if crossed.is_empty():
				continue  # (in the room)
			var corners := PackedInt32Array([indices[t], indices[t + 1], indices[t + 2]])
			for piece: PackedVector3Array in _outside_doorways(a, b, c, crossed):
				var at := PackedInt32Array()
				for w in piece:
					var corner := -1
					for n in 3:
						if is_equal_approx(w[n], 1.0):
							corner = corners[n]
					if corner < 0:
						corner = vertices.size() + blends.size()
						blends.append([corners[0], corners[1], corners[2], w])
					at.append(corner)
				for k in range(1, piece.size() - 1):
					var p0 := a * piece[0].x + b * piece[0].y + c * piece[0].z
					var p1 := a * piece[k].x + b * piece[k].y + c * piece[k].z
					var p2 := a * piece[k + 1].x + b * piece[k + 1].y + c * piece[k + 1].z
					if (p1 - p0).cross(p2 - p0).length() > 1e-6:
						kept.append(at[0])
						kept.append(at[k])
						kept.append(at[k + 1])
		if kept.is_empty():
			kept = PackedInt32Array([indices[0], indices[0], indices[0]])  # (a surface still: overrides go by index)
		_blend_vertices(arrays, blends)
		arrays[Mesh.ARRAY_INDEX] = kept
		out.add_surface_from_arrays(whole.surface_get_primitive_type(s), arrays)
		out.surface_set_material(out.get_surface_count() - 1, whole.surface_get_material(s))
	made[room] = out
	building.set_meta(SHELL_BY_ROOM, made)
	return out


# Whether a triangle of the outside (building space) lies out past one of a
# room's doorways (`exits`, planes facing out) and nowhere over its floor:
# not its middle, nor points of it near its corners and edges' middles a
# hand (0.3 m) or more inside the floor's edge and in the room's bounds.
static func _out_the_door(a: Vector3, b: Vector3, c: Vector3, exits: Array, floor: PackedVector3Array,
		bounds: AABB) -> bool:
	if floor.is_empty():
		return false
	var middle := (a + b + c) / 3.0
	var past := false
	for plane: Plane in exits:
		if plane.distance_to(middle) > 0.01:
			past = true
			break
	if not past or _over_floor(floor, middle):
		return false
	for q in [a, b, c, (a + b) * 0.5, (b + c) * 0.5, (c + a) * 0.5]:
		var p: Vector3 = middle + ((q as Vector3) - middle) * 0.8
		if not bounds.has_point(p):
			continue
		var within := true
		for step in [Vector3.ZERO, Vector3(0.3, 0, 0), Vector3(-0.3, 0, 0), Vector3(0, 0, 0.3), Vector3(0, 0, -0.3)]:
			if not _over_floor(floor, p + (step as Vector3)):
				within = false
				break
		if within:
			return false
	return true


const SPLIT := "swg_exterior_split"  # its outside's shell and surroundings are apart


# Which of a building's rooms (its ROOMS' index) `at` (global) is in, or -1:
# in its bounds and over its floor (its bounds alone reach out past its
# walls: over the street by the cloning centre, its shell was hidden from
# outside).
static func room_at(building: Node3D, at: Vector3) -> int:
	var reach := float(building.get_meta(ROOMS_REACH, 1e9))
	if building.global_position.distance_squared_to(at) > reach * reach:
		return -1
	var local := building.global_transform.affine_inverse() * at
	var rooms: Array = building.get_meta(ROOMS, [])
	var floors: Array = building.get_meta(FLOORS, [])
	for i in rooms.size():
		if not (rooms[i] as AABB).grow(0.25).has_point(local):
			continue
		if i >= floors.size() or (floors[i] as PackedVector3Array).is_empty() \
				or _over_floor(floors[i], local):
			return i
	return -1


# The outside's triangles round a room (their middle within 1 m of one) stay
# in its mesh, the shell; the rest go to a mesh beside it, always drawn. A
# flat one not over a room's floor (a walkway along its wall, a step) isn't
# shell: it cuts through no room, and hidden it left the ground under it bare
# (the cloning centre's walkway, seen from its foyer). One running through a
# doorway between rooms is shell, wherever its middle is.
static func _split_exterior(building: Node3D, exterior: MeshInstance3D) -> void:
	building.set_meta(SPLIT, true)
	var source := exterior.mesh as ArrayMesh
	if source == null:
		return
	var to_building := _in_building(building, exterior)
	var rooms: Array[AABB] = []
	for room: AABB in building.get_meta(ROOMS):
		rooms.append(room.grow(1.0))
	var floors: Array = building.get_meta(FLOORS, [])
	var doorways: Array = building.get_meta(INNER_DOORWAYS, [])
	var shell := ArrayMesh.new()
	var outer := ArrayMesh.new()
	for s in source.get_surface_count():
		var arrays := source.surface_get_arrays(s)
		var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
		if indices.is_empty():
			indices = PackedInt32Array(range(vertices.size()))
		var shell_idx := PackedInt32Array()
		var outer_idx := PackedInt32Array()
		for t in range(0, indices.size() - 2, 3):
			var a := to_building * vertices[indices[t]]
			var b := to_building * vertices[indices[t + 1]]
			var c := to_building * vertices[indices[t + 2]]
			var middle := (a + b + c) / 3.0
			var round_a_room := false
			for room in rooms:
				if room.has_point(middle):
					round_a_room = true
					break
			if round_a_room and absf((b - a).cross(c - a).normalized().y) > 0.8:
				round_a_room = false
				for floor: PackedVector3Array in floors:
					if _over_floor(floor, middle):
						round_a_room = true
						break
			if not round_a_room and _through_doorway(a, b, c, doorways):
				round_a_room = true  # (through a doorway between rooms: _shell_seen_from leaves it out)
			var into := shell_idx if round_a_room else outer_idx
			into.append(indices[t])
			into.append(indices[t + 1])
			into.append(indices[t + 2])
		for pair: Array in [[shell, shell_idx], [outer, outer_idx]]:
			if (pair[1] as PackedInt32Array).is_empty():
				continue
			var part := arrays.duplicate()
			part[Mesh.ARRAY_INDEX] = pair[1]
			var mesh := pair[0] as ArrayMesh
			mesh.add_surface_from_arrays(source.surface_get_primitive_type(s), part)
			# Its material as drawn (an override: the additive glow's), now its own.
			var material := exterior.get_surface_override_material(s)
			mesh.surface_set_material(mesh.get_surface_count() - 1,
					material if material != null else source.surface_get_material(s))
	if outer.get_surface_count() == 0:
		building.set_meta(SHELL, source)
		return  # all of it is shell
	var around := MeshInstance3D.new()
	around.name = exterior.name + "_around"
	around.mesh = outer
	around.transform = exterior.transform
	around.material_override = exterior.material_override
	around.cast_shadow = exterior.cast_shadow
	around.visibility_range_end = exterior.visibility_range_end
	around.visibility_range_end_margin = exterior.visibility_range_end_margin
	exterior.get_parent().add_child(around)
	exterior.mesh = shell
	building.set_meta(SHELL, shell)
	for i in exterior.get_surface_override_material_count():
		exterior.set_surface_override_material(i, null)  # (by surface index, which the split changed)


static func _in_building(building: Node3D, node: Node3D) -> Transform3D:
	var xf := Transform3D.IDENTITY
	var at: Node = node
	while at != null and at != building:
		if at is Node3D:
			xf = (at as Node3D).transform * xf
		at = at.get_parent()
	return xf


# Physics collision from a building's drawn cells (each <cell>_mesh: walls,
# vaulted ceilings, the outside's domes), for the camera only: movement is
# core's, which has floors and the walls along their edges, not ceilings.
static func add_camera_collision(building: Node) -> void:
	for mesh in building.find_children("*_mesh", "MeshInstance3D", true, false):
		(mesh as MeshInstance3D).create_trimesh_collision()
	for mesh in building.find_children("*_beyond", "MeshInstance3D", true, false):  # (BEYOND: walled in all the same)
		(mesh as MeshInstance3D).create_trimesh_collision()


# The additive material for a glTF material swgtool marked as one (extras
# {"blend": "add"}: Galaxies' glowing panels), else null. Unlit, so the same
# inside and out.
static func additive_material(original: Material) -> ShaderMaterial:
	if original == null or not original.has_meta("extras"):
		return null
	var extras: Variant = original.get_meta("extras")
	if not extras is Dictionary or (extras as Dictionary).get("blend", "") != "add":
		return null
	var material := ShaderMaterial.new()
	material.shader = ADD_SHADER
	var base := original as BaseMaterial3D
	if base != null:
		if base.albedo_texture != null:
			material.set_shader_parameter("albedo_texture", base.albedo_texture)
		material.set_shader_parameter("albedo_color", base.albedo_color)
	return material


# Draws a model's additive materials (additive_material) as they are drawn.
static func draw_additive(model: Node) -> void:
	for mesh: MeshInstance3D in model.find_children("*", "MeshInstance3D", true, false):
		if mesh.mesh == null:
			continue
		for surface in mesh.mesh.get_surface_count():
			var material := additive_material(mesh.get_active_material(surface))
			if material != null:
				mesh.set_surface_override_material(surface, material)


# Replaces each surface's material with the cell shader and the cell's lights.
# `to_building` takes the mesh's space to the building's (furniture in it;
# a cell's own mesh is in the building's already). Returns its surfaces'
# materials (light_surface).
static func apply_cell_lighting(mesh: MeshInstance3D, cell: Dictionary,
		to_building := Transform3D.IDENTITY) -> Array[ShaderMaterial]:
	var made: Array[ShaderMaterial] = []
	mesh.layers = INTERIOR_LAYER
	var ambient := Vector3.ZERO
	var parallel_direction := PackedVector3Array()
	var parallel_color := PackedVector3Array()
	var point_position := PackedVector3Array()
	var point_color := PackedVector3Array()
	var point_attenuation := PackedVector3Array()
	for light: Dictionary in cell["lights"]:
		var color := vec3(light["color"])
		match light["kind"]:
			"ambient":
				ambient += color
			"parallel":
				if parallel_direction.size() < MAX_CELL_LIGHTS:
					parallel_direction.append(vec3(light["direction"]))
					parallel_color.append(color)
			"point":
				if point_position.size() < MAX_CELL_POINTS:
					point_position.append(vec3(light["position"]))
					point_color.append(color)
					point_attenuation.append(vec3(light["attenuation"]))
	var parallel_count := parallel_direction.size()
	var point_count := point_position.size()
	parallel_direction.resize(MAX_CELL_LIGHTS)
	parallel_color.resize(MAX_CELL_LIGHTS)
	point_position.resize(MAX_CELL_POINTS)
	point_color.resize(MAX_CELL_POINTS)
	point_attenuation.resize(MAX_CELL_POINTS)
	var glows: Dictionary = cell.get(RoomMood.GLOW, {})  # (a dim room's glowing parts)

	for surface in mesh.mesh.get_surface_count():
		var active := mesh.get_active_material(surface)
		if active is ShaderMaterial and (active as ShaderMaterial).shader == ADD_SHADER:
			continue  # lit by nothing but itself (draw_additive)
		var additive := additive_material(active)
		if additive != null:
			mesh.set_surface_override_material(surface, additive)
			continue
		var material := ShaderMaterial.new()
		var original := active as BaseMaterial3D
		# Drawn as the material's effect draws (swgtool: glTF's alpha modes).
		material.shader = CELL_SHADER
		match SwgColors.blend_of(original):  # (BLEND imports as a depth prepass: report 373)
			SwgColors.Blend.ALPHA:
				material.shader = CELL_ALPHA_SHADER
			SwgColors.Blend.CUTOUT:
				material.shader = CELL_CUTOUT_SHADER
		if original != null and original.albedo_texture != null:
			material.set_shader_parameter("albedo_texture", original.albedo_texture)
		if original != null:
			material.set_shader_parameter("albedo_color", original.albedo_color)
		material.set_shader_parameter("ambient", ambient)
		material.set_shader_parameter("parallel_count", parallel_count)
		material.set_shader_parameter("parallel_direction", parallel_direction)
		material.set_shader_parameter("parallel_color", parallel_color)
		material.set_shader_parameter("point_count", point_count)
		material.set_shader_parameter("point_position", point_position)
		material.set_shader_parameter("point_color", point_color)
		material.set_shader_parameter("point_attenuation", point_attenuation)
		material.set_shader_parameter("to_building", Projection(to_building))
		if original != null:
			for part: String in glows:
				if original.resource_name.contains(part):
					material.set_shader_parameter("glow", float(glows[part]))
		made.append(material)
		mesh.set_surface_override_material(surface, material)
	return made


# Draws a room's surface (one of apply_cell_lighting's) with what the moving
# lights add to it, or without.
static func light_surface(material: ShaderMaterial, on: bool) -> void:
	if not on:
		material.next_pass = null
		return
	if not material.has_meta(LIGHTS_PASS):
		var lights := ShaderMaterial.new()
		lights.shader = LIGHTS_SHADERS[material.shader]
		lights.render_priority = Material.RENDER_PRIORITY_MIN  # (before smoke and glass in front of it)
		for parameter: String in ["albedo_texture", "albedo_color"]:
			var value: Variant = material.get_shader_parameter(parameter)
			if value != null:
				lights.set_shader_parameter(parameter, value)
		material.set_meta(LIGHTS_PASS, lights)
	material.next_pass = material.get_meta(LIGHTS_PASS)



static func vec3(values: Array) -> Vector3:
	return Vector3(values[0], values[1], values[2])
