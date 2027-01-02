# The target readout never carries over our death, respawn or a vehicle
# (BattleUI._keep_target; admin report 404: "that targeting of Wiliam Dask or
# whatever seems like it persisted through death and stuck").
#   godot --headless --path game --script res://tests/target_forget_test.gd
extends SceneTree

const BattleUI = preload("res://scenes/battle_ui.gd")

var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


func _own(alive: bool, vehicle := -1, seat := 0) -> Dictionary:
	return {"alive": alive, "life": "alive" if alive else "dead", "vehicle": vehicle, "seat": seat}


# On a soldier, and having just hit him.
func _target(ui: BattleUI) -> void:
	ui._aimed = {"key": "e42", "name": "Willem Dask"}
	ui.note_hit()


func _forgotten(ui: BattleUI) -> bool:
	return ui._aimed.is_empty() and ui._shot_target == "" and ui._shot_time == 0.0 \
			and ui.aimed_entity() == 0 and not ui._gun_from.is_finite()


func _initialize() -> void:
	var ui := BattleUI.new()
	ui._keep_target(_own(true, 0))
	_target(ui)
	ui._gun_from = Vector3.ONE
	ui._keep_target(_own(true, 0))
	_check(ui.aimed_entity() == 42 and ui._shot_target == "e42", "alive in the same seat: the target is kept")

	ui._keep_target(_own(false, 0))
	_check(_forgotten(ui), "our death in a starfighter: no target")
	ui.note_hit()  # (a torpedo of ours landing after)
	_check(ui._shot_target == "", "a hit landing while dead names nobody")
	ui._keep_target(_own(true))
	_check(_forgotten(ui), "respawned on foot: no target")

	_target(ui)
	ui._keep_target({})
	ui._keep_target(_own(true))
	_check(_forgotten(ui), "spawned afresh: no target")

	ui._keep_target(_own(true, 0))
	_target(ui)
	ui._keep_target(_own(true))
	_check(_forgotten(ui), "out of a vehicle: no target")

	_target(ui)
	ui._keep_target(_own(true, 0))
	_check(_forgotten(ui), "into a vehicle: no target")
	ui.free()
	print("target_forget_test: ", "all passed" if _failed == 0 else "%d failed" % _failed)
	quit(1 if _failed > 0 else 0)
