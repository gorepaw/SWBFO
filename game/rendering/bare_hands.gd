# Battlefront II's saber run, empty-handed: its free (left) arm's swing given
# to the right arm too, mirrored and half a stride later, so both arms swing
# as the legs go (Battlefront has no unarmed run; its saber run carries the
# blade out behind). game/rendering/soldier.gd moves an empty-handed body on
# these (bug report 73).
#
#   var bare := BareHands.bake(player.get_animation(&"human_sabre_stand_runforward_full"), skeleton, track_root)
#
# The mirror is the body's own (its x = 0 plane: the model's left and right),
# taken where the arms hang from (the chain's first sided bone's parent,
# spine3 or the root), so a body whose bones aren't laid out mirror-wise still
# takes it: each right bone keeps its own rest, turned as the left one turns.
extends RefCounted

const FPS := 30.0

static var _baked := {}  # "<animation id>|<skeleton path>" -> Animation


# `animation` (its tracks on `skeleton`, "<track_root>:<bone>") with the
# right arm's turns replaced: the left arm's, mirrored, half its length on.
static func bake(animation: Animation, skeleton: Skeleton3D, track_root: String) -> Animation:
	var key := "%d|%s" % [animation.get_instance_id(), str(skeleton.get_path())]
	if _baked.has(key):
		return _baked[key]
	# The left arm from the wrist up to where it hangs from (its sided bones:
	# lArm, l_ulna), and each one's right twin (rArm, r_ulna).
	var left: Array[int] = []
	var right: Array[int] = []
	var bone := skeleton.find_bone("lWrist")
	while bone >= 0 and _sided(skeleton.get_bone_name(bone)):
		var twin := skeleton.find_bone("r" + skeleton.get_bone_name(bone).substr(1))
		if twin < 0:
			break
		left.push_front(bone)
		right.push_front(twin)
		bone = skeleton.get_bone_parent(bone)
	if left.size() < 3 or bone != skeleton.get_bone_parent(left[0]):
		_baked[key] = animation
		return animation
	var anchor := skeleton.get_bone_parent(left[0])
	var out := animation.duplicate(true) as Animation
	# The mirror in the anchor's rest frame.
	var s := skeleton.get_bone_global_rest(anchor).basis.orthonormalized() if anchor >= 0 else Basis.IDENTITY
	var flip := Basis(Vector3(-1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, 1))
	var m := s.inverse() * flip * s
	# Each right bone's turn at rest from the anchor, and what mirroring the
	# left one's leaves between them.
	var fix: Array[Basis] = []
	var left_rest := Basis.IDENTITY
	var right_rest := Basis.IDENTITY
	for i in left.size():
		left_rest = left_rest * _rest_turn(skeleton, left[i])
		right_rest = right_rest * _rest_turn(skeleton, right[i])
		fix.append((m * left_rest * m).inverse() * right_rest)
	var tracks: Array[int] = []
	for i in left.size():
		tracks.append(_rotation_track(animation, track_root, skeleton.get_bone_name(left[i])))
	var written: Array[int] = []
	for i in right.size():
		var path := NodePath("%s:%s" % [track_root, skeleton.get_bone_name(right[i])])
		var t := out.find_track(path, Animation.TYPE_ROTATION_3D)
		if t >= 0:
			out.remove_track(t)
		t = out.add_track(Animation.TYPE_ROTATION_3D)
		out.track_set_path(t, path)
		out.track_set_interpolation_type(t, Animation.INTERPOLATION_LINEAR)
		written.append(t)
	# (Track indices shift as tracks go: find them again.)
	written.clear()
	for i in right.size():
		written.append(out.find_track(NodePath("%s:%s" % [track_root, skeleton.get_bone_name(right[i])]),
				Animation.TYPE_ROTATION_3D))
	var length := animation.length
	var steps := maxi(2, int(ceil(length * FPS)))
	for step in steps + 1:
		var time := length * float(step) / float(steps)
		var other := fposmod(time + 0.5 * length, length)
		var chain := Basis.IDENTITY
		var before := Basis.IDENTITY
		for i in left.size():
			var turn := _rest_turn(skeleton, left[i])
			if tracks[i] >= 0:
				turn = Basis(animation.rotation_track_interpolate(tracks[i], other))
			chain = chain * turn
			var want := m * chain * m * fix[i]
			out.rotation_track_insert_key(written[i], time, (before.inverse() * want).orthonormalized().get_rotation_quaternion())
			before = want
	_baked[key] = out
	return out


static func _sided(bone_name: String) -> bool:
	return bone_name.length() > 1 and bone_name[0] == "l" and (bone_name[1] == "_" or bone_name[1] == bone_name[1].to_upper())


static func _rest_turn(skeleton: Skeleton3D, bone: int) -> Basis:
	return skeleton.get_bone_rest(bone).basis.orthonormalized()


static func _rotation_track(animation: Animation, track_root: String, bone: String) -> int:
	return animation.find_track(NodePath("%s:%s" % [track_root, bone]), Animation.TYPE_ROTATION_3D)
