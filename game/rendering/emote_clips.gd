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
# (--bf2-sabre: what melee combos play), with kind "melee": all its clips. A
# bodysuit has them too: a Galaxies body its own (<name>_melee.gltf, swgtool
# export-character --bf2-sabre), a Battlefront body the shared BF2_MELEE
# (Battlefront's banks on its soldier's bones, which every Battlefront body
# shares: laid on its own bones as they are, the hips where its own stand,
# moving as far as its legs are long: Yoda's a third as far).
extends RefCounted

const PREFIX := "all_b_emt_"
const MODEL_META := &"swbfo_gltf"  # a character model's file (player_appearance.gd sets it)

static var _clips := {}    # emotes file -> {clip name: Animation} (empty: none)
static var _tasks := {}    # emotes file -> WorkerThreadPool task id
static var _loaded := {}   # emotes file -> {clip name: Animation}, filled by the task
static var _onto := {}     # "<file>|<skeleton path>[|<hips' shift>]" -> {clip name: Animation}: on that skeleton, shared
static var _hips := {}     # file -> its skeleton's hips' rest position (HIPS), with its clips
static var _thighs := {}   # file -> its skeleton's thighs' rest height (THIGH), with its clips
static var _mutex := Mutex.new()


const BF2_MELEE := "res://imported_assets/characters/bf2_melee/bf2_melee.gltf"
const BF2_BODY_BONE := "dummyroot"  # a Battlefront body's skeleton has it
const HIPS := "root"                # (Battlefront's bone_root): its clips' one moving position
const THIGH := "lThigh"             # how long a body's legs are: its rest height


static func is_emote(clip: StringName) -> bool:
	return str(clip).begins_with(PREFIX)


# The emotes (or `kind`'s) file of `model`'s species ("" none: not a species
# body), or a bodysuit's melee file.
static func file_for(model: Node, kind := "emotes") -> String:
	if model == null or not model.has_meta(MODEL_META):
		return ""
	var gltf := str(model.get_meta(MODEL_META))
	if not gltf.ends_with(".gltf"):
		return ""
	if gltf.contains("/species/"):
		return gltf.trim_suffix(".gltf") + "_%s.gltf" % kind
	if kind != "melee" or not gltf.contains("/characters/"):
		return ""
	var own := gltf.trim_suffix(".gltf") + "_melee.gltf"
	if FileAccess.file_exists(own):
		return own
	var skeleton := _skeleton_of(model)
	return BF2_MELEE if skeleton != null and skeleton.find_bone(BF2_BODY_BONE) >= 0 else ""


static func _skeleton_of(root: Node) -> Skeleton3D:
	if root == null:
		return null
	var found := root.find_children("*", "Skeleton3D", true, false)
	return found[0] as Skeleton3D if not found.is_empty() else null


# Gives `player` (of `model`) its species' emote clips, loading them first
# (off the main thread) if they aren't yet: whether it has `clip` now.
# `borrow`: another file's instead (a town's person, drawn from the city
# export without them: a playable species' on the same Galaxies skeleton,
# its hips moved to where this body's stand).
static func give(player: AnimationPlayer, model: Node, clip: StringName, kind := "emotes", borrow := "") -> bool:
	if player.has_animation(clip):
		return true
	var file := borrow if borrow != "" else file_for(model, kind)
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
		_hips[file] = _loaded.get(file + "|hips", null)
		_loaded.erase(file + "|hips")
		_thighs[file] = _loaded.get(file + "|thigh", null)
		_loaded.erase(file + "|thigh")
		_mutex.unlock()
	var clips: Dictionary = _clips[file]
	if clips.is_empty() or not player.has_animation_library(&""):
		return false
	# Onto this body's skeleton: the file's tracks name its own
	# ("<its root>/Skeleton3D:<bone>").
	var root := player.get_node_or_null(player.root_node)
	var skeleton := _skeleton_of(root)
	if skeleton == null:
		return false
	var to := str(root.get_path_to(skeleton))
	var key := file + "|" + to
	# The shared Battlefront file on another Battlefront body, or a borrowed
	# file: its hips where this body's stand (the file's legs are its own
	# length). The shared file's hips move as far as this body's legs are
	# long next to its soldier's (`stretch`, as bf2tool export-character
	# fits a body's own clips: they bend as far): Yoda crouched a human's
	# drop, his legs folded up under him in the floor.
	var shift := Vector3.ZERO
	var stretch := 1.0
	var hips := skeleton.find_bone(HIPS)
	if (file == BF2_MELEE or borrow != "") and _hips.get(file) is Vector3 and hips >= 0:
		shift = skeleton.get_bone_rest(hips).origin - (_hips[file] as Vector3)
		var thigh := skeleton.find_bone(THIGH)
		if file == BF2_MELEE and thigh >= 0 and _thighs.get(file) is float and float(_thighs[file]) > 0.0:
			stretch = skeleton.get_bone_global_rest(thigh).origin.y / float(_thighs[file])
		key += "|" + str(shift.snapped(Vector3.ONE * 0.001)) + "|" + str(snappedf(stretch, 0.001))
	if not _onto.has(key):
		var moved := {}
		for name: StringName in clips:
			var animation := (clips[name] as Animation).duplicate(true) as Animation
			for t in animation.get_track_count():
				var path := animation.track_get_path(t)
				animation.track_set_path(t, NodePath("%s:%s" % [to, path.get_concatenated_subnames()]))
				if (shift != Vector3.ZERO or stretch != 1.0) and animation.track_get_type(t) == Animation.TYPE_POSITION_3D \
						and path.get_concatenated_subnames() == HIPS:
					var file_rest: Vector3 = _hips[file]
					for k in animation.track_get_key_count(t):
						var at: Vector3 = animation.track_get_key_value(t, k)
						animation.track_set_key_value(t, k, file_rest + shift + (at - file_rest) * stretch)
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
	var hips: Variant = null
	var thigh: Variant = null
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
			var skeleton := _skeleton_of(scene)
			if skeleton != null and skeleton.find_bone(HIPS) >= 0:
				hips = skeleton.get_bone_rest(skeleton.find_bone(HIPS)).origin
			if skeleton != null and skeleton.find_bone(THIGH) >= 0:
				thigh = skeleton.get_bone_global_rest(skeleton.find_bone(THIGH)).origin.y
			scene.free()
	_mutex.lock()
	_loaded[file] = out
	_loaded[file + "|hips"] = hips
	_loaded[file + "|thigh"] = thigh
	_mutex.unlock()
