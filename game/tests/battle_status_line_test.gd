# Bug report 207 ("Follow the "Battle for Mos Espa" text with current scores
# in faction colors. when inbetween battles but battle soon text is there,
# include a countdown timer. in both cases make sure its centered beneath the
# minimap"): the city battle's line under the minimap (CityBattleHud's
# status_lines, drawn by HubHud).
# 1. Live and far off: "Battle for Mos Espa" followed by the four sides'
#    scores (reinforcements, rounded up), each in its side's color (the
#    Empire blue to its own side), a side out "OUT" dimmed.
# 2. Forming (it was "Battle for Mos Espa soon"): "Battle for Mos Espa"
#    followed by the server's countdown (time_left), "begins in 0:43"; near
#    the battle no line (the panel has it), nor once it's over.
# 3. At 1920x1080, 1600x900, 1366x768, 1280x720, 1280x1024, 1024x768,
#    2560x1080 and 3440x1440, for the live line, the forming one and a long spectating one:
#    every row centred on the minimap's centre (Battlefront's player1map
#    Position, checked against the HUD's layout), under the minimap, on the
#    screen, clear of the effects' column at the minimap's left and above
#    the quest tracker; the rows together say the line's text and pieces in
#    order, in their colors, the scores or the clock on a row of their own
#    under the text (the block the same shape forming and live).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const HubHud = preload("res://ui/hub_hud.gd")
const CityBattleHud = preload("res://ui/city_battle_hud.gd")
const AbilityBar = preload("res://ui/ability_bar.gd")
const SIZES := [Vector2(1920, 1080), Vector2(1600, 900), Vector2(1366, 768), Vector2(1280, 720), Vector2(1280, 1024), Vector2(1024, 768),
		Vector2(2560, 1080), Vector2(3440, 1440)]
const MAP_RADIUS := 0.125 * 0.82  # Bf2Hud.MAP_RADIUS by player1map's Scale: of the screen's height


class FakeClient:
	extends RefCounted
	var battle := {}
	var status := {"pvp_side": -1, "pvp_kind": 0, "unflag_in": 0, "battle_flag_in": 0, "pick_in": -1.0}
	func get_city_battle() -> Dictionary: return battle
	func get_player_status() -> Dictionary: return status
	func get_match() -> Dictionary: return {}
	func is_spawned() -> bool: return true
	func get_presented() -> Dictionary: return {"life": "alive"}


func _fail(msg: String) -> void:
	push_error("battle_status_line_test: " + msg)
	quit(1)


func _battle(phase: String) -> Dictionary:
	return {"town": "Mos Espa", "center": Vector3.ZERO, "area_radius": 150.0, "phase": phase, "time_left": 42.3,
			"elapsed": 125.0, "tickets": [150.0, 132.4, 0.0, 88.0], "fighters": [3, 5, 0, 2],
			"staging": [Vector3.ZERO, Vector3.ZERO, Vector3.ZERO, Vector3.ZERO], "winner": -1, "posts": []}


func _same(a: Color, b: Color) -> bool:
	return a.is_equal_approx(b)


func _initialize() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var city := CityBattleHud.new(art)
	root.add_child(city)
	var client := FakeClient.new()
	var far := Vector3(3000, 0, 0)

	# 1. Live, far off: the scores in the sides' colors.
	client.battle = _battle("live")
	city.update(client, far)
	var lines: Array = city.status_lines()
	if lines.size() != 1 or str(lines[0]["text"]) != "Battle for Mos Espa":
		return _fail("live line: %s" % [lines])
	var after: Array = lines[0].get("after", [])
	var want := [["150", CityBattleHud.SIDE_COLORS[0]], ["133", CityBattleHud.SIDE_COLORS[1]], ["OUT", city.DIM],
			["88", CityBattleHud.SIDE_COLORS[3]]]
	if after.size() != 4:
		return _fail("live scores: %s" % [after])
	for i in 4:
		if str(after[i][0]) != want[i][0] or not _same(after[i][1], want[i][1]):
			return _fail("live score %d: %s, wanted %s" % [i, after[i], want[i]])
	client.status["pvp_side"] = 1  # (flagged Empire: its own blue)
	city.update(client, far)
	if not _same(city.status_lines()[0]["after"][1][1], CityBattleHud.EMPIRE_TO_ITS_OWN):
		return _fail("the Empire's score to its own side isn't its blue")
	client.status["pvp_side"] = -1
	city.update(client, far)
	var live_lines: Array = city.status_lines()

	# 2. Forming: the countdown; near, no line.
	client.battle = _battle("forming")
	city.update(client, far)
	lines = city.status_lines()
	if lines.size() != 1 or str(lines[0]["text"]) != "Battle for Mos Espa" \
			or str(lines[0]["after"][0][0]) != "begins in 0:43" or not _same(lines[0]["after"][0][1], city.TEXT):
		return _fail("forming line: %s" % [lines])
	client.battle["time_left"] = 125.0
	city.update(client, far)
	if str(city.status_lines()[0]["after"][0][0]) != "begins in 2:05":
		return _fail("forming countdown at 125 s: %s" % [city.status_lines()])
	client.battle["time_left"] = 42.3
	city.update(client, far)
	var forming_lines: Array = city.status_lines()
	city.update(client, Vector3(10, 0, 0))
	if not city.status_lines().is_empty():
		return _fail("a line near the battle: %s" % [city.status_lines()])
	client.battle["phase"] = "ended"
	city.update(client, far)
	if not city.status_lines().is_empty():
		return _fail("a line for an ended battle")

	# The minimap's centre: the HUD layout's player1map, a top-level element.
	var data: Dictionary = art.get_meta("data")
	var map_x := -1.0
	var map_y := -1.0
	for node: Dictionary in data["layouts"]["1playerhud"]:
		if str(node.get("text", "")) == "player1map":
			for child: Dictionary in node.get("children", []):
				if str(child.get("keyword", "")) == "Position":
					map_x = float(child["values"][0])
					map_y = float(child["values"][1])
	if absf(map_x - HubHud.MAP_CENTER_X) > 1e-4:
		return _fail("HubHud.MAP_CENTER_X %f isn't the layout's %f" % [HubHud.MAP_CENTER_X, map_x])
	if absf(HubHud.EFFECTS_RIGHT_X - AbilityBar.MAP_CENTER_X) > 1e-6 or absf(HubHud.EFFECTS_EDGE - AbilityBar.MAP_EDGE) > 1e-6:
		return _fail("HubHud's effects column isn't AbilityBar's")

	# 3. Centred under the minimap at every size.
	var hud := HubHud.new(art)
	root.add_child(hud)
	hud.set_anchors_preset(Control.PRESET_TOP_LEFT)
	hud.tracker = {"title": "Destroy: Valarian Compound Thugs", "step": "Break up the camp: kill Valarian Syndicate",
			"progress": "4/23", "distance": "6.4 km", "log_key": "L"}
	var spectating := [{"text": "SPECTATING: Separatists had no reinforcements left for you", "color": Color(1.0, 0.45, 0.35)}]
	var cases := {"live": live_lines, "forming": forming_lines, "spectating": spectating}
	var checked := 0
	var row_counts := {}
	for s: Vector2 in SIZES:
		hud.size = s
		for tag: String in cases:
			var where := "%dx%d %s" % [int(s.x), int(s.y), tag]
			hud.status_lines = cases[tag]
			hud.queue_redraw()
			await process_frame
			await process_frame
			var u: float = hud.u
			var lay: Dictionary = hud.status_layout()
			var rows: Array = lay["rows"]
			if rows.is_empty():
				return _fail("no rows at %s" % where)
			var centre := s.x * map_x
			var effects_right := s.x * AbilityBar.MAP_CENTER_X - s.y * AbilityBar.MAP_EDGE
			var map_bottom := s.y * (map_y + MAP_RADIUS)
			var tracker: Rect2 = hud._tracker_parts()["box"]
			var said: Array = []
			var y := -INF
			for row: Dictionary in rows:
				var r: Rect2 = row["rect"]
				if absf(r.get_center().x - centre) > 0.5:
					return _fail("not centred on the minimap at %s: %s, centre %f" % [where, r, centre])
				if r.end.x > s.x - 4.0 * u or r.position.x < effects_right + 2.0 * u:
					return _fail("past the screen or into the effects at %s: %s (effects end %f)" % [where, r, effects_right])
				if r.position.y < map_bottom or r.position.y < y:
					return _fail("over the minimap or out of order at %s: %s (map ends %f)" % [where, r, map_bottom])
				if r.end.y > tracker.position.y:
					return _fail("meets the tracker at %s: %s, %s" % [where, r, tracker])
				y = r.end.y
				said.append_array(row["pieces"])
			# The rows say the line: its words in its color, then its pieces in theirs.
			var line: Dictionary = (cases[tag] as Array)[0]
			var words := PackedStringArray()
			var k := 0
			while k < said.size() and _same(said[k][1], line["color"]) and k < said.size() - (line.get("after", []) as Array).size():
				words.append(str(said[k][0]))
				k += 1
			if " ".join(words) != str(line["text"]):
				return _fail("the text reads %s at %s" % [" ".join(words), where])
			var rest: Array = said.slice(k)
			var pieces: Array = line.get("after", [])
			if rest.size() != pieces.size():
				return _fail("pieces %s at %s, wanted %s" % [rest, where, pieces])
			for i in pieces.size():
				if str(rest[i][0]) != str(pieces[i][0]) or not _same(rest[i][1], pieces[i][1]):
					return _fail("piece %d is %s at %s, wanted %s" % [i, rest[i], where, pieces[i]])
			# The scores or the clock on a row of their own, under the text.
			if not pieces.is_empty() and (rows[rows.size() - 1]["pieces"] as Array).size() != pieces.size():
				return _fail("the pieces share a row with the text at %s: %s" % [where, rows])
			row_counts[tag] = rows.size()
			checked += 1
		if row_counts["live"] != row_counts["forming"]:
			return _fail("the block changes shape from forming to live at %dx%d: %s" % [int(s.x), int(s.y), row_counts])
	print("battle_status_line_test: all passed (%d layouts)" % checked)
	quit(0)
