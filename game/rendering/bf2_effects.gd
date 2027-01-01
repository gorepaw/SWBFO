# Draws Battlefront II's bolts, projectile models, muzzle flashes, sparks,
# scorch marks, smoke trails and explosions from bf2tool export-effects
# (res://imported_assets/effects/).
extends RefCounted

const MAX_PARTICLES := 120
const MAX_SCORCHES := 96
const SCORCH_LIFE := 18.0
const SCORCH_FADE := 3.0
const SCORCH_ALPHA := 0.85
# A scorch mark is a decal, laid on whatever is drawn from SCORCH_FRONT in
# front of where the shot stopped to SCORCH_BACK behind it, along the
# surface's normal (bug report 214). A shot stops at the collision, not at
# what's drawn, and on Galaxies' towns the two are apart: on Mos Eisley's
# sloped adobe walls a trimmed collision solid lies up to 6 cm inside the
# drawn wall, and a floor's edge wall stands 34 cm out from it near the
# ground. A flat mark laid 1.8 cm off the collision was hidden inside the
# wall or hung in the air. SCORCH_NORMAL_FADE leaves out surfaces facing
# away or across (a thin panel's back, the ground under a wall).
const SCORCH_FRONT := 0.15
const SCORCH_BACK := 0.45
const SCORCH_NORMAL_FADE := 0.5
const SCORCH_EDGE_FADE := 0.15
const FLASH_MIN_TIME := 0.055
const BOLT_EMISSION := 2.2
const GLOW_EMISSION := 1.4
# A bolt (style_bolt): its beam and glow face the camera about its axis
# (bolt_beam.gdshader); a round head at its front (bolt_head.gdshader), this
# many of its widths across, takes over looked at down its axis; a trail
# behind it (bolts, not grenades) grows from its gun to TAIL_LENGTH m, its
# glow's width times TAIL_WIDTH, fading out behind. On Ultra its core and
# head are ULTRA_BOLT_BOOST brighter, past white into the bloom.
const HEAD_SIZE := 7.0
const HEAD_EMISSION := 1.6
const TAIL_LENGTH := 8.0
const TAIL_WIDTH := 0.55
const TAIL_ALPHA := 0.35
const ULTRA_BOLT_BOOST := 1.5
const BEAM_SHADER = preload("res://rendering/bolt_beam.gdshader")
const HEAD_SHADER = preload("res://rendering/bolt_head.gdshader")
const Lighting = preload("res://rendering/lighting.gd")
# Bolt Lights (Lighting.bolt_lights, Settings.bolt_lights): the BOLT_LIGHTS
# bolts nearest the camera each carry a light of their colour, so they light
# the walls, ground and people they pass (lit materials: on Battlefront's
# maps, whose ground and props are baked, the soldiers and vehicles).
const BOLT_LIGHTS := 24
const BOLT_LIGHT_RANGE := 5.0
const BOLT_LIGHT_ENERGY := 1.6
# A city battle's spectator's shots (bug report 56): their bolts, flashes,
# sparks and blasts drawn at a fifth of their strength, their lights at a
# tenth, and leaving no scorch.
const GHOST_TRANSPARENCY := 0.8
const GHOST_LIGHT := 0.1
# Legacy texture names referenced in Battlefront II's fx__ emitters that aren't
# packed as tex_ chunks in ingame.lvl / side/*.lvl.
const TEXTURE_FALLBACKS := {
	"thicksmoke3": "com_sfx_smoke2",
	"boom4": "com_sfx_explosion1",
	"redlaser": "com_sfx_laser_red",
}

var _parent: Node
var _dir := ""
var _effects := {}     # effect name -> parsed Dictionary (or null)
var _textures := {}    # texture name -> Texture2D (or null)
var _models := {}      # model name -> template Node3D (or null)
var _bolt_mesh: ArrayMesh
var _head_mesh: QuadMesh
var _bolt_materials := {}  # key -> ShaderMaterial (a bolt's beam, glow, trail or head)
var _lit_bolts: Array[Node3D] = []      # every bolt drawn (make_projectile), for _light_bolts
var _bolt_lamps: Array[OmniLight3D] = []  # Bolt Lights' lights, made as needed
var _scorch_texture: Texture2D
var _puff_texture: Texture2D
var _bursts: Array = []    # [{node, age, duration}]
var _flashes: Array = []   # [{node, light, age, mesh_life, light_life, light_energy}]
var _scorches: Array = []  # [{node (a Decal), age}]
var _trails: Array = []    # detached trails fading out: [{node, age, duration}]
var _beams: Array = []     # beams drawn (spawn_beam), thinning away: [{node, age, duration, core, glow}]
var _attached: Array = []  # attached trails (attach_trail's holders), paced by _pace
var _pace_wait := 0.0

# Bug report 99: a city battle's capital ships smoke and burn from hundreds of
# emitters, each worked out every frame. One far enough off is worked out
# less often: as often as keeps its particles' every step under PACE_PIXELS
# on screen (by its speed, its distance and the view's zoom), at least
# PACE_MIN_FPS; near, every frame as before. Looked at every PACE_EVERY s.
const PACE_EVERY := 0.25
const PACE_PIXELS := 0.5
const PACE_MIN_FPS := 10
const PACE_FULL_FPS := 30  # (needing this many or more: every frame)


func _init(parent: Node, effects_dir: String) -> void:
	_parent = parent
	_dir = effects_dir
	_bolt_mesh = _build_beam_mesh()
	_head_mesh = QuadMesh.new()
	_head_mesh.custom_aabb = AABB(Vector3(-0.5, -0.5, -0.5), Vector3.ONE)  # (turned to the camera in its shader)
	_scorch_texture = _build_scorch_texture()
	_puff_texture = _build_puff_texture()


# Duplicates an exported model from effects/models/ (e.g. destroyed droids).
func make_model(model_name: String) -> Node3D:
	var tmpl := _model(model_name)
	return tmpl.duplicate() as Node3D if tmpl != null else null


# (An effect can be gone before its time: one on a vehicle that's destroyed.
# So each is a Variant until it's known to be there. Assigning a freed node to
# a typed variable stops the function, in a debug build.)
func update(delta: float) -> void:
	for i in range(_bursts.size() - 1, -1, -1):
		var b: Dictionary = _bursts[i]
		b["age"] = float(b["age"]) + delta
		if float(b["age"]) >= float(b["duration"]):
			var node: Variant = b["node"]
			if is_instance_valid(node):
				(node as Node).queue_free()
			_bursts.remove_at(i)
	for i in range(_flashes.size() - 1, -1, -1):
		var f: Dictionary = _flashes[i]
		f["age"] = float(f["age"]) + delta
		var age := float(f["age"])
		var node: Variant = f["node"]
		var light: Variant = f["light"]
		if f.has("anchor") and is_instance_valid(node):
			var anchor: Variant = f["anchor"]
			if is_instance_valid(anchor) and (anchor as Node3D).is_inside_tree():
				(node as Node3D).position = (anchor as Node3D).global_transform * (f["from_anchor"] as Vector3)
		if is_instance_valid(node):
			for child: Node in (node as Node3D).get_children():  # (its light fades on its own, below)
				if child is Node3D and not child is Light3D:
					(child as Node3D).visible = age < float(f["mesh_life"])
		if is_instance_valid(light):
			var lt := clampf(1.0 - age / maxf(0.01, float(f["light_life"])), 0.0, 1.0)
			(light as OmniLight3D).light_energy = float(f["light_energy"]) * lt
			(light as OmniLight3D).visible = lt > 0.01
		if age >= maxf(float(f["mesh_life"]), float(f["light_life"])):
			if is_instance_valid(node):
				(node as Node3D).queue_free()
			if is_instance_valid(light):
				(light as OmniLight3D).queue_free()
			_flashes.remove_at(i)
	for i in range(_scorches.size() - 1, -1, -1):
		var s: Dictionary = _scorches[i]
		s["age"] = float(s["age"]) + delta
		var age := float(s["age"])
		if age >= SCORCH_LIFE:
			var node: Variant = s["node"]
			if is_instance_valid(node):
				(node as Node).queue_free()
			_scorches.remove_at(i)
		elif age > SCORCH_LIFE - SCORCH_FADE:
			var decal: Variant = s["node"]
			if is_instance_valid(decal):
				(decal as Decal).modulate.a = clampf((SCORCH_LIFE - age) / SCORCH_FADE, 0.0, 1.0) * SCORCH_ALPHA
	for i in range(_trails.size() - 1, -1, -1):
		var t: Dictionary = _trails[i]
		t["age"] = float(t["age"]) + delta
		if float(t["age"]) >= float(t["duration"]):
			var node: Variant = t["node"]
			if is_instance_valid(node):
				(node as Node).queue_free()
			_trails.remove_at(i)
	for i in range(_beams.size() - 1, -1, -1):
		var beam: Dictionary = _beams[i]
		beam["age"] = float(beam["age"]) + delta
		var node: Variant = beam["node"]
		var left := 1.0 - float(beam["age"]) / float(beam["duration"])
		if left <= 0.0 or not is_instance_valid(node):
			if is_instance_valid(node):
				(node as Node3D).queue_free()
			_beams.remove_at(i)
			continue
		for part: String in ["core", "glow"]:
			var mesh := (node as Node3D).get_node_or_null(part.capitalize()) as Node3D
			if mesh != null:
				var width := float(beam[part]) * sqrt(left)
				mesh.scale = Vector3(width, width, mesh.scale.z)
	_light_bolts()
	_pace_wait -= delta
	if _pace_wait <= 0.0:
		_pace_wait = PACE_EVERY
		_pace()


# An emitter on the graphics card (attach_trail's on_gpu), in place of `cpu`
# (freed): its settings, and bounds that hold everywhere its particles go
# (else it'd be left out of the view while they're still in it).
static func to_gpu(cpu: CPUParticles3D) -> GPUParticles3D:
	var gpu := GPUParticles3D.new()
	if not String(cpu.name).is_empty():
		gpu.name = cpu.name
	gpu.convert_from_particles(cpu)
	var life := cpu.lifetime
	var reach := cpu.emission_sphere_radius + cpu.initial_velocity_max * life \
			+ 0.5 * cpu.gravity.length() * life * life + cpu.scale_amount_max
	if cpu.particle_flag_align_y and cpu.mesh is QuadMesh:
		reach += cpu.scale_amount_max * (cpu.mesh as QuadMesh).size.y
	gpu.visibility_aabb = AABB(-Vector3.ONE * reach, Vector3.ONE * reach * 2.0)
	gpu.transparency = cpu.transparency
	gpu.cast_shadow = cpu.cast_shadow
	cpu.free()
	return gpu


# Each attached trail's emitters paced (pace_fps) for the camera now.
func _pace() -> void:
	var viewport := _parent.get_viewport() if _parent != null and _parent.is_inside_tree() else null
	var camera := viewport.get_camera_3d() if viewport != null else null
	if camera == null:
		return
	var eye := camera.global_position
	var pixels_per_m := viewport.get_visible_rect().size.y / (2.0 * tan(deg_to_rad(camera.fov) * 0.5))
	for i in range(_attached.size() - 1, -1, -1):
		var holder: Variant = _attached[i]
		if not is_instance_valid(holder):
			_attached.remove_at(i)
			continue
		if not (holder as Node3D).is_inside_tree():
			continue
		var distance := eye.distance_to((holder as Node3D).global_position)
		for child: Node in (holder as Node).get_children():
			if child is CPUParticles3D:
				var p := child as CPUParticles3D
				p.fixed_fps = pace_fps(p, distance, pixels_per_m)


# How often (fixed_fps: 0 every frame) an emitter `distance` m away is worked
# out, the view showing `pixels_per_m` pixels a meter at a meter away.
static func pace_fps(p: CPUParticles3D, distance: float, pixels_per_m: float) -> int:
	# How fast its particles change, in m/s: moving (thrown, then pulled),
	# growing, and their corners turning.
	var spin := deg_to_rad(maxf(absf(p.angular_velocity_min), absf(p.angular_velocity_max)))
	var rate := p.initial_velocity_max + p.gravity.length() * p.lifetime \
			+ p.scale_amount_max / maxf(0.05, p.lifetime) + spin * p.scale_amount_max * 0.7
	var needed := rate * pixels_per_m / maxf(1.0, distance) / PACE_PIXELS
	if needed >= PACE_FULL_FPS:
		return 0
	return maxi(PACE_MIN_FPS, ceili(needed))


func clear() -> void:
	for list: Array in [_bursts, _flashes, _scorches, _trails, _beams]:
		for item: Dictionary in list:
			for key: String in ["node", "light"]:
				if item.has(key) and is_instance_valid(item[key]):
					(item[key] as Node).queue_free()
		list.clear()
	_lit_bolts.clear()
	for lamp: OmniLight3D in _bolt_lamps:
		if is_instance_valid(lamp):
			lamp.queue_free()
	_bolt_lamps.clear()


func dispose() -> void:
	clear()
	for template: Variant in _models.values():
		if template != null and is_instance_valid(template):
			(template as Node).free()
	_models.clear()


# --- bolts & projectile models ----------------------------------------------

# A thrown or deployed thing slower than this (m/s, squared) lies at rest.
const REST_SPEED2 := 0.25
const RISE_SPEED := 3.0  # m/s: a floating turret lifting off where it landed
# Battlefront's recon droid flies: always upright, where the server has it.
const FLYING_MODEL := "probedroid"

# The world under a thing at rest (game_session's: the fraction of the way from
# `from` to `to` it's hit at, -1 for none): laid along a slope by it.
var ground_ray := Callable()


# Creates a projectile node: a camera-facing textured laser beam (+ outer
# glow, a head and a trail: style_bolt) for bolts, or Battlefront's 3D ordnance model (thermal detonator, missile,
# mortar shell) for explosives.
func make_projectile(look: Dictionary) -> Node3D:
	var pivot := _make_projectile(look)
	if bool(look.get("ghost", false)):
		pivot.set_meta("ghost", true)  # (its trail too: attach_trail)
		ghost(pivot)
	return pivot


func _make_projectile(look: Dictionary) -> Node3D:
	var kind := str(look.get("kind", "bolt"))
	var model_name := str(look.get("model", ""))
	if kind != "bolt" and model_name != "":
		var tmpl := _model(model_name)
		if tmpl != null:
			var pivot := Node3D.new()
			var mesh_root := tmpl.duplicate() as Node3D
			# Battlefront's missile points along +Z; Godot's looking_at faces -Z.
			if kind == "missile":
				mesh_root.rotation.y = PI
			elif kind == "grenade" and not model_name.ends_with(".gltf"):
				mesh_root.scale = Vector3.ONE * 1.4  # (Battlefront's; an item's own is life-size)
			pivot.add_child(mesh_root)
			if kind == "grenade":
				pivot.set_meta("bounds", _bounds(mesh_root, Transform3D.IDENTITY))
				pivot.set_meta("body", mesh_root)
			pivot.set_meta("is_model", true)
			pivot.set_meta("kind", kind)
			pivot.set_meta("model_name", model_name)
			var light_radius := float(look.get("light_radius", 0.0))
			if light_radius > 0.0:
				var light := OmniLight3D.new()
				light.light_color = look.get("light_color", look.get("color", Color.WHITE))
				light.omni_range = light_radius
				light.light_energy = 1.2
				light.add_to_group(Lighting.RoomLights.MOVING)  # (lights a building's rooms)
				pivot.add_child(light)
			_parent.add_child(pivot)
			return pivot
	# A missile Battlefront gives no model (its starfighters' stingers, the
	# tri-fighter's) is only its trail there: no bolt, just a pivot that
	# turns along its flight for the trail to hang from. (Without a trail
	# that loads, the bolt below stands in, so it's never unseen.)
	if kind == "missile" and model_name == "":
		var trail_name := str(look.get("trail_effect", ""))
		if trail_name != "" and not _effect(trail_name).is_empty():
			var bare := Node3D.new()
			bare.set_meta("is_model", true)
			bare.set_meta("kind", kind)
			_parent.add_child(bare)
			return bare
	var pivot := Node3D.new()
	for part: String in ["Core", "Glow", "Tail", "Head"]:
		var mesh := MeshInstance3D.new()
		mesh.name = part
		mesh.mesh = _head_mesh if part == "Head" else _bolt_mesh
		mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		pivot.add_child(mesh)
	pivot.set_meta("is_model", false)
	pivot.set_meta("kind", kind)
	style_bolt(pivot, look)
	_parent.add_child(pivot)
	if not bool(look.get("ghost", false)) and kind == "bolt":
		_lit_bolts.append(pivot)
	return pivot


# A beam (bug report 168: the spider droid's, the hover tanks' turret lasers,
# the beam turrets'): Battlefront's laser drawn whole from its gun to what it
# hit, there for its ordnance's LifeSpan (beam_time), thinning away.
func spawn_beam(from: Vector3, to: Vector3, look: Dictionary) -> void:
	var length := from.distance_to(to)
	if length < 0.05:
		return
	var styled := look.duplicate()
	styled["kind"] = "bolt"
	var pivot := make_projectile(styled)
	pivot.set_meta("beam", true)  # (drawn whole: no head, trail or light)
	_lit_bolts.erase(pivot)
	for part: String in ["Tail", "Head"]:
		var mesh := pivot.get_node_or_null(part) as Node3D
		if mesh != null:
			mesh.visible = false
	pivot.position = (from + to) * 0.5
	var forward := (to - from) / length
	pivot.basis = Basis.looking_at(forward, Vector3.UP if absf(forward.y) < 0.99 else Vector3.RIGHT)
	var widths := {}
	for part: String in ["core", "glow"]:
		var mesh := pivot.get_node_or_null(part.capitalize()) as Node3D
		widths[part] = mesh.scale.x if mesh != null else 0.0
		if mesh != null:
			mesh.scale.z = length  # (the mesh is a metre long, about its middle)
	_beams.append({"node": pivot, "age": 0.0, "duration": maxf(0.05, float(look.get("beam_time", 0.5))),
			"core": widths["core"], "glow": widths["glow"]})


func style_bolt(pivot: Node3D, look: Dictionary) -> void:
	if bool(pivot.get_meta("is_model", false)):
		return
	var core := pivot.get_node_or_null("Core") as MeshInstance3D
	var glow := pivot.get_node_or_null("Glow") as MeshInstance3D
	if core == null or glow == null:
		return
	var tex_name := str(look.get("texture", "")).to_lower()
	var color: Color = look.get("color", Color(1.0, 0.25, 0.2))
	var length := float(look.get("length", 1.0))
	var width := float(look.get("width", 0.1))
	var glow_length := float(look.get("glow_length", length * 3.0))
	if length <= 0.0 or width <= 0.0:
		length = 1.0
		width = 0.12
		glow_length = 2.0
	if str(look.get("kind", "bolt")) == "grenade":
		width = 0.22
		length = 0.22
		glow_length = 0.35
	var boost := ULTRA_BOLT_BOOST if Lighting.quality == Lighting.ULTRA else 1.0
	core.material_override = _bolt_material(tex_name, Color.WHITE if tex_name != "" else color, BOLT_EMISSION * boost)
	core.scale = Vector3(width * 2.2, width * 2.2, maxf(length * 1.5, width * 2.5))
	glow.material_override = _bolt_material(tex_name, Color(color.r, color.g, color.b, 0.7), GLOW_EMISSION)
	glow.scale = Vector3(width * 4.4, width * 4.4, maxf(glow_length, length * 2.0))
	pivot.set_meta("bolt_color", color)
	var head := pivot.get_node_or_null("Head") as MeshInstance3D
	if head != null:
		head.material_override = _head_material(color, HEAD_EMISSION * boost)
		head.scale = Vector3.ONE * width * HEAD_SIZE
		head.position = Vector3(0, 0, -core.scale.z * 0.5)  # (its front: a bolt flies toward -z)
	var tail := pivot.get_node_or_null("Tail") as MeshInstance3D
	if tail != null:
		var trailing := str(look.get("kind", "bolt")) == "bolt"
		tail.visible = false  # (until it has length: place_projectile)
		tail.set_meta("trailing", trailing)
		if trailing:
			tail.material_override = _bolt_material(tex_name, Color(color.r, color.g, color.b, TAIL_ALPHA),
					GLOW_EMISSION, true)
			tail.scale = Vector3(glow.scale.x * TAIL_WIDTH, glow.scale.x * TAIL_WIDTH, 0.01)


func place_projectile(pivot: Node3D, position: Vector3, velocity: Vector3, delta: float) -> void:
	pivot.position = position
	var speed2 := velocity.length_squared()
	if bool(pivot.get_meta("is_model", false)):
		if str(pivot.get_meta("kind", "")) == "grenade":
			_place_thrown(pivot, position, speed2, delta)
		elif speed2 > 0.001:
			var forward := velocity.normalized()
			var up := Vector3.UP if absf(forward.y) < 0.99 else Vector3.RIGHT
			pivot.basis = Basis.looking_at(forward, up)
		return
	if speed2 > 0.0001:
		var forward := velocity.normalized()
		var up := Vector3.UP if absf(forward.y) < 0.99 else Vector3.RIGHT
		pivot.basis = Basis.looking_at(forward, up)
	_grow_tail(pivot, position)


# A grenade's, mine's or gadget's model (bug report 339): tumbling about its
# middle in flight; at rest upright on the ground, its lowest point on it
# (Battlefront's origins are often its middle), along a slope. One modelled
# above its origin (the auto-turret, which floats) rises to its hover instead.
func _place_thrown(pivot: Node3D, position: Vector3, speed2: float, delta: float) -> void:
	var body := pivot.get_meta("body") as Node3D
	var bounds: AABB = pivot.get_meta("bounds")
	var flies := str(pivot.get_meta("model_name", "")).contains(FLYING_MODEL)
	if speed2 > REST_SPEED2 and not flies:
		# (The body's offset is in the pivot's space, so it turns about its middle.)
		body.position = -bounds.get_center()
		pivot.rotate_x(7.5 * delta)
		pivot.rotate_z(5.0 * delta)
		return
	body.position = body.position.move_toward(Vector3.ZERO, RISE_SPEED * delta)
	var shown := float(pivot.get_meta("shown_yaw", pivot.get_meta("yaw", 0.0)))
	shown = lerp_angle(shown, float(pivot.get_meta("yaw", 0.0)), minf(1.0, 12.0 * delta))
	pivot.set_meta("shown_yaw", shown)
	var lift := 0.0 if flies else maxf(0.0, -bounds.position.y)
	var up := Vector3.UP
	if not flies and bounds.position.y <= 0.02:
		up = _ground_normal(pivot, position, maxf(0.1, maxf(bounds.size.x, bounds.size.z) * 0.5))
	pivot.basis = Basis(Quaternion(Vector3.UP, up)) * Basis(Vector3.UP, shown)
	pivot.position = position + up * lift


# The ground's up under a thing lying at `position`, `reach` m across each way
# (asked once a spot); straight up over a ledge or with no ground to ask.
func _ground_normal(pivot: Node3D, position: Vector3, reach: float) -> Vector3:
	if pivot.has_meta("ground_at") and (pivot.get_meta("ground_at") as Vector3).distance_to(position) < 0.02:
		return pivot.get_meta("ground_up")
	var up := Vector3.UP
	if ground_ray.is_valid():
		var heights: Array[float] = []
		for side: Vector3 in [Vector3.RIGHT, Vector3.LEFT, Vector3.BACK, Vector3.FORWARD]:
			var from := position + side * reach + Vector3.UP * 0.4
			var to := from + Vector3.DOWN
			var t: float = ground_ray.call(from, to)
			heights.append(from.y - t if t >= 0.0 else position.y)
		up = Vector3((heights[1] - heights[0]) / (2.0 * reach), 1.0, (heights[3] - heights[2]) / (2.0 * reach)).normalized()
		if up.y < 0.7:  # (the server rests nothing on anything steeper)
			up = Vector3.UP
	pivot.set_meta("ground_at", position)
	pivot.set_meta("ground_up", up)
	return up


# The box around a model's meshes, in the space `xform` takes `node`'s parent's to.
static func _bounds(node: Node3D, xform: Transform3D) -> AABB:
	var here := xform * node.transform
	var box := AABB()
	var mesh := node as MeshInstance3D
	if mesh != null and mesh.mesh != null:
		box = here * mesh.mesh.get_aabb()
	for child: Node in node.get_children():
		if child is Node3D:
			var inner := _bounds(child as Node3D, here)
			if inner.has_volume():
				box = box.merge(inner) if box.has_volume() else inner
	return box


# A bolt's trail: from its back toward where it was first placed (its gun),
# at most TAIL_LENGTH m (a bounced grenade's or a beam's: none).
func _grow_tail(pivot: Node3D, position: Vector3) -> void:
	var tail := pivot.get_node_or_null("Tail") as MeshInstance3D
	if tail == null or not bool(tail.get_meta("trailing", false)) or bool(pivot.get_meta("beam", false)):
		return
	if not pivot.has_meta("start"):
		pivot.set_meta("start", position)
	var core := pivot.get_node_or_null("Core") as Node3D
	var back := core.scale.z * 0.5 if core != null else 0.0
	var length := minf(TAIL_LENGTH, position.distance_to(pivot.get_meta("start")) - back)
	tail.visible = length > 0.05
	if tail.visible:
		tail.scale.z = length
		tail.position = Vector3(0, 0, back + length * 0.5)


# Bolt Lights: the BOLT_LIGHTS bolts nearest the camera each carry a light,
# moved to them each frame (Lighting.bolt_lights; none while it's off).
func _light_bolts() -> void:
	for i in range(_bolt_lamps.size() - 1, -1, -1):
		if not is_instance_valid(_bolt_lamps[i]):
			_bolt_lamps.remove_at(i)  # (freed with its world)
	for i in range(_lit_bolts.size() - 1, -1, -1):
		var bolt := _lit_bolts[i]
		if not is_instance_valid(bolt) or not bolt.is_inside_tree():
			_lit_bolts.remove_at(i)
	var camera: Camera3D = null
	if Lighting.bolt_lights and not _lit_bolts.is_empty() and _parent != null and _parent.is_inside_tree():
		camera = _parent.get_viewport().get_camera_3d()
	var lit: Array[Node3D] = []
	if camera != null:
		var eye := camera.global_position
		if _lit_bolts.size() <= BOLT_LIGHTS:
			lit = _lit_bolts.duplicate()
		else:
			var order: Array = []
			for bolt: Node3D in _lit_bolts:
				order.append([bolt.global_position.distance_squared_to(eye), bolt])
			order.sort_custom(func(a: Array, b: Array) -> bool: return float(a[0]) < float(b[0]))
			for k in BOLT_LIGHTS:
				lit.append(order[k][1])
	while _bolt_lamps.size() < lit.size():
		var lamp := OmniLight3D.new()
		lamp.name = "BoltLight"
		lamp.omni_range = BOLT_LIGHT_RANGE
		lamp.light_energy = BOLT_LIGHT_ENERGY
		lamp.light_specular = 0.6
		lamp.shadow_enabled = false
		lamp.add_to_group(Lighting.RoomLights.MOVING)  # (lights a building's rooms)
		_parent.add_child(lamp)
		_bolt_lamps.append(lamp)
	for k in _bolt_lamps.size():
		var lamp := _bolt_lamps[k]
		lamp.visible = k < lit.size()
		if lamp.visible:
			lamp.global_position = lit[k].global_position
			lamp.light_color = lit[k].get_meta("bolt_color", Color.WHITE)


# How many Bolt Lights are lit now (tests).
func bolt_lights_lit() -> int:
	var count := 0
	for lamp: OmniLight3D in _bolt_lamps:
		if is_instance_valid(lamp) and lamp.visible:
			count += 1
	return count


# --- trails -----------------------------------------------------------------

# Attaches a continuous Battlefront trail effect (rocket smoke, grenade glow)
# to a projectile node. Call detach_trail() before freeing the projectile so
# existing smoke puffs finish fading cleanly.
# With `on_gpu`, its emitters are worked out on the graphics card (bug
# report 99: a city battle's capital ships' hundreds of damage effects, each
# worked out every frame, took several ms of it): the same emitters
# (GPUParticles3D.convert_from_particles), for an effect that stays put a
# long while (a destructible's).
func attach_trail(pivot: Node3D, effect_name: String, on_gpu := false) -> Node3D:
	var data := _effect(effect_name)
	if data.is_empty():
		return null
	var holder := Node3D.new()
	holder.name = "Trail"
	var max_life := 0.5
	for e: Dictionary in data.get("emitters", []):
		var p := _make_emitter(e, true)
		holder.add_child(to_gpu(p) if on_gpu else p)
		max_life = maxf(max_life, float(e.get("lifetime", 1.0)))
	holder.set_meta("fade_time", max_life + 0.15)
	pivot.add_child(holder)
	_attached.append(holder)
	if bool(pivot.get_meta("ghost", false)):
		ghost(holder)
	return holder


func detach_trail(trail: Node3D) -> void:
	if trail == null or not is_instance_valid(trail):
		return
	var parent_node := trail.get_parent() as Node3D
	var xf := trail.global_transform if trail.is_inside_tree() else (
			parent_node.transform * trail.transform if parent_node != null else trail.transform)
	if parent_node != null:
		parent_node.remove_child(trail)
	_parent.add_child(trail)
	trail.transform = xf
	for child: Node in trail.get_children():
		if child is CPUParticles3D:
			(child as CPUParticles3D).emitting = false
		elif child is GPUParticles3D:
			(child as GPUParticles3D).emitting = false
	_trails.append({"node": trail, "age": 0.0, "duration": float(trail.get_meta("fade_time", 1.5))})


# --- muzzle flashes, impacts, explosions, scorches --------------------------

# A shot's muzzle flash at `position` (its gun's muzzle: Soldier.flash_point,
# Vehicles.muzzle_point), pointing `direction`: Battlefront's flash mesh in
# the shot's FlashColor (out along the shot, seen from the side) and a
# star facing the camera (seen from behind the gun as its shooter sees it,
# and from the front), both muzzle_flash.gdshader, and its light (owner
# report 344: it was "a faint red smudge", drawn with the bolt's beam
# shader, which flattened it and faded it seen end on). With an `anchor`
# (the muzzle's node, or the vehicle it's on) it moves with that for its
# few frames, as the gun moves: a ship's at 150 m/s left its flash 8 m
# behind, a runner's 40 cm. Only the look: the shot is where it was.
const FLASH_STAR := 0.42          # m across a star, at a flash's scale 1
const FLASH_STAR_ENERGY := 2.4
const FLASH_MESH_ENERGY := 3.0
const MUZZLE_SHADER = preload("res://rendering/muzzle_flash.gdshader")
var _flash_quad: QuadMesh


func spawn_muzzle_flash(position: Vector3, direction: Vector3, look: Dictionary, anchor: Node3D = null) -> void:
	var flash_name := str(look.get("muzzle_flash", ""))
	if flash_name == "":
		return
	var faint := bool(look.get("ghost", false))
	var forward := direction.normalized() if direction.length_squared() > 1e-6 else Vector3.FORWARD
	var up := Vector3.UP if absf(forward.y) < 0.99 else Vector3.RIGHT
	var flash_color: Color = look.get("flash_color", Color(1.0, 0.5, 0.35))
	var scale := 0.8 if flash_name.begins_with("med") else 0.55
	var node := Node3D.new()
	node.name = "MuzzleFlash"
	var tmpl := _model("com_sfx_muzzleflash")
	if tmpl != null:
		var petals := tmpl.duplicate() as Node3D
		var mat := _flash_material(flash_color, false)
		for mesh: MeshInstance3D in petals.find_children("*", "MeshInstance3D", true, false):
			mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			mesh.material_override = mat
		# com_sfx_muzzleflash extends along +Z (0..1.05 m), so flip +Z -> -Z (forward).
		petals.basis = Basis.looking_at(forward, up) * Basis(Vector3.UP, PI) * Basis(Vector3.FORWARD, randf() * TAU) \
				* Basis.from_scale(Vector3.ONE * scale)
		node.add_child(petals)
	if _flash_quad == null:
		_flash_quad = QuadMesh.new()
		_flash_quad.custom_aabb = AABB(Vector3(-0.5, -0.5, -0.5), Vector3.ONE)  # (turned to the camera in its shader)
	var star := MeshInstance3D.new()
	star.mesh = _flash_quad
	star.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	star.material_override = _flash_material(flash_color, true)
	star.scale = Vector3.ONE * FLASH_STAR * scale
	star.set_instance_shader_parameter("spin", randf() * TAU)
	node.add_child(star)
	node.position = position
	_parent.add_child(node)
	if faint:
		ghost(node)
	var light: OmniLight3D = null
	var light_radius := float(look.get("flash_light_radius", 2.0))
	var light_life := float(look.get("flash_light_duration", 0.15))
	var energy := 2.0 * (GHOST_LIGHT if faint else 1.0)
	if light_radius > 0.0 and light_life > 0.0:
		light = OmniLight3D.new()
		light.light_color = look.get("flash_light_color", flash_color)
		light.omni_range = light_radius * 1.5
		light.light_energy = energy
		light.position = forward * 0.15
		light.add_to_group(Lighting.RoomLights.MOVING)  # (lights a building's rooms)
		node.add_child(light)
	var mesh_life := maxf(FLASH_MIN_TIME, float(look.get("flash_length", 0.025)) * 2.0)
	var entry := {"node": node, "light": light, "age": 0.0, "mesh_life": mesh_life,
			"light_life": minf(light_life, 0.18), "light_energy": energy}
	if anchor != null and is_instance_valid(anchor) and anchor.is_inside_tree():
		entry["anchor"] = anchor
		entry["from_anchor"] = anchor.global_transform.affine_inverse() * position
	_flashes.append(entry)


# A muzzle flash's (its petals', or `star`) material in `tint`.
func _flash_material(tint: Color, star: bool) -> ShaderMaterial:
	var key := "flash|%s|%s" % [tint.to_html(true), star]
	if _bolt_materials.has(key):
		return _bolt_materials[key]
	var mat := ShaderMaterial.new()
	mat.shader = MUZZLE_SHADER
	mat.set_shader_parameter("tint", tint)
	mat.set_shader_parameter("star", star)
	mat.set_shader_parameter("energy", FLASH_STAR_ENERGY if star else FLASH_MESH_ENERGY)
	var tex := _texture("com_sfx_meshmuzzleflash")
	if tex != null and not star:
		mat.set_shader_parameter("flash_texture", tex)
		mat.set_shader_parameter("use_texture", true)
	_bolt_materials[key] = mat
	return mat


# `anchor`: what it struck (a vehicle's drawn model, admin report 357): the burst
# rides on it, its particles with it, so a starfighter's hits show on it, not
# hanging in the air where it was a moment before.
func spawn_burst(effect_name: String, position: Vector3, normal := Vector3.UP, faint := false,
		anchor: Node3D = null) -> bool:
	var data := _effect(effect_name)
	if data.is_empty():
		return false
	var holder := Node3D.new()
	holder.position = position
	var n := normal.normalized() if normal.length_squared() > 1e-6 else Vector3.UP
	var tangent := Vector3.RIGHT if absf(n.y) > 0.95 else Vector3.UP
	var right := tangent.cross(n).normalized()
	var forward := n.cross(right).normalized()
	holder.basis = Basis(right, n, forward)
	var riding := anchor != null and is_instance_valid(anchor) and anchor.is_inside_tree()
	var longest := 0.25
	for e: Dictionary in data.get("emitters", []):
		var p := _make_emitter(e, false)
		if riding:
			p.local_coords = true  # (its particles go where it goes)
		holder.add_child(p)
		longest = maxf(longest, float(e.get("start_delay", 0.0)) + float(e.get("lifetime", 1.0)) + 0.15)
	if riding:
		var place := holder.transform
		anchor.add_child(holder)
		holder.global_transform = place
	else:
		_parent.add_child(holder)
	if faint:
		ghost(holder)
	_bursts.append({"node": holder, "age": 0.0, "duration": longest})
	return true


# `scorch`: a mark where it went off (not for one in the air: a vehicle's).
# `faint`: a city battle's spectator's (bug report 56).
# `anchor`: the vehicle it went off on (spawn_burst's).
func spawn_explosion(position: Vector3, normal: Vector3, radius: float, effect_name: String,
		light_color: Color, light_radius: float, scorch := true, faint := false, anchor: Node3D = null) -> void:
	var chosen := effect_name if effect_name != "" else "com_sfx_explosion_lg"
	var spawned := spawn_burst(chosen, position, normal, faint, anchor)
	if not spawned and chosen != "com_sfx_explosion_lg":
		spawned = spawn_burst("com_sfx_explosion_lg", position, normal, faint, anchor)
	var energy := 6.0 * (GHOST_LIGHT if faint else 1.0)
	var light := OmniLight3D.new()
	light.light_color = light_color
	light.omni_range = maxf(light_radius, radius * 3.0)
	light.light_energy = energy
	light.position = position + normal.normalized() * 0.6
	light.add_to_group(Lighting.RoomLights.MOVING)  # (lights a building's rooms)
	_parent.add_child(light)
	_flashes.append({"node": null, "light": light, "age": 0.0, "mesh_life": 0.0,
			"light_life": 0.55, "light_energy": energy})
	if scorch and not faint:
		spawn_scorch(position, normal, clampf(radius * 0.45, 0.7, 2.8))


# `anchor`: the vehicle it struck (spawn_burst's), no scorch.
func spawn_impact(position: Vector3, normal: Vector3, hit_character: bool, effect_name: String,
		faint := false, anchor: Node3D = null) -> void:
	var chosen := effect_name if effect_name != "" else "com_sfx_ord_exp"
	spawn_burst(chosen, position, normal, faint, anchor)
	if not hit_character and not faint and anchor == null:
		spawn_scorch(position, normal, 0.28)


# Fades what's drawn under `node` to a ghost of itself (a city battle's
# spectator's shots, bug report 56): its meshes and particles mostly
# see-through, its lights dimmed.
static func ghost(node: Node) -> void:
	if node is GeometryInstance3D:
		var shape := node as GeometryInstance3D
		shape.transparency = maxf(shape.transparency, GHOST_TRANSPARENCY)
		var mat := shape.material_override as ShaderMaterial
		if mat != null and (mat.shader == BEAM_SHADER or mat.shader == HEAD_SHADER or mat.shader == MUZZLE_SHADER):
			shape.set_instance_shader_parameter("fade", 1.0 - GHOST_TRANSPARENCY)  # (bolts' own shaders)
	elif node is Light3D:
		(node as Light3D).light_energy *= GHOST_LIGHT
	for child: Node in node.get_children():
		ghost(child)


func spawn_scorch(position: Vector3, normal: Vector3, radius: float) -> void:
	if _scorches.size() >= MAX_SCORCHES:
		var oldest: Dictionary = _scorches.pop_front()
		if is_instance_valid(oldest["node"]):
			(oldest["node"] as Node).queue_free()
	var n := normal.normalized() if normal.length_squared() > 1e-6 else Vector3.UP
	var tangent := Vector3.RIGHT if absf(n.y) > 0.95 else Vector3.UP
	var right := tangent.cross(n).normalized()
	# A blast's mark reaches further either way: over the bumps of the ground it lies on.
	var front := maxf(SCORCH_FRONT, radius * 0.25)
	var back := maxf(SCORCH_BACK, radius * 0.5)
	var node := Decal.new()
	node.texture_albedo = _scorch_texture
	node.modulate = Color(1.0, 1.0, 1.0, SCORCH_ALPHA)
	node.size = Vector3(radius * 2.0, front + back, radius * 2.0)
	node.normal_fade = SCORCH_NORMAL_FADE
	node.upper_fade = SCORCH_EDGE_FADE
	node.lower_fade = SCORCH_EDGE_FADE
	node.set_meta("scorch", true)
	node.position = position + n * ((front - back) * 0.5)
	# A decal lays its texture along its -Y: its +Y out of the surface, turned at random about it.
	node.basis = Basis(right, n, right.cross(n)) * Basis(Vector3.UP, randf() * TAU)
	_parent.add_child(node)
	_stick_to_door(node, position)
	_scorches.append({"node": node, "age": 0.0})


# A mark on a door (a sliding one's leaf, or a Battlefront door) goes where the door goes.
# A Battlefront door's panels move on their own (its clip turns or slides
# their nodes: bone_door, bone_leftdoors...), so a mark on one goes with
# that panel: the smallest of its meshes it's on (a panel, not the frame).
# `at`: where the shot stopped (the mark's own middle is behind it).
func _stick_to_door(node: Node3D, at: Vector3) -> void:
	if not node.is_inside_tree():
		return
	var tree := node.get_tree()
	for group: StringName in [&"swg_doors", &"bf2_doors"]:
		for door: Node3D in tree.get_nodes_in_group(group):
			var inverse := door.global_transform.affine_inverse()
			var bounds := _door_bounds(door, inverse)
			if bounds.size != Vector3.ZERO and bounds.grow(0.12).has_point(inverse * at):
				var holder: Node3D = door
				if group == &"bf2_doors":
					holder = _door_part(door, at)
				var keep := node.global_transform
				node.get_parent().remove_child(node)
				holder.add_child(node)
				node.global_transform = keep
				return


# The door's smallest mesh `at` is on (its own box, a little grown), or the door.
func _door_part(door: Node3D, at: Vector3) -> Node3D:
	var best: Node3D = door
	var best_volume := INF
	for mesh: MeshInstance3D in door.find_children("*", "MeshInstance3D", true, false):
		if mesh.mesh == null or mesh.has_meta("scorch"):
			continue
		var box := mesh.get_aabb()
		if box.grow(0.12).has_point(mesh.global_transform.affine_inverse() * at) and box.get_volume() < best_volume:
			best = mesh
			best_volume = box.get_volume()
	return best


# The door's meshes' box in the door's own space (as it stands now).
func _door_bounds(door: Node3D, inverse: Transform3D) -> AABB:
	var bounds := AABB()
	var first := true
	for mesh: MeshInstance3D in door.find_children("*", "MeshInstance3D", true, false):
		if mesh.mesh == null or mesh.has_meta("scorch"):
			continue
		var box := (inverse * mesh.global_transform) * mesh.get_aabb()
		bounds = box if first else bounds.merge(box)
		first = false
	return bounds


# --- internals --------------------------------------------------------------

func _make_emitter(e: Dictionary, continuous: bool) -> CPUParticles3D:
	var particles := CPUParticles3D.new()
	particles.name = String(e.get("name", "emitter")).validate_node_name()
	var life := maxf(0.06, float(e.get("lifetime", 1.0)))
	var max_p := int(e.get("max_particles", 1))
	var is_trail := continuous or max_p < 0
	var burst_delay: Array = e.get("burst_delay", [0.05, 0.05])
	var burst_count: Array = e.get("burst_count", [1, 1])
	var delay_avg := maxf(0.005, (float(burst_delay[0]) + float(burst_delay[1])) * 0.5)
	var count_avg := maxf(1.0, (float(burst_count[0]) + float(burst_count[1])) * 0.5)
	particles.lifetime = life
	particles.local_coords = false
	particles.one_shot = not is_trail
	if is_trail:
		particles.amount = clampi(ceili(life / delay_avg * count_avg), 2, MAX_PARTICLES)
		particles.explosiveness = 0.0
	else:
		particles.amount = clampi(max_p, 1, MAX_PARTICLES)
		particles.explosiveness = 0.92 if delay_avg <= 0.015 else 0.35

	var pos_min: Array = e.get("pos_min", [0, 0, 0])
	var pos_max: Array = e.get("pos_max", [0, 0, 0])
	var pos_scale: Array = e.get("pos_scale", [0, 0])
	var radius := maxf(maxf(absf(float(pos_max[0])), absf(float(pos_max[2]))),
			maxf(absf(float(pos_min[0])), absf(float(pos_min[2])))) * maxf(float(pos_scale[0]), float(pos_scale[1]))
	if radius > 0.02:
		particles.emission_shape = CPUParticles3D.EMISSION_SHAPE_SPHERE
		particles.emission_sphere_radius = radius
	var vel_scale: Array = e.get("vel_scale", [0, 0])
	var vmin := maxf(0.0, float(vel_scale[0]))
	var vmax := maxf(vmin, float(vel_scale[1]))
	particles.direction = Vector3.UP
	var all_around := float(pos_min[1]) < -0.05 and float(pos_max[1]) > 0.05
	particles.spread = 180.0 if all_around else 65.0
	particles.initial_velocity_min = vmin
	particles.initial_velocity_max = vmax

	var accel: Array = e.get("acceleration", [0, 0, 0])
	particles.gravity = Vector3(float(accel[0]), float(accel[1]), float(accel[2]))
	if bool(e.get("damped", false)) and vmax > 0.0:
		particles.damping_min = vmax / life * 0.6
		particles.damping_max = particles.damping_min

	var raw_tex := str(e.get("texture", "")).to_lower()
	var is_legacy_smoke := raw_tex == "thicksmoke3"
	var start_rot: Array = e.get("start_rotation", [0, 360])
	var rot_vel: Array = e.get("rotation_velocity", [0, 0])
	if is_legacy_smoke:
		particles.angle_min = 0.0
		particles.angle_max = 360.0
		particles.angular_velocity_min = -45.0
		particles.angular_velocity_max = 45.0
	else:
		particles.angle_min = float(start_rot[0])
		particles.angle_max = float(start_rot[1])
		particles.angular_velocity_min = float(rot_vel[0])
		particles.angular_velocity_max = float(rot_vel[1])

	var size_range: Array = e.get("size", [0.5, 0.5])
	var smin := maxf(0.02, float(size_range[0]))
	var smax := maxf(smin, float(size_range[1]))
	var size_curve: Array = e.get("size_curve", [[0.0, 1.0]])
	var peak := 1.0
	for pt: Array in size_curve:
		peak = maxf(peak, float(pt[1]))
	var scaled_min := smin * peak
	var scaled_max := smax * peak
	# Battlefront's legacy BlackSmoke layers (thicksmoke3) specify up to 20 m
	# quads; keep billowing explosion smoke puffs natural and well-proportioned.
	if is_legacy_smoke and scaled_max > 6.5:
		var shrink := 6.5 / scaled_max
		scaled_min *= shrink
		scaled_max *= shrink
	particles.scale_amount_min = scaled_min
	particles.scale_amount_max = scaled_max
	if size_curve.size() >= 2:
		var curve := Curve.new()
		for pt: Array in size_curve:
			curve.add_point(Vector2(clampf(float(pt[0]), 0.0, 1.0), clampf(float(pt[1]) / peak, 0.0, 1.0)))
		particles.scale_amount_curve = curve

	var color_curve: Array = e.get("color_curve", [])
	if not color_curve.is_empty():
		var gradient := Gradient.new()
		var offsets := PackedFloat32Array()
		var colors := PackedColorArray()
		for pt: Array in color_curve:
			offsets.append(clampf(float(pt[0]), 0.0, 1.0))
			var alpha := float(pt[4]) * (0.65 if is_legacy_smoke else 1.0)
			colors.append(Color(float(pt[1]), float(pt[2]), float(pt[3]), alpha))
		gradient.offsets = offsets
		gradient.colors = colors
		particles.color_ramp = gradient

	var is_spark := str(e.get("type", "particle")) == "spark"
	var quad := QuadMesh.new()
	if is_spark:
		var stretch := maxf(4.0, float(e.get("spark_length", 0.025)) * 260.0)
		# One not thrown, only rising (a burning vehicle's flames), is no
		# longer than it goes in its spark length, not a long streak.
		if vmax <= 0.5:
			var speed := vmax + particles.gravity.length() * life * 0.5
			var width := maxf(0.02, (scaled_min + scaled_max) * 0.5)
			stretch = clampf(speed * float(e.get("spark_length", 0.025)) / width, 1.0, stretch)
		quad.size = Vector2(1.0, stretch)
		particles.particle_flag_align_y = true
	else:
		quad.size = Vector2(1.0, 1.0)
	quad.material = _particle_material(raw_tex, str(e.get("blend", "alpha")) == "add")
	particles.mesh = quad
	particles.emitting = true
	return particles


func _particle_material(tex_name: String, additive: bool) -> StandardMaterial3D:
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.billboard_mode = BaseMaterial3D.BILLBOARD_PARTICLES
	mat.billboard_keep_scale = true
	mat.vertex_color_use_as_albedo = true
	mat.vertex_color_is_srgb = true
	mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	mat.depth_draw_mode = BaseMaterial3D.DEPTH_DRAW_DISABLED
	mat.cull_mode = BaseMaterial3D.CULL_DISABLED
	if additive:
		mat.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
		# Out of the fog, as our muzzle flashes and Galaxies' glows are (admin
		# report 365): fogged, each quad added the fog's colour across its
		# whole face, and com_sfx_flashball2 (the flash of 55 of the 129
		# effects) is opaque edge to edge, black outside its glow, so a bolt's
		# blast on a capital ship hundreds of metres up in Endor's fog drew
		# grey squares, its 10 m flashes turned every way.
		mat.disable_fog = true
	var resolved: String = TEXTURE_FALLBACKS.get(tex_name.to_lower(), tex_name)
	var tex := _texture(resolved)
	mat.albedo_texture = tex if tex != null else _puff_texture
	return mat


# A bolt's beam, glow or (`tail`) trail: bolt_beam.gdshader in `tint` at
# `energy`, on Battlefront's bolt texture where it has one.
func _bolt_material(tex_name: String, tint: Color, energy: float, tail := false) -> ShaderMaterial:
	var key := "%s|%s|%.2f|%s" % [tex_name, tint.to_html(true), energy, tail]
	if _bolt_materials.has(key):
		return _bolt_materials[key]
	var mat := ShaderMaterial.new()
	mat.shader = BEAM_SHADER
	mat.set_shader_parameter("tint", tint)
	mat.set_shader_parameter("energy", energy)
	mat.set_shader_parameter("tail", 1.0 if tail else 0.0)
	mat.set_shader_parameter("end_fade", 0.6 if tail else 0.85)
	var tex := _texture(tex_name)
	if tex != null:
		mat.set_shader_parameter("bolt_texture", tex)
		mat.set_shader_parameter("use_texture", true)
	_bolt_materials[key] = mat
	return mat


func _head_material(tint: Color, energy: float) -> ShaderMaterial:
	var key := "head|%s|%.2f" % [tint.to_html(true), energy]
	if _bolt_materials.has(key):
		return _bolt_materials[key]
	var mat := ShaderMaterial.new()
	mat.shader = HEAD_SHADER
	mat.set_shader_parameter("tint", Color(tint.r, tint.g, tint.b, 1.0))
	mat.set_shader_parameter("energy", energy)
	_bolt_materials[key] = mat
	return mat


func _effect(name: String) -> Dictionary:
	var key := name.to_lower()
	if key == "":
		return {}
	if _effects.has(key):
		return _effects[key]
	_effects[key] = {}
	var path := _dir.path_join(key + ".json")
	if not FileAccess.file_exists(path):
		return {}
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	if parsed is Dictionary:
		_effects[key] = parsed
	return _effects[key]


func _texture(name: String) -> Texture2D:
	var key := name.to_lower()
	if key == "":
		return null
	if _textures.has(key):
		return _textures[key]
	_textures[key] = null
	var path := ProjectSettings.globalize_path(_dir.path_join("textures").path_join(key + ".png"))
	if not FileAccess.file_exists(path):
		return null
	var image := Image.load_from_file(path)
	if image == null:
		return null
	image.generate_mipmaps()
	var tex := ImageTexture.create_from_image(image)
	_textures[key] = tex
	return tex


func _model(name: String) -> Node3D:
	var key := name.to_lower()
	if key == "":
		return null
	if _models.has(key):
		return _models[key]
	_models[key] = null
	# Battlefront's ordnance by name, or an item's own model (a grenade or
	# mine from Galaxies), by its path under imported_assets.
	var path := ProjectSettings.globalize_path(_dir.path_join("models").path_join(key + ".gltf"))
	if key.ends_with(".gltf"):
		path = ProjectSettings.globalize_path(_dir.get_base_dir().path_join(name))
	if not FileAccess.file_exists(path):
		return null
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(path, state) != OK:
		return null
	var scene := document.generate_scene(state) as Node3D
	if scene != null:
		_models[key] = scene
	return scene


# Two perpendicular unit quads along Z (-0.5..+0.5): U runs along the bolt's
# length (tail -> nose), matching Battlefront's com_sfx_laser_* textures.
# A bolt's strip: a metre along z (u, 0 at its front: -z), a metre across x
# (v); bolt_beam.gdshader turns it to the camera about z, so its bounds are
# a cube.
static func _build_beam_mesh() -> ArrayMesh:
	var tool := SurfaceTool.new()
	tool.begin(Mesh.PRIMITIVE_TRIANGLES)
	var quad := [Vector3(-0.5, 0, -0.5), Vector3(-0.5, 0, 0.5), Vector3(0.5, 0, 0.5), Vector3(0.5, 0, -0.5)]
	var uvs := [Vector2(0, 0), Vector2(1, 0), Vector2(1, 1), Vector2(0, 1)]
	for idx: int in [0, 1, 2, 0, 2, 3]:
		tool.set_uv(uvs[idx])
		tool.add_vertex(quad[idx])
	var mesh := tool.commit()
	mesh.custom_aabb = AABB(Vector3(-0.5, -0.5, -0.5), Vector3.ONE)
	return mesh


# Soft charred scorch mark texture (64x64 RGBA) for bolt hits and blasts.
static func _build_scorch_texture() -> ImageTexture:
	var size := 64
	var image := Image.create(size, size, false, Image.FORMAT_RGBA8)
	var half := size * 0.5
	for y in size:
		for x in size:
			var dx := (x + 0.5 - half) / half
			var dy := (y + 0.5 - half) / half
			var r := sqrt(dx * dx + dy * dy)
			var angle := atan2(dy, dx)
			var jag := 0.08 * sin(angle * 7.0) + 0.05 * cos(angle * 13.0 + 1.2)
			var d := clampf(r + jag, 0.0, 1.0)
			var alpha := pow(maxf(0.0, 1.0 - d), 1.8)
			var shade := lerpf(0.04, 0.14, d)
			image.set_pixel(x, y, Color(shade, shade * 0.92, shade * 0.85, alpha))
	image.generate_mipmaps()
	return ImageTexture.create_from_image(image)


# Soft round smoke/puff fallback texture (64x64 RGBA) so a missing particle
# texture never falls back to a hard-edged square quad.
static func _build_puff_texture() -> ImageTexture:
	var size := 64
	var image := Image.create(size, size, false, Image.FORMAT_RGBA8)
	var half := size * 0.5
	for y in size:
		for x in size:
			var dx := (x + 0.5 - half) / half
			var dy := (y + 0.5 - half) / half
			var r := sqrt(dx * dx + dy * dy)
			var angle := atan2(dy, dx)
			var wisp := 0.08 * sin(angle * 5.0 + 0.7) + 0.06 * cos(angle * 3.0 - 0.5)
			var d := clampf(r + wisp * r, 0.0, 1.0)
			var alpha := pow(maxf(0.0, 1.0 - d), 2.2)
			var shade := lerpf(0.95, 0.65, d)
			image.set_pixel(x, y, Color(shade, shade, shade, alpha))
	image.generate_mipmaps()
	return ImageTexture.create_from_image(image)
