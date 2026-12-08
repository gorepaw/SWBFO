extends SceneTree

# A missile Battlefront gives no model (the tri-fighter's, its starfighters'
# stingers) is drawn as its trail alone, not as a stand-in laser bolt; one
# with no trail that loads still shows the bolt, so it's never unseen. Run:
#   godot --headless --path game --script res://tests/missile_look_test.gd

const Effects = preload("res://rendering/bf2_effects.gd")

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	_run()
	return true


func _run() -> void:
	var world := Node3D.new()
	root.add_child(world)
	var effects := Effects.new(world, "res://imported_assets/effects")

	# The tri-fighter's missile: no model, Battlefront's spa1_sfx_lasertrail.
	var tri := effects.make_projectile({"kind": "missile", "model": "", "trail_effect": "spa1_sfx_lasertrail"})
	_check(tri.get_node_or_null("Core") == null and tri.get_node_or_null("Glow") == null,
			"a modelless missile draws no bolt")
	var trail := effects.attach_trail(tri, "spa1_sfx_lasertrail")
	_check(trail != null, "its trail hangs from it")
	effects.place_projectile(tri, Vector3(0, 10, 0), Vector3(0, 0, -300), 0.016)
	_check((-tri.global_basis.z).dot(Vector3(0, 0, -1)) > 0.99, "it turns along its flight")

	# No model and no trail that loads: the bolt stands in.
	var bare := effects.make_projectile({"kind": "missile", "model": "", "trail_effect": "no_such_trail"})
	_check(bare.get_node_or_null("Core") != null, "a missile with nothing else to show is a bolt")

	# A bolt is still a bolt.
	var bolt := effects.make_projectile({"kind": "bolt", "texture": "com_sfx_laser_orange"})
	_check(bolt.get_node_or_null("Core") != null, "a bolt is drawn as a bolt")

	print("missile_look_test: ", "ok" if _failures == 0 else "%d failed" % _failures)
	quit(0 if _failures == 0 else 1)
