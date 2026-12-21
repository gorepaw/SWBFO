# A player structure's terminal in a live Mos Eisley session (docs/HOUSING.md,
# H2): a house put up from its deed (as structures_deed_test.gd), built,
# then its door's terminal: found in reach, opened, read (hers, its
# maintenance), paid into, renamed (its sign on the server's sync), and
# redeeded with two presses (the deed back, the house gone).
extends SceneTree

const StructureScreen = preload("res://ui/structure_screen.gd")
const GameSession = preload("res://scenes/game_session.gd")
const SwgCity = preload("res://rendering/swg_city.gd")
const TYPE := "house_tatooine_small_1"
const OWNER := "Homesteader"  # the player's name: their structures' owner
const DEED := "deed_" + TYPE

var _session: GameSession
var _db := ""
var _frames := 0
var _step := 0
var _wait := 0
var _id := 0
var _screen: Object


# How long each wait may take, timed rather than counted in frames: the hosted
# solo server populates all 11 planets before it lets the client in, which can
# take a minute, and a frame count ran out first.
const SPAWN_WAIT_MS := 240000
const RUN_WAIT_MS := 300000  # from the spawn to the end
var _started_at := 0  # ms: when the first frame ran
var _spawned_at := 0  # ms: when the client spawned


func _initialize() -> void:
	_db = ProjectSettings.globalize_path("res://structures_terminal_temp.sqlite")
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
		"spawn": Vector2(2450.0, -4620.0),  # (Galaxies x z: open desert west of Mos Eisley, clear of lairs and camps)
	}
	_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
	root.add_child(_session)


func _deed_id(client: Object) -> int:
	for inst: Dictionary in client.get_inventory():
		if str(inst.get("def_id", "")) == DEED:
			return int(inst.get("id", 0))
	return 0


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
	var world: Node3D = _session.get("_world")
	var placement: Object = _session.get("_placement")
	match _step:
		0:
			_wait = 60
			_step = 1
		1:
			client.send_chat("/deed " + TYPE)
			_step = 2
		2:
			var deed := _deed_id(client)
			if deed == 0:
				return false
			# Used from the inventory: placement mode, the ghost in front of her.
			_session.call("_begin_placement", deed, TYPE)
			if not placement.active():
				_fail("placement mode didn't start")
				return true
			placement.push(-100.0)  # as near as it goes: its door side 2 m off, in /unplace's reach
			_wait = 30
			_step = 3
		3:
			# Out in the desert: the server says yes.
			if not bool(placement.get("_ok")):
				# Refused (a lair nearby, say): she turns, and the ghost with her.
				if _frames % 90 == 0:
					print("structures_terminal: refused (%s); turning" % placement.get("_reason"))
					_session.set("_yaw", float(_session.get("_yaw")) + PI / 3.0)
				return false
			print("structures_terminal: the ghost is green at ", placement.get("_at"))
			var why: String = placement.confirm(client)
			if why != "":
				_fail("confirm refused: " + why)
				return true
			_step = 4
		4:
			# Built (45 s on the server's clock).
			var standing: Array = _own(client)
			if standing.is_empty() or str(standing[0]["state"]) != "standing":
				if _frames % 600 == 0 and not standing.is_empty():
					print("structures_terminal: building, %.0f s to go" % float(standing[0]["ready_in"]))
				return false
			var s: Dictionary = standing[0]
			_id = int(s["id"])
			if (s.get("doors", []) as Array).is_empty():
				_fail("its doors didn't come: %s" % s)
				return true
			# She walks up to its door (the route bot: a point 1.5 m out).
			var door: Vector3 = s["doors"][0]
			var own: Vector3 = client.get_presented()["position"]
			var outside := Vector2(door.x, door.z) + (Vector2(own.x, own.z) - Vector2(door.x, door.z)).normalized() * 1.5
			if Vector2(own.x, own.z).distance_to(outside) > 0.8:
				if str(_session.get("_bot")) != "route":
					var route: Array[Vector2] = [outside]
					_session.set("_route", route)
					_session.set("_route_index", -1)
					_session.set("_bot", "route")
				return false
			_session.set("_bot", "")
			var hub: Object = _session.get("_hub_ui")
			var at: Dictionary = hub.at_service(client)
			print("structures_terminal: standing; doors at %s; at hand: %s" % [s["doors"], at])
			if str(at.get("kind", "")) != "structure" or int(at["structure"]) != _id:
				_fail("its terminal isn't in reach (she's at %s)" % client.get_presented()["position"])
				return true
			if not hub.try_open_terminal(client):
				_fail("its terminal didn't open")
				return true
			_screen = hub.get("_structure_screen")
			_step = 5
		5:
			if not _screen.visible:
				_fail("the terminal closed")
				return true
			var d: Dictionary = _screen.detail
			if d.is_empty():
				return false
			if not bool(d["is_owner"]) or str(d["owner"]) != "Homesteader" or float(d["maintenance"]) <= 0.0:
				_fail("read as %s" % d)
				return true
			print("structures_terminal: hers, %.0f Cr an hour, %.0f in its pool" % [float(d["maintenance"]), float(d["pool"])])
			_screen._on_click("pay:1000", Vector2.ZERO)  # (she has 500: all of it)
			_step = 6
		6:
			if float(_screen.detail.get("pool", 0.0)) < 400.0:
				return false
			print("structures_terminal: paid in: ", _screen.feedback)
			_screen._on_submitted("")  # (nothing being typed: nothing sent)
			_screen._editing = "rename"
			_screen._on_submitted("Dune Sea Rest")
			_step = 7
		7:
			var standing: Array = _own(client)
			if standing.is_empty() or str(standing[0]["name"]) != "Dune Sea Rest":
				return false
			print("structures_terminal: its sign reads ", standing[0]["name"])
			_screen._on_click("redeed", Vector2.ZERO)
			if _own(client).is_empty() or not _screen._confirm_redeed:
				_fail("one press redeeded it")
				return true
			_screen._on_click("redeed", Vector2.ZERO)
			_step = 8
		8:
			if not _own(client).is_empty() or _deed_id(client) == 0:
				return false
			print("structures_terminal: redeeded: ", _screen.feedback)
			print("structures_terminal: all passed")
			_finish(0)
			return true
	return false


func _fail(why: String) -> void:
	printerr("structures_terminal: FAIL ", why)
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
