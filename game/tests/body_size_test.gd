# Every body a player can fight in shoots from its own eyes, and is hit as
# big as it's drawn (the owner, 2026-12-28: "have shots fire from each body's
# own eye height with hitboxes sized to match"). The server fires a
# character's shots from core body_size's eyes and hits the cylinder it
# gives (core/src/body.cpp); the client aims from the same eyes
# (GameSession.shot_eye_height, a character's "body"). Here every bodysuit in
# game/items/swg_catalog.ini, and some species at some heights, are posed by
# Soldier as the game poses them, an E-11 in hand:
# - in first person, standing and crouched, the camera's height
#   (Soldier.view_point, where game_session puts it);
# - in third person, standing and crouched, the top of the body (arms left
#   out: they hold the gun) and how far out from its feet's axis it reaches
#   (the middle and the 90th percentile of its skinned vertices).
# Each is taken over a human body's of its own game (Battlefront's soldiers
# and Galaxies' human are drawn to different scales; a body with
# Battlefront's dummyroot is Battlefront's) and in the server's human units
# (1.6 m eyes, 1.1 crouched, 1.8 m tall, 1.3 crouched, 0.35 m round) must be
# body_size's:
# - a bodysuit body.cpp lists (not a human's size) within EYE_SLACK of its
#   eyes standing and crouched, SIZE_SLACK of its heights and its radius;
# - one it leaves out (a human's) within a human's band (2.5% of the eyes,
#   6% crouched, 12% of the height: helmets and hair stand higher, 15% of
#   the girth), as body.cpp's table says;
# - a species, its eyes within SPECIES_SLACK and its height within 8%
#   (core species.cpp's heights, its height slider's scale).
# Each body's measures are printed (MEASURE lines): what body.cpp's table
# is made from.
#
#   godot --headless --path game --script res://tests/body_size_test.gd
extends SceneTree

const Soldier = preload("res://rendering/soldier.gd")
const PlayerAppearance = preload("res://rendering/player_appearance.gd")
const GameSession = preload("res://scenes/game_session.gd")
const CATALOG := "res://items/swg_catalog.ini"
const WEAPON := "weapons/wp_rifle_e11/wp_rifle_e11.gltf"
const SETTLE := 0.9          # s (the game's) before a pose is measured
const EYE_SLACK := 0.02      # m, a listed body's eyes (its table's rounding, a pose's sway)
const SIZE_SLACK := 0.03     # m, a listed body's heights and radius
const SPECIES_SLACK := 0.05  # of a species' eyes
# Bones whose skin is the arms', hands' and guns' (lower case, contained in the bone's name).
const ARM_BONES := ["clav", "arm", "ulna", "wrist", "index", "ring", "thumb", "pinky", "middle", "knuckle",
		"hold_", "gun", "shock", "shoulder", "hand", "finger"]
const PHASES := ["eye", "eye_crouched", "body", "body_crouched", "ball"]
const ROLL_VELOCITY := Vector3(0.0, 0.0, -6.0)  # a droideka this fast is curled into its ball (Soldier's DROIDEKA_ROLL_SPEED)
# A human body's measures, of each game's (eye, crouched eye, top, crouched
# top, middle radius, 90th percentile radius): Battlefront's soldiers'
# (their median), Galaxies' human male at the middle height.
const BATTLEFRONT_HUMAN := [1.624, 1.287, 1.844, 1.462, 0.221, 0.364]
const GALAXIES_HUMAN := [1.497, 1.184, 1.584, 1.235, 0.248, 0.301]
const HUMAN := {"eye": 1.6, "crouched_eye": 1.1, "radius": 0.35, "height": 1.8, "crouched_height": 1.3, "head": 0.3}
const SPECIES := [["human", "male", 0.5], ["human", "female", 0.5], ["human", "male", 1.0], ["wookiee", "male", 1.0],
		["wookiee", "male", 0.0], ["sullustan", "female", 0.0], ["ithorian", "male", 0.5], ["trandoshan", "male", 0.5],
		["bothan", "male", 0.5]]

var _cases: Array = []  # [label, species, gender, appearance, override]
var _index := -1
var _phase := 0
var _character: Dictionary
var _soldier: Soldier
var _model: Node3D
var _skeleton: Skeleton3D
var _time := 0.0
var _waiting := false
var _row := {}
var _failed := 0
var _listed := 0


func _initialize() -> void:
	Engine.time_scale = 2.0  # (SETTLE is the game's time: half as long to wait)
	_check(ClassDB.class_has_method("SwbfoCharacterStore", "body_size"), "the extension has body_size")
	var models: Array[String] = []
	var file := FileAccess.open(CATALOG, FileAccess.READ)
	var kind := ""
	while file != null and not file.eof_reached():
		var line := file.get_line().strip_edges()
		if line.begins_with("["):
			kind = ""
		elif line.begins_with("Kind ="):
			kind = line.split("=", true, 1)[1].strip_edges()
		elif line.begins_with("Model =") and kind == "bodysuit":
			var path := line.split("=", true, 1)[1].strip_edges()
			if not models.has(path) and FileAccess.file_exists("res://imported_assets/" + path):
				models.append(path)
	for sp: Array in SPECIES:
		_cases.append(["%s %s %.1f" % sp, sp[0], sp[1], JSON.stringify({"height": sp[2]}), ""])
	for path: String in models:
		_cases.append([path.get_file().get_basename(), "human", "male", "", path])
	_check(models.size() > 20, "%d bodysuits exported here" % models.size())
	_next()


func _check(ok: bool, what: String) -> void:
	print("%s  %s" % ["ok   " if ok else "FAIL ", what])
	if not ok:
		_failed += 1


func _next() -> void:
	if _model != null:
		_model.queue_free()
		_model = null
	_index += 1
	_phase = 0
	_time = 0.0
	if _index >= _cases.size():
		_check(_listed >= 20, "%d bodysuits of their own size" % _listed)
		print("body_size_test: ", "all passed" if _failed == 0 else "%d failed" % _failed)
		quit(1 if _failed > 0 else 0)
		return
	var c: Array = _cases[_index]
	_character = PlayerAppearance.load_character(c[1], c[2], c[3], "", c[4])
	if _character.is_empty() or _character.get("soldier") == null:
		_check(false, "%s: no body" % c[0])
		_next.call_deferred()
		return
	_row = {}
	_model = _character["model"]
	root.add_child(_model)
	_soldier = _character["soldier"]
	_soldier.set_anim_set("rifle")
	_soldier.set_weapon(WEAPON)
	PlayerAppearance.set_first_person(_character, true)
	_skeleton = _model.find_child("Skeleton3D", true, false) as Skeleton3D
	_waiting = true
	if not _skeleton.skeleton_updated.is_connected(_measure):
		_skeleton.skeleton_updated.connect(_measure)


func _process(delta: float) -> bool:
	if _soldier == null or _model == null:
		return false
	_time += delta
	var crouched := _phase == 1 or _phase == 3
	var velocity := ROLL_VELOCITY if _phase == 4 else Vector3.ZERO
	_soldier.pose({"position": Vector3.ZERO, "velocity": velocity, "yaw": 0.0, "pitch": 0.0,
			"alive": true, "reloading": false, "crouched": crouched}, delta)
	return false


func _is_arm(bone: int) -> bool:
	var bone_name := _skeleton.get_bone_name(bone).to_lower()
	for part: String in ARM_BONES:
		if bone_name.contains(part):
			return true
	return false


func _measure() -> void:
	if not _waiting or _time < SETTLE:
		return
	if _phase < 2:
		_row[PHASES[_phase]] = _soldier.view_point(Basis()).y
	elif _phase < 4:
		_row[PHASES[_phase]] = _bounds()
	else:
		_row[PHASES[_phase]] = _bounds(true)
	_phase += 1
	_time = 0.0
	if _phase == 2:
		PlayerAppearance.set_first_person(_character, false)
	# (Only a droideka curls into a ball.)
	if _phase < PHASES.size() - (0 if _soldier._droideka else 1):
		return
	_waiting = false
	_judge(_cases[_index])
	_next.call_deferred()


func _judge(c: Array) -> void:
	var b: Array = _row["body"]
	var bc: Array = _row["body_crouched"]
	var measured := [_row["eye"], _row["eye_crouched"], b[0], bc[0], b[1], b[2]]
	print("MEASURE %-34s eye %.3f crouched_eye %.3f top %.3f crouched_top %.3f r50 %.3f r90 %.3f" % ([c[0]] + measured))
	var worn := ("override:" + str(c[4])) if c[4] != "" else ""
	var core: Dictionary = GameSession.body_size(c[1], c[2], c[3], worn)
	# (The client aims from these, as the server fires from them.)
	_check(is_equal_approx(GameSession.shot_eye_height(false, core), float(core["eye"]))
			and is_equal_approx(GameSession.shot_eye_height(true, core), float(core["crouched_eye"])),
			"%s: shot_eye_height is body_size's" % c[0])
	var battlefront := _skeleton.find_bone("dummyroot") >= 0
	var ref: Array = BATTLEFRONT_HUMAN if battlefront else GALAXIES_HUMAN
	# Its measures in the server's human units.
	var own := {
		"eye": 1.6 * float(measured[0]) / float(ref[0]),
		"crouched_eye": 1.1 * float(measured[1]) / float(ref[1]),
		"height": 1.8 * float(measured[2]) / float(ref[2]),
		"crouched_height": 1.3 * float(measured[3]) / float(ref[3]),
		"radius": 0.35 * (float(measured[4]) / float(ref[4]) + float(measured[5]) / float(ref[5])) * 0.5,
	}
	if _soldier._droideka:
		_judge_ball(c, _row["ball"], ref, core)
	var said := "%s: measured eye %.2f/%.2f, height %.2f/%.2f, radius %.2f; body_size %.2f/%.2f, %.2f/%.2f, %.2f" % [
			c[0], own["eye"], own["crouched_eye"], own["height"], own["crouched_height"], own["radius"],
			core["eye"], core["crouched_eye"], core["height"], core["crouched_height"], core["radius"]]
	if c[4] == "":
		_check(absf(float(core["eye"]) - float(own["eye"])) <= SPECIES_SLACK * float(core["eye"])
				and absf(float(core["height"]) / float(own["height"]) - 1.0) <= 0.08, said)
		return
	var human := true
	for key: String in HUMAN:
		human = human and is_equal_approx(float(core[key]), float(HUMAN[key]))
	if not human:
		_listed += 1
		var ok := absf(float(core["eye"]) - float(own["eye"])) <= EYE_SLACK \
				and absf(float(core["crouched_eye"]) - float(own["crouched_eye"])) <= EYE_SLACK
		for key: String in ["height", "crouched_height", "radius"]:
			ok = ok and absf(float(core[key]) - float(own[key])) <= SIZE_SLACK
		_check(ok, said + " (its own)")
	else:
		_check(absf(float(own["eye"]) / 1.6 - 1.0) < 0.025 and absf(float(own["crouched_eye"]) / 1.1 - 1.0) < 0.06
				and absf(float(own["height"]) / 1.8 - 1.0) < 0.12 and absf(float(own["radius"]) / 0.35 - 1.0) < 0.15,
				said + " (a human's)")


# A droideka rolling: curled into its ball, hit as one (core BodySize::ball,
# body_size's "ball": the ball's radius, the hit cylinder's as it rolls; it
# stands 2 x that tall). Its ball measured (all of it, arms in: they're
# folded into it) in the server's units: its height over a Battlefront
# human's, its girth over a human's girth (as every radius).
func _judge_ball(c: Array, ball: Array, ref: Array, core: Dictionary) -> void:
	var height := 1.8 * float(ball[0]) / float(ref[2])
	var radius := 0.35 * (float(ball[1]) / float(ref[4]) + float(ball[2]) / float(ref[5])) * 0.5
	print("MEASURE %-34s ball top %.3f r50 %.3f r90 %.3f: height %.2f radius %.2f" % [c[0], ball[0], ball[1], ball[2], height, radius])
	var said := "%s: its ball measured %.2f tall, %.2f round; body_size's ball %.2f" % [c[0], height, radius, core.get("ball", 0.0)]
	_check(absf(float(core.get("ball", 0.0)) - radius) <= SIZE_SLACK and absf(2.0 * float(core.get("ball", 0.0)) - height) <= 0.15, said)


# [top, middle radius, 90th percentile radius] of the body's skinned
# vertices as posed, arms left out (`all`: in).
func _bounds(all := false) -> Array:
	var top := 0.0
	var radii: Array[float] = []
	for node: Node in _model.find_children("*", "MeshInstance3D", true, false):
		var mi := node as MeshInstance3D
		if mi.mesh == null or mi.skin == null or not mi.is_visible_in_tree() \
				or mi.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY:
			continue
		var poses: Array[Transform3D] = []
		var arm: Array[bool] = []
		for i in mi.skin.get_bind_count():
			var bind_name := mi.skin.get_bind_name(i)
			var bone := _skeleton.find_bone(bind_name) if bind_name != "" else mi.skin.get_bind_bone(i)
			var pose := _skeleton.get_bone_global_pose(bone) if bone >= 0 else Transform3D()
			poses.append(_skeleton.global_transform * pose * mi.skin.get_bind_pose(i))
			arm.append(bone >= 0 and _is_arm(bone))
		for surface in mi.mesh.get_surface_count():
			var material := mi.get_active_material(surface)
			if material != null and material == PlayerAppearance._invisible():
				continue
			var arrays := mi.mesh.surface_get_arrays(surface)
			if arrays[Mesh.ARRAY_BONES] == null or arrays[Mesh.ARRAY_WEIGHTS] == null:
				continue
			var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
			var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
			var per := bones.size() / vertices.size()
			for v in vertices.size():
				var p := Vector3.ZERO
				var arm_weight := 0.0
				for k in per:
					var w := weights[v * per + k]
					if w <= 0.0:
						continue
					var bind := bones[v * per + k]
					p += w * (poses[bind] * vertices[v])
					if arm[bind]:
						arm_weight += w
				if arm_weight > 0.5 and not all:
					continue
				top = maxf(top, p.y)
				radii.append(Vector2(p.x, p.z).length())
	radii.sort()
	var n := radii.size()
	if n == 0:
		return [top, 0.0, 0.0]
	return [top, radii[n / 2], radii[mini(n - 1, n * 9 / 10)]]
