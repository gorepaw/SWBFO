# The spawn screen's map labels on every map (bug report 78: names of posts
# close together ran into one another): every Battlefront battlefield
# (game/battlefields/) and every town's city battle (game/hubs/, each side's
# staging point and capital ship hangar as the screen adds them), laid out
# as ui/spawn_screen.gd lays them, at 1600x900. Prints each map's names
# overlapping another name, a post or the map's edge, as the screen used to
# put them (all under their posts) and as it does now (clear of the ring
# round a chosen post too, its own included), and exits 1 if any
# still do.
#
#   godot --headless --path game --script res://tools/spawn_map_labels.gd
#   godot --path game --script res://tools/spawn_map_labels.gd -- --shots <dir> [--only <name part>]
#       [--case <case part>]
#
# --shots (needs a window) also saves each map's spawn screen as
# <dir>/<map>.png (a town's: for the side whose staging point and hangar
# crowd it most, or the case named by --case, e.g. "separatists, staging
# 1"); --only keeps the maps whose name contains it.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const SpawnScreen = preload("res://ui/spawn_screen.gd")
const MapLabels = preload("res://ui/map_labels.gd")
const CityBattleHud = preload("res://ui/city_battle_hud.gd")
const SIZE := Vector2i(1600, 900)

var _screen: SpawnScreen
var _shots := ""
var _only := ""
var _case := ""  # a town's shot: its case containing this (e.g. "separatists, staging 1")
var _queue: Array = []  # shots to take: [{name, setup}]
var _wait := 0
var _failed := 0


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	for i in args.size():
		if args[i] == "--shots" and i + 1 < args.size():
			_shots = args[i + 1]
		elif args[i] == "--only" and i + 1 < args.size():
			_only = args[i + 1].to_lower()
		elif args[i] == "--case" and i + 1 < args.size():
			_case = args[i + 1].to_lower()
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		printerr("missing hud art")
		quit(2)
		return
	if _shots != "":
		DisplayServer.window_set_size(SIZE)
		DirAccess.make_dir_recursive_absolute(_shots)
	_screen = SpawnScreen.new(art)
	_screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_screen.size = Vector2(SIZE)
	_screen.u = SIZE.y / Bf2Art.FONT_REFERENCE
	if _shots != "":
		var layer := CanvasLayer.new()
		root.add_child(layer)
		layer.add_child(_screen)
	var maps := _battlefields() + _towns()
	var checked := 0
	for m: Dictionary in maps:
		if _only != "" and not str(m["name"]).to_lower().contains(_only):
			continue
		checked += 1
		var worst := {}
		var worst_before := -1
		var after_total := 0
		var notes := {}
		for setup: Dictionary in m["setups"]:
			var result := _check(setup)
			after_total += (result["after"] as Array).size()
			for k: String in ["leader", "cut", "moved"]:
				notes[k] = maxi(int(notes.get(k, 0)), int(result[k]))
			if _case != "" and str(setup.get("case", "")).to_lower().contains(_case):
				worst_before = 1 << 30
				worst = setup
			elif int(result["before"]) > worst_before:
				worst_before = int(result["before"])
				worst = setup
			for l: Dictionary in result["labels"]:
				if l["cut"]:
					print("    cut short (%s, %s): %s" % [m["name"], setup.get("case", ""), l["text"]])
			for o: Array in result["after"]:
				var labels: Array = result["labels"]
				print("    STILL OVERLAPS (%s): %s / %s" % [setup.get("case", ""), labels[o[0]]["text"],
						labels[o[1]]["text"] if o[1] is int else str(o[1])])
		_failed += 1 if after_total > 0 else 0
		print("%-44s %2d posts, %d case%s: overlaps before %d, now %d; at most %d moved off, %d with a line, %d cut" % [
				m["name"], (worst["posts"] as Array).size(), (m["setups"] as Array).size(),
				"" if (m["setups"] as Array).size() == 1 else "s", worst_before, after_total,
				notes.get("moved", 0), notes.get("leader", 0), notes.get("cut", 0)])
		if _shots != "":
			_queue.append({"name": m["name"], "setup": worst})
	print("%d maps checked, %d with names still overlapping" % [checked, _failed])
	if _shots == "":
		_screen.free()
		quit(1 if _failed > 0 else 0)


func _process(_delta: float) -> bool:
	if _shots == "":
		return false
	if _wait > 0:
		_wait -= 1
		if _wait == 0:
			var shot: Dictionary = _queue.pop_front()
			var file := _shots.path_join(str(shot["name"]).to_lower().replace(" ", "_").replace("'", "") + ".png")
			root.get_viewport().get_texture().get_image().save_png(file)
		return false
	if _queue.is_empty():
		quit(1 if _failed > 0 else 0)
		return true
	_apply(_queue[0]["setup"])
	_screen.queue_redraw()
	_wait = 3
	return false


func _apply(setup: Dictionary) -> void:
	_screen.title = setup["title"]
	_screen.side = setup["side"]
	_screen.loadouts = []
	_screen.posts = setup["posts"]
	_screen.post = int(setup.get("post", -1))
	_screen.minimap = setup.get("minimap", {})


# A setup's labels as the screen lays them now, and how many overlapped as
# it laid them before (each under its post).
func _check(setup: Dictionary) -> Dictionary:
	_apply(setup)
	var layout := _screen.map_layout(_screen.map_box())
	var anchors: Array = layout["anchors"]
	var labels: Array = layout["labels"]
	var area: Rect2 = layout["area"]
	var r: float = layout["r"]
	var u := _screen.u
	var art: RefCounted = _screen.art
	var naive: Array = []
	for i in anchors.size():
		var name := str((setup["posts"][i] as Dictionary)["name"])
		var w: float = art.text_width("gamefont_tiny", name, u)
		var at: Vector2 = anchors[i]
		naive.append({"text": name, "rect": Rect2(at.x - w * 0.5, at.y + r + 2 * u, w, art.line_height("gamefont_tiny", u))})
	var moved := 0
	var leader := 0
	var cut := 0
	for i in labels.size():
		var l: Dictionary = labels[i]
		var at: Vector2 = anchors[i]
		moved += 1 if not is_equal_approx((l["rect"] as Rect2).get_center().x, at.x) \
				or not is_equal_approx((l["rect"] as Rect2).position.y, at.y + r * MapLabels.HALO + 2 * u) else 0
		leader += 1 if l["leader"] else 0
		cut += 1 if l["cut"] else 0
	return {"before": MapLabels.overlaps(naive, anchors, r, area).size(),
			"after": MapLabels.overlaps(labels, anchors, r, area), "labels": labels,
			"moved": moved, "leader": leader, "cut": cut}


# Each battlefield: its posts by their shown names, on its map picture.
func _battlefields() -> Array:
	var out: Array = []
	var dir := "res://battlefields"
	for file in DirAccess.get_files_at(dir):
		if not file.ends_with(".ini"):
			continue
		var client: Object = ClassDB.instantiate(&"SwbfoClient")
		if client.set_battlefield(ProjectSettings.globalize_path(dir.path_join(file))) != OK:
			printerr("can't load ", file)
			_failed += 1
			continue
		var field: Dictionary = client.get_battlefield()
		var posts: Array = []
		var colors := [Color(0.3, 0.6, 1.0), Color(1.0, 0.3, 0.25), Color(0.85, 0.85, 0.85)]
		for p: Dictionary in field.get("posts", []):
			var at: Vector3 = p["position"]
			posts.append({"name": str(p.get("label", p["name"])), "position": Vector2(at.x, at.z),
					"color": colors[posts.size() % 3], "ours": true, "aboard": bool(p.get("aboard", false))})
		var edges: Array = field.get("minimap", [])
		if edges.is_empty() or (float(edges[0]) == 0 and float(edges[2]) == 0):
			edges = [field["min_x"], field["min_z"], field["max_x"], field["max_z"]]
		var minimap := {"left_x": edges[0], "top_z": edges[1], "right_x": edges[2], "bottom_z": edges[3]}
		var texture := _minimap_texture(dir.path_join(file))
		if texture != null:
			minimap["texture"] = texture
		elif _shots != "":
			minimap["texture"] = ImageTexture.create_from_image(Image.create(4, 4, false, Image.FORMAT_RGB8))
		var setup := {"title": str(field["name"]), "posts": posts, "post": 0, "minimap": minimap,
				"side": {"name": "Republic", "icon": "rep_icon", "color": colors[0]}, "case": file}
		out.append({"name": file.get_basename(), "setups": [setup]})
	return out


# A battlefield's map picture: its Map's bake's "minimap" (only for shots).
func _minimap_texture(battlefield: String) -> Texture2D:
	if _shots == "":
		return null
	for line in FileAccess.get_file_as_string(battlefield).split("\n"):
		var parts := line.strip_edges().split("=", false, 1)
		if parts.size() == 2 and parts[0].strip_edges() == "Map":
			var map := battlefield.get_base_dir().path_join(parts[1].strip_edges()).simplify_path()
			var bake := map.get_base_dir().path_join(map.get_base_dir().get_file())
			var meta: Variant = JSON.parse_string(FileAccess.get_file_as_string(bake + ".json"))
			if meta is Dictionary and (meta as Dictionary).has("minimap"):
				var image := Image.load_from_file(ProjectSettings.globalize_path(
						map.get_base_dir().path_join(str(meta["minimap"]))))
				if image != null:
					return ImageTexture.create_from_image(image)
	return null


# Each town's city battle, for every side and every staging point a turn may
# hand it: the battle's posts, then the side's staging point and its capital
# ship's hangar (every town given one, the most crowded case), as
# battle_ui.gd's _fill_city_spawn_screen puts them.
func _towns() -> Array:
	var out: Array = []
	var dir := "res://hubs"
	for file in DirAccess.get_files_at(dir):
		if not file.ends_with(".ini"):
			continue
		var name := ""
		var center := Vector2.INF
		var posts: Array = []
		var staging: Array = []
		for raw in FileAccess.get_file_as_string(dir.path_join(file)).split("\n"):
			var line := raw.strip_edges()
			if line.begins_with("[") and line != "[hub]" and line != "[town]" and name != "":
				break  # (past its own section)
			var parts := line.split("=", false, 1)
			if parts.size() != 2:
				continue
			var key := parts[0].strip_edges()
			var value := parts[1].strip_edges().split(" ", false)
			if key == "Name" and name == "":
				name = parts[1].strip_edges()
			elif (key == "Center" or key == "Spawn") and center == Vector2.INF and value.size() >= 2:
				center = Vector2(-float(value[0]), float(value[1]))  # (Galaxies x is the game's -x)
			elif key == "BattlePost" and value.size() >= 3:
				posts.append({"name": " ".join(value.slice(2)), "position": Vector2(-float(value[0]), float(value[1]))})
			elif key == "BattleStaging" and value.size() >= 2:
				staging.append(Vector2(-float(value[0]), float(value[1])))
		if posts.is_empty() or staging.size() < 4 or center == Vector2.INF:
			continue
		var setups: Array = []
		for side in 4:
			for k in staging.size():
				var list: Array = []
				for i in posts.size():
					var owner := i % 4
					list.append({"name": posts[i]["name"], "position": posts[i]["position"],
							"color": CityBattleHud.side_color(owner, side), "ours": owner == side})
				list.append({"name": "Staging point", "position": staging[k],
						"color": CityBattleHud.side_color(side, side), "ours": true})
				list.append({"name": "%s hangar" % CityBattleHud.SHIPS[side], "aboard": true,
						"position": center + ((staging[k] as Vector2) - center) * 1.2,
						"color": CityBattleHud.side_color(side, side), "ours": true})
				setups.append({"title": name, "posts": list, "post": list.size() - 1, "minimap": {},
						"side": {"name": CityBattleHud.side_name(side), "icon": ["all_icon", "imp_icon", "rep_icon", "cis_icon"][side],
								"color": CityBattleHud.side_color(side, side)},
						"case": "%s, staging %d" % [CityBattleHud.side_name(side), k + 1]})
		out.append({"name": "city battle %s (%s)" % [name, file.get_basename()], "setups": setups})
	return out
