# Checks which of our vehicles the Mount key would put away before it asks
# (Vehicles.ship_to_put_away, bug report 178): our own ship out alone is
# asked about; a mount or speeder of ours out goes first, so nothing is asked;
# someone else's ship, a wreck, or no ship at all asks nothing.
#
#   <godot> --headless --path game --script res://tests/ship_put_away_test.gd
extends SceneTree

const Vehicles = preload("res://rendering/vehicles.gd")


func _initialize() -> void:
	var vehicles := Vehicles.new()
	vehicles.classes = [{"name": "swg_speeder_bike", "kind": "hover"}, {"name": "all_fly_xwing_sc", "kind": "flyer"}]
	vehicles.derived = {5: 1}  # a summoned ship's derived class, built on the X-wing
	var me := 7
	var ship := {"id": 40, "vehicle": 5, "owner": me, "alive": true}
	var bike := {"id": 41, "vehicle": 0, "owner": me, "alive": true}
	var theirs := {"id": 42, "vehicle": 1, "owner": 9, "alive": true}
	var city := {"id": 43, "vehicle": 1, "owner": 0, "alive": true}
	var wreck := {"id": 44, "vehicle": 5, "owner": me, "alive": false}
	var cases := [
		[[ship], 40, "our ship alone: asked"],
		[[theirs, city, ship], 40, "others' ships beside ours: ours asked about"],
		[[ship, bike], 0, "our speeder out too: it goes, nothing asked"],
		[[bike], 0, "only our speeder: nothing asked"],
		[[theirs, city], 0, "no ship of ours: nothing asked"],
		[[wreck], 0, "our ship's wreck: nothing asked"],
		[[], 0, "nothing out: nothing asked"],
	]
	for c: Array in cases:
		var got := int(vehicles.ship_to_put_away(c[0], me).get("id", 0))
		if got != int(c[1]):
			push_error("ship_to_put_away (%s) = %d, expected %d" % [c[2], got, int(c[1])])
			quit(1)
			return
	if not vehicles.ship_to_put_away([ship], 0).is_empty():
		push_error("ship_to_put_away with no entity of our own asked")
		quit(1)
		return
	print("ship_put_away_test: all passed")
	quit(0)
