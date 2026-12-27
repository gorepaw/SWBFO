extends SceneTree

# Bug report 99: a city battle's frame, the work taken out of it. Checks:
# - ClientLists.dict: a getter's Dictionary (get_quests, get_city_battle)
#   built once a frame however many ask, and again after the client's step;
# - Bf2Map's destructibles (update_destructibles, update_damage_effects) gone
#   through only when their health or the destructibles change;
# - an engine clip's steady loop made on a worker thread: the clip looped
#   whole till it's done, then the same loop steady_loop makes;
# - the ground cover not built under a ship flying too high over it to see
#   it (SwgFlora._within_view), and built as before near the ground;
# - the terrain's chunks: looked at again only near a change of detail, the
#   same chunks wanted at the same details as looking at every one each time
#   (SwgTerrainStreamer.update_focus), along a flight;
# - a far emitter worked out less often, a near one every frame
#   (Bf2Effects.pace_fps); a long-lived one on the graphics card (to_gpu);
# - a worker's task that asks the drawing something, as making a model does,
#   waited for on the main thread without hanging (WorkerTasks.finish), and
#   a city battle's capital ships freed while their loading thread runs
#   (WorkerTasks.finish_loading).
# Run:
#   godot --headless --path game --script res://tests/city_battle_frame_test.gd

const ClientLists = preload("res://scenes/client_lists.gd")
const Bf2Map = preload("res://rendering/bf2_map.gd")
const Bf2Audio = preload("res://audio/bf2_audio.gd")
const SwgTerrainStreamer = preload("res://rendering/swg_terrain_streamer.gd")
const Bf2Effects = preload("res://rendering/bf2_effects.gd")
const WorkerTasks = preload("res://rendering/worker_tasks.gd")
const CapitalShips = preload("res://rendering/capital_ships.gd")

var _failures := 0
var _ran := false


class FakeClient:
	extends Object
	var quests_built := 0
	var battles_built := 0

	func get_quests() -> Dictionary:
		quests_built += 1
		return {"active": [{"id": "q%d" % quests_built}]}

	func get_city_battle() -> Dictionary:
		battles_built += 1
		return {"phase": "live"}


class FakeTerrain:
	extends Object

	func build_chunk(_c0: int, _r0: int, _cells: int, _step: int, _skirt: float) -> ArrayMesh:
		return ArrayMesh.new()


class FlatGround:
	extends Object
	var height := 0.0

	func height_at(_x: float, _z: float) -> float:
		return height


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	if _ran:
		return false
	_ran = true
	_run()
	return false


func _run() -> void:
	_lists()
	_destructibles()
	await _engine_loops()
	_flora()
	await _terrain_chunks()
	_pacing()
	_waits()
	print("city_battle_frame_test: ", "FAIL (%d)" % _failures if _failures > 0 else "OK")
	quit(1 if _failures > 0 else 0)


func _lists() -> void:
	var client := FakeClient.new()
	ClientLists.next_step()
	var a: Dictionary = ClientLists.dict(client, &"get_quests")
	var b: Dictionary = ClientLists.dict(client, &"get_quests")
	ClientLists.dict(client, &"get_city_battle")
	ClientLists.dict(client, &"get_city_battle")
	_check(client.quests_built == 1 and client.battles_built == 1,
			"one build a frame (%d quests, %d battles)" % [client.quests_built, client.battles_built])
	_check(a == b and str(a["active"][0]["id"]) == "q1", "the same answer to each")
	ClientLists.next_step()
	var c: Dictionary = ClientLists.dict(client, &"get_quests")
	_check(client.quests_built == 2 and str(c["active"][0]["id"]) == "q2", "built again after the client's step")
	client.free()


func _destructibles() -> void:
	var holder := Node3D.new()
	root.add_child(holder)
	var parts: Array[Node3D] = []
	for i in 3:
		var node := Node3D.new()
		node.set_meta("bf2_destructible", {"index": i, "center": [0, 0, 0]})
		node.set_meta("standing", -1)
		node.set_meta("wreck", null)
		node.set_meta("keep", false)
		node.add_to_group(Bf2Map.DESTRUCTIBLES)
		holder.add_child(node)
		parts.append(node)
	var health := PackedFloat32Array([1.0, 1.0, 1.0])
	Bf2Map.update_destructibles(self, health)
	_check(parts.all(func(n: Node3D) -> bool: return int(n.get_meta("standing")) == 1), "all standing at first")
	# Unchanged: nothing gone through (a part's state changed behind its back stays).
	parts[1].set_meta("standing", 7)
	Bf2Map.update_destructibles(self, health.duplicate())
	_check(int(parts[1].get_meta("standing")) == 7, "the same health: nothing gone through")
	# One destroyed: gone through, its explosion reported.
	health[0] = 0.0
	var blasts := Bf2Map.update_destructibles(self, health)
	_check(blasts.size() == 1 and not parts[0].visible, "a part destroyed: its blast (%d) and it hidden" % blasts.size())
	# A destructible more (another ship drawn): gone through again.
	parts[1].set_meta("standing", 7)
	var more := Node3D.new()
	more.set_meta("bf2_destructible", {"index": 2, "center": [0, 0, 0]})
	more.set_meta("standing", -1)
	more.set_meta("wreck", null)
	more.set_meta("keep", false)
	more.add_to_group(Bf2Map.DESTRUCTIBLES)
	holder.add_child(more)
	Bf2Map.update_destructibles(self, health)
	_check(int(more.get_meta("standing")) == 1 and int(parts[1].get_meta("standing")) == 1,
			"a destructible added: all gone through")
	# No health (the open world's match has none): nothing at all.
	more.set_meta("standing", 9)
	_check(Bf2Map.update_destructibles(self, PackedFloat32Array()).is_empty() and int(more.get_meta("standing")) == 9,
			"no health: nothing done")
	holder.free()


func _tone(seconds: float) -> AudioStreamWAV:
	var rate := 22050
	var n := int(rate * seconds)
	var bytes := PackedByteArray()
	bytes.resize(n * 2)
	for i in n:
		var swell := 1.0 + 0.5 * sin(TAU * i / n)  # (louder in the middle: a clip cut from a run)
		bytes.encode_s16(i * 2, int(8000.0 * swell * sin(TAU * 110.0 * i / rate)))
	var clip := AudioStreamWAV.new()
	clip.format = AudioStreamWAV.FORMAT_16_BITS
	clip.mix_rate = rate
	clip.data = bytes
	return clip


func _engine_loops() -> void:
	var audio := Bf2Audio.new(root, "res://")
	var clip := _tone(3.0)
	var first: AudioStreamWAV = audio._steady(clip)
	_check(first == null, "the first time: being made (not on the spot)")
	var other := _tone(2.0)
	_check(audio._steady(other) == null and audio._loop_tasks.size() == 1, "one made at a time: the next waits")
	var whole: AudioStreamWAV = audio._whole_loop(clip)
	_check(whole.data == clip.data and whole.loop_mode == AudioStreamWAV.LOOP_FORWARD and whole.loop_end == clip.data.size() / 2,
			"meanwhile the clip loops whole")
	var made: AudioStreamWAV = null
	for i in 600:
		await process_frame
		made = audio._steady(clip)
		if made != null:
			break
	_check(made != null, "made on the worker")
	if made != null:
		var direct := Bf2Audio.steady_loop(clip)
		_check(made.data == direct.data and made.loop_end == direct.loop_end, "the same loop steady_loop makes")
		_check(audio._steady(clip) == made, "kept once made")
	var next: AudioStreamWAV = null
	for i in 600:
		await process_frame
		next = audio._steady(other)
		if next != null:
			break
	_check(next != null and audio._loop_tasks.is_empty(), "then the next is made")


func _flora() -> void:
	var flora := SwgFlora.new()
	var ground := FlatGround.new()
	flora._terrain = ground
	var at := Vector2(100.0, 100.0)
	var lo := Vector2(96.0, 96.0)
	# Over the block, 700 m up: grass (32 m) and bushes no, the far cards (700 m) yes.
	_check(not flora._within_view(at, 700.0, at, lo, 16.0, 32.0), "grass 700 m under a ship: not built")
	_check(not flora._within_view(at, 700.0, at, lo, 96.0, 260.0), "trees 700 m under a ship: not built")
	_check(flora._within_view(at, 700.0, at, lo, 252.0, 700.0), "far cards 700 m under a ship: built")
	# 200 m up: the trees' blocks right under still within their range.
	_check(flora._within_view(at, 200.0, at, lo, 96.0, 260.0), "trees 200 m under: built")
	# A block whose ground stands high (a mesa under the ship's path): counted from its top.
	ground.height = 500.0
	_check(flora._within_view(at, 700.0, at, lo, 96.0, 260.0), "trees on a mesa 200 m under: built")
	ground.free()
	flora.free()


# What the old update_focus wanted (every chunk looked at): key -> detail.
func _wanted_by_all(streamer: SwgTerrainStreamer, focus: Vector2) -> Dictionary:
	var out := {}
	for cz in streamer._grid_chunks:
		for cx in streamer._grid_chunks:
			var key := Vector2i(cx, cz)
			var dist := focus.distance_to(streamer._chunk_center(cx, cz))
			var cur := int(streamer._chunks[key]["lod"]) if streamer._chunks.has(key) else -1
			if cur >= 0 and dist > SwgTerrainStreamer.UNLOAD_DISTANCE + SwgTerrainStreamer.HYSTERESIS:
				cur = -1
			var want := streamer._target_lod(dist, cur)
			if want >= 0 and want != cur:
				out[key] = want
	return out


func _terrain_chunks() -> void:
	var streamer := SwgTerrainStreamer.new()
	root.add_child(streamer)
	var terrain := FakeTerrain.new()
	streamer._terrain = terrain
	streamer._samples = 32 * 128 + 1
	streamer._spacing = 1.0  # (a 4 km planet of 128 m chunks: the bands' edges crossed often)
	streamer._origin = Vector2(-2048.0, -2048.0)
	streamer._grid_chunks = 32
	streamer._centers.resize(32 * 32)
	for cz in 32:
		for cx in 32:
			streamer._centers[cz * 32 + cx] = streamer._chunk_center(cx, cz)
	streamer._recheck.resize(32 * 32)
	streamer._recheck.fill(-INF)
	# Bands scaled to the small planet.
	var path: Array[Vector2] = []
	var at := Vector2(0, 0)
	var rng := RandomNumberGenerator.new()
	rng.seed = 99
	var heading := 0.0
	for i in 400:
		heading += rng.randf_range(-0.4, 0.4)
		at += Vector2(cos(heading), sin(heading)) * rng.randf_range(0.0, 60.0)
		if i == 200:
			at = Vector2(1500, -1500)  # (a jump: a starport's trip)
		path.append(at)
	var same := true
	var looked := 0
	for focus in path:
		var expected := _wanted_by_all(streamer, focus)
		var moved := streamer._last_focus.x == INF or focus.distance_to(streamer._last_focus) >= SwgTerrainStreamer.RECHECK_DISTANCE
		streamer.update_focus(Vector3(focus.x, 0.0, focus.y), 0)
		if moved:
			looked += 1
			var got := {}
			for item: Dictionary in streamer._pending:
				got[item["key"]] = int(item["lod"])
			if got != expected:
				same = false
				printerr("at ", focus, ": wanted ", expected.size(), ", got ", got.size())
				break
		streamer._build_pending(6)
	_check(same and looked > 100, "the same chunks wanted at the same details along a flight (%d looks)" % looked)
	_check(not streamer._chunks.is_empty(), "chunks built")
	streamer.free()
	terrain.free()
	await process_frame


func _pacing() -> void:
	var smoke := CPUParticles3D.new()
	smoke.initial_velocity_max = 2.0
	smoke.lifetime = 3.0
	smoke.scale_amount_max = 6.0
	smoke.gravity = Vector3.ZERO  # (drifting up at its own speed)
	var per_m := 1080.0 / (2.0 * tan(deg_to_rad(75.0) * 0.5))
	_check(Bf2Effects.pace_fps(smoke, 100.0, per_m) == 0, "smoke 100 m off: every frame")
	var far := Bf2Effects.pace_fps(smoke, 2000.0, per_m)
	_check(far == Bf2Effects.PACE_MIN_FPS, "smoke 2 km off: %d a second (at least %d)" % [far, Bf2Effects.PACE_MIN_FPS])
	# Each step's change on screen stays under PACE_PIXELS.
	var mid := Bf2Effects.pace_fps(smoke, 400.0, per_m)
	var rate := 2.0 + 6.0 / 3.0
	_check(mid > 0 and rate / mid * per_m / 400.0 <= Bf2Effects.PACE_PIXELS + 0.001, "smoke 400 m off: under half a pixel a step")
	# Through a scope (the view 4x narrower): faster again.
	var scoped := 1080.0 / (2.0 * tan(atan(tan(deg_to_rad(75.0) * 0.5) / 4.0)))
	var zoomed := Bf2Effects.pace_fps(smoke, 2000.0, scoped)
	_check(zoomed == 0 or zoomed > far, "zoomed in: worked out more often")
	# On the graphics card: the same emitter, its bounds holding its reach.
	smoke.amount = 37
	smoke.emitting = true
	var gpu := Bf2Effects.to_gpu(smoke)
	_check(gpu.amount == 37 and gpu.lifetime == 3.0 and gpu.emitting and gpu.process_material is ParticleProcessMaterial,
			"on the GPU: the same emitter")
	_check(gpu.visibility_aabb.size.x >= 2.0 * (2.0 * 3.0 + 6.0), "on the GPU: bounds round all it reaches")
	gpu.free()


# (Here, inside a frame, the main thread doesn't do the drawing's queued
# work till it's over: waiting outright for these hung.)
func _waits() -> void:
	var mesh := BoxMesh.new()
	var rid := mesh.get_rid()
	var asked := {}
	var task := WorkerThreadPool.add_task(func() -> void:
		OS.delay_msec(30)
		asked["surfaces"] = RenderingServer.mesh_get_surface_count(rid), false, "test drawing question")
	WorkerTasks.finish(task)
	_check(int(asked.get("surfaces", 0)) == 1, "a worker's drawing question waited for: %s" % asked)
	var ships := CapitalShips.new()
	var loading := {}
	ships._task = WorkerTasks.start_loading(func() -> void:
		OS.delay_msec(30)
		loading["surfaces"] = RenderingServer.mesh_get_surface_count(rid))
	ships = null  # (freed here, its task still running)
	_check(int(loading.get("surfaces", 0)) == 1, "capital ships freed while loading: their task waited for")
