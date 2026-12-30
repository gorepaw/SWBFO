extends SceneTree

# A starfighter struck and blown up is drawn and heard (the owner, 2026-12-29,
# admin reports 357 and 358: "there doesnt seem to really be any indication
# when my ship takes damage at all, whether particle or sound effects from
# colliding enemy projectiles or sound and effects from my ship blowing up"):
# - a shot that struck a vehicle goes off on it as it's drawn now (its id and
#   offset: Vehicles.struck), the burst riding on it as it flies on, and
#   with no vehicle (or one not drawn) where the server says; a blast's
#   additive layers are drawn out of the fog (admin report 365: on a capital
#   ship up in Endor's fog they drew grey squares);
# - every starfighter class, Battlefront II's, Galaxies' ships and the Clone
#   Wars veterans, has an explosion and a death sound that exist, and its
#   sparks, smoke and flames as it's hurt; Battlefront's lasers strike a
#   ship with their CollisionSound (com_veh_laser_imp_exp), which exists;
# - blown up, a ship's explosion shakes the view near it and throws its
#   explosion's debris (Battlefront's com_mediumchunk1), a Galaxies ship's too;
# - the view a pilot's death is seen from: held where it was, out behind the
#   ship from the cockpit (game_session.gd's death_view_from).
# Needs the imported assets (bf2tool export-vehicle 15, export-effects 9,
# export-audio 8). Run:
#   godot --headless --path game --script res://tests/ship_hits_test.gd

const Vehicles = preload("res://rendering/vehicles.gd")
const Bf2Map = preload("res://rendering/bf2_map.gd")
const Effects = preload("res://rendering/bf2_effects.gd")
const GameSession = preload("res://scenes/game_session.gd")

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	_run()
	return true


func _flyers() -> Array:
	var out: Array = []
	var dir := DirAccess.open("res://imported_assets/vehicles")
	if dir != null:
		for name: String in dir.get_directories():
			if not name.contains("_fly_"):
				continue
			var client: Object = ClassDB.instantiate("SwbfoClient")
			client.set_world_vehicles(ProjectSettings.globalize_path("res://imported_assets/vehicles/" + name))
			for c: Dictionary in client.get_vehicle_classes():
				out.append(c)
	var world: Object = ClassDB.instantiate("SwbfoClient")
	world.set_world_vehicles(ProjectSettings.globalize_path("res://vehicles"))
	for c: Dictionary in world.get_vehicle_classes():
		if str(c.get("kind", "")) == "flyer":
			out.append(c)
	return out


func _vehicle(id: int, index: int, at: Vector3, alive: bool, driver := 7) -> Dictionary:
	return {"id": id, "vehicle": index, "position": at, "velocity": Vector3(0, 0, -60), "yaw": 0.0, "pitch": 0.0,
			"bank": 0.0, "health": 500.0 if alive else 0.0, "max_health": 1000.0, "driver": driver, "alive": alive,
			"gunners": [], "towing": 0, "grounded": false}


func _run() -> void:
	var sounds: Dictionary = {}
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string("res://imported_assets/audio/sounds.json"))
	if parsed is Dictionary:
		sounds = (parsed as Dictionary).get("sounds", {})
	_check(not sounds.is_empty(), "the exported sounds")
	_check(sounds.has("com_veh_laser_imp_exp"), "a starfighter laser's CollisionSound is exported")
	var xwing_ini := FileAccess.get_file_as_string("res://imported_assets/vehicles/all_fly_xwing_sc/all_fly_xwing_sc.ini")
	_check(xwing_ini.contains("ImpactSound = com_veh_laser_imp_exp"), "the X-wing's lasers strike with their CollisionSound")
	_check(xwing_ini.contains("ImpactEffectShield = "), "the X-wing's lasers' burst on a shield")
	_check(xwing_ini.contains("ExplosionShake = 1 1 35"), "the X-wing's explosion shakes the view (1, 1 s, 35 m)")

	# Every starfighter class: an explosion and a death sound that exist,
	# and damage effects as it's hurt.
	var classes := _flyers()
	var galaxies := 0
	var with_debris := 0
	for c: Dictionary in classes:
		var name := str(c["name"])
		var effect := str(c.get("explosion_effect", ""))
		_check(effect != "" and FileAccess.file_exists("res://imported_assets/effects/%s.json" % effect),
				"%s blows up (%s)" % [name, effect])
		var sound := str(c.get("death_sound", ""))
		if sound == "":
			sound = str(c.get("explosion_sound", ""))
		_check(sound != "" and sounds.has(sound), "%s is heard blowing up (%s)" % [name, sound])
		_check(not (c.get("damage_effects", []) as Array).is_empty(), "%s smokes and burns as it's hurt" % name)
		for d: Dictionary in c.get("damage_effects", []):
			var shown := str(d["effect"])
			# (Battlefront's own files name com_sfx_smokeplume_sc, which no
			# level of it holds: it showed nothing there either.)
			_check(shown == "com_sfx_smokeplume_sc" or FileAccess.file_exists("res://imported_assets/effects/%s.json" % shown),
					"%s's damage effect %s exists" % [name, shown])
		var debris := 0
		for chunk: Dictionary in c.get("chunks", []):
			if bool(chunk.get("debris", false)):
				debris += 1
				_check(FileAccess.file_exists(str(chunk["model"])), "%s's debris model %s" % [name, chunk["model"]])
		with_debris += 1 if debris > 0 else 0
		if name.begins_with("swg_ship_"):
			galaxies += 1
	print("ship_hits_test: %d starfighter classes (%d Galaxies'), %d throw debris" % [classes.size(), galaxies,
			with_debris])
	_check(classes.size() >= 20 and galaxies >= 8, "the starfighter classes load")
	_check(with_debris >= classes.size() / 2, "most throw their explosion's debris")

	var world := Node3D.new()
	root.add_child(world)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.position = Vector3(0, 102, 20)
	var xwing := -1
	var z95 := -1
	for i in classes.size():
		if str(classes[i]["name"]) == "all_fly_xwing_sc":
			xwing = i
		elif str(classes[i]["name"]) == "swg_ship_z95":
			z95 = i
	_check(xwing >= 0 and z95 >= 0, "the X-wing and the Z-95")
	if xwing < 0 or z95 < 0:
		quit(1)
		return
	var effects := Effects.new(world, "res://imported_assets/effects")
	var vehicles := Vehicles.new()
	vehicles.setup(world, classes, effects, null)
	var shakes: Array = []
	vehicles.shake = func(at: Vector3, amount: float, length: float, radius: float) -> void:
		shakes.append([at, amount, length, radius])

	# Struck: on the ship as it's drawn, the burst riding on it.
	var at := Vector3(0, 100, 0)
	vehicles.update([_vehicle(1, xwing, at, true)], {}, 0.1)
	var node := vehicles.node_of(1)
	_check(node != null, "the X-wing drawn")
	var server_spot := at + Vector3(0, 0, 25)  # (where its shooter saw it, behind it)
	var struck := vehicles.struck({"vehicle": 1, "offset": Vector3(1.5, 0.2, -2.0), "position": server_spot})
	_check(struck["node"] == node and (struck["position"] as Vector3).is_equal_approx(at + Vector3(1.5, 0.2, -2.0)),
			"a hit on it goes off on it as drawn (%s)" % struck["position"])
	var lost := vehicles.struck({"vehicle": 99, "offset": Vector3.ONE, "position": server_spot})
	_check(lost["node"] == null and (lost["position"] as Vector3).is_equal_approx(server_spot),
			"on one not drawn, where the server says")
	var plain := vehicles.struck({"position": server_spot})
	_check(plain["node"] == null and (plain["position"] as Vector3).is_equal_approx(server_spot),
			"on nothing, where the server says")
	var bursts := effects._bursts.size()
	effects.spawn_impact(struck["position"], Vector3.BACK, true, "com_sfx_explosion_sm", false, struck["node"])
	_check(effects._bursts.size() == bursts + 1, "the impact's burst")
	var burst: Node3D = effects._bursts[-1]["node"] if effects._bursts.size() > bursts else null
	_check(burst != null and burst.get_parent() == node, "the burst rides on the ship")
	var before: Vector3 = burst.global_position if burst != null else Vector3.ZERO
	vehicles.update([_vehicle(1, xwing, at + Vector3(0, 0, -6), true)], {}, 0.1)
	_check(burst != null and burst.global_position.is_equal_approx(before + Vector3(0, 0, -6)),
			"and goes with it as it flies on")
	var explosions := effects._bursts.size()
	effects.spawn_explosion(struck["position"], Vector3.UP, 4.0, "com_sfx_weap_flame_exp_sm", Color.ORANGE, 8.0,
			false, false, struck["node"])
	_check(effects._bursts.size() == explosions + 1 and effects._bursts[-1]["node"].get_parent() == node,
			"a torpedo's explosion on it rides on it too")
	# On a capital ship up in the fog (admin report 365: Grievous's cannon's
	# blast drew grey squares on Endor's): its additive layers out of the fog,
	# the flash's opaque, black-edged quad among them, its smoke in it.
	explosions = effects._bursts.size()
	effects.spawn_explosion(Vector3(0, 400, 0), Vector3.DOWN, 20.0, "com_sfx_weap_sc_exp_lg", Color.ORANGE, 8.0,
			true, false, null)
	var layers: Array[Node] = []
	if effects._bursts.size() > explosions:
		layers = (effects._bursts[-1]["node"] as Node3D).find_children("*", "CPUParticles3D", true, false)
	var added := 0
	var mixed := 0
	var fogged_add := 0
	var unfogged_mix := 0
	for layer: Node in layers:
		var m := ((layer as CPUParticles3D).mesh as QuadMesh).material as StandardMaterial3D
		if m.blend_mode == BaseMaterial3D.BLEND_MODE_ADD:
			added += 1
			fogged_add += 0 if m.disable_fog else 1
		else:
			mixed += 1
			unfogged_mix += 1 if m.disable_fog else 0
	_check(added >= 3 and mixed >= 2 and fogged_add == 0 and unfogged_mix == 0,
			"a blast's additive layers are out of the fog, its smoke in it (%d of %d added fogged, %d of %d mixed not)"
			% [fogged_add, added, unfogged_mix, mixed])

	# Blown up: its explosion shakes the view near it; its debris flies.
	var chunks_before := Bf2Map._chunks.size()
	vehicles.update([_vehicle(1, xwing, at + Vector3(0, 0, -6), false)], {}, 0.1)
	_check(vehicles.exploded == 1, "the X-wing seen to go")
	_check(shakes.size() == 1 and float(shakes[0][1]) == 1.0 and float(shakes[0][3]) == 35.0,
			"its explosion shakes the view (%s)" % [shakes])
	var xwing_chunks := (classes[xwing]["chunks"] as Array).size()
	_check(Bf2Map._chunks.size() == chunks_before + xwing_chunks and xwing_chunks >= 8,
			"its pieces and its explosion's debris fly (%d)" % (Bf2Map._chunks.size() - chunks_before))
	# A Galaxies ship: none of its base's pieces, but its explosion's debris.
	var z95_chunks: Array = classes[z95]["chunks"]
	var z95_debris := 0
	for chunk: Dictionary in z95_chunks:
		z95_debris += 1 if bool(chunk.get("debris", false)) else 0
	_check(z95_debris == z95_chunks.size() and z95_debris >= 3, "the Z-95's debris, and none of the X-wing's pieces")
	vehicles.update([_vehicle(2, z95, at, true)], {}, 0.1)
	chunks_before = Bf2Map._chunks.size()
	vehicles.update([_vehicle(2, z95, at, false)], {}, 0.1)
	_check(vehicles.exploded == 2 and Bf2Map._chunks.size() == chunks_before + z95_debris, "the Z-95 blows up, debris and all")
	# Hurt, its smoke and flames (moved onto its own box).
	vehicles.update([_vehicle(3, z95, at, true)], {}, 0.1)
	var hurt := _vehicle(3, z95, at, true)
	hurt["health"] = 100.0
	vehicles.update([hurt], {}, 0.1)
	var running: Dictionary = vehicles._nodes[3].get("effects", {}) if vehicles._nodes.has(3) else {}
	var burning := 0
	for key: String in running:
		if key.begins_with("damage") and running[key] != null:
			burning += 1
	_check(burning >= 3, "the Z-95 badly hurt smokes and burns (%d effects)" % burning)

	# The view a pilot's death is seen from.
	var view := Transform3D(Basis(Vector3.UP, 0.4), Vector3(5, 50, 9))
	_check(GameSession.death_view_from(view, false) == view, "from the chase view, where it was")
	var back := GameSession.death_view_from(view, true)
	_check(back.basis == view.basis and back.origin.distance_to(view.origin) > 10.0
			and (back.origin - view.origin).dot(view.basis.z) > 10.0 and back.origin.y > view.origin.y,
			"from the cockpit, out behind the ship and over it")

	vehicles.clear()
	effects.dispose()
	if _failures == 0:
		print("ship_hits_test: all passed")
	quit(1 if _failures > 0 else 0)
