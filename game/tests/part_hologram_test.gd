extends SceneTree

# Bug reports 25-27: what can be destroyed (a capital ship's systems,
# Kashyyyk's barricades) wears its side's insignia while it's aimed at,
# filled with its health and ringed with the shield over it, as soldiers'
# and ships' do in a match. Run:
#   godot --headless --path game --script res://tests/part_hologram_test.gd

const TeamTags = preload("res://rendering/team_tags.gd")
const BattleUI = preload("res://scenes/battle_ui.gd")
const GameSession = preload("res://scenes/game_session.gd")
const OverheadStack = preload("res://rendering/overhead_stack.gd")

var _failures := 0
var _done := false


func _expect(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	if not _done:
		_done = true
		_run()
		print("part_hologram_test: ", "all passed" if _failures == 0 else "%d failed" % _failures)
		quit(1 if _failures > 0 else 0)
	return true


func _run() -> void:
	# The battlefield tells the client its barricades: where, how big, how
	# much health, and that the Empire (team 2 in the file: 1 here) wants
	# them gone.
	var client: Object = ClassDB.instantiate(&"SwbfoClient")
	var err: int = client.set_battlefield(ProjectSettings.globalize_path("res://battlefields/kashyyyk.ini"))
	_expect(err == OK, "Kashyyyk's battlefield loads (%d)" % err)
	var field: Dictionary = client.get_battlefield()
	var parts: Array = field.get("destructible_parts", [])
	var names := {}
	for part: Dictionary in parts:
		names[str(part["name"]).to_lower()] = part
	for name: String in ["woodl", "woodc", "woodr", "gatepanel"]:
		_expect(names.has(name), "%s is listed" % name)
		if names.has(name):
			var part: Dictionary = names[name]
			_expect(float(part["max_health"]) > 0.0, "%s has health" % name)
			_expect((part["half_size"] as Vector3) != Vector3.ZERO, "%s has a size" % name)
			_expect(Array(part["attackers"]) == [1], "%s is the Empire's to destroy" % name)
	_expect(BattleUI._part_name("woodl") == "Barricade" and BattleUI._part_name("GatePanel") == "Gate Panel",
			"barricades and the gate panel are named")
	_expect(BattleUI._part_name("dingdong") == "", "an unknown one has no name")

	# A hologram's vitals: health and shield left, none without a maximum.
	_expect(is_equal_approx(GameSession._vital({"health": 30.0, "max_health": 120.0}, "health", "max_health"), 0.25),
			"a quarter of the health left")
	_expect(GameSession._vital({"shield": 5.0}, "shield", "max_shield") < 0.0, "no shield: none shown")

	# The part hologram itself, over a barricade the reticle's on.
	var images := _insignia()
	if images.is_empty():
		print("part_hologram_test: hologram checks skipped (no exported map has all four insignia)")
		return
	var world := Node3D.new()
	root.add_child(world)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.position = Vector3(0, 2, 30)
	var ui: Node = BattleUI.new()
	ui.set("_battlefield", field)
	ui.set("_world_root", world)
	var tags := TeamTags.new("res://imported_assets/maps", {"images": images})
	ui.set("_team_tags", tags)
	var barricade := {"key": "d3", "part": true, "team": 0, "friend": false, "health": 300.0, "max_health": 1200.0,
			"center": Vector3(4, 1, -2), "half": Vector3(3, 1.5, 0.5), "shield": -1.0}
	ui.call("_update_part_tag", barricade)
	var tag: Dictionary = tags._tags.get(BattleUI.PART_TAG_ID, {})
	_expect(not tag.is_empty(), "the barricade wears a hologram")
	if not tag.is_empty():
		_expect(tag.has("vital_materials") and is_equal_approx(float(tag["health"]), 0.25),
				"filled to the quarter of its health left (%s)" % tag.get("health"))
		_expect(float(tag["shield"]) < 0.0, "no shield ring on a barricade")
		tags.update(camera, 0.016, func(_from: Vector3, _to: Vector3) -> float: return -1.0)
		OverheadStack.layout_all()
		var pivot := (ui.get("_part_anchor") as Node3D).get_node_or_null("team_tag") as Node3D
		var bottom := Vector3(4, 1 + 1.5 + BattleUI.PART_TAG_OVER, -2)
		var half := OverheadStack.item_height(pivot, -(camera.global_transform.affine_inverse() * bottom).z) * 0.5 \
				if pivot != null else 0.0
		_expect(pivot != null and pivot.global_position.distance_to(bottom + Vector3.UP * half) < 0.01,
				"its bottom stands over the barricade's top (OverheadStack)")
	# A ship's system behind its shield: the ring shows what's left of it.
	var bridge := {"key": "s40", "part": true, "team": 1, "friend": false, "health": 900.0, "max_health": 1000.0,
			"center": Vector3(200, 500, -300), "half": Vector3(20, 10, 30), "shield": 0.6}
	ui.call("_update_part_tag", bridge)
	tag = tags._tags.get(BattleUI.PART_TAG_ID, {})
	_expect(not tag.is_empty() and is_equal_approx(float(tag.get("shield", -1.0)), 0.6), "the bridge's shield ring at 60%")
	_expect(not tag.is_empty() and is_equal_approx(float(tag.get("max_size", 0.0)), BattleUI.SHIP_TAG_MAX_SIZE),
			"drawn as big as a ship's, for range")
	# Aimed at nothing (or a soldier): gone.
	ui.call("_update_part_tag", {})
	_expect(not tags._tags.has(BattleUI.PART_TAG_ID), "aimed away, the hologram goes")
	# One no side owns (a library case on Coruscant): no hologram.
	ui.call("_update_part_tag", {"key": "d1", "part": true, "team": -1, "friend": false, "health": 1.0,
			"max_health": 2.0, "center": Vector3.ZERO, "half": Vector3.ONE, "shield": -1.0})
	_expect(not tags._tags.has(BattleUI.PART_TAG_ID), "nobody's: no insignia")
	ui.free()


# The four sides' insignia, from a map that has them all (as ship_tag_test).
func _insignia() -> Dictionary:
	var files := {"alliance": "com_icon_alliance", "empire": "com_icon_imperial", "republic": "com_icon_republic",
			"cis": "com_icon_cis"}
	var maps := DirAccess.open("res://imported_assets/maps")
	if maps == null:
		return {}
	for map_name: String in maps.get_directories():
		var found := {}
		for side: String in files:
			if FileAccess.file_exists("res://imported_assets/maps/%s/models/%s.gltf" % [map_name, files[side]]):
				found[side] = "%s/models/%s.gltf" % [map_name, files[side]]
		if found.size() == files.size():
			return found
	return {}
