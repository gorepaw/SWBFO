# Bug report 352: Talus's mist (the Imperial Outpost's sky and yard) was flat
# grey squares, its 2.5 m motes drawn without a texture. Checks that every
# planet's weather draws any mote big enough to see as a shape (0.5 m or more)
# across with a texture, and that the soft puff the mist uses fades to nothing at
# its rim and corners: godot --headless --path game --script res://tests/weather_motes_test.gd
extends SceneTree

const Weather = preload("res://rendering/weather.gd")

var _failures := 0


func _initialize() -> void:
	var puff := Weather.puff_image()
	var n := puff.get_width()
	_check(puff.get_pixel(n / 2, n / 2).a > 0.9, "the puff is solid in the middle")
	var rim := 0.0
	for i in n:
		rim = maxf(rim, maxf(maxf(puff.get_pixel(i, 0).a, puff.get_pixel(i, n - 1).a),
				maxf(puff.get_pixel(0, i).a, puff.get_pixel(n - 1, i).a)))
	_check(rim < 0.02, "the puff's edges are clear (most %.3f)" % rim)
	var world := Node3D.new()
	root.add_child(world)
	var planets := 0
	for planet: String in Weather.PROFILES:
		var weather := Weather.new()
		weather.setup(world, planet, Environment.new(), null)
		var particles: Array = weather.get("_particles")
		_check(not particles.is_empty(), "%s has particles" % planet)
		for p: GPUParticles3D in particles:
			var quad := p.draw_pass_1 as QuadMesh
			var material := quad.material as StandardMaterial3D
			if minf(quad.size.x, quad.size.y) >= 0.5:  # (rain streaks are thin)
				_check(material.albedo_texture != null,
						"%s's %.1f m motes have a texture, not bare squares" % [planet, quad.size.x])
		weather.clear()
		planets += 1
	_check(planets >= 10, "checked %d planets' weather" % planets)
	print("weather_motes_test: %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	quit(1 if _failures > 0 else 0)


func _check(ok: bool, what: String) -> void:
	if ok:
		print("ok   ", what)
	else:
		_failures += 1
		print("FAIL ", what)
