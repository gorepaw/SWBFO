# The games' overhead symbol: chance cubes (the owner, 2027-01-01: "we need a
# new overhead symbol for the games. the flower is lame"; picked A, chance
# cubes). Checks PlaceSymbols.texture("dice"): made, the same size as the
# others, with a see-through body and bright outline (a hologram's), its pips
# solid, and unlike the star that data terminals keep. Writes the texture to
# user://games_symbol.png for a look.
#   godot --headless --path game --script res://tests/games_symbol_test.gd
extends SceneTree

const PlaceSymbols = preload("res://rendering/place_symbols.gd")

var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


func _initialize() -> void:
	var dice := PlaceSymbols.texture("dice")
	var star := PlaceSymbols.texture("star")
	_check(dice != null, "the dice symbol is made")
	if dice == null:
		quit(1)
		return
	var image := dice.get_image()
	_check(image.get_width() == PlaceSymbols.SIZE and image.get_height() == PlaceSymbols.SIZE, "it's the symbols' size")
	var bright := 0
	var body := 0
	for y in image.get_height():
		for x in image.get_width():
			var a := image.get_pixel(x, y).a
			if a > 0.95:
				bright += 1
			elif a > 0.25 and a < 0.4:
				body += 1
	_check(bright > 600, "it has a bright outline and solid pips (%d px)" % bright)
	_check(body > 1500, "it has a see-through body (%d px)" % body)
	# A pip: the front die's top face (four pips round (36, 43)) is solid in the middle of one.
	_check(image.get_pixel(36, 40).a > 0.9 or image.get_pixel(36, 46).a > 0.9 or image.get_pixel(29, 43).a > 0.9,
			"the front die's top face has solid pips")
	var star_image := star.get_image()
	var differ := 0
	for y in image.get_height():
		for x in image.get_width():
			if absf(image.get_pixel(x, y).a - star_image.get_pixel(x, y).a) > 0.3:
				differ += 1
	_check(differ > 2000, "it isn't the data terminals' star (%d px differ)" % differ)
	image.save_png("user://games_symbol.png")
	print("wrote ", ProjectSettings.globalize_path("user://games_symbol.png"))
	quit(1 if _failed else 0)
