extends SceneTree

# Galaxies' starships as drawn (docs/SHIPS.md Part 7, Looks;
# rendering/galaxies_ships.gd): a ship shows the pieces its parts ask for
# and no others, its guns fire from the shown gun pieces' muzzles (the
# TIE/In's, built into its body, from the body's), and from its cockpit
# the Galaxies cockpit is drawn and the hull hidden. Its wings swing shut
# landed: the B-wing's, hanging 12 m under it open, lies flat, and what's
# hung on it swings with it. A freighter's turrets are its gunner seats':
# each seat turns its own, which fires from its own barrels, and its
# cockpit is its cockpit room. Needs the imported
# assets (swgtool export-ships); skips without them. Run:
#   godot --headless --path game --script res://tests/galaxies_ships_test.gd

const GalaxiesShips = preload("res://rendering/galaxies_ships.gd")

const DIR := "res://imported_assets/swg_ships/"

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _load(model: String) -> Node3D:
	if not FileAccess.file_exists(model):
		return null
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(model, state) != OK:
		return null
	return document.generate_scene(state) as Node3D


func _model(ship: String) -> String:
	return DIR + ship + "/" + ship + ".gltf"


func _shown(node: Node3D) -> Array:
	var out := []
	for child: Node in node.find_children("piece_*", "Node3D", true, false):
		if (child as Node3D).visible:
			out.append(String(child.name))
	out.sort()
	return out


# Every mesh's box under `node` (in the tree), in its space.
func _box(node: Node3D) -> AABB:
	var out := AABB()
	var first := true
	for mesh: Node in node.find_children("*", "MeshInstance3D", true, false):
		var m := mesh as MeshInstance3D
		var box := node.global_transform.affine_inverse() * m.global_transform * m.get_aabb()
		out = box if first else out.merge(box)
		first = false
	return out


func _process(_delta: float) -> bool:
	_check(GalaxiesShips.is_galaxies({"name": "swg_ship_z95"}), "swg_ship_z95 is a Galaxies ship")
	_check(not GalaxiesShips.is_galaxies({"name": "all_fly_xwing_sc"}), "the X-wing isn't")
	if not FileAccess.file_exists(_model("swg_ship_z95")):
		print("galaxies_ships_test: no exported Galaxies ships here, skipped")
		quit(0 if _failures == 0 else 1)
		return true
	var root := Node3D.new()
	get_root().add_child(root)

	# The Z-95: stock shows one engine, one booster and one gun of each gun
	# slot; Mk V's engine and a heavy cannon show other pieces.
	var model := _model("swg_ship_z95")
	var data := GalaxiesShips.sidecar(model)
	_check(not data.is_empty() and (data.get("options", []) as Array).size() > 0, "the Z-95 has its sidecar and options")
	var node := _load(model)
	_check(node != null, "the Z-95's model loads")
	if node != null:
		root.add_child(node)
		var entry := {"node": node}
		GalaxiesShips.dress(entry, model, {})
		var stock := _shown(node)
		var wanted := []
		for n: String in GalaxiesShips.shown_nodes(data, {}):
			if node.find_child(n, true, false) != null and not wanted.has(n):
				wanted.append(n)
		wanted.sort()
		_check(not stock.is_empty() and stock == wanted, "stock shows just the stock pieces (%s, wanted %s)" % [str(stock), str(wanted)])
		var hidden := node.find_children("piece_*", "Node3D", true, false).size() - stock.size()
		_check(hidden > 0, "the Z-95's other pieces are hidden (%d)" % hidden)
		var points: Dictionary = entry.get("gun_points", {})
		_check((points.get(0, []) as Array).size() >= 1, "the Z-95's guns fire from its shown guns' muzzles (%d)" % (points.get(0, []) as Array).size())
		for p: Array in points.get(0, []):
			var hp: Node3D = p[0]
			var parent_piece := ""
			var at: Node = hp
			while at != null and at != node:
				if String(at.name).begins_with("piece_"):
					parent_piece = String(at.name)
				at = at.get_parent()
			_check(parent_piece == "" or stock.has(parent_piece), "a muzzle %s is on a shown piece" % hp.name)
		var better := {"engine": 2, "booster": 2, "cannon": 2, "high_cannon": true, "ordnance": true}
		GalaxiesShips.dress(entry, model, better)
		var upgraded := _shown(node)
		_check(upgraded != stock, "Mk V parts show other pieces than stock")
		_check(GalaxiesShips.shown_nodes(data, better).has(upgraded[0]) if not upgraded.is_empty() else false,
				"the upgraded pieces are the ones asked for")
		GalaxiesShips.dress(entry, model, {"cannon": 0})
		for n: String in _shown(node):
			_check(not n.contains("_weapon_") or n.contains("missile"), "no cannon fitted: no gun piece shows (%s)" % n)

		# From its cockpit: the cockpit drawn, the hull off the main layer.
		GalaxiesShips.set_cockpit(entry, model, true, _load)
		var cockpit: Node3D = entry.get("swg_cockpit", null)
		_check(cockpit != null and cockpit.visible, "the Z-95's cockpit is drawn from inside")
		var hull_off := true
		for mesh: Node in node.find_children("*", "MeshInstance3D", true, false):
			if cockpit != null and not cockpit.is_ancestor_of(mesh) and (mesh as MeshInstance3D).get_layer_mask_value(1):
				hull_off = false
		_check(hull_off, "the hull is hidden from its cockpit")
		GalaxiesShips.set_cockpit(entry, model, false, _load)
		_check(cockpit == null or not cockpit.visible, "outside, the cockpit is hidden again")
		node.queue_free()

	# The TIE/In: no gun pieces, so its guns fire from the body's muzzles.
	var tie := _model("swg_ship_tie_in")
	var tie_node := _load(tie)
	if tie_node != null:
		root.add_child(tie_node)
		var tie_entry := {"node": tie_node}
		GalaxiesShips.dress(tie_entry, tie, {})
		var tie_points: Dictionary = tie_entry.get("gun_points", {})
		_check((tie_points.get(0, []) as Array).size() >= 2, "the TIE/In fires from its body's muzzles (%d)" % (tie_points.get(0, []) as Array).size())
		tie_node.queue_free()

	# The B-wing: open (flying) its wing hangs under the cockpit; shut
	# (landed) it lies flat, as the export's shut box has it, its boosters
	# with it; halfway there after half its time.
	var bwing := _model("swg_ship_bwing")
	var bwing_node := _load(bwing)
	if bwing_node != null:
		root.add_child(bwing_node)
		var b_entry := {"node": bwing_node}
		GalaxiesShips.dress(b_entry, bwing, {})
		GalaxiesShips.fold_wings(b_entry, bwing, false, 0.0)
		var open := _box(bwing_node)
		_check(open.position.y < -10.0, "the B-wing's open wing hangs under it (%.2f)" % open.position.y)
		var shut_wanted: Array = GalaxiesShips.sidecar(bwing).get("shut_bounds", [[0, 0, 0], [0, 0, 0]])
		var seconds := float(((GalaxiesShips.sidecar(bwing).get("wings", {}) as Dictionary).values()[0] as Dictionary)["seconds"])
		GalaxiesShips.fold_wings(b_entry, bwing, true, seconds / 2)
		var wing := bwing_node.find_child("wing_bwing_body", true, false) as Node3D
		_check(wing != null and absf(rad_to_deg(wing.transform.basis.get_euler().z)) > 40.0
				and absf(rad_to_deg(wing.transform.basis.get_euler().z)) < 50.0, "halfway shut after half its time")
		GalaxiesShips.fold_wings(b_entry, bwing, true, seconds)
		var shut := _box(bwing_node)
		_check(absf(shut.position.y - float(shut_wanted[0][1])) < 0.05 and absf(shut.position.x - float(shut_wanted[0][0])) < 0.05,
				"shut, it lies as the export's shut box (%s, wanted %s)" % [str(shut), str(shut_wanted)])
		var booster := bwing_node.find_child("piece_booster_*", true, false)
		_check(booster != null and wing != null and wing.is_ancestor_of(booster), "its boosters swing with the wing")
		var points: Dictionary = b_entry.get("gun_points", {})
		for p: Array in points.get(0, []):
			_check(is_instance_valid(p[0]) and (p[0] as Node).is_inside_tree(), "its muzzles still there")
		GalaxiesShips.fold_wings(b_entry, bwing, false, seconds)
		_check(_box(bwing_node).position.y < -10.0, "and open again as it flies")
		bwing_node.queue_free()

	# The YT-1300: its two gunner seats (the base's turret seats) get its two
	# turrets, top and belly; each fires from its own barrels' muzzles, and
	# turned about its hinge its muzzles go round with it.
	var yt := _model("swg_ship_yt1300")
	var yt_node := _load(yt)
	if yt_node != null:
		root.add_child(yt_node)
		var yt_entry := {"node": yt_node}
		var seats := [{"turret_node": ""}, {"turret_node": "ball_turret_2"}, {"turret_node": "ball_turret_1"}]
		GalaxiesShips.dress(yt_entry, yt, {}, seats)
		var turrets: Array = yt_entry.get("turrets", [])
		_check(turrets.size() == 2 and int(turrets[0]["seat"]) == 1 and int(turrets[1]["seat"]) == 2,
				"the YT-1300's two turrets are seats 2 and 3's (%s)" % str(turrets.map(func(t: Dictionary) -> int: return int(t["seat"]))))
		var yt_points: Dictionary = yt_entry.get("gun_points", {})
		_check((yt_points.get(32, []) as Array).size() >= 2 and (yt_points.get(48, []) as Array).size() >= 2,
				"each gunner fires from its turret's muzzles")
		if turrets.size() == 2:
			var yaw: Node3D = (turrets[0]["turret"] as Dictionary)["node"]
			var pitch_part: Dictionary = turrets[0]["pitch"]
			_check(not pitch_part.is_empty() and yaw.is_ancestor_of(pitch_part["node"]), "its body tips under its turning base")
			var muzzle: Node3D = (yt_points.get(32, []) as Array)[0][0] if not (yt_points.get(32, []) as Array).is_empty() else null
			if muzzle != null:
				var before := muzzle.global_position
				var reach := before.distance_to(yaw.global_position)
				yaw.rotate_object_local(Vector3.UP, PI / 2)
				var after := muzzle.global_position
				_check(after.distance_to(before) > 0.1 and absf(after.distance_to(yaw.global_position) - reach) < 0.01,
						"turned, its muzzles go round its hinge")
				_check(yaw.global_position.y > 1.0 and ((turrets[1]["turret"] as Dictionary)["node"] as Node3D).global_position.y < -1.0,
						"one turret on top, one underneath")
		var yt_cockpit := str(GalaxiesShips.sidecar(yt).get("cockpit", ""))
		_check(yt_cockpit != "", "the YT-1300's cockpit is its cockpit room")
		yt_node.queue_free()

	root.queue_free()
	if _failures == 0:
		print("galaxies_ships_test: all passed")
	quit(1 if _failures > 0 else 0)
	return true
