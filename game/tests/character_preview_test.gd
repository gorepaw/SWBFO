# Character Select's 3D preview (ui/character_preview.gd) builds the body a
# saved character's appearance makes, and dresses it as character_looks.gd
# says:
# 1. A human woman saved with a height, sliders, colours and a hair style:
#    her model is made, her hair attached, scaled taller than the same body
#    saved short, standing on the plinth; a Wookiee's stands taller still.
# 2. Never seen in the world and nothing in the database: she's shown in a
#    new character's plain clothes ("starter"), worn on the model.
# 3. Remembered from the world (CharacterLooks.remember, as game_session
#    calls it): that look first ("seen"), for her server or, failing that,
#    any; forgotten when she's deleted.
# 4. The same look again isn't made again; another character replaces her;
#    an empty record leaves the plinth bare. Posing it turns it.
# 5. The carousels' turntable (ui/carousel_stage.gd: the spawn screen, the
#    reward picker) makes bodies the same way: a Wookiee over two metres
#    (it made every species 1.78 m), the saved height slider honoured (it
#    read "blends", which nothing saves, and dropped the sliders).
#
#   godot --headless --path game --script res://tests/character_preview_test.gd
extends SceneTree

const CharacterPreview = preload("res://ui/character_preview.gd")
const CharacterLooks = preload("res://ui/character_looks.gd")
const CarouselStage = preload("res://ui/carousel_stage.gd")

var _failures: PackedStringArray = []


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures.append(what)
		printerr("FAIL: ", what)


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	if not ClassDB.class_exists("SwbfoCharacterStore"):
		printerr("FAIL: SwbfoCharacterStore not registered")
		quit(1)
		return
	var db_path := ProjectSettings.globalize_path("res://character_preview_test_temp.sqlite")
	var looks_path := ProjectSettings.globalize_path("res://character_preview_test_looks.json")
	_remove([db_path, db_path + "-wal", db_path + "-shm", looks_path])
	CharacterLooks.path = looks_path
	var store: SwbfoCharacterStore = ClassDB.instantiate("SwbfoCharacterStore")
	_check(store.open(db_path) == OK, "the store opens")
	var hair := "hum_f_hair_s01"
	var tall_app := JSON.stringify({"height": 1.0, "sliders": {"muscle": 0.9}, "colors": {"index_color_1": 3}, "hair": hair})
	var short_app := JSON.stringify({"height": 0.0, "colors": {"index_color_1": 3}, "hair": hair})
	store.create_character("Mira Tall", "human", "female", tall_app, "Mos Eisley", Vector3.ZERO, 0.0)
	store.create_character("Mira Short", "human", "female", short_app, "Mos Eisley", Vector3.ZERO, 0.0)
	store.create_character("Lowbacca", "wookiee", "male", '{"height":0.5}', "Mos Eisley", Vector3.ZERO, 0.0)
	var by_name := {}
	for rec: Dictionary in store.list_characters():
		by_name[str(rec["name"])] = rec
	_check(by_name.size() == 3, "three characters saved")
	var tall: Dictionary = by_name.get("Mira Tall", {})
	var short: Dictionary = by_name.get("Mira Short", {})
	var wookiee: Dictionary = by_name.get("Lowbacca", {})

	var preview := CharacterPreview.new()
	root.add_child(preview)
	preview.set_active(true)

	# 1 and 2: her body, in starting clothes.
	var look := CharacterLooks.look_for(store, tall)
	_check(str(look.get("source", "")) == "starter", "never seen, nothing stored: starter clothes (got %s)" % look.get("source"))
	_check(str(look.get("worn", "")) != "", "starter clothes name models")
	preview.show_character(tall, look)
	var made: Dictionary = preview.character
	_check(not made.is_empty(), "the preview made a model for a saved appearance")
	if not made.is_empty():
		var model := made["model"] as Node3D
		_check(model.is_inside_tree() and preview.is_ancestor_of(model), "the model stands in the preview's world")
		_check(str(made.get("species", "")) == "human" and str(made.get("gender", "")) == "female", "a human woman")
		var hair_node: Variant = made.get("hair")
		_check(hair_node is Node3D and is_instance_valid(hair_node), "her hair style (%s) attached" % hair)
		var worn_holder: Variant = made.get("worn_holder")
		_check(worn_holder is Node3D and (worn_holder as Node).get_child_count() > 0, "her starting clothes are worn")
		_check(model.position.y > 0.1, "she stands on the plinth, not under it (y %.2f)" % model.position.y)
	var tall_scale := (made["model"] as Node3D).scale.y if not made.is_empty() else 0.0
	var tall_eye := float(made.get("eye_height", 0.0))

	preview.show_character(short, CharacterLooks.look_for(store, short))
	var short_scale := (preview.character["model"] as Node3D).scale.y if not preview.character.is_empty() else 0.0
	_check(short_scale > 0.0 and tall_scale > short_scale * 1.1,
			"the height slider shows: tall %.3f, short %.3f" % [tall_scale, short_scale])
	_check(tall_eye > float(preview.character.get("eye_height", 99.0)), "her eyes are higher saved tall")
	preview.show_character(wookiee, CharacterLooks.look_for(store, wookiee))
	_check(str(preview.character.get("species", "")) == "wookiee" and float(preview.character.get("eye_height", 0.0)) > 2.0,
			"a Wookiee stands over two metres")

	# 3: remembered from the world.
	var vest := "armor/armor_bounty_hunter_vest/armor_bounty_hunter_vest_hum_f.gltf"
	CharacterLooks.remember("203.0.113.5:7777", "Mira Tall", vest, "weapons/bf2/imp_weap_inf_rifle.gltf", "rifle")
	var seen := CharacterLooks.look_for(store, tall, "203.0.113.5:7777")
	_check(str(seen.get("source", "")) == "seen" and str(seen.get("worn", "")) == vest, "her server's look first")
	var elsewhere := CharacterLooks.look_for(store, tall, "198.51.100.1:7777")
	_check(str(elsewhere.get("worn", "")) == vest, "on another server, the latest look anywhere")
	CharacterLooks.remember("203.0.113.5:7777", "Mira Tall", vest, "", "rifle")
	_check(str(CharacterLooks.recall("203.0.113.5:7777", "Mira Tall").get("weapon", "")) != "",
			"a weapon put away keeps the one remembered")
	preview.show_character(tall, seen)
	_check(not preview.character.is_empty(), "the remembered look makes a model")
	var first: Variant = preview.character.get("model")
	preview.show_character(tall, seen)
	_check(preview.character.get("model") == first, "the same look isn't made again")
	CharacterLooks.forget("Mira Tall")
	_check(CharacterLooks.recall("203.0.113.5:7777", "Mira Tall").is_empty(), "forgotten when deleted")

	# 4: posing turns it; an empty record leaves the plinth bare.
	var yaw_before := preview.yaw
	for _i in 10:
		await process_frame
	_check(preview.yaw > yaw_before, "it turns by itself")
	preview.rotate_by(1.0)
	var held := preview.yaw
	for _i in 5:
		await process_frame
	_check(is_equal_approx(preview.yaw, held), "a drag holds it still a while")
	preview.show_character({}, {})
	_check(preview.character.is_empty(), "no character: the plinth alone")

	# 5: the carousels' turntable.
	var carousel := CarouselStage.new()
	root.add_child(carousel)
	carousel.set_active(true)
	carousel.show_character({"species": "wookiee", "gender": "male", "appearance": '{"height":0.5}', "worn": "",
			"weapon": "", "anim_set": "rifle"})
	_check(str(carousel.character.get("species", "")) == "wookiee" and float(carousel.character.get("eye_height", 0.0)) > 2.0,
			"the carousel's Wookiee stands over two metres (eyes at %.2f)" % float(carousel.character.get("eye_height", 0.0)))
	carousel.show_character({"species": "human", "gender": "female", "appearance": tall_app, "worn": "", "weapon": ""})
	var c_tall := (carousel.character["model"] as Node3D).scale.y if not carousel.character.is_empty() else 0.0
	carousel.show_character({"species": "human", "gender": "female", "appearance": short_app, "worn": "", "weapon": ""})
	var c_short := (carousel.character["model"] as Node3D).scale.y if not carousel.character.is_empty() else 0.0
	_check(c_short > 0.0 and c_tall > c_short * 1.1, "the carousel honours the height slider: tall %.3f, short %.3f" % [c_tall, c_short])
	_check(is_equal_approx(c_tall, tall_scale), "the carousel's body is the preview's (%.3f, %.3f)" % [c_tall, tall_scale])
	for _i in 3:
		await process_frame
	carousel.queue_free()

	preview.queue_free()
	store.close()
	await process_frame
	_remove([db_path, db_path + "-wal", db_path + "-shm", looks_path])
	if not _failures.is_empty():
		print("character_preview_test: %d FAILED" % _failures.size())
		quit(1)
		return
	print("character_preview_test: all passed")
	quit(0)


func _remove(paths: Array) -> void:
	for p: String in paths:
		if FileAccess.file_exists(p):
			DirAccess.remove_absolute(p)
