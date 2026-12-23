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
# Needs the imported assets (bf2tool export-vehicle 12, export-audio 6).
# Run:
#   godot --headless --path game --script res://tests/vehicle_sounds_test.gd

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
