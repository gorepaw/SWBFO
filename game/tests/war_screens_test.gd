# A city battle's town closing (docs/CITY_BATTLES.md, The area): a screen of
# the town's still open in the battle's area closes (hub_ui.close_war_screens,
# game_session's _update_city_battle each frame); the server says which was
# closed (GameServer::close_town_services, core/tests/city_battle_town_test).
# 1. No battle, or standing outside its area: nothing closes.
# 2. Inside it: the bank, a War Terminal, a quest giver's offers close at
#    once (terminal_closed once, the mouse freed); the quest log, the
#    inventory and a player's structure screen stay open.
extends SceneTree

const HubUI = preload("res://scenes/hub_ui.gd")
const Bf2Art = preload("res://ui/bf2_art.gd")
const Settings = preload("res://ui/settings.gd")


func _initialize() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var layer := CanvasLayer.new()
	root.add_child(layer)
	var world := Node3D.new()
	root.add_child(world)
	var hub: Node = HubUI.new()
	root.add_child(hub)
	hub.setup(layer, world, art, Settings.new())
	var closed := [0]
	hub.terminal_closed.connect(func() -> void: closed[0] += 1)
	var zone := {"center": Vector3(100, 0, 0), "radius": 50.0}
	var inside := Vector3(110, 0, 10)
	var outside := Vector3(300, 0, 0)

	# 1. No battle; then one, but we're outside it.
	hub._bank_screen.visible = true
	assert(not hub.close_war_screens(inside) and hub._bank_screen.visible)
	hub.war_zone = zone
	assert(not hub.close_war_screens(outside) and hub._bank_screen.visible)

	# 2. Inside: the bank and the War Terminal close together, once.
	hub._terminal_screen.visible = true
	assert(hub.close_war_screens(inside))
	assert(not hub._bank_screen.visible and not hub._terminal_screen.visible)
	assert(closed[0] == 1, "terminal_closed %d" % closed[0])
	assert(not hub.close_war_screens(inside))  # (nothing left of the town's)
	# A quest giver's offers close; the quest log doesn't.
	hub._quest_screen.mode = "offers"
	hub._quest_screen.visible = true
	assert(hub.close_war_screens(inside) and not hub._quest_screen.visible)
	hub._quest_screen.mode = "log"
	hub._quest_screen.visible = true
	assert(not hub.close_war_screens(inside) and hub._quest_screen.visible)
	hub._quest_screen.visible = false
	# The inventory beside a vendor's shop: the shop closes, the inventory
	# stays (and so does the mouse: no terminal_closed).
	var before: int = closed[0]
	hub._vendor_screen.visible = true
	hub._inv_screen.visible = true
	assert(hub.close_war_screens(inside))
	assert(not hub._vendor_screen.visible and hub._inv_screen.visible)
	assert(closed[0] == before)
	hub._inv_screen.visible = false
	# A player's structure screen is theirs, not the town's.
	hub._structure_screen.visible = true
	assert(not hub.close_war_screens(inside) and hub._structure_screen.visible)
	hub._structure_screen.visible = false
	hub.war_zone = {}
	print("war_screens_test: all passed")
	quit(0)
