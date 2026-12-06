# Draws a Galaxies particle effect (steam, smoke, a campfire) as swgtool
# describes it (tools/swg/particle_export.h): each emitter a CPUParticles3D,
# its particles rising (straight up, spread by its angle) from a disc of its
# radius, at its rate, living their lifetime, under its share of gravity
# (below 0, they rise), in its colors and alpha over their life, growing
# by its size curve, its texture a sprite sheet if it's one, alpha blended
# or added. A particle's speed over its life is drawn as its average (no
# curve for it here). Already running when it's made (preprocessed). An
# emitter whose particles carry effects is a carrier node too
# (swg_particle_carrier.gd; its own particles aren't drawn if they can't be
# seen): what moves its emitters, stops and restarts them goes by
# is_emitter.
extends RefCounted

const Carrier = preload("res://rendering/swg_particle_carrier.gd")
const MAX_PARTICLES := 400  # per emitter


# A node holding the effect's emitters, or null if it can't be read.
static func load_effect(path: String) -> Node3D:
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	if not parsed is Dictionary:
		printerr("cannot read ", path)
		return null
	var effect := Node3D.new()
	effect.name = path.get_file().get_basename()
	var dir := path.get_base_dir()
	for emitter: Dictionary in parsed.get("emitters", []):
		var attach: Array = emitter.get("attach", [])
		if not attach.is_empty():
			effect.add_child(_carrier(emitter, dir))
			if _unseen(emitter):
				continue
		effect.add_child(_emitter(emitter, dir))
	return effect


# One of a loaded effect's emitters (a CPUParticles3D or a carrier): each
# has emitting, preprocess, lifetime and restart().
static func is_emitter(node: Node) -> bool:
	return node is CPUParticles3D or node is Carrier


static func _carrier(e: Dictionary, dir: String) -> Node3D:
	var carrier := Carrier.new()
	carrier.name = (String(e.get("name", "emitter")) + " carrier").validate_node_name()
	carrier.rate = float(e.get("rate", 1))
	var life: Array = e.get("lifetime", [1, 1])
	carrier.life = Vector2(maxf(0.05, float(life[0])), maxf(0.05, float(life[1])))
	carrier.shape = float(e.get("shape", 0))
	var attach := PackedStringArray()
	var linger := 0.0
	for file: String in e.get("attach", []):
		attach.append(dir.path_join(file))
		var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(dir.path_join(file)))
		if parsed is Dictionary:
			for carried: Dictionary in parsed.get("emitters", []):
				linger = maxf(linger, float((carried.get("lifetime", [1, 1]) as Array)[1]))
	carrier.attach = attach
	carrier.lifetime = linger
	carrier.preprocess = carrier.life.y
	return carrier


# Whether an emitter's particles are never seen (alpha 0 all their life).
static func _unseen(e: Dictionary) -> bool:
	var alpha: Array = e.get("alpha", [])
	if alpha.is_empty():
		return false
	for point: Array in alpha:
		if float(point[1]) > 0.0:
			return false
	return true


# Spreads an effect's emitters over a disc `radius` across (those that
# spread over one at all: an entertainer's colored lights' bulbs over its
# audience), more of them by as many times as it's wider (not by its area:
# as thick as on its own disc, a 14 m audience was a carpet of lights).
static func widen(effect: Node3D, radius: float) -> void:
	for node: Node in effect.get_children():
		var particles := node as CPUParticles3D
		if particles == null or particles.emission_shape != CPUParticles3D.EMISSION_SHAPE_RING:
			continue
		var was := particles.emission_ring_radius
		if was <= 0.0 or radius <= was:
			continue
		particles.emission_ring_radius = radius
		particles.amount = clampi(roundi(particles.amount * radius / was), 1, MAX_PARTICLES)


static func _emitter(e: Dictionary, dir: String) -> CPUParticles3D:
	var particles := CPUParticles3D.new()
	particles.name = String(e.get("name", "emitter")).validate_node_name()
	var life: Array = e.get("lifetime", [1, 1])
	var low := maxf(0.05, float(life[0]))
	var high := maxf(low, float(life[1]))
	particles.lifetime = high
	particles.lifetime_randomness = 1.0 - low / high
	particles.amount = clampi(ceili(float(e.get("rate", 1)) * high), 1, MAX_PARTICLES)
	particles.preprocess = high
	particles.local_coords = false
	var radius := float(e.get("radius", 0))
	if radius > 0:
		particles.emission_shape = CPUParticles3D.EMISSION_SHAPE_RING
		particles.emission_ring_axis = Vector3.UP
		particles.emission_ring_radius = radius
		particles.emission_ring_inner_radius = 0.0
		particles.emission_ring_height = 0.0
	particles.direction = Vector3.UP
	particles.spread = clampf(float(e.get("spread", 0)), 0, 180)
	var speed := float(e.get("speed", 0)) * _mean(e.get("speed_scale", []), 1.0)
	particles.initial_velocity_min = speed
	particles.initial_velocity_max = speed
	particles.gravity = Vector3(0, -9.8 * float(e.get("gravity", 0)), 0)
	particles.color_ramp = _ramp(e.get("color", []), e.get("alpha", []))

	# Size over life: the curve's largest is the particle's scale.
	var size: Array = e.get("size", [])
	var largest := 0.0
	for point: Array in size:
		largest = maxf(largest, float(point[1]))
	if largest > 0:
		particles.scale_amount_min = largest
		particles.scale_amount_max = largest
		var curve := Curve.new()
		for point: Array in size:
			curve.add_point(Vector2(clampf(float(point[0]), 0, 1), float(point[1]) / largest))
		particles.scale_amount_curve = curve

	var quad := QuadMesh.new()
	quad.material = _material(e, dir)
	particles.mesh = quad
	var frames := int(e.get("frames", 1))
	var fps := float(e.get("fps", -1))
	if frames > 1 and fps > 0:
		# Godot's speed 1 plays the sheet once over a particle's life.
		particles.anim_speed_min = fps * high / frames
		particles.anim_speed_max = particles.anim_speed_min
	return particles


static func _material(e: Dictionary, dir: String) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.billboard_mode = BaseMaterial3D.BILLBOARD_PARTICLES
	# Without it a billboard drops the particle's scale: every particle 1 m
	# across whatever its size curve, and a slot not yet emitted (scale 0,
	# black) a black square at the effect's origin.
	material.billboard_keep_scale = true
	material.vertex_color_use_as_albedo = true
	material.vertex_color_is_srgb = true
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	if String(e.get("blend", "alpha")) == "add":
		material.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	var grid := int(e.get("grid", 1))
	material.particles_anim_h_frames = grid
	material.particles_anim_v_frames = grid
	material.particles_anim_loop = false
	var texture := String(e.get("texture", ""))
	if texture != "":
		var image := Image.new()
		var bytes := FileAccess.get_file_as_bytes(dir.path_join(texture))
		if not bytes.is_empty() and image.load_png_from_buffer(bytes) == OK:
			image.generate_mipmaps()
			material.albedo_texture = ImageTexture.create_from_image(image)
	return material


# Colors (t, r, g, b) and alphas (t, a) over a particle's life, as one
# gradient: a stop wherever either has a point.
static func _ramp(colors: Array, alphas: Array) -> Gradient:
	var times: Array[float] = []
	for point: Array in colors + alphas:
		var t := clampf(float(point[0]), 0, 1)
		if not times.has(t):
			times.append(t)
	times.sort()
	var gradient := Gradient.new()
	if times.is_empty():
		return gradient
	var offsets := PackedFloat32Array()
	var stops := PackedColorArray()
	for t in times:
		var rgb := _sample(colors, t, [1.0, 1.0, 1.0])
		var a: float = _sample(alphas, t, [1.0])[0]
		offsets.append(t)
		stops.append(Color(rgb[0], rgb[1], rgb[2], a))
	gradient.offsets = offsets
	gradient.colors = stops
	return gradient


# A curve's values at t (linear between its points; [t, values...] each).
static func _sample(points: Array, t: float, fallback: Array) -> Array:
	if points.is_empty():
		return fallback
	var before: Array = points[0]
	if t <= float(before[0]):
		return before.slice(1)
	for point: Array in points:
		if float(point[0]) >= t:
			var span := float(point[0]) - float(before[0])
			var f := 0.0 if span <= 0 else (t - float(before[0])) / span
			var out := []
			for i in range(1, point.size()):
				out.append(lerpf(float(before[i]), float(point[i]), f))
			return out
		before = point
	return (points[points.size() - 1] as Array).slice(1)


static func _mean(points: Array, fallback: float) -> float:
	if points.is_empty():
		return fallback
	var sum := 0.0
	for point: Array in points:
		sum += float(point[1])
	return sum / points.size()
