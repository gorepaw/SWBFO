# F10 and F11 in a real session against a server of its own (no auth: its
# players are admins):
# 1. F10 hides the HUD: the viewport draws no 2D layer and the camera nothing
#    on TeamTags.LAYER; F10 again puts both back as they were.
# 2. F11 with the HUD hidden saves the screen as a PNG at the window's full
#    size in user://screenshots, and sends it for the website: the server
#    keeps a WebP of the same size in its site_shots folder with a note (the
#    client's context: the map, the hour, "hud hidden").
# 3. A menu freeing the mouse brings the HUD back.
#
#   swbfo_server --bake <repo>/game/imported_assets/terrain/tatooine --hub <repo>/game/hubs/mos_eisley.ini
#       --db <dir>/e2e.sqlite --port 7951 --spawn 2400 -4300 --seconds 600
#   (a fresh db and a spawn in the desert out of Mos Eisley: a debug client
#   placing the town can go silent past the server's 5 s timeout)
#   godot --path game --script res://tests/screenshot_keys_test.gd -- 127.0.0.1:7951 <dir>/site_shots [copy_png_to]
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const TeamTags = preload("res://rendering/team_tags.gd")

var _session: GameSession
var _shots_dir := ""
var _copy_to := ""
var _t := 0.0
var _step := 0
var _step_at := 0.0
var _pngs_before: PackedStringArray


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shots_dir = args[1]
	_copy_to = args[2] if args.size() > 2 else ""
	GameSession.pending_config = {
		"bake": "imported_assets/terrain/tatooine",
		"hub": "hubs/mos_eisley.ini",
		"server": args[0],
		"name": "Shutterbug",
		"species": "rodian",
		"gender": "male",
		"appearance": "{}",
		"third_person": true,
		"return_to_menu": false,
	}
	DisplayServer.window_set_size(Vector2i(1600, 900))
	_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
	root.add_child(_session)
	_pngs_before = _pngs()


func _press(action: String) -> void:
	# (Straight to the session's handler, as the key's action reaches it.)
	var event := InputEventAction.new()
	event.action = action
	event.pressed = true
	_session.call("_input", event)
	print("pressed %s: action %s, matches %s, started %s, exiting %s, bot '%s', hidden %s" % [action,
			InputMap.has_action(action), event.is_action_pressed(action), _session.get("_started"),
			_session.get("_exiting"), _session.get("_bot"), _session.get("_hud_hidden")])
	var up := InputEventAction.new()
	up.action = action
	up.pressed = false
	_session.call("_input", up)


func _pngs() -> PackedStringArray:
	var dir := DirAccess.open("user://screenshots")
	return dir.get_files() if dir != null else PackedStringArray()


func _fail(why: String) -> void:
	print("FAIL ", why)
	quit(1)


func _process(delta: float) -> bool:
	_t += delta
	if delta > 0.3:
		print("LONGFRAME %.2f s at %.1f" % [delta, _t])
	if _t > 300:
		_fail("timed out at step %d" % _step)
		return false
	var client: Object = _session.get_client()
	if client == null or not client.is_spawned() or _t < 20.0:
		return false  # (spawned, and the town drawn in)
	var camera := root.get_viewport().get_camera_3d()
	match _step:
		0:
			_session.set("_mouse_captured", true)
			if not bool(client.get_player_status().get("admin", false)):
				_fail("not an admin on a server without auth")
				return false
			_press("hide_hud")
			_step = 1
			_step_at = _t
		1:
			if _t - _step_at < 0.3:
				return false
			if root.get_viewport().canvas_cull_mask != 0 or (camera.cull_mask & TeamTags.LAYER) != 0:
				var hub: Object = _session.get("_hub_ui")
				var spec: Object = _session.get("_specialist_ui")
				var pause: Object = _session.get("_pause_menu")
				_fail("F10: HUD still drawn (canvas %x, camera %x; hidden %s, screen %s, specialist %s, pause %s, focus %s)" % [
						root.get_viewport().canvas_cull_mask, camera.cull_mask, _session.get("_hud_hidden"),
						hub.is_any_screen_open() if hub else null, spec.has_ui() if spec else null,
						pause.visible if pause else null, root.get_viewport().gui_get_focus_owner()])
				return false
			_press("hide_hud")
			_step = 2
			_step_at = _t
		2:
			if _t - _step_at < 0.3:
				return false
			if root.get_viewport().canvas_cull_mask != 0xFFFFFFFF or (camera.cull_mask & TeamTags.LAYER) == 0:
				_fail("F10 again: HUD not back")
				return false
			print("F10 hides and shows the HUD")
			_press("hide_hud")
			_step = 3
			_step_at = _t
		3:
			if _t - _step_at < 0.5:
				return false
			_press("site_screenshot")
			_step = 4
			_step_at = _t
		4:
			var new_pngs: Array = Array(_pngs()).filter(func(f: String) -> bool: return not _pngs_before.has(f))
			var webps: Array = []
			var notes: Array = []
			var dir := DirAccess.open(_shots_dir)
			if dir != null:
				for f: String in dir.get_files():
					if f.ends_with(".webp"):
						webps.append(f)
					elif f.ends_with(".txt"):
						notes.append(f)
			if new_pngs.is_empty() or webps.is_empty():
				if _t - _step_at > 60:
					_fail("F11: png %s, webp %s" % [new_pngs, webps])
				return false
			var png := Image.load_from_file(ProjectSettings.globalize_path("user://screenshots/" + str(new_pngs[0])))
			var webp := Image.load_from_file(_shots_dir.path_join(str(webps[0])))
			var size := root.get_viewport().get_texture().get_size()
			if png.get_size() != Vector2i(size) or webp.get_size() != png.get_size():
				_fail("F11: sizes %s, %s, window %s" % [png.get_size(), webp.get_size(), size])
				return false
			var note := FileAccess.get_file_as_string(_shots_dir.path_join(str(notes[0]))) if not notes.is_empty() else ""
			if not note.contains("by: Shutterbug") or not note.contains("hud hidden") or not note.contains("map "):
				_fail("F11: note %s" % note)
				return false
			if _copy_to != "":
				png.save_png(_copy_to)
			print("F11 saved %s and the server kept %s (%s)" % [new_pngs[0], webps[0], png.get_size()])
			print(note)
			_session.call("_capture_mouse", false)  # (as a menu opening does)
			_step = 5
			_step_at = _t
		5:
			if root.get_viewport().canvas_cull_mask != 0xFFFFFFFF:
				_fail("a menu didn't bring the HUD back")
				return false
			print("PASS")
			quit(0)
	return false
