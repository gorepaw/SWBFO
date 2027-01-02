# Draws a city exported by `swgtool export-city`: the objects a world snapshot
# places around it (<bake>.objects.json, next to the terrain bake), each
# model loaded once. Its creatures (a ronto, a saddled dewback: "creature")
# stand in their own colors, breathing (their idle clip, looped, each from
# a moment of its own). Its particle effects (steam, smoke, a campfire:
# "particles") are drawn by rendering/swg_particles.gd. Buildings are drawn with their cells' own lights
# (rendering/swg_building.gd), and so is the furniture in their cells. Their
# doors slide open when someone comes near (update_doors). What
# they stop is in <bake>.collision, which
# the world on that bake loads (core/), so nothing here collides.
extends RefCounted

const SwgBuilding = preload("res://rendering/swg_building.gd")
const SwgParticles = preload("res://rendering/swg_particles.gd")
const CantinaLights = preload("res://rendering/cantina_lights.gd")
const CantinaLife = preload("res://rendering/cantina_life.gd")
const Lighting = preload("res://rendering/lighting.gd")
const PerfSwitches = preload("res://rendering/perf_switches.gd")
const ViewDistance = preload("res://rendering/view_distance.gd")


# The meta each object of a player structure carries (add_objects' `tag`).
const STRUCTURE := &"structure"
const BUILDING_FILE := &"building_file"  # a player structure's building: its model's file


static func has_city(prefix: String) -> bool:
	return FileAccess.file_exists(prefix + ".objects.json")


# Places every object; returns how many. With `camera_collision`, buildings
# get physics collision for a camera to keep inside their rooms
# (SwgBuilding.add_camera_collision), shared by their copies. With a
# `radius`, only those within it of `center` (game x z), and with
# `outdoors_only` none of what's inside buildings (a backdrop's). With
# `placed_at`, every object is moved by it (a player structure's export,
# around its own origin: rendering/structures_view.gd), and with a `tag`
# each carries it as its STRUCTURE meta. With `loaded` (load_objects'
# answer for the same prefix, camera_collision, center, radius and
# outdoors_only), its file and models aren't read again here, and its
# models are left to the caller to free (free_loaded).
static func add_objects(parent: Node, prefix: String, camera_collision := false, center := Vector2.ZERO,
		radius := -1.0, outdoors_only := false, placed_at := Transform3D.IDENTITY, tag := "",
		loaded := {}) -> int:
	var path := prefix + ".objects.json"
	var parsed: Variant = loaded["parsed"] if loaded.has("parsed") \
			else JSON.parse_string(FileAccess.get_file_as_string(path))
	if not parsed is Dictionary:
		printerr("cannot read ", path)
		return 0
	var dir := prefix.replace("\\", "/").get_base_dir()
	var given: Dictionary = loaded.get("models", {})
	var models := given.duplicate()  # file -> loaded scene (null if it failed)
	var cells := {}   # a building's file -> its cells (from its sidecar), for furniture's lights
	var placed: Array[Node3D] = []  # by the objects' index; null where one wasn't
	var count := 0
	var bounds := {}  # model -> its meshes' bounds (for footprints)
	var footprints: Array = parent.get_meta(FOOTPRINTS, [])
	var props: Dictionary = parent.get_meta(PROPS, {})
	var pads: Array[Node3D] = []        # shuttleports and shuttle landing pads, as placed
	var shuttles: Array[Vector3] = []  # where the snapshot already has a shuttle
	for object: Dictionary in parsed["objects"]:
		placed.append(null)
		if not _wanted(object, center, radius, outdoors_only):
			continue
		var model: String = object.get("model", "")
		if not models.has(model):
			models[model] = _load_object_model(dir, object, camera_collision)
		if models[model] == null:
			continue
		var node := (models[model] as Node3D).duplicate() as Node3D
		var b: Array = object["basis"]
		var p: Array = object["position"]
		node.basis = Basis(Vector3(b[0], b[3], b[6]), Vector3(b[1], b[4], b[7]), Vector3(b[2], b[5], b[8]))
		node.position = Vector3(p[0], p[1], p[2])
		node.transform = placed_at * node.transform
		if tag != "":
			node.set_meta(STRUCTURE, tag)
			if object.get("building", false):
				node.set_meta(BUILDING_FILE, dir.path_join(model))  # (its cells light decor: rendering/decor_view.gd)
		if object.get("recruiter", false):
			node.set_meta("recruiter", true)  # a hub's war terminal (export-city --hub)
		if object.has("door"):
			var door: Dictionary = object["door"]
			var slide: Array = door["slide"]
			node.set_meta("door", {"closed": node.position, "slide": placed_at.basis * Vector3(slide[0], slide[1], slide[2]),
					"open_time": maxf(0.05, float(door["open"])), "close_time": maxf(0.05, float(door["close"])),
					"radius": float(door["radius"]), "open": 0.0})
			node.add_to_group(DOORS_GROUP)
		parent.add_child(node)
		placed[placed.size() - 1] = node
		# (Admin report 258: stopped past where they're drawn, and rooms'
		# shadows only near: gate_far.)
		if object.get("particles", false) or object.get("creature", false):
			node.set_meta(GATE_RANGE, _draw_distance(object))
			node.add_to_group(FAR_GATED_GROUP)
		if node.has_meta(ROOM_MESHES):
			node.add_to_group(ROOMED_GROUP)
		if str(object.get("template", "")).contains("/terminal/"):
			node.add_to_group(TERMINALS_GROUP)
		if object.get("building", false):
			CantinaLights.hang(node, model)  # (a cantina's disco balls)
			CantinaLife.hang(node, model, dir)  # (and its patrons)
		count += 1
		var template: String = object.get("template", "")
		if int(object.get("inside", -1)) < 0 and (template.contains("shuttleport") or template.contains("landing_pad_shuttle")):
			pads.append(node)
		elif template.contains("player_shuttle") or template.contains("lambda_shuttle"):
			shuttles.append(node.position)
		if not object.get("particles", false) and not object.get("creature", false):
			if not bounds.has(model):
				bounds[model] = _bounds(models[model] as Node3D)
			if int(object.get("inside", -1)) < 0:
				var footprint := _footprint(node, bounds[model], is_wall(template))
				if not footprint.is_empty():
					footprints.append(footprint)
			if not object.get("building", false):
				_add_prop(props, node, bounds[model])
			if model.get_file().contains("streetlamp") and int(object.get("inside", -1)) < 0:
				_hang_lamp_light(node, bounds[model])
		if object.get("creature", false):
			_breathe(node, placed.size())
		var inside := int(object.get("inside", -1))
		if inside >= 0 and inside < placed.size() and placed[inside] != null:
			_light_furniture(node, placed[inside], dir.path_join(str(parsed["objects"][inside]["model"])),
					int(object.get("cell", 0)), cells)
	count += _land_shuttles(parent, dir, pads, shuttles)
	parent.set_meta(FOOTPRINTS, footprints)
	parent.set_meta(PROPS, props)
	for model: String in models:
		if models[model] != null and not given.has(model):
			(models[model] as Node).free()
	print("placed ", count, " objects (", models.size(), " models) from ", path.get_file())
	return count


# Whether add_objects places `object` (within `radius` of `center`; not
# inside a building with `outdoors_only`).
static func _wanted(object: Dictionary, center: Vector2, radius: float, outdoors_only: bool) -> bool:
	if radius > 0.0:
		var at: Array = object["position"]
		if Vector2(float(at[0]), float(at[2])).distance_to(center) > radius:
			return false
	return not (outdoors_only and int(object.get("inside", -1)) >= 0)


# An object's model as add_objects copies it (null if it can't be read).
static func _load_object_model(dir: String, object: Dictionary, camera_collision: bool) -> Node3D:
	var file := dir.path_join(str(object.get("model", "")))
	var model: Node3D = null
	if object.get("particles", false):
		model = SwgParticles.load_effect(file)
	elif object.get("building", false):
		model = SwgBuilding.load_lit(file)
	else:
		model = _load_model(file)
	if model == null:
		return null
	if object.get("creature", false):
		SwgColors.apply(model, SwgColors.load_colors(file), 0)
	if camera_collision and object.get("building", false):
		SwgBuilding.add_camera_collision(model)
	_set_draw_distance(model, _draw_distance(object))
	if object.get("building", false):
		_mark_rooms(model)
	return model


# What add_objects reads for `prefix` (the same camera_collision, center,
# radius and outdoors_only): its objects file and the models it would load,
# {"parsed", "models": file -> template (null if it failed)}; {} if the file
# can't be read. Touches no scene tree, so it may run on another thread
# (rendering/menu_backdrop.gd loads its next planet so). Hand it to
# add_objects as `loaded`, then free_loaded it.
static func load_objects(prefix: String, camera_collision := false, center := Vector2.ZERO,
		radius := -1.0, outdoors_only := false) -> Dictionary:
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(prefix + ".objects.json"))
	if not parsed is Dictionary:
		return {}
	var dir := prefix.replace("\\", "/").get_base_dir()
	var models := {}
	for object: Dictionary in parsed["objects"]:
		if not _wanted(object, center, radius, outdoors_only):
			continue
		var model: String = object.get("model", "")
		if not models.has(model):
			models[model] = _load_object_model(dir, object, camera_collision)
	return {"parsed": parsed, "models": models}


# Frees load_objects' templates (copies made of them are their own nodes).
static func free_loaded(loaded: Dictionary) -> void:
	var models: Dictionary = loaded.get("models", {})
	for template: Variant in models.values():
		if template != null and is_instance_valid(template):
			(template as Node).free()
	models.clear()


# A street lamp's light and the glow round its head: off until dusk
# (Lighting turns the group on as the daylight goes), warm, shadowless,
# and only drawn near.
const LAMP_COLOR := Color(1.0, 0.8, 0.52)
const LAMP_ENERGY := 1.8
static var _lamp_glow: Material


static func _hang_lamp_light(lamp: Node3D, box: AABB) -> void:
	if box.size.y < 1.5:
		return
	var light := OmniLight3D.new()
	light.name = "LampLight"
	light.position = Vector3(box.get_center().x, box.end.y - minf(0.5, box.size.y * 0.1), box.get_center().z)
	light.light_color = LAMP_COLOR
	light.omni_range = clampf(box.size.y * 2.2, 7.0, 14.0)
	light.set_meta("energy", LAMP_ENERGY)
	light.light_energy = 0.0
	light.shadow_enabled = false
	light.light_cull_mask = Lighting.RoomLights.OUTDOOR_LIGHTS  # (not through walls onto people in rooms)
	light.distance_fade_enabled = true
	light.distance_fade_begin = 80.0
	light.distance_fade_length = 25.0
	light.visible = false
	light.add_to_group(Lighting.LAMP_GROUP)
	var glow := MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(1.8, 1.8)  # (most of it is the faint outer haze)
	quad.material = _glow_material()
	glow.mesh = quad
	glow.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	glow.visibility_range_end = 220.0
	light.add_child(glow)
	lamp.add_child(light)


# The glow's falloff: a tight bright core in a wide faint haze, easing to
# nothing with no slope at the rim. (A straight-line fade read as an orb:
# its edge, where the ramp hit zero, showed as a disc.)
static func _glow_alpha(r: float) -> float:
	var core := exp(-pow(r / 0.12, 2.0))
	var haze := exp(-pow(r / 0.42, 2.0))
	var rim := 1.0 - smoothstep(0.6, 1.0, r)
	return clampf((0.55 * core + 0.45 * haze) * rim, 0.0, 1.0)


static func _glow_material() -> Material:
	if _lamp_glow == null:
		var offsets := PackedFloat32Array()
		var colors := PackedColorArray()
		var inner := Color(1.0, 0.9, 0.72)
		var outer := Color(1.0, 0.68, 0.38)
		for i in 25:
			var r := float(i) / 24.0
			var c := inner.lerp(outer, sqrt(r))
			c.a = _glow_alpha(r)
			offsets.append(r)
			colors.append(c)
		var gradient := Gradient.new()
		gradient.offsets = offsets
		gradient.colors = colors
		var texture := GradientTexture2D.new()
		texture.gradient = gradient
		texture.fill = GradientTexture2D.FILL_RADIAL
		texture.fill_from = Vector2(0.5, 0.5)
		texture.fill_to = Vector2(0.5, 0.0)
		texture.width = 128
		texture.height = 128
		var material := StandardMaterial3D.new()
		material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		material.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
		material.billboard_mode = BaseMaterial3D.BILLBOARD_ENABLED
		material.albedo_texture = texture
		material.albedo_color = Color(1.0, 1.0, 1.0)
		material.no_depth_test = false
		material.disable_receive_shadows = true
		# Soften where the quad cuts the lamp head or a wall behind it.
		material.proximity_fade_enabled = true
		material.proximity_fade_distance = 0.6
		_lamp_glow = material
	return _lamp_glow


# Galaxies' shuttleports stood empty in its world snapshot: the shuttle was
# a server's creature, landing and taking off. Ours wait on the pad: the
# snapshot's static shuttle (shuttle.gltf, object/static/vehicle/
# shared_player_shuttle.iff) in the middle of every shuttleport and shuttle
# landing pad that hasn't one, turned with it. A planet's export without the
# model borrows another planet's (Tatooine's has it).
const SHUTTLE_MODEL := "shuttle.gltf"


static func _land_shuttles(parent: Node, dir: String, pads: Array[Node3D], shuttles: Array[Vector3]) -> int:
	if pads.is_empty():
		return 0
	var file := dir.path_join(SHUTTLE_MODEL)
	if not FileAccess.file_exists(file):
		file = ""
		var terrain := dir.get_base_dir()
		for sub: String in DirAccess.get_directories_at(terrain):
			if sub.ends_with("_city") and FileAccess.file_exists(terrain.path_join(sub).path_join(SHUTTLE_MODEL)):
				file = terrain.path_join(sub).path_join(SHUTTLE_MODEL)
				break
	if file.is_empty():
		return 0
	var model: Node3D = null
	var box := AABB()
	var count := 0
	for pad: Node3D in pads:
		var taken := false
		for at: Vector3 in shuttles:
			if Vector2(at.x - pad.position.x, at.z - pad.position.z).length() < 12.0:
				taken = true
		if taken:
			continue
		if model == null:
			model = _load_model(file)
			if model == null:
				return count
			_set_draw_distance(model, ViewDistance.of(1200.0))
			box = _bounds(model)
		var shuttle := model.duplicate() as Node3D
		shuttle.basis = pad.basis.orthonormalized()
		var middle := box.get_center()
		shuttle.position = pad.position - shuttle.basis * Vector3(middle.x, 0.0, middle.z)
		shuttle.name = "Shuttle"
		parent.add_child(shuttle)
		shuttles.append(shuttle.position)
		count += 1
	if model != null:
		model.free()
	return count


const DOORS_GROUP := &"swg_doors"  # the sliding doors' nodes (a mark on one goes with it)
# Galaxies terminals (object/tangible/terminal/...): a city battle hides those in its area
# (docs/CITY_BATTLES.md: the town's terminals are gone while it's on).
const TERMINALS_GROUP := &"swg_terminals"
# The structures' footprints (on the parent: their outlines, game x z, for
# the radar): a building's, a wall's, a tent's; not a prop's (smaller than
# FOOTPRINT_AREA m^2 or lower than FOOTPRINT_HEIGHT m).
const FOOTPRINTS := "swg_footprints"
const FOOTPRINT_AREA := 10.0
const FOOTPRINT_HEIGHT := 2.2
# A town's walls, gates and archways (is_wall) are kept however thin: a
# Tatooine wall is 0.5 m thick, so its 8 or 16 m length came to 4 or 8 m^2,
# under FOOTPRINT_AREA, and the small ones are 2 m high, and no city wall was
# ever on the radar (admin report 374). One at least WALL_LENGTH m long and
# WALL_HEIGHT m high is kept, drawn WALL_WIDTH m across: at the radar's
# 250 m a half-metre wall is a fifth of a pixel.
const WALL_LENGTH := 3.5
const WALL_HEIGHT := 1.8
const WALL_WIDTH := 3.0


# Whether a snapshot object is a wall, a gate or an archway in one (its
# template's name: object/static/structure/tatooine/shared_wall_..., the
# military walls, Naboo's lattice and fence walls, Dantooine's fences).
static func is_wall(template: String) -> bool:
	if not template.contains("/structure/"):
		return false
	var name := template.get_file()
	return name.contains("wall") or name.contains("fence") or name.contains("gate") or name.contains("archway")


# The props' extents (on the parent): a terminal's, a crafting station's,
# a crate's, so what stands over one (a place's hologram) can stand just over
# its top. A grid of PROP_CELL m cells (Vector2i) -> [[x, z, radius, base y,
# top y], ...], game space. Not furniture taller than PROP_MAX_HEIGHT or wider
# than PROP_MAX_RADIUS (a wall, an awning).
const PROPS := "swg_props"
const PROP_CELL := 8.0
const PROP_MAX_HEIGHT := 4.5
const PROP_MAX_RADIUS := 3.0


static func _add_prop(props: Dictionary, node: Node3D, box: AABB) -> void:
	if box.size.y < 0.5 or box.size.y > PROP_MAX_HEIGHT * 1.5:
		return
	var lo := Vector3(INF, INF, INF)
	var hi := -lo
	for i in 8:
		var p := node.transform * box.get_endpoint(i)
		lo = lo.min(p)
		hi = hi.max(p)
	# Across, from its own box (however it's turned).
	var radius := Vector2(box.size.x, box.size.z).length() * 0.5 * node.basis.get_scale().x
	if hi.y - lo.y > PROP_MAX_HEIGHT or radius > PROP_MAX_RADIUS:
		return
	var middle := node.transform * box.get_center()
	var cx := middle.x
	var cz := middle.z
	var cell := Vector2i(floori(cx / PROP_CELL), floori(cz / PROP_CELL))
	if not props.has(cell):
		props[cell] = []
	(props[cell] as Array).append([cx, cz, radius, lo.y, hi.y])


# The top of the prop standing at `at` (game space: its middle within reach
# of `at` across, its base within `below` m under at.y or `above` over), or
# NAN if none: the nearest (across, then up and down).
static func prop_top(parent: Node, at: Vector3, reach := 1.2, below := 3.5, above := 4.0) -> float:
	if parent == null:
		return NAN
	var props: Dictionary = parent.get_meta(PROPS, {})
	var home := Vector2i(floori(at.x / PROP_CELL), floori(at.z / PROP_CELL))
	var best := NAN
	var best_score := INF
	for dx in range(-1, 2):
		for dz in range(-1, 2):
			for p: Array in props.get(home + Vector2i(dx, dz), []):
				var d := Vector2(float(p[0]) - at.x, float(p[1]) - at.z).length()
				var base := float(p[3])
				if d > maxf(reach, float(p[2]) * 0.8) or base < at.y - below or base > at.y + above:
					continue
				var score := d + 0.25 * absf(base - at.y)
				if score < best_score:
					best_score = score
					best = float(p[4])
	return best


# A model's meshes' bounds, in its own space (an empty AABB if it has none).
static func _bounds(model: Node3D) -> AABB:
	var out := AABB()
	var first := true
	for node in model.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		if mi.mesh == null or not mi.visible:
			continue
		var xf := Transform3D.IDENTITY
		var at: Node = mi
		while at != null and at != model:
			if at is Node3D:
				xf = (at as Node3D).transform * xf
			at = at.get_parent()
		var box := xf * mi.get_aabb()
		out = box if first else out.merge(box)
		first = false
	return out


# Files a structure placed some other way (game_session's _add_building)
# among the parent's footprints, for the radar.
static func add_footprint(parent: Node, node: Node3D) -> void:
	var footprint := _footprint(node, _bounds(node))
	if not footprint.is_empty():
		var footprints: Array = parent.get_meta(FOOTPRINTS, [])
		footprints.append(footprint)
		parent.set_meta(FOOTPRINTS, footprints)


# Its outline on the ground (game x z, as placed), or empty for a prop. A
# wall's (`wall`: is_wall) is kept when it's long and high enough, however
# thin, and widened about its middle line to WALL_WIDTH m.
static func _footprint(node: Node3D, box: AABB, wall := false) -> PackedVector2Array:
	var structure := box.size.x * box.size.z >= FOOTPRINT_AREA and box.size.y >= FOOTPRINT_HEIGHT
	var length := maxf(box.size.x, box.size.z)
	# (Straight: a curved wall's box is square, and filled in it would read as a block.)
	var long_wall := wall and length >= WALL_LENGTH and box.size.y >= WALL_HEIGHT \
			and minf(box.size.x, box.size.z) <= length * 0.35
	if not structure and not long_wall:
		return PackedVector2Array()
	var lo := box.position
	var size := box.size
	if long_wall:
		if size.x <= size.z and size.x < WALL_WIDTH:
			lo.x -= (WALL_WIDTH - size.x) * 0.5
			size.x = WALL_WIDTH
		elif size.z < size.x and size.z < WALL_WIDTH:
			lo.z -= (WALL_WIDTH - size.z) * 0.5
			size.z = WALL_WIDTH
	var out := PackedVector2Array()
	for corner: Vector2 in [Vector2(0, 0), Vector2(1, 0), Vector2(1, 1), Vector2(0, 1)]:
		var p := node.transform * (lo + Vector3(size.x * corner.x, 0.0, size.z * corner.y))
		out.append(Vector2(p.x, p.z))
	return out


# The doors among a parent's children (add_objects' doors).
static func doors_in(parent: Node) -> Array[Node3D]:
	var doors: Array[Node3D] = []
	for node: Node in parent.get_children():
		if node.has_meta("door"):
			doors.append(node as Node3D)
	return doors


# Shuts a door at once (one nobody's near enough to see move).
static func shut_door(node: Node3D) -> void:
	var door: Dictionary = node.get_meta("door")
	if float(door["open"]) != 0.0:
		door["open"] = 0.0
		node.position = door["closed"]


# Opens the doors someone is near (within a door's radius, a storey up or
# down at most) and closes the rest, at their styles' speeds. (The session
# gives it only the doors near the player: a planet has hundreds.)
static func update_doors(doors: Array[Node3D], people: Array[Vector3], delta: float) -> void:
	for node in doors:
		var door: Dictionary = node.get_meta("door")
		var closed: Vector3 = door["closed"]
		var near := false
		for at in people:
			if absf(at.y - closed.y) < 3.0 and Vector2(at.x - closed.x, at.z - closed.z).length() < float(door["radius"]):
				near = true
				break
		var open: float = door["open"]
		var target := 1.0 if near else 0.0
		if open == target:
			continue
		var rate := 1.0 / float(door["open_time"] if near else door["close_time"])
		open = move_toward(open, target, rate * delta)
		door["open"] = open
		node.position = closed + (door["slide"] as Vector3) * smoothstep(0.0, 1.0, open)


# Furniture in a building's cell is lit by that cell's lights, as the cell
# is (the outside, cell 0, by the sun).
static func _light_furniture(node: Node3D, building: Node3D, building_file: String, cell: int, cells: Dictionary) -> void:
	if cell <= 0:
		return
	if not cells.has(building_file):
		# (As load_lit lit its rooms: a dim room's lights, RoomMood's.)
		var layout: Variant = building.get_meta(SwgBuilding.LAYOUT) if building.has_meta(SwgBuilding.LAYOUT) \
				else JSON.parse_string(FileAccess.get_file_as_string(building_file.get_basename() + ".json"))
		cells[building_file] = layout["cells"] if layout is Dictionary else []
	var list: Array = cells[building_file]
	if cell >= list.size():
		return
	# From local transforms: the world may be built before the scene runs.
	# Both stand in the same parent.
	var to_building := building.transform.affine_inverse() * node.transform
	for mesh: MeshInstance3D in node.find_children("*", "MeshInstance3D", true, false):
		var in_node := Transform3D.IDENTITY
		var at: Node = mesh
		while at != node:
			in_node = (at as Node3D).transform * in_node
			at = at.get_parent()
		var surfaces := SwgBuilding.apply_cell_lighting(mesh, list[cell], to_building * in_node)
		if not building.has_meta(SwgBuilding.FURNITURE):
			building.set_meta(SwgBuilding.FURNITURE, {})
		var furniture: Dictionary = building.get_meta(SwgBuilding.FURNITURE)
		(furniture.get_or_add(cell, []) as Array).append_array(surfaces)


# Loops a creature's idle clip, from a moment of its own (by `seed`), so
# a herd doesn't breathe as one.
static func _breathe(node: Node3D, seed: int) -> void:
	var player := node.find_child("AnimationPlayer", true, false) as AnimationPlayer
	if player == null or not player.has_animation("idle"):
		return
	var idle := player.get_animation("idle")
	idle.loop_mode = Animation.LOOP_LINEAR
	player.play("idle")
	player.seek(idle.length * fposmod(seed * 0.618034, 1.0), true)


# How far an object is drawn (Stage 13: a planet's towns are kilometers
# apart, and all of them are placed at once): buildings from across a town,
# props less far, what's in rooms only from close by. Set on a model once;
# its copies keep it.
# (Times the player's View Distance, but for what's in a room: seen from
# close by only.)
static func _draw_distance(object: Dictionary) -> float:
	if int(object.get("inside", -1)) >= 0 and not object.get("building", false):
		return 150.0
	if object.get("building", false):
		return ViewDistance.of(3000.0)
	if object.get("particles", false):
		return ViewDistance.of(350.0)
	if object.get("creature", false):
		return ViewDistance.of(500.0)
	return ViewDistance.of(1200.0)


# What gate_far stops past its range (placed effects and creatures: a
# CPUParticles3D simulates, and an AnimationPlayer plays, whether it's drawn
# or not, and a planet's every town is placed), and the buildings whose
# rooms it shades only near.
const FAR_GATED_GROUP := &"swg_far_gated"
const GATE_RANGE := &"swg_gate_range"  # m: its draw distance
const GATED := &"swg_gated"            # gate_far hid it (and only then shows it again)
const GATE_SLACK := 1.15               # past its draw distance by this share before it stops
const GATE_SECONDS := 0.25
const ROOMED_GROUP := &"swg_roomed"
# A building's room meshes (NodePaths from it, on the template so its copies
# have them): their sun shadow is the building's shell's own from outside,
# so only a building near enough to be gone into casts theirs.
const ROOM_MESHES := &"swg_room_meshes"
const ROOMS_UNSHADOWED := &"swg_rooms_unshadowed"
const ROOM_SHADOW_MARGIN := 60.0       # m past its rooms' reach
static var _gate_wait := 0.0


static func _mark_rooms(building: Node3D) -> void:
	var outside: Node = null
	if building.has_meta(SwgBuilding.EXTERIOR):
		outside = building.get_node_or_null(building.get_meta(SwgBuilding.EXTERIOR))
	var paths: Array[NodePath] = []
	for found: Node in building.find_children("*_mesh", "MeshInstance3D", true, false) \
			+ building.find_children("*_beyond", "MeshInstance3D", true, false):
		if found != outside:
			paths.append(building.get_path_to(found))
	if not paths.is_empty() and building.has_meta(SwgBuilding.ROOMS_REACH):
		building.set_meta(ROOM_MESHES, paths)


# Each GATE_SECONDS (the session's, each frame): what FAR_GATED_GROUP holds
# hidden and stopped past its draw distance from `eye`, and going again once
# it's back in range; and a building's rooms casting the sun's shadow only
# while `eye` is within ROOM_SHADOW_MARGIN m of their reach.
# PerfSwitches.far_gate and room_shadow off: everything as placed.
static func gate_far(tree: SceneTree, eye: Vector3, delta: float) -> void:
	_gate_wait -= delta
	if _gate_wait > 0.0:
		return
	_gate_wait = GATE_SECONDS
	for found: Node in tree.get_nodes_in_group(FAR_GATED_GROUP):
		var node := found as Node3D
		if node == null:
			continue
		var reach := float(node.get_meta(GATE_RANGE, 350.0)) * GATE_SLACK
		var keep := not PerfSwitches.far_gate or node.global_position.distance_squared_to(eye) <= reach * reach
		var gated := node.has_meta(GATED)
		if keep and gated:
			node.remove_meta(GATED)
			node.visible = true
			node.process_mode = Node.PROCESS_MODE_INHERIT
		elif not keep and not gated:
			node.set_meta(GATED, true)
			node.visible = false
			node.process_mode = Node.PROCESS_MODE_DISABLED
	for found: Node in tree.get_nodes_in_group(ROOMED_GROUP):
		var building := found as Node3D
		if building == null:
			continue
		var reach := float(building.get_meta(SwgBuilding.ROOMS_REACH, 30.0)) + ROOM_SHADOW_MARGIN
		var cast := not PerfSwitches.room_shadow \
				or building.global_position.distance_squared_to(eye) <= reach * reach
		if cast != building.has_meta(ROOMS_UNSHADOWED):
			continue  # (as it should be)
		for path: NodePath in building.get_meta(ROOM_MESHES, []):
			var mesh := building.get_node_or_null(path) as GeometryInstance3D
			if mesh != null:
				mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if cast \
						else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		if cast:
			building.remove_meta(ROOMS_UNSHADOWED)
		else:
			building.set_meta(ROOMS_UNSHADOWED, true)


static func _set_draw_distance(model: Node, distance: float) -> void:
	if model is GeometryInstance3D:
		(model as GeometryInstance3D).visibility_range_end = distance
		(model as GeometryInstance3D).visibility_range_end_margin = distance * 0.05
	for child: Node in model.find_children("*", "GeometryInstance3D", true, false):
		(child as GeometryInstance3D).visibility_range_end = distance
		(child as GeometryInstance3D).visibility_range_end_margin = distance * 0.05
	# Rooms' lights only matter from close by.
	for child: Node in model.find_children("*", "Light3D", true, false):
		var light := child as Light3D
		light.distance_fade_enabled = true
		light.distance_fade_begin = minf(distance, 250.0)
		light.distance_fade_length = 50.0


static func _load_model(path: String) -> Node3D:
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(path, state) != OK:
		printerr("cannot load ", path)
		return null
	var model := document.generate_scene(state) as Node3D
	SwgBuilding.draw_additive(model)
	return model
