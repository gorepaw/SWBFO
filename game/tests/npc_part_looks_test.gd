# Outlaw packs' parts as players see them (admin report 380; the owner,
# 2026-12-30: "yes add the grenade and heal animations"): the grenadier's
# thermal detonator (npc:outlaw_thermal_detonator) is thrown as a soldier
# throws one, Battlefront's detonator flies in an arc to the marked spot,
# lies there and goes off at its fuse (Battlefront's blast and sound); the
# medic's field aid (npc:outlaw_field_aid) plays a Doctor's heal on another
# and Galaxies' heal effect and Battlefront's health pick-up sound on whom it
# mends. Every look resolves to
# assets the game already has (game/professions/action_looks.ini).
#
#   godot --headless --path game --script res://tests/npc_part_looks_test.gd
extends SceneTree

const ActionLooks = preload("res://rendering/action_looks.gd")
const NpcSpecials = preload("res://rendering/npc_specials.gd")
const Bf2Effects = preload("res://rendering/bf2_effects.gd")
const GRENADE := "npc:outlaw_thermal_detonator"
const AID := "npc:outlaw_field_aid"
const EFFECTS := "res://imported_assets/effects/"


class FakeAudio extends RefCounted:
	var played: Array = []  # [name, where]

	func play_3d(sound: String, at: Vector3, _camera: Vector3, _volume := 1.0) -> void:
		played.append([sound, at])

	func play_file_3d(path: String, at: Vector3, _camera: Vector3, _db := 0.0, _reach := 0.0) -> void:
		played.append([path, at])

	func names() -> Array:
		return played.map(func(p: Array) -> String: return str(p[0]))


var _ran := false


# (On the first frame: the scene's in the tree then, for the effects.)
func _process(_delta: float) -> bool:
	if not _ran:
		_ran = true
		_check()
	return false


func _check() -> void:
	var looks := ActionLooks.load_looks(ActionLooks.LOOKS_PATH)
	var specials := NpcSpecials.special_ids()
	for id: String in [GRENADE, AID]:
		assert(specials.has(id.trim_prefix("npc:")), "npc_specials.ini: no %s" % id)
		assert(looks.has(id), "action_looks.ini: no look for %s" % id)
	var world := Node3D.new()
	root.add_child(world)
	var al := ActionLooks.new(world)
	# The throw: Battlefront's (Soldier.throw "grenade"), no clip of its own.
	assert(al.throw_for(GRENADE) == "grenade" and al.clip_for(GRENADE) == &"")
	# The aid: Field Dressing's heal on another (a clip every body is exported
	# with: an action_looks.ini Animation), thrown by no one.
	assert(al.clip_for(AID) == &"all_b_heal_other" and al.clip_for(AID) == al.clip_for("doc_field_dressing"))
	assert(al.throw_for(AID) == "" and al.shot_for(AID) == "")
	var grenade: Dictionary = looks[GRENADE]
	var aid: Dictionary = looks[AID]
	var exported := DirAccess.dir_exists_absolute(EFFECTS)
	if exported:
		# Battlefront's detonator, its red light, its blast and sounds; the heal.
		assert(FileAccess.file_exists(EFFECTS + "models/%s.gltf" % grenade["lob"]), "no %s" % grenade["lob"])
		for effect: String in [str(grenade["lobtrail"]), str(grenade["blast"])]:
			assert(FileAccess.file_exists(EFFECTS + effect + ".json"), "no effect %s" % effect)
		var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string("res://imported_assets/audio/sounds.json"))
		var sounds: Dictionary = (parsed as Dictionary).get("sounds", {}) if parsed is Dictionary else {}
		for sound: String in [str(grenade["blastsound"]), str(grenade["bf2sound"]), str(aid["bf2sound"])]:
			assert(sounds.has(sound), "no sound %s" % sound)
		assert(FileAccess.file_exists(ActionLooks.DIR + str(aid["effect"]) + ".cef.json"), "no %s" % aid["effect"])
	assert(float(grenade["fuse"]) == 2.0 and float(grenade["blastradius"]) == 3.5)  # (the special's Windup, Radius)
	# Its arc: from the hand to the spot, over the line between.
	var hand := Vector3(0, 1.6, 0)
	var spot := Vector3(12, 0, 0)
	assert(ActionLooks.lob_point(hand, spot, 0.0).is_equal_approx(hand))
	assert(ActionLooks.lob_point(hand, spot, 1.0).is_equal_approx(spot))
	assert(ActionLooks.lob_point(hand, spot, 0.5).y > hand.lerp(spot, 0.5).y + 2.0)

	# A grenadier (7) throws at someone (9): the throw's sound at once; it
	# leaves the hand, flies above the ground, lies at the spot, and at 2 s
	# blasts there with Battlefront's sound.
	var fx := Bf2Effects.new(world, EFFECTS)
	al.effects = fx
	var audio := FakeAudio.new()
	var positions := {7: Vector3.ZERO, 9: spot}
	var camera := Vector3(0, 3, -6)
	var throw := {"action": GRENADE, "serial": 1, "target": 9, "position": spot, "ongoing": true}
	var clock := 0.0
	var flew_high := false
	var lying := false
	var dt := 1.0 / 30.0
	al.update({7: throw}, positions, camera, audio, 0.0)
	assert("com_weap_throw" in audio.names(), "throw's sound: %s" % [audio.names()])
	assert(al.busy())
	while clock < 1.95:
		clock += dt
		al.update({7: throw}, positions, camera, audio, dt)
		fx.update(dt)
		var node: Node3D = al._lobs[0]["node"] if not al._lobs.is_empty() else null
		if clock < ActionLooks.LOB_DELAY - 0.01:
			assert(node == null, "left the hand before the arm came over")
		elif node != null:
			flew_high = flew_high or node.position.y > 1.8
			lying = node.position.distance_to(spot) < 0.6
	assert(flew_high and lying, "flew high: %s, lying at the spot: %s" % [flew_high, lying])
	assert(not ("com_weap_thermaldetonator_exp" in audio.names()), "went off early")
	for i in 6:
		al.update({}, positions, camera, audio, dt)
		fx.update(dt)
	assert(al._lobs.is_empty(), "still there past its fuse")
	var blasts := audio.played.filter(func(p: Array) -> bool: return str(p[0]) == "com_weap_thermaldetonator_exp")
	assert(blasts.size() == 1 and (blasts[0][1] as Vector3).is_equal_approx(spot), "blast: %s" % [blasts])
	print("grenadier's detonator: OK")

	# A medic (8) mends 9 (the tell's aimed at whom it mends): the heal effect
	# on 9, following them.
	if exported:
		positions[8] = Vector3(3, 0, 3)
		al.update({8: {"action": AID, "serial": 1, "target": 9, "position": spot, "ongoing": true}}, positions, camera,
				audio, dt)
		var on_ally := al._playing.filter(func(p: Dictionary) -> bool: return int(p["follow"]) == 9)
		assert(not on_ally.is_empty(), "no heal effect on whom it mends")
		var heard := audio.played.filter(func(p: Array) -> bool: return str(p[0]) == "health_recharge")
		assert(heard.size() == 1 and (heard[0][1] as Vector3).distance_to(spot) < 1.5, "heal's sound: %s" % [heard])
	print("medic's field aid: OK")
	fx.dispose()
	world.queue_free()
	quit(0)
