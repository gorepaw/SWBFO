# Checks the inventory button's verb for an item (ItemTooltip.use_label, bug
# report 173): "Teleport" for the Rescue Beacon (its UseLabel), a verb from the
# effect for the rest, and "Use" for anything unclear.
extends SceneTree

const ItemTooltip = preload("res://ui/item_tooltip.gd")


func _initialize() -> void:
	var cases := [
		[{"kind": "supply", "use_label": "Teleport"}, "Teleport"],
		[{"kind": "supply", "heal_amount": 60.0, "meal": true}, "Eat"],
		[{"kind": "supply", "heal_amount": 80.0, "meal": true, "use_label": "Drink"}, "Drink"],
		[{"kind": "supply", "heal_amount": 50.0}, "Heal"],
		[{"kind": "supply", "teaches": "sch_x"}, "Learn"],
		[{"kind": "supply", "teaches": "dye:white"}, "Learn"],
		[{"kind": "supply", "structure_kit": true}, "Place"],
		[{"kind": "supply", "use_label": "Repair"}, "Repair"],
		[{"kind": "supply", "meal": true}, "Use"],
		[{"kind": "supply"}, "Use"],
		[{"kind": "deed"}, "Place"],
		[{"kind": "decor"}, "Place"],
		[{"kind": "vehicle"}, "Call / Put Away"],
		[{}, "Use"],
	]
	for c: Array in cases:
		var got := ItemTooltip.use_label(c[0])
		if got != c[1]:
			push_error("use_label(%s) = %s, expected %s" % [str(c[0]), got, c[1]])
			quit(1)
			return
	print("use_label_test: all passed")
	quit(0)
