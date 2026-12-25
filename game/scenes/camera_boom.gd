# The third-person camera's boom in tight spaces (admin report 284: in caves
# and buildings the view was rock). game_session's on-foot camera hangs on a
# boom from a pivot by the head; this works out how much of it is free and
# how high the ground may lift it. Nothing in the way: the whole boom, as it
# always was, so the unobstructed view (and the reticle with it) is the same.
#
# - reach: the boom's free length, cast against all the world's collision the
#   client knows (its raycast: terrain, buildings, caves, map props, trees).
#   Five rays from the pivot, one to the camera's spot and four to points
#   RADIUS round it, as a sphere's sweep would find (one ray slipped between a
#   cave's rocks and past a doorway's edge). From the pivot, not offset from
#   it: a ray started beside a head pressed to a wall started in the wall.
# - follow: pulled in at once, let out slowly, so a corner passing behind
#   doesn't pump it in and out.
# - lift: the ground under the camera's spot keeps it out of the ground (the
#   camera dips behind as you look up), but indoors only ground under the head. The
#   view floor under a spot with no floor below the head (a cave's wall, a
#   seam in its floor, a cellar's edge) is the terrain's surface overhead:
#   that lifted the camera through a cave's ceiling, 22 m from the feet in
#   the Darklighter cave. Under cover (under the ground or a ceiling) a
#   floor over the head is never one to stand the camera on.
extends RefCounted

const RADIUS := 0.25        # m: the camera's sphere
const MARGIN := 0.25        # m: kept short of what it meets
const MIN_FRACTION := 0.07  # of the boom (0.3 m of the 4.5): nearer, the head fills the view anyway
const OUT_RATE := 5.0       # 1/s: letting the boom out (63% of the way in 0.2 s)
const HIDE_BODY_WITHIN := 1.0  # m from the pivot: our own body's hidden (the back of the head filled the view)


# The free length along pivot -> wanted (its whole length when nothing's in
# the way). `raycast` is the client's: (from, to) -> 0..1 along, or < 0.
static func reach(raycast: Callable, pivot: Vector3, wanted: Vector3, basis: Basis, radius := RADIUS) -> float:
	var boom := wanted - pivot
	var length := boom.length()
	if length < 1e-4:
		return length
	var dir := boom / length
	var best := length
	for side: Vector3 in [Vector3.ZERO, basis.x * radius, -basis.x * radius, basis.y * radius, -basis.y * radius]:
		var to := wanted + side
		var t := float(raycast.call(pivot, to))
		if t >= 0.0:
			best = minf(best, maxf(0.0, t * (to - pivot).dot(dir)))
	return best


# The fraction of the boom the camera may hang at, given its free length.
static func fraction(free: float, length: float) -> float:
	if length < 1e-4 or free >= length - 1e-4:  # (the boom's length measured two ways differs by rounding)
		return 1.0
	return clampf((free - MARGIN) / length, MIN_FRACTION, 1.0)


# This frame's fraction: in at once, out at OUT_RATE.
static func follow(current: float, target: float, delta: float) -> float:
	if target <= current:
		return target
	var next := lerpf(current, target, 1.0 - exp(-OUT_RATE * delta))
	return target if target - next < 0.002 else next


# The camera's height with the view floor under it: lifted to `clearance`
# over the floor, as it always was, but not to a floor over the head when
# the head's `covered` (under the ground, or under a ceiling: in a cave, a
# building, a cellar). In the open a floor over the head is a hillside
# behind, and lifting over it stays (a vehicle's camera has no boom cast).
static func lift(camera_y: float, floor_y: float, pivot_y: float, clearance: float, covered: bool) -> float:
	if is_nan(floor_y) or (floor_y > pivot_y and covered):
		return camera_y
	return maxf(camera_y, floor_y + clearance)
