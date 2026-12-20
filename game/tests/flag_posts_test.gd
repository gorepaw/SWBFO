# Checks for bug reports 101, 103 and 104 (a flag mode's posts and flags):
# 1. Kamino 1-flag's posts (BattleUI.add_posts): each Battlefront's post, its
#    console and hologram; none a beam, ring and name (101). One that is a
#    conquest post under another name (cp22, conquest's cp2) gets that one's;
#    one of the mode's own (CP7) a console of its own where it stands.
# 2. The flag (rendering/battle_flags.gd): Battlefront's model standing at
#    home; carried, its carried model on the carrier's back at
#    com_item_flag's CarriedOffset (104).
# 3. The maps' markers: the flag where it is; where your side scores only
#    while it carries the flag (103).
extends SceneTree

const BattleUI = preload("res://scenes/battle_ui.gd")
const BattleFlags = preload("res://rendering/battle_flags.gd")

var _failures := 0


func _expect(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


var _ran := false


func _process(_delta: float) -> bool:
	# (On the first frame: inside the tree, where nodes have global places.)
	if not _ran:
		_ran = true
		_run()
	return false


func _run() -> void:
	# 1. Kamino 1-flag's posts.
	var world_root := Node3D.new()
	root.add_child(world_root)
	var layer := CanvasLayer.new()
	root.add_child(layer)
	var bui := BattleUI.new()
	root.add_child(bui)
	bui.setup(layer, world_root, null, "res://imported_assets/hud")
	var meta: Variant = JSON.parse_string(FileAccess.get_file_as_string("res://imported_assets/maps/kam1/kam1.json"))
	_expect(meta is Dictionary, "kam1.json exported")
	if meta is Dictionary:
		var map_meta: Dictionary = (meta as Dictionary).duplicate()
		map_meta["dir"] = "imported_assets/maps/kam1"
		map_meta["bake"] = "imported_assets/maps/kam1/kam1"
		var bf := {"name": "Kamino", "mode": "1flag", "teams": [{"name": "Republic"}, {"name": "Separatists"}], "posts": [
			{"name": "cp22", "position": Vector3(108.0, 40.0, 157.0), "console": Vector3(108.0, 52.0, 157.0), "radius": 10.0},
			{"name": "CP7", "position": Vector3(-82.07, 40.0, 224.96), "console": Vector3(-82.07, 69.12, 224.96),
				"radius": 0.0},
			{"name": "cp11", "position": Vector3(-185.47, 40.0, 32.22), "console": Vector3(-185.47, 71.32, 32.22),
				"radius": 10.0},
		]}
		bui.set_world_context("imported_assets/maps/kam1", map_meta, bf)
		bui.add_posts()
		var posts: Array = bui._posts
		_expect(posts.size() == 3, "a post entry each (%d)" % posts.size())
		for i in posts.size():
			_expect(posts[i].has("hologram"), "post %d is a hologram, not a beam and label" % i)
			_expect(not posts[i].has("label"), "post %d has no name over it" % i)
		if posts.size() == 3:
			_expect(posts[0].get("base") == null, "cp22 is conquest's cp2, its console already drawn")
			_expect(posts[1].get("base") is Node3D, "CP7 has a console of its own")
			if posts[1].get("base") is Node3D:
				_expect((posts[1]["base"] as Node3D).position.is_equal_approx(Vector3(-82.07, 69.12, 224.96)),
						"CP7's console stands at its Console")
			var pivot: Node3D = posts[0]["hologram"]["pivot"]
			_expect(Vector2(pivot.position.x, pivot.position.z).distance_to(Vector2(108.6, 157.7)) < 2.0,
					"cp22's hologram over conquest cp2's console")
		bui.clear_posts()
	bui.free()
	layer.free()

	# 2. The flag, standing and carried.
	var flags := BattleFlags.new()
	var battlefield := {"flags": [{"owner": -1, "home": Vector3(-15, 65, 102)}],
			"flag_captures": [{"team": 0, "position": Vector3(-213, 66, 32), "radius": 4.7},
				{"team": 1, "position": Vector3(92.6, 55, 142.5), "radius": 3.3}]}
	flags.build(world_root, battlefield, ["rep", "cis"])
	var entry: Dictionary = flags._flags[0]
	var exported := FileAccess.file_exists(ProjectSettings.globalize_path(
			"res://imported_assets/hud/models/com_icon_neutral_carried_cloth.gltf"))
	if exported:
		_expect(entry["standing"] is Node3D and entry["carried"] is Node3D, "Battlefront's flag models used")
		var carrier := Node3D.new()
		world_root.add_child(carrier)
		carrier.position = Vector3(10, 60, 20)
		carrier.rotation.y = 1.0
		var game := {"flags": [{"position": Vector3(10, 60, 20), "carrier": 7, "home": false}]}
		flags.update(game, 0, 1.0, func(id: int) -> Node3D: return carrier if id == 7 else null)
		var carried: Node3D = entry["carried"]
		_expect(carried.visible and not (entry["root"] as Node3D).visible, "carried: on the back, not standing")
		var want := carrier.global_transform * BattleFlags.CARRIED_OFFSET
		_expect(carried.global_position.is_equal_approx(want), "at CarriedOffset on the carrier")
		# Behind: against the way the carrier faces (the model's +z ahead).
		var ahead := carrier.global_transform.basis.z
		_expect((carried.global_position - carrier.global_position).dot(ahead) < 0, "behind the carrier")
		game = {"flags": [{"position": Vector3(-15, 65, 102), "carrier": 0, "home": true}]}
		flags.update(game, 0, 1.0, func(_id: int) -> Node3D: return null)
		_expect(not carried.visible and (entry["root"] as Node3D).visible, "home: standing")
	else:
		print("(flag models not exported: the drawn flag only)")

	# 3. The maps' markers.
	var game := {"flags": [{"position": Vector3(-15, 65, 102), "carrier": 0, "home": true}]}
	var markers := flags.map_markers(game, 0, battlefield, func(_id: int) -> int: return -1)
	_expect(markers.size() == 1 and str(markers[0]["icon"]) == "flag_icon", "the flag's marker alone")
	_expect(markers.size() == 1 and (markers[0]["position"] as Vector2).is_equal_approx(Vector2(-15, 102)),
			"where the flag is")
	game = {"flags": [{"position": Vector3(0, 65, 90), "carrier": 9, "home": false}]}
	markers = flags.map_markers(game, 0, battlefield, func(id: int) -> int: return 0 if id == 9 else -1)
	_expect(markers.size() == 2, "carried by us: the flag and where we score (%d)" % markers.size())
	if markers.size() == 2:
		_expect((markers[1]["position"] as Vector2).is_equal_approx(Vector2(-213, 32)), "our capture region")
	markers = flags.map_markers(game, 1, battlefield, func(id: int) -> int: return 0 if id == 9 else -1)
	_expect(markers.size() == 1, "carried by them: the flag alone")
	flags.clear()
	world_root.free()

	if _failures == 0:
		print("flag_posts_test: OK")
	quit(1 if _failures > 0 else 0)
