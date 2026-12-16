# Galaxies' emotes' clips (all_b_emt_*: what a body plays for an emote, the
# field action "emote:<animation>"). They're in a file of their own beside
# each species' (swgtool export-species --emotes: <species>_emotes.gltf, its
# skeleton and the clips), not in the species' file every character loads.
# The first time a body of a species is asked for one, its file loads off
# the main thread; then each body of that species that emotes is given the
# clips (its own skeleton's tracks), and plays it.
#
#   if not player.has_animation(clip) and EmoteClips.is_emote(clip):
#       EmoteClips.give(player, model, clip)   # true once it has it
#
# Battlefront II's saber clips come the same way, from <species>_melee.gltf
# (--bf2-sabre: what melee combos play), with kind "melee": all its clips.
extends RefCounted

const PREFIX := "all_b_emt_"
const MODEL_META := &"swbfo_gltf"  # a character model's file (player_appearance.gd sets it)

static var _clips := {}    # emotes file -> {clip name: Animation} (empty: none)
static var _tasks := {}    # emotes file -> WorkerThreadPool task id
static var _loaded := {}   # emotes file -> {clip name: Animation}, filled by the task
static var _onto := {}     # "<file>|<skeleton path>" -> {clip name: Animation}: on that skeleton, shared
static var _mutex := Mutex.new()


static func is_emote(clip: StringName) -> bool:
	return str(clip).begins_with(PREFIX)


# The emotes (or `kind`'s) file of `model`'s species ("" none: not a species body).
static func file_for(model: Node, kind := "emotes") -> String:
	if model == null or not model.has_meta(MODEL_META):
		return ""
	var gltf := str(model.get_meta(MODEL_META))
	if not gltf.contains("/species/") or not gltf.ends_with(".gltf"):
		return ""
	return gltf.trim_suffix(".gltf") + "_%s.gltf" % kind


# Gives `player` (of `model`) its species' emote clips, loading them first
# (off the main thread) if they aren't yet: whether it has `clip` now.
static func give(player: AnimationPlayer, model: Node, clip: StringName, kind := "emotes") -> bool:
	if player.has_animation(clip):
		return true
	var file := file_for(model, kind)
	if file == "" or not FileAccess.file_exists(file):
		return false
	if not _clips.has(file):
		if not _tasks.has(file):
			var path := ProjectSettings.globalize_path(file)
			var every := kind != "emotes"
			_tasks[file] = WorkerThreadPool.add_task(func() -> void: _load(file, path, every), false, kind + " clips")
			return false
		if not WorkerThreadPool.is_task_completed(int(_tasks[file])):
			return false
		WorkerThreadPool.wait_for_task_completion(int(_tasks[file]))
		_tasks.erase(file)
		_mutex.lock()
		_clips[file] = _loaded.get(file, {})
		_loaded.erase(file)
		_mutex.unlock()
	var clips: Dictionary = _clips[file]
	if clips.is_empty() or not player.has_animation_library(&""):
		return false
	# Onto this body's skeleton: the file's tracks name its own
	# ("<its root>/Skeleton3D:<bone>").
	var root := player.get_node_or_null(player.root_node)
	var skeleton: Skeleton3D = null
	if root != null:
		var found := root.find_children("*", "Skeleton3D", true, false)
		skeleton = found[0] as Skeleton3D if not found.is_empty() else null
	if skeleton == null:
		return false
	var to := str(root.get_path_to(skeleton))
	var key := file + "|" + to
	if not _onto.has(key):
		var moved := {}
		for name: StringName in clips:
			var animation := (clips[name] as Animation).duplicate() as Animation
			for t in animation.get_track_count():
				var path := animation.track_get_path(t)
				animation.track_set_path(t, NodePath("%s:%s" % [to, path.get_concatenated_subnames()]))
			moved[name] = animation
		_onto[key] = moved
	var library := player.get_animation_library(&"")
	var shared: Dictionary = _onto[key]
	for name: StringName in shared:
		if not library.has_animation(name):
			library.add_animation(name, shared[name])
	return player.has_animation(clip)


# (A worker thread's.) The file's clips (emotes, or `every` one), read from its glTF.
static func _load(file: String, path: String, every := false) -> void:
	var out := {}
	var doc := GLTFDocument.new()
	var state := GLTFState.new()
	if doc.append_from_file(path, state) == OK:
		var scene := doc.generate_scene(state)
		if scene != null:
			var source := scene.find_child("AnimationPlayer", true, false) as AnimationPlayer
			if source != null:
				for name: StringName in source.get_animation_list():
					if every or is_emote(name):
						out[name] = source.get_animation(name)
			scene.free()
	_mutex.lock()
	_loaded[file] = out
	_mutex.unlock()
