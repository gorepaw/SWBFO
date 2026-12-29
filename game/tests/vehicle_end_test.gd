extends SceneTree

# A vehicle seen destroyed ends as its class has it (game/rendering/vehicles.gd):
# a hover tank flies apart into its chunks, which trail smoke, land and smoke
# where they lie; a turret leaves its wreck; an AT-ST falls, then blows and
# breaks up; a TIE fighter's chunks drift on in space; a Galaxies speeder bike
# plays Galaxies' explosion, and badly hurt, its sparks; one already gone when
# first seen draws nothing. Needs the imported assets (bf2tool export-vehicle,
# export-effects; the rebuild's "vehicle effects" step). Run:
#   godot --headless --path game --script res://tests/vehicle_end_test.gd

const Vehicles = preload("res://rendering/vehicles.gd")
const Bf2Map = preload("res://rendering/bf2_map.gd")
const Effects = preload("res://rendering/bf2_effects.gd")
const ActionLooks = preload("res://rendering/action_looks.gd")

const BF2 := ["imp_hover_fightertank", "tur_bldg_recoilless_lg", "imp_walk_atst", "imp_fly_tiefighter_sc"]

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	_run()
	return true


func _classes() -> Array:
	var out: Array = []
	for name: String in BF2:
		var client: Object = ClassDB.instantiate("SwbfoClient")
		client.set_world_vehicles(ProjectSettings.globalize_path("res://imported_assets/vehicles/" + name))
		var found: Array = client.get_vehicle_classes()
		_check(found.size() == 1, "%s loads" % name)
		out.append(found[0] if not found.is_empty() else {})
	var swg: Object = ClassDB.instantiate("SwbfoClient")
	swg.set_world_vehicles(ProjectSettings.globalize_path("res://vehicles"))
	for c: Dictionary in swg.get_vehicle_classes():
		if str(c["name"]) == "swg_speeder_bike":
			out.append(c)
	return out


func _vehicle(id: int, index: int, at: Vector3, alive: bool, health := 100.0) -> Dictionary:
	return {"id": id, "vehicle": index, "position": at, "velocity": Vector3(0, 0, -6), "yaw": 0.0, "pitch": 0.0,
			"bank": 0.0, "health": health if alive else 0.0, "max_health": 100.0, "driver": 0, "alive": alive,
			"gunners": [], "towing": 0, "grounded": true}


# The ground: the plane y = 0 (a segment's fraction there, < 0 for none).
func _ground(from: Vector3, to: Vector3) -> float:
	if from.y >= 0.0 and to.y < 0.0:
		return from.y / (from.y - to.y)
	return -1.0


func _run() -> void:
	var world := Node3D.new()
	root.add_child(world)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.position = Vector3(0, 10, 40)
	var classes := _classes()
	_check(classes.size() == 5, "five classes (got %d)" % classes.size())
	if classes.size() != 5:
		quit(1)
		return
	var tank: Dictionary = classes[0]
	var turret: Dictionary = classes[1]
	var atst: Dictionary = classes[2]
	var bike: Dictionary = classes[4]
	# (Each also throws its explosion's debris, flagged so: admin report 357.)
	var pieces := (tank["chunks"] as Array).filter(func(c: Dictionary) -> bool: return not bool(c.get("debris", false)))
	_check(pieces.size() == 3 and str(pieces[0]["trail"]) == "com_sfx_chunktrail_sm",
			"the hover tank's three chunks, trailing smoke")
	_check(str(turret["destroyed_model"]).ends_with("antiaircraft_chunk1.gltf"), "the turret's wreck")
	_check(str(atst["final_explosion_effect"]) == "com_sfx_explosion_lg" and atst.has("explosion_offset"),
			"the AT-ST's explosion at its head and its last as it lands")
	_check(str(bike["swg_explosion"]) == "e3_explode_atst", "the speeder bike's Galaxies explosion")

	var effects := Effects.new(world, "res://imported_assets/effects")
	var looks := ActionLooks.new(world)
	var vehicles := Vehicles.new()
	vehicles.setup(world, classes, effects, null)
	vehicles.looks = looks
	var spots := [Vector3(-20, 0.5, 0), Vector3(-8, 0, 0), Vector3(4, 0, 0), Vector3(16, 30, 0), Vector3(28, 0.8, 0)]
	var alive: Array = []
	var dead: Array = []
	for i in 5:
		alive.append(_vehicle(i + 1, i, spots[i], true))
		dead.append(_vehicle(i + 1, i, spots[i], false))
	alive.append(_vehicle(99, 0, Vector3(0, 0.5, 30), false))  # gone before it's seen
	vehicles.update(alive, {}, 0.1)
	var nodes := {}
	for id: int in vehicles._nodes:
		nodes[id] = vehicles._nodes[id]["node"]
	_check(nodes.size() == 5 and not nodes.has(99), "the living drawn, the one already gone not")

	var chunks_before := Bf2Map._chunks.size()
	vehicles.update(dead, {}, 0.1)
	_check(vehicles._nodes.is_empty(), "the destroyed are no longer drawn as vehicles")
	_check(vehicles.exploded == 5, "five seen to go (got %d)" % vehicles.exploded)
	_check((nodes[1] as Node).is_queued_for_deletion(), "the hover tank's model goes")
	_check((nodes[2] as Node).is_queued_for_deletion() and vehicles._wrecks.size() == 1,
			"the turret's model goes and its wreck stands")
	_check(not (nodes[3] as Node).is_queued_for_deletion() and (nodes[3] as Node3D).visible,
			"the AT-ST is still there, falling")
	var player: AnimationPlayer = vehicles._dying[0]["node"].find_children("*", "AnimationPlayer", true, false)[0] \
			if not vehicles._dying.is_empty() else null
	_check(player != null and player.current_animation == "death01", "the AT-ST plays its fall")
	_check((nodes[4] as Node).is_queued_for_deletion(), "the TIE fighter's model goes")
	_check((nodes[5] as Node).is_queued_for_deletion() and looks.busy(), "the speeder bike goes up in Galaxies' explosion")
	var tie_chunks := (classes[3]["chunks"] as Array).size()
	var thrown := (tank["chunks"] as Array).size() + (turret["chunks"] as Array).size() + tie_chunks
	_check(Bf2Map._chunks.size() == chunks_before + thrown,
			"the tank's, the turret's and the TIE's chunks fly (%d)" % (Bf2Map._chunks.size() - chunks_before))
	var flying := 0
	for c: Dictionary in Bf2Map._chunks:
		if c.get("trail") != null:
			flying += 1
	_check(flying >= 3, "the tank's chunks trail smoke")

	# The server lists them a moment, then not: the AT-ST's fall ends, it
	# blows and breaks up; the chunks land, burst, and smoke where they lie.
	var t := 0.0
	var broke := false
	while t < 7.0:
		vehicles.update(dead if t < 3.0 else [], {}, 0.1)
		Bf2Map.update_chunks(0.1, _ground)
		effects.update(0.1)
		if not broke and vehicles._dying.is_empty():
			broke = true
			_check(t > 4.5, "the AT-ST broke up as its 5.3 s fall ended (at %.1f s)" % t)
		t += 0.1
	_check(broke, "the AT-ST broke up")
	_check(Bf2Map._chunks.size() == chunks_before + thrown + (atst["chunks"] as Array).size(),
			"the AT-ST's chunks flew (%d)" % (Bf2Map._chunks.size() - chunks_before - thrown))
	var resting := 0
	var smoking := 0
	for c: Dictionary in Bf2Map._chunks:
		if bool(c["resting"]):
			resting += 1
			if c.get("smoke_trail") != null:
				smoking += 1
	_check(resting >= 3, "chunks came to rest on the ground (%d)" % resting)
	_check(smoking >= 1, "a chunk smokes where it lies")

	# In space, the chunks drift on and never fall.
	vehicles.space = true
	var tie_alive := [_vehicle(50, 3, Vector3(0, 100, 0), true)]
	var tie_dead := [_vehicle(50, 3, Vector3(0, 100, 0), false)]
	vehicles.update(tie_alive, {}, 0.1)
	var before := Bf2Map._chunks.size()
	vehicles.update(tie_dead, {}, 0.1)
	_check(Bf2Map._chunks.size() == before + tie_chunks, "the TIE's chunks fly in space")
	var drifting := true
	for i in range(before, Bf2Map._chunks.size()):
		drifting = drifting and not bool(Bf2Map._chunks[i].get("gravity", true))
	_check(drifting, "space chunks have no gravity")
	vehicles.space = false

	# A turret put back where its wreck stands takes the wreck away.
	vehicles.update([_vehicle(60, 1, spots[1], true)], {}, 0.1)
	_check(vehicles._wrecks.is_empty(), "the turret back, its wreck gone")

	# A Galaxies bike badly hurt sparks now and then; well, it doesn't.
	var playing := looks._playing.size()
	for i in 60:
		vehicles.update([_vehicle(70, 4, Vector3(0, 0.8, 10), true, 80.0)], {}, 0.1)
	_check(looks._playing.size() <= playing, "a lightly hurt bike doesn't spark")
	for i in 60:
		vehicles.update([_vehicle(70, 4, Vector3(0, 0.8, 10), true, 30.0)], {}, 0.1)
	_check(looks._playing.size() > playing, "a badly hurt bike sparks")

	vehicles.clear()
	effects.dispose()
	if _failures == 0:
		print("vehicle_end_test: all passed")
	quit(1 if _failures > 0 else 0)
