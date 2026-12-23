extends SceneTree

# Every vehicle's and turret's guns fire with a sound you hear (bug report
# 217: the droid starfighter's cannons were silent, flown in the open world):
# each gun of every exported vehicle (game/imported_assets/vehicles, both
# sides of both eras, ground and space) has a sound sounds.json lists by its
# own name (where Battlefront's banks hold none for it, the stand-in Bf2Audio
# plays, or silence as in Battlefront), its WAV is on disk and loads, and
# isn't nearly silent. Before,
# common.bnk's one Alias entry was counted as taking room in the bank, so
# every sample after it played the wrong stretch of the bank (the
# starfighters' cannons, torpedoes and engines: a hiss at a tenth of full
# scale), the chainguns (the tri-fighter's, the Hailfire's...) had no sound
# of their own at all (theirs is their BarrelSound), and the turrets' guns
# (side/tur.lvl's, the space maps') named sounds never exported.
# And a starfighter's boost, as Battlefront II has it (bug report 218): its
# contrails at its wingtips (ContrailEffect), thin and thick, growing as it
# boosts; its engine shifting as it passes its BoostSound speeds, the highest
# going into its boost; its engine's pitch on its boosted speed. Needs the
# imported assets (bf2tool export-vehicle 13, export-audio 7). Run:
#   godot --headless --path game --script res://tests/vehicle_sounds_test.gd

const Vehicles = preload("res://rendering/vehicles.gd")
const Bf2Audio = preload("res://audio/bf2_audio.gd")

# Guns Battlefront II fires silently: the AT-ST's guided rocket has no
# FireSound (its rocket's hum alone), and no bank of Battlefront's holds a
# sample for the snowspeeder's tow cable's (its rear gunner's).
const SILENT := ["imp_weap_walk_atst_guided_rocket", "all_weap_fly_snowspeeder_reargun"]
# Fire sounds no bank of Battlefront's holds a sample for, and the one that
# plays for each instead (Bf2Audio.FALLBACK_SUFFIXES).
const BORROWED := {"com_weap_rocket_launcher_fire": "imp_weap_fly_guided_rocket_fire"}
# A fire sound's loudest sample, of full scale, at least (the broken ones'
# were 0.11 and 0.22; Battlefront's guns peak near 1).
const LEAST_PEAK := 0.3
const SHIPS := ["all_fly_xwing_sc", "all_fly_awing", "all_fly_ywing_sc", "imp_fly_tiefighter_sc",
		"imp_fly_tieinterceptor", "imp_fly_tiebomber_sc", "rep_fly_arc170fighter_sc",
		"rep_fly_anakinstarfighter_sc", "rep_fly_vwing", "cis_fly_droidfighter_sc", "cis_fly_tridroidfighter",
		"cis_fly_greviousfighter"]
# Boost sounds whose sound property names only a sample no bank of
# Battlefront II's holds (0x2d7cad04, which other properties list beside
# real ones): Battlefront plays nothing for them either.
const NO_SAMPLE := ["cis_fly_grievousfighter_shift_down_property"]

var _failures := 0
var _peaks := {}  # WAV file -> its peak


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	_run()
	return true


func _run() -> void:
	var root := Node3D.new()
	get_root().add_child(root)
	var audio := Bf2Audio.new(root, "res://imported_assets/audio")
	var classes := _classes()
	_check(classes.size() >= 60, "the exported vehicles load (%d)" % classes.size())
	_guns(classes, audio)
	_boost_data(classes, audio)
	_engine_top(classes)
	_boost_sounds(classes)
	_contrails(classes, root)
	audio.dispose()
	print("vehicle_sounds_test: ", "FAIL (%d)" % _failures if _failures > 0 else "OK")
	quit(1 if _failures > 0 else 0)


# Every exported vehicle's class, by name.
func _classes() -> Dictionary:
	var out := {}
	var dir := "res://imported_assets/vehicles"
	for name: String in DirAccess.get_directories_at(dir):
		if not FileAccess.file_exists(dir.path_join(name).path_join(name + ".ini")):
			continue
		var client: Object = ClassDB.instantiate("SwbfoClient")
		client.set_world_vehicles(ProjectSettings.globalize_path(dir.path_join(name)))
		for c: Dictionary in client.get_vehicle_classes():
			out[str(c["name"])] = c
	return out


func _guns(classes: Dictionary, audio: RefCounted) -> void:
	var guns := 0
	for name: String in classes:
		for gun: Dictionary in (classes[name] as Dictionary).get("guns", []):
			guns += 1
			var weapon := str(gun["name"])
			var sound := str(gun["fire_sound"]).to_lower()
			var what := "%s's %s (seat %d)" % [name, weapon, int(gun["seat"])]
			if weapon in SILENT:
				_check(audio.call("_resolve", sound) == "", "%s fires silently, as in Battlefront II (%s)" % [what, sound])
				continue
			_check(sound != "", "%s has a fire sound" % what)
			_check(sound != "imp_weap_inf_rifle_fire", "%s doesn't fire with a rifle's sound" % what)
			if sound == "":
				continue
			var sounds: Dictionary = audio.get("_sounds")
			var heard := str(audio.call("_resolve", sound))
			if BORROWED.has(sound):
				_check(not sounds.has(sound) and heard == BORROWED[sound],
						"%s's %s, which Battlefront has no sample for, plays %s (%s)" % [what, sound, BORROWED[sound], heard])
			else:
				_check(sounds.has(sound) and heard == sound, "%s's %s is in sounds.json, heard as itself (%s)"
						% [what, sound, heard])
			if heard == "":
				continue
			var files := _files(sounds[heard])
			_check(not files.is_empty(), "%s's %s has clips" % [what, sound])
			for file: String in files:
				var peak := _peak(file)
				_check(peak >= LEAST_PEAK, "%s's %s (%s) is heard: peak %.2f of full scale" % [what, sound, file, peak])
	_check(guns >= 100, "every vehicle's guns (%d)" % guns)
	print("vehicle_sounds_test: %d guns of %d vehicles" % [guns, classes.size()])


# A sound's clips' files (a layered one's layers' too).
func _files(spec: Dictionary) -> Array:
	var out := []
	for c: Dictionary in spec.get("clips", []):
		out.append(str(c["file"]))
	for layer: Dictionary in spec.get("layers", []):
		out.append_array(_files(layer))
	return out


# A WAV's loudest sample, of full scale (-1: it's missing or won't load).
func _peak(file: String) -> float:
	if _peaks.has(file):
		return _peaks[file]
	var path := ProjectSettings.globalize_path("res://imported_assets/audio".path_join(file))
	var peak := -1.0
	var wav := AudioStreamWAV.load_from_file(path) if FileAccess.file_exists(path) else null
	if wav != null and wav.format == AudioStreamWAV.FORMAT_16_BITS:
		var data := wav.data
		var most := 0
		for i in range(0, data.size() - 1, 2):
			most = maxi(most, absi(data.decode_s16(i)))
		peak = most / 32768.0
	_peaks[file] = peak
	return peak


# Each starfighter has its contrails and boost sounds; each contrail's effect
# is exported and each boost sound is in sounds.json, heard.
func _boost_data(classes: Dictionary, audio: RefCounted) -> void:
	var sounds: Dictionary = audio.get("_sounds")
	for name: String in SHIPS:
		var c: Dictionary = classes.get(name, {})
		var contrails: Array = c.get("contrails", [])
		_check(contrails.size() >= 3, "%s has its contrails (%d)" % [name, contrails.size()])
		for e: Dictionary in contrails:
			_check(FileAccess.file_exists("res://imported_assets/effects/%s.json" % str(e["effect"])),
					"%s's contrail %s is exported" % [name, str(e["effect"])])
			_check(float(e["max_scale"]) >= float(e["min_scale"]), "%s's contrails grow as it speeds up" % name)
		var boost: Array = c.get("boost_sounds", [])
		_check(boost.size() >= 5, "%s has its boost sounds (%d)" % [name, boost.size()])
		var kicks := false
		var cruise := float(c.get("top_speed", 0.0)) / maxf(1.0, float(c.get("boost_speed", 1.0)))
		for b: Dictionary in boost:
			var sound := str(b["sound"])
			if sound in NO_SAMPLE:
				_check(not sounds.has(sound), "%s's %s has no sample, as in Battlefront II" % [name, sound])
				continue
			_check(sounds.has(sound), "%s's boost sound %s is in sounds.json" % [name, sound])
			if sounds.has(sound):
				for file: String in _files(sounds[sound]):
					_check(_peak(file) >= 0.05, "%s's %s (%s) is heard (%.2f)" % [name, sound, file, _peak(file)])
			if bool(b["up"]) and float(b["at"]) > cruise:
				kicks = true
		# (The V-wing's highest, 0.71, is under its cruise, 95 of 130.)
		if name != "rep_fly_vwing":
			_check(kicks, "%s's engine shifts up going into a boost (past its cruise, %.2f)" % [name, cruise])


# A starfighter's engine's speed is of its boosted speed, a ground vehicle's
# of its top speed ahead.
func _engine_top(classes: Dictionary) -> void:
	var vulture: Dictionary = classes.get("cis_fly_droidfighter_sc", {})
	_check(is_equal_approx(Vehicles.engine_top(vulture), 150.0), "the Vulture's engine goes by its boosted 150 m/s (%f)"
			% Vehicles.engine_top(vulture))
	var bike: Dictionary = classes.get("imp_hover_speederbike", {})
	_check(is_equal_approx(Vehicles.engine_top(bike), float(bike.get("top_speed", -1.0))),
			"a speeder bike's engine goes by its top speed ahead (%f)" % Vehicles.engine_top(bike))


class StubAudio:
	extends RefCounted
	var played: Array = []

	func play_3d(sound_name: String, _pos: Vector3, _camera_pos: Vector3, _volume_scale := 1.0) -> void:
		played.append(sound_name)


# Flown from its cruise into a boost and back, the Vulture's engine shifts
# up high going in and down high coming out, once each; holding either
# speed, nothing more.
func _boost_sounds(classes: Dictionary) -> void:
	var vulture: Dictionary = classes.get("cis_fly_droidfighter_sc", {})
	var vehicles := Vehicles.new()
	var audio := StubAudio.new()
	vehicles.set("_audio", audio)
	var entry := {}
	var node := Node3D.new()
	get_root().add_child(node)
	var cruise := 95.0 / 150.0
	var steps := [[cruise, 60], [1.0, 120], [1.0, 60], [cruise, 120], [cruise, 60]]
	var state := {}
	var last := -1.0
	for step: Array in steps:
		for i in int(step[1]):
			var now := vehicles.engine_speed(state, float(step[0]), 1.0 / 60.0)
			if last >= 0.0:
				vehicles._boost_sounds(entry, vulture, node, last, now)
			last = now
			vehicles.set("_clock", float(vehicles.get("_clock")) + 1.0 / 60.0)
	_check(audio.played == ["cis_fly_droidfighter_shift_up_high_property", "cis_fly_droidfighter_shift_down_high_property"],
			"into a boost and out: up high, then down high (%s)" % str(audio.played))
	node.queue_free()


class StubEffects:
	extends RefCounted
	var attached := 0

	func attach_trail(pivot: Node3D, _effect_name: String, _on_gpu := false) -> Node3D:
		var trail := Node3D.new()
		trail.name = "Trail"
		pivot.add_child(trail)
		attached += 1
		return trail

	func detach_trail(trail: Node3D) -> void:
		trail.queue_free()


# The X-wing flown: its eight contrails at its wingtips (not one at its
# tail), thin ones growing from 0.2 and thick from 1.6, both bigger boosting;
# landed, none; out of sight (past CONTRAIL_FAR), none.
func _contrails(classes: Dictionary, root: Node3D) -> void:
	var xwing: Dictionary = classes.get("all_fly_xwing_sc", {})
	var vehicles := Vehicles.new()
	vehicles.setup(root, [xwing], StubEffects.new(), null)
	var node := Node3D.new()
	root.add_child(node)
	var entry := {"node": node, "class": 0}
	var flying := {"alive": true, "grounded": false, "health": 100.0, "max_health": 100.0, "driver": 7,
			"velocity": Vector3(0, 0, 95.0)}
	vehicles._update_effects(entry, flying)
	var running: Dictionary = entry.get("effects", {})
	var keys := running.keys().filter(func(k: String) -> bool: return k.begins_with("contrail"))
	_check(keys.size() == 8, "the X-wing trails eight contrails (%d)" % keys.size())
	_check(not running.has("contrail"), "...not one at its tail")
	var cruise_sizes := []
	for k: String in keys:
		cruise_sizes.append((running[k] as Node3D).scale.x)
	cruise_sizes.sort()
	_check(cruise_sizes.size() == 8 and cruise_sizes[0] < 0.8 and cruise_sizes[7] > 1.6,
			"thin and thick ones at cruise (%s)" % str(cruise_sizes))
	var at: Vector3 = (running["contrail0"] as Node3D).get_parent().position if running.has("contrail0") else Vector3.ZERO
	_check(absf(at.x) > 3.0, "at its wingtips (%s)" % str(at))
	flying["velocity"] = Vector3(0, 0, 150.0)
	vehicles._update_effects(entry, flying)
	var boost_sizes := []
	for k: String in keys:
		boost_sizes.append((running[k] as Node3D).scale.x)
	boost_sizes.sort()
	_check(boost_sizes.size() == 8 and is_equal_approx(boost_sizes[0], 0.8) and is_equal_approx(boost_sizes[7], 2.8),
			"bigger boosting flat out: 0.8 and 2.8 (%s)" % str(boost_sizes))
	var landed := flying.duplicate()
	landed["grounded"] = true
	vehicles._update_effects(entry, landed)
	_check(running.keys().filter(func(k: String) -> bool: return k.begins_with("contrail")).is_empty(),
			"landed, none")
	vehicles.set("_view_known", true)
	vehicles.set("_view", Vector3(0, 0, 5000))
	vehicles._update_effects(entry, flying)
	_check(running.keys().filter(func(k: String) -> bool: return k.begins_with("contrail")).is_empty(),
			"far out of sight, none")
	node.queue_free()
