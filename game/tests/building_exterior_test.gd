extends SceneTree

# A building's outside shell is hidden only while the camera is in one of its
# rooms: over the room's floor, not merely inside its bounds, which reach out
# past its walls (beside Mos Eisley's cloning centre its shell vanished from
# the street). Not in a room that sees out (its foyer). Needs the imported Mos Eisley city. Run:
#   godot --headless --path game --script res://tests/building_exterior_test.gd

const SwgBuilding = preload("res://rendering/swg_building.gd")
const FILE := "res://imported_assets/terrain/tatooine_mos_eisley_city/mun_tato_cloning_s01.gltf"
const STARPORT := "res://imported_assets/terrain/tatooine_mos_eisley_city/mun_tato_starport_s01_u01.gltf"
const CANTINA := "res://imported_assets/terrain/tatooine_mos_eisley_city/thm_tato_cantina.gltf"

var _failures := 0


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failures += 1


# The Mos Eisley starport's foyer (open to the street) wraps round its front
# door, so its bounds take in the doorway: from inside, the door's jambs, the
# wall over it and half the porch's side wall were cut away with the rest of
# what's in the foyer's bounds (bug report 148). They're out past the door,
# over none of the foyer's floor: drawn. What's over its floor stays cut.
func _starport_front_door() -> void:
	var building := SwgBuilding.load_lit(STARPORT)
	_check(building != null, "the starport loads")
	if building == null:
		return
	root.add_child(building)
	var exterior := building.get_node(building.get_meta(SwgBuilding.EXTERIOR)) as MeshInstance3D
	var floors: Array = building.get_meta(SwgBuilding.FLOORS)
	var rooms: Array = building.get_meta(SwgBuilding.ROOMS)
	var exits: Array = building.get_meta(SwgBuilding.ROOM_EXITS)
	var at := Vector3(-3.71, 0.64 + 1.7, 75.97)  # in the foyer, by the door (the report's spot)
	var room := SwgBuilding.room_at(building, building.global_transform * at)
	_check(room == 0, "by the front door: in the foyer (room 0, got %d)" % room)
	_check(room >= 0 and (exits[room] as Array).size() == 1, "the foyer has one doorway out")
	var list: Array[Node3D] = [building]
	SwgBuilding.update_exteriors(list, building.global_transform * at)
	var seen := exterior.mesh
	_check(exterior.visible and seen != building.get_meta(SwgBuilding.SHELL), "in the foyer: its shell drawn, cut")
	if room < 0:
		return
	var to_building := SwgBuilding._in_building(building, exterior)
	# Triangles' middles, building space: the west jamb's, the wall over
	# the door (outside), the porch's east side wall's upper half.
	var wanted := {"west jamb": Vector3(-3.05, 1.64, 78.54), "over the door": Vector3(1.32, 4.75, 79.0),
			"porch wall": Vector3(4.26, 3.4, 80.65)}
	var found := {}
	var over_floor := 0
	var faces := seen.get_faces()
	for i in range(0, faces.size() - 2, 3):
		if faces[i] == faces[i + 1]:
			continue
		var middle := to_building * ((faces[i] + faces[i + 1] + faces[i + 2]) / 3.0)
		for what: String in wanted:
			if middle.distance_to(wanted[what]) < 0.6:
				found[what] = true
		var flat := absf((faces[i + 1] - faces[i]).cross(faces[i + 2] - faces[i]).normalized().y) > 0.8
		if (rooms[room] as AABB).has_point(middle) and not flat and SwgBuilding._over_floor(floors[room], middle):
			over_floor += 1
	for what: String in wanted:
		_check(found.has(what), "from the foyer, the front door's %s drawn" % what)
	_check(over_floor == 0, "none of the shell over the foyer's floor drawn (%d)" % over_floor)


# The cantina's second foyer (open to the street) has an arch into the main
# room, cut through the outer wall of the cantina's dome. Drawn from the
# foyer, that wall closed the arch, though you walked through it (bug report
# 181, Wayfar). It runs through the doorway between the rooms: not drawn.
func _cantina_arch() -> void:
	var building := SwgBuilding.load_lit(CANTINA)
	_check(building != null, "the cantina loads")
	if building == null:
		return
	root.add_child(building)
	var exterior := building.get_node(building.get_meta(SwgBuilding.EXTERIOR)) as MeshInstance3D
	var open: Array = building.get_meta(SwgBuilding.OPEN_ROOMS)
	var at := Vector3(-31.3, 0.1 + 1.7, 0.45)  # in the second foyer, before the arch (the report's spot)
	var room := SwgBuilding.room_at(building, building.global_transform * at)
	_check(room == 1 and bool(open[room]), "before the arch: in the second foyer (room 1, got %d), open" % room)
	var list: Array[Node3D] = [building]
	SwgBuilding.update_exteriors(list, building.global_transform * at)
	_check(exterior.visible and exterior.mesh != building.get_meta(SwgBuilding.SHELL),
			"in the second foyer: its shell drawn, cut")
	var to_building := SwgBuilding._in_building(building, exterior)
	var faces := exterior.mesh.get_faces()
	var blocking := 0
	for y in [0.6, 1.8, 3.0]:
		for z in [-1.0, 1.5, 4.0]:
			var to := Vector3(-26.8, y, z)  # through the arch, just into the main room
			for i in range(0, faces.size() - 2, 3):
				if Geometry3D.segment_intersects_triangle(at, to, to_building * faces[i],
						to_building * faces[i + 1], to_building * faces[i + 2]) != null:
					blocking += 1
	_check(blocking == 0, "nothing of the shell in the arch (%d hits)" % blocking)


func _process(_delta: float) -> bool:
	var building := SwgBuilding.load_lit(FILE)
	root.add_child(building)
	var exterior := building.get_node(building.get_meta(SwgBuilding.EXTERIOR)) as Node3D
	var rooms: Array = building.get_meta(SwgBuilding.ROOMS)
	var floors: Array = building.get_meta(SwgBuilding.FLOORS)
	var list: Array[Node3D] = [building]
	# Over a room's floor (the middle of one of its triangles), eye high.
	var f: PackedVector3Array = floors[3]  # spawn
	var on := (f[0] + f[1] + f[2]) / 3.0 + Vector3(0, 1.7, 0)
	SwgBuilding.update_exteriors(list, building.global_transform * on)
	_check(not exterior.visible, "in the spawn room: its outside's shell hidden")
	# In a room's bounds but over none of the floors: outside.
	var off := Vector3.INF
	var box := (rooms[3] as AABB)
	var x := box.position.x
	while x < box.end.x and off == Vector3.INF:
		var z := box.position.z
		while z < box.end.z:
			var p := Vector3(x, box.position.y + 1.7, z)
			var any := false
			for fl: PackedVector3Array in floors:
				if SwgBuilding._over_floor(fl, p):
					any = true
			if not any:
				off = p
				break
			z += 0.5
		x += 0.5
	_check(off != Vector3.INF, "the spawn room's bounds reach past its floor")
	SwgBuilding.update_exteriors(list, building.global_transform * off)
	_check(exterior.visible, "beside it, outside: its shell drawn")
	SwgBuilding.update_exteriors(list, building.global_transform * on)
	_check(not exterior.visible, "back in: hidden again")
	# The walkway along its front (flat, beside the foyer: in the shell's
	# reach, over no room's floor) is drawn still: hidden, it left the
	# ground bare from the foyer.
	var around := exterior.get_parent().get_node_or_null(NodePath(str(exterior.name) + "_around")) as MeshInstance3D
	_check(around != null and around.visible, "split: the outside round the rooms kept apart, drawn")
	var walkway := Vector3(2.5, 0.08, 18.5)  # the foyer's entrance, outside (its walked floor)
	var in_shell := 0
	var in_around := 0
	var to_building := SwgBuilding._in_building(building, exterior)
	for part: Array in [[exterior as MeshInstance3D, "shell"], [around, "around"]]:
		if part[0] == null:
			continue
		var faces := ((part[0] as MeshInstance3D).mesh as Mesh).get_faces()
		for i in range(0, faces.size() - 2, 3):
			var a := to_building * faces[i]
			var b := to_building * faces[i + 1]
			var c := to_building * faces[i + 2]
			if absf((a.y + b.y + c.y) / 3.0 - walkway.y) > 0.3 or not Geometry2D.point_is_inside_triangle(
					Vector2(walkway.x, walkway.z), Vector2(a.x, a.z), Vector2(b.x, b.z), Vector2(c.x, c.z)):
				continue
			if part[1] == "shell":
				in_shell += 1
			else:
				in_around += 1
	_check(in_around > 0 and in_shell == 0, "the walkway by its entrance drawn from inside (%d kept, %d hidden)"
			% [in_around, in_shell])
	# In the foyer, open to the street (Galaxies' can_see_parent): the shell
	# drawn (its front wall and roof over the entrance: bug report 91), all
	# but what's in the foyer itself; back in the spawn room, hidden again.
	var foyer := (floors[0] as PackedVector3Array)
	var in_foyer := (foyer[0] + foyer[1] + foyer[2]) / 3.0 + Vector3(0, 1.7, 0)
	_check(SwgBuilding.room_at(building, building.global_transform * in_foyer) == 0, "the foyer's room is room 0")
	SwgBuilding.update_exteriors(list, building.global_transform * in_foyer)
	var whole := building.get_meta(SwgBuilding.SHELL) as Mesh
	var seen := (exterior as MeshInstance3D).mesh
	_check(exterior.visible and seen != null and seen != whole, "in the foyer: its shell drawn, cut round the foyer")
	var foyer_box := (rooms[0] as AABB)
	var inside_left := 0
	var faces := seen.get_faces()
	for i in range(0, faces.size() - 2, 3):
		var middle := to_building * ((faces[i] + faces[i + 1] + faces[i + 2]) / 3.0)
		if foyer_box.has_point(middle) and faces[i] != faces[i + 1]:
			inside_left += 1
	_check(inside_left == 0 and faces.size() > 0, "none of it in the foyer (%d faces drawn)" % (faces.size() / 3))
	SwgBuilding.update_exteriors(list, building.global_transform * on)
	_check(not exterior.visible and (exterior as MeshInstance3D).mesh == whole, "in the spawn room: hidden, whole")
	_starport_front_door()
	_cantina_arch()
	quit(1 if _failures > 0 else 0)
	return true
