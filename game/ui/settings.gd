# Player settings: controls (rebindable, as Godot input actions), mouse,
# view and display. Saved in user://settings.cfg.
# Each action has a keyboard or mouse binding and a controller one (a
# gamepad's or joystick's button, stick or trigger: bug report 201).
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
	# Turning by a stick or keys (bug report 201): no keys by default, the
	# controller's right stick (PAD_DEFAULTS). The mouse turns as before.
	["look_up", "Look Up", ""],
	["look_down", "Look Down", ""],
	["look_left", "Look Left", ""],
	["look_right", "Look Right", ""],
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

# Controller bindings, beside the keyboard ones (bug report 201), as strings:
#   "pad:b<button>"          a gamepad's button (Godot's JoyButton numbers)
#   "pad:a<axis>+" or "-"    a gamepad's stick pushed one way, or a trigger
#                            (JoyAxis numbers: 0/1 left stick, 2/3 right, 4/5 triggers)
#   "joy:b<button>", "joy:a<axis>+"  the same from a joystick or HOTAS that
#                            Godot has no gamepad layout for (named by number)
#   ""                       none
# Every binding matches that input on any controller attached. The defaults
# are a console shooter's layout (docs/CONTROLLER.md has it as a table);
# actions not listed have none.
const PAD_DEFAULTS := {
	"move_forward": "pad:a1-", "move_back": "pad:a1+", "move_left": "pad:a0-", "move_right": "pad:a0+",
	"look_up": "pad:a3-", "look_down": "pad:a3+", "look_left": "pad:a2-", "look_right": "pad:a2+",
	"sprint": "pad:b7", "jump": "pad:b0", "crouch": "pad:b1", "zoom": "pad:a4+", "fire": "pad:a5+",
	"grenade": "pad:b10", "reload": "pad:b2", "interact": "pad:b3", "swap_weapon": "pad:b9",
	"toggle_view": "pad:b8", "lock_target": "pad:b11", "swap_ammo": "pad:b12",
	"stow_weapon": "pad:b13", "summon_mount": "pad:b14", "scores": "pad:b4",
}
# How far a stick or trigger is pushed before its action counts (0..1): past
# it the action's strength runs from 0 to 1, so movement on a stick is analog.
const PAD_DEADZONE := 0.25
# Binding a stick or trigger takes a push this far, and this far from where
# the axis sat when the binding began (a joystick's throttle rests at one end).
const PAD_CAPTURE := 0.6
const GAMEPAD_BUTTONS := ["A / Cross", "B / Circle", "X / Square", "Y / Triangle", "Back / Share",
		"Guide", "Start / Options", "Left Stick Click", "Right Stick Click", "Left Bumper / L1",
		"Right Bumper / R1", "D-Pad Up", "D-Pad Down", "D-Pad Left", "D-Pad Right", "Capture",
		"Paddle 1", "Paddle 2", "Paddle 3", "Paddle 4", "Touchpad"]
const GAMEPAD_AXES := [["Left Stick Left", "Left Stick Right"], ["Left Stick Up", "Left Stick Down"],
		["Right Stick Left", "Right Stick Right"], ["Right Stick Up", "Right Stick Down"],
		["Left Trigger", "Left Trigger"], ["Right Trigger", "Right Trigger"]]

var path := PATH             # (a test saves elsewhere)
var bindings := {}           # action -> physical keycode (int), "mouse:<button>" or "" (none)
var pad_bindings := {}       # action -> a controller binding (above) or ""
var pad_rest := {}           # "<device>:<axis>" -> where each axis sat when a rebinding began (axes_at_rest)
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
# Your own name over your head as others see theirs (bug report 202), in third
# person only: from your eyes it would stand in the view.
var show_own_name := false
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
		pad_bindings[action[0]] = str(PAD_DEFAULTS.get(action[0], ""))


func load_file() -> void:
	var file := ConfigFile.new()
	if file.load(path) == OK:
		mouse_sensitivity = float(file.get_value("mouse", "sensitivity", mouse_sensitivity))
		invert_mouse = bool(file.get_value("mouse", "invert", invert_mouse))
		auto_target = bool(file.get_value("controls_options", "auto_target", auto_target))
		aim_assist = bool(file.get_value("controls_options", "aim_assist", aim_assist))
		toggle_sprint = bool(file.get_value("controls_options", "toggle_sprint", toggle_sprint))
		field_of_view = float(file.get_value("view", "field_of_view", field_of_view))
		first_person = bool(file.get_value("view", "first_person", first_person))
		show_own_name = bool(file.get_value("view", "show_own_name", show_own_name))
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
			# (A file from before controller bindings has none: the defaults stay.)
			var pad: Variant = file.get_value("controls_pad", action[0], pad_bindings[action[0]])
			if pad is String and (pad == "" or pad_event(pad) != null):
				pad_bindings[action[0]] = pad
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
	file.set_value("view", "show_own_name", show_own_name)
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
		file.set_value("controls_pad", action[0], pad_bindings.get(action[0], ""))
	file.set_value("bar", "layout", bar_layout)
	file.set_value("bar", "off", bar_off)
	file.save(path)


# Sets up the input actions from the bindings, and the window.
func apply() -> void:
	for action: Array in ACTIONS:
		var name: String = action[0]
		if not InputMap.has_action(name):
			InputMap.add_action(name)
		InputMap.action_erase_events(name)
		InputMap.action_set_deadzone(name, PAD_DEADZONE)
		var key := event_for(bindings.get(name, ""))
		if key != null:
			InputMap.action_add_event(name, key)
		var pad := pad_event(str(pad_bindings.get(name, "")))
		if pad != null:
			InputMap.action_add_event(name, pad)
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


# A keyboard binding's event; null for none ("").
static func event_for(binding: Variant) -> InputEvent:
	if binding is String and str(binding) == "":
		return null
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
	if binding is String and str(binding) == "":
		return "Unbound"
	if binding is String and (str(binding).begins_with("pad:") or str(binding).begins_with("joy:")):
		return pad_name(str(binding))
	if binding is String and str(binding).begins_with("mouse:"):
		match int(str(binding).substr(6)):
			MOUSE_BUTTON_LEFT: return "Left Mouse"
			MOUSE_BUTTON_RIGHT: return "Right Mouse"
			MOUSE_BUTTON_MIDDLE: return "Middle Mouse"
			MOUSE_BUTTON_WHEEL_UP: return "Wheel Up"
			MOUSE_BUTTON_WHEEL_DOWN: return "Wheel Down"
			var other: return "Mouse %d" % other
	return OS.get_keycode_string(int(binding) as Key)


# A controller binding's event, matching that input on any controller; null
# for none or one that doesn't parse.
static func pad_event(binding: String) -> InputEvent:
	var parts := _pad_parts(binding)
	if parts.is_empty():
		return null
	if parts[1] == "b":
		var button := InputEventJoypadButton.new()
		button.device = -1  # (InputMap: any device)
		button.button_index = int(parts[2]) as JoyButton
		button.pressed = true
		return button
	var motion := InputEventJoypadMotion.new()
	motion.device = -1
	motion.axis = int(parts[2]) as JoyAxis
	motion.axis_value = 1.0 if parts[3] == "+" else -1.0
	return motion


# [kind "pad"/"joy", "b"/"a", index, sign "+"/"-"/""]; [] if it isn't one.
static func _pad_parts(binding: String) -> Array:
	var kind := binding.left(4)
	if not (kind == "pad:" or kind == "joy:") or binding.length() < 6:
		return []
	var what := binding.substr(4, 1)
	var rest := binding.substr(5)
	var way := ""
	if what == "a":
		way = rest.right(1)
		rest = rest.left(-1)
		if not (way == "+" or way == "-"):
			return []
	elif what != "b":
		return []
	if not rest.is_valid_int() or int(rest) < 0 or int(rest) >= (JOY_AXIS_MAX if what == "a" else JOY_BUTTON_MAX):
		return []
	return [kind.left(3), what, int(rest), way]


# A controller binding as the keybinds page shows it: "A / Cross", "Right
# Trigger", "Left Stick Up"; a joystick's by number, counted from 1 as
# Windows' Game Controllers panel counts them ("Joystick Button 5", "Axis 3+").
static func pad_name(binding: String) -> String:
	var parts := _pad_parts(binding)
	if parts.is_empty():
		return "Unbound"
	var index: int = parts[2]
	if parts[0] == "pad":
		if parts[1] == "b":
			return GAMEPAD_BUTTONS[index] if index < GAMEPAD_BUTTONS.size() else "Button %d" % index
		if index < GAMEPAD_AXES.size():
			return GAMEPAD_AXES[index][1 if parts[3] == "+" else 0]
	if parts[1] == "b":
		return "Joystick Button %d" % (index + 1)
	return "Axis %d%s" % [index + 1, parts[3]]


# A controller binding from a controller's input while one is being bound:
# a button pressed, or a stick or trigger pushed past PAD_CAPTURE (and that
# far from where it sat at `rest`, axes_at_rest's). Null for anything else.
# A gamepad Godot knows the layout of gives "pad:", any other "joy:".
static func pad_binding_from(event: InputEvent, rest := {}) -> Variant:
	if event is InputEventJoypadButton and event.pressed:
		var button := event as InputEventJoypadButton
		return "%s:b%d" % [_pad_kind(button.device), int(button.button_index)]
	if event is InputEventJoypadMotion:
		var motion := event as InputEventJoypadMotion
		var was := float(rest.get("%d:%d" % [motion.device, int(motion.axis)], 0.0))
		if absf(motion.axis_value) >= PAD_CAPTURE and absf(motion.axis_value - was) >= PAD_CAPTURE:
			return "%s:a%d%s" % [_pad_kind(motion.device), int(motion.axis), "+" if motion.axis_value > 0.0 else "-"]
	return null


static func _pad_kind(device: int) -> String:
	return "pad" if Input.is_joy_known(device) else "joy"


# Where every attached controller's axes sit now, for pad_binding_from.
static func axes_at_rest() -> Dictionary:
	var out := {}
	for device: int in Input.get_connected_joypads():
		for axis in JOY_AXIS_MAX:
			out["%d:%d" % [device, axis]] = Input.get_joy_axis(device, axis as JoyAxis)
	return out


func label_of(action: String) -> String:
	for entry: Array in ACTIONS:
		if entry[0] == action:
			return entry[1]
	return action
