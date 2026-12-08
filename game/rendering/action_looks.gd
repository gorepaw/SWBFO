# What the characters near you are seen doing (the field's actions,
# net::FieldAction: an ability used, surveying, harvesting, crafting...), as
# Galaxies showed it (game/professions/action_looks.ini): the animation the
# body plays (clip_for, for soldier.gd's action state) and the client effect
# played with it, its particles and sounds (swgtool export-effects:
# imported_assets/effects/swg_actions/<stem>.cef.json), on the one doing it,
# on whom it's aimed at or where, and a particle effect of its own besides
# (Particle: a .prt, exported as <stem>.json: an NPC special's tell). An
# action under way (taming, surveying) keeps its particles going until it
# stops; the rest play once. play_at plays one on no one (a mount blown up:
# vehicles.gd); play_on on someone, following them (npc_specials.gd's states).
# Wherever an effect is named, a .prt may be too: its particles alone.
#
#   var looks := ActionLooks.new(world_root)
#   looks.update(client.get_field().get("actions", {}), positions, camera_pos, audio, delta)
class_name ActionLooks
extends RefCounted

const SwgParticles = preload("res://rendering/swg_particles.gd")
const LOOKS_PATH := "res://professions/action_looks.ini"
const DIR := "res://imported_assets/effects/swg_actions/"
const REACH := 90.0          # m: farther, no effect is drawn or heard
const BODY_HEIGHT := 1.0     # m over the feet an effect on a character plays at
const SOUND_REACH := 40.0    # m
const PRT_DURATION := 1.5    # s a .prt named alone emits

var actions := {}            # the last update's: entity -> its FieldAction (get_field's)
var _looks := {}             # action id -> {"animation", "effect", "particle", "at"}
var _cefs := {}              # .cef.json path -> it, parsed ({}: not exported)
var _seen := {}              # entity -> "<action>:<serial>" played last
var _playing: Array = []     # {"node", "entity", "key", "follow", "lift", "stop", "free"}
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
	return not _playing.is_empty()


# The Galaxies clip a body plays for `action` (&"": none). An emote's
# ("emote:<animation>", core do_social): Galaxies' all_b_emt_<animation>
# (swgtool export-species --emotes).
func clip_for(action: String) -> StringName:
	if action.begins_with("emote:"):
		return StringName("all_b_emt_" + action.substr(6))
	return StringName(str((_looks.get(action, {}) as Dictionary).get("animation", "")))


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
	var look: Dictionary = _looks.get(str(a.get("action", "")), {})
	var effect := str(look.get("effect", ""))
	var particle := str(look.get("particle", ""))
	if effect == "" and particle == "":
		return
	# Where: on its user (at their feet), on whom it's aimed at, or where.
	var follow := entity
	var lift := BODY_HEIGHT
	var at: Vector3 = a.get("position", Vector3.ZERO)
	match str(look.get("at", "self")):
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
