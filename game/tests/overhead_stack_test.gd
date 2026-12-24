# Bug report 232: at range a person's overhead holograms ran into each other
# (a quest giver's chevron swallowed by their hologram growing up into it),
# and close up they floated high over the head. Everything over a head now
# stands in one stack per body (OverheadStack): the lowest one's bottom just
# over the head (its bone as posed, plus its hair or hat), each further one's
# bottom on the top of the one under it. Checks, for a person (standing and
# crouched), a small creature and an eopie-tall one, at 2, 10, 50 and 150 m,
# from eye height and from above, and through a scope:
#  - their stack's screen rects (a giver's hologram from TeamTags, the hub's
#    chevrons from HubUI._place_marker, a GM's mark and a name from
#    GameSession) never overlap, bottom to top in slot order;
#  - the lowest one's bottom stands over the head's top on screen, by the
#    stack's small gap (no more, from eye height);
#  - with nothing drawn to measure (a place's spot), the stack stands at the
#    owners' height, as before, its holograms one over another;
#  - every hologram and chevron is no wider than TeamTags.CROWD_WIDTH: as big
#    as ever close up, shrinking at range, so in a crowd 1.5 m apart (two
#    vendors, a bandit pack of five) none meets its neighbour's at 10, 25,
#    50 or 150 m;
#  - but the tracked quest's target's chevrons (uncapped) keep their size on
#    screen at range, still stacked on its hologram; so do specialists'
#    marks (FieldEffects: spotted, tracked, a bounty), and a match's
#    insignia over soldiers (no cap) grow to TeamTags.MAX_SIZE as before, as
#    do a city battle's badges (a bandit's beside them stays capped).
#   godot --headless --path game --script res://tests/overhead_stack_test.gd
extends SceneTree

const OverheadStack = preload("res://rendering/overhead_stack.gd")
const TeamTags = preload("res://rendering/team_tags.gd")
const HubUI = preload("res://scenes/hub_ui.gd")
const GameSession = preload("res://scenes/game_session.gd")
const FieldEffects = preload("res://rendering/field_effects.gd")

const FOV := 65.0
const SCOPED_FOV := 9.1
const DISTANCES := [2.0, 10.0, 50.0, 150.0]
const HEAD_REST := 1.6  # m: the person's head bone at rest
const PERSON_TOP := 1.8  # m: their drawn top (0.2 m of head over the bone)

var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


static func _texture(w: int, h: int) -> Texture2D:
	return ImageTexture.create_from_image(Image.create(w, h, false, Image.FORMAT_RGBA8))


static func _box(parent: Node3D, tall: float) -> MeshInstance3D:
	var mesh := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = Vector3(0.5, tall, 0.4)
	mesh.mesh = box
	mesh.position = Vector3(0, tall * 0.5, 0)
	parent.add_child(mesh)
	return mesh


func _process(_delta: float) -> bool:
	quit(1)  # (unless _run gets to its end: a script error stops it short)
	_run()
	return true


# A body: "person" (a skeleton with a head bone, its mesh 1.8 m), or a box
# `tall` m (a creature: no head to follow).
func _body(world: Node3D, kind: String, tall: float) -> Node3D:
	var body := Node3D.new()
	body.name = kind
	world.add_child(body)
	if kind == "person":
		var skeleton := Skeleton3D.new()
		body.add_child(skeleton)
		skeleton.add_bone("root")
		skeleton.add_bone("Head")
		skeleton.set_bone_parent(1, 0)
		skeleton.set_bone_rest(1, Transform3D(Basis(), Vector3(0, HEAD_REST, 0)))
		skeleton.reset_bone_poses()
		_box(skeleton, PERSON_TOP)
	else:
		_box(body, tall)
	return body


# `item`'s left and right on screen (pixels): a hologram's drawn meshes, a
# fixed-size billboard sprite's from its pixels.
func _x_span(camera: Camera3D, item: Node3D) -> Vector2:
	if item is Sprite3D:
		var sprite := item as Sprite3D
		var view := camera.get_viewport().get_visible_rect().size
		var focal := view.y / (2.0 * tan(deg_to_rad(camera.fov) * 0.5))
		var half := sprite.pixel_size * sprite.texture.get_width() * focal * 0.5
		var mid := camera.unproject_position(sprite.global_position).x
		return Vector2(mid - half, mid + half)
	var lo := INF
	var hi := -INF
	for node: Node in item.find_children("*", "MeshInstance3D", true, false):
		var box := (node as MeshInstance3D).global_transform * (node as MeshInstance3D).get_aabb()
		for i in 8:
			var x := camera.unproject_position(box.get_endpoint(i)).x
			lo = minf(lo, x)
			hi = maxf(hi, x)
	return Vector2(lo, hi)


# `item`'s rect on screen, its top and bottom (pixels, y down): a hologram's
# drawn meshes projected, a fixed-size billboard's from its pixels.
func _screen_span(camera: Camera3D, item: Node3D) -> Vector2:
	var view := camera.get_viewport().get_visible_rect().size
	var focal := view.y / (2.0 * tan(deg_to_rad(camera.fov) * 0.5))
	if item is Sprite3D or item is Label3D:
		var pixels := 0.0
		var lower := 0.0
		var per_pixel := float(item.get("pixel_size")) * focal
		var offset: Vector2 = item.get("offset")
		if item is Sprite3D:
			pixels = float((item as Sprite3D).texture.get_height())
			lower = offset.y - pixels * 0.5
		else:
			var label := item as Label3D
			var font: Font = label.font if label.font != null else ThemeDB.fallback_font
			pixels = font.get_height(label.font_size) + label.outline_size
			lower = offset.y - (0.0 if label.vertical_alignment == VERTICAL_ALIGNMENT_BOTTOM else pixels * 0.5)
		var at := camera.unproject_position(item.global_position)
		return Vector2(at.y - (lower + pixels) * per_pixel, at.y - lower * per_pixel)
	var top := INF
	var bottom := -INF
	for node: Node in item.find_children("*", "MeshInstance3D", true, false):
		var mesh := node as MeshInstance3D
		if not mesh.is_visible_in_tree():
			continue
		var box := mesh.global_transform * mesh.get_aabb()
		for i in 8:
			var y := camera.unproject_position(box.get_endpoint(i)).y
			top = minf(top, y)
			bottom = maxf(bottom, y)
	return Vector2(top, bottom)


func _run() -> void:
	var world := Node3D.new()
	root.add_child(world)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.current = true
	camera.fov = FOV
	camera.far = 4000.0
	camera.set_meta(TeamTags.UNZOOMED_FOV, FOV)
	var view := camera.get_viewport().get_visible_rect().size
	var no_rays := func(_from: Vector3, _to: Vector3) -> float: return -1.0
	var tags := TeamTags.new("res://imported_assets", {"images": {"quest": "gen:quest", "chest": "gen:chest"}})
	_check(tags.available(), "the place symbols are made (gen:quest, gen:chest)")
	var ui: Node = HubUI.new()  # (kept out of the tree, as scoped_marker_size_test keeps it)
	ui._world_root = world
	ui._marker_camera = camera
	var session := GameSession.new()
	session._camera = camera
	var full := _texture(64, 64)    # the objective icon's chevrons (a quest giver's)
	var single := _texture(48, 22)  # one of them (a creature's)

	var cases := [["person", 0.0, false], ["person", 0.0, true], ["creature", 0.6, false], ["creature", 5.7, false]]
	var id := 0
	for c: Array in cases:
		var kind := str(c[0])
		var crouched := bool(c[2])
		for distance: float in DISTANCES:
			for view_from: String in ["eye height", "above", "a scope"]:
				if view_from == "a scope" and distance < 100.0:
					continue
				id += 1
				var body := _body(world, kind, float(c[1]))
				body.position = Vector3(0.0, 0.0, -distance)
				var head_top := PERSON_TOP if kind == "person" else float(c[1])
				if crouched:
					var skeleton := body.get_child(0) as Skeleton3D
					skeleton.set_bone_pose_position(1, Vector3(0, 1.1, 0))
					head_top = 1.1 + (PERSON_TOP - HEAD_REST)
				var top := body.position + Vector3.UP * head_top
				camera.fov = SCOPED_FOV if view_from == "a scope" else FOV
				var eye := Vector3(0.0, 1.7, 0.0) if view_from != "above" else Vector3(0.0, 1.7 + distance * 0.7, 0.0)
				camera.position = eye
				camera.look_at(top, Vector3.UP)
				# Everything a quest giver who's a GM and a player can wear: their
				# hologram (a place's size), the quest's chevrons, the GM's mark and
				# their name; a creature its hologram and its chevron.
				var character := {"model": body, "eye_height": 1.6}
				var items: Array = []
				for frame in 3:
					tags.show(id, body, "quest", true, true, 2.6, Color(1.0, 0.8, 0.35), 2.5, 0, Color(0, 0, 0, 0),
							TeamTags.CROWD_WIDTH)
					tags.update(camera, 0.016, no_rays)
					if kind == "person":
						# (Crouched: the tracked quest's target's, uncapped; else capped.)
						ui._place_marker("n%d" % id, full, 0.0012, HubUI.GIVER_COLOR, body.position + Vector3.UP * 3.45,
								false, body, 0.0 if crouched else TeamTags.CROWD_WIDTH)
						session._gm_tag(character, true, 2.7)
						session._set_name_tag(character, true, "Rewhymo", Color.WHITE, 1.0, 2.25)
					else:
						ui._place_marker("m%d" % id, single, 0.0012, HubUI.RED_CHEVRON, body.position + Vector3.UP * 2.0,
								true, body)
					OverheadStack.layout_all()
				items.append(body.get_node("team_tag"))
				items.append(ui._marker_nodes["n%d" % id if kind == "person" else "m%d" % id])
				if kind == "person":
					items.append(character["gm_tag"])
					items.append(character["tag"])
				var what := "%s%s %.0f m off, from %s" % [kind if kind == "person" else "%.1f m creature" % float(c[1]),
						" (crouched)" if crouched else "", distance, view_from]
				var spans: Array = []
				for item: Node3D in items:
					spans.append(_screen_span(camera, item))
				var clear := true
				for i in range(1, spans.size()):
					# (y down: the one over it ends above where the one under it starts)
					clear = clear and (spans[i] as Vector2).y <= (spans[i - 1] as Vector2).x + 1.0
				_check(clear, "%s: none overlap (%s)" % [what, str(spans)])
				var head_y := camera.unproject_position(top).y
				var depth := -(camera.global_transform.affine_inverse() * top).z
				var gap := maxf(OverheadStack.GAP_MIN / OverheadStack.view_span(camera, depth), OverheadStack.GAP_SCREEN) * view.y
				var over := head_y - (spans[0] as Vector2).y
				# (A hologram sways about its upright: close up the stack leaves room
				# for its near edge, a little more than its middle's height.)
				var most := gap + 1.5 + 0.15 * ((spans[0] as Vector2).y - (spans[0] as Vector2).x)
				if absf(camera.global_basis.z.y) > 0.1:
					# (And it stands upright: looked down or up at, its bottom shows
					# a little higher than the layout's along the view's up.)
					most += 0.5 * ((spans[0] as Vector2).y - (spans[0] as Vector2).x)
				_check(over >= gap - 1.5 and over <= most,
						"%s: the lowest's bottom %.1f px over the head (its gap %.1f px)" % [what, over, gap])
				OverheadStack.release(ui._marker_nodes.get("n%d" % id if kind == "person" else "m%d" % id))
				tags.forget(id)
				body.free()
				character.clear()

	# Crowds 1.5 m apart, at range: two vendors (a place's 2.5x holograms and a
	# quest's chevrons over them) and a bandit pack of five (a soldier's
	# holograms and a chevron each). Nothing over one runs into its
	# neighbour's: all no wider than TeamTags.CROWD_WIDTH, shrinking at range;
	# close up as big as ever. Each one's own stack still never overlaps.
	camera.fov = FOV
	var groups := [["vendors", 2, HubUI.PLACE_HOLO_SCALE, full, 0.0012], ["bandits", 5, 1.0, single, 0.0012]]
	for group: Array in groups:
		var count := int(group[1])
		var scale := float(group[2])
		var mark: Texture2D = group[3]
		for distance: float in [10.0, 25.0, 50.0, 150.0]:
			var bodies: Array = []
			for i in count:
				var who := _body(world, "person", 0.0) if str(group[0]) == "vendors" else _body(world, "creature", 1.8)
				who.position = Vector3((i - (count - 1) * 0.5) * 1.5, 0.0, -distance)
				bodies.append(who)
			camera.position = Vector3(0, 1.7, 0)
			camera.look_at(Vector3(0, PERSON_TOP, -distance), Vector3.UP)
			for frame in 3:
				for i in count:
					tags.show(8000 + i, bodies[i], "chest", true, true, 2.6, Color(0.35, 0.92, 0.55), scale, 0,
							Color(0, 0, 0, 0), TeamTags.CROWD_WIDTH)
				tags.update(camera, 0.016, no_rays)
				for i in count:
					ui._place_marker("crowd%d" % i, mark, float(group[4]), HubUI.RED_CHEVRON,
							(bodies[i] as Node3D).position + Vector3.UP * 2.6, true, bodies[i])
				OverheadStack.layout_all()
			var holo_x: Array = []
			var mark_x: Array = []
			var stacked := true
			var widest := 0.0
			for i in count:
				var pivot := (bodies[i] as Node3D).get_node("team_tag") as Node3D
				var marker: Sprite3D = ui._marker_nodes["crowd%d" % i]
				holo_x.append(_x_span(camera, pivot))
				mark_x.append(_x_span(camera, marker))
				# (Its own stack: the chevron over the hologram.)
				stacked = stacked and _screen_span(camera, marker).y <= _screen_span(camera, pivot).x + 1.0
				var depth := -(camera.global_transform.affine_inverse() * marker.global_position).z
				widest = maxf(widest, maxf(pivot.global_basis.get_scale().x, marker.pixel_size * mark.get_width() * depth))
			var apart := true
			for i in range(1, count):
				apart = apart and (holo_x[i - 1] as Vector2).y <= (holo_x[i] as Vector2).x \
						and (mark_x[i - 1] as Vector2).y <= (mark_x[i] as Vector2).x
			var what := "%d %s 1.5 m apart, %.0f m off" % [count, group[0], distance]
			_check(widest <= TeamTags.CROWD_WIDTH + 0.02, "%s: none wider than %.1f m (%.2f)" % [what, TeamTags.CROWD_WIDTH, widest])
			_check(apart, "%s: no hologram or chevron meets its neighbour's (%s; %s)" % [what, str(holo_x), str(mark_x)])
			_check(stacked, "%s: each one's chevron over its hologram" % what)
			if distance <= 10.0:
				var near := ((bodies[0] as Node3D).get_node("team_tag") as Node3D).global_basis.get_scale().x
				_check(absf(near - TeamTags.MIN_SIZE * scale) < 0.02, "%s: close up its hologram as big as ever (%.2f m)" % [what, near])
			for i in count:
				OverheadStack.release(ui._marker_nodes["crowd%d" % i])
				tags.forget(8000 + i)
				(bodies[i] as Node3D).free()

	# The tracked quest's target's chevrons (max_width 0) keep their size on
	# screen at range, in their stack, while every other shrinks.
	for distance: float in [10.0, 50.0, 150.0]:
		var target := _body(world, "person", 0.0)
		var other := _body(world, "person", 0.0)
		target.position = Vector3(-3.0, 0.0, -distance)
		other.position = Vector3(3.0, 0.0, -distance)
		camera.position = Vector3(0, 1.7, 0)
		camera.look_at(Vector3(0, PERSON_TOP, -distance), Vector3.UP)
		for frame in 3:
			tags.show(8101, target, "quest", true, true, 2.6, Color(1.0, 0.8, 0.35), HubUI.PLACE_HOLO_SCALE, 0,
					Color(0, 0, 0, 0), TeamTags.CROWD_WIDTH)
			tags.update(camera, 0.016, no_rays)
			ui._place_marker("tracked", full, 0.0012, HubUI.GIVER_COLOR, target.position + Vector3.UP * 3.45, false,
					target, 0.0)
			ui._place_marker("untracked", full, 0.0012, HubUI.GIVER_COLOR, other.position + Vector3.UP * 3.45, false,
					other)
			OverheadStack.layout_all()
		var focal := view.y / (2.0 * tan(deg_to_rad(camera.fov) * 0.5))
		var fixed_px := 0.0012 * full.get_height() * focal
		var tracked_px := _screen_span(camera, ui._marker_nodes["tracked"])
		var untracked_px := _screen_span(camera, ui._marker_nodes["untracked"])
		_check(absf((tracked_px.y - tracked_px.x) - fixed_px) < 0.5,
				"the tracked quest's target %.0f m off: its chevrons as big on screen as ever (%.1f px of %.1f)"
				% [distance, tracked_px.y - tracked_px.x, fixed_px])
		var shrunk := minf(fixed_px, TeamTags.CROWD_WIDTH / (full.get_width() * 0.0012 * distance) * fixed_px)
		_check(absf((untracked_px.y - untracked_px.x) - shrunk) < 0.06 * fixed_px,
				"another quest's %.0f m off: shrunk to %.1f px (%.1f)" % [distance, shrunk, untracked_px.y - untracked_px.x])
		_check(tracked_px.y <= _screen_span(camera, target.get_node("team_tag")).x + 1.0,
				"the tracked target's chevrons still stand on their hologram, %.0f m off" % distance)
		OverheadStack.release(ui._marker_nodes["tracked"])
		OverheadStack.release(ui._marker_nodes["untracked"])
		tags.forget(8101)
		target.free()
		other.free()

	# Kept as they were (the owner's call): a specialist's mark over someone
	# keeps its size on screen at range, on their hologram in their stack;
	# a match's insignia over a soldier (TeamTags' default: no cap) grows to
	# MAX_SIZE as before.
	# So is a city battle's (an open-world match's) badge over a participant
	# or a PvP-flagged player (HubUI.show_combat_hologram, crowd false); a
	# bandit's beside them (crowd, the default) stays no wider than
	# CROWD_WIDTH.
	var field := FieldEffects.new(world)
	field.chevron = single
	ui._holograms = tags
	ui._holograms_looked = true
	var drawn: Array = [null]  # (entity 77's body: a lambda keeps its captures' values, an array's contents not)
	OverheadStack.resolver = func(entity: int) -> Variant: return drawn[0] if entity == 77 else null
	for distance: float in [10.0, 78.0, 150.0]:
		var spotted_body := _body(world, "person", 0.0)
		drawn[0] = spotted_body
		spotted_body.position = Vector3(0.0, 0.0, -distance)
		var fighter := _body(world, "person", 0.0)
		fighter.position = Vector3(-1.5, 0.0, -distance)
		var bandit := _body(world, "person", 0.0)
		bandit.position = Vector3(1.5, 0.0, -distance)
		camera.position = Vector3(0, 1.7, 0)
		camera.look_at(Vector3(0, PERSON_TOP, -distance), Vector3.UP)
		for frame in 3:
			tags.show(8201, spotted_body, "chest", false, true, 2.25)
			ui.show_combat_hologram(8202, fighter, "chest", false, true, 2.25, Color(0.9, 0.3, 0.2), false)
			ui.show_combat_hologram(8203, bandit, "chest", false, true, 2.25)
			tags.update(camera, 0.016, no_rays)
			field.update({"marks": [{"entity": 77, "kind": 0}]}, {77: spotted_body.position}, 0, 0.016)
			OverheadStack.layout_all()
		var spotted: Sprite3D = field._marks.get(77)
		_check(spotted != null and is_equal_approx(spotted.pixel_size, FieldEffects.MARK_PIXEL_SIZE),
				"a spotted enemy's mark %.0f m off: its size on screen as ever (pixel size %s)" % [distance,
				spotted.pixel_size if spotted != null else -1.0])
		var badge := spotted_body.get_node("team_tag") as Node3D
		_check(spotted != null and _screen_span(camera, spotted).y <= _screen_span(camera, badge).x + 1.0,
				"...on their insignia, in their stack, %.0f m off" % distance)
		var want := clampf(badge.global_position.distance_to(camera.global_position) * TeamTags.SIZE_PER_METER,
				TeamTags.MIN_SIZE, TeamTags.MAX_SIZE)
		_check(absf(badge.global_basis.get_scale().x - want) < 0.03,
				"a match's insignia %.0f m off: %.2f m wide, as before (%.2f)" % [distance, want, badge.global_basis.get_scale().x])
		var fighter_badge := fighter.get_node("team_tag") as Node3D
		var fighter_want := clampf(fighter_badge.global_position.distance_to(camera.global_position) * TeamTags.SIZE_PER_METER,
				TeamTags.MIN_SIZE, TeamTags.MAX_SIZE)
		_check(absf(fighter_badge.global_basis.get_scale().x - fighter_want) < 0.03,
				"a city battle's badge %.0f m off: %.2f m wide, as a match's (%.2f)" % [distance, fighter_want,
				fighter_badge.global_basis.get_scale().x])
		var bandit_badge := bandit.get_node("team_tag") as Node3D
		_check(bandit_badge.global_basis.get_scale().x <= TeamTags.CROWD_WIDTH + 0.01,
				"a bandit's badge %.0f m off: no wider than %.1f m (%.2f)" % [distance, TeamTags.CROWD_WIDTH,
				bandit_badge.global_basis.get_scale().x])
		tags.forget(8201)
		tags.forget(8202)
		tags.forget(8203)
		drawn[0] = null
		spotted_body.free()
		fighter.free()
		bandit.free()
	field.update({}, {}, 0, 0.016)
	OverheadStack.resolver = Callable()

	# A place's spot with nothing drawn there: its holograms at the owners'
	# height, one over another (a trainer's star under their quest mark).
	camera.fov = FOV
	camera.position = Vector3(0, 1.7, 0)
	camera.rotation = Vector3.ZERO
	var spot := Node3D.new()
	world.add_child(spot)
	spot.position = Vector3(0, 0, -20)
	var second := Node3D.new()
	world.add_child(second)
	second.position = Vector3(0.4, 0, -20)
	OverheadStack.set_body(second, spot)
	for frame in 3:
		tags.show(9001, spot, "chest", true, true, 2.6, Color(0.35, 0.92, 0.55), 2.5, 0)
		tags.show(9002, second, "quest", true, true, 2.6, Color(1.0, 0.8, 0.35), 2.5, 1)
		tags.update(camera, 0.016, no_rays)
		OverheadStack.layout_all()
	var lower := spot.get_node("team_tag") as Node3D
	var upper := second.get_node("team_tag") as Node3D
	var lower_tall := OverheadStack.item_height(lower, 20.0)  # (as the layout stood it, 20 m in front)
	_check(absf(lower.global_position.y - lower_tall * 0.5 - 2.6) < 0.01,
			"nothing drawn there: the lowest's bottom at the owner's 2.6 m (%.3f)" % (lower.global_position.y - lower_tall * 0.5))
	var lower_span := _screen_span(camera, lower)
	var upper_span := _screen_span(camera, upper)
	_check(upper_span.y <= lower_span.x + 0.5 and upper_span.y > lower_span.x - 6.0,
			"the spot's second hologram just over the first (%s over %s)" % [upper_span, lower_span])
	tags.forget(9001)
	tags.forget(9002)

	ui.free()
	session.free()
	world.queue_free()
	print("overhead_stack_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
