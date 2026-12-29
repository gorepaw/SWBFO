# A quest object is drawn at a sane size (admin reports 345-347, the owner,
# 2026-12-28: Pod Retrieval's droid motivator was drawn as the Lucky Despot's
# 29 m engine, the player standing inside it, "weve seen this before. deal
# with it systematically"). HubUI.quest_object_scale draws a model as modeled
# unless it's over 10 m any way, under 0.15 m its largest way, or so wide its
# user stands inside it; then scaled to fit. The quest files themselves are
# checked by galaxy_test (every quest object's model) and swbfo_hub_audit
# --objects; this is the client's guard, on the real models.
#
#   godot --headless --path game --script res://tests/quest_object_size_test.gd
extends SceneTree

const HubUI = preload("res://scenes/hub_ui.gd")
const TATOOINE := "res://imported_assets/terrain/tatooine"
const ENGINE := "object/static/structure/general/shared_lucky_despot_debris_md_engine.iff"
const MOTIVATOR := "object/static/structure/general/shared_prp_engine.iff"

var _failures := 0


class FakeClient:
	extends RefCounted

	func get_bake() -> String:
		return "res://imported_assets/terrain/tatooine"


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failures += 1


# Whether a box, scaled, is a sane quest object's used from `reach` m.
func _sane(box: AABB, fit: float, reach: float) -> bool:
	var drawn := AABB(box.position * fit, box.size * fit)
	var largest := maxf(drawn.size.x, maxf(drawn.size.y, drawn.size.z))
	var side := minf(minf(-drawn.position.x, drawn.end.x), minf(-drawn.position.z, drawn.end.z))
	return largest <= HubUI.QUEST_OBJECT_MOST + 1e-4 and largest >= HubUI.QUEST_OBJECT_LEAST - 1e-4 \
			and side <= reach - HubUI.QUEST_OBJECT_BODY + 1e-4


func _initialize() -> void:
	# The scale, on boxes.
	var crate := AABB(Vector3(-0.5, 0, -0.5), Vector3(1, 1, 1))
	_check(is_equal_approx(HubUI.quest_object_scale(crate, 3.0), 1.0), "a 1 m crate: as modeled")
	var terminal := AABB(Vector3(-0.4, 0, 0), Vector3(0.8, 1.5, 0.3))  # (its back its origin)
	_check(is_equal_approx(HubUI.quest_object_scale(terminal, 3.0), 1.0), "a terminal: as modeled")
	var bench := AABB(Vector3(-4, 0, -0.5), Vector3(8, 0.5, 1))
	_check(is_equal_approx(HubUI.quest_object_scale(bench, 3.0), 1.0),
			"long but narrow (8 m, used from its side): as modeled")
	var engine := AABB(Vector3(-10.01, -15, -11.37), Vector3(21.34, 29, 22.74))
	var fit := HubUI.quest_object_scale(engine, 3.0)
	_check(fit < 1.0 and _sane(engine, fit, 3.0), "the Lucky Despot's engine (29 m): scaled to fit (x%.2f)" % fit)
	var tower := AABB(Vector3(-1, -2, -0.7), Vector3(1.9, 31.7, 1.4))
	fit = HubUI.quest_object_scale(tower, 3.0)
	_check(is_equal_approx(fit * 31.7, HubUI.QUEST_OBJECT_MOST), "a 31.7 m antenna: drawn 10 m tall")
	var hut := AABB(Vector3(-4.1, 0, -4.8), Vector3(8.2, 7.9, 9.6))
	_check(HubUI.quest_object_scale(hut, 3.0) < 1.0, "a 9 m hut used from 3 m: scaled, so it's used from outside it")
	_check(is_equal_approx(HubUI.quest_object_scale(hut, 5.0), 1.0), "the same hut used from 5 m: as modeled")
	var disk := AABB(Vector3(-0.04, 0, -0.04), Vector3(0.08, 0.01, 0.08))
	fit = HubUI.quest_object_scale(disk, 3.0)
	_check(fit > 1.0 and _sane(disk, fit, 3.0), "an 8 cm data disk: drawn 15 cm (x%.2f)" % fit)

	# The real models, through the client's own placing: the engine Pod
	# Retrieval named, and the motivator it names now.
	if not FileAccess.file_exists(TATOOINE + ".objects.json"):
		print("skip  no Tatooine export here")
	else:
		var hub: Node = HubUI.new()
		var client := FakeClient.new()
		for case: Array in [[ENGINE, "the Lucky Despot's engine", false], [MOTIVATOR, "the droid motivator", true]]:
			var node: Node3D = hub._quest_object_model(client, case[0], 3.0)
			var box: AABB = HubUI.model_bounds(node)
			var drawn := node.scale.x
			_check(box.size.length() > 0.0 and _sane(box, drawn, 3.0),
					"%s: drawn %.2f m at most (x%.2f)" % [case[1], maxf(box.size.x, maxf(box.size.y, box.size.z)) * drawn, drawn])
			if case[2]:
				_check(is_equal_approx(drawn, 1.0), "%s: as modeled" % case[1])
			node.free()
		hub.free()


func _process(_delta: float) -> bool:
	print("quest_object_size_test: ", "passed" if _failures == 0 else "FAILED (%d)" % _failures)
	quit(1 if _failures > 0 else 0)
	return true
