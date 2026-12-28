# A faction quartermaster row's price text (game/ui/quartermaster_screen.gd):
# a faction chassis costs Faction Points AND credits; the row says each as its
# own segment ("Req: Friendly  |  3,000 FP  |  100,000 Cr"), never joined by a
# "+" (admin report 289).
extends SceneTree

const QuartermasterScreen = preload("res://ui/quartermaster_screen.gd")

var _failed := false


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failed = true
		print("FAIL ", what)


func _init() -> void:
	var info := QuartermasterScreen._row_info("Chassis", "Friendly", 3000, 100000)
	_check(info == "Chassis  |  Req: Friendly  |  3,000 FP  |  100,000 Cr", "both prices: %s" % info)
	_check(not info.contains("+"), "no plus in %s" % info)
	var fp_only := QuartermasterScreen._row_info("Pistol", "Neutral", 500, 0)
	_check(fp_only == "Pistol  |  Req: Neutral", "FP-only row (the button has its price): %s" % fp_only)
	_check(QuartermasterScreen._row_info("Blueprint", "Honored", 0, 2000000).ends_with("|  2,000,000 Cr"),
			"credits only, with separators")

	# Only what the buyer is short of is unmet (red); the kind never is (report 290).
	var unmet := func(segs: Array) -> Array:
		return segs.filter(func(g: Array) -> bool: return bool(g[1])).map(func(g: Array) -> String: return str(g[0]))
	_check(unmet.call(QuartermasterScreen._row_segments("Chassis", "Exalted", 3000, 100000, false, true, true)) == ["Req: Exalted"],
			"standing short: only Req is unmet")
	_check(unmet.call(QuartermasterScreen._row_segments("Chassis", "Friendly", 3000, 100000, true, true, false)) == ["100,000 Cr"],
			"credits short: only the credits are unmet")
	_check(unmet.call(QuartermasterScreen._row_segments("Chassis", "Friendly", 3000, 100000, true, false, true)) == ["3,000 FP"],
			"points short: only the points are unmet")
	_check(unmet.call(QuartermasterScreen._row_segments("Chassis", "Exalted", 3000, 100000, false, false, false)).size() == 3,
			"all short: Req, FP and Cr, never the kind")
	_check(unmet.call(QuartermasterScreen._row_segments("Chassis", "Friendly", 3000, 100000)).is_empty(), "all met: nothing red")
	_check(not QuartermasterScreen._row_segments("Chassis", "Exalted", 3000, 100000, false, false, false)[0][1], "the kind isn't red")

	# A ware built from a faction chassis def carries both prices.
	var qm := QuartermasterScreen.new(null)
	qm.faction = "separatists"
	qm.catalog = [{"id": "ship_vulture_droid_chassis", "name": "Vulture Droid Chassis", "kind": "ship_chassis",
			"faction": "separatists", "cost_fp": 3000, "cost_credits": 100000, "required_rep": 1000, "required_rank": "Friendly"}]
	qm._build_wares()
	_check(qm._wares.size() == 1, "the chassis is on sale: %d" % qm._wares.size())
	if qm._wares.size() == 1:
		var w: Dictionary = qm._wares[0]
		_check(bool(w["_fp"]) and int(w["_cost"]) == 3000 and int(w["_cr"]) == 100000, "prices: %s" % str(w))
		var row := QuartermasterScreen._row_info("Chassis", str(w["_rank"]), int(w["_cost"]), int(w["_cr"]))
		_check(row.ends_with("Req: Friendly  |  3,000 FP  |  100,000 Cr"), row)
	qm.free()

	# A faction quartermaster's own ware (Quartermaster = yes: a war faction's
	# Sabacc emblem) is on sale for credits alone, its blueprints for points
	# (the owner, 2026-12-28); another side's ware isn't.
	var qm2 := QuartermasterScreen.new(null)
	qm2.faction = "empire"
	qm2.catalog = [
		{"id": "emblem_empire", "name": "Imperial Emblem", "kind": "sabacc_emblem", "faction": "empire",
			"cost_fp": 0, "cost_credits": 20000, "quartermaster_ware": true, "required_rep": 3000, "required_rank": "Friendly"},
		{"id": "emblem_rebellion", "name": "Rebel Alliance Emblem", "kind": "sabacc_emblem", "faction": "rebellion",
			"cost_fp": 0, "cost_credits": 20000, "quartermaster_ware": true, "required_rep": 3000, "required_rank": "Friendly"},
		{"id": "wp_carbine_dh17", "name": "DH-17", "kind": "weapon", "faction": "empire", "cost_fp": 0, "cost_credits": 900},
		{"id": "bp_armor_stormtrooper", "name": "Blueprint: Stormtrooper Armor", "kind": "supply", "faction": "empire",
			"cost_fp": 1500, "cost_credits": 0, "required_rep": 9000, "required_rank": "Honored"}]
	qm2._build_wares()
	var by_id := {}
	for w2: Dictionary in qm2._wares:
		by_id[str(w2["id"])] = w2
	_check(by_id.size() == 2 and by_id.has("emblem_empire") and by_id.has("bp_armor_stormtrooper"),
			"the Empire's emblem and blueprint, not the Rebels' emblem nor a vendor's carbine: %s" % str(by_id.keys()))
	if by_id.has("emblem_empire"):
		var e: Dictionary = by_id["emblem_empire"]
		_check(not bool(e["_fp"]) and int(e["_cost"]) == 20000 and int(e["_cr"]) == 0, "emblem for credits: %s" % str(e))
	if by_id.has("bp_armor_stormtrooper"):
		var b: Dictionary = by_id["bp_armor_stormtrooper"]
		_check(bool(b["_fp"]) and int(b["_cost"]) == 1500, "blueprint for points: %s" % str(b))
	qm2.free()
	quit(1 if _failed else 0)
