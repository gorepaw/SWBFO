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
# Galaxies did. Its wings (the X-wing's S-foils, the B-wing's wing) swing
# shut as it lands and open as it flies, at Galaxies' speed. A freighter's
# turrets are its gunner seats': each turns and tips for its gunner
# (Vehicles._aim_turrets) and fires from its own barrels.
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
# Vehicles._nodes) and points its guns at the shown pieces' muzzles, and
# its gunner seats (its class's `seats`) at its shown turrets. Only when
# they change.
static func dress(entry: Dictionary, model: String, looks: Dictionary, seats: Array = []) -> void:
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
	var by_piece := {}  # a shown piece's muzzles
	for child: Node in node.find_children("piece_*", "Node3D", true, false):
		var on := shown.has(String(child.name))
		(child as Node3D).visible = on
		if not on:
			continue
		var piece := String(child.name)
		var info: Dictionary = (data.get("nodes", {}) as Dictionary).get(piece, {})
		var slot := 1 if _is_ordnance_piece(data, piece) else 0
		by_piece[piece] = []
		for hp: String in (info.get("hardpoints", {}) as Dictionary):
			if hp.begins_with("muzzle"):
				var found := node.find_child("hp_%s_%s" % [str(info.get("name", "")), hp], true, false)
				if found != null:
					(muzzles[slot] as Array).append([found])
					(by_piece[piece] as Array).append([found])
	# Guns built into the body (the TIE/In's: no gun pieces): its own muzzles.
	if (muzzles[0] as Array).is_empty():
		for hp: String in (data.get("hardpoints", {}) as Dictionary):
			if hp.begins_with("muzzle"):
				var found := node.find_child("hp_%s" % hp, true, false)
				if found != null:
					(muzzles[0] as Array).append([found])
	# (Vehicles._gun_points keeps a ship's fire points by seat * 16 + slot:
	# the pilot's seat 0, a gunner's its class seat's index + 1.)
	var points := {0: muzzles[0], 1: muzzles[1]}
	var turrets := gunner_turrets(node, data, shown, seats)
	if not turrets.is_empty():
		entry["turrets"] = turrets
		for t: Dictionary in turrets:
			points[(int(t["seat"]) + 1) * 16] = by_piece.get(str(t["piece"]), [])
	entry["gun_points"] = points
	var spots := effect_spots(node, data, shown)
	entry["swg_exhausts"] = spots["exhaust"]
	entry["swg_contrails"] = spots["contrail"]
	entry["swg_spots_rev"] = int(entry.get("swg_spots_rev", 0)) + 1


# Where a ship's engines' glow and its contrails come from, as its pieces
# show (bug report 322: a Z-95's glow sat off its nozzles): the hardpoint
# nodes of its body's exhausts and its shown engine pieces' (each nozzle's
# middle, a little inside it), and of its body's contrails and its shown
# guns' (weapon_0). {exhaust: [Node3D], contrail: [Node3D]}, at most
# MAX_SPOTS each. Its class's Thrust and Contrail lines
# (galaxies_ship_classes.py) took the first engine its sidecar lists, often
# not the one drawn (sorted by name, its tier's: the Z-95's starter engine
# is z95_engine_s01, its exhausts 0.4 m in from and 0.2 m above and below
# the s02's the class had), and stayed put when a better engine showed.
const MAX_SPOTS := 8


static func effect_spots(node: Node3D, data: Dictionary, shown: Array) -> Dictionary:
	var out := {"exhaust": [], "contrail": []}
	var slots := {"engine": "exhaust", "weapon_0": "contrail"}
	for hp: String in (data.get("hardpoints", {}) as Dictionary):
		for kind: String in ["exhaust", "contrail"]:
			if hp.begins_with(kind):
				_add_spot(out[kind], node.find_child("hp_%s" % hp, true, false))
	for piece: String in shown:
		var kind := str(slots.get(_slot_of(data, piece), ""))
		if kind == "":
			continue
		var info: Dictionary = (data.get("nodes", {}) as Dictionary).get(piece, {})
		for hp: String in (info.get("hardpoints", {}) as Dictionary):
			if hp.begins_with(kind):
				_add_spot(out[kind], node.find_child("hp_%s_%s" % [str(info.get("name", "")), hp], true, false))
	return out


static func _add_spot(list: Array, found: Node) -> void:
	if found is Node3D and list.size() < MAX_SPOTS:
		list.append(found)


static func _slot_of(data: Dictionary, piece: String) -> String:
	for opt: Dictionary in data.get("options", []):
		if (opt.get("nodes", []) as Array).has(piece):
			return str(opt.get("slot", ""))
	return ""


# Its gunner seats' turrets, as Vehicles._aim_turrets turns them: each seat
# with a turret (the base's TurretNode) takes the next of its shown turrets
# by slot, its piece turning and its body tipping, from where they rest.
static func gunner_turrets(node: Node3D, data: Dictionary, shown: Array, seats: Array) -> Array:
	var turrets: Dictionary = data.get("turrets", {})
	var by_slot := {}
	for piece: String in turrets:
		if shown.has(piece):
			by_slot[str((turrets[piece] as Dictionary).get("slot", ""))] = piece
	var slots := by_slot.keys()
	slots.sort()
	var out := []
	for k in seats.size():
		if slots.is_empty():
			break
		if str((seats[k] as Dictionary).get("turret_node", "")) == "":
			continue
		var piece := str(by_slot[slots.pop_front()])
		var yaw := node.find_child(piece, true, false) as Node3D
		if yaw == null:
			continue
		var pitch_name := str((turrets[piece] as Dictionary).get("pitch", ""))
		var pitch := node.find_child(pitch_name, true, false) as Node3D if pitch_name != "" else null
		out.append({"seat": k, "piece": piece, "turret": _rest_part(yaw),
			"pitch": _rest_part(pitch) if pitch != null else {}, "yaw": 0.0, "tilt": 0.0})
	return out


# A turret part as Vehicles._pose_part turns it: the node and where it rests
# (kept on it: once turned, its transform isn't).
static func _rest_part(n: Node3D) -> Dictionary:
	if not n.has_meta("swg_rest"):
		n.set_meta("swg_rest", n.transform)
	return {"node": n, "rest": n.get_meta("swg_rest")}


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


# Swings a ship's wings (its sidecar's "wings": each one's pivot, axis,
# degrees to shut and seconds) toward shut (landed: Vehicles.landed_pose)
# or open, carrying what's hung on each (its "riders": guns, boosters and
# their hardpoints' nodes). First seen, it's posed as it is.
static func fold_wings(entry: Dictionary, model: String, shut: bool, delta: float) -> void:
	var node: Node3D = entry["node"]
	if node == null:
		return
	if not entry.has("swg_wings"):
		entry["swg_wings"] = _find_wings(node, sidecar(model))
		entry["swg_fold"] = -1.0
	var wings: Array = entry["swg_wings"]
	if wings.is_empty():
		return
	var target := 1.0 if shut else 0.0
	var was := float(entry["swg_fold"])
	var at := target
	if was >= 0.0:
		at = move_toward(was, target, maxf(0.0, delta) / maxf(0.1, float((wings[0] as Dictionary)["seconds"])))
	if at == was:
		return
	entry["swg_fold"] = at
	for w: Dictionary in wings:
		var turn := Basis(w["axis"] as Vector3, deg_to_rad(float(w["degrees"]) * at))
		var pivot: Vector3 = w["pivot"]
		(w["node"] as Node3D).transform = Transform3D(turn, pivot - turn * pivot)


static func _find_wings(node: Node3D, data: Dictionary) -> Array:
	var out := []
	var wings: Dictionary = data.get("wings", {})
	for name: String in wings:
		var wing := node.find_child(name, true, false) as Node3D
		var info: Dictionary = wings[name]
		var axis := _vec(info.get("axis", []))
		if wing == null or axis.is_zero_approx():
			continue
		# What swings with it, moved under it (it's unturned now: in place).
		for rider: String in info.get("riders", []):
			var r := node.find_child(rider, true, false)
			if r != null and r.get_parent() != wing:
				r.get_parent().remove_child(r)
				wing.add_child(r)
		out.append({"node": wing, "pivot": _vec(info.get("pivot", [])), "axis": axis.normalized(),
			"degrees": float(info.get("close_degrees", 0.0)), "seconds": float(info.get("seconds", 3.0))})
	return out


static func _vec(a: Variant) -> Vector3:
	if a is Array and (a as Array).size() >= 3:
		return Vector3(float(a[0]), float(a[1]), float(a[2]))
	return Vector3.ZERO
