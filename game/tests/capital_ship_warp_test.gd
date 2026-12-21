extends SceneTree

# A city battle's capital ships jumping to hyperspace as it's over, and
# coming out of it as one's announced (capital_ships.gd, bug report 186):
# the bow found as the hull's narrower end; a ship's node kept, lining up,
# stretching ahead about its stern and shooting off, till its jump's over,
# then hidden, and the fleet's node freed once every ship's gone, the next
# ship jumping a little after the one before; a new battle's build leaving
# them be; a ship coming in drawn out behind its bow and closing up into
# exactly its place; and which battles' ends count as leaving. Run:
#   godot --headless --path game --script res://tests/capital_ship_warp_test.gd

const CapitalShips = preload("res://rendering/capital_ships.gd")

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _box(holder: Node3D, size: Vector3, at: Vector3) -> void:
	var mesh := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = size
	mesh.mesh = box
	mesh.position = at
	holder.add_child(mesh)


# A wedge of a ship along z (z from -60 to 100): wide and tall at the low
# end, narrow at the high (`flip`: the other way round).
func _wedge(holder: Node3D, flip := false) -> void:
	var s := -1.0 if flip else 1.0
	_box(holder, Vector3(100, 40, 60), Vector3(0, 0, -30 * s))
	_box(holder, Vector3(10, 10, 100), Vector3(0, 0, 50 * s))


# A ship drawn in `fleet` at `xform`, as build draws one.
func _ship(fleet: Object, xform: Transform3D, flip := false) -> Node3D:
	var holder := Node3D.new()
	holder.transform = xform
	_wedge(holder, flip)
	(fleet._root as Node3D).add_child(holder)
	var box := AABB(Vector3(-60, -30, -110), Vector3(120, 60, 220))
	fleet._ships.append({"box": box, "inverse": xform.affine_inverse(), "materials": [], "k": -1.0,
			"holder": holder, "sunk": false})
	return holder


func _process(_delta: float) -> bool:
	_shapes()
	_stretch()
	_leaving()
	var world := Node3D.new()
	get_root().add_child(world)
	_departing(world)
	_arriving(world)
	world.free()
	if _failures == 0:
		print("capital_ship_warp_test: all passed")
	quit(1 if _failures > 0 else 0)
	return true


func _shapes() -> void:
	var holder := Node3D.new()
	_wedge(holder)
	var shape := CapitalShips.hull_shape(holder, AABB())
	_check((shape["forward"] as Vector3).is_equal_approx(Vector3(0, 0, 1)), "bow at the narrow end: %s" % str(shape["forward"]))
	_check(is_equal_approx(float(shape["length"]), 160.0) and is_equal_approx(float(shape["breadth"]), 100.0),
			"length %s, breadth %s" % [shape["length"], shape["breadth"]])
	_check((shape["center"] as Vector3).is_equal_approx(Vector3(0, 0, 20)), "middle %s" % str(shape["center"]))
	holder.free()
	holder = Node3D.new()
	_wedge(holder, true)
	shape = CapitalShips.hull_shape(holder, AABB())
	_check((shape["forward"] as Vector3).is_equal_approx(Vector3(0, 0, -1)), "turned round: bow %s" % str(shape["forward"]))
	holder.free()
	# Lying along x (its parts turned a quarter round under it).
	holder = Node3D.new()
	var part := Node3D.new()
	part.basis = Basis(Vector3.UP, PI / 2.0)  # (its z along x: its narrow end at +x)
	holder.add_child(part)
	_wedge(part)
	shape = CapitalShips.hull_shape(holder, AABB())
	var bow := part.basis * Vector3(0, 0, 1)
	_check((shape["forward"] as Vector3).is_equal_approx(bow.round()), "along x: bow %s (wanted %s)" % [str(shape["forward"]), str(bow.round())])
	holder.free()
	# Nothing drawn: its box's longer side.
	holder = Node3D.new()
	shape = CapitalShips.hull_shape(holder, AABB(Vector3(-200, -10, -50), Vector3(400, 20, 100)))
	_check((shape["forward"] as Vector3).is_equal_approx(Vector3(1, 0, 0)) and is_equal_approx(float(shape["length"]), 400.0),
			"nothing drawn: its box's longer side")
	holder.free()


func _stretch() -> void:
	var base := Transform3D(Basis(Vector3.UP, 0.7), Vector3(10, 20, 30))
	var d := (base.basis * Vector3(0, 0, 1)).normalized()
	var pivot := base * Vector3(0, 0, -60)
	var x := CapitalShips.stretched(base, d, pivot, 6.0, 0.5, Vector3(0, 5, 0))
	_check((x * Vector3(0, 0, -60)).is_equal_approx(pivot + Vector3(0, 5, 0)), "stretched: its pivot stays (and moves)")
	_check((x * Vector3(0, 0, 40)).is_equal_approx(pivot + Vector3(0, 5, 0) + d * 600.0), "stretched: 6 times as long ahead")
	var side := (base.basis * Vector3(1, 0, 0)).normalized()
	_check((x * Vector3(10, 0, -60)).is_equal_approx(pivot + Vector3(0, 5, 0) + side * 5.0), "stretched: half as broad")


func _leaving() -> void:
	_check(CapitalShips.leaving({"phase": "ended", "time_left": 0.05}), "a battle taken down at its end: leaving")
	_check(not CapitalShips.leaving({"phase": "ended", "time_left": 15.0}), "gone while its results show: not leaving (a planet change)")
	_check(not CapitalShips.leaving({"phase": "live", "time_left": 0.0}), "gone while live: not leaving")
	_check(not CapitalShips.leaving({}), "none seen: not leaving")


func _departing(world: Node3D) -> void:
	var fleet := CapitalShips.new()
	fleet._root = Node3D.new()
	world.add_child(fleet._root)
	var base1 := Transform3D(Basis(Vector3.UP, 0.5), Vector3(0, 500, -1500))
	var base2 := Transform3D(Basis(Vector3.UP, -0.3), Vector3(800, 450, -1200))
	var h1 := _ship(fleet, base1)
	var h2 := _ship(fleet, base2, true)
	var unseen := _ship(fleet, base2)
	unseen.visible = false  # (not drawn yet)
	var root: Node3D = fleet._root
	var calls := [0]
	var gone := func(_inside: Callable) -> void: calls[0] += 1
	var count := fleet.depart(gone, 100.0)
	_check(count == 2 and fleet._root == null and fleet._ships.is_empty() and fleet._warps.size() == 2,
			"two jump (%d), the fleet's own lists emptied" % count)
	if fleet._warps.size() != 2:
		return
	var w1: Dictionary = fleet._warps[0]
	var w2: Dictionary = fleet._warps[1]
	var s1 := float(w1["start"])
	var s2 := float(w2["start"])
	_check(s2 - s1 >= CapitalShips.WARP_STAGGER - CapitalShips.WARP_JITTER - 1e-6, "the second a little after the first (%f s)" % (s2 - s1))
	_check((w1["dir"] as Vector3).is_equal_approx((base1.basis * Vector3(0, 0, 1)).normalized())
			and (w2["dir"] as Vector3).is_equal_approx((base2.basis * Vector3(0, 0, -1)).normalized()), "each bow's way")
	fleet.animate(s1 + 0.1)
	_check(is_instance_valid(h1) and h1.visible and not h1.is_queued_for_deletion(), "lining up: still there")
	_check(h1.transform.origin.distance_to(base1.origin) < 2.0, "lining up: about where it was")
	# A new battle's build (clear) leaves the jumps be.
	fleet.clear()
	_check(not root.is_queued_for_deletion() and fleet._warps.size() == 2, "a clear leaves the leaving ships be")
	fleet.animate(s2 - 0.01)
	_check(h2.transform.is_equal_approx(base2) and not h1.transform.is_equal_approx(base1),
			"the first easing back, the second not started")
	var length := 160.0
	var stern1 := base1 * Vector3(0, 0, -60)
	var d1: Vector3 = w1["dir"]
	fleet.animate(s1 + CapitalShips.WARP_ALIGN + CapitalShips.WARP_STRETCH * 0.99)
	var along := (h1.transform.basis * Vector3(0, 0, 1)).length()
	_check(along > 4.0, "stretching ahead (%f times)" % along)
	_check((h1.transform * Vector3(0, 0, -60)).distance_to(stern1 - d1 * CapitalShips.WARP_SETTLE * length) < 0.5,
			"stretched about its stern, eased back")
	fleet.animate(s1 + CapitalShips.WARP_ALIGN + CapitalShips.WARP_STRETCH + CapitalShips.WARP_GO * 0.5)
	var flash: Variant = w1["flash"]
	_check(flash != null and is_instance_valid(flash) and (flash as Node).get_parent() == root and w1["streak"] != null,
			"a flash and a streak as it goes")
	_check(h1.visible and (h1.transform * Vector3(0, 0, -60) - stern1).dot(d1) > length, "shooting off ahead")
	fleet.animate(s1 + CapitalShips.WARP_ALIGN + CapitalShips.WARP_STRETCH + CapitalShips.WARP_GO + 0.01)
	_check(is_instance_valid(h1) and not h1.visible and h1.transform.is_equal_approx(base1), "gone: hidden, back in its place")
	_check(calls[0] == 1, "what stood on it cleared as it went (%d)" % calls[0])
	_check(not root.is_queued_for_deletion() and h1.get_parent() == root, "the fleet kept while one's jumping")
	var done := s2 + CapitalShips.WARP_ALIGN + CapitalShips.WARP_STRETCH + CapitalShips.WARP_GO + CapitalShips.WARP_FADE + 0.01
	fleet.animate(done)
	_check(fleet._warps.is_empty() and not fleet.warping(), "every jump over")
	_check(not h2.visible and calls[0] == 2, "the second gone too")
	_check(root.is_queued_for_deletion() and fleet._leaving.is_empty(), "the fleet freed once they're gone")
	_check(flash == null or not is_instance_valid(flash) or (flash as Node).is_queued_for_deletion(), "its flash freed")


func _arriving(world: Node3D) -> void:
	var fleet := CapitalShips.new()
	fleet._root = Node3D.new()
	world.add_child(fleet._root)
	var base := Transform3D(Basis(Vector3.UP, 1.1), Vector3(-300, 600, 900))
	var holder := _ship(fleet, base)
	holder.visible = false
	var sunk := _ship(fleet, base.translated(Vector3(500, 0, 0)))
	sunk.visible = false
	fleet._arriving = true
	fleet._arrive(0, 200.0)
	fleet._arrive(1, 200.0)
	_check(fleet._warps.size() == 2, "two coming in")
	if fleet._warps.size() != 2:
		return
	var w: Dictionary = fleet._warps[0]
	var s := float(w["start"])
	fleet.animate(s - 0.01)
	_check(not holder.visible, "hidden till it comes")
	(fleet._ships[1] as Dictionary)["sunk"] = true  # (gone before it came)
	fleet.animate(s + 0.05)
	var d: Vector3 = w["dir"]
	var bow := base * Vector3(0, 0, 100)
	_check(holder.visible and (holder.transform.basis * Vector3(0, 0, 1)).length() > 3.0, "comes in drawn out")
	_check((holder.transform * Vector3(0, 0, 100) - bow).dot(d) < 0.0, "its bow coming up from behind its place")
	_check(w["flash"] != null, "with a flash")
	var flash: Variant = w["flash"]
	var last := s + 1.0 + maxf(CapitalShips.WARP_ARRIVE, CapitalShips.WARP_GO + CapitalShips.WARP_FADE)
	fleet.animate(last)
	_check(holder.transform.is_equal_approx(base) and holder.visible, "in exactly its place")
	_check(not sunk.visible and sunk.transform.is_equal_approx(base.translated(Vector3(500, 0, 0))), "one sunk before it came stays hidden")
	_check(fleet._warps.is_empty(), "both done")
	_check(flash == null or not is_instance_valid(flash) or (flash as Node).is_queued_for_deletion(), "its flash freed")
	_check(not fleet._root.is_queued_for_deletion(), "a fleet coming in stays")
