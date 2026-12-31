extends SceneTree

# Every room of a building is lit with its own lights and keeps its texture,
# and is a room of its own (its floor, its bounds), also where cells share a
# name: the research facility's eight are all "hall", which Godot names hall,
# hall3, hall4... (their meshes hall_mesh, hall_mesh2...). Looked up by name,
# every hall found the first hall's mesh, lit it eight times, from the second
# on with no texture (bug report 394: the stairway down drawn bare), and the
# other seven halls were no rooms. Needs Naboo's imported city. Run:
#   godot --headless --path game --script res://tests/building_cells_test.gd

const SwgBuilding = preload("res://rendering/swg_building.gd")
const FACILITY := "res://imported_assets/terrain/naboo_city/poi_all_impl_bunker_research_facility_s01.gltf"
const BUNKER := "res://imported_assets/terrain/naboo_city/poi_all_impl_bunker_s01.gltf"

var _failures := 0


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failures += 1


func _init() -> void:
	for file: String in [FACILITY, BUNKER]:
		_building(file)
	if _failures > 0:
		print("FAIL: %d checks" % _failures)
		quit(1)
	else:
		print("all passed")
		quit(0)


func _building(file: String) -> void:
	var name := file.get_file()
	var cells: Array = JSON.parse_string(FileAccess.get_file_as_string(file.get_basename() + ".json"))["cells"]
	var building := SwgBuilding.load_lit(file)
	_check(building != null, "%s loads" % name)
	if building == null:
		return
	root.add_child(building)
	var parts := SwgBuilding.cell_parts(building, cells)
	var meshes := {}
	for i in cells.size():
		var mesh := parts[i].get("mesh") as MeshInstance3D
		_check(mesh != null, "%s cell %d (%s) has its mesh" % [name, i, cells[i]["name"]])
		_check(parts[i].get("floor") != null, "%s cell %d (%s) has its floor" % [name, i, cells[i]["name"]])
		if mesh == null:
			continue
		_check(not meshes.has(mesh), "%s cell %d (%s): a mesh of its own" % [name, i, cells[i]["name"]])
		meshes[mesh] = true
		if i == 0:
			continue
		var bare := 0
		var unlit := 0
		for surface in mesh.mesh.get_surface_count():
			var material := mesh.get_active_material(surface) as ShaderMaterial
			if material == null:
				unlit += 1
				continue
			if material.shader == SwgBuilding.ADD_SHADER:
				continue
			if material.get_shader_parameter("albedo_texture") == null:
				bare += 1
		_check(unlit == 0 and bare == 0, "%s cell %d (%s): every surface lit as its room, textured (%d unlit, %d bare)"
				% [name, i, cells[i]["name"], unlit, bare])
	var rooms: Array = building.get_meta(SwgBuilding.ROOMS, [])
	var floors: Array = building.get_meta(SwgBuilding.FLOORS, [])
	_check(rooms.size() == cells.size() - 1, "%s: %d rooms (got %d)" % [name, cells.size() - 1, rooms.size()])
	var distinct := {}
	for f: PackedVector3Array in floors:
		distinct[f] = true
	_check(distinct.size() == floors.size(), "%s: each room's floor its own (%d of %d)" % [name, distinct.size(), floors.size()])
	# In each hall, standing on its floor: in that room.
	for i in range(1, cells.size()):
		var floor: PackedVector3Array = floors[i - 1] if i - 1 < floors.size() else PackedVector3Array()
		if floor.size() < 3:
			continue
		var at := (floor[0] + floor[1] + floor[2]) / 3.0 + Vector3.UP * 1.0
		var room := SwgBuilding.room_at(building, building.global_transform * at)
		var same := room == i - 1 or (room >= 0 and (rooms[room] as AABB).has_point(at) and (floors[room] as PackedVector3Array) != floor
				and SwgBuilding._over_floor(floors[room], at))
		_check(same, "%s cell %d (%s): standing on its floor is in a room of it (room %d)" % [name, i, cells[i]["name"], room])
	building.queue_free()
