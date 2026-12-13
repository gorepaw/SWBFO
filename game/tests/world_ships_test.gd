extends SceneTree

# Ships in the open world (docs/CITY_BATTLES.md, Part 3): the world's vehicle
# classes are its own (game/vehicles) and then the sixteen Battlefront ships
# flown from the starports' pads (game/imported_assets/vehicles), as the
# server has them; each ship's model is there to draw. Needs the imported
# assets (bf2tool export-vehicle). Run:
#   godot --headless --path game --script res://tests/world_ships_test.gd

const Vehicles = preload("res://rendering/vehicles.gd")

const SHIPS := ["all_fly_xwing_sc", "all_fly_awing", "all_fly_ywing_sc", "all_fly_gunship_sc",
		"imp_fly_tiefighter_sc", "imp_fly_tieinterceptor", "imp_fly_tiebomber_sc", "imp_fly_trooptrans",
		"rep_fly_arc170fighter_sc", "rep_fly_anakinstarfighter_sc", "rep_fly_vwing", "rep_fly_gunship_sc",
		"cis_fly_droidfighter_sc", "cis_fly_tridroidfighter", "cis_fly_greviousfighter", "cis_fly_droidgunship"]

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
	_check(classes.size() == own + SHIPS.size(), "%d world classes (%d own + %d ships)" % [classes.size(), own, SHIPS.size()])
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
	# A summoned one, derived from the X-wing, is drawn as the X-wing.
	vehicles.derived = {classes.size(): own}
	_check(vehicles._template(classes.size()) != null, "a derived X-wing draws")
	vehicles.clear()
	root.free()
	if _failures == 0:
		print("world_ships_test: all passed")
	quit(1 if _failures > 0 else 0)
	return true
