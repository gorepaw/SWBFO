# Everyone's muzzle flash shows at the muzzle of the gun that's drawn, and
# can be seen (owner report 344, 2026-12-28: "without affecting aim or real
# laser/bullet locations or mechanics, id like it if everyone's muzzle
# flach was visible and in the right place"; his first-person shot, a B2's
# Wrist Blaster, showed "a faint red smudge" by the crosshair, not at the
# gun on his arm). Soldier.flash_point is only where the flash is drawn:
# muzzle() (where bolts are drawn from) is left as it was.
#
# Each case is a body (a species, or a bodysuit: a B2, a B1, Jango Fett, a
# droideka) holding a weapon (a Galaxies rifle, pistol and shoulder
# launcher, Battlefront's rifle and its Republic launcher, whose model has
# no muzzle hardpoint, or a wrist gun: Model = none), posed aiming level in
# first person (the camera in its head: Soldier.view_point) and in third.
# Its flash point must be:
#   - its weapon's muzzle hardpoint (hp_muzzle) where it has one, within
#     1 mm; a droideka's its arm gun's (hp_gun_1);
#   - without one, its model's front end: within FRONT_NEAR of its
#     frontmost point along the gun and of the middle of its front;
#   - a wrist gun's, by the right wrist (within WRIST_NEAR) and no further
#     back along the shot than it;
#   - not the camera, the chest (where it fell back to) or the aim line
#     (the crosshair's): FAR_FROM_EYE, FAR_FROM_CHEST and OFF_AIM m off
#     them; and in first person, in view (fov 65, 16:9), or its flash
#     FLASH_AHEAD m on along the shot is (a B1's E-5 held low).
# Its bolts are drawn leaving that point (Soldier.bolt_point: a wrist
# gun's and a launcher's without a muzzle no longer from the chest), only
# drawn so: where the server fires them is unchanged.
# A flash drawn (Bf2Effects.spawn_muzzle_flash) has Battlefront's flash
# mesh and a star turned to the camera, both on muzzle_flash.gdshader (not
# the bolt's beam shader that flattened it); given an anchor it moves with
# it for its few frames; and it's gone after.
# Vehicles: the ARC-170's driver's and a hover tank's driver's flashes are
# at their guns' named fire points (Vehicles.muzzle_point), not at the eye
# the server fires from, and Vehicles.ridden_node is the vehicle they ride.
#
# SWBFO_MUZZLE_SHOTS=<folder>: also writes each case's picture as a PNG
# there: first person its view, third person from its right, close by
# (its body drawn on the CPU, its right forearm red, hand green, weapon
# blue; its flash point a red dot).
#
#   godot --headless --path game --script res://tests/muzzle_flash_test.gd
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const PlayerAppearance = preload("res://rendering/player_appearance.gd")
const Bf2Effects = preload("res://rendering/bf2_effects.gd")
const Vehicles = preload("res://rendering/vehicles.gd")
const SETTLE := 0.8
const FOV := 65.0
const ASPECT := 16.0 / 9.0
const FRONT_NEAR := 0.05
const WRIST_NEAR := 0.3
const FAR_FROM_EYE := 0.2
const FAR_FROM_CHEST := 0.12
const OFF_AIM := 0.05
const FLASH_AHEAD := 0.3  # m along the shot its flash reaches (Battlefront's flash mesh: 0.58 m at a small flash's scale)
const E11 := "weapons/wp_rifle_e11/wp_rifle_e11.gltf"
const DL44 := "weapons/wp_pistol_dl44/wp_pistol_dl44.gltf"
const SHOULDER := "weapons/wp_heavy_shoulder_launcher/wp_heavy_shoulder_launcher.gltf"
const BF2_RIFLE := "weapons/bf2/cis_weap_inf_rifle.gltf"
const REP_LAUNCHER := "weapons/bf2/rep_weap_inf_launcher.gltf"
const SBD := "characters/cis_inf_sbdroid/cis_inf_sbdroid.gltf"
const B1 := "characters/cis_inf_bdroid/cis_inf_bdroid.gltf"
const JANGO := "characters/cis_inf_jangofett/cis_inf_jangofett.gltf"
const DROIDEKA := "characters/cis_inf_droideka/cis_inf_droideka.gltf"
const DRIVER := 77

# [species, gender, bodysuit ("" none), weapon, anim set, what its flash is at]
const BODIES := [
	["human", "male", "", E11, "rifle", "hp"],
	["human", "female", "", DL44, "pistol", "hp"],
	["wookiee", "male", "", E11, "rifle", "hp"],
	["ithorian", "male", "", SHOULDER, "rifle", "hp"],
	["human", "male", "", REP_LAUNCHER, "bazooka", "front"],
	["human", "male", "", "none", "rifle", "wrist"],
	["human", "male", SBD, "none", "rifle", "wrist"],
	["human", "male", B1, BF2_RIFLE, "rifle", "hp"],
	["human", "male", JANGO, "none", "rifle", "wrist"],
	["human", "male", DROIDEKA, "none", "rifle", "droideka"],
]

var _cases: Array = []  # BODIES' row + [first person]
var _index := -1
var _character: Dictionary
var _soldier: Soldier
var _model: Node3D
var _skeleton: Skeleton3D
var _time := 0.0
var _waiting := false
var _failed := 0
var _shots := ""


func _initialize() -> void:
	Engine.time_scale = 2.0  # (SETTLE is the game's time: half as long to wait)
	_shots = OS.get_environment("SWBFO_MUZZLE_SHOTS")
	for body: Array in BODIES:
		for first: bool in [true, false]:
			_cases.append(body + [first])
	_next()


func _check(ok: bool, what: String) -> void:
	print("%s  %s" % ["ok   " if ok else "FAIL ", what])
	if not ok:
		_failed += 1


func _name(c: Array) -> String:
	var body := str(c[2]).get_file().get_basename() if str(c[2]) != "" else "%s %s" % [c[0], c[1]]
	var weapon := "a wrist gun" if str(c[3]) == "none" else str(c[3]).get_file().get_basename()
	return "%s with %s, %s" % [body, weapon, "first person" if c[6] else "third person"]


func _next() -> void:
	if _model != null:
		_model.queue_free()
		_model = null
	_index += 1
	_time = 0.0
	if _index >= _cases.size():
		_check(_cases.size() > 0, "%d cases" % _cases.size())
		print("muzzle_flash_test: ", "all passed" if _failed == 0 else "%d failed" % _failed)
		quit(1 if _failed > 0 else 0)
		return
	var c: Array = _cases[_index]
	if str(c[2]) != "" and not FileAccess.file_exists("res://imported_assets/" + str(c[2])):
		_check(false, _name(c) + ": no body exported")
		_next.call_deferred()
		return
	_character = PlayerAppearance.load_character(c[0], c[1], "", "", c[2])
	if _character.is_empty() or _character.get("soldier") == null:
		_check(false, _name(c) + ": no body")
		_next.call_deferred()
		return
	_model = _character["model"]
	root.add_child(_model)
	_soldier = _character["soldier"]
	_soldier.set_anim_set(c[4])
	_soldier.set_weapon(c[3])
	PlayerAppearance.set_first_person(_character, c[6])
	_skeleton = _model.find_child("Skeleton3D", true, false) as Skeleton3D
	_waiting = true
	if not _skeleton.skeleton_updated.is_connected(_measure):
		_skeleton.skeleton_updated.connect(_measure)


var _first_frame := true


func _process(delta: float) -> bool:
	if _first_frame:  # (in the tree now: not yet in _initialize)
		_first_frame = false
		_check_effects()
		_check_vehicles()
	if _soldier == null or _model == null:
		return false
	_time += delta
	if fmod(_time, 0.25) < delta:
		_soldier.fire()  # (the gun held up, as a held trigger keeps it)
	_soldier.pose({"position": Vector3.ZERO, "velocity": Vector3.ZERO, "yaw": 0.0, "pitch": 0.0,
			"alive": true, "reloading": false, "crouched": false}, delta)
	return false


func _measure() -> void:
	if not _waiting or _time < SETTLE:
		return
	_waiting = false
	var c: Array = _cases[_index]
	var what := _name(c)
	var flash := _soldier.flash_point()
	var node := _soldier.flash_node()
	_check(node != null and flash.is_finite(), what + ": its flash has a point on the body")
	var look := Basis.IDENTITY  # (yaw 0, level: looking along -Z)
	var eye := _soldier.view_point(look) if c[6] else _soldier.eye()
	var chest := _model.global_position + Vector3.UP * 1.4
	var weapon: Node3D = _soldier._weapon
	match str(c[5]):
		"hp":
			var hp := _soldier._muzzle
			_check(hp != null and (hp.global_position - flash).length() < 0.001
					and (weapon == null or weapon.is_ancestor_of(hp)),
					what + ": at its weapon's muzzle hardpoint")
		"droideka":
			var gun := _soldier._hold_point("hp_gun_1")
			_check(gun != null and (gun.global_position - flash).length() < 0.001, what + ": at its arm gun (hp_gun_1)")
		"front":
			_check(_soldier._muzzle == null, what + ": its model has no muzzle hardpoint (else this case tests nothing)")
			_check_front(weapon, flash, what)
		"wrist":
			var bone := _skeleton.find_bone("rWrist")
			var wrist := _skeleton.global_transform * _skeleton.get_bone_global_pose(bone).origin
			var along := (flash - wrist).dot(look * Vector3.FORWARD)
			_check(bone >= 0 and flash.distance_to(wrist) < WRIST_NEAR and along > -0.02,
					what + ": by the right wrist, %.2f m from it, %.2f m on along the shot" % [flash.distance_to(wrist), along])
	# Its bolts drawn from its flash (Soldier.bolt_point): a gun without a
	# muzzle hardpoint's too, no longer from the chest; one with one from
	# its muzzle, as before.
	var drawn_from := _soldier.bolt_point()
	_check(drawn_from.distance_to(flash) < 0.001 and (_soldier._muzzle == null
			or drawn_from.distance_to(_soldier.muzzle()) < 0.001),
			what + ": its bolts are drawn leaving its flash (%.3f m off)" % drawn_from.distance_to(flash))
	var aim_line := (flash - eye) - (look * Vector3.FORWARD) * (flash - eye).dot(look * Vector3.FORWARD)
	_check(flash.distance_to(eye) > FAR_FROM_EYE and flash.distance_to(chest) > FAR_FROM_CHEST
			and aim_line.length() > OFF_AIM,
			what + ": not at the eye (%.2f m), the chest (%.2f m) or on the aim line (%.2f m off)" % [
					flash.distance_to(eye), flash.distance_to(chest), aim_line.length()])
	if c[6]:
		var to_view := Transform3D(look, eye).affine_inverse()
		var q := to_view * flash
		var ahead := to_view * (flash + look * Vector3.FORWARD * FLASH_AHEAD)
		_check(_in_view(q) or _in_view(ahead), what + ": in view, at (%.2f, %.2f, %.2f) from the camera" % [q.x, q.y, q.z])
		if _shots != "":
			_shoot(Transform3D(look, eye), flash, what)
	if not c[6] and _shots != "":  # (third person: from its right, close by the flash)
		var side := Transform3D.IDENTITY.looking_at(Vector3.LEFT, Vector3.UP)
		side.origin = flash + Vector3.RIGHT * 0.9
		_shoot(side, flash, what)
	_next.call_deferred()


static func _in_view(q: Vector3) -> bool:
	var ty := tan(deg_to_rad(FOV) * 0.5)
	return -q.z > 0.05 and absf(q.x / -q.z) < ty * ASPECT and absf(q.y / -q.z) < ty


# The front of a held model with no muzzle point: its frontmost point along
# the gun, the middle of what's within 3 cm of that.
func _check_front(weapon: Node3D, flash: Vector3, what: String) -> void:
	if weapon == null:
		_check(false, what + ": no weapon drawn")
		return
	var forward := weapon.global_basis.z.normalized()
	var points := PackedVector3Array()
	var front := -INF
	for node: Node in weapon.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		for surface in mi.mesh.get_surface_count():
			for v: Vector3 in (mi.mesh.surface_get_arrays(surface)[Mesh.ARRAY_VERTEX] as PackedVector3Array):
				var p := mi.global_transform * v
				points.append(p)
				front = maxf(front, p.dot(forward))
	var sum := Vector3.ZERO
	var n := 0
	for p: Vector3 in points:
		if p.dot(forward) >= front - 0.03:
			sum += p
			n += 1
	var middle := sum / maxi(n, 1)
	_check(n > 0 and absf(flash.dot(forward) - front) < FRONT_NEAR and flash.distance_to(middle) < FRONT_NEAR,
			what + ": at its model's front end (%.3f m short of it, %.3f m from its middle)" % [
					front - flash.dot(forward), flash.distance_to(middle)])


# A flash as drawn: its mesh and star on the muzzle flash shader, moving
# with its anchor, gone after its life.
func _check_effects() -> void:
	var holder := Node3D.new()
	root.add_child(holder)
	var effects := Bf2Effects.new(holder, "res://imported_assets/effects")
	var anchor := Node3D.new()
	holder.add_child(anchor)
	anchor.position = Vector3(10, 1, -3)
	var at := Vector3(10.3, 1.2, -3.6)
	var look := {"muzzle_flash": "small_muzzle_flash", "flash_color": Color(1.0, 0.4, 0.4), "flash_length": 0.025,
			"flash_light_radius": 2.0, "flash_light_duration": 0.25}
	effects.spawn_muzzle_flash(at, Vector3.FORWARD, look, anchor)
	var flashes: Array = effects._flashes
	_check(flashes.size() == 1, "a flash is drawn")
	if flashes.is_empty():
		return
	var node: Node3D = flashes[0]["node"]
	_check(node.global_position.distance_to(at) < 0.001, "at the point it's given")
	var shaders := {}
	var star := false
	for mi: Node in node.find_children("*", "MeshInstance3D", true, false):
		var mat := (mi as MeshInstance3D).material_override as ShaderMaterial
		shaders[mat.shader if mat != null else null] = true
		if mat != null and bool(mat.get_shader_parameter("star")):
			star = true
	_check(shaders.size() == 1 and shaders.has(Bf2Effects.MUZZLE_SHADER), "its meshes are on the muzzle flash shader, not the beam's")
	_check(star and node.find_children("*", "MeshInstance3D", true, false).size() >= 2,
			"its flash mesh and a star turned to the camera")
	anchor.position += Vector3(5, 0, 0)
	effects.update(0.016)
	_check(node.global_position.distance_to(at + Vector3(5, 0, 0)) < 0.001, "it moves with its anchor (its gun)")
	for i in 30:
		effects.update(0.016)
	_check(effects._flashes.is_empty(), "it's gone after its life")
	holder.queue_free()


# Vehicles' flashes at their guns' fire points, not their eyes.
func _check_vehicles() -> void:
	var holder := Node3D.new()
	root.add_child(holder)
	var classes := []
	var dir := "res://imported_assets/vehicles"
	for vname: String in DirAccess.get_directories_at(dir):
		if vname not in ["rep_fly_arc170fighter_sc", "rep_hover_fightertank"]:
			continue
		var client: Object = ClassDB.instantiate("SwbfoClient")
		client.set_world_vehicles(ProjectSettings.globalize_path(dir.path_join(vname)))
		for c: Dictionary in client.get_vehicle_classes():
			classes.append(c)
	_check(classes.size() >= 2, "the ARC-170 and the hover tank load (%d classes)" % classes.size())
	var vehicles := Vehicles.new()
	vehicles.setup(holder, classes)
	for index: int in classes.size():
		var c: Dictionary = classes[index]
		var template: Node3D = vehicles._template(index)
		if template == null or (c.get("guns", []) as Array).is_empty():
			continue
		var node: Node3D = template.duplicate()
		holder.add_child(node)
		node.position = Vector3(40.0 * index, 5, 0)
		vehicles._nodes[-1 - index] = {"node": node, "class": index,
				"state": {"driver": DRIVER + index, "gunners": [], "alive": true}}
		var at: Variant = vehicles.muzzle_point(DRIVER + index, 0, 0)
		var eye := node.global_transform * (c.get("eye", Vector3(0, 1.5, 0)) as Vector3)
		var named: PackedStringArray = (c["guns"] as Array)[0].get("fire_points", PackedStringArray())
		var hp: Variant = vehicles._hardpoint_position(node, named[0]) if not named.is_empty() else null
		_check(at is Vector3 and hp is Vector3 and (at as Vector3).distance_to(hp) < 0.001
				and (at as Vector3).distance_to(eye) > 0.5,
				"%s: its driver's flash is at its gun's fire point %s, %.2f m from its eye" % [
						c["name"], named[0] if not named.is_empty() else "(none)",
						(at as Vector3).distance_to(eye) if at is Vector3 else -1.0])
		_check(vehicles.ridden_node(DRIVER + index) == node, "%s: the flash moves with the vehicle its driver rides" % c["name"])
	_check(vehicles.ridden_node(DRIVER - 1) == null, "none for one riding nothing")
	holder.queue_free()


# The first-person view drawn on the CPU (its skinned meshes, a weapon's
# too, shaded by facing), the flash a red dot, as a PNG.
func _shoot(camera: Transform3D, flash: Vector3, what: String) -> void:
	var w := 960
	var h := 540
	var image := Image.create(w, h, false, Image.FORMAT_RGB8)
	image.fill(Color(0.25, 0.27, 0.3))
	var depth := PackedFloat32Array()
	depth.resize(w * h)
	depth.fill(INF)
	var to_camera := camera.affine_inverse()
	var ty := tan(deg_to_rad(FOV) * 0.5)
	var tx := ty * ASPECT
	var project := func(p: Vector3) -> Vector3:
		return Vector3((p.x / -p.z / tx * 0.5 + 0.5) * w, (0.5 - p.y / -p.z / ty * 0.5) * h, -p.z)
	for node: Node in _model.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		if mi.mesh == null or not mi.is_visible_in_tree():
			continue
		for tri: Array in _triangles(mi, to_camera):
			var a: Vector3 = tri[0]
			var b: Vector3 = tri[1]
			var d: Vector3 = tri[2]
			if -a.z < 0.02 or -b.z < 0.02 or -d.z < 0.02:
				continue
			var n := (b - a).cross(d - a).normalized()
			var shade := 0.25 + 0.75 * absf(n.z)
			var colour := Color(shade, shade, shade) if mi.skin != null else Color(shade * 0.6, shade * 0.8, shade)
			if tri.size() > 3 and str(tri[3]) == "rWrist":
				colour = Color(shade * 0.6, shade, shade * 0.6)  # (the right hand's: green)
			elif tri.size() > 3 and str(tri[3]) == "rForeArm":
				colour = Color(shade, shade * 0.6, shade * 0.6)  # (the right forearm's: red)
			elif tri.size() > 3 and str(tri[3]) == "hold_r":
				colour = Color(shade * 0.6, shade * 0.6, shade)  # (the right hold point's: blue)
			var pa: Vector3 = project.call(a)
			var pb: Vector3 = project.call(b)
			var pd: Vector3 = project.call(d)
			var lo := Vector2(minf(pa.x, minf(pb.x, pd.x)), minf(pa.y, minf(pb.y, pd.y))).floor()
			var hi := Vector2(maxf(pa.x, maxf(pb.x, pd.x)), maxf(pa.y, maxf(pb.y, pd.y))).ceil()
			var area := (pb.x - pa.x) * (pd.y - pa.y) - (pd.x - pa.x) * (pb.y - pa.y)
			if absf(area) < 1e-6:
				continue
			for y in range(maxi(0, int(lo.y)), mini(h, int(hi.y) + 1)):
				for x in range(maxi(0, int(lo.x)), mini(w, int(hi.x) + 1)):
					var px := x + 0.5
					var py := y + 0.5
					var w0 := ((pb.x - px) * (pd.y - py) - (pd.x - px) * (pb.y - py)) / area
					var w1 := ((pd.x - px) * (pa.y - py) - (pa.x - px) * (pd.y - py)) / area
					var w2 := 1.0 - w0 - w1
					if w0 < 0.0 or w1 < 0.0 or w2 < 0.0:
						continue
					var z := w0 * pa.z + w1 * pb.z + w2 * pd.z
					if z < depth[y * w + x]:
						depth[y * w + x] = z
						image.set_pixel(x, y, colour)
	var f: Vector3 = project.call(to_camera * flash)
	for dy in range(-3, 4):
		for dx in range(-3, 4):
			var x := int(f.x) + dx
			var y := int(f.y) + dy
			if x >= 0 and y >= 0 and x < w and y < h and dx * dx + dy * dy <= 9:
				image.set_pixel(x, y, Color(1, 0.1, 0.1))
	var path := _shots.path_join(what.replace(" ", "_").replace(",", "") + ".png")
	image.save_png(path)
	print("wrote ", path)


# A mesh's triangles as posed (skinned on the CPU), in the camera's frame.
func _triangles(mi: MeshInstance3D, to_camera: Transform3D) -> Array:
	var out := []
	var poses: Array[Transform3D] = []
	var bone_names := PackedStringArray()
	if mi.skin != null:
		var skeleton := mi.get_node_or_null(mi.skeleton) as Skeleton3D
		if skeleton == null:
			skeleton = _skeleton
		for i in mi.skin.get_bind_count():
			var bind_name := mi.skin.get_bind_name(i)
			var bone := skeleton.find_bone(bind_name) if bind_name != "" else mi.skin.get_bind_bone(i)
			bone_names.append(skeleton.get_bone_name(bone) if bone >= 0 else "")
			poses.append(to_camera * skeleton.global_transform * (skeleton.get_bone_global_pose(bone) if bone >= 0
					else Transform3D.IDENTITY) * mi.skin.get_bind_pose(i))
	var xf := to_camera * mi.global_transform
	for surface in mi.mesh.get_surface_count():
		var arrays := mi.mesh.surface_get_arrays(surface)
		var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL] if arrays[Mesh.ARRAY_NORMAL] != null else PackedVector3Array()
		var material := mi.get_active_material(surface)
		var both_sides := material is BaseMaterial3D and (material as BaseMaterial3D).cull_mode == BaseMaterial3D.CULL_DISABLED
		var posed := PackedVector3Array()
		posed.resize(vertices.size())
		var turned := PackedVector3Array()
		var main_bone := PackedInt32Array()
		main_bone.resize(vertices.size())
		turned.resize(vertices.size())
		var bones: Variant = arrays[Mesh.ARRAY_BONES]
		var weights: Variant = arrays[Mesh.ARRAY_WEIGHTS]
		var skinned := mi.skin != null and bones != null and weights != null
		var per := (bones as PackedInt32Array).size() / vertices.size() if skinned else 0
		for v in vertices.size():
			var nv := normals[v] if not normals.is_empty() else Vector3.ZERO
			if not skinned:
				posed[v] = xf * vertices[v]
				turned[v] = xf.basis * nv
				continue
			var p := Vector3.ZERO
			var n := Vector3.ZERO
			for k in per:
				var wt: float = weights[v * per + k]
				if wt > 0.0:
					var pose: Transform3D = poses[bones[v * per + k]]
					p += wt * (pose * vertices[v])
					n += wt * (pose.basis * nv)
			posed[v] = p
			turned[v] = n
			var heaviest := 0
			for k in per:
				if float(weights[v * per + k]) > float(weights[v * per + heaviest]):
					heaviest = k
			main_bone[v] = bones[v * per + heaviest]
		var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX] if arrays[Mesh.ARRAY_INDEX] != null else PackedInt32Array()
		var count := indices.size() if not indices.is_empty() else vertices.size()
		for t in range(0, count - 2, 3):
			var i0 := indices[t] if not indices.is_empty() else t
			var i1 := indices[t + 1] if not indices.is_empty() else t + 1
			var i2 := indices[t + 2] if not indices.is_empty() else t + 2
			# (Facing the camera, at the origin: from inside a shell, a B2's
			# chest, none of it is drawn.)
			if not both_sides and not normals.is_empty() \
					and (turned[i0] + turned[i1] + turned[i2]).dot(-(posed[i0] + posed[i1] + posed[i2])) <= 0.0:
				continue
			var bind := main_bone[i0]
			out.append([posed[i0], posed[i1], posed[i2], bone_names[bind] if skinned and bind < bone_names.size() else ""])
	return out
