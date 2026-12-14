# Where a frame's time goes: a hosted session (the open world at a spot, or a
# queued battle as a player gets one), measured as it stands and then with
# one thing at a time taken away (the HUD, the sun's shadows, the screen-space
# passes, the flora, the town, the people, the session's own script).
#
#   godot --path game --script res://tools/perf_probe.gd -- world  <scratch_prefix> <bake> <hub.ini> <x> <z> [settle_s]
#   godot --path game --script res://tools/perf_probe.gd -- battle <scratch_prefix> <battlefield.ini> [settle_s] [side] [mode]
#
# mode: the game mode queued for (conquest; e.g. orbital for Orbital Assault).
# SWBFO_PROBE_SHOTS="x,y,z>x,y,z;..." (camera position > the point it looks
# at, game coordinates) first saves a screenshot from each, a camera of the
# probe's own: <scratch_prefix>shot01.png, ...
#
# e.g. world  E:/perf/me_ imported_assets/terrain/tatooine hubs/mos_eisley.ini 3500 -4800
#      battle E:/perf/kam_ battlefields/kamino.ini
#
# Windowed at 1920x1080 with vsync off (the player's own settings otherwise);
# the scratch prefix takes its database (and a battle's hub file).
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const Lighting = preload("res://rendering/lighting.gd")

var _mode := ""
var _out := ""
var _session: GameSession
var _t := 0.0
var _frames := 0
var _settle := 16.0
var _busy := false
var _queued := false
var _live_at := -1.0
var _side := 0
var _queue_mode := "conquest"
var _windowed := false


func _initialize() -> void:
	var a := OS.get_cmdline_user_args()
	_mode = a[0]
	_out = a[1]
	var cfg := {
		"bake": a[2] if _mode == "world" else "imported_assets/terrain/tatooine",
		"host": 0,
		"name": "Profiler",
		"species": "human",
		"gender": "male",
		"appearance": "{}",
		"return_to_menu": false,
	}
	if _mode == "world":
		cfg["hub"] = a[3]
		cfg["spawn"] = Vector2(float(a[4]), float(a[5]))
		cfg["solo"] = true
		cfg["db"] = _out + "world.sqlite"
		if a.size() > 6:
			_settle = float(a[6])
	else:
		var field := ProjectSettings.globalize_path("res://" + a[2])
		var hub_path := _out + "hub.ini"
		var hub := FileAccess.open(hub_path, FileAccess.WRITE)
		hub.store_string("\n".join([
			"[hub]", "Name = Mos Eisley", "Spawn = 3500 -4800", "Radius = 700",
			"Sides = Rebellion, Empire, Republic, Separatists",
			"TeamSize = 12", "QueueTime = 2",
			"Battlefield = " + field,
			"[recruiter]", "Name = War Terminal", "Type = both", "Position = 3500 -4795", ""]))
		hub.close()
		cfg["hub"] = hub_path
		cfg["galaxy"] = ""
		cfg["bot"] = "conquest"
		cfg["db"] = _out + "battle.sqlite"
		_settle = float(a[3]) if a.size() > 3 else 10.0
		_side = int(a[4]) if a.size() > 4 else 0
		_queue_mode = a[5] if a.size() > 5 else "conquest"
	for suffix: String in ["", "-wal", "-shm"]:
		DirAccess.remove_absolute(str(cfg["db"]) + suffix)
	GameSession.pending_config = cfg
	_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
	root.add_child(_session)


func _process(delta: float) -> bool:
	_frames += 1
	_t += delta
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE  # (never the desktop's mouse)
	var client: Object = _session.get_client() if _session else null
	if client == null or not client.is_spawned():
		if _t > 180:
			print("never spawned")
			quit(1)
		return false
	if not _windowed:
		_windowed = true
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_WINDOWED)
		DisplayServer.window_set_flag(DisplayServer.WINDOW_FLAG_BORDERLESS, true)
		DisplayServer.window_set_size(Vector2i(1920, 1080))
		DisplayServer.window_set_position(Vector2i(0, 0))
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
		Engine.max_fps = 0
		RenderingServer.viewport_set_measure_render_time(root.get_viewport_rid(), true)
	if _busy:
		return false
	if _mode == "world":
		if _t >= _settle:
			_busy = true
			_probe_world()
	else:
		if not _queued:
			_queued = true
			client.queue(_side, _queue_mode)
		var m: Dictionary = client.get_match()
		if m.is_empty():
			if _t > 240:
				print("never got a battle")
				quit(1)
			return false
		if str(m.get("phase", "")) == "live" and _live_at < 0:
			_live_at = _t
		if _live_at >= 0 and _t > _live_at + _settle:
			_busy = true
			_probe_battle()
	return false


# A few seconds' frames: how long each took, and what of it was the scripts',
# the renderer's on the CPU, and the GPU's.
func _measure(label: String, seconds := 2.5) -> float:
	for i in 25:
		await process_frame
	var vp := root.get_viewport_rid()
	var n := 0
	var proc := 0.0
	var cpu := 0.0
	var gpu := 0.0
	var worst := 0.0
	var t0 := Time.get_ticks_usec()
	var last := t0
	while Time.get_ticks_usec() - t0 < seconds * 1e6:
		await process_frame
		var now := Time.get_ticks_usec()
		worst = maxf(worst, (now - last) / 1000.0)
		last = now
		n += 1
		proc += Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0
		cpu += RenderingServer.viewport_get_measured_render_time_cpu(vp) + RenderingServer.get_frame_setup_time_cpu()
		gpu += RenderingServer.viewport_get_measured_render_time_gpu(vp)
	var ms := (Time.get_ticks_usec() - t0) / 1000.0 / n
	print("%-34s %6.1f fps %6.2f ms (worst %5.1f) | script %5.2f  render cpu %5.2f  gpu %5.2f | draws %5d (shadow %5d)  objects %5d  tris %8d" % [
			label, 1000.0 / ms, ms, worst, proc / n, cpu / n, gpu / n,
			root.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_DRAW_CALLS_IN_FRAME),
			root.get_render_info(Viewport.RENDER_INFO_TYPE_SHADOW, Viewport.RENDER_INFO_DRAW_CALLS_IN_FRAME),
			root.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_OBJECTS_IN_FRAME),
			root.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_PRIMITIVES_IN_FRAME)
			+ root.get_render_info(Viewport.RENDER_INFO_TYPE_SHADOW, Viewport.RENDER_INFO_PRIMITIVES_IN_FRAME)])
	return ms


# What's in the tree, by class.
func _census() -> void:
	var counts := {}
	var stack: Array[Node] = [root]
	var shadowed := 0
	var playing := 0
	while not stack.is_empty():
		var node: Node = stack.pop_back()
		var cls := node.get_class()
		counts[cls] = int(counts.get(cls, 0)) + 1
		if node is Light3D and (node as Light3D).shadow_enabled and (node as Light3D).visible:
			shadowed += 1
		if node is AnimationPlayer and (node as AnimationPlayer).is_playing():
			playing += 1
		for child in node.get_children():
			stack.append(child)
	var names := counts.keys()
	names.sort_custom(func(x: String, y: String) -> bool: return int(counts[x]) > int(counts[y]))
	var parts := PackedStringArray()
	for name: String in names.slice(0, 22):
		parts.append("%s %d" % [name, counts[name]])
	print("nodes ", Performance.get_monitor(Performance.OBJECT_NODE_COUNT), ": ", ", ".join(parts))
	print("lights with shadows ", shadowed, ", animation players playing ", playing,
			", video memory %.0f MB" % (Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576.0),
			", window ", root.size, ", lighting quality ", Lighting.quality_name(Lighting.quality))


func _hud(on: bool) -> void:
	var stack: Array[Node] = [_session]
	while not stack.is_empty():
		var node: Node = stack.pop_back()
		if node is CanvasLayer:
			(node as CanvasLayer).visible = on
		for child in node.get_children():
			stack.append(child)


func _env() -> Environment:
	return Lighting._environment


# The world's children that aren't its ground, flora, sky or lights: a town's
# buildings and props (a battle map's objects).
func _placed() -> Array[Node3D]:
	var out: Array[Node3D] = []
	for child: Node in (_session._world as Node).get_children():
		if child is Node3D and not (child is Light3D) and child != _session._terrain_streamer \
				and child != _session._flora and (child as Node3D).visible:
			out.append(child as Node3D)
	return out


func _show(nodes: Array, on: bool) -> void:
	for node: Variant in nodes:
		if is_instance_valid(node):
			(node as Node3D).visible = on


func _people() -> Array[Node3D]:
	var out: Array[Node3D] = []
	for character: Dictionary in (_session._remotes as Dictionary).values():
		if is_instance_valid(character.get("model")) and (character["model"] as Node3D).visible:
			out.append(character["model"] as Node3D)
	return out


func _common(tag: String) -> void:
	var env := _env()
	var sun: DirectionalLight3D = Lighting._sun
	await _measure(tag + "as played")
	_hud(false)
	await _measure(tag + "no HUD")
	_hud(true)
	sun.shadow_enabled = false
	await _measure(tag + "no sun shadows")
	sun.shadow_enabled = true
	var ssao := env.ssao_enabled
	var ssil := env.ssil_enabled
	env.ssao_enabled = false
	await _measure(tag + "no SSAO")
	env.ssao_enabled = ssao
	env.ssil_enabled = false
	await _measure(tag + "no SSIL")
	env.ssil_enabled = ssil
	env.glow_enabled = false
	await _measure(tag + "no glow")
	env.glow_enabled = true
	var vol := env.volumetric_fog_enabled
	env.volumetric_fog_enabled = false
	await _measure(tag + "no volumetric fog (was %s)" % ("on" if vol else "off"))
	env.volumetric_fog_enabled = vol
	root.scaling_3d_scale = 0.5
	await _measure(tag + "half resolution")
	root.scaling_3d_scale = 1.0
	for q: int in [Lighting.MEDIUM, Lighting.LOW]:
		Lighting.set_quality(q)
		await _measure(tag + "lighting " + Lighting.quality_name(q))
	Lighting.set_quality(Lighting.HIGH)
	# From here the session stands still (nothing puts back what's hidden).
	_session.set_process(false)
	_session.set_physics_process(false)
	await _measure(tag + "session script off")
	var people := _people()
	_show(people, false)
	await _measure(tag + "  and no people (%d)" % people.size())
	_show(people, true)
	var placed := _placed()
	_show(placed, false)
	await _measure(tag + "  and no placed objects (%d)" % placed.size())
	_show(placed, true)
	if _session._flora != null:
		(_session._flora as Node3D).visible = false
		await _measure(tag + "  and no flora")
		(_session._flora as Node3D).visible = true
	if _session._terrain_streamer != null:
		(_session._terrain_streamer as Node3D).visible = false
		await _measure(tag + "  and no terrain")
		(_session._terrain_streamer as Node3D).visible = true
	_show(people, false)
	_show(placed, false)
	sun.shadow_enabled = false
	env.ssao_enabled = false
	env.ssil_enabled = false
	_hud(false)
	await _measure(tag + "  bare: ground and sky only")


func _probe_world() -> void:
	await _shots()
	_census()
	# Around, to find the heaviest view.
	var worst_yaw := 0.0
	var worst_ms := 0.0
	for i in 4:
		_session._yaw = TAU * i / 4.0
		_session._pitch = -0.05
		var ms: float = await _measure("looking %d deg" % (90 * i), 1.5)
		if ms > worst_ms:
			worst_ms = ms
			worst_yaw = _session._yaw
	_session._yaw = worst_yaw
	await _common("")
	quit(0)


func _probe_battle() -> void:
	await _shots()
	_census()
	await _measure("battle", 3.0)
	await _common("")
	quit(0)


# SWBFO_PROBE_SHOTS' views, each from a camera of our own (then the game's again).
func _shots() -> void:
	var spec := OS.get_environment("SWBFO_PROBE_SHOTS")
	if spec == "":
		return
	var game_camera := root.get_viewport().get_camera_3d()
	var camera := Camera3D.new()
	camera.far = 16000
	camera.fov = 70
	_session.add_child(camera)
	camera.make_current()
	var n := 0
	for view: String in spec.split(";", false):
		var ends := view.split(">")
		var from := ends[0].split_floats(",")
		var to := ends[1].split_floats(",")
		camera.global_position = Vector3(from[0], from[1], from[2])
		camera.look_at(Vector3(to[0], to[1], to[2]), Vector3.UP)
		for i in 30:
			await process_frame
		n += 1
		var path := _out + "shot%02d.png" % n
		root.get_viewport().get_texture().get_image().save_png(path)
		print("shot ", path)
	camera.queue_free()
	if game_camera != null:
		game_camera.make_current()
