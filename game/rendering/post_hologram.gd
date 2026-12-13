# A command post's hologram, as Battlefront II projects it: the holder's
# insignia turning over the post, an inverted cone of light up to it from
# the lens, and a light in its color. One way for queued battles
# (battle_ui.gd) and open-world city battles (city_battle_posts.gd).
#
# The spec is a post's "hologram" in an exported map's objects.json (from its
# HoloOdf: images by side, height, size, rotate_rate, light_radius), its
# images relative to that map's folder.
extends RefCounted

const LENS_HEIGHT := 0.32
const LENS_RADIUS := 0.15

static var _cone_shader: Shader


# Makes one under `parent`, over `position` (parent space); hidden until
# update() shows a side. `map_dir`: the map's folder, as "imported_assets/maps/cor1".
static func make(parent: Node3D, position: Vector3, spec: Dictionary, map_dir: String) -> Dictionary:
	var pivot := Node3D.new()
	pivot.position = position + Vector3.UP * float(spec["height"])
	pivot.scale = Vector3.ONE * float(spec["size"])
	parent.add_child(pivot)
	var images := {}
	for side: String in spec["images"]:
		var document := GLTFDocument.new()
		var state := GLTFState.new()
		var file := ProjectSettings.globalize_path("res://" + map_dir.path_join(spec["images"][side]))
		if document.append_from_file(file, state) != OK:
			continue
		var scene: Node3D = document.generate_scene(state)
		scene.visible = false
		pivot.add_child(scene)
		var materials: Array = []
		for mesh: MeshInstance3D in scene.find_children("*", "MeshInstance3D", true, false):
			mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			for surface in mesh.mesh.get_surface_count():
				var source := mesh.mesh.surface_get_material(surface) as StandardMaterial3D
				var glow := source.duplicate() as StandardMaterial3D if source != null else StandardMaterial3D.new()
				glow.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
				glow.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
				glow.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
				glow.cull_mode = BaseMaterial3D.CULL_DISABLED
				glow.no_depth_test = false
				mesh.set_surface_override_material(surface, glow)
				materials.append(glow)
		images[side] = {"node": scene, "materials": materials}
	var light := OmniLight3D.new()
	light.omni_range = float(spec["light_radius"])
	light.light_energy = 0.5
	light.visible = false
	light.position = position + Vector3.UP * float(spec["height"])
	parent.add_child(light)
	var height := float(spec["height"]) - LENS_HEIGHT
	var cylinder := CylinderMesh.new()
	cylinder.bottom_radius = LENS_RADIUS
	cylinder.top_radius = 0.34 * float(spec["size"])
	cylinder.height = height
	cylinder.radial_segments = 32
	cylinder.rings = 1
	cylinder.cap_top = false
	cylinder.cap_bottom = false
	var cone_material := ShaderMaterial.new()
	cone_material.shader = cone_shader()
	cone_material.set_shader_parameter("cone_height", height)
	var cone := MeshInstance3D.new()
	cone.mesh = cylinder
	cone.material_override = cone_material
	cone.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	cone.visible = false
	cone.position = position + Vector3.UP * (LENS_HEIGHT + height / 2)
	parent.add_child(cone)
	return {"pivot": pivot, "images": images, "light": light, "cone": cone, "cone_material": cone_material,
			"rate": float(spec["rotate_rate"])}


# Shows `side`'s insignia ("alliance", "empire", "republic", "cis"; "" for
# none: all hidden) in `color`, turning and flickering by `elapsed` seconds.
static func update(holo: Dictionary, side: String, color: Color, elapsed: float) -> void:
	var flicker := 0.85 + 0.15 * sin(elapsed * 23.0) * sin(elapsed * 7.0)
	(holo["pivot"] as Node3D).rotation.y = elapsed * float(holo["rate"]) * TAU
	for key: String in holo["images"]:
		var image: Dictionary = holo["images"][key]
		(image["node"] as Node3D).visible = key == side
		if key == side:
			for material: StandardMaterial3D in image["materials"]:
				material.albedo_color = Color(color, 0.55 * flicker)
	var light: OmniLight3D = holo["light"]
	light.visible = side != ""
	light.light_color = color
	(holo["cone"] as Node3D).visible = side != ""
	var cone_material: ShaderMaterial = holo["cone_material"]
	cone_material.set_shader_parameter("color", color)
	cone_material.set_shader_parameter("strength", flicker)


# Frees what make() made.
static func free_hologram(holo: Dictionary) -> void:
	for key: String in ["pivot", "light", "cone"]:
		var node: Variant = holo.get(key)
		if node != null and is_instance_valid(node):
			(node as Node).queue_free()


static func cone_shader() -> Shader:
	if _cone_shader == null:
		_cone_shader = Shader.new()
		_cone_shader.code = """
shader_type spatial;
render_mode unshaded, blend_add, cull_disabled, depth_draw_never, shadows_disabled;
uniform vec3 color : source_color = vec3(1.0);
uniform float strength = 1.0;
uniform float cone_height = 3.0;
varying float up;
void vertex() {
	up = clamp(VERTEX.y / cone_height + 0.5, 0.0, 1.0);
}
void fragment() {
	float rim = pow(1.0 - abs(dot(normalize(NORMAL), normalize(VIEW))), 2.0);
	float fade = mix(1.0, 0.15, up) * smoothstep(0.0, 0.06, up) * smoothstep(1.0, 0.85, up);
	float scan = 0.8 + 0.2 * sin(up * 70.0 - TIME * 6.0);
	float streaks = 0.85 + 0.15 * sin(UV.x * 6.2832 * 9.0 + TIME * 0.7);
	ALBEDO = color;
	ALPHA = clamp((0.12 + 0.5 * rim) * fade * scan * streaks * strength, 0.0, 1.0);
}
"""
	return _cone_shader


# A command post's hologram spec from the first exported map whose posts
# have all four sides' insignia, with that map's folder: {spec, dir}, or {}.
static func any_map_spec() -> Dictionary:
	var maps := DirAccess.open("res://imported_assets/maps")
	if maps == null:
		return {}
	var names := maps.get_directories()
	names.sort()
	for map_name: String in names:
		var path := "res://imported_assets/maps/%s/%s.objects.json" % [map_name, map_name]
		if not FileAccess.file_exists(path):
			continue
		var data: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
		if not data is Dictionary:
			continue
		for object: Dictionary in data.get("objects", []):
			var spec: Dictionary = object.get("hologram", {})
			var images: Dictionary = spec.get("images", {})
			if images.size() < 4 or images.values().any(func(f: Variant) -> bool: return str(f).contains("com_icon_swap")):
				continue
			return {"spec": spec, "dir": "imported_assets/maps/" + map_name}
	return {}
