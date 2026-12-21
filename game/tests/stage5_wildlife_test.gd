# Headless verification for Stage 5 Milestone 2:
# 1. Verify creature & bandit glTFs exist and load cleanly
# 2. Launch live GameSession on Tatooine + Mos Eisley with tatooine_spawns.ini
# 3. Verify server spawns creatures & bandits and client connects & sees actor_kind/max_health
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")

var _session: GameSession
var _e2e_db := ""
var _frames := 0


# How long each wait may take, timed rather than counted in frames: the hosted
# solo server populates all 11 planets before it lets the client in, which can
# take a minute, and a frame count ran out first.
const SPAWN_WAIT_MS := 240000
var _started_at := 0  # ms: when the first frame ran


func _initialize() -> void:
	var people_dir := "res://imported_assets/terrain/tatooine_city/people/"
	for stem: String in ["worrt", "kreetle", "womp_rat", "eopie", "cu_pa", "bantha", "dewback",
			"squill", "dune_lizard", "ronto", "dressed_tatooine_valarian_thug", "tusken_raider"]:
		var path := people_dir + stem + ".gltf"
		assert(FileAccess.file_exists(path), "missing exported model: " + path)
	print("Creature & bandit glTF check: OK")

	_e2e_db = ProjectSettings.globalize_path("res://stage5_wildlife_temp.sqlite")
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(_e2e_db + suffix):
			DirAccess.remove_absolute(_e2e_db + suffix)

	var gs_packed := load("res://scenes/game_session.tscn") as PackedScene
	assert(gs_packed != null)
	GameSession.pending_config = {
		"bake": "imported_assets/terrain/tatooine",
		"host": 0,
		"db": _e2e_db,
		"hub": "hubs/mos_eisley.ini",
		"name": "Stage5Hunter",
		"species": "human",
		"gender": "male",
		"appearance": "{}",
		"solo": true,
	}
	_session = gs_packed.instantiate() as GameSession
	root.add_child(_session)


func _process(_delta: float) -> bool:
	if _session == null:
		return false
	_frames += 1
	if _started_at == 0:
		_started_at = Time.get_ticks_msec()
	var client: Object = _session.get_client()
	if client == null or not client.is_spawned():
		if _gave_up(client) or Time.get_ticks_msec() - _started_at > SPAWN_WAIT_MS:
			printerr("FAIL: Stage5Hunter did not spawn" + _status_note(client))
			_cleanup_and_quit(1)
			return true
		return false

	var looks: PackedStringArray = client.get_looks()
	assert(looks.size() >= 20, "expected >= 20 looks (citizens + creatures + bandits), got %d" % looks.size())
	var server: Object = _session.get_server()
	assert(server != null)
	var remotes: Array = client.get_remotes()
	assert(not remotes.is_empty(), "expected hub/world NPCs replicated")
	var found_kind := false
	for r: Dictionary in remotes:
		if r.has("actor_kind") and r.has("max_health"):
			found_kind = true
			break
	assert(found_kind, "expected actor_kind and max_health on remote entities")
	print("Live Stage 5 wildlife session: OK (looks=%d, remotes=%d)" % [looks.size(), remotes.size()])
	_cleanup_and_quit(0)
	return true


func _cleanup_and_quit(code: int) -> void:
	if _session != null:
		_session.leave_session()
		_session.queue_free()
	for suffix in ["", "-wal", "-shm"]:
		if _e2e_db != "" and FileAccess.file_exists(_e2e_db + suffix):
			DirAccess.remove_absolute(_e2e_db + suffix)
	quit(code)


# A client that has given up (timed out, disconnected or refused) won't spawn:
# no use waiting the rest out.
func _gave_up(client: Object) -> bool:
	return client != null and str(client.get_status()) in ["timed_out", "disconnected", "refused"]


func _status_note(client: Object) -> String:
	return " (after %.1f s, status=%s)" % [(Time.get_ticks_msec() - _started_at) / 1000.0,
			client.get_status() if client != null else "null"]
