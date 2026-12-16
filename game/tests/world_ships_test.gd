extends SceneTree

# Ships in the open world (docs/CITY_BATTLES.md, Part 3): the world's vehicle
# classes are its own (game/vehicles) and then the sixteen Battlefront ships
# flown from the starports' pads (game/imported_assets/vehicles), as the
# server has them; each ship's model is there to draw. Then the ground
# vehicles a city battle's posts give (Part 4), each drawn too. Needs the imported
# assets (bf2tool export-vehicle). Run:
#   godot --headless --path game --script res://tests/world_ships_test.gd

const Vehicles = preload("res://rendering/vehicles.gd")

const SHIPS := ["all_fly_xwing_sc", "all_fly_awing", "all_fly_ywing_sc", "all_fly_gunship_sc",
		"imp_fly_tiefighter_sc", "imp_fly_tieinterceptor", "imp_fly_tiebomber_sc", "imp_fly_trooptrans",
		"rep_fly_arc170fighter_sc", "rep_fly_anakinstarfighter_sc", "rep_fly_vwing", "rep_fly_gunship_sc",
		"cis_fly_droidfighter_sc", "cis_fly_tridroidfighter", "cis_fly_greviousfighter", "cis_fly_droidgunship"]
# core/include/swbfo/core/ships.h's world_ground_classes, in its order.
const GROUND := ["imp_hover_speederbike", "all_hover_combatspeeder", "imp_walk_atst", "imp_hover_fightertank",
		"rep_hover_barcspeeder", "rep_walk_oneman_atst", "rep_hover_fightertank", "cis_hover_stap",
		"cis_hover_aat", "cis_tread_hailfire"]
# ...and its world_turret_classes: the guns aboard a big town's capital ships (Part 6).
const TURRETS := ["tur_bldg_chaingun_roof", "all_bldg_moncal_roundturret", "spa1_prop_all_shipturret",
		"tur_bldg_spa_all_beam", "tur_bldg_spa_all_recoilless", "imp_bldg_boxturret",
		"imp_bldg_frigateturret", "spa1_prop_imp_shipturret", "tur_bldg_spa_imp_chaingun",
		"tur_bldg_spa_imp_recoilless", "rep_bldg_moncal_roundturret", "tur_bldg_spa_rep_beam",
		"tur_bldg_spa_rep_chaingun", "cis_bldg_boxturret", "cis_prop_shipturret",
		"tur_bldg_spa_cis_chaingun", "tur_bldg_spa_cis_recoilless"]

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	var client: Object = ClassDB.instantiate("SwbfoClient")
	client.set_world_vehicles(ProjectSettings.globalize_path("res://vehicles"))
	var classes: Array = client.get_vehicle_classes()
	var own := 0
	for f: String in DirAccess.get_files_at("res://vehicles"):
		if f.ends_with(".ini"):
			own += 1
	_check(classes.size() == own + SHIPS.size() + GROUND.size() + TURRETS.size(),
			"%d world classes (%d own + %d ships + %d ground + %d turrets)" % [classes.size(), own, SHIPS.size(),
			GROUND.size(), TURRETS.size()])
	var root := Node3D.new()
	get_root().add_child(root)
	var vehicles := Vehicles.new()
	vehicles.setup(root, classes)
	for i: int in SHIPS.size():
		var index := own + i
		var c: Dictionary = classes[index] if index < classes.size() else {}
		_check(str(c.get("name", "")) == SHIPS[i], "class %d is %s (%s)" % [index, SHIPS[i], str(c.get("name", ""))])
		_check(str(c.get("kind", "")) == "flyer", "%s flies" % SHIPS[i])
		_check(vehicles._template(index) != null, "%s's model (%s) loads" % [SHIPS[i], str(c.get("model", ""))])
	for i: int in GROUND.size():
		var index := own + SHIPS.size() + i
		var c: Dictionary = classes[index] if index < classes.size() else {}
		_check(str(c.get("name", "")) == GROUND[i], "class %d is %s (%s)" % [index, GROUND[i], str(c.get("name", ""))])
		_check(str(c.get("kind", "")) != "flyer", "%s stays on the ground" % GROUND[i])
		_check(vehicles._template(index) != null, "%s's model (%s) loads" % [GROUND[i], str(c.get("model", ""))])
	for i: int in TURRETS.size():
		var index := own + SHIPS.size() + GROUND.size() + i
		var c: Dictionary = classes[index] if index < classes.size() else {}
		_check(str(c.get("name", "")) == TURRETS[i], "class %d is %s (%s)" % [index, TURRETS[i], str(c.get("name", ""))])
		_check(str(c.get("kind", "")) == "turret", "%s is a turret" % TURRETS[i])
		_check(vehicles._template(index) != null, "%s's model (%s) loads" % [TURRETS[i], str(c.get("model", ""))])
		# Its bolts drawn from its barrels (bug report 31): a bolt 25 m out
		# ahead of them, flying on, starts at one; a twin's take turns; one
		# 50 m to the side isn't its.
		if vehicles._template(index) == null:
			continue
		var node: Node3D = vehicles._template(index).duplicate()
		root.add_child(node)
		node.position = Vector3(1000.0 * (i + 1), 0.0, 0.0)
		node.rotation.y = PI
		vehicles._nodes[-1 - i] = {"node": node, "class": index}
		var points: Array = vehicles._find_fire_points(node)
		_check(not points.is_empty(), "%s has hp_fire points" % TURRETS[i])
		if points.is_empty():
			continue
		var middle := Vector3.ZERO
		for point: Array in points:
			middle += vehicles._fire_point_position(point)
		middle /= points.size()
		var at := middle + Vector3(0.0, 0.0, -25.0)
		var first: Variant = vehicles.fire_point(at, Vector3(0.0, 0.0, -300.0))
		var second: Variant = vehicles.fire_point(at, Vector3(0.0, 0.0, -300.0))
		var at_one := false
		for point: Array in points:
			at_one = at_one or (first is Vector3 and (first as Vector3).distance_to(vehicles._fire_point_position(point)) < 0.01)
		_check(at_one, "%s's bolt starts at a barrel (%s, barrels round %s)" % [TURRETS[i], str(first), str(middle)])
		if points.size() == 2 and first is Vector3 and second is Vector3:
			_check((first as Vector3).distance_to(second) > 0.1, "%s's twin barrels take turns" % TURRETS[i])
		_check(vehicles.fire_point(at + Vector3(50.0, 0.0, 0.0), Vector3(0.0, 0.0, -300.0)) == null,
				"a bolt off to the side isn't %s's" % TURRETS[i])
		vehicles._nodes.erase(-1 - i)
		node.queue_free()
	# A summoned one, derived from the X-wing, is drawn as the X-wing.
	vehicles.derived = {classes.size(): own}
	_check(vehicles._template(classes.size()) != null, "a derived X-wing draws")
	vehicles.clear()
	root.free()
	if _failures == 0:
		print("world_ships_test: all passed")
	quit(1 if _failures > 0 else 0)
	return true
