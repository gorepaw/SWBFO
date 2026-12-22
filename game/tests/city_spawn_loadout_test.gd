# Bug report 209 ("loadout swap should be disabled/respawn only in city
# battles like it is in queued battles"): a live city battle's fighter
# changes loadout on the spawn screen when they respawn. The server refuses
# the open world's switch (city_battle_test checks that); the loadout key
# pressed while up (game_session._switch_loadout) is kept as the spawn
# screen's pick (BattleUI.next_spawn_loadout). Checks, on BattleUI's spawn
# screen with a stand-in client:
# 1. Up in the battle, the pick waits; dead, the spawn screen opens on it
#    (not the loadout worn), and it's used up.
# 2. With none asked for, the spawn screen opens on the loadout worn.
# 3. One past the character's loadouts: their last.
# 4. Out of the battle (no longer a fighter), a pick left over is dropped.
#   godot --headless --path game --script res://tests/city_spawn_loadout_test.gd
extends SceneTree

const BattleUI = preload("res://scenes/battle_ui.gd")


class FakeClient:
	extends RefCounted
	var life := "alive"
	var loadout := 0
	var fighter := true

	func get_match() -> Dictionary:
		return {}

	func is_spawned() -> bool:
		return true

	func get_presented() -> Dictionary:
		return {"life": life, "loadout": loadout, "team": -1}

	func get_player_status() -> Dictionary:
		return {"pvp_side": 1, "city_fighter": fighter}

	func get_city_battle() -> Dictionary:
		if not fighter:
			return {}
		return {"town": "Mos Espa", "phase": "live", "center": Vector3.ZERO, "area_radius": 150.0,
				"tickets": [150.0, 140.0, 120.0, 90.0], "posts": [],
				"staging": [Vector3(0, 0, 90), Vector3(90, 0, 0), Vector3(0, 0, -90), Vector3(-90, 0, 0)], "ships": []}

	func get_custom_loadouts() -> Array:
		var out: Array = []
		for n: String in ["Plain", "Sturdy", "Sniper"]:
			out.append({"name": n, "weapons": [], "secondary": "", "max_health": 400.0})
		return out


var _failures := 0
var _ran := false


func _expect(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	if not _ran:
		_ran = true
		_run()
	return false


func _run() -> void:
	var world_root := Node3D.new()
	root.add_child(world_root)
	var layer := CanvasLayer.new()
	root.add_child(layer)
	var bui := BattleUI.new()
	root.add_child(bui)
	bui.setup(layer, world_root, null, "res://imported_assets/hud")
	var client := FakeClient.new()
	var none := func(_a: Variant = null) -> Variant: return ""
	var step := func() -> void: bui._update_screens(client, false, false, "", none, none)

	# 1. Loadout 3 asked for while up in Plain: kept; dead, the spawn screen opens on it.
	client.loadout = 0
	bui.next_spawn_loadout = 2
	step.call()
	_expect(bui.next_spawn_loadout == 2, "the pick waits while up (%d)" % bui.next_spawn_loadout)
	_expect(not bui._spawn_screen.visible, "no spawn screen while up")
	client.life = "waiting"
	step.call()
	_expect(bui._spawn_screen.visible, "dead in the battle: the spawn screen")
	_expect(bui.spawn_loadout == 2 and bui._spawn_screen.loadout == 2,
			"the spawn screen opens on the loadout asked for (%d)" % bui.spawn_loadout)
	_expect(bui.next_spawn_loadout == -1, "the pick used up")

	# 2. None asked for: the loadout worn.
	client.life = "alive"
	client.loadout = 1
	step.call()
	client.life = "waiting"
	step.call()
	_expect(bui.spawn_loadout == 1, "with none asked for, the loadout worn (%d)" % bui.spawn_loadout)

	# 3. Past the character's loadouts: their last.
	client.life = "alive"
	step.call()
	bui.next_spawn_loadout = 4
	client.life = "waiting"
	step.call()
	_expect(bui.spawn_loadout == 2, "a pick past the loadouts: the last (%d)" % bui.spawn_loadout)

	# 4. Out of the battle: a pick left over dropped.
	client.life = "alive"
	step.call()
	bui.next_spawn_loadout = 1
	client.fighter = false
	step.call()
	_expect(bui.next_spawn_loadout == -1, "out of the battle, the pick dropped (%d)" % bui.next_spawn_loadout)

	bui.free()
	layer.free()
	world_root.free()
	if _failures == 0:
		print("city_spawn_loadout_test: ok")
	quit(1 if _failures > 0 else 0)
