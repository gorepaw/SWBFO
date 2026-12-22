# A held pistol shows above the hand holding it (bug report 212: "the gun is
# inside his hand", an Ithorian in first person). Each playable species'
# body holds the Power5 and the DL-44 on Battlefront's pistol clips, seen
# from its eyes and from outside, bare-handed and (an Ithorian) in its
# armor's gauntlets. Posed, the right hand's skin and gloves (their triangles
# skinned mostly to the wrist and fingers) are cut through the gun's middle
# (along the barrel, upright): the hand there must stay below the top of the
# gun (its slide, or its scope) by CLEAR (a bare hand) or CLEAR_WORN (in a
# gauntlet), so the slide rides over the hand as on a human's, not inside a
# palm half as big again. And the grip goes down into the fingers: the gun's
# lowest point is under the hand's top. Every human-built hand clears the
# Power5 by 1.3 cm or more. Before the fix a male Ithorian's bare hand came
# to 0.4 cm under the Power5's top, the Guardian gauntlet (the report's)
# 0.3 cm over it, the Sentinel's level with it and the Defender's 2.2 cm
# over (all 16 Ithorian Power5 cases failed; the DL-44's scope stood clear);
# after it, 2.8 cm under bare, and 2.1, 2.4 and 0.3 cm under in those.
#
#   godot --headless --path game --script res://tests/held_pistol_test.gd
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const PlayerAppearance = preload("res://rendering/player_appearance.gd")
const EmoteClips = preload("res://rendering/emote_clips.gd")
const SETTLE := 0.6   # s posed before it's measured
const CLEAR := 0.01      # m the gun's top stays over a bare hand at least
const CLEAR_WORN := 0.0  # and over a gauntlet (the Defender's thumb is a block over the slide's back)
const SLAB := 0.01    # m either side of the gun's middle the hand is cut
const WEAPONS := ["weapons/wp_pistol_power5/wp_pistol_power5.gltf", "weapons/wp_pistol_dl44/wp_pistol_dl44.gltf"]
# Ithorians wear their own sets' gauntlets (swg_catalog.ini [species_armor]).
const GLOVES := {"ithorian": ["armor/ithorian_guardian/gloves_%s.gltf", "armor/ithorian_defender/gloves_%s.gltf",
		"armor/ithorian_sentinel/gloves_%s.gltf"]}
const HAND := ["rWrist", "rIndex01", "rIndex02", "rIndex03", "rRing01", "rRing02", "rRing03", "rThumb01",
		"rThumb02", "rThumb03"]

var _cases: Array = []  # [species dir, weapon, gloves ("" none), first person]
var _index := -1
var _soldier: Soldier
var _model: Node3D
var _skeleton: Skeleton3D
var _time := 0.0
var _failed := 0
var _waiting := false


func _initialize() -> void:
	for species: String in DirAccess.get_directories_at("res://imported_assets/species"):
		var gloves: Array = [""]
		var kind := species.get_slice("_", 0)
		var sex := "f" if species.ends_with("_female") else "m"
		for glove: String in GLOVES.get(kind, []):
			gloves.append(glove % sex)
		for weapon: String in WEAPONS:
			for glove: String in gloves:
				for first: bool in [true, false]:
					_cases.append([species, weapon, glove, first])
	_next()


func _check(ok: bool, what: String) -> void:
	print("%s  %s" % ["ok   " if ok else "FAIL ", what])
	if not ok:
		_failed += 1


func _next() -> void:
	if _model != null:
		_model.queue_free()
		_model = null
	_index += 1
	_time = 0.0
	if _index >= _cases.size():
		_check(not _cases.is_empty(), "%d cases (species bodies exported)" % _cases.size())
		print("held_pistol_test: ", "all passed" if _failed == 0 else "%d failed" % _failed)
		quit(1 if _failed > 0 else 0)
		return
	var c: Array = _cases[_index]
	var path := "res://imported_assets/species/%s/%s.gltf" % [c[0], c[0]]
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(ProjectSettings.globalize_path(path), state) != OK:
		_check(false, "no export at " + path)
		_next()
		return
	_model = document.generate_scene(state)
	_model.set_meta(EmoteClips.MODEL_META, path)
	root.add_child(_model)
	_soldier = Soldier.new(_model)
	_soldier.set_anim_set("pistol")
	_soldier.set_weapon(str(c[1]))
	_soldier.first_person = bool(c[3])
	_skeleton = _model.find_child("Skeleton3D", true, false) as Skeleton3D
	if str(c[2]) != "":
		PlayerAppearance.set_worn_models({"model": _model, "soldier": _soldier, "species": str(c[0]).get_slice("_", 0)},
				str(c[2]))
	_waiting = true
	if not _skeleton.skeleton_updated.is_connected(_measure):
		_skeleton.skeleton_updated.connect(_measure)


func _process(delta: float) -> bool:
	if _soldier == null or _model == null:
		return false
	_time += delta
	_soldier.pose({"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0, "alive": true,
			"reloading": false, "crouched": false}, delta)
	return false


# Where the triangles (in the hold point's frame) cross the plane x = 0:
# the points, kept if within the gun's length.
static func _cut(a: Vector3, b: Vector3, c: Vector3, z0: float, z1: float, into: PackedVector3Array) -> void:
	for pair: Array in [[a, b], [b, c], [c, a]]:
		var p: Vector3 = pair[0]
		var q: Vector3 = pair[1]
		for side: float in [-SLAB, 0.0, SLAB]:
			if (p.x - side) * (q.x - side) > 0.0 or is_equal_approx(p.x, q.x):
				continue
			var at := p.lerp(q, (side - p.x) / (q.x - p.x))
			if at.z >= z0 and at.z <= z1:
				into.append(at)


func _measure() -> void:
	if not _waiting or _time < SETTLE:
		return
	_waiting = false
	var c: Array = _cases[_index]
	var what := "%s, %s%s, %s" % [c[0], str(c[1]).get_file().get_basename(),
			(", " + str(c[2]).get_file().get_basename().trim_suffix("_m").trim_suffix("_f") + " " + str(c[2]).get_slice("/", 1)) if str(c[2]) != "" else "",
			"first person" if c[3] else "third person"]
	var weapon: Node3D = _soldier._weapon
	var hold := _skeleton.find_bone("hold_r")
	if weapon == null or hold < 0:
		_check(false, what + ": no weapon in a hold point")
		_next.call_deferred()
		return
	var to_hold := _skeleton.get_bone_global_pose(hold).affine_inverse()
	# The gun, in the hold point's frame (it hangs there, as it sits).
	var gun_lo := Vector3.INF
	var gun_hi := -Vector3.INF
	for node: Node in weapon.find_children("*", "MeshInstance3D", true, false) + ([weapon] if weapon is MeshInstance3D else []):
		var mi := node as MeshInstance3D
		var local := Transform3D()
		var up: Node = mi
		while up != weapon.get_parent():
			local = (up as Node3D).transform * local
			up = up.get_parent()
		for surface in mi.mesh.get_surface_count():
			for v: Vector3 in mi.mesh.surface_get_arrays(surface)[Mesh.ARRAY_VERTEX] as PackedVector3Array:
				var p := local * v
				gun_lo = gun_lo.min(p)
				gun_hi = gun_hi.max(p)
	# The hand (skin and gloves) as posed, cut through the gun's middle.
	var hand_bones := {}
	for bone_name: String in HAND:
		var bone := _skeleton.find_bone(bone_name)
		if bone >= 0:
			hand_bones[bone] = true
	var cut := PackedVector3Array()
	for node: Node in _model.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		if mi.mesh == null or mi.skin == null or not mi.is_visible_in_tree() or weapon.is_ancestor_of(mi):
			continue
		var binds: Array[int] = []
		for i in mi.skin.get_bind_count():
			var bind_name := mi.skin.get_bind_name(i)
			binds.append(_skeleton.find_bone(bind_name) if bind_name != "" else mi.skin.get_bind_bone(i))
		for surface in mi.mesh.get_surface_count():
			var arrays := mi.mesh.surface_get_arrays(surface)
			var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			if arrays[Mesh.ARRAY_BONES] == null or arrays[Mesh.ARRAY_WEIGHTS] == null:
				continue
			var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
			var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
			var per := bones.size() / vertices.size()
			var posed := PackedVector3Array()
			posed.resize(vertices.size())
			var in_hand := PackedByteArray()
			in_hand.resize(vertices.size())
			for v in vertices.size():
				var p := Vector3.ZERO
				var on_hand := 0.0
				for k in per:
					var w := weights[v * per + k]
					if w <= 0.0:
						continue
					var bind := bones[v * per + k]
					p += w * ((_skeleton.get_bone_global_pose(binds[bind]) * mi.skin.get_bind_pose(bind)) * vertices[v])
					if hand_bones.has(binds[bind]):
						on_hand += w
				posed[v] = to_hold * p
				in_hand[v] = 1 if on_hand > 0.5 else 0
			var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX] if arrays[Mesh.ARRAY_INDEX] != null else PackedInt32Array()
			var count := indices.size() if not indices.is_empty() else vertices.size()
			for t in range(0, count - 2, 3):
				var a := indices[t] if not indices.is_empty() else t
				var b := indices[t + 1] if not indices.is_empty() else t + 1
				var d := indices[t + 2] if not indices.is_empty() else t + 2
				if in_hand[a] + in_hand[b] + in_hand[d] >= 2:
					_cut(posed[a], posed[b], posed[d], gun_lo.z, gun_hi.z, cut)
	var hand_top := -INF
	for p in cut:
		hand_top = maxf(hand_top, p.y)
	var clear := gun_hi.y - hand_top
	_check(not cut.is_empty() and clear >= (CLEAR_WORN if str(c[2]) != "" else CLEAR) and gun_lo.y < hand_top,
			"%s: gun's top %.1f cm over the hand, grip %.1f cm down into it (gun sits %s from the hold point)" % [
			what, clear * 100.0, (hand_top - gun_lo.y) * 100.0, weapon.position])
	_next.call_deferred()
