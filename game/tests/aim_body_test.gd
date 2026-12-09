# The reticle names a creature over its whole drawn body (battle_ui
# _aimed_at, game_session's "body" box): an eopie aimed at by its head or
# its tail, not only by the point by its legs it used to be named at; a ray
# beside it, or from inside it, names nothing; a citizen in front of it,
# under the reticle, is named over it.
#   godot --path game --script res://tests/aim_body_test.gd
extends SceneTree


class StubClient:
	extends RefCounted
	func raycast(_from: Vector3, _to: Vector3) -> float:
		return -1.0  # no walls


var _failed := 0
var _model: Node3D


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


func _initialize() -> void:
	var path := "res://imported_assets/terrain/tatooine_city/people/eopie.gltf"
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(path, state) != OK:
		printerr("FAIL: no eopie model at ", path)
		quit(1)
		return
	var model := document.generate_scene(state) as Node3D
	root.add_child(model)
	# Turned, as one grazing at an angle (as game_session draws it).
	model.global_transform = Transform3D(Basis(Vector3.UP, 0.7), Vector3(3, 0, 20))
	_model = model


func _process(_delta: float) -> bool:
	if _model == null:
		return true
	var model := _model
	_model = null
	# Its body as game_session measures it (_update_person).
	var body := AABB()
	var first := true
	for mesh: Node in model.find_children("*", "MeshInstance3D", true, false):
		var mi := mesh as MeshInstance3D
		var box := (model.global_transform.affine_inverse() * mi.global_transform) * mi.get_aabb()
		body = box if first else body.merge(box)
		first = false
	var longest := maxf(body.size.x, body.size.z)
	_check(longest > 3.5, "the eopie's drawn body is long (%.1f m by %.1f m, %.1f m tall)" % [body.size.x, body.size.z, body.size.y])

	var ui := BattleUI.new()
	var client := StubClient.new()
	var camera := Camera3D.new()
	root.add_child(camera)
	var eye := Vector3(0, 1.7, 0)
	var feet := model.global_position
	var eopie := {"key": "e7", "name": "Eopie", "at": feet + Vector3.UP * 0.7, "team": -1, "friend": false,
			"hostile": true, "health": 100.0, "max_health": 180.0, "body_model": model, "body": body}
	# Its ends: along its longest axis, a fifth in from either end, two thirds up.
	var axis := Vector3.RIGHT if body.size.x >= body.size.z else Vector3.BACK
	var center := body.get_center()
	var spots := {
		"its middle": center,
		"one end": center + axis * (longest * 0.3) + Vector3.UP * body.size.y * 0.15,
		"the other end": center - axis * (longest * 0.3) + Vector3.UP * body.size.y * 0.15,
	}
	for spot: String in spots:
		var at: Vector3 = model.global_transform * (spots[spot] as Vector3)
		camera.look_at_from_position(eye, at)
		var got := ui._aimed_at(client, camera, [eopie])
		_check(str(got.get("key", "")) == "e7", "aimed at %s (%.1f m from its feet point), the eopie is named" % [
				spot, at.distance_to(eopie["at"])])
	# Beside it: well clear of its body.
	var beside: Vector3 = model.global_transform * (center + Vector3(body.size.x, 0, body.size.z) * 1.5 + Vector3(4, 0, 4))
	camera.look_at_from_position(eye, beside)
	_check(ui._aimed_at(client, camera, [eopie]).is_empty(), "aimed beside it, nothing is named")
	# From inside its body: not named for that.
	_check(BattleUI._ray_body(model.global_transform * center, Vector3.FORWARD, model, body) < 0.0,
			"a ray from inside its body doesn't enter it")
	# A citizen in front of it, under the reticle, wins.
	var end_at: Vector3 = model.global_transform * (spots["one end"] as Vector3)
	var citizen := {"key": "e9", "name": "Citizen", "at": eye.lerp(end_at, 0.4), "team": -1, "friend": false,
			"hostile": false, "health": 0.0, "max_health": 0.0}
	camera.look_at_from_position(eye, end_at)
	_check(str(ui._aimed_at(client, camera, [eopie, citizen]).get("key", "")) == "e9",
			"a citizen in front of it, under the reticle, is named over it")
	# One behind it, nearly under the reticle, isn't.
	var behind := citizen.duplicate()
	behind["at"] = eye + (end_at - eye) * 1.8
	_check(str(ui._aimed_at(client, camera, [eopie, behind]).get("key", "")) == "e7",
			"one behind it, nearly under the reticle, isn't named over it")
	ui.free()
	print("aim_body_test: ", "OK" if _failed == 0 else "%d FAILED" % _failed)
	quit(1 if _failed > 0 else 0)
	return true
