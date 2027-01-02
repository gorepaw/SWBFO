# Dim rooms lit by their fittings (cantinas/lighting.ini; docs/LIGHTING.md,
# "Dim rooms"). Galaxies lit each room with an ambient and three parallel
# lights reaching every wall alike, and a few point lights; a building named
# in lighting.ini has that fill turned down, its point lights made to end,
# its glowing parts glow (the texture's alpha, as Galaxies' emissive shaders
# had it), and each of its fittings (by material) given a point light and a
# halo.
#
# It all goes into the cells' own lights, before SwgBuilding.load_lit lights
# the rooms with them: the walls take them in their shader (no Godot lights),
# and RoomLights lights the people in a room by the same list.
#
#   RoomMood.apply(building, layout, parts, model_path)   # in load_lit
extends RefCounted

const LIGHTING := "res://cantinas/lighting.ini"
const HALO_SHADER = preload("res://rendering/swg_fixture_halo.gdshader")
const HALO_TEXTURE := "res://imported_assets/effects/swg_entertainer/light_blink_glow_add.png"  # Galaxies' glow
const GLOW := "glow"            # a cell's key after apply: {material name part: strength}
const FIXTURES := "[fixtures]"  # a mood's fixture* sections (not a key the ini can have)
const LAMPS := "[lamps]"        # and its lamp* sections
const PEOPLE := "people_color"  # an ambient light's key after apply: its color on people (RoomLights)
const MAX_POINTS := 16          # per cell; matches swg_cell.gdshaderinc
const CLUSTER_GAP := 0.4        # m: a fitting's vertices lie within this of each other
const MIN_VERTICES := 12        # fewer is a stray triangle, not a fitting
const HALO_RANGE := 60.0        # m the halos are drawn to
const HALOS := "RoomHalos"      # the halos' node in a building

static var _moods := {}         # model file -> its mood ({} none); filled on first use
static var _halo_material: ShaderMaterial


# A model's mood (its lighting.ini section as a Dictionary, its fixture* and
# lamp* sections listed under FIXTURES and LAMPS), {} with none.
static func of(model_path: String) -> Dictionary:
	if OS.get_environment("SWBFO_ROOM_MOOD") == "0":
		return {}  # (Galaxies' own lighting, for comparison shots)
	if _moods.is_empty():
		_moods[""] = {}
		var ini := ConfigFile.new()
		if ini.load(LIGHTING) == OK:
			for section: String in ini.get_sections():
				if section.contains("."):
					continue
				var mood := {FIXTURES: [], LAMPS: []}
				for key: String in ini.get_section_keys(section):
					mood[key] = ini.get_value(section, key)
				for sub: String in ini.get_sections():
					if sub.begins_with(section + ".fixture") or sub.begins_with(section + ".lamp"):
						var entry := {}
						for key: String in ini.get_section_keys(sub):
							entry[key] = ini.get_value(sub, key)
						(mood[FIXTURES if sub.begins_with(section + ".fixture") else LAMPS] as Array).append(entry)
				for model: Variant in mood.get("models", []):
					var own := mood.duplicate()  # (a lamp may be for only some of them)
					own[LAMPS] = (mood[LAMPS] as Array).filter(func(lamp: Dictionary) -> bool:
						return (lamp.get("models", mood["models"]) as Array).has(model))
					_moods[str(model)] = own
	return _moods.get(model_path.get_file().get_basename(), {})


# Applies `model_path`'s mood, if it has one, to `layout`'s cells (their
# lights, changed in place) and hangs its halos in `building`. `parts`:
# SwgBuilding.cell_parts(building, layout["cells"]), its materials still the
# glTF's.
static func apply(building: Node3D, layout: Dictionary, parts: Array[Dictionary], model_path: String) -> void:
	var mood := of(model_path)
	if mood.is_empty():
		return
	var cells: Array = layout["cells"]
	var halos: Array = []  # [position, color, size]
	var overrides: Dictionary = mood.get("cells", {})
	for i in range(1, cells.size()):  # (cell 0 is the outside)
		var cell: Dictionary = cells[i]
		var own: Dictionary = overrides.get(str(cell.get("name", "")), {})
		var fill := float(own.get("fill", mood.get("fill", 1.0)))
		var ambient := float(own.get("ambient", mood.get("ambient", 1.0)))
		var people := float(own.get("people_ambient", mood.get("people_ambient", ambient)))
		var lamps := float(own.get("lamps", mood.get("lamps", 1.0)))
		var falloff := float(mood.get("lamp_falloff", 0.0))
		var lights: Array = []
		for light: Dictionary in cell["lights"]:
			var changed := light.duplicate()
			match str(light["kind"]):
				"ambient":
					changed["color"] = _scaled(light["color"], ambient)
					changed[PEOPLE] = _scaled(light["color"], people)
				"parallel":
					changed["color"] = _scaled(light["color"], fill)
				"point":
					changed["color"] = _scaled(light["color"], lamps)
					var a: Array = (light["attenuation"] as Array).duplicate()
					a[2] = float(a[2]) + falloff
					changed["attenuation"] = a
			lights.append(changed)
		cell["lights"] = lights
		cell[GLOW] = mood.get("glow", {})
		var mesh := parts[i].get("mesh") as MeshInstance3D if i < parts.size() else null
		if mesh != null:
			for fixture: Dictionary in mood[FIXTURES]:
				for at: Array in fittings(building, mesh, str(fixture["material"]), float(fixture.get("out", 0.3)),
						int(fixture.get("least", MIN_VERTICES))):
					_add_light(cell, at[0], fixture, halos, at[1])
	for lamp: Dictionary in mood[LAMPS]:
		for cell: Dictionary in cells:
			if str(cell.get("name", "")) == str(lamp.get("cell", "")):
				_add_light(cell, lamp["at"], lamp, halos, lamp["at"])
	if not halos.is_empty():
		building.add_child(_halos(halos))


# Where each fitting drawn with `material` (a part of its name) stands in
# `mesh`, in the building's space: [[its light, `out` m before it; its
# middle]]. Its vertices are grouped by nearness; it faces the way its
# normals do on the whole (or, a fitting round all over, into the room).
static func fittings(building: Node3D, mesh: MeshInstance3D, material: String, out: float,
		least := MIN_VERTICES) -> Array:
	var xf := Transform3D.IDENTITY
	var node: Node = mesh
	while node != null and node != building:
		xf = (node as Node3D).transform * xf
		node = node.get_parent()
	var points := PackedVector3Array()
	var normals := PackedVector3Array()
	for s in mesh.mesh.get_surface_count():
		var drawn := mesh.get_active_material(s)
		if drawn == null or not drawn.resource_name.contains(material):
			continue
		var arrays := mesh.mesh.surface_get_arrays(s)
		var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var faces: Variant = arrays[Mesh.ARRAY_NORMAL]
		for v in vertices.size():
			points.append(xf * vertices[v])
			normals.append(xf.basis * ((faces as PackedVector3Array)[v]) if faces is PackedVector3Array else Vector3.ZERO)
	var groups: Array = []  # [AABB, summed normal, count]
	for v in points.size():
		var home: Array = []
		for group: Array in groups:
			if (group[0] as AABB).grow(CLUSTER_GAP).has_point(points[v]):
				home = group
				break
		if home.is_empty():
			groups.append([AABB(points[v], Vector3.ZERO), normals[v], 1])
		else:
			home[0] = (home[0] as AABB).expand(points[v])
			home[1] = (home[1] as Vector3) + normals[v]
			home[2] = int(home[2]) + 1
	var room := xf * mesh.get_aabb().get_center()
	var out_list: Array = []
	for group: Array in groups:
		if int(group[2]) < least:
			continue
		var middle := (group[0] as AABB).get_center()
		var facing: Vector3 = (group[1] as Vector3) / float(group[2])
		facing.y = 0.0
		if facing.length() < 0.3:
			facing = Vector3(room.x - middle.x, 0.0, room.z - middle.z)
		out_list.append([middle + facing.normalized() * out, middle])
	return out_list


static func _add_light(cell: Dictionary, at: Vector3, spec: Dictionary, halos: Array, middle: Vector3) -> void:
	var points := 0
	for light: Dictionary in cell["lights"]:
		if str(light["kind"]) == "point":
			points += 1
	if points >= MAX_POINTS:
		return
	var color: Color = spec.get("color", Color.WHITE)
	var energy := float(spec.get("energy", 1.0))
	var falloff: Vector3 = spec.get("falloff", Vector3(0, 1, 0))
	(cell["lights"] as Array).append({"kind": "point", "color": [color.r * energy, color.g * energy, color.b * energy],
			"position": [at.x, at.y, at.z], "direction": [0.0, -1.0, 0.0],
			"attenuation": [falloff.x, falloff.y, falloff.z]})
	var size := float(spec.get("halo", 0.0))
	if size > 0.0:
		# Just before the fitting, toward its light: out of the wall.
		var toward := (at - middle)
		var before := middle + (toward.normalized() * minf(0.2, toward.length()) if toward.length() > 0.01 else Vector3.ZERO)
		halos.append([before, Color(color, float(spec.get("halo_strength", 1.0))), size])


static func _scaled(color: Array, by: float) -> Array:
	return [float(color[0]) * by, float(color[1]) * by, float(color[2]) * by]


# The halos, one MultiMesh drawn at once (swg_fixture_halo.gdshader faces
# each to the camera).
static func _halos(halos: Array) -> MultiMeshInstance3D:
	var quad := QuadMesh.new()
	quad.size = Vector2.ONE
	var multi := MultiMesh.new()
	multi.transform_format = MultiMesh.TRANSFORM_3D
	multi.use_colors = true
	multi.mesh = quad
	multi.instance_count = halos.size()
	for i in halos.size():
		var size := float(halos[i][2])
		multi.set_instance_transform(i, Transform3D(Basis.from_scale(Vector3.ONE * size), halos[i][0]))
		multi.set_instance_color(i, halos[i][1])
	var drawn := MultiMeshInstance3D.new()
	drawn.name = HALOS
	drawn.multimesh = multi
	drawn.material_override = halo_material()
	drawn.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	drawn.visibility_range_end = HALO_RANGE
	return drawn


static func halo_material() -> ShaderMaterial:
	if _halo_material == null:
		_halo_material = ShaderMaterial.new()
		_halo_material.shader = HALO_SHADER
		# (Read as the effects' own textures are: SwgParticles, CantinaLights.)
		var image := Image.new()
		var bytes := FileAccess.get_file_as_bytes(HALO_TEXTURE)
		if not bytes.is_empty() and image.load_png_from_buffer(bytes) == OK:
			image.generate_mipmaps()
			_halo_material.set_shader_parameter("glow_texture", ImageTexture.create_from_image(image))
	return _halo_material
