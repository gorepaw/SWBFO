# Villagers (docs/HOUSING.md, H11): the roster bots living in player houses,
# as the server sends them (SwbfoClient.get_villagers), each standing where
# its house's terminal says, empty-handed and idle. Only those near the
# player are drawn (a body a frame made, the farthest let go first), so a
# big settlement costs what the nearest few do.
#
#   var villagers := VillagersView.new()
#   villagers.update(client, spawn, near, delta)  # each frame; spawn: the session's _spawn_character_model
#   villagers.reset()                             # a new world
extends RefCounted

const Soldier = preload("res://rendering/soldier.gd")

const DRAW_DISTANCE := 90.0   # m: drawn within this
const DROP_DISTANCE := 110.0  # m: let go past this (no flicker at the edge)
const MOST_DRAWN := 24

var _drawn := {}  # "<structure>|<name>" -> the character (load_character's), {} if it couldn't be made


func update(client: Object, spawn: Callable, near: Vector3, delta: float) -> void:
	if client == null or not client.has_method("get_villagers"):
		return
	var keep := {}
	var candidates: Array = []
	for v: Dictionary in client.get_villagers():
		var key := "%d|%s" % [int(v["structure"]), str(v["name"])]
		var d := (v["position"] as Vector3).distance_to(near)
		if d <= (DROP_DISTANCE if _drawn.has(key) else DRAW_DISTANCE):
			candidates.append([d, key, v])
	candidates.sort_custom(func(a: Array, b: Array) -> bool: return float(a[0]) < float(b[0]))
	for i in mini(candidates.size(), MOST_DRAWN):
		keep[candidates[i][1]] = candidates[i][2]
	for key: String in _drawn.keys():
		if not keep.has(key):
			_free(_drawn[key])
			_drawn.erase(key)
	var made := false
	for key: String in keep:
		var v: Dictionary = keep[key]
		if not _drawn.has(key):
			if made:
				continue  # (one a frame)
			made = true
			var character: Dictionary = spawn.call(str(v["species"]), str(v["gender"]), str(v["appearance"]),
					str(v.get("worn", "")))
			_drawn[key] = character
			if not character.is_empty():
				var soldier := character["soldier"] as Soldier
				soldier.set_weapon("")
				soldier.set_anim_set("unarmed")
		var drawn: Dictionary = _drawn[key]
		if drawn.is_empty():
			continue
		(drawn["soldier"] as Soldier).pose({"position": v["position"], "yaw": float(v["yaw"]),
				"velocity": Vector3.ZERO, "alive": true, "life": "alive"}, delta)


func reset() -> void:
	for key: String in _drawn:
		_free(_drawn[key])
	_drawn.clear()


static func _free(character: Dictionary) -> void:
	var model: Variant = character.get("model")
	if model is Node and is_instance_valid(model):
		(model as Node).queue_free()
