# Galaxies' starships as drawn (docs/SHIPS.md Part 7, Looks). A Galaxies
# ship's model (swgtool export-ships) holds its body, its wings and fixed
# attachments, and every piece its chassis table can show, each a node
# "piece_<slot>_<piece>"; its sidecar (<model>.json) lists them by slot, with
# the Galaxies components that show each. Its parts pick which show
# (SwbfoClient.get_ship_class_looks, core ship_looks): the engine and booster
# by tier, the guns by cannon (a Laser, Heavy or Rapid Cannon's look) and
# tier, missile pods if it has ordnance. Its guns fire from the shown gun
# piece's muzzles. From its cockpit (first person, its pilot's) its
# Galaxies cockpit is drawn round the eye and the hull is hidden, as
# Galaxies did.
extends RefCounted

const PREFIX := "swg_ship_"

static var _sidecars := {}  # model path -> its sidecar (Dictionary; {} if none)


static func is_galaxies(cls: Dictionary) -> bool:
	return str(cls.get("name", "")).begins_with(PREFIX)


static func sidecar(model: String) -> Dictionary:
	if _sidecars.has(model):
		return _sidecars[model]
	var data := {}
	var path := model.get_basename() + ".json"
	if FileAccess.file_exists(path):
		var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
		if parsed is Dictionary:
			data = parsed
	_sidecars[model] = data
	return data


const _ORDNANCE_WORDS := ["missile", "torpedo", "rocket", "bomb", "seismic", "concussion"]
const _CANNON_WORDS := {
	1: ["blaster", "laser"],
	2: ["ion", "heavy", "cannon"],
	3: ["quad", "auto", "rapid", "triple", "shredder", "repeater"],
}


static func _has_word(components: Array, words: Array) -> bool:
	for c: String in components:
		for w: String in words:
			if c.contains(w):
				return true
	return false


static func _by_first_node(a: Dictionary, b: Dictionary) -> bool:
	return str((a["nodes"] as Array)[0]) < str((b["nodes"] as Array)[0])


# The nodes to show for `looks` ({} for stock: first engine and booster, a
# Laser Cannon's guns, ordnance).
static func shown_nodes(data: Dictionary, looks: Dictionary) -> Array:
	var by_slot := {}
	for opt: Dictionary in data.get("options", []):
		if (opt.get("nodes", []) as Array).is_empty():
			continue
		var slot := str(opt["slot"])
		if not by_slot.has(slot):
			by_slot[slot] = []
		(by_slot[slot] as Array).append(opt)
	var cannon := int(looks.get("cannon", 1))
	var high := bool(looks.get("high_cannon", false))
	var out := []
	for slot: String in by_slot:
		var opts: Array = by_slot[slot]
		opts.sort_custom(_by_first_node)
		var pick := {}
		if slot == "engine" or slot == "booster":
			var tier := int(looks.get(slot, 1))
			pick = opts[clampi(tier - 1, 0, opts.size() - 1)]
		else:
			var missiles := opts.filter(func(o: Dictionary) -> bool: return _has_word(o.get("components", []), _ORDNANCE_WORDS))
			var guns := opts.filter(func(o: Dictionary) -> bool: return not _has_word(o.get("components", []), _ORDNANCE_WORDS))
			if not missiles.is_empty() and guns.is_empty():
				if bool(looks.get("ordnance", true)):
					pick = missiles[0]
			elif not guns.is_empty() and cannon > 0:
				var kind := guns.filter(func(o: Dictionary) -> bool: return _has_word(o.get("components", []), _CANNON_WORDS[cannon]))
				if kind.is_empty():
					kind = guns
				pick = kind[kind.size() - 1] if high else kind[0]
		if not pick.is_empty():
			out.append_array(pick["nodes"])
	return out


# Shows the pieces `looks` asks for on a ship's drawn `node` (its `entry` in
# Vehicles._nodes) and points its guns at the shown pieces' muzzles. Only
# when they change.
static func dress(entry: Dictionary, model: String, looks: Dictionary) -> void:
	var key := str(looks)
	if entry.get("swg_looks", null) == key:
		return
	entry["swg_looks"] = key
	var data := sidecar(model)
	var node: Node3D = entry["node"]
	if data.is_empty() or node == null:
		return
	var shown := shown_nodes(data, looks)
	var muzzles := {0: [], 1: []}  # the pilot's guns (slot 0), its ordnance (slot 1)
	for child: Node in node.find_children("piece_*", "Node3D", true, false):
		var on := shown.has(String(child.name))
		(child as Node3D).visible = on
		if not on:
			continue
		var piece := String(child.name)
		var info: Dictionary = (data.get("nodes", {}) as Dictionary).get(piece, {})
		var slot := 1 if _is_ordnance_piece(data, piece) else 0
		for hp: String in (info.get("hardpoints", {}) as Dictionary):
			if hp.begins_with("muzzle"):
				var found := node.find_child("hp_%s_%s" % [str(info.get("name", "")), hp], true, false)
				if found != null:
					(muzzles[slot] as Array).append([found])
	# Guns built into the body (the TIE/In's: no gun pieces): its own muzzles.
	if (muzzles[0] as Array).is_empty():
		for hp: String in (data.get("hardpoints", {}) as Dictionary):
			if hp.begins_with("muzzle"):
				var found := node.find_child("hp_%s" % hp, true, false)
				if found != null:
					(muzzles[0] as Array).append([found])
	# (Vehicles._gun_points keeps a ship's fire points by seat * 16 + slot.)
	entry["gun_points"] = {0: muzzles[0], 1: muzzles[1]}


static func _is_ordnance_piece(data: Dictionary, piece: String) -> bool:
	for opt: Dictionary in data.get("options", []):
		if (opt.get("nodes", []) as Array).has(piece):
			return _has_word(opt.get("components", []), _ORDNANCE_WORDS)
	return false


# From its cockpit or not: the Galaxies cockpit round the eye and the hull
# hidden, or the hull as it is. `load` loads a glTF (Vehicles._load).
static func set_cockpit(entry: Dictionary, model: String, on: bool, load: Callable) -> void:
	if bool(entry.get("swg_cockpit_on", false)) == on:
		return
	entry["swg_cockpit_on"] = on
	var node: Node3D = entry["node"]
	if node == null:
		return
	var cockpit: Node3D = entry.get("swg_cockpit", null)
	if on and cockpit == null:
		var file := str(sidecar(model).get("cockpit", ""))
		if file != "":
			cockpit = load.call(model.get_base_dir().path_join(file))
			if cockpit != null:
				cockpit.name = "swg_cockpit"
				node.add_child(cockpit)
				entry["swg_cockpit"] = cockpit
	if cockpit == null:
		return  # (no cockpit: the hull stays)
	cockpit.visible = on
	for mesh: Node in node.find_children("*", "MeshInstance3D", true, false):
		if not cockpit.is_ancestor_of(mesh):
			(mesh as MeshInstance3D).set_layer_mask_value(1, not on)
