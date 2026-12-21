# Player settings: controls (rebindable, as Godot input actions), mouse,
# view and display. Saved in user://settings.cfg.
#
#   var settings := Settings.new()
#   settings.load_file()      # also applies them: input actions, window
#   Input.is_action_pressed("move_forward")
extends RefCounted

const PATH := "user://settings.cfg"
# The default keys' layout. A file saved under an older one has the actions
# REBOUND (the defaults that moved) set to today's defaults when loaded.
# 2: the bar's ten keys on 1..0, F swaps primary/sidearm, Block on Alt,
# loadouts on F1..F5, loot rolls on F6..F8.
const CONTROLS_VERSION := 2
const REBOUND := ["block", "loadout_1", "loadout_2", "loadout_3", "loadout_4", "loadout_5",
		"ability_1", "ability_2", "ability_3", "ability_4", "ability_5", "ability_6",
		"roll_need", "roll_greed", "roll_pass"]
const Lighting = preload("res://rendering/lighting.gd")

# Actions in the order the options screen lists them: name, label, default
# (a physical key, or a mouse button as "mouse:<button>").
const ACTIONS := [
	["move_forward", "Move Forward", KEY_W],
	["move_back", "Move Back", KEY_S],
	["move_left", "Strafe Left", KEY_A],
	["move_right", "Strafe Right", KEY_D],
	["sprint", "Sprint", KEY_SHIFT],
	["jump", "Jump", KEY_SPACE],
	["crouch", "Crouch / Roll", KEY_C],
	["zoom", "Zoom", KEY_Z],
	["fire", "Fire", "mouse:1"],
	["block", "Block / Parry (Melee)", KEY_ALT],
	["grenade", "Use Tactical", "mouse:2"],
	["reload", "Reload", KEY_R],
	["swap_weapon", "Swap Primary / Sidearm", KEY_F],
	# Bug report 189: the Std Ammo slot between standard rounds and special
	# (burning, cryo, ion) cells carried. U was free.
	["swap_ammo", "Swap Ammo: Standard / Special", KEY_U],
	["stow_weapon", "Stow / Draw Weapon", KEY_B],
	["toggle_view", "First / Third Person", KEY_V],
	# Battlefront's: tapped, lock the enemy ship ahead (or the next); held, clear it.
	["lock_target", "Lock Target (Starfighters)", KEY_Q],
	["scores", "Show Scores", KEY_TAB],
	["interact", "Use", KEY_E],
	["leave_queue", "Leave the Queue", KEY_X],
	["inventory", "Inventory & Loadouts", KEY_I],
	["quest_log", "Quest Log", KEY_L],
	["world_map", "Map", KEY_M],
	["professions", "Professions", KEY_K],
	["scanner", "Multi-Scanner", KEY_G],
	# (The scanner's in hand instead of a weapon: nothing to reload.)
	["scanner_pin", "Multi-Scanner: Pin Resource", KEY_R],
	["summon_mount", "Mount / Speeder", KEY_H],
	["loadout_1", "Loadout 1", KEY_F1],
	["loadout_2", "Loadout 2", KEY_F2],
	["loadout_3", "Loadout 3", KEY_F3],
	["loadout_4", "Loadout 4", KEY_F4],
	["loadout_5", "Loadout 5", KEY_F5],
	# Stage 12: the specialist kit, the datapad and companions.
	["ability_1", "Ability 1", KEY_1],
	["ability_2", "Ability 2", KEY_2],
	["ability_3", "Ability 3", KEY_3],
	["ability_4", "Ability 4", KEY_4],
	["ability_5", "Ability 5", KEY_5],
	["ability_6", "Ability 6", KEY_6],
	["ability_7", "Ability 7", KEY_7],
	["ability_8", "Ability 8", KEY_8],
	["ability_9", "Ability 9", KEY_9],
	["ability_10", "Ability 10", KEY_0],
	["datapad", "Datapad", KEY_P],
	["companion_command", "Companion: Attack / Guard / Follow", KEY_T],
	["companion_summon", "Companion: Field / Store", KEY_Y],
	["beacon_spawn", "Spawn at Squad Beacon", KEY_N],
	["cancel_action", "Cancel Action (Performance, Taming...)", KEY_J],
	# Groups: the oldest loot roll waiting on you, else a group invite.
	["roll_need", "Loot Roll: Need / Accept Invite", KEY_F6],
	["roll_greed", "Loot Roll: Greed", KEY_F7],
	["roll_pass", "Loot Roll: Pass / Decline Invite", KEY_F8],
	# A screenshot, then Report Bug with it attached (bug report 40).
	["bug_screenshot", "Report Bug with Screenshot", KEY_F9],
	# Screenshots: the HUD hidden (until pressed again or a menu opens), and an
	# admin's screen saved full size and sent for the website (no one else's).
	["hide_hud", "Hide HUD", KEY_F10],
	["site_screenshot", "Website Screenshot (admins)", KEY_F11],
	# An admin calls off the planet's city battle (asked first; the server checks too).
	["end_city_battle", "End City Battle (admins)", KEY_END],
]

var bindings := {}           # action -> physical keycode (int) or "mouse:<button>"
var mouse_sensitivity := 1.0 # times the base sensitivity
var invert_mouse := false
# Battlefront's Auto Target: in a starfighter, the first enemy ship you hit is
# locked as your target when none is.
var auto_target := true
# Aim Assist: in a space battle, a starfighter's lasers sent to meet the
# enemy ship their aim is near (core/src/aim_assist.cpp). On, as at
# Battlefront's Normal difficulty.
var aim_assist := true
# Toggle Sprint (bug report 98): a press of Sprint starts it and the next
# stops it (so does Move Back, and on foot stopping). Off: Sprint is held, as
# in Battlefront II. On foot it's the run; in a vehicle or starfighter, the boost.
var toggle_sprint := false
var field_of_view := 65.0    # degrees, vertical
var first_person := false
var fullscreen := false
var vsync := true
var ground_cover := true     # Galaxies' bushes and grass (SwgFlora); off on a slow machine (trees that stop you stay)
var lighting_quality := 2    # Lighting.LOW, MEDIUM, HIGH: shadows' reach, occlusion, volumetric haze
var master_volume := 0.8
var sfx_volume := 1.0
var music_volume := 0.65
var voice_volume := 1.0
var server_address := ""     # the last server joined ("host:port"); empty: none yet
# The specialist ability bar (SpecialistUI.resolve_bar): what the player put on
# each of its ten keys ("" leaves a key to fill itself, "-" leaves it empty),
# and the abilities they took off it, which stay off the keys left to fill.
var bar_layout := []
var bar_off := []


func _init() -> void:
	for action: Array in ACTIONS:
		bindings[action[0]] = action[2]


func load_file() -> void:
	var file := ConfigFile.new()
	if file.load(PATH) == OK:
		mouse_sensitivity = float(file.get_value("mouse", "sensitivity", mouse_sensitivity))
		invert_mouse = bool(file.get_value("mouse", "invert", invert_mouse))
		auto_target = bool(file.get_value("controls_options", "auto_target", auto_target))
		aim_assist = bool(file.get_value("controls_options", "aim_assist", aim_assist))
		toggle_sprint = bool(file.get_value("controls_options", "toggle_sprint", toggle_sprint))
		field_of_view = float(file.get_value("view", "field_of_view", field_of_view))
		first_person = bool(file.get_value("view", "first_person", first_person))
		fullscreen = bool(file.get_value("display", "fullscreen", fullscreen))
		vsync = bool(file.get_value("display", "vsync", vsync))
		ground_cover = bool(file.get_value("display", "ground_cover", ground_cover))
		lighting_quality = clampi(int(file.get_value("display", "lighting_quality", lighting_quality)), 0, 2)
		master_volume = clampf(float(file.get_value("audio", "master", master_volume)), 0.0, 1.0)
		sfx_volume = clampf(float(file.get_value("audio", "sfx", sfx_volume)), 0.0, 1.0)
		music_volume = clampf(float(file.get_value("audio", "music", music_volume)), 0.0, 1.0)
		voice_volume = clampf(float(file.get_value("audio", "voice", voice_volume)), 0.0, 1.0)
		server_address = str(file.get_value("network", "server", server_address))
		var older := int(file.get_value("controls_options", "version", 1)) < CONTROLS_VERSION
		for action: Array in ACTIONS:
			if not (older and REBOUND.has(action[0])):
				bindings[action[0]] = file.get_value("controls", action[0], bindings[action[0]])
		var layout: Variant = file.get_value("bar", "layout", bar_layout)
		var off: Variant = file.get_value("bar", "off", bar_off)
		bar_layout = (layout as Array).duplicate() if layout is Array else []
		bar_off = (off as Array).duplicate() if off is Array else []
	apply()


func save_file() -> void:
	var file := ConfigFile.new()
	file.set_value("mouse", "sensitivity", mouse_sensitivity)
	file.set_value("mouse", "invert", invert_mouse)
	file.set_value("controls_options", "auto_target", auto_target)
	file.set_value("controls_options", "aim_assist", aim_assist)
	file.set_value("controls_options", "toggle_sprint", toggle_sprint)
	file.set_value("controls_options", "version", CONTROLS_VERSION)
	file.set_value("view", "field_of_view", field_of_view)
	file.set_value("view", "first_person", first_person)
	file.set_value("display", "fullscreen", fullscreen)
	file.set_value("display", "vsync", vsync)
	file.set_value("display", "ground_cover", ground_cover)
	file.set_value("display", "lighting_quality", lighting_quality)
	file.set_value("audio", "master", master_volume)
	file.set_value("audio", "sfx", sfx_volume)
	file.set_value("audio", "music", music_volume)
	file.set_value("audio", "voice", voice_volume)
	file.set_value("network", "server", server_address)
	for action: Array in ACTIONS:
		file.set_value("controls", action[0], bindings[action[0]])
	file.set_value("bar", "layout", bar_layout)
	file.set_value("bar", "off", bar_off)
	file.save(PATH)


# Sets up the input actions from the bindings, and the window.
func apply() -> void:
	for action: Array in ACTIONS:
		var name: String = action[0]
		if not InputMap.has_action(name):
			InputMap.add_action(name)
		InputMap.action_erase_events(name)
		InputMap.action_add_event(name, event_for(bindings[name]))
	if DisplayServer.get_name() != "headless":
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_FULLSCREEN if fullscreen
				else DisplayServer.WINDOW_MODE_WINDOWED)
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_ENABLED if vsync else DisplayServer.VSYNC_DISABLED)
	Lighting.set_quality(lighting_quality)
	for pair: Array in [["Master", master_volume], ["SFX", sfx_volume], ["Music", music_volume], ["Voice", voice_volume]]:
		var idx := AudioServer.get_bus_index(pair[0])
		if idx >= 0:
			var v := clampf(float(pair[1]), 0.0, 1.0)
			AudioServer.set_bus_mute(idx, v <= 0.001)
			AudioServer.set_bus_volume_db(idx, linear_to_db(maxf(v, 0.0001)))


static func event_for(binding: Variant) -> InputEvent:
	if binding is String and str(binding).begins_with("mouse:"):
		var button := InputEventMouseButton.new()
		button.button_index = int(str(binding).substr(6)) as MouseButton
		return button
	var key := InputEventKey.new()
	key.physical_keycode = int(binding) as Key
	return key


# A binding from a pressed key or mouse button; null for other events.
static func binding_from(event: InputEvent) -> Variant:
	if event is InputEventKey and event.pressed:
		var key := event as InputEventKey
		return int(key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode)
	if event is InputEventMouseButton and event.pressed:
		return "mouse:%d" % int((event as InputEventMouseButton).button_index)
	return null


static func binding_name(binding: Variant) -> String:
	if binding is String and str(binding).begins_with("mouse:"):
		match int(str(binding).substr(6)):
			MOUSE_BUTTON_LEFT: return "Left Mouse"
			MOUSE_BUTTON_RIGHT: return "Right Mouse"
			MOUSE_BUTTON_MIDDLE: return "Middle Mouse"
			MOUSE_BUTTON_WHEEL_UP: return "Wheel Up"
			MOUSE_BUTTON_WHEEL_DOWN: return "Wheel Down"
			var other: return "Mouse %d" % other
	return OS.get_keycode_string(int(binding) as Key)


func label_of(action: String) -> String:
	for entry: Array in ACTIONS:
		if entry[0] == action:
			return entry[1]
	return action
