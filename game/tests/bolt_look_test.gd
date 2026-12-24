extends SceneTree

# Blaster bolts' look (rendering/bf2_effects.gd style_bolt, bolt_beam.gdshader,
# bolt_head.gdshader):
# 1. A bolt is a camera-facing beam and glow on Battlefront's texture, a head
#    at its front and a trail; a grenade drawn as a bolt has no trail.
# 2. The trail grows from the gun as the bolt flies, to TAIL_LENGTH m, behind it.
# 3. A beam (spawn_beam) has no head, trail or light.
# 4. Bolt Lights: the BOLT_LIGHTS bolts nearest the camera carry a light of
#    their colour; none with Lighting.bolt_lights off, none for a spectator's
#    (ghost) bolt, which is drawn faint; freed bolts let theirs go.
# 5. Ultra: the core and head brighter (ULTRA_BOLT_BOOST).
# 6. Rendered (not headless): a bolt seen from behind and from the side draws.
# Run: godot --headless --path game --script res://tests/bolt_look_test.gd

const Effects = preload("res://rendering/bf2_effects.gd")
const Lighting = preload("res://rendering/lighting.gd")

var _failures := 0
var _ran := false


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	if not _ran:
		_ran = true
		_run.call_deferred()
	return false


func _shader_of(node: Node, part: String) -> Shader:
	var mesh := node.get_node_or_null(part) as MeshInstance3D
	var mat := mesh.material_override as ShaderMaterial if mesh != null else null
	return mat.shader if mat != null else null


func _run() -> void:
	var world := Node3D.new()
	root.add_child(world)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.current = true
	camera.position = Vector3(0, 1.6, 0)
	var effects := Effects.new(world, "res://imported_assets/effects")
	Lighting.bolt_lights = true
	Lighting.set_quality(Lighting.HIGH)
	var red := Color(1.0, 0.2, 0.15)

	# 1.
	var bolt := effects.make_projectile({"kind": "bolt", "texture": "com_sfx_laser_red", "color": red,
			"length": 1.2, "width": 0.06})
	for part: String in ["Core", "Glow", "Tail"]:
		_check(_shader_of(bolt, part) == Effects.BEAM_SHADER, part + " is the camera-facing beam")
	_check(_shader_of(bolt, "Head") == Effects.HEAD_SHADER, "the head is the round glow")
	var core := bolt.get_node("Core") as MeshInstance3D
	var head := bolt.get_node("Head") as MeshInstance3D
	_check(head.position.z < 0.0 and is_equal_approx(head.position.z, -core.scale.z * 0.5), "the head at the bolt's front")
	var textured: Variant = (core.material_override as ShaderMaterial).get_shader_parameter("use_texture")
	_check(textured == true, "Battlefront's bolt texture on the beam")
	var grenade := effects.make_projectile({"kind": "grenade", "color": red})
	_check(not bool(grenade.get_node("Tail").get_meta("trailing", true)), "a grenade drawn as a bolt has no trail")

	# 2. Fired from the camera, flying away down -z.
	var tail := bolt.get_node("Tail") as MeshInstance3D
	effects.place_projectile(bolt, Vector3(0, 1.6, -0.5), Vector3(0, 0, -300), 0.016)
	_check(not tail.visible, "no trail as it leaves the gun")
	effects.place_projectile(bolt, Vector3(0, 1.6, -4.0), Vector3(0, 0, -300), 0.016)
	_check(tail.visible and tail.scale.z > 2.0 and tail.scale.z < 3.5, "the trail grows (%.2f m)" % tail.scale.z)
	_check(tail.position.z > core.scale.z * 0.5 - 0.01, "behind the bolt")
	effects.place_projectile(bolt, Vector3(0, 1.6, -60.0), Vector3(0, 0, -300), 0.016)
	_check(is_equal_approx(tail.scale.z, Effects.TAIL_LENGTH), "at most TAIL_LENGTH m (%.2f)" % tail.scale.z)

	# 3.
	effects.spawn_beam(Vector3(5, 1, 0), Vector3(5, 1, -20), {"color": red, "beam_time": 0.5})
	var beams := 0
	for child: Node in world.get_children():
		if child.has_meta("beam"):
			beams += 1
			_check(not (child.get_node("Head") as Node3D).visible and not (child.get_node("Tail") as Node3D).visible,
					"a beam has no head or trail")
	_check(beams == 1, "the beam drawn")

	# 4. One bolt in flight, then 40 more at 2 m steps away from the camera.
	effects.update(0.016)
	_check(effects.bolt_lights_lit() == 1, "one bolt, one light (%d)" % effects.bolt_lights_lit())
	var far: Array[Node3D] = []
	for i in 40:
		var b := effects.make_projectile({"kind": "bolt", "color": Color(0.2, 1.0, 0.3), "length": 1.0, "width": 0.05})
		effects.place_projectile(b, Vector3(3, 1.6, -10.0 - 2.0 * i), Vector3(0, 0, -300), 0.016)
		far.append(b)
	var ghost := effects.make_projectile({"kind": "bolt", "color": red, "ghost": true})
	effects.place_projectile(ghost, Vector3(0, 1.6, -1.0), Vector3(0, 0, -300), 0.016)
	effects.update(0.016)
	_check(effects.bolt_lights_lit() == Effects.BOLT_LIGHTS, "%d of 41 bolts lit (%d)"
			% [Effects.BOLT_LIGHTS, effects.bolt_lights_lit()])
	var lit_far := false
	var lit_ghost := false
	for child: Node in world.get_children():
		var lamp := child as OmniLight3D
		if lamp != null and lamp.visible:
			lit_far = lit_far or lamp.global_position.distance_to(far[-1].global_position) < 0.01
			lit_ghost = lit_ghost or lamp.global_position.distance_to(ghost.global_position) < 0.01
	_check(not lit_far, "the farthest bolt has no light")
	_check(not lit_ghost, "a spectator's bolt has no light")
	var faded: Variant = (ghost.get_node("Core") as GeometryInstance3D).get_instance_shader_parameter("fade")
	_check(faded != null and is_equal_approx(float(faded), 1.0 - Effects.GHOST_TRANSPARENCY),
			"a spectator's bolt drawn faint (%s)" % faded)
	Lighting.bolt_lights = false
	effects.update(0.016)
	_check(effects.bolt_lights_lit() == 0, "Bolt Lights off: none lit")
	Lighting.bolt_lights = true
	for b: Node3D in far:
		b.free()
	effects.update(0.016)
	_check(effects.bolt_lights_lit() == 1, "the freed bolts let theirs go (%d)" % effects.bolt_lights_lit())

	# 5.
	Lighting.set_quality(Lighting.ULTRA)
	var bright := effects.make_projectile({"kind": "bolt", "texture": "com_sfx_laser_red", "color": red})
	var energy := float((bright.get_node("Core") as MeshInstance3D).material_override.get_shader_parameter("energy"))
	_check(is_equal_approx(energy, Effects.BOLT_EMISSION * Effects.ULTRA_BOLT_BOOST), "Ultra: a brighter core (%.2f)" % energy)
	Lighting.set_quality(Lighting.HIGH)

	# 6.
	if DisplayServer.get_name() != "headless":
		bolt.position = Vector3(0, 1.6, -6.0)
		for i in 4:
			await process_frame
		var args := OS.get_cmdline_user_args()
		if args.size() > 0:
			root.get_texture().get_image().save_png(args[0] + "behind.png")
			camera.position = Vector3(6, 1.6, -6.0)
			camera.look_at(Vector3(0, 1.6, -6.0))
			for i in 4:
				await process_frame
			root.get_texture().get_image().save_png(args[0] + "side.png")

	effects.clear()
	print("bolt_look_test: ", "ok" if _failures == 0 else "%d failed" % _failures)
	quit(0 if _failures == 0 else 1)
