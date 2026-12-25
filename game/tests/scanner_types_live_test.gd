# Live check of what the scanner says each spawn is (docs/MATERIALS.md; the
# user, 2026-12-25: "some recipes require copper or aluminum and even if some
# of the ores on my scanner do qualify as that i cant tell which"). In a solo
# Mos Eisley session the Multi-Scanner's list names every mineral spawn's
# recipe types ("Copper / Non-Ferrous Metal / Metal"), all of Tatooine's
# minerals are listed (12), copper and aluminum are among them ([spawns]
# Ensure), and a copper spawn pinned is named with its type in the header.
# The list shows 5 at once with a scrollbar (the user: "a tiny scrollbar on
# the right side ... cap it at 5, and let pinning cycle through the whole
# list"): the pinned one is scrolled into view, the wheel over the list
# scrolls it, and the list takes the mouse only while the cursor is free.
#
#   godot --path game --script res://tests/scanner_types_live_test.gd -- [<shot prefix>]
#
# With a prefix, writes <prefix>mineral.png (a copper spawn pinned),
# <prefix>scrolled.png (the list wheeled to its top) and <prefix>gas.png.
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")

var _session: GameSession
var _db := ""
var _shot := ""
var _phase := "join"
var _phase_frames := 0

const SPAWN_WAIT_MS := 240000
const SYNC_WAIT_MS := 30000
var _started_at := 0
var _phase_at := 0


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	_db = ProjectSettings.globalize_path("res://scanner_types_temp.sqlite")
	_remove_db()
	GameSession.pending_config = {
		"bake": "imported_assets/terrain/tatooine" if FileAccess.file_exists("res://imported_assets/terrain/tatooine.json")
				else "imported_assets/terrain/tatooine_mos_eisley",
		"host": 0,
		"db": _db,
		"hub": "hubs/mos_eisley.ini",
		"name": "ScannerTypes",
		"species": "human",
		"gender": "male",
		"appearance": "{}",
		"solo": true,
	}
	_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
	root.add_child(_session)


func _process(_delta: float) -> bool:
	_phase_frames += 1
	if _started_at == 0:
		_started_at = Time.get_ticks_msec()
		_phase_at = _started_at
	var client: Object = _session.get_client()
	var hub_ui: Node = _session.get("_hub_ui")
	match _phase:
		"join":
			if client == null or not client.is_spawned() or client.get_character_loadouts().is_empty():
				if _gave_up(client) or Time.get_ticks_msec() - _phase_at > SPAWN_WAIT_MS:
					return _fail("never spawned" + _status_note(client))
				return false
			if _phase_frames < 120:  # settled: the loading screen gone
				return false
			_session.set("_first_person", false)
			_next("listed")
		"listed":
			if not hub_ui.is_scanner_active():
				hub_ui.toggle_scanner()
			var scan: Dictionary = (hub_ui.get("_hub_hud") as Object).get("scanner")
			var spawns: Array = scan.get("spawns", [])
			if str(scan.get("mode", "")) != "mineral" or spawns.size() < 12:
				return _wait("the scanner never listed 12 minerals: %d" % spawns.size())
			var lines := PackedStringArray()
			for r: Dictionary in spawns:
				var line := str(r.get("type_line", ""))
				if line == "":
					return _fail("%s has no type line" % str(r.get("name", "")))
				lines.append("%s: %s" % [str(r.get("name", "")), line])
			print("scanner minerals:\n  " + "\n  ".join(lines))
			var all := "\n".join(lines)
			if not all.contains("Copper /") or not all.contains("Aluminum /"):
				return _fail("no copper or no aluminum spawn listed")
			# Pinned until it's a copper spawn (the pin key's order: the list's).
			var scanner: Object = hub_ui.get("_scanner")
			for i in spawns.size() + 1:
				hub_ui.pin_scanner(client)
				var pinned_id := str(scanner.pinned_id())
				var hit := spawns.filter(func(r: Dictionary) -> bool: return str(r.get("id", "")) == pinned_id)
				if not hit.is_empty() and str((hit[0] as Dictionary).get("type_line", "")).begins_with("Copper"):
					break
			_next("pinned")
		"pinned":
			var hud: Object = hub_ui.get("_hub_hud")
			var scan: Dictionary = hud.get("scanner")
			if str(scan.get("resource_type", "")) != "Copper":
				return _wait("the pinned spawn's header type: '%s'" % str(scan.get("resource_type", "")))
			if _phase_frames < 30:
				return false
			# 5 rows at once, the pinned one among them.
			var rows: Array = hud.call("_spawn_rows")
			var first := int(hud.get("_spawn_scroll"))
			var at := -1
			for i in rows.size():
				if bool(rows[i].get("pinned", false)):
					at = i
			if at < first or at >= first + 5:
				return _fail("the pinned row %d isn't shown (rows %d-%d)" % [at, first, first + 4])
			var list: Rect2 = hud.get("_spawn_list_rect")
			if list.size.y > 140 * float(hud.get("u")):
				return _fail("the list's taller than 5 rows: %s" % list)
			_save("mineral")
			# The mouse: only while the cursor is free.
			# (Headless, the mouse can't be captured: that half needs a window.)
			Input.mouse_mode = Input.MOUSE_MODE_CAPTURED
			if Input.mouse_mode == Input.MOUSE_MODE_CAPTURED and hub_ui.over_scanner_list(list.get_center()):
				return _fail("the list takes the mouse while aiming")
			Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
			if not hub_ui.over_scanner_list(list.get_center()):
				return _fail("the list doesn't take the free cursor")
			# The wheel scrolls it to the top.
			for i in 12:
				var wheel := InputEventMouseButton.new()
				wheel.button_index = MOUSE_BUTTON_WHEEL_UP
				wheel.pressed = true
				wheel.position = list.get_center()
				hud.call("_gui_input", wheel)
			_next("scrolled")
		"scrolled":
			var hud: Object = hub_ui.get("_hub_hud")
			if _phase_frames < 10:
				return false
			var rows: Array = hud.call("_spawn_rows")
			if int(hud.get("_spawn_scroll")) != 0:
				return _fail("the wheel didn't scroll to the top: %d of %d" % [int(hud.get("_spawn_scroll")), rows.size()])
			_save("scrolled")
			hub_ui.cycle_scanner(2)  # mineral -> gas
			_next("gas")
		"gas":
			var scan: Dictionary = (hub_ui.get("_hub_hud") as Object).get("scanner")
			var spawns: Array = scan.get("spawns", [])
			if str(scan.get("mode", "")) != "gas" or spawns.is_empty():
				return _wait("the gas list never came")
			if not spawns.any(func(r: Dictionary) -> bool: return str(r.get("type_line", "")).contains("Reactive Gas")):
				return _fail("no reactive gas listed")
			if _phase_frames < 30:
				return false
			_save("gas")
			print("Scanner types: OK")
			_cleanup(0)
			return true
	return false


func _save(name: String) -> void:
	if _shot == "":
		return
	var path := _shot + name + ".png"
	root.get_texture().get_image().save_png(path)
	print("wrote ", path)


func _next(phase: String) -> void:
	_phase = phase
	_phase_frames = 0
	_phase_at = Time.get_ticks_msec()


func _wait(why: String) -> bool:
	if Time.get_ticks_msec() - _phase_at > SYNC_WAIT_MS:
		return _fail(why)
	return false


func _fail(why: String) -> bool:
	printerr("FAIL: ", why)
	_cleanup(1)
	return true


func _remove_db() -> void:
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(_db + suffix):
			DirAccess.remove_absolute(_db + suffix)


func _cleanup(code: int) -> void:
	if _session != null:
		_session.leave_session()
		_session.queue_free()
		_session = null
	_remove_db()
	quit(code)


func _gave_up(client: Object) -> bool:
	return client != null and str(client.get_status()) in ["timed_out", "disconnected", "refused"]


func _status_note(client: Object) -> String:
	return " (after %.1f s, status=%s)" % [(Time.get_ticks_msec() - _started_at) / 1000.0,
			client.get_status() if client != null else "null"]
