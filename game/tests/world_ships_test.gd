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
	# A summoned one, derived from the X-wing, is drawn as the X-wing.
	vehicles.derived = {classes.size(): own}
	_check(vehicles._template(classes.size()) != null, "a derived X-wing draws")
	vehicles.clear()
	root.free()
	if _failures == 0:
		print("world_ships_test: all passed")
	quit(1 if _failures > 0 else 0)
	return true
