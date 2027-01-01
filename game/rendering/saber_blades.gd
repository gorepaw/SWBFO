# A lightsaber's blades (docs/JEDI.md, J3): one from each of its hilt's blade
# points (bf2tool export-weapon: hp_muzzle, a double saber's hp_fire1 and
# hp_fire2; the blade runs along the point's +Z), drawn as Battlefront II
# draws them: its blade texture (<colour>lightsabre.png: a white core in a
# glow of its colour, the rounded tip at its left) on a strip that turns to
# face the camera, a soft light of its colour, and a fading trail behind
# the blade as it swings. The blade grows out when it's shown and is gone
# with the hilt (stowed: the hilt hidden).
#
#   var blades := SaberBlades.new()
#   blades.attach(weapon_node, "green")   # again for another hilt or colour
#   blades.update(delta)                  # each frame
extends RefCounted

const RoomLights = preload("res://rendering/room_lights.gd")

const BLADE_LENGTH := 1.0   # m (Battlefront's LightSaberLength, every saber's)
const BLADE_WIDTH := 0.08   # m (LightSaberWidth): the strip's half width
const IGNITE_TIME := 0.18   # s the blade takes to grow out
const TRAIL_TIME := 0.12    # s a trail lasts
const TRAIL_MIN_SPEED := 2.0  # m/s the tip must move for a trail
const TRAIL_JUMP := 1.0     # m the tip may move between frames: further is a cut (a new pose), not a swing
const TRAIL_FROM := 0.45    # of the blade, where its trail starts (the tip sweeps it)
const TRAIL_ALPHA := 0.35
const LIGHT_ENERGY := 0.4
const LIGHT_RANGE := 2.2
# Each colour: its texture (weapons/bf2/, from the class that uses it) and its
# trail colour (LightSaberTrailColor).
const COLOURS := {
	"green": ["greenlightsabre", Color8(82, 255, 7)],
	"blue": ["bluelightsabre", Color8(7, 85, 255)],
	"red": ["redlightsabre", Color8(255, 0, 0)],
	"darkred": ["darkredlightsabre", Color8(255, 0, 0)],
	"violet": ["violetlightsaber", Color8(189, 7, 255)],
}
const SHADER := """
shader_type spatial;
render_mode unshaded, blend_add, cull_disabled, depth_draw_never, shadows_disabled, skip_vertex_transform;
uniform sampler2D blade_texture : source_color, filter_linear, repeat_disable;
uniform float half_width = 0.08;
uniform float blade_length = 1.0;
uniform float grown = 1.0;
uniform float intensity = 1.4;
void vertex() {
	// VERTEX.x: -1 or 1 across; VERTEX.z: 0 (the hilt) to 1 (the tip).
	vec3 corner = VERTEX;
	vec3 base = (MODELVIEW_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
	vec3 axis = normalize((MODELVIEW_MATRIX * vec4(0.0, 0.0, 1.0, 0.0)).xyz);
	float reach = blade_length * grown;
	vec3 p = base + axis * mix(-0.02, reach + half_width * 0.6, corner.z);
	vec3 side = cross(axis, normalize(-p));
	side = length(side) > 1e-4 ? normalize(side) : vec3(1.0, 0.0, 0.0);
	VERTEX = p + side * corner.x * half_width;
	NORMAL = normalize(-p);
	UV = vec2(1.0 - corner.z, corner.x * 0.5 + 0.5);
}
void fragment() {
	vec4 t = texture(blade_texture, UV);
	ALBEDO = t.rgb * intensity;
	ALPHA = t.a;
}
"""
const TRAIL_SHADER := """
shader_type spatial;
render_mode unshaded, blend_add, cull_disabled, depth_draw_never, shadows_disabled;
void fragment() {
	ALBEDO = COLOR.rgb;
	ALPHA = COLOR.a;
}
"""

static var _shader: Shader
static var _trail_shader: Shader
static var _strip: ArrayMesh
static var _textures := {}  # texture name -> Texture2D (null: missing)

var _weapon: Node3D
var _colour := ""
var _blades: Array[Dictionary] = []  # {point, mesh, material, light, trail, samples}
var _grown := 0.0
var _was_visible := false


# Blades on `weapon`'s blade points in `colour` ("" or an unknown colour:
# none). Replaces any it had.
func attach(weapon: Node3D, colour: String) -> void:
	if weapon == _weapon and colour == _colour:
		return
	clear()
	_weapon = weapon
	_colour = colour
	if weapon == null or not COLOURS.has(colour):
		return
	var texture := _texture(str(COLOURS[colour][0]))
	if texture == null:
		return
	var tint: Color = COLOURS[colour][1]
	for point in _points(weapon):
		var material := ShaderMaterial.new()
		material.shader = _blade_shader()
		material.set_shader_parameter("blade_texture", texture)
		material.set_shader_parameter("half_width", BLADE_WIDTH)
		material.set_shader_parameter("blade_length", BLADE_LENGTH)
		material.set_shader_parameter("grown", 0.0)
		var mesh := MeshInstance3D.new()
		mesh.name = "SaberBlade"
		mesh.mesh = _strip_mesh()
		mesh.material_override = material
		mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		mesh.extra_cull_margin = BLADE_LENGTH + 0.5  # (its shader moves its corners)
		point.add_child(mesh)
		var light := OmniLight3D.new()
		light.name = "SaberLight"
		light.light_color = tint
		light.light_energy = 0.0
		light.omni_range = LIGHT_RANGE
		light.shadow_enabled = false
		light.position = Vector3(0, 0, BLADE_LENGTH * 0.5)
		light.add_to_group(RoomLights.MOVING)  # (lights a building's rooms)
		point.add_child(light)
		var trail := MeshInstance3D.new()
		trail.name = "SaberTrail"
		trail.top_level = true  # drawn where the blade was, in the world
		trail.mesh = ImmediateMesh.new()
		var trail_material := ShaderMaterial.new()
		trail_material.shader = _trail_material_shader()
		trail.material_override = trail_material
		trail.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		point.add_child(trail)
		trail.global_transform = Transform3D.IDENTITY
		_blades.append({"point": point, "material": material, "light": light, "trail": trail,
				"tint": tint, "samples": []})
	_grown = 0.0


func clear() -> void:
	for blade in _blades:
		for key in ["light", "trail"]:
			var node: Node = blade[key]
			if is_instance_valid(node):
				node.queue_free()
		var point: Node3D = blade["point"]
		if is_instance_valid(point):
			var mesh := point.get_node_or_null("SaberBlade")
			if mesh != null:
				mesh.queue_free()
	_blades.clear()
	_weapon = null
	_colour = ""


func has_blades() -> bool:
	return not _blades.is_empty()


# Grows the blades out (when the hilt's just been shown), lights them, and
# lays their trails.
func update(delta: float) -> void:
	if _blades.is_empty() or not is_instance_valid(_weapon):
		return
	var shown := _weapon.is_visible_in_tree()
	if shown and not _was_visible:
		_grown = 0.0
	_was_visible = shown
	_grown = minf(1.0, _grown + delta / IGNITE_TIME) if shown else 0.0
	var now := Time.get_ticks_msec() / 1000.0
	for blade in _blades:
		(blade["material"] as ShaderMaterial).set_shader_parameter("grown", _grown)
		(blade["light"] as OmniLight3D).light_energy = LIGHT_ENERGY * _grown
		_lay_trail(blade, shown, now)


# The trail: where the blade's been these last TRAIL_TIME, a ribbon from
# hilt to tip that fades with age, while the tip moves fast enough.
func _lay_trail(blade: Dictionary, shown: bool, now: float) -> void:
	var point: Node3D = blade["point"]
	var samples: Array = blade["samples"]
	var mesh: ImmediateMesh = (blade["trail"] as MeshInstance3D).mesh
	mesh.clear_surfaces()
	if not shown:
		samples.clear()
		return
	var g := point.global_transform
	var reach := BLADE_LENGTH * _grown
	var base := g.origin + g.basis.z.normalized() * reach * TRAIL_FROM
	var tip := g.origin + g.basis.z.normalized() * reach
	if not samples.is_empty() and (samples[0][2] as Vector3).distance_to(tip) > TRAIL_JUMP:
		samples.clear()
	samples.push_front([now, base, tip])
	while samples.size() > 2 and now - float(samples[-1][0]) > TRAIL_TIME:
		samples.pop_back()
	if samples.size() < 2:
		return
	var span := float(samples[0][0]) - float(samples[-1][0])
	var moved := (samples[0][2] as Vector3).distance_to(samples[-1][2])
	if span <= 0.0 or moved / span < TRAIL_MIN_SPEED:
		return
	var tint: Color = blade["tint"]
	mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLE_STRIP)
	for sample: Array in samples:
		var fade := clampf(1.0 - (now - float(sample[0])) / TRAIL_TIME, 0.0, 1.0)
		var c := Color(tint.r, tint.g, tint.b, TRAIL_ALPHA * fade)
		mesh.surface_set_color(Color(c.r, c.g, c.b, 0.0))
		mesh.surface_add_vertex(sample[1])
		mesh.surface_set_color(c)
		mesh.surface_add_vertex(sample[2])
	mesh.surface_end()


# Its blade points: hp_muzzle (one blade), hp_fire1 and hp_fire2 (a double).
static func _points(weapon: Node3D) -> Array[Node3D]:
	var out: Array[Node3D] = []
	for name in ["hp_muzzle", "hp_fire1", "hp_fire2"]:
		var point := weapon.find_child(name, true, false) as Node3D
		if point != null:
			out.append(point)
	return out


static func _texture(name: String) -> Texture2D:
	if not _textures.has(name):
		var path := "res://imported_assets/weapons/bf2/%s.png" % name
		var texture: Texture2D = null
		if ResourceLoader.exists(path):
			texture = load(path) as Texture2D
		elif FileAccess.file_exists(path):
			var image := Image.load_from_file(ProjectSettings.globalize_path(path))
			if image != null:
				texture = ImageTexture.create_from_image(image)
		_textures[name] = texture
	return _textures[name]


static func _blade_shader() -> Shader:
	if _shader == null:
		_shader = Shader.new()
		_shader.code = SHADER
	return _shader


static func _trail_material_shader() -> Shader:
	if _trail_shader == null:
		_trail_shader = Shader.new()
		_trail_shader.code = TRAIL_SHADER
	return _trail_shader


# A strip of two quads' corners: x -1 or 1 across, z 0 or 1 along.
static func _strip_mesh() -> ArrayMesh:
	if _strip == null:
		var vertices := PackedVector3Array([Vector3(-1, 0, 0), Vector3(1, 0, 0), Vector3(-1, 0, 1), Vector3(1, 0, 1)])
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = vertices
		arrays[Mesh.ARRAY_INDEX] = PackedInt32Array([0, 1, 2, 2, 1, 3])
		_strip = ArrayMesh.new()
		_strip.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		_strip.custom_aabb = AABB(Vector3(-1, -1, -0.5), Vector3(2, 2, 2.5))
	return _strip
