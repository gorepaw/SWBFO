extends SceneTree

# A building's floor plan on the radar and the map (admin report 374:
# game/ui/floor_plan.gd), on Jabba's palace, where the owner couldn't find
# the way out of its dark foyer corridor. Needs the imported Tatooine city.
# 1. Its plan (plan_of): a room for each of its 38 inside cells, their floors
#    and walls seen from above (each wall piece once; hundreds of them), one
#    way out (the front door, from the foyer); worked out once and kept.
# 2. The floor (level_of): the ground floor's rooms, not the kitchen 2.8 m up
#    or the rancor pit 11 m down; the stair down to the pit on both.
# 3. The walk out (route_out): from the foyer, the front door; from the
#    rancor pit (its only portal a grate, not passable: past it), doorway by
#    doorway up through the palace to the front door.
# 4. The view (update): standing in the foyer, a picture of the floor with
#    the building inside it, the foyer's outline, the walk out from there to
#    the front door, the one exit; outside the palace, none.
# 5. The clipping helpers the maps draw through.
# Run: godot --headless --path game --script res://tests/floor_plan_test.gd

const SwgBuilding = preload("res://rendering/swg_building.gd")
const FloorPlan = preload("res://ui/floor_plan.gd")
const PALACE := "res://imported_assets/terrain/tatooine_city/thm_tato_jabbas_palace.gltf"
# Where tatooine.objects.json places it (game space) and its turn (about +y).
const PLACED_AT := Vector3(5984.7764, 89.901924, -6301.0713)
const FOYER := Vector3(0.5, 0.2, 121.4)   # building space: the report's spot, 25 m in from the front door

var _failures := 0
var _plan_node: FloorPlan
var _frames := 0


func _check(ok: bool, what: String) -> void:
	print(("ok   " if ok else "FAIL ") + what)
	if not ok:
		_failures += 1


func _cell_named(_plan: Dictionary, building: Node3D, name: String) -> int:
	var cells: Array = (building.get_meta(SwgBuilding.LAYOUT) as Dictionary)["cells"]
	for i in cells.size():
		if str((cells[i] as Dictionary)["name"]) == name:
			return i
	return -1


func _initialize() -> void:
	var building := SwgBuilding.load_lit(PALACE)
	_check(building != null, "the palace loads")
	if building == null:
		quit(1)
		return
	building.position = PLACED_AT
	building.basis = Basis(Vector3(0.6448268, 0, 0.7643287), Vector3(0, 1, 0), Vector3(-0.7643287, 0, 0.6448268))
	root.add_child(building)

	# 1. The plan.
	var plan := FloorPlan.plan_of(building)
	_check(FloorPlan.plan_of(building) == plan and building.has_meta(FloorPlan.PLAN), "worked out once, kept on it")
	var room_cells: PackedInt32Array = plan["room_cells"]
	_check(room_cells.size() == (building.get_meta(SwgBuilding.ROOMS) as Array).size(), "a cell for each room")
	_check(room_cells.size() == 38, "38 rooms (%d)" % room_cells.size())
	var walls := 0
	for cell: Dictionary in plan["cells"]:
		walls += (cell["walls"] as PackedVector2Array).size() / 2
	_check(walls > 1000 and walls < 3000, "its walls, each piece once: %d" % walls)
	var foyer := _cell_named(plan, building, "foyer")
	var exits: Array = plan["exits"]
	_check(exits.size() == 1 and int(exits[0][1]) == foyer, "one way out, from the foyer: %s" % [exits])

	# 2. The floors.
	var ground := FloorPlan.level_of(plan, 0.2)
	for name: String in ["foyer", "hall1", "hall5", "garage1", "stairs3"]:
		_check(ground.has(_cell_named(plan, building, name)), "the ground floor has the %s" % name)
	for name: String in ["kitchen", "rancorpit", "office"]:
		_check(not ground.has(_cell_named(plan, building, name)), "the ground floor hasn't the %s" % name)
	var pit := FloorPlan.level_of(plan, -11.0)
	_check(pit.has(_cell_named(plan, building, "rancorpit")) and pit.has(_cell_named(plan, building, "stairs3")),
			"the pit's floor: the pit and the stair down to it")

	# 3. The walk out.
	var centres: Array = plan["centres"]
	var door: Vector3 = centres[int(exits[0][0])]
	var out_of_foyer := FloorPlan.route_out(plan, foyer, FOYER)
	_check(out_of_foyer.size() == 1 and out_of_foyer[0].is_equal_approx(door), "from the foyer: the front door")
	var pit_cell := _cell_named(plan, building, "rancorpit")
	var pit_floor: PackedVector2Array = (plan["cells"][pit_cell] as Dictionary)["floor"]
	var in_pit := Vector3(pit_floor[0].x, -11.0, pit_floor[0].y)
	var out_of_pit := FloorPlan.route_out(plan, pit_cell, in_pit)
	_check(out_of_pit.size() >= 3 and out_of_pit[out_of_pit.size() - 1].is_equal_approx(door),
			"from the rancor pit: %d doorways to the front door (10)" % out_of_pit.size())

	# 4. The view.
	_plan_node = FloorPlan.new()
	root.add_child(_plan_node)
	var list: Array[Node3D] = [building]
	var at := building.global_transform * FOYER
	_plan_node.update(list, at)
	var view: Dictionary = _plan_node.view
	_check(not view.is_empty() and view["texture"] != null, "in the foyer: a picture")
	if not view.is_empty():
		var c: Vector3 = view["center"]
		var half := float(view["extent"]) * 0.5
		_check(absf(at.x - c.x) < half and absf(at.z - c.z) < half, "you're on it")
		_check(float(view["left_x"]) > float(view["right_x"]) and float(view["top_z"]) > float(view["bottom_z"]),
				"north up, east (-x) right")
		_check((view["outline"] as PackedVector2Array).size() >= 20, "the foyer outlined")
		var route: PackedVector2Array = view["route"]
		var world_door := building.global_transform * door
		_check(route.size() == 1 and route[0].distance_to(Vector2(world_door.x, world_door.z)) < 0.01,
				"the walk out: to the front door")
		_check((view["exits"] as PackedVector2Array).size() == 1, "one exit marked")
	var same: Dictionary = _plan_node.view
	_plan_node.update(list, at + Vector3(0.3, 0, 0))
	_check(is_same(_plan_node.view, same), "a step in the same room: nothing worked out again")
	_plan_node.update(list, PLACED_AT + Vector3(400, 0, 0))
	_check(_plan_node.view.is_empty(), "outside it: no plan")
	_plan_node.update(list, at)

	# 5. Clipping.
	var cut := FloorPlan.clip_to_disc(Vector2(-20, 0), Vector2(20, 0), 10.0)
	_check(cut.size() == 2 and cut[0].is_equal_approx(Vector2(-10, 0)) and cut[1].is_equal_approx(Vector2(10, 0)), "disc: cut both ends")
	_check(FloorPlan.clip_to_disc(Vector2(-20, 15), Vector2(20, 15), 10.0).is_empty(), "disc: missed")
	cut = FloorPlan.clip_to_rect(Vector2(5, 5), Vector2(15, 5), Rect2(0, 0, 10, 10))
	_check(cut.size() == 2 and cut[1].is_equal_approx(Vector2(10, 5)), "rect: cut at its edge")
	_check(FloorPlan.clip_to_rect(Vector2(-5, -5), Vector2(-1, 20), Rect2(0, 0, 10, 10)).is_empty(), "rect: missed")


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames < 4:
		return false
	# The picture's drawn by now (its viewport renders once).
	var view: Dictionary = _plan_node.view
	var texture: Texture2D = view.get("texture")
	if texture != null and DisplayServer.get_name() != "headless":  # (headless draws nothing)
		var image := texture.get_image()
		_check(image != null and image.get_width() >= 512, "the picture's drawn: %s" % [image.get_size() if image != null else null])
		if image != null:
			var args := OS.get_cmdline_user_args()
			if args.size() > 0:
				image.save_png("%s_plan.png" % args[0])
	print("floor_plan: %s" % ("all passed" if _failures == 0 else "%d FAILED" % _failures))
	quit(1 if _failures > 0 else 0)
	return true
