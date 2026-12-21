# Stage 13 check: Naboo's people and services. A hosted session on Naboo
# (Theed's hub and its towns, Lake Retreat among them) with a new character
# outside Theed's combat guild hall:
#   - every town's trainers, banks, clinics, garages and vendors are on offer
#     (naboo_quests.ini's givers too), and Lake Retreat's shuttleport;
#   - the guild's trainers stand in its meeting rooms, on their floors 1.1 m
#     up (Height), not on the terrain under the hall.
# Screenshots go to the path in SWBFO_SHOTS (if set), as <path>NN.png.
#
#   <godot> --path game --script res://tests/stage13_naboo_test.gd
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")

const OUTSIDE := Vector2(-5456.75, 4132.58)  # Galaxies x z: before the hall's door
const TALWYN := Vector2(-5444.75, 4104.68)   # in meeting room a
const TALWYN_FLOOR := 7.1                    # the hall's 6 m, and the room's 1.1

var _session: GameSession
var _db := ""
var _frames := 0
var _phase := 0
var _phase_frame := 0
var _shots := ""
var _shot := 0


# How long each wait may take, timed rather than counted in frames: the hosted
# solo server populates all 11 planets before it lets the client in, which can
# take a minute, and a frame count ran out first.
const SPAWN_WAIT_MS := 240000
const SYNC_WAIT_MS := 30000
const TRAVEL_WAIT_MS := 120000
const ALL_WAIT_MS := 600000
var _started_at := 0  # ms: when the first frame ran
var _phase_at := 0  # ms: when the current phase began


func _initialize() -> void:
	_shots = OS.get_environment("SWBFO_SHOTS")
	_db = ProjectSettings.globalize_path("res://stage13_naboo_temp.sqlite")
	_remove_db()
	var packed := load("res://scenes/game_session.tscn") as PackedScene
	GameSession.pending_config = {
		"bake": "imported_assets/terrain/naboo",
		"host": 0,
		"db": _db,
		"hub": "hubs/theed.ini",
		"name": "Stage13Trainee",
		"species": "human",
		"gender": "male",
		"appearance": "{}",
		"solo": true,
		"spawn": OUTSIDE,
		"third_person": true,
	}
	_session = packed.instantiate() as GameSession
	root.add_child(_session)


func _process(_delta: float) -> bool:
	if _session == null:
		return false
	_frames += 1
	if _started_at == 0:
		_started_at = Time.get_ticks_msec()
		_phase_at = _started_at
	elif Time.get_ticks_msec() - _started_at > ALL_WAIT_MS:
		_fail("didn't finish (phase %d)" % _phase)
		return false
	var client: Object = _session.get_client()
	if client == null or not client.is_spawned():
		if _gave_up(client) or Time.get_ticks_msec() - _started_at > SPAWN_WAIT_MS:
			_fail("not spawned" + _status_note(client))
		return false
	var pos: Vector3 = client.get_presented()["position"]
	var at := Vector2(-pos.x, pos.z)
	match _phase:
		0:
			var kinds := {}
			var names := {}
			for v: Dictionary in client.get_vendors():
				kinds[str(v["kind"])] = int(kinds.get(str(v["kind"]), 0)) + 1
				names[str(v["name"])] = true
			print("Naboo's services: ", kinds)
			if int(kinds.get("trainer", 0)) < 51:
				_fail("expected Naboo's 51 trainers, got %d" % int(kinds.get("trainer", 0)))
			for wanted: String in ["Theed Bank", "Theed Medical Center", "Theed Garage", "Theed Junk Dealer",
					"Theed Gear & Supplies", "Lake Retreat Shuttleport", "Keren Bank", "Kaadara Garage"]:
				if not names.has(wanted):
					_fail("no " + wanted)
			var givers := {}
			for n: Dictionary in client.get_quest_npcs():
				if bool(n["giver"]):
					givers[str(n["name"])] = true
			print("Quest givers: ", givers.keys())
			for wanted: String in ["Steward Aren Velis", "Officer Brenna Sol", "Captain Halden Rook", "Tilla Ferrow",
					"Old Vessa", "Harbormaster Jel Corrin", "Constable Ree Hadrel"]:
				if not givers.has(wanted):
					_fail("no quest giver " + wanted)
			# Borvo's vault's lift from its third floor (y -22.6) to the second.
			var lift: Dictionary = client.lift_at(Vector3(-4300, -22.6, -4876))
			print("Vault lift: ", lift)
			if lift.is_empty() or not bool(lift["up"]) or bool(lift["down"]):
				_fail("expected the vault's lift to go up only from its lower floor")
			# The RSF's quartermaster (a guild faction's): its name from the catalog.
			var rsf := {}
			for qm: Dictionary in client.get_quartermasters():
				if str(qm["town"]) == "group:rsf":
					rsf = qm
			print("RSF quartermaster: ", rsf.get("name", "none"), " for ", rsf.get("town_name", ""))
			if rsf.is_empty() or str(rsf["town_name"]) != "Royal Security Forces":
				_fail("expected the RSF's quartermaster, for the Royal Security Forces")
			# Quest objects' looks no town places: the city export's "looks",
			# which the hub finds a model for as it does the towns' objects.
			var exported: Variant = JSON.parse_string(FileAccess.get_file_as_string(
					"res://imported_assets/terrain/naboo.objects.json"))
			var looks: Array = exported.get("looks", []) if exported is Dictionary else []
			# (Naboo's quests use looks its towns have today: the list may be empty.)
			print("Quest looks exported: ", looks.size())
			if not (exported is Dictionary and (exported as Dictionary).has("looks")):
				_fail("expected the city export's looks list (re-export the city)")
			var hub_ui: Object = (_session as Object).get("_hub_ui")
			for look: Dictionary in looks:
				var file: String = hub_ui.call("_look_model_file", client, str(look["template"]))
				if file == "" or not ResourceLoader.exists(file) and not FileAccess.file_exists(file):
					_fail("no model for quest look " + str(look["template"]))
			_next_phase()
		1:
			# Sergeant Talwyn in his room, on its floor.
			var found := false
			for remote: Dictionary in client.get_remotes():
				var p: Vector3 = remote["position"]
				if Vector2(-p.x, p.z).distance_to(TALWYN) < 1.0:
					found = true
					print("Sergeant Talwyn: at (%.2f, %.2f, %.2f)" % [-p.x, p.y, p.z])
					if absf(p.y - TALWYN_FLOOR) > 0.3:
						_fail("expected him on the meeting room's floor (%.1f m), at %.2f" % [TALWYN_FLOOR, p.y])
			if found:
				_next_phase()
			elif Time.get_ticks_msec() - _phase_at > SYNC_WAIT_MS:
				_fail("Sergeant Talwyn isn't there")
		2:
			if _frames - _phase_frame == 30:
				_screenshot()
			if _frames - _phase_frame > 40:
				print("Stage 13 Naboo: OK")
				_quit(0)
	return false


func _next_phase() -> void:
	_phase += 1
	_phase_frame = _frames
	_phase_at = Time.get_ticks_msec()


func _screenshot() -> void:
	if _shots == "" or DisplayServer.get_name().to_lower().contains("headless"):
		return
	_shot += 1
	var path := "%s%02d.png" % [_shots, _shot]
	root.get_viewport().get_texture().get_image().save_png(path)
	print("wrote ", path)


func _fail(why: String) -> void:
	printerr("FAIL: ", why)
	_quit(1)


func _quit(code: int) -> void:
	if _session != null:
		_session.leave_session()
		_session.queue_free()
		_session = null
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
