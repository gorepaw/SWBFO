# Faction holograms over soldiers' heads in a match, in place of their names:
# a small copy of the command post hologram's insignia (the map's own model,
# bf2tool export-map), glowing and flickering as the post's does, turned
# toward the camera and swaying a little either way, blue for your side and
# red for the enemy's. When the map stands between the camera and one (a few
# rays a frame, round-robin), your side's turn grey and faint and the enemy's
# fade away.
#
#   var tags := TeamTags.new(map_dir, hologram_spec)   # a post's "hologram" (objects.json)
#   tags.show(id, model, "empire", friend, alive)       # each frame, per soldier
#   tags.update(camera, delta, raycast)                 # raycast(from, to) -> fraction or < 0
#   tags.forget(id)                                     # gone
#   (one not shown again for STALE_UPDATES updates and STALE_TIME s is forgotten too)
#   tags.show_upright(id, ship, "cis", friend, alive, height, scale, max_size)  # a starfighter's
#   tags.set_vitals(id, health, shield)                  # 0..1 each (< 0: not shown), after show
#
# In the world they mark people and places by what they're for: a `tint`
# (a shop's green, a quest's yellow, crafting's purple) in place of friend
# and enemy, and a "side"'s symbol may be a flat image (a .png: a glowing
# quad, as Battlefront's command post icon; or "gen:<name>", one of
# PlaceSymbols'; or "splice:<left>|<right>", two models cut down the middle
# and joined, as the War Terminals' Republic-and-Empire insignia). They're
# drawn on render layer LAYER (pictures of the world from overhead leave
# them out).
#
# Where each stands is OverheadStack's (bug report 232): the lowest thing in
# the stack over its body's head, its bottom just over the head, with the
# body's chevron, GM mark and name over it. `height` is only where it stands
# over something with nothing drawn to measure (a place's spot, a vehicle's
# class top).
extends RefCounted

const PlaceSymbols = preload("res://rendering/place_symbols.gd")
const OverheadStack = preload("res://rendering/overhead_stack.gd")
const PerfSwitches = preload("res://rendering/perf_switches.gd")  # admin report 258's A/B

const HEIGHT := 2.25           # m over a soldier's feet (with nothing drawn to measure)
const SIZE_PER_METER := 0.018  # its width, per meter away, so it reads at range
const MIN_SIZE := 0.3          # m
const MAX_SIZE := 1.4
# m: the widest a hologram or chevron over someone or something in the open
# world is drawn (bug report 232, the owner's call: crowded neighbours'
# shrink at range rather than meet). Each keeps its size on screen only out
# to where it's this wide, then shrinks with distance, so those over people
# standing 1.5 m apart never touch. Callers ask for it (show's max_width,
# cap_marker_width); the owner kept out the tracked quest's target's
# chevrons, specialists' marks (spotted, tracked, a bounty), the side's
# insignia over a match's soldiers and over a city battle's (or PvP-flagged
# players'), vehicles' and starfighters', and the cloning facility's
# landmark.
const CROWD_WIDTH := 1.0
const RAYS_PER_FRAME := 8
# s between two looks at one icon (up to three rays each, most of a town's to
# icons hundreds of metres off): near, and past FAR_STEP_FROM. One not looked
# at for that long (just come into view, or new) is looked at straight away
# (admin report 258: icon_looks).
const LOOK_NEAR := 0.2
const LOOK_FAR := 0.5
const LOOKED := &"looked"  # a tag's: when it last was (_time)
const RAY_SCAN := 96           # icons a frame looked through at most for ones in view to send those rays to
const VIEW_MARGIN := 0.2       # radians past the view's corner an icon is still kept up (its own width, and a turn's)
const BLOCK_SLACK := 2.5       # m: a hit this near the icon is what it stands over, not in the way
const BLOCK_OVER := 1.2        # m over the icon the second line goes
const BODY_SLACK := 0.3        # m: a hit this near the middle of what it's over is that, not in the way
const STAND_OVER_SLACK := 1.0  # m a hidden tag may stray from over its body before it's stood there again
const FADE := 8.0              # per second, seen <-> blocked
const SWAY := 0.5              # radians either way it turns from facing the camera
const SWAY_RATE := 0.35        # turns a second
const BRIGHTNESS := 0.75
const FRIEND := Color(0.35, 0.6, 1.0)  # as the game's FRIEND_COLOR, ENEMY_COLOR (net_demo.gd)
const ENEMY := Color(1.0, 0.3, 0.25)
const BLOCKED_FRIEND := Color(0.6, 0.6, 0.62)
const BLOCKED_FRIEND_ALPHA := 0.3
# A spliced insignia's halves (the War Terminals' Republic-and-Empire): each
# in its own color, whatever the tint, so the terminals stand out.
const SPLICE_COLORS := {"SpliceLeft": FRIEND, "SpliceRight": ENEMY}
const LAYER := 2  # render layer (its bit) of what's drawn over the world for the player
# Vitals (set_vitals: PvP's): the insignia filled in its color from the
# bottom up to the health left, grey above; a crackling ring round it, as
# far round (clockwise from the top) as the shield left.
const DRAINED := Color(0.42, 0.42, 0.45)
const SHIELD_COLOR := Color(0.45, 0.85, 1.0)
const SHIELD_RING := 1.4  # its width, of the insignia's widest
const VITALS_SHADER := """
shader_type spatial;
render_mode unshaded, blend_add, cull_disabled, depth_test_disabled, shadows_disabled;
uniform vec4 color : source_color = vec4(1.0);
uniform vec4 drained : source_color = vec4(0.4, 0.4, 0.4, 1.0);
uniform sampler2D tex : source_color, hint_default_white;
uniform float fill_y = 100000.0;
uniform float edge = 0.03;
varying float world_y;
void vertex() {
	world_y = (MODEL_MATRIX * vec4(VERTEX, 1.0)).y;
}
void fragment() {
	vec4 t = texture(tex, UV);
	vec4 c = world_y <= fill_y ? color : drained;
	float line = 1.0 - smoothstep(0.0, edge, abs(world_y - fill_y));
	ALBEDO = t.rgb * c.rgb + line * color.rgb * 0.8;
	ALPHA = clamp(t.a * max(c.a, line * color.a), 0.0, 1.0);
}
"""
const SHIELD_SHADER := """
shader_type spatial;
render_mode unshaded, blend_add, cull_disabled, depth_test_disabled, shadows_disabled;
uniform vec4 color : source_color = vec4(0.45, 0.85, 1.0, 1.0);
uniform float fill = 1.0;
void fragment() {
	vec2 p = vec2(UV.x * 2.0 - 1.0, 1.0 - UV.y * 2.0);
	float r = length(p);
	float around = fract(atan(p.x, p.y) / TAU + 1.0);
	float band = smoothstep(0.80, 0.86, r) * (1.0 - smoothstep(0.92, 0.98, r));
	float shown = 1.0 - smoothstep(fill - 0.004, fill, around);
	float crackle = 0.65 + 0.35 * sin(TIME * 9.0 + around * 48.0) * sin(TIME * 5.3 - around * 29.0);
	ALBEDO = color.rgb;
	ALPHA = clamp(band * shown * crackle * color.a, 0.0, 1.0);
}
"""
static var _vitals_shader: Shader
static var _shield_shader: Shader
const UNZOOMED_FOV := &"unzoomed_fov"  # camera meta: its field of view (degrees) with no zoom


# How many times a scope magnifies the view: the tangents of the unzoomed
# field of view (degrees) and the one now; never under 1.
static func zoom_between(base_fov: float, fov: float) -> float:
	return maxf(1.0, tan(deg_to_rad(base_fov) * 0.5) / maxf(0.001, tan(deg_to_rad(fov) * 0.5)))


# The camera's zoom (the game puts its unzoomed field of view on it:
# UNZOOMED_FOV); 1 for none, or no camera. A fixed-size sprite or label
# (Sprite3D.fixed_size) is drawn the size it is at any distance but not at
# any field of view, so through a scope it comes out this many times larger:
# its pixel_size divided by this keeps it the size on screen it is unzoomed
# (bug report 184).
static func zoom_of(camera: Camera3D) -> float:
	if camera == null or not is_instance_valid(camera):
		return 1.0
	return zoom_between(float(camera.get_meta(UNZOOMED_FOV, camera.fov)), camera.fov)


# How tall a fixed-size sprite (Sprite3D.fixed_size) of `texture_height`
# pixels at `pixel_size` stands on a screen `view_height` pixels tall seen
# through a perspective camera of `fov` (vertical, degrees): Godot scales it
# by its depth alone, so this is the same at any distance.
static func fixed_size_screen_height(pixel_size: float, texture_height: float, fov: float, view_height: float) -> float:
	return pixel_size * texture_height * view_height / (2.0 * tan(deg_to_rad(fov) * 0.5))


# Zoomed in (scoped), a marker near the crosshair fades to MARKER_SCOPED_ALPHA,
# so it never stands over what's being aimed at: faded from MARKER_FADE_OUTER
# of the view's height from its middle in to MARKER_FADE_INNER.
const MARKER_SCOPED_ALPHA := 0.25
const MARKER_FADE_INNER := 0.07
const MARKER_FADE_OUTER := 0.16


# How much of a marker shows, zoomed in by `zoom`, with its middle at `point`
# on a screen `view` in size: all of it unzoomed or away from the crosshair,
# MARKER_SCOPED_ALPHA over it (eased in over the first doubling of the zoom).
static func scoped_alpha(point: Vector2, view: Vector2, zoom: float) -> float:
	if zoom <= 1.0:
		return 1.0
	var off := point.distance_to(view * 0.5) / maxf(1.0, view.y)
	var near := 1.0 - smoothstep(MARKER_FADE_INNER, MARKER_FADE_OUTER, off)
	return lerpf(1.0, MARKER_SCOPED_ALPHA, near * clampf(zoom - 1.0, 0.0, 1.0))


# A fixed-size marker sprite (one of Battlefront's objective chevrons over a
# creature, a person or a place; its texture set) fitted to `camera` this
# frame: its `pixel_size` (unzoomed) divided by the zoom, so a scope doesn't
# draw it eight times the size (bug report 184); `over_body` (it marks a body
# under it): its point at its position, not its middle, so it never covers
# them; `color`, faded near the crosshair while zoomed (scoped_alpha). `at`:
# where it stands in the world.
static func fit_marker(sprite: Sprite3D, camera: Camera3D, pixel_size: float, color: Color, at: Vector3,
		over_body: bool) -> void:
	var zoom := zoom_of(camera)
	var tall := float(sprite.texture.get_height()) if sprite.texture != null else 0.0
	sprite.pixel_size = pixel_size / zoom
	sprite.offset = Vector2(0.0, tall * 0.5) if over_body else Vector2.ZERO  # (in its pixels, +y up)
	var alpha := 1.0
	if zoom > 1.0 and camera.is_inside_tree() and not camera.is_position_behind(at):
		var view := camera.get_viewport().get_visible_rect().size
		var point := camera.unproject_position(at)
		if over_body:
			point.y -= fixed_size_screen_height(sprite.pixel_size, tall, camera.fov, view.y) * 0.5  # (its middle)
		alpha = scoped_alpha(point, view, zoom)
	sprite.modulate = Color(color, color.a * alpha)

# A marker sprite (fit_marker's, its pixel size set) no wider than
# `max_width` m in the world (0: no cap): a fixed-size sprite is drawn its
# pixels x pixel_size x its depth wide, so past the depth where it would be
# wider its pixel size comes down and it shrinks on screen with distance, as
# the holograms do past CROWD_WIDTH (bug report 232). Through a scope as
# unzoomed. Its depth is taken where it was last drawn.
static func cap_marker_width(sprite: Sprite3D, camera: Camera3D, max_width := CROWD_WIDTH) -> void:
	if max_width <= 0.0 or sprite.texture == null or camera == null or not is_instance_valid(camera) \
			or not camera.is_inside_tree() or not sprite.is_inside_tree():
		return
	var pixels := sprite.region_rect.size.x if sprite.region_enabled else float(sprite.texture.get_width())
	var depth := -(camera.global_transform.affine_inverse() * sprite.global_position).z
	if pixels > 0.0 and depth > 0.01:
		sprite.pixel_size = minf(sprite.pixel_size, max_width / (pixels * depth) / zoom_of(camera))

var _dir := ""
var _images := {}     # side -> its model's file
var _templates := {}  # side -> Node3D (or null: no model)
var _tags := {}       # id -> {pivot, materials, side, friend, alive, seen, blocked}
var _upright := {}    # id -> true: tags held straight up over what they're on (show_upright)
var _order: Array = []
var _next := 0
var _time := 0.0
# An icon in view past FAR_STEP_FROM is worked out (its color, flicker, size
# and turn) every FAR_STRIDE-th frame, staggered by its id, its fade by the
# time since: at that range it's MAX_SIZE wide, a dozen pixels, and only its
# flicker and sway are a few frames late (admin report 258: far_icons; a
# town's hundred all worked out every frame).
const FAR_STEP_FROM := 120.0  # m
const FAR_STRIDE := 4
const LAID := &"laid"  # a tag's: worked out in full since anything it's shown with changed (show, set_vitals)
var _frame := 0
var _last_zoom := 1.0
# A tag its owner stopped showing (show) without forgetting it: forgotten
# once it's missed STALE_UPDATES updates and STALE_TIME s, both (a place's
# are shown four times a second, everyone's else each frame; a long frame
# isn't a missed one). Before, one stood where it was last shown, as last
# shown, for as long as what it was on lasted (admin report 276's backstop).
const STALE_UPDATES := 3
const STALE_TIME := 1.0  # s
const SHOWN_FRAME := &"shown_frame"
const SHOWN_TIME := &"shown_time"
# m past which an icon isn't drawn (0: at any distance, a battlefield's): the
# world's, from where one is a pixel or so across.
var max_distance := 0.0


func _init(map_dir: String, spec: Dictionary) -> void:
	_dir = map_dir
	_images = spec.get("images", {})


func available() -> bool:
	return not _images.is_empty()


# A soldier's hologram, created the first time (side: "alliance", "empire",
# "republic" or "cis"; none for anything else), the lowest thing over its
# head (OverheadStack); `height` over its feet if nothing's drawn there.
# `stack`: how many others stand at the same spot under it (a trainer's
# star under their quest marker): it stands over them in the spot's stack.
# `outline` (alpha 0: none): a ring of that color round a flat symbol that
# has one (PlaceSymbols.outline), as too-easy work's grey quest mark wears.
# `max_width` (m; 0: none): drawn no wider than this in the world, so past
# where its distance would grow it wider it shrinks on screen (CROWD_WIDTH:
# the open world's people and places).
func show(id: int, model: Node3D, side: String, friend: bool, alive: bool, height := HEIGHT,
		tint := Color(0, 0, 0, 0), scale := 1.0, stack := 0, outline := Color(0, 0, 0, 0), max_width := 0.0) -> void:
	var tag: Dictionary = _tags.get(id, {})
	if tag.is_empty() or tag["side"] != side or not is_instance_valid(tag["pivot"]):
		forget(id)
		tag = _make(model, side, height)
		if tag.is_empty():
			return
		tag["seen"] = 1.0
		tag["blocked"] = false
		_tags[id] = tag
		_order.append(id)
	tag[SHOWN_FRAME] = _frame
	tag[SHOWN_TIME] = _time
	if tag.get("friend") != friend or tag.get("alive") != alive or tag.get("tint") != tint \
			or tag.get("scale") != scale or tag.get("outline") != outline or tag.get("max_width") != max_width:
		tag.erase(LAID)  # (worked out again at once, far or not: far_icons)
	tag["friend"] = friend
	tag["alive"] = alive
	tag["tint"] = tint
	tag["scale"] = scale
	tag["stack"] = stack
	tag["outline"] = outline
	tag["max_width"] = max_width
	if outline.a > 0.0 and not tag.has("ring"):
		tag["ring"] = _ring(tag)
	if not is_equal_approx(float(tag.get("height", -1.0)), height):
		tag["height"] = height  # (a cloning facility's comes down into its room)
		tag["blocked"] = false
		tag.erase(LOOKED)
	OverheadStack.hold(model, tag["pivot"], OverheadStack.SLOT_INSIGNIA + stack, height, _upright.has(id))


# A starfighter's (space battles): its bottom `height` straight up over it
# however it turns and rolls, and drawn up to `max_size` m across rather
# than a soldier's MAX_SIZE, as ships fight hundreds of meters apart. `tint`
# as show's (a city battle side's color; alpha 0: friend's or enemy's).
func show_upright(id: int, model: Node3D, side: String, friend: bool, alive: bool, height: float,
		scale := 1.0, max_size := MAX_SIZE, tint := Color(0, 0, 0, 0)) -> void:
	show(id, model, side, friend, alive, height, tint, scale)
	var tag: Dictionary = _tags.get(id, {})
	if tag.is_empty():
		return
	if tag.get("max_size") != max_size:
		tag.erase(LAID)
	tag["max_size"] = max_size
	if not _upright.has(id):
		_upright[id] = true
		OverheadStack.hold(model, tag["pivot"], OverheadStack.SLOT_INSIGNIA, height, true)


# A tag never greyed for what's in front of it (show first): a capital
# ship's system you aim at, inside its hull (bug report 79).
func see_through(id: int) -> void:
	var tag: Dictionary = _tags.get(id, {})
	if not tag.is_empty():
		tag["through"] = true
		tag["blocked"] = false


# A tag's vitals (show first): health and shield left, each 0..1; < 0 for
# none (health: filled whole; shield: no ring).
func set_vitals(id: int, health: float, shield: float) -> void:
	var tag: Dictionary = _tags.get(id, {})
	if tag.is_empty():
		return
	if not tag.has("vital_materials"):
		if health < 0.0 and shield < 0.0:
			return
		_add_vitals(tag)
	if tag.get("health") != health or tag.get("shield") != shield:
		tag.erase(LAID)
	tag["health"] = health
	tag["shield"] = shield


func _add_vitals(tag: Dictionary) -> void:
	if _vitals_shader == null:
		_vitals_shader = Shader.new()
		_vitals_shader.code = VITALS_SHADER
		_shield_shader = Shader.new()
		_shield_shader.code = SHIELD_SHADER
	var pivot: Node3D = tag["pivot"]
	var vital_materials: Array = []
	for mesh: MeshInstance3D in pivot.find_children("*", "MeshInstance3D", true, false):
		for surface in mesh.mesh.get_surface_count():
			var glow := mesh.get_surface_override_material(surface) as StandardMaterial3D
			if glow == null:
				continue
			var vital := ShaderMaterial.new()
			vital.shader = _vitals_shader
			vital.render_priority = 1
			if glow.albedo_texture != null:
				vital.set_shader_parameter("tex", glow.albedo_texture)
			mesh.set_surface_override_material(surface, vital)
			vital_materials.append(vital)
	tag["vital_materials"] = vital_materials
	var ring := MeshInstance3D.new()
	var quad := QuadMesh.new()
	var across := maxf(_width(tag), float(tag.get("tall", 1.0))) * SHIELD_RING
	quad.size = Vector2(across, across)
	ring.mesh = quad
	ring.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	ring.layers = LAYER
	var energy := ShaderMaterial.new()
	energy.shader = _shield_shader
	energy.render_priority = 1
	ring.material_override = energy
	ring.visible = false
	pivot.add_child(ring)
	tag["shield_ring"] = ring


# How clearly `id`'s icon is seen (1: in plain view; 0: the map stands
# between it and the camera, by the rays update sends): what a player's name
# tag over it fades by (bug report 202). 1 for one not shown.
func seen_of(id: int) -> float:
	var tag: Variant = _tags.get(id)
	return float((tag as Dictionary).get("seen", 1.0)) if tag != null else 1.0


func forget(id: int) -> void:
	_upright.erase(id)
	if not _tags.has(id):
		return
	# (Untyped: its soldier's model, and the tag with it, may be freed already,
	# and a freed node can't be assigned to a typed variable.)
	var pivot: Variant = _tags[id]["pivot"]
	if is_instance_valid(pivot):
		(pivot as Node).queue_free()
	_tags.erase(id)
	_order.erase(id)


func update(camera: Camera3D, delta: float, raycast: Callable) -> void:
	_time += delta
	_frame += 1
	# Tags on what's gone with a world (another planet's, a battle's), and
	# those their owners no longer show: forgotten.
	for id: int in _tags.keys():
		var tag: Dictionary = _tags[id]
		if not is_instance_valid(tag["pivot"]):
			_tags.erase(id)
			_order.erase(id)
			_upright.erase(id)
		elif _frame - int(tag.get(SHOWN_FRAME, _frame)) > STALE_UPDATES \
				and _time - float(tag.get(SHOWN_TIME, _time)) >= STALE_TIME:
			forget(id)
	if _order.is_empty():
		_next = 0
	var eye := camera.global_position
	# What the camera can't see isn't looked at: not out of its view (and a
	# margin: an icon has a width), nor too far to be a pixel (max_distance).
	# A planet's hundreds of icons stand in every direction, most of them
	# kilometers off in its other towns.
	var ahead := -camera.global_basis.z
	var view := camera.get_viewport().get_visible_rect().size if camera.is_inside_tree() else Vector2(16, 9)
	var aspect := view.x / maxf(1.0, view.y)
	var cos_view := cos(minf(PI, atan(tan(deg_to_rad(camera.fov) * 0.5) * sqrt(1.0 + aspect * aspect)) + VIEW_MARGIN))
	var far := max_distance * max_distance if max_distance > 0.0 else INF
	# A few rays a frame: is the map between the camera and the hologram?
	# (More a frame when there are many: a city's hundreds of icons each
	# looked at about twice a second.) Only for those in view.
	var rays := mini(maxi(RAYS_PER_FRAME, _order.size() / 30), _order.size())
	for i in mini(_order.size(), RAY_SCAN):
		if rays <= 0:
			break
		_next = (_next + 1) % _order.size()
		var id: int = _order[_next]
		var tag: Dictionary = _tags[id]
		var pivot: Node3D = tag["pivot"]
		if not pivot.is_inside_tree():
			continue
		var at := pivot.global_position
		var to := at - eye
		var distance_squared := to.length_squared()
		if distance_squared > far or (distance_squared > 1.0 and to.dot(ahead) < sqrt(distance_squared) * cos_view):
			continue
		if PerfSwitches.icon_looks and _time - float(tag.get(LOOKED, -INF)) \
				< (LOOK_FAR if distance_squared > FAR_STEP_FROM * FAR_STEP_FROM else LOOK_NEAR):
			continue
		tag[LOOKED] = _time
		# What it's over: a body's middle (half its height over the feet), a
		# vehicle's or starfighter's own middle.
		var anchor := pivot.get_parent() as Node3D
		var body := at if anchor == null else anchor.global_position \
				+ (Vector3.ZERO if _upright.has(id) else Vector3.UP * float(tag.get("height", HEIGHT)) * 0.5)
		tag["blocked"] = false if bool(tag.get("through", false)) else _blocked(raycast, eye, at, body)
		rays -= 1
	var flicker := 0.85 + 0.15 * sin(_time * 23.0) * sin(_time * 7.0)
	# Zoomed in (a scope narrows the view), drawn that much smaller in the
	# world, so they stay the size on screen they are zoomed out. The game
	# puts its unzoomed field of view on the camera (UNZOOMED_FOV).
	var zoom := zoom_of(camera)
	var far_step := FAR_STEP_FROM * FAR_STEP_FROM
	var steady_zoom := zoom == _last_zoom  # (a scope raised or lowered: every one sized again at once)
	_last_zoom = zoom
	for id: int in _tags:
		var tag: Dictionary = _tags[id]
		var pivot: Node3D = tag["pivot"]
		var parent := pivot.get_parent() as Node3D
		var shown := bool(tag["alive"]) and parent != null and parent.visible
		if not pivot.visible and parent != null and not pivot.has_meta(OverheadStack.PLACE_HIDDEN):
			_stand_over(tag, pivot, parent)
		var step := delta
		if PerfSwitches.far_icons and shown and pivot.visible and steady_zoom and tag.has(LAID):
			var off := pivot.global_position - eye
			var off_squared := off.length_squared()
			if off_squared > far_step and off_squared <= far and off.dot(ahead) >= sqrt(off_squared) * cos_view:
				var owed := float(tag.get("owed", 0.0)) + delta
				if posmod(_frame + id, FAR_STRIDE) != 0:
					tag["owed"] = owed
					continue  # (as it was)
				tag["owed"] = 0.0
				step = owed
		pivot.visible = shown
		if not pivot.visible:
			continue
		var from_eye := pivot.global_position - eye
		var away_squared := from_eye.length_squared()
		if away_squared > far:
			pivot.visible = false
			continue
		if away_squared > 1.0 and from_eye.dot(ahead) < sqrt(away_squared) * cos_view:
			continue  # out of view: as it was (it's looked at again the frame it comes in)
		tag["seen"] = move_toward(float(tag["seen"]), 0.0 if tag["blocked"] else 1.0, FADE * step)
		var seen := float(tag["seen"])
		var color: Color
		var alpha: float
		var tint: Color = tag.get("tint", Color(0, 0, 0, 0))
		if tint.a > 0.0:
			# A place's or person's own color: greyed and faint when hidden.
			color = tint.lerp(BLOCKED_FRIEND, 1.0 - seen)
			alpha = lerpf(BLOCKED_FRIEND_ALPHA, BRIGHTNESS, seen) * tint.a
		elif tag["friend"]:
			color = FRIEND.lerp(BLOCKED_FRIEND, 1.0 - seen)
			alpha = lerpf(BLOCKED_FRIEND_ALPHA, BRIGHTNESS, seen)
		else:
			color = ENEMY
			alpha = BRIGHTNESS * seen
		pivot.visible = alpha > 0.01
		# Faded out (an enemy's behind the map), still stood over its body by
		# OverheadStack, taking no room there: the rays go where they are.
		# Left where they went behind cover, they were sent there, still
		# blocked, and an enemy who walked out into the open never got his
		# back while that spot stayed in view (admin report 286).
		if pivot.visible == pivot.has_meta(OverheadStack.PLACE_HIDDEN):
			if pivot.visible:
				pivot.remove_meta(OverheadStack.PLACE_HIDDEN)
			else:
				pivot.set_meta(OverheadStack.PLACE_HIDDEN, true)
		var own_colors: Dictionary = tag.get("own_colors", {})
		for material: StandardMaterial3D in tag["materials"]:
			var shade := color
			if own_colors.has(material):
				shade = (own_colors[material] as Color).lerp(BLOCKED_FRIEND, 1.0 - seen)
			material.albedo_color = Color(shade, alpha * flicker)
		var ring: MeshInstance3D = tag.get("ring")
		if ring != null:
			var outline: Color = tag["outline"]
			ring.visible = outline.a > 0.0
			(ring.material_override as StandardMaterial3D).albedo_color = Color(outline.lerp(BLOCKED_FRIEND, 1.0 - seen),
					lerpf(BLOCKED_FRIEND_ALPHA, BRIGHTNESS, seen) * outline.a * flicker)
		# Facing the camera, swaying either way; sized by its distance.
		var at := pivot.global_position
		var to_camera := Vector2(eye.x - at.x, eye.z - at.z)
		var facing := atan2(to_camera.x, to_camera.y) + SWAY * sin(_time * SWAY_RATE * TAU + id)
		var size := clampf(at.distance_to(eye) * SIZE_PER_METER, MIN_SIZE, float(tag.get("max_size", MAX_SIZE))) \
				* float(tag.get("scale", 1.0))
		var widest := float(tag.get("max_width", 0.0))
		if widest > 0.0:
			size = minf(size, widest)
		size /= zoom
		pivot.global_basis = Basis(Vector3.UP, facing).scaled(Vector3.ONE * size / _width(tag))
		if tag.has("vital_materials"):
			var health := float(tag.get("health", -1.0))
			# Its middle at the pivot: the fill's line that far up its height.
			var half := float(tag.get("tall", 1.0)) * size / _width(tag) * 0.5
			var fill_y := 1e5 if health < 0.0 else at.y - half + 2.0 * half * clampf(health, 0.0, 1.0)
			for vital: ShaderMaterial in tag["vital_materials"]:
				vital.set_shader_parameter("color", Color(color, alpha * flicker))
				vital.set_shader_parameter("drained", Color(DRAINED, alpha * flicker * 0.7))
				vital.set_shader_parameter("fill_y", fill_y)
				vital.set_shader_parameter("edge", half * 0.06)
			var shield_ring: MeshInstance3D = tag["shield_ring"]
			var shield := float(tag.get("shield", -1.0))
			shield_ring.visible = shield > 0.0
			if shield_ring.visible:
				var energy := shield_ring.material_override as ShaderMaterial
				energy.set_shader_parameter("fill", clampf(shield, 0.0, 1.0))
				energy.set_shader_parameter("color", Color(SHIELD_COLOR.lerp(BLOCKED_FRIEND, 1.0 - seen), alpha))
		# How tall it's drawn (its shield's ring round it, if up), for
		# OverheadStack to stand it on its body's head, its bottom there.
		var drawn := float(tag.get("tall", 1.0)) * size / _width(tag)
		var ring_up: MeshInstance3D = tag.get("shield_ring")
		if ring_up != null and ring_up.visible:
			drawn = maxf(drawn, maxf(_width(tag), float(tag.get("tall", 1.0))) * SHIELD_RING * size / _width(tag))
		pivot.set_meta(OverheadStack.HEIGHT_META, drawn)
		tag[LAID] = true


# A hidden tag (dead, in a closed cab, too far, out of view while hidden) is
# laid out by no one (OverheadStack lays out what's drawn), so it stayed
# where it last stood, or where it was made: over a body not yet posed, at
# the world's middle (a gunner made aboard a gunship), or over someone
# kilometres off on a city battle's other capital ship. Past max_distance
# from the camera that spot hid it for good, however near its body came, and
# it was never laid out again (admin report 359: an enemy clone in plain
# view in a capital ship over Mos Eisley, 6 km from the world's middle, with
# no insignia). Hidden, it's stood over its body instead, where it's
# measured from, so it shows again the frame its body's in reach.
func _stand_over(tag: Dictionary, pivot: Node3D, parent: Node3D) -> void:
	if not pivot.is_inside_tree():
		return
	var spot := parent.global_position + Vector3.UP * float(tag.get("height", HEIGHT))
	if pivot.global_position.distance_squared_to(spot) > STAND_OVER_SLACK * STAND_OVER_SLACK:
		pivot.global_position = spot


# Whether something really stands between the camera and an icon. Far off,
# the line to it runs nearly level a couple of metres up and grazed every
# dune, step and awning edge on the way, so icons greyed with distance alone:
# now a hit within BLOCK_SLACK of the icon doesn't count (what it's over), and
# it's hidden only when a line to just over it is blocked too.
# And only when a line to the middle of what it's over (`body`) is blocked as
# well: one in a doorway, the lintel between the camera and the air over his
# head, his body in plain view and in the line of fire, lost his (admin
# report 359's live check: a Wookiee 34 m off, seen through a ship's door).
func _blocked(raycast: Callable, eye: Vector3, at: Vector3, body: Vector3) -> bool:
	var length := eye.distance_to(at)
	if length <= 0.01:
		return false
	var t := float(raycast.call(eye, at))
	if t < 0.0 or (1.0 - t) * length < BLOCK_SLACK:
		return false
	var to_body := eye.distance_to(body)
	if to_body > 0.01:
		var middle := float(raycast.call(eye, body))
		if middle < 0.0 or (1.0 - middle) * to_body < BODY_SLACK:
			return false
	var over := float(raycast.call(eye, at + Vector3.UP * BLOCK_OVER))
	return over >= 0.0 and (1.0 - over) * length >= BLOCK_SLACK


func _width(tag: Dictionary) -> float:
	return maxf(0.01, float(tag.get("width", 1.0)))


func _make(model: Node3D, side: String, height := HEIGHT) -> Dictionary:
	var template := _template(side)
	if template == null:
		return {}
	var pivot := Node3D.new()
	pivot.name = "team_tag"
	pivot.top_level = true  # turned and sized on its own, not with the soldier
	var image := template.duplicate() as Node3D
	image.visible = true
	pivot.add_child(image)
	model.add_child(pivot)
	# (Where it stands till OverheadStack's first layout.)
	pivot.position = (model.global_position if model.is_inside_tree() else model.position) + Vector3.UP * height
	var materials: Array = []
	var own_colors := {}  # material -> its half's color (a spliced insignia's), in place of the tint
	for mesh: MeshInstance3D in image.find_children("*", "MeshInstance3D", true, false):
		mesh.layers = LAYER
		var half := ""
		var up: Node = mesh
		while up != null and up != image:
			if SPLICE_COLORS.has(str(up.name)):
				half = str(up.name)
			up = up.get_parent()
		for surface in mesh.mesh.get_surface_count():
			var glow := (mesh.get_surface_override_material(surface) as StandardMaterial3D).duplicate() as StandardMaterial3D
			mesh.set_surface_override_material(surface, glow)
			materials.append(glow)
			if half != "":
				own_colors[glow] = SPLICE_COLORS[half]
	return {"pivot": pivot, "materials": materials, "own_colors": own_colors, "side": side,
			"width": template.get_meta("width", 1.0), "tall": template.get_meta("tall", 1.0)}


# A flat symbol's outline, over it (null: the symbol has none, or is a model).
func _ring(tag: Dictionary) -> MeshInstance3D:
	var image := str(_images.get(tag["side"], ""))
	if not image.begins_with("gen:"):
		return null
	var texture := PlaceSymbols.outline(image.substr(4))
	if texture == null:
		return null
	var root := _flat_template(texture)
	var ring := root.get_child(0) as MeshInstance3D
	root.remove_child(ring)
	root.free()  # (a template's root: not wanted)
	var glow := ring.get_surface_override_material(0) as StandardMaterial3D
	ring.set_surface_override_material(0, null)
	ring.material_override = glow
	ring.layers = LAYER
	(tag["pivot"] as Node3D).add_child(ring)
	return ring


# The side's insignia, loaded once: glowing, seen through anything (whether
# it's blocked is the rays' to say), centered on its pivot.
func _template(side: String) -> Node3D:
	if _templates.has(side):
		return _templates[side]
	_templates[side] = null
	if not _images.has(side):
		return null
	if str(_images[side]).begins_with("gen:"):
		_templates[side] = _flat_template(PlaceSymbols.texture(str(_images[side]).substr(4)))
		return _templates[side]
	if str(_images[side]).ends_with(".png"):
		var path := _dir.path_join(_images[side])
		_templates[side] = _flat_template(load(path) if ResourceLoader.exists(path) else null)
		return _templates[side]
	var scene: Node3D
	if str(_images[side]).begins_with("splice:"):
		var halves := str(_images[side]).substr(7).split("|")
		var left := _load_model(halves[0]) if halves.size() == 2 else null
		var right := _load_model(halves[1]) if halves.size() == 2 else null
		if left == null or right == null:
			for half: Node3D in [left, right]:
				if half != null:
					half.free()
			return null
		scene = Node3D.new()
		# (Each half in its own side's color: SPLICE_COLORS, by these names.)
		var left_half := _half(left, -1.0)
		left_half.name = "SpliceLeft"
		var right_half := _half(right, 1.0)
		right_half.name = "SpliceRight"
		scene.add_child(left_half)
		scene.add_child(right_half)
		left.free()
		right.free()
	else:
		scene = _load_model(str(_images[side]))
		if scene == null:
			return null
	var bounds := AABB()
	var first := true
	for mesh: MeshInstance3D in scene.find_children("*", "MeshInstance3D", true, false):
		mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		var box := mesh.get_aabb()
		bounds = box if first else bounds.merge(box)
		first = false
		for surface in mesh.mesh.get_surface_count():
			var source := mesh.mesh.surface_get_material(surface) as StandardMaterial3D
			var glow := source.duplicate() as StandardMaterial3D if source != null else StandardMaterial3D.new()
			glow.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
			glow.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
			glow.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
			glow.cull_mode = BaseMaterial3D.CULL_DISABLED
			glow.no_depth_test = true
			glow.render_priority = 1
			mesh.set_surface_override_material(surface, glow)
	if first:
		scene.free()
		return null
	scene.position = -bounds.get_center()
	scene.set_meta("width", maxf(bounds.size.x, bounds.size.y))
	scene.set_meta("tall", bounds.size.y)
	_templates[side] = scene
	return scene


# The insignia templates (out of the tree, copied for each tag) go with
# this: nodes left at exit crash the release build's shutdown
# (rendering/model_templates.gd).
func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE:
		for template: Variant in _templates.values():
			if template != null and is_instance_valid(template):
				(template as Node).free()
		_templates.clear()


# A model (a .gltf under the map dir) as its file has it; null if it won't load.
func _load_model(file: String) -> Node3D:
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(ProjectSettings.globalize_path(_dir.path_join(file)), state) != OK:
		return null
	return document.generate_scene(state) as Node3D


# One side of a model, cut at its x = 0 (keep: -1 the left, its x < 0; 1 the
# right), a mesh per surface it has, as one node (in the model's frame). Each
# triangle the cut crosses is cut along it, so the two halves meet edge to edge.
static func _half(model: Node3D, keep: float) -> Node3D:
	var root := Node3D.new()
	for mesh: MeshInstance3D in model.find_children("*", "MeshInstance3D", true, false):
		var frame := Transform3D.IDENTITY
		var node: Node = mesh
		while node != null and node != model:
			frame = (node as Node3D).transform * frame
			node = node.get_parent()
		var cut := ArrayMesh.new()
		for surface in mesh.mesh.get_surface_count():
			if mesh.mesh.surface_get_primitive_type(surface) != Mesh.PRIMITIVE_TRIANGLES:
				continue
			var arrays := mesh.mesh.surface_get_arrays(surface)
			var points: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL] if arrays[Mesh.ARRAY_NORMAL] != null else PackedVector3Array()
			var uvs: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV] if arrays[Mesh.ARRAY_TEX_UV] != null else PackedVector2Array()
			var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX] if arrays[Mesh.ARRAY_INDEX] != null else PackedInt32Array()
			if indices.is_empty():
				indices.resize(points.size())
				for i in points.size():
					indices[i] = i
			var out_points := PackedVector3Array()
			var out_normals := PackedVector3Array()
			var out_uvs := PackedVector2Array()
			for t in range(0, indices.size() - 2, 3):
				# Sutherland-Hodgman against the plane, one triangle in: 0, 3 or 4 corners out.
				var corners: Array = []
				for k in 3:
					var i := indices[t + k]
					corners.append([frame * points[i], frame.basis * normals[i] if not normals.is_empty() else Vector3.BACK,
							uvs[i] if not uvs.is_empty() else Vector2.ZERO])
				var kept: Array = []
				for k in 3:
					var a: Array = corners[k]
					var b: Array = corners[(k + 1) % 3]
					var da: float = (a[0] as Vector3).x * keep
					var db: float = (b[0] as Vector3).x * keep
					if da >= 0.0:
						kept.append(a)
					if (da >= 0.0) != (db >= 0.0):
						var f := da / (da - db)
						kept.append([(a[0] as Vector3).lerp(b[0], f), (a[1] as Vector3).lerp(b[1], f).normalized(),
								(a[2] as Vector2).lerp(b[2], f)])
				for k in range(1, kept.size() - 1):
					for c: Array in [kept[0], kept[k], kept[k + 1]]:
						out_points.append(c[0])
						out_normals.append(c[1])
						out_uvs.append(c[2])
			if out_points.is_empty():
				continue
			var out := []
			out.resize(Mesh.ARRAY_MAX)
			out[Mesh.ARRAY_VERTEX] = out_points
			out[Mesh.ARRAY_NORMAL] = out_normals
			out[Mesh.ARRAY_TEX_UV] = out_uvs
			cut.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, out)
			cut.surface_set_material(cut.get_surface_count() - 1, mesh.mesh.surface_get_material(surface))
		if cut.get_surface_count() > 0:
			var half := MeshInstance3D.new()
			half.mesh = cut
			root.add_child(half)
	return root


# A flat symbol (an image): a glowing square, a meter across, drawn as the
# models are (over anything, both sides).
func _flat_template(texture: Texture2D) -> Node3D:
	if texture == null:
		return null
	var root := Node3D.new()
	var mesh := MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2.ONE
	mesh.mesh = quad
	mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	var glow := StandardMaterial3D.new()
	glow.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	glow.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	glow.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	glow.cull_mode = BaseMaterial3D.CULL_DISABLED
	glow.no_depth_test = true
	glow.render_priority = 1
	glow.albedo_texture = texture
	mesh.set_surface_override_material(0, glow)
	root.add_child(mesh)
	root.set_meta("width", 1.0)
	return root
