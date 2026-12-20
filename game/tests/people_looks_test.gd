# Civilians' fixed colours (game/hubs/people_looks.ini, the Roster Editor's
# Civilians tab): the file read as PeopleLooks reads it, and a fixed colour
# winning over a person's random roll in SwgColors, for the one worn piece
# it names ("<material>/<variable>") or every piece (the variable alone).
#
#   godot --headless --path game --script res://tests/people_looks_test.gd
extends SceneTree

const Looks = preload("res://rendering/people_looks.gd")
const Colors = preload("res://rendering/swg_colors.gd")

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


func _init() -> void:
	var table := Looks.parse("""; notes
[people_look]
Planet = Tatooine
Template = object/mobile/shared_dressed_a.iff
Colors = index_color_skin=3 shirt_s01/index_color_1=12 junk

[people_look]
Template = object/mobile/shared_no_planet.iff
Colors = index_color_skin=1

[crowd]
Template = object/mobile/shared_dressed_a.iff
""")
	_check(table.size() == 1, "one look read (the one without a planet, and the crowd, aren't): %s" % [table])
	var fixed: Dictionary = table.get("tatooine|object/mobile/shared_dressed_a.iff", {})
	_check(fixed == {"index_color_skin": 3, "shirt_s01/index_color_1": 12}, "its colours: %s" % [fixed])
	_check(Looks.fixed("imported_assets/terrain/nowhere", "object/mobile/shared_dressed_a.iff").is_empty(),
			"none fixed for a look the file doesn't name")

	var palette := PackedByteArray()
	for i in 16:
		palette.append_array([i * 10, 0, 0])
	var palettes := {"p": palette}
	var factor := {"variable": "index_color_1", "palette": "p", "index": 0, "shared": false}
	var by_piece := {"shirt_s01/index_color_1": 5}
	_check(Colors._color(factor, "shirt", 7, palettes, by_piece, "shirt_s01") == Color8(50, 0, 0), "the shirt's own fixed colour")
	_check(Colors._color(factor, "pants", 0, palettes, by_piece, "pants_s02") == Color8(0, 0, 0), "the pants keep theirs")
	_check(Colors._color(factor, "pants", 0, palettes, {"index_color_1": 2}, "pants_s02") == Color8(20, 0, 0),
			"the variable alone fixes every piece's")
	var rolled := Colors._color(factor, "pants", 7, palettes, by_piece, "pants_s02")
	_check(rolled == Colors._color(factor, "pants", 7, palettes, {}, "pants_s02"), "an unfixed piece still rolls by the seed")
	print("people_looks_test: ", "FAILED %d" % _failures if _failures else "ok")
	quit(1 if _failures else 0)
