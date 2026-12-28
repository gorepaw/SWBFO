# Checks how a tooltip writes an item's stat changes (ItemTooltip.format_modifier,
# bug report 177): a jewel's stagger resistance is a share, so +0.08 reads
# "+8%", not "+0"; a change that isn't a whole percent keeps a tenth.
# An ammo saving (+0.04) is less ammo used: "Ammo Use: -4%".
extends SceneTree

const ItemTooltip = preload("res://ui/item_tooltip.gd")


func _initialize() -> void:
	var cases := [
		[{"stat_name": "stagger_resist", "add": 0.08, "multiply": 1.0}, "Stagger Resist: +8%"],
		[{"stat_name": "slow_resist", "add": 0.125, "multiply": 1.0}, "Slow Resist: +12.5%"],
		[{"stat_name": "explosion_push_resist", "add": 0.1, "multiply": 1.0}, "Blast Knockback Resist: +10%"],
		[{"stat_name": "mitigation", "add": 0.015, "multiply": 1.0}, "Armor Mitigation: +1.5%"],
		[{"stat_name": "effect_resistance", "add": 0.04, "multiply": 1.0}, "Debuff Resist: +4%"],
		[{"stat_name": "roll_cost", "add": 0.0, "multiply": 0.94}, "Roll Stamina Cost: -6%"],
		[{"stat_name": "ability_cooldown", "add": 0.0, "multiply": 0.98}, "Ability Cooldowns: -2%"],
		[{"stat_name": "ammo_saving", "add": 0.04, "multiply": 1.0}, "Ammo Use: -4%"],
		[{"stat_name": "max_health", "add": 50.0, "multiply": 1.0}, "Max Health: +50"],
		[{"stat_name": "shield_delay", "add": -0.5, "multiply": 1.0}, "Shield Delay: -0.5s"],
	]
	for c: Array in cases:
		var got := ItemTooltip.format_modifier(c[0])
		if got != c[1]:
			push_error("format_modifier(%s) = %s, expected %s" % [str(c[0]), got, c[1]])
			quit(1)
			return
	print("modifier_text_test: all passed")
	quit(0)
