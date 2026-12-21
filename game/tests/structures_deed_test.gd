# A player structure placed from its deed in a live Mos Eisley session
# (docs/HOUSING.md, H2): the solo server's player (an admin: no accounts)
# is handed a deed with /deed, uses it from the inventory, and placement
# mode's ghost asks the server where it may stand: red too near Mos Eisley,
# green out in the desert. A click puts it up: the deed is spent, and the
# construction site is drawn, theirs. /unplace packs it up, the deed back.
extends SceneTree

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


# How long each wait may take, timed rather than counted in frames: the hosted
# solo server populates all 11 planets before it lets the client in, which can
# take a minute, and a frame count ran out first.
const SPAWN_WAIT_MS := 240000
const RUN_WAIT_MS := 300000  # from the spawn to the end
var _started_at := 0  # ms: when the first frame ran
var _spawned_at := 0  # ms: when the client spawned


func _initialize() -> void:
	_db = ProjectSettings.globalize_path("res://structures_deed_temp.sqlite")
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
					print("structures_deed: refused (%s); turning" % placement.get("_reason"))
					_session.set("_yaw", float(_session.get("_yaw")) + PI / 3.0)
				return false
			print("structures_deed: the ghost is green at ", placement.get("_at"))
			var why: String = placement.confirm(client)
			if why != "":
				_fail("confirm refused: " + why)
				return true
			_step = 4
		4:
			var standing: Array = _own(client)
			if standing.is_empty():
				return false
			var s: Dictionary = standing[0]
			if placement.active():
				_fail("placement mode stayed open after placing")
				return true
			if str(s["owner"]) != "Homesteader" or str(s["state"]) != "building" or float(s["ready_in"]) <= 0.0:
				_fail("placed as %s" % s)
				return true
			if _deed_id(client) != 0:
				return false  # (the inventory catching up)
			var drawn := 0
			for node: Node in world.get_children():
				if node.has_meta(SwgCity.STRUCTURE) and str(node.get_meta(SwgCity.STRUCTURE)) == str(s["id"]):
					drawn += 1
			if drawn == 0:
				_fail("the construction site wasn't drawn")
				return true
			print("structures_deed: %s going up at %s, %.0f s to go (%d objects drawn)" % [s["type_name"], s["position"], float(s["ready_in"]), drawn])
			client.send_chat("/unplace")
			_step = 5
		5:
			if not _own(client).is_empty() or _deed_id(client) == 0:
				return false
			print("structures_deed: packed up, the deed back")
			print("structures_deed: all passed")
			_finish(0)
			return true
	return false


func _fail(why: String) -> void:
	printerr("structures_deed: FAIL ", why)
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
