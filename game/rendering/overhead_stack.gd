# Everything drawn over a person's, a creature's or a vehicle's head, as one
# stack per body (bug report 232). Its insignia or place hologram (TeamTags),
# an objective chevron (HubUI's markers, FieldEffects' marks), holo flair, a
# GM's mark and a player's name (GameSession) each say only what they are and
# which slot they take; one layout, after everyone has updated for the frame,
# stands the lowest one's BOTTOM a small gap over the top of the body (its
# head as it's posed: crouched, seated, an Ewok's or an eopie's) and each
# further one's bottom on the top of the one under it. Every item is sized
# by its own rule (a hologram by its distance, a fixed-size chevron or label
# by its depth), and the gaps by the same depth, so at any distance they
# never overlap and close up they sit just over the head.
#
# Before this each was placed on its own: a quest giver's chevron centred
# 3.45 m up while the giver's hologram grew up from 2.6 m into it at range,
# a bandit's chevron down inside its hologram, a GM's mark a fixed 0.45 m over
# a hologram up to 1.4 m tall, and every height a guess over the feet, high
# over most heads close up.
#
#   OverheadStack.hold(anchor, item, OverheadStack.SLOT_CHEVRON, fallback_top)
#   OverheadStack.set_body(anchor, body)   # the anchor stands for that body's stack
#   OverheadStack.body_of(entity_id)       # an entity's drawn body (resolver), or null
#   OverheadStack.layout_all()             # each frame, after every owner (its runner does it)
#
# `anchor` is the node the item belongs over: a body (a character's model, a
# vehicle), or a bare node standing in for one (a place's spot). Items on the
# same body share its stack, whoever owns them. A body with nothing drawn
# (a bare node, or a model not loaded yet) stands its stack at the lowest of
# its items' `fallback_top` (m over the anchor: each owner's old height), with
# no gap. An `upright` item (a vehicle's or starfighter's, TeamTags.
# show_upright) stacks straight up over its fallback however the camera
# rolls; the rest stack along the camera's up, so they never overlap on
# screen when it looks down on them either.
extends Node

const SELF_PATH := "res://rendering/overhead_stack.gd"

# Slots, bottom up (an item's slot: one of these, plus its place among
# several at one spot: a trainer's star under their quest mark).
const SLOT_INSIGNIA := 0    # a side's insignia, a place's or a giver's hologram (TeamTags)
const SLOT_CHEVRON := 100   # an objective's or a creature's chevron, a field mark
const SLOT_FLAIR := 150     # holo flair, "(cloaked)"
const SLOT_GM := 200        # a Game Master's mark
const SLOT_NAME := 300      # a player's (or an unmarked soldier's) name

# The gaps: under the lowest item, over the head, GAP_SCREEN of the view's
# height at the body's depth, but never under GAP_MIN (close up, a few cm of
# air over the hair); between items, GAP_SCREEN alone.
const GAP_SCREEN := 0.005
const GAP_MIN := 0.05  # m
# A body's top this near the camera's plane, or behind it, is laid out
# sized as if BEHIND_SIZED_AT m in front (or as far as it's behind): it
# isn't seen, but its stack still goes with it (_layout).
const BEHIND := 0.05            # m
const BEHIND_SIZED_AT := 1.0    # m

# A hologram (TeamTags' pivot, centred on its mesh) says how tall it's drawn
# this frame in this meta (m); fixed-size sprites and labels are measured.
const HEIGHT_META := &"overhead_height"
# Optional: raised this share of its own height off the item under it (a
# field mark's bob).
const LIFT_META := &"overhead_lift"
const CENTER_META := &"overhead_center"  # where the layout last stood its middle
const BODY_META := &"overhead_body"      # set_body's: the body an anchor stands for
const MEASURE_META := &"overhead_measure"
# On a hidden item: placed in its stack all the same, taking no room there
# (TeamTags' insignia faded out behind the map: its rays go where it is).
const PLACE_HIDDEN := &"overhead_place_hidden"

# The head's bone, by the skeletons' names for it (Galaxies', Battlefront's,
# the astromechs'). One whose head isn't near its top (a quadruped's) is
# measured by its drawn top alone.
const HEAD_BONES := ["Head", "head", "bone_head", "Bip01 Head", "Bip01_Head", "am_head"]
const HEAD_SHARE := 0.7  # the head's rest height at least this share of the top, to be followed
const MEASURE_MS := 2000  # a body's drawn top is measured again this often (worn pieces change)
const OVERLAY_LAYER := 2  # TeamTags.LAYER: what's drawn over the world isn't the body

# (id) -> Node3D or null: the drawn body of an entity (the game sets it).
static var resolver := Callable()
static var _items := {}   # item instance id -> [anchor instance id, slot, fallback_top, upright]
static var _tops := {}    # body instance id -> Vector3: over its stack, as last laid out
static var _runner: Node = null


func _init() -> void:
	process_priority = 1000  # after every owner's update this frame
	process_mode = Node.PROCESS_MODE_ALWAYS


func _process(_delta: float) -> void:
	layout_all()


# `item` goes in `anchor`'s stack (its body's) at `slot`; called again each
# time the owner updates it (cheap), or once. `fallback_top`: m over the
# anchor its stack stands at when nothing's drawn there to measure.
static func hold(anchor: Node3D, item: Node3D, slot: int, fallback_top: float, upright := false) -> void:
	if anchor == null or item == null:
		return
	_items[item.get_instance_id()] = [anchor.get_instance_id(), slot, fallback_top, upright]
	if _runner == null or not is_instance_valid(_runner):
		if anchor.is_inside_tree():
			_runner = (load(SELF_PATH) as GDScript).new()
			_runner.name = "OverheadStack"
			anchor.get_tree().root.add_child.call_deferred(_runner)


# Out of any stack (placed by its owner again).
static func release(item: Node3D) -> void:
	if item != null:
		_items.erase(item.get_instance_id())


static func holds(item: Node3D) -> bool:
	return item != null and _items.has(item.get_instance_id())


# `anchor`'s items go in `body`'s stack (null: its own again): a place's spot
# standing for the person keeping it.
static func set_body(anchor: Node3D, body: Node3D) -> void:
	if anchor == null:
		return
	if body == null or body == anchor:
		if anchor.has_meta(BODY_META):
			anchor.remove_meta(BODY_META)
	else:
		anchor.set_meta(BODY_META, body.get_instance_id())


# Entity `entity`'s drawn body (resolver's), null if none is drawn.
static func body_of(entity: int) -> Node3D:
	if not resolver.is_valid():
		return null
	var found: Variant = resolver.call(entity)
	return found as Node3D if is_instance_valid(found) and found is Node3D else null


# Over the top of `body`'s stack as last laid out (where a chat bubble
# points), or null if it has none.
static func stack_top(body: Node3D) -> Variant:
	return _tops.get(body.get_instance_id()) if body != null else null


# Where the layout last stood `item`'s middle, else `fallback`.
static func center_of(item: Node3D, fallback: Vector3) -> Vector3:
	if item == null or not holds(item) or not item.has_meta(CENTER_META):
		return fallback
	return item.get_meta(CENTER_META)


# The body an anchor's items stack on: the one set_body gave it, else itself.
static func _body(anchor: Node3D) -> Node3D:
	if anchor.has_meta(BODY_META):
		var body: Variant = instance_from_id(int(anchor.get_meta(BODY_META)))
		if is_instance_valid(body) and body is Node3D and (body as Node3D).is_inside_tree():
			return body
	return anchor


# Every stack, for each body's own camera. The runner calls it each frame
# after the owners have; a test may call it itself.
static func layout_all() -> void:
	var groups := {}  # body instance id -> [body, [entry, ...]]
	for id: int in _items.keys():
		var item: Variant = instance_from_id(id)
		var entry: Array = _items[id]
		var anchor: Variant = instance_from_id(int(entry[0]))
		if not (item is Node3D and is_instance_valid(item)) or not (anchor is Node3D and is_instance_valid(anchor)):
			_items.erase(id)
			continue
		if not (item as Node3D).is_inside_tree() or not (anchor as Node3D).is_inside_tree():
			continue
		var hidden := not (item as Node3D).is_visible_in_tree()
		if hidden and not (item as Node3D).has_meta(PLACE_HIDDEN):
			continue
		var body := _body(anchor)
		var key := body.get_instance_id()
		if not groups.has(key):
			groups[key] = [body, []]
		(groups[key][1] as Array).append([item, int(entry[1]), float(entry[2]), bool(entry[3]), hidden])
	_tops.clear()
	for key: int in groups:
		var body: Node3D = groups[key][0]
		var entries: Array = groups[key][1]
		entries.sort_custom(func(a: Array, b: Array) -> bool: return int(a[1]) < int(b[1]))
		var camera := body.get_viewport().get_camera_3d()
		if camera != null:
			_layout(body, entries, camera)


static func _layout(body: Node3D, entries: Array, camera: Camera3D) -> void:
	var upright := false
	var low := INF
	for e: Array in entries:
		upright = upright or bool(e[3])
		low = minf(low, float(e[2]))
	# Its top: the body's head (or drawn top), measured; an upright item's
	# vehicle and a bare anchor by their owners' heights.
	var measured: Variant = null if upright else top_of(body)
	var base := body.global_position + Vector3.UP * low
	if measured != null:
		base = measured
	var depth := _depth(camera, base)
	if depth <= BEHIND:
		# Behind the camera, so not seen: stood over its body all the same,
		# sized as if that far in front. Left where it was, a soldier's
		# insignia (hidden while they lay dead) came back on when they
		# respawned behind the camera and hung where they'd died, over no
		# one, with their new full health, till the camera turned to them
		# (admin report 276).
		depth = maxf(absf(depth), BEHIND_SIZED_AT)
	var dir := Vector3.UP if upright else camera.global_basis.y.normalized()
	var between := GAP_SCREEN * view_span(camera, depth)
	var cursor := maxf(GAP_MIN, between) if measured != null else 0.0
	var any_shown := false
	for e: Array in entries:
		var item: Node3D = e[0]
		var tall := item_height(item, depth)
		if bool(e[4]):  # (hidden, PLACE_HIDDEN: where it would stand, taking no room)
			_place(item, base + dir * cursor, dir, tall, depth)
			continue
		any_shown = true
		cursor += float(item.get_meta(LIFT_META, 0.0)) * tall
		_place(item, base + dir * cursor, dir, tall, depth)
		item.set_meta(CENTER_META, base + dir * (cursor + tall * 0.5))
		cursor += tall + between
	if any_shown:
		_tops[body.get_instance_id()] = base + dir * cursor


# How far in front of `camera` `point` is (its view space depth): what a
# fixed-size sprite or label is scaled by (an orthographic camera's half size).
static func _depth(camera: Camera3D, point: Vector3) -> float:
	if camera.projection == Camera3D.PROJECTION_ORTHOGONAL:
		return camera.size * 0.5
	return -(camera.global_transform.affine_inverse() * point).z


# The world's height (m) the camera's view spans at `depth`.
static func view_span(camera: Camera3D, depth: float) -> float:
	if camera.projection == Camera3D.PROJECTION_ORTHOGONAL:
		return camera.size
	return 2.0 * tan(deg_to_rad(camera.fov) * 0.5) * depth


# How tall (m) `item` is drawn at `depth`: a fixed-size sprite or label by
# its pixels and depth, a hologram as it says (HEIGHT_META).
static func item_height(item: Node3D, depth: float) -> float:
	if item is Sprite3D:
		var sprite := item as Sprite3D
		return _sprite_pixels(sprite) * sprite.pixel_size * (depth if sprite.fixed_size else 1.0)
	if item is Label3D:
		var label := item as Label3D
		return _label_pixels(label) * label.pixel_size * (depth if label.fixed_size else 1.0)
	# (A hologram turns about its upright, swaying either way of the camera:
	# close up, its near edge stands that much taller on screen. Room for it.)
	var tall := float(item.get_meta(HEIGHT_META, 0.0))
	return tall * depth / maxf(depth - tall * 0.5, depth * 0.5)


static func _sprite_pixels(sprite: Sprite3D) -> float:
	if sprite.region_enabled:
		return sprite.region_rect.size.y
	return float(sprite.texture.get_height()) if sprite.texture != null else 0.0


static func _label_pixels(label: Label3D) -> float:
	var font: Font = label.font if label.font != null else ThemeDB.fallback_font
	var lines := label.text.split("\n").size()
	var line := font.get_height(label.font_size) if font != null else float(label.font_size)
	return lines * line + (lines - 1) * label.line_spacing + label.outline_size


# Stands `item`'s bottom at `bottom` (`tall` m drawn, `dir` its up).
static func _place(item: Node3D, bottom: Vector3, dir: Vector3, tall: float, depth: float) -> void:
	if item is Sprite3D:
		var sprite := item as Sprite3D
		var per_pixel := sprite.pixel_size * (depth if sprite.fixed_size else 1.0)
		var pixels := _sprite_pixels(sprite)
		# (Its rect from its offset, in its pixels, +y up: centered, its middle there.)
		var lower := sprite.offset.y - (pixels * 0.5 if sprite.centered else 0.0)
		sprite.global_position = bottom - dir * (lower * per_pixel)
	elif item is Label3D:
		var label := item as Label3D
		var per_pixel := label.pixel_size * (depth if label.fixed_size else 1.0)
		var pixels := _label_pixels(label)
		# (Its text over its foot, under its head, or about its middle.)
		var lower := label.offset.y
		if label.vertical_alignment == VERTICAL_ALIGNMENT_TOP or label.vertical_alignment == VERTICAL_ALIGNMENT_FILL:
			lower -= pixels
		elif label.vertical_alignment != VERTICAL_ALIGNMENT_BOTTOM:
			lower -= pixels * 0.5
		label.global_position = bottom - dir * (lower * per_pixel)
	else:
		item.global_position = bottom + dir * (tall * 0.5)


# The top of `body` in the world (over its origin), or null if nothing's
# drawn there: its head bone as posed now (crouched, seated) plus how far
# its drawn top stands over that bone at rest (hair, a hat, a helmet), or,
# with no head near its top (a creature, a vehicle), its drawn top.
static func top_of(body: Node3D) -> Variant:
	var measure := _measured(body)
	if measure.is_empty():
		return null
	var origin := body.global_position
	var scale_y := body.global_basis.y.length()
	if measure.has("head"):
		var skeleton: Variant = instance_from_id(int(measure["skeleton"]))
		if skeleton is Skeleton3D and is_instance_valid(skeleton):
			var bones := skeleton as Skeleton3D
			var head := bones.global_transform * bones.get_bone_global_pose(int(measure["head"])).origin
			return Vector3(origin.x, head.y + float(measure["rise"]) * scale_y, origin.z)
	return Vector3(origin.x, origin.y + float(measure["top"]) * scale_y, origin.z)


# `body`'s measure (body space, unscaled): {top, and with a head near it,
# skeleton, head, rise}; {} with nothing drawn. Measured again every
# MEASURE_MS (its worn pieces and hair come and go).
static func _measured(body: Node3D) -> Dictionary:
	var now := Time.get_ticks_msec()
	var held: Variant = body.get_meta(MEASURE_META) if body.has_meta(MEASURE_META) else null  # (a null default errors)
	if held is Dictionary and now - int((held as Dictionary)["at"]) < MEASURE_MS:
		return (held as Dictionary)["measure"]
	var measure := measure_body(body)
	# (Spread out: not every body measured on the same frame.)
	body.set_meta(MEASURE_META, {"at": now - (body.get_instance_id() % 500), "measure": measure})
	return measure


static func measure_body(body: Node3D) -> Dictionary:
	var skeleton: Skeleton3D = null
	var head := -1
	for node: Node in body.find_children("*", "Skeleton3D", true, false):
		var bones := node as Skeleton3D
		for bone_name: String in HEAD_BONES:
			var found := bones.find_bone(bone_name)
			if found >= 0:
				skeleton = bones
				head = found
				break
		if skeleton != null:
			break
	var to_body := body.global_transform.affine_inverse()
	var top := -INF
	for node: Node in body.find_children("*", "MeshInstance3D", true, false):
		var mesh := node as MeshInstance3D
		if not _part_of_body(mesh, body, skeleton, head):
			continue
		top = maxf(top, ((to_body * mesh.global_transform) * mesh.get_aabb()).end.y)
	if top == -INF:
		return {}
	var out := {"top": top}
	if skeleton != null:
		var rest := (to_body * skeleton.global_transform * skeleton.get_bone_global_rest(head)).origin.y
		if rest >= top * HEAD_SHARE and rest <= top + 0.05:
			out["skeleton"] = skeleton.get_instance_id()
			out["head"] = head
			out["rise"] = clampf(top - rest, 0.0, maxf(0.0, top))
	return out


# Whether `mesh` is the body's own: drawn, not an overlay (its holograms),
# not under a node standing on its own (a hologram's pivot), not held in a
# hand (a rifle raised over the head; a helmet on the head counts).
static func _part_of_body(mesh: MeshInstance3D, body: Node3D, skeleton: Skeleton3D, head: int) -> bool:
	if mesh.mesh == null or mesh.layers == OVERLAY_LAYER \
			or mesh.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY:
		return false
	var node: Node = mesh
	while node != null and node != body:
		if node is Node3D and (not (node as Node3D).visible or (node as Node3D).top_level):
			return false
		if node is BoneAttachment3D:
			var held := node as BoneAttachment3D
			if skeleton == null or head < 0 or held.bone_name != skeleton.get_bone_name(head):
				return false
		node = node.get_parent()
	return true
