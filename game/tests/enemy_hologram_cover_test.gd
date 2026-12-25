# Admin report 286 (a queued battle on Geonosis, first person): "seems like
# sometimes enemies dont have their holograms over their heads when they
# should. just sometimes". An enemy clone a little right of the crosshair,
# in plain view, had no insignia while an ally at the same distance had his.
#
# An enemy's insignia fades away while the map stands between the camera and
# it (TeamTags' rays), and once faded out its pivot was hidden. OverheadStack
# lays out only what's visible, so the hidden insignia stayed where the enemy
# went behind cover, and every ray after was sent to that spot, still behind
# the cover: the enemy walked out into the open and his insignia never came
# back, till the camera saw that old spot (or, out of view, never). A
# friend's never fades below BLOCKED_FRIEND_ALPHA, so it was enemies only.
# Checks:
#  - an enemy behind a wall: faded out (the rule), stood over him all the same;
#  - he walks out into the open: shown again over him;
#  - behind the wall again, the camera turned away, he walks out, the camera
#    turns back: shown again;
#  - a friend behind the wall: greyed, never hidden;
#  - a faded insignia takes no room in the stack: a name over it sits on the head.
#   godot --headless --path game --script res://tests/enemy_hologram_cover_test.gd
extends SceneTree

const OverheadStack = preload("res://rendering/overhead_stack.gd")
const TeamTags = preload("res://rendering/team_tags.gd")
const PerfSwitches = preload("res://rendering/perf_switches.gd")

const HEAD_REST := 1.6
const PERSON_TOP := 1.8
# A wall across the view 10 m ahead, 6 m wide and 10 m tall.
const WALL_Z := -10.0
const WALL_HALF := 3.0
const WALL_TOP := 10.0

var _failed := 0
var _camera: Camera3D
var _wall := func(from: Vector3, to: Vector3) -> float:
	if (from.z - WALL_Z) * (to.z - WALL_Z) >= 0.0:
		return -1.0
	var t := (from.z - WALL_Z) / (from.z - to.z)
	var hit := from.lerp(to, t)
	return t if absf(hit.x) <= WALL_HALF and hit.y <= WALL_TOP else -1.0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


func _process(_delta: float) -> bool:
	quit(1)  # (unless _run gets to its end: a script error stops it short)
	_run()
	return true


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


# `frames` frames as a match runs them: shown each frame (battle_ui's
# show_team_tag for every soldier), the tags updated, the stacks laid out.
func _frames(tags: TeamTags, id: int, body: Node3D, friend: bool, frames: int) -> void:
	for i in frames:
		tags.show(id, body, "quest", friend, true, 2.25)
		tags.set_vitals(id, 1.0, 1.0)
		tags.update(_camera, 0.016, _wall)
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
	_camera.position = Vector3(0, 1.7, 0)
	_camera.rotation = Vector3.ZERO  # looking down -z
	var tags := TeamTags.new("res://imported_assets", {"images": {"quest": "gen:quest"}})
	_check(tags.available(), "a symbol to show (gen:quest)")

	# --- an enemy goes behind the wall, then walks out into the open -------
	var enemy := _body(world, Vector3(10, 0, -20))  # (in the open, right of the wall)
	_frames(tags, 1, enemy, false, 5)
	var pivot := enemy.get_node("team_tag") as Node3D
	_check(_drawn(pivot) and _over(pivot, enemy), "an enemy in the open: drawn over him (%s)" % pivot.global_position)
	enemy.position = Vector3(0, 0, -20)  # (behind the wall)
	_frames(tags, 1, enemy, false, 60)
	_check(not pivot.is_visible_in_tree(), "behind the wall: faded away (the rule: an enemy's isn't seen through the map)")
	_check(_over(pivot, enemy), "faded, still stood over him (%s)" % pivot.global_position)
	enemy.position = Vector3(10, 0, -20)  # (out into the open again)
	_frames(tags, 1, enemy, false, 60)
	_check(_drawn(pivot) and _over(pivot, enemy),
			"walked out into the open: drawn over him again (at %s, visible %s)" % [pivot.global_position, pivot.is_visible_in_tree()])

	# --- behind the wall, the camera turned away, he comes out ------------
	enemy.position = Vector3(0, 0, -20)
	_frames(tags, 1, enemy, false, 60)
	_check(not pivot.is_visible_in_tree(), "behind the wall again: faded away")
	_camera.rotation = Vector3(0, PI, 0)  # (looking behind us)
	_frames(tags, 1, enemy, false, 10)
	enemy.position = Vector3(-10, 0, -25)  # (out the wall's other side while we looked away)
	_frames(tags, 1, enemy, false, 30)
	_camera.rotation = Vector3.ZERO
	_frames(tags, 1, enemy, false, 60)
	_check(_drawn(pivot) and _over(pivot, enemy),
			"out while the camera looked away, turned back: drawn over him (at %s)" % pivot.global_position)
	tags.forget(1)

	# --- a friend behind the wall: greyed, never hidden ---------------------
	var friend := _body(world, Vector3(0, 0, -20))
	_frames(tags, 2, friend, true, 60)
	var friend_pivot := friend.get_node("team_tag") as Node3D
	_check(_drawn(friend_pivot) and _over(friend_pivot, friend), "a friend behind the wall: still drawn (greyed)")
	tags.forget(2)

	# --- a faded insignia takes no room: a name over it sits on the head ----
	var named := _body(world, Vector3(10, 0, -20))
	var name_tag := Label3D.new()
	name_tag.text = "CT-1138"
	name_tag.fixed_size = true
	name_tag.pixel_size = 0.0005
	named.add_child(name_tag)
	OverheadStack.hold(named, name_tag, OverheadStack.SLOT_NAME, 2.6)
	_frames(tags, 3, named, false, 5)
	var over_shown := name_tag.global_position.y
	named.position = Vector3(0, 0, -20)
	_frames(tags, 3, named, false, 60)
	var named_pivot := named.get_node("team_tag") as Node3D
	var over_faded := name_tag.global_position.y
	_check(not named_pivot.is_visible_in_tree() and over_faded < over_shown - 0.1,
			"insignia faded: the name over it comes down onto the head (%.2f m, %.2f m with it shown)" % [over_faded, over_shown])
	_check(OverheadStack.stack_top(named) != null, "its stack's top kept (the name's)")
	tags.forget(3)
	OverheadStack.release(name_tag)

	world.queue_free()
	print("enemy_hologram_cover_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
