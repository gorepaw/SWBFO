extends SceneTree

# Bug report 99: a city battle's frame, the work taken out of it. Checks:
# - ClientLists.dict: a getter's Dictionary (get_quests, get_city_battle)
#   built once a frame however many ask, and again after the client's step;
# - Bf2Map's destructibles (update_destructibles, update_damage_effects) gone
#   through only when their health or the destructibles change;
# - an engine clip's steady loop made on a worker thread: the clip looped
#   whole till it's done, then the same loop steady_loop makes;
# - the ground cover not built under a ship flying too high over it to see
#   it (SwgFlora._within_view), and built as before near the ground.
# Run:
#   godot --headless --path game --script res://tests/city_battle_frame_test.gd

const ClientLists = preload("res://scenes/client_lists.gd")
const Bf2Map = preload("res://rendering/bf2_map.gd")
const Bf2Audio = preload("res://audio/bf2_audio.gd")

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
