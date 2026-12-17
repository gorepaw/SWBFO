# Thrown lightsabers in flight (docs/JEDI.md, J5c: the Force's Saber Throw).
# The server flies each as a bolt of kind "saber" (SwbfoClient.get_bolts);
# here it's drawn as its thrower's own hilt, blade lit, spinning flat as
# Battlefront II's does, with its twirl sound, while the thrower's hand is
# empty; when the bolt is gone it's back in that hand.
#
#   var sabers := ThrownSabers.new(world_root)
#   sabers.update(saber_bolts, soldier_of, audio, delta)   # each frame
#   sabers.thrown_by(entity)                                # its saber's out
extends RefCounted

const SaberBlades = preload("res://rendering/saber_blades.gd")
const SPIN := 26.0  # rad/s (about four turns a second, by eye on Battlefront's)
const TWIRL := "saber_twirl"

var _root: Node3D
var _flying := {}  # bolt id -> {"pivot", "blades", "owner", "loop"}


func _init(root: Node3D) -> void:
	_root = root


func thrown_by(entity: int) -> bool:
	for entry: Dictionary in _flying.values():
		if int(entry["owner"]) == entity:
			return true
	return false


# `bolts`: the "saber" bolts now; `soldier_of`: entity -> Soldier (or null).
func update(bolts: Array, soldier_of: Callable, audio: Variant, delta: float) -> void:
	var seen := {}
	for bolt: Dictionary in bolts:
		var id := int(bolt["id"])
		seen[id] = true
		if not _flying.has(id):
			_flying[id] = _launch(bolt, soldier_of)
		var entry: Dictionary = _flying[id]
		var pivot: Node3D = entry["pivot"]
		pivot.position = bolt["position"]
		pivot.rotate_y(SPIN * delta)
		(entry["blades"] as SaberBlades).update(delta)
		if entry["loop"] == null and audio != null and audio.has_method("start_loop"):
			entry["loop"] = audio.start_loop(TWIRL, pivot)
	for id: int in _flying.keys():
		if not seen.has(id):
			_land(_flying[id], soldier_of)
			_flying.erase(id)


func clear() -> void:
	for entry: Dictionary in _flying.values():
		_land(entry, Callable())
	_flying.clear()


func _launch(bolt: Dictionary, soldier_of: Callable) -> Dictionary:
	var pivot := Node3D.new()
	pivot.name = "ThrownSaber"
	_root.add_child(pivot)
	pivot.position = bolt["position"]
	var blades := SaberBlades.new()
	var owner := int(bolt["owner"])
	var soldier: Variant = soldier_of.call(owner)
	if soldier != null:
		var hilt: Node3D = soldier.saber_copy()
		if hilt != null:
			# Laid flat, blade outward: it spins about the vertical.
			hilt.transform = Transform3D(Basis(), Vector3(0, 0, -0.3))  # (spun about the blade near its hilt)
			pivot.add_child(hilt)
			blades.attach(hilt, soldier.saber_colour())
		soldier.saber_thrown = true
	return {"pivot": pivot, "blades": blades, "owner": owner, "loop": null}


func _land(entry: Dictionary, soldier_of: Callable) -> void:
	(entry["blades"] as SaberBlades).clear()
	var pivot: Node3D = entry["pivot"]
	if is_instance_valid(pivot):
		pivot.queue_free()  # (its twirl loop with it)
	if soldier_of.is_valid():
		var soldier: Variant = soldier_of.call(int(entry["owner"]))
		if soldier != null:
			soldier.saber_thrown = false
