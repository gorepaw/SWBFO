# Bug report 243: "cant actually click into the search function". The crafting
# station's Workbench search was hidden and shown again by every repaint (and the
# snapshot refresh repaints constantly), and a hidden control drops its focus.
# This clicks the field through the viewport as the mouse would, checks it takes
# focus and keeps it across repaints, types into it (the list filters), and
# checks Escape and a click elsewhere let go of it.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")

var _screen: WorkbenchScreen
var _every := 0
var _frames := 0


func _initialize() -> void:
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	assert(store.load_professions(ProjectSettings.globalize_path("res://professions/professions.ini")) == OK)
	assert(store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK)
	assert(store.load_crafting(ProjectSettings.globalize_path("res://crafting/resources.ini"),
			ProjectSettings.globalize_path("res://crafting/schematics.ini")) == OK)
	_screen = WorkbenchScreen.new(art)
	root.add_child(_screen)
	# (A headless window is 64 px square: lay the screen out at 1280x720 by hand.)
	_screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_screen.position = Vector2.ZERO
	_screen.size = Vector2(1280, 720)
	_screen.store = store
	_screen.catalog = store.get_catalog()
	_screen.resources = store.get_resources()
	_screen.schematics = store.get_schematics()
	_screen.open_screen("weapon", "Weapon Crafting Station")
	_every = _screen._filtered_schematics().size()


func _fail(msg: String) -> void:
	printerr("workbench_search_focus: FAIL %s" % msg)
	quit(1)


func _focused() -> Control:
	return root.gui_get_focus_owner()


func _mouse(at: Vector2, pressed: bool) -> void:
	var motion := InputEventMouseMotion.new()
	motion.position = at
	motion.global_position = at
	root.push_input(motion)
	var ev := InputEventMouseButton.new()
	ev.position = at
	ev.global_position = at
	ev.button_index = MOUSE_BUTTON_LEFT
	ev.pressed = pressed
	ev.button_mask = MOUSE_BUTTON_MASK_LEFT if pressed else 0
	root.push_input(ev)


func _click(at: Vector2) -> void:
	_mouse(at, true)
	_mouse(at, false)


func _type(ch: String, code: Key) -> void:
	for pressed in [true, false]:
		var ev := InputEventKey.new()
		ev.keycode = code
		ev.physical_keycode = code
		ev.unicode = ch.unicode_at(0)
		ev.pressed = pressed
		root.push_input(ev)


func _process(_delta: float) -> bool:
	_frames += 1
	var edit: LineEdit = _screen._search_edit
	match _frames:
		4:
			# (Drawn: the field is placed and shown on the Workbench tab.)
			if not edit.is_visible_in_tree() or edit.size.x < 50.0:
				_fail("the search field isn't shown: visible=%s size=%s screen=%s u=%s" % [edit.is_visible_in_tree(), edit.size, _screen.size, _screen.u])
				return true
			if _every <= 3:
				_fail("too few schematics to filter: %d" % _every)
				return true
			_click(edit.get_global_rect().get_center())
		5:
			if _focused() != edit:
				_fail("clicking the search field didn't focus it (focus: %s)" % [_focused()])
				return true
			# The snapshot refresh repaints the open screen over and over.
			_screen.queue_redraw()
		6:
			_screen.queue_redraw()
		7:
			if _focused() != edit:
				_fail("a repaint took the search field's focus")
				return true
			# Typed keys go to the field, and the list narrows to what they spell.
			_type("d", KEY_D)
			_type("l", KEY_L)
			_type("t", KEY_T)
			if edit.text != "dlt":
				_fail("typing into the field gave '%s'" % edit.text)
				return true
			var found: Array = _screen._filtered_schematics()
			if found.is_empty() or found.size() >= _every:
				_fail("the list didn't filter: %d of %d" % [found.size(), _every])
				return true
		10:
			if _focused() != edit:
				_fail("typing and repainting took the search field's focus")
				return true
			# Escape lets go of it (the screen stays open).
			var esc := InputEventKey.new()
			esc.keycode = KEY_ESCAPE
			esc.physical_keycode = KEY_ESCAPE
			esc.pressed = true
			root.push_input(esc)
			if _focused() == edit or not _screen.visible:
				_fail("Escape didn't drop the field's focus (focus: %s)" % [_focused()])
				return true
			_click(edit.get_global_rect().get_center())
		11:
			if _focused() != edit:
				_fail("the field didn't take focus a second time")
				return true
			# A click elsewhere on the screen lets go of it too.
			_click(Vector2(6, 6))
		12:
			if _focused() == edit:
				_fail("a click elsewhere left the field focused")
				return true
			# Another tab hides it; the Workbench tab shows it again.
			_screen._on_click("tab:vault", Vector2.ZERO)
			_screen.queue_redraw()
		14:
			if edit.is_visible_in_tree():
				_fail("the search field shows on the Material Vault tab")
				return true
			_screen._on_click("tab:workbench", Vector2.ZERO)
			_screen.queue_redraw()
		16:
			if not edit.is_visible_in_tree():
				_fail("the search field didn't come back on the Workbench tab")
				return true
			print("workbench_search_focus: OK")
			quit(0)
			return true
	return false
