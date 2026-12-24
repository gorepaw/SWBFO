# A cantina's disco balls: Galaxies' colored lights' ball (an entertainer's
# stage effect, cef_entertainer_coloredlights_discoball: swgtool
# export-effects) hung over the dance floor before the stage and over the
# stage, turning, its beams (the effect's own pt_spot_beam texture) sweeping
# the floor in the colored lights' colors. Scenery only: on a performer
# they'd want a mesh particle and beams our particles can't draw
# (field_effects.gd uses the effect's bulbs and sparkles instead).
extends Node3D

const ModelTemplates = preload("res://rendering/model_templates.gd")

const DIR := "res://imported_assets/effects/swg_entertainer/"
const BALL := "cef_entertainer_coloredlights_discoball.gltf"
const BEAM := "pt_spot_beam.png"
const SPOT := "pt_light_round.png"
# Galaxies' three cantinas (Tatooine's, Corellia's, Naboo's), which share one
# layout: the balls in its space, [middle, floor height under it]. Under
# their ceilings (4.26 m over the floor before the stage, 3.25 m over it).
const CANTINAS := ["thm_tato_cantina", "thm_corl_cantina", "thm_nboo_cantina"]
const CANTINA := &"swg_cantina"  # meta on a cantina's building node
const BALLS := [[Vector3(7.0, 3.55, -9.0), -0.9], [Vector3(8.4, 2.6, -18.0), -0.9]]
# The colored lights' colors (pt_entertainer_colorlights_a1's bulbs).
const COLORS := [Color(1.0, 0.25, 0.25), Color(0.35, 1.0, 0.8), Color(0.35, 0.55, 1.0),
		Color(1.0, 0.95, 0.35), Color(1.0, 0.35, 0.85), Color(0.25, 1.0, 0.4)]
const BEAMS := 8              # per ball
const TURN := 0.5             # radians a second
const COLOR_STEP := 0.9       # seconds a beam keeps a color
const BEAM_WIDTH := 0.7       # m at the floor
const DRAW_DISTANCE := 90.0   # m

static var _ball: Node3D            # the model, loaded once
static var _textures := {}          # file -> Texture2D
var _pivots: Array[Node3D] = []
var _beam_materials: Array[StandardMaterial3D] = []
var _time := 0.0
var _step := -1


# Hangs them in `building` if it's a cantina (its model's file) and the
# effects were exported; else nothing.
static func hang(building: Node3D, model: String) -> void:
	if not model.get_file().get_basename() in CANTINAS:
		return
	building.set_meta(CANTINA, true)  # (inside one, the music's the cantina band's: game_session.gd)
	if _ball == null:
		if not FileAccess.file_exists(DIR + BALL):
			return
		var document := GLTFDocument.new()
		var state := GLTFState.new()
		if document.append_from_file(ProjectSettings.globalize_path(DIR + BALL), state) != OK:
			return
		_ball = ModelTemplates.keep(document.generate_scene(state)) as Node3D
		for mesh: MeshInstance3D in _ball.find_children("*", "MeshInstance3D", true, false):
			# Its mirror tiles lit by the cantina's own lights would be dull:
			# as bright as Galaxies drew the effect.
			for s in mesh.mesh.get_surface_count():
				var material := mesh.get_active_material(s)
				if material is BaseMaterial3D:
					var bright := (material as BaseMaterial3D).duplicate() as BaseMaterial3D
					bright.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
					mesh.set_surface_override_material(s, bright)
			mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			mesh.visibility_range_end = DRAW_DISTANCE
	var lights: Node3D = (load("res://rendering/cantina_lights.gd") as GDScript).new()
	lights.name = "cantina_lights"
	for i in BALLS.size():
		lights._add_ball(BALLS[i][0], float(BALLS[i][1]), 1.0 if i % 2 == 0 else -1.0)
	building.add_child(lights)


static func _texture(file: String) -> Texture2D:
	if not _textures.has(file):
		var image := Image.new()
		var bytes := FileAccess.get_file_as_bytes(DIR + file)
		_textures[file] = ImageTexture.create_from_image(image) \
				if not bytes.is_empty() and image.load_png_from_buffer(bytes) == OK else null
	return _textures[file]


func _glow(texture: Texture2D) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	material.albedo_texture = texture
	_beam_materials.append(material)
	return material


func _add_ball(at: Vector3, floor_y: float, turn: float) -> void:
	var pivot := Node3D.new()
	pivot.position = at
	pivot.set_meta("turn", turn)
	add_child(pivot)
	pivot.add_child(_ball.duplicate())
	var drop := at.y - floor_y
	for i in BEAMS:
		# Out and down, alternately steeper and shallower, to the floor.
		var around := TAU * (float(i) + 0.5 * (i % 2)) / BEAMS
		var tilt := deg_to_rad(28.0 if i % 2 == 0 else 50.0)
		var way := Vector3(sin(tilt) * cos(around), -cos(tilt), sin(tilt) * sin(around))
		var length := drop / cos(tilt)
		var material := _glow(_texture(BEAM))
		# Two strips crossed along it, so it shows from every side; the
		# texture's bright end (its bottom) at the ball.
		for cross in 2:
			var strip := MeshInstance3D.new()
			var quad := QuadMesh.new()
			quad.size = Vector2(BEAM_WIDTH, length)
			strip.mesh = quad
			strip.material_override = material
			strip.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			strip.visibility_range_end = DRAW_DISTANCE
			var side := way.cross(Vector3.UP).normalized()
			var basis := Basis(side, way, side.cross(way)).orthonormalized()
			strip.basis = basis.rotated(way, PI * 0.5 * cross)
			strip.position = way * length * 0.5
			pivot.add_child(strip)
		# Where it meets the floor, a pool of its light.
		var spot := MeshInstance3D.new()
		var plane := PlaneMesh.new()
		plane.size = Vector2(1.1, 1.1)
		spot.mesh = plane
		spot.material_override = material.duplicate()
		(spot.material_override as StandardMaterial3D).albedo_texture = _texture(SPOT)
		_beam_materials.append(spot.material_override as StandardMaterial3D)
		spot.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		spot.visibility_range_end = DRAW_DISTANCE
		spot.position = Vector3(way.x * length, -drop + 0.04, way.z * length)
		pivot.add_child(spot)
	_pivots.append(pivot)


func _process(delta: float) -> void:
	_time += delta
	for pivot in _pivots:
		pivot.rotate_y(TURN * float(pivot.get_meta("turn", 1.0)) * delta)
	var step := int(_time / COLOR_STEP)
	if step == _step:
		return
	_step = step
	# Each beam and its pool (made in pairs) a color, all moving on one.
	for i in _beam_materials.size():
		var color: Color = COLORS[(i / 2 + step) % COLORS.size()]
		_beam_materials[i].albedo_color = Color(color, 0.8)
