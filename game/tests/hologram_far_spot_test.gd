# Admin report 359 (Battle for Mos Eisley, first person, aboard a capital
# ship over the town): "this guy has no icon overhead despite being clearly
# unobstructed ... it is not light washing it out but actual absence of the
# hologram icon". An enemy clone stood in plain view 5 m ahead with nothing
# over him. Report 294 (Mos Espa's battle: allies with none) was the same.
#
# In the open world the holograms (HubUI's) aren't drawn past max_distance
# (2.5 km), judged by where the hologram stands. A hidden one is laid out by
# no one (OverheadStack lays out what's drawn), so it stayed where it was
# made: over a body not yet posed, at the world's middle (a gunner made
# aboard a gunship), or over a soldier first seen on the far side of the
# town (another side's capital ship's hangar, 3.4 km off). Mos Eisley is
# 6 km from the world's middle: hidden there for distance, it was never laid
# out again, however near its soldier came, for the rest of the battle.
# The live check also found a Wookiee seen through a ship's low door with
# none: the lintel stood between the camera and the air over his head.
# Checks, in a room 6 km from the world's middle as Mos Eisley's ships are:
#  - a gunner made in a closed cab (its body at the world's middle, hidden)
#    gets out 6 m ahead: drawn over him;
#  - a soldier first seen 3 km off walks up to 8 m ahead: drawn over him;
#  - one killed far off respawns 7 m ahead: drawn over him;
#  - an enemy 6 m ahead beside our gun, a staircase at our right: drawn;
#  - the same enemy through a low hatch, its lintel over his head's line but
#    his body in plain view: drawn;
#  - a wall between us: faded away (the rule, report 311: hidden behind cover
#    from the gun's line of fire), and back once the wall's gone.
#   godot --headless --path game --script res://tests/hologram_far_spot_test.gd
extends SceneTree

const OverheadStack = preload("res://rendering/overhead_stack.gd")
const TeamTags = preload("res://rendering/team_tags.gd")
const PerfSwitches = preload("res://rendering/perf_switches.gd")

const HEAD_REST := 1.6
const PERSON_TOP := 1.8
const EYE := 1.6
# Where the room is: a capital ship's deck over Mos Eisley, by the report's
# Galaxies (2072.1, 648.0, -5069.2) (Godot x negated).
const ROOM := Vector3(-2072.1, 648.0, -5069.2)
const MAX_DISTANCE := 2500.0  # (HubUI.HOLO_MAX_DISTANCE)

var _failed := 0
var _camera: Camera3D
var _boxes: Array[AABB] = []  # the room's solid parts (the world's collision, as client.raycast sees it)


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


func _process(_delta: float) -> bool:
	quit(1)  # (unless _run gets to its end: a script error stops it short)
	_run()
	return true


# client.raycast: the fraction along from-to of the first solid hit, or -1.
func _raycast(from: Vector3, to: Vector3) -> float:
	var best := 2.0
	var d := to - from
	for box in _boxes:
		var t0 := 0.0
		var t1 := 1.0
		var hit := true
		for axis in 3:
			var lo := box.position[axis]
			var hi := box.end[axis]
			if absf(d[axis]) < 1e-9:
				if from[axis] < lo or from[axis] > hi:
					hit = false
					break
				continue
			var a := (lo - from[axis]) / d[axis]
			var b := (hi - from[axis]) / d[axis]
			t0 = maxf(t0, minf(a, b))
			t1 = minf(t1, maxf(a, b))
			if t0 > t1:
				hit = false
				break
		if hit:
			best = minf(best, t0)
	return best if best <= 1.0 else -1.0


func _box(from: Vector3, to: Vector3) -> AABB:
	return AABB(ROOM + from, to - from)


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


# `frames` frames as the open world runs them: shown each frame (GameSession's
# show_combat_hologram for a city battle's fighters, an enemy's, its vitals),
# the tags updated, the stacks laid out.
func _frames(tags: TeamTags, id: int, body: Node3D, alive: bool, frames: int) -> void:
	for i in frames:
		tags.show(id, body, "quest", false, alive, 2.25, Color(0, 0, 0, 0), 1.0, 0, Color(0, 0, 0, 0), 0.0)
		tags.set_vitals(id, 1.0, 1.0)
		tags.update(_camera, 0.016, _raycast)
		OverheadStack.layout_all()


func _drawn(pivot: Node3D) -> bool:
	return is_instance_valid(pivot) and pivot.is_visible_in_tree() and not _camera.is_position_behind(pivot.global_position)


func _over(pivot: Node3D, body: Node3D) -> bool:
	var at := pivot.global_position
	var feet := body.global_position
	return Vector2(at.x - feet.x, at.z - feet.z).length() < 1.0 and at.y > feet.y + PERSON_TOP \
			and at.y < feet.y + PERSON_TOP + 2.0


func _run() -> void:
	PerfSwitches.set_on(&"far_icons", true)
	var world := Node3D.new()
	root.add_child(world)
	_camera = Camera3D.new()
	world.add_child(_camera)
	_camera.current = true
	_camera.fov = 65.0
	_camera.far = 4000.0
	_camera.position = ROOM + Vector3(0, EYE, 0)  # (first person: at the eyes)
	_camera.rotation = Vector3.ZERO  # looking down -z
	var tags := TeamTags.new("res://imported_assets", {"images": {"quest": "gen:quest"}})
	tags.max_distance = MAX_DISTANCE
	_check(tags.available(), "a symbol to show (gen:quest)")
	_check(ROOM.length() > MAX_DISTANCE * 2.0, "the room is %.0f m from the world's middle" % ROOM.length())

	# --- a gunner made in a closed cab gets out in front of us ------------
	# (GameSession._pose doesn't pose a body hidden in a closed cab: a new one
	# stands at the world's middle.)
	var gunner := _body(world, Vector3.ZERO)
	gunner.visible = false
	_frames(tags, 1, gunner, true, 10)
	var pivot := gunner.get_node("team_tag") as Node3D
	_check(not pivot.is_visible_in_tree(), "in a closed cab: not drawn")
	gunner.position = ROOM + Vector3(0.5, 0, -6)
	gunner.visible = true
	_frames(tags, 1, gunner, true, 20)
	_check(_drawn(pivot) and _over(pivot, gunner),
			"got out 6 m ahead: drawn over him (at %s, visible %s)" % [pivot.global_position, pivot.is_visible_in_tree()])
	tags.forget(1)

	# --- first seen 3 km off (another capital ship's hangar), walks up -------
	var walker := _body(world, ROOM + Vector3(-3000, 0, -1200))
	_frames(tags, 2, walker, true, 10)
	pivot = walker.get_node("team_tag") as Node3D
	_check(not pivot.is_visible_in_tree(), "3 km off: not drawn (past max_distance)")
	for step in 10:  # (flown over, then on foot)
		walker.position = walker.position.lerp(ROOM + Vector3(-1, 0, -8), 0.5 if step < 9 else 1.0)
		_frames(tags, 2, walker, true, 3)
	_frames(tags, 2, walker, true, 20)
	_check(_drawn(pivot) and _over(pivot, walker),
			"walked up to 8 m ahead: drawn over him (at %s, visible %s)" % [pivot.global_position, pivot.is_visible_in_tree()])
	tags.forget(2)

	# --- killed far off, respawned in front of us ---------------------------
	var fallen := _body(world, ROOM + Vector3(2000, 0, 2000))
	_frames(tags, 3, fallen, true, 5)
	_frames(tags, 3, fallen, false, 10)
	fallen.position = ROOM + Vector3(-0.5, 0, -7)
	_frames(tags, 3, fallen, true, 20)
	pivot = fallen.get_node("team_tag") as Node3D
	_check(_drawn(pivot) and _over(pivot, fallen),
			"respawned 7 m ahead: drawn over him (at %s, visible %s)" % [pivot.global_position, pivot.is_visible_in_tree()])
	tags.forget(3)

	# --- in a room: beside the stairs, through a low hatch, behind a wall ---
	var enemy := _body(world, ROOM + Vector3(0, 0, -6))
	# A staircase at our right, our gun against its side: not between us.
	_boxes = [_box(Vector3(0.3, 0, -2.5), Vector3(2.5, 3.0, 1.0))]
	_frames(tags, 4, enemy, true, 60)
	pivot = enemy.get_node("team_tag") as Node3D
	_check(_drawn(pivot) and _over(pivot, enemy), "an enemy 6 m ahead, a staircase at our right: drawn")
	# A low hatch 3 m ahead: its lintel crosses the line to the air over his
	# head (and to just over that), his body seen under it.
	_boxes.append(_box(Vector3(-1.0, 1.75, -3.2), Vector3(1.0, 3.6, -2.8)))
	_check(_raycast(_camera.global_position, pivot.global_position) >= 0.0
			and _raycast(_camera.global_position, enemy.global_position + Vector3.UP * 1.1) < 0.0,
			"(the lintel hides the air over his head, not his body)")
	_frames(tags, 4, enemy, true, 60)
	_check(_drawn(pivot) and _over(pivot, enemy), "through a low hatch, his body in plain view: drawn")
	# A wall between us: the rule (report 311).
	_boxes.append(_box(Vector3(-3.0, 0, -3.2), Vector3(3.0, 4.0, -2.8)))
	_frames(tags, 4, enemy, true, 60)
	_check(not pivot.is_visible_in_tree(), "a wall between us: faded away (hidden behind cover)")
	_check(_over(pivot, enemy), "faded, still stood over him")
	_boxes.resize(1)  # (the wall and hatch gone; the stairs stay)
	_frames(tags, 4, enemy, true, 60)
	_check(_drawn(pivot) and _over(pivot, enemy), "the wall gone: drawn again")
	tags.forget(4)

	world.queue_free()
	print("hologram_far_spot_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
