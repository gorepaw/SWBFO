# Bug report 297 ("if trying to mount while zoomed, unzoom first. this was the
# mystery zoom bug we battled for so long"): a sniper scope up as the player got
# on a speeder stayed up over the ride (a big hexagonal frame, third person).
# The scope's frame was drawn and hidden only by GameSession._update_zoom, which
# isn't run while riding, so the zoom reset on getting on (_update_ride_view)
# put the step and the field of view back but left the frame on screen.
# Now getting on any mount, vehicle or seat (every way in shows as the client's
# presented "vehicle" turning from -1) clears the zoom step, the zoom, the
# field of view and the scope's frame; a zoom left on in a seat is cleared, and
# the zoom key does nothing while riding. On foot, zooming is as it was.
#   godot --headless --path game --script res://tests/mount_unzoom_test.gd
extends SceneTree

const GameSession = preload("res://scenes/game_session.gd")
const Settings = preload("res://ui/settings.gd")
const BattleUI = preload("res://scenes/battle_ui.gd")

const UNZOOMED := 75.0

var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


# Run on its first frame, not in _initialize (headless, the root isn't in the
# tree yet there).
func _process(_delta: float) -> bool:
	quit(1)  # (unless _run gets to its end: a script error stops it short)
	_run()
	return true


# The session, its camera, settings and HUD as the scope needs them.
func _session() -> Array:
	var session := GameSession.new()  # (kept out of the tree: its own start isn't wanted here)
	var camera := Camera3D.new()
	root.add_child(camera)
	var settings := Settings.new()
	settings.field_of_view = UNZOOMED
	session._camera = camera
	session._settings = settings
	var layer := CanvasLayer.new()
	root.add_child(layer)
	var ui := BattleUI.new()
	ui.setup(layer, null, null, GameSession.HUD_DIR)
	session._battle_ui = ui
	return [session, camera, ui]


# Zoomed in with the scope up, as _update_zoom leaves it: an 8x sniper step.
func _zoom_in(session: GameSession, camera: Camera3D, ui: BattleUI) -> void:
	session._zoom_step = 2
	session._zoom = 8.0
	camera.fov = 9.1
	ui.set_scope_visible(true, "imp_sniper", 120.0)


func _scope_up(ui: BattleUI) -> bool:
	return ui._scope != null and ui._scope.visible


func _run() -> void:
	var made := _session()
	var session: GameSession = made[0]
	var camera: Camera3D = made[1]
	var ui: BattleUI = made[2]
	_check(ui._scope != null, "the HUD has its scope overlay (headless)")

	# On foot, zoomed: the scope's up and stays up (nothing here clears it).
	_zoom_in(session, camera, ui)
	session._update_ride_view(-1)
	_check(_scope_up(ui) and session._zoom_step == 2 and session._zoom == 8.0,
			"on foot, no ride change: still zoomed with the scope up")

	# Getting on a speeder zoomed (the report's: class 33, seat 0).
	session._update_ride_view(33)
	_check(session._zoom_step == 0 and session._zoom == 1.0, "mounted: zoom step 0, zoom 1")
	_check(absf(camera.fov - UNZOOMED) < 0.001, "mounted: the field of view back to %.1f (%.1f)" % [UNZOOMED, camera.fov])
	_check(not _scope_up(ui), "mounted: no scope frame over the ride")

	# Every way in is the same state change: a gunner's seat, a turret, a ship,
	# a server-placed seat. Each from foot, zoomed.
	for driving: int in [0, 5, 12, 33, 40]:
		session._update_ride_view(-1)
		_zoom_in(session, camera, ui)
		session._update_ride_view(driving)
		_check(not _scope_up(ui) and session._zoom_step == 0 and absf(camera.fov - UNZOOMED) < 0.001,
				"into vehicle class %d: unzoomed, no scope" % driving)

	# Changing seats or vehicles in one go (class to class), zoomed.
	_zoom_in(session, camera, ui)
	session._update_ride_view(7)
	_check(not _scope_up(ui) and session._zoom_step == 0, "from one ride straight to another: unzoomed")

	# Whatever slipped through while seated (a press the frame it was seated):
	# the camera's seated branch clears it, scope too.
	session._update_ride_view(7)
	_zoom_in(session, camera, ui)
	session._seated_zoom_guard()
	_check(not _scope_up(ui) and session._zoom_step == 0 and session._zoom == 1.0
			and absf(camera.fov - UNZOOMED) < 0.001, "a zoom left on in a seat is cleared")

	# Getting off: unzoomed too.
	_zoom_in(session, camera, ui)
	session._update_ride_view(-1)
	_check(not _scope_up(ui) and session._zoom_step == 0, "getting off: unzoomed")

	print("PASS" if _failed == 0 else "%d failed" % _failed)
	quit(0 if _failed == 0 else 1)
