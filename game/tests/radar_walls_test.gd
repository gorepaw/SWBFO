# Town walls on the radar (admin report 374; game/rendering/swg_city.gd):
# a town's wall, gate or archway (SwgCity.is_wall, by its template) is a
# footprint however thin: Tatooine's 0.5 x 16 m wall and its 0.5 x 4 m, 2 m
# high small one, each widened to WALL_WIDTH m about its middle line. Not a
# curved wall (its box is square), not a low ruin, not the same thin box when
# it isn't a wall; a building's footprint is as it was.
extends SceneTree

const SwgCity = preload("res://rendering/swg_city.gd")


func _width(outline: PackedVector2Array) -> float:
	return minf(outline[0].distance_to(outline[1]), outline[1].distance_to(outline[2]))


func _length(outline: PackedVector2Array) -> float:
	return maxf(outline[0].distance_to(outline[1]), outline[1].distance_to(outline[2]))


func _check_walls() -> void:
	assert(SwgCity.is_wall("object/static/structure/tatooine/shared_wall_pristine_tatooine_large_style_02.iff"))
	assert(SwgCity.is_wall("object/static/structure/tatooine/shared_wall_gate_tatooine_style_01.iff"))
	assert(SwgCity.is_wall("object/static/structure/military/shared_military_wall_strong_imperial_style_01.iff"))
	assert(SwgCity.is_wall("object/static/structure/dantooine/shared_dant_fence_8m.iff"))
	assert(not SwgCity.is_wall("object/static/structure/tatooine/shared_streetlamp_large_style_01.iff"))
	assert(not SwgCity.is_wall("object/building/tatooine/shared_palace_tatooine_jabba.iff"))
	var node := Node3D.new()
	node.position = Vector3(100, 5, 200)
	node.rotation.y = 0.6
	# Tatooine's large wall: 0.5 x 4 x 16 m, as its glTF's bounds.
	var wall := AABB(Vector3(-0.25, 0, -8), Vector3(0.5, 4, 16))
	var outline := SwgCity._footprint(node, wall, true)
	assert(outline.size() == 4, "a wall's footprint")
	assert(absf(_width(outline) - SwgCity.WALL_WIDTH) < 0.01, "widened: %.2f" % _width(outline))
	assert(absf(_length(outline) - 16.0) < 0.01, "as long: %.2f" % _length(outline))
	var middle := (outline[0] + outline[2]) * 0.5
	assert(middle.distance_to(Vector2(100, 200)) < 0.01, "about its middle line: %s" % middle)
	assert(SwgCity._footprint(node, wall, false).is_empty(), "the same box, not a wall: a prop")
	# The small wall: 0.5 x 2 x 4 m.
	assert(SwgCity._footprint(node, AABB(Vector3(-0.25, 0, -2), Vector3(0.5, 2, 4)), true).size() == 4, "a small wall")
	# Naboo's curved wall: its box square, 4.7 x 2 x 4.7.
	assert(SwgCity._footprint(node, AABB(Vector3.ZERO, Vector3(4.7, 2, 4.7)), true).is_empty(), "a curved wall")
	# A short ruin: 1.2 x 1.1 x 4.
	assert(SwgCity._footprint(node, AABB(Vector3.ZERO, Vector3(1.2, 1.1, 4)), true).is_empty(), "a low ruin")
	# A building: as before, not widened.
	var hall := SwgCity._footprint(node, AABB(Vector3(-6, 0, -4), Vector3(12, 6, 8)), false)
	assert(hall.size() == 4 and absf(_width(hall) - 8.0) < 0.01 and absf(_length(hall) - 12.0) < 0.01, "a building")
	node.free()


func _initialize() -> void:
	_check_walls()
	print("radar_walls: all passed")
	quit(0)
