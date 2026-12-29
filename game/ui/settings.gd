# Player settings: controls (rebindable, as Godot input actions), mouse,
# view, graphics (the window, resolution and rendering) and audio. Saved in
# user://settings.cfg.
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
# 3: Block on the controller's Left Trigger (PAD_REBOUND): Use Tactical no
# longer guards with a melee weapon out, it throws (bug report 331).
const CONTROLS_VERSION := 3
const REBOUND := ["block", "loadout_1", "loadout_2", "loadout_3", "loadout_4", "loadout_5",
		"ability_1", "ability_2", "ability_3", "ability_4", "ability_5", "ability_6",
		"roll_need", "roll_greed", "roll_pass"]
const REBOUND_VERSION := 2  # (a file older than this has REBOUND's keys reset)
const PAD_REBOUND := ["block"]  # controller bindings reset in a file older than:
const PAD_REBOUND_VERSION := 3
const Lighting = preload("res://rendering/lighting.gd")
const ViewDistance = preload("res://rendering/view_distance.gd")
const FpsCounter = preload("res://ui/fps_counter.gd")
const SwgSkin = preload("res://ui/swg_skin.gd")

# Graphics: the choices OptionsView's Graphics page cycles through.
enum { WINDOWED, BORDERLESS, FULLSCREEN }
enum { VSYNC_OFF, VSYNC_ON, VSYNC_ADAPTIVE, VSYNC_FAST }
enum { UPSCALE_BILINEAR, UPSCALE_FSR, UPSCALE_FSR2 }
enum { AA_OFF, AA_FXAA, AA_SMAA, AA_TAA }
const WINDOW_MODE_NAMES := ["Windowed", "Borderless", "Fullscreen"]
const VSYNC_NAMES := ["Off", "On", "Adaptive", "Fast"]
const UPSCALER_NAMES := ["Bilinear", "FSR 1", "FSR 2"]
const AA_NAMES := ["Off", "FXAA", "SMAA", "TAA"]
# The UI skin (docs/GALAXIES_UI_SKIN.md): Battlefront II's look, or Galaxies'.
enum { SKIN_BF2, SKIN_GALAXIES }
const SKIN_NAMES := ["Battlefront II", "Galaxies"]
const MSAA_NAMES := ["Off", "2x", "4x", "8x"]
const QUALITY_NAMES := ["Low", "Medium", "High", "Ultra"]
const FILTER_NAMES := ["Off", "2x", "4x", "8x", "16x"]
const SHADOW_SIZES := [1024, 2048, 4096, 8192]  # pixels a side, of the sun's shadow atlas and the lamps'
# The frame-rate limit's stops, the last none.
const FPS_LIMITS := [30, 60, 75, 90, 120, 144, 165, 240, 360, 0]
const RENDER_SCALE_MIN := 0.5
const RENDER_SCALE_MAX := 2.0
# The UI Scale's range and step (the owner, 2026-12-26, request 303: 50% to 125%, "the UI is big").
const UI_SCALE_MIN := 0.5
const UI_SCALE_MAX := 1.25
const UI_SCALE_STEP := 0.05
# Resolutions offered, every common shape: 4:3, 5:4, 3:2, 16:10, 16:9, 21:9
# and 32:9, from 640x360 to 8K (the screen's own is added if it's not here).
# Listed smallest first by pixel count (resolutions()).
const RESOLUTIONS := [
	Vector2i(640, 360), Vector2i(640, 480), Vector2i(800, 600), Vector2i(854, 480), Vector2i(960, 540),
	Vector2i(1024, 576), Vector2i(1024, 768), Vector2i(1152, 648), Vector2i(1152, 864), Vector2i(1280, 720),
	Vector2i(1280, 800), Vector2i(1280, 960), Vector2i(1280, 1024), Vector2i(1360, 768), Vector2i(1366, 768),
	Vector2i(1400, 1050), Vector2i(1440, 900), Vector2i(1440, 1080), Vector2i(1600, 900), Vector2i(1600, 1200),
	Vector2i(1680, 1050), Vector2i(1920, 1080), Vector2i(1920, 1200), Vector2i(1920, 1440), Vector2i(2048, 1536),
	Vector2i(2160, 1440), Vector2i(2256, 1504), Vector2i(2560, 1080), Vector2i(2560, 1440), Vector2i(2560, 1600),
	Vector2i(2880, 1800), Vector2i(3000, 2000), Vector2i(3200, 1800), Vector2i(3440, 1440), Vector2i(3840, 1080),
	Vector2i(3840, 1600), Vector2i(3840, 2160), Vector2i(3840, 2400), Vector2i(5120, 1440), Vector2i(5120, 2160),
	Vector2i(5120, 2880), Vector2i(7680, 2160), Vector2i(7680, 4320),
]
# Quality presets: what each sets. A page whose settings match none shows Custom.
# High is the game's look from before the Graphics page (no anti-aliasing,
# 4x anisotropic, 4096 shadows), and the default; Low's FXAA hides its
# lower render scale's jaggies cheaply. Ultra is for a strong graphics card:
# Ultra lighting, reflections and half as far again drawn.
const PRESETS := [
	{"render_scale": 0.75, "upscaler": UPSCALE_FSR, "anti_aliasing": AA_FXAA, "msaa": 0, "shadow_quality": 0,
			"lighting_quality": 0, "texture_filtering": 0, "ground_cover": false, "view_distance": 0.75,
			"reflections": false, "bolt_lights": false},
	{"render_scale": 1.0, "upscaler": UPSCALE_BILINEAR, "anti_aliasing": AA_OFF, "msaa": 0, "shadow_quality": 1,
			"lighting_quality": 1, "texture_filtering": 1, "ground_cover": true, "view_distance": 1.0,
			"reflections": false, "bolt_lights": false},
	{"render_scale": 1.0, "upscaler": UPSCALE_BILINEAR, "anti_aliasing": AA_OFF, "msaa": 0, "shadow_quality": 2,
			"lighting_quality": 2, "texture_filtering": 2, "ground_cover": true, "view_distance": 1.0,
			"reflections": false, "bolt_lights": true},
	{"render_scale": 1.0, "upscaler": UPSCALE_BILINEAR, "anti_aliasing": AA_SMAA, "msaa": 2, "shadow_quality": 3,
			"lighting_quality": 3, "texture_filtering": 4, "ground_cover": true, "view_distance": 1.5,
			"reflections": true, "bolt_lights": true},
]
# What the presets didn't set before View Distance, Reflections, Bolt Lights
# and Ultra lighting (_carry_preset).
const PRESET_KEYS_ADDED := ["view_distance", "reflections", "bolt_lights"]
# The window's mode, size and screen last set (apply_display): set again only
# when one changes, so a keybind or a volume applied, or another scene's
# Settings loaded, doesn't snap a window the player moved or resized.
static var _display_applied := ""
# The engine's command-line flags that place or size the window (see _cmdline_controls_window).
const WINDOW_CMDLINE_FLAGS := ["--screen", "--position", "--resolution", "--windowed", "--fullscreen", "-f", "-w"]

# Actions in the order the options screen lists them: name, label, default
# (a physical key, or a mouse button as "mouse:<button>").
const ACTIONS := [  # (a key binding may carry Shift, Ctrl, Alt or Meta: BINDING_MODIFIERS)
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
	# Shift+L (the owner, 2026-12-25): a binding may carry modifiers (BINDING_MODIFIERS).
	["quest_tracker", "Hide / Show Quest Tracker", KEY_L | KEY_MASK_SHIFT],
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
	["companion_summon", "Companion: Field / Store Equipped", KEY_Y],
	["beacon_spawn", "Spawn at Squad Beacon", KEY_N],
	["cancel_action", "Cancel Action (Performance, Sampling...)", KEY_J],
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
	# The view detached from the look, to take screenshots by hand (admin report
	# 363): pressed again, attached.
	["free_camera", "Free Camera (screenshots)", KEY_O],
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
	# Block shares Zoom's trigger: a melee weapon has no zoom, a gun no guard.
	"block": "pad:a4+",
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
var rebind_modifier := KEY_NONE  # a modifier pressed while a binding waits, not yet let go (OptionsView.rebind)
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
# The quest tracker (the HUD's right-hand panel) hidden by Shift+L; kept across sessions.
var quest_tracker_hidden := false
# Graphics (OptionsView's Graphics page). The defaults are the High preset:
# the look from before the page.
var window_mode := WINDOWED  # WINDOWED, BORDERLESS (fullscreen in a borderless window) or FULLSCREEN (exclusive)
# What the game renders at (the 2D screens too). ZERO: the screen's own
# (fullscreen) or the window's size as it is (windowed). Fullscreen never
# changes the monitor's mode: another resolution is scaled to the screen
# (bars where its shape differs; above the screen's, supersampled).
# Windowed, the window takes that size, or as near as fits the screen.
var resolution := Vector2i.ZERO
var monitor := -1            # the screen to play on (0..); -1: wherever the window is
var vsync_mode := VSYNC_ON   # VSYNC_OFF, VSYNC_ON, VSYNC_ADAPTIVE, VSYNC_FAST (mailbox)
var max_fps := 0             # frames a second at most; 0: unlimited
var brightness := 1.0        # 0.5..1.5, of the 3D world only (the HUD keeps its own)
var render_scale := 1.0      # the 3D view's share of the resolution (0.5..2.0); the HUD stays sharp
var upscaler := UPSCALE_BILINEAR  # how a render scale below 1 is brought up: UPSCALE_BILINEAR, UPSCALE_FSR, UPSCALE_FSR2
var anti_aliasing := AA_OFF  # AA_OFF, AA_FXAA, AA_SMAA, AA_TAA (FSR 2 does its own)
var msaa := 0                # 0 off, 1 2x, 2 4x, 3 8x (Viewport.MSAA_*)
var shadow_quality := 2      # 0..3: the shadow maps' size (SHADOW_SIZES)
var texture_filtering := 2   # anisotropic filtering, Viewport.ANISOTROPY_*: 0 off, 1 2x, 2 4x, 3 8x, 4 16x
var show_fps := false        # the frame-rate counter (FpsCounter)
var ui_skin := SKIN_BF2      # SKIN_BF2 or SKIN_GALAXIES: the menus' and screens' look (the battle HUD stays Battlefront's)
var ui_scheme := 0           # the Galaxies skin's colour scheme: an index of SwgSkin.SCHEMES
var ui_scale := 1.0          # UI_SCALE_MIN..UI_SCALE_MAX: every screen's and the HUD's size (Bf2Art.ui_factor)
var ground_cover := true     # Galaxies' bushes and grass (SwgFlora); off on a slow machine (trees that stop you stay)
var lighting_quality := 2    # Lighting.LOW, MEDIUM, HIGH, ULTRA: shadows' reach, occlusion, volumetric haze
var view_distance := 1.0     # ViewDistance.MIN..MAX: how far props, plants, terrain detail and people's shadows reach
var reflections := false     # screen-space reflections (Lighting.reflections): wet ground and walls in the rain
var bolt_lights := true      # the nearest blaster bolts light what they pass (Lighting.bolt_lights)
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
		# (A file from before the Graphics page has Fullscreen and Vertical Sync as on/off.)
		var was_fullscreen := bool(file.get_value("display", "fullscreen", false))
		window_mode = clampi(int(file.get_value("display", "window_mode", BORDERLESS if was_fullscreen else window_mode)),
				WINDOWED, FULLSCREEN)
		var was_vsync := bool(file.get_value("display", "vsync", true))
		vsync_mode = clampi(int(file.get_value("display", "vsync_mode", VSYNC_ON if was_vsync else VSYNC_OFF)),
				VSYNC_OFF, VSYNC_FAST)
		var res: Variant = file.get_value("display", "resolution", resolution)
		resolution = res if res is Vector2i and (res == Vector2i.ZERO or (res.x >= 320 and res.y >= 200)) else Vector2i.ZERO
		monitor = int(file.get_value("display", "monitor", monitor))
		max_fps = maxi(0, int(file.get_value("display", "max_fps", max_fps)))
		brightness = clampf(float(file.get_value("display", "brightness", brightness)), 0.5, 1.5)
		render_scale = clampf(float(file.get_value("display", "render_scale", render_scale)), RENDER_SCALE_MIN, RENDER_SCALE_MAX)
		upscaler = clampi(int(file.get_value("display", "upscaler", upscaler)), UPSCALE_BILINEAR, UPSCALE_FSR2)
		anti_aliasing = clampi(int(file.get_value("display", "anti_aliasing", anti_aliasing)), AA_OFF, AA_TAA)
		msaa = clampi(int(file.get_value("display", "msaa", msaa)), 0, 3)
		shadow_quality = clampi(int(file.get_value("display", "shadow_quality", shadow_quality)), 0, 3)
		texture_filtering = clampi(int(file.get_value("display", "texture_filtering", texture_filtering)), 0, 4)
		show_fps = bool(file.get_value("display", "show_fps", show_fps))
		ui_skin = clampi(int(file.get_value("interface", "skin", ui_skin)), SKIN_BF2, SKIN_GALAXIES)
		ui_scheme = clampi(int(file.get_value("interface", "scheme", ui_scheme)), 0, SwgSkin.SCHEMES.size() - 1)
		quest_tracker_hidden = bool(file.get_value("interface", "quest_tracker_hidden", quest_tracker_hidden))
		ui_scale = clampf(snappedf(float(file.get_value("interface", "ui_scale", ui_scale)), UI_SCALE_STEP),
				UI_SCALE_MIN, UI_SCALE_MAX)
		ground_cover = bool(file.get_value("display", "ground_cover", ground_cover))
		lighting_quality = clampi(int(file.get_value("display", "lighting_quality", lighting_quality)),
				Lighting.LOW, Lighting.ULTRA)
		view_distance = clampf(float(file.get_value("display", "view_distance", view_distance)),
				ViewDistance.MIN, ViewDistance.MAX)
		reflections = bool(file.get_value("display", "reflections", reflections))
		bolt_lights = bool(file.get_value("display", "bolt_lights", bolt_lights))
		if not file.has_section_key("display", "view_distance"):
			_carry_preset()
		master_volume = clampf(float(file.get_value("audio", "master", master_volume)), 0.0, 1.0)
		sfx_volume = clampf(float(file.get_value("audio", "sfx", sfx_volume)), 0.0, 1.0)
		music_volume = clampf(float(file.get_value("audio", "music", music_volume)), 0.0, 1.0)
		voice_volume = clampf(float(file.get_value("audio", "voice", voice_volume)), 0.0, 1.0)
		server_address = str(file.get_value("network", "server", server_address))
		var version := int(file.get_value("controls_options", "version", 1))
		for action: Array in ACTIONS:
			if not (version < REBOUND_VERSION and REBOUND.has(action[0])):
				bindings[action[0]] = file.get_value("controls", action[0], bindings[action[0]])
			if version < PAD_REBOUND_VERSION and PAD_REBOUND.has(action[0]):
				continue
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
	file.set_value("display", "window_mode", window_mode)
	file.set_value("display", "resolution", resolution)
	file.set_value("display", "monitor", monitor)
	file.set_value("display", "vsync_mode", vsync_mode)
	file.set_value("display", "max_fps", max_fps)
	file.set_value("display", "brightness", brightness)
	file.set_value("display", "render_scale", render_scale)
	file.set_value("display", "upscaler", upscaler)
	file.set_value("display", "anti_aliasing", anti_aliasing)
	file.set_value("display", "msaa", msaa)
	file.set_value("display", "shadow_quality", shadow_quality)
	file.set_value("display", "texture_filtering", texture_filtering)
	file.set_value("display", "show_fps", show_fps)
	file.set_value("interface", "skin", ui_skin)
	file.set_value("interface", "scheme", ui_scheme)
	file.set_value("interface", "quest_tracker_hidden", quest_tracker_hidden)
	file.set_value("interface", "ui_scale", ui_scale)
	file.set_value("display", "ground_cover", ground_cover)
	file.set_value("display", "lighting_quality", lighting_quality)
	file.set_value("display", "view_distance", view_distance)
	file.set_value("display", "reflections", reflections)
	file.set_value("display", "bolt_lights", bolt_lights)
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
	apply_graphics()
	apply_ui_skin()
	apply_ui_scale()
	ViewDistance.set_scale(view_distance)
	Lighting.reflections = reflections
	Lighting.bolt_lights = bolt_lights
	Lighting.set_quality(lighting_quality)
	for pair: Array in [["Master", master_volume], ["SFX", sfx_volume], ["Music", music_volume], ["Voice", voice_volume]]:
		var idx := AudioServer.get_bus_index(pair[0])
		if idx >= 0:
			var v := clampf(float(pair[1]), 0.0, 1.0)
			AudioServer.set_bus_mute(idx, v <= 0.001)
			AudioServer.set_bus_volume_db(idx, linear_to_db(maxf(v, 0.0001)))


# The Galaxies skin, loaded the first time it's chosen (null if it wasn't
# exported: Battlefront's look then).
static var _swg_skin: RefCounted = null
static var _swg_skin_looked := false


# The UI skin: Battlefront's, or Galaxies' in its colour scheme, with
# Galaxies' menu sounds. Every open screen redraws in it now (Bf2Screen's
# group).
func apply_ui_skin() -> void:
	var skin: RefCounted = null
	if ui_skin == SKIN_GALAXIES:
		if not _swg_skin_looked:
			_swg_skin_looked = true
			_swg_skin = SwgSkin.load_from()
		skin = _swg_skin
		if skin != null:
			skin.set_scheme(SwgSkin.SCHEMES[clampi(ui_scheme, 0, SwgSkin.SCHEMES.size() - 1)][0])
	var art_script: GDScript = load("res://ui/bf2_art.gd")
	art_script.set_ui_skin(skin)
	var sounds: GDScript = load("res://audio/ui_sounds.gd")
	sounds.galaxies = skin != null
	var tree := Engine.get_main_loop() as SceneTree
	if tree != null:
		tree.call_group(&"ui_skinned", "queue_redraw")


# The UI Scale: every screen and the HUD redraw at it now (Bf2Art.ui_factor;
# Bf2Hud redraws every frame).
func apply_ui_scale() -> void:
	var art_script: GDScript = load("res://ui/bf2_art.gd")
	var f := clampf(ui_scale, UI_SCALE_MIN, UI_SCALE_MAX)
	if not art_script.set_ui_factor(f):
		return
	var tree := Engine.get_main_loop() as SceneTree
	if tree != null:
		tree.call_group(&"ui_skinned", "queue_redraw")


# Whether the Galaxies skin can be chosen (it was exported).
static func galaxies_skin_available() -> bool:
	return FileAccess.file_exists(SwgSkin.DIR.path_join("skin.json"))


# The graphics settings, on the main window: its mode, size and screen
# (apply_display), vsync and the frame-rate limit, the 3D view's render
# scale, upscaler, anti-aliasing and texture filtering, the shadow maps'
# size, the world's brightness and the frame-rate counter.
func apply_graphics() -> void:
	var root := _root()
	if root == null:
		return
	apply_display()
	Engine.max_fps = max_fps
	if DisplayServer.get_name() != "headless":
		DisplayServer.window_set_vsync_mode([DisplayServer.VSYNC_DISABLED, DisplayServer.VSYNC_ENABLED,
				DisplayServer.VSYNC_ADAPTIVE, DisplayServer.VSYNC_MAILBOX][vsync_mode])
	root.scaling_3d_mode = [Viewport.SCALING_3D_MODE_BILINEAR, Viewport.SCALING_3D_MODE_FSR,
			Viewport.SCALING_3D_MODE_FSR2][upscaler]
	root.scaling_3d_scale = effective_render_scale()
	# FSR 2 smooths edges itself (temporally): the others are left off under it.
	var fsr2 := upscaler == UPSCALE_FSR2
	root.screen_space_aa = Viewport.SCREEN_SPACE_AA_DISABLED if fsr2 else [Viewport.SCREEN_SPACE_AA_DISABLED,
			Viewport.SCREEN_SPACE_AA_FXAA, Viewport.SCREEN_SPACE_AA_SMAA, Viewport.SCREEN_SPACE_AA_DISABLED][anti_aliasing]
	root.use_taa = anti_aliasing == AA_TAA and not fsr2
	root.msaa_3d = [Viewport.MSAA_DISABLED, Viewport.MSAA_2X, Viewport.MSAA_4X, Viewport.MSAA_8X][msaa]
	# (Galaxies' terrain, its buildings' and creatures' textures and Battlefront's
	# water sample anisotropically: they sharpen at a glancing angle.)
	root.anisotropic_filtering_level = [Viewport.ANISOTROPY_DISABLED, Viewport.ANISOTROPY_2X, Viewport.ANISOTROPY_4X,
			Viewport.ANISOTROPY_8X, Viewport.ANISOTROPY_16X][texture_filtering]
	var shadows: int = SHADOW_SIZES[shadow_quality]
	if root.positional_shadow_atlas_size != shadows:
		RenderingServer.directional_shadow_atlas_set_size(shadows, true)
		root.positional_shadow_atlas_size = shadows
	Lighting.set_brightness(brightness)
	FpsCounter.show_on(root, show_fps)


# The window's mode, screen and size, and the resolution rendered at (the
# root viewport's content scale): when one changed since it was last set.
func apply_display(cmdline: PackedStringArray = OS.get_cmdline_args()) -> void:
	if DisplayServer.get_name() == "headless" or _cmdline_controls_window(cmdline):
		return
	var key := "%d %s %d" % [window_mode, resolution, monitor]
	if key == _display_applied:
		return
	_display_applied = key
	var root := _root()
	if monitor >= 0 and monitor < DisplayServer.get_screen_count() and DisplayServer.window_get_current_screen() != monitor:
		DisplayServer.window_set_current_screen(monitor)
	var mode: DisplayServer.WindowMode = [DisplayServer.WINDOW_MODE_WINDOWED, DisplayServer.WINDOW_MODE_FULLSCREEN,
			DisplayServer.WINDOW_MODE_EXCLUSIVE_FULLSCREEN][window_mode]
	if DisplayServer.window_get_mode() != mode:
		DisplayServer.window_set_mode(mode)
	var render := Vector2i.ZERO  # ZERO: the window's own size
	if window_mode == WINDOWED:
		if resolution != Vector2i.ZERO:
			var screen := DisplayServer.window_get_current_screen()
			var frame := DisplayServer.window_get_size_with_decorations() - DisplayServer.window_get_size()
			var fit := window_fit(resolution, DisplayServer.screen_get_usable_rect(screen).size - frame)
			root.size = fit
			root.move_to_center()
			if fit != resolution:
				render = resolution
	elif resolution != Vector2i.ZERO and resolution != screen_size():
		render = resolution
	if render == Vector2i.ZERO:
		root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
		root.content_scale_size = Vector2i.ZERO
	else:
		# Rendered at that size and stretched to the window, bars where its
		# shape differs (the Battlefront screens lay out by the height).
		root.content_scale_mode = Window.CONTENT_SCALE_MODE_VIEWPORT
		root.content_scale_aspect = Window.CONTENT_SCALE_ASPECT_KEEP
		root.content_scale_size = render


# Whether the command line decides where and how big the window is (--screen,
# --position, --resolution, --windowed, --fullscreen, -f, -w). Agents and tests
# open windows on the second monitor that way, and the saved display settings
# (applied after startup) would otherwise move them to the saved monitor, mode
# and size. Players never pass these, so for them the settings rule. (Only the
# engine's own arguments count: the ones after "--" are the game's.)
static func _cmdline_controls_window(cmdline: PackedStringArray = OS.get_cmdline_args()) -> bool:
	for arg in cmdline:
		for flag in WINDOW_CMDLINE_FLAGS:
			if arg == flag or arg.begins_with(flag + "="):
				return true
	return false


# The render scale as applied: FSR 1 and 2 only scale up (at most 1).
func effective_render_scale() -> float:
	return render_scale if upscaler == UPSCALE_BILINEAR else minf(render_scale, 1.0)


# The largest size of `wanted`'s shape that fits `room` (`wanted` if it does).
static func window_fit(wanted: Vector2i, room: Vector2i) -> Vector2i:
	if wanted.x <= room.x and wanted.y <= room.y or room.x <= 0 or room.y <= 0:
		return wanted
	var scale := minf(float(room.x) / wanted.x, float(room.y) / wanted.y)
	return Vector2i(maxi(1, floori(wanted.x * scale)), maxi(1, floori(wanted.y * scale)))


# The screen's own resolution (the one played on); 1920x1080 with no screen.
static func screen_size() -> Vector2i:
	if DisplayServer.get_name() == "headless":
		return Vector2i(1920, 1080)
	var size := DisplayServer.screen_get_size(DisplayServer.window_get_current_screen())
	return size if size.x > 0 and size.y > 0 else Vector2i(1920, 1080)


# The resolutions the Graphics page offers: RESOLUTIONS and the screen's own,
# smallest first by pixel count.
static func resolutions() -> Array[Vector2i]:
	var out: Array[Vector2i] = []
	out.assign(RESOLUTIONS)
	var native := screen_size()
	if not out.has(native):
		out.append(native)
	out.sort_custom(func(a: Vector2i, b: Vector2i) -> bool:
		return a.x * a.y < b.x * b.y or (a.x * a.y == b.x * b.y and a.x < b.x))
	return out


# The resolution rendered at now: the one chosen, else the screen's
# (fullscreen) or the window's (windowed).
func shown_resolution() -> Vector2i:
	if resolution != Vector2i.ZERO:
		return resolution
	if window_mode == WINDOWED and DisplayServer.get_name() != "headless":
		return DisplayServer.window_get_size()
	return screen_size()


# Where `size` stands in `list`: its own place, else the nearest by pixel count.
static func resolution_index(list: Array[Vector2i], size: Vector2i) -> int:
	var at := list.find(size)
	if at >= 0:
		return at
	var best := 0
	for i in list.size():
		if absi(list[i].x * list[i].y - size.x * size.y) < absi(list[best].x * list[best].y - size.x * size.y):
			best = i
	return best


# A resolution's shape: "16:9", "21:9" (any ultrawide from 2.3:1 to 2.45:1),
# else its ratio ("1.85:1").
static func aspect_name(size: Vector2i) -> String:
	if size.y <= 0:
		return ""
	var ratio := float(size.x) / size.y
	for shape: Array in [[1.25, "5:4"], [4.0 / 3.0, "4:3"], [1.5, "3:2"], [1.6, "16:10"], [16.0 / 9.0, "16:9"],
			[32.0 / 9.0, "32:9"]]:
		if absf(ratio - float(shape[0])) < 0.02:
			return shape[1]
	if ratio > 2.3 and ratio < 2.45:
		return "21:9"
	return "%.2f:1" % ratio


# What the resolution does on this screen, for the Graphics page: its shape
# and whether it's the screen's own, scaled, supersampled or letterboxed.
func resolution_note() -> String:
	var size := shown_resolution()
	var shape := aspect_name(size)
	var native := screen_size()
	if window_mode == WINDOWED:
		if resolution == Vector2i.ZERO:
			return shape + ", the window's size"
		var frame := Vector2i(16, 40)  # (about a window's frame, for the note)
		if DisplayServer.get_name() != "headless":
			frame = DisplayServer.window_get_size_with_decorations() - DisplayServer.window_get_size()
			native = DisplayServer.screen_get_usable_rect(DisplayServer.window_get_current_screen()).size
		if window_fit(size, native - frame) != size:
			return shape + ", too big for a window: scaled down"
		return shape + " window"
	if size == native:
		return shape + ", your screen's own"
	var bars := "" if aspect_name(native) == shape else ", with bars"
	if size.x > native.x or size.y > native.y:
		return shape + ", supersampled" + bars
	return shape + ", scaled up" + bars


# The quality preset the settings match (0 Low .. 3 Ultra), or -1 (Custom).
func preset_index() -> int:
	for i in PRESETS.size():
		if _matches(PRESETS[i]):
			return i
	return -1


func _matches(preset: Dictionary) -> bool:
	for key: String in preset:
		var want: Variant = preset[key]
		var same: bool = is_equal_approx(float(get(key)), want) if want is float else get(key) == want
		if not same:
			return false
	return true


# A file from before View Distance, Reflections, Bolt Lights and Ultra
# lighting: on a preset then (as it was: no new keys, Ultra on High
# lighting), it's on that preset as it is now, so a player who'd picked
# Ultra gets the new Ultra.
func _carry_preset() -> void:
	for i in PRESETS.size():
		var was: Dictionary = (PRESETS[i] as Dictionary).duplicate()
		for key: String in PRESET_KEYS_ADDED:
			was.erase(key)
		was["lighting_quality"] = mini(int(was["lighting_quality"]), Lighting.HIGH)
		if _matches(was):
			apply_preset(i)
			return


func apply_preset(index: int) -> void:
	var preset: Dictionary = PRESETS[clampi(index, 0, PRESETS.size() - 1)]
	for key: String in preset:
		set(key, preset[key])


static func _root() -> Window:
	var tree := Engine.get_main_loop() as SceneTree
	return tree.root if tree != null else null


# A keyboard binding's event; null for none ("").
static func event_for(binding: Variant) -> InputEvent:
	if binding is String and str(binding) == "":
		return null
	if binding is String and str(binding).begins_with("mouse:"):
		var button := InputEventMouseButton.new()
		button.button_index = int(str(binding).substr(6)) as MouseButton
		return button
	var key := InputEventKey.new()
	var code := int(binding)
	key.physical_keycode = (code & KEY_CODE_MASK) as Key
	key.shift_pressed = (code & KEY_MASK_SHIFT) != 0
	key.ctrl_pressed = (code & KEY_MASK_CTRL) != 0
	key.alt_pressed = (code & KEY_MASK_ALT) != 0
	key.meta_pressed = (code & KEY_MASK_META) != 0
	return key


# The modifiers a key binding may carry (OR'd into the keycode, as Godot's
# own shortcuts do): the binding then fires only while they're held, and a
# plain binding on the same key (L, the quest log) still fires with them held,
# so a handler of a plain key checks the modified one first (game_session).
const BINDING_MODIFIERS := KEY_MASK_SHIFT | KEY_MASK_CTRL | KEY_MASK_ALT | KEY_MASK_META


# Whether `key` is itself a modifier (Shift, Ctrl, Alt, Meta): alone, it's a
# binding of its own (Sprint on Shift), never a modifier of a binding.
static func is_modifier_key(key: int) -> bool:
	return key == KEY_SHIFT or key == KEY_CTRL or key == KEY_ALT or key == KEY_META


# A binding from a pressed key or mouse button; null for other events. A key
# pressed with Shift, Ctrl, Alt or Meta held is that combination ("Shift+L").
static func binding_from(event: InputEvent) -> Variant:
	if event is InputEventKey and event.pressed:
		var key := event as InputEventKey
		var code := int(key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode)
		if is_modifier_key(code):
			return code
		return code | (int(key.get_modifiers_mask()) & BINDING_MODIFIERS)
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
