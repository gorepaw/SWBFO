# Checks for the city battle HUD (game/ui/city_battle_hud.gd) and posts
# (game/rendering/city_battle_posts.gd), against a stand-in client:
# 1. Hidden with no battle and no flag, in a match, and shown flagged or with
#    a battle on.
# 2. The pick: keys 1-4 send ServiceRequest battle_side (30) with the side
#    while it's up; an out side's key is taken but sends nothing; with no
#    pick up, the keys go by.
# 3. The posts: one each in the world, its ring in its owner's color; the
#    town's terminals in the area hidden and shown again when it's over.
# 4. Drawn without errors: near (the panel, standing in a post), far, the pick.
# Pass a path as the first user argument to save a screenshot.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const CityBattleHud = preload("res://ui/city_battle_hud.gd")
const CityBattlePosts = preload("res://rendering/city_battle_posts.gd")
const SwgCity = preload("res://rendering/swg_city.gd")


class FakeClient:
	extends RefCounted
	var battle := {}
	var status := {"pvp_side": -1, "pvp_kind": 0, "unflag_in": 0, "battle_flag_in": 0, "pick_in": -1.0}
	var match_info := {}
	var sent: Array = []
	func get_city_battle() -> Dictionary: return battle
	func get_player_status() -> Dictionary: return status
	func get_match() -> Dictionary: return match_info
	func service(action: int, id: String, amount: int, item: int) -> void: sent.append([action, id, amount, item])
	var presented := {"life": "alive"}
	var spawns: Array = []
	func is_spawned() -> bool: return true
	func get_presented() -> Dictionary: return presented
	func request_spawn(loadout: int, post: int) -> void: spawns.append([loadout, post])


var _hud: CityBattleHud
var _posts: CityBattlePosts
var _client: FakeClient
var _shot := ""
var _frames := 0


func _key(code: Key) -> InputEventKey:
	var e := InputEventKey.new()
	e.physical_keycode = code
	e.pressed = true
	return e


func _battle() -> Dictionary:
	var posts: Array = []
	var names := ["Theed North", "Theed East", "Theed South", "Theed West", "North Outskirts", "East Outskirts",
			"South Outskirts", "West Outskirts"]
	for i in 8:
		var r := 40.0 if i < 4 else 100.0
		var a := TAU * i / 4.0 + (PI / 4.0 if i >= 4 else 0.0)
		posts.append({"name": names[i], "position": Vector3(cos(a) * r, 0, sin(a) * r), "radius": 8.0,
				"owner": i % 4 if i < 3 else -1, "holder": 1 if i == 3 else -1, "charge": 0.6 if i == 3 else 0.0,
				"contested": i == 5})
	return {"town": "Theed", "center": Vector3.ZERO, "area_radius": 150.0, "phase": "live", "time_left": 0.0,
			"elapsed": 125.0, "tickets": [150.0, 132.0, 0.0, 88.0], "fighters": [3, 5, 0, 2],
			"staging": [Vector3.ZERO, Vector3.ZERO, Vector3.ZERO, Vector3.ZERO], "winner": -1, "posts": posts}


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else ""
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var layer := CanvasLayer.new()
	root.add_child(layer)
	_hud = CityBattleHud.new(art)
	layer.add_child(_hud)
	_client = FakeClient.new()

	# 1. Nothing: hidden. Flagged alone: hidden too (the flag is the loadout
	# box's, ui/hub_hud.gd). A battle on: shown; in a match: hidden.
	_hud.update(_client, Vector3.ZERO)
	assert(not _hud.visible)
	_client.status["pvp_side"] = 1
	_client.status["pvp_kind"] = 1
	_client.status["unflag_in"] = 200
	_hud.update(_client, Vector3.ZERO)
	assert(not _hud.visible)
	_client.battle = _battle()
	_hud.update(_client, Vector3(40, 0, 0))
	assert(_hud.visible)
	_client.match_info = {"mode": "conquest"}
	_hud.update(_client, Vector3(40, 0, 0))
	assert(not _hud.visible)
	_client.match_info = {}
	_client.battle = {}

	# 2. The pick.
	_client.battle = _battle()
	_hud.update(_client, Vector3(40, 0, 0))
	assert(_hud.visible and not _hud.picking())
	assert(not _hud.handle_input(_key(KEY_2), _client))  # (no pick up: not ours)
	_client.status["pick_in"] = 7.5
	_hud.update(_client, Vector3(40, 0, 0))
	assert(_hud.picking())
	assert(_hud.handle_input(_key(KEY_2), _client))
	assert(_client.sent.back() == [30, "", 1, 0], "sent: %s" % [_client.sent])
	assert(_hud.handle_input(_key(KEY_KP_4), _client) and _client.sent.back() == [30, "", 3, 0])
	var before := _client.sent.size()
	assert(_hud.handle_input(_key(KEY_3), _client) and _client.sent.size() == before)  # the Republic's out
	assert(not _hud.handle_input(_key(KEY_W), _client))
	assert(CityBattleHud.insignia(0) == "alliance" and CityBattleHud.insignia(3) == "cis")
	assert(CityBattleHud.insignia(-1) == "neutral")


func _process(_delta: float) -> bool:
	_frames += 1
	_hud.update(_client, Vector3(40, 0, 0))
	if _frames == 1:
		# 3. (In the tree now.) The posts, and a terminal in the area and one outside it.
		var inside := Node3D.new()
		inside.add_to_group(SwgCity.TERMINALS_GROUP)
		root.add_child(inside)
		inside.position = Vector3(20, 0, 10)
		var outside := Node3D.new()
		outside.add_to_group(SwgCity.TERMINALS_GROUP)
		root.add_child(outside)
		outside.position = Vector3(400, 0, 0)
		_posts = CityBattlePosts.new()
		root.add_child(_posts)
		_posts.update(_client.battle, 1, 0.1)
		assert(_posts._posts.size() == 8)
		assert(not inside.visible and outside.visible)
		# No ring on the ground: the queued battles' hologram, in the owner's color.
		assert(not _posts._posts[1].has("ring"))
		var holo: Dictionary = _posts._posts[1]["hologram"]
		if not holo.is_empty():  # (no map exported: none)
			var cone: ShaderMaterial = holo["cone_material"]
			var owner := int(_client.battle["posts"][1].get("owner", -1))
			if owner >= 0 and not bool(_client.battle["posts"][1].get("contested", false)):
				assert(Color(cone.get_shader_parameter("color")).is_equal_approx(CityBattleHud.side_color(owner, 1)))
		# The sides' colors: the Empire blue only to its own.
		assert(CityBattleHud.side_color(1, 1) != CityBattleHud.side_color(1, 0))
		assert(CityBattleHud.side_color(1, -1) == CityBattleHud.side_color(1, 2))
		assert(CityBattleHud.side_color(3, 3) == CityBattleHud.side_color(3, 0))
		_posts.update({}, -1, 0.1)
		assert(_posts._posts.is_empty() and inside.visible)
		_posts.update(_client.battle, 1, 0.1)

	if _frames == 2:
		_client.status["pick_in"] = -1.0  # (then the panel alone, standing in a post)
	if _frames == 3:
		_hud.update(_client, Vector3(2000, 0, 0))  # (far: one line)
	if _frames < 5:
		return false
	if _shot != "":
		var image := root.get_viewport().get_texture().get_image()
		image.save_png(_shot)
		print("saved ", _shot)
	print("city_battle_hud_test: all passed")
	quit(0)
	return true
