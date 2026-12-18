extends SceneTree

# Bug report 90: at its top speed a starfighter's engine holds one tone. Its
# pitch follows a speed with the jitter taken out (vehicles.gd engine_speed: a
# dead band, then easing), so a speed hovering at the top never moves it and a
# real change ramps it; and its clips loop as a steady stretch with no swell at
# the seam (bf2_audio.gd steady_loop), not whole, which replayed each clip's
# ending swell every few seconds. Run:
#   godot --headless --path game --script res://tests/engine_steady_test.gd

const Vehicles = preload("res://rendering/vehicles.gd")
const Bf2Audio = preload("res://audio/bf2_audio.gd")

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	_run()
	return true


func _run() -> void:
	_speed()
	_loops()
	print("engine_steady_test: ", "FAIL (%d)" % _failures if _failures > 0 else "OK")
	quit(1 if _failures > 0 else 0)


# A speed hovering at the top (+-0.02 of it, a random wobble) leaves the pitch's
# speed level; a climb from half to the top ramps in small steps and arrives.
func _speed() -> void:
	var vehicles := Vehicles.new()
	var rng := RandomNumberGenerator.new()
	rng.seed = 90
	var delta := 1.0 / 60.0
	var state := {}
	var at := 0.0
	for i in 120:  # two seconds climbing
		at = vehicles.engine_speed(state, lerpf(0.5, 1.0, i / 119.0), delta)
	for i in 120:  # settle at the top
		at = vehicles.engine_speed(state, 1.0, delta)
	_check(absf(at - 1.0) < 0.04, "settled at the top (%f)" % at)
	for i in 240:  # (it settles at the wobble's edge)
		at = vehicles.engine_speed(state, 1.0 + rng.randf_range(-0.02, 0.02), delta)
	var lo := 9.0
	var hi := -9.0
	var jumped := 0.0
	var last := at
	for i in 600:  # ten seconds hovering at the top
		var wobble := rng.randf_range(-0.02, 0.02)
		at = vehicles.engine_speed(state, 1.0 + wobble, delta)
		lo = minf(lo, at)
		hi = maxf(hi, at)
		jumped = maxf(jumped, absf(at - last))
		last = at
	_check(hi - lo < 0.001, "hovering at the top holds the pitch level (%f..%f)" % [lo, hi])
	# Also the wobble of a speed that's a little under the top, and bigger (+-0.05).
	state = {}
	for i in 240:  # (it settles at the wobble's edge)
		at = vehicles.engine_speed(state, 0.97 + rng.randf_range(-0.025, 0.025), delta)
	lo = 9.0
	hi = -9.0
	for i in 300:
		at = vehicles.engine_speed(state, 0.97 + rng.randf_range(-0.025, 0.025), delta)
		lo = minf(lo, at)
		hi = maxf(hi, at)
	_check(hi - lo < 0.001, "a wobble within the dead band moves nothing (%f..%f)" % [lo, hi])
	# A real change ramps: from the top to half in a second, no step bigger than 3% a frame.
	state = {}
	for i in 60:
		at = vehicles.engine_speed(state, 1.0, delta)
	last = at
	var biggest := 0.0
	for i in 120:  # (the real speed's own ramp: a second down to half, then level)
		at = vehicles.engine_speed(state, lerpf(1.0, 0.5, minf(1.0, i / 60.0)), delta)
		biggest = maxf(biggest, absf(at - last))
		last = at
	_check(biggest < 0.03, "slowing ramps in small steps (%f)" % biggest)
	_check(absf(at - 0.5) < 0.06, "slowing arrives (%f)" % at)
	# Speeding up from rest reaches the top and rises all the way, never falling.
	state = {}
	at = vehicles.engine_speed(state, 0.0, delta)
	last = at
	var falls := 0
	for i in 240:
		at = vehicles.engine_speed(state, minf(1.0, i / 120.0), delta)
		if at < last - 0.00001:
			falls += 1
		last = at
	_check(falls == 0, "speeding up never dips (%d)" % falls)
	_check(absf(at - 1.0) < 0.04, "speeding up arrives (%f)" % at)


# Every engine clip the import has loops with no step in loudness at its seam and
# an even loudness along it (its start and end near its middle).
func _loops() -> void:
	var dir := "res://imported_assets/audio"
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(dir.path_join("sounds.json")))
	if not parsed is Dictionary:
		print("(no audio import: loops not checked)")
		return
	var seen := {}
	var checked := 0
	for key: String in parsed["sounds"]:
		var spec: Dictionary = parsed["sounds"][key]
		if str(spec.get("kind", "")) != "engine":
			continue
		for layer: Dictionary in spec["layers"]:
			for clip: Dictionary in layer["clips"]:
				var file := str(clip["file"])
				if seen.has(file):
					continue
				seen[file] = true
				var wav := AudioStreamWAV.load_from_file(ProjectSettings.globalize_path(dir.path_join(file)))
				if wav == null:
					continue
				var loop := Bf2Audio.steady_loop(wav)
				checked += 1
				_check(loop.loop_mode == AudioStreamWAV.LOOP_FORWARD and loop.loop_begin == 0, file + " loops")
				var n := loop.data.size() / 2
				_check(loop.loop_end == n and n > 0, file + " loops its whole data")
				_check(n >= int(wav.data.size() / 2 * 0.4), file + " keeps most of its clip")
				if wav.format != AudioStreamWAV.FORMAT_16_BITS or wav.stereo:
					continue
				var rate := loop.mix_rate
				var win := rate / 20
				var count := n / win
				if count < 8:
					continue
				var levels := []
				for w in count:
					var sum := 0.0
					for i in range(w * win, (w + 1) * win):
						var v := float(loop.data.decode_s16(i * 2))
						sum += v * v
					levels.append(sqrt(sum / win))
				var sorted := levels.duplicate()
				sorted.sort()
				var median: float = sorted[count / 2]
				var ends := (float(levels[0]) + float(levels[1]) + float(levels[count - 1]) + float(levels[count - 2])) / 4.0
				if key.contains("_fly_"):
					_check(ends > median * 0.55 and ends < median * 1.45,
						"%s: the loop's ends (%f) are near its middle (%f)" % [file, ends, median])
				# The seam is no jump: the last and first samples are as close as neighbours inside.
				var step := absf(float(loop.data.decode_s16((n - 1) * 2)) - float(loop.data.decode_s16(0)))
				var biggest := 0.0
				for i in range(0, n - 1, 7):
					biggest = maxf(biggest, absf(float(loop.data.decode_s16(i * 2)) - float(loop.data.decode_s16(i * 2 + 2))))
				_check(step <= biggest * 1.2 + 1.0, "%s: no click at the seam (%f vs %f)" % [file, step, biggest])
	print("engine clips checked: ", checked)
