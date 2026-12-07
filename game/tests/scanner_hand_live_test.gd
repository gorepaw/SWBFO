# Live check of the resource scanner held in the hand (game/items/
# held_props.ini): in a solo Mos Eisley session, the scanner taken out goes
# out with the input (MoveInput::scanner: 1 + its mode) and comes back in
# the server's state; the body holds the mode's survey tool, its weapon put
# away; the fire button fires nothing meanwhile; changing mode changes the
# tool; drawing the weapon (its key) puts the scanner away.
#
#   godot --path game --script res://tests/scanner_hand_live_test.gd -- [<shot prefix>]
#
# With a prefix, writes <prefix>third.png and <prefix>first.png (the tool
# seen from behind and from the eyes). Needs a real window.
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")

var _session: GameSession
var _db := ""
var _shot := ""
var _phase := "join"
var _phase_frames := 0
var _rounds := 0


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	_db = ProjectSettings.globalize_path("res://scanner_hand_temp.sqlite")
	_remove_db()
	GameSession.pending_config = {
		"bake": "imported_assets/terrain/tatooine" if FileAccess.file_exists("res://imported_assets/terrain/tatooine.json")
				else "imported_assets/terrain/tatooine_mos_eisley",
		"host": 0,
		"db": _db,
		"hub": "hubs/mos_eisley.ini",
		"name": "ScannerHand",
		"species": "human",
		"gender": "male",
		"appearance": "{}",
		"solo": true,
	}
	_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
	root.add_child(_session)


func _process(_delta: float) -> bool:
	_phase_frames += 1
	var client: Object = _session.get_client()
	var hub_ui: Node = _session.get("_hub_ui")
	match _phase:
		"join":
			if client == null or not client.is_spawned() or client.get_character_loadouts().is_empty():
				if _phase_frames > 900:
					return _fail("never spawned with a loadout")
				return false
			if _phase_frames < 120:  # settled: the loading screen gone, the weapons in
				return false
			_session.set("_mouse_captured", true)  # (so the fire button counts)
			_rounds = int(client.get_presented().get("rounds", 0))
			_next("scanning")
		"scanning":
			# (Out once the HUD has the hub: taken out again until it stays.)
			if not hub_ui.is_scanner_active():
				hub_ui.toggle_scanner()
			if int(client.get_presented().get("scanner", 0)) != 1:
				return _wait("the server never had the scanner out")
			Input.action_press("fire")
			_next("firing")
		"firing":
			if _phase_frames < 60:
				return false
			Input.action_release("fire")
			var own: Dictionary = client.get_presented()
			if int(own.get("rounds", 0)) != _rounds:
				return _fail("fired with the scanner out")
			var soldier: Object = _session.get("_own").get("soldier")
			if soldier == null or str(soldier.get("_prop_id")) != "survey_tool_mineral":
				return _fail("holding %s" % (soldier.get("_prop_id") if soldier != null else "no body"))
			if soldier.get("_prop") == null:
				return _fail("the survey tool's model isn't shown (exported? swgtool export-items)")
			if not bool(soldier.get("_stowed")):
				return _fail("the weapon's still out")
			_session.set("_first_person", false)
			hub_ui.cycle_scanner(2)  # mineral -> gas
			_next("third")
		"third":
			var soldier: Object = _session.get("_own").get("soldier")
			if int(client.get_presented().get("scanner", 0)) != 3 or str(soldier.get("_prop_id")) != "survey_tool_gas":
				return _wait("the gas mode's tool never came out (holding %s)" % soldier.get("_prop_id"))
			if _phase_frames < 30:
				return false
			_save("third")
			_session.set("_first_person", true)
			_next("first")
		"first":
			if _phase_frames < 30:
				return false
			_save("first")
			_session.call("_draw_weapon")
			_next("drawn")
		"drawn":
			var soldier: Object = _session.get("_own").get("soldier")
			if hub_ui.is_scanner_active():
				return _fail("the scanner's still out")
			if int(client.get_presented().get("scanner", 0)) != 0 or str(soldier.get("_prop_id")) != "" \
					or bool(soldier.get("_stowed")):
				return _wait("the weapon never came back")
			print("Scanner in hand: OK")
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


# Not yet: false (wait on), or failing after 5 s.
func _wait(why: String) -> bool:
	if _phase_frames > 300:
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
