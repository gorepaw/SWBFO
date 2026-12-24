extends SceneTree

# Galaxies' starships as drawn (docs/SHIPS.md Part 7, Looks;
# rendering/galaxies_ships.gd): a ship shows the pieces its parts ask for
# and no others, its guns fire from the shown gun pieces' muzzles (the
# TIE/In's, built into its body, from the body's), and from its cockpit
# the Galaxies cockpit is drawn and the hull hidden. Needs the imported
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

	root.queue_free()
	if _failures == 0:
		print("galaxies_ships_test: all passed")
	quit(1 if _failures > 0 else 0)
	return true
