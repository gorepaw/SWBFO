# Checks for the spawn screen's map labels (bug report 78: names of posts
# close together ran into one another; game/ui/map_labels.gd, laid out by
# game/ui/spawn_screen.gd):
# 1. The report's screen: Mos Eisley's city battle as the Separatists, their
#    staging point and the Providence's hangar beside the West post. No name
#    covers another, a post or the map's edge; each is shown without the
#    town's name before it, in full, and nearer its own post than any other
#    unless a line runs back to it.
# 2. Posts spread out: every name under its post, as Battlefront put them.
# 3. Six posts in a tight cluster: still nothing covered.
# 4. Choosing another post moves no name.
# Every map's at once: game/tools/spawn_map_labels.gd.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const SpawnScreen = preload("res://ui/spawn_screen.gd")
const MapLabels = preload("res://ui/map_labels.gd")

var _failures := 0


func _expect(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _initialize() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var screen := SpawnScreen.new(art)
	screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	screen.size = Vector2(1600, 900)
	screen.u = 900 / Bf2Art.FONT_REFERENCE

	# 1. The report's screen (Galaxies x is the game's -x).
	screen.title = "Mos Eisley"
	var center := Vector2(-3500, -4800)
	var staging := Vector2(-3070, -4800)
	var posts: Array = []
	for p: Array in [[3220, -4800, "Mos Eisley West"], [3500, -4520, "Mos Eisley North"], [3780, -4796, "Mos Eisley East"],
			[3500, -5080, "Mos Eisley South"], [3005, -4301, "Mos Eisley North-West Outskirts"],
			[3005, -5295, "Mos Eisley South-West Outskirts"], [3018, -4588, "Mos Eisley West 2"],
			[3318.5, -4315.9, "Mos Eisley North 2"]]:
		posts.append({"name": p[2], "position": Vector2(-float(p[0]), p[1]), "color": Color.WHITE, "ours": true})
	posts.append({"name": "Staging point", "position": staging, "color": Color.WHITE, "ours": true})
	posts.append({"name": "Providence hangar", "position": center + (staging - center) * 1.2, "aboard": true,
			"color": Color.WHITE, "ours": true})
	screen.posts = posts
	screen.post = posts.size() - 1
	var layout := screen.map_layout(screen.map_box())
	var labels: Array = layout["labels"]
	var anchors: Array = layout["anchors"]
	var r: float = layout["r"]
	_expect(MapLabels.overlaps(labels, anchors, r, layout["area"]).is_empty(),
			"Mos Eisley: no name covers another, a post or the edge (%s)" % [MapLabels.overlaps(labels, anchors, r, layout["area"])])
	_expect(labels[0]["text"] == "West" and labels[4]["text"] == "North-West Outskirts" and labels[8]["text"] == "Staging point"
			and labels[9]["text"] == "Providence hangar", "the town's name left off, nothing cut short")
	for i in labels.size():
		var label: Dictionary = labels[i]
		if label["leader"]:
			continue
		var rect: Rect2 = label["rect"]
		var mine := _distance(rect, anchors[i])
		for j in anchors.size():
			_expect(j == i or _distance(rect, anchors[j]) >= mine, "%s nearer its own post than %s" % [label["text"], labels[j]["text"]])

	# 4. Another post chosen: the same places.
	screen.post = 0
	var again: Array = screen.map_layout(screen.map_box())["labels"]
	for i in labels.size():
		_expect(again[i]["rect"] == labels[i]["rect"], "%s stays put when another post is chosen" % labels[i]["text"])

	# 2. Spread out: each under its post.
	screen.title = "Somewhere"
	screen.posts = [{"name": "Alpha Post", "position": Vector2(0, 0), "color": Color.WHITE},
			{"name": "Bravo Post", "position": Vector2(400, 0), "color": Color.WHITE},
			{"name": "Charlie Post", "position": Vector2(0, 400), "color": Color.WHITE},
			{"name": "Delta Post", "position": Vector2(400, 400), "color": Color.WHITE}]
	layout = screen.map_layout(screen.map_box())
	for i in 4:
		var rect: Rect2 = layout["labels"][i]["rect"]
		var at: Vector2 = layout["anchors"][i]
		_expect(is_equal_approx(rect.get_center().x, at.x) and rect.position.y > at.y, "%s under its post" % layout["labels"][i]["text"])

	# 3. A tight cluster of six, long names.
	var cluster: Array = []
	for i in 6:
		cluster.append({"name": "Cluster Command Post %d" % (i + 1), "color": Color.WHITE,
				"position": Vector2(1000 + (i % 3) * 100, 1000 + (i / 3) * 100)})
	cluster.append({"name": "Far Away", "position": Vector2(0, 0), "color": Color.WHITE})
	screen.posts = cluster
	layout = screen.map_layout(screen.map_box())
	_expect(MapLabels.overlaps(layout["labels"], layout["anchors"], layout["r"], layout["area"]).is_empty(),
			"a tight cluster: nothing covered")

	screen.free()
	print("map_labels_test: ", "all passed" if _failures == 0 else "%d failed" % _failures)
	quit(1 if _failures > 0 else 0)


func _distance(rect: Rect2, p: Vector2) -> float:
	return p.distance_to(Vector2(clampf(p.x, rect.position.x, rect.end.x), clampf(p.y, rect.position.y, rect.end.y)))
