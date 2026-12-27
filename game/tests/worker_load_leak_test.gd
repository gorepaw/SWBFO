extends SceneTree

# Models loaded off the main thread leak nothing, however often they load
# (rendering/worker_tasks.gd). In Godot 4.7.2 a ResourceLoader.load() inside
# a WorkerThreadPool task (a glTF's textures) hands the load to another pool
# task, which drops its load token without freeing it: one object for good
# per texture, each time (a soldier's body 6, a townsperson's look 3; the
# title screen's planets ~1,400 a tour before 7568ea4e). So the client's
# loaders that read glTFs off the main thread (a city battle's capital ships,
# soldiers' bodies, townspeople's looks, Galaxies' and Battlefront's) run on
# a Thread of their own (WorkerTasks.start_loading). Each is run here that
# way 2 + RUNS times, its models freed each time, and all objects counted:
# none may be left over (a leak of one texture a run is RUNS). The same on a
# pool task is printed for reference (it leaks while the engine does). Also:
# - finish_loading waits for work that asks the drawing something without
#   hanging (bug report 99), and every id is let go;
# - none of the client's scripts hands those loaders to a pool task again.
# Run:
#   godot --headless --path game --script res://tests/worker_load_leak_test.gd
# A loader whose files aren't in imported_assets is skipped.

const WorkerTasks = preload("res://rendering/worker_tasks.gd")
const CapitalShips = preload("res://rendering/capital_ships.gd")
const Bf2Map = preload("res://rendering/bf2_map.gd")

const RUNS := 6
const SHIP_PREFIX := "res://imported_assets/maps/spa3/spa3"
const BODY := "res://imported_assets/species/human_male/human_male.gltf"
const PERSON_BAKE := "imported_assets/terrain/corellia"
const PERSON_LOOK := "object/mobile/shared_3po_protocol_droid.iff"
const PERSON_FILE := "res://imported_assets/terrain/corellia_city/people/3po_protocol_droid.gltf"
const BF2_PERSON := "characters/all_inf_engineer"
# What the pool mustn't be handed again (each reads a glTF: see above).
const LOADERS := ["load_scene(", "_load_person_file(", "load_bf2_person(", "_load(loaded", "load_objects(",
		"_load_model(", "GLTFDocument"]

var _failures := 0


func _check(ok: bool, what: String) -> void:
	if not ok:
		_failures += 1
		print("FAIL: ", what)


func _free(v: Variant) -> void:
	if v is Node and is_instance_valid(v):
		(v as Node).free()
	elif v is Dictionary:
		for x: Variant in (v as Dictionary).values():
			_free(x)


# A capital ship's cut round the spa3 map's first few models (what
# CapitalShips.build_async hands its loader).
func _ship_cuts() -> Dictionary:
	var parsed: Variant = Bf2Map.read_objects(SHIP_PREFIX)
	if not parsed is Dictionary or (parsed["objects"] as Array).is_empty():
		return {}
	var at: Array = (parsed["objects"] as Array)[0]["position"]
	var center := Vector3(at[0], at[1], at[2])
	return {SHIP_PREFIX: [{"box_min": center - Vector3.ONE * 30.0, "box_max": center + Vector3.ONE * 30.0}]}


# name -> what's loaded (freed after), as the client loads it off the main thread.
func _loaders() -> Dictionary:
	var out := {}
	var cuts := _ship_cuts()
	if not cuts.is_empty():
		out["capital ships (CapitalShips._load)"] = func() -> Variant:
			var loaded := {}
			CapitalShips._load(loaded, cuts)
			var models := {}
			for entry: Dictionary in loaded.values():
				models.merge(entry.get("models", {}))
			return models
	if FileAccess.file_exists(BODY):
		out["soldier's body (PlayerAppearance.load_scene)"] = func() -> Variant:
			return PlayerAppearance.load_scene(BODY)
	if FileAccess.file_exists(PERSON_FILE):
		out["townsperson (GameSession._load_person_file)"] = func() -> Variant:
			return GameSession._load_person_file(PERSON_LOOK, PERSON_BAKE)
	if FileAccess.file_exists("res://imported_assets/%s/%s.gltf" % [BF2_PERSON, BF2_PERSON.get_file()]):
		out["Battlefront townsperson (GameSession.load_bf2_person)"] = func() -> Variant:
			return GameSession.load_bf2_person(BF2_PERSON)
	return out


func _on_own_thread(fn: Callable) -> void:
	var holder := {}
	var id := WorkerTasks.start_loading(func() -> void: holder["v"] = fn.call())
	while not WorkerTasks.is_loaded(id):
		RenderingServer.force_sync()
		OS.delay_usec(500)
	WorkerTasks.finish_loading(id)
	_free(holder.get("v"))


func _on_pool(fn: Callable) -> void:
	var holder := {}
	WorkerTasks.finish(WorkerThreadPool.add_task(func() -> void: holder["v"] = fn.call(), false, "test load"))
	_free(holder.get("v"))


# Objects left over after RUNS runs of `fn` by `how` (2 first, not counted).
func _growth(how: Callable, fn: Callable) -> int:
	how.call(fn)
	how.call(fn)
	var before := int(Performance.get_monitor(Performance.OBJECT_COUNT))
	for i in RUNS:
		how.call(fn)
	return int(Performance.get_monitor(Performance.OBJECT_COUNT)) - before


func _leaks() -> void:
	var loaders := _loaders()
	if loaders.is_empty():
		print("SKIP: no loader's files in imported_assets")
	for name: String in loaders:
		var fn: Callable = loaders[name]
		var own := _growth(_on_own_thread, fn)
		var pool := _growth(_on_pool, fn)
		print("%s: +%d objects over %d loads on its own thread (+%d on a pool task)" % [name, own, RUNS, pool])
		_check(own < RUNS, "%s loaded %d times leaks no objects (+%d)" % [name, RUNS, own])


# finish_loading on work that asks the drawing something (as making a model
# does): waited for here without hanging (bug report 99); ids let go.
func _waits() -> void:
	var mesh := BoxMesh.new()
	var rid := mesh.get_rid()
	var asked := {}
	var before := WorkerTasks.loading_count()
	var id := WorkerTasks.start_loading(func() -> void:
		OS.delay_msec(30)
		asked["surfaces"] = RenderingServer.mesh_get_surface_count(rid))
	_check(id > 0, "an id over 0 (%d): -1 stays 'none'" % id)
	WorkerTasks.finish_loading(id)
	_check(int(asked.get("surfaces", 0)) == 1, "its drawing question answered while it was waited for: %s" % asked)
	_check(WorkerTasks.is_loaded(id), "a finished id reads as loaded")
	WorkerTasks.finish_loading(id)  # (again: nothing)
	_check(WorkerTasks.loading_count() == before, "its thread let go (%d left)" % WorkerTasks.loading_count())


# No script of the client's hands a glTF loader to the pool.
func _no_pool_loads() -> void:
	var files: Array[String] = []
	for dir: String in ["res://rendering", "res://scenes", "res://ui", "res://audio"]:
		for file: String in DirAccess.get_files_at(dir):
			if file.ends_with(".gd"):
				files.append(dir.path_join(file))
	for path in files:
		var lines := FileAccess.get_file_as_string(path).split("\n")
		for i in lines.size():
			var line := lines[i]
			if not line.contains("WorkerThreadPool.add_task"):
				continue
			for loader: String in LOADERS:
				_check(not line.contains(loader), "%s:%d hands %s to a pool task (WorkerTasks.start_loading instead)"
						% [path, i + 1, loader])


func _process(_delta: float) -> bool:
	_leaks()
	_waits()
	_no_pool_loads()
	print("worker_load_leak_test: %s" % ("PASS" if _failures == 0 else "%d FAILED" % _failures))
	quit(1 if _failures > 0 else 0)
	return true
