# What the characters near you are seen doing (the field's actions,
# net::FieldAction: an ability used, surveying, harvesting, crafting...), as
# Galaxies showed it (game/professions/action_looks.ini): the animation the
# body plays (clip_for, for soldier.gd's action state) and the client effect
# played with it, its particles and sounds (swgtool export-effects:
# imported_assets/effects/swg_actions/<stem>.cef.json), on the one doing it,
# on whom it's aimed at or where, and a particle effect of its own besides
# (Particle: a .prt, exported as <stem>.json: an NPC special's tell). An
# action under way (sampling, surveying) keeps its particles going until it
# stops; the rest play once. play_at plays one on no one (a mount blown up:
# vehicles.gd); play_on on someone, following them (npc_specials.gd's states).
# Wherever an effect is named, a .prt may be too: its particles alone.
# One that fires a dart (Dart: the Healing Dart) has its user draw and fire a
# pistol (shot_for, for soldier.gd's), its sound at the muzzle, and the dart
# fly from there to whom it's aimed at, its effect played as it lands; used
# on oneself, its SelfAnimation and its effect at once.
# A look with no dart may name a Sound (a Galaxies sample; a list: one
# picked at random) or a Bf2Sound (a Battlefront II sound's name), played
# where it plays. A Sabacc emblem's show ("emblems:<id>,<id>", docs/SABACC.md)
# plays each emblem's look, by its item id.
# One that's thrown (Throw: a kind for Soldier.throw, throw_for) may lob
# something (Lob: a Battlefront ordnance model, a grenadier's thermal
# detonator) from its user's hand to where it's aimed, in an arc, to lie
# there until it goes off Fuse s on (Blast, BlastSound: Battlefront's).
#
#   var looks := ActionLooks.new(world_root)
#   looks.effects = bf2_effects; looks.muzzle_of = func(entity) -> Variant: ...  # (for darts: else from the chest)
#   looks.update(client.get_field().get("actions", {}), positions, camera_pos, audio, delta)
class_name ActionLooks
extends RefCounted

const SwgParticles = preload("res://rendering/swg_particles.gd")
const LOOKS_PATH := "res://professions/action_looks.ini"
const DIR := "res://imported_assets/effects/swg_actions/"
const SOUND_DIR := "res://imported_assets/audio/swg/"
const REACH := 90.0          # m: farther, no effect is drawn or heard
const BODY_HEIGHT := 1.0     # m over the feet an effect on a character plays at
const SOUND_REACH := 40.0    # m
const PRT_DURATION := 1.5    # s a .prt named alone emits
const DART_SPEED := 30.0     # m/s: slow enough to be seen flying (the Healing Dart's 40 m in 1.3 s)
const DART_LIFE := 2.0       # s at most in flight (its target gone or out of reach: dropped)
const MUZZLE_HEIGHT := 1.4   # m over the feet a dart leaves from without a muzzle
const DART_DELAY := 0.08     # s from the action to the dart leaving: the pistol's drawn and up by then
const EMBLEMS := "emblems:"  # a Sabacc emblem card's show (core sabacc_emblem_action)
const LOB_DELAY := 0.3       # s from the throw to the thing leaving the hand (the arm's come over)
const LOB_SPEED := 14.0      # m/s across the ground it flies at (BF2's detonator leaves at 25, slowed by its arc)
const LOB_FLIGHT := Vector2(0.5, 1.3)  # s it's in the air, at least and at most
const LOB_HAND := 1.6        # m over the feet, toward where it's thrown, it leaves from
const LOB_LIGHT_RANGE := 4.0  # m: its glow's (Battlefront's thermal detonator's LightRadius)

var actions := {}            # the last update's: entity -> its FieldAction (get_field's)
var effects: Object          # Bf2Effects: a dart is drawn as a bolt (null: no darts drawn)
var muzzle_of: Callable      # entity -> its weapon's muzzle (Vector3), or null
var _looks := {}             # action id -> {"animation", "effect", "particle", "at", "shot", "dart", ...}
var _cefs := {}              # .cef.json path -> it, parsed ({}: not exported)
var _seen := {}              # entity -> "<action>:<serial>" played last
var _playing: Array = []     # {"node", "entity", "key", "follow", "lift", "stop", "free"}
var _darts: Array = []       # {"node", "position", "target", "entity", "key", "look", "life"}
var _lobs: Array = []        # {"node", "trail", "entity", "to", "look", "age", "from", "flight"}
var _root: Node3D
var _clock := 0.0


func _init(root: Node3D) -> void:
	_root = root
	_looks = load_looks(LOOKS_PATH)


# The ini's actions: id -> {"animation", "effect", "at"}.
static func load_looks(path: String) -> Dictionary:
	var out := {}
	var current := {}
	var text := FileAccess.get_file_as_string(path)
	for raw: String in text.split("\n"):
		var line := raw.strip_edges()
		if line.begins_with(";") or line == "":
			continue
		if line.begins_with("["):
			current = {} if line == "[action]" else {"_skip": true}
			continue
		var eq := line.find("=")
		if eq < 0 or current.has("_skip"):
			continue
		var key := line.substr(0, eq).strip_edges().to_lower()
		var value := line.substr(eq + 1).strip_edges()
		current[key] = value
		if key == "id":
			out[value] = current
	return out


# Whether effects are still playing (they follow whom they're on).
func busy() -> bool:
	return not _playing.is_empty() or not _darts.is_empty() or not _lobs.is_empty()


# Whether a FieldAction is aimed at its own user (or no one): a dart's isn't fired then.
static func on_self(entity: int, a: Dictionary) -> bool:
	var target := int(a.get("target", 0))
	return target == 0 or target == entity


# The Galaxies clip a body plays for `action` (&"": none); `self_aimed`, used
# on oneself (its SelfAnimation, if it has one). An emote's
# ("emote:<animation>", core do_social): Galaxies' all_b_emt_<animation>
# (swgtool export-species --emotes).
func clip_for(action: String, self_aimed := false) -> StringName:
	if action.begins_with("emote:"):
		return StringName("all_b_emt_" + action.substr(6))
	var look: Dictionary = _looks.get(action, {})
	if self_aimed and look.has("selfanimation"):
		return StringName(str(look["selfanimation"]))
	return StringName(str(look.get("animation", "")))


# The pistol a body draws and fires for `action` (its model, imported_assets/-
# relative; "": none). None used on oneself.
func shot_for(action: String, self_aimed := false) -> String:
	if self_aimed:
		return ""
	return str((_looks.get(action, {}) as Dictionary).get("shot", ""))


# How a body throws for `action` (Soldier.throw's kind: "grenade", Battlefront's
# throw; "": it doesn't).
func throw_for(action: String) -> String:
	return str((_looks.get(action, {}) as Dictionary).get("throw", ""))


# `field_actions`: entity -> FieldAction; `positions`: entity -> its feet.
func update(field_actions: Dictionary, positions: Dictionary, camera_pos: Vector3, audio: Object,
		delta: float) -> void:
	_clock += delta
	actions = field_actions
	var live := {}
	for entity: int in field_actions:
		var a: Dictionary = field_actions[entity]
		var key := "%s:%d" % [str(a.get("action", "")), int(a.get("serial", 0))]
		live[entity] = key
		if _seen.get(entity, "") == key:
			continue
		_seen[entity] = key
		_play(entity, a, key, positions, camera_pos, audio)
	for entity: int in _seen.keys():
		if not live.has(entity):
			_seen.erase(entity)
	_fly_darts(positions, camera_pos, audio, delta)
	_fly_lobs(positions, camera_pos, audio, delta)
	for i in range(_playing.size() - 1, -1, -1):
		var p: Dictionary = _playing[i]
		var node: Node3D = p["node"]
		if not is_instance_valid(node):
			_playing.remove_at(i)
			continue
		# Under way: kept going while its action is.
		var a: Dictionary = field_actions.get(int(p["entity"]), {})
		if bool(a.get("ongoing", false)) and live.get(int(p["entity"]), "") == p["key"]:
			p["stop"] = maxf(float(p["stop"]), _clock + 0.25)
			p["free"] = maxf(float(p["free"]), float(p["stop"]) + float(p["linger"]))
		var follow := int(p["follow"])
		if follow != 0 and positions.has(follow):
			node.global_position = (positions[follow] as Vector3) + Vector3.UP * float(p["lift"])
		if _clock >= float(p["stop"]):
			for child: Node in node.get_children():
				if SwgParticles.is_emitter(child):
					child.set("emitting", false)
		if _clock >= float(p["free"]):
			node.queue_free()
			_playing.remove_at(i)


func _play(entity: int, a: Dictionary, key: String, positions: Dictionary, camera_pos: Vector3,
		audio: Object) -> void:
	var action := str(a.get("action", ""))
	if action.begins_with(EMBLEMS):
		for id: String in action.substr(EMBLEMS.length()).split(",", false):
			_play_look(entity, a, key, _looks.get(id, {}), positions, camera_pos, audio)
		return
	_play_look(entity, a, key, _looks.get(action, {}), positions, camera_pos, audio)


func _play_look(entity: int, a: Dictionary, key: String, look: Dictionary, positions: Dictionary,
		camera_pos: Vector3, audio: Object) -> void:
	var effect := str(look.get("effect", ""))
	var particle := str(look.get("particle", ""))
	var self_aimed := on_self(entity, a)
	if look.has("dart") and not self_aimed:
		_fire_dart(entity, a, key, look, positions, camera_pos, audio)
		return
	if look.has("lob"):
		_lob(entity, a, look, positions, camera_pos)
	var sounds := PackedStringArray() if look.has("dart") else str(look.get("sound", "")).split(",", false)  # (a dart's is its muzzle's)
	var bf2_sound := str(look.get("bf2sound", ""))
	if effect == "" and particle == "" and sounds.is_empty() and bf2_sound == "":
		return
	# Where: on its user (at their feet), on whom it's aimed at, or where.
	var follow := entity
	var lift := float(look.get("lift", BODY_HEIGHT))  # (Lift: m over the feet, on someone)
	var at: Vector3 = a.get("position", Vector3.ZERO)
	match "self" if self_aimed and look.has("dart") else str(look.get("at", "self")):
		"feet":
			lift = 0.0
		"target":
			var target := int(a.get("target", 0))
			follow = target if positions.has(target) else 0
		"ground":
			follow = 0
	if follow != 0:
		if not positions.has(follow):
			return
		at = (positions[follow] as Vector3) + Vector3.UP * lift
	if at.distance_to(camera_pos) > REACH:
		return
	for e: String in [effect, particle]:
		if e != "":
			_spawn(_cef(e), DIR, at, camera_pos, audio, entity, key, follow, lift)
	if audio != null and at.distance_to(camera_pos) <= SOUND_REACH:
		if not sounds.is_empty() and audio.has_method("play_file_3d"):
			audio.play_file_3d(SOUND_DIR + sounds[randi() % sounds.size()].strip_edges(), at, camera_pos, 0.0, SOUND_REACH)
		if bf2_sound != "" and audio.has_method("play_3d"):
			audio.play_3d(bf2_sound, at, camera_pos)


# A dart fired at whom `a` is aimed at: it leaves once the pistol's up
# (DART_DELAY).
func _fire_dart(entity: int, a: Dictionary, key: String, look: Dictionary, positions: Dictionary,
		camera_pos: Vector3, _audio: Object) -> void:
	var target := int(a.get("target", 0))
	if not positions.has(entity) or not positions.has(target):
		return
	if (positions[entity] as Vector3).distance_to(camera_pos) > REACH \
			and (positions[target] as Vector3).distance_to(camera_pos) > REACH:
		return
	_darts.append({"node": null, "position": Vector3.ZERO, "target": target, "entity": entity, "key": key,
			"look": look, "life": DART_LIFE, "wait": DART_DELAY})


# Where a dart leaves `entity` from: its muzzle (muzzle_of), else its chest.
func _dart_start(entity: int, positions: Dictionary) -> Vector3:
	if muzzle_of.is_valid():
		var muzzle: Variant = muzzle_of.call(entity)
		if muzzle is Vector3:
			return muzzle
	return (positions[entity] as Vector3) + Vector3.UP * MUZZLE_HEIGHT


static func _dart_color(look: Dictionary) -> Color:
	var parts := str(look.get("dart", "")).split(" ", false)
	if parts.size() >= 3:
		return Color(float(parts[0]), float(parts[1]), float(parts[2]))
	return Color(0.45, 0.95, 1.0)


# Darts in flight: each leaves (its sound at the muzzle), flies at whom it was
# fired at (following them: it lands), and plays its effect on them as it does.
func _fly_darts(positions: Dictionary, camera_pos: Vector3, audio: Object, delta: float) -> void:
	for i in range(_darts.size() - 1, -1, -1):
		var d: Dictionary = _darts[i]
		var look: Dictionary = d["look"]
		var target := int(d["target"])
		if float(d["wait"]) > 0.0:
			d["wait"] = float(d["wait"]) - delta
			if float(d["wait"]) > 0.0:
				continue
			if not positions.has(int(d["entity"])):
				_darts.remove_at(i)
				continue
			d["position"] = _dart_start(int(d["entity"]), positions)
			var sound := str(look.get("sound", ""))
			if sound != "" and audio != null and audio.has_method("play_file_3d"):
				audio.play_file_3d(SOUND_DIR + sound, d["position"], camera_pos, 0.0, SOUND_REACH)
			if effects != null:
				var color := _dart_color(look)
				# A slim streak (Battlefront's bolt drawn small: its glow's 4x its width).
				d["node"] = effects.make_projectile({"kind": "bolt", "color": color, "length": 0.2, "width": 0.012,
						"glow_length": 0.9})
		d["life"] = float(d["life"]) - delta
		var node: Node3D = d["node"]
		if not positions.has(target) or float(d["life"]) <= 0.0:
			if node != null and is_instance_valid(node):
				node.queue_free()
			_darts.remove_at(i)
			continue
		var aim: Vector3 = (positions[target] as Vector3) + Vector3.UP * BODY_HEIGHT
		var from: Vector3 = d["position"]
		var step := DART_SPEED * delta
		if from.distance_to(aim) <= step:
			if node != null and is_instance_valid(node):
				node.queue_free()
			_darts.remove_at(i)
			for e: String in [str(look.get("effect", "")), str(look.get("particle", ""))]:
				if e != "" and aim.distance_to(camera_pos) <= REACH:
					_spawn(_cef(e), DIR, aim, camera_pos, audio, int(d["entity"]), str(d["key"]), target, BODY_HEIGHT)
			continue
		var velocity := (aim - from).normalized() * DART_SPEED
		d["position"] = from + velocity * delta
		if node != null and is_instance_valid(node):
			effects.place_projectile(node, d["position"], velocity, delta)


# Something lobbed (Lob) from `entity`'s hand to where `a`'s aimed (its
# position: a grenadier's marked spot), leaving once the arm's come over
# (LOB_DELAY); it goes off there Fuse s after the throw, wherever it is.
func _lob(entity: int, a: Dictionary, look: Dictionary, positions: Dictionary, camera_pos: Vector3) -> void:
	var to: Vector3 = a.get("position", Vector3.ZERO)
	var thrower_near := positions.has(entity) and (positions[entity] as Vector3).distance_to(camera_pos) <= REACH
	if not thrower_near and to.distance_to(camera_pos) > REACH:
		return
	_lobs.append({"node": null, "trail": null, "entity": entity, "to": to, "look": look, "age": 0.0,
			"from": to, "flight": 0.0, "thrown": false})


# Where a lob is `u` (0 .. 1) of the way through its flight from `from` to
# `to`: along the line between them, raised in an arc a fifth as high as
# it's long (0.6 .. 3 m).
static func lob_point(from: Vector3, to: Vector3, u: float) -> Vector3:
	var height := clampf(from.distance_to(to) * 0.2, 0.6, 3.0)
	return from.lerp(to, u) + Vector3.UP * height * 4.0 * u * (1.0 - u)


static func _color3(text: String, fallback: Color) -> Color:
	var parts := text.split(" ", false)
	return Color(float(parts[0]), float(parts[1]), float(parts[2])) if parts.size() >= 3 else fallback


# Lobs: each leaves its thrower's hand (Battlefront's model, its trail and
# glow), flies its arc, lies where it lands and goes off at its Fuse: its
# Blast (Bf2Effects.spawn_explosion: Battlefront's burst, light and scorch)
# and BlastSound there.
func _fly_lobs(positions: Dictionary, camera_pos: Vector3, audio: Object, delta: float) -> void:
	for i in range(_lobs.size() - 1, -1, -1):
		var l: Dictionary = _lobs[i]
		var look: Dictionary = l["look"]
		var to: Vector3 = l["to"]
		var fuse := float(look.get("fuse", 2.0))
		var color := _color3(str(look.get("loblight", "")), Color(1.0, 0.3, 0.3))
		l["age"] = float(l["age"]) + delta
		var age := float(l["age"])
		if not bool(l["thrown"]) and age >= LOB_DELAY:
			l["thrown"] = true
			var entity := int(l["entity"])
			if positions.has(entity) and effects != null:
				var feet: Vector3 = positions[entity]
				var across := Vector3(to.x - feet.x, 0.0, to.z - feet.z)
				var toward := across.normalized() if across.length() > 0.01 else Vector3.ZERO
				var from := feet + Vector3.UP * LOB_HAND + toward * 0.3
				var flight := clampf(Vector2(from.x, from.z).distance_to(Vector2(to.x, to.z)) / LOB_SPEED,
						LOB_FLIGHT.x, LOB_FLIGHT.y)
				l["from"] = from
				l["flight"] = minf(flight, maxf(0.1, fuse - LOB_DELAY - 0.1))
				var node: Node3D = effects.make_projectile({"kind": "grenade", "model": str(look.get("lob", "")),
						"color": color, "light_color": color, "light_radius": LOB_LIGHT_RANGE})
				l["node"] = node
				var trail_name := str(look.get("lobtrail", ""))
				l["trail"] = effects.attach_trail(node, trail_name) if trail_name != "" and node != null else null
		var node: Node3D = l["node"]
		if node != null and is_instance_valid(node):
			var flight := maxf(0.05, float(l["flight"]))
			var u := clampf((age - LOB_DELAY) / flight, 0.0, 1.0)
			var at := lob_point(l["from"], to, u)
			var velocity := Vector3.ZERO
			if u < 1.0:
				velocity = (lob_point(l["from"], to, minf(1.0, u + 0.02)) - at) / (0.02 * flight)
			effects.place_projectile(node, at, velocity, delta)
		if age < fuse:
			continue
		_lobs.remove_at(i)
		if node != null and is_instance_valid(node):
			var trail: Variant = l["trail"]
			if trail != null and is_instance_valid(trail) and effects != null:
				effects.detach_trail(trail)  # (its glow fades off)
			node.queue_free()
		if to.distance_to(camera_pos) > REACH:
			continue
		var blast := str(look.get("blast", ""))
		if blast != "" and effects != null:
			effects.spawn_explosion(to, Vector3.UP, float(look.get("blastradius", 3.0)), blast, color, LOB_LIGHT_RANGE)
		var sound := str(look.get("blastsound", ""))
		if sound != "" and audio != null and audio.has_method("play_3d"):
			audio.play_3d(sound, to, camera_pos)


# A client effect (or a .prt) played once on `entity`, following them, from
# `lift` m over their feet: how long its particles emit (s), -1 when it
# wasn't played (not exported, they're not there or too far off).
func play_on(effect: String, entity: int, positions: Dictionary, camera_pos: Vector3, audio: Object,
		dir := DIR, lift := BODY_HEIGHT) -> float:
	var cef := _cef(effect, dir)
	if cef.is_empty() or not positions.has(entity):
		return -1.0
	var at: Vector3 = (positions[entity] as Vector3) + Vector3.UP * lift
	if at.distance_to(camera_pos) > REACH:
		return -1.0
	return _spawn(cef, dir, at, camera_pos, audio, 0, "", entity, lift)


# A client effect played once where `at` is, on no one (a mount blown up):
# `dir` is the folder swgtool export-effects wrote it to; `longest` (s, > 0)
# cuts its particles' emitting short (Galaxies' lair fireball, which a
# vehicle's end borrows, burns 20 s). Returns whether it was there to play.
func play_at(effect: String, at: Vector3, camera_pos: Vector3, audio: Object, dir := DIR,
		longest := 0.0) -> bool:
	var cef := _cef(effect, dir)
	if cef.is_empty():
		return false
	if at.distance_to(camera_pos) <= REACH:
		_spawn(cef, dir, at, camera_pos, audio, 0, "", 0, 0.0, longest)
	return true


func _spawn(cef: Dictionary, dir: String, at: Vector3, camera_pos: Vector3, audio: Object, entity: int,
		key: String, follow: int, lift: float, longest := 0.0) -> float:
	if cef.is_empty():
		return 0.0
	var emits := 0.0
	if audio != null and audio.has_method("play_file_3d"):
		for sound: String in cef.get("sounds", []):
			audio.play_file_3d(dir + sound, at, camera_pos, 0.0, SOUND_REACH)
	for part: Dictionary in cef.get("particles", []):
		var node := SwgParticles.load_effect(dir + str(part.get("effect", "")))
		if node == null:
			continue
		var linger := 0.0
		for child: Node in node.get_children():
			if SwgParticles.is_emitter(child):
				child.set("preprocess", 0.0)  # (begun now, not already running)
				linger = maxf(linger, float(child.get("lifetime")))
		_root.add_child(node)
		node.global_position = at
		for child: Node in node.get_children():
			if SwgParticles.is_emitter(child):
				child.call("restart")
		var duration := float(part.get("duration", 2.0))
		if longest > 0.0:
			duration = minf(duration, longest)
		emits = maxf(emits, duration)
		_playing.append({"node": node, "entity": entity, "key": key, "follow": follow, "lift": lift,
				"stop": _clock + duration, "free": _clock + duration + linger + 0.2, "linger": linger + 0.2})
	return emits


func _cef(effect: String, dir := DIR) -> Dictionary:
	if effect.ends_with(".prt"):
		# A particle effect alone (swgtool export-effects: <stem>.json).
		var prt := effect.get_file().get_basename() + ".json"
		if not _cefs.has(dir + prt):
			_cefs[dir + prt] = {"particles": [{"effect": prt, "duration": PRT_DURATION}]} \
					if FileAccess.file_exists(dir + prt) else {}
		return _cefs[dir + prt]
	var path := dir + effect.get_file() + ".cef.json"
	if _cefs.has(path):
		return _cefs[path]
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(path)) if FileAccess.file_exists(path) else null
	_cefs[path] = parsed if parsed is Dictionary else {}
	return _cefs[path]
