# Decor in a live Mos Eisley session (docs/HOUSING.md, H3): a house put up
# from its deed (as structures_terminal_test.gd) and walked into; a chest
# and a weapon station placed from the inventory through decorate mode (the
# ghost on the floor ahead, a click), drawn where the server has them; the
# chest opened with the interact key and an item put in and taken out; the
# station a workbench she may use (the server's answer to a craft is her
# missing licence, not a missing station); the station picked back up; and
# the house taken away with the chest coming back to her inventory.
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const DecorateMode = preload("res://ui/decorate_mode.gd")
const TYPE := "house_tatooine_small_1"
const OWNER := "Decorator"  # the player's name: their structures' owner
const DEED := "deed_" + TYPE
const CHEST := "decor_all_toolchest_med_s01"
const STATION := "decor_station_weapon"
const KEEPSAKE := "decor_tatooine_tato_chair_cafe_style_01"
const INSIDE := Vector3(-1.0, 0.75, 3.5)  # its foyer, its own space (the door's at z 6.8)

var _session: GameSession
var _db := ""
var _frames := 0
var _step := 0
var _wait := 0
var _id := 0
var _placed_at := Transform3D.IDENTITY
var _chest := 0
var _station := 0
var _turns := 0


# How long each wait may take, timed rather than counted in frames: the hosted
# solo server populates all 11 planets before it lets the client in, which can
# take a minute, and a frame count ran out first.
const SPAWN_WAIT_MS := 240000
const RUN_WAIT_MS := 300000  # from the spawn to the end
var _started_at := 0  # ms: when the first frame ran
var _spawned_at := 0  # ms: when the client spawned


func _initialize() -> void:
	_db = ProjectSettings.globalize_path("res://structures_decor_temp.sqlite")
	_remove_db()
	GameSession.pending_config = {
		"bake": "imported_assets/terrain/tatooine" if FileAccess.file_exists("res://imported_assets/terrain/tatooine.json")
				else "imported_assets/terrain/tatooine_mos_eisley",
		"host": 0,
		"db": _db,
		"hub": "hubs/mos_eisley.ini",
		"name": OWNER,
		"species": "human",
		"gender": "female",
		"appearance": "{}",
		"solo": true,
		"spawn": Vector2(2450.0, -4620.0),  # (Galaxies x z: open desert west of Mos Eisley)
	}
	_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
	root.add_child(_session)


func _item(client: Object, def_id: String) -> int:
	for inst: Dictionary in client.get_inventory():
		if str(inst.get("def_id", "")) == def_id:
			return int(inst.get("id", 0))
	return 0


func _pieces(client: Object) -> Array:
	for s: Dictionary in client.get_decor():
		if int(s["structure"]) == _id:
			return s["pieces"]
	return []


func _piece(client: Object, id: int) -> Dictionary:
	for p: Dictionary in _pieces(client):
		if int(p["id"]) == id:
			return p
	return {}


# Walks (the route bot) to `to` (game space); true once there.
func _walk(client: Object, to: Vector3, close := 0.6) -> bool:
	var own: Vector3 = client.get_presented()["position"]
	if Vector2(own.x, own.z).distance_to(Vector2(to.x, to.z)) <= close:
		_session.set("_bot", "")
		return true
	if str(_session.get("_bot")) != "route":
		var route: Array[Vector2] = [Vector2(to.x, to.z)]
		_session.set("_route", route)
		_session.set("_route_index", -1)
		_session.set("_bot", "route")
	return false


# A failed assert or a script error stops _frame short of its return (it comes
# back null): the test ends there, failed, rather than trying the same step
# again every frame.
func _process(delta: float) -> bool:
	var done: Variant = _frame(delta)
	if done == null:
		_fail("stopped by the error above, at step %d" % _step)
		return true
	return done


func _frame(_delta: float):
	_frames += 1
	if _started_at == 0:
		_started_at = Time.get_ticks_msec()
	var client: Object = _session.get_client()
	if client == null or not client.is_spawned():
		if _gave_up(client) or Time.get_ticks_msec() - _started_at > SPAWN_WAIT_MS:
			_fail("not spawned" + _status_note(client))
			return true
		return false
	if _spawned_at == 0:
		_spawned_at = Time.get_ticks_msec()
	if _gave_up(client):  # (timed out or dropped after spawning: nothing more will come)
		_fail("the client gave up at step %d%s" % [_step, _status_note(client)])
		return true
	if Time.get_ticks_msec() - _spawned_at > RUN_WAIT_MS:
		_fail("timed out at step %d" % _step)
		return true
	if _wait > 0:
		_wait -= 1
		return false
	var placement: Object = _session.get("_placement")
	var decorate: Object = _session.get("_decorate")
	var hub: Object = _session.get("_hub_ui")
	match _step:
		0:
			_wait = 60
			_step = 1
		1:
			client.send_chat("/deed " + TYPE)
			for def_id: String in [CHEST, STATION, KEEPSAKE]:
				client.send_chat("/decor " + def_id)
			_step = 2
		2:
			var deed := _item(client, DEED)
			if deed == 0 or _item(client, CHEST) == 0 or _item(client, STATION) == 0 or _item(client, KEEPSAKE) == 0:
				return false
			_session.call("_begin_placement", deed, TYPE)
			placement.push(-100.0)
			_wait = 30
			_step = 3
		3:
			if not bool(placement.get("_ok")):
				if _frames % 90 == 0:
					_session.set("_yaw", float(_session.get("_yaw")) + PI / 3.0)
				return false
			var why: String = placement.confirm(client)
			if why != "":
				_fail("confirm refused: " + why)
				return true
			_step = 4
		4:
			var standing: Array = _own(client)
			if standing.is_empty() or str(standing[0]["state"]) != "standing":
				return false
			var s: Dictionary = standing[0]
			_id = int(s["id"])
			_placed_at = Transform3D(Basis(Vector3.UP, float(s["yaw"])), s["position"])
			# To its door, 1.5 m out first.
			var door: Vector3 = s["doors"][0]
			var own: Vector3 = client.get_presented()["position"]
			var outside := door + Vector3(own.x - door.x, 0, own.z - door.z).normalized() * 1.5
			if _walk(client, outside):
				_step = 5
		5:
			# In: its foyer.
			if not _walk(client, _placed_at * INSIDE, 0.5):
				return false
			var own: Vector3 = client.get_presented()["position"]
			if DecorateMode.structure_at(client, own) != _id:
				_fail("inside, but not in its rooms (at %s)" % own)
				return true
			print("structures_decor: inside at ", own)
			_session.call("_begin_decor", _item(client, CHEST), CHEST)
			if not decorate.active() or not decorate.holding():
				_fail("decorate mode didn't start")
				return true
			# Facing back toward its door: open floor ahead.
			_session.set("_yaw", float(_placed_at.basis.get_euler().y) + PI)
			_wait = 20
			_step = 6
		6, 9:
			# The ghost on the floor ahead (turning till it's over a room), then a click.
			if int(decorate.get("_cell")) < 0:
				if _frames % 30 == 0:
					_turns += 1
					if _turns > 24:
						_fail("the ghost never stood in a room")
						return true
					_session.set("_yaw", float(_session.get("_yaw")) + PI / 6.0)
				return false
			var said: String = decorate.click(client, _session.get("_decor"))
			if said != "":
				_fail("click: " + said)
				return true
			_step += 1
		7, 10:
			if decorate.holding():
				return false  # (until the server's answer)
			var want := CHEST if _step == 7 else STATION
			var placed := 0
			for p: Dictionary in _pieces(client):
				if str(p["def_id"]) == want:
					placed = int(p["id"])
			if placed == 0:
				return false
			var drawn: Object = _session.get("_decor").node_of(placed)
			if drawn == null:
				return false
			print("structures_decor: %s placed at %s, drawn at %s" % [want, _piece(client, placed)["position"],
					(drawn as Node3D).global_position])
			if _step == 7:
				_chest = placed
				_step = 8
			else:
				_station = placed
				decorate.cancel()
				_step = 11
		8:
			# The station next, a quarter turn round.
			_session.call("_begin_decor", _item(client, STATION), STATION)
			_session.set("_yaw", float(_session.get("_yaw")) + PI / 2.0)
			_turns = 0
			_wait = 20
			_step = 9
		11:
			# The chest: walked up to, opened with the interact key.
			var at: Vector3 = _piece(client, _chest)["position"]
			if not _walk(client, at, 1.4):
				return false
			var box: Dictionary = hub.at_container(client)
			if int(box.get("piece", 0)) != _chest:
				_fail("the chest isn't in reach: %s" % box)
				return true
			if not hub.try_open_terminal(client):
				_fail("the chest didn't open")
				return true
			_step = 12
		12:
			var screen: Object = hub.get("_container_screen")
			if not screen.visible:
				_fail("the chest's screen closed")
				return true
			if int(screen.capacity) == 0:
				return false
			print("structures_decor: the chest holds %d of %d" % [screen.items.size(), screen.capacity])
			screen._on_click("in:%d" % _item(client, KEEPSAKE), Vector2.ZERO)
			_step = 13
		13:
			var screen: Object = hub.get("_container_screen")
			if screen.items.size() != 1 or _item(client, KEEPSAKE) != 0:
				return false
			print("structures_decor: put away: ", screen.feedback)
			screen._on_click("out:%d" % int(screen.items[0]["id"]), Vector2.ZERO)
			_step = 14
		14:
			var screen: Object = hub.get("_container_screen")
			if not screen.items.is_empty() or _item(client, KEEPSAKE) == 0:
				return false
			print("structures_decor: taken out: ", screen.feedback)
			hub.close_all_screens()
			_step = 15
		15:
			# The station: a workbench she may use.
			var at: Vector3 = _piece(client, _station)["position"]
			if not _walk(client, at, 1.4):
				return false
			var wb: Dictionary = hub.at_workbench(client)
			if str(wb.get("kind", "")) != "weapon":
				_fail("the station isn't a workbench in reach: %s" % wb)
				return true
			client.craft_item("sch_wp_pistol_d18", PackedStringArray(), PackedInt64Array(), 0, 1, 0)
			_wait = 30
			_step = 16
		16:
			var notice := str(client.get_player_status().get("notice", ""))
			if notice.contains("Stand at a crafting station"):
				_fail("the server doesn't count the station: " + notice)
				return true
			if not notice.contains("from a trainer first"):
				return false  # (her licence is all that's missing)
			print("structures_decor: crafting at the station: ", notice)
			# Picked back up (decorate mode, nothing held, the station aimed at).
			_session.call("_begin_decorating", _id)
			decorate.set("_aimed", _station)
			var said: String = decorate.pick_up(client)
			if said != "":
				_fail("pick up: " + said)
				return true
			_step = 17
		17:
			if not _piece(client, _station).is_empty() or _item(client, STATION) == 0:
				return false
			print("structures_decor: the station's back in her inventory")
			decorate.cancel()
			# Taken away: the chest comes back with the deed.
			client.send_chat("/unplace")
			_step = 18
		18:
			if not _own(client).is_empty() or _item(client, CHEST) == 0 or _item(client, DEED) == 0:
				return false
			print("structures_decor: packed up, the chest and the deed back")
			print("structures_decor: all passed")
			_finish(0)
			return true
	return false


func _fail(why: String) -> void:
	printerr("structures_decor: FAIL ", why)
	_finish(1)


func _finish(code: int) -> void:
	_session.queue_free()
	_remove_db()
	quit(code)


func _remove_db() -> void:
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(_db + suffix):
			DirAccess.remove_absolute(_db + suffix)


# A client that has given up (timed out, disconnected or refused) won't spawn:
# no use waiting the rest out.
func _gave_up(client: Object) -> bool:
	return client != null and str(client.get_status()) in ["timed_out", "disconnected", "refused"]


func _status_note(client: Object) -> String:
	return " (after %.1f s, status=%s)" % [(Time.get_ticks_msec() - _started_at) / 1000.0,
			client.get_status() if client != null else "null"]


# The player's own structures (by owner): the world's list also has each town's civic
# buildings, its shuttleport among them (the server's, owned by nobody), and
# one of those can come first.
func _own(client: Object) -> Array:
	return client.get_structures().filter(func(s: Dictionary) -> bool: return str(s["owner"]) == OWNER)
