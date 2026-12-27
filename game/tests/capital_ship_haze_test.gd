extends SceneTree

# A capital ship's haze (capital_ships.gd) on all its surfaces (bug report 35:
# its engines and lit systems stood out of the hazed hull): far off, a lit
# surface darkens and glows the fog's color, an unlit one goes toward the
# fog's color, an additive one fades, and a lit one's own glow goes toward
# the fog's; near, each is as it was. Run:
#   godot --headless --path game --script res://tests/capital_ship_haze_test.gd

const CapitalShips = preload("res://rendering/capital_ships.gd")

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		printerr("FAIL: ", what)


func _surface(holder: Node3D, material: StandardMaterial3D) -> void:
	var mesh := MeshInstance3D.new()
	mesh.mesh = BoxMesh.new()
	mesh.mesh.surface_set_material(0, material)
	holder.add_child(mesh)


func _process(_delta: float) -> bool:
	var holder := Node3D.new()
	get_root().add_child(holder)
	var lit := StandardMaterial3D.new()
	lit.albedo_color = Color(0.8, 0.8, 0.8)
	var unlit := StandardMaterial3D.new()
	unlit.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	unlit.albedo_color = Color(0.2, 0.4, 1.0, 0.9)
	var add := StandardMaterial3D.new()
	add.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	add.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	add.albedo_color = Color(1.0, 0.6, 0.2)
	var glowing := StandardMaterial3D.new()
	glowing.emission_enabled = true
	glowing.emission = Color(1.0, 0.0, 0.0)
	glowing.emission_energy_multiplier = 4.0
	for m: StandardMaterial3D in [lit, unlit, add, glowing]:
		_surface(holder, m)
	var ships := CapitalShips.new()
	var materials: Array = ships._hazed_materials(holder)
	_check(materials.size() == 4, "4 materials (%d)" % materials.size())
	ships._ships.append({"box": AABB(Vector3(-10, -10, -10), Vector3(20, 20, 20)), "inverse": Transform3D.IDENTITY,
			"materials": materials, "k": -1.0})
	var environment := Environment.new()
	environment.fog_enabled = true
	environment.fog_light_color = Color(0.9, 0.8, 0.6)
	environment.fog_mode = Environment.FOG_MODE_DEPTH
	environment.fog_depth_begin = 10.0
	environment.fog_depth_end = 100.0
	var by_look := {}
	for entry: Dictionary in materials:
		var m: BaseMaterial3D = entry["material"]
		by_look[str(entry["look"]) + ("" if bool(entry["hazes"]) else "+glow")] = m
	_check(by_look.has("lit") and by_look.has("unlit") and by_look.has("add") and by_look.has("lit+glow"),
			"each look found (%s)" % str(by_look.keys()))
	if by_look.size() == 4:
		# Far: as hazed as it gets.
		ships.update(Vector3(5000, 0, 0), environment)
		var k := CapitalShips.HAZE_MAX
		var fog := environment.fog_light_color
		_check((by_look["lit"] as BaseMaterial3D).albedo_color.is_equal_approx(Color(0.8 * (1.0 - k), 0.8 * (1.0 - k), 0.8 * (1.0 - k))) \
				and (by_look["lit"] as BaseMaterial3D).emission.is_equal_approx(Color(fog.r * k, fog.g * k, fog.b * k)), "a lit surface hazes")
		var u: Color = (by_look["unlit"] as BaseMaterial3D).albedo_color
		var wanted := Color(0.2, 0.4, 1.0).lerp(fog, k)
		_check(Color(u.r, u.g, u.b).is_equal_approx(wanted) and is_equal_approx(u.a, 0.9),
				"an unlit surface goes toward the fog (%s, wanted %s)" % [str(u), str(wanted)])
		_check((by_look["add"] as BaseMaterial3D).albedo_color.is_equal_approx(Color(1.0 * (1.0 - k), 0.6 * (1.0 - k), 0.2 * (1.0 - k))),
				"an additive surface fades")
		var g := by_look["lit+glow"] as BaseMaterial3D
		_check(g.emission.is_equal_approx(Color(1.0, 0.0, 0.0).lerp(fog, k)) \
				and is_equal_approx(g.emission_energy_multiplier, lerpf(4.0, 1.0, k)), "a lit surface's own glow hazes")
		# Near (inside the box): as they were.
		ships.update(Vector3(0, 0, 0), environment)
		u = (by_look["unlit"] as BaseMaterial3D).albedo_color
		_check(u.is_equal_approx(Color(0.2, 0.4, 1.0, 0.9)), "near, an unlit surface is as it was")
		_check(g.emission.is_equal_approx(Color(1.0, 0.0, 0.0)) and is_equal_approx(g.emission_energy_multiplier, 4.0),
				"near, a glow is as it was")
		# A city battle's, from inside its area: far less haze, back to the
		# most past its edge.
		var c := Vector3(5000, 0, 0)
		var inside := CapitalShips.battle_haze_max(Vector3(5100, 300, 0), c, 400.0)
		var past := CapitalShips.battle_haze_max(Vector3(5000, 0, 400.0 + CapitalShips.HAZE_BATTLE_FADE + 1.0), c, 400.0)
		_check(is_equal_approx(inside, CapitalShips.HAZE_MAX_IN_BATTLE) and is_equal_approx(past, CapitalShips.HAZE_MAX),
				"a city battle's haze: %f inside, %f past its edge" % [inside, past])
		# Aboard a ship far outside the area (in its hangar): in range too; once
		# it's gone, not.
		var far := Vector3(5000, 600, 3000)
		var ship := {"at": far + Vector3(200, 0, 0), "gone": false}
		var aboard := CapitalShips.battle_haze_max(far, c, 400.0, [ship])
		ship["gone"] = true
		var gone := CapitalShips.battle_haze_max(far, c, 400.0, [ship])
		_check(is_equal_approx(aboard, CapitalShips.HAZE_MAX_IN_BATTLE) and is_equal_approx(gone, CapitalShips.HAZE_MAX),
				"aboard a ship: %f; its ship gone: %f" % [aboard, gone])
		ships.update(Vector3(5000, 0, 0), environment, inside)
		k = CapitalShips.HAZE_MAX_IN_BATTLE
		_check((by_look["lit"] as BaseMaterial3D).albedo_color.is_equal_approx(Color(0.8 * (1.0 - k), 0.8 * (1.0 - k), 0.8 * (1.0 - k))),
				"in a city battle, a far ship hazes only so much")
		# Galaxies' exponential fog (bug report 300: over Tatooine the ships
		# were flat tan up close, its depth begin and end being Godot's
		# defaults): as hazed as the ground that far off, at most `most`.
		var galaxies := Environment.new()
		galaxies.fog_enabled = true
		galaxies.fog_mode = Environment.FOG_MODE_EXPONENTIAL
		galaxies.fog_density = 0.00016  # Lighting.SWG_HAZE
		var near := CapitalShips.haze_at(500.0, galaxies)
		var mid := CapitalShips.haze_at(2500.0, galaxies)
		var very_far := CapitalShips.haze_at(50000.0, galaxies)
		_check(near < 0.1 and is_equal_approx(mid, 1.0 - exp(-0.4)) and is_equal_approx(very_far, CapitalShips.HAZE_MAX),
				"Galaxies' fog: %f at 500 m, %f at 2.5 km, %f at 50 km" % [near, mid, very_far])
		_check(is_equal_approx(CapitalShips.haze_at(2500.0, galaxies, CapitalShips.HAZE_MAX_IN_BATTLE),
				CapitalShips.HAZE_MAX_IN_BATTLE), "Galaxies' fog: still at most a city battle's")
		# A ship 400 m off: barely hazed (was HAZE_MAX).
		ships.update(Vector3(410, 0, 0), galaxies)
		k = 1.0 - exp(-400.0 * 0.00016)
		_check((by_look["lit"] as BaseMaterial3D).albedo_color.is_equal_approx(Color(0.8 * (1.0 - k), 0.8 * (1.0 - k), 0.8 * (1.0 - k))),
				"under Galaxies' fog, a ship 400 m off is barely hazed (k %f)" % k)
		galaxies.fog_enabled = false
		_check(CapitalShips.haze_at(2500.0, galaxies) == 0.0, "no fog, no haze")
	holder.free()
	if _failures == 0:
		print("capital_ship_haze_test: all passed")
	quit(1 if _failures > 0 else 0)
	return true
