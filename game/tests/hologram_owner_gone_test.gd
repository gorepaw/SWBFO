# Admin report 276 (a live city battle in Bestine): an enemy soldier's
# insignia hung in the air in front of a wall after the owner killed him,
# over no one, at head height, its health and shield full. The soldier had
# respawned behind the camera: his hologram, hidden while he lay dead, came
# back on with his new full health, and OverheadStack left it where it had
# last stood (his head as he died) because his new body was behind the
# camera. Checks that a hologram never outlives its body where it was:
#  - killed, then respawned behind the camera: not drawn where they died;
#    stood over the new body (behind the camera, not seen);
#  - far off (past TeamTags.FAR_STEP_FROM, worked out only every few frames:
#    PerfSwitches.far_icons), killed on a frame its turn hadn't come: hidden
#    that frame; its body hidden (a closed cab) on such a frame: hidden; its
#    body freed on such a frame: forgotten, with no error;
#  - shown no more and never forgotten (an owner gone without forget): gone
#    after STALE_TIME; but one shown four times a second (a place's), or
#    across a long frame, stays.
#   godot --headless --path game --script res://tests/hologram_owner_gone_test.gd
extends SceneTree

const OverheadStack = preload("res://rendering/overhead_stack.gd")
const TeamTags = preload("res://rendering/team_tags.gd")
const PerfSwitches = preload("res://rendering/perf_switches.gd")

const HEAD_REST := 1.6
const PERSON_TOP := 1.8

var _failed := 0
var _camera: Camera3D
var _no_rays := func(_from: Vector3, _to: Vector3) -> float: return -1.0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


func _process(_delta: float) -> bool:
	quit(1)  # (unless _run gets to its end: a script error stops it short)
	_run()
	return true


# A soldier's body: a skeleton with a head bone and a 1.8 m mesh.
func _body(world: Node3D, at: Vector3) -> Node3D:
	var body := Node3D.new()
	world.add_child(body)
	body.position = at
	var skeleton := Skeleton3D.new()
	body.add_child(skeleton)
	skeleton.add_bone("root")
	skeleton.add_bone("Head")
	skeleton.set_bone_parent(1, 0)
	skeleton.set_bone_rest(1, Transform3D(Basis(), Vector3(0, HEAD_REST, 0)))
	skeleton.reset_bone_poses()
	var mesh := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = Vector3(0.5, PERSON_TOP, 0.4)
	mesh.mesh = box
	mesh.position = Vector3(0, PERSON_TOP * 0.5, 0)
	skeleton.add_child(mesh)
	return body


# One frame as the game runs it: the owner shows the tag (unless `shown` is
# false), the tags update, then the stacks are laid out.
# (`body` untyped: it may be freed already.)
func _frame(tags: TeamTags, id: int, body: Variant, alive: bool, shown := true, delta := 0.016) -> void:
	if shown and is_instance_valid(body):
		tags.show(id, body as Node3D, "quest", false, alive, 2.25)
		tags.set_vitals(id, 1.0, 1.0)
	tags.update(_camera, delta, _no_rays)
	OverheadStack.layout_all()


# Whether the tag is drawn in front of the camera (seen on screen).
func _drawn(pivot: Node3D) -> bool:
	return is_instance_valid(pivot) and pivot.is_visible_in_tree() and not _camera.is_position_behind(pivot.global_position)


func _run() -> void:
	PerfSwitches.set_on(&"far_icons", true)
	var world := Node3D.new()
	root.add_child(world)
	_camera = Camera3D.new()
	world.add_child(_camera)
	_camera.current = true
	_camera.fov = 65.0
	_camera.far = 4000.0
	_camera.position = Vector3(0, 1.7, 0)
	_camera.rotation = Vector3.ZERO  # looking down -z
	var tags := TeamTags.new("res://imported_assets", {"images": {"quest": "gen:quest"}})
	_check(tags.available(), "a symbol to show (gen:quest)")

	# --- killed, respawned behind the camera (the report's path) -------------
	var soldier := _body(world, Vector3(0, 0, -10))
	for i in 3:
		_frame(tags, 1, soldier, true)
	var pivot := soldier.get_node("team_tag") as Node3D
	var died_at := pivot.global_position
	_check(_drawn(pivot) and died_at.distance_to(Vector3(0, PERSON_TOP, -10)) < 1.0,
			"alive 10 m ahead: drawn over his head (%s)" % died_at)
	for i in 30:
		_frame(tags, 1, soldier, false)
	_check(not pivot.is_visible_in_tree(), "dead: hidden")
	soldier.position = Vector3(5, 0, 40)  # (respawned at a post behind us)
	for i in 3:
		_frame(tags, 1, soldier, true)
	pivot = soldier.get_node("team_tag") as Node3D
	_check(not _drawn(pivot), "respawned behind the camera: not drawn in front of it (at %s; died at %s)"
			% [pivot.global_position, died_at])
	_check(Vector2(pivot.global_position.x - 5.0, pivot.global_position.z - 40.0).length() < 1.0
			and pivot.global_position.y > PERSON_TOP and pivot.global_position.y < PERSON_TOP + 1.5,
			"respawned: stood over the new body (%s)" % pivot.global_position)
	soldier.position = Vector3(0, 0, -15)  # (walked round in front again)
	for i in 2:
		_frame(tags, 1, soldier, true)
	_check(_drawn(pivot) and pivot.global_position.distance_to(Vector3(0, PERSON_TOP, -15)) < 1.0,
			"back in front: drawn over him again (%s)" % pivot.global_position)
	tags.forget(1)

	# --- far off, on a frame its turn hadn't come (far_icons) ----------------
	for case: String in ["killed", "in a closed cab", "freed"]:
		var id := 10 + ["killed", "in a closed cab", "freed"].find(case)
		var far := _body(world, Vector3(0, 0, -200))
		for i in 4:
			_frame(tags, id, far, true)
		var far_pivot := far.get_node("team_tag") as Node3D
		_check(_drawn(far_pivot), "%s: alive 200 m off, drawn" % case)
		# Up to a frame its turn won't come in (worked out every FAR_STRIDE-th).
		while posmod(tags._frame + 1 + id, TeamTags.FAR_STRIDE) == 0:
			_frame(tags, id, far, true)
		match case:
			"killed":
				_frame(tags, id, far, false)
				_check(not far_pivot.is_visible_in_tree(), "killed on a far frame left out: hidden that frame")
			"in a closed cab":
				far.visible = false  # (as _pose hides a gunner inside a closed turret)
				_frame(tags, id, far, true)
				_check(not far_pivot.is_visible_in_tree(), "in a closed cab on a far frame left out: hidden that frame")
			"freed":
				far.free()
				_frame(tags, id, far, true)
				_check(not tags._tags.has(id), "its body freed on a far frame left out: forgotten")
		if is_instance_valid(far):
			tags.forget(id)
			far.queue_free()

	# --- shown no more, never forgotten ----------------------------------
	var gone := _body(world, Vector3(2, 0, -12))
	for i in 3:
		_frame(tags, 20, gone, true)
	var gone_pivot := gone.get_node("team_tag") as Node3D
	for i in 30:  # (half a second)
		_frame(tags, 20, gone, true, false)
	_check(tags._tags.has(20), "shown no more for half a second: kept a moment")
	for i in 40:
		_frame(tags, 20, gone, true, false)
	_check(not tags._tags.has(20) and (not is_instance_valid(gone_pivot) or gone_pivot.is_queued_for_deletion()),
			"shown no more for over STALE_TIME: forgotten, its hologram freed")

	var place := _body(world, Vector3(-2, 0, -12))
	for i in 120:  # (two seconds, shown every 15th frame as a place's: HubUI.HOLO_REFRESH)
		_frame(tags, 21, place, true, i % 15 == 0)
	_check(tags._tags.has(21), "shown four times a second (a place's): kept")
	_frame(tags, 21, place, true)
	_frame(tags, 21, place, true, false, 2.5)  # (a long frame: a hitch)
	_frame(tags, 21, place, true)
	_check(tags._tags.has(21), "across a long frame: kept")

	world.queue_free()
	print("hologram_owner_gone_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
