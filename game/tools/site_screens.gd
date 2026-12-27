# Screenshots for the website (web/site/shots, deployed but never committed:
# they show the games' art): a hosted session, no HUD, tags or markers, and a
# camera of our own. Pick the best from the many it takes.
#
#   godot --path game --script res://tools/site_screens.gd -- world  <out_prefix> <bake> <hub.ini> <x> <z> [settle_s]
#   godot --path game --script res://tools/site_screens.gd -- battle <out_prefix> <battlefield.ini> [seconds] [side]
#
# e.g. world  E:/shots/ker_ imported_assets/terrain/naboo hubs/theed.ini 1799 2709 18
#      battle E:/shots/kam_ battlefields/kamino.ini 40
#      battle E:/shots/fel_ battlefields/felucia_cw.ini 40 2
#   godot --path game --script res://tools/site_screens.gd -- street <out_prefix> <bake> <hub.ini> <x> <z> <species> [settle_s]
#      street E:/shots/me_ imported_assets/terrain/tatooine hubs/mos_eisley.ini 3500 -4800 rodian
#   godot --path game --script res://tools/site_screens.gd -- scenic <out_prefix> <bake> <hub.ini> <x> <z> [settle_s]
#   godot --path game --script res://tools/site_screens.gd -- prep <db> <species> <gender> [<bake> <hub.ini> <x> <z>]
#   godot --path game --script res://tools/site_screens.gd -- city <out_prefix> <bake> <hub.ini> <x> <z> <town> [seconds] [side]
#      city E:/shots/cor_ imported_assets/terrain/corellia hubs/coronet.ini -150 -4440 coronet 240 1
#
# Our character's outfit: `prep` makes it in a database of its own (then
# quits); dress it there (its items and loadouts), and give that database
# to a battle or street run in SWBFO_SHOTS_DB, with SWBFO_SHOTS_SPECIES and
# SWBFO_SHOTS_GENDER as made. Without, each run starts a fresh one.
#
# world:  spawns at Galaxies (x, z), waits for the world to stream in, then
#         looks around from a roof's height in eight directions, higher in
#         four, and from above twice.
# battle: as a player gets one: a hub of our own (written beside the shots)
#         whose only battlefield is this one; our character (a bot) queues
#         for `side` (0 Rebellion, 1 Empire, 2 Republic, 3 Separatists), and
#         the hub fills both teams from the stock roster (its bots in their
#         own bodysuits, species and gear). Once the match is live, every
#         couple of seconds frames the busiest firefight (from the side, from
#         behind a soldier), or our own soldier with the game's camera,
#         every other time with the HUD on.
# scenic: as world, but the cameras chosen: many tried at random around the
#         spot (in toward it from 25-90 m, and out over the land from near
#         it), kept only where the world's raycast finds the view clear and
#         the camera off the ground. 26 of them, or SWBFO_SHOTS_FRAMES (the
#         tour is seeded, so the first N are always the same views).
# city:   a city battle in the open world (docs/CITY_BATTLES.md): a hosted
#         world (its host an admin) starts one in `town` (/citybattle; one
#         word, a town's name or its start), takes `side` once it's live
#         (0 Rebellion, 1 Empire, 2 Republic, 3 Separatists), then frames its
#         fights as a battle run does, the capital ships over the town every
#         fifth shot, and our own soldier with the game's camera and HUD now
#         and then. Fighters are the battle's (pvp_side), not the townsfolk.
# street: the game as it's played: third person, the HUD and markers on, a
#         character of `species` (dressed as SWBFO_SHOTS_DB has it); turns to
#         face the people around, then around where the view is open.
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
var _side := 0
var _queued := false
var _live_at := -1.0
var _show_hud := false
var _own_shots := 0
var _town := ""
var _asked_at := -1.0
var _picked := false
var _bot_held := false
var _here := false  # the planet's battle is in our town
var _next_try := 0.0
var _misses := 0  # shots that found no view (the next tries another kind)


func _initialize() -> void:
	var a := OS.get_cmdline_user_args()
	_mode = a[0]
	_out = a[1]
	_rng.seed = 7
	var cfg := {
		"bake": a[2] if _mode != "battle" else "imported_assets/terrain/tatooine",
		"host": 0,
		"name": "Shutterbug",
		"species": "human",
		"gender": "male",
		"appearance": "{}",
		"third_person": true,
		"return_to_menu": false,
	}
	if _mode == "prep":
		cfg["bake"] = "imported_assets/terrain/tatooine"
		cfg["hub"] = "hubs/mos_eisley.ini"
		if a.size() > 7:  # (where the run it's for starts: it's saved there)
			cfg["bake"] = a[4]
			cfg["hub"] = a[5]
			cfg["spawn"] = Vector2(float(a[6]), float(a[7]))
		cfg["solo"] = true
		cfg["db"] = a[1]
		cfg["species"] = a[2]
		cfg["gender"] = a[3]
		if OS.get_environment("SWBFO_SHOTS_NAME") != "":
			cfg["name"] = OS.get_environment("SWBFO_SHOTS_NAME")
		GameSession.pending_config = cfg
		_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
		root.add_child(_session)
		return
	if _mode == "street":
		cfg["species"] = a[6]
		cfg["third_person"] = true  # (the character in frame, in its outfit)
		_show_hud = true
		if a.size() > 7:
			_settle = float(a[7])
	if _mode == "city":
		cfg["bot"] = "conquest"  # (the client's bot plays our soldier: it moves, fights)
		_town = a[6].replace("_", " ")  # (mos_espa: one argument for "Mos Espa")
		_settle = 20.0
		if a.size() > 7:
			_seconds = float(a[7])
		if a.size() > 8:
			_side = int(a[8])
	if _mode == "world" or _mode == "street" or _mode == "scenic" or _mode == "city":
		cfg["hub"] = a[3] if _mode != "city" else _city_hub(a[3], _town)
		cfg["spawn"] = Vector2(float(a[4]), float(a[5]))
		cfg["solo"] = true
		if OS.get_environment("SWBFO_SHOTS_SINGLE_PLANET") == "1":
			cfg["galaxy"] = ""
		cfg["db"] = _out + "world.sqlite"  # (its own: runs side by side share nothing)
		if _mode != "street" and _mode != "city" and a.size() > 6:
			_settle = float(a[6])
		for suffix: String in ["", "-wal", "-shm"]:
			if OS.get_environment("SWBFO_SHOTS_DB") == "":
				DirAccess.remove_absolute(str(cfg["db"]) + suffix)
	else:
		# A hub at Mos Eisley with this one battlefield: the battle it launches
		# drafts its bots from the stock roster, as every queued battle does.
		var field := ProjectSettings.globalize_path("res://" + a[2])
		var hub_path := _out + "hub.ini"
		var hub := FileAccess.open(hub_path, FileAccess.WRITE)
		hub.store_string("\n".join([
			"[hub]", "Name = Mos Eisley", "Spawn = 3500 -4800", "Radius = 700",
			"Sides = Rebellion, Empire, Republic, Separatists",
			"TeamSize = 12", "QueueTime = 2",
			"Battlefield = " + field,
			"[recruiter]", "Name = War Terminal", "Type = both", "Position = 3500 -4795", ""]))
		hub.close()
		cfg["hub"] = hub_path
		cfg["galaxy"] = ""
		cfg["bot"] = "conquest"
		cfg["species"] = "rodian"  # (never a plain human: our soldier is in some shots)
		cfg["db"] = _out + "battle.sqlite"
		for suffix: String in ["", "-wal", "-shm"]:
			if OS.get_environment("SWBFO_SHOTS_DB") == "":
				DirAccess.remove_absolute(str(cfg["db"]) + suffix)
		if a.size() > 3:
			_seconds = float(a[3])
		if a.size() > 4:
			_side = int(a[4])
	if OS.get_environment("SWBFO_SHOTS_DB") != "":
		cfg["db"] = OS.get_environment("SWBFO_SHOTS_DB")  # (kept: it's dressed)
		cfg["species"] = OS.get_environment("SWBFO_SHOTS_SPECIES")
		cfg["gender"] = OS.get_environment("SWBFO_SHOTS_GENDER")
		if OS.get_environment("SWBFO_SHOTS_NAME") != "":
			cfg["name"] = OS.get_environment("SWBFO_SHOTS_NAME")
	GameSession.pending_config = cfg
	RenderingServer.frame_pre_draw.connect(_clean_frame)
	_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
	root.add_child(_session)
	if not _window_placed():
		DisplayServer.window_set_size(Vector2i(1920, 1080))


func _process(delta: float) -> bool:
	_frames += 1
	_t += delta
	if _frames == 30 and not _window_placed():
		DisplayServer.window_set_size(Vector2i(1920, 1080))
		DisplayServer.window_set_position(Vector2i(0, 0))
	if not _show_hud:
		_hide_hud(_session)
	var client: Object = _session.get_client() if _session else null
	if client == null or not client.is_spawned():
		if _t > (480 if _mode == "city" else 180):  # (a hosted galaxy loads for minutes)
			print("never spawned")
			quit(1)
		return false
	if _busy:
		return false
	if _mode == "prep":
		if _t > 8.0:
			print("prepared")
			quit(0)
		return false
	if _mode == "city":
		_city_step(client)
	elif _mode == "world" or _mode == "street" or _mode == "scenic":
		if _t >= _settle:
			_busy = true
			if _mode == "world":
				_world_tour(client)
			elif _mode == "scenic":
				_scenic_tour(client)
			else:
				_street_tour(client)
	else:
		if not _queued:
			_queued = true
			client.queue(_side, "conquest")
			print("queued for side ", _side)
		var m: Dictionary = client.get_match()
		if m.is_empty():
			_next_battle_shot = _t + 6.0  # (in the hub still, or just landed)
			if _t > 240:
				print("never got a battle")
				quit(1)
			return false
		if str(m.get("phase", "")) == "live" and _live_at < 0:
			_live_at = _t
		if str(m.get("phase", "")) == "live" and _t >= _next_battle_shot:
			_next_battle_shot = _t + 1.7
			_busy = true
			_battle_shot(client)
		if _live_at >= 0 and _t > _live_at + _seconds:
			quit(0)
	return false


# City mode: the planet's hub as a copy of our own beside the shots, its
# other battle towns left out (dungeons' people stay), so its battle is in
# ours (or, for a town that isn't the planet's own, in ours or the planet's).
# Its file paths made absolute (they're the hub file's folder's).
func _city_hub(hub_rel: String, town: String) -> String:
	var src := ProjectSettings.globalize_path("res://" + hub_rel)
	var dir := src.get_base_dir()
	var keys := ["Town", "Spawns", "LootTables", "Quests", "Resources", "Schematics", "Battlefield"]
	var want := town.to_lower().replace(" ", "_")
	var lines: PackedStringArray = []
	for line: String in FileAccess.get_file_as_string(src).split("\n"):
		var at := line.find(" = ")
		var key := line.substr(0, at).strip_edges() if at > 0 else ""
		if key == "BattlefieldsFrom":
			# Inlined: the other hub's Battlefield paths are read against this
			# file's folder (the space battles give a big town its capital ships).
			var other := dir.path_join(line.substr(at + 3).strip_edges())
			# (As hub.cpp's load_hub_ini takes them: these keys, in order.)
			var in_hub := false
			for o: String in FileAccess.get_file_as_string(other).split("\n"):
				if o.begins_with("["):
					in_hub = o.strip_edges() == "[hub]"
				if not in_hub:
					continue
				var o_at := o.find(" = ")
				var o_key := o.substr(0, o_at).strip_edges() if o_at > 0 else ""
				if o_key == "Battlefield":
					lines.append("Battlefield = " + other.get_base_dir().path_join(o.substr(o_at + 3).strip_edges()).simplify_path())
				elif o_key in ["Sides", "TeamSize", "QueueTime", "ReturnDelay"]:
					lines.append(o.strip_edges())
			continue
		if key in keys:
			var value := line.substr(at + 3).strip_edges()
			if key == "Town" and not value.begins_with("dungeons/") and not value.get_file().get_basename().begins_with(want):
				continue
			if not value.is_absolute_path():
				line = "%s = %s" % [key, dir.path_join(value)]
		lines.append(line)
	var out := _out + "hub.ini"
	var f := FileAccess.open(out, FileAccess.WRITE)
	f.store_string("\n".join(lines))
	f.close()
	return out


# City mode, each frame: start the battle, take a side once it's live, then a
# shot every 1.7 s until `seconds` have passed.
func _city_step(client: Object) -> void:
	# Until our side is picked the client's bot would walk to the nearest War
	# Terminal and queue for a match (bot.cpp go_to_recruiter), so it stays off.
	if not _picked and not _bot_held:
		_bot_held = true
		client.set_bot(false)
	if _t < _settle:
		return
	if _asked_at < 0:
		_asked_at = _t
	var cb: Dictionary = client.get_city_battle()
	var phase := str(cb.get("phase", ""))
	var town := str(cb.get("town", ""))
	if _t - _asked_at > 900 and not _picked:
		print("never got a live battle in ", _town, " (", town, " ", phase, ")")
		quit(1)
	# A planet always has one battle on: one elsewhere is ended (three sides
	# knocked out), then ours asked for until it's the one that starts.
	if not _here:
		if phase != "ended" and town.to_lower().begins_with(_town.to_lower()):
			_here = true
			print("the battle is in ", town)
		elif _t >= _next_try:
			_next_try = _t + 3.0
			if phase == "live" and town != "":
				print("ending the battle in ", town)
				for out: String in ["2", "3", "4"]:
					client.send_chat("/citybattle out " + out)
				_next_try = _t + 10.0
			elif phase != "forming":
				client.send_chat("/citybattle " + _town)
		return
	if phase != "live":
		return
	if not _picked:
		_picked = true
		_live_at = _t
		client.service(30, "", _side, 0)  # (net::ServiceRequest::battle_side)
		client.set_bot(true)
		print("live in ", cb.get("town", "?"), "; picked side ", _side)
		_next_battle_shot = _t + 12.0  # (the fight under way, and us in it)
		return
	# Our soldier in the fight (the spawn screen's choice), again after each death.
	var bui: Object = _session.get("_battle_ui")
	if bui != null and bool(bui.call("is_choosing_spawn", client)) and _t >= _next_try:
		_next_try = _t + 3.0
		# A post on the ground nearest the battle's middle, not the first held
		# (often the capital ship's hangar, far from the fight: few fighters
		# near enough for the client to know of).
		var mid: Vector3 = cb.get("center", Vector3.ZERO)
		var city: Dictionary = bui.call("city_spawn", client)
		var choices: Array = bui.call("_city_choices", city) if not city.is_empty() else []
		var pick := -1
		var pick_d := INF
		for i: int in choices.size():
			var choice: Dictionary = choices[i]
			if not bool(choice["held"]) or bool(choice.get("aboard", false)):
				continue
			var at: Vector3 = choice["position"]
			var d := Vector2(at.x - mid.x, at.z - mid.z).length()
			if d < pick_d:
				pick_d = d
				pick = i
		if pick >= 0:
			bui.set("spawn_post", pick)
		_session.call("_request_spawn")
	if _t >= _next_battle_shot:
		_next_battle_shot = _t + 1.7
		_busy = true
		var k := (_shot + _misses) % 6
		if k == 5:
			_ship_shot(client, cb)
		elif k == 1 or k == 3:
			_crowd_shot(client, cb)
		else:
			_battle_shot(client)
	if _t > _live_at + _seconds:
		print("city run done")
		quit(0)


# The capital ships over the town: from a command post (or the battle's
# middle), up a little, the town between us and a ship.
func _ship_shot(client: Object, cb: Dictionary) -> void:
	var ships: Array = (cb.get("ships", []) as Array).filter(func(s: Dictionary) -> bool: return not bool(s.get("gone", false)))
	var spots: Array = []
	for p: Dictionary in cb.get("posts", []):
		spots.append(p["position"])
	spots.append(cb.get("center", Vector3.ZERO))
	if ships.is_empty():
		_misses += 1
		_busy = false
		return
	var cam := _camera()
	cam.fov = 62.0
	for attempt in 24:
		var ship: Dictionary = ships[_rng.randi() % ships.size()]
		var at: Vector3 = ship["at"]
		var spot: Vector3 = spots[_rng.randi() % spots.size()]  # nonzero: the centre's always appended
		var away := spot - at
		away.y = 0
		if away.length() < 1.0:
			continue
		away = away.normalized()
		var eye := spot + away * _rng.randf_range(10.0, 60.0) + away.cross(Vector3.UP) * _rng.randf_range(-25.0, 25.0)
		eye.y = float(client.get_ground_height(eye.x, eye.z, 100000.0)) + _rng.randf_range(3.0, 30.0)
		# The view clear for its first stretch (buildings, not the ship, in front).
		var hit := float(client.raycast(eye, at))
		if hit >= 0.0 and hit < 0.35:
			continue
		cam.look_at_from_position(eye, at.lerp(spot, 0.35), Vector3.UP)
		await _wait(0.6)
		await _save("ship")
		_busy = false
		return
	_misses += 1
	_busy = false


# A city battle's fighters (its side as their team), not the townsfolk or a
# spectator's ghost.
func _city_fighters(client: Object) -> Array:
	var out: Array = []
	for r: Dictionary in client.get_remotes():
		if not bool(r.get("alive", false)) or int(r.get("vehicle", -1)) >= 0:
			continue
		if bool(r.get("ghost", false)) or int(r.get("pvp_side", -1)) < 0:
			continue
		r = r.duplicate()
		r["team"] = int(r["pvp_side"])
		out.append(r)
	var me: Dictionary = client.get_presented()
	if bool(me.get("alive", true)) and int(me.get("vehicle", -1)) < 0 and me.has("position"):
		me = me.duplicate()
		me["team"] = int(me.get("pvp_side", _side))
		out.append(me)
	return out


# The fight where it's thickest: the spot (a command post, or a fighter) with
# the most fighters of two sides or more within 25 m, from a camera 8-15 m
# off at about head height with as many of them in sight as can be had. None bunched up:
# a plain battle shot instead.
func _crowd_shot(client: Object, cb: Dictionary) -> void:
	var fighters := _city_fighters(client)
	var centers: Array = []
	for p: Dictionary in cb.get("posts", []):
		centers.append(p["position"])
	for f: Dictionary in fighters:
		centers.append(f["position"])
	var group: Array = []
	var best := 0.0
	for c: Vector3 in centers:
		var near: Array = fighters.filter(func(f: Dictionary) -> bool: return (f["position"] as Vector3).distance_to(c) < 25.0)
		var teams := {}
		for f: Dictionary in near:
			teams[int(f["team"])] = true
		if near.size() < 3 or teams.size() < 2:
			continue
		var score := near.size() + 2.0 * (teams.size() - 1) + _rng.randf()
		if score > best:
			best = score
			group = near
	if group.is_empty():
		_battle_shot(client)
		return
	var mid := Vector3.ZERO
	for f: Dictionary in group:
		mid += f["position"]
	mid /= group.size()
	mid.y = float(client.get_ground_height(mid.x, mid.z, mid.y + 3.0)) + 1.2
	var top: Array = []
	var top_seen := 2
	for attempt in 24:
		var a := _rng.randf() * TAU
		var eye := mid + Vector3(cos(a), 0, sin(a)) * _rng.randf_range(8.0, 15.0)
		var ground := float(client.get_ground_height(eye.x, eye.z, eye.y + 4.0))
		eye.y = ground + _rng.randf_range(1.6, 3.5)
		if not _clear(client, eye, mid):
			continue
		var fwd := (mid - eye).normalized()
		var seen := 0
		for f: Dictionary in group:
			var chest: Vector3 = (f["position"] as Vector3) + Vector3.UP * 1.2
			if (chest - eye).normalized().dot(fwd) > 0.87 and _clear(client, eye, chest):
				seen += 1
		if seen > top_seen:
			top_seen = seen
			top = [eye]
	if top.is_empty():
		_battle_shot(client)
		return
	var cam := _camera()
	cam.fov = 58.0
	cam.look_at_from_position(top[0], mid + Vector3.UP * 0.8, Vector3.UP)  # (the horizon in it)
	await _wait(0.3)
	await _save("crowd%d" % top_seen)
	_busy = false


func _set_hud(node: Node, on: bool) -> void:
	for child in node.get_children():
		if child is CanvasLayer:
			(child as CanvasLayer).visible = on
		elif child is Node and not (child is Node3D):
			_set_hud(child, on)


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
	# The planets with no one of ours in them (the town's own people stay).
	var own: Variant = _session.get("_own")
	if (_mode == "world" or _mode == "scenic") and own is Dictionary and is_instance_valid((own as Dictionary).get("model")):
		((own as Dictionary)["model"] as Node3D).visible = false
	var fps_node := root.get_node_or_null("FpsCounter")
	if fps_node is CanvasLayer:
		(fps_node as CanvasLayer).visible = false
	if _show_hud:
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


func _scenic_tour(client: Object) -> void:
	var me: Vector3 = client.get_presented()["position"]
	var cam := _camera()
	var kept := 0
	var tries := 0
	var want := int(OS.get_environment("SWBFO_SHOTS_FRAMES")) if OS.get_environment("SWBFO_SHOTS_FRAMES").is_valid_int() else 26
	while kept < want and tries < 1500:
		tries += 1
		var yaw := _rng.randf() * TAU
		var out := Vector3(sin(yaw), 0, cos(yaw))
		var eye: Vector3
		var at: Vector3
		var tag := ""
		if kept % 2 == 0:
			# In toward the spot, from off to a side and up.
			var dist := _rng.randf_range(25.0, 90.0)
			eye = me + out * dist
			var ground := float(client.get_ground_height(eye.x, eye.z, 100000.0))
			eye.y = ground + _rng.randf_range(2.5, 22.0)
			at = me + Vector3(_rng.randf_range(-15, 15), _rng.randf_range(2.0, 10.0), _rng.randf_range(-15, 15))
			tag = "in"
		else:
			# Out over the land from near it, low.
			eye = me + Vector3(_rng.randf_range(-40, 40), 0, _rng.randf_range(-40, 40))
			var ground := float(client.get_ground_height(eye.x, eye.z, 100000.0))
			eye.y = ground + _rng.randf_range(1.8, 9.0)
			at = eye + out * 160.0
			at.y = float(client.get_ground_height(at.x, at.z, 100000.0)) + _rng.randf_range(4.0, 25.0)
			tag = "out"
		# Clear: nothing within the view's first stretch (out) or before the spot (in).
		var reach := 0.9 if tag == "in" else 0.25
		var hit := float(client.raycast(eye, at))
		if hit >= 0.0 and hit < reach:
			continue
		# Not inside anything: clear a little way every way round the eye.
		var boxed := false
		for d: Vector3 in [Vector3.LEFT, Vector3.RIGHT, Vector3.FORWARD, Vector3.BACK, Vector3.UP]:
			if float(client.raycast(eye, eye + d * 2.5)) >= 0.0:
				boxed = true
				break
		if boxed:
			continue
		cam.look_at_from_position(eye, at, Vector3.UP)
		await _wait(1.0)
		kept += 1
		await _save("%s%d" % [tag, kept])
	quit(0)


# As played: the game's camera behind our character, the HUD on, turned by
# the session's own look (its _yaw, _pitch) toward each of the nearest
# people, then around (where the view isn't a wall).
func _street_tour(client: Object) -> void:
	var me: Vector3 = client.get_presented()["position"]
	var people: Array = []
	for r: Dictionary in client.get_remotes():
		var d := (r["position"] as Vector3).distance_to(me)
		if d > 3.0 and d < 30.0:
			people.append([d, r["position"]])
	people.sort_custom(func(x: Array, y: Array) -> bool: return x[0] < y[0])
	var yaws: Array = []
	for i in mini(people.size(), 6):
		var to: Vector3 = people[i][1] - me
		yaws.append(atan2(-to.x, -to.z))
	for i in 16:
		yaws.append(TAU * i / 16.0)
	var eye := me + Vector3.UP * 1.7
	var taken := 0
	for i in yaws.size():
		# Not into a wall: the view clear for its first 20 m.
		var dir := Vector3(-sin(float(yaws[i])), 0, -cos(float(yaws[i])))
		var hit := float(client.raycast(eye, eye + dir * 20.0))
		if hit >= 0.0 and hit < 0.9:
			continue
		taken += 1
		if taken > 12:
			break
		_session.set("_yaw", float(yaws[i]))
		_session.set("_pitch", -0.08)
		await _wait(1.2)
		await _save("street%d" % i)
	quit(0)


# One frame of the battle: a soldier (every other time our own, in whatever
# it's dressed in) framed from an angle that sees it and the enemy it faces,
# the world's own raycast keeping the camera out of walls and the ground.
func _battle_shot(client: Object) -> void:
	var soldiers: Array = []
	for r: Dictionary in client.get_remotes():
		if bool(r.get("alive", false)) and int(r.get("vehicle", -1)) < 0:
			if _mode == "city":
				# A city battle's fighters only (its side as their team), not
				# the townsfolk or a spectator's ghost.
				if bool(r.get("ghost", false)) or int(r.get("pvp_side", -1)) < 0:
					continue
				r = r.duplicate()
				r["team"] = int(r["pvp_side"])
			soldiers.append(r)
	var me: Dictionary = client.get_presented()
	var my_team := int(me.get("team", client.get_match().get("team", -1)))
	var me_in_it := OS.get_environment("SWBFO_SHOTS_ROSTER_ONLY") != "1"  # our soldier with an enemy fighter near (city runs: else no shot of it)
	if _mode == "city":
		my_team = int(me.get("pvp_side", _side))
		me_in_it = false
		# (A fresh character, a bare body with nothing in its hands: none of it.)
		var armed := str(me.get("weapon_model", "")) != ""
		if OS.get_environment("SWBFO_SHOTS_HUD_MODE") == "city_hud" and armed:
			me_in_it = true
		for o: Dictionary in soldiers if (armed and not me_in_it) else []:
			if int(o["team"]) != my_team and (o["position"] as Vector3).distance_to(me.get("position", Vector3.ZERO)) < 40.0:
				me_in_it = true
				break
	var kind := (_shot + _misses) % 8
	var hud_mode := OS.get_environment("SWBFO_SHOTS_HUD_MODE")
	var want_own_cam := kind == 7
	if hud_mode == "mix":
		want_own_cam = kind == 2 or kind == 5 or kind == 7
	elif hud_mode == "always" or hud_mode == "city_hud":
		want_own_cam = true
	# Now and then the game's own camera on our soldier (half of them with the HUD).
	if want_own_cam and bool(me.get("alive", true)) and me_in_it:
		var game_cam: Camera3D = _session.get("_camera")
		if game_cam:
			game_cam.make_current()
		_own_shots += 1
		_show_hud = true if hud_mode != "" else (_own_shots % 2 == 1)
		if _show_hud:
			_set_hud(_session, true)
			await _wait(0.15)
		await _save("hud" if _show_hud else "own")
		_show_hud = false
		_busy = false
		return
	# The subject: our own soldier on even shots (if alive), else the one with
	# the most going on around it.
	var subject: Dictionary = {}
	if kind % 2 == 0 and bool(me.get("alive", true)) and int(me.get("vehicle", -1)) < 0 and me_in_it:
		subject = me.duplicate()
		subject["team"] = my_team
		subject["_own"] = true
	else:
		var best := -1.0
		for s: Dictionary in soldiers:
			var crowd := 0.0
			for o: Dictionary in soldiers:
				var d := (o["position"] as Vector3).distance_to(s["position"])
				if d < 30.0 and int(o.get("team", -1)) != int(s.get("team", -1)):
					crowd += 1.0
			var score := crowd + _rng.randf()
			if score > best:
				best = score
				subject = s
	if subject.is_empty():
		_misses += 1
		_busy = false
		return
	var pos: Vector3 = subject["position"]
	# Its foe: the nearest soldier of another side, in sight, within 60 m.
	var foe: Variant = null
	var foe_d := 60.0
	for o: Dictionary in soldiers:
		if int(o.get("team", -1)) == int(subject.get("team", -1)):
			continue
		var d := (o["position"] as Vector3).distance_to(pos)
		if d > 3.0 and d < foe_d and _clear(client, pos + Vector3.UP * 1.4, (o["position"] as Vector3) + Vector3.UP * 1.2):
			foe_d = d
			foe = o["position"]
	var facing := Vector3(-sin(float(subject.get("yaw", 0.0))), 0, -cos(float(subject.get("yaw", 0.0))))
	var toward: Vector3 = facing
	if foe != null:
		toward = (foe as Vector3) - pos
		toward.y = 0
		toward = toward.normalized()
	var side := toward.cross(Vector3.UP).normalized()
	var chest := pos + Vector3.UP * 1.2
	var cands: Array = []
	var flip := 1.0 if _rng.randf() < 0.5 else -1.0
	# Front three-quarters, low: its face and kit, the fight behind the camera.
	for dist: float in [2.1, 2.7, 3.5]:
		for s: float in [flip, -flip]:
			cands.append(["front", pos + toward * dist + side * s * dist * 0.6 + Vector3.UP * 1.15, chest + Vector3.UP * 0.1, false])
	# Over its shoulder toward the foe.
	if foe != null:
		var aim: Vector3 = (foe as Vector3) + Vector3.UP * 1.1
		for s: float in [flip, -flip]:
			cands.append(["shoulder", pos - toward * 2.6 + side * s * 0.9 + Vector3.UP * 1.85, aim.lerp(chest, 0.25), true])
			cands.append(["side", pos + side * s * 7.0 - toward * 2.0 + Vector3.UP * 1.3, chest.lerp(aim, 0.4), true])
	# Behind, on the move.
	for s: float in [flip, -flip]:
		cands.append(["chase", pos - facing * 3.4 + side * s * 0.8 + Vector3.UP * 1.75, pos + facing * 20.0 + Vector3.UP * 1.2, false])
	# The order: this shot's kind first, the rest shuffled.
	var pref: String = ["front", "shoulder", "front", "side", "front", "shoulder", "chase", "front"][kind]
	var ordered: Array = cands.filter(func(c: Array) -> bool: return c[0] == pref)
	var rest: Array = cands.filter(func(c: Array) -> bool: return c[0] != pref)
	rest.shuffle()
	ordered.append_array(rest)
	for c: Array in ordered:
		var eye: Vector3 = c[1]
		var look: Vector3 = c[2]
		var ground := float(client.get_ground_height(eye.x, eye.z, eye.y + 0.5))
		if eye.y - ground < 0.6:
			continue
		# Over the water's surface: it's drawn from above only, and from a
		# swimmer's chest height, under it, the lake looked drained, its
		# swimmers lying on the bed.
		if client.has_method("get_view_floor"):
			eye.y = maxf(eye.y, float(client.get_view_floor(eye.x, eye.z, eye.y + 0.5)) + 0.6)
		if not _clear(client, eye, chest) or not _clear(client, chest, eye):
			continue
		if c[3] and foe != null and not _clear(client, eye, (foe as Vector3) + Vector3.UP * 1.2):
			continue
		var cam := _camera()
		cam.fov = 54.0  # (closer than the planets' 62)
		cam.look_at_from_position(eye, look, Vector3.UP)
		await _save("%s%s" % ["me_" if subject.has("_own") else "", c[0]])
		_busy = false
		return
	_misses += 1
	_busy = false


func _clear(client: Object, a: Vector3, b: Vector3) -> bool:
	return float(client.raycast(a, b)) < 0.0


# The window opened off the main screen (--screen 1 --position 1920,306: a
# second monitor, where agents' windows go): the shots are then at its size,
# where it is. (Godot keeps its own flags out of OS.get_cmdline_args, so
# where the window is tells.)
static func _window_placed() -> bool:
	return DisplayServer.get_screen_count() > 1 \
			and DisplayServer.window_get_current_screen() != DisplayServer.get_primary_screen()
