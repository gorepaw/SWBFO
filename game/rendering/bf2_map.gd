# Draws a Battlefront II map exported with bf2tool export-map: its terrain's
# texture layers, its objects' models, its sky dome, fog, mist, water and
# lights. `prefix`
# is the export's bake prefix (e.g. imported_assets/maps/dag1/dag1); models,
# textures and maps are relative to its folder.
extends RefCounted

const TERRAIN_SHADER = preload("res://rendering/bf2_terrain.gdshader")
const SUNLIT_TERRAIN_SHADER = preload("res://rendering/bf2_terrain_sunlit.gdshader")
const WATER_SHADER = preload("res://rendering/bf2_water.gdshader")
const FOG_CLOUD_SHADER = preload("res://rendering/bf2_fog_cloud.gdshader")
const ModelTemplates = preload("res://rendering/model_templates.gd")
const RoomLights = preload("res://rendering/room_lights.gd")
const BakedLights = preload("res://rendering/baked_lights.gd")
const MAX_LAYERS := 8
const LAYER_SIZE := 512
# Battlefront draws its sky's models (a few meters across, or hundreds:
# Mygeeto's) around the camera at infinity, each over the one before. Here
# the dome is SKY_DOME_RADIUS away and each later model a little nearer,
# every one scaled to its own size: about the camera, that changes nothing
# of how it looks.
const SKY_DOME_RADIUS := 12000.0  # m, within the camera's far plane
const SKY_LAYER_STEP := 0.04     # each later model this much nearer
const SKY_FIRST_PRIORITY := -120  # drawn before the map's other blended surfaces


const POWERUPS := &"bf2_powerups"  # the health and ammo droids' nodes (meta "powerup": export-map's)
const DROID_TURN_TIME := 1.2       # s the health droid turns before it waits (ASSUMPTION)
const DROID_TURN_RANGE := 1.2      # radians either way of where it was placed it looks
const GONK_ROCK_RATE := 1.6        # rocks a second, the ammo droid shifting from foot to foot
const DESTRUCTIBLES := &"bf2_destructibles"  # what can be destroyed (meta "bf2_destructible": export-map's; "wreck": its wreck's node or null)
const ANIMATED := &"bf2_animated"  # objects world animations move (meta "world_animation", "rest", "phase")
const DOORS := &"bf2_doors"  # doors' nodes (meta "bf2_door": export-map's; "player": their AnimationPlayer)


static func is_bf2(meta: Dictionary) -> bool:
	return meta.has("terrain_layers")


static func build_terrain_material(prefix: String, meta: Dictionary) -> Material:
	var dir := _dir(prefix)
	var images: Array[Image] = []
	var scales := PackedFloat32Array()
	for layer: Dictionary in meta["terrain_layers"]:
		if images.size() == MAX_LAYERS:
			printerr("terrain: only the first ", MAX_LAYERS, " texture layers are drawn")
			break
		var image: Image = null
		if layer["texture"] != "":
			image = Image.load_from_file(dir.path_join(layer["texture"]))
		if image == null:
			image = Image.create(4, 4, false, Image.FORMAT_RGBA8)
			image.fill(Color(0.35, 0.33, 0.25))
		image.convert(Image.FORMAT_RGBA8)
		image.resize(LAYER_SIZE, LAYER_SIZE)
		image.generate_mipmaps()
		images.append(image)
		scales.append(maxf(float(layer["scale"]), 0.01))
	scales.resize(MAX_LAYERS)
	var textures := Texture2DArray.new()
	textures.create_from_images(images)

	var material := ShaderMaterial.new()
	# A sun that isn't baked into the lighting lights the terrain as it's drawn.
	var sun: Dictionary = meta.get("environment", {}).get("sun", {})
	material.shader = SUNLIT_TERRAIN_SHADER if not sun.is_empty() and not sun.get("baked", true) \
			else TERRAIN_SHADER
	material.set_shader_parameter("layers", textures)
	material.set_shader_parameter("layer_scale", scales)
	material.set_shader_parameter("layer_count", images.size())
	var splats: Array = meta["splat_maps"]
	for i in 2:
		if i < splats.size():
			material.set_shader_parameter("splat%d" % i, _texture(dir.path_join(splats[i])))
	material.set_shader_parameter("light_map", _texture(dir.path_join(meta["light_map"])))
	material.set_shader_parameter("map_origin", Vector2(meta["origin_x"], meta["origin_z"]))
	material.set_shader_parameter("map_spacing", float(meta["spacing"]))
	material.set_shader_parameter("map_samples", int(meta["samples"]))
	var cuts := _cuts_texture(prefix)
	if cuts != null:
		material.set_shader_parameter("cuts", cuts)
		material.set_shader_parameter("cut_count", cuts.get_height())
	return material


# The terrain's cuts (<prefix>.cuts, bf2tool export-map: a line per cut, its
# bounding sphere's center x y z and radius, then its planes' nx ny nz d, game
# space) as a float texture for the shader: a row per cut, its first texel
# (center x, center z, radius, plane count), then a texel per plane. Null
# without cuts.
static func _cuts_texture(prefix: String) -> ImageTexture:
	var file := FileAccess.open(prefix + ".cuts", FileAccess.READ)
	if file == null:
		return null
	var rows: Array[PackedFloat32Array] = []
	var width := 1
	while not file.eof_reached():
		var line := file.get_line().strip_edges()
		if line == "" or line.begins_with("#"):
			continue
		var numbers := PackedFloat32Array()
		for field in line.split(" ", false):
			numbers.append(float(field))
		var planes := (numbers.size() - 4) / 4
		var row := PackedFloat32Array([numbers[0], numbers[2], numbers[3] + 0.5, planes])
		row.append_array(numbers.slice(4, 4 + planes * 4))
		rows.append(row)
		width = maxi(width, 1 + planes)
	if rows.is_empty():
		return null
	var data := PackedFloat32Array()
	for row in rows:
		row.resize(width * 4)
		data.append_array(row)
	var image := Image.create_from_data(width, rows.size(), false, Image.FORMAT_RGBAF, data.to_byte_array())
	return ImageTexture.create_from_image(image)


# Places every object that has a model; returns how many.
# `cut` (Orbital Assault's capital ships, capital_ships.gd): only the objects
# inside its box (box_min, box_max), their destructibles and doors renumbered
# by its "destructibles" and "doors" (-1: left behind, not drawn or not
# opening), and `xform` (where parent puts them) moving the explosions'
# centers.
# `loaded` (load_objects): the objects file read and its models loaded ahead,
# off the main thread; the models stay the caller's.
static func add_objects(parent: Node, prefix: String, cut := {}, loaded := {}) -> int:
	var path := prefix + ".objects.json"
	var parsed: Variant = loaded["objects"] if loaded.has("objects") else read_objects(prefix)
	if not parsed is Dictionary:
		printerr("cannot read ", path)
		return 0
	var dir := _dir(prefix)
	var preloaded: Dictionary = loaded.get("models", {})
	var models := {}  # file -> loaded scene (null if it failed)
	var count := 0
	var cutting := not cut.is_empty()
	var box := AABB()
	if cutting:
		box = AABB(cut["box_min"], (cut["box_max"] as Vector3) - (cut["box_min"] as Vector3))
	for object: Dictionary in parsed["objects"]:
		var model: String = object.get("model", "")
		if model == "":
			continue
		if cutting:
			var at: Array = object["position"]
			if not box.has_point(Vector3(at[0], at[1], at[2])):
				continue
			object = _cut_object(object, cut)
			if object.is_empty():
				continue
		if not models.has(model):
			models[model] = _preloaded_model(dir.path_join(model), preloaded)
			BakedLights.mark(models[model])
		if models[model] == null:
			continue
		var node := (models[model] as Node3D).duplicate() as Node3D
		var b: Array = object["basis"]
		var p: Array = object["position"]
		node.basis = Basis(Vector3(b[0], b[3], b[6]), Vector3(b[1], b[4], b[7]), Vector3(b[2], b[5], b[8]))
		node.position = Vector3(p[0], p[1], p[2])
		if object.has("powerup"):
			node.set_meta("powerup", object["powerup"])
			node.set_meta("placed", node.basis)
			node.add_to_group(POWERUPS)
		if object.has("door"):
			var door: Dictionary = object["door"]
			var player := node.find_child("AnimationPlayer", true, false) as AnimationPlayer
			if player != null and player.has_animation(str(door["animation"])):
				player.assigned_animation = str(door["animation"])
				player.speed_scale = 0.0
				node.set_meta("bf2_door", door)
				node.set_meta("player", player)
				node.set_meta("open", -1.0)
				node.set_meta("door_dir", 0)
				node.add_to_group(DOORS)
		if object.has("animations"):
			# The one that moves it here: a destroyed object's doing (it plays,
			# or a loop it stops), else a loop playing from the start.
			var chosen: Dictionary = {}
			for animation: Dictionary in object["animations"]:
				if str(animation.get("mode", "")) != "":
					chosen = animation
					break
				if bool(animation.get("start", false)) and chosen.is_empty():
					chosen = animation
			if not chosen.is_empty():
				node.set_meta("world_animation", chosen)
				node.set_meta("rest", node.transform)
				node.set_meta("phase", 0.0)
				node.add_to_group(ANIMATED)
		if object.has("destructible"):
			# Its wreck (DestroyedGeometryName) placed with it, hidden until
			# it's destroyed; the same model: it stays; none: it just goes.
			var spec: Dictionary = object["destructible"]
			var wreck_file := str(spec.get("destroyed_model", ""))
			var wreck: Node3D = null
			if wreck_file != "" and wreck_file != model:
				if not models.has(wreck_file):
					models[wreck_file] = _preloaded_model(dir.path_join(wreck_file), preloaded)
					BakedLights.mark(models[wreck_file])
				if models[wreck_file] != null:
					wreck = (models[wreck_file] as Node3D).duplicate() as Node3D
					wreck.transform = node.transform
					wreck.visible = false
					parent.add_child(wreck)
			node.set_meta("bf2_destructible", spec)
			node.set_meta("dir", dir)  # where its chunks' models are
			node.set_meta("wreck", wreck)
			node.set_meta("keep", wreck_file == model)
			node.set_meta("standing", -1)  # not known yet
			node.add_to_group(DESTRUCTIBLES)
			_destructibles_placed += 1
		parent.add_child(node)
		count += 1
	for file: String in models:
		if models[file] != null and not preloaded.has(dir.path_join(file)):
			(models[file] as Node).free()
	print("placed ", count, " objects (", models.size(), " models) from ", path.get_file())
	return count


static func read_objects(prefix: String) -> Variant:
	return JSON.parse_string(FileAccess.get_file_as_string(prefix + ".objects.json"))


# What add_objects needs for `prefix` under each of `cuts`, read and loaded
# ({objects, models: file -> scene}): safe off the main thread, the scenes
# outside the tree. The caller frees the models (free_models).
static func load_objects(prefix: String, cuts: Array) -> Dictionary:
	var parsed: Variant = read_objects(prefix)
	if not parsed is Dictionary:
		return {}
	var dir := _dir(prefix)
	var models := {}
	for object: Dictionary in parsed["objects"]:
		var model: String = object.get("model", "")
		if model == "":
			continue
		var at: Array = object["position"]
		var inside := cuts.is_empty()
		for cut: Dictionary in cuts:
			var box := AABB(cut["box_min"], (cut["box_max"] as Vector3) - (cut["box_min"] as Vector3))
			inside = inside or box.has_point(Vector3(at[0], at[1], at[2]))
		if not inside:
			continue
		var files := [model, str((object.get("destructible", {}) as Dictionary).get("destroyed_model", ""))]
		for file: String in files:
			if file != "" and not models.has(dir.path_join(file)):
				models[dir.path_join(file)] = _load_model(dir.path_join(file))
	return {"objects": parsed, "models": models}


static func free_models(loaded: Dictionary) -> void:
	for template: Variant in (loaded.get("models", {}) as Dictionary).values():
		if template != null:
			(template as Node).free()
	loaded.clear()


static func _preloaded_model(path: String, preloaded: Dictionary) -> Node3D:
	return preloaded[path] if preloaded.has(path) else _load_model(path)


# An object of a capital ship's space map, as its cut has it here (add_objects):
# its destructible's, door's and animation trigger's indices renumbered, its
# explosion's center moved; empty if its destructible was left behind.
static func _cut_object(object: Dictionary, cut: Dictionary) -> Dictionary:
	var destructibles: PackedInt32Array = cut.get("destructibles", PackedInt32Array())
	var doors: PackedInt32Array = cut.get("doors", PackedInt32Array())
	var renumber := func(index: int, list: PackedInt32Array) -> int:
		return list[index] if index >= 0 and index < list.size() else -1
	var out := object.duplicate(true)
	if out.has("destructible"):
		var spec: Dictionary = out["destructible"]
		spec["index"] = renumber.call(int(spec["index"]), destructibles)
		if int(spec["index"]) < 0:
			return {}
		var c: Array = spec.get("center", [0, 0, 0])
		var moved: Vector3 = (cut["xform"] as Transform3D) * Vector3(c[0], c[1], c[2])
		spec["center"] = [moved.x, moved.y, moved.z]
	if out.has("door"):
		var door: Dictionary = out["door"]
		door["index"] = renumber.call(int(door["index"]), doors)
		if int(door["index"]) < 0:
			out.erase("door")  # (its trigger left behind: it stays shut)
	for animation: Dictionary in out.get("animations", []):
		if animation.has("destructible"):
			animation["destructible"] = renumber.call(int(animation["destructible"]), destructibles)
	return out


# What's been destroyed, as the server says (`health` by the battlefield's
# destructible index; <= 0: destroyed): the wreck in its place. Returns an
# explosion (position, effect, radius) for each seen to go just now, not for
# what was already gone when first seen.
static func update_destructibles(tree: SceneTree, health: PackedFloat32Array) -> Array[Dictionary]:
	var explosions: Array[Dictionary] = []
	if not _destructibles_changed(tree, health, _standing_seen):
		return explosions
	for node: Node3D in tree.get_nodes_in_group(DESTRUCTIBLES):
		var spec: Dictionary = node.get_meta("bf2_destructible")
		var index := int(spec["index"])
		if index >= health.size():
			continue
		var standing := 1 if health[index] > 0.0 else 0
		var was := int(node.get_meta("standing"))
		if standing == was:
			continue
		node.set_meta("standing", standing)
		node.visible = standing == 1 or bool(node.get_meta("keep"))
		var wreck: Node3D = node.get_meta("wreck") if node.has_meta("wreck") else null  # (a null meta is no meta)
		if wreck != null:
			wreck.visible = standing == 0
		if was == 1 and standing == 0:
			var c: Array = spec.get("center", [0, 0, 0])
			explosions.append({"position": Vector3(c[0], c[1], c[2]), "effect": str(spec.get("explosion_effect", "")),
					"sound": str(spec.get("explosion_sound", "")),
					"radius": maxf(2.0, float(spec.get("explosion_radius", 0))),
					"chunks": spec.get("chunks", []), "dir": str(node.get_meta("dir", ""))})
	return explosions


# What can be destroyed smoking, sparking and burning as it's hurt: each of
# its damage effects (Battlefront's DamageEffect) at its hardpoint while its
# health is between the effect's start and stop percent, as `health` says
# (update_destructibles'); `effects` is the game's Bf2Effects.
static func update_damage_effects(tree: SceneTree, health: PackedFloat32Array, effects: RefCounted) -> void:
	if effects == null:
		return
	_damage_seen["effects"] = effects.get_instance_id()
	if not _destructibles_changed(tree, health, _damage_seen):
		return
	for node: Node3D in tree.get_nodes_in_group(DESTRUCTIBLES):
		var spec: Dictionary = node.get_meta("bf2_destructible")
		var list: Array = spec.get("damage_effects", [])
		var index := int(spec["index"])
		if list.is_empty() or index >= health.size():
			continue
		var percent := 100.0 * health[index] / maxf(1.0, float(spec.get("health", 100)))
		var running: Dictionary = node.get_meta("damage_running", {})
		for i in list.size():
			var e: Dictionary = list[i]
			var on := health[index] > 0.0 and percent <= float(e["start"]) and percent > float(e["stop"])
			if on and not running.has(i):
				var at: Array = e.get("at", [0, 0, 0])
				var holder := Node3D.new()
				holder.position = Vector3(at[0], at[1], at[2])
				node.add_child(holder)
				var trail: Node3D = effects.attach_trail(holder, str(e["effect"]), true)  # (on the GPU: it stays a while)
				running[i] = trail if trail != null else holder
			elif not on and running.has(i):
				var trail: Node3D = running[i]
				running.erase(i)
				if is_instance_valid(trail) and trail.get_parent() != null and trail.name == "Trail":
					var holder := trail.get_parent()
					effects.detach_trail(trail)  # its smoke fades out where it was
					holder.queue_free()
				elif is_instance_valid(trail):
					trail.queue_free()
		node.set_meta("damage_running", running)


# What update_destructibles and update_damage_effects last went through
# (bug report 99: a city battle's four ships' hundred-odd destructibles, each
# frame): the health they were given, how many destructibles there were and
# add_objects' count of placings (and the effects drawing the damage). Each
# does only what a change in those asks, so unchanged, nothing's to be done.
static var _standing_seen := {}
static var _damage_seen := {}
static var _destructibles_placed := 0


# Whether `health` or the destructibles differ from what `seen` last
# recorded (and records them). No health: nothing to show either way.
static func _destructibles_changed(tree: SceneTree, health: PackedFloat32Array, seen: Dictionary) -> bool:
	if health.is_empty():
		return false
	var count := tree.get_node_count_in_group(DESTRUCTIBLES)
	if seen.get("health") == health and int(seen.get("count", -1)) == count \
			and int(seen.get("placed", -1)) == _destructibles_placed \
			and seen.get("effects") == seen.get("drawn_by"):
		return false
	seen["health"] = health.duplicate()
	seen["count"] = count
	seen["placed"] = _destructibles_placed
	seen["drawn_by"] = seen.get("effects")
	return true


static var _chunks: Array[Dictionary] = []  # flying: {node, velocity, age, resting}, and a vehicle's extras
static var _chunk_models := {}             # file -> template (null if it failed)
static var _chunk_centers := {}            # file -> its model's middle (its parent's space)
const CHUNK_GRAVITY := 9.8
const CHUNK_LIFE := 15.0  # s before they're cleared away


# A destroyed object's chunks (Battlefront's ChunkGeometryName), flung out
# from where it stood (`blast`, update_destructibles'): each at its
# ChunkSpeed, its ChunkUpFactor the angle up from level it leaves at
# (ASSUMPTION: degrees), in a random direction round.
static func spawn_chunks(parent: Node, blast: Dictionary) -> void:
	var chunks: Array = blast.get("chunks", [])
	var dir := str(blast.get("dir", ""))
	for c: Dictionary in chunks:
		var file := dir.path_join(str(c["model"]))
		if not _chunk_models.has(file):
			_chunk_models[file] = ModelTemplates.keep(_load_model(file))
		if _chunk_models[file] == null:
			continue
		var node := (_chunk_models[file] as Node3D).duplicate() as Node3D
		parent.add_child(node)
		node.global_position = blast["position"]
		var heading := randf() * TAU
		var up := deg_to_rad(clampf(float(c.get("up", 20)), -10.0, 80.0))
		var speed := float(c.get("speed", 5))
		var velocity := Vector3(cos(heading) * cos(up), sin(up), sin(heading) * cos(up)) * speed
		_chunks.append({"node": node, "velocity": velocity, "age": 0.0, "resting": false,
				"spin": Vector3(randf() - 0.5, randf() - 0.5, randf() - 0.5).normalized() * randf_range(2.0, 6.0)})


# Flying chunks, `delta` seconds on: falling, turning, coming to rest where
# they meet the map (`raycast(from, to)`: the fraction there, < 0 for
# nothing), cleared after a while.
static func update_chunks(delta: float, raycast: Callable) -> void:
	for i in range(_chunks.size() - 1, -1, -1):
		var c: Dictionary = _chunks[i]
		var held: Variant = c["node"]  # (freed with the world it was in)
		c["age"] = float(c["age"]) + delta
		if not is_instance_valid(held) or float(c["age"]) > CHUNK_LIFE:
			_clear_chunk(c)
			_chunks.remove_at(i)
			continue
		var node: Node3D = held
		if bool(c["resting"]):
			continue
		var velocity: Vector3 = c["velocity"]
		if bool(c.get("gravity", true)):
			velocity.y -= CHUNK_GRAVITY * delta
		var from := node.global_position
		var to := from + velocity * delta
		var hit := float(raycast.call(from, to)) if raycast.is_valid() else -1.0
		if hit >= 0.0:
			node.global_position = from.lerp(to, hit)
			c["resting"] = true
			_land_chunk(c)
		else:
			node.global_position = to
			var spin: Vector3 = c["spin"]
			if spin.length_squared() > 1e-8:
				if bool(c.get("local_spin", false)):
					node.rotate_object_local(spin.normalized(), spin.length() * delta)
				else:
					node.rotate(spin.normalized(), spin.length() * delta)
		c["velocity"] = velocity


# The chunks where `inside(point)` says, cleared away at once (what they lay
# on is gone: a city battle's capital ship blown up, bug report 88).
static func clear_chunks_where(inside: Callable) -> void:
	for i in range(_chunks.size() - 1, -1, -1):
		var c: Dictionary = _chunks[i]
		var held: Variant = c["node"]
		if is_instance_valid(held) and bool(inside.call((held as Node3D).global_position)):
			_clear_chunk(c)
			_chunks.remove_at(i)


# A destroyed vehicle's chunks (its class's "chunks": vehicles.gd), each
# starting where it sits on the vehicle (their models are in its space;
# `xform` is the vehicle's as it went) and thrown out from its middle at its
# speed, the more upward the bigger its up factor (ASSUMPTION: ChunkUpFactor
# is the up part of the throw against 1 along the ground), on top of the
# vehicle's own `velocity`, spinning at its omega (radians a second about
# its own axes; none: not at all). Each trails its smoke as it flies; landing,
# it bursts (its terrain effect) and smokes where it lies (its smoke, from
# its hardpoint). Without `gravity` (space) they fly on outward, turning.
# `effects`: the game's Bf2Effects (null: no smoke or bursts).
static func spawn_vehicle_chunks(parent: Node, chunks: Array, xform: Transform3D, velocity: Vector3,
		gravity: bool, effects: RefCounted) -> void:
	for c: Dictionary in chunks:
		var file := str(c.get("model", ""))
		if not _chunk_models.has(file):
			_chunk_models[file] = ModelTemplates.keep(_load_model(file)) if file != "" else null
		if _chunk_models[file] == null:
			continue
		var template: Node3D = _chunk_models[file]
		if not _chunk_centers.has(file):
			_chunk_centers[file] = _model_box(template).get_center()
		var center: Vector3 = _chunk_centers[file]
		# Turning about its own middle: its model inside a pivot there.
		var model := template.duplicate() as Node3D
		model.transform = template.transform.translated(-center)
		var pivot := Node3D.new()
		parent.add_child(pivot)
		pivot.add_child(model)
		pivot.global_transform = Transform3D(xform.basis, xform * center)
		var out := xform.basis * center
		var dir: Vector3
		if gravity:
			var flat := Vector3(out.x, 0.0, out.z)
			var heading := atan2(flat.z, flat.x) if flat.length() > 0.3 else randf() * TAU
			heading += randf_range(-0.6, 0.6)
			dir = (Vector3(cos(heading), 0.0, sin(heading)) + Vector3.UP * float(c.get("up_factor", 1.0))).normalized()
		else:
			var away := out.normalized() if out.length() > 0.3 else Vector3.ZERO
			dir = (away + Vector3(randf_range(-1, 1), randf_range(-1, 1), randf_range(-1, 1)) * 0.6).normalized()
		var trail_name := str(c.get("trail", ""))
		var trail: Node3D = effects.attach_trail(pivot, trail_name) if effects != null and trail_name != "" else null
		var smoke_at: Vector3 = c.get("smoke_at", Vector3.ZERO)
		_chunks.append({"node": pivot, "velocity": velocity + dir * float(c.get("speed", 5.0)), "age": 0.0,
				"resting": false, "spin": c.get("omega", Vector3.ZERO), "local_spin": true, "gravity": gravity,
				"effects": effects, "trail": trail, "terrain_effect": str(c.get("terrain_effect", "")),
				"smoke": str(c.get("smoke", "")), "smoke_at": model.transform * smoke_at})


# A vehicle's chunk come to rest: its flying smoke left to fade, its burst,
# and its smoke rising where it lies.
static func _land_chunk(c: Dictionary) -> void:
	var effects: RefCounted = c.get("effects")
	if effects == null:
		return
	var node: Node3D = c["node"]
	var trail: Variant = c.get("trail")
	if trail != null and is_instance_valid(trail):
		effects.detach_trail(trail)
	c["trail"] = null
	# (Most name "dirtspray", which no level export-effects reads holds:
	# Battlefront's large dirt spray for those.)
	if str(c.get("terrain_effect", "")) != "" and not effects.spawn_burst(str(c["terrain_effect"]), node.global_position):
		effects.spawn_burst("com_sfx_dirtspray_lg", node.global_position)
	if str(c.get("smoke", "")) != "":
		var holder := Node3D.new()  # (upright, wherever the chunk lies)
		node.get_parent().add_child(holder)
		holder.global_position = node.global_transform * (c["smoke_at"] as Vector3)
		c["smoke_holder"] = holder
		c["smoke_trail"] = effects.attach_trail(holder, str(c["smoke"]))


static func _clear_chunk(c: Dictionary) -> void:
	var effects: RefCounted = c.get("effects")
	for key: String in ["trail", "smoke_trail"]:
		var trail: Variant = c.get(key)
		if effects != null and trail != null and is_instance_valid(trail):
			effects.detach_trail(trail)  # its smoke fades out where it was
	for key: String in ["smoke_holder", "node"]:
		var node: Variant = c.get(key)
		if node != null and is_instance_valid(node):
			(node as Node).queue_free()


# The box round a model's meshes, in its parent's space (a template, out of
# the tree).
static func _model_box(root: Node3D) -> AABB:
	var box := AABB()
	var first := true
	var meshes: Array = root.find_children("*", "MeshInstance3D", true, false)
	if root is MeshInstance3D:
		meshes.append(root)
	for mesh: MeshInstance3D in meshes:
		var xf := Transform3D.IDENTITY
		var n: Node = mesh
		while n != null:
			if n is Node3D:
				xf = (n as Node3D).transform * xf
			if n == root:
				break
			n = n.get_parent()
		var b := xf * mesh.get_aabb()
		box = b if first else box.merge(b)
		first = false
	return box


# Objects moved by the map's world animations, `delta` seconds on (or at the
# battle's `clock`, the server's, for loops that play from the start): loops
# going round (stopped while the object that stops them is destroyed: a
# value in `health`, as update_destructibles'), and one-off animations
# played forward while the object whose destruction plays them is
# destroyed, back to the start while it stands.
static func animate_world(tree: SceneTree, delta: float, health: PackedFloat32Array, clock := -1.0) -> void:
	for node: Node3D in tree.get_nodes_in_group(ANIMATED):
		var animation: Dictionary = node.get_meta("world_animation")
		var length := maxf(0.01, float(animation.get("length", 0)))
		var trigger := int(animation.get("destructible", -1))
		var destroyed := trigger >= 0 and trigger < health.size() and health[trigger] <= 0.0
		var phase := float(node.get_meta("phase"))
		match str(animation.get("mode", "")):
			"plays":
				phase = clampf(phase + (delta if destroyed else -delta), 0.0, length)
			"stops":
				if not destroyed:
					phase = fmod(phase + delta, length)
			_:
				# Loops from the start keep to the battle's clock (the Death
				# Star's compactor walls with its timed death region).
				phase = fmod(clock, length) if clock >= 0.0 else fmod(phase + delta, length)
		node.set_meta("phase", phase)
		var rest: Transform3D = node.get_meta("rest")
		var offset := _key_at(animation.get("positions", []), phase)
		var turn := _key_at(animation.get("rotations", []), phase)
		if bool(animation.get("local", false)):
			offset = rest.basis * offset
		# ASSUMPTION: turns about the object's own x, then y, then z.
		node.transform = Transform3D(rest.basis * Basis.from_euler(turn, EULER_ORDER_XYZ), rest.origin + offset)


# A world animation's keys ([time, x, y, z], in order) at `time`: linear
# between them, held past the ends.
static func _key_at(keys: Array, time: float) -> Vector3:
	if keys.is_empty():
		return Vector3.ZERO
	var previous: Array = keys[0]
	if time <= float(previous[0]):
		return Vector3(previous[1], previous[2], previous[3])
	for key: Array in keys:
		if time <= float(key[0]):
			var span := maxf(1e-6, float(key[0]) - float(previous[0]))
			var t := (time - float(previous[0])) / span
			return Vector3(previous[1], previous[2], previous[3]).lerp(Vector3(key[1], key[2], key[3]), t)
		previous = key
	return Vector3(previous[1], previous[2], previous[3])


# The doors, as open as the server says (`open`: 0 shut .. 1, by the
# battlefield's door index; doors it doesn't say are shut), along their
# opening clip. Returns sound events [{position, sound}] when a door starts
# opening or closing.
static func animate_doors(tree: SceneTree, open: PackedFloat32Array) -> Array[Dictionary]:
	var sounds: Array[Dictionary] = []
	for node: Node3D in tree.get_nodes_in_group(DOORS):
		var door: Dictionary = node.get_meta("bf2_door")
		var index := int(door["index"])
		var amount := open[index] if index < open.size() else 0.0
		var prev := float(node.get_meta("open"))
		if is_equal_approx(amount, prev):
			continue
		node.set_meta("open", amount)
		var player: AnimationPlayer = node.get_meta("player")
		player.seek(amount * player.current_animation_length, true)
		if prev >= 0.0:
			var dir := 1 if amount > prev + 0.001 else (-1 if amount < prev - 0.001 else 0)
			var prev_dir := int(node.get_meta("door_dir", 0))
			if dir != 0 and dir != prev_dir:
				var snd := str(door.get("open_sound", "")) if dir > 0 else str(door.get("close_sound", ""))
				if snd == "":
					snd = "door_open" if dir > 0 else "door_close"
				sounds.append({"position": node.global_position, "sound": snd})
			if dir != 0:
				node.set_meta("door_dir", dir)
	return sounds


# Fog, ambient light, the sun, local lights and the sky dome. Returns the
# dome, which should follow the camera, or null.
# The health and ammo droids idling, as their classes describe: the health
# droid turns (IdleRotateSpeed, radians a second) to look somewhere else, then
# waits (IdleWaitTime); the GONK rocks from foot to foot (IdleWobbleFactor).
# Their models come as one piece, so the whole droid moves.
static func animate_powerups(tree: SceneTree, time: float) -> void:
	for node: Node3D in tree.get_nodes_in_group(POWERUPS):
		if not node.visible:
			continue
		var spec: Dictionary = node.get_meta("powerup")
		var placed: Basis = node.get_meta("placed")
		var seed := float(node.get_instance_id() % 997)
		var wobble := float(spec.get("wobble", 0))
		var speed := float(spec.get("idle_rotate_speed", 0))
		if wobble > 0:
			node.basis = placed * Basis(Vector3.BACK, wobble * sin((time + seed) * GONK_ROCK_RATE * TAU))
		elif speed > 0:
			# Turn after turn, each to a new heading, then a wait.
			var period := DROID_TURN_TIME + float(spec.get("idle_wait_time", 0))
			var cycle := floorf((time + seed) / period)
			var into := fmod(time + seed, period)
			var from := DROID_TURN_RANGE * sin(cycle * 1.7 + seed)
			var to := DROID_TURN_RANGE * sin((cycle + 1.0) * 1.7 + seed)
			var turned := clampf(into * speed / maxf(absf(to - from), 1e-3), 0.0, 1.0)
			node.basis = Basis(Vector3.UP, lerpf(from, to, smoothstep(0.0, 1.0, turned))) * placed


static func setup_environment(parent: Node, prefix: String, meta: Dictionary, environment: Environment,
		sun: DirectionalLight3D) -> Node3D:
	var env: Dictionary = meta.get("environment", {})
	if env.is_empty():
		return null
	var fog := _color(env["fog_color"])
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = fog
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = _color(env["ambient_top"]).lerp(_color(env["ambient_bottom"]), 0.5)
	environment.ambient_light_energy = 1.0
	# The map's fog: where its FogRange puts it (Hoth's 100 to 1000 m),
	# straight, as Battlefront's is; a fog color with no range (Dagobah's)
	# fades the view out over the near scene range (ASSUMPTION: its first
	# and last values, 20 and 80 m there). A sky with no fog (Tatooine's,
	# Naboo's, Utapau's) or one turned off (a range of 0, 0: Geonosis's,
	# Polis Massa's) gets haze instead, set with the dome below.
	var ranges: Array = env.get("near_scene_range", [])
	var fog_range: Array = env.get("fog_range", [])
	var foggy: bool = env.get("fog", true)
	environment.fog_enabled = true
	environment.fog_mode = Environment.FOG_MODE_DEPTH
	environment.fog_light_color = fog
	environment.fog_density = 1.0
	environment.fog_sun_scatter = 0.0
	environment.fog_depth_curve = 1.0
	var hazy := not foggy
	if foggy and fog_range.size() >= 2:
		if float(fog_range[1]) > maxf(float(fog_range[0]), 0.0):
			environment.fog_depth_begin = maxf(float(fog_range[0]), 0.0)
			environment.fog_depth_end = float(fog_range[1])
		else:
			hazy = true
	elif foggy:
		environment.fog_depth_begin = float(ranges[0]) if ranges.size() >= 4 else 20.0
		environment.fog_depth_end = float(ranges[3]) if ranges.size() >= 4 else 200.0
		environment.fog_depth_curve = 1.5
	if hazy:
		# Haze: the far terrain fading into the dome's horizon (its color
		# set once the dome is loaded) across the far scene range, where
		# Battlefront's low-detail far scene gives way to the sky
		# (Tatooine's 300 to 1000 m); without one, from the near scene's
		# end out to four times as far.
		var far: Array = env.get("far_scene_range", [])
		var near_end := float(ranges[3]) if ranges.size() >= 4 else 200.0
		if far.size() >= 2 and float(far[0]) > 0.0 and float(far[1]) > float(far[0]):
			environment.fog_depth_begin = maxf(float(far[0]), near_end)
			environment.fog_depth_end = maxf(float(far[1]), environment.fog_depth_begin * 2.0)
		else:
			environment.fog_depth_begin = near_end * 2.0
			environment.fog_depth_end = near_end * 8.0
		environment.fog_enabled = false  # until the dome's horizon gives it a color

	if env.has("sun"):
		var direction := _vector(env["sun"]["direction"])
		sun.basis = Basis.looking_at(direction, Vector3.UP if absf(direction.y) < 0.99 else Vector3.FORWARD)
		sun.light_color = _color(env["sun"]["color"])
		sun.light_energy = 1.5
	# The second global light, on soldiers and the like (the map's own models
	# carry their baked light): Coruscant's temple has no ambient, and out of
	# the sun its soldiers are lit by this one alone. No shadows, as in
	# Battlefront. Not inside an Orbital Assault ship (bug report 224: its
	# own light is there, ShipLights).
	if env.has("back"):
		var back := DirectionalLight3D.new()
		back.light_cull_mask = RoomLights.OUTDOOR_LIGHTS
		var along := _vector(env["back"]["direction"])
		back.basis = Basis.looking_at(along, Vector3.UP if absf(along.y) < 0.99 else Vector3.FORWARD)
		back.light_color = _color(env["back"]["color"])
		back.light_energy = 1.5
		back.shadow_enabled = false
		parent.add_child(back)
	for light: Dictionary in env.get("lights", []):
		var omni := OmniLight3D.new()
		omni.position = _vector(light["position"])
		omni.light_color = _color(light["color"])
		omni.omni_range = float(light["range"])
		parent.add_child(omni)

	# The dome and the models drawn with it (Hoth's mountains, Endor's
	# Death Star, Kashyyyk's clouds); older exports name only the dome.
	var models: Array = env.get("sky_domes", [])
	if models.is_empty() and env.get("sky_dome", "") != "":
		models = [{"model": env["sky_dome"]}]
	var sky := Node3D.new()
	sky.name = "Sky"
	var layer := 0
	for entry: Dictionary in models:
		var path: String = entry.get("model", "")
		var model := _load_model(_dir(prefix).path_join(path)) if path != "" else null
		if model == null:
			continue
		var reach := 0.0
		for mesh: MeshInstance3D in model.find_children("*", "MeshInstance3D", true, false):
			mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			var box := mesh.transform * mesh.mesh.get_aabb()
			for corner in 8:
				reach = maxf(reach, box.get_endpoint(corner).length())
			for surface in mesh.mesh.get_surface_count():
				var material := mesh.get_active_material(surface) as BaseMaterial3D
				if material != null:
					material = material.duplicate() as BaseMaterial3D
					material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
					material.disable_fog = true
					material.cull_mode = BaseMaterial3D.CULL_DISABLED
					# Each over the ones before, in order, as Battlefront
					# layers them (Yavin's clouds over its gas giant over
					# the dome), whatever their sizes; none hiding the
					# next, and the map in front of them all.
					material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
					material.depth_draw_mode = BaseMaterial3D.DEPTH_DRAW_DISABLED
					material.render_priority = SKY_FIRST_PRIORITY + layer
					mesh.set_surface_override_material(surface, material)
		if reach <= 0.0:
			continue
		# With no fog, under the dome's lower edge (Utapau's, 8 degrees up)
		# is its horizon's color, not black; and the haze is that color,
		# so the far terrain meets the sky rather than cutting across it.
		if layer == 0 and hazy:
			var horizon := _horizon_color(model)
			if horizon.a > 0.0:
				environment.background_color = Color(horizon, 1.0)
				environment.fog_light_color = Color(horizon, 1.0)
				environment.fog_enabled = true
		model.scale = Vector3.ONE * (SKY_DOME_RADIUS * (1.0 - SKY_LAYER_STEP * layer) / reach)
		sky.add_child(model)
		layer += 1
		# Turning (drifting clouds): ASSUMPTION, RotationSpeed in turns a
		# second (Kashyyyk's 0.004: a turn in some four minutes).
		var speed := float(entry.get("rotation_speed", 0.0))
		if speed > 0.0:
			var turn := model.create_tween().set_loops()
			turn.tween_property(model, "rotation:y", TAU, 1.0 / speed).from(0.0)
	if sky.get_child_count() == 0:
		sky.free()
		return null
	parent.add_child(sky)
	return sky


# The map's water: one mesh of flat rectangles per surface, drawn with the
# map's water look. Returns how many surfaces.
static func add_water(parent: Node, prefix: String, meta: Dictionary, sun: DirectionalLight3D) -> int:
	var water: Dictionary = meta.get("water", {})
	if water.is_empty():
		return 0
	var dir := _dir(prefix)
	var material := ShaderMaterial.new()
	material.shader = WATER_SHADER
	if water.get("texture", "") != "":
		material.set_shader_parameter("main_texture", _texture(dir.path_join(water["texture"])))
	var frames: Array[Image] = []
	for file: String in water.get("normal_maps", []):
		var image := Image.load_from_file(dir.path_join(file)) if file != "" else null
		if image == null:
			continue
		image.convert(Image.FORMAT_RGBA8)
		if not frames.is_empty() and image.get_size() != frames[0].get_size():
			image.resize(frames[0].get_width(), frames[0].get_height())
		image.generate_mipmaps()
		frames.append(image)
	if not frames.is_empty():
		var normals := Texture2DArray.new()
		normals.create_from_images(frames)
		material.set_shader_parameter("normal_maps", normals)
		material.set_shader_parameter("normal_frames", frames.size())
		material.set_shader_parameter("normal_rate", float(water.get("normal_map_rate", 8.0)))
	# ASSUMPTION: Tile is how many times the texture repeats across a water
	# cell (Dagobah: twice over 16 m).
	var tile: Array = water.get("tile", [])
	var cell := float(water.get("cell_size", 16.0))
	if tile.size() >= 1 and float(tile[0]) > 0:
		material.set_shader_parameter("repeat_meters", cell / float(tile[0]))
	var velocity: Array = water.get("velocity", [])
	if velocity.size() >= 2:
		material.set_shader_parameter("velocity", Vector2(velocity[0], velocity[1]))
	for key: String in ["refraction_color", "reflection_color"]:
		var c: Array = water.get(key, [])
		if c.size() >= 3:
			material.set_shader_parameter(key, Color(c[0], c[1], c[2]))
	var fresnel: Array = water.get("fresnel", [])
	if fresnel.size() >= 2:
		material.set_shader_parameter("fresnel", Vector2(fresnel[0], fresnel[1]))
	material.set_shader_parameter("sun_direction", -sun.basis.z)  # its parent is the root
	material.set_shader_parameter("sun_color", sun.light_color)
	var fog: Array = meta.get("environment", {}).get("fog_color", [])
	if fog.size() >= 3:
		material.set_shader_parameter("sky_color", Color(fog[0], fog[1], fog[2]))

	var count := 0
	for surface: Dictionary in water.get("surfaces", []):
		var rectangles: Array = surface.get("rectangles", [])
		if rectangles.is_empty():
			continue
		var y := float(surface["height"])
		var tool := SurfaceTool.new()
		tool.begin(Mesh.PRIMITIVE_TRIANGLES)
		tool.set_normal(Vector3.UP)
		for r: Array in rectangles:
			var a := Vector3(r[0], y, r[1])
			var b := Vector3(r[2], y, r[1])
			var c := Vector3(r[2], y, r[3])
			var d := Vector3(r[0], y, r[3])
			for v: Vector3 in [a, b, c, a, c, d]:  # clockwise seen from above: facing up
				tool.add_vertex(v)
		var mesh := MeshInstance3D.new()
		mesh.name = "Water"
		mesh.mesh = tool.commit()
		mesh.material_override = material
		mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		parent.add_child(mesh)
		count += 1
	print("water: ", count, " surfaces")
	return count


# The map's fog cloud: drifting sprites around the camera (the shader places
# them). Returns the node, or null if the map has none.
static func add_fog_cloud(parent: Node, prefix: String, meta: Dictionary) -> Node3D:
	var cloud: Dictionary = meta.get("environment", {}).get("fog_cloud", {})
	if cloud.is_empty() or int(cloud.get("density", 0)) <= 0:
		return null
	var material := ShaderMaterial.new()
	material.shader = FOG_CLOUD_SHADER
	if cloud.get("texture", "") != "":
		material.set_shader_parameter("cloud_texture", _texture(_dir(prefix).path_join(cloud["texture"])))
	var c: Array = cloud.get("color", [])
	if c.size() >= 4:
		material.set_shader_parameter("color", Color(c[0], c[1], c[2], c[3]))
	var range_values: Array = cloud.get("range", [])
	if range_values.size() >= 2:
		material.set_shader_parameter("range", Vector2(range_values[0], range_values[1]))
	var velocity: Array = cloud.get("velocity", [0, 0])
	material.set_shader_parameter("velocity", Vector2(velocity[0], velocity[1]))
	material.set_shader_parameter("spin", float(cloud.get("rotation", 0.0)))
	material.set_shader_parameter("height", float(cloud.get("height", 0.0)))
	var size := float(cloud.get("particle_size", 1.0))
	material.set_shader_parameter("size", size)
	material.set_shader_parameter("spread", size * 0.25)

	# ASSUMPTION: the density is the number of sprites around the camera.
	var quad := QuadMesh.new()
	quad.material = material
	var sprites := MultiMesh.new()
	sprites.transform_format = MultiMesh.TRANSFORM_3D
	sprites.use_custom_data = true
	sprites.mesh = quad
	sprites.instance_count = int(cloud["density"])
	var random := RandomNumberGenerator.new()
	random.seed = 1
	for i in sprites.instance_count:
		sprites.set_instance_transform(i, Transform3D.IDENTITY)
		sprites.set_instance_custom_data(i, Color(random.randf(), random.randf(), random.randf(), random.randf()))
	var node := MultiMeshInstance3D.new()
	node.name = "FogCloud"
	node.multimesh = sprites
	node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	# The shader moves the sprites to the camera: never cull them.
	node.custom_aabb = AABB(Vector3(-1e5, -1e4, -1e5), Vector3(2e5, 2e4, 2e5))
	parent.add_child(node)
	return node


static func _load_model(path: String) -> Node3D:
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(path, state) != OK:
		printerr("cannot load ", path)
		return null
	var model := document.generate_scene(state) as Node3D
	show_baked_colors(model)
	return model


# Draws every surface of `model` (a map's, a vehicle's) that has colors in its
# vertices, Battlefront's baked lighting or shading, with them. Godot's glTF
# loader turns a mesh's materials to them only from its second such surface
# on, so the first, and all of a model with one, was drawn without: too bright.
static func show_baked_colors(model: Node) -> void:
	if model == null:
		return
	for mesh: MeshInstance3D in model.find_children("*", "MeshInstance3D", true, false):
		var drawn := mesh.mesh as ArrayMesh
		if drawn == null:
			continue
		for surface in drawn.get_surface_count():
			var material := mesh.get_active_material(surface) as BaseMaterial3D
			if material != null and drawn.surface_get_format(surface) & Mesh.ARRAY_FORMAT_COLOR:
				material.vertex_color_use_as_albedo = true


static func _texture(path: String) -> Texture2D:
	var image := Image.load_from_file(path)
	if image == null:
		printerr("cannot load ", path)
		image = Image.create(1, 1, false, Image.FORMAT_RGBA8)
		image.fill(Color.WHITE)
	return ImageTexture.create_from_image(image)


static func _dir(prefix: String) -> String:
	return prefix.replace("\\", "/").get_base_dir()


# The color of a dome's texture along its lowest edge: the average over its
# lowest vertices' texture coordinates. Alpha 0 if there's none to read.
static func _horizon_color(dome: Node3D) -> Color:
	var lowest := INF
	var uvs: Array[Vector2] = []
	var image: Image = null
	for mesh: MeshInstance3D in dome.find_children("*", "MeshInstance3D", true, false):
		for surface in mesh.mesh.get_surface_count():
			var material := mesh.get_active_material(surface) as BaseMaterial3D
			if material == null or material.albedo_texture == null:
				continue
			var arrays := mesh.mesh.surface_get_arrays(surface)
			var points: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var coords: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
			for i in mini(points.size(), coords.size()):
				var y := (mesh.transform * points[i]).y
				if y < lowest - 1e-4:
					lowest = y
					uvs.clear()
					image = material.albedo_texture.get_image()
				if absf(y - lowest) <= 1e-4:
					uvs.append(coords[i])
	if image == null or uvs.is_empty():
		return Color(0, 0, 0, 0)
	if image.is_compressed():
		image.decompress()
	var sum := Color(0, 0, 0, 0)
	for uv in uvs:
		var x := clampi(int(fposmod(uv.x, 1.0) * image.get_width()), 0, image.get_width() - 1)
		var y := clampi(int(clampf(uv.y, 0.0, 1.0) * image.get_height()), 0, image.get_height() - 1)
		sum += image.get_pixel(x, y)
	return Color(sum.r / uvs.size(), sum.g / uvs.size(), sum.b / uvs.size(), 1.0)


static func _color(values: Array) -> Color:
	return Color(values[0], values[1], values[2])


static func _vector(values: Array) -> Vector3:
	return Vector3(values[0], values[1], values[2])
