extends SceneTree

# Bug report 214: a blaster's scorch mark shows on the wall as it's drawn,
# not only where the shot stopped. A shot stops at the collision, and on
# Galaxies' towns that isn't quite where the wall is drawn: at the band's
# stage in Mos Eisley the collision of the sloped adobe wall lay up to 6 cm
# inside the drawn wall (a mark laid 1.8 cm off it was hidden in the wall),
# and near the ground a floor's edge wall stood 34 cm out from it (the mark
# hung in the air). Run:
#   godot --headless --path game --script res://tests/scorch_on_drawn_wall_test.gd

const Effects = preload("res://rendering/bf2_effects.gd")

var _failed := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failed += 1
		printerr("FAIL: ", what)


func _process(_delta: float) -> bool:
	_run()
	return true


# Whether `mark` (a scorch mark's node) shows on a surface drawn through
# `surface` facing `n`: a decal reaching it along the normal, or a flat mark
# lying on it (in front of it, within 2 cm).
static func shows_on(mark: Node3D, surface: Vector3, n: Vector3) -> bool:
	if mark is Decal:
		var decal := mark as Decal
		var axis := decal.global_transform.basis.y.normalized()
		if axis.dot(n) < 0.99:
			return false
		var offset := surface - decal.global_position
		var along := offset.dot(axis)
		var across := (offset - axis * along).length()
		return absf(along) <= decal.size.y * 0.5 and across <= minf(decal.size.x, decal.size.z) * 0.5
	var out := (mark.global_position - surface).dot(n)
	return out >= 0.0 and out <= 0.02


func _marks(under: Node) -> Array:
	var out: Array = []
	for node: Node in under.find_children("*", "Node3D", true, false):
		if node.has_meta("scorch"):
			out.append(node)
	return out


func _run() -> void:
	var world := Node3D.new()
	root.add_child(world)
	var effects := Effects.new(world, "res://imported_assets/effects")

	# A wall drawn through the origin facing +z (and one leaning back as Mos
	# Eisley's do); where the shot stopped, `stop` m out from it along its normal.
	var leaning := Vector3(0.0, 0.031, 0.9995).normalized()
	var cases := [
		[Vector3.BACK, 0.0, "the collision on the drawn wall"],
		[Vector3.BACK, -0.06, "the collision 6 cm inside the drawn wall"],
		[leaning, -0.06, "the collision 6 cm inside a leaning drawn wall"],
		[Vector3.BACK, 0.34, "the collision 34 cm in front of the drawn wall"],
	]
	for c: Array in cases:
		var n: Vector3 = c[0]
		var stop := Vector3(3.0, 1.6, 0.0) + n * float(c[1])
		var before := _marks(world).size()
		effects.spawn_scorch(stop, n, 0.28)
		var made := _marks(world)
		_check(made.size() == before + 1, "a mark is made with %s" % c[2])
		if made.size() == before + 1:
			var mark: Node3D = made[made.size() - 1]
			_check(shows_on(mark, Vector3(3.0, 1.6, 0.0), n), "the mark shows on the wall with %s" % c[2])
			_check(not shows_on(mark, stop - n * 0.6, n), "the mark leaves alone what's 60 cm behind, with %s" % c[2])

	# A blast on bumpy ground marks the ground half a metre under and over where it went off.
	var blast_at := Vector3(10.0, 0.0, 10.0)
	effects.spawn_scorch(blast_at, Vector3.UP, 2.8)
	var blasts := _marks(world)
	var blast: Node3D = blasts[blasts.size() - 1]
	_check(shows_on(blast, blast_at + Vector3.DOWN * 0.5, Vector3.UP), "a blast's mark reaches ground 0.5 m under it")
	_check(shows_on(blast, blast_at + Vector3.UP * 0.5, Vector3.UP), "a blast's mark reaches ground 0.5 m over it")
	if blast is Decal:
		_check((blast as Decal).normal_fade > 0.0, "a mark leaves out surfaces facing away (a thin panel's back)")

	# It stays SCORCH_LIFE s, fading out over the last SCORCH_FADE.
	var first: Node3D = _marks(world)[0]
	var full := (first as Decal).modulate.a if first is Decal else 1.0
	effects.update(Effects.SCORCH_LIFE - Effects.SCORCH_FADE - 0.5)
	_check(is_instance_valid(first) and not first.is_queued_for_deletion(), "a mark is still there before it fades")
	effects.update(1.5)
	if first is Decal:
		var alpha := (first as Decal).modulate.a
		_check(alpha > 0.0 and alpha < full, "a mark fades over its last seconds")
	effects.update(Effects.SCORCH_FADE)
	_check(not is_instance_valid(first) or first.is_queued_for_deletion(), "a mark is gone after its life")

	effects.dispose()
	print("scorch_on_drawn_wall_test: ", "ok" if _failed == 0 else "%d failed" % _failed)
	quit(0 if _failed == 0 else 1)
