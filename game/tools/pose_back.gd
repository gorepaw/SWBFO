# Dev tool: screenshots a soldier (rendering/soldier.gd) wearing a worn list
# (core resolve_worn_models': models, and a jetpack's "prop:<id>" back prop,
# game/items/held_props.ini) from behind, from its right and from behind
# with its jetpack burning, to set a back prop's Offset, Turn and Flame by eye.
#
#   godot --path game --script res://tools/pose_back.gd -- <character.gltf> <worn list> <output_prefix>
#
# Writes <output_prefix>back.png, side.png and flame.png. Needs a real window.
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const Bf2Effects = preload("res://rendering/bf2_effects.gd")
const SETTLE := 1.2  # seconds each view is held before its shot

# Each view: [name, camera at, looking at, jetting]. The soldier faces -Z.
const VIEWS := [
	["back", Vector3(0.5, 1.6, 2.0), Vector3(0, 1.2, 0), false],
	["side", Vector3(2.2, 1.4, 0.2), Vector3(0, 1.2, 0), false],
	["flame", Vector3(1.4, 1.5, 2.2), Vector3(0, 1.0, 0), true],
]

var _soldier: Soldier
var _camera: Camera3D
var _prefix := ""
var _index := -1
var _time := 0.0


func _init() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() < 3:
		printerr("usage: -- <character.gltf> <worn list> <output_prefix>")
		quit(2)
		return
	_prefix = args[2]
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(args[0], state) != OK:
		printerr("cannot load ", args[0])
		quit(1)
		return
	var model: Node3D = document.generate_scene(state)
	root.add_child(model)
	_soldier = Soldier.new(model)
	Soldier.effects = Bf2Effects.new(root, "res://imported_assets/effects")
	PlayerAppearance.set_worn_models({"model": model, "soldier": _soldier, "species": "human"}, args[1])


	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.32, 0.34, 0.38)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.55, 0.55, 0.6)
	var world := WorldEnvironment.new()
	world.environment = environment
	root.add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 150, 0)
	root.add_child(sun)
	_camera = Camera3D.new()
	_camera.fov = 45
	root.add_child(_camera)
	DisplayServer.window_set_size(Vector2i(640, 640))
	_next()


func _process(delta: float) -> bool:
	if _index >= VIEWS.size():
		return true
	_time += delta
	var view: Array = VIEWS[_index]
	var state := {"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0, "alive": true,
		"jetting": bool(view[3])}
	_soldier.pose(state, delta)
	if _time >= SETTLE and _index == 0:
		_print_upright()
	if _time >= SETTLE:
		var path: String = _prefix + str(view[0]) + ".png"
		root.get_texture().get_image().save_png(path)
		print("wrote ", path)
		_next()
	return false


func _next() -> void:
	_index += 1
	_time = 0.0
	if _index >= VIEWS.size():
		quit(0)
		return
	var view: Array = VIEWS[_index]
	_camera.look_at_from_position(view[1], view[2])


# Each back prop's bone as posed (standing, the first view), in the world
# (the soldier faces -Z; its skeleton may be turned in it): the Turn that stands a prop upright behind it
# (its own -Z back, +Y up, as Galaxies' jetpack is) is this basis's inverse
# turned about Y. (Galaxies' clips carry a bone's whole turn: its rest is
# no guide.)
func _print_upright() -> void:
	var skeleton := _soldier.model.find_child("Skeleton3D", true, false) as Skeleton3D
	for id: String in Soldier.props():
		var info: Dictionary = Soldier.props()[id]
		var bone := skeleton.find_bone(str(info["bone"])) if skeleton != null else -1
		if bool(info.get("worn", false)) and bone >= 0:
			var posed := skeleton.global_transform * skeleton.get_bone_global_pose(bone)
			var upright := posed.basis.orthonormalized().inverse() * Basis(Vector3.UP, PI)
			print("%s on %s: posed at %s; upright Turn %s (degrees)" % [id, info["bone"], posed.origin,
					upright.get_euler() * (180.0 / PI)])
