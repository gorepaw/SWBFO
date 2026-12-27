extends SceneTree

# The title screen's scrolling planets (rendering/menu_backdrop.gd) run
# through their whole 10-planet tour again and again without growing (the
# owner, 2026-12-27: "after a few minutes it locked up and i had to
# forcequit"). The strip is scrolled 8 s a frame through 3 full tours; after
# each one (the same 3 planets on show, the next one read), the strip's nodes,
# the orphan nodes, all objects, resources and static memory are counted:
# they mustn't grow from one tour to the next, and the planets on show must
# be the ones the tour started with. (Read on a WorkerThreadPool task, the
# objects grew ~1,400 a tour: the engine leaks a load token per texture
# loaded there.) Each recycle's time on the main thread is printed (the next
# planet's files were read on another thread meanwhile). Run:
#   godot --headless --path game --script res://tests/menu_backdrop_cycle_test.gd
# Skipped (passes) without at least 4 planets' terrain bakes in imported_assets.

const MenuBackdrop = preload("res://rendering/menu_backdrop.gd")

const STEP := 8.0          # s scrolled a frame: 0.18 screen widths, under a slice's 0.64
const TOURS := 3
const TIME_LIMIT_MS := 540000
const NODE_SLACK := 64     # particle carriers come and go
const OBJECT_SLACK := 128   # (a tour is 10 recycles: a leak of 13+ objects a recycle fails)
const MEMORY_SLACK_MB := 16.0
const WORST_RECYCLE_MS := 5000.0  # a recycle that long is a hang in the making

var _backdrop: MenuBackdrop
var _failures := 0
var _samples: Array[Dictionary] = []
var _settle := 0
var _worst_ms := 0.0
var _start_ms := 0
var _done := false


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


func _initialize() -> void:
	_start_ms = Time.get_ticks_msec()
	_backdrop = MenuBackdrop.new()
	_backdrop.build_headless = true
	get_root().add_child(_backdrop)
	_backdrop.set_process(false)  # (scrolled here, STEP a frame)


func _process(_delta: float) -> bool:
	if _done:
		return true
	if _backdrop._available.size() <= MenuBackdrop.SLOT_COUNT:
		print("SKIP: %d planets' bakes found, the strip doesn't recycle" % _backdrop._available.size())
		_finish()
		return false
	if Time.get_ticks_msec() - _start_ms > TIME_LIMIT_MS:
		_check(false, "3 tours within %d s (%d recycles done)" % [TIME_LIMIT_MS / 1000, _backdrop.recycles])
		_finish()
		return false
	if _backdrop.prep_busy():
		return false  # (the next planet's still being read: each recycle finds it ready)
	var planets: int = _backdrop._available.size()
	if _backdrop.recycles >= planets * (_samples.size() + 1):
		# A whole tour since the last count: counted once the planet that
		# scrolled off is gone (queue_free'd) and the next one's read.
		if _settle < 2:
			_settle += 1
			return false
		_settle = 0
		_samples.append(_sample())
		print("tour %d: %s" % [_samples.size(), str(_samples.back())])
		if _samples.size() == TOURS:
			_report()
			_finish()
			return false
	var before := _backdrop.recycles
	var t0 := Time.get_ticks_usec()
	_backdrop.advance(STEP)
	if _backdrop.recycles != before:
		_worst_ms = maxf(_worst_ms, (Time.get_ticks_usec() - t0) / 1000.0)
	return false


func _count(node: Node) -> int:
	var n := 1
	for child in node.get_children():
		n += _count(child)
	return n


func _sample() -> Dictionary:
	var on_show: Array = []
	for slot: Dictionary in _backdrop._slots:
		on_show.append(int(slot["planet_idx"]))
	on_show.sort()  # (10 planets over 3 slots: which slot shows which turns round)
	return {
		"recycles": _backdrop.recycles,
		"on_show": on_show,
		"strip_nodes": _count(_backdrop),
		"nodes": int(Performance.get_monitor(Performance.OBJECT_NODE_COUNT)),
		"orphans": int(Performance.get_monitor(Performance.OBJECT_ORPHAN_NODE_COUNT)),
		"objects": int(Performance.get_monitor(Performance.OBJECT_COUNT)),
		"resources": int(Performance.get_monitor(Performance.OBJECT_RESOURCE_COUNT)),
		"memory_mb": snappedf(Performance.get_monitor(Performance.MEMORY_STATIC) / 1048576.0, 0.1),
	}


func _report() -> void:
	var first: Dictionary = _samples[0]
	var last: Dictionary = _samples[TOURS - 1]
	var before: Dictionary = _samples[TOURS - 2]
	print("worst recycle on the main thread: %.0f ms" % _worst_ms)
	for s: Dictionary in _samples:
		_check(s["on_show"] == first["on_show"],
				"the tour comes back to the planets it started with (%s, then %s)" % [str(first["on_show"]), str(s["on_show"])])
	# Planets held per tour: a leaked planet is thousands of nodes and objects.
	for key: String in ["strip_nodes", "nodes"]:
		var slack := NODE_SLACK + int(before[key]) / 50
		_check(int(last[key]) - int(before[key]) <= slack,
				"%s don't grow from tour to tour (%d, %d)" % [key, int(before[key]), int(last[key])])
		_check(int(last[key]) - int(first[key]) <= slack,
				"%s don't grow from the first tour (%d, %d)" % [key, int(first[key]), int(last[key])])
	_check(int(last["orphans"]) - int(before["orphans"]) <= NODE_SLACK,
			"orphan nodes don't grow (%d, %d)" % [int(before["orphans"]), int(last["orphans"])])
	for key: String in ["objects", "resources"]:
		_check(int(last[key]) - int(before[key]) <= OBJECT_SLACK,
				"%s don't grow from tour to tour (%d, %d)" % [key, int(before[key]), int(last[key])])
	_check(float(last["memory_mb"]) - float(before["memory_mb"]) <= MEMORY_SLACK_MB,
			"static memory doesn't grow from tour to tour (%.1f MB, %.1f MB)" % [float(before["memory_mb"]), float(last["memory_mb"])])
	_check(_worst_ms <= WORST_RECYCLE_MS, "no recycle holds the main thread %.0f ms (%.0f)" % [WORST_RECYCLE_MS, _worst_ms])


func _finish() -> void:
	_done = true
	_backdrop.queue_free()  # (its _exit_tree waits for a read in flight and frees it)
	if _failures == 0:
		print("menu_backdrop_cycle_test: OK")
	quit(1 if _failures > 0 else 0)
