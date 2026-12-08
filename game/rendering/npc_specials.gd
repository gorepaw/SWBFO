# NPC special attacks as players see them (docs/NPC_ABILITIES.md), beyond
# the tells action_looks.gd plays ("npc:<id>" actions) and the clips
# creatures play for them (game_session.gd's CREATURE_SPECIAL_CLIPS):
#   - creatures' spits: game/hubs/npc_specials.ini's [spit]s, told by index
#     (SwbfoClient.get_bolts / take_impacts: "spit"), drawn from Galaxies'
#     bolt particle, fired with its FireEffect and landing as its Hit
#     particle with its HitEffect;
#   - the states specials leave (stunned, dizzy, poisoned...: the field's
#     flair bits, core/npc_special.h's state_look) as Galaxies showed them
#     on whom they were on: action_looks.ini's [state]s, Start played as one
#     comes on, Loop over and over while it lasts.
# Effects are swgtool export-effects' (imported_assets/effects/swg_npc/).
#
#   var specials := NpcSpecials.new(world_root, action_looks)
#   specials.update_spits(spit_bolts, camera_pos, audio, delta)
#   specials.spit_landed(impact, camera_pos, audio)
#   specials.update_states(field.get("flair", {}), positions, camera_pos, audio, delta)
class_name NpcSpecials
extends RefCounted

const SwgParticles = preload("res://rendering/swg_particles.gd")
const SPECIALS_PATH := "res://hubs/npc_specials.ini"
const LOOKS_PATH := "res://professions/action_looks.ini"
const DIR := "res://imported_assets/effects/swg_npc/"
const REACH := 90.0          # m: farther, no spit is drawn
# core/npc_special.h's state_look bits, by action_looks.ini's [state] Id.
const STATE_BITS := {
	"stunned": 1 << 2, "dizzy": 1 << 3, "intimidated": 1 << 4, "knocked_down": 1 << 5,
	"poisoned": 1 << 6, "diseased": 1 << 7, "bleeding": 1 << 8, "burning": 1 << 9, "blinded": 1 << 10,
}
const LOOP_REST := 0.5       # s at least between one Loop and the next

var _spits: Array = []       # by index: {"id", "bolt", "hit", "fireeffect", "hiteffect"}
var _states := {}            # state bit -> {"start", "loop"}
var _state_mask := 0
var _flying := {}            # bolt id -> its Node3D
var _dying: Array = []       # {"node", "free"}: spits gone, their particles fading
var _on := {}                # Vector2i(entity, bit) -> when its Loop plays next
var _looks: ActionLooks
var _root: Node3D
var _clock := 0.0


func _init(root: Node3D, looks: ActionLooks) -> void:
	_root = root
	_looks = looks
	_spits = load_sections(SPECIALS_PATH, "[spit]")
	for s: Dictionary in load_sections(LOOKS_PATH, "[state]"):
		var bit := int(STATE_BITS.get(str(s.get("id", "")), 0))
		if bit != 0:
			_states[bit] = s
			_state_mask |= bit


# An ini's sections headed `header`, in order: each its keys (lower case)
# and values.
static func load_sections(path: String, header: String) -> Array:
	var out: Array = []
	var current := {}
	var inside := false
	for raw: String in FileAccess.get_file_as_string(path).split("\n"):
		var line := raw.strip_edges()
		if line.begins_with(";") or line == "":
			continue
		if line.begins_with("["):
			inside = line == header
			if inside:
				current = {}
				out.append(current)
			continue
		var eq := line.find("=")
		if inside and eq >= 0:
			current[line.substr(0, eq).strip_edges().to_lower()] = line.substr(eq + 1).strip_edges()
	return out


# Every special's id and those it stands for (Also): what an "npc:<id>"
# action may name.
static func special_ids(path := SPECIALS_PATH) -> Dictionary:
	var out := {}
	for s: Dictionary in load_sections(path, "[npc_special]"):
		out[str(s.get("id", ""))] = true
		for also: String in str(s.get("also", "")).split(",", false):
			out[also.strip_edges()] = true
	return out


# Whether any of the field's flair is a state drawn here.
func any_state(flair: Dictionary) -> bool:
	for e: int in flair:
		if int(flair[e]) & _state_mask:
			return true
	return not _on.is_empty()


# The spits in flight (get_bolts' with "spit"): each new one fired (its
# FireEffect where it starts), drawn as its Bolt particle where it is.
func update_spits(spits: Array, camera_pos: Vector3, audio: Object, delta: float) -> void:
	_clock += delta
	var seen := {}
	for bolt: Dictionary in spits:
		var id := int(bolt["id"])
		seen[id] = true
		var at: Vector3 = bolt["position"]
		if not _flying.has(id):
			var spit := _spit(int(bolt.get("spit", -1)))
			var fire := str(spit.get("fireeffect", ""))
			if fire != "":
				_looks.play_at(fire, at, camera_pos, audio, DIR)
			var node: Node3D = null
			var path := DIR + str(spit.get("bolt", "")).get_file().get_basename() + ".json"
			if at.distance_to(camera_pos) <= REACH and str(spit.get("bolt", "")) != "" and FileAccess.file_exists(path):
				node = SwgParticles.load_effect(path)
			if node == null:
				node = Node3D.new()  # (not exported: still followed, drawn as nothing)
			_root.add_child(node)
			for child: Node in node.get_children():
				if SwgParticles.is_emitter(child):
					child.set("preprocess", 0.0)
			_flying[id] = node
		var n: Node3D = _flying[id]
		if is_instance_valid(n):
			n.global_position = at
			var v: Vector3 = bolt.get("velocity", Vector3.ZERO)
			if v.length_squared() > 0.01 and absf(v.normalized().y) < 0.99:
				n.look_at(at + v, Vector3.UP)
	for id: int in _flying.keys():
		if seen.has(id):
			continue
		var node: Node3D = _flying[id]
		_flying.erase(id)
		if not is_instance_valid(node):
			continue
		var linger := 0.0
		for child: Node in node.get_children():
			if SwgParticles.is_emitter(child):
				child.set("emitting", false)
				linger = maxf(linger, float(child.get("lifetime")))
		_dying.append({"node": node, "free": _clock + linger + 0.2})
	for i in range(_dying.size() - 1, -1, -1):
		if _clock >= float(_dying[i]["free"]):
			var node: Node3D = _dying[i]["node"]
			if is_instance_valid(node):
				node.queue_free()
			_dying.remove_at(i)


# A spit landing (take_impacts' with "spit"): its Hit particle and HitEffect.
func spit_landed(impact: Dictionary, camera_pos: Vector3, audio: Object) -> void:
	var spit := _spit(int(impact.get("spit", -1)))
	var at: Vector3 = impact["position"]
	for key: String in ["hit", "hiteffect"]:
		var effect := str(spit.get(key, ""))
		if effect != "":
			_looks.play_at(effect, at, camera_pos, audio, DIR)


# The field's flair (entity -> its bits): each state on someone near drawn
# on them, its Start as it comes on and its Loop while it lasts.
func update_states(flair: Dictionary, positions: Dictionary, camera_pos: Vector3, audio: Object) -> void:
	var live := {}
	for e: int in flair:
		var bits := int(flair[e]) & _state_mask
		if bits == 0:
			continue
		for bit: int in _states:
			if not (bits & bit):
				continue
			var key := Vector2i(e, bit)
			live[key] = true
			var look: Dictionary = _states[bit]
			if not _on.has(key):
				var start := str(look.get("start", ""))
				var lasts := _looks.play_on(start, e, positions, camera_pos, audio, DIR) if start != "" else -1.0
				_on[key] = _clock + maxf(lasts, 0.0)
			var loop := str(look.get("loop", ""))
			if loop != "" and _clock >= float(_on[key]):
				var lasts := _looks.play_on(loop, e, positions, camera_pos, audio, DIR)
				_on[key] = _clock + (maxf(lasts, LOOP_REST) if lasts >= 0.0 else 1.0)
	for key: Vector2i in _on.keys():
		if not live.has(key):
			_on.erase(key)


func _spit(index: int) -> Dictionary:
	return _spits[index] if index >= 0 and index < _spits.size() else {}
