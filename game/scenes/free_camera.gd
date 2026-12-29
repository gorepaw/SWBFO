# The free camera for screenshots (the Free Camera key, admin report 363):
# detached from the look, it orbits the character by the mouse and comes nearer
# or further by the wheel, while the character's look, aim and facing stay as
# they were. The view only: game_session sends the server the aim frozen at
# the key press and nothing else (no moving, no firing). It hangs on the same
# boom as third person (CameraBoom), so walls and the ground stop it as ever.
extends RefCounted

const CameraBoom = preload("res://scenes/camera_boom.gd")

const MIN_DISTANCE := 0.8      # m from the pivot: close enough for a face
const MAX_DISTANCE := 12.0     # m (a big ride: MAX_OVER_BASE times its own view)
const MAX_OVER_BASE := 2.5
const WHEEL_STEP := 1.15       # a notch: this many times nearer or further
const MAX_PITCH := 1.45        # radians: nearly straight down or up
const HIDE_BODY_WITHIN := 0.6  # m: pushed this near by a wall, our body's hidden

var on := false
var yaw := 0.0
var pitch := 0.0
var distance := 0.0
var aim := Vector2.ZERO        # the aim (yaw, pitch) held while detached
var vehicle := -1              # what we were on, and where, when it began:
var generation := 0            # a change of any ends it
var in_match := false
var restore := Transform3D()   # the view to go back to
var _nearest := MIN_DISTANCE
var _furthest := MAX_DISTANCE
var _fraction := 1.0


# Detaches, behind the character as the view was. `base` is the normal view's
# distance, `nearest` how close the wheel comes (a ride: clear of its hull).
func start(view: Transform3D, look_yaw: float, look_pitch: float, held_aim: Vector2, base: float,
		nearest := MIN_DISTANCE) -> void:
	on = true
	restore = view
	yaw = look_yaw
	pitch = clampf(look_pitch, -MAX_PITCH, MAX_PITCH)
	aim = held_aim
	_nearest = nearest
	_furthest = maxf(MAX_DISTANCE, base * MAX_OVER_BASE)
	distance = clampf(base, _nearest, _furthest)
	_fraction = 1.0


# The mouse (or stick) turning the orbit: radians.
func turn(by_yaw: float, by_pitch: float) -> void:
	yaw = wrapf(yaw - by_yaw, -PI, PI)
	pitch = clampf(pitch - by_pitch, -MAX_PITCH, MAX_PITCH)


# The wheel: -1 a notch nearer, 1 further.
func wheel(notches: int) -> void:
	distance = clampf(distance * pow(WHEEL_STEP, notches), _nearest, _furthest)


func basis() -> Basis:
	return Basis(Vector3.UP, yaw) * Basis(Vector3.RIGHT, pitch)


# Where the camera hangs from `pivot` this frame, short of what's in the way.
func position(raycast: Callable, pivot: Vector3, delta: float) -> Vector3:
	var view := basis()
	var boom := Vector3(0, 0, distance)
	var free := CameraBoom.reach(raycast, pivot, pivot + view * boom, view)
	_fraction = CameraBoom.follow(_fraction, CameraBoom.fraction(free, distance), delta)
	return pivot + view * boom * _fraction
