# Screenshots for the website (web/site/shots, deployed but never committed:
# they show the games' art): a hosted session, no HUD, tags or markers, and a
# camera of our own. Pick the best from the many it takes.
#
#   godot --path game --script res://tools/site_screens.gd -- world  <out_prefix> <bake> <hub.ini> <x> <z> [settle_s]
#   godot --path game --script res://tools/site_screens.gd -- battle <out_prefix> <bake> <battlefield.ini> [seconds]
#
# e.g. world  E:/shots/ker_ imported_assets/terrain/naboo hubs/theed.ini 1799 2709 18
#      battle E:/shots/kam_ imported_assets/maps/kam1/kam1 battlefields/kamino.ini 40
#
# world:  spawns at Galaxies (x, z), waits for the world to stream in, then
#         looks around from a roof's height in eight directions, higher in
#         four, and from above twice.
# battle: 15 bots and our own character (a bot too) on a battlefield; once
#         the match is live, every couple of seconds frames the busiest
#         firefight (from the side, from behind a soldier), or our own
#         soldier with the game's camera.
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")

var _mode := ""
var _out := ""
var _session: GameSession
var _cam: Camera3D
var _frames := 0
var _t := 0.0
var _settle := 14.0
var _seconds := 120.0
var _shot := 0
var _busy := false
var _next_battle_shot := 0.0
var _rng := RandomNumberGenerator.new()
var _capturing := false


func _initialize() -> void:
	var a := OS.get_cmdline_user_args()
	_mode = a[0]
	_out = a[1]
	_rng.seed = 7
	var cfg := {
		"bake": a[2],
		"host": 0,
		"name": "Shutterbug",
		"species": "human",
		"gender": "male",
		"appearance": "{}",
		"third_person": true,
		"return_to_menu": false,
	}
	if _mode == "world":
		cfg["hub"] = a[3]
		cfg["spawn"] = Vector2(float(a[4]), float(a[5]))
		cfg["solo"] = true
		cfg["db"] = ProjectSettings.globalize_path("res://shots_temp.sqlite")
		if a.size() > 6:
			_settle = float(a[6])
		for suffix: String in ["", "-wal", "-shm"]:
			DirAccess.remove_absolute(str(cfg["db"]) + suffix)
	else:
		cfg["battlefield"] = a[3]
		cfg["bots"] = 15
		cfg["bot"] = "conquest"
		if a.size() > 4:
			_seconds = float(a[4])
	GameSession.pending_config = cfg
	RenderingServer.frame_pre_draw.connect(_clean_frame)
	_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
	root.add_child(_session)
	DisplayServer.window_set_size(Vector2i(1920, 1080))


func _process(delta: float) -> bool:
	_frames += 1
	_t += delta
	if _frames == 30:
		DisplayServer.window_set_size(Vector2i(1920, 1080))
		DisplayServer.window_set_position(Vector2i(0, 0))
	_hide_hud(_session)
	var client: Object = _session.get_client() if _session else null
	if client == null or not client.is_spawned():
		if _t > 180:
			print("never spawned")
			quit(1)
		return false
	if _busy:
		return false
	if _mode == "world":
		if _t >= _settle:
			_busy = true
			_world_tour(client)
	else:
		var m: Dictionary = client.get_match()
		if str(m.get("phase", "")) == "live" and _t >= _next_battle_shot:
			_next_battle_shot = _t + 1.7
			_busy = true
			_battle_shot(client)
		if _t > _seconds + 60:
			quit(0)
	return false


func _hide_hud(node: Node) -> void:
	for child in node.get_children():
		if child is CanvasLayer:
			(child as CanvasLayer).visible = false
		elif child is Node and not (child is Node3D):
			_hide_hud(child)


func _camera() -> Camera3D:
	if _cam == null:
		_cam = Camera3D.new()
		_cam.fov = 62
		_cam.near = 0.05
		_cam.far = 16000
		_session.add_child(_cam)
	_cam.make_current()
	return _cam


# Just before a captured frame is drawn (after the game has updated its
# markers): no team tags over soldiers' heads, no floating name labels.
func _clean_frame() -> void:
	if not _capturing or _session == null:
		return
	for ui_name: String in ["_battle_ui", "_hub_ui"]:
		var ui: Variant = _session.get(ui_name)
		if ui == null:
			continue
		for field: String in ["_team_tags", "_holograms"]:
			var tags: Variant = ui.get(field)
			if tags == null:
				continue
			for tag: Dictionary in (tags.get("_tags") as Dictionary).values():
				if is_instance_valid(tag.get("pivot")):
					(tag["pivot"] as Node3D).visible = false
		if _mode == "world" and ui.get("_marker_nodes") != null:
			for marker: Variant in (ui.get("_marker_nodes") as Dictionary).values():
				if is_instance_valid(marker):
					(marker as Node3D).visible = false
	_hide_labels(_session)


func _hide_labels(node: Node) -> void:
	for child in node.get_children():
		if child is Label3D:
			(child as Label3D).visible = false
		_hide_labels(child)


func _save(tag: String) -> void:
	_capturing = true
	await RenderingServer.frame_post_draw
	_capturing = false
	_shot += 1
	var path := "%s%02d_%s.png" % [_out, _shot, tag]
	root.get_viewport().get_texture().get_image().save_png(path)
	print("wrote ", path)


func _wait(seconds: float) -> void:
	await create_timer(seconds).timeout


func _world_tour(client: Object) -> void:
	var me: Vector3 = client.get_presented()["position"]
	var cam := _camera()
	# Up on a roof's height, looking out over the town, in eight directions.
	for i in 8:
		var yaw := TAU * i / 8.0
		var out := Vector3(sin(yaw), 0, cos(yaw))
		cam.look_at_from_position(me - out * 6.0 + Vector3(0, 7.5, 0), me + out * 90.0 + Vector3(0, 2.0, 0), Vector3.UP)
		await _wait(0.8)
		await _save("roof%d" % i)
	# Higher: the town or the land around.
	for i in 4:
		var yaw := TAU * i / 4.0 + 0.4
		var out := Vector3(sin(yaw), 0, cos(yaw))
		cam.look_at_from_position(me - out * 18.0 + Vector3(0, 14.0, 0), me + out * 120.0, Vector3.UP)
		await _wait(0.8)
		await _save("high%d" % i)
	cam.look_at_from_position(me + Vector3(0, 90, 60), me + Vector3(0, 0, -80), Vector3.UP)
	await _wait(1.0)
	await _save("above")
	cam.look_at_from_position(me + Vector3(-70, 45, -70), me + Vector3(40, 0, 40), Vector3.UP)
	await _wait(1.0)
	await _save("above2")
	quit(0)


func _battle_shot(client: Object) -> void:
	var soldiers: Array = []
	for r: Dictionary in client.get_remotes():
		if bool(r.get("alive", false)) and int(r.get("vehicle", -1)) < 0:
			soldiers.append(r)
	var me: Dictionary = client.get_presented()
	# The busiest pair: two on opposing teams, 8-35 m apart, with the most
	# soldiers within 25 m of the pair's middle.
	var best: Array = []
	var best_score := -1.0
	for i in soldiers.size():
		for j in range(i + 1, soldiers.size()):
			var p: Dictionary = soldiers[i]
			var q: Dictionary = soldiers[j]
			if int(p.get("team", -1)) == int(q.get("team", -1)):
				continue
			var d := (p["position"] as Vector3).distance_to(q["position"])
			if d < 5.0 or d > 50.0:
				continue
			var mid: Vector3 = ((p["position"] as Vector3) + (q["position"] as Vector3)) * 0.5
			var crowd := 0.0
			for s: Dictionary in soldiers:
				if (s["position"] as Vector3).distance_to(mid) < 25.0:
					crowd += 1.0
			var score := crowd - d * 0.05 + _rng.randf() * 0.5
			if score > best_score:
				best_score = score
				best = [p, q]
	var cam := _camera()
	var kind := _shot % 6
	if best.is_empty() and kind != 5 and not soldiers.is_empty():
		# Chasing a soldier on the move.
		var s: Dictionary = soldiers[_rng.randi() % soldiers.size()]
		var pos: Vector3 = s["position"]
		var vel: Vector3 = s["velocity"]
		vel.y = 0
		var dir := vel.normalized() if vel.length() > 1.0 else Vector3(-sin(float(s["yaw"])), 0, -cos(float(s["yaw"])))
		var right := dir.cross(Vector3.UP).normalized()
		cam.look_at_from_position(pos - dir * 3.6 + Vector3(0, 1.7, 0) + right * 0.7, pos + dir * 25.0 + Vector3(0, 1.0, 0), Vector3.UP)
		await _save("chase")
		_busy = false
		return
	if best.is_empty() or kind == 5:
		# The game's own third-person camera on our soldier, no HUD.
		var game_cam: Camera3D = _session.get("_camera")
		if game_cam:
			game_cam.make_current()
		await _save("own")
		_busy = false
		return
	var a: Vector3 = best[0]["position"]
	var b: Vector3 = best[1]["position"]
	var mid := (a + b) * 0.5
	var along := (b - a)
	along.y = 0
	along = along.normalized()
	var side := along.cross(Vector3.UP).normalized()
	kind = kind % 3
	if kind == 0:
		# From the side, low: both of them in frame, bolts between.
		var dist := a.distance_to(b) * 0.75 + 5.0
		cam.look_at_from_position(mid + side * dist + Vector3(0, 1.4, 0), mid + Vector3(0, 1.2, 0), Vector3.UP)
		await _save("side")
	elif kind == 1:
		# Behind the first, over its shoulder, toward the other.
		cam.look_at_from_position(a - along * 3.2 + Vector3(0, 1.9, 0) + side * 0.8, b + Vector3(0, 1.1, 0), Vector3.UP)
		await _save("shoulder")
	else:
		# Up and back: the whole fight and the map around it.
		cam.look_at_from_position(mid - side * 22.0 + Vector3(0, 11.0, 0) - along * 8.0, mid + Vector3(0, 1.0, 0), Vector3.UP)
		await _save("wide")
	_busy = false
