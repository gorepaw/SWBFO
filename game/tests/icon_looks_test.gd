# How often the map is looked for between the camera and an overhead icon
# (TeamTags.update; admin report 258's icon_looks). Checks:
#  - an icon's looked at as soon as it's in view;
#  - a near one about 5 times a second, one past 120 m about twice;
#  - with the switch off, as often as 8 a frame gets round to it;
#  - one turned away from, then back to, is looked at at once.
#   godot --headless --path game --script res://tests/icon_looks_test.gd
extends SceneTree

const TeamTags = preload("res://rendering/team_tags.gd")
const PerfSwitches = preload("res://rendering/perf_switches.gd")
const FRAME := 1.0 / 60.0

var _failed := 0
var _rays := {"near": 0, "far": 0}
var _count := func(_from: Vector3, to: Vector3) -> float:
	_rays["near" if absf(to.z) < 100.0 else "far"] += 1
	return -1.0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


func _process(_delta: float) -> bool:
	quit(1)  # (unless _run gets to its end: a script error stops it short)
	_run()
	return true


func _seconds(tags: TeamTags, camera: Camera3D, seconds: float, people: Array) -> void:
	_rays = {"near": 0, "far": 0}
	for i in roundi(seconds / FRAME):
		for id in people.size():
			tags.show(id, people[id], "gen:star", true, true)
		tags.update(camera, FRAME, _count)


func _run() -> void:
	var world := Node3D.new()
	root.add_child(world)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.position = Vector3(0, 1.7, 0)
	var people: Array = []
	for z: float in [-20.0, -300.0]:
		var person := Node3D.new()
		world.add_child(person)
		person.position = Vector3(0, 0, z)
		people.append(person)
	var tags := TeamTags.new("", {"images": {"gen:star": "gen:star"}})
	_seconds(tags, camera, FRAME, people)
	_check(_rays["near"] == 1 and _rays["far"] == 1, "both looked at the first frame (%s)" % [_rays])
	_seconds(tags, camera, 4.0, people)
	_check(_rays["near"] >= 16 and _rays["near"] <= 21, "20 m off: about 5 times a second (%d in 4 s)" % _rays["near"])
	_check(_rays["far"] >= 7 and _rays["far"] <= 9, "300 m off: about twice a second (%d in 4 s)" % _rays["far"])
	camera.rotation.y = PI
	_seconds(tags, camera, 2.0, people)
	_check(_rays["near"] + _rays["far"] == 0, "turned away: not at all (%s)" % [_rays])
	camera.rotation.y = 0.0
	_seconds(tags, camera, FRAME, people)
	_check(_rays["near"] == 1 and _rays["far"] == 1, "turned back: at once (%s)" % [_rays])
	PerfSwitches.icon_looks = false
	_seconds(tags, camera, 1.0, people)
	_check(_rays["near"] == 60 and _rays["far"] == 60, "the switch off: every frame (%s)" % [_rays])
	PerfSwitches.icon_looks = true
	world.queue_free()
	print("icon_looks_test: %s" % ("all passed" if _failed == 0 else "%d FAILED" % _failed))
	quit(0 if _failed == 0 else 1)
