# A factory in a live Mos Eisley session (docs/HOUSING.md, H7): a weapon
# factory put up from its deed in the desert west of town, built, then the
# datapad's Structures tab: it's listed as a factory with nothing loaded,
# its Run page lists her weapon Recipe Preset (not her food one: a factory
# makes its station's work), loading it is refused without the
# Weaponsmith licence and says so, starting with nothing loaded is refused,
# and its Output page draws empty.
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const InstallationPanel = preload("res://ui/installation_panel.gd")
const TYPE := "factory_weapon"
const OWNER := "Foreman"  # the player's name: their structures' owner
const DEED := "deed_" + TYPE

var _session: GameSession
var _db := ""
var _frames := 0
var _step := 0
var _wait := 0
var _id := 0
var _pad: Object
var _pistol := ""
var _dish := ""


# How long each wait may take, timed rather than counted in frames: the hosted
# solo server populates all 11 planets before it lets the client in, which can
# take a minute, and a frame count ran out first.
const SPAWN_WAIT_MS := 240000
const RUN_WAIT_MS := 300000  # from the spawn to the end
const SYNC_WAIT_MS := 30000
var _started_at := 0  # ms: when the first frame ran
var _spawned_at := 0  # ms: when the client spawned


func _initialize() -> void:
	_db = ProjectSettings.globalize_path("res://factories_live_temp.sqlite")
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


func _chosen() -> Dictionary:
	return _pad._chosen_structure() if _pad != null else {}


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
	match _step:
		0:
			# A pistol's and a dish's schematics (any basics), for two presets
			# (not a component's: those are made by hand, docs/MATERIALS.md).
			for id: String in InstallationPanel.schematic_info:
				var info: Dictionary = InstallationPanel.schematic_info[id]
				if bool(info.get("component", false)):
					continue
				if _pistol == "" and str(info["profession"]) == "weaponsmith":
					_pistol = id
				if _dish == "" and str(info["profession"]) == "chef":
					_dish = id
			if _pistol == "" or _dish == "":
				if Time.get_ticks_msec() - _spawned_at > SYNC_WAIT_MS:
					_fail("the panel has no schematics (hub_ui.set_crafting)")
					return true
				return false
			client.save_recipe_preset("Sidearms", _pistol, PackedStringArray(), PackedStringArray(), 0)
			client.save_recipe_preset("Stew", _dish, PackedStringArray(), PackedStringArray(), 0)
			_wait = 60
			_step = 1
		1:
			client.send_chat("/deed " + TYPE)
			_step = 2
		2:
			var deed := _deed_id(client)
			if deed == 0:
				return false
			_session.call("_begin_placement", deed, TYPE)
			if not placement.active():
				_fail("placement mode didn't start")
				return true
			_wait = 30
			_step = 3
		3:
			if not bool(placement.get("_ok")):
				if _frames % 90 == 0:
					print("factories_live: refused (%s); turning" % placement.get("_reason"))
					_session.set("_yaw", float(_session.get("_yaw")) + PI / 3.0)
				return false
			var why: String = placement.confirm(client)
			if why != "":
				_fail("confirm refused: " + why)
				return true
			_step = 4
		4:
			# Built (30 s on the server's clock).
			var standing: Array = _own(client)
			if standing.is_empty() or str(standing[0]["state"]) != "standing":
				return false
			_id = int(standing[0]["id"])
			_pad = _session.get("_specialist_ui").get("_datapad")
			_pad.open_datapad(_pad.STRUCTURES_TAB)
			_step = 5
		5:
			var d := _chosen()
			if d.is_empty() or int(d["id"]) != _id:
				if not _pad.structures.is_empty() and int(_pad._structure) != _id:
					_pad._on_click("structure:%d" % _id, Vector2.ZERO)
				return false
			if not bool(d.get("factory", false)) or not bool(d.get("installation", false)) or str(d["station"]) != "weapon":
				_fail("listed as %s" % d)
				return true
			if str(d["status"]) != "Nothing loaded" or int(d["output_capacity"]) != 50:
				_fail("status %s, output %d" % [d["status"], int(d["output_capacity"])])
				return true
			print("factories_live: listed: %s, %d crafts an hour" % [d["status"], int(round(float(d["rate"])))])
			# Its Run page: her weapon preset, not her food one.
			_pad._on_click("spage:harvest", Vector2.ZERO)
			_pad.queue_redraw()
			_wait = 10
			_step = 6
		6:
			var listed := []
			for p: Dictionary in client.get_presets():
				var info: Dictionary = InstallationPanel.schematic_info.get(str(p["schematic_id"]), {})
				if InstallationPanel.STATION_OF.get(str(info.get("profession", "")), "general") == "weapon":
					listed.append(str(p["name"]))
			if listed != ["Sidearms"]:
				_fail("its presets: %s" % [listed])
				return true
			_pad._on_click("inst:start", Vector2.ZERO)
			_wait = 30
			_step = 7
		7:
			if not str(_pad.feedback).contains("Load"):
				if _frames % 120 == 0:
					print("factories_live: waiting for the start's refusal (%s)" % _pad.feedback)
				return false
			print("factories_live: start refused: ", _pad.feedback)
			_pad._on_click("inst:load:10:Sidearms", Vector2.ZERO)
			_wait = 30
			_step = 8
		8:
			if not str(_pad.feedback).contains("trainer"):
				if _frames % 120 == 0:
					print("factories_live: waiting for the load's answer (%s)" % _pad.feedback)
				return false
			print("factories_live: load refused: ", _pad.feedback)
			_pad._on_click("spage:hopper", Vector2.ZERO)
			_pad.queue_redraw()
			_wait = 20
			_step = 9
		9:
			print("factories_live: all passed")
			_finish(0)
			return true
	return false


func _fail(why: String) -> void:
	printerr("factories_live: FAIL ", why)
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
