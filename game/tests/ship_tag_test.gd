extends SceneTree

# A space battle's starfighters wear their side's insignia (docs/SHIPS.md):
# TeamTags.show_upright holds it straight up over the ship however the ship
# rolls (its bottom at its height: OverheadStack, bug report 232), and draws
# it larger than a soldier's at range. Run:
#   godot --headless --path game --script res://tests/ship_tag_test.gd

const TeamTags = preload("res://rendering/team_tags.gd")
const OverheadStack = preload("res://rendering/overhead_stack.gd")

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


# Half the height the stack stands `pivot` at over `bottom` (OverheadStack.item_height there).
static func _half(camera: Camera3D, pivot: Node3D, bottom: Vector3) -> float:
	return OverheadStack.item_height(pivot, -(camera.global_transform.affine_inverse() * bottom).z) * 0.5


func _process(_delta: float) -> bool:
	_run()
	return true


func _run() -> void:
	# The four sides' insignia, from a map that has them all.
	var files := {"alliance": "com_icon_alliance", "empire": "com_icon_imperial", "republic": "com_icon_republic",
			"cis": "com_icon_cis"}
	var images := {}
	var maps := DirAccess.open("res://imported_assets/maps")
	if maps != null:
		for map_name: String in maps.get_directories():
			var found := {}
			for side: String in files:
				if FileAccess.file_exists("res://imported_assets/maps/%s/models/%s.gltf" % [map_name, files[side]]):
					found[side] = "%s/models/%s.gltf" % [map_name, files[side]]
			if found.size() == files.size():
				images = found
				break
	if images.is_empty():
		print("ship_tag_test: skipped (no exported map has all four insignia)")
		quit(0)
		return

	var world := Node3D.new()
	root.add_child(world)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.position = Vector3(0, 0, 600)
	var tags := TeamTags.new("res://imported_assets/maps", {"images": images})
	_check(tags.available(), "the insignia load")

	# A droid starfighter rolled on its side, 600 m off: the insignia stands
	# 3 m straight up over it, not off its wing.
	var ship := Node3D.new()
	world.add_child(ship)
	ship.position = Vector3(10, 50, 0)
	ship.rotation = Vector3(0.3, 1.0, PI / 2)
	tags.show_upright(7, ship, "cis", false, true, 3.0, 1.5, 16.0)
	tags.update(camera, 0.016, func(_from: Vector3, _to: Vector3) -> float: return -1.0)
	OverheadStack.layout_all()
	var pivot := ship.get_node_or_null("team_tag") as Node3D
	_check(pivot != null, "the ship wears its tag")
	if pivot != null:
		var half := _half(camera, pivot, ship.position + Vector3.UP * 3.0)
		_check(half > 0.0 and pivot.global_position.distance_to(ship.position + Vector3.UP * (3.0 + half)) < 0.01,
				"its bottom stands 3 m straight up over the rolled ship (at %s)" % pivot.global_position)
		_check(pivot.visible, "an enemy's in the open is seen")
		# Sized by distance past a soldier's cap (600 m x 0.018, times 1.5,
		# against MAX_SIZE): against a soldier's tag at the same spot, as
		# the model's own width divides both scales.
		var drawn := pivot.global_basis.get_scale().x
		_check(drawn > 0.0, "it's drawn")
		var man := Node3D.new()
		world.add_child(man)
		man.position = ship.position
		tags.show(8, man, "cis", false, true, 3.0)
		tags.update(camera, 0.016, func(_from: Vector3, _to: Vector3) -> float: return -1.0)
		var man_pivot := man.get_node_or_null("team_tag") as Node3D
		if man_pivot != null:
			var ratio := drawn / man_pivot.global_basis.get_scale().x
			var want := (600.0 * TeamTags.SIZE_PER_METER * 1.5) / TeamTags.MAX_SIZE
			_check(absf(ratio - want) < 0.1, "a ship's insignia is %.1f times a soldier's at 600 m (%.2f)" % [want, ratio])

	# It follows the ship as it flies, still upright.
	ship.position = Vector3(-40, 80, 20)
	ship.rotation = Vector3(-0.8, 2.0, -1.2)
	tags.update(camera, 0.016, func(_from: Vector3, _to: Vector3) -> float: return -1.0)
	OverheadStack.layout_all()
	if pivot != null:
		var half := _half(camera, pivot, ship.position + Vector3.UP * 3.0)
		_check(pivot.global_position.distance_to(ship.position + Vector3.UP * (3.0 + half)) < 0.01, "it follows the ship")

	# Forgotten (the pilot got out): gone.
	tags.forget(7)
	_check(pivot == null or pivot.is_queued_for_deletion(), "forgotten, it's gone")

	print("ship_tag_test: ", "ok" if _failures == 0 else "%d failed" % _failures)
	quit(0 if _failures == 0 else 1)
