# The placement editor in a live session (docs/HUB_EDITOR.md): the solo
# server's player (a local admin, no accounts) stands in Anchorhead and opens
# the editor. Its list marks what's placed nearby, each with its file and line,
# Tavin Rook among them (hubs/anchorhead.ini, his [npc] on line 86). Picked up
# and put down 3 m along, he's moved at once (the client's quest NPCs), and
# his Position line in the file says where. He's moved back, the file's own
# bytes are put back, and the editor closes, its markers gone.
#
# It runs only while hubs/anchorhead.ini has no uncommitted changes, so that
# putting its bytes back can't undo anyone's edit.
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const FILE := "res://hubs/anchorhead.ini"
const WHO := "Tavin Rook"
const WHO_LINE := 86
const WHO_AT := Vector3(-96.0, 0.0, -5372.0)  # (game space: Galaxies 96 -5372)

var _session: GameSession
var _db := ""
var _frames := 0
var _step := 0
var _wait := 0
var _original := PackedByteArray()
var _entry: Dictionary = {}
var _moved_to := Vector3.ZERO

const SPAWN_WAIT_MS := 240000
const RUN_WAIT_MS := 180000
var _started_at := 0
var _spawned_at := 0


func _initialize() -> void:
	var out: Array = []
	OS.execute("git", ["status", "--porcelain", "--", ProjectSettings.globalize_path(FILE)], out)
	if out.size() > 0 and str(out[0]).strip_edges() != "":
		print("hub_editor_live: skipped, %s has uncommitted changes" % FILE)
		quit(0)
		return
	_original = FileAccess.get_file_as_bytes(FILE)
	_db = ProjectSettings.globalize_path("res://hub_editor_live_temp.sqlite")
	_remove_db()
	GameSession.pending_config = {
		"bake": "imported_assets/terrain/tatooine" if FileAccess.file_exists("res://imported_assets/terrain/tatooine.json")
				else "imported_assets/terrain/tatooine_mos_eisley",
		"host": 0,
		"db": _db,
		"hub": "hubs/mos_eisley.ini",
		"name": "Planner",
		"species": "human",
		"gender": "female",
		"appearance": "{}",
		"solo": true,
		"spawn": Vector2(90.0, -5360.0),  # (Galaxies x z: Anchorhead, beside Tavin Rook)
	}
	_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
	root.add_child(_session)


func _process(delta: float) -> bool:
	if _session == null:
		return true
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
		if Time.get_ticks_msec() - _started_at > SPAWN_WAIT_MS:
			_fail("not spawned")
			return true
		return false
	if _spawned_at == 0:
		_spawned_at = Time.get_ticks_msec()
	if Time.get_ticks_msec() - _spawned_at > RUN_WAIT_MS:
		_fail("timed out at step %d" % _step)
		return true
	if _wait > 0:
		_wait -= 1
		return false
	var world: Node3D = _session.get("_world")
	var editor: Object = _session.get("_hub_editor")
	match _step:
		0:
			_wait = 60
			_step = 1
		1:
			editor.begin(world, client)
			_step = 2
		2:
			if not editor.active():
				_fail("the editor closed itself (refused?)")
				return true
			var entries: Array = editor.get("_entries")
			if entries.is_empty():
				return false
			for e: Dictionary in entries:
				if str(e["name"]) == WHO:
					_entry = e
			if _entry.is_empty():
				_fail("%s isn't in the list (%d entries)" % [WHO, entries.size()])
				return true
			if str(_entry["kind"]) != "npc" or not str(_entry["file"]).ends_with("hubs/anchorhead.ini") \
					or int(_entry["line"]) != WHO_LINE or not bool(_entry["has_yaw"]):
				_fail("listed as %s" % _entry)
				return true
			var p: Vector3 = _entry["position"]
			if Vector2(p.x - WHO_AT.x, p.z - WHO_AT.z).length() > 0.01:
				_fail("listed at %s, not %s" % [p, WHO_AT])
				return true
			var markers: int = (editor.get("_markers") as Dictionary).size()
			if markers != entries.size():
				_fail("%d markers for %d entries" % [markers, entries.size()])
				return true
			print("hub_editor_live: %d entries listed, %s at %s:%d" % [entries.size(), WHO, _entry["file"], _entry["line"]])
			# Picked up, and put down 3 m along (as a click would, aimed there).
			editor.call("_take", _entry)
			if not editor.holding():
				_fail("not held after picking up")
				return true
			_moved_to = Vector3(p.x + 3.0, p.y, p.z)
			editor.set("_at", _moved_to)
			editor.set("_aimed", true)
			editor.set("_yaw", PI / 2.0)  # (Galaxies 90 degrees)
			var said: String = editor.click(client)
			if said != "" or editor.holding():
				_fail("put down said '%s', holding=%s" % [said, editor.holding()])
				return true
			_step = 3
		3:
			var npc := _quest_npc(client)
			if npc.is_empty():
				return false
			var at: Vector3 = npc["position"]
			if Vector2(at.x - _moved_to.x, at.z - _moved_to.z).length() > 0.05:
				return false  # (the move on its way)
			var text := FileAccess.get_file_as_string(FILE).replace("\r\n", "\n")  # (either line ending, as checked out)
			if text.find("Position = 93.00 -5372.00\n") < 0 or text.find("Position = 96 -5372\n") >= 0:
				_fail("the file doesn't say where he went:\n" + text.substr(text.find("Name = " + WHO) - 6, 200))
				return true
			print("hub_editor_live: %s moved to %s, his file says so" % [WHO, at])
			_wait = 30
			_step = 4
		4:
			# Moved back where he was (that's the server's copy), then the file's own bytes.
			client.request_hub_edit({"action": "move", "kind": int(_entry["kind_id"]), "index": int(_entry["index"]),
					"at": WHO_AT, "yaw": float(_entry["yaw"])})
			_step = 5
		5:
			var npc := _quest_npc(client)
			var at: Vector3 = npc.get("position", _moved_to)
			if Vector2(at.x - WHO_AT.x, at.z - WHO_AT.z).length() > 0.05:
				return false
			_restore()
			if FileAccess.get_file_as_bytes(FILE) != _original:
				_fail("the file's bytes didn't go back")
				return true
			editor.end()
			_wait = 2
			_step = 6
		6:
			if editor.active() or world.get_node_or_null("HubEditor") != null:
				_fail("the editor's markers stayed")
				return true
			print("hub_editor_live: all passed")
			_finish(0)
			return true
	return false


func _quest_npc(client: Object) -> Dictionary:
	for n: Dictionary in client.get_quest_npcs():
		if str(n["name"]) == WHO:
			return n
	return {}


func _restore() -> void:
	if _original.is_empty():
		return
	if FileAccess.get_file_as_bytes(FILE) != _original:
		var f := FileAccess.open(FILE, FileAccess.WRITE)
		f.store_buffer(_original)
		f.close()


func _fail(why: String) -> void:
	printerr("hub_editor_live: FAIL ", why)
	_finish(1)


func _finish(code: int) -> void:
	_restore()
	_session.queue_free()
	_remove_db()
	quit(code)


func _remove_db() -> void:
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(_db + suffix):
			DirAccess.remove_absolute(_db + suffix)
