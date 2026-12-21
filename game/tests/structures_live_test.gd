# A player structure in a live Mos Eisley session (docs/HOUSING.md, H1): the
# solo server's player (an admin: no accounts) places a house with /place;
# the client gets it, draws its objects where it stands, and its ground and
# walls are the server's (the terrain under it flat at its height, a ray
# toward it stopped short of its middle). /unplace takes it away again.
# With a path after `--`, a picture of it is saved there (run it windowed).
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const SwgCity = preload("res://rendering/swg_city.gd")
const TYPE := "house_tatooine_small_1"

var _session: GameSession
var _db := ""
var _frames := 0
var _step := 0
var _wait := 0
var _shot := ""
var _placed := {}


# How long each wait may take, timed rather than counted in frames: the hosted
# solo server populates all 11 planets before it lets the client in, which can
# take a minute, and a frame count ran out first.
const SPAWN_WAIT_MS := 240000
const RUN_WAIT_MS := 300000  # from the spawn to the end
var _started_at := 0  # ms: when the first frame ran
var _spawned_at := 0  # ms: when the client spawned


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	_db = ProjectSettings.globalize_path("res://structures_live_temp.sqlite")
	_remove_db()
	GameSession.pending_config = {
		"bake": "imported_assets/terrain/tatooine" if FileAccess.file_exists("res://imported_assets/terrain/tatooine.json")
				else "imported_assets/terrain/tatooine_mos_eisley",
		"host": 0,
		"db": _db,
		"hub": "hubs/mos_eisley.ini",
		"name": "Architect",
		"species": "human",
		"gender": "male",
		"appearance": "{}",
		"solo": true,
		"spawn": Vector2(3100.0, -4700.0),  # (Galaxies x z: open desert west of Mos Eisley)
	}
	_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
	root.add_child(_session)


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
	match _step:
		0:
			_wait = 420 if _shot != "" else 60  # (settled on the ground; the loading screen gone, for pictures)
			_step = 1
		1:
			if _shot != "":  # (and one of the ground before)
				root.get_viewport().get_texture().get_image().save_png(_shot.get_basename() + "_before.png")
			client.send_chat("/place " + TYPE)
			_step = 2
		2:
			var standing: Array = _houses(client)
			if standing.is_empty():
				return false
			_placed = standing[0]
			var drawn := 0
			for node: Node in world.get_children():
				if node.has_meta(SwgCity.STRUCTURE) and str(node.get_meta(SwgCity.STRUCTURE)) == str(_placed["id"]):
					drawn += 1
			if drawn == 0:
				_fail("the house wasn't drawn")
				return true
			var at: Vector3 = _placed["position"]
			# Its ground: flat at its height, in the client's world and the drawn terrain.
			var streamer: Object = _session.get("_terrain_streamer")
			for offset: Vector2 in [Vector2.ZERO, Vector2(4, 0), Vector2(0, -4), Vector2(-4, 3)]:
				var x := at.x + offset.x
				var z := at.z + offset.y
				var terrain := float(streamer.get_terrain().height_at(x, z)) if streamer != null else at.y
				if absf(terrain - at.y) > 0.05:
					_fail("the drawn terrain at %.1f %.1f is %.2f, not the house's %.2f" % [x, z, terrain, at.y])
					return true
			# Its walls: a ray from 40 m out toward its middle stops short of it.
			var from := at + Vector3(0, 1.5, 40)
			var t := float(client.raycast(from, at + Vector3(0, 1.5, 0)))
			if t < 0.0 or t > 0.95:
				_fail("nothing of the house stops a ray toward it (t %.2f)" % t)
				return true
			print("structures_live: %s (%d objects) at %s; ray stopped at %.1f m" % [TYPE, drawn, at, t * 40.0])
			_wait = 120 if _shot != "" else 1
			_step = 3
		3:
			if _shot != "":
				var image := root.get_viewport().get_texture().get_image()
				image.save_png(_shot)
				print("structures_live: picture in ", _shot)
			client.send_chat("/unplace")
			_step = 4
		4:
			if not _houses(client).is_empty():
				return false
			for node: Node in world.get_children():
				if node.has_meta(SwgCity.STRUCTURE) and str(node.get_meta(SwgCity.STRUCTURE)) == str(_placed["id"]) \
						and not node.is_queued_for_deletion():
					_fail("the house's objects stayed")
					return true
			print("structures_live: all passed")
			_finish(0)
			return true
	return false


func _fail(why: String) -> void:
	printerr("structures_live: FAIL ", why)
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


# The house /place put up, by its type: the world's list also has each town's
# civic buildings, its shuttleport among them, and one of those can come first.
# (An admin's /place is owned by nobody, as the towns' buildings are, so its
# owner can't tell them apart.)
func _houses(client: Object) -> Array:
	return client.get_structures().filter(func(s: Dictionary) -> bool: return str(s["type"]) == TYPE)
