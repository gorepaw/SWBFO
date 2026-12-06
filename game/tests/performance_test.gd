# What an Entertainer performs, drawn and heard (core/performance.h): a
# Dancer's chosen dance plays its own Galaxies loop (soldier.gd), and a
# Musician's song plays their instrument's part from where they stand,
# at the wall clock's place in it (field_effects.gd).
#
#   godot --headless --path game --script res://tests/performance_test.gd
#
# Needs the species export (export-species 7) and the songs (swg audio).
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const FieldEffects = preload("res://rendering/field_effects.gd")
const MODEL := "res://imported_assets/species/human_male/human_male.gltf"

var _soldier: Soldier
var _effects: FieldEffects
var _frame := 0
var _failed := false


func _check(ok: bool, what: String) -> void:
	if not ok:
		printerr("FAIL: ", what)
		_failed = true


func _init() -> void:
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(ProjectSettings.globalize_path(MODEL), state) != OK:
		printerr("FAIL: no species export at ", MODEL)
		quit(1)
		return
	var model: Node3D = document.generate_scene(state)
	root.add_child(model)
	_soldier = Soldier.new(model)
	var stage := Node3D.new()
	root.add_child(stage)
	_effects = FieldEffects.new(stage)

	# Each dance has its loop in the export, and an unknown one falls back.
	for dance: String in Soldier.DANCE_CLIPS:
		_check(_soldier._dance_clip(dance) == Soldier.DANCE_CLIPS[dance], "the %s loop exported" % dance)
	_check(_soldier._dance_clip("moonwalk") == Soldier.DANCE, "an unknown dance is the basic one")
	# Each instrument plays a part Galaxies recorded, of every song.
	for id: String in ["instrument_slitherhorn", "instrument_kloo_horn", "instrument_mandoviol",
			"instrument_nalargon", "instrument_bandfill", "instrument_traz"]:
		var file := FieldEffects.song_file("song16", id)
		_check(FileAccess.file_exists("res://imported_assets/audio/swg/" + file), "%s's part: %s" % [id, file])
	_check(FieldEffects.song_file("", "instrument_mandoviol") == "song01_mand_main_lp.wav", "the first song by default")


func _process(delta: float) -> bool:
	_frame += 1
	var dancer := {"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0, "alive": true,
			"performing": "dance", "perform_choice": "tumble"}
	_soldier.pose(dancer, delta)
	var field := {"performers": {
		7: {"style": "music", "radius": 20.0, "instrument": "instrument_kloo_horn", "choice": "song03"},
		8: {"style": "dance", "radius": 14.0, "instrument": "", "choice": "jazz"},
	}}
	_effects.update(field, {7: Vector3(3, 0, 0), 8: Vector3(-3, 0, 0)}, 0, delta)
	if _frame < 10:
		return false
	_check(_soldier._perform_clip != null and _soldier._perform_clip.animation == &"all_b_dnc_tumble_loop",
			"the dancer dances the tumble")
	var song: AudioStreamPlayer3D = _effects._songs.get(7)
	_check(song != null and str(song.get_meta("file", "")) == "song03_khorn_main_lp.wav",
			"the musician plays song 3's kloo horn part")
	_check(song != null and song.global_position.distance_to(Vector3(3, 1.2, 0)) < 0.01, "heard from the musician")
	_check(not _effects._songs.has(8), "a dancer plays no song")
	# A new song starts again; leaving stops it.
	field["performers"][7]["choice"] = "song19"
	_effects.update(field, {7: Vector3(3, 0, 0), 8: Vector3(-3, 0, 0)}, 0, delta)
	_check(str((_effects._songs[7] as Node).get_meta("file", "")) == "song19_khorn_main_lp.wav", "a new song")
	_effects.update({"performers": {}}, {}, 0, delta)
	_check(_effects._songs.is_empty(), "the song stops with the performance")
	_effects.clear()
	print("performance_test: ", "FAILED" if _failed else "all passed")
	quit(1 if _failed else 0)
	return true
