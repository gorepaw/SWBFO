# Shift+L hides and shows the quest tracker (the owner, 2026-12-25): the
# "quest_tracker" action ("Hide / Show Quest Tracker"), a rebindable key
# binding that carries a modifier (game/ui/settings.gd, options_view.gd).
# 1. The default: Shift+L, named "Shift+L"; Shift+L fires it and plain L
#    doesn't; plain L still fires the quest log, and game_session's
#    _quest_log_pressed is false for Shift+L (L's binding fires with Shift
#    held too) and true for L.
# 2. Binding on the Keybinds page: Shift then X (held) binds Shift+X; a
#    modifier pressed and let go alone binds it alone (Sprint on Shift as
#    before); a plain key binds as before; Escape cancels; the saved file
#    keeps the combination, and an old file without the action gets Shift+L.
# 3. The hidden state is a setting: off by default, toggled by hub_ui, saved
#    and loaded (a new session starts with it as left), and says so in the
#    feed both ways.
# 4. The hub HUD: hidden, the tracker's panel isn't shown and the free middle
#    of the screen reaches to the right edge again; the notices under the
#    minimap (status lines) stay. (The waypoint arrow is the HUD's own
#    `waypoint`, which the setting never touches.)
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const HubHud = preload("res://ui/hub_hud.gd")
const HubUI = preload("res://scenes/hub_ui.gd")
const Settings = preload("res://ui/settings.gd")
const SettingsScreen = preload("res://ui/settings_screen.gd")

const TEST_PATH := "user://quest_tracker_toggle_test.cfg"

var _failed := false


func _fail(why: String) -> void:
	push_error("quest_tracker_toggle_test: " + why)
	print("FAIL: ", why)
	_failed = true
	quit(1)


func _key(code: Key, pressed := true, shift := false) -> InputEventKey:
	var e := InputEventKey.new()
	e.physical_keycode = code
	e.keycode = code
	e.pressed = pressed
	e.shift_pressed = shift
	return e


func _process(_delta: float) -> bool:
	_run()  # (in the tree from the first frame: the screen takes the focus)
	return true


func _run() -> void:
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_PATH))
	var settings := Settings.new()
	settings.path = TEST_PATH
	settings.apply()

	# 1. The default.
	if int(settings.bindings["quest_tracker"]) != (KEY_L | KEY_MASK_SHIFT):
		return _fail("the default isn't Shift+L: %s" % settings.bindings["quest_tracker"])
	if Settings.binding_name(settings.bindings["quest_tracker"]) != "Shift+L":
		return _fail("named %s" % Settings.binding_name(settings.bindings["quest_tracker"]))
	if settings.label_of("quest_tracker") != "Hide / Show Quest Tracker":
		return _fail("label: %s" % settings.label_of("quest_tracker"))
	if not InputMap.event_is_action(_key(KEY_L, true, true), "quest_tracker"):
		return _fail("Shift+L doesn't fire the tracker")
	if InputMap.event_is_action(_key(KEY_L), "quest_tracker"):
		return _fail("plain L fires the tracker")
	if not InputMap.event_is_action(_key(KEY_L), "quest_log"):
		return _fail("plain L doesn't fire the quest log")
	var session: Node = load("res://scenes/game_session.gd").new()
	var held_l := _key(KEY_L)
	var shift_l := _key(KEY_L, true, true)
	# (The key events are matched by the input map's own actions.)
	if not session._quest_log_pressed(held_l):
		return _fail("L isn't the quest log's key")
	if session._quest_log_pressed(shift_l):
		return _fail("Shift+L opens the quest log")
	session.free()

	# 2. Binding on the page.
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		return _fail("missing hud art")
	var layer := CanvasLayer.new()
	root.add_child(layer)
	var screen := SettingsScreen.new(art)
	layer.add_child(screen)
	screen.open(settings)
	screen._on_click("page:keybinds", Vector2.ZERO)
	screen._on_click("bind:quest_tracker", Vector2.ZERO)
	screen._gui_input(_key(KEY_SHIFT))
	if screen._rebinding != "quest_tracker":
		return _fail("a Shift pressed ended the wait")
	screen._gui_input(_key(KEY_X, true, true))
	if int(settings.bindings["quest_tracker"]) != (KEY_X | KEY_MASK_SHIFT) or screen._rebinding != "":
		return _fail("Shift then X: %s" % settings.bindings["quest_tracker"])
	if not InputMap.event_is_action(_key(KEY_X, true, true), "quest_tracker") \
			or InputMap.event_is_action(_key(KEY_L, true, true), "quest_tracker"):
		return _fail("the rebound combination isn't in the action")
	if Settings.binding_name(settings.bindings["quest_tracker"]) != "Shift+X":
		return _fail("renamed %s" % Settings.binding_name(settings.bindings["quest_tracker"]))
	screen._gui_input(_key(KEY_SHIFT, false))  # (the key let go after)
	# A modifier alone, pressed and let go: itself (Sprint's default).
	screen._on_click("bind:sprint", Vector2.ZERO)
	settings.bindings["sprint"] = KEY_Q
	screen._gui_input(_key(KEY_SHIFT))
	screen._gui_input(_key(KEY_SHIFT, false))
	if int(settings.bindings["sprint"]) != KEY_SHIFT or screen._rebinding != "":
		return _fail("Shift alone: %s" % settings.bindings["sprint"])
	# A plain key as before; Escape cancels.
	screen._on_click("bind:reload", Vector2.ZERO)
	screen._gui_input(_key(KEY_T))
	if int(settings.bindings["reload"]) != KEY_T:
		return _fail("a plain key: %s" % settings.bindings["reload"])
	screen._on_click("bind:quest_tracker", Vector2.ZERO)
	screen._gui_input(_key(KEY_ESCAPE))
	if int(settings.bindings["quest_tracker"]) != (KEY_X | KEY_MASK_SHIFT) or screen._rebinding != "":
		return _fail("Escape should cancel")
	settings.bindings["quest_tracker"] = KEY_L | KEY_MASK_SHIFT
	settings.apply()

	# 3. The setting, and the toggle in hub_ui.
	if settings.quest_tracker_hidden:
		return _fail("hidden by default")
	var hub: Node = HubUI.new()
	hub._settings = settings
	var hud := HubHud.new(art)
	root.add_child(hud)
	hub._hub_hud = hud
	if hub.toggle_quest_tracker() or not settings.quest_tracker_hidden or not hud.tracker_off:
		return _fail("the first Shift+L should hide it")
	var shown := (hub._feed[hub._feed.size() - 1] as Dictionary)["text"] as String
	if shown != "Quest tracker hidden (Shift+L to show it)":
		return _fail("the notice: %s" % shown)
	# A new session: the file keeps it.
	var loaded := Settings.new()
	loaded.path = TEST_PATH
	loaded.load_file()
	if not loaded.quest_tracker_hidden or int(loaded.bindings["quest_tracker"]) != (KEY_L | KEY_MASK_SHIFT):
		return _fail("not kept: %s / %s" % [loaded.quest_tracker_hidden, loaded.bindings["quest_tracker"]])
	hub.set_tracker_hidden(false)  # (every frame: the spawn screen's flag, plus the player's)
	if not hud.tracker_off or hud.tracker_hidden:
		return _fail("set_tracker_hidden dropped the player's choice")
	if not hub.toggle_quest_tracker() or settings.quest_tracker_hidden or hud.tracker_off:
		return _fail("the second Shift+L should show it")
	shown = (hub._feed[hub._feed.size() - 1] as Dictionary)["text"] as String
	if shown != "Quest tracker shown (Shift+L to hide it)":
		return _fail("the notice: %s" % shown)
	hub.free()
	# An old file without the action keeps the default.
	var old := ConfigFile.new()
	old.set_value("controls_options", "version", Settings.CONTROLS_VERSION)
	old.set_value("controls", "move_forward", KEY_UP)
	old.save(TEST_PATH)
	var older := Settings.new()
	older.path = TEST_PATH
	older.load_file()
	if int(older.bindings["quest_tracker"]) != (KEY_L | KEY_MASK_SHIFT) or older.quest_tracker_hidden:
		return _fail("an old file: %s" % older.bindings["quest_tracker"])

	# 4. The HUD.
	hud.size = Vector2(1600, 900)
	hud.u = hud.size.y / Bf2Art.FONT_REFERENCE
	hud.tracker = {"title": "Cold Steel", "step": "Craft a Vibroblade", "line": "", "progress": "", "distance": "49 m",
			"log_key": "L"}
	hud.tracker_hidden = false
	hud.tracker_off = false
	if not hud._tracker_shown():
		return _fail("the tracker isn't shown")
	var with_tracker: float = hud._middle_bounds().y
	hud.tracker_off = true
	if hud._tracker_shown():
		return _fail("hidden, the tracker is shown")
	if hud._middle_bounds().y <= with_tracker:
		return _fail("the free middle didn't grow back")
	hud.status_lines = [{"text": "Battle for Mos Eisley", "color": Color.WHITE}]
	if (hud.status_layout()["rows"] as Array).is_empty():
		return _fail("the notices under the minimap went with the tracker")
	hud.queue_redraw()
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_PATH))
	print("quest_tracker_toggle_test: OK")
	quit(0)
