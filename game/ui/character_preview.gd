# The Load Character screen's 3D preview: the selected character standing on
# a lit plinth in a small world of its own (a SubViewport, as carousel_stage's
# unit select), turning slowly, or as the player drags it. The body is made
# as the game makes it (PlayerAppearance.load_character: species, height,
# body and face sliders, colours, hair), dressed in what it last wore
# (PlayerAppearance.set_worn_models; character_looks.gd says what) with its
# weapon in hand, and posed by its Soldier, standing at ease. The screen
# draws texture() where it wants it; a look already showing isn't made again.
#
# The plinth is Battlefront II's front end's: dark steel, a blue ring of
# light round its top and a pool of its light under the feet; lit by a warm key light and a cold blue rim, through AgX as
# the worlds are (docs/LIGHTING.md).
extends SubViewport

const PlayerAppearance = preload("res://rendering/player_appearance.gd")
const Lighting = preload("res://rendering/lighting.gd")
const TURN_SPEED := 0.35     # radians a second, turning by itself
const RESUME_AFTER := 3.0    # s after a drag before it turns by itself again
const START_YAW := -0.45     # a three-quarter view, facing the camera (yaw 0 faces -Z, toward it)
const PLINTH_TOP := 0.14     # m: where the feet stand
const PLINTH_RADIUS := 0.62
const RING := Color(0.35, 0.65, 1.0)
const FOV := 30.0

var turning := true          # off while the player drags it round
var character: Dictionary = {}  # PlayerAppearance.load_character's, dressed; {} for none
var yaw := START_YAW
var _hold := 0.0             # s left before it turns by itself again
var _key := ""
var _camera: Camera3D
var _stand: Node3D           # the character's parent, on the plinth
var _eye := 1.6
var _stowed := false         # no weapon known: empty-handed, at ease (Soldier's stowed stance)


func _init() -> void:
	own_world_3d = true
	transparent_bg = true
	size = Vector2i(420, 440)
	msaa_3d = Viewport.MSAA_4X
	render_target_update_mode = SubViewport.UPDATE_DISABLED
	var env := Environment.new()
	env.background_mode = Environment.BG_CLEAR_COLOR
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.36, 0.4, 0.5)
	env.ambient_light_energy = 1.0
	Lighting._tonemap(env)  # (AgX, as every world: docs/LIGHTING.md)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	# Key: warm, high at the front right, its shadow on the plinth.
	var key := DirectionalLight3D.new()
	key.rotation_degrees = Vector3(-40, 155, 0)
	key.light_energy = 1.6
	key.light_color = Color(1.0, 0.95, 0.88)
	key.shadow_enabled = true
	key.directional_shadow_max_distance = 12.0
	add_child(key)
	# Rim: Battlefront's blue, from behind at the left.
	var rim := DirectionalLight3D.new()
	rim.rotation_degrees = Vector3(-18, -20, 0)
	rim.light_energy = 1.2
	rim.light_color = Color(0.45, 0.7, 1.0)
	add_child(rim)
	var fill := DirectionalLight3D.new()
	fill.rotation_degrees = Vector3(-8, -150, 0)
	fill.light_energy = 0.35
	fill.light_color = Color(0.8, 0.86, 1.0)
	add_child(fill)
	# The ring's light on the feet and shins.
	var glow := OmniLight3D.new()
	glow.position = Vector3(0, PLINTH_TOP + 0.45, -0.35)  # (in front, off the steel: no hot spot on it)
	glow.omni_range = 1.4
	glow.light_energy = 0.5
	glow.light_color = RING
	add_child(glow)
	add_child(plinth())
	_stand = Node3D.new()
	add_child(_stand)
	_camera = Camera3D.new()
	_camera.fov = FOV
	add_child(_camera)
	_frame_camera()
	size_changed.connect(_frame_camera)  # (the screen sizes it to where it's drawn)


func set_active(on: bool) -> void:
	render_target_update_mode = SubViewport.UPDATE_ALWAYS if on else SubViewport.UPDATE_DISABLED


func texture() -> Texture2D:
	return get_texture()


# The selected character: its list record (species, gender, appearance) and
# `look` (character_looks.gd: worn, weapon, anim_set). An empty record shows
# the plinth alone.
func show_character(record: Dictionary, look: Dictionary) -> void:
	var species := str(record.get("species", "human"))
	var gender := str(record.get("gender", "male"))
	var appearance := str(record.get("appearance", ""))
	var worn := str(look.get("worn", ""))
	var weapon := str(look.get("weapon", ""))
	var anim_set := str(look.get("anim_set", "rifle"))
	var key := "" if record.is_empty() else "|".join([species, gender, appearance, worn, weapon, anim_set])
	if key == _key:
		return
	_key = key
	_clear()
	yaw = START_YAW
	_hold = 0.0
	if record.is_empty():
		return
	var made := PlayerAppearance.load_character(species, gender, appearance, "",
			PlayerAppearance.override_path_from_worn(worn))
	if made.is_empty():
		return
	character = made
	_stand.add_child(character["model"])
	if not worn.begins_with("override:"):
		PlayerAppearance.set_worn_models(character, worn)
	var soldier: Variant = character.get("soldier")
	if soldier != null:
		soldier.set_anim_set(anim_set if anim_set != "" else "rifle")
		soldier.set_weapon(weapon if weapon != "" else "none")
	_stowed = weapon == ""
	_eye = float(character.get("eye_height", 1.6))
	_frame_camera()
	_pose(0.0)


func rotate_by(radians: float) -> void:
	yaw += radians
	_hold = RESUME_AFTER


func _process(delta: float) -> void:
	if render_target_update_mode == SubViewport.UPDATE_DISABLED:
		return
	if _hold > 0.0:
		_hold -= delta
	elif turning:
		yaw += TURN_SPEED * delta
	_pose(delta)


func _pose(delta: float) -> void:
	var soldier: Variant = character.get("soldier")
	if soldier == null:
		return
	soldier.pose({"position": Vector3(0, PLINTH_TOP, 0), "velocity": Vector3.ZERO, "yaw": yaw, "pitch": 0.0,
			"alive": true, "reloading": false, "stowed": _stowed}, delta)


func _clear() -> void:
	var model: Variant = character.get("model")
	if is_instance_valid(model) and model is Node:
		(model as Node).queue_free()
	character = {}


# The whole body and the plinth's front edge in view, a little from above,
# whatever its height (an Ithorian's 2.3 m or a Sullustan's 1.5) and the
# viewport's shape.
func _frame_camera() -> void:
	# From under the plinth's front edge (the camera looks down a little) to over the head.
	var top := PLINTH_TOP + _eye / 0.9 + 0.12
	var bottom := -0.3
	var center_y := (top + bottom) * 0.5
	var half_v := tan(deg_to_rad(FOV * 0.5))
	var half_h := half_v * float(size.x) / maxf(1.0, float(size.y))
	var distance := maxf((top - bottom) * 0.5 / half_v, (PLINTH_RADIUS + 0.25) / half_h) * 1.04
	var from := Vector3(0.0, center_y + distance * 0.1, -distance)
	# (Its parent is the viewport: local is global, and it may not be in the tree yet.)
	_camera.transform = Transform3D(Basis.looking_at(Vector3(0.0, center_y, 0.0) - from, Vector3.UP), from)


# Dark steel, a ring of light round its top, the halo under the feet; its
# top PLINTH_TOP over its origin (the creator's stage stands on one too).
static func plinth() -> Node3D:
	var plinth := Node3D.new()
	plinth.name = "Plinth"
	var base := MeshInstance3D.new()
	var drum := CylinderMesh.new()
	drum.top_radius = PLINTH_RADIUS
	drum.bottom_radius = PLINTH_RADIUS + 0.08
	drum.height = PLINTH_TOP
	drum.radial_segments = 64
	base.mesh = drum
	var steel := StandardMaterial3D.new()
	steel.albedo_color = Color(0.13, 0.14, 0.17)
	steel.metallic = 0.75
	steel.roughness = 0.38
	base.material_override = steel
	base.position.y = PLINTH_TOP * 0.5
	plinth.add_child(base)
	var ring := MeshInstance3D.new()
	var torus := TorusMesh.new()
	torus.inner_radius = PLINTH_RADIUS - 0.018
	torus.outer_radius = PLINTH_RADIUS + 0.012
	torus.rings = 96
	torus.ring_segments = 8
	ring.mesh = torus
	var light := StandardMaterial3D.new()
	light.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	light.albedo_color = RING
	light.emission_enabled = true
	light.emission = RING
	light.emission_energy_multiplier = 3.0
	ring.material_override = light
	ring.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	ring.position.y = PLINTH_TOP
	plinth.add_child(ring)
	# A soft pool of the ring's light on its top, fading out before its edge.
	var pool := GradientTexture2D.new()
	pool.fill = GradientTexture2D.FILL_RADIAL
	pool.fill_from = Vector2(0.5, 0.5)
	pool.fill_to = Vector2(1.0, 0.5)
	var fade := Gradient.new()
	fade.set_color(0, Color(1, 1, 1, 0.55))
	fade.set_color(1, Color(1, 1, 1, 0.0))
	pool.gradient = fade
	var halo := MeshInstance3D.new()
	var quad := PlaneMesh.new()  # (facing up)
	quad.size = Vector2.ONE * PLINTH_RADIUS * 1.9
	halo.mesh = quad
	var glow := StandardMaterial3D.new()
	glow.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	glow.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	glow.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	glow.albedo_texture = pool
	glow.albedo_color = Color(RING.r, RING.g, RING.b, 0.6)
	halo.material_override = glow
	halo.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	halo.position.y = PLINTH_TOP + 0.003
	plinth.add_child(halo)
	return plinth
