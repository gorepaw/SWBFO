# The quest log's Standing tab shows city reputation (bug report 235: it
# had none):
# 1. CityTowns reads the galaxy's 44 towns from game/hubs as core's load_hub
#    does (each hub's own town and its Town files' [town]s; ids their files'
#    stems, positions in game space), and tells the town you stand in.
# 2. Its rows: every town you have any standing with, and the one you stand
#    in even at none, by planet and then town; an unknown town last.
# 3. The tab paints them (each town's name, tier and value / max, and the
#    town you're in marked), every text inside the frame, and scrolls when
#    they run past it: scrolled to the end, the last town shows and the war
#    sides at the top are scrolled away.
#
#   godot --headless --path game --script res://tests/city_reputation_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const CityTowns = preload("res://ui/city_towns.gd")
const QuestScreen = preload("res://ui/quest_screen.gd")

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	# 1. The towns.
	var towns := CityTowns.all()
	_check(towns.size() == 44, "44 towns, not %d" % towns.size())
	var by_id := {}
	for t: Dictionary in towns:
		_check(not by_id.has(t["id"]), "town id %s twice" % t["id"])
		by_id[t["id"]] = t
	var eisley: Dictionary = by_id.get("mos_eisley", {})
	_check(eisley.get("name") == "Mos Eisley" and eisley.get("planet") == "Tatooine" and eisley.get("bake") == "tatooine",
			"Mos Eisley: %s" % [eisley])
	_check(eisley.get("center") == Vector2(-3500, -4800) and is_equal_approx(float(eisley.get("radius", 0)), 700.0),
			"Mos Eisley's middle is its Spawn, in game space: %s" % [eisley])
	var anchorhead: Dictionary = by_id.get("anchorhead", {})
	_check(anchorhead.get("name") == "Anchorhead" and anchorhead.get("center") == Vector2(-75.2, -5351.5),
			"Anchorhead's [town]: %s" % [anchorhead])
	_check(str(by_id.get("yavin4_labor_outpost", {}).get("planet", "")) == "Yavin 4", "a Yavin 4 town's planet")
	_check(not by_id.has("corellia"), "a dungeon's Town file (no [town]) isn't a town")
	_check(CityTowns.town_here("res://imported_assets/terrain/tatooine", Vector3(-3500, 0, -4800)) == "mos_eisley",
			"standing in Mos Eisley")
	_check(CityTowns.town_here("tatooine", Vector3(-75, 0, -5300)) == "anchorhead", "standing in Anchorhead")
	_check(CityTowns.town_here("tatooine", Vector3.ZERO) == "", "out in the wilds: no town")
	_check(CityTowns.town_here("naboo", Vector3(-3500, 0, -4800)) == "", "Mos Eisley's ground on another planet")
	_check(CityTowns.town_here("", Vector3(-3500, 0, -4800)) == "", "no world: no town")

	# 2. The rows.
	var rep := {"rebellion": 120, "group:jabba": 40, "town:theed": 3200, "town:anchorhead": -150, "town:coronet": 0,
			"town:somewhere_new": 5}
	var rows := CityTowns.rows(rep, "mos_eisley")
	var ids := rows.map(func(r: Dictionary) -> String: return str(r["id"]))
	_check(ids == ["theed", "anchorhead", "mos_eisley", "somewhere_new"],
			"by planet (Naboo, Tatooine) then town, here at none, unknown last, Coronet at 0 left out: %s" % [ids])
	var here_row: Dictionary = rows[ids.find("mos_eisley")] if ids.has("mos_eisley") else {}
	_check(bool(here_row.get("here", false)) and int(here_row.get("value", -1)) == 0, "the town you're in: %s" % [here_row])
	var odd: Dictionary = rows[ids.find("somewhere_new")] if ids.has("somewhere_new") else {}
	_check(odd.get("name") == "Somewhere New" and odd.get("planet") == "", "an unknown town's row: %s" % [odd])
	_check(CityTowns.rows({}, "").is_empty(), "no standing and no town: no rows")

	# 3. The tab.
	var art := Bf2Art.load_from("res://imported_assets/hud")
	_check(art != null, "missing hud art")
	if art == null:
		quit(1)
		return
	var screen := QuestScreen.new(art)
	root.add_child(screen)
	screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	screen.position = Vector2.ZERO
	screen.groups = [
		{"id": "jabba", "name": "Jabba the Hutt", "description": "Tatooine's crimelord and his court at the palace."},
		{"id": "swoop", "name": "Swoop Racers", "description": "Mos Entha's racers, run by Draknus."},
		{"id": "rsf", "name": "Royal Security Forces", "description": "Naboo's security forces."},
		{"id": "corsec", "name": "CorSec", "description": "The Corellian Security Force, Coronet's police."}]
	var many := {}
	for t: Dictionary in towns:
		many["town:" + str(t["id"])] = 42999 if t["id"] == "endor_southeast_panshee_village" else 300
	many["town:anchorhead"] = -2999
	screen.reputation = many
	screen.planet_bake = "res://imported_assets/terrain/tatooine"
	screen.player_position = Vector3(-3500, 0, -4800)
	screen.open_log()
	screen._on_click("tab:standing", Vector2.ZERO)
	for s: Vector2 in [Vector2(1600, 900), Vector2(1024, 768)]:
		screen.size = s
		screen._scroll = 0
		var where := "%dx%d" % [int(s.x), int(s.y)]
		var top := await _paint(screen)
		var box: Rect2 = screen.painted_frames[0] if not screen.painted_frames.is_empty() else Rect2()
		_check(_has(top, "Rebel Alliance") and _has(top, "Jabba the Hutt"), "%s: the top shows the war and the guilds" % where)
		var most := int(screen._standing_most)
		_check(most > 0, "%s: 44 towns scroll" % where)
		# Scrolled step by step to the end, every town shows somewhere.
		var seen := {}
		for step in range(0, mini(most, 400) + 1):
			screen._scroll = step
			var trace := await _paint(screen)
			for e: Dictionary in trace:
				seen[str(e["text"])] = true
			_inside(trace, box, "%s scrolled %d" % [where, step])
			_apart(trace, "%s scrolled %d" % [where, step])
		for t: Dictionary in towns:
			_check(seen.has(str(t["name"])), "%s: %s (%s) never shows" % [where, t["name"], t["id"]])
		_check(seen.keys().any(func(k: String) -> bool: return k.length() > 20 and QuestScreen.CITY_NOTE.begins_with(k)),
				"%s: the city note never shows" % where)
		for text: String in ["City Reputation", "You are here", "Yavin 4", "Tatooine",
				"Unfriendly  -2999 / 0", "Exalted  42999 / 42999", "Neutral  300 / 3000"]:
			_check(seen.has(text), "%s: \"%s\" never shows" % [where, text])
		screen._scroll = 9999
		var bottom := await _paint(screen)
		_check(int(screen._scroll) == most, "%s: the scroll stops at the end (%d, not %d)" % [where, screen._scroll, most])
		_check(not _has(bottom, "Rebel Alliance"), "%s: scrolled, the war sides are scrolled away" % where)
		_check(_has(bottom, "Yavin 4") and _has(bottom, "Labor Outpost"), "%s: the last planet shows at the end" % where)
	print("city_reputation_test: ", "FAILED %d" % _failures if _failures else "ok")
	quit(1 if _failures else 0)


func _paint(screen: Control) -> Array:
	Bf2Art.text_trace = []
	screen.queue_redraw()
	await process_frame
	await process_frame
	var trace: Array = Bf2Art.text_trace
	Bf2Art.text_trace = null
	return trace


func _has(trace: Array, text: String) -> bool:
	return trace.any(func(e: Dictionary) -> bool: return str(e["text"]) == text)


# Every text inside the quest log's frame.
func _inside(trace: Array, box: Rect2, where: String) -> void:
	for e: Dictionary in trace:
		if e["kind"] != "text" or str(e["text"]) == "Quest Log":
			continue
		var r: Rect2 = e["rect"]
		_check(box.grow(1.0).encloses(r), "%s: \"%s\" %s leaves the frame %s" % [where, e["text"], r, box])


# No town's name runs into its "You are here".
func _apart(trace: Array, where: String) -> void:
	var marks := trace.filter(func(e: Dictionary) -> bool: return str(e["text"]) == "You are here")
	for m: Dictionary in marks:
		var mr: Rect2 = m["rect"]
		for e: Dictionary in trace:
			var r: Rect2 = e["rect"]
			if e == m or str(e["text"]) == "You are here":
				continue
			var shared := minf(r.end.y, mr.end.y) - maxf(r.position.y, mr.position.y)
			if shared > 0.5 * minf(r.size.y, mr.size.y) and minf(r.end.x, mr.end.x) - maxf(r.position.x, mr.position.x) > 1.0:
				_check(false, "%s: \"%s\" runs into \"You are here\"" % [where, e["text"]])
