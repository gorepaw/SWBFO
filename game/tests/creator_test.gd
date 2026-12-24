# Headless checks for the character creator: a Twi'lek's every colour is
# offered (her lekku pattern's among them, named so); the stage starts in the
# starting gear picked (a weapon in hand), and the outfit button goes to a
# new character's plain clothes and to nothing (a Wookiee's own clothes);
# the starting gear picked goes with the look, as its "starter". Pass a path
# as the first user argument (or SWBFO_SHOTS) to save screenshots of it
# (<path>_1.png in starting gear, _2.png in nothing, _3.png step 2 with a
# launcher and heavy armor).
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const CharacterCreatorScreen = preload("res://ui/character_creator_screen.gd")
const CharacterStage = preload("res://rendering/character_stage.gd")

var _screen: CharacterCreatorScreen
var _stage: CharacterStage
var _shot := ""
var _frames := 0


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	_shot = args[0] if args.size() > 0 else OS.get_environment("SWBFO_SHOTS")
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")

	var world := Node3D.new()
	root.add_child(world)
	_stage = CharacterStage.new()
	world.add_child(_stage)
	var camera := Camera3D.new()
	camera.position = Vector3(0.0, 1.1, 3.4)
	world.add_child(camera)
	camera.look_at(Vector3(0.0, 0.95, 0.0))
	var sun := DirectionalLight3D.new()
	sun.rotation = Vector3(-0.7, 0.5, 0.0)
	world.add_child(sun)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.12, 0.14, 0.18)
	env.environment.ambient_light_color = Color(0.6, 0.6, 0.65)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	world.add_child(env)

	var layer := CanvasLayer.new()
	root.add_child(layer)
	_screen = CharacterCreatorScreen.new(art)
	_screen.set_anchors_preset(Control.PRESET_FULL_RECT)
	layer.add_child(_screen)
	_screen.open(store, _stage)

	# A Twi'lek, female.
	var species: Array = store.get_species_list()
	var twilek := -1
	for i in species.size():
		if str(species[i]["id"]) == "twilek":
			twilek = i
	assert(twilek >= 0, "no Twi'lek")
	_screen._on_click("sp:%d" % twilek, Vector2.ZERO)
	_screen._on_click("gender:female", Vector2.ZERO)
	var labels: Array = _screen._color_vars.map(func(cv: Dictionary) -> String: return str(cv["label"]))
	assert(labels.has("Lekku Pattern Color"), "colours offered: %s" % [labels])
	assert(labels.size() >= 5, "colours offered: %s" % [labels])
	assert(labels[0] == "Skin", "skin first: %s" % [labels])
	var pattern_names: Array = _screen._discrete_vars.map(func(d: Dictionary) -> String: return str(d["name"]))
	assert(pattern_names.has("Lekku Pattern"), "styles: %s" % [pattern_names])
	# Every colour is on a page of the Colors tab.
	_screen._on_click("tab:2", Vector2.ZERO)
	_screen.queue_redraw()

	# In the starting gear by default (medium armor), the helmet off on the
	# Colors tab; a carbine in hand.
	assert(_screen._outfit == "gear" and _worn_meshes() >= 6, "not in gear: %d worn meshes" % _worn_meshes())
	assert(_stage.weapon_node != null, "no weapon in hand")
	print("creator colours: OK (%s)" % ", ".join(labels))


func _worn_meshes() -> int:
	if _stage.worn_node == null or not is_instance_valid(_stage.worn_node) or _stage.worn_node.is_queued_for_deletion():
		return 0
	return _stage.worn_node.get_child_count()


func _process(_delta: float) -> bool:
	_frames += 1
	if _frames == 6:
		_save(1)
		_screen._on_click("outfit", Vector2.ZERO)
		assert(_screen._outfit == "clothes" and _worn_meshes() >= 2 and _stage.weapon_node == null,
				"plain clothes: %d worn meshes" % _worn_meshes())
		_screen._on_click("outfit", Vector2.ZERO)
	elif _frames == 8:
		assert(_screen._outfit == "none" and _worn_meshes() == 0, "still dressed")
		_save(2)
		# Step 2: a launcher, heavy armor, a vibroblade; the stage back in gear,
		# the vibroblade in hand (the last weapon picked).
		_screen._on_click("phase:1", Vector2.ZERO)
		_screen._on_click("gear:primary:launcher", Vector2.ZERO)
		_screen._on_click("gear:armor:heavy", Vector2.ZERO)
		assert(_screen._outfit == "gear" and _worn_meshes() >= 8, "heavy: %d worn meshes" % _worn_meshes())
		var helmet := false
		for m in _stage.worn_node.get_children():
			helmet = helmet or str(m.name).contains("helmet") or str(m.name).contains("helm")
		_screen._on_click("gear:sidearm:vibroblade", Vector2.ZERO)
		var look: Dictionary = _screen._appearance()
		assert(str(look.get("starter", "")) == "launcher,heavy,vibroblade", "starter: %s" % look.get("starter"))
		assert(_screen._held == "sidearm", "held: %s" % _screen._held)
		_screen._on_click("gear:primary:launcher", Vector2.ZERO)
		_screen.queue_redraw()
		print("creator gear: OK (helmet mesh seen: %s)" % helmet)
	elif _frames == 10:
		_save(3)
		_screen._on_click("phase:0", Vector2.ZERO)
		# A Wookiee starts in its own clothes (shirt and skirt), never the
		# plain human tunic.
		var species: Array = (ClassDB.instantiate("SwbfoCharacterStore") as Object).get_species_list()
		for i in species.size():
			if str(species[i]["id"]) == "wookiee":
				_screen._on_click("sp:%d" % i, Vector2.ZERO)
		var worn: Array = _screen._wearable_clothes()
		var own := not worn.is_empty()
		for m in worn:
			own = own and str(m).contains("/wke_")
		if not own:
			printerr("FAIL: a Wookiee should start in Wookiee clothes only, got %s" % [worn])
			quit(1)
			return true
		print("creator clothes: OK")
		quit(0)
		return true
	return false


func _save(n: int) -> void:
	if _shot != "":
		var path := "%s_%d.png" % [_shot, n]
		root.get_texture().get_image().save_png(path)
		print("wrote ", path)
