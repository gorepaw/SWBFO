# A vehicle's guns read as names, not as their classes (bug report 221: the
# Imperial troop transport's showed "Fly Trooptrans Ptorpedo" and "Fly
# Trooptrans Recoilless"). Checks BattleUI.vehicle_gun_name, and, when the
# game's export is here, that every gun of every exported vehicle gets one.
extends SceneTree

const BattleUI = preload("res://scenes/battle_ui.gd")


func _fail(msg: String) -> void:
	push_error("vehicle_gun_names_test: " + msg)
	quit(1)


func _initialize() -> void:
	var want := {
		"imp_weap_fly_trooptrans_ptorpedo": "Proton Torpedoes",
		"imp_weap_fly_trooptrans_recoilless": "Recoilless Cannon",
		"imp_weap_fly_trooptrans_guided_rocket": "Guided Rockets",
		"imp_weap_fly_trooptrans_turret": "Turret Gun",
		"all_weap_fly_xwing_sc_cannon": "Laser Cannons",
		"all_weap_hover_combatspeeder_cannon1": "Auxiliary Cannons",
		"imp_weap_walk_atat_cannon_chin": "Chin Cannon",
		"rep_weap_fly_gunship_wing": "Wing Guns",
		"rep_weap_fly_gunship_ball": "Ball Turret",
		"all_weap_fly_awing_missile": "Missiles",
		"tur_weap_spa_chaingun": "Chaingun",
		"tur_weap_recoilless_rifle": "Recoilless Cannon",
		"spa1_weap_imp_shipturret": "Turret Gun",
	}
	for cls: String in want:
		if BattleUI.vehicle_gun_name(cls) != want[cls]:
			return _fail("%s should read %s, got '%s'" % [cls, want[cls], BattleUI.vehicle_gun_name(cls)])
	# A soldier's gun isn't one (its name comes from the catalog or its class).
	for cls: String in ["all_weap_inf_rifle", "imp_weap_inf_rifle", "hoth_weap_inf_thermaldetonator", "wp_rifle_e11"]:
		if BattleUI.vehicle_gun_name(cls) != "":
			return _fail("%s isn't a vehicle gun" % cls)
	# Every gun of every exported vehicle.
	var root := "res://imported_assets/vehicles"
	var checked := 0
	for dir: String in DirAccess.get_directories_at(root):
		var path := "%s/%s/%s.ini" % [root, dir, dir]
		if not FileAccess.file_exists(path):
			continue
		var lines := FileAccess.get_file_as_string(path).split("\n")
		for i in range(lines.size() - 1):
			if lines[i].strip_edges() != "[weapon]" or not lines[i + 1].begins_with("Name = "):
				continue
			var cls := lines[i + 1].substr(7).strip_edges()
			if BattleUI.vehicle_gun_name(cls) == "":
				return _fail("%s's gun %s has no name" % [dir, cls])
			checked += 1
	print("vehicle_gun_names_test: all passed (%d exported guns)" % checked)
	quit(0)
