# Checks the summon picker's turning ship (bug report 321: "graphic isnt
# showing up in ship selection", a starter Z-95 at Mos Eisley's starport, the
# preview box empty). Only Battlefront exports' models were looked up
# (CarouselStage.vehicle_model), so a Galaxies starship (game/vehicles/
# swg_ship_*.ini) or a Clone Wars veteran (its Base's model) had none.
# 1. Every chassis in game/items/ships.ini resolves to a glTF that's there.
# 2. The picker (ui/ship_picker.gd), opened with every chassis and painted at
#    1920x1080 at UI Scale 100%, 50% and 125%: each one's turntable shows its
#    ship (visible meshes), the whole of it inside the camera's view at any
#    turn, and big enough to see (over a third of the view across).
# 3. A Galaxies ship shows its stock pieces only (the Z-95's first engine,
#    not every engine it can fit).
#   godot --headless --path game --script res://tests/ship_picker_preview_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const CarouselStage = preload("res://ui/carousel_stage.gd")
const ShipPicker = preload("res://ui/ship_picker.gd")

var _failed := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		print("FAIL " + what)
		_failed += 1


func _initialize() -> void:
	_run.call_deferred()


# [{id, vehicle}] of every chassis.
static func _chassis() -> Array:
	var out: Array = []
	var current := {}
	for raw: String in FileAccess.get_file_as_string("res://items/ships.ini").split("\n"):
		var line := raw.strip_edges()
		if line == "[item]":
			current = {}
			out.append(current)
		elif line.contains("=") and not line.begins_with(";"):
			current[line.get_slice("=", 0).strip_edges()] = line.get_slice("=", 1).strip_edges()
	return out.filter(func(d: Dictionary) -> bool:
		return str(d.get("Kind", "")) == "ship_chassis")


# The shown meshes' corners, in the stage's world.
static func _corners(root: Node3D) -> Array:
	var out: Array = []
	for mi: Node in root.find_children("*", "MeshInstance3D", true, false):
		var m := mi as MeshInstance3D
		if m.mesh == null or not m.is_visible_in_tree():
			continue
		var box := m.mesh.get_aabb()
		for i in 8:
			out.append(m.global_transform * box.get_endpoint(i))
	return out


func _run() -> void:
	var art: RefCounted = Bf2Art.load_from("res://imported_assets/hud")
	var choices: Array = []
	var slot := 0
	for c: Dictionary in _chassis():
		var vehicle := str(c.get("Vehicle", ""))
		var model := CarouselStage.vehicle_model(vehicle)
		_check(model != "" and FileAccess.file_exists(model),
				"%s (%s) has a model: \"%s\"" % [c.get("Id", ""), vehicle, model])
		choices.append({"slot": slot, "name": str(c.get("Name", "")), "chassis": str(c.get("Name", "")),
				"role": str(c.get("Role", "")), "faction": str(c.get("Faction", "")), "model": model})
		slot += 1
	print("ok   %d chassis" % choices.size())
	_check(choices.size() >= 40, "every chassis read (%d)" % choices.size())

	var picker: Control = ShipPicker.new(art)
	root.add_child(picker)
	picker.size = Vector2(1920, 1080)
	picker.set_choices(choices)
	var stage: SubViewport = picker._stage
	stage.turning = false
	for factor: float in [1.0, 0.5, 1.25]:
		Bf2Art.ui_factor = factor
		var where := "at %d%% UI Scale" % roundi(factor * 100.0)
		var shown := 0
		for i in choices.size():
			picker.current = i
			picker.queue_redraw()
			await process_frame
			await process_frame
			var name := str(choices[i]["name"])
			var view: Rect2 = picker._view
			_check(view.size.x > 32.0 and Vector2(stage.size).distance_to(view.size.floor()) <= 1.5,
					"%s %s: the stage (%s) is the view's size (%s)" % [name, where, stage.size, view.size])
			var ship: Node3D = stage._ship
			if ship == null or not is_instance_valid(ship) or not ship.is_inside_tree():
				_check(false, "%s %s: no ship on the turntable" % [name, where])
				continue
			var camera: Camera3D = stage._camera
			var ok := true
			for turn: float in [0.0, PI / 4.0, PI / 2.0, PI]:
				(stage._ship_root as Node3D).rotation.y = turn
				var corners := _corners(ship)
				if corners.is_empty():
					_check(false, "%s %s: no visible meshes" % [name, where])
					ok = false
					break
				var lo := Vector2(INF, INF)
				var hi := Vector2(-INF, -INF)
				for p: Vector3 in corners:
					if camera.is_position_behind(p):
						lo = Vector2(-INF, -INF)
						break
					var s := camera.unproject_position(p)
					lo = lo.min(s)
					hi = hi.max(s)
				var frame := Rect2(Vector2.ZERO, Vector2(stage.size)).grow(1.0)
				var inside := frame.has_point(lo) and frame.has_point(hi)
				var big := hi.x - lo.x > stage.size.x * 0.33 or hi.y - lo.y > stage.size.y * 0.33
				if not inside or not big:
					_check(false, "%s %s turned %.0f deg: on screen %s..%s of %s (%s)" % [name, where,
							rad_to_deg(turn), lo, hi, stage.size, "too small" if inside else "cut off"])
					ok = false
					break
			if ok:
				shown += 1
		print("ok   %d / %d ships framed %s" % [shown, choices.size(), where])
	Bf2Art.ui_factor = 1.0

	# 3: the Z-95's stock pieces.
	var z95 := CarouselStage.vehicle_model("swg_ship_z95")
	stage.show_ship(z95)
	var ship: Node3D = stage._ship
	var on := ship.find_child("piece_engine_z95_engine_s01", true, false) as Node3D if ship != null else null
	var off := ship.find_child("piece_engine_z95_engine_s02", true, false) as Node3D if ship != null else null
	_check(on != null and on.visible and off != null and not off.visible,
			"the Z-95 shows its first engine only (s01 %s, s02 %s)" % [on != null and on.visible, off != null and off.visible])
	picker.queue_free()
	await process_frame
	print("PASS ship_picker_preview_test" if _failed == 0 else "%d failures" % _failed)
	quit(1 if _failed > 0 else 0)
