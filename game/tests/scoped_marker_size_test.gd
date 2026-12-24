# Bug report 184: through a sniper scope (8x: fov 65 -> 9.1) the red quest
# chevrons over Valarian bandits 120 m off came out eight times their size and
# hid them. A fixed-size Sprite3D is scaled by its depth, not the field of
# view. Now (TeamTags.fit_marker, HubUI._place_marker, FieldEffects' marks):
#  - a chevron is the same height on screen at fov 9.1 as at 65;
#  - one over a body stands with its point over them, not its middle;
#  - zoomed in, one by the crosshair fades; away from it, and unzoomed, not;
#  - soldiers' name tags and GMs' marks (GameSession) keep their size too
#    (as do battle posts' names: BattleUI.update_posts).
#   godot --headless --path game --script res://tests/scoped_marker_size_test.gd
extends SceneTree

const TeamTags = preload("res://rendering/team_tags.gd")
const HubUI = preload("res://scenes/hub_ui.gd")
const GameSession = preload("res://scenes/game_session.gd")

const UNZOOMED := 65.0
const SCOPED := 9.1  # the report's: zoom 8.00


var _failed := 0


func _check(ok: bool, what: String) -> void:
	print(("ok    " if ok else "FAIL  ") + what)
	if not ok:
		_failed += 1


static func _texture(w: int, h: int) -> Texture2D:
	return ImageTexture.create_from_image(Image.create(w, h, false, Image.FORMAT_RGBA8))


# Run on its first frame, not in _initialize: headless, the root isn't in
# the tree yet there, so a camera added to it has no viewport.
func _process(_delta: float) -> bool:
	quit(1)  # (unless _run gets to its end: a script error stops it short)
	_run()
	return true


func _run() -> void:
	# The zoom: the report's 8x from its fields of view.
	var zoom := TeamTags.zoom_between(UNZOOMED, SCOPED)
	_check(absf(zoom - 8.0) < 0.1, "fov 65 -> 9.1 is 8x (%.2f)" % zoom)
	_check(TeamTags.zoom_between(UNZOOMED, UNZOOMED) == 1.0, "unzoomed: 1")
	_check(TeamTags.zoom_of(null) == 1.0, "no camera: 1")

	var world := Node3D.new()
	root.add_child(world)
	var camera := Camera3D.new()
	world.add_child(camera)
	camera.current = true
	camera.set_meta(TeamTags.UNZOOMED_FOV, UNZOOMED)
	camera.fov = UNZOOMED
	var view := camera.get_viewport().get_visible_rect().size

	# Its height on screen, the objective icon's 64 pixels at the quest
	# prey's 0.0009, unzoomed and scoped.
	var full := _texture(64, 64)
	var sprite := Sprite3D.new()
	sprite.texture = full
	sprite.fixed_size = true
	world.add_child(sprite)
	var at := Vector3(0, 0, -120)
	sprite.position = at
	TeamTags.fit_marker(sprite, camera, 0.0009, Color.RED, at, true)
	var unzoomed_px := TeamTags.fixed_size_screen_height(sprite.pixel_size, 64, camera.fov, view.y)
	camera.fov = SCOPED
	_check(absf(TeamTags.zoom_of(camera) - 8.0) < 0.1, "the camera's zoom, scoped: %.2f" % TeamTags.zoom_of(camera))
	var unfitted_px := TeamTags.fixed_size_screen_height(sprite.pixel_size, 64, camera.fov, view.y)
	_check(unfitted_px > unzoomed_px * 7.5, "left as it was, scoped it's 8x the size (%.0f px vs %.0f)" % [unfitted_px, unzoomed_px])
	TeamTags.fit_marker(sprite, camera, 0.0009, Color.RED, at, true)
	var scoped_px := TeamTags.fixed_size_screen_height(sprite.pixel_size, 64, camera.fov, view.y)
	_check(absf(scoped_px - unzoomed_px) < unzoomed_px * 0.01,
			"fitted, the same height scoped as unzoomed (%.1f px vs %.1f)" % [scoped_px, unzoomed_px])
	_check(scoped_px < view.y * 0.1, "a tenth of the screen's height at most (%.1f of %.0f px)" % [scoped_px, view.y])

	# Over a body: its bottom edge (its point) at its position.
	_check(sprite.offset == Vector2(0, 32), "over a body, raised half its height (%s)" % sprite.offset)
	TeamTags.fit_marker(sprite, camera, 0.0009, Color.RED, at, false)
	_check(sprite.offset == Vector2.ZERO, "over a place, centered")

	# Scoped, right by the crosshair: faded. Away from it: not.
	TeamTags.fit_marker(sprite, camera, 0.0009, Color.RED, at, true)
	_check(sprite.modulate.a < 0.5, "scoped, over the crosshair: faded (%.2f)" % sprite.modulate.a)
	var aside := Vector3(10, 0, -120)  # half the screen's height to the right, scoped
	sprite.position = aside
	TeamTags.fit_marker(sprite, camera, 0.0009, Color.RED, aside, true)
	_check(sprite.modulate.a > 0.99, "scoped, away from the crosshair: not faded (%.2f)" % sprite.modulate.a)
	camera.fov = UNZOOMED
	sprite.position = at
	TeamTags.fit_marker(sprite, camera, 0.0009, Color.RED, at, true)
	_check(sprite.modulate.a > 0.99, "unzoomed, over the crosshair: not faded (%.2f)" % sprite.modulate.a)
	_check(TeamTags.scoped_alpha(view * 0.5, view, 1.0) == 1.0, "unzoomed: never faded")
	_check(TeamTags.scoped_alpha(view * 0.5, view, 8.0) == TeamTags.MARKER_SCOPED_ALPHA, "8x, in the middle: all the fade")

	# The hub's chevrons go through it: a bandit's at fov 9.1 drawn an eighth
	# of its unzoomed pixel size, its point over them.
	var ui: Node = HubUI.new()
	ui._world_root = world
	ui._marker_camera = camera
	camera.fov = SCOPED
	# (Uncapped, as the tracked quest's target's: the rest shrink at range,
	# checked below.)
	ui._place_marker("m1", full, 0.0009, HubUI.RED_CHEVRON, at, true, null, 0.0)
	var placed: Sprite3D = ui._marker_nodes.get("m1")
	_check(placed != null and absf(placed.pixel_size - 0.0009 / TeamTags.zoom_of(camera)) < 1e-7,
			"the hub's chevron, scoped: an eighth of its pixel size (%s)" % (placed.pixel_size if placed != null else -1.0))
	_check(placed != null and placed.offset == Vector2(0, 32), "the hub's chevron over a body: its point over them")
	_check(placed != null and placed.position == at, "where it was put")
	camera.fov = UNZOOMED
	ui._place_marker("m1", full, 0.0009, HubUI.RED_CHEVRON, at, true, null, 0.0)
	_check(placed != null and is_equal_approx(placed.pixel_size, 0.0009), "unzoomed: its pixel size as it was")
	# Every other chevron is no wider than TeamTags.CROWD_WIDTH (bug report
	# 232): 120 m off it's drawn smaller, and a scope still keeps it so.
	ui._place_marker("m2", full, 0.0009, HubUI.RED_CHEVRON, at, true)
	var capped: Sprite3D = ui._marker_nodes.get("m2")
	var capped_size := TeamTags.CROWD_WIDTH / (64.0 * 120.0)
	_check(capped != null and absf(capped.pixel_size - capped_size) < 1e-7,
			"a bandit's chevron 120 m off: %.1f m wide at most (pixel size %s)" % [TeamTags.CROWD_WIDTH, capped.pixel_size if capped != null else -1.0])
	camera.fov = SCOPED
	ui._place_marker("m2", full, 0.0009, HubUI.RED_CHEVRON, at, true)
	_check(capped != null and absf(capped.pixel_size - capped_size / TeamTags.zoom_of(camera)) < 1e-8,
			"scoped, as big on screen as unzoomed (%s)" % (capped.pixel_size if capped != null else -1.0))
	camera.fov = UNZOOMED
	ui.free()

	# A soldier's name tag and a GM's mark (GameSession): an eighth of their
	# pixel size at 8x, as they were unzoomed.
	var session := GameSession.new()  # (kept out of the tree: its own start isn't wanted here)
	session._camera = camera
	var body := Node3D.new()
	world.add_child(body)
	var soldier := {"model": body, "eye_height": 1.6}
	camera.fov = SCOPED
	var tag: Label3D = session._name_tag(soldier)
	_check(absf(tag.pixel_size - GameSession.TAG_PIXEL_SIZE / TeamTags.zoom_of(camera)) < 1e-7,
			"a name tag, scoped: an eighth of its pixel size (%s)" % tag.pixel_size)
	session._gm_tag(soldier, true, 2.7)
	var gm: Label3D = soldier["gm_tag"]
	_check(absf(gm.pixel_size - GameSession.TAG_PIXEL_SIZE / TeamTags.zoom_of(camera)) < 1e-7,
			"a GM's mark, scoped: an eighth of its pixel size (%s)" % gm.pixel_size)
	camera.fov = UNZOOMED
	_check(session._name_tag(soldier) == tag and is_equal_approx(tag.pixel_size, GameSession.TAG_PIXEL_SIZE),
			"a name tag, unzoomed again: its pixel size as it was")
	session._gm_tag(soldier, true, 2.7)
	_check(is_equal_approx(gm.pixel_size, GameSession.TAG_PIXEL_SIZE), "a GM's mark, unzoomed: as it was")
	session.free()

	world.queue_free()
	print("scoped_marker_size_test: %s" % ("all passed" if _failed == 0 else "%d failed" % _failed))
	quit(1 if _failed > 0 else 0)
