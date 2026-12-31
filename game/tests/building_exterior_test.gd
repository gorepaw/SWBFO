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
const DESPOT := "res://imported_assets/terrain/tatooine_mos_eisley_city/thm_tato_lucky_despot.gltf"
const THEATER := "res://imported_assets/terrain/tatooine_mos_eisley_city/mun_tato_guild_theater_s01.gltf"
const CAVE := "res://imported_assets/terrain/naboo_city/thm_all_cave_s01_damprock.gltf"  # (the Mummer cave's)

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
	# The dome's wall the arch is cut through runs 40 m (one triangle): only
	# the part in the arch goes. Beside the arch, past its edge, it's drawn
	# (cut whole, it was gone: bug report 197).
	for beside: Vector3 in [Vector3(-27.78, 1.0, 7.03), Vector3(-27.78, 1.0, 12.0), Vector3(-27.78, 1.0, -6.0)]:
		var hits := 0
		for i in range(0, faces.size() - 2, 3):
			if Geometry3D.segment_intersects_triangle(beside - Vector3(0.4, 0, 0), beside + Vector3(0.4, 0, 0),
					to_building * faces[i], to_building * faces[i + 1], to_building * faces[i + 2]) != null:
				hits += 1
		_check(hits > 0, "the dome's wall beside the arch drawn at %s" % beside)


# Bug report 197: the Lucky Despot's foyer wraps round the short passage out
# of its front door to the ramp, so its floor's middle lies past the door,
# which turned the door's plane round: the passage's side walls and lintel
# (the outside's, past the door) were cut away from inside the foyer, and
# the rooms behind them showed through. The door faces out (+x); they're drawn.
func _despot_front_door() -> void:
	var building := SwgBuilding.load_lit(DESPOT)
	_check(building != null, "the Lucky Despot loads")
	if building == null:
		return
	root.add_child(building)
	var exterior := building.get_node(building.get_meta(SwgBuilding.EXTERIOR)) as MeshInstance3D
	var exits: Array = building.get_meta(SwgBuilding.ROOM_EXITS)
	var at := Vector3(3.5, 9.01 + 1.7, 17.5)  # in the foyer, before the door (the report's camera, near)
	var room := SwgBuilding.room_at(building, building.global_transform * at)
	_check(room == 0, "before the front door: in the foyer (room 0, got %d)" % room)
	if room < 0:
		return
	_check((exits[room] as Array).size() == 1 and ((exits[room] as Array)[0] as Plane).normal.x > 0.9,
			"the foyer's door faces out, to the ramp (+x)")
	var list: Array[Node3D] = [building]
	SwgBuilding.update_exteriors(list, building.global_transform * at)
	var seen := exterior.mesh
	_check(exterior.visible and seen != building.get_meta(SwgBuilding.SHELL), "in the foyer: its shell drawn, cut")
	var to_building := SwgBuilding._in_building(building, exterior)
	# Triangles' middles, building space: the passage's two side walls and
	# the lintel over its outer end.
	var wanted := {"south wall": Vector3(7.67, 11.0, 16.0), "north wall": Vector3(7.67, 10.0, 19.65),
			"lintel": Vector3(9.33, 13.33, 17.22)}
	var found := {}
	var faces := seen.get_faces()
	for i in range(0, faces.size() - 2, 3):
		var middle := to_building * ((faces[i] + faces[i + 1] + faces[i + 2]) / 3.0)
		for what: String in wanted:
			if middle.distance_to(wanted[what]) < 0.3:
				found[what] = true
	for what: String in wanted:
		_check(found.has(what), "from the foyer, the front door passage's %s drawn" % what)
	# And looking out of the door from the report's camera, sideways through
	# the passage's walls: they're hit.
	var camera := Vector3(2.95, 12.09, 17.52)
	for to: Vector3 in [Vector3(9.5, 10.5, 15.5), Vector3(9.5, 10.5, 20.2)]:
		var hits := 0
		for i in range(0, faces.size() - 2, 3):
			if Geometry3D.segment_intersects_triangle(camera, to, to_building * faces[i],
					to_building * faces[i + 1], to_building * faces[i + 2]) != null:
				hits += 1
		_check(hits > 0, "from the foyer, the passage's wall stands between the camera and %s" % to)


# The guild theater's backstage reaches 3.2 m past its back wall (x -27.83)
# for its last 15 m. From the street, that part of its floor stood beside the
# wall, a slab 1.5 m up with its trim (bug report 228): swgtool puts it in the
# room's _beyond node, drawn only while the camera's in one of the rooms.
func _theater_backstage() -> void:
	var building := SwgBuilding.load_lit(THEATER)
	_check(building != null, "the theater loads")
	if building == null:
		return
	root.add_child(building)
	var beyond: Array = building.get_meta(SwgBuilding.BEYOND, [])
	_check(beyond.size() == 2, "its side backstage and backstage have parts past its wall (%d)" % beyond.size())
	var past := building.find_child("backstage_beyond", true, false) as MeshInstance3D
	var kept := building.find_child("backstage_mesh", true, false) as MeshInstance3D
	_check(past != null and kept != null, "the backstage's mesh and its part past the wall")
	if past == null or kept == null:
		return
	_check(not past.visible, "loaded: the part past the wall hidden")
	var to_building := SwgBuilding._in_building(building, kept)
	var out_past := 0
	var faces := kept.mesh.get_faces()
	for i in range(0, faces.size() - 2, 3):
		if (to_building * ((faces[i] + faces[i + 1] + faces[i + 2]) / 3.0)).x < -27.84:
			out_past += 1
	_check(out_past == 0, "none of the backstage's own mesh past the wall (%d)" % out_past)
	var list: Array[Node3D] = [building]
	var street := Vector3(-32.2, 0.4 + 1.7, 64.5)  # the report's spot, by the wall
	SwgBuilding.update_exteriors(list, building.global_transform * street)
	_check(SwgBuilding.room_at(building, building.global_transform * street) < 0 and not past.visible,
			"in the street beside it: not drawn")
	const BACKSTAGE := 7  # (cell 8: rooms are the cells after the outside)
	var backstage := Vector3(0, 2.1 + 1.7, 73)  # behind the stage
	var room := SwgBuilding.room_at(building, building.global_transform * backstage)
	SwgBuilding.update_exteriors(list, building.global_transform * backstage)
	_check(room == BACKSTAGE and past.visible, "in the backstage (room %d): drawn" % room)
	var strip := Vector3(-30, 2.1 + 1.7, 70)  # the room's own, past the wall
	room = SwgBuilding.room_at(building, building.global_transform * strip)
	SwgBuilding.update_exteriors(list, building.global_transform * strip)
	_check(room == BACKSTAGE and past.visible, "past the wall, over its floor: still in the backstage (room %d)" % room)
	SwgBuilding.update_exteriors(list, building.global_transform * street)
	_check(not past.visible, "back in the street: hidden again")


# Riding a mount in the starport's lobby (foyer4), by the ticket terminals:
# the rider's camera has no boom (vehicles keep their framing), so 7 m back
# toward the front door it stood in the wall between the lobby and the
# foyer, in none of the rooms, and the outside's shell was drawn whole. Its
# sandstone wall across the lobby (z 62, 28 m wide) stood through the floor
# beside the terminals; turned a little, the camera was back in the lobby and
# it was gone (admin reports 319: "boulder still there at this angle", and
# 320: "not at this one"). With its pivot, the camera's in the room the line
# out to it reaches: the lobby, through no portal. Out the front door, the
# line crosses the doorway to the street: outside.
func _starport_rider_camera() -> void:
	var building := SwgBuilding.load_lit(STARPORT)
	_check(building != null, "the starport loads (rider)")
	if building == null:
		return
	root.add_child(building)
	var exterior := building.get_node(building.get_meta(SwgBuilding.EXTERIOR)) as MeshInstance3D
	var rooms: Array = building.get_meta(SwgBuilding.ROOMS)
	var floors: Array = building.get_meta(SwgBuilding.FLOORS)
	var list: Array[Node3D] = [building]
	const LOBBY := 3  # foyer4
	var feet := Vector3(-1.74, 0.8, 65.23)  # the reports' spot (Galaxies 3553.7 -4800.6), in the starport's space
	var pivot := feet + Vector3(0, 2.0, 0)
	_check(SwgBuilding.room_at(building, pivot) == LOBBY, "the rider's in the lobby (room %d)" % SwgBuilding.room_at(building, pivot))
	var to_building := SwgBuilding._in_building(building, exterior)
	var walled := 0
	for deg: int in [0, 15, 30, 330, 345]:
		var a := deg_to_rad(float(deg))
		var camera := feet + Vector3(sin(a) * 6.6, 2.2, cos(a) * 6.6)  # 6.9 m from the feet
		var was := SwgBuilding.room_at(building, camera)
		if was < 0:
			walled += 1
		SwgBuilding.update_exteriors(list, camera)
		var before := exterior.visible
		SwgBuilding.update_exteriors(list, camera, pivot)
		_check(not exterior.visible, "camera %d deg behind (room_at %d, shell drawn without its pivot: %s): the lobby's, shell hidden"
				% [deg, was, before])
	_check(walled >= 3, "the reports' camera spots are in none of the rooms (%d of 5)" % walled)
	# The shell's wall across the lobby is what showed.
	var across := 0.0
	var whole := building.get_meta(SwgBuilding.SHELL) as Mesh
	var faces := whole.get_faces()
	for i in range(0, faces.size() - 2, 3):
		var p0 := to_building * faces[i]
		var p1 := to_building * faces[i + 1]
		var p2 := to_building * faces[i + 2]
		var n := (p1 - p0).cross(p2 - p0)
		var middle := (p0 + p1 + p2) / 3.0
		if absf(n.normalized().y) < 0.8 and (rooms[LOBBY] as AABB).has_point(middle) \
				and SwgBuilding._over_floor(floors[LOBBY], middle):
			across += n.length() * 0.5
	_check(across > 100.0, "the shell has walls over the lobby's floor (%.0f m2): hidden from it" % across)
	# Out the front door: from the foyer by the door to a camera in the street.
	var by_door := Vector3(0, 2.3, 76.0)
	var street := Vector3(0, 3.0, 85.0)
	_check(SwgBuilding.room_at(building, by_door) == 0 and SwgBuilding.room_at(building, street) < 0,
			"by the front door in the foyer, the camera out in the street")
	_check(SwgBuilding._room_along(building, 0, by_door, street) == -1, "the line out crosses the front door: outside")
	SwgBuilding.update_exteriors(list, street, by_door)
	_check(exterior.visible and exterior.mesh == whole, "from the street: the shell drawn whole")
	SwgBuilding.update_exteriors(list, pivot, pivot)
	_check(not exterior.visible, "the camera back in the lobby: hidden")
	building.queue_free()


# A cave is drawn from outside only through its mouth, as Galaxies draws
# rooms: its mouth's room while the camera's in front of the doorway out,
# the rooms deeper in only from inside, and a dark panel in the doorway from
# the first to the second meanwhile (admin reports 376, 377: rock out of the
# hill behind the Mummer cave, "all crazy from behind").
func _cave_from_outside() -> void:
	var building := SwgBuilding.load_lit(CAVE)
	_check(building != null, "the cave loads")
	if building == null:
		return
	root.add_child(building)
	var cave: Dictionary = building.get_meta(SwgBuilding.CAVE, {})
	_check((cave.get("mouths", []) as Array).size() == 1 and (cave.get("deep", []) as Array).size() == 10,
			"one mouth room (r1), ten deeper in")
	_check((cave.get("plugs", []) as Array).size() == 1 and (cave.get("exits", []) as Array).size() == 1,
			"one doorway from the mouth on (r1 to r2), one out")
	if (cave.get("plugs", []) as Array).size() != 1 or (cave.get("exits", []) as Array).size() != 1:
		return
	var mouth := building.find_child("r1_mesh", true, false) as Node3D
	var deep := building.find_child("r4_mesh", true, false) as Node3D
	var plug := building.get_node(cave["plugs"][0]) as MeshInstance3D
	_check(mouth.visible and not deep.visible and plug.visible, "loaded: the mouth drawn, r4 not, the panel up")
	var portals: Array = building.get_meta(SwgBuilding.PORTALS)
	var door: PackedVector3Array = portals[0]  # r1's doorway out
	var middle := (door[0] + door[1] + door[2] + door[3]) / 4.0
	var out: Plane = cave["exits"][0]
	var list: Array[Node3D] = [building]
	var front := middle + out.normal * 6.0
	SwgBuilding.update_exteriors(list, building.global_transform * front)
	_check(SwgBuilding.room_at(building, building.global_transform * front) < 0 and mouth.visible and not deep.visible
			and plug.visible, "6 m out in front of the mouth: the mouth drawn, r4 not, the panel up")
	var behind := middle - out.normal * 60.0 + Vector3(0, 40, 0)
	SwgBuilding.update_exteriors(list, building.global_transform * behind)
	_check(SwgBuilding.room_at(building, building.global_transform * behind) < 0 and not mouth.visible
			and not deep.visible, "behind the hill: none of it drawn")
	var floors: Array = building.get_meta(SwgBuilding.FLOORS)
	var f: PackedVector3Array = floors[0]
	var inside := (f[0] + f[1] + f[2]) / 3.0 + Vector3(0, 1.7, 0)
	SwgBuilding.update_exteriors(list, building.global_transform * inside)
	_check(SwgBuilding.room_at(building, building.global_transform * inside) == 0 and mouth.visible and deep.visible
			and not plug.visible, "in the mouth's room: all of it drawn, the panel down")
	SwgBuilding.update_exteriors(list, Vector3(1e12, 1e12, 1e12))
	SwgBuilding.update_far_caves(list, building.global_transform * (middle - out.normal * 900.0))
	_check(not mouth.visible and not deep.visible and plug.visible, "900 m behind it: none of it drawn")
	SwgBuilding.update_far_caves(list, building.global_transform * (middle + out.normal * 900.0))
	_check(mouth.visible and not deep.visible and plug.visible, "900 m out in front: the mouth drawn")
	var cantina := SwgBuilding.load_lit(CANTINA)
	_check(cantina != null and not cantina.has_meta(SwgBuilding.CAVE), "a cantina isn't a cave")
	if cantina != null:
		cantina.free()
	building.queue_free()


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
	_despot_front_door()
	_theater_backstage()
	_starport_rider_camera()
	_cave_from_outside()
	quit(1 if _failures > 0 else 0)
	return true
