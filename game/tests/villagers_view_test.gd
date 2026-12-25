# Villagers drawn (game/rendering/villagers_view.gd; docs/HOUSING.md, H11),
# fed get_villagers() as SwbfoClient gives it:
# 1. Only those near the player are made, one body a frame, empty-handed,
#    standing where the server says.
# 2. Walking off, they're let go (their bodies freed); at most MOST_DRAWN,
#    the nearest.
# 3. reset() frees them all.
extends SceneTree

const VillagersView = preload("res://rendering/villagers_view.gd")
const PlayerAppearance = preload("res://rendering/player_appearance.gd")
const CHARACTER := "imported_assets/characters/stormtrooper/stormtrooper.gltf"


class FakeClient extends RefCounted:
	var villagers: Array = []

	func get_villagers() -> Array:
		return villagers


var _view := VillagersView.new()
var _client := FakeClient.new()
var _holder := Node3D.new()
var _made := 0


func _spawn(species: String, gender: String, appearance: String, worn := "") -> Dictionary:
	var ov := PlayerAppearance.override_path_from_worn(worn)
	var character := PlayerAppearance.load_character(species, gender, appearance, CHARACTER, ov)
	if not character.is_empty():
		_holder.add_child(character["model"])
		_made += 1
	return character


func _drawn() -> int:
	var n := 0
	for key: String in _view._drawn:
		if not (_view._drawn[key] as Dictionary).is_empty():
			n += 1
	return n


func _initialize() -> void:
	root.add_child(_holder)
	var spawn := Callable(self, "_spawn")
	# Two near, one far.
	_client.villagers = [
		{"structure": 4, "name": "Tarvo Senn", "position": Vector3(10, 5, 0), "yaw": 1.0, "faction": "empire",
			"species": "human", "gender": "male", "appearance": "", "worn": ""},
		{"structure": 5, "name": "Jessa Varn", "position": Vector3(-10, 5, 0), "yaw": 0.0, "faction": "empire",
			"species": "human", "gender": "female", "appearance": "", "worn": ""},
		{"structure": 6, "name": "Far Away", "position": Vector3(500, 5, 0), "yaw": 0.0, "faction": "rebellion",
			"species": "human", "gender": "male", "appearance": "", "worn": ""}]
	_view.update(_client, spawn, Vector3.ZERO, 0.016)
	assert(_made == 1 and _view._drawn.size() == 1, "one a frame: %d made" % _made)
	_view.update(_client, spawn, Vector3.ZERO, 0.016)
	_view.update(_client, spawn, Vector3.ZERO, 0.016)
	assert(_made == 2 and _drawn() == 2, "the near two: %d made" % _made)
	assert(not _view._drawn.has("6|Far Away"), "the far one drawn")
	var tarvo: Dictionary = _view._drawn["4|Tarvo Senn"]
	var model := tarvo["model"] as Node3D
	assert(model.position.distance_to(Vector3(10, 5, 0)) < 0.01, "stands at %s" % model.position)
	# Walked off (100 m, inside the drop distance of one, past the other's).
	_view.update(_client, spawn, Vector3(100, 0, 0), 0.016)
	assert(_view._drawn.has("4|Tarvo Senn") and not _view._drawn.has("5|Jessa Varn"), "let go: %s" % [_view._drawn.keys()])
	# At most MOST_DRAWN, the nearest.
	var crowd: Array = []
	for i in VillagersView.MOST_DRAWN + 6:
		crowd.append({"structure": 100 + i, "name": "V%d" % i, "position": Vector3(float(i), 5, 0), "yaw": 0.0,
			"faction": "republic", "species": "human", "gender": "male", "appearance": "", "worn": ""})
	_client.villagers = crowd
	for f in VillagersView.MOST_DRAWN + 10:
		_view.update(_client, spawn, Vector3.ZERO, 0.016)
	assert(_view._drawn.size() == VillagersView.MOST_DRAWN, "%d drawn" % _view._drawn.size())
	assert(_view._drawn.has("100|V0") and not _view._drawn.has("129|V29"), "not the nearest")
	_view.reset()
	assert(_view._drawn.is_empty())
	print("villagers_view: all passed")
	quit(0)
