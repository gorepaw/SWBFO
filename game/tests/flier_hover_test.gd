extends SceneTree

# Galaxies' fliers hover (admin report 293: "mynocks are flying greatures but
# these guys are stuck in the ground"). Their exports had no idle, walk or run
# (a mynock's are idl_hover and loc_fly_slow, never found), so they sat in
# their bind pose, sunk in the sand to their wings. swgtool's export_person
# now gives every flier (by Galaxies' own animation table) its hover and fly
# clips. For each flier look: its idle, walk, run, attack and hit hold its
# body up off its feet; its die lies it on the ground; its middle in its idle
# is where core's creature_hover (core/src/wildlife.cpp, MIDDLES here) puts
# its hit volume; and as the client draws it (_update_person), the body the
# reticle names it over and its top are its hovering body's. A creature that
# walks (a womp rat) keeps its body by its feet. Run:
#   godot --headless --path game --script res://tests/flier_hover_test.gd

const GameSession = preload("res://scenes/game_session.gd")

# core's creature_hover table (m: a flier's middle over its feet in its idle).
# Keep in step with it.
const MIDDLES := {
	"mynock": 1.5, "fynock": 1.5, "vynock": 1.5,
	"gackle_bat": 1.6, "bloodfanged_gackle_bat": 1.6, "giant_gackle_bat": 1.6, "borgle": 1.6, "flit": 1.6,
	"capper_spineflap": 1.7, "capper_spineflap_hue": 1.7, "flewt": 1.7,
	"kai_tok": 3.3, "perlek": 3.3, "mantigrue_night_stalker": 3.3,
	"lantern_bird": 3.45, "reptilian_flier": 3.7,
}
const TOLERANCE := 0.15  # m
const LOWEST := 0.5      # m: a hovering clip's body's low over its feet, at least

var _failures := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failures += 1


func _path(look: String) -> String:
	for dir: String in ["res://imported_assets/maps/hot1/hot1_city/people/",
			"res://imported_assets/terrain/yavin4_city/people/", "res://imported_assets/terrain/naboo_city/people/",
			"res://imported_assets/terrain/tatooine_city/people/"]:
		if FileAccess.file_exists(dir + look + ".gltf"):
			return dir + look + ".gltf"
	return ""


func _load(look: String) -> Node3D:
	var path := _path(look)
	if path == "":
		return null
	var document := GLTFDocument.new()
	var gltf := GLTFState.new()
	if document.append_from_file(path, gltf) != OK:
		return null
	return document.generate_scene(gltf) as Node3D


func _state() -> Dictionary:
	return {"actor_kind": 2, "look": 1, "alive": true, "life": "alive", "position": Vector3(0, 5, 0), "yaw": 0.0,
			"velocity": Vector3.ZERO, "pose": 0, "name": "Mynock", "health": 100.0, "max_health": 100.0, "scale": 1.0}


func _initialize() -> void:
	var measure := OS.get_cmdline_user_args().has("--measure")
	for look: String in MIDDLES.keys():
		var model := _load(look)
		if model == null:
			_check(false, "%s exported" % look)
			continue
		root.add_child(model)
		var player := model.find_child("AnimationPlayer", true, false) as AnimationPlayer
		for clip: String in ["idle", "walk", "run", "attack", "hit", "die"]:
			if player == null or not player.has_animation(clip):
				_check(false, "%s's export has its %s" % [look, clip])
				continue
			var box := GameSession._clip_end_box(model, player, clip)
			if clip == "die":
				_check(box.position.y < 0.3, "%s's die lies on the ground (low %.2f m)" % [look, box.position.y])
			elif clip != "hit":
				_check(box.position.y >= LOWEST, "%s's %s hovers (low %.2f m)" % [look, clip, box.position.y])
		var hover := GameSession._hover_box(model, player) if player != null else AABB()
		var middle := hover.get_center().y
		if measure:
			print("MEASURE %s middle %.2f low %.2f high %.2f" % [look, middle, hover.position.y, hover.end.y])
		_check(hover.size != Vector3.ZERO and absf(middle - float(MIDDLES[look])) <= TOLERANCE,
				"%s's middle %.2f m up, as core's creature_hover %.2f" % [look, middle, float(MIDDLES[look])])
		model.queue_free()
	# As the client draws one: its reticle body and top are its hovering body's.
	var session := GameSession.new()  # (kept out of the tree: its own start isn't wanted here)
	session._delta = 1.0 / 60.0
	var mynock := _load("mynock")
	if mynock != null:
		session._people[1] = mynock
		session._people_colors[1] = {}
		session._update_person(7, _state())
		var drawn: Dictionary = session._remotes.get(7, {})
		var body: AABB = drawn.get("body", AABB())
		_check(body.position.y >= LOWEST, "a mynock drawn: the reticle's body hovers (low %.2f m)" % body.position.y)
		_check(float(drawn.get("top", 0.0)) > 1.9, "a mynock drawn: its top %.2f m" % float(drawn.get("top", 0.0)))
	# One that walks keeps its body by its feet.
	var rat := GLTFDocument.new()
	var rat_state := GLTFState.new()
	if rat.append_from_file("res://imported_assets/terrain/tatooine_city/people/womp_rat.gltf", rat_state) == OK:
		var model := rat.generate_scene(rat_state) as Node3D
		root.add_child(model)
		var player := model.find_child("AnimationPlayer", true, false) as AnimationPlayer
		_check(GameSession._hover_box(model, player).size == Vector3.ZERO, "a womp rat walks (no hover)")
	else:
		_check(false, "a womp rat exported")
	print("flier_hover_test: %s" % ("PASS" if _failures == 0 else "%d FAILED" % _failures))
	quit(1 if _failures else 0)
