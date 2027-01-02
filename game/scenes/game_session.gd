# Playable game session scene: runs a hub or conquest match client (and
# optional local server), using PlayerAppearance for all 10 species, HubUI,
# BattleUI, and PauseMenu. Launched either from MainMenu or net_demo.gd.
class_name GameSession
extends Node3D

const TerrainTool = preload("res://tools/render_terrain.gd")
const Terrain3DBake = preload("res://tools/terrain3d_bake.gd")
const SwgTerrainStreamer = preload("res://rendering/swg_terrain_streamer.gd")
const SwgFlora = preload("res://rendering/swg_flora.gd")
const ActionLooks = preload("res://rendering/action_looks.gd")
const GigAudience = preload("res://rendering/gig_audience.gd")  # a gig's person applauds (bug reports 114, 115)
const ForceLightning = preload("res://rendering/force_lightning.gd")
const TeamTags = preload("res://rendering/team_tags.gd")  # (its LAYER: F10 hides what's on it)
const OverheadStack = preload("res://rendering/overhead_stack.gd")  # what's over a head, one stack each (bug report 232)
const ThrownSabers = preload("res://rendering/thrown_sabers.gd")
const NpcSpecials = preload("res://rendering/npc_specials.gd")
# A combat NPC that gave up (GameServer::surrendered_pose).
const SURRENDERED_POSE := 3
const DEAD_PERSON_POSE := 7  # a hub person lying dead (core/hub.h's hub_pose_dead)
# A creature's special attacks (core/npc_special.h: pose_special_1, _2,
# pose_ranged): the clip each plays (swgtool export-people).
const CREATURE_SPECIAL_CLIPS := {4: "special_1", 5: "special_2", 6: "ranged"}
const TATOOINE_SKY = preload("res://rendering/tatooine_sky.gdshader")
const SwgBuilding = preload("res://rendering/swg_building.gd")
const RoomLights = preload("res://rendering/room_lights.gd")  # who's in a room lit by its lights
const BakedLights = preload("res://rendering/baked_lights.gd")  # laser fire and explosions on Battlefront's baked ground and buildings
const FloorPlan = preload("res://ui/floor_plan.gd")  # a building's plan on the radar and the map while we're in it
const ShipLights = preload("res://rendering/ship_lights.gd")  # what's inside a capital ship lit by its light
const ChatPanel = preload("res://ui/chat_panel.gd")
const GroupHud = preload("res://ui/group_hud.gd")
const CityBattleHud = preload("res://ui/city_battle_hud.gd")
const FpsCounter = preload("res://ui/fps_counter.gd")
const CityBattlePosts = preload("res://rendering/city_battle_posts.gd")
const ChatBubbles = preload("res://ui/chat_bubbles.gd")
const Bf2Map = preload("res://rendering/bf2_map.gd")
const CapitalShips = preload("res://rendering/capital_ships.gd")  # Orbital Assault's
const WorkerTasks = preload("res://rendering/worker_tasks.gd")
const Weather = preload("res://rendering/weather.gd")  # Stage 11: rain, sand, snow, ash, mist
const Lighting = preload("res://rendering/lighting.gd")  # shadows, occlusion, haze (docs/LIGHTING.md)
const SwgCity = preload("res://rendering/swg_city.gd")
const PeopleLooks = preload("res://rendering/people_looks.gd")  # civilians' fixed colours (the Roster Editor's)
const StructuresView = preload("res://rendering/structures_view.gd")  # player structures (docs/HOUSING.md)
const VillagersView = preload("res://rendering/villagers_view.gd")  # the villagers in them (H11)
const PlacementMode = preload("res://ui/placement_mode.gd")  # a deed being placed
const HubEditor = preload("res://ui/hub_editor.gd")  # /edit: the hub's placed things moved (docs/HUB_EDITOR.md)
const DecorView = preload("res://rendering/decor_view.gd")  # decor in player structures (docs/HOUSING.md, Part 2)
const DecorateMode = preload("res://ui/decorate_mode.gd")  # decorating one
const SwgWater = preload("res://rendering/swg_water.gd")
const PerfSwitches = preload("res://rendering/perf_switches.gd")  # admin report 258's A/B
const ViewDistance = preload("res://rendering/view_distance.gd")  # the player's View Distance
const ClientLists = preload("res://scenes/client_lists.gd")  # the client's lists, built once a frame
const NATIVES_TEAM := 2  # a battlefield's natives (core::natives_team)
const Soldier = preload("res://rendering/soldier.gd")
const PlayerAppearance = preload("res://rendering/player_appearance.gd")
const Pickups = preload("res://rendering/pickups.gd")
const Vehicles = preload("res://rendering/vehicles.gd")
# Riding a hover vehicle (a speeder bike), where the rider's feet go in its
# model's space: crouched on it (ASSUMPTION: by eye; Battlefront poses its
# riders with their own clips, not read yet).
const RIDER_SEAT := Vector3(0, -0.5, -0.25)
const WALKER_RIDER_FALLBACK := "human_drive"  # an open walker's rider whose body lacks its pose
const SHIP_TAG_OVER := 2.0  # m over a starfighter's top its insignia stands (ASSUMPTION)
const VEHICLE_TAG_OVER := 1.0  # ...and any other vehicle's (bug report 126; ASSUMPTION)
const VEHICLE_TAG_LOWEST := 3.3  # m: a ground vehicle's at least, over an open seat's rider's head (a soldier's is 2.25)
const Bf2Effects = preload("res://rendering/bf2_effects.gd")
const Bf2Audio = preload("res://audio/bf2_audio.gd")
const UiSounds = preload("res://audio/ui_sounds.gd")
const MeleeSounds = preload("res://audio/melee_sounds.gd")
const BodyVoices = preload("res://audio/body_voices.gd")  # who sounds like what, hurt or dying
const WorldAudio = preload("res://audio/world_audio.gd")
const MusicPlayer = preload("res://audio/music_player.gd")  # the music, for the whole run
const CantinaLights = preload("res://rendering/cantina_lights.gd")
const CantinaLife = preload("res://rendering/cantina_life.gd")  # a cantina's patrons, client-only
const Settings = preload("res://ui/settings.gd")
const PauseMenu = preload("res://ui/pause_menu.gd")
const HubUI = preload("res://scenes/hub_ui.gd")
const BattleUI = preload("res://scenes/battle_ui.gd")
const SpecialistUIScript = preload("res://scenes/specialist_ui.gd")  # Stage 12
const LoadingScreen = preload("res://ui/loading_screen.gd")
const ExitScreen = preload("res://ui/exit_screen.gd")
const Bf2Art = preload("res://ui/bf2_art.gd")
const CameraBoom = preload("res://scenes/camera_boom.gd")  # third person in tight spaces (admin report 284)
const FreeCamera = preload("res://scenes/free_camera.gd")  # detached for screenshots (admin report 363)

const HUD_DIR := "res://imported_assets/hud"
const EFFECTS_DIR := "res://imported_assets/effects"
const AUDIO_DIR := "res://imported_assets/audio"
const SHOT_COUNT := 4
const MOUSE_SENSITIVITY := 0.003
const CAMERA_DISTANCE := 4.5
const CAMERA_HEIGHT := 2.0
const CAMERA_SHOULDER := 0.7
const EYE_HEIGHT := 1.6           # where the server fires a human's shots from (core body.h human_body)
const CROUCHED_EYE_HEIGHT := 1.1  # (its crouched_eye; another body's own: body_size)
const CROUCH_CAMERA_DROP := 0.5
const CROUCH_CAMERA_RATE := 6.0
const ZOOM_RATE := 12.0
const BUG_SHOT_MAX := 512 * 1024  # a bug report's screenshot, at most (core/persistence.h max_bug_shot)
const AIM_DISTANCE := 40.0
const RETICLE_NEAREST := 2.0  # m down the camera's line past the eyes: reticle_distance
const UNARMED_WEAPON := "swg_unarmed"  # core unarmed_weapon_name: fists, in an empty hand slot
# Battlefront II's lightsaber striking flesh, and turning a bolt (docs/JEDI.md J3c).
const SABER_HIT := "imp_weap_lightsabre_hit"
const SABER_DEFLECT := "imp_weap_lightsabre_deflect"
const SABER_REACH := 4.5  # m: a lit saber's hit from farther off is a bolt it sent back
# The Force's powers (docs/JEDI.md, J5; core net::ForcePower): Battlefront II's
# sound as each is used, and its effect on whom it touches.
const FORCE_SOUNDS := {0: "force_push_fire", 1: "force_pull_fire", 2: "force_choke_fire",
		3: "force_lightning_fire", 4: "saber_throw"}
const FORCE_EFFECTS := {0: "com_sfx_forcepushed", 1: "com_sfx_forcepulled", 3: "com_sfx_weap_emp_exp_sm"}
# Riding (_reticle_point): the farthest the reticle's point is looked for, m;
# how near its line a soldier is under it; and gravity (m/s^2) for a shell's arc.
const RETICLE_REACH := 400.0
const RETICLE_BODY_RADIUS := 1.0
# Our own drawn bolts stop at a body this big as it's drawn (_drawn_target_hit),
# m, times its drawn scale.
const DRAWN_BODY_RADIUS := 0.45
const DRAWN_BODY_HEIGHT := 1.8
const WORLD_GRAVITY := 9.8
const MUZZLE_BLEND := 20.0
const GRENADE_BLEND := 3.0  # m: a thrown thing's, from the hand onto its path
# A vehicle gun's bolt, drawn from its barrel (bug report 265), meets the
# server's path (from the vehicle's eye) where that first hits something as
# it's drawn, or this far (m) at most (_converge): it lands where it did.
const CONVERGE_REACH := 300.0
const MUZZLE_CYCLE := 60  # core muzzle_cycle: a shot's fire point (its "muzzle") goes round this
const BOT_FIRE_RANGE := 40.0
const SPAWN_FIRE_LOCKOUT := 0.35
const MENU_FIRE_LOCKOUT := 0.4  # s no shot is fired after a menu or conversation closes

static var pending_config: Dictionary = {}
# Why the server turned the last join away (its refusal, e.g. an expired
# sign-in): the main menu shows it once when we're sent back to it.
static var menu_notice := ""

signal finished(exit_code: int)

var _config: Dictionary = {}
var _started := false
var _exiting := false
var _exit_prepared := false  # prepare_exit has run (ui/exit_screen.gd)
var _client: Object
var _server: Object
var _character_path := ""
var _bot := ""
var _seconds := 0.0
var _shots := ""
var _shots_taken := 0
var _elapsed := 0.0
# The Lock Target key: when it went down (-1: up), and whether holding it
# has cleared the target already.
const LOCK_HOLD_SECONDS := 0.5
var _lock_pressed_at := -1.0
var _lock_cleared := false
var _yaw := 0.0
var _pitch := -0.2
var _mouse_captured := false
var _own: Dictionary = {}
var _remotes: Dictionary = {}
var _face_target := {}      # this frame's hub_ui.talk_face: who turns to face us
var _audience := {}         # this frame's hub_ui.gig_audience: who watches us perform (and applauds)
var _face_own := Vector3.ZERO
var _delta := 0.0
var _saw_remote := false
var _solo := false
var _announced := false
var _camera: Camera3D
var _sky_dome: Node3D
var _weather := Weather.new()
var _camera_yaw := 0.0
var _camera_distance := CAMERA_DISTANCE  # (the boom let out this frame, in CAMERA_DISTANCE's terms)
var _boom_fraction := 1.0                # the third-person boom's let-out share (CameraBoom.follow)
var _free_cam := FreeCamera.new()        # the Free Camera key's (admin report 363)
var _sent_aim := Vector2.ZERO            # the aim last sent (_controls): what it holds
# What the camera looks out from this frame (_update_camera: the head, a
# ridden mount's pivot, the eyes); INF when it's placed otherwise. A camera in
# a building's wall is in the room its pivot's line out reaches (admin reports
# 319, 320: SwgBuilding.update_exteriors).
var _view_pivot := Vector3.INF
var _first_person := false
var _ride_vehicle := -1          # the vehicle we're on (-1: none), to see getting on and off
var _view_from_eyes := false     # the camera at our eyes this frame (_update_camera): our own name tag hidden
var _view_after_ride := false    # first person again on getting off (getting on a Galaxies vehicle left it)
var _route: Array[Vector2] = []
var _look := Vector2.INF
var _route_index := -1
var _hit_flash_unused := 0.0
var _weapons: Array = []
var _weapons_key := ""  # the held weapons' names, to see a loadout change (_refresh_weapons)
var _weapon := 0
var _stowed := false  # its weapon put away (the Stow / Draw key): can't fire until drawn again
var _sprint_on := false  # Toggle Sprint's (Settings.toggle_sprint): started by a press, till the next
var _sprint_forward := false  # moving forward last frame (on foot, stopping ends a toggled sprint)
var _battlefield: Dictionary = {}
var _crouch_view := 0.0
var _zoom_step := 0
var _zoom := 1.0
var _zoom_weapon := -1
var _bug_shot_watch := false  # a bug report's screenshot going up: its end told (_watch_bug_shot)
# F10: the HUD hidden for screenshots: every 2D layer (the viewport's canvas
# cull mask) and what's drawn over the world on TeamTags.LAYER (tags, names,
# markers), until F10 again or a menu or screen frees the mouse. The cameras
# that layer was taken off, to put it back on.
var _hud_hidden := false
var _hud_canvas_mask := 0xFFFFFFFF
var _hud_cameras: Array[Camera3D] = []
# F11: a screenshot at the window's full size, saved as a PNG in the user
# folder's screenshots/ (anyone's) and, an admin's on a server, sent for the
# website as a WebP (core/persistence.h max_site_shot). Encoded on a worker
# thread; sent one at a time, a little apart (the server's site_shot_gap).
const SITE_SHOT_MAX := 12 * 1024 * 1024
const SITE_SHOT_GAP := 3.5
var _site_shot_task := -1
var _site_shot_image: Image
var _site_shot_path := ""
var _site_shot_send := false
var _site_shot_bytes := PackedByteArray()
var _site_shot_context := ""
var _site_shot_queue: Array[Dictionary] = []  # {bytes, context}, waiting to go up
var _site_shot_watch := false                 # one going up: its end told
var _site_shot_sent_at := -1e9
var _pickups: Pickups
var _effects: Bf2Effects
var _audio: Bf2Audio
var _world_audio: WorldAudio  # Galaxies' ambience, out in the world
var _music: MusicPlayer  # the music (told where we are each frame); null for a bot
var _prev_reloading := false
var _prev_overheated := false
var _prev_weapon := -1
var _prev_health := -1.0
var _prev_reserve := -1
var _prev_grenades := -1
var _empty_click_cd := 0.0
const EMPTY_CLICK_MIN := 0.15  # s: an empty trigger clicks at the gun's refire, never faster than this
# Out of standard rounds, the first shot on backup power says so (and how to
# restock) once, till the gun has rounds again (the owner, 2026-12-28, report
# 342: it was every few seconds, twice in a row): next_backup_notice.
var _backup_notice_shown := false
var _hurt_vo_cd := {}
var _prev_pickups := {}
var _fire_lockout := 0.0
var _wait_fire_release := false
var _was_alive := false
# Killed aboard a vehicle (a starfighter blown up, admin report 357: the view
# went at once to where the body was set down, a kilometre under the sky it
# blew up in, or to a city battle's spawn view, and its pilot never saw it go):
# the view held where it was for DEATH_VIEW_TIME s, the wreck going up in it.
# Seen from the cockpit, from DEATH_VIEW_BACK m behind and DEATH_VIEW_UP over.
const DEATH_VIEW_TIME := 3.0
const DEATH_VIEW_GAP := 0.5  # s: dead this soon after last seen aboard, it was aboard
const DEATH_VIEW_BACK := 14.0
const DEATH_VIEW_UP := 3.0
var _ride_view := Transform3D()
var _ride_view_time := -1.0
var _ride_view_cockpit := false
var _death_view := Transform3D()
var _death_view_left := 0.0
# The view shaking (an explosion near: Battlefront's Shake, ShakeLength,
# ShakeRadius, admin report 358): [{amount, length, age}]. SHAKE_METERS m at
# Shake 1, its full strength at the middle, none at its radius.
const SHAKE_METERS := 0.35
var _shakes: Array = []
var _powerup_nodes: Array = []
var _generation := 0
var _explosions_seen := 0
var _vehicles := Vehicles.new()
var _fleet := CapitalShips.new()  # Orbital Assault's capital ships, drawn
var _city_fleet := CapitalShips.new()  # a city battle's (docs/CITY_BATTLES.md, Part 6)
var _city_doors := PackedFloat32Array()  # how open its ships' doors are (_move_city_doors)
const CITY_DOOR_REACH := 150.0  # m from us someone still opens a door we'd see
var _city_fleet_key := ""  # what's drawn: each ship's side and place
# Bug report 186: the world its ships were drawn in, the battle as last seen
# ({phase, time_left}: whether they're leaving as it goes) and since when no
# battle's been on in this world (ms, -1: there is one; whether they come in).
var _city_fleet_world: Node3D = null
var _city_battle_was := {}
var _city_quiet_since := -1
var _city_quiet_world: Node3D = null
var _own_bolts: Array = []
var _remote_bolts := {}
var _remote_beams := {}  # others' beams drawn, by bolt id (each once: _remote_beam)
var _kills := 0
var _deaths := 0
var _hits := 0
var _pending_shot := ""
var _settings: Settings
var _pause_menu: PauseMenu
const PAUSE_LAYER := 100  # the pause menu's canvas layer: over every panel
var _from_hub := false  # the session began in the world (a hub), so a match it's sent to can be left back to it
var _hub_ui: HubUI
var _specialist_ui: SpecialistUIScript  # Stage 12: ability bar, datapad, bazaar, field effects
var _chat: ChatPanel  # the server's chat, bottom right (Enter to talk)
var _group_hud: GroupHud  # your group at the left, loot rolls and invites over the bottom middle
var _city_hud: CityBattleHud  # a city battle (docs/CITY_BATTLES.md), its side pick, your PvP flag
var _city_posts: CityBattlePosts  # a city battle's command posts in the world
var _chat_bubbles: ChatBubbles  # what's said aloud (/say, /yell), over the speakers' heads
var _battle_ui: BattleUI
var _catalog_store: Object
var _catalog: Array = []
# Ships (docs/SHIPS.md): the ship loadouts as the hub had them ([{slot, name,
# chassis, role, faction}]: a battle's client has no inventory to resolve
# them), when they were last read, and a space battle's summon pads, drawn.
var _ship_choices: Array = []
var _ship_choices_at := -10.0
var _ship_tags := {}  # vehicle id -> true: the starfighters wearing their side's insignia
var _ship_names := {}  # a chassis's def id -> its name
var _ship_models := {}  # a Battlefront vehicle -> its glTF (res://), for the summon carousel
var _def_models := {}   # an item def id -> its model, for the spawn carousel's weapons
var _def_anim_sets := {}   # an item def id -> its anim set (a launcher's bazooka), as _def_models
var _pad_root: Node3D
var _pad_team := -2
# On a pad with no ship loadout (bug report 86): what the Mount key says.
const NO_SHIP_NOTICE := "You have no starship to summon. Set up a ship loadout under Inventory, Ships (faction quartermasters sell chassis)."
# Bug report 178: asked before the Mount key (or a mount's Call / Put Away)
# puts our own ship away, as calling it again needs a landing pad.
const PUT_SHIP_AWAY_TITLE := "PUT YOUR SHIP AWAY?"
const PUT_SHIP_AWAY_TEXT := "You'll need a landing pad to call it again."
var _world_pads_at := -10.0  # the open world's landing pads (_update_world_pads): last looked at
var _world_pads_key := ""     # what was drawn: their count and first place
var _pad_holders := ""     # Orbital Assault: each post's holder + 1, as last drawn on the ground pads
var _pad_holders_at := -1e9
var _pad_idle_material: StandardMaterial3D  # a ground pad another side holds, or no one: dim
var _pad_idle_lit: StandardMaterial3D       # the same for a pad on open ground (lit, as the ground is)
var _view_setting := false
var _show_stats := false
var _map_meta := {}
var _world: Node3D
var _terrain_streamer: SwgTerrainStreamer
var _flora: SwgFlora  # the planet's ground cover (null: none exported, or it's off)
var _structures := StructuresView.new()
var _villagers := VillagersView.new()
var _placement := PlacementMode.new()
var _hub_editor := HubEditor.new()
var _decor := DecorView.new()
var _decorate := DecorateMode.new()
var _action_looks: ActionLooks  # what characters near are seen doing: Galaxies' animations and effects
var _force_arcs: ForceLightning  # Force Lightning's bolts, hand to each it strikes
var _thrown_sabers: ThrownSabers  # lightsabers in flight (Saber Throw)
var _lightning_heard := {}  # entity -> when (s) its lightning's impact was last heard
var _npc_specials: NpcSpecials  # NPC specials' spits and the states they leave (Galaxies' effects)
var _world_bake := ""
var _start_bake := ""
var _people_bake := ""   # the Galaxies world drawn last (a planet's, not a battle's): its people's models
var _buildings: Array = []
var _terrain3d := false
var _doors: Array[Node3D] = []
var _buildings_with_rooms: Array[Node3D] = []  # (their outsides hidden while the camera's in a room)
# A planet's every town is placed at once (hundreds of doors, a hundred and
# more buildings with rooms): each frame looks only at those near us, picked
# again every NEAR_REFRESH s from where they all stand.
const NEAR_REFRESH := 0.25
const DOOR_REACH := 90.0     # m from us a door still opens for whoever's at it
const ROOMS_MARGIN := 40.0   # m past a building's rooms' reach it's looked at from
var _door_spots := PackedVector3Array()   # where each of _doors stands, closed
var _room_spots := PackedVector3Array()   # where each of _buildings_with_rooms stands
var _room_reaches := PackedFloat32Array() # and how far its rooms reach from there
var _near_doors: Array[Node3D] = []
var _near_rooms: Array[Node3D] = []
var _near_wait := 0.0
var _indoors := false  # the camera in one of their rooms (no weather in its air)
var _lids_hidden := false  # the terrain's lids not drawn (swg_terrain.gdshader's lids_hidden): _indoors
const ROOM_REFRESH := 0.1  # s between looks at who's in which room (RoomLights)
var _room_lights := RoomLights.new()
var _baked_lights := BakedLights.new()
var _floor_plan: FloorPlan  # (made the first time there are rooms near: admin report 374)
var _room_wait := 0.0
var _ship_lights := ShipLights.new()  # (looked at with the rooms)
var _people := {}
var _people_colors := {}
var _people_loading := {}  # look -> [WorkerTasks.start_loading id, {model, colors}]: its model loading (_person_loaded)
var _bodies_loading := {}  # remote id -> [WorkerTasks.start_loading id, {scene}, model file]: its body loading (_body_loaded)
var _shot_delay := 0
var _loading_screen: LoadingScreen
var _first_load_wait := 0.0          # s waited for the first spawn under the loading screen
const FIRST_LOAD_HOLD := 2.0         # s the loading screen stays up once spawned (the world streaming in)
const FIRST_LOAD_LIMIT := 45.0       # s it waits for a spawn at most (not counting our own server's start)
const HOSTED_STARTING := "Populating the galaxy..."  # the loading screen's line while it starts
var _loading_subtitle := ""          # the loading screen's line, kept while HOSTED_STARTING stands in
var _loading_phase := 0  # 0 idle, 1 waiting frame to load transfer world, 2 hiding after first rendered frame, 3 the first load (until spawned)
var _travel_hold := 0.0  # Stage 13: seconds the loading screen stays up after a long jump (a shuttle)
var _travel_limit := 0.0  # and at most, waiting past that for the ground there to be built
var _travel_up := false   # the loading screen's up over a long jump (or the first load)
const TRAVEL_STREAM_LIMIT := 6.0  # s past the hold it waits for the ground at most
# While it's up, the terrain and ground cover stream in this much faster (a
# far clone rebuilds ~500 terrain chunks: ~60 frames at the usual budget).
const TRAVEL_TERRAIN_BUILDS := 32
const TRAVEL_FLORA_BUILDS := 12
var _last_own_position := Vector3.INF


func _ready() -> void:
	# Leaving the game, by Exit to Desktop or the window's close button: the
	# server told first, behind the exit screen (prepare_exit).
	add_to_group(ExitScreen.PREPARE_GROUP)
	get_tree().set_auto_accept_quit(false)
	if not pending_config.is_empty():
		var cfg := pending_config.duplicate(true)
		pending_config.clear()
		call_deferred("_start_interactive", cfg)


func _start_interactive(cfg: Dictionary) -> void:
	if not DisplayServer.get_name().to_lower().contains("headless"):
		var art: RefCounted = Bf2Art.load_from(HUD_DIR)
		Bf2Art.apply_cursor(art)
		var load_layer := CanvasLayer.new()
		load_layer.layer = 50
		add_child(load_layer)
		_loading_screen = LoadingScreen.new(art.ui_view() if art != null else null)
		var info := LoadingScreen.pending
		LoadingScreen.pending = {}
		_loading_screen.show_loading(
				str(info.get("title", "MOS EISLEY, TATOOINE")),
				str(info.get("subtitle", "Loading world...")),
				str(info.get("icon", "hud_flag_icon")))
		load_layer.add_child(_loading_screen)
		await get_tree().process_frame
		await get_tree().process_frame
	start_session(cfg)
	if _loading_screen != null:
		# Up until we're in the world and it's streamed in round us (as a
		# shuttle's arrival is held): hidden at once, the first frames showed
		# its terrain and textures still loading.
		_loading_phase = 3
		_first_load_wait = 0.0


func start_session(config: Dictionary) -> bool:
	_config = config.duplicate(true)
	if not ClassDB.class_exists("SwbfoClient"):
		printerr("SwbfoClient GDExtension not loaded")
		_emit_or_menu(2)
		return false
	var default_bake := "imported_assets/terrain/tatooine" if FileAccess.file_exists("res://imported_assets/terrain/tatooine.json") else "imported_assets/terrain/tatooine_mos_eisley"
	var bake := str(_config.get("bake", default_bake))
	_character_path = str(_config.get("character_path", "imported_assets/characters/stormtrooper/stormtrooper.gltf"))
	var meta: Variant = JSON.parse_string(FileAccess.get_file_as_string(bake + ".json"))
	if meta == null:
		printerr("cannot load terrain ", bake)
		_emit_or_menu(1)
		return false

	_bot = str(_config.get("bot", ""))
	_seconds = float(_config.get("seconds", 0.0))
	_shots = str(_config.get("shots", ""))
	_solo = bool(_config.get("solo", false))
	_settings = Settings.new()
	_settings.load_file()
	_first_person = bool(_config.get("first_person", false)) or _settings.first_person
	if bool(_config.get("third_person", false)):  # (tests: whatever the settings say)
		_first_person = false
	var bake_path := _os_path(bake)

	for point: Variant in _config.get("route", []):
		if point is Vector2:
			_route.append(point)
	var look_v: Variant = _config.get("look", Vector2.INF)
	if look_v is Vector2:
		_look = look_v

	var building: Array = _config.get("building", [])
	var collision := ""
	var building_position := Vector3.ZERO
	var building_yaw := 0.0
	if building.size() >= 5:
		collision = _os_path(str(building[0])).get_basename() + ".collision"
		building_position = Vector3(float(building[1]), float(building[2]), float(building[3]))
		building_yaw = float(building[4])

	var server_addr := str(_config.get("server", "127.0.0.1:7777"))
	var battlefield := str(_config.get("battlefield", ""))
	var host_val: Variant = _config.get("host", null)
	if host_val != null and str(host_val) != "":
		_server = ClassDB.instantiate("SwbfoServer")
		var database := str(_config.get("db", ""))
		if database != "":
			_server.set_database(_os_path(database))
		if collision != "" and _server.add_building(collision, building_position, building_yaw) != OK:
			_emit_or_menu(1)
			return false
		var loadout_path := str(_config.get("loadout", ""))
		if loadout_path != "" and _server.set_loadout(_os_path(loadout_path)) != OK:
			_emit_or_menu(1)
			return false
		if battlefield != "" and _server.set_battlefield(_os_path(battlefield)) != OK:
			_emit_or_menu(1)
			return false
		_server.set_bots(int(_config.get("bots", 0)))
		var hub_path := str(_config.get("hub", ""))
		if hub_path != "" and _server.set_hub(_os_path(hub_path)) != OK:
			_emit_or_menu(1)
			return false
		# Stage 13: the other planets, each its own hub, with starships between them.
		var galaxy_path := str(_config.get("galaxy", "hubs/galaxy.ini" if hub_path != "" else ""))
		if galaxy_path != "" and FileAccess.file_exists(_os_path(galaxy_path)):
			_server.set_galaxy(_os_path(galaxy_path))
		var catalog_path := _os_path("items/swg_catalog.ini")
		if FileAccess.file_exists(catalog_path):
			_server.set_catalog(catalog_path, _os_path("imported_assets/items"))
		if DirAccess.dir_exists_absolute(_os_path("vehicles")):
			_server.set_world_vehicles(_os_path("vehicles"))
		if FileAccess.file_exists(_os_path("professions/professions.ini")):
			_server.set_professions(_os_path("professions/professions.ini"))
		if FileAccess.file_exists(_os_path("crafting/resources.ini")) \
				and FileAccess.file_exists(_os_path("crafting/schematics.ini")):
			_server.set_crafting(_os_path("crafting/resources.ini"), _os_path("crafting/schematics.ini"))
		var spawn := _resolve_spawn(meta as Dictionary)
		if _server.start(int(host_val), bake_path, spawn) != OK:
			_emit_or_menu(1)
			return false
		server_addr = "127.0.0.1:%d" % _server.get_port()
		print("hosting on port ", _server.get_port())
		# The hosted worlds (every planet's) on a thread of their own: their
		# 30 Hz ticks don't wait on our frames (a slow frame stalled them all).
		if bool(_config.get("server_thread", true)) and _server.has_method("run_in_background"):
			_server.run_in_background()

	_client = ClassDB.instantiate("SwbfoClient")
	_client.set_simulated_network(float(_config.get("lag", 0.0)), float(_config.get("jitter", 0.0)),
			float(_config.get("loss", 0.0)))
	if collision != "" and _client.add_building(collision, building_position, building_yaw) != OK:
		_emit_or_menu(1)
		return false
	var cl_loadout := str(_config.get("loadout", ""))
	if cl_loadout != "" and _client.set_loadout(_os_path(cl_loadout)) != OK:
		_emit_or_menu(1)
		return false
	if battlefield != "" and _client.set_battlefield(_os_path(battlefield)) != OK:
		_emit_or_menu(1)
		return false
	_client.set_bot(_bot == "conquest")
	_client.set_battlefield_dir(_os_path("battlefields"))
	# Outside a match, the world's vehicles (Galaxies' personal ones), as the server has them.
	if DirAccess.dir_exists_absolute(_os_path("vehicles")):
		_client.set_world_vehicles(_os_path("vehicles"))
	# The planets' towns, as the servers have them (their hub files): vehicles
	# aren't solid to us on foot in a town (the owner, 2026-12-30: "Outside
	# towns only"). Hosting: our own hub's, for our planet.
	var town_galaxy := _os_path(str(_config.get("galaxy", "hubs/galaxy.ini")))
	var town_hub := str(_config.get("hub", "")) if _server != null else ""
	if _client.has_method("set_town_areas") and (FileAccess.file_exists(town_galaxy) or town_hub != ""):
		_client.set_town_areas(town_galaxy if FileAccess.file_exists(town_galaxy) else "",
				_os_path(town_hub) if town_hub != "" else "")
	# Player structures' types, to put those the server sends into the world.
	if FileAccess.file_exists("res://structures/structures.ini"):
		_client.set_structures(_os_path("structures/structures.ini"), _os_path("imported_assets/structures"))
	_refresh_weapons()
	var player_name := str(_config.get("name", "player"))
	# Accounts (docs/BACKEND.md): a server started with --auth wants a join token.
	if str(_config.get("join_token", "")) != "":
		_client.set_join_token(str(_config.get("join_token", "")))
	# A server that hasn't seen this character makes it as the creator did.
	_client.set_character_look(str(_config.get("species", "human")), str(_config.get("gender", "male")),
			str(_config.get("appearance", "{}")))
	# Made as a Game Master (docs/GM.md): the server makes it one if it's new
	# and the account is an admin's.
	if _client.has_method("set_game_master"):
		_client.set_game_master(bool(_config.get("gm", false)))
	# Just made in the creator: the server replaces an old character of the
	# account's by that name (deleting one only reaches this machine).
	if _client.has_method("set_fresh_character"):
		_client.set_fresh_character(bool(_config.get("fresh", false)))
	if _client.start(server_addr, bake_path, player_name) != OK:
		_emit_or_menu(1)
		return false
	_battlefield = _client.get_battlefield()
	_from_hub = _battlefield.is_empty()  # began in the world: its matches can be left back to it

	_terrain3d = bool(_config.get("terrain3d", false))
	if building.size() >= 5:
		_buildings.append([str(building[0]), building_position, building_yaw])
	_start_bake = _game_path(_client.get_bake())
	if not _build_world(_start_bake):
		_emit_or_menu(1)
		return false

	_own = _spawn_character_model(
			str(_config.get("species", "human")),
			str(_config.get("gender", "male")),
			str(_config.get("appearance", "")))
	if _own.is_empty():
		_emit_or_menu(1)
		return false

	_setup_scene()
	_battle_ui.set_world_context(_world_bake, _map_meta, _battlefield)
	_battle_ui.add_posts()
	_fleet.build(_world, _battlefield, _game_path)  # Orbital Assault's capital ships (before their droids are bound)
	_bind_powerups()
	_vehicles.setup(_world, _vehicle_classes(), _effects, _audio)
	_vehicles.ground_height = _terrain_height
	_vehicles.looks = _action_looks
	_vehicles.space = bool(_battlefield.get("is_space", false))
	_vehicles.shake = add_shake  # (a vehicle's explosion's, admin report 358)
	_clear_pads()
	if _bot == "" and not DisplayServer.get_name().to_lower().contains("headless"):
		DisplayServer.window_set_size(Vector2i(1280, 720))
		_capture_mouse(true)
	_started = true
	return true


func get_client() -> Object:
	return _client


func get_server() -> Object:
	return _server


func leave_session() -> void:
	_leave()


func _process(delta: float) -> void:
	if not _started or _exiting:
		return
	step_frame(delta)


func step_frame(delta: float) -> void:
	_elapsed += delta
	_delta = delta
	_watch_bug_shot()
	_watch_site_shot()
	_keep_hud_hidden()
	_update_ships()
	# Lock Target held: the target cleared (Battlefront's "hold to clear").
	if _lock_pressed_at >= 0.0 and not _lock_cleared and _elapsed - _lock_pressed_at >= LOCK_HOLD_SECONDS \
			and _client != null:
		_client.send_target_request("clear")
		_lock_cleared = true
	if _chat != null and _client != null:
		var said: Array = _client.take_chat()
		_chat.add(said)
		_chat.tick(delta)
		if _chat_bubbles != null:
			_chat_bubbles.add(said)
			for line: Array in CantinaLife.take_said():  # (a cantina's patrons: bubbles only, no chat line)
				_chat_bubbles.add([{"kind": "say", "entity": line[0], "text": line[1]}])
			_chat_bubbles.tick(delta, _camera, _bubble_anchors())
		# Gambling: the chat docks, full height, at the right (as wide as the
		# room left: the tables are 780-820 across) and the table is centered
		# in what's left of it.
		var gambling := _hub_ui != null and _hub_ui.is_gambling_open()
		if _hub_ui != null:
			_hub_ui.set_gambling_docked(gambling)
		_chat.docked = gambling
		if gambling:
			_chat.dock_width = ChatPanel.dock_chat_units(_chat.size)
	_empty_click_cd = maxf(0.0, _empty_click_cd - delta)
	_fire_lockout = maxf(0.0, _fire_lockout - delta)
	if _wait_fire_release and not Input.is_action_pressed("fire"):
		_wait_fire_release = false
	var starting := _hosted_starting()
	if _loading_phase == 1:
		_loading_phase = 2
		_arrive()
		return
	elif _loading_phase == 2:
		_loading_phase = 0
		if _loading_screen != null:
			_loading_screen.visible = false
	elif _loading_phase == 3:
		# The first load: once spawned, a moment more for the world round us.
		# While our own server's still starting, its wait isn't counted and the
		# loading screen says so.
		if not starting:
			_first_load_wait += delta
		if _loading_screen != null:
			if starting and _loading_subtitle == "":
				_loading_subtitle = _loading_screen.subtitle
				_loading_screen.subtitle = HOSTED_STARTING
			elif not starting and _loading_subtitle != "":
				_loading_screen.subtitle = _loading_subtitle
				_loading_subtitle = ""
		if (_client != null and _client.is_spawned()) or _first_load_wait > FIRST_LOAD_LIMIT:
			_loading_phase = 0
			_begin_travel_hold(FIRST_LOAD_HOLD)
	if _travel_up:
		_travel_hold -= delta
		_travel_limit -= delta
		if _travel_hold <= 0.0 and (_world_streamed() or _travel_limit <= 0.0):
			_travel_up = false
			_reset_zoom()  # (into the world unzoomed, whatever was pressed under the loading screen)
			if _loading_screen != null and _loading_phase == 0:
				_loading_screen.visible = false
	if _server != null:
		_server.update()
	if PerfSwitches.remote_cache != _remote_cache_on and _client.has_method("set_remote_cache"):
		_remote_cache_on = PerfSwitches.remote_cache
		_client.set_remote_cache(_remote_cache_on)
	if PerfSwitches.shot_owners != _shot_owners_on and _client.has_method("set_shot_owners"):
		_shot_owners_on = PerfSwitches.shot_owners
		_client.set_shot_owners(_shot_owners_on)
	if _bot != "conquest":
		_client.set_aim_assist(_settings.aim_assist)
		_client.set_input(_controls())
	if not starting:  # (not yet: _hosted_starting)
		_client.update()
	ClientLists.next_step()
	if _client.get_generation() != _generation:
		_generation = _client.get_generation()
		_last_own_position = Vector3.INF  # another world: not a jump in this one
		_drawn_remotes = []  # (the last world's people)
		if _loading_screen != null and _bot == "" and not DisplayServer.get_name().to_lower().contains("headless"):
			var bf: Dictionary = _client.get_battlefield()
			if not bf.is_empty():
				_loading_screen.show_loading(str(bf.get("name", "BATTLEFIELD")), "Deploying to battle...", "hud_flag_icon",
						"", str(bf.get("name", "")), true)
			else:
				# Back from a battle, or off a starship (Stage 13): the planet's name.
				var planet := _game_path(_client.get_bake()).get_file().get_slice("_", 0).capitalize()
				_loading_screen.show_loading(planet.to_upper(), "Arriving on %s..." % planet, "hud_flag_icon", "", planet)
			_loading_phase = 1
			return
		_arrive()
	if _client.get_session_error() != "":
		printerr(_client.get_session_error())
		_finish(1)
		return

	if _free_cam.on and _free_camera_over():
		_end_free_camera()

	if _client.is_spawned():
		var own: Dictionary = _client.get_presented()
		# A shuttle (or a clone in another town) moves us kilometers at once:
		# the loading screen covers the world streaming in there.
		var own_position: Vector3 = own["position"]
		# (Not the dead's body set down under the sky its starfighter blew up
		# in, a kilometre down: admin report 357. Kept from before it died,
		# so a clone far off still shows it.)
		var body_alive := bool(own["alive"])
		if body_alive and _last_own_position != Vector3.INF and own_position.distance_to(_last_own_position) > 300.0 \
				and _loading_screen != null and _bot == "" and _client.get_match().is_empty() \
				and not DisplayServer.get_name().to_lower().contains("headless"):
			_loading_screen.show_loading(_map_title().to_upper(), "Arriving...", "hud_flag_icon")
			_begin_travel_hold(1.5)
		if body_alive:
			_last_own_position = own_position
		_ensure_character_appearance(_own, own, true)
		PlayerAppearance.set_worn_models(_own, str(own.get("worn", "")))
		# What it wears and holds, for Character Select's preview next time
		# (character_looks.gd): the open world's, not a match's kit.
		if _client.get_match().is_empty() and _battlefield.is_empty():
			preload("res://ui/character_looks.gd").remember(str(_config.get("server", "")), str(_config.get("name", "")),
					str(own.get("worn", "")), str(own.get("weapon_model", "")), str(own.get("anim_set", "rifle")))
		var alive_now: bool = bool(own["alive"]) and str(own.get("life", "alive")) == "alive"
		if alive_now and not _was_alive:
			_lock_spawn_fire()
			_reset_zoom()  # (spawned, respawned or logged in: unzoomed)
		_was_alive = alive_now
		if not _announced:
			_announced = true
			var at: Vector3 = own["position"]
			print("spawned as character %d at Galaxies (%.2f, %.2f, %.2f)" % [
					_client.get_character_id(), -at.x, at.y, at.z])
		_refresh_weapons()
		_cloaked.clear()
		for cloaked_id: int in _client.get_field().get("cloaked", PackedInt64Array()):
			_cloaked[cloaked_id] = true
		_pose(_own, own, _client.get_entity_id())
		_update_remotes(int(own["team"]))
		_animate_people(delta)
		var shown := {_client.get_entity_id(): {"position": own["position"], "yaw": float(own["yaw"]),
				"pitch": float(own.get("pitch", 0.0)), "roll": float(own.get("roll", 0.0)),
				"aim_yaw": float(own.get("roll_yaw", 0.0))}}
		for remote: Dictionary in ClientLists.of(_client, &"get_remotes"):
			shown[int(remote["id"])] = {"position": remote["position"], "yaw": float(remote["yaw"]),
					"pitch": float(remote.get("pitch", 0.0)), "roll": float(remote.get("roll", 0.0)),
					"aim_yaw": float(remote.get("roll_yaw", 0.0))}
		if _client.has_method("get_ship_classes"):
			_vehicles.derived = _client.get_ship_classes()
		if _client.has_method("get_ship_class_looks"):
			_vehicles.ship_looks = _client.get_ship_class_looks()
		_vehicles.update(ClientLists.of(_client, &"get_vehicles"), shown, delta)
		_update_ship_tags(int(own["team"]))
		var game: Dictionary = _client.get_match()
		_battle_ui.own_ref = _own
		_battle_ui.own_id = _client.get_entity_id()
		_battle_ui.update_posts(game, int(own["team"]), _elapsed)
		_update_powerups(game, delta)
		var doors: PackedFloat32Array = game.get("doors", PackedFloat32Array()) if not game.is_empty() \
				else _move_city_doors(own, delta)
		for door_snd: Dictionary in Bf2Map.animate_doors(get_tree(), doors):
			if _audio != null:
				_audio.play_3d(str(door_snd["sound"]), door_snd["position"], _camera.global_position)
		Bf2Map.animate_world(get_tree(), delta, game.get("destructibles", PackedFloat32Array()), float(game.get("clock", -1.0)))
		Bf2Map.update_damage_effects(get_tree(), game.get("destructibles", PackedFloat32Array()), _effects)
		Bf2Map.update_chunks(delta, _client.raycast)
		_show_destroyed(Bf2Map.update_destructibles(get_tree(), game.get("destructibles", PackedFloat32Array())))
		_view_pivot = Vector3.INF
		if own["life"] == "waiting" and (not game.is_empty() or _battle_ui.is_choosing_spawn(_client)):
			_choose_spawn(game, own)  # (a city battle's too: bug report 48)
		else:
			_battle_ui.spawn_requested_flag = false
			_update_camera(own["position"], delta)
		_hold_death_view(own, delta)
		_shake_camera(delta)
		_update_own_tag(own)
		_battle_ui.update_team_tags(_camera, delta, _client.raycast)
		Bf2Map.animate_powerups(get_tree(), _elapsed)
		if _pickups != null:
			_pickups.update(_client.get_pickups(), delta)
		_update_bolts(delta)
		_update_events()
		_update_own_audio(own, game)
		_battle_ui.update_match_audio(game, own)
		_near_wait -= delta
		if _near_wait <= 0.0:
			_near_wait = NEAR_REFRESH
			_pick_near(own_position)
		if not _near_doors.is_empty():
			var people: Array[Vector3] = [own_position]
			var reach := (DOOR_REACH + 15.0) * (DOOR_REACH + 15.0)
			for remote: Dictionary in ClientLists.of(_client, &"get_remotes"):
				if bool(remote["alive"]) and (remote["position"] as Vector3).distance_squared_to(own_position) <= reach:
					people.append(remote["position"])
			SwgCity.update_doors(_near_doors, people, delta)
		_indoors = not _near_rooms.is_empty() \
				and SwgBuilding.update_exteriors(_near_rooms, _camera.global_position, _view_pivot)
		_room_lights.light_rooms(_near_rooms, get_tree(), delta)  # (laser fire, explosions)
		_baked_lights.update(_world.get_world_3d(), get_tree(), delta)
		_room_wait -= delta
		if _room_wait <= 0.0:
			_room_wait = ROOM_REFRESH
			CantinaLife.hear(_client)
			_room_lights.update(_near_rooms, _room_models(), _camera.global_position)
			if _floor_plan == null and not _near_rooms.is_empty():
				_floor_plan = FloorPlan.new()
				add_child(_floor_plan)
			if _floor_plan != null:
				_floor_plan.update(_near_rooms, own_position)
			_update_ship_lights()

	_battle_ui.hub_markers = _hub_ui.radar_markers(_client) if _hub_ui != null else []
	_battle_ui.floor_plan = _floor_plan.view if _floor_plan != null and _battlefield.is_empty() else {}
	_battle_ui.hub_ui_ref = _hub_ui
	_battle_ui.remotes_ref = _remotes
	_battle_ui.vehicles_ref = _vehicles
	_battle_ui.driving = _driven_vehicle()
	_battle_ui.top_cover = _city_hud.panel_bottom() if _city_hud != null else 0.0
	_battle_ui.buff_cover = _specialist_ui.effects_cover() / maxf(1.0, get_viewport().get_visible_rect().size.y) \
			if _specialist_ui != null else 0.0
	if _hub_ui != null:
		_hub_ui.top_cover = _battle_ui.top_cover
	_battle_ui.update_hud(_client, _weapons, _remotes.size(), _client.get_max_health(),
			_show_stats, delta, _pause_menu != null and _pause_menu.visible,
			_hub_ui != null and _hub_ui.is_terminal_open(), _hub_ui, _generation, _bot,
			_camera, _yaw if _bot == "" else float(_client.get_presented().get("yaw", _yaw)),
			_capture_mouse, _who)
	_show_vehicle_prompt()
	if _hub_ui != null:
		# The scanner's panels sit low at the bottom, clear of the companion's
		# frame and the chat (bug report 149; last frame's, drawn after this).
		_hub_ui.set_scanner_covers([_specialist_ui.pet_rect() if _specialist_ui != null else Rect2(),
				_chat.drawn_rect() if _chat != null else Rect2()])
		_hub_ui.specialist_open = _specialist_ui != null and _specialist_ui.has_ui()
		_hub_ui.update_hub(_client, _world, delta, _pause_menu != null and _pause_menu.visible,
				_battle_ui.center_label(), _battle_ui.match_label())
		_hub_ui.set_tracker_hidden(_battle_ui.is_screen_up())  # (bug report 55: not over the spawn screen)
		for line: String in _hub_ui.take_notice_lines():
			_battle_ui.add_feed_line(line)
	# However the spawn screen came up (a beacon, a shuttle, a death, the pause
	# menu shut over it), its pointer is free and the camera still (bug report 174).
	if _mouse_captured and _bot == "" and _battle_ui.is_spawn_screen_up():
		_capture_mouse(false)
	if _specialist_ui != null:
		_specialist_ui.covered = (_hub_ui != null and _hub_ui.is_any_screen_open()) \
				or (_pause_menu != null and _pause_menu.visible) or _battle_ui.is_screen_up()
		_specialist_ui.prompt_up = _hub_ui != null and _hub_ui.is_prompt_up()
		# The resource scanner out: no ability slots, the companion's frame
		# small at the left, the hints over the scanner's panels (bug report 149).
		_specialist_ui.scanning = _hub_ui != null and _hub_ui.is_scanner_active()
		_specialist_ui.scanner_top = _hub_ui.scanner_cover_top() if _hub_ui != null else 0.0
		_specialist_ui.status_stack = _battle_ui.status_stack()
		_keep_buffs_clear()
		_specialist_ui.update(_client, _camera, _catalog, delta)
	if _group_hud != null:
		_group_hud.catalog = _catalog
		_group_hud.rail_bottom = _hub_ui.rail_bottom() if _hub_ui != null else 0.0  # (under the left rail)
		_group_hud.covered = (_hub_ui != null and _hub_ui.is_any_screen_open()) \
				or (_pause_menu != null and _pause_menu.visible) or _battle_ui.is_screen_up() \
				or (_specialist_ui != null and _specialist_ui.has_ui())
		_group_hud.update(_client)
	if _city_hud != null:
		_update_city_battle(delta)
	if _action_looks != null and _client != null:
		var actions: Variant = _client.get_field().get("actions", {}) if _client.is_spawned() else {}
		if not actions is Dictionary:
			actions = {}
		# (Where everyone is only when something's to be drawn.)
		var flair: Variant = _client.get_field().get("flair", {}) if _client.is_spawned() else {}
		if not flair is Dictionary:
			flair = {}
		var states := _npc_specials != null and _npc_specials.any_state(flair)
		var busy := not (actions as Dictionary).is_empty() or _action_looks.busy() or states
		var positions := _entity_positions() if busy else {}
		if states:
			_npc_specials.update_states(flair, positions, _camera.global_position, _audio)
		_action_looks.effects = _effects  # (a dart's drawn as a bolt; remade on a transfer)
		_action_looks.update(actions, positions, _camera.global_position, _audio, delta)
	if _force_arcs != null and _force_arcs.busy():
		var where := _entity_positions()
		var hand_of := func(entity: int) -> Variant:
			var soldier := _soldier_of(entity)
			if soldier != null and soldier.model.visible:
				return soldier.left_hand()
			var feet: Variant = where.get(entity)
			return (feet as Vector3) + Vector3.UP * 1.3 if feet is Vector3 else null
		var chest_of := func(entity: int) -> Variant:
			var soldier := _soldier_of(entity)
			if soldier != null and soldier.model.visible:
				return soldier.model.global_position + Vector3.UP * 1.1
			var feet: Variant = where.get(entity)
			return (feet as Vector3) + Vector3.UP if feet is Vector3 else null
		_force_arcs.update(delta, hand_of, chest_of, _camera.global_position)

	if _audio != null:
		_audio.update(delta, _camera.global_position)
	var in_match: bool = not _battlefield.is_empty() or (_client != null and not _client.get_match().is_empty())
	if _world_audio != null:
		_world_audio.update(delta, _world_bake.get_file().get_slice("_", 0), _client, in_match)
	if _music != null:
		var here := _music_context(in_match)
		if not here.is_empty():  # (loading: what plays plays on)
			_music.set_context(here)
		_music.duck = _specialist_ui.song_nearness(_camera.global_position) if _specialist_ui != null else 0.0
	if _sky_dome != null:
		_sky_dome.global_position = _camera.global_position
	_weather.update(_camera.global_position, delta, _indoors)
	# A town's far effects and creatures stopped, its far rooms shadowless
	# (admin report 258).
	SwgCity.gate_far(get_tree(), _camera.global_position, delta)
	# (The time of day, the wet ground; a room's air, or a Battlefront map's
	# rain shadow's, clear.)
	Lighting.update(delta, _indoors or _weather.sheltered())
	if _terrain_streamer != null:
		# The terrain's lids (a little over a cave's floor, there from above
		# only) drawn from outside, not from a room (admin report 379).
		var ground := _terrain_streamer.get_material() as ShaderMaterial
		if ground != null and _lids_hidden != _indoors:
			_lids_hidden = _indoors
			ground.set_shader_parameter("lids_hidden", _indoors)
			SwgWater.set_lids_hidden(_world, _indoors)  # (its lakes' too)
		var focus := _camera.global_position
		if _client != null and _client.is_spawned():
			focus = _client.get_presented()["position"]
		_terrain_streamer.update_focus(focus, TRAVEL_TERRAIN_BUILDS if _travel_up else 8)
		if _flora != null:
			_flora.update_focus(focus, TRAVEL_FLORA_BUILDS if _travel_up else SwgFlora.BUILDS_PER_FRAME)
	if _client != null and _world != null and _structures.update(_client, _world, _terrain_streamer, _flora):
		_gather_doors_and_rooms()
	if _client != null and _world != null:
		_decor.update(_client, _world)
		if _client.is_spawned() and _client.get_match().is_empty():
			_villagers.update(_client, _spawn_character_model, _client.get_presented()["position"], delta)
	if _decorate.active():
		if _client == null or not _client.is_spawned() or not bool(_client.get_presented().get("alive", true)) 				or (_hub_ui != null and _hub_ui.is_any_screen_open()):
			_decorate.cancel()
		else:
			var said: String = _decorate.update(_client, _camera, _client.get_presented()["position"])
			if said != "" and _hub_ui != null:
				_hub_ui.show_local_notice(said)
	if _placement.active():
		if _client == null or not _client.is_spawned() or not bool(_client.get_presented().get("alive", true)):
			_placement.cancel()
		else:
			var told: String = _placement.update(delta, _client,
					_terrain_streamer.get_terrain() if _terrain_streamer != null else null,
					_client.get_presented()["position"], _yaw, _camera)
			if told != "" and _hub_ui != null:
				_hub_ui.show_local_notice(told)
	if _hub_editor.active():
		if _client == null or not _client.is_spawned() or not _battlefield.is_empty():
			_hub_editor.end()
		else:
			var edited: String = _hub_editor.update(delta, _client,
					_terrain_streamer.get_terrain() if _terrain_streamer != null else null,
					_client.get_presented()["position"], _camera)
			if edited != "" and _hub_ui != null:
				_hub_ui.show_local_notice(edited)

	if _pending_shot != "":
		_shot_delay -= 1
		if _shot_delay <= 0:
			get_viewport().get_texture().get_image().save_png(_pending_shot)
			print("wrote ", _pending_shot)
			_pending_shot = ""
	elif _shots != "" and _seconds > 0 and _shots_taken < SHOT_COUNT \
			and _elapsed >= _seconds * (_shots_taken + 1) / (SHOT_COUNT + 0.5):
		_shots_taken += 1
		_pending_shot = "%s%02d.png" % [_shots, _shots_taken]
		_shot_delay = 2

	if _seconds > 0 and _elapsed >= _seconds and _pending_shot == "":
		_finish(-1)
		return
	if _client.get_status() == "timed_out":
		printerr("connection timed out")
		_finish(-1)
		return
	if _client.get_status() == "refused":
		printerr("refused: ", _client.get_refusal())
		menu_notice = str(_client.get_refusal())
		_finish(-1)


# The loading screen stays up `hold` s, then until the ground round us is
# built (the terrain's chunks at their detail, the ground cover's blocks), or
# TRAVEL_STREAM_LIMIT s more.
func _begin_travel_hold(hold: float) -> void:
	_travel_up = true
	# Arriving: unzoomed (a zoom step taken before the trip stayed, and read
	# as the camera stuck zoomed in).
	_reset_zoom()
	_travel_hold = hold
	_travel_limit = hold + TRAVEL_STREAM_LIMIT


func _world_streamed() -> bool:
	return (_terrain_streamer == null or _terrain_streamer.is_settled()) \
			and (_flora == null or _flora.pending_count() == 0)


# The map's title: the planet (its terrain bake's name) and the town (the
# hub file's [hub] Name).
func _map_title() -> String:
	var planet := str(_config.get("bake", "")).get_file().get_slice("_", 0).capitalize()
	if _world_bake != "" and _battlefield.is_empty():
		planet = _world_bake.get_file().get_slice("_", 0).capitalize()  # the planet we're on (Stage 13)
	var town := ""
	var hub_path := str(_config.get("hub", ""))
	if hub_path != "":
		var file := FileAccess.open("res://" + hub_path if not hub_path.begins_with("res://") else hub_path, FileAccess.READ)
		var in_hub := false
		while file != null and not file.eof_reached():
			var line := file.get_line().strip_edges()
			if line.begins_with("["):
				if in_hub:
					break
				in_hub = line == "[hub]"
			elif in_hub and line.begins_with("Name"):
				town = line.get_slice("=", 1).strip_edges()
				break
	# Stage 13: the planet has several towns; the one whose travel point
	# (shuttleport, starport) is nearest, within a couple of kilometers. (A
	# player's city whose limits you're within, first: H8g.)
	if _client != null and _client.is_spawned():
		var at: Vector3 = _client.get_presented()["position"]
		for c: Dictionary in _client.get_cities():
			var p: Vector3 = c["position"]
			if Vector2(at.x - p.x, at.z - p.z).length() <= float(c["radius"]):
				return "%s, %s" % [str(c["name"]), planet] if planet != "" else str(c["name"])
		var best := 2500.0
		for v: Dictionary in _client.get_vendors():
			if str(v.get("kind", "")) != "travel" or str(v.get("detail", "")) == "":
				continue
			var p: Vector3 = v["position"]
			var d := Vector2(p.x - at.x, p.z - at.z).length()
			if d < best:
				best = d
				town = str(v["detail"])
	if planet == "":
		return town if town != "" else "Map"
	return "%s, %s" % [town, planet] if town != "" else planet

func _input(event: InputEvent) -> void:
	if not _started or _exiting or _bot != "":
		return
	# The cursor free over the scanner's spawn list or the status panel's
	# loadout boxes and lights: its clicks, drags and wheel are theirs (the
	# list scrolls, a box switches loadout, a light opens its screen), not a
	# click away from the chat nor one that takes the mouse back.
	if event is InputEventMouseButton and not _mouse_captured and _hub_ui != null \
			and _hub_ui.over_hud_controls((event as InputEventMouseButton).position):
		return
	# A click away from the chat while typing in it puts it away.
	if _chat != null and _chat.is_open() and event is InputEventMouseButton and event.pressed:
		_chat.close()
		return
	# Typing into a text box (a loadout's name, a search, the chat): its keys are its own.
	var typing_in := get_viewport().gui_get_focus_owner()
	if event is InputEventKey and (typing_in is LineEdit or typing_in is TextEdit) and typing_in.is_visible_in_tree():
		return
	var escape: bool = event is InputEventKey and event.pressed and not event.echo \
			and (event as InputEventKey).physical_keycode == KEY_ESCAPE
	# F11 and F9: the screen as it is, whatever's open (a screen of the game's
	# is a picture of it too; bug report 68). Not while a key is being bound.
	var rebinding := _pause_menu != null and _pause_menu.visible and _pause_menu.is_rebinding()
	if event.is_action_pressed("site_screenshot") and not event.is_echo() and not rebinding:
		_site_screenshot()
		get_viewport().set_input_as_handled()
		return
	if event.is_action_pressed("end_city_battle") and not event.is_echo() and not rebinding \
			and (_pause_menu == null or not _pause_menu.visible) and _ask_end_city_battle():
		get_viewport().set_input_as_handled()
		return
	if event.is_action_pressed("bug_screenshot") and not event.is_echo() and _pause_menu != null \
			and not _pause_menu.visible:
		var shot := _bug_screenshot()  # (before the menu covers it)
		_capture_mouse(false)
		_pause_menu.in_match = not _battlefield.is_empty()
		_pause_menu.can_return = _from_hub and not _battlefield.is_empty()
		_view_setting = _settings.first_person
		_prepare_player_report()
		_pause_menu.open_bug_report(shot)
		get_viewport().set_input_as_handled()
		return
	# F10: in play only (hiding every 2D layer would hide a menu or panel too).
	if event.is_action_pressed("hide_hud") and not event.is_echo() and not rebinding \
			and not (_pause_menu != null and _pause_menu.visible) \
			and not (_hub_ui != null and _hub_ui.is_any_screen_open()) \
			and not (_specialist_ui != null and _specialist_ui.has_ui()):
		_set_hud_hidden(not _hud_hidden)
		get_viewport().set_input_as_handled()
		return
	if _pause_menu != null and _pause_menu.visible:
		if escape and not _pause_menu.is_rebinding():
			_pause_menu.visible = false
			_resume()
		return
	if _battle_ui != null and _battle_ui.is_ship_picker_open():
		return  # the summon picker: its keys and clicks (ship_picker.gd)
	# A Sabacc table's keys (Space ends the turn, Enter stands, 1-4 play a card) are the
	# table's alone, ahead of the chat's Enter below: Enter talks when it isn't your turn.
	if _hub_ui != null and _hub_ui.is_gambling_open() and event is InputEventKey and _hub_ui.gambling_key(event):
		get_viewport().set_input_as_handled()
		return
	# At a gambling table Enter talks (Space plays): the chat's docked beside it.
	if _hub_ui != null and _hub_ui.is_gambling_open() and _chat != null and not _chat.is_open() \
			and event is InputEventKey and event.pressed and not event.echo \
			and (event as InputEventKey).physical_keycode in [KEY_ENTER, KEY_KP_ENTER]:
		_chat.open()
		get_viewport().set_input_as_handled()
		return
	if _hub_ui != null and _hub_ui.is_terminal_open():
		if _hub_ui.is_loot_open() and event.is_action_pressed("interact") and not event.is_echo():
			_hub_ui.loot_all_and_harvest(_client)
		# Its own key (or another panel's) puts a panel away again.
		elif escape or event.is_action_pressed("interact") or _quest_log_pressed(event) \
				or event.is_action_pressed("inventory") \
				or event.is_action_pressed("professions") \
				or event.is_action_pressed("world_map"):
			_hub_ui.close_terminal()
		elif event.is_action_pressed("leave_queue"):
			_client.queue(-1)
		elif event is InputEventKey and event.pressed and not event.echo \
				and (event as InputEventKey).physical_keycode in [KEY_1, KEY_2, KEY_3, KEY_4]:
			var kc := (event as InputEventKey).physical_keycode
			_hub_ui.terminal_pick(kc - KEY_1)  # a side of the era the terminal shows
		return
	if _free_camera_input(event, escape):
		return  # the free camera: its key, and everything while detached
	if _hub_editor.active() and _hub_editor_input(event, escape):
		return  # the placement editor: its keys and clicks
	if _placement.active() and _placement_input(event, escape):
		return  # a deed being placed: its keys and clicks
	if _decorate.active() and _decorate_input(event, escape):
		return  # decorating: its keys and clicks
	if _city_hud != null and _city_hud.handle_input(event, _client):
		return  # a city battle's side picked (1-4)
	if _group_hud != null and (_specialist_ui == null or not _specialist_ui.has_ui()) \
			and _group_hud.handle_input(event, _client):
		return  # a loot roll's or a group invite's answer
	if _specialist_ui != null and _specialist_ui.handle_input(event, _client, _camera, _battle_ui.spawn_loadout):
		return  # Stage 12: its keys, and everything while its screens are open
	# Enter: talk on the chat (the mouse free while typing; movement stops).
	# Not on the spawn screen: Enter spawns there.
	if _chat != null and _bot == "" and event is InputEventKey and event.pressed and not event.echo \
			and (event as InputEventKey).physical_keycode in [KEY_ENTER, KEY_KP_ENTER] \
			and _client != null and not _battle_ui.is_choosing_spawn(_client):
		_capture_mouse(false)
		_chat.open()
		get_viewport().set_input_as_handled()
		return
	if escape and _pause_menu != null:
		_capture_mouse(false)
		_pause_menu.in_match = not _battlefield.is_empty()
		_pause_menu.can_return = _from_hub and not _battlefield.is_empty()
		_view_setting = _settings.first_person
		_prepare_player_report()
		_pause_menu.open()
		return
	if _from_hub and not _battlefield.is_empty() and event.is_action_pressed("interact") and not event.is_echo() \
			and str(_client.get_match().get("phase", "")) == "ended":
		_client.service(10, "", 0, 0)  # Leave Match: back to the terminal, not on to the next battle
		return
	var choosing := _battle_ui.is_choosing_spawn(_client)
	var screen_spawn := _battle_ui.has_bf2_hud() and choosing
	if event is InputEventMouseMotion and _mouse_captured:
		var motion := event as InputEventMouseMotion
		var sensitivity := MOUSE_SENSITIVITY * _settings.mouse_sensitivity / _zoom
		_yaw -= motion.relative.x * sensitivity
		var driving_cls := _driven_vehicle()
		var flying := str(driving_cls.get("kind", "")) == "flyer"
		var lowest := -1.38 if (_first_person or flying) else -1.2
		var highest := 1.38 if (_first_person or flying) else 0.6
		var up := -1.0 if _settings.invert_mouse else 1.0
		_pitch = clampf(_pitch - motion.relative.y * sensitivity * up, lowest, highest)
	elif (event is InputEventMouseButton or event is InputEventJoypadButton) and event.pressed \
			and not _mouse_captured and not screen_spawn and not _battle_ui.is_results_up():
		_capture_mouse(true)
		_lock_spawn_fire()
	elif event is InputEventMouseButton and event.pressed and choosing and not screen_spawn:
		_request_spawn()
	elif event is InputEventKey and event.pressed and choosing and (event as InputEventKey).physical_keycode != KEY_ESCAPE:
		var key: int = (event as InputEventKey).physical_keycode
		var loadout_count: int = _battle_ui.spawn_loadout_count(_client)
		if key >= KEY_1 and key <= KEY_9:
			_battle_ui.spawn_loadout = mini(key - KEY_1, loadout_count - 1)
		elif key in [KEY_A, KEY_D] and loadout_count > 1:  # the spawn carousel
			_battle_ui.spawn_loadout = posmod(_battle_ui.spawn_loadout + (1 if key == KEY_D else -1), loadout_count)
		elif key in [KEY_Q, KEY_LEFT]:
			_battle_ui.cycle_post(_client, -1)
		elif key in [KEY_E, KEY_RIGHT]:
			_battle_ui.cycle_post(_client, 1)
		elif key in [KEY_SPACE, KEY_ENTER]:
			_request_spawn()
	elif event.is_action_pressed("leave_queue") and not _client.get_recruiters().is_empty():
		_client.queue(-1)
	elif event.is_action_pressed("inventory") and not event.is_echo() and _hub_ui != null \
			and _client.get_match().is_empty() and not _client.get_recruiters().is_empty():
		_capture_mouse(not _hub_ui.toggle_inventory(_client))
	elif event.is_action_pressed("quest_tracker") and not event.is_echo() and _hub_ui != null \
			and _client.get_match().is_empty() and not _client.get_recruiters().is_empty():
		_hub_ui.toggle_quest_tracker()  # Shift+L (before L's, which fires with Shift held too)
	elif _quest_log_pressed(event) and not event.is_echo() and _hub_ui != null \
			and _client.get_match().is_empty() and not _client.get_recruiters().is_empty():
		_capture_mouse(not _hub_ui.toggle_quest_log(_client))
	elif event.is_action_pressed("world_map") and not event.is_echo() and _hub_ui != null \
			and _client.get_match().is_empty() and not _client.get_recruiters().is_empty():
		_hub_ui.map_title = _map_title()
		_hub_ui.map_planet = _battle_ui.minimap()
		_hub_ui.map_floor_plan = _floor_plan.view if _floor_plan != null else {}
		_capture_mouse(not _hub_ui.toggle_map(_client))
	elif event.is_action_pressed("professions") and not event.is_echo() and _hub_ui != null \
			and _client.get_match().is_empty() and not _client.get_recruiters().is_empty():
		_capture_mouse(not _hub_ui.toggle_professions(_client))
	elif event.is_action_pressed("scanner") and not event.is_echo() and _hub_ui != null \
			and _client.get_match().is_empty() and not _client.get_recruiters().is_empty():
		if _hub_ui.toggle_scanner():
			_zoom_step = 0  # (out in the hand instead of the weapon)
	elif event.is_action_pressed("scanner_pin") and not event.is_echo() and _hub_ui != null and _hub_ui.is_scanner_active():
		_hub_ui.pin_scanner(_client)
	elif _hub_ui != null and _hub_ui.is_scanner_active() and event is InputEventMouseButton and event.pressed \
			and (event as InputEventMouseButton).button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
		_hub_ui.cycle_scanner(-1 if (event as InputEventMouseButton).button_index == MOUSE_BUTTON_WHEEL_UP else 1)
	elif event.is_action_pressed("loadout_1") and not event.is_echo() and _client.get_match().is_empty():
		_switch_loadout(0)
	elif event.is_action_pressed("loadout_2") and not event.is_echo() and _client.get_match().is_empty():
		_switch_loadout(1)
	elif event.is_action_pressed("loadout_3") and not event.is_echo() and _client.get_match().is_empty():
		_switch_loadout(2)
	elif event.is_action_pressed("loadout_4") and not event.is_echo() and _client.get_match().is_empty():
		_switch_loadout(3)
	elif event.is_action_pressed("loadout_5") and not event.is_echo() and _client.get_match().is_empty():
		_switch_loadout(4)
	elif event.is_action_pressed("summon_mount") and not event.is_echo() and _client.get_match().is_empty():
		# On a starport's landing pad or a capital ship's hangar pad, any
		# side's (bug report 86): the ship picker (docs/CITY_BATTLES.md,
		# Part 3), never the Mount slot's speeder; else the mount.
		if _client.has_method("get_pad_here") and _client.get_pad_here() >= 0 \
				and _client.is_spawned() and int(_client.get_presented().get("vehicle", -1)) < 0:
			if _ship_choices.is_empty():
				if _hub_ui != null:
					_hub_ui.show_local_notice(NO_SHIP_NOTICE)
			else:
				_open_ship_picker()
		else:
			_toggle_equipped_mount()
	elif event.is_action_pressed("summon_mount") and not event.is_echo() and bool(_battlefield.get("has_fleet", false)):
		_open_ship_picker()
	elif event.is_action_pressed("interact") and not event.is_echo() and _hub_ui != null:
		_press_interact()
	elif (_hub_ui == null or not _hub_ui.has_ui()) and event is InputEventKey and event.pressed \
			and (event as InputEventKey).physical_keycode in [KEY_F, KEY_G] \
			and _hub_ui != null and not _hub_ui.at_recruiter(_client).is_empty():
		_client.queue(0 if (event as InputEventKey).physical_keycode == KEY_F else 1)
	elif event is InputEventKey and event.pressed and (event as InputEventKey).physical_keycode == KEY_F12 and not event.echo:
		_show_stats = not _show_stats
	elif event.is_action_pressed("lock_target") and not event.is_echo() \
			and (not _client.get_match().is_empty() or _piloting_flyer()):
		_lock_pressed_at = _elapsed
		_lock_cleared = false
	elif event.is_action_released("lock_target") and _lock_pressed_at >= 0.0:
		# A tap: the enemy ship ahead, or the next (held, it was cleared).
		if not _lock_cleared:
			_client.send_target_request("next")
		_lock_pressed_at = -1.0
	elif event.is_action_pressed("toggle_view") and not event.is_echo():
		_first_person = not _first_person
		_view_after_ride = false  # chosen while riding: kept after
		_pitch = clampf(_pitch, -1.2, 0.6)
	elif event.is_action_pressed("stow_weapon") and not event.is_echo():
		_toggle_stowed()
	# (Not under a loading screen, where it went unseen and the player arrived
	# zoomed in, nor riding, where the view has no zoom: bug reports 18, 50, 51.)
	elif event.is_action_pressed("zoom") and not event.is_echo() and not _stowed and _scanner_code() == 0 \
			and (_hub_ui == null or not _hub_ui.is_any_screen_open()) and not _loading_up() \
			and int(_client.get_presented().get("vehicle", -1)) < 0:
		var steps := _zoom_steps()
		_zoom_step = 0 if steps.is_empty() else (_zoom_step + 1) % (steps.size() + 1)
		_zoom_weapon = _weapon
	elif event.is_action_pressed("swap_weapon") and not event.is_echo():
		# Primary to sidearm and back (only a primary: it stays, drawn if stowed).
		_weapon = 0 if _weapon != 0 else mini(1, _weapons.size() - 1)
		_draw_weapon()
	elif event.is_action_pressed("swap_ammo") and not event.is_echo():
		_swap_ammo()  # standard rounds and special ones in the Std Ammo slot (bug report 189)
	elif escape:
		if _mouse_captured:
			_capture_mouse(false)
		else:
			_finish(0)


# The Free Camera key (admin report 363): detaches the view, and attaches it
# again. Detached, the mouse orbits, the wheel comes nearer or further, and
# every other key and click is swallowed (Escape, Enter's chat and the keys
# handled before this, F9-F11, work as ever). True when the event was its.
func _free_camera_input(event: InputEvent, escape: bool) -> bool:
	if event.is_action_pressed("free_camera") and not event.is_echo():
		if _free_cam.on:
			_end_free_camera()
		elif _can_free_camera():
			_start_free_camera()
		return true
	if not _free_cam.on or escape:
		return false
	if event is InputEventMouseMotion:
		if _mouse_captured:
			var motion := (event as InputEventMouseMotion).relative * MOUSE_SENSITIVITY * _settings.mouse_sensitivity
			_free_cam.turn(motion.x, motion.y * (-1.0 if _settings.invert_mouse else 1.0))
		return true
	if event is InputEventMouseButton:
		if not _mouse_captured:
			return false  # (the click that takes the mouse back)
		var button := (event as InputEventMouseButton).button_index
		if event.pressed and button in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
			_free_cam.wheel(-1 if button == MOUSE_BUTTON_WHEEL_UP else 1)
		return true
	if event is InputEventKey and (event as InputEventKey).physical_keycode in [KEY_ENTER, KEY_KP_ENTER, KEY_F12]:
		return false
	return (event is InputEventKey or event is InputEventJoypadButton) and event.is_pressed()


# In play, alive, nothing open or being placed.
func _can_free_camera() -> bool:
	if _client == null or not _client.is_spawned() or _camera == null or not _mouse_captured or _loading_up():
		return false
	var own: Dictionary = _client.get_presented()
	return bool(own.get("alive", false)) and str(own.get("life", "alive")) == "alive" \
			and not (_hub_ui != null and _hub_ui.is_any_screen_open()) \
			and not (_specialist_ui != null and _specialist_ui.has_ui()) \
			and not _placement.active() and not _decorate.active() and not _hub_editor.active()


func _start_free_camera() -> void:
	var own: Dictionary = _client.get_presented()
	var driving := int(own.get("vehicle", -1))
	var base := CAMERA_DISTANCE
	var nearest := FreeCamera.MIN_DISTANCE
	if driving >= 0:
		var cls := _vehicles.class_of(driving)
		var size: Vector3 = cls.get("bounds_max", Vector3(1, 2, 2)) - cls.get("bounds_min", Vector3(-1, 0, -2))
		base = maxf(base, size.length() * 0.625 + 1.5)  # (as riding is seen: _update_camera)
		nearest = maxf(nearest, size.length() * 0.35)
	_reset_zoom()
	_lock_pressed_at = -1.0
	_sprint_on = false
	_free_cam.vehicle = driving
	_free_cam.generation = _generation
	_free_cam.in_match = not _client.get_match().is_empty()
	_free_cam.start(_camera.transform, _yaw, _pitch, _sent_aim, base, nearest)


# Back to the view as it was, at once (the aim is worked out from it before
# the camera is next placed). A held click isn't a shot.
func _end_free_camera() -> void:
	_free_cam.on = false
	if _camera != null:
		_camera.transform = _free_cam.restore
	_fire_lockout = MENU_FIRE_LOCKOUT
	_wait_fire_release = true


# What attaches it again by itself: dead or waiting to spawn, on or off a
# ride, a loading screen, a battle (another world), a deed or decor placed.
func _free_camera_over() -> bool:
	if _client == null or not _client.is_spawned() or _loading_up() or _client.get_generation() != _free_cam.generation:
		return true
	var own: Dictionary = _client.get_presented()
	return not bool(own.get("alive", false)) or str(own.get("life", "alive")) != "alive" \
			or int(own.get("vehicle", -1)) != _free_cam.vehicle \
			or (not _client.get_match().is_empty()) != _free_cam.in_match \
			or _placement.active() or _decorate.active() or _hub_editor.active()


# Detached: round the character (or what it rides), looking at it.
func _update_free_camera(target: Vector3, delta: float) -> void:
	var soldier := _soldier_of(_client.get_entity_id())
	if soldier != null:
		PlayerAppearance.set_first_person(_own, false)
	_view_from_eyes = false
	_vehicles.cockpit_of = 0
	var pivot := _camera_pivot(target)
	if _free_cam.vehicle >= 0:
		var cls := _vehicles.class_of(_free_cam.vehicle)
		var riding := _vehicles.riding(_client.get_entity_id())
		if int(_client.get_presented().get("seat", 0)) > 0 and not riding.is_empty():
			target = riding["position"]
		var bmin: Vector3 = cls.get("bounds_min", Vector3(-1, 0, -2))
		var bmax: Vector3 = cls.get("bounds_max", Vector3(1, 2, 2))
		pivot = target + Vector3.UP * maxf(1.0, (bmin.y + bmax.y) * 0.5)
	var at := _free_cam.position(_client.raycast, pivot, delta)
	if not bool(_battlefield.get("is_space", false)):
		at.y = _camera_lift(at, pivot, 0.3)
	_camera.position = at
	_camera.basis = _free_cam.basis()
	_view_pivot = pivot
	if soldier != null and at.distance_to(pivot) < FreeCamera.HIDE_BODY_WITHIN:
		soldier.model.visible = false


# The Stow / Draw key: puts the weapon in hand away (on foot, alive), or
# takes it out again. Stowed, the server fires, throws and reloads nothing.
func _toggle_stowed() -> void:
	if _client == null or not _client.is_spawned():
		return
	var own: Dictionary = _client.get_presented()
	if not bool(own.get("alive", false)) or int(own.get("vehicle", -1)) >= 0:
		return
	# The scanner in hand: put away, and the weapon drawn.
	if _scanner_code() != 0:
		_hub_ui.toggle_scanner()
		_stowed = false
		_play_stow_sound()
		return
	_stowed = not _stowed
	_zoom_step = 0
	_play_stow_sound()


# A weapon picked (its key) comes out if it was stowed, or in place of the
# scanner.
func _draw_weapon() -> void:
	if _scanner_code() != 0:
		_hub_ui.toggle_scanner()
		_stowed = false
		_play_stow_sound()
	elif _stowed:
		_stowed = false
		_play_stow_sound()


# The resource scanner as the input sends it: 0 away, else 1 + its mode (in
# the hand instead of the weapon, which fires nothing meanwhile).
func _scanner_code() -> int:
	return _hub_ui.scanner_code() if _hub_ui != null else 0


# The held weapons, as the server has them; when they change (a loadout
# equipped or changed), the hand held only fists (core unarmed_weapon: an
# empty slot) or nothing moves to a real weapon in the other hand slot.
func _refresh_weapons() -> void:
	_weapons = _client.get_weapons()
	var names := []
	for w: Dictionary in _weapons:
		names.append(str(w.get("name", "")))
	var key := ",".join(names)
	if key == _weapons_key:
		return
	_weapons_key = key
	# Another loadout's weapons (the slot the same, the gun not): the zoom
	# taken with the last gun is out (it stayed on the next).
	_zoom_step = 0
	var real := func(slot: int) -> bool:
		return slot < names.size() and names[slot] != "" and names[slot] != UNARMED_WEAPON
	if not real.call(_weapon):
		for slot in [0, 1]:
			if real.call(slot):
				_weapon = slot
				break


func _play_stow_sound() -> void:
	if _audio != null and _weapon < _weapons.size():
		_audio.play_2d(str((_weapons[_weapon] as Dictionary).get("weapon_change_sound", "")))


# A space battle's manned starfighters wear their side's insignia, as its
# soldiers do on the ground: a pilot flies their own ship of any side's
# chassis for theirs, so its look doesn't say whose it is. Not the one we're
# aboard; an empty one has none (a loaner in its hangar).
#
# Every manned vehicle does now, in a match or the world (bug report 126),
# its driver's insignia over it, filled with the vehicle's health and ringed
# with its shield, the driver's own put away (_vehicle_drivers).
func _update_ship_tags(own_team: int) -> void:
	var seen := {}
	var in_world: bool = _client.get_match().is_empty()
	var own_pvp_side := int(_client.get_player_status().get("pvp_side", -1)) if in_world else -1
	var people := {}
	if in_world:
		for remote: Dictionary in ClientLists.of(_client, &"get_remotes"):
			people[int(remote["id"])] = remote
	for v: Dictionary in _vehicle_drivers().values():
		var id := int(v["id"])
		var team := int(v.get("team", -1))
		var cls := _vehicles.class_of(int(v["vehicle"]))
		var ship := _vehicles.node_of(id)
		var top: Vector3 = cls.get("bounds_max", Vector3.ONE)
		var flyer := str(cls.get("kind", "")) == "flyer"
		var over := top.y + (SHIP_TAG_OVER if flyer else VEHICLE_TAG_OVER)
		if not flyer:
			over = maxf(over, VEHICLE_TAG_LOWEST)  # (a speeder bike's sat on its rider's head)
		var health := _vital(v, "health", "max_health")
		var shield := _vital(v, "shield", "max_shield")
		if not in_world:
			var friend: bool = own_team >= 0 and _client.is_allied(own_team, team)
			if _battle_ui.show_ship_tag(id, ship, team, own_team, friend, over, flyer):
				seen[id] = true
				_battle_ui.set_team_tag_vitals(id, health, shield)
		elif _hub_ui != null and people.has(int(v["driver"])):
			# Its driver's hologram, as on foot (_update_remotes): a city
			# battle side's insignia in its color, else their faction's.
			var who: Dictionary = people[int(v["driver"])]
			var side := int(who.get("pvp_side", -1))
			var shown := false
			if side >= 0:
				shown = _hub_ui.show_vehicle_hologram(id, ship, CityBattleHud.insignia(side), side == own_pvp_side,
						over, flyer, CityBattleHud.side_color(side, own_pvp_side))
			else:
				var factions: PackedStringArray = _client.get_factions()
				var their := int(who["team"])
				var faction := factions[their].to_lower() if their >= 0 and their < factions.size() else ""
				var insignia := "alliance" if faction.contains("rebel") \
						else ("empire" if faction.contains("imp") or faction.contains("empire") else "neutral")
				shown = _hub_ui.show_vehicle_hologram(id, ship, insignia,
						own_team < 0 or _client.is_allied(own_team, their), over, flyer)
			if shown:
				seen[id] = true
				_hub_ui.set_hologram_vitals(id, health, shield)
	for id: int in _ship_tags:
		if not seen.has(id):
			_battle_ui.forget_team_tag(id)
			if _hub_ui != null:
				_hub_ui.forget_hologram(id)
	_ship_tags = seen


# The vehicles wearing a hologram (_update_ship_tags), by their drivers:
# manned (not by us, nor with us at a gun), drawn and whole.
func _vehicle_drivers() -> Dictionary:
	var out := {}
	var me := int(_client.get_entity_id())
	for v: Dictionary in ClientLists.of(_client, &"get_vehicles"):
		var driver := int(v.get("driver", 0))
		if not bool(v["alive"]) or driver == 0 or driver == me or Array(v.get("gunners", [])).has(me):
			continue
		if _vehicles.node_of(int(v["id"])) != null:
			out[driver] = v
	return out


# Ships (docs/SHIPS.md): in the hub, the ship loadouts resolved now and then
# (a battle's client has no inventory: the picker lists these); in a space
# battle, our side's summon pads drawn on the hangar floors.
func _update_ships() -> void:
	if _client == null:
		return
	if _battlefield.is_empty():
		if _elapsed - _ship_choices_at >= 2.0 and _catalog_store != null and _client.has_method("get_ship_loadouts") \
				and _catalog_store.has_method("ship_loadout_stats"):
			_ship_choices_at = _elapsed
			_ship_choices = _resolve_ship_choices()
			_battle_ui.loadout_looks = _resolve_loadout_looks()
		_update_world_pads()
		return
	if _camera != null and is_instance_valid(_camera) and _camera.is_inside_tree():
		_fleet.update(_camera.global_position, _camera.get_world_3d().environment)
	if not bool(_battlefield.get("has_fleet", false)) or not _client.has_method("get_hangar_pads"):
		return
	var team := int(_client.get_presented().get("team", -1)) if _client.is_spawned() else -1
	if _pad_root == null or not is_instance_valid(_pad_root):
		var pads: Array = _client.get_hangar_pads()
		if pads.is_empty():
			return
		_pad_root = _build_pads(pads)
		_pad_team = -2
		_pad_holders = ""
	# Orbital Assault's pads on the ground: their posts' holders' (a quarter
	# second's look at who holds what is enough).
	var holders := _pad_holders
	if _elapsed - _pad_holders_at >= 0.25:
		_pad_holders_at = _elapsed
		holders = ""
		for post: Dictionary in _client.get_match().get("posts", []):
			holders += str(int(post.get("owner", -1)) + 1)
	if team != _pad_team or holders != _pad_holders:
		_pad_team = team
		_pad_holders = holders
		for node: Node3D in _pad_root.get_children():
			var post := int(node.get_meta("post", -1))
			if post < 0:
				node.visible = true  # (a hangar's: anyone's to summon on, bug report 86)
			else:
				var owner := int(holders.substr(post, 1)) - 1 if post < holders.length() else -1
				node.visible = true
				var ours := team >= 0 and owner == team
				var idle := _pad_idle_lit if bool(node.get_meta("ground", false)) else _pad_idle_material
				for part: Node in node.get_children():
					(part as MeshInstance3D).material_override = null if ours else idle


# The open world's landing pads by its starports (docs/CITY_BATTLES.md,
# Part 3): anyone's, always shown; drawn anew for another planet's.
func _update_world_pads() -> void:
	if not _client.has_method("get_hangar_pads") or _elapsed - _world_pads_at < 1.0:
		return
	_world_pads_at = _elapsed
	var pads: Array = _client.get_hangar_pads()
	# (A city battle's capital ships' hangars' pads after them: anyone's to
	# summon from, whichever side's hangar, bug reports 32 and 86.)
	# Drawn anew when any pad moves, not only when how many there are or
	# the first (a starport's, always the same) changes: Tatooine's every
	# big-town battle has 27 hangar pads, so the next battle's ships left the
	# last one's pads in the sky and their own hangars bare (bug reports 106
	# and 136).
	var key := ""
	for pad: Dictionary in pads:
		key += "%s %.2f;" % [str(pad["position"]), float(pad.get("yaw", 0.0))]
	var drawn := _pad_root != null and is_instance_valid(_pad_root)
	if key == _world_pads_key and drawn == not pads.is_empty():
		return
	_world_pads_key = key
	_clear_pads()
	if pads.is_empty():
		return
	_pad_root = _build_pads(pads)
	for node: Node3D in _pad_root.get_children():
		node.visible = true


func _resolve_ship_choices() -> Array:
	var out: Array = []
	var items: Array = _client.get_inventory()
	if _ship_names.is_empty():
		for def: Dictionary in _catalog:
			if str(def.get("kind", "")) == "ship_chassis":
				_ship_names[str(def.get("id", ""))] = str(def.get("name", ""))
	var loadouts: Array = _client.get_ship_loadouts()
	# Named as the Ships tabs name them (core ship_loadout_names, admin report
	# 279): the player's name, else the chassis's ("Vulture Droid").
	var names: Dictionary = _catalog_store.ship_loadout_names(loadouts, items) \
			if _catalog_store.has_method("ship_loadout_names") else {}
	for lo: Dictionary in loadouts:
		var spec: Dictionary = _catalog_store.ship_loadout_stats(lo, items)
		if spec.is_empty():
			continue
		var chassis := ""
		for item: Dictionary in items:
			if int(item.get("id", 0)) == int(lo.get("chassis_id", 0)):
				chassis = str(_ship_names.get(str(item.get("def_id", "")), ""))
		out.append({"slot": int(lo.get("slot_index", 0)),
				"name": str(names.get(int(lo.get("slot_index", 0)), spec.get("name", ""))),
				"chassis": chassis if chassis != "" else str(spec.get("vehicle", "")), "role": str(spec.get("role", "")),
				"faction": str(spec.get("faction", "")), "model": _ship_model(str(spec.get("vehicle", "")))})
	return out


# A Battlefront vehicle's model, from its export's ini (its first Model).
func _ship_model(vehicle: String) -> String:
	if _ship_models.has(vehicle):
		return _ship_models[vehicle]
	var model: String = preload("res://ui/carousel_stage.gd").vehicle_model(vehicle)
	_ship_models[vehicle] = model
	return model


# The character loadouts as the spawn carousel draws them (battle_ui
# loadout_looks), in the order the server builds them: what each shows, as
# the world shows it (core resolve_worn_models), and its primary's model.
func _resolve_loadout_looks() -> Array:
	if not _catalog_store.has_method("worn_models"):
		return []
	if _def_models.is_empty():
		for def: Dictionary in _catalog:
			_def_models[str(def.get("id", ""))] = str(def.get("model", ""))
			_def_anim_sets[str(def.get("id", ""))] = str(def.get("anim_set", "rifle"))
	var species := str(_config.get("species", "human"))
	var gender := str(_config.get("gender", "male"))
	var items: Array = _client.get_inventory()
	var out: Array = []
	for lo: Dictionary in _client.get_character_loadouts():
		var weapon := ""
		var anim_set := "rifle"
		for item: Dictionary in items:
			if int(item.get("id", 0)) == int(lo.get("primary_id", 0)):
				weapon = str(_def_models.get(str(item.get("def_id", "")), ""))
				anim_set = str(_def_anim_sets.get(str(item.get("def_id", "")), "rifle"))
		out.append({"name": str(lo.get("name", "")), "species": species, "gender": gender,
				"appearance": str(_config.get("appearance", "{}")),
				"worn": str(_catalog_store.worn_models(species, gender, lo, items)), "weapon": weapon,
				"anim_set": anim_set})
	return out


# The Mount key in a space battle: on our side's pad, on foot, the picker
# (every ship loadout: any side's chassis flies for ours).
func _open_ship_picker() -> void:
	if not _client.is_spawned() or int(_client.get_presented().get("vehicle", -1)) >= 0:
		return
	if not _client.has_method("get_pad_here") or _client.get_pad_here() < 0:
		if _battlefield.is_empty():
			_battle_ui.add_feed_line("Stand on one of a starport's landing pads to summon a ship.")
			return
		_battle_ui.add_feed_line("Stand on a summon pad in a hangar to summon a ship." if bool(_battlefield.get("is_space", false))
				else "Stand on a summon pad in a hangar, or on one your side holds, to summon a ship.")
		return
	if _ship_choices.is_empty():
		_battle_ui.add_feed_line(NO_SHIP_NOTICE)
		return
	_battle_ui.open_ship_picker(_ship_choices.duplicate())


# A new battle: its own hangars.
func _clear_pads() -> void:
	if _pad_root != null and is_instance_valid(_pad_root):
		_pad_root.queue_free()
	_pad_root = null
	_pad_team = -2


# Each pad: a faint plate the size of the ships it takes, edged brighter.
func _build_pads(pads: Array) -> Node3D:
	var root := Node3D.new()
	root.name = "SummonPads"
	_world.add_child(root)
	var fill := StandardMaterial3D.new()
	fill.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	fill.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	fill.albedo_color = Color(0.45, 0.75, 1.0, 0.12)
	fill.cull_mode = BaseMaterial3D.CULL_DISABLED
	var edge := fill.duplicate() as StandardMaterial3D
	edge.albedo_color = Color(0.55, 0.85, 1.0, 0.55)
	_pad_idle_material = fill.duplicate() as StandardMaterial3D
	# (Mid-grey, to show on Hoth's snow as on dark ground: a light one vanished there.)
	_pad_idle_material.albedo_color = Color(0.5, 0.5, 0.5, 0.22)
	# A pad on open ground (a starport's, Orbital Assault's at a post) is
	# lit as the ground under it is: unshaded, its plate glowed pale blue
	# over the dark at night, and read as a pool of water.
	var ground_fill := fill.duplicate() as StandardMaterial3D
	ground_fill.shading_mode = BaseMaterial3D.SHADING_MODE_PER_PIXEL
	var ground_edge := edge.duplicate() as StandardMaterial3D
	ground_edge.shading_mode = BaseMaterial3D.SHADING_MODE_PER_PIXEL
	_pad_idle_lit = _pad_idle_material.duplicate() as StandardMaterial3D
	_pad_idle_lit.shading_mode = BaseMaterial3D.SHADING_MODE_PER_PIXEL
	const T := 0.25  # m: an edge's width
	for pad: Dictionary in pads:
		var hw := float(pad.get("half_width", 1.0))
		var hl := float(pad.get("half_length", 1.0))
		var node := Node3D.new()
		node.set_meta("team", int(pad.get("team", -1)))
		node.set_meta("post", int(pad.get("post", -1)))
		# A hangar's pad is on its deck, level; one on open ground (a
		# starport's, level only to a meter; a post's, to a meter and a half)
		# follows the ground, just over it: drawn flat and lifted clear of
		# its bumps, it stood a soldier's knees deep over level ground, plants
		# through it.
		var on_ground := not (int(pad.get("post", -1)) < 0 and int(pad.get("team", -1)) >= 0)
		node.set_meta("ground", on_ground)
		node.position = (pad["position"] as Vector3) + Vector3(0, 0.0 if on_ground else 0.06, 0)
		node.rotation.y = float(pad.get("yaw", 0.0))
		node.visible = false
		root.add_child(node)
		if on_ground:
			var heights := _pad_ground_heights(node.position, node.rotation.y, hw, hl)
			var plate_g := MeshInstance3D.new()
			plate_g.mesh = _ground_pad_mesh(heights, hw, hl, Rect2(-hw, -hl, hw * 2.0, hl * 2.0), ground_fill)
			plate_g.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			node.add_child(plate_g)
			for rect: Rect2 in [Rect2(-hw, hl - T * 0.5, hw * 2.0, T), Rect2(-hw, -hl - T * 0.5, hw * 2.0, T),
					Rect2(hw - T * 0.5, -hl, T, hl * 2.0), Rect2(-hw - T * 0.5, -hl, T, hl * 2.0)]:
				var line_g := MeshInstance3D.new()
				line_g.mesh = _ground_pad_mesh(heights, hw, hl, rect, ground_edge, PAD_EDGE_RISE)
				line_g.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
				node.add_child(line_g)
			continue
		var plate := MeshInstance3D.new()
		var plane := PlaneMesh.new()
		plane.size = Vector2(hw * 2.0, hl * 2.0)
		plane.material = fill
		plate.mesh = plane
		plate.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		node.add_child(plate)
		for side: Array in [[Vector3(0, 0, hl), Vector2(hw * 2.0, T)], [Vector3(0, 0, -hl), Vector2(hw * 2.0, T)],
				[Vector3(hw, 0, 0), Vector2(T, hl * 2.0)], [Vector3(-hw, 0, 0), Vector2(T, hl * 2.0)]]:
			var line := MeshInstance3D.new()
			var strip := PlaneMesh.new()
			strip.size = side[1]
			strip.material = edge
			line.mesh = strip
			line.position = side[0] + Vector3(0, 0.01, 0)
			line.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			node.add_child(line)
	return root


# A pad on open ground: how far over the ground its plate is drawn (clear of
# the drawn terrain between the points it's felt at), its edges a little
# higher still, and how far apart those points are.
const PAD_GROUND_RISE := 0.08
const PAD_EDGE_RISE := 0.02
const PAD_GROUND_STEP := 2.0


# The ground under a pad on open ground standing at `at` turned `yaw`: its
# heights (from `at`) every PAD_GROUND_STEP or so over its outline, rows
# along its length: {"nx", "nz", "y": PackedFloat32Array}. Felt as a lying
# body is (_ground_fit): the drawn terrain where the server's ground there is
# its terrain and the two are within a metre, else the server's ground.
func _pad_ground_heights(at: Vector3, yaw: float, hw: float, hl: float) -> Dictionary:
	var nx := maxi(1, ceili(hw * 2.0 / PAD_GROUND_STEP))
	var nz := maxi(1, ceili(hl * 2.0 / PAD_GROUND_STEP))
	var ys := PackedFloat32Array()
	ys.resize((nx + 1) * (nz + 1))
	var turn := Basis(Vector3.UP, yaw)
	var feel := _client != null and _client.has_method("get_ground_height")
	for j in nz + 1:
		for i in nx + 1:
			var y := 0.0
			if feel:
				var p := at + turn * Vector3(-hw + hw * 2.0 * i / nx, 0, -hl + hl * 2.0 * j / nz)
				var floor_y := float(_client.get_ground_height(p.x, p.z, at.y + 1.0))
				var terrain := float(_client.get_ground_height(p.x, p.z, -1.0e6))
				var drawn := _terrain_height(p.x, p.z)
				var h := drawn if not is_nan(drawn) and absf(floor_y - terrain) < 0.05 and absf(drawn - floor_y) < 1.0 \
						else floor_y
				# (Nothing sensible felt there: the pad's own height.)
				y = h - at.y if not is_nan(h) and absf(h - at.y) < 3.0 else 0.0
			ys[j * (nx + 1) + i] = y
	return {"nx": nx, "nz": nz, "y": ys}


# The ground's height (from the pad's middle) at pad-local (x, z), between
# the points _pad_ground_heights felt.
static func _pad_ground_at(heights: Dictionary, hw: float, hl: float, x: float, z: float) -> float:
	var nx := int(heights["nx"])
	var nz := int(heights["nz"])
	var ys: PackedFloat32Array = heights["y"]
	var u := clampf((x + hw) / (hw * 2.0) * nx, 0.0, nx)
	var w := clampf((z + hl) / (hl * 2.0) * nz, 0.0, nz)
	var i := mini(int(u), nx - 1)
	var j := mini(int(w), nz - 1)
	var fu := u - i
	var fw := w - j
	var a := ys[j * (nx + 1) + i]
	var b := ys[j * (nx + 1) + i + 1]
	var c := ys[(j + 1) * (nx + 1) + i]
	var d := ys[(j + 1) * (nx + 1) + i + 1]
	return lerpf(lerpf(a, b, fu), lerpf(c, d, fu), fw)


# A piece of a pad on open ground (its plate, or one of its edges: `rect` in
# its own x, z) laid over the ground felt under it, PAD_GROUND_RISE (and
# `rise`) over it, facing up.
static func _ground_pad_mesh(heights: Dictionary, hw: float, hl: float, rect: Rect2, material: Material,
		rise := 0.0) -> ArrayMesh:
	var cx := maxi(1, ceili(rect.size.x / PAD_GROUND_STEP))
	var cz := maxi(1, ceili(rect.size.y / PAD_GROUND_STEP))
	var tool := SurfaceTool.new()
	tool.begin(Mesh.PRIMITIVE_TRIANGLES)
	var at := func(i: int, j: int) -> Vector3:
		var x := rect.position.x + rect.size.x * i / cx
		var z := rect.position.y + rect.size.y * j / cz
		return Vector3(x, _pad_ground_at(heights, hw, hl, x, z) + PAD_GROUND_RISE + rise, z)
	for j in cz:
		for i in cx:
			var p00: Vector3 = at.call(i, j)
			var p10: Vector3 = at.call(i + 1, j)
			var p01: Vector3 = at.call(i, j + 1)
			var p11: Vector3 = at.call(i + 1, j + 1)
			# (Clockwise seen from above, a positive x z cross product: Godot's
			# front faces, facing up, as SwgWater's.)
			for v: Vector3 in [p00, p10, p01, p10, p11, p01]:
				tool.set_normal(Vector3.UP)
				tool.add_vertex(v)
	var mesh := tool.commit()
	mesh.surface_set_material(0, material)
	return mesh


# The Swap Ammo key (bug report 189): the loadout in hand's Std Ammo slot goes
# from standard rounds (plain Standard Tibanna Cells) to the special ones
# carried (burning, cryo, ion cells), a kind a press, and back to standard.
# Saved as that loadout, so the server checks it and its guns take the new
# stack's rounds. Out in the world (city battles too); a queued battle's
# loadouts are what they brought.
func _swap_ammo() -> void:
	if _client == null or not _client.is_spawned():
		return
	if not _client.get_match().is_empty():
		_local_notice("Ammo can't be swapped in a queued battle: its loadouts are what you brought.")
		return
	var active_idx := int(_client.get_player_status().get("active_loadout", 0))
	var loadout := {}
	for lo: Dictionary in _client.get_character_loadouts():
		if int(lo.get("slot_index", -1)) == active_idx:
			loadout = lo.duplicate(true)
			break
	if loadout.is_empty():
		return
	var gear: Dictionary = loadout.get("gear_ids", {})
	var inventory: Array = _client.get_inventory()
	var defs := _ammo_defs()
	var next := next_standard_ammo(int(gear.get("ammo_standard", 0)), inventory, defs)
	if next <= 0:
		_local_notice("No other standard ammo to swap to: Standard Tibanna Cells come from gear vendors, the " +
				"Bazaar's General Store and Weaponsmiths; special cells from Weaponsmiths.")
		return
	gear["ammo_standard"] = next
	loadout["gear_ids"] = gear
	_client.save_loadout(active_idx, loadout)
	var label := "?"
	var count := 0
	for inst: Dictionary in inventory:
		if int(inst.get("id", 0)) == next:
			label = str((defs.get(str(inst.get("def_id", "")), {}) as Dictionary).get("name", inst.get("def_id", "")))
			count = int(inst.get("quantity", 0))
	var key := Settings.binding_name(_settings.bindings["swap_ammo"]) if _settings.bindings.has("swap_ammo") else "U"
	_local_notice("Std Ammo: %s (%d). %s swaps again." % [label, count, key])


# Standard ammo defs by id ({} until the catalog's read): what the Swap Ammo
# key picks among.
var _ammo_def_cache := {}
func _ammo_defs() -> Dictionary:
	if _ammo_def_cache.is_empty():
		for def: Dictionary in _catalog:
			if str(def.get("kind", "")) == "ammo" and str(def.get("ammo_class", "")) == "standard":
				_ammo_def_cache[str(def.get("id", ""))] = def
	return _ammo_def_cache


# What the Swap Ammo key puts in the Std Ammo slot after `current` (an item
# id; 0 none): of the standard ammo carried (`defs`: by def id, each with
# generic_ammo), the biggest stack of each kind, plain first and then the
# special kinds by name, the one after current's kind, round to the first.
# 0: nothing else to swap to.
static func next_standard_ammo(current: int, inventory: Array, defs: Dictionary) -> int:
	var best := {}  # def id -> its biggest stack
	for inst: Dictionary in inventory:
		var def_id := str(inst.get("def_id", ""))
		if not defs.has(def_id) or int(inst.get("quantity", 0)) <= 0:
			continue
		if not best.has(def_id) or int(inst.get("quantity", 0)) > int((best[def_id] as Dictionary).get("quantity", 0)):
			best[def_id] = inst
	var kinds: Array = best.keys()
	kinds.sort_custom(func(a: String, b: String) -> bool:
		var plain_a := bool((defs[a] as Dictionary).get("generic_ammo", false))
		var plain_b := bool((defs[b] as Dictionary).get("generic_ammo", false))
		if plain_a != plain_b:
			return plain_a
		return str((defs[a] as Dictionary).get("name", a)) < str((defs[b] as Dictionary).get("name", b)))
	if kinds.is_empty():
		return 0
	var at := -1
	for i in kinds.size():
		for inst: Dictionary in inventory:
			if int(inst.get("id", 0)) == current and str(inst.get("def_id", "")) == kinds[i]:
				at = i
	var next_id := int((best[kinds[(at + 1) % kinds.size()]] as Dictionary).get("id", 0))
	return 0 if next_id == current else next_id


# Whether the gun in hand is out of rounds and can't fire (bug report 189):
# a clip gun's clip and spare empty, or a counted gun on heat (its spare
# rounds tracked, reserve 0). Unlimited (reserve -1), blades, Battlefront's
# own guns on heat (no ammo class: their reserve is 0 with nothing counted)
# and standard guns (backup power, 80% damage: BattleUI.on_backup_power, the
# owner, 2026-12-28, report 342) never are: no empty click for those.
static func _out_of_ammo(weapon: Dictionary, rounds: int, reserve: int) -> bool:
	if weapon.is_empty() or str(weapon.get("projectile", "")) == "melee" \
			or str(weapon.get("ammo_class", "none")) == "standard":
		return false
	if int(weapon.get("rounds_per_clip", 0)) > 0:
		return rounds <= 0 and reserve == 0
	return reserve == 0 and str(weapon.get("ammo_class", "none")) != "none"


# The backup-power notice (report 342): {"show": say it now, "shown": the
# state after}. Shown on the first shot fired on backup power (`firing`) and
# not again till a standard gun has rounds (then it's due again the next time
# they run out). Other guns (heavy, uncounted, blades) leave it as it was.
static func next_backup_notice(shown: bool, weapon: Dictionary, rounds: int, reserve: int, firing: bool) -> Dictionary:
	if BattleUI.on_backup_power(weapon, rounds, reserve):
		return {"show": firing and not shown, "shown": shown or firing}
	if str(weapon.get("ammo_class", "")) == "standard" and str(weapon.get("projectile", "")) != "melee" \
			and reserve >= 0 and (reserve > 0 or rounds > 0):
		return {"show": false, "shown": false}
	return {"show": false, "shown": shown}


# What the first shot on backup power says (report 342): the 80%, where
# standard rounds come from, and the Swap Ammo key if there's special ammo to
# swap to.
func _backup_power_notice() -> String:
	var text := "Out of Standard Tibanna Cells: your standard guns fire on backup power (80% damage). Restock " + \
			"from gear vendors, the Bazaar's General Store, Weaponsmiths or ammo droids (into your Std Ammo slot)."
	var active_idx := int(_client.get_player_status().get("active_loadout", 0))
	var current := 0
	for lo: Dictionary in _client.get_character_loadouts():
		if int(lo.get("slot_index", -1)) == active_idx:
			current = int((lo.get("gear_ids", {}) as Dictionary).get("ammo_standard", 0))
	if _client.get_match().is_empty() and next_standard_ammo(current, _client.get_inventory(), _ammo_defs()) > 0:
		var key := Settings.binding_name(_settings.bindings["swap_ammo"]) if _settings.bindings.has("swap_ammo") else "U"
		text += " Or press %s to swap to the other ammo you carry." % key
	return text


func _toggle_equipped_mount() -> void:
	if _client == null or not _client.is_spawned() or _hub_ui == null:
		return
	var loadouts: Array = _client.get_character_loadouts()
	var active_idx := int(_client.get_player_status().get("active_loadout", 0))
	var mount_id := 0
	for lo: Dictionary in loadouts:
		if int(lo.get("slot_index", -1)) == active_idx:
			mount_id = int((lo.get("gear_ids", {}) as Dictionary).get("mount", 0))
			break
	if mount_id <= 0:
		_hub_ui.show_local_notice("No speeder or mount equipped in the Mount slot.")
		return
	_use_item(mount_id)


# An item used (the Mount key's mount, or the inventory's Use). A mount or
# speeder's (Call / Put Away) with only our own ship out puts the ship away
# (the server's call_vehicle), and calling that again needs a landing pad:
# the confirm screen asks first, Put Away using it, Cancel keeping the ship
# (bug report 178). Mounts and speeders go without asking.
func _use_item(iid: int) -> void:
	if _client == null:
		return
	if _hub_ui != null and _client.get_match().is_empty() and _is_vehicle_item(iid) \
			and not _vehicles.ship_to_put_away(ClientLists.of(_client, &"get_vehicles"), _client.get_entity_id()).is_empty():
		_hub_ui.open_confirm(PUT_SHIP_AWAY_TITLE, PUT_SHIP_AWAY_TEXT, "Put Away",
				func() -> void: _client.use_item(iid))
		_capture_mouse(false)
		return
	_client.use_item(iid)


# Whether an item of ours is a mount or speeder (its def's kind "vehicle").
func _is_vehicle_item(iid: int) -> bool:
	var def_id := ""
	for item: Dictionary in _client.get_inventory():
		if int(item.get("id", 0)) == iid:
			def_id = str(item.get("def_id", ""))
			break
	if def_id == "":
		return false
	for def: Dictionary in _catalog:
		if str(def.get("id", "")) == def_id:
			return str(def.get("kind", "")) == "vehicle"
	return false


func _exit_tree() -> void:
	_dispose_resources()


func _dispose_resources() -> void:
	_drop_people_loading()
	for person: Variant in _people.values():
		if person != null and is_instance_valid(person):
			(person as Node).free()
	_people.clear()
	_people_colors.clear()
	if _pickups != null:
		_pickups.dispose()
		_pickups = null
	if _effects != null:
		Soldier.effects = null
		_effects.dispose()
		_effects = null
	if _audio != null:
		Soldier.audio = null
		_audio.dispose()
		_audio = null
	if _world_audio != null:
		_world_audio.dispose()
		_world_audio = null


# Leaving the session: back to whoever started it (a tool, a test), or the
# title screen (`to_title`, the pause menu's Exit to Title Screen, or a
# session the title screen began); `to_desktop` quits the game.
func _finish(forced_exit: int, to_desktop := false, to_title := false) -> void:
	if _exiting:
		return
	_exiting = true
	var stats: Dictionary = _client.get_stats() if _client != null else {}
	var at: Vector3 = _client.get_presented().get("position", Vector3.ZERO) if _client != null else Vector3.ZERO
	print("left at Galaxies (%.2f, %.2f, %.2f)" % [-at.x, at.y, at.z])
	print("combat: %d hits, %d kills, %d deaths, %d explosions seen" % [_hits, _kills, _deaths, _explosions_seen + _vehicles.exploded])
	var game: Dictionary = _client.get_match() if _client != null else {}
	if not game.is_empty():
		var own: Dictionary = _client.get_presented()
		print("match: %s, tickets %d to %d; team %s, %d captures" % [
				game["phase"], ceili(game["tickets"][0]), ceili(game["tickets"][1]),
				_battle_ui._team_name(int(own["team"])), own["captures"]])
	if _client != null:
		print("status %s, entity %d, %d ticks, %d snapshots, %d corrections (max %.3f m), rtt %.0f ms, saw other players: %s" % [
				_client.get_status(), _client.get_entity_id(), stats.get("ticks", 0), stats.get("snapshots", 0),
				stats.get("corrections", 0), stats.get("max_correction", 0.0), stats.get("rtt_ms", 0.0), _saw_remote])
	var spawned: bool = _client != null and _client.is_spawned()
	var code := forced_exit if forced_exit >= 0 else (0 if spawned and (_saw_remote or _solo) else 1)
	if to_desktop:
		# Exit to Desktop: left the server like any leaving (saved), behind
		# the exit screen (prepare_exit), then gone.
		ExitScreen.leave(get_tree(), code, _exit_art())
		return
	_leave()
	_dispose_resources()
	_emit_or_menu(code, to_title)


# The window's close button or Alt+F4: left as by Exit to Desktop.
func _notification(what: int) -> void:
	if what == NOTIFICATION_WM_CLOSE_REQUEST:
		ExitScreen.leave(get_tree(), 0, _exit_art())


func _exit_art() -> RefCounted:
	return _loading_screen.art if _loading_screen != null else null


# Leaving the game (ui/exit_screen.gd, its screen up and moving): what
# mustn't be lost first, then the process ends without freeing any of this.
# An F11 screenshot being written is finished, and a bug report's or the
# website's screenshot going up gets up to 5 s. Then the server's told
# we've gone (the Goodbye that saves us and takes us out of the world).
# Hosting, we wait for our server to let us go (at most 0.3 s), then it
# saves every world and stops on a thread of its own; online, the Goodbye's
# copies get 0.1 s to go out (the server doesn't answer one).
func prepare_exit(screen: Control = null) -> void:
	if _exit_prepared:
		return
	_exit_prepared = true
	_exiting = true
	process_mode = Node.PROCESS_MODE_DISABLED  # (the HUD, the world, its audio: nothing more of them is needed)
	_capture_mouse(false)
	var tree := get_tree()
	if _site_shot_task >= 0:
		while not WorkerThreadPool.is_task_completed(_site_shot_task):
			await tree.process_frame
		WorkerThreadPool.wait_for_task_completion(_site_shot_task)
		_site_shot_task = -1
	if _client != null and (_bug_shot_watch or _site_shot_watch):
		if screen != null:
			screen.set("subtitle", "Sending your screenshot...")
		var sending_until := Time.get_ticks_msec() + 5000
		while Time.get_ticks_msec() < sending_until:
			_client.update()
			var upload: Dictionary = _client.get_bug_shot_upload()
			if upload.is_empty() or bool(upload.get("done", false)) or bool(upload.get("failed", false)):
				break
			await tree.process_frame
	if screen != null:
		screen.set("subtitle", "Saving your character...")
	var server := _server
	_server = null
	var before: int = server.get_client_count() if server != null else 0
	if _client != null:
		_client.leave()
	var until := Time.get_ticks_msec() + (300 if before > 0 else 100)
	while Time.get_ticks_msec() < until:
		if server != null:
			server.update()  # (nothing, while it runs on its own thread)
			if before > 0 and server.get_client_count() < before:
				break
		await tree.process_frame
	if server != null:
		var thread := Thread.new()
		thread.start(server.stop)
		while thread.is_alive():
			await tree.process_frame
		thread.wait_to_finish()


# Where we are, for the music player (MusicCatalog.pool_key's contexts): a
# match, a dungeon, a city battle round us, a cantina, a town or the wilds
# of the planet. {} while we're not in the world yet (still loading).
func _music_context(in_match: bool) -> Dictionary:
	if in_match:
		return {"kind": "match"}
	if _client == null or not _client.is_spawned():
		return {}
	var planet := _world_bake.get_file().get_slice("_", 0).to_lower()
	if planet.begins_with("dungeon"):
		return {"kind": "dungeon", "planet": planet}
	var battle: Dictionary = ClientLists.dict(_client, &"get_city_battle")
	if not battle.is_empty() and str(battle.get("phase", "")) != "ended":
		var at: Vector3 = _client.get_presented()["position"]
		var center: Vector3 = battle.get("center", Vector3.ZERO)
		if Vector2(at.x - center.x, at.z - center.z).length() <= float(battle.get("area_radius", 0.0)):
			return {"kind": "battle", "planet": planet}
	if _indoors and _in_cantina():
		return {"kind": "cantina", "planet": planet}
	var kind := "town" if _world_audio != null and _world_audio.in_town() else "world"
	return {"kind": kind, "planet": planet, "hour": Lighting.hour()}


func _in_cantina() -> bool:
	for building in _near_rooms:
		if is_instance_valid(building) and building.has_meta(CantinaLights.CANTINA) \
				and SwgBuilding.room_at(building, _camera.global_position) >= 0:
			return true
	return false


# The pause menu's Report Bug: to the server we play on, which keeps it with
# who and where we are; in a game we host ourselves (or with no server to
# take it), into a file in the user folder instead.
func _report_bug(text: String) -> void:
	var context := _bug_context()
	var shot: PackedByteArray = _pause_menu.bug_shot
	if _server == null and _client != null and _client.send_bug_report(text, context, shot):
		_pause_menu.bug_report_sent(_client)
		_bug_shot_watch = not shot.is_empty()
		return
	DirAccess.make_dir_recursive_absolute("user://bug_reports")
	var path := "user://bug_reports/bug_%s.txt" % Time.get_datetime_string_from_system(false).replace(":", "-")
	var file := FileAccess.open(path, FileAccess.WRITE)
	if file == null:
		_pause_menu.bug_report_done("Couldn't save the report (%s)." % error_string(FileAccess.get_open_error()), false)
		return
	file.store_string("%s\n\n%s\n" % [text, context.replace("; ", "\n")])
	file.close()
	if not shot.is_empty():
		var image_file := FileAccess.open(path.get_basename() + ".jpg", FileAccess.WRITE)
		if image_file != null:
			image_file.store_buffer(shot)
			image_file.close()
	_pause_menu.bug_report_done("Saved to %s" % ProjectSettings.globalize_path(path))


# Whom Report Player offers when the menu opens: the player the reticle is on
# (else a locked target), those near (nearest first) and those lately heard in
# chat. The server knows who's a real player: a bot picked is refused there.
func _prepare_player_report() -> void:
	if _pause_menu == null or _client == null:
		return
	var own: Dictionary = _client.get_presented()
	var own_name := str(own.get("name", ""))
	var aimed_id: int = _battle_ui.aimed_entity() if _battle_ui != null else 0
	if aimed_id == 0:
		aimed_id = int(_client.get_player_status().get("target", 0))
	var aimed := ""
	var near: Array = []
	for remote: Dictionary in ClientLists.of(_client, &"get_remotes"):
		var remote_name := str(remote.get("name", ""))
		if remote_name == "" or remote_name == own_name or int(remote.get("look", 0)) > 0 \
				or int(remote.get("actor_kind", 0)) != 0:
			continue  # (a person of the world's, a creature or a bandit isn't a player)
		if int(remote["id"]) == aimed_id:
			aimed = remote_name
		near.append(remote)
	var from: Vector3 = own.get("position", Vector3.ZERO)
	near.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return from.distance_squared_to(a["position"]) < from.distance_squared_to(b["position"]))
	var near_names: Array = []
	for remote: Dictionary in near:
		near_names.append(str(remote["name"]))
	_pause_menu.set_report_candidates(aimed, near_names,
			_chat.recent_speakers(own_name) if _chat != null else [])


# The pause menu's Report Player: to the server we play on, which keeps it
# with the player's last chat. With none to take it (a game we host
# ourselves), the menu says so.
func _report_player(target: String, reason: int, text: String) -> void:
	if _server == null and _client != null and _client.send_player_report(target, reason, text):
		_pause_menu.player_report_sent(_client)
		return
	_pause_menu.player_report_done("There's no server to send this to here.", false)


# The screen as it is, for a bug report (bug report 40): at most 1600 wide,
# a JPEG under BUG_SHOT_MAX bytes (core/persistence.h max_bug_shot).
func _bug_screenshot() -> PackedByteArray:
	var image := get_viewport().get_texture().get_image()
	if image == null or image.is_empty():
		return PackedByteArray()
	image.convert(Image.FORMAT_RGB8)
	if image.get_width() > 1600:
		image.resize(1600, roundi(image.get_height() * 1600.0 / image.get_width()), Image.INTERPOLATE_BILINEAR)
	for quality: float in [0.8, 0.65, 0.5, 0.35]:
		var bytes := image.save_jpg_to_buffer(quality)
		if bytes.size() <= BUG_SHOT_MAX:
			return bytes
	return PackedByteArray()


# A bug report's screenshot gone up, or not: told once.
func _watch_bug_shot() -> void:
	if not _bug_shot_watch or _client == null:
		return
	var upload: Dictionary = _client.get_bug_shot_upload()
	var done := bool(upload.get("done", false))
	if not done and not bool(upload.get("failed", false)) and not upload.is_empty():
		return
	_bug_shot_watch = false
	var message := "Screenshot sent with your bug report." if done else "The screenshot couldn't be sent (your report was)."
	if _hub_ui != null:
		_hub_ui.show_local_notice(message)
	print(message)


# The quest log's key pressed, and not the quest tracker's (Shift+L): L's own
# binding fires with Shift held too.
func _quest_log_pressed(event: InputEvent) -> bool:
	return event.is_action_pressed("quest_log") and not event.is_action_pressed("quest_tracker")


# F10: the HUD hidden (or back). Nothing of the game's own is touched: the
# viewport draws no 2D layer, the camera nothing on TeamTags.LAYER.
func _set_hud_hidden(hidden: bool) -> void:
	if hidden == _hud_hidden:
		return
	_hud_hidden = hidden
	if hidden:
		_hud_canvas_mask = get_viewport().canvas_cull_mask
		get_viewport().canvas_cull_mask = 0
		_keep_hud_hidden()
		return
	get_viewport().canvas_cull_mask = _hud_canvas_mask
	for camera: Camera3D in _hud_cameras:
		if is_instance_valid(camera):
			camera.cull_mask |= TeamTags.LAYER
	_hud_cameras.clear()


# Each frame while hidden: whichever camera is looking (a vehicle's, a
# turret's...) draws nothing on TeamTags.LAYER either.
func _keep_hud_hidden() -> void:
	if not _hud_hidden:
		return
	var camera := get_viewport().get_camera_3d()
	if camera != null and (camera.cull_mask & TeamTags.LAYER) != 0:
		camera.cull_mask &= ~TeamTags.LAYER
		_hud_cameras.append(camera)


# End (an admin's): the planet's city battle called off, asked first (the
# server checks they're an admin too). Anyone else's does nothing. True if
# it was an admin's.
func _ask_end_city_battle() -> bool:
	if _client == null or _hub_ui == null or _client.get_status() != "connected" \
			or not bool(_client.get_player_status().get("admin", false)):
		return false
	var battle: Dictionary = ClientLists.dict(_client, &"get_city_battle") if _client.get_match().is_empty() else {}
	if battle.is_empty() or str(battle.get("phase", "")) == "ended":
		_local_notice("There's no city battle on to end.")
		return true
	var town := str(battle.get("town", ""))
	_hub_ui.open_confirm("END THE CITY BATTLE?",
			"The battle for %s ends now, with no winner. The next one starts at the next :00 or :30." % town,
			"End Battle", func() -> void: _client.send_chat("/citybattle cancel"))
	_capture_mouse(false)
	return true


# F11: the screen as it is, full size: saved as a PNG in the user folder,
# and an admin's on a server sent for the website (encoded off the main
# thread; see _watch_site_shot).
func _site_screenshot() -> void:
	# The owner's key only: an admin on a server (the server checks too).
	# Anyone else's F11 does nothing, not even a local save.
	if _server != null or _client == null or _client.get_status() != "connected" \
			or not bool(_client.get_player_status().get("admin", false)):
		return
	if _site_shot_task >= 0:
		_local_notice("Still saving the last screenshot.")
		return
	var image := get_viewport().get_texture().get_image()
	if image == null or image.is_empty():
		return
	image.convert(Image.FORMAT_RGB8)
	DirAccess.make_dir_recursive_absolute("user://screenshots")
	_site_shot_path = ProjectSettings.globalize_path("user://screenshots/swbfo_%s.png"
			% Time.get_datetime_string_from_system(false).replace(":", "-"))
	_site_shot_send = true  # (an admin's, on a server: checked above)
	_site_shot_context = _shot_context()
	_site_shot_image = image
	_site_shot_bytes = PackedByteArray()
	_site_shot_task = WorkerThreadPool.add_task(_encode_site_shot, false, "site screenshot")


# On a worker thread (the image is this task's alone): the PNG, and the WebP
# to send, as good as fits.
func _encode_site_shot() -> void:
	_site_shot_image.save_png(_site_shot_path)
	if not _site_shot_send:
		return
	for quality: float in [0.95, 0.9, 0.8, 0.7]:
		var bytes := _site_shot_image.save_webp_to_buffer(true, quality)
		if bytes.size() <= SITE_SHOT_MAX:
			_site_shot_bytes = bytes
			return


# F11's screenshots: told once saved; queued to go up, one at a time (never
# while a bug report's is going: they share the client's upload); told if
# one doesn't make it (the server tells when one's kept, or why not).
func _watch_site_shot() -> void:
	if _site_shot_task >= 0 and WorkerThreadPool.is_task_completed(_site_shot_task):
		WorkerThreadPool.wait_for_task_completion(_site_shot_task)
		_site_shot_task = -1
		_site_shot_image = null
		var message := ("Screenshot saved: %s" % _site_shot_path) if FileAccess.file_exists(_site_shot_path) \
				else "The screenshot couldn't be saved."
		if _site_shot_send and not _site_shot_bytes.is_empty():
			_site_shot_queue.append({"bytes": _site_shot_bytes, "context": _site_shot_context})
			message += " Sending it for the website."
		elif _site_shot_send:
			message += " (Too big to send for the website.)"
		_site_shot_bytes = PackedByteArray()
		_local_notice(message)
	if _client == null:
		return
	if _site_shot_watch:
		var upload: Dictionary = _client.get_bug_shot_upload()
		if upload.is_empty() or bool(upload.get("done", false)):
			_site_shot_watch = false
		elif bool(upload.get("failed", false)):
			_site_shot_watch = false
			_local_notice("A screenshot couldn't be sent for the website (it's saved on your computer).")
		return
	if _site_shot_queue.is_empty() or _bug_shot_watch or _elapsed - _site_shot_sent_at < SITE_SHOT_GAP:
		return
	var next: Dictionary = _site_shot_queue.pop_front()
	if _client.send_site_shot(next["bytes"], next["context"]):
		_site_shot_watch = true
		_site_shot_sent_at = _elapsed
	else:
		_local_notice("A screenshot couldn't be sent for the website (it's saved on your computer).")


# What a website screenshot says about where it was taken (for its caption):
# a bug report's context, the time of day and weather, and whether the HUD
# was showing.
func _shot_context() -> String:
	return "%s; hour %.1f; weather %.2f; hud %s" % [_bug_context(), Lighting.hour(), Lighting.weather_strength(),
			"hidden" if _hud_hidden else "shown"]


# The open world's loadout switch (the loadout keys, the inventory's). A live
# city battle's fighter (bug report 209) changes loadout as in a queued
# battle, on the spawn screen when they respawn: the server refuses the
# switch and says so (the client doesn't hold still for it), and the one
# asked for is the spawn screen's pick next time (BattleUI.next_spawn_loadout).
func _switch_loadout(slot: int) -> void:
	if _client == null:
		return
	if bool(_client.get_player_status().get("city_fighter", false)) and _battle_ui != null:
		_battle_ui.next_spawn_loadout = slot
	_client.switch_loadout(slot)


# A screen's light clicked in the status panel (request 295): its key's
# action run through _input, so it does exactly what the key does there.
func _press_screen_key(action: String) -> void:
	var press := InputEventAction.new()
	press.action = action
	press.pressed = true
	_input(press)


func _local_notice(message: String) -> void:
	if _hub_ui != null:
		_hub_ui.show_local_notice(message)
	print(message)


# What a bug report says about the game it came from, for whoever reads it.
func _bug_context() -> String:
	var parts := PackedStringArray()
	var build := "dev"
	var installed := OS.get_executable_path().get_base_dir().get_base_dir().path_join("state/installed.json")
	if FileAccess.file_exists(installed):
		var manifest: Variant = JSON.parse_string(FileAccess.get_file_as_string(installed))
		if manifest is Dictionary:
			build = "%s %s" % [str(manifest.get("version", "?")), str(manifest.get("channel", ""))]
	parts.append("build " + build.strip_edges())
	if _battlefield.is_empty():
		parts.append("map " + _map_title())
	else:
		# The battle's own (one joined from the world, an Orbital Assault on
		# Geonosis, said "map Mos Eisley, Tatooine; battlefield ;": the
		# launch's map and no file, report 364): its name, mode and sides.
		var sides := PackedStringArray()
		for team: Variant in _battlefield.get("teams", []):
			if team is Dictionary:
				sides.append(str((team as Dictionary).get("name", "")))
		parts.append("map " + str(_battlefield.get("name", "")))
		var file := str(_config.get("battlefield", "")).get_file().get_basename()
		parts.append("battlefield %s%s, %s" % [file + " " if file != "" else "", str(_battlefield.get("mode", "")),
				" vs ".join(sides)])
		if _client != null:
			parts.append("phase " + str(_client.get_match().get("phase", "")))
	if _client != null:
		var at: Vector3 = _client.get_presented().get("position", Vector3.ZERO)
		parts.append("at Galaxies (%.1f, %.1f, %.1f)" % [-at.x, at.y, at.z])
		parts.append("rtt %.0f ms" % float(_client.get_stats().get("rtt_ms", 0.0)))
	parts.append("%s view" % ("first-person" if _first_person else "third-person"))
	if _client != null and _camera != null:
		var own: Dictionary = _client.get_presented()
		var body: Vector3 = own.get("position", Vector3.ZERO)
		var riding := int(own.get("vehicle", -1))
		# (Waiting to spawn, the camera's the spawn view's, over the post
		# picked, far from where we fell: admin report 360's "on foot, 1569.69
		# m from the feet" was that.)
		var life := str(own.get("life", "alive"))
		parts.append("camera %s, fov %.1f, %.2f m from the feet, distance %.2f, zoom %.2f (step %d), crouch view %.2f" % [
				("waiting (spawn view)" if life == "waiting" else life) if life != "alive"
				else ("riding class %d seat %d" % [riding, int(own.get("seat", 0))]) if riding >= 0
				else ("performing" if _own_performing() else "on foot"),
				_camera.fov, _camera.global_position.distance_to(body), _camera_distance, _zoom, _zoom_step, _crouch_view])
	if _battle_ui != null and _battle_ui.has_method("aim_trail"):
		parts.append(_battle_ui.aim_trail())  # (admin report 360)
	parts.append("%d fps" % Engine.get_frames_per_second())
	parts.append("%s %s" % [OS.get_name(), OS.get_version()])
	parts.append("%s (%s)" % [RenderingServer.get_video_adapter_name(), RenderingServer.get_current_rendering_method()])
	parts.append("window %dx%d" % [get_viewport().get_visible_rect().size.x, get_viewport().get_visible_rect().size.y])
	return "; ".join(parts)


# Whether the server this session hosts (solo, or hosting for others) is
# still on its first pass: every planet's people put up and its world
# populated, a minute or so for the galaxy, and nobody answered till it's
# done. Our client isn't updated meanwhile, so it neither says Hello nor times
# out: it had 5 s from its first update, and when the world here loaded
# sooner than the planets did, a solo game ended "connection timed out"
# before it began. False without a hosted server (a remote one's connection
# goes as it always has).
func _hosted_starting() -> bool:
	return _server != null and _server.has_method("is_ready") and not bool(_server.is_ready())


func _emit_or_menu(code: int, to_title := false) -> void:
	_capture_mouse(false)
	if to_title or bool(_config.get("return_to_menu", false)):
		get_tree().change_scene_to_file("res://scenes/main_menu.tscn")
	else:
		finished.emit(code)


func _leave() -> void:
	if _client != null:
		var before: int = _server.get_client_count() if _server != null else 0
		_client.leave()
		for _i in 20:
			_client.update()
			if _server != null:
				_server.update()
				if before > 0 and _server.get_client_count() < before:
					break  # (our server has let us go: saved us)
			OS.delay_msec(10)
	if _server != null:
		_server.stop()
		_server = null


# A deed used from the inventory: its structure's ghost in front of us
# (ui/placement_mode.gd), until it's placed or we give up.
func _begin_placement(item_id: int, structure: String) -> void:
	if _client == null or _world == null or not _battlefield.is_empty():
		return
	var type: Dictionary = _client.get_structure_type(structure)
	if type.is_empty() or not bool(type.get("exported", false)):
		_hub_ui.show_local_notice("That structure can't be placed here.")
		return
	_placement.begin(_world, item_id, type, _yaw)
	_capture_mouse(true)
	_wait_fire_release = true  # (the click that chose it isn't the one that places it)


# A placed structure moved (docs/HOUSING.md, Placement overhaul): its
# terminal's Move, or /move by it. The ghost starts where it stands; a Game
# Master's turns freely.
func _begin_move(structure: int) -> void:
	if _client == null or _world == null or not _battlefield.is_empty():
		return
	for s: Dictionary in _client.get_structures():
		if int(s["id"]) != structure:
			continue
		var type: Dictionary = _client.get_structure_type(str(s["type"]))
		if type.is_empty():
			break
		_decorate.cancel()
		var gm := bool(_client.get_player_status().get("gm", false))
		_placement.begin_move(_world, structure, type, s["position"], float(s["yaw"]), gm)
		_capture_mouse(true)
		_wait_fire_release = true
		_hub_ui.show_local_notice("Moving %s: click where it goes (decor and all), Esc to leave it be." % str(s["type_name"]))
		return
	_hub_ui.show_local_notice("That structure isn't here.")


# A Game Master's /build <type> [owner] (docs/HOUSING.md, Placement
# overhaul): its ghost, no deed; the type's id or the start of one only it
# has. Without one (or with several), the types are listed.
func _begin_build(args: String) -> void:
	if _client == null or _world == null or not _battlefield.is_empty():
		return
	if not bool(_client.get_player_status().get("gm", false)):
		_hub_ui.show_local_notice("Only a Game Master builds without a deed.")
		return
	var words := args.strip_edges().split(" ", false)
	var word := words[0].to_lower() if words.size() > 0 else ""
	var owner := " ".join(words.slice(1)) if words.size() > 1 else ""
	var matches: Array[Dictionary] = []
	for t: Dictionary in _client.get_structure_types():
		var id := str(t["id"])
		if not bool(t.get("exported", false)):
			continue
		if id == word:
			matches = [t]
			break
		if word == "" or id.begins_with(word):
			matches.append(t)
	if matches.size() != 1:
		var ids: Array[String] = []
		for t: Dictionary in matches:
			ids.append(str(t["id"]))
		_hub_ui.show_local_notice(("No structure type starts with \"%s\"." % word) if matches.is_empty()
				else "%d types: %s. /build <type> [owner]." % [ids.size(), ", ".join(ids.slice(0, 40))])
		return
	_decorate.cancel()
	_placement.begin_build(_world, matches[0], owner, _yaw)
	_capture_mouse(true)
	_wait_fire_release = true


# /move: the structure nearest the crosshair's ground (or us), within 40 m.
func _move_nearest() -> void:
	if _client == null:
		return
	var from: Vector3 = _client.get_presented()["position"]
	var terrain: Object = _terrain_streamer.get_terrain() if _terrain_streamer != null else null
	var aimed: Variant = PlacementMode.crosshair_ground(_camera, terrain, from, 300.0)
	var at: Vector3 = aimed if aimed != null else from
	var best := 0
	var best_d := 40.0
	for s: Dictionary in _client.get_structures():
		var d := Vector2((s["position"] as Vector3).x - at.x, (s["position"] as Vector3).z - at.z).length()
		if d < best_d:
			best_d = d
			best = int(s["id"])
	if best == 0:
		_hub_ui.show_local_notice("No structure within 40 m of where you aim.")
		return
	_begin_move(best)


# Decor from the inventory (docs/HOUSING.md, Part 2): its ghost at the
# crosshair inside the structure we stand in (ui/decorate_mode.gd).
func _begin_decor(item_id: int, def_id: String) -> void:
	if _client == null or _world == null or not _battlefield.is_empty() or not _client.is_spawned():
		return
	var structure := DecorateMode.structure_at(_client, _client.get_presented()["position"])
	if structure == 0:
		_hub_ui.show_local_notice("Stand inside a structure of yours to place decor.")
		return
	_placement.cancel()
	_decorate.begin(_world, _client, structure, item_id, def_id, _yaw)
	_capture_mouse(true)
	_wait_fire_release = true  # (the click that chose it isn't the one that places it)


# A structure's terminal's Decorate: arranging what's in it.
func _begin_decorating(structure: int) -> void:
	if _client == null or _world == null or not _battlefield.is_empty():
		return
	_placement.cancel()
	_decorate.begin(_world, _client, structure)
	_capture_mouse(true)
	_wait_fire_release = true
	_hub_ui.show_local_notice("Decorating: aim at a piece and click to move it, X to pick it up; place more from your inventory's Decor tab. Esc when done.")


# Decorating's input: true when it took the event.
func _decorate_input(event: InputEvent, escape: bool) -> bool:
	var right_click := event is InputEventMouseButton and (event as InputEventMouseButton).pressed 			and (event as InputEventMouseButton).button_index == MOUSE_BUTTON_RIGHT
	if escape or right_click:
		var was_holding: bool = _decorate.holding()
		_decorate.back_out()
		if not was_holding:
			_hub_ui.show_local_notice("Done decorating.")
		get_viewport().set_input_as_handled()
		return true
	if event is InputEventKey and event.pressed and not event.echo:
		var key := (event as InputEventKey).physical_keycode
		var shift := (event as InputEventKey).shift_pressed
		match key:
			KEY_R:
				_decorate.turn(0, shift)
				return true
			KEY_T:
				_decorate.turn(1, shift)
				return true
			KEY_Y:
				_decorate.turn(2, shift)
				return true
			KEY_G:
				_hub_ui.show_local_notice(_decorate.toggle_snap())
				return true
			KEY_F:
				_decorate.drop_to_floor()
				return true
			KEY_X:
				var said: String = _decorate.pick_up(_client)
				if said != "":
					_hub_ui.show_local_notice(said)
				return true
	if event is InputEventMouseButton and (event as InputEventMouseButton).pressed and _mouse_captured:
		var button := (event as InputEventMouseButton).button_index
		if (button == MOUSE_BUTTON_WHEEL_UP or button == MOUSE_BUTTON_WHEEL_DOWN) and _decorate.holding():
			_decorate.lift(button == MOUSE_BUTTON_WHEEL_UP)
			return true
		if button == MOUSE_BUTTON_LEFT:
			_wait_fire_release = true  # (no shot)
			var said: String = _decorate.click(_client, _decor)
			if said != "":
				_hub_ui.show_local_notice(said)
			return true
	return false


# Placement's input: true when it took the event.
# The placement editor's keys and clicks (docs/HUB_EDITOR.md): a click picks
# up or puts down, Q and E turn a person, right click or Escape put back
# what's held (or, with nothing held, leave the editor).
func _hub_editor_input(event: InputEvent, escape: bool) -> bool:
	var right_click := event is InputEventMouseButton and (event as InputEventMouseButton).pressed \
			and (event as InputEventMouseButton).button_index == MOUSE_BUTTON_RIGHT
	if escape or right_click:
		if not _hub_editor.put_back():
			_hub_editor.end()
			_hub_ui.show_local_notice("Placement editor closed.")
		get_viewport().set_input_as_handled()
		return true
	if event is InputEventKey and event.pressed and _hub_editor.holding():
		var key := (event as InputEventKey).physical_keycode
		if key == KEY_Q or key == KEY_E:
			_hub_editor.turn(-1 if key == KEY_Q else 1, (event as InputEventKey).shift_pressed)
			return true
	if event is InputEventMouseButton and (event as InputEventMouseButton).pressed and _mouse_captured \
			and (event as InputEventMouseButton).button_index == MOUSE_BUTTON_LEFT:
		_wait_fire_release = true  # (no shot with the click)
		var said: String = _hub_editor.click(_client)
		if said != "":
			_hub_ui.show_local_notice(said)
		return true
	return false


func _placement_input(event: InputEvent, escape: bool) -> bool:
	var right_click := event is InputEventMouseButton and (event as InputEventMouseButton).pressed \
			and (event as InputEventMouseButton).button_index == MOUSE_BUTTON_RIGHT
	if escape or right_click:
		_placement.cancel()
		_hub_ui.show_local_notice("Placement cancelled.")
		get_viewport().set_input_as_handled()
		return true
	if event is InputEventKey and event.pressed and not event.echo:
		var key := (event as InputEventKey).physical_keycode
		if key == KEY_R:
			_placement.turn()
			return true
		if key == KEY_T:
			_placement.follow_crosshair()
			return true
		if (key == KEY_Q or key == KEY_E) and _placement.builder():
			# A Game Master's: 15 degrees a press (Shift: 1).
			_placement.turn_freely(-1 if key == KEY_Q else 1, (event as InputEventKey).shift_pressed)
			return true
	if event is InputEventMouseButton and (event as InputEventMouseButton).pressed and _mouse_captured:
		var button := (event as InputEventMouseButton).button_index
		if button == MOUSE_BUTTON_WHEEL_UP or button == MOUSE_BUTTON_WHEEL_DOWN:
			_placement.push(2.0 if button == MOUSE_BUTTON_WHEEL_UP else -2.0)
			return true
		if button == MOUSE_BUTTON_LEFT:
			_wait_fire_release = true  # (no shot when the ghost goes)
			var why: String = _placement.confirm(_client)
			if why != "":
				_hub_ui.show_local_notice("Can't place it here: %s." % why)
			return true
	return false


func _controls() -> Dictionary:
	match _bot:
		"circle":
			_yaw = _elapsed * 0.5
			return {"forward": 1.0, "yaw": _yaw, "sprint": fmod(_elapsed, 8.0) < 4.0,
					"jump": fmod(_elapsed, 5.0) < 0.05}
		"route":
			return _follow_route()
		"chase":
			var target := _nearest_enemy()
			if target.is_empty() or not _client.is_spawned():
				return {"yaw": _yaw}
			var eye: Vector3 = _client.get_presented()["position"] + Vector3.UP * shot_eye_height(false, _own.get("body", {}))
			var to: Vector3 = target["position"] + Vector3.UP * 1.0 - eye
			_yaw = atan2(-to.x, -to.z)
			var distance := Vector2(to.x, to.z).length()
			return {"forward": 1.0 if distance > 8.0 else 0.0, "yaw": _yaw,
					"pitch": atan2(to.y, distance), "sprint": distance > 25.0,
					"fire": distance < BOT_FIRE_RANGE and bool(target["alive"])}
	if _client != null and not bool(_client.get_presented().get("alive", true)):
		_stowed = false  # back drawn at the next spawn
		_sprint_on = false
	if _free_cam.on:
		if _mouse_captured:
			var stick := Input.get_vector("look_left", "look_right", "look_up", "look_down") * 3.0 * _delta
			_free_cam.turn(stick.x, stick.y)
		return {"yaw": _free_cam.aim.x, "pitch": _free_cam.aim.y, "weapon": _weapon, "stowed": _stowed,
				"scanner": _scanner_code(), "crouch": Input.is_action_pressed("crouch")}
	if not _mouse_captured:
		return {"yaw": _yaw, "weapon": _weapon, "stowed": _stowed, "scanner": _scanner_code()}
	_stick_look()
	var forward := Input.get_action_strength("move_forward") - Input.get_action_strength("move_back")
	var right := Input.get_action_strength("move_right") - Input.get_action_strength("move_left")
	var sprint := _sprint_held(forward)
	var aim := _aim()
	_battle_ui.pilot_aim = aim
	_sent_aim = aim
	var can_fire := _fire_lockout <= 0.0 and not _wait_fire_release and not _battle_ui.aiming_at_peaceful() \
			and not _placement.active() and not _decorate.active()
	if _scanner_code() != 0 and Input.is_action_just_pressed("fire"):
		var key := Settings.binding_name(_settings.bindings["scanner"]) if _settings.bindings.has("scanner") else "G"
		_hub_ui.show_local_notice("Scanner in hand: press %s to put it away and draw your weapon." % key)
	elif _stowed and Input.is_action_just_pressed("fire") and _hub_ui != null:
		var key := Settings.binding_name(_settings.bindings["stow_weapon"]) if _settings.bindings.has("stow_weapon") else "B"
		_hub_ui.show_local_notice("Weapon stowed: press %s to draw it." % key)
	var is_melee := _weapon < _weapons.size() and str((_weapons[_weapon] as Dictionary).get("projectile", "")) == "melee"
	# (A lightsaber thrown: no swing or guard till it's caught.)
	if is_melee and _thrown_sabers != null and _thrown_sabers.thrown_by(_client.get_entity_id()):
		can_fire = false
		is_melee = false
	var hands := guard_and_tactical(is_melee, Input.is_action_pressed("block"), Input.is_action_pressed("grenade"))
	return {"forward": forward, "right": right, "yaw": aim.x, "pitch": aim.y,
			"sprint": sprint, "jump": Input.is_action_pressed("jump"),
			"fire": Input.is_action_pressed("fire") and can_fire, "reload": Input.is_action_pressed("reload") and _scanner_code() == 0,
			"secondary": hands["secondary"],
			"crouch": Input.is_action_pressed("crouch"),
			"use": Input.is_action_pressed("interact"),  # in or out of a vehicle (in the world, one's own)
			"block": hands["block"],
			"aim": _zoom_step > 0,  # aimed down the sights (a perk's condition: Spotter)
			"stowed": _stowed,
			"scanner": _scanner_code(),
			"weapon": _weapon}


# The guard and the tactical from their buttons: Block guards with a melee
# weapon out; Use Tactical throws with any weapon out, a melee one as a gun
# (bug report 331: it guarded with a melee weapon, and threw nothing). While
# guarding nothing's thrown (the server holds it too).
static func guard_and_tactical(is_melee: bool, block_down: bool, tactical_down: bool) -> Dictionary:
	var blocking := is_melee and block_down
	return {"block": blocking, "secondary": tactical_down and not blocking}


# Turning on a stick (Look Up/Down/Left/Right, bug report 201): a turn rate,
# faster the further it's pushed (squared, for fine aim near the middle),
# scaled by Sensitivity, Invert and the zoom as the mouse's turning is.
func _stick_look() -> void:
	const RATE := 3.0  # radians a second, the stick all the way over at Sensitivity 1
	var x := Input.get_action_strength("look_right") - Input.get_action_strength("look_left")
	var y := Input.get_action_strength("look_down") - Input.get_action_strength("look_up")
	if x == 0.0 and y == 0.0:
		return
	var turn := RATE * _settings.mouse_sensitivity / _zoom * _delta
	_yaw -= x * absf(x) * turn
	var flying := str(_driven_vehicle().get("kind", "")) == "flyer"
	var lowest := -1.38 if (_first_person or flying) else -1.2
	var highest := 1.38 if (_first_person or flying) else 0.6
	var up := -1.0 if _settings.invert_mouse else 1.0
	_pitch = clampf(_pitch - y * absf(y) * turn * up, lowest, highest)


# Sprint (a vehicle's boost) this frame: the key held, or with Toggle Sprint
# (bug report 98) on from a press of it to the next. Move Back ends a toggled
# one (a ship braking comes off its boost), and on foot so does stopping.
func _sprint_held(forward: float) -> bool:
	if _settings == null or not _settings.toggle_sprint:
		_sprint_on = false
		return Input.is_action_pressed("sprint")
	var driving := _client != null and int(_client.get_presented().get("vehicle", -1)) >= 0
	if forward < 0.0 or (not driving and forward <= 0.0 and _sprint_forward):
		_sprint_on = false
	if Input.is_action_just_pressed("sprint"):
		_sprint_on = not _sprint_on
	_sprint_forward = forward > 0.0
	return _sprint_on


# The vehicle classes in play: the battlefield's in a match, else the world's.
func _vehicle_classes() -> Array:
	var classes: Array = _battlefield.get("vehicles", [])
	return classes if not classes.is_empty() or _client == null else _client.get_vehicle_classes()


# The vehicle we drive: {label, health, max_health, ...} or {}.
# Flying a starfighter (its pilot): its targeting is had wherever it flies,
# a city battle's skies too (the owner, 2026-12-29: "give starfighters the
# same assist wherever").
func _piloting_flyer() -> bool:
	if _client == null or not _client.is_spawned():
		return false
	var own: Dictionary = _client.get_presented()
	var index := int(own.get("vehicle", -1))
	return index >= 0 and int(own.get("seat", 0)) == 0 and str(_vehicles.class_of(index).get("kind", "")) == "flyer"


func _driven_vehicle() -> Dictionary:
	if _client == null or not _client.is_spawned():
		return {}
	var own: Dictionary = _client.get_presented()
	var index := int(own.get("vehicle", -1))
	if index < 0:
		return {}
	var out := _vehicles.class_of(index).duplicate()
	out["health"] = out.get("max_health", 1.0)
	var me: int = _client.get_entity_id()
	for v: Dictionary in ClientLists.of(_client, &"get_vehicles"):
		if int(v["driver"]) == me or (v.get("gunners", []) as Array).has(me):
			out["health"] = v["health"]
			out["max_health"] = v["max_health"]
			out["shield"] = v.get("shield", 0.0)  # a ship's (docs/SHIPS.md)
			out["max_shield"] = v.get("max_shield", 0.0)
	return out


# A press of the interact key in the world, for what's used on foot (getting
# in and out of vehicles is the server's: "use" in _controls). Riding, the
# press gets us off and does nothing else: a terminal, a person or a corpse we
# got off beside, and the scanner's extraction, take a press of their own
# (admin report 362). The press that gets us on doesn't extract either.
func _press_interact() -> void:
	if int(_client.get_presented().get("vehicle", -1)) >= 0:
		return
	if _hub_ui.try_open_terminal(_client):
		_capture_mouse(false)
	elif _hub_ui.is_scanner_active() and _vehicle_at_hand(true).is_empty():
		_hub_ui.extract_scanner(_client)


# The vehicle and seat the interact key would put us in, on foot: {vehicle,
# seat} or {}. From as near as the prompt says it (`server_reach`: as far as
# the server takes the press for it).
func _vehicle_at_hand(server_reach := false) -> Dictionary:
	var own: Dictionary = _client.get_presented()
	# (A city battle's vehicles: a fighter's, by their side; none while
	# spectating, as the server has it: bug report 47.)
	var open_world: bool = _client.get_match().is_empty()
	var city_side := int(_client.get_player_status().get("pvp_side", -1)) if open_world else -1
	if _city_hud != null and _city_hud.is_spectating():
		city_side = -1
	return _vehicles.enterable(ClientLists.of(_client, &"get_vehicles"), own["position"], int(own["team"]),
			_client.get_entity_id(), bool(_battlefield.get("is_space", false)) or _fleet.aboard(own["position"]) \
			or _city_fleet.aboard(own["position"]), open_world, city_side, server_reach)


# On foot by an empty vehicle: how to get in.
func _show_vehicle_prompt() -> void:
	if _client == null or not _client.is_spawned():
		return
	var own: Dictionary = _client.get_presented()
	var label := _battle_ui.center_label()
	if label == null or label.text != "" or not bool(own["alive"]):
		return
	if int(own.get("vehicle", -1)) >= 0:
		# Piloting a starfighter: how to take off (landed) and land (low).
		var cls := _vehicles.class_of(int(own["vehicle"]))
		if str(cls.get("kind", "")) == "flyer" and int(own.get("seat", 0)) == 0:
			var jump := Settings.binding_name(_settings.bindings["jump"]) if _settings.bindings.has("jump") else "Space"
			var crouch := Settings.binding_name(_settings.bindings["crouch"]) if _settings.bindings.has("crouch") else "C"
			if bool(own.get("grounded", false)):
				label.text = "Press %s to take off" % jump
			elif _client.get_ground_height(own["position"].x, own["position"].z, own["position"].y) \
					> float(own["position"].y) - 14.0:
				label.text = "Press %s to land" % crouch  # (it keeps on down: vehicle.cpp)
		return
	var found := _vehicle_at_hand()
	if not found.is_empty():
		var key := Settings.binding_name(_settings.bindings["interact"]) if _settings.bindings.has("interact") else "E"
		var label_text := str(_vehicles.class_of(int(found["vehicle"]["vehicle"])).get("label", "vehicle"))
		if int(found["vehicle"].get("owner", 0)) != 0:
			label.text = "Press %s to ride your %s" % [key, label_text]
		else:
			label.text = ("Press %s to get in the %s" if int(found["seat"]) == 0 else "Press %s to man the %s's gun") \
					% [key, label_text]
		return
	var chairs: Array = _battlefield.get("turret_chairs", [])
	var own_pos: Vector3 = own["position"]
	var own_team := int(own["team"])
	for chair: Dictionary in chairs:
		var cteam := int(chair.get("team", -1))
		if cteam >= 0 and not _client.is_allied(own_team, cteam):
			continue
		if own_pos.distance_squared_to(chair["position"] as Vector3) <= 2.8 * 2.8:
			var key := Settings.binding_name(_settings.bindings["interact"]) if _settings.bindings.has("interact") else "E"
			label.text = "Press %s to control defense turret" % key
			return


func _aim() -> Vector2:
	if not _client.is_spawned():
		return Vector2(_yaw, 0)
	var own: Dictionary = _client.get_presented()
	var eye: Vector3 = own["position"] + Vector3.UP * shot_eye_height(bool(own.get("crouched", false)), _own.get("body", {}))
	var driving := int(own.get("vehicle", -1))
	var seat := int(own.get("seat", 0))
	if driving >= 0 and seat > 0:
		# A gunner's guns fire from its seat's eye, on the vehicle as it's drawn.
		var at := _vehicles.riding(_client.get_entity_id())
		var seats: Array = _vehicles.class_of(driving).get("seats", [])
		if not at.is_empty() and seat <= seats.size():
			eye = Vehicles.to_world(at["position"], float(at["yaw"]), (seats[seat - 1] as Dictionary)["eye"])
	elif driving >= 0:
		# Its guns fire from its eye point.
		eye = Vehicles.to_world(own["position"], float(own["yaw"]),
				_vehicles.class_of(driving).get("eye", Vector3.UP))
	var flying := driving >= 0 and seat == 0 and str(_vehicles.class_of(driving).get("kind", "")) == "flyer"
	if flying:
		# The mouse's look steers, and the guns fire its way within their
		# limits round the nose (the reticle's drawn there: BattleUI.pilot_aim).
		# From the cockpit the camera is fixed to the nose: aimed by it, the
		# nose would only ever turn toward itself. From behind, aimed at a point
		# AIM_DISTANCE down the camera's line, which rides over the guns, the
		# shots crossed it there and climbed over the reticle past it (bug
		# report 27: the droid gunship's way over).
		return Vector2(_yaw, _pitch)
	var target := _camera.global_position - _camera.global_basis.z * AIM_DISTANCE
	var gunning := driving >= 0 and (seat > 0 or str(_vehicles.class_of(driving).get("kind", "")) != "flyer")
	if gunning:
		target = _reticle_point(eye, own, true)
	elif driving < 0 and not _first_person:
		# On foot in third person the camera's over the shoulder, off the
		# eye's line: aimed at a set AIM_DISTANCE down the camera's line, shots
		# crossed it there and went wide of anything nearer or further. Aimed
		# at what's under the reticle (the ground, a wall, a soldier or a
		# creature), they land where it points.
		target = _reticle_point(eye, own, true)
	# A blaster's bolt drops (a pistol's, 200 m/s under the world's whole
	# gravity, half a metre low at 60 m): on foot as from a gun seat, aimed
	# up enough to land on what's under the reticle. Grenades and launchers
	# keep the arc their user aims.
	var weapon := _held_weapon(own) if driving < 0 else {}
	var dropping := str(weapon.get("projectile", "")) == "bolt" and float(weapon.get("bolt_gravity", 0.0)) > 0.0
	if dropping and _first_person:
		target = _reticle_point(eye, own, true)
	var to := target - eye
	var pitch := atan2(to.y, Vector2(to.x, to.z).length())
	if gunning or dropping:
		pitch = _arc_pitch(pitch, to, own)
	return Vector2(atan2(-to.x, -to.z), pitch)


# How far over our feet the server fires our shots from (core combat.h
# eye_height_of): our body's eyes (`body`: body_size's, kept as a
# character's "body"), a human's 1.6 m standing and 1.1 m crouched, a Yoda's
# 0.61 m, a tall Wookiee's 2.22 m (the owner, 2026-12-28: "have shots fire
# from each body's own eye height with hitboxes sized to match"). The yaw and
# pitch we send point the server's bolt from there, so they're worked out
# from there. Bug report 234: worked out from other eyes than the server's
# (the body's drawn eyes while the server fired every body's from 1.6 m),
# they aimed a line through the reticle's point from those eyes, and the
# server's bolt flew a line parallel to it, landing that much under the
# reticle (0.62 m for a tall Wookiee) at every range.
static func shot_eye_height(crouched: bool, body: Dictionary = {}) -> float:
	if crouched:
		return float(body.get("crouched_eye", CROUCHED_EYE_HEIGHT))
	return float(body.get("eye", EYE_HEIGHT))


# A character's body as the server sees it (core body_size: its bodysuit's,
# by its worn models' "override:<model>", else its species' at its
# appearance's height): {eye, crouched_eye, radius, height, crouched_height,
# head, ball: a droideka's rolling ball's radius, else 0}. A human's without the
# extension.
static func body_size(species: String, gender: String, appearance: String, worn: String) -> Dictionary:
	if ClassDB.class_has_method("SwbfoCharacterStore", "body_size"):
		return SwbfoCharacterStore.body_size(species, gender, appearance, worn)
	return {"eye": EYE_HEIGHT, "crouched_eye": CROUCHED_EYE_HEIGHT, "radius": 0.35, "height": 1.8,
			"crouched_height": 1.3, "head": 0.3, "ball": 0.0}


# Riding: what's under the reticle. A vehicle's guns fire from metres off the
# chase camera's line (the Kashyyyk recoilless cannon's 8 m behind it and 4 m
# under), so aimed at a point a set AIM_DISTANCE down that line, its shots
# crossed it there and missed everything nearer or further. The point is
# where the line meets the ground, a wall, a soldier or a vehicle (as it's
# drawn, bug report 19), from abreast of the gun on (not what stands behind
# it), or the gun's reach. Not a town's citizens: shots pass through them.
func _reticle_point(muzzle: Vector3, own: Dictionary, with_npcs := false) -> Vector3:
	var from := _camera.global_position
	var dir := -_camera.global_basis.z
	var start := maxf(0.0, (muzzle - from).dot(dir))
	var weapon := _held_weapon(own)
	var reach := clampf(float(weapon.get("bolt_speed", 0.0)) * float(weapon.get("bolt_life", 0.0)), 30.0, RETICLE_REACH)
	var best := start + reach
	var t: float = _client.raycast(from + dir * start, from + dir * best)
	if t >= 0.0:
		best = start + reach * t
	for remote: Dictionary in _aim_people():
		if not remote["alive"] or (int(remote.get("look", 0)) > 0 and not with_npcs) \
				or int(remote.get("actor_kind", 0)) == 1:
			continue
		var body: Vector3 = (remote["position"] as Vector3) + Vector3.UP
		var along := (body - from).dot(dir)
		if along > start and along < best and (from + dir * along).distance_to(body) < RETICLE_BODY_RADIUS:
			best = along
	# (Not a vehicle's box we stand in: a landed droid starfighter's, under
	# its body on its legs. Admin report 388.)
	var hit := _vehicles.segment_hit(from + dir * start, from + dir * best, _client.get_entity_id(),
			int(own.get("team", -1)), true, _group_entities())
	if hit >= 0.0:
		best = start + (best - start) * hit
	return from + dir * reticle_distance(start, best)


# How far down the camera's line the reticle's point is: where its line
# stops (`best`), but never nearer than RETICLE_NEAREST past where it's
# abreast of the eyes (`start`). Our yaw is aimed from the eyes at that
# point, and the camera's line runs CAMERA_SHOULDER to their side: a point
# nearer than that swung the yaw, and the way we walk with it, far out to
# that side (admin report 388). 2 m off it, at most 19 degrees.
static func reticle_distance(start: float, best: float) -> float:
	return maxf(best, start + RETICLE_NEAREST)


# Who the reticle's line can stop on: everyone as drawn this frame (the
# list _update_remotes posed them from). The controls are worked out before
# the client steps, and asking the client for its people then built the whole
# list again, a town's hundreds, only for the step to drop it (admin report
# 258: aim_list). Drawn last frame is what's on screen as we aim.
var _drawn_remotes: Array = []
var _remote_cache_on := true  # (the client's own default: PerfSwitches.remote_cache)
var _shot_owners_on := true  # (the client's own default: PerfSwitches.shot_owners)


func _aim_people() -> Array:
	return _drawn_remotes if PerfSwitches.aim_list else ClientLists.of(_client, &"get_remotes")


# Our group's entities on this server (us among them; none if we're in no
# group), once a frame: their vehicles let our bolts by, and ours theirs,
# as the server's bolts (core's vehicle_lets_bolt_by).
var _group_frame := -1
var _group_cache: Array = []


func _group_entities() -> Array:
	var frame := Engine.get_process_frames()
	if frame != _group_frame:
		_group_frame = frame
		_group_cache = []
		for m: Dictionary in (_client.get_group().get("members", []) as Array):
			if int(m.get("entity", 0)) != 0:
				_group_cache.append(int(m["entity"]))
	return _group_cache


# Our own drawn bolt's step a..b: where along it (0..1) it meets what the
# server's bolt would hit as we see it (bug report 19: a vehicle's drawn box,
# an enemy soldier's or a creature's or outlaw's body), or -1. It stops there
# rather than flying on through, as before.
func _drawn_target_hit(a: Vector3, b: Vector3) -> float:
	var own: Dictionary = _client.get_presented()
	var team := int(own.get("team", -1))
	var best := _vehicles.segment_hit(a, b, _client.get_entity_id(), team, false, _group_entities())
	for remote: Dictionary in ClientLists.of(_client, &"get_remotes"):
		if not remote["alive"]:
			continue
		var kind := int(remote.get("actor_kind", 0))
		var them := int(remote.get("team", -1))
		var foe := kind == 2 or kind == 3 or kind == 5 or (kind == 0 and team >= 0 and them >= 0 and them != team)
		if not foe:
			continue
		var scale := float(remote.get("scale", 1.0))
		var t := _body_hit(a, b, remote["position"], DRAWN_BODY_RADIUS * scale, DRAWN_BODY_HEIGHT * scale)
		if t >= 0.0 and (best < 0.0 or t < best):
			best = t
	return best


# Where along a..b (0..1) it enters an upright cylinder standing at `feet`, or -1.
static func _body_hit(a: Vector3, b: Vector3, feet: Vector3, radius: float, height: float) -> float:
	var d := b - a
	var p := Vector2(a.x - feet.x, a.z - feet.z)
	var q := Vector2(d.x, d.z)
	var qq := q.dot(q)
	var t0 := 0.0
	var t1 := 1.0
	if qq < 1e-12:
		if p.length_squared() > radius * radius:
			return -1.0
	else:
		var pq := p.dot(q)
		var disc := pq * pq - qq * (p.dot(p) - radius * radius)
		if disc < 0.0:
			return -1.0
		var root := sqrt(disc)
		t0 = maxf(t0, (-pq - root) / qq)
		t1 = minf(t1, (-pq + root) / qq)
	if absf(d.y) < 1e-9:
		if a.y < feet.y or a.y > feet.y + height:
			return -1.0
	else:
		var y0 := (feet.y - a.y) / d.y
		var y1 := (feet.y + height - a.y) / d.y
		t0 = maxf(t0, minf(y0, y1))
		t1 = minf(t1, maxf(y0, y1))
	return t0 if t0 <= t1 else -1.0


# A shell's drop (its gravity: the recoilless cannon's 2.5 times the world's)
# made up for: the lower arc from the gun that lands on the reticle's point.
func _arc_pitch(pitch: float, to: Vector3, own: Dictionary) -> float:
	var weapon := _held_weapon(own)
	var g := float(weapon.get("bolt_gravity", 0.0)) * WORLD_GRAVITY
	var v := float(weapon.get("bolt_speed", 0.0))
	var dx := Vector2(to.x, to.z).length()
	if g <= 0.0 or v <= 0.0 or dx <= 0.0:
		return pitch
	var v2 := v * v
	var root := v2 * v2 - g * (g * dx * dx + 2.0 * to.y * v2)
	if root < 0.0:
		return pitch  # out of its reach: straight at it
	return atan((v2 - sqrt(root)) / (g * dx))  # (core ballistic_pitch's)


# The weapon fired now: the held one (a driver's second weapon is on the
# secondary button).
func _held_weapon(own: Dictionary) -> Dictionary:
	var slot := int(own.get("weapon", 0))
	if int(own.get("vehicle", -1)) >= 0 and Input.is_action_pressed("grenade") and _weapons.size() > 1 \
			and not (_weapons[1] as Dictionary).is_empty():
		slot = 1
	return _weapons[slot] if slot < _weapons.size() and _weapons[slot] is Dictionary else {}


func _resume() -> void:
	if _settings.first_person != _view_setting:
		_first_person = _settings.first_person
	# (A panel still open under the menu, F9's from over the inventory: it keeps the mouse.)
	var panel_open := (_hub_ui != null and _hub_ui.is_any_screen_open()) \
			or (_specialist_ui != null and _specialist_ui.has_ui())
	if not (_battle_ui.has_bf2_hud() and _battle_ui.is_choosing_spawn(_client)) and not _battle_ui.is_results_up() \
			and not panel_open:
		_capture_mouse(true)


func _capture_mouse(captured: bool) -> void:
	# The spawn screen up keeps the pointer, whatever asked for it back: a
	# panel closed over it (the inventory a rescue beacon was used from, a
	# terminal shut as its user went to spawn), the chat or a specialist's
	# screen put away (bug report 174).
	if captured and _battle_ui != null and _battle_ui.is_spawn_screen_up():
		captured = false
	if not captured:
		_set_hud_hidden(false)  # (a menu or screen opening: it needs the HUD)
	if captured and not _mouse_captured:
		# Back from a menu, a conversation or the pause: the click that closed it
		# isn't a shot.
		_fire_lockout = MENU_FIRE_LOCKOUT
		_wait_fire_release = true
	_mouse_captured = captured
	if DisplayServer.get_name().to_lower().contains("headless"):
		return
	Input.mouse_mode = Input.MOUSE_MODE_CAPTURED if captured else Input.MOUSE_MODE_VISIBLE


func _nearest_remote() -> Dictionary:
	var own_position: Vector3 = _client.get_presented()["position"]
	var best: Dictionary = {}
	for remote: Dictionary in ClientLists.of(_client, &"get_remotes"):
		if int(remote.get("look", 0)) > 0:
			continue
		if best.is_empty() or own_position.distance_to(remote["position"]) < own_position.distance_to(best["position"]):
			best = remote
	return best


func _nearest_enemy() -> Dictionary:
	var own: Dictionary = _client.get_presented()
	var best: Dictionary = {}
	for remote: Dictionary in ClientLists.of(_client, &"get_remotes"):
		var enemy: bool = int(own["team"]) < 0 or not _client.is_allied(int(own["team"]), int(remote["team"]))
		if not enemy or not remote["alive"] or int(remote.get("look", 0)) > 0:
			continue
		var position: Vector3 = remote["position"]
		if best.is_empty() or position.distance_to(own["position"]) < (best["position"] as Vector3).distance_to(own["position"]):
			best = remote
	return best


# A battlefield's native (team 2), by the battlefield's natives' look: a
# character exported to imported_assets/characters/<look>/, or
# "species:<id>", one of the playable species' bodies.
# (`loaded`: its model file's scene, loaded ahead: _body_loaded.)
func _spawn_native_model(loaded: Node3D = null) -> Dictionary:
	var natives: Dictionary = _client.get_battlefield().get("natives", {})
	var look := str(natives.get("look", ""))
	if look.begins_with("species:"):
		return _spawn_character_model(look.trim_prefix("species:"), "male", "", "", loaded)
	var path := "res://imported_assets/characters/%s/%s.gltf" % [look, look]
	var character := PlayerAppearance.load_character("native_" + look, "male", "", path, "", loaded)
	if not character.is_empty():
		# Its eyes (and the name over it) by its own height: an Ewok's or a
		# Jawa's is half a human's.
		var height := 0.0
		for mesh: Node in (character["model"] as Node).find_children("*", "MeshInstance3D", true, false):
			var box := (mesh as MeshInstance3D).get_aabb()
			height = maxf(height, box.position.y + box.size.y)
		if height > 0.3:
			character["eye_height"] = height * 0.9
			character["crouched_eye_height"] = height * 0.65
		add_child(character["model"])
	return character


func _spawn_character_model(species_id: String, gender: String, appearance_json: String, worn_csv := "",
		loaded: Node3D = null) -> Dictionary:
	var ov := PlayerAppearance.override_path_from_worn(worn_csv)
	var character := PlayerAppearance.load_character(species_id, gender, appearance_json, _character_path, ov, loaded)
	if not character.is_empty():
		character["worn_override"] = ov
		character["body"] = body_size(species_id, gender, appearance_json, worn_csv)  # (its shots' eyes: shot_eye_height)
		add_child(character["model"])
	return character


func _ensure_character_appearance(character: Dictionary, state: Dictionary, is_own: bool) -> void:
	var sp := str(state.get("species", "human"))
	var gen := str(state.get("gender", "male"))
	var app := str(state.get("appearance", ""))
	var ov := PlayerAppearance.override_path_from_worn(str(state.get("worn", "")))
	if sp == str(character.get("species", "")) and gen == str(character.get("gender", "")) \
			and str(character.get("raw_appearance", "")) == app \
			and str(character.get("worn_override", "")) == ov:
		return
	var replacement := PlayerAppearance.load_character(sp, gen, app, _character_path, ov)
	if replacement.is_empty():
		return
	var old_model: Variant = character.get("model")
	for k: String in replacement:
		character[k] = replacement[k]
	character["raw_appearance"] = app
	character["worn_override"] = ov
	character["body"] = body_size(sp, gen, app, str(state.get("worn", "")))
	add_child(character["model"])
	# Its name tag goes over to the new body. (It was the old one's child and
	# went with it: the freed tag stopped _update_remotes at this soldier
	# every frame after, so everyone after it in the list stood frozen, new
	# soldiers never appeared and the gone never left, from the first bot
	# that came back in another kit.)
	var tag: Variant = character.get("tag")
	if is_instance_valid(tag) and tag is Label3D:
		(tag as Node).reparent(character["model"], false)
		(tag as Label3D).position = Vector3.UP * (float(character.get("eye_height", 1.6)) + 0.65)
	if old_model is Node and is_instance_valid(old_model):
		(old_model as Node).queue_free()
	if is_own:
		PlayerAppearance.set_first_person(character, _first_person)


# Milliseconds a frame may spend making soldiers' bodies (at least one a
# frame): a city battle's 32 bots arrive at once in the open world, and
# making them all in one frame held it for seconds, long enough for the
# server to drop the player (docs/CITY_BATTLES.md). The rest wait a frame.
const REMOTE_SPAWN_BUDGET_MS := 8.0
const BODY_LOADS := 3  # soldiers' bodies loading at once (_body_loaded)

# A city battle's spectator (bug report 56), as they see themselves and as
# everyone who sees them does: a ghost, mostly see-through and glowing pale
# blue at its edges, the weapon in its hands and all it wears too. Its
# shots are heard at a fifth of their loudness (Bf2Effects draws them faint).
const GHOST_TRANSPARENCY := 0.6
const GHOST_VOLUME := 0.2
# How much louder your own ship's guns sound than a soldier's weapon (bug
# report 155): a cockpit's engine loops drown a 0.7-gain cannon sample.
const OWN_VEHICLE_FIRE_VOLUME := 1.4
const GHOST_REAPPLY := 0.5  # s: walked again while one (a weapon drawn or armor put on adds meshes)
const GHOST_SHADER := """
shader_type spatial;
render_mode unshaded, blend_add, depth_draw_never, cull_back, shadows_disabled;
void fragment() {
	float rim = pow(1.0 - clamp(dot(NORMAL, VIEW), 0.0, 1.0), 2.0);
	ALBEDO = vec3(0.35, 0.65, 1.0) * (0.18 + rim * 0.9);
}
"""
static var _ghost_overlay: ShaderMaterial
# Who's camouflaged and still seen by us (the field's "cloaked", this frame):
# drawn as ghosts too (bug report 117).
var _cloaked := {}


func _update_remotes(own_team: int) -> void:
	var seen := {}
	var own_pvp_side := int(_client.get_player_status().get("pvp_side", -1)) if _client.get_match().is_empty() else -1
	var spawn_started := Time.get_ticks_usec()
	var spawned := 0
	# The person we're talking to faces us (hub_ui.talk_face; _update_person).
	_face_own = _client.get_presented()["position"]
	_face_target = _hub_ui.talk_face(_delta, _face_own) if _hub_ui != null and _client.get_match().is_empty() else {}
	_audience = _hub_ui.gig_audience(_client, _own_performing()) \
			if _hub_ui != null and _client.get_match().is_empty() else {}
	var drivers := _vehicle_drivers()
	var in_match: bool = not _client.get_match().is_empty()
	_gather_group()
	_drawn_remotes = ClientLists.of(_client, &"get_remotes")
	for remote: Dictionary in _drawn_remotes:
		var id: int = remote["id"]
		seen[id] = true
		if int(remote.get("look", 0)) > 0:
			_update_person(id, remote)
			continue
		_saw_remote = true
		if not _remotes.has(id):
			if spawned > 0 and (Time.get_ticks_usec() - spawn_started) / 1000.0 > REMOTE_SPAWN_BUDGET_MS:
				continue  # (made in a later frame)
			var body: Variant = _body_loaded(id, remote)
			if body == null:
				continue  # (its body loading on a worker: made once it's in)
			var loaded: Node3D = body as Node3D if body is Node3D else null
			spawned += 1
			var character := _spawn_native_model(loaded) if int(remote["team"]) == NATIVES_TEAM else \
					_spawn_character_model(
					str(remote.get("species", "human")),
					str(remote.get("gender", "male")),
					str(remote.get("appearance", "")),
					str(remote.get("worn", "")), loaded)
			if character.is_empty():
				continue
			character["raw_appearance"] = str(remote.get("appearance", ""))
			_remotes[id] = character
		elif int(remote["team"]) != NATIVES_TEAM:
			_ensure_character_appearance(_remotes[id], remote, false)
		if int(remote["team"]) != NATIVES_TEAM:
			PlayerAppearance.set_worn_models(_remotes[id], str(remote.get("worn", "")))
		_pose(_remotes[id], remote, id)
		_remotes[id]["quiet"] = bool(remote.get("quiet", false))  # (Low Profile: firing doesn't show on radar)
		var friend: bool = own_team >= 0 and _client.is_allied(own_team, int(remote["team"]))
		# Natives' holograms over their own heads (soldiers': the usual height).
		var holo_height := float(_remotes[id]["eye_height"]) + 0.65 if int(remote["team"]) == NATIVES_TEAM else 2.25
		# Driving: their vehicle wears it (_update_ship_tags, bug report 126).
		var riding := drivers.has(id)
		if riding:
			_battle_ui.forget_team_tag(id)
			if _hub_ui != null:
				_hub_ui.forget_hologram(id)
		var shown_holo := riding or _battle_ui.show_team_tag(id, _remotes[id]["model"], int(remote["team"]), own_team,
				bool(remote["alive"]), friend, holo_height)
		if shown_holo and not riding:  # (bug report 26: health and shield, as PvP's)
			_battle_ui.set_team_tag_vitals(id, _vital(remote, "health", "max_health"),
					_vital(remote, "shield", "max_shield"))
		var pvp_side := int(remote.get("pvp_side", -1))
		if not shown_holo and _hub_ui != null and pvp_side >= 0 and _client.get_match().is_empty():
			# Flagged for PvP (docs/CITY_BATTLES.md): their side's insignia in its
			# color (the Empire's blue to its own, red to the rest).
			shown_holo = _hub_ui.show_combat_hologram(id, _remotes[id]["model"], CityBattleHud.insignia(pvp_side),
					pvp_side == own_pvp_side, bool(remote["alive"]), holo_height,
					CityBattleHud.side_color(pvp_side, own_pvp_side), false)  # (as big as a match's at range)
			# Its color drains with their health, its ring with their shield.
			var max_health := float(remote.get("max_health", 0.0))
			var max_shield := float(remote.get("max_shield", 0.0))
			_hub_ui.set_hologram_vitals(id,
					float(remote.get("health", 0.0)) / max_health if max_health > 0.0 else -1.0,
					float(remote.get("shield", 0.0)) / max_shield if max_shield > 0.0 else -1.0)
		if not shown_holo and _hub_ui != null and _client.get_match().is_empty():
			var factions: PackedStringArray = _client.get_factions()
			var team := int(remote["team"])
			var faction := factions[team].to_lower() if team >= 0 and team < factions.size() else ""
			var side := "alliance" if faction.contains("rebel") else ("empire" if faction.contains("imp") or faction.contains("empire") else "neutral")
			shown_holo = _hub_ui.show_combat_hologram(id, _remotes[id]["model"], side, friend or own_team < 0, bool(remote["alive"]))
			_hub_ui.set_hologram_vitals(id, -1.0, -1.0)
		_tag_remote(id, _remotes[id], remote, friend, own_pvp_side, in_match, holo_height, shown_holo, riding)
		_gm_tag(_remotes[id], bool(remote.get("gm", false)), holo_height + GM_OVER)
	for id: int in _remotes.keys():
		if not seen.has(id):
			(_remotes[id]["model"] as Node).queue_free()
			_remotes.erase(id)
			_battle_ui.forget_team_tag(id)
			if _hub_ui != null:
				_hub_ui.forget_hologram(id)
	# (Bodies loading for those gone: dropped once they're in.)
	for id: int in _bodies_loading.keys():
		var pending: Array = _bodies_loading[id]
		if not seen.has(id) and WorkerTasks.is_loaded(int(pending[0])):
			WorkerTasks.finish_loading(int(pending[0]))
			_bodies_loading.erase(id)
			var scene: Variant = (pending[1] as Dictionary).get("scene")
			if scene != null and is_instance_valid(scene):
				(scene as Node).free()


# Remote `id`'s body (PlayerAppearance.load_scene of the model file it's
# drawn with, `remote` its state), loaded on a thread of its own
# (WorkerTasks.start_loading: on a pool task each leaked ~6 objects for good),
# BODY_LOADS at once (bug report 99: loaded on the spot, each held the game
# some hundreds of ms, a city battle's soldiers coming into range): null till
# it's in, then the scene, once; false if it wouldn't load (load_character
# tries itself).
func _body_loaded(id: int, remote: Dictionary) -> Variant:
	var pending: Variant = _bodies_loading.get(id)
	if pending != null:
		if not WorkerTasks.is_loaded(int(pending[0])):
			return null
		WorkerTasks.finish_loading(int(pending[0]))
		_bodies_loading.erase(id)
		var scene: Variant = (pending[1] as Dictionary).get("scene")
		if str(pending[2]) == _body_path(remote):
			return scene if scene != null else false
		if scene != null and is_instance_valid(scene):
			(scene as Node).free()  # (its look changed while it loaded: loaded again)
	if _bodies_loading.size() >= BODY_LOADS:
		return null
	var path := _body_path(remote)
	var holder := {}
	var task := WorkerTasks.start_loading(func() -> void: holder["scene"] = PlayerAppearance.load_scene(path))
	_bodies_loading[id] = [task, holder, path]
	return null


# The model file remote `remote`'s body is drawn with (as _spawn_native_model
# and _spawn_character_model load it).
func _body_path(remote: Dictionary) -> String:
	if int(remote["team"]) == NATIVES_TEAM:
		var look := str((_client.get_battlefield().get("natives", {}) as Dictionary).get("look", ""))
		if look.begins_with("species:"):
			return PlayerAppearance.model_path(look.trim_prefix("species:"), "male", "", _character_path)
		return PlayerAppearance.model_path("native_" + look, "male", "",
				"res://imported_assets/characters/%s/%s.gltf" % [look, look])
	return PlayerAppearance.model_path(str(remote.get("species", "human")), str(remote.get("gender", "male")),
			str(remote.get("appearance", "")), _character_path,
			PlayerAppearance.override_path_from_worn(str(remote.get("worn", ""))))


# How much of `key` is left, 0..1, of `max_key`; -1 with no maximum (a
# hologram's vitals: none shown).
static func _vital(d: Dictionary, key: String, max_key: String) -> float:
	var most := float(d.get(max_key, 0.0))
	return clampf(float(d.get(key, 0.0)) / most, 0.0, 1.0) if most > 0.0 else -1.0


# A city battle's ships' doors (bug report 96: they stayed shut), opening for
# whoever we see walk up to them (and us, not spectating), as the server opens
# them for shots: how open each is (SwbfoClient.move_city_doors). Nobody's
# gathered with no ships.
func _move_city_doors(own: Dictionary, delta: float) -> PackedFloat32Array:
	if _client == null or not _client.has_method("move_city_doors"):
		return PackedFloat32Array()
	if _city_doors.is_empty():
		_city_doors = _client.move_city_doors(delta, PackedVector3Array())
		return _city_doors
	var at: Vector3 = own["position"]
	var people := PackedVector3Array()
	if bool(own["alive"]) and str(own.get("life", "alive")) == "alive" \
			and not (_city_hud != null and _city_hud.is_spectating()):
		people.append(at)
	var reach := CITY_DOOR_REACH * CITY_DOOR_REACH
	for remote: Dictionary in ClientLists.of(_client, &"get_remotes"):
		if bool(remote["alive"]) and int(remote.get("actor_kind", 0)) == 0 and not bool(remote.get("ghost", false)) \
				and (remote["position"] as Vector3).distance_squared_to(at) <= reach:
			people.append(remote["position"])
	_city_doors = _client.move_city_doors(delta, people)
	return _city_doors


# A city battle (docs/CITY_BATTLES.md) on the HUD and in the world, each
# frame in the open world: its panel, the side pick, your flag; its posts;
# and the hub's place holograms kept out of its area (its people are gone).
func _update_city_battle(delta: float) -> void:
	_city_hud.covered = (_hub_ui != null and _hub_ui.is_any_screen_open()) \
			or (_pause_menu != null and _pause_menu.visible) or _battle_ui.is_screen_up()
	var own := _last_own_position if _last_own_position != Vector3.INF else \
			(_camera.global_position if _camera != null else Vector3.ZERO)
	_city_hud.update(_client, own)
	if _hub_ui != null:
		_hub_ui.set_status_lines(_city_hud.status_lines())
	var battle: Dictionary = ClientLists.dict(_client, &"get_city_battle") if _client != null and _client.get_match().is_empty() else {}
	if _hub_ui != null:
		_hub_ui.war_zone = {} if battle.is_empty() or str(battle.get("phase", "")) == "ended" else \
				{"center": battle["center"], "radius": float(battle["area_radius"])}
		# (A screen of the town's still open in its area closes: it's put away.)
		if not _hub_ui.war_zone.is_empty() and _hub_ui.in_war_zone(own):
			_hub_ui.close_war_screens(own)
			if _specialist_ui != null:
				_specialist_ui.close_bazaar()
	if _city_posts != null:
		_city_posts.update(battle, int(_client.get_player_status().get("pvp_side", -1)) if not battle.is_empty() else -1, delta)
	_update_city_fleet(battle)


# What's just been destroyed (Bf2Map.update_destructibles' blasts): its
# chunks flying, its explosion and its sound.
func _show_destroyed(blasts: Array[Dictionary]) -> void:
	for blast: Dictionary in blasts:
		Bf2Map.spawn_chunks(self, blast)
		if _effects != null:
			var radius := float(blast["radius"])
			_effects.spawn_explosion(blast["position"], Vector3.UP, radius, str(blast["effect"]),
					Color(1.0, 0.7, 0.3), radius * 2.0)
		if _audio != null and _camera != null:
			var exp_snd := str(blast.get("sound", ""))
			_audio.play_3d(exp_snd if exp_snd != "" else "com_weap_obj_med_exp",
					blast["position"], _camera.global_position)


# A big town's capital ships (docs/CITY_BATTLES.md, Part 6): drawn as
# Orbital Assault's, from the battle's ships (lifted by the client as the
# server lifts them), while it's on; their parts smoking as they're hurt and
# wrecked once destroyed (C9), as a match's. They jump to hyperspace as the
# battle's taken down at its end, and come out of it as one's announced (bug
# report 186); otherwise (a planet change, a match, joining late) they're
# just gone, or there.
func _update_city_fleet(battle: Dictionary) -> void:
	var ships: Array = battle.get("ships", [])
	var in_match: bool = _client != null and not _client.get_match().is_empty()
	var now := Time.get_ticks_msec()
	var same_world := _world != null and is_instance_valid(_city_fleet_world) and _city_fleet_world == _world
	var key := ""
	for ship: Dictionary in ships:
		key += "%d %s %s;" % [int(ship["side"]), str(ship["at"]), str(ship["yaw"])]
	if key != _city_fleet_key:
		var had := _city_fleet_key != ""
		_city_fleet_key = key
		if ships.is_empty():
			if had and battle.is_empty() and not in_match and same_world and CapitalShips.leaving(_city_battle_was):
				_city_fleet.depart(_vehicles.clear_wrecks_where)
			else:
				_city_fleet.clear()
		elif _world != null:
			var arrive: bool = not had and not in_match and str(battle.get("phase", "")) == "forming" \
					and _city_quiet_since >= 0 and is_instance_valid(_city_quiet_world) and _city_quiet_world == _world \
					and now - _city_quiet_since >= int(CapitalShips.ARRIVE_QUIET * 1000.0)
			_city_fleet.build_async(_world, {"capital_ships": ships}, _game_path, arrive)
			_city_fleet_world = _world
			# One already gone as it's drawn (joined late) just isn't there.
			for i in ships.size():
				if bool((ships[i] as Dictionary).get("gone", false)):
					_city_fleet.sink(i, _effects, _audio, true, _vehicles.clear_wrecks_where)
	# A side knocked out (bug report 88): its ship blows up and is gone.
	for i in ships.size():
		if bool((ships[i] as Dictionary).get("gone", false)):
			_city_fleet.sink(i, _effects, _audio, false, _vehicles.clear_wrecks_where)
	if battle.is_empty() and not in_match and _world != null:
		if _city_quiet_since < 0 or not is_instance_valid(_city_quiet_world) or _city_quiet_world != _world:
			_city_quiet_since = now
			_city_quiet_world = _world
	else:
		_city_quiet_since = -1
	_city_battle_was = {} if battle.is_empty() else \
			{"phase": str(battle.get("phase", "")), "time_left": float(battle.get("time_left", 0.0))}
	_city_fleet.animate()
	if not ships.is_empty() and _camera != null and is_instance_valid(_camera) and _camera.is_inside_tree():
		var cam := _camera.global_position
		_city_fleet.update(cam, _camera.get_world_3d().environment,
				CapitalShips.battle_haze_max(cam, battle.get("center", cam), float(battle.get("area_radius", 0.0)), ships))
	var health: PackedFloat32Array = battle.get("destructibles", PackedFloat32Array())
	if not health.is_empty():
		# (Their chunks fly with the rest, in step_frame: moved here too, they
		# went twice as fast.)
		Bf2Map.update_damage_effects(get_tree(), health, _effects)
		_show_destroyed(Bf2Map.update_destructibles(get_tree(), health))


# A soldier's name tag over its head (made the first time, and again should
# its body have been swapped without it). Through a scope it's drawn as big
# on screen as without one (a fixed-size label isn't made smaller as the view
# narrows: bug report 184), so it's sized for the zoom each time it's asked for.
# It's in Battlefront II's HUD font (NAME_FONT), with the drop shadow the HUD
# draws its text with (a bitmap font has no outline): a second label under
# it, its "shadow", NAME_SHADOW pixels down and right (bug report 202).
const TAG_PIXEL_SIZE := 0.0012  # a name tag's and a GM mark's, unzoomed
const NAME_FONT := "gamefont_small"  # the HUD's own text (Bf2Hud's default)
# Label pixels: at TAG_PIXEL_SIZE about the HUD's small text at 0.85 of its
# size (Battlefront's 17-pixel line on a 600-pixel screen, scaled with it).
const NAME_FONT_SIZE := 26
const NAME_SHADOW := Vector2(2, -2)
const NAME_SHADOW_ALPHA := 0.8
static var _hud_font: Font
static var _hud_font_looked := false


func _name_tag(character: Dictionary) -> Label3D:
	var tag: Variant = character.get("tag")
	var pixel := TAG_PIXEL_SIZE / TeamTags.zoom_of(_camera)
	if is_instance_valid(tag) and tag is Label3D:
		var held := tag as Label3D
		if held.pixel_size != pixel:
			held.pixel_size = pixel
			(character["tag_shadow"] as Label3D).pixel_size = pixel
		return held
	var font := _name_font()
	var made := Label3D.new()
	var shadow := Label3D.new()
	for label: Label3D in [made, shadow]:
		label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
		label.fixed_size = true
		label.pixel_size = pixel
		label.font_size = NAME_FONT_SIZE
		label.no_depth_test = true
		label.vertical_alignment = VERTICAL_ALIGNMENT_BOTTOM  # (its foot at its height: names stand over what's under them)
		label.layers = TeamTags.LAYER  # (drawn over the world: F10 hides it)
		if font != null:
			label.font = font
			label.outline_size = 0
		else:
			label.outline_size = 6  # (no Battlefront font exported: Godot's own, outlined)
	shadow.offset = NAME_SHADOW
	shadow.modulate = Color(0, 0, 0, NAME_SHADOW_ALPHA)
	shadow.visible = font != null
	shadow.render_priority = 0
	made.render_priority = 1  # (over its shadow)
	made.position = Vector3.UP * (float(character.get("eye_height", 1.6)) + 0.65)
	made.add_child(shadow)
	(character["model"] as Node3D).add_child(made)
	character["tag"] = made
	character["tag_shadow"] = shadow
	return made


# Battlefront II's HUD font the name tags are drawn in (Bf2Art's, as the
# HUD's); null if the HUD wasn't exported (Godot's own then).
func _name_font() -> Font:
	if _hud_font == null and not _hud_font_looked:
		_hud_font_looked = true
		var art: RefCounted = _battle_ui.hud_art() if _battle_ui != null else null
		if art == null:
			art = Bf2Art.load_from(HUD_DIR)
		if art != null and art.has_font(NAME_FONT):
			_hud_font = art.godot_font(NAME_FONT)
	return _hud_font


# Shows `character`'s name tag reading `text` in `color` at `alpha` (hidden
# at 0), at the top of what's over their head (OverheadStack: bug report
# 232), its foot `height` over its feet only while nothing's drawn there to
# measure (-1: over their eyes); hides it if not `shown`. Only what changed
# is set: a Label3D builds its text's mesh again on any change.
func _set_name_tag(character: Dictionary, shown: bool, text := "", color := Color.WHITE, alpha := 1.0,
		height := -1.0) -> void:
	var tag := _name_tag(character)
	alpha = snappedf(clampf(alpha, 0.0, 1.0), 0.05)  # (in steps: a fade isn't a new mesh every frame)
	shown = shown and alpha > 0.0
	if tag.visible != shown:
		tag.visible = shown
	if not shown:
		return
	var shadow: Label3D = character["tag_shadow"]
	if tag.text != text:
		tag.text = text
		shadow.text = text
	var tint := Color(color, alpha)
	if tag.modulate != tint:
		tag.modulate = tint
		shadow.modulate = Color(0, 0, 0, NAME_SHADOW_ALPHA * alpha)
	OverheadStack.hold(character["model"], tag, OverheadStack.SLOT_NAME,
			height if height >= 0.0 else float(character.get("eye_height", 1.6)) + 0.65)


# Real players' names over their heads (bug report 202): every other
# player's, not a bot's (a hub's or a match's), a native's, the world's
# people's or a creature's. Over their hologram, and over a GM's mark (all
# in their OverheadStack);
# faded out past NAME_FULL_RANGE to NAME_RANGE (farther through a scope, by
# its zoom), and with their hologram as walls hide it (TeamTags' rays). None
# over the dead, a cloaked player (camouflaged, seen by us all the same) or
# a city battle's spectator.
const NAME_FULL_RANGE := 45.0  # m
const NAME_RANGE := 65.0       # m
const GM_OVER := 0.45          # m a GM's mark stands over a soldier's hologram height (nothing drawn to measure)
const NAME_FRIEND := Color(0.45, 0.95, 0.45)   # grouped with you, or on your PvP side
const NAME_NEUTRAL := Color(0.95, 0.93, 0.85)  # anyone else in the open world
var _tag_group := {}  # entity ids grouped with us, this frame (_gather_group)


static func is_real_player(remote: Dictionary) -> bool:
	return int(remote.get("look", 0)) == 0 and int(remote.get("actor_kind", 0)) == 0 \
			and not bool(remote.get("bot", false)) and int(remote.get("team", -1)) != NATIVES_TEAM


func _gather_group() -> void:
	_tag_group.clear()
	if _client == null or not _client.has_method("get_group"):
		return
	for member: Dictionary in ClientLists.dict(_client, &"get_group").get("members", []):
		if int(member.get("entity", 0)) != 0:
			_tag_group[int(member["entity"])] = true


# The color real player `remote`'s name is in, null for none: in a match, a
# teammate's in your side's blue, as their insignia (an enemy's is only their
# insignia, as in Battlefront II); in the open world red flagged for PvP
# against you, green grouped with you or on your side, else white.
func _player_name_color(id: int, remote: Dictionary, friend: bool, own_pvp_side: int, in_match: bool) -> Variant:
	if in_match:
		return BattleUI.FRIEND_COLOR if friend else null
	var side := int(remote.get("pvp_side", -1))
	if side >= 0 and own_pvp_side >= 0 and side != own_pvp_side:
		return BattleUI.ENEMY_COLOR
	if friend or _tag_group.has(id) or (side >= 0 and side == own_pvp_side):
		return NAME_FRIEND
	return NAME_NEUTRAL


# Remote `id`'s name tag this frame (`character` its body, `remote` its
# state): a real player's as above; anyone else's (a bot, a native) only
# where no hologram marks them, as ever, in their side's color.
func _tag_remote(id: int, character: Dictionary, remote: Dictionary, friend: bool, own_pvp_side: int,
		in_match: bool, holo_height: float, shown_holo: bool, riding: bool) -> void:
	var rname := str(remote.get("name", ""))
	var color: Variant = _player_name_color(id, remote, friend, own_pvp_side, in_match) \
			if is_real_player(remote) and rname != "" else null
	if color == null:
		_set_name_tag(character, not shown_holo, rname if rname != "" else "player %d" % id,
				BattleUI.FRIEND_COLOR if friend else BattleUI.ENEMY_COLOR)
		return
	if not bool(remote.get("alive", true)) or bool(remote.get("ghost", false)) or _cloaked.has(id):
		_set_name_tag(character, false)
		return
	var zoom := TeamTags.zoom_of(_camera)
	var model: Node3D = character["model"]
	var distance := 0.0
	if _camera != null and is_instance_valid(_camera) and model.is_inside_tree():
		distance = _camera.global_position.distance_to(model.global_position + Vector3.UP * holo_height)
	# Over their hologram and a GM's mark (their OverheadStack stacks them);
	# riding, their vehicle wears the hologram, so just over their head.
	var holo := shown_holo and not riding
	var seen := 1.0
	if holo:
		seen = minf(_battle_ui.team_tag_seen(id) if _battle_ui != null else 1.0,
				_hub_ui.hologram_seen(id) if _hub_ui != null else 1.0)
	var reach := clampf((NAME_RANGE - distance / zoom) / (NAME_RANGE - NAME_FULL_RANGE), 0.0, 1.0)
	_set_name_tag(character, true, rname, color, seen * reach, holo_height if holo else -1.0)


# Our own name over our own head, as others see theirs, when the settings
# ask for it (Show My Name): in third person only (from our eyes it would
# stand in the view), alive, and not camouflaged or spectating.
func _update_own_tag(own: Dictionary) -> void:
	if _own.is_empty() or not is_instance_valid(_own.get("model")):
		return
	var own_id: int = _client.get_entity_id() if _client != null else 0
	var shown := _settings != null and _settings.show_own_name and not _view_from_eyes \
			and bool(own.get("alive", false)) and not bool(own.get("ghost", false)) and not _cloaked.has(own_id) \
			and str(own.get("name", "")) != ""
	if not shown:
		if _own.has("tag"):
			_set_name_tag(_own, false)
		return
	var in_match: bool = _client != null and not _client.get_match().is_empty()
	_set_name_tag(_own, true, str(own["name"]), BattleUI.FRIEND_COLOR if in_match else NAME_FRIEND, 1.0)


# A Game Master's mark (docs/GM.md): a gold "GM" over its head, above its
# side's hologram and under its name (OverheadStack), for everyone to see;
# made the first time one shows, hidden while the player isn't one. `height`
# over its feet while nothing's drawn there to measure.
const GM_COLOR := Color(1.0, 0.82, 0.25)


func _gm_tag(character: Dictionary, gm: bool, height: float) -> void:
	var mark: Variant = character.get("gm_tag")
	if not gm:
		if is_instance_valid(mark):
			(mark as Label3D).visible = false
		return
	if not (is_instance_valid(mark) and mark is Label3D):
		var made := Label3D.new()
		made.billboard = BaseMaterial3D.BILLBOARD_ENABLED
		made.fixed_size = true
		made.font_size = 30
		made.outline_size = 8
		made.outline_modulate = Color(0.2, 0.1, 0.0)
		made.no_depth_test = true
		made.layers = TeamTags.LAYER
		made.text = "GM"
		made.modulate = GM_COLOR
		made.position = Vector3.UP * height  # (till the stack's first layout)
		(character["model"] as Node3D).add_child(made)
		character["gm_tag"] = made
		mark = made
	OverheadStack.hold(character["model"], mark, OverheadStack.SLOT_GM, height)
	(mark as Label3D).pixel_size = TAG_PIXEL_SIZE / TeamTags.zoom_of(_camera)  # (as a name tag: zoomed, as big on screen)
	(mark as Label3D).visible = true


# A person's model's turn: its own (`own_turn`), or, while we talk to them,
# eased round to face us, and eased back to its own once we're done.
func _talk_facing(id: int, person: Dictionary, at: Vector3, own_turn: float) -> float:
	var talking := false
	if not _face_target.is_empty():
		var entity := int(_face_target["entity"])
		var spot: Vector3 = _face_target["at"]
		talking = id == entity if entity >= 0 else Vector2(at.x - spot.x, at.z - spot.z).length() < 1.5
	if not talking and not _audience.is_empty():
		talking = id == int(_audience["entity"])  # (a gig's person, watching us perform)
	var blend := move_toward(float(person.get("face_blend", 0.0)), 1.0 if talking else 0.0, _delta * 3.0)
	person["face_blend"] = blend
	if talking:
		var toward := Vector2(_face_own.x - at.x, _face_own.z - at.z)
		if toward.length() > 0.2:
			person["face_turn"] = atan2(toward.x, toward.y)  # (its model faces +z)
	if blend <= 0.0 or not person.has("face_turn"):
		return own_turn
	return lerp_angle(own_turn, float(person["face_turn"]), smoothstep(0.0, 1.0, blend))


func _update_person(id: int, state: Dictionary) -> void:
	var actor_kind := int(state.get("actor_kind", 1))
	if not _remotes.has(id):
		var look := int(state["look"])
		if not _people.has(look) and not _person_loaded(look):
			return  # (its model loading on a worker: drawn once it's in)
		if _people[look] == null:
			return
		var model := (_people[look] as Node3D).duplicate() as Node3D
		SwgColors.apply(model, _people_colors.get(look, {}), int(state.get("colors", 0)))
		# (A Tactical Strain companion is bred small, a boss creature big: bug
		# report 172. Drawn at its scale; its top, body and corpse roll follow.)
		var drawn := float(state.get("scale", 1.0))
		if drawn > 0.0 and absf(drawn - 1.0) > 0.001:
			model.scale = Vector3.ONE * drawn
		add_child(model)
		var player := model.find_child("AnimationPlayer", true, false) as AnimationPlayer
		# Their names show when aimed at (the HUD's target name); a bandit
		# has a red hologram over its head, as an enemy soldier in a match.
		var tag: Label3D = null
		var top_y := 1.8
		if actor_kind == 3:
			for mesh: Node in model.find_children("*", "MeshInstance3D", true, false):
				var box := (mesh as MeshInstance3D).get_aabb()
				top_y = maxf(top_y, box.position.y + box.size.y)
		# How tall it's drawn (its meshes' tops, as placed in the model and at
		# its scale): what a chevron over it stands on (an eopie's is tall).
		# Its whole drawn body (in the model's own space) is what the reticle
		# names it over (battle_ui._ray_body): an eopie's 5.7 m, not a point
		# by its legs.
		var drawn_top := 0.0
		var body := AABB()
		var first := true
		for mesh: Node in model.find_children("*", "MeshInstance3D", true, false):
			var mi := mesh as MeshInstance3D
			var box := (model.global_transform.affine_inverse() * mi.global_transform) * mi.get_aabb()
			drawn_top = maxf(drawn_top, box.end.y)
			body = box if first else body.merge(box)
			first = false
		# A flier (a mynock, a bat, a kai-tok: admin report 293) hovers in its
		# clips, its body held up off its feet by its root: its body and top
		# as its idle holds it, not as its meshes lie by its feet. (A wild
		# creature's or a companion's: people never fly, and measuring their
		# idles would hold up each new look's first frame.)
		var hover := _hover_box(model, player) if actor_kind in [2, 4] else AABB()
		if hover.size != Vector3.ZERO:
			body = hover
			drawn_top = maxf(drawn_top, hover.end.y)
		drawn_top *= model.scale.y
		if actor_kind == 3 and player != null and player.has_animation("human_rifle_stand_idle_emote_full"):
			var soldier := Soldier.new(model)
			if soldier._tree != null:
				soldier._tree.advance(fposmod(float(id) * 0.618034, 1.0) * 2.5)
			_remotes[id] = {"model": model, "person": true, "actor_kind": actor_kind,
					"soldier": soldier, "tag": tag, "holo_height": top_y + 0.45, "top": drawn_top}
		else:
			_remotes[id] = {"model": model, "person": true, "actor_kind": actor_kind,
					"player": player, "tag": tag, "holo_height": top_y + 0.45, "top": drawn_top}
		if not first:
			_remotes[id]["body"] = body
		var looks: PackedStringArray = _client.get_looks()  # (its voice: _body_voice)
		_remotes[id]["look_name"] = looks[look - 1] if look >= 1 and look <= looks.size() else ""
	var person: Dictionary = _remotes[id]
	if actor_kind == 3 and _hub_ui != null:
		var alive_now := bool(state.get("alive", true)) and str(state.get("life", "alive")) == "alive"
		_hub_ui.show_combat_hologram(id, person["model"], "neutral", false, alive_now, float(person.get("holo_height", 2.25)))
	# Standing as it stood last frame (the client hands the very state it
	# built then while nothing about it changed: SwbfoClient's remote cache),
	# settled (STILL_STATE: alive, its clip on, not turned to us) and nobody
	# being talked to: nothing to do (admin report 258: people_skip). Most
	# of a town's people stand still.
	if PerfSwitches.people_skip and is_same(person.get(STILL_STATE), state) and _face_target.is_empty() \
			and _audience.is_empty():
		return
	person.erase(STILL_STATE)
	var tag: Label3D = person.get("tag")
	if tag != null:
		var alive := bool(state.get("alive", true)) and str(state.get("life", "alive")) == "alive"
		var mob_name := str(state.get("name", ""))
		if alive:
			tag.text = "%s  %d/%d" % [mob_name, int(ceilf(float(state.get("health", 0.0)))),
					int(ceilf(float(state.get("max_health", 100.0))))]
			tag.modulate = Color(1.0, 0.35, 0.3) if actor_kind == 3 else Color(1.0, 0.72, 0.3)
			if bool(state.get("elite", false)):  # a miniboss (admin report 387): its name in gold
				tag.modulate = GM_COLOR
		else:
			tag.text = "%s [Dead]" % mob_name
			tag.modulate = Color(0.55, 0.55, 0.55)
	if actor_kind == 5:
		# A creature lair's den: it stands still; destroyed, it bursts and
		# sinks into the ground (the server takes it away a moment later).
		var den: Node3D = person["model"]
		den.position = state["position"]
		den.rotation.y = float(state["yaw"]) + PI
		var standing := bool(state.get("alive", true)) and str(state.get("life", "alive")) == "alive"
		if standing:
			person["fell"] = -1.0
		else:
			if float(person.get("fell", -1.0)) < 0.0:
				person["fell"] = 0.0
				if _effects != null:
					_effects.spawn_explosion(state["position"], Vector3.UP, 2.5, "", Color(1.0, 0.6, 0.3), 8.0)
			person["fell"] = float(person["fell"]) + _delta
			den.position.y -= minf(2.0, float(person["fell"]) * 0.8)
		return
	if person.has("soldier"):
		var soldier := person["soldier"] as Soldier
		if int(state.get("pose", 0)) == SURRENDERED_POSE:
			# Beaten, it gave up (a quest's Surrenders = yes): down as the dead
			# are to the server, but kneeling, its weapon thrown away.
			var kneeling := state.duplicate()
			kneeling["alive"] = true
			kneeling["life"] = "alive"
			kneeling["crouched"] = true
			kneeling["velocity"] = Vector3.ZERO
			soldier.set_weapon("")
			soldier.pose(kneeling, _delta)
			return
		soldier.set_weapon(str(state.get("weapon_model", "")))
		soldier.set_anim_set(str(state.get("anim_set", "rifle")))
		soldier.pose(state, _delta)
		if not bool(state.get("alive", true)):
			_lay_soldier_corpse(person, soldier, state["position"])
		elif person.has("dead_turn"):  # (back alive: pose() stood it up again)
			person.erase("dead_turn")
			person.erase("dead_s")
			person.erase("ground_fit")
		return
	var model: Node3D = person["model"]
	model.position = state["position"]
	model.rotation.y = _talk_facing(id, person, state["position"], float(state["yaw"]) + PI)
	var player := person["player"] as AnimationPlayer
	if not (bool(state.get("alive", true)) and str(state.get("life", "alive")) == "alive"):
		_lay_dead(id, person, model, player)
		return
	if person.has("dead_s"):  # (back alive: respawned, it stands again)
		person.erase("dead_s")
		person.erase("ground_fit")
		model.rotation = Vector3(0.0, model.rotation.y, 0.0)
	if player == null:
		return
	var velocity: Vector3 = state["velocity"]
	var speed := Vector2(velocity.x, velocity.z).length()
	if actor_kind == 2:
		var alive := bool(state.get("alive", true)) and str(state.get("life", "alive")) == "alive"
		var clip := "idle"
		var loop := Animation.LOOP_LINEAR
		var spd := 1.0
		if int(state.get("pose", 0)) == 2 and player.has_animation("attack"):
			clip = "attack"
			loop = Animation.LOOP_NONE
		elif CREATURE_SPECIAL_CLIPS.has(int(state.get("pose", 0))):
			# A special attack (core/npc_special.h's poses): Galaxies' clip for
			# it where the creature has one, else its plain attack.
			var special: String = CREATURE_SPECIAL_CLIPS[int(state.get("pose", 0))]
			if player.has_animation(special):
				clip = special
				loop = Animation.LOOP_NONE
			elif player.has_animation("attack"):
				clip = "attack"
				loop = Animation.LOOP_NONE
		elif speed > 3.2 and player.has_animation("run"):
			clip = "run"
			spd = clampf(speed / 4.0, 0.8, 1.8)
		elif speed > 0.3 and player.has_animation("walk"):
			clip = "walk"
			spd = clampf(speed / 1.8, 0.6, 1.6)
		# A boss drawn bigger strides further a step: its legs play slower
		# by its size, so they keep up with the ground (bug report 172).
		if clip in ["run", "walk"]:
			spd /= maxf(1.0, model.scale.x)
		elif int(state.get("pose", 0)) == 1 and player.has_animation("sit"):
			clip = "sit"
		# Hurt (its health fell), it flinches (Galaxies' get_hit clip, where
		# exported) unless it's attacking, dead or on the move, then carries on.
		# (One fleeing under fire was hit again and again: each flinch began
		# anew and it slid away in that pose, its legs still. On the move it
		# keeps its gait, and a flinch it was in breaks off.)
		var health := float(state.get("health", 0.0))
		var now_s := Time.get_ticks_msec() / 1000.0
		var moving := clip in ["walk", "run"]
		if moving:
			person["hit_until"] = 0.0
		var attacking := clip == "attack" or clip in CREATURE_SPECIAL_CLIPS.values()
		if alive and not moving and not attacking and player.has_animation("hit") \
				and health < float(person.get("last_health", health)) - 0.5:
			person["hit_until"] = now_s + player.get_animation("hit").length
			player.get_animation("hit").loop_mode = Animation.LOOP_NONE
			player.play("hit", 0.08)
			player.seek(0.0, true)
		person["last_health"] = health
		if alive and not attacking and now_s < float(person.get("hit_until", 0.0)):
			player.speed_scale = 1.0
			return
		if player.current_animation != clip and player.has_animation(clip):
			var anim := player.get_animation(clip)
			anim.loop_mode = loop
			player.play(clip, 0.2)
			if clip in ["idle", "sit"]:
				player.seek(anim.length * fposmod(float(id) * 0.618034, 1.0), true)
		player.speed_scale = spd
		_settled(person, state)
		return
	var clip := "sit" if int(state.get("pose", 0)) == 1 else ("walk" if speed > 0.3 else "idle")
	# A gig's person watches, applauding now and then (GigAudience).
	if clip == "idle" and not _audience.is_empty() and id == int(_audience["entity"]):
		var looks: PackedStringArray = _client.get_looks()
		var look := int(state.get("look", 0))
		var cheer := GigAudience.cheer(person, model, player, looks[look - 1] if look >= 1 and look <= looks.size() else "",
				_delta)
		if cheer != "":
			clip = cheer
	elif person.has("cheer_t"):
		GigAudience.stop(person)
	if int(state.get("pose", 0)) == DEAD_PERSON_POSE:
		clip = "dead"  # (a quest's body: core/hub.h's hub_pose_dead)
	if player.current_animation != clip and player.has_animation(clip):
		var anim := player.get_animation(clip)
		anim.loop_mode = Animation.LOOP_LINEAR
		player.play(clip, 0.25)
		if clip in ["idle", "sit"]:
			player.seek(anim.length * fposmod(float(id) * 0.618034, 1.0), true)
	player.speed_scale = clampf(speed / 1.4, 0.6, 1.6) if clip == "walk" else 1.0
	_settled(person, state)


# _update_person's end for a person posed in full: `state` held as the one
# it settled at (STILL_STATE), unless it's still turning back from facing
# us or cheering a gig (that goes on frame by frame).
const STILL_STATE := &"still_state"


func _settled(person: Dictionary, state: Dictionary) -> void:
	if float(person.get("face_blend", 0.0)) <= 0.0 and not person.has("cheer_t"):
		person[STILL_STATE] = state


# The dead lie down till they're gone or back (bug reports 108, 160 and 161:
# killed, bandits and then creatures stood on in their idle or mid-stride,
# a Cu Pa with its loot beam on it): Galaxies' death pose ("dead", a
# person's) or the export's fall ("die": a creature's, a droid's, a Jawa's
# or Ewok's), played once and held at its end. Where it has neither, or its
# "die" leaves it on its feet (the Cu Pa's, the blurrg's and the kwi's are a
# stagger), it stops where it is and rolls onto its side over
# CORPSE_ROLL_TIME.
#
# Either way its drawn body ends with its middle over where it fell (its
# corpse's position: its loot beam's and loot prompt's spot) and its low on
# the ground (bug report 185's follow-up). The exports' falls leave bodies
# wherever they end: the bantha's 39 cm into the ground and its middle 1.5 m
# to one side, a krayt dragon's 87 cm in and 8.6 m off, an AT-AT's 9 m off,
# and a mite's, a slice hound's or an R2's 0.3 to 0.6 m into it; of 241
# kinds, 106 sank over 5 cm and 183 ended over 30 cm off their spot. So the
# body as its clip leaves it is measured once a clip (_clip_end_box: its
# skin's points posed at the clip's end), and moved so: lying, eased in as
# the clip plays; rolled, as it rolls. Where there's no clip to measure (none,
# or no skin), the body as it stood is.
const CORPSE_ROLL_TIME := 0.6  # s
const CORPSE_BLEND := 0.25    # s: the death clip blended in from what it was doing


func _lay_dead(id: int, person: Dictionary, model: Node3D, player: AnimationPlayer) -> void:
	var clip := ""
	if player != null:
		clip = "dead" if player.has_animation("dead") else ("die" if player.has_animation("die") else "")
		# (Once: held at its end, not begun again when it's played out.)
		if clip != "" and player.assigned_animation != clip:
			player.get_animation(clip).loop_mode = Animation.LOOP_NONE
			player.play(clip, CORPSE_BLEND)
		elif clip == "" and player.is_playing():
			player.pause()  # (its walk or idle, stopped where it is)
		player.speed_scale = 1.0
	if not person.has("dead_s"):
		person["dead_s"] = 0.0
		var lies := clip != "" and _clip_lies(model, player, clip)
		# (Rolled one way or the other, by who it is.)
		person["dead_roll"] = 0.0 if lies else (1.0 if id % 2 == 0 else -1.0)
	person["dead_s"] = float(person["dead_s"]) + _delta
	var dead_s := float(person["dead_s"])
	var yaw := model.rotation.y
	var side := float(person["dead_roll"])
	# Its body as the clip leaves it (in its own space), else as it stood.
	var box: AABB = person.get("body", AABB())
	var end := _clip_end_box(model, player, clip) if clip != "" else AABB()
	if end.size != Vector3.ZERO:
		box = end
	var roll := 0.0
	var shift := Vector3.ZERO
	if box.size != Vector3.ZERO and (side != 0.0 or end.size != Vector3.ZERO):
		if side != 0.0:
			roll = side * PI * 0.5 * smoothstep(0.0, 1.0, dead_s / CORPSE_ROLL_TIME)
		# (Moved in step with its fall, which takes it from where it stood to
		# where the clip ends; rolling, raised as it turns, so no corner of it
		# goes under on the way.)
		var length := player.get_animation(clip).length if clip != "" else 0.0
		var settle := smoothstep(0.0, 1.0, dead_s / maxf(length + CORPSE_BLEND, CORPSE_ROLL_TIME))
		# (Rolled about its feet, then moved so its middle's over its spot and
		# its low on the ground.)
		var turn := Basis(Vector3(0, 0, 1), roll)
		var low := INF
		for i in 8:
			low = minf(low, (turn * box.get_endpoint(i)).y)
		var middle := turn * box.get_center()
		shift = Vector3(-middle.x * settle, -low * (settle if side == 0.0 else 1.0), -middle.z * settle)
	# (How far out to feel the ground: about half its length and breadth.)
	var reach := Vector2(0.4, 0.9)
	if box.size != Vector3.ZERO:
		reach = Vector2(clampf(maxf(box.size.x, box.size.y) * 0.45, 0.3, 2.5),
				clampf(maxf(box.size.z, box.size.y) * 0.45, 0.5, 3.0)) * model.scale.x
	_rest_on_ground(person, model, model.position, yaw, Basis(Vector3.UP, yaw) * Basis(Vector3(0, 0, 1), roll),
			Basis(Vector3.UP, yaw) * (shift * model.scale.x), reach)


# A Battlefront-rigged bandit's body (Soldier: Galaxies people given
# Battlefront's rifle clips, a Desert Demon's), killed in the open world
# (bug report 179: their loot beams stood out of the sand with no one
# there). Soldier.pose hides a body CORPSE_TIME after it dies, a match's
# way; the world's stays drawn till the server takes it away. It's laid on
# the ground as _rest_on_ground does, its origin on it with no lift: Soldier's
# Grounder raises a leg the fall leaves under the floor (lying), and the body
# lies with its chest on the ground as its own Galaxies death pose does (bug
# report 185: it was lifted by its own death pose's hips over the fall's,
# about 10 cm, on top of the Grounder lifting the whole body up to 15 cm for
# that one foot, and floated about 20 cm over the sand).
func _lay_soldier_corpse(person: Dictionary, soldier: Soldier, at: Vector3) -> void:
	var model := soldier.model
	model.visible = true
	if not person.has("dead_s"):
		person["dead_s"] = 0.0
		person["dead_turn"] = model.rotation.y
	person["dead_s"] = float(person["dead_s"]) + _delta
	var yaw := float(person["dead_turn"])
	_rest_on_ground(person, model, at, yaw, Basis(Vector3.UP, yaw), Vector3.ZERO, Vector2(0.4, 0.9) * model.scale.x)


# A body lying dead, laid on the ground drawn under it (bug report 179:
# bandits' bodies lay under the sand on the Desert Demons' slope). The server
# has it where it fell, its feet at its own ground's height, level; a lying
# body is long, so on a slope its uphill half was in the hillside, and where
# the drawn terrain stands over the server's all of it was. The ground is
# felt at its middle and `reach` (m, across, along) out each way: the drawn
# terrain where the server's ground there is its terrain and the two are
# within a metre, else the server's ground (a floor, a cave, deep water).
# The body is tilted with that ground (up to 40 degrees) and set on it, no
# ground point standing over it. `turn` is its own turn, lying, `offset` where
# its origin goes from the ground point under `at`, both before the tilt. The
# tilt and the move ease in over CORPSE_ROLL_TIME; worked out again only when
# the body moves (thrown, it flies and lands).
func _rest_on_ground(person: Dictionary, model: Node3D, at: Vector3, yaw: float, turn: Basis, offset: Vector3,
		reach: Vector2) -> void:
	var fit: Array = person.get("ground_fit", [])
	if fit.is_empty() or (fit[0] as Vector3).distance_to(at) > 0.05:
		fit = _ground_fit(at, yaw, reach)
		person["ground_fit"] = fit
	var eased := smoothstep(0.0, 1.0, float(person.get("dead_s", CORPSE_ROLL_TIME)) / CORPSE_ROLL_TIME)
	var tilt_now := Quaternion.IDENTITY.slerp(fit[1] as Quaternion, eased)
	model.quaternion = (Basis(tilt_now) * turn).get_rotation_quaternion()
	model.position = Vector3(at.x, lerpf(at.y, float(fit[2]), eased), at.z) + Basis(tilt_now) * offset


# _rest_on_ground's fit at `at`: [at, the tilt, the height to set it at].
func _ground_fit(at: Vector3, yaw: float, reach: Vector2) -> Array:
	if _client == null:
		return [at, Quaternion.IDENTITY, at.y]
	var heading := Basis(Vector3.UP, yaw)
	var along := heading * Vector3(0, 0, reach.y)
	var across := heading * Vector3(reach.x, 0, 0)
	var spots: Array[Vector3] = [at, at + along, at - along, at + across, at - across]
	var heights: Array[float] = []
	for spot in spots:
		var floor_y := float(_client.get_ground_height(spot.x, spot.z, at.y + 1.0))
		# (Under everything, the server's terrain: its ground is that, not a floor.)
		var terrain := float(_client.get_ground_height(spot.x, spot.z, -1.0e6))
		var drawn := _terrain_height(spot.x, spot.z)
		var y := drawn if not is_nan(drawn) and absf(floor_y - terrain) < 0.05 and absf(drawn - floor_y) < 1.0 \
				else floor_y
		if is_nan(y) or absf(y - at.y) > 2.0:
			heights.clear()
			break
		heights.append(y)
	if heights.size() == spots.size():
		var normal := (along * 2.0 + Vector3.UP * (heights[1] - heights[2])).cross(
				across * 2.0 + Vector3.UP * (heights[3] - heights[4])).normalized()
		if normal.y < 0.0:
			normal = -normal
		var steepest := deg_to_rad(40.0)
		var angle := acos(clampf(normal.y, -1.0, 1.0))
		var tilt := Quaternion.IDENTITY
		if angle > 1e-4:
			tilt = Quaternion.IDENTITY.slerp(Quaternion(Vector3.UP, normal), minf(1.0, steepest / angle))
			normal = Basis(tilt) * Vector3.UP
		# (On the plane through its middle's ground, up out of any spot's.)
		var y := heights[0]
		for i in range(1, spots.size()):
			var d := spots[i] - at
			var plane := heights[0] - (normal.x * d.x + normal.z * d.z) / normal.y
			y = maxf(y, heights[0] + heights[i] - plane)
		return [at, tilt, y]
	return [at, Quaternion.IDENTITY, at.y]


# The drawn body as `clip` leaves it at its end, in its model's own space
# (unscaled): its skin's points (all of them, or past END_POINTS every
# so-many), posed with the clip's last frame over its skeleton's rest, boxed
# from the 1st to the 99th percentile each way, so a tuft of fur or a toe
# through the ground doesn't hold the whole body up or count it far off
# (_lay_dead). An empty box with nothing to measure (no skeleton, no skin).
# Worked out once a clip, its look's every body sharing it (about 10 ms for
# a bantha's 3,000 points). The exports' points are ordered in pairs and runs,
# so every 2nd point is no fair sample (every 3rd is): the bantha's
# every 2nd point put its 1st percentile 46 cm further down its tail than all
# of them do, and its middle 23 cm off its spot. A sample's stride is odd.
const END_POINTS := 10000


static func _clip_end_box(model: Node3D, player: AnimationPlayer, clip: String) -> AABB:
	var anim := player.get_animation(clip)
	if anim.has_meta(&"end_box"):
		return anim.get_meta(&"end_box")
	var box := AABB()
	var skeletons := model.find_children("*", "Skeleton3D", true, false)
	var skeleton: Skeleton3D = null if skeletons.is_empty() else skeletons[0] as Skeleton3D
	if skeleton != null:
		# Its bones' poses at the clip's end: its tracks' last values, over the rest.
		var count := skeleton.get_bone_count()
		var moved: Array[Vector3] = []
		var turned: Array[Quaternion] = []
		var sized: Array[Vector3] = []
		for b in count:
			var rest := skeleton.get_bone_rest(b)
			moved.append(rest.origin)
			turned.append(rest.basis.get_rotation_quaternion())
			sized.append(rest.basis.get_scale())
		for t in anim.get_track_count():
			var bone := skeleton.find_bone(str(anim.track_get_path(t).get_concatenated_subnames()))
			if bone < 0 or anim.track_get_key_count(t) == 0:
				continue
			match anim.track_get_type(t):
				Animation.TYPE_POSITION_3D:
					moved[bone] = anim.position_track_interpolate(t, anim.length)
				Animation.TYPE_ROTATION_3D:
					turned[bone] = anim.rotation_track_interpolate(t, anim.length)
				Animation.TYPE_SCALE_3D:
					sized[bone] = anim.scale_track_interpolate(t, anim.length)
		var posed: Array[Transform3D] = []
		posed.resize(count)
		var todo := skeleton.get_parentless_bones()
		while not todo.is_empty():
			var b := todo[todo.size() - 1]
			todo.remove_at(todo.size() - 1)
			var parent := skeleton.get_bone_parent(b)
			var own := Transform3D(Basis(turned[b]) * Basis.from_scale(sized[b]), moved[b])
			posed[b] = (posed[parent] if parent >= 0 else Transform3D()) * own
			todo.append_array(skeleton.get_bone_children(b))
		# Its skin's points, skinned with those poses.
		var surfaces: Array = []  # [its mesh instance, its arrays]
		var total := 0
		for node: Node in model.find_children("*", "MeshInstance3D", true, false):
			var mi := node as MeshInstance3D
			if mi.skin == null or mi.mesh == null:
				continue
			for s in mi.mesh.get_surface_count():
				var arrays := mi.mesh.surface_get_arrays(s)
				if arrays[Mesh.ARRAY_VERTEX] == null or arrays[Mesh.ARRAY_BONES] == null \
						or arrays[Mesh.ARRAY_WEIGHTS] == null:
					continue
				surfaces.append([mi, arrays])
				total += (arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array).size()
		var every := maxi(1, ceili(float(total) / END_POINTS))
		if every > 1 and every % 2 == 0:
			every += 1
		var xs := PackedFloat32Array()
		var ys := PackedFloat32Array()
		var zs := PackedFloat32Array()
		var binds_of := {}  # mesh instance -> its binds, posed
		for surface: Array in surfaces:
			var mi: MeshInstance3D = surface[0]
			var arrays: Array = surface[1]
			if not binds_of.has(mi):
				binds_of[mi] = _end_binds(model, mi, skeleton, posed)
			var binds: Array[Transform3D] = binds_of[mi]
			var points: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var joints: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
			var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
			if points.is_empty():
				continue
			var per := joints.size() / points.size()
			for v in range(0, points.size(), every):
				var at := Vector3.ZERO
				for k in per:
					var w := weights[v * per + k]
					var j := joints[v * per + k]
					if w > 0.0 and j < binds.size():
						at += (binds[j] * points[v]) * w
				xs.append(at.x)
				ys.append(at.y)
				zs.append(at.z)
		if xs.size() >= 8:
			xs.sort()
			ys.sort()
			zs.sort()
			var low := xs.size() / 100
			var high := xs.size() - 1 - low
			box = AABB(Vector3(xs[low], ys[low], zs[low]), Vector3(xs[high] - xs[low], ys[high] - ys[low], zs[high] - zs[low]))
	anim.set_meta(&"end_box", box)
	return box


# A flier's body as its idle holds it up (admin report 293: a mynock's
# hovers 1.8 m over its feet), in its model's own space; an empty AABB for
# one whose idle has its body's low under HOVER_LEAST off the ground (all
# that walk), or with no idle.
const HOVER_LEAST := 0.5  # m


static func _hover_box(model: Node3D, player: AnimationPlayer) -> AABB:
	if player == null or not player.has_animation("idle"):
		return AABB()
	var box := _clip_end_box(model, player, "idle")
	return box if box.size != Vector3.ZERO and box.position.y >= HOVER_LEAST else AABB()


# _clip_end_box's skin binds of `mi`, with its bones at `posed` (its
# skeleton's space), into its model's own space.
static func _end_binds(model: Node3D, mi: MeshInstance3D, skeleton: Skeleton3D, posed: Array[Transform3D]) -> Array[Transform3D]:
	var to_model := Transform3D()
	var up: Node = mi
	while up != model and up is Node3D:
		to_model = (up as Node3D).transform * to_model
		up = up.get_parent()
	var binds: Array[Transform3D] = []
	var skin := mi.skin
	for i in skin.get_bind_count():
		var bone := skin.get_bind_bone(i)
		if bone < 0:
			bone = skeleton.find_bone(skin.get_bind_name(i))
		binds.append(to_model * (posed[bone] if bone >= 0 and bone < posed.size() else Transform3D()) * skin.get_bind_pose(i))
	return binds


# Whether `clip`'s last frame has its body down (_lay_dead): its skeleton's
# root under 60% of the height it stands at (in its idle, walk or attack), or
# turned over 45 degrees from how it stands. A clip it can't tell by (no
# root track, nothing it stands in, a flier's root at its feet) is taken to
# lie. Worked out once a clip, its look's every body sharing it.
static func _clip_lies(model: Node3D, player: AnimationPlayer, clip: String) -> bool:
	var anim := player.get_animation(clip)
	if anim.has_meta(&"lies"):
		return bool(anim.get_meta(&"lies"))
	var lies := true
	var skeletons := model.find_children("*", "Skeleton3D", true, false)
	var skeleton: Skeleton3D = null
	if not skeletons.is_empty():
		skeleton = skeletons[0] as Skeleton3D
	# Its root: the topmost bone the clip moves.
	var track := -1
	var depth := 1 << 30
	for t in (anim.get_track_count() if skeleton != null else 0):
		if anim.track_get_type(t) != Animation.TYPE_POSITION_3D:
			continue
		var bone := skeleton.find_bone(str(anim.track_get_path(t).get_concatenated_subnames()))
		var d := 0
		var up := bone
		while up >= 0 and d < depth:
			up = skeleton.get_bone_parent(up)
			d += 1
		if bone >= 0 and d < depth:
			track = t
			depth = d
	for stand: String in ["idle", "walk", "attack"]:
		if track < 0 or stand == clip or not player.has_animation(stand):
			continue
		var path := anim.track_get_path(track)
		var ref := player.get_animation(stand)
		var ref_track := ref.find_track(path, Animation.TYPE_POSITION_3D)
		if ref_track < 0:
			continue
		var standing := ref.position_track_interpolate(ref_track, 0.0).y
		if standing > 0.05:  # (else no height to tell by)
			var lying := anim.position_track_interpolate(track, anim.length).y
			var tilt := 0.0
			var rot := anim.find_track(path, Animation.TYPE_ROTATION_3D)
			var ref_rot := ref.find_track(path, Animation.TYPE_ROTATION_3D)
			if rot >= 0 and ref_rot >= 0:
				tilt = anim.rotation_track_interpolate(rot, anim.length).angle_to(
						ref.rotation_track_interpolate(ref_rot, 0.0))
			lies = lying < standing * 0.6 or tilt > deg_to_rad(45.0)
		break
	anim.set_meta(&"lies", lies)
	return lies


# Whether look `look`'s model is in _people (bug report 99: loaded on the
# spot, each new look held the frame some tens of ms, flying over a city
# battle's people): loaded on a thread of its own (WorkerTasks.start_loading:
# on a pool task each leaked objects for good), one look at a time, and
# false till it's in.
func _person_loaded(look: int) -> bool:
	for other: int in _people_loading.keys():
		var pending: Array = _people_loading[other]
		if WorkerTasks.is_loaded(int(pending[0])):
			WorkerTasks.finish_loading(int(pending[0]))
			_people_loading.erase(other)
			var loaded: Dictionary = pending[1]
			_people[other] = loaded.get("model")
			if loaded.has("colors"):
				_people_colors[other] = loaded["colors"]
	if _people.has(look):
		return true
	if not _people_loading.is_empty():
		return false
	var looks: PackedStringArray = _client.get_looks()
	if look < 1 or look > looks.size():
		_people[look] = null
		return true
	var holder := {}
	var name := looks[look - 1]
	var bake := _people_bake if _people_bake != "" else _start_bake
	var task := WorkerTasks.start_loading(func() -> void: holder.merge(_load_person_file(name, bake)))
	_people_loading[look] = [task, holder]
	return false


# The people's models and soldiers' bodies being loaded are waited for, and
# dropped (the server or the planet changed: they're the last one's).
func _drop_people_loading() -> void:
	for pending: Array in _people_loading.values():
		WorkerTasks.finish_loading(int(pending[0]))
		var model: Variant = (pending[1] as Dictionary).get("model")
		if model != null and is_instance_valid(model):
			(model as Node).free()
	_people_loading.clear()
	for pending: Array in _bodies_loading.values():
		WorkerTasks.finish_loading(int(pending[0]))
		var scene: Variant = (pending[1] as Dictionary).get("scene")
		if scene != null and is_instance_valid(scene):
			(scene as Node).free()
	_bodies_loading.clear()


# A look's model ({model, colors}; {} if it has none): `name` as the server
# names it, from the planet `bake`'s people.
static func _load_person_file(name: String, bake: String) -> Dictionary:
	if name.begins_with("characters/"):
		var bf2 := load_bf2_person(name)
		return {"model": bf2} if bf2 != null else {}
	var stem := name.get_file().get_basename().trim_prefix("shared_")
	# The planet's own people (its export's): after a starport took you to
	# Naboo they were looked for in Tatooine's, and none were drawn.
	var path := "res://" + bake + "_city/people/" + stem + ".gltf"
	# A look the planet's export hasn't drawn yet (given in the Roster Editor
	# since the last town export): the same Galaxies model from another
	# planet's export.
	if not FileAccess.file_exists(path):
		path = _person_elsewhere(bake, stem, path)
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(path, state) != OK:
		printerr("no person exported for ", name, " (", path, ")")
		return {}
	var colors := SwgColors.load_colors(path)
	# Its colours fixed on this planet (game/hubs/people_looks.ini): what
	# SwgColors.apply gives every person of the look, the rest still varied.
	var fixed := PeopleLooks.fixed(bake, name)
	if not fixed.is_empty() and not colors.is_empty():
		colors["fixed"] = fixed
	return {"model": document.generate_scene(state) as Node3D, "colors": colors}


# Another planet's export of a person (`stem`), else `fallback`.
static func _person_elsewhere(bake: String, stem: String, fallback: String) -> String:
	var terrain := "res://" + bake.get_base_dir()
	var dir := DirAccess.open(terrain)
	if dir == null:
		return fallback
	for sub: String in dir.get_directories():
		if sub.ends_with("_city"):
			var path := terrain.path_join(sub).path_join("people").path_join(stem + ".gltf")
			if FileAccess.file_exists(path):
				return path
	return fallback


# A Battlefront II character as one of the hub's people (bug report 116: the
# Republic Quartermaster, a clone trooper, as Galaxies has none): its export
# under imported_assets/characters/, Galaxies' idle and its jog as the
# people's "idle" and "walk".
static func load_bf2_person(look: String) -> Node3D:
	var path := "res://imported_assets/%s/%s.gltf" % [look, look.get_file()]
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(path, state) != OK:
		printerr("no character exported for ", look, " (", path, ")")
		return null
	var model := document.generate_scene(state) as Node3D
	var player := model.find_child("AnimationPlayer", true, false) as AnimationPlayer
	if player != null and player.has_animation_library(&""):
		var library := player.get_animation_library(&"")
		for pair: Array in [[&"idle", &"all_b_idl_breathe_normally"], [&"walk", &"all_b_loc_jog"]]:
			if not player.has_animation(pair[0]) and player.has_animation(pair[1]):
				library.add_animation(pair[0], player.get_animation(pair[1]))
	return model


func _pose(character: Dictionary, state: Dictionary, entity_id: int = 0) -> void:
	var soldier := character["soldier"] as Soldier
	# Camouflaged (a Ranger's cloak, a stealth field: bug report 117), as
	# those who still see them do: a ghost too.
	_ghost_character(character, bool(state.get("ghost", false)) or _cloaked.has(entity_id))
	var vehicle := int(state.get("vehicle", -1))
	var vclass: Dictionary = _vehicles.class_of(vehicle) if vehicle >= 0 else {}
	var vkind := str(vclass.get("kind", ""))
	# (Only one with a rider's pose: a bike, a landspeeder or a mount. A Hailfire
	# or a Snail Tank is a hover with no seats too, but its driver's inside.)
	var is_open_hover := vkind == "hover" and int(state.get("seat", 0)) == 0 \
			and (vclass.get("seats", []) as Array).is_empty() and str(vclass.get("rider_pose", "")) != ""
	var is_open_turret := vkind == "turret" and int(state.get("seat", 0)) == 0 and str(vclass.get("rider_pose", "")) != ""
	# A walker ridden in the open, its driver on its back: the AT-RT, a
	# tauntaun (a rider's pose and no gunners' seats; an AT-TE's driver, with
	# its gunners, is in its cab). Bug report 66: only hover riders and
	# turret gunners were drawn, so every AT-RT walked with an empty saddle.
	var is_open_walker := vkind == "walker" and int(state.get("seat", 0)) == 0 \
			and (vclass.get("seats", []) as Array).is_empty() and str(vclass.get("rider_pose", "")) != ""
	# A gunner inside a closed turret/walker cab isn't seen; open riders and manned ground turret operators stay visible.
	soldier.model.visible = vehicle < 0 or is_open_hover or is_open_turret or is_open_walker
	if vehicle >= 0:
		if soldier.model.visible:
			var seated := state.duplicate()
			seated["sprinting"] = false
			seated["velocity"] = Vector3.ZERO
			if is_open_walker:
				# On its body's bone, which bobs as it strides (Battlefront's
				# pilot node, bone_root). Its own pose (the AT-RT's
				# drive_1manatst), else a body exported without it drives
				# seated as a cockpit's driver does, else crouches.
				var pose := str(vclass.get("rider_pose", ""))
				if not soldier.has_clip(pose) and soldier.has_clip(WALKER_RIDER_FALLBACK):
					pose = WALKER_RIDER_FALLBACK
				seated["crouched"] = not soldier.has_clip(pose)
				seated["ride_clip"] = pose
				var seat: Variant = _vehicles.walker_rider_seat(entity_id)
				seated["position"] = Vehicles.to_world(state["position"], float(state["yaw"]),
						seat if seat is Vector3 else vclass.get("rider_seat", RIDER_SEAT))
			elif is_open_turret:
				# At the gun in its pose; a body without it (exported before
				# the gunners' poses) crouches there rather than stand upright.
				seated["crouched"] = not soldier.has_clip(str(vclass.get("rider_pose", "")))
				seated["ride_clip"] = str(vclass.get("rider_pose", ""))
				seated["position"] = _vehicles.turret_gunner_pos(entity_id, state["position"], float(state["yaw"]))
			else:
				seated["crouched"] = true  # (without a pose of its own)
				seated["ride_clip"] = str(vclass.get("rider_pose", ""))
				# Tilted with a Galaxies speeder drawn tilted to the ground
				# (bug report 77), its seat and its rider with it.
				var tilt := _vehicles.ground_tilt(vehicle, state["position"], float(state["yaw"]))
				seated["position"] = (state["position"] as Vector3) + tilt * Vehicles.to_world(Vector3.ZERO,
						float(state["yaw"]), vclass.get("rider_seat", RIDER_SEAT))
				if tilt != Quaternion.IDENTITY:
					seated["tilt"] = tilt
			soldier.set_weapon("")
			soldier.pose(seated, _delta)
		return
	var posed := _with_action(_with_performing(_with_swimming(state), entity_id), entity_id)
	# Its own weapon's model (put away while it swims or performs: Soldier's).
	soldier.set_weapon(str(state.get("weapon_model", "")))
	soldier.set_anim_set(str(state.get("anim_set", "rifle")))  # held as its kind is
	soldier.pose(posed, _delta)


# A spectator's body drawn as a ghost, or no longer (GHOST_TRANSPARENCY):
# once on the change, and again every GHOST_REAPPLY while one, or at once
# for a new body (its appearance changed).
func _ghost_character(character: Dictionary, ghost: bool) -> void:
	var was := bool(character.get("ghost", false))
	if not ghost and not was:
		return
	var model: Variant = character.get("model")
	if not (model is Node3D) or not is_instance_valid(model):
		return
	var now := Time.get_ticks_msec() / 1000.0
	if ghost and was and character.get("ghost_model") == model \
			and now - float(character.get("ghost_at", 0.0)) < GHOST_REAPPLY:
		return
	character["ghost"] = ghost
	character["ghost_at"] = now
	character["ghost_model"] = model
	set_ghost_look(model as Node3D, ghost)
	var soldier: Variant = character.get("soldier")
	if soldier is Soldier:
		(soldier as Soldier).ghost = ghost


# Every mesh under `node` see-through with a pale blue glow and no shadow,
# or as it was.
static func set_ghost_look(node: Node3D, ghost: bool) -> void:
	if ghost and _ghost_overlay == null:
		var shader := Shader.new()
		shader.code = GHOST_SHADER
		_ghost_overlay = ShaderMaterial.new()
		_ghost_overlay.shader = shader
	var meshes := node.find_children("*", "MeshInstance3D", true, false)
	if node is MeshInstance3D:
		meshes.append(node)
	for found: Node in meshes:
		var mesh := found as MeshInstance3D
		mesh.transparency = GHOST_TRANSPARENCY if ghost else 0.0
		# (A ghost casts no shadow; its own comes back after.)
		if ghost and not mesh.has_meta("ghost_shadow"):
			mesh.set_meta("ghost_shadow", mesh.cast_shadow)
			mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		elif not ghost and mesh.has_meta("ghost_shadow"):
			mesh.cast_shadow = mesh.get_meta("ghost_shadow")
			mesh.remove_meta("ghost_shadow")
		# (No glow on one with surfaces hidden, a Wookiee's fur under armor:
		# it would outline them.)
		var glow := ghost and not mesh.has_meta("hidden_surfaces")
		mesh.material_overlay = _ghost_overlay if glow else null


# Whether a character performs (an Entertainer: the field's performers say how),
# for its pose: its state with "performing" = "dance" or "music",
# "instrument", a Musician's (its item id: soldier.gd shows it played), and
# "perform_choice", the dance chosen (core/performance.h; a song for a Musician).
func _with_performing(state: Dictionary, entity_id: int) -> Dictionary:
	if _client == null or entity_id == 0:
		return state
	var performers: Variant = _client.get_field().get("performers", {})
	if not performers is Dictionary or not (performers as Dictionary).has(entity_id):
		return state
	var performing := state.duplicate()
	var performer: Dictionary = (performers as Dictionary)[entity_id]
	performing["performing"] = str(performer.get("style", "dance"))
	performing["instrument"] = str(performer.get("instrument", ""))  # a Musician's (its item id)
	performing["perform_choice"] = str(performer.get("choice", ""))
	return performing


# What the buffs' rows at the top keep clear of (bug report 351): the open
# world's status panel, left rail, queue and quest tracker, a city battle's
# panel, a match's team counts and the FPS readout.
func _keep_buffs_clear() -> void:
	var left: Array[Rect2] = []
	var right: Array[Rect2] = []
	if _hub_ui != null:
		var kept: Dictionary = _hub_ui.keep_clear()
		left.append_array(kept["left"])
		right.append_array(kept["right"])
	var screen := get_viewport().get_visible_rect().size
	if _city_hud != null and _city_hud.panel_bottom() > 0.0:
		var w: float = CityBattleHud.PANEL_W * _city_hud.u
		left.append(Rect2((screen.x - w) * 0.5, 0.0, w, _city_hud.panel_bottom() * screen.y))
	var counts := _battle_ui.team_counts_rect()
	if counts.has_area():
		left.append(counts)
	var fps := FpsCounter.rect()
	if fps.has_area():
		right.append(fps)
	_specialist_ui.keep_left = left
	_specialist_ui.keep_right = right


# What a character's seen doing (an ability, surveying, crafting: the
# field's actions), for its pose: its state with its Galaxies clip
# ("action_clip"), the action's count and whether it's under way.
func _with_action(state: Dictionary, entity_id: int) -> Dictionary:
	if _action_looks == null or entity_id == 0 or not _action_looks.actions.has(entity_id):
		return state
	var a: Dictionary = _action_looks.actions[entity_id]
	var self_aimed := ActionLooks.on_self(entity_id, a)
	var clip := _action_looks.clip_for(str(a.get("action", "")), self_aimed)
	# (A dart's: a pistol drawn and fired, from your own eyes too.)
	var shot := _action_looks.shot_for(str(a.get("action", "")), self_aimed)
	# (A throw's: a grenadier's detonator, thrown as a soldier throws one.)
	var thrown := _action_looks.throw_for(str(a.get("action", "")))
	if clip == &"" and shot == "" and thrown == "":
		return state
	var acting := state.duplicate()
	acting["action_clip"] = clip
	acting["action_shot"] = shot
	acting["action_throw"] = thrown
	acting["action_serial"] = int(a.get("serial", 0))
	acting["action_ongoing"] = bool(a.get("ongoing", false))
	return acting


# Every character's feet (yours, everyone sent): entity -> position.
func _entity_positions() -> Dictionary:
	var out := {}
	for r: Dictionary in ClientLists.of(_client, &"get_remotes"):
		out[int(r["id"])] = r["position"]
	if _client.is_spawned():
		out[_client.get_entity_id()] = _client.get_presented()["position"]
	return out


# Over the heads of those with a chat bubble up: entity -> where it points
# (over what's over its head, OverheadStack's, else over its drawn model's
# top, else a person's height).
func _bubble_anchors() -> Dictionary:
	var out := {}
	if _chat_bubbles == null or _client == null:
		return out
	var speakers := _chat_bubbles.speakers()
	if speakers.is_empty():
		return out
	var feet := _entity_positions()
	for entity: int in speakers:
		if entity < 0:
			var head: Variant = CantinaLife.head(entity)
			if head != null:
				out[entity] = head
			continue
		if not feet.has(entity):
			continue
		var model: Variant = (_remotes.get(entity, {}) as Dictionary).get("model")
		var over: Variant = OverheadStack.stack_top(model) if is_instance_valid(model) and model is Node3D else null
		if over != null:
			out[entity] = over
			continue
		var top := float((_remotes.get(entity, {}) as Dictionary).get("top", 0.0))
		out[entity] = (feet[entity] as Vector3) + Vector3.UP * ((top if top > 0.3 else 1.85) + 0.35)
	return out


# Whether you're performing (the field's performers have you).
func _own_performing() -> bool:
	var performers: Variant = _client.get_field().get("performers", {})
	return performers is Dictionary and (performers as Dictionary).has(_client.get_entity_id())


# Whether a character swims (feet at deep water's swim floor), for its pose.
func _with_swimming(state: Dictionary) -> Dictionary:
	if _client == null or not _client.has_method("get_swim_floor"):
		return state
	var at: Vector3 = state.get("position", Vector3.ZERO)
	var floor_y: float = _client.get_swim_floor(at.x, at.z, at.y)
	if is_nan(floor_y) or at.y > floor_y + 0.15:
		return state
	var swimming := state.duplicate()
	swimming["swimming"] = true
	return swimming


func _follow_route() -> Dictionary:
	if not _client.is_spawned():
		return {"yaw": _yaw}
	var position: Vector3 = _client.get_presented()["position"]
	if _route.is_empty():
		var remote := _nearest_remote()
		if not remote.is_empty():
			var to: Vector3 = remote["position"] - position
			_yaw = atan2(-to.x, -to.z)
		return {"yaw": _yaw}
	if _route_index < 0:
		_route_index = 0
		for i in _route.size():
			if Vector2(position.x, position.z).distance_to(_route[i]) \
					< Vector2(position.x, position.z).distance_to(_route[_route_index]):
				_route_index = i
	while _route_index < _route.size() and Vector2(position.x, position.z).distance_to(_route[_route_index]) < 0.8:
		_route_index += 1
	if _route_index >= _route.size():
		var target := _look
		if target == Vector2.INF:
			var remote := _nearest_remote()
			if not remote.is_empty():
				target = Vector2(remote["position"].x, remote["position"].z)
		if target != Vector2.INF:
			_yaw = atan2(-(target.x - position.x), -(target.y - position.z))
		return {"yaw": _yaw}
	var goal := _route[_route_index]
	_yaw = atan2(-(goal.x - position.x), -(goal.y - position.z))
	return {"forward": 1.0, "yaw": _yaw}


func _camera_basis() -> Basis:
	return Basis(Vector3.UP, _camera_yaw) * Basis(Vector3.RIGHT, _pitch)


func _camera_pivot(target: Vector3) -> Vector3:
	return target + Vector3.UP * (CAMERA_HEIGHT * 0.8 - CROUCH_CAMERA_DROP * _crouch_view)


# Getting on any vehicle or mount, in any seat (a Galaxies speeder bike or
# dewback, a Battlefront tank, starfighter or turret), from first person
# goes to third, to see it ridden (a starfighter flown from behind, as
# Battlefront's are; a turret from over its top, as its eye point sat inside
# Hoth's dish); getting off goes back. A view chosen while riding (the view
# key: a cockpit's) stays.
func _update_ride_view(driving: int) -> void:
	if driving == _ride_vehicle:
		return
	if driving >= 0 and _ride_vehicle < 0:
		if _first_person:
			_first_person = false
			_view_after_ride = true
	elif driving < 0 and _view_after_ride:
		_first_person = true
		_view_after_ride = false
	_ride_vehicle = driving
	_reset_zoom()  # (on or off a ride: unzoomed)


func _update_camera(target: Vector3, delta: float) -> void:
	if _free_cam.on:
		_update_free_camera(target, delta)
		return
	var soldier := _soldier_of(_client.get_entity_id())
	var driving := int(_client.get_presented().get("vehicle", -1))
	_update_ride_view(driving)
	if driving >= 0:
		_seated_zoom_guard()
		# Behind and over it, from its TrackCenter, turning with the look.
		if soldier != null:
			PlayerAppearance.set_first_person(_own, false)
		var cls := _vehicles.class_of(driving)
		var track: Vector3 = cls.get("track_center", Vector3(0, 2.5, -6))
		var offset: Vector3 = cls.get("track_offset", Vector3.ZERO)
		_camera_yaw = _yaw
		var look := _camera_basis()
		var seat := int(_client.get_presented().get("seat", 0))
		var riding := _vehicles.riding(_client.get_entity_id())
		# A gunner's view follows the vehicle as it's drawn (its own state
		# lags: the server carries it).
		if seat > 0 and not riding.is_empty():
			target = riding["position"]
		# First person (the view key): from its eye point (the seat's, a
		# gunner's), its pilot looking where it flies, a driver or gunner
		# where they look.
		_view_from_eyes = _first_person and riding.get("node") is Node3D
		# (A Galaxies ship's cockpit is drawn round its pilot's eye.)
		_vehicles.cockpit_of = _client.get_entity_id() if _view_from_eyes and seat == 0 else 0
		if _view_from_eyes:
			var node: Node3D = riding["node"]
			var seats: Array = cls.get("seats", [])
			var eye: Vector3 = cls.get("eye", Vector3(0, 1.5, 0))
			if seat > 0 and seat - 1 < seats.size():
				eye = (seats[seat - 1] as Dictionary).get("eye", eye)
			_camera.global_position = node.global_transform * eye
			_view_pivot = _camera.global_position
			if str(cls.get("kind", "")) == "flyer" and seat == 0:
				_camera.global_basis = node.global_basis * Basis(Vector3.UP, PI)  # (its model's +z is ahead)
			else:
				_camera.global_basis = look
			return
		# Its distance by its size (its model's bounds): TrackCenter and
		# TrackOffset put the camera inside most starfighters (a Y-wing's
		# 3.5 m back, a gunship's), as only an X-wing's framed it. At least
		# as far as they say (ASSUMPTION: a little nearer than both, as for an
		# X-wing), and over it by its height.
		var bmin: Vector3 = cls.get("bounds_min", Vector3(-1, 0, -2))
		var bmax: Vector3 = cls.get("bounds_max", Vector3(1, 2, 2))
		# A ground vehicle's as far and high as they say in full (a combat
		# speeder's 10 m back, 3 m up: at three quarters its hull filled the
		# view).
		var flyer := str(cls.get("kind", "")) == "flyer"
		var radius := maxf(1.5, (bmax - bmin).length() * 0.5)
		var distance := maxf(maxf(3.5, (offset.z - track.z) * (0.75 if flyer else 1.0)), radius * 1.25 + 1.5)
		var height := maxf(track.y + (0.0 if flyer else maxf(0.0, offset.y)),
				(bmin.y + bmax.y) * 0.5 + (bmax.y - bmin.y) * 0.6)
		# A turret is aimed over its top: Hoth's dish stands taller than
		# its gunner, and from behind at that height it filled the view.
		if str(cls.get("kind", "")) == "turret":
			height = maxf(height, bmax.y + 1.0)
		var pivot := target + Vector3.UP * height
		var at := pivot + look * Vector3(0, 0.3, distance)
		if not bool(_battlefield.get("is_space", false)):
			at.y = _camera_lift(at, pivot, 0.5)
		_camera.global_position = at
		_view_pivot = pivot
		_camera.look_at(pivot + look * Vector3(0, 0, -10), Vector3.UP)
		return
	var scoped := _update_zoom(delta)
	# Performing, seen from behind (the dance is the body's: from its eyes
	# it stood still); first person again after, if it was.
	# A Galaxies melee weapon in hand: seen from behind too, as Battlefront's
	# melee heroes are (Soldier.wants_third_person).
	var from_eyes := soldier != null and bool(_client.get_presented()["alive"]) \
			and ((_first_person and not _own_performing() and not soldier.wants_third_person()) or scoped)
	if soldier != null:
		PlayerAppearance.set_first_person(_own, from_eyes)
	_view_from_eyes = from_eyes
	_vehicles.cockpit_of = 0  # (on foot: no ship's cockpit)
	if from_eyes:
		if _bot != "":
			var own: Dictionary = _client.get_presented()
			_yaw = float(own["yaw"])
			_pitch = float(own["pitch"])
		_camera_yaw = _yaw
		_crouch_view = 0.0
		var look := _camera_basis()
		_camera.global_position = soldier.view_point(look)  # (at the eyes: bug report 268)
		_view_pivot = _camera.global_position
		_camera.global_basis = look
		if scoped:
			soldier.model.visible = false
		return
	# (A starfighter's `crouched` is its landing, not a crouch.)
	var presented: Dictionary = _client.get_presented()
	var crouched := bool(presented.get("crouched", false)) and int(presented.get("vehicle", -1)) < 0
	_crouch_view = move_toward(_crouch_view, 1.0 if crouched else 0.0, CROUCH_CAMERA_RATE * delta)
	_camera_yaw = _yaw if _bot == "" else lerp_angle(_camera_yaw, _yaw, minf(1.0, 4.0 * delta))
	var basis := _camera_basis()
	var pivot := _camera_pivot(target)
	var position := _boom_position(pivot, basis, delta)
	_camera.global_position = position
	_view_pivot = pivot
	_camera.look_at(pivot + basis * Vector3(CAMERA_SHOULDER, 0, -10), Vector3.UP)
	# Pulled in to the head (a wall at our back): our body hidden, not the
	# back of our head filling the view. (_pose shows it again each frame.)
	if soldier != null and position.distance_to(pivot) < CameraBoom.HIDE_BODY_WITHIN:
		soldier.model.visible = false


# Killed aboard (admin report 357): the view held where it was, the wreck
# going up in it (DEATH_VIEW_TIME), over whatever view came next (our body,
# set down on the ground under it, or a city battle's spawn view), which then
# takes over from there. Back alive, or a while dead, it's let go.
func _hold_death_view(own: Dictionary, delta: float) -> void:
	var alive_now := bool(own["alive"]) and str(own.get("life", "alive")) == "alive"
	if alive_now:
		_death_view_left = 0.0
		if int(own.get("vehicle", -1)) >= 0:
			_ride_view = _camera.global_transform
			_ride_view_time = _elapsed
			_ride_view_cockpit = _view_from_eyes
		return
	if _ride_view_time >= 0.0 and _elapsed - _ride_view_time <= DEATH_VIEW_GAP:
		_death_view = death_view_from(_ride_view, _ride_view_cockpit)
		_death_view_left = DEATH_VIEW_TIME
	_ride_view_time = -1.0
	if _death_view_left > 0.0:
		_death_view_left -= delta
		_camera.global_transform = _death_view


# The view a pilot's death is seen from (_hold_death_view): where the view
# was, or from the cockpit, out behind it and over it.
static func death_view_from(view: Transform3D, cockpit: bool) -> Transform3D:
	if not cockpit:
		return view
	return Transform3D(view.basis, view.origin + view.basis.z * DEATH_VIEW_BACK + Vector3.UP * DEATH_VIEW_UP)


# An explosion's shake of the view (Battlefront's Shake, ShakeLength,
# ShakeRadius): full at its middle, none from its radius out.
func add_shake(at: Vector3, amount: float, length: float, radius: float) -> void:
	if _camera == null or amount <= 0.0 or length <= 0.0 or radius <= 0.0:
		return
	var near := 1.0 - _camera.global_position.distance_to(at) / radius
	if near > 0.0:
		_shakes.append({"amount": amount * near, "length": length, "age": 0.0})


func _shake_camera(delta: float) -> void:
	var strength := 0.0
	for i in range(_shakes.size() - 1, -1, -1):
		var shake: Dictionary = _shakes[i]
		shake["age"] = float(shake["age"]) + delta
		var left := 1.0 - float(shake["age"]) / float(shake["length"])
		if left <= 0.0:
			_shakes.remove_at(i)
			continue
		strength += float(shake["amount"]) * left
	if strength > 0.0:
		_camera.global_position += Vector3(randf_range(-1, 1), randf_range(-1, 1), randf_range(-1, 1)) \
				* SHAKE_METERS * minf(strength, 3.0)


# On foot in third person: on a boom from the pivot, as far out as it's free
# (CameraBoom: walls, caves, ceilings, trees), in at once and out slowly.
# Free, it's where it always was, and it looks at the same point either way,
# so the reticle's line (shots aim at what's under it: _reticle_point, from
# this camera) only moves when the camera's pulled in, the reticle with it.
func _boom_position(pivot: Vector3, basis: Basis, delta: float) -> Vector3:
	var boom := Vector3(CAMERA_SHOULDER, 0.3, CAMERA_DISTANCE)
	var free := CameraBoom.reach(_client.raycast, pivot, pivot + basis * boom, basis)
	_boom_fraction = CameraBoom.follow(_boom_fraction, CameraBoom.fraction(free, boom.length()), delta)
	_camera_distance = CAMERA_DISTANCE * _boom_fraction
	var position := pivot + basis * boom * _boom_fraction
	if not bool(_battlefield.get("is_space", false)):
		position.y = _camera_lift(position, pivot, 0.4)
	return position


# The camera's height at `at` over the view floor there (CameraBoom.lift):
# not lifted to a floor over the pivot when the pivot's covered, under the
# terrain (a cave, a cellar) or under a ceiling. Admin report 284: in the
# Darklighter cave, a spot with no floor under the head (a seam, behind a
# wall) gave the terrain's surface over the cave, and the camera stood on
# it, 22 m from the feet.
func _camera_lift(at: Vector3, pivot: Vector3, clearance: float) -> float:
	var floor_y := _view_floor(at.x, at.z, pivot.y)
	var covered := false
	if floor_y > pivot.y:
		var ground := _terrain_height(pivot.x, pivot.z)
		covered = (not is_nan(ground) and pivot.y < ground - 0.5) \
				or _client.raycast(pivot, Vector3(pivot.x, floor_y + clearance, pivot.z)) >= 0.0
	return CameraBoom.lift(at.y, floor_y, pivot.y, clearance, covered)


# The lowest the camera may be at (x, z): over the ground under `below`, and
# over the water's surface there, which is drawn from above only (from under
# it a lake looked drained, swimmers lying on its bed, as when looking up
# while swimming).
func _view_floor(x: float, z: float, below: float) -> float:
	if _client.has_method("get_view_floor"):
		return float(_client.get_view_floor(x, z, below))
	return float(_client.get_ground_height(x, z, below))


# A shot's recoil: the weapon's degrees kick the player's aim up (a little
# to a side), steadier crouched. Bots aim for themselves.
func _kick(slot: int) -> void:
	if _bot != "" or slot >= _weapons.size():
		return
	var recoil := float((_weapons[slot] as Dictionary).get("recoil", 0.0))
	if recoil <= 0.0:
		return
	if bool(_client.get_presented().get("crouched", false)):
		recoil /= 1.4  # (combat.h's crouch_aim_factor)
	_pitch = clampf(_pitch + deg_to_rad(recoil), -1.2, 0.6)
	_yaw += deg_to_rad(recoil) * randf_range(-0.3, 0.3)


func _zoom_steps() -> Array[float]:
	var steps: Array[float] = []
	if _weapon >= _weapons.size() or (_weapons[_weapon] as Dictionary).is_empty():
		return steps
	var weapon: Dictionary = _weapons[_weapon]
	var low := float(weapon.get("zoom_min", 1.0))
	var high := float(weapon.get("zoom_max", low))
	if high <= 1.0:
		return steps
	steps.append(low)
	while steps[-1] * 2.0 <= high + 0.01:
		steps.append(steps[-1] * 2.0)
	if steps[-1] < high - 0.01:
		steps.append(high)
	return steps


# Unzoomed at once: on a spawn, a login, an arrival in another world or town,
# when the loading screen comes down, and getting on or off a ride (bug
# reports 18, 50 and 51: a zoom step left on read as the camera stuck zoomed
# in). The view's back to its unzoomed field of view too (riding, it isn't set
# each frame). The scope's frame comes down with it: only _update_zoom drew
# or hid it, and that isn't run while riding, so a scope up as the player got
# on a mount or into a seat stayed up over the ride (bug report 297).
func _reset_zoom() -> void:
	if _zoom != 1.0 and _camera != null and _settings != null:
		_camera.fov = _settings.field_of_view
	_zoom_step = 0
	_zoom = 1.0
	if _battle_ui != null:
		_battle_ui.set_scope_visible(false, "")


# No ground zoom in any seat: nothing there steps or draws one (the zoom key is
# ignored while riding). Whatever got through, a press the frame it was seated,
# is cleared, scope frame and all (bug report 297).
func _seated_zoom_guard() -> void:
	if _zoom_step != 0 or _zoom != 1.0:
		_reset_zoom()


# The loading screen's up (the first load, a transfer, a long jump): the
# world's out of sight.
func _loading_up() -> bool:
	return _travel_up or _loading_phase != 0


func _update_zoom(delta: float) -> bool:
	var own: Dictionary = _client.get_presented()
	var steps := _zoom_steps()
	if _zoom_weapon != _weapon or not bool(own.get("alive", false)) or bool(own.get("sprinting", false)) \
			or float(own.get("roll", 0.0)) > 0.0 or _zoom_step > steps.size():
		_zoom_step = 0
	# While the gun reloads the view's unzoomed, as in Battlefront II, and back
	# in once it's done.
	var step := 0 if bool(own.get("reloading", false)) else _zoom_step
	var target := steps[step - 1] if step > 0 else 1.0
	var weapon_now: Dictionary = _weapons[_weapon] if _weapon < _weapons.size() else {}
	var rate := ZOOM_RATE * float(weapon_now.get("aim_speed", 1.0))  # (its aim-down-sights speed)
	_zoom = lerpf(_zoom, target, minf(1.0, rate * delta))
	if absf(_zoom - target) < 0.01:
		_zoom = target
	var base := deg_to_rad(_settings.field_of_view)
	_camera.fov = rad_to_deg(2.0 * atan(tan(base / 2.0) / _zoom))
	_camera.set_meta(&"unzoomed_fov", _settings.field_of_view)  # (TeamTags.UNZOOMED_FOV: icons keep their screen size)
	var weapon: Dictionary = _weapons[_weapon] if _weapon < _weapons.size() else {}
	var scoped := step > 0 and bool(weapon.get("zoom_first_person", false))
	# Scoped: the range to what's under the crosshair (within the gun's reach).
	var range_m := -1.0
	if scoped and bool(own.get("alive", false)):
		var from := _camera.global_position
		var point := _reticle_point(from, own, true)
		var reach := clampf(float(weapon.get("bolt_speed", 0.0)) * float(weapon.get("bolt_life", 0.0)), 30.0, RETICLE_REACH)
		var d := from.distance_to(point)
		range_m = d if d < reach - 0.5 else -1.0
	_battle_ui.set_scope_visible(scoped, str(weapon.get("name", "imp_")), range_m)
	return scoped


func _entity_team(id: int) -> int:
	if id == _client.get_entity_id():
		return int(_client.get_presented().get("team", -1))
	for remote: Dictionary in ClientLists.of(_client, &"get_remotes"):
		if int(remote["id"]) == id:
			return int(remote.get("team", -1))
	return -1


func _update_own_audio(own: Dictionary, _game: Dictionary) -> void:
	if _audio == null:
		return
	var alive := bool(own.get("alive", false)) and str(own.get("life", "alive")) == "alive"
	var slot := int(own.get("weapon", 0))
	var weapon: Dictionary = _weapons[slot] if slot < _weapons.size() else {}
	var reloading := bool(own.get("reloading", false))
	var overheated := bool(own.get("overheated", false))
	var health := float(own.get("health", 0.0))
	var rounds := int(own.get("rounds", 0))
	var reserve := int(own.get("reserve", 0))
	var grenades := int(own.get("grenades", 0))
	if alive:
		# (A vehicle's secondary fires on its own button, switching to it each
		# press: no equip click for that, its own fire sound is the cue.)
		if _prev_weapon >= 0 and slot != _prev_weapon and int(own.get("vehicle", -1)) < 0:
			_audio.play_2d(str(weapon.get("weapon_change_sound", "")))
		if reloading and not _prev_reloading:
			_audio.play_2d(str(weapon.get("reload_sound", "")))
		if overheated and not _prev_overheated:
			_audio.play_2d(str(weapon.get("overheat_sound", "")))
		elif not overheated and _prev_overheated:
			_audio.play_2d(str(weapon.get("overheat_stop_sound", "")))
		# (Driving, fire is always the first weapon's: the torpedoes' empty clip isn't its.)
		if _mouse_captured and not _free_cam.on and Input.is_action_pressed("fire") and _fire_lockout <= 0.0 \
				and not _wait_fire_release \
				and (int(own.get("vehicle", -1)) < 0 or slot == 0) \
				and not _battle_ui.aiming_at_peaceful() \
				and _out_of_ammo(weapon, rounds, reserve) and not reloading \
				and _empty_click_cd <= 0.0:
			_audio.play_2d(str(weapon.get("fire_empty_sound", "com_weap_inf_ammo_empty")))
			# (At the gun's refire, as Battlefront clicks a held trigger; bug report 227.)
			_empty_click_cd = maxf(float(weapon.get("shot_delay", 0.28)), EMPTY_CLICK_MIN)
		# Out of standard rounds: the first shot on backup power says so, once
		# (report 342; on foot only: a vehicle's guns are its own).
		if int(own.get("vehicle", -1)) < 0:
			var firing := _mouse_captured and not _free_cam.on and Input.is_action_pressed("fire") and _fire_lockout <= 0.0 \
					and not _wait_fire_release and not _battle_ui.aiming_at_peaceful()
			var backup := next_backup_notice(_backup_notice_shown, weapon, rounds, reserve, firing)
			_backup_notice_shown = bool(backup["shown"])
			if bool(backup["show"]):
				_local_notice(_backup_power_notice())
		var own_pos: Vector3 = own["position"]
		if _prev_health >= 0.0 and health > _prev_health + 1.0:
			for node: Node3D in get_tree().get_nodes_in_group(Bf2Map.POWERUPS):
				if node.visible and str((node.get_meta("powerup") as Dictionary).get("kind", "")) == "health" \
						and node.global_position.distance_squared_to(own_pos) <= 25.0:
					_audio.play_2d("health_recharge")
					break
		# (Clip and spare together: a reload puts what's left in the clip back.)
		if (slot == _prev_weapon and _prev_reserve >= 0 and reserve >= 0 and maxi(0, rounds) + reserve > _prev_reserve) or (_prev_grenades >= 0 and grenades > _prev_grenades):
			for node: Node3D in get_tree().get_nodes_in_group(Bf2Map.POWERUPS):
				if node.visible and str((node.get_meta("powerup") as Dictionary).get("kind", "")) == "ammo" \
						and node.global_position.distance_squared_to(own_pos) <= 25.0:
					_audio.play_2d("com_item_gonkrecharge")
					break
	_prev_reloading = reloading and alive
	_prev_overheated = overheated and alive
	_prev_weapon = slot if alive else -1
	_prev_health = health if alive else -1.0
	_prev_reserve = (maxi(0, rounds) + reserve if reserve >= 0 else -1) if alive else -1
	_prev_grenades = grenades if alive else -1

	var cur_pickups := {}
	for p: Dictionary in _client.get_pickups():
		cur_pickups[int(p["id"])] = {"kind": str(p["kind"]), "position": p["position"]}
	if alive:
		var own_pos: Vector3 = own["position"]
		for pid: int in _prev_pickups:
			if not cur_pickups.has(pid):
				var old: Dictionary = _prev_pickups[pid]
				if (old["position"] as Vector3).distance_squared_to(own_pos) <= 6.25:
					_audio.play_2d("com_weap_ammo_pickup" if str(old["kind"]) == "ammo" else "com_weap_powerup_pickup")
	_prev_pickups = cur_pickups


func _is_vehicle(id: int) -> bool:
	for v: Dictionary in ClientLists.of(_client, &"get_vehicles"):
		if int(v.get("id", 0)) == id:
			return true
	return false


func _update_events() -> void:
	var me: int = _client.get_entity_id()
	var own_team := int(_client.get_presented().get("team", -1)) if _client.is_spawned() else -1
	for event: Dictionary in _client.take_events():
		var mine := int(event["attacker"]) == me
		if event["kind"] == "hit":
			if _hub_ui != null:
				_hub_ui.record_target_event(event)
			# A blow we gave or took: a fight's music (out in the world; a match has its own).
			# Not one nobody dealt (a fall's, fall_damage.h; a damage region's).
			if _music != null and (mine or int(event["victim"]) == me) and int(event["victim"]) != int(event["attacker"]) \
					and int(event["attacker"]) != 0:
				_music.note_combat()
			var vid := int(event["victim"])
			var victim := _soldier_of(vid)
			if victim != null:
				victim.flinch()
			# A melee hit landing (anyone's: yours, a creature's, a bandit's):
			# Galaxies' sound of that weapon striking flesh (a droid: metal), or
			# a lightsaber's.
			var striker := _soldier_of(int(event["attacker"]))
			if striker != null and victim != null and striker.has_saber() and _audio != null \
					and striker.model.global_position.distance_to(victim.model.global_position) < SABER_REACH:
				_audio.play_3d(SABER_HIT, victim.model.global_position + Vector3.UP, _camera.global_position)
			var thud := "" if striker != null and striker.has_saber() else _melee_hit_sound(int(event["attacker"]), vid)
			if thud != "" and _audio != null:
				var at: Vector3 = _camera.global_position
				if victim != null:
					at = victim.model.global_position + Vector3.UP
				_audio.play_file_3d(thud, at, _camera.global_position)
			if _audio != null and _elapsed - float(_hurt_vo_cd.get(vid, -10.0)) >= 1.0:
				# A battle's soldier's grunt, or our own fall out in the world (or
				# a damage region's hurt): Battlefront II's, by the body
				# (BodyVoices: a woman's, a droid's, a Wookiee's; a creature's
				# none. Admin report 361: everyone gave the same man's).
				var vside := _battle_ui.side_code(_entity_team(vid))
				if vside != "" and victim != null:
					_hurt_vo_cd[vid] = _elapsed
					var grunt := BodyVoices.wound(_body_voice(vid), vside)
					if grunt != "":
						_audio.play_3d(grunt, victim.model.global_position, _camera.global_position)
				elif vside == "" and vid == me and int(event["attacker"]) == 0:
					_hurt_vo_cd[vid] = _elapsed
					var grunt := BodyVoices.wound(_body_voice(vid))
					if grunt != "":
						_audio.play_2d(grunt)
		if event["kind"] == "deflected":
			# A lightsaber sent a bolt back: a spark off the blade, and its sound.
			var deflector := _soldier_of(int(event["attacker"]))
			if deflector != null:
				var spark := deflector.muzzle()
				_effects.spawn_impact(spark, Vector3.UP, false, "")
				if _audio != null:
					_audio.play_3d(SABER_DEFLECT, spark, _camera.global_position)
		if event["kind"] == "force":
			_force_event(event)
		if event["kind"] == "shielded" and mine:
			_battle_ui.note_shielded()
		if event["kind"] == "perk" and mine:
			_battle_ui.note_perk_fired(int(event["victim"]))  # (docs/PERKS.md: the HUD flashes its name)
		if event["kind"] == "hit" and mine:
			_hits += 1
			_battle_ui.note_hit()
			# Auto Target: the first enemy ship hit, locked when none is (the
			# server keeps it to a starfighter's pilot, a craft in the air).
			if _settings.auto_target and int(_client.get_player_status().get("target", 0)) == 0 \
					and _is_vehicle(int(event["victim"])):
				_client.send_target_request("lock", int(event["victim"]))
		elif event["kind"] == "kill":
			var vid := int(event["victim"])
			_kills += 1 if mine and vid != me else 0
			_deaths += 1 if vid == me else 0
			if _audio != null:
				var victim := _soldier_of(vid)
				var vside := _battle_ui.side_code(_entity_team(vid))
				if victim != null and vside != "":
					var dsnd := BodyVoices.death(_body_voice(vid), vside)
					if dsnd != "":
						_audio.play_3d(dsnd, victim.model.global_position, _camera.global_position)
			if int(event["attacker"]) == 0:
				_battle_ui.add_feed_line("%s died" % _who(event["victim"]))
			else:
				_battle_ui.add_feed_line("%s eliminated %s" % [_who(event["attacker"]), _who(event["victim"])])
		elif event["kind"] in ["captured", "neutralized"]:
			_battle_ui.handle_capture_event(event, own_team)
		elif str(event["kind"]).begins_with("flag_"):
			_battle_ui.handle_flag_event(event, own_team, _who)
		_battle_ui.push_hud_message(event, _client)


# The melee hit sound (a Galaxies sample's res:// path) for a hit by
# `attacker` on `victim`, or "" when it isn't a melee hit or it's a
# lightsaber's: its weapon's hit as Galaxies has it (game/audio/
# melee_sounds.gd; a creature's bite and claws a heavy punch's), on metal
# when it strikes a droid (the Separatists' soldiers).
func _melee_hit_sound(attacker: int, victim: int) -> String:
	if attacker == 0:
		return ""
	var kind := ""
	if attacker == _client.get_entity_id():
		var own: Dictionary = _client.get_presented()
		var weapon := _held_weapon(own)
		if str(weapon.get("projectile", "")) != "melee" or str(own.get("saber", "")) != "":
			return ""
		kind = MeleeSounds.kind_of(str(weapon.get("held_model", "")), str(weapon.get("anim_set", "")))
	else:
		for remote: Dictionary in ClientLists.of(_client, &"get_remotes"):
			if int(remote["id"]) != attacker:
				continue
			if int(remote.get("actor_kind", 0)) == 2:
				kind = "creature"
			elif str(remote.get("anim_set", "")).begins_with("melee") and str(remote.get("saber", "")) == "":
				kind = MeleeSounds.kind_of(str(remote.get("weapon_model", "")), str(remote.get("anim_set", "")))
			break
		if kind == "":
			return ""
	# On metal: a droid's body (one we can't tell, as before: a CIS soldier's).
	var voice := _body_voice(victim)
	return MeleeSounds.hit_path(kind, voice == "droid" if voice != "" else _battle_ui.side_code(_entity_team(victim)) == "cis")


# The voice (BodyVoices) of entity `id`'s body as we draw it: a soldier's or
# our own by its model file and gender, a person by its look; "" a creature,
# a den or one not drawn.
func _body_voice(id: int) -> String:
	var character: Dictionary = _own if id == _client.get_entity_id() else _remotes.get(id, {})
	var model: Variant = character.get("model")
	if model == null or not is_instance_valid(model):
		return ""
	if bool(character.get("person", false)):
		return BodyVoices.voice_of(str(character.get("look_name", ""))) \
				if int(character.get("actor_kind", 0)) in [1, 3] else ""
	return BodyVoices.voice_of(str((model as Node).get_meta(&"swbfo_gltf", "")), str(character.get("gender", "male")))


# A Force power (an event's): its sound from its user as it's used; its
# effect on whom it touched.
func _force_event(event: Dictionary) -> void:
	var power := int(event.get("power", -1))
	var victim := int(event["victim"])
	if victim == 0:
		var user := _soldier_of(int(event["attacker"]))
		if user != null and _audio != null and FORCE_SOUNDS.has(power):
			_audio.play_3d(FORCE_SOUNDS[power], user.model.global_position + Vector3.UP * 1.4, _camera.global_position)
		return
	var touched := _soldier_of(victim)
	var at: Vector3 = touched.model.global_position + Vector3.UP if touched != null else Vector3.INF
	if at == Vector3.INF:
		var feet: Variant = _entity_positions().get(victim)
		if not feet is Vector3:
			return
		at = (feet as Vector3) + Vector3.UP
	if power == 3:  # lightning: a bolt each strike (0.25 s); the burst and crackle less often
		if _force_arcs != null:
			_force_arcs.strike(int(event["attacker"]), victim)
		var now := Time.get_ticks_msec() / 1000.0
		if now - float(_lightning_heard.get(victim, -1.0)) < 0.7:
			return
		_lightning_heard[victim] = now
		if _audio != null:
			_audio.play_3d("force_lightning_impact", at, _camera.global_position)
	if FORCE_EFFECTS.has(power):
		_effects.spawn_burst(FORCE_EFFECTS[power], at, Vector3.UP)


func _soldier_of(id: int) -> Soldier:
	if id == _client.get_entity_id():
		return _own.get("soldier")
	if _remotes.has(id):
		return _remotes[id].get("soldier")
	return null


func _who(id: int) -> String:
	if id == _client.get_entity_id():
		var own_name := str(_client.get_presented().get("name", ""))
		return own_name if own_name != "" else "you"
	if _remotes.has(id):
		var rname := str(_remotes[id].get("name", ""))
		if rname != "":
			return rname
	for remote: Dictionary in ClientLists.of(_client, &"get_remotes"):
		if int(remote["id"]) == id:
			var rname := str(remote.get("name", ""))
			if rname != "":
				return rname
	return "player %d" % id


func _update_bolts(delta: float) -> void:
	var own_soldier := _soldier_of(_client.get_entity_id())
	for shot: Dictionary in _client.take_shots():
		var origin: Vector3 = shot["origin"]
		var offset := Vector3.ZERO
		# Riding, the vehicle's guns fire (from where the shot says): not the
		# soldier's, hidden in its seat.
		var riding := bool(shot.get("riding", false))
		if own_soldier != null and not riding:
			if str(shot.get("projectile", "")) == "grenade" or int(shot["weapon"]) >= 2:
				own_soldier.throw(str(shot.get("archetype", "")), str(shot.get("held_model", "")))
			else:
				own_soldier.fire()
				_kick(int(shot["weapon"]))
			offset = own_soldier.bolt_point() - origin
		if not bool(shot.get("drawn", true)):
			continue  # a missile or grenade: drawn (and heard) from the server's snapshots
		var shot_volume := _shot_volume(shot)  # (a spectator's: quiet, bug report 56)
		if str(shot.get("projectile", "")) == "melee":
			if _audio != null:
				_own_swing_sound(shot, own_soldier, shot_volume)
			continue
		var dirs: Array = shot["directions"]
		# Riding, each from its gun's barrel on the model, by turns (bug report
		# 265: the ARC-170's wing cannons, not its nose; the shot's turn, as the
		# server counts it, a pellet each), drawn onto the server's path.
		var barrels: Array = []
		if riding:
			for i in dirs.size():
				barrels.append(_vehicles.muzzle_point(_client.get_entity_id(), int(shot["weapon"]),
						(int(shot.get("muzzle", 0)) + i) % MUZZLE_CYCLE))
		if not dirs.is_empty():
			# The flash at the gun as drawn (owner report 344): riding, its
			# barrel, else the nearest of its gun's fire points (not its eye);
			# on foot, our weapon's muzzle (Soldier.flash_point: a wrist gun's
			# at the wrist), moving with it.
			var flash: Variant = barrels[0] if not barrels.is_empty() else null
			var anchor: Node3D = null
			if riding:
				if flash == null:
					flash = _vehicles.fire_point(origin, dirs[0], 6.0, int(shot.get("muzzle", 0)), int(shot["weapon"]))
				anchor = _vehicles.ridden_node(_client.get_entity_id())
			elif own_soldier != null:
				flash = own_soldier.flash_point()
				anchor = own_soldier.flash_node()
			_effects.spawn_muzzle_flash(flash if flash != null else origin + offset, dirs[0], shot, anchor)
			if _audio != null:
				_audio.play_2d(str(shot.get("fire_sound", "")),
						shot_volume * (OWN_VEHICLE_FIRE_VOLUME if riding else 1.0))
		var beam := float(shot.get("beam_time", 0.0)) > 0.0
		for i in dirs.size():
			var direction: Vector3 = dirs[i]
			var barrel: Variant = barrels[i] if i < barrels.size() else null
			if beam:
				# (From its barrel where the gun has one: the vehicle's eye is in its body.)
				if barrel == null and riding:
					barrel = _vehicles.fire_point(origin, direction)
				_draw_beam(origin, direction, shot, barrel if barrel != null else origin + offset, true)
				continue
			var node := _effects.make_projectile(shot)
			var velocity: Vector3 = direction * float(shot.get("bolt_speed", 300.0))
			var bolt := {"node": node, "position": origin, "velocity": velocity, "life": float(shot.get("bolt_life", 0.8)),
					"gravity": float(shot.get("bolt_gravity", 1.0)),
					"origin": origin, "offset": offset}
			if barrel != null:
				bolt["offset"] = (barrel as Vector3) - origin
				bolt["blend"] = _converge(origin, velocity, float(shot.get("beam_reach", CONVERGE_REACH)),
						_client.get_entity_id(), true)
			_place_drawn_bolt(node, bolt, delta)
			_own_bolts.append(bolt)
	for i in range(_own_bolts.size() - 1, -1, -1):
		var bolt: Dictionary = _own_bolts[i]
		bolt["life"] = float(bolt["life"]) - delta
		bolt["velocity"] = bolt["velocity"] + Vector3.DOWN * 9.8 * float(bolt.get("gravity", 1.0)) * delta
		var node: Node3D = bolt["node"]
		var prev_pos: Vector3 = bolt["position"]
		var next_pos: Vector3 = prev_pos + (bolt["velocity"] as Vector3) * delta
		if float(bolt["life"]) <= 0 or _client.raycast(prev_pos, next_pos) >= 0.0 \
				or _drawn_target_hit(prev_pos, next_pos) >= 0.0:
			node.queue_free()
			_own_bolts.remove_at(i)
			continue
		bolt["position"] = next_pos
		_place_drawn_bolt(node, bolt, delta)

	for impact: Dictionary in _client.take_impacts():
		if impact.has("spit"):
			if _npc_specials != null:
				_npc_specials.spit_landed(impact, _camera.global_position, _audio)
			continue
		# On a vehicle (admin report 357): on it as it's drawn, riding on it,
		# with the sound the shot strikes it with (a starfighter's, its pilot's
		# own too: they went off 20 m and more behind it, silent).
		var struck := _vehicles.struck(impact)
		var at: Vector3 = struck["position"]
		_effects.spawn_impact(at, impact["normal"], bool(impact["hit_character"]),
				str(impact.get("effect", "")), bool(impact.get("ghost", false)), struck["node"])
		if _audio != null and (not bool(impact["hit_character"]) or impact.has("vehicle")):
			_audio.play_3d(str(impact.get("sound", "imp_weap_ord_exp")), at, _camera.global_position,
					_shot_volume(impact))
	for explosion: Dictionary in _client.take_explosions():
		var struck := _vehicles.struck(explosion)
		var at: Vector3 = struck["position"]
		_effects.spawn_explosion(at, explosion.get("normal", Vector3.UP),
				float(explosion["radius"]), str(explosion.get("effect", "")),
				explosion.get("light_color", Color(1.0, 0.7, 0.3)), float(explosion.get("light_radius", 7.0)),
				struck["node"] == null, bool(explosion.get("ghost", false)), struck["node"])
		if _audio != null:
			_audio.play_3d(str(explosion.get("sound", "com_weap_thermaldetonator_exp")),
					at, _camera.global_position, _shot_volume(explosion))
		if float(explosion.get("shake", 0.0)) > 0.0:
			add_shake(at, float(explosion["shake"]), float(explosion.get("shake_length", 1.0)),
					float(explosion.get("shake_radius", 0.0)))
		_explosions_seen += 1
	_effects.update(delta)

	var seen := {}
	var spits: Array = []
	var sabers: Array = []
	for bolt: Dictionary in _client.get_bolts():
		if bolt.has("spit"):
			spits.append(bolt)  # (a creature's: npc_specials.gd's)
			continue
		if str(bolt.get("kind", "")) == "saber":
			sabers.append(bolt)  # (thrown: thrown_sabers.gd's)
			continue
		var id := int(bolt["id"])
		seen[id] = true
		if float(bolt.get("beam_time", 0.0)) > 0.0:
			if not _remote_beams.has(id):
				_remote_beams[id] = true
				_remote_beam(bolt)
			continue
		if not _remote_bolts.has(id):
			var start := _bolt_start(bolt)
			var node := _effects.make_projectile(bolt)
			var trail_name := str(bolt.get("trail_effect", ""))
			var trail := _effects.attach_trail(node, trail_name) if trail_name != "" else null
			_remote_bolts[id] = {"node": node, "trail": trail, "origin": start["origin"], "offset": start["offset"],
					"blend": float(start.get("blend", 0.0)),
					"prev_vel": bolt["velocity"], "bounce_cd": 0.0, "owner": int(bolt["owner"])}
		var entry: Dictionary = _remote_bolts[id]
		entry["bounce_cd"] = maxf(0.0, float(entry["bounce_cd"]) - delta)
		if _audio != null and str(bolt.get("kind", "")) == "grenade":
			var prev_v: Vector3 = entry["prev_vel"]
			var cur_v: Vector3 = bolt["velocity"]
			var bounced := (prev_v.y < -1.5 and cur_v.y > 0.5) \
					or (prev_v.length() > 3.0 and cur_v.length() > 0.5 and prev_v.normalized().dot(cur_v.normalized()) < 0.3)
			if bounced and float(entry["bounce_cd"]) <= 0.0:
				var bsnd := str(bolt.get("bounce_sound", ""))
				_audio.play_3d(bsnd if bsnd != "" else "com_weap_inf_grenade_bounce",
						bolt["position"], _camera.global_position, _shot_volume(bolt))
				entry["bounce_cd"] = 0.12
		entry["prev_vel"] = bolt["velocity"]
		_place_drawn_bolt(entry["node"], {"position": bolt["position"], "velocity": bolt["velocity"],
				"origin": entry["origin"], "offset": entry["offset"], "blend": entry.get("blend", 0.0)}, delta)
	if _npc_specials != null:
		_npc_specials.update_spits(spits, _camera.global_position, _audio, delta)
	if _thrown_sabers != null:
		_thrown_sabers.update(sabers, _soldier_of, _audio, delta)
	for id: int in _remote_beams.keys():
		if not seen.has(id):
			_remote_beams.erase(id)
	for id: int in _remote_bolts.keys():
		if not seen.has(id):
			var entry: Dictionary = _remote_bolts[id]
			if entry["trail"] != null:
				_effects.detach_trail(entry["trail"])
			var node: Node3D = entry["node"]
			if is_instance_valid(node):
				node.queue_free()
			_remote_bolts.erase(id)


func _bolt_start(bolt: Dictionary) -> Dictionary:
	if bool(bolt.get("trap", false)):
		return _trap_shot(bolt)
	var owner_id := int(bolt["owner"])
	var soldier := _soldier_of(owner_id)
	var ghost := bool(bolt.get("ghost", false))  # a city battle's spectator's (bug report 56)
	var volume := _shot_volume(bolt)
	# (One a lightsaber sent back starts where it is, its shooter not firing.)
	if soldier == null or not soldier.model.visible or bool(bolt.get("deflected", false)):
		# (A hidden shooter, a vehicle's gun or missile: its sound still.)
		if _audio != null and str(bolt.get("fire_sound", "")) != "" and not bool(bolt.get("deflected", false)):
			if owner_id == _client.get_entity_id():
				_audio.play_2d(str(bolt["fire_sound"]), volume * OWN_VEHICLE_FIRE_VOLUME)
			else:
				_audio.play_3d(str(bolt["fire_sound"]), bolt["position"], _camera.global_position, volume)
		# A vehicle's gun's: drawn leaving its barrel (bug report 31: a
		# capital ship's turret's came out of its middle). (A spectator's,
		# unseen by a fighter, rides in none.)
		# Bug report 265: the one its shot's turn names among its gun's fire
		# points (the server's count, so every player sees the same), else
		# the barrel nearest its path.
		var barrel: Variant = null
		if not bool(bolt.get("deflected", false)) and str(bolt.get("kind", "")) != "grenade" and not ghost:
			var shot_turn := int(bolt.get("muzzle", 0))
			barrel = _vehicles.muzzle_point(owner_id, int(bolt.get("weapon", 0)), shot_turn)
			if barrel == null:
				barrel = _vehicles.fire_point(bolt["position"], bolt["velocity"], 6.0, shot_turn, int(bolt.get("weapon", 0)))
		if barrel == null and soldier == null and not bool(bolt.get("deflected", false)) and not ghost \
				and str(bolt.get("kind", "")) != "grenade":
			# (Someone drawn without a soldier, rigged otherwise: from its hand.)
			var hand: Variant = _hand_of(owner_id)
			if hand != null:
				_effects.spawn_muzzle_flash(hand, bolt["velocity"], bolt)
		if barrel != null:
			_effects.spawn_muzzle_flash(barrel, bolt["velocity"], bolt, _vehicles.ridden_node(owner_id))
			var start := {"origin": bolt["position"], "offset": (barrel as Vector3) - (bolt["position"] as Vector3)}
			# A laser, drawn onto its path where that hits (a missile, slower,
			# within MUZZLE_BLEND; a beam's drawn whole from the barrel).
			if str(bolt.get("kind", "")) == "bolt" and float(bolt.get("beam_time", 0.0)) <= 0.0:
				start["blend"] = _converge(bolt["position"], bolt["velocity"],
						float(bolt.get("beam_reach", CONVERGE_REACH)), owner_id, false)
			return start
		return {"origin": bolt["position"], "offset": Vector3.ZERO}
	if not ghost and not (_remotes.has(owner_id) and bool(_remotes[owner_id].get("quiet", false))):
		_battle_ui.note_fired(owner_id)  # (on enemies' radar; not a quiet shooter: Low Profile; no spectator)
	if owner_id != _client.get_entity_id():
		if bolt["kind"] == "grenade" or int(bolt["weapon"]) >= 2:
			soldier.throw(str(bolt.get("archetype", "")), str(bolt.get("held_model", "")))
		else:
			soldier.fire()
	if _audio != null:
		var fsnd := str(bolt.get("fire_sound", ""))
		if fsnd != "":
			if owner_id == _client.get_entity_id():
				_audio.play_2d(fsnd, volume)
			else:
				_audio.play_3d(fsnd, soldier.muzzle(), _camera.global_position, volume)
	# (From where the server fired it, our own too: shot_eye_height, its
	# shooter's body's eyes, standing or crouched as it's drawn. The muzzle's
	# offset fades into its path. An NPC's "body" is its drawn box: a
	# human's eyes.)
	var own_shot: bool = owner_id == _client.get_entity_id()
	var crouched: bool = bool(_client.get_presented().get("crouched", false)) if own_shot else soldier.crouched
	var shooter: Dictionary = _own if own_shot else _remotes.get(owner_id, {})
	var shooter_body: Variant = shooter.get("body", {})
	var origin := soldier.model.global_position + Vector3.UP * shot_eye_height(crouched,
			shooter_body if shooter_body is Dictionary else {})
	# (Drawn from the flash: a wrist gun's wrist, a launcher's front end:
	# Soldier.bolt_point. Only where it's drawn from: its path is the server's.)
	var muzzle := soldier.bolt_point()
	if bolt["kind"] != "grenade":
		# (Riding in the open, a speeder bike's or an open turret's, its gun's
		# barrel flashes and its shot leaves it, not the rider's hands, as a
		# hidden rider's does above.)
		var barrel: Variant = _vehicles.muzzle_point(owner_id, int(bolt.get("weapon", 0)), int(bolt.get("muzzle", 0)))
		if barrel != null:
			_effects.spawn_muzzle_flash(barrel, bolt["velocity"], bolt, _vehicles.ridden_node(owner_id))
			var start := {"origin": bolt["position"], "offset": (barrel as Vector3) - (bolt["position"] as Vector3)}
			if str(bolt.get("kind", "")) == "bolt" and float(bolt.get("beam_time", 0.0)) <= 0.0:
				start["blend"] = _converge(bolt["position"], bolt["velocity"],
						float(bolt.get("beam_reach", CONVERGE_REACH)), owner_id, false)
			return start
		_effects.spawn_muzzle_flash(soldier.flash_point(), bolt["velocity"], bolt, soldier.flash_node())
	return {"origin": origin, "offset": muzzle - origin}


# The right hand (world space) of someone drawn without a soldier (its
# model rigged otherwise: a hub person without Battlefront's clips), or null.
func _hand_of(id: int) -> Variant:
	var remote: Dictionary = _remotes.get(id, {})
	var model: Variant = remote.get("model")
	if not is_instance_valid(model) or not (model as Node3D).is_visible_in_tree():
		return null
	if not remote.has("hand"):
		remote["hand"] = []
		for skeleton: Skeleton3D in (model as Node3D).find_children("*", "Skeleton3D", true, false):
			for bone_name: String in ["hold_r", "rWrist", "r_hand", "bone_r_hand"]:
				var bone := skeleton.find_bone(bone_name)
				if bone >= 0:
					remote["hand"] = [skeleton, bone]
					break
			if not (remote["hand"] as Array).is_empty():
				break
	var hand: Array = remote["hand"]
	if hand.is_empty() or not is_instance_valid(hand[0]):
		return null
	var skel := hand[0] as Skeleton3D
	return skel.global_transform * skel.get_bone_global_pose(int(hand[1])).origin


# A beam (bug report 168: the spider droid's, the hover tanks' turret lasers,
# the beam turrets'), as Battlefront draws it: at once, from its gun to what
# it hits along `direction` from `origin` (where the server fires it) or as
# far as it reaches, held there for its beam_time, not a bolt that's gone in
# a frame. Ours (`own`) stops at what our bolts would hit as we see it.
func _draw_beam(origin: Vector3, direction: Vector3, look: Dictionary, from: Vector3, own: bool) -> void:
	var end := origin + direction * maxf(1.0, float(look.get("beam_reach", 150.0)))
	var t: float = _client.raycast(origin, end)
	if own:
		var hit := _drawn_target_hit(origin, end)
		if hit >= 0.0 and (t < 0.0 or hit < t):
			t = hit
	if t >= 0.0:
		end = origin + (end - origin) * t
	_effects.spawn_beam(from, end, look)


# Someone else's beam, the first time its bolt is seen (the server sends it
# where it leaves the gun, then it's gone in a few ticks): its sound and its
# line from the gun.
func _remote_beam(bolt: Dictionary) -> void:
	var velocity: Vector3 = bolt["velocity"]
	if velocity.length_squared() < 1e-6:
		return
	var start := _bolt_start(bolt)
	var origin: Vector3 = start["origin"]
	_draw_beam(origin, velocity.normalized(), bolt, origin + (start["offset"] as Vector3), false)


# Your own melee swing's sound: a lightsaber's its shot's (its combo's states
# sound its swings, soldier.gd); any other weapon's Galaxies' swing of it
# (bug report 70), here unless its combo swings it (soldier.gd sounds each of
# its states the same way).
func _own_swing_sound(shot: Dictionary, own_soldier: Soldier, volume: float) -> void:
	var own: Dictionary = _client.get_presented()
	if str(own.get("saber", "")) != "":
		_audio.play_2d(str(shot.get("fire_sound", "")), volume)
	elif own_soldier == null or not own_soldier.swings_by_combo():
		var kind := MeleeSounds.kind_of(str(shot.get("held_model", "")), str(own.get("anim_set", "")))
		var path := MeleeSounds.swing_path(kind)
		if path != "":
			_audio.play_file_2d(path, linear_to_db(volume))


# A placed trap's shot: from the trap (its muzzle), which turns to face
# whom it fires at; its owner doesn't move.
func _trap_shot(bolt: Dictionary) -> Dictionary:
	var at: Vector3 = bolt["position"]
	var velocity: Vector3 = bolt["velocity"]
	var nearest: Node3D = null
	var best := 1.2
	for entry: Dictionary in _remote_bolts.values():
		var node: Node3D = entry["node"]
		if int(entry.get("owner", -1)) != int(bolt["owner"]) or not is_instance_valid(node) \
				or str(node.get_meta("kind", "")) != "grenade":
			continue
		var d := Vector2(node.position.x - at.x, node.position.z - at.z).length()  # (a turret's muzzle floats)
		if d < best:
			best = d
			nearest = node
	if nearest != null and Vector2(velocity.x, velocity.z).length() > 0.01:
		nearest.set_meta("yaw", atan2(velocity.x, velocity.z))  # its model faces +Z
	_effects.spawn_muzzle_flash(at, velocity, bolt)
	if _audio != null and str(bolt.get("fire_sound", "")) != "":
		_audio.play_3d(str(bolt["fire_sound"]), at, _camera.global_position, _shot_volume(bolt))
	return {"origin": at, "offset": Vector3.ZERO}


# How loud a shot, its hit or its blast is heard: a city battle's
# spectator's (its "ghost") quietly (bug report 56).
static func _shot_volume(look: Dictionary) -> float:
	return GHOST_VOLUME if bool(look.get("ghost", false)) else 1.0


# A drawn bolt where it is (`position`, on the server's path from `origin`),
# shifted by its muzzle's `offset` from there, less as it goes: gone by
# MUZZLE_BLEND m, or, a vehicle gun's from its barrel (bug report 265), by
# its `blend` m (_converge), pointed along its way onto the path meanwhile.
func _place_drawn_bolt(node: Node3D, bolt: Dictionary, delta: float) -> void:
	var position: Vector3 = bolt["position"]
	var travelled := position.distance_to(bolt["origin"])
	var blend := float(bolt.get("blend", 0.0))
	var bent := blend > 0.0
	if not bent:
		blend = MUZZLE_BLEND
	var offset: Vector3 = bolt["offset"]
	if str(node.get_meta("kind", "")) == "grenade":
		# Thrown: back on the server's path soon, and lying just where it says
		# (a muzzle's offset, down by the gun, sank them: bug report 339).
		blend = GRENADE_BLEND
		if (bolt["velocity"] as Vector3).length_squared() <= Bf2Effects.REST_SPEED2:
			offset = Vector3.ZERO
	var left := maxf(0.0, 1.0 - travelled / blend)
	var velocity: Vector3 = bolt["velocity"]
	if bent and left > 0.0:
		velocity -= offset * (velocity.length() / blend)
	_effects.place_projectile(node, position + offset * left, velocity, delta)


# How far along a vehicle gun's bolt's path (from `origin`, going `velocity`:
# the server's, from the vehicle's eye) its drawn bolt, leaving the barrel,
# meets it (bug report 265): where the path first hits the world or, as
# drawn, a vehicle (not the one `shooter` rides) or, ours (`own`), a foe's
# body; else the gun's reach (`reach` m), CONVERGE_REACH at most. Where it
# lands and what it hits are the server's, as before; only its way there
# starts at the barrel.
func _converge(origin: Vector3, velocity: Vector3, reach: float, shooter: int, own: bool) -> float:
	var most := clampf(minf(reach, CONVERGE_REACH), 1.0, CONVERGE_REACH)
	var speed := velocity.length()
	if speed < 0.001:
		return most
	var end := origin + velocity * (most / speed)
	var t: float = _client.raycast(origin, end)
	var hit: float
	if own:
		hit = _drawn_target_hit(origin, end)
	else:  # (a groupmate's: our group's vehicles let it by too)
		var group := _group_entities()
		hit = _vehicles.segment_hit(origin, end, shooter, -1, false, group if group.has(shooter) else [])
	if hit >= 0.0 and (t < 0.0 or hit < t):
		t = hit
	return maxf(1.0, most * t) if t >= 0.0 else most


func _add_building(path: String, galaxies_position: Vector3, yaw_degrees: float) -> bool:
	var building := SwgBuilding.load_lit(path)
	if building == null:
		printerr("cannot load ", path, " and its .json sidecar")
		return false
	building.position = Vector3(-galaxies_position.x, galaxies_position.y, galaxies_position.z)
	building.rotation.y = deg_to_rad(-yaw_degrees)
	_world.add_child(building)
	SwgCity.add_footprint(_world, building)
	SwgBuilding.add_camera_collision(building)
	return true


# The drawn terrain's height at game (x, z), NAN with none drawn (a
# Battlefront map's, or between worlds): what Vehicles tilts speeders to.
func _terrain_height(x: float, z: float) -> float:
	return float(_terrain_streamer.get_terrain().height_at(x, z)) if _terrain_streamer != null else NAN


func _add_terrain(bake: String, meta: Dictionary, use_terrain3d: bool) -> void:
	# (A void, Galaxies' dungeon1 where the Corvettes are: no ground drawn.)
	if meta.get("hidden", false) or meta.get("void", false):
		return
	if use_terrain3d and Terrain3DBake.available():
		var terrain: Node3D = Terrain3DBake.create(_world, bake, meta)
		terrain.collision_mode = 0
		return
	if use_terrain3d:
		printerr("Terrain3D isn't installed (tools/install_terrain3d.ps1); using a mesh")
	if not Bf2Map.is_bf2(meta) and ClassDB.class_exists("SwbfoTerrain"):
		var streamer := SwgTerrainStreamer.new()
		streamer.name = "SwgTerrainStreamer"
		if streamer.setup(bake, meta):
			var sp := _resolve_spawn(meta)
			var focus := Vector3(-sp.x, 0.0, sp.y)
			streamer.warm_around(focus)
			_world.add_child(streamer)
			_terrain_streamer = streamer
			# Galaxies' ground cover (trees, bushes, grass), where exported;
			# with Ground Cover off, the trees and rocks that stop you only.
			var flora := SwgFlora.new()
			flora.name = "SwgFlora"
			flora.trees_only = _settings != null and not _settings.ground_cover
			if flora.setup(bake, streamer.get_terrain()):
				_world.add_child(flora)
				_flora = flora
			else:
				flora.free()
			return
	var heights := FileAccess.get_file_as_bytes(bake + ".r32").to_float32_array()
	var mesh := MeshInstance3D.new()
	mesh.mesh = TerrainTool.build_mesh(heights, meta["samples"], meta["spacing"],
			Vector2(meta["origin_x"], meta["origin_z"]), 1)
	if Bf2Map.is_bf2(meta):
		mesh.material_override = Bf2Map.build_terrain_material(bake, meta)
	else:
		mesh.material_override = TerrainTool.build_material(bake, meta)
	_world.add_child(mesh)


# The doors near enough to open for someone we could see (us at `at`), and the
# buildings whose rooms the camera could be in: the only ones each frame looks
# at. A door left behind shuts; a building left behind is drawn whole again.
func _pick_near(at: Vector3) -> void:
	var doors: Array[Node3D] = []
	var reach := DOOR_REACH * DOOR_REACH
	for i in _door_spots.size():
		if _door_spots[i].distance_squared_to(at) <= reach and is_instance_valid(_doors[i]):
			doors.append(_doors[i])
	for door in _near_doors:
		if is_instance_valid(door) and not doors.has(door):
			SwgCity.shut_door(door)
	_near_doors = doors
	var eye := _camera.global_position if _camera != null else at
	var rooms: Array[Node3D] = []
	for i in _room_spots.size():
		var far := _room_reaches[i] + ROOMS_MARGIN
		if _room_spots[i].distance_squared_to(eye) <= far * far and is_instance_valid(_buildings_with_rooms[i]):
			rooms.append(_buildings_with_rooms[i])
	var left: Array[Node3D] = []
	for building in _near_rooms:
		if is_instance_valid(building) and not rooms.has(building):
			left.append(building)
	if not left.is_empty():
		SwgBuilding.update_exteriors(left, Vector3(1e12, 1e12, 1e12))  # (from nowhere near: outside)
	_near_rooms = rooms
	# Caves farther off: their mouths' rooms drawn only from in front of them.
	var far_caves: Array[Node3D] = []
	for building in _buildings_with_rooms:
		if is_instance_valid(building) and building.has_meta(SwgBuilding.CAVE) and not rooms.has(building):
			far_caves.append(building)
	if not far_caves.is_empty():
		SwgBuilding.update_far_caves(far_caves, eye)


# Who's drawn that could stand in a room: us and everyone near (RoomLights).
func _room_models() -> Array[Node3D]:
	var out: Array[Node3D] = []
	var characters: Array = _remotes.values()
	characters.append(_own)
	for character: Dictionary in characters:
		var model: Variant = character.get("model")
		if is_instance_valid(model) and model is Node3D:
			out.append(model as Node3D)
	out.append_array(CantinaLife.lit(get_tree()))
	return out


# What's inside a capital ship (us, everyone near, vehicles and the ships'
# props) lit by its own light, not the planet's (ShipLights: bug report 224).
func _update_ship_lights() -> void:
	var interiors: Array[Dictionary] = _fleet.interiors()
	interiors.append_array(_city_fleet.interiors())
	var models := _room_models()
	if not interiors.is_empty():
		models.append_array(_vehicles.drawn())
	_ship_lights.update(interiors, models, _camera.global_position, _client.raycast)


# A planet's sky and haze where it isn't Tatooine's: hubs/<bake name>_look.ini
# ([look]: the sky shader's colors, zenith_color, mid_sky_color,
# horizon_color, ground_color, sun_a_color and sun_b_color, black for a
# planet with one sun; fog; sun: its light), each "r g b" (0..1); and haze,
# how thick its air is (1: Lighting.SWG_HAZE).
func _planet_look(planet: String) -> Dictionary:
	var look := {}
	var file := ConfigFile.new()
	if file.load("res://hubs/%s_look.ini" % planet) != OK:
		return look
	for key: String in file.get_section_keys("look") if file.has_section("look") else PackedStringArray():
		var rgb := str(file.get_value("look", key)).split(" ", false)
		if rgb.size() >= 3:
			look[key] = Color(float(rgb[0]), float(rgb[1]), float(rgb[2]))
		elif rgb.size() == 1:
			look[key] = float(rgb[0])
	return look


# The world's doors and rooms again, after player structures were placed or
# taken away (StructuresView): theirs open and light as the town's do.
func _gather_doors_and_rooms() -> void:
	_doors.clear()
	for door in SwgCity.doors_in(_world):
		if not door.is_queued_for_deletion():
			_doors.append(door)
	_buildings_with_rooms.clear()
	for building in SwgBuilding.with_rooms(_world):
		if not building.is_queued_for_deletion():
			_buildings_with_rooms.append(building)
	_door_spots = PackedVector3Array()
	for door in _doors:
		_door_spots.append(door.position)
	_room_spots = PackedVector3Array()
	_room_reaches = PackedFloat32Array()
	for building in _buildings_with_rooms:
		_room_spots.append(building.position)
		_room_reaches.append(float(building.get_meta(SwgBuilding.ROOMS_REACH, 1e9)))
	_near_wait = 0.0  # (picked again before they're next moved: the gone ones dropped)


func _build_world(bake: String) -> bool:
	var meta: Variant = JSON.parse_string(FileAccess.get_file_as_string(bake + ".json"))
	if meta == null:
		printerr("cannot load terrain ", bake)
		return false
	if _world != null:
		remove_child(_world)
		_world.queue_free()
	_baked_lights.clear()
	_sky_dome = null
	_terrain_streamer = null
	_lids_hidden = false
	_flora = null
	_structures.reset()
	_villagers.reset()
	_decor.reset()
	_decorate.cancel()
	_world = Node3D.new()
	_world.name = "World"
	add_child(_world)
	_world_bake = bake
	_map_meta = (meta as Dictionary).duplicate()
	_map_meta["dir"] = bake.get_base_dir()
	_map_meta["bake"] = bake
	_add_terrain(bake, meta as Dictionary, _terrain3d)
	if Bf2Map.is_bf2(meta as Dictionary):
		Bf2Map.add_objects(_world, bake)
	elif SwgCity.has_city(bake):
		SwgCity.add_objects(_world, bake, true)
	# A Battlefront map's own people only where it has them (an instance on
	# one, Echo Base's: docs/DUNGEONS.md, H6); a battle's keep the planet's.
	if not Bf2Map.is_bf2(meta as Dictionary) or DirAccess.dir_exists_absolute("res://" + bake + "_city/people"):
		_people_bake = bake
	_doors = SwgCity.doors_in(_world)
	if bake == _start_bake:
		for building: Array in _buildings:
			if not _add_building(building[0], building[1], building[2]):
				return false
	_buildings_with_rooms = SwgBuilding.with_rooms(_world)
	_door_spots = PackedVector3Array()
	for door in _doors:
		_door_spots.append(door.position)
	_room_spots = PackedVector3Array()
	_room_reaches = PackedFloat32Array()
	for building in _buildings_with_rooms:
		_room_spots.append(building.position)
		_room_reaches.append(float(building.get_meta(SwgBuilding.ROOMS_REACH, 1e9)))
	_near_doors = []
	_near_rooms = []
	_near_wait = 0.0
	_room_lights.clear()
	if _battle_ui != null:  # (the first world's are passed on when it's made)
		_battle_ui.set_structures(_world.get_meta(SwgCity.FOOTPRINTS, []))

	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.62, 0.72, 0.85)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.5, 0.5, 0.55)
	environment.fog_enabled = true
	environment.fog_light_color = Color(0.75, 0.72, 0.68)
	environment.fog_density = 0.0004
	environment.glow_enabled = true
	var we := WorldEnvironment.new()
	we.environment = environment
	_world.add_child(we)

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, -40, 0)
	sun.light_energy = 1.3
	sun.shadow_enabled = true
	_world.add_child(sun)
	if Bf2Map.is_bf2(meta as Dictionary):
		_sky_dome = Bf2Map.setup_environment(_world, bake, meta as Dictionary, environment, sun)
		Bf2Map.add_water(_world, bake, meta as Dictionary, sun)
		Bf2Map.add_fog_cloud(_world, bake, meta as Dictionary)
		Lighting.setup_bf2(environment, sun)
	elif bool((meta as Dictionary).get("void", false)):
		# A void (docs/DUNGEONS.md, D3: the Corvette's): deep space round the
		# ship, its stars and a far sun; no ground, haze, clock or weather.
		var sky_mat := ShaderMaterial.new()
		sky_mat.shader = TATOOINE_SKY
		sky_mat.set_shader_parameter("daylight", 0.0)
		sky_mat.set_shader_parameter("stars", 1.0)
		sky_mat.set_shader_parameter("ground_color", Color(0.004, 0.005, 0.01))
		sky_mat.set_shader_parameter("night_zenith", Color(0.003, 0.004, 0.01))
		sky_mat.set_shader_parameter("night_horizon", Color(0.008, 0.01, 0.02))
		sky_mat.set_shader_parameter("sun_b_color", Color(0, 0, 0))
		var sky := Sky.new()
		sky.sky_material = sky_mat
		environment.sky = sky
		environment.background_mode = Environment.BG_SKY
		environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
		environment.ambient_light_color = Color(0.32, 0.34, 0.4)
		environment.fog_enabled = false
		environment.fog_density = 0.0
		sun.rotation_degrees = Vector3(-30, -60, 0)
		sun.light_color = Color(0.95, 0.97, 1.0)
		sun.light_energy = 1.1
		Lighting.setup_menu(environment, sun)
	else:
		var sky_mat := ShaderMaterial.new()
		sky_mat.shader = TATOOINE_SKY
		var sky := Sky.new()
		sky.sky_material = sky_mat
		environment.sky = sky
		environment.background_mode = Environment.BG_SKY
		environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
		environment.ambient_light_sky_contribution = 0.75
		environment.fog_light_color = Color(0.86, 0.77, 0.63)
		sun.rotation_degrees = Vector3(-34, -42, 0)
		sun.light_color = Color(1.0, 0.95, 0.86)
		sun.light_energy = 1.45
		var look := _planet_look(bake.get_file())
		for key: String in look:
			if key.ends_with("_color"):
				sky_mat.set_shader_parameter(key, look[key])
		if look.has("fog"):
			environment.fog_light_color = look["fog"]
		if look.has("sun"):
			sun.light_color = look["sun"]
		# Its haze and, under two suns, the second one's light.
		Lighting.setup_swg(environment, sun, look, _world, bake.get_file(), sky_mat)
		# Its lakes, rivers and sea (Naboo's), if its terrain has any.
		# (Only where the server has it: over lower ground, not in a town's
		# rooms' holes, as the terrain's material has them.)
		SwgWater.add_water(_world, bake, sun, environment.fog_light_color, null,
				_terrain_streamer.get_material() if _terrain_streamer != null else null)
	# The planet's weather (Kamino's storm, Hoth's snow...): looks and sound only.
	_weather.setup(_world, Weather.planet_of(bake, Bf2Map.is_bf2(meta as Dictionary)), environment, sun, self,
			DisplayServer.get_name().to_lower().contains("headless"))
	return true


func _setup_scene() -> void:
	_camera = Camera3D.new()
	_camera.fov = 65
	_camera.near = 0.05
	_camera.far = 16000
	add_child(_camera)
	BakedLights.warm(_camera)

	_pickups = Pickups.new(self, HUD_DIR)
	_effects = Bf2Effects.new(self, EFFECTS_DIR)
	_effects.ground_ray = func(from: Vector3, to: Vector3) -> float: return _client.raycast(from, to)
	_audio = Bf2Audio.new(self, AUDIO_DIR)
	_audio.apply_volumes(_settings)
	Soldier.audio = _audio  # (its lightsaber's sounds)
	Soldier.effects = _effects  # (its jetpack's flame)
	UiSounds.setup(_audio)
	if _bot == "":
		_world_audio = WorldAudio.new(self)
		_music = MusicPlayer.of(get_tree()) as MusicPlayer

	var layer := CanvasLayer.new()
	add_child(layer)

	_battle_ui = BattleUI.new()
	if _world != null:
		_battle_ui.set_structures(_world.get_meta(SwgCity.FOOTPRINTS, []))
	add_child(_battle_ui)
	_battle_ui.setup(layer, self, _audio, HUD_DIR)
	_battle_ui.music = _music
	Bf2Art.apply_cursor(_battle_ui.art())
	_battle_ui.spawn_requested.connect(func(_l: int, _p: int) -> void: _request_spawn())
	_battle_ui.ship_picked.connect(func(slot: int) -> void: _client.summon_ship(slot))
	_battle_ui.ship_picker_toggled.connect(func(open: bool) -> void: _capture_mouse(not open))

	if _battle_ui.has_bf2_hud():
		_pause_menu = PauseMenu.new(_battle_ui.art())
		_pause_menu.settings = _settings
		_pause_menu.music = _music  # (its jukebox)
		_pause_menu.visible = false
		_pause_menu.resumed.connect(_resume)
		_pause_menu.leave_requested.connect(func() -> void: _finish(0, false, true))
		_pause_menu.quit_requested.connect(func() -> void: _finish(0, true))
		_pause_menu.bug_report_requested.connect(_report_bug)
		_pause_menu.player_report_requested.connect(_report_player)
		_pause_menu.return_requested.connect(func() -> void:
			# Leave Match: the match's server sends us back to the hub (a transfer).
			_client.service(10, "", 0, 0)
			_pause_menu.visible = false
			_resume())
		# Its own layer above every other (the blind overlay's 90 too): the
		# menu and an F9 bug report open in front of any panel or screen
		# (bug report 93), not behind whatever was added to `layer` later.
		var pause_layer := CanvasLayer.new()
		pause_layer.layer = PAUSE_LAYER
		add_child(pause_layer)
		pause_layer.add_child(_pause_menu)

	_hub_ui = HubUI.new()
	add_child(_hub_ui)
	_hub_ui.setup(layer, self, _battle_ui.art(), _settings)
	_hub_ui.panel_name = str(_config.get("name", ""))
	# A new character's welcome, once a character: only for play begun at the
	# main menu (not tests, tools or screenshots).
	if bool(_config.get("welcome", false)):
		_hub_ui.character_name = str(_config.get("name", ""))
	_hub_ui.set_audio(_audio)
	_hub_ui.model_top = func(id: int) -> float:
		return float((_remotes.get(id, {}) as Dictionary).get("top", 0.0))
	# An entity's drawn body, for what stands over its head (OverheadStack: bug report 232).
	OverheadStack.resolver = func(id: int) -> Variant:
		return (_remotes.get(id, {}) as Dictionary).get("model")
	_specialist_ui = SpecialistUIScript.new()
	add_child(_specialist_ui)
	_specialist_ui.setup(layer, self, _battle_ui.art(), _settings)
	_action_looks = ActionLooks.new(self)
	_force_arcs = ForceLightning.new(self)
	_thrown_sabers = ThrownSabers.new(self)
	# A dart leaves its user's muzzle (the pistol they drew: Soldier.throw).
	_action_looks.muzzle_of = func(entity: int) -> Variant:
		var soldier := _soldier_of(entity)
		return soldier.muzzle() if soldier != null and soldier.model.visible else null
	_vehicles.looks = _action_looks  # (Galaxies vehicles' client effects)
	_npc_specials = NpcSpecials.new(self, _action_looks)
	_chat_bubbles = ChatBubbles.new(_battle_ui.art())
	layer.add_child(_chat_bubbles)
	layer.move_child(_chat_bubbles, 0)  # (under the HUD and every screen: patrons talk beside the gaming tables)
	_group_hud = GroupHud.new(_battle_ui.art())
	_group_hud.settings = _settings
	_group_hud.visible = false
	layer.add_child(_group_hud)
	_city_hud = CityBattleHud.new(_battle_ui.art())
	_city_hud.visible = false
	layer.add_child(_city_hud)
	_city_posts = CityBattlePosts.new()
	_city_posts.hub_ui = _hub_ui
	add_child(_city_posts)
	_chat = ChatPanel.new(_battle_ui.art())
	layer.add_child(_chat)
	_chat.said.connect(func(line: String) -> void:
		if _client != null:
			# Placement's own (docs/HOUSING.md, Placement overhaul): /build and
			# /move start a ghost here; the server decides when it's placed.
			var lower := line.strip_edges().to_lower()
			if lower == "/build" or lower.begins_with("/build "):
				_begin_build(line.strip_edges().substr(6))
				return
			if lower == "/move":
				_move_nearest()
				return
			# The placement editor (docs/HUB_EDITOR.md): on and off.
			if lower == "/edit":
				if _hub_editor.active():
					_hub_editor.end()
					_hub_ui.show_local_notice("Placement editor closed.")
				elif _world != null and _battlefield.is_empty():
					_placement.cancel()
					_decorate.cancel()
					_hub_editor.begin(_world, _client)
					_capture_mouse(true)
				return
			# Whom the reticle's on: an emote typed without a name is done to them.
			_client.send_chat(line, _battle_ui.aimed_entity() if _battle_ui != null else 0))
	_chat.closed.connect(func() -> void:
		if _bot == "" and (_pause_menu == null or not _pause_menu.visible) \
				and (_hub_ui == null or not _hub_ui.is_terminal_open()) \
				and (_battle_ui == null or not _battle_ui.is_results_up()):
			_capture_mouse(true))
	_specialist_ui.screen_opened.connect(func() -> void: _capture_mouse(false))
	_specialist_ui.datapad_opened.connect(func() -> void: _hub_ui.screen_opened("datapad"))
	_hub_ui.bazaar_opener = func(c: Object, title: String) -> bool: return _specialist_ui.open_bazaar(c, title)
	_specialist_ui.waypoint_requested.connect(_hub_ui.set_waypoint)  # (H9)
	_specialist_ui.city_page_requested.connect(func(hall: int, city: String) -> void:
		_hub_ui.open_city_page(_client, hall, city)
		_capture_mouse(false))
	_specialist_ui.screen_closed.connect(func() -> void:
		if _bot == "" and (_pause_menu == null or not _pause_menu.visible):
			_capture_mouse(true))
	_hub_ui.queue_requested.connect(func(side: int, mode: String, battlefield: String) -> void:
		_client.queue(side, mode if mode != "" else "conquest", battlefield))
	_hub_ui.item_bought.connect(func(def_id: String, use_fp: bool) -> void: _client.buy_item(def_id, use_fp))
	_hub_ui.loadout_saved.connect(func(slot: int, lo: Dictionary) -> void: _client.save_loadout(slot, lo))
	_hub_ui.ship_loadout_saved.connect(func(lo: Dictionary) -> void: _client.save_ship_loadout(lo))
	_hub_ui.loadout_copied.connect(func(from_slot: int, to_slot: int) -> void:
		if _client != null and _client.has_method("copy_loadout"):  # (not a library from before bug report 187)
			_client.copy_loadout(from_slot, to_slot)
	)
	_hub_ui.loadout_activated.connect(_switch_loadout)
	_hub_ui.screen_light_clicked.connect(_press_screen_key)
	_hub_ui.item_destroyed.connect(func(iid: int) -> void: _client.destroy_item(iid))
	_hub_ui.item_used.connect(_use_item)
	_hub_ui.deed_used.connect(_begin_placement)
	_hub_ui.decor_used.connect(_begin_decor)
	_hub_ui.decorate_requested.connect(_begin_decorating)
	_hub_ui.move_requested.connect(_begin_move)
	_hub_ui.loot_taken.connect(func(cid: int, slot: int) -> void: _client.take_loot(cid, slot))
	_hub_ui.item_sold.connect(func(iid: int) -> void: _client.sell_item(iid))
	_hub_ui.all_junk_sold.connect(func() -> void: _client.sell_all_junk())
	_hub_ui.corpse_harvested.connect(func(cid: int) -> void: _client.harvest_corpse(cid))
	_hub_ui.craft_requested.connect(func(sid: String, rids: PackedStringArray, eids: PackedInt64Array, qpct: int, cnt: int, mark: int) -> void:
		_client.craft_item(sid, rids, eids, qpct, cnt, mark))
	_hub_ui.dye_requested.connect(func(iid: int, dye: String) -> void: _client.dye_item(iid, dye))
	_hub_ui.preset_saved.connect(func(pname: String, sid: String, rids: PackedStringArray, edefs: PackedStringArray, qpct: int, mark: int) -> void:
		_client.save_recipe_preset(pname, sid, rids, edefs, qpct, mark))
	_hub_ui.preset_deleted.connect(func(pname: String) -> void: _client.delete_recipe_preset(pname))
	_hub_ui.item_salvaged.connect(func(iid: int) -> void: _client.salvage_item(iid))
	_hub_ui.junk_salvaged.connect(func(ids: PackedInt64Array) -> void: _client.salvage_junk(ids))
	_hub_ui.augment_fit_requested.connect(func(iid: int, aid: int, socket: int) -> void:
		_client.fit_augment(iid, aid, socket))
	_hub_ui.specialist_requested.connect(func(action: int, id: String, amount: int, iid: int, text: String) -> void:
		_client.specialist(action, id, 0, Vector3.ZERO, amount, iid, text))
	_hub_ui.service_requested.connect(func(action: int, id: String, amount: int, item_id: int) -> void:
		_client.service(action, id, amount, item_id))
	_hub_ui.quest_accepted.connect(func(id: String) -> void: _client.accept_quest(id))
	# Credits on an opted-in player's head (SpecialistRequest post_bounty), from a bounty terminal's offer.
	_hub_ui.bounty_posted.connect(func(target: String, amount: int) -> void:
		_client.specialist(28, target, 0, Vector3.ZERO, amount, 0, ""))
	_hub_ui.quest_abandoned.connect(func(id: String) -> void: _client.abandon_quest(id))
	_hub_ui.reward_chosen.connect(func(id: String, index: int) -> void: _client.choose_reward(id, index))
	_hub_ui.quest_skipped.connect(func(id: String) -> void: _client.skip_quest_step(id))
	_hub_ui.screen_popped.connect(func() -> void: _capture_mouse(false))
	_hub_ui.terminal_closed.connect(func() -> void:
		if _bot == "" and (_pause_menu == null or not _pause_menu.visible):
			_capture_mouse(true))
	if ClassDB.class_exists("SwbfoCharacterStore") and FileAccess.file_exists(_os_path("items/swg_catalog.ini")):
		_catalog_store = ClassDB.instantiate("SwbfoCharacterStore")
		if FileAccess.file_exists(_os_path("professions/professions.ini")) \
				and _catalog_store.load_professions(_os_path("professions/professions.ini")) == OK:
			_hub_ui.set_professions(_catalog_store.get_professions(), _catalog_store)
			if _specialist_ui != null:
				_specialist_ui.professions_store = _catalog_store  # (the datapad's and bazaar's levels)
		if FileAccess.file_exists(_os_path("crafting/resources.ini")) \
				and FileAccess.file_exists(_os_path("crafting/schematics.ini")) \
				and _catalog_store.load_crafting(_os_path("crafting/resources.ini"), _os_path("crafting/schematics.ini")) == OK:
			_hub_ui.set_crafting(_catalog_store)
		if _catalog_store.load_catalog(_os_path("items/swg_catalog.ini"), _os_path("imported_assets/items")) == OK:
			_catalog = _catalog_store.get_catalog()
			_battle_ui.set_catalog_names(_catalog)
			_hub_ui.set_catalog(_catalog, _catalog_store,
					str(_config.get("species", "human")),
					str(_config.get("gender", "male")),
					str(_config.get("appearance", "{}")))


func _arrive() -> void:
	for character: Dictionary in _remotes.values():
		(character["model"] as Node).queue_free()
	_remotes.clear()
	for entry: Dictionary in _remote_bolts.values():
		var node: Node3D = entry["node"]
		if is_instance_valid(node):
			node.queue_free()
	_remote_bolts.clear()
	_remote_beams.clear()
	if _thrown_sabers != null:
		_thrown_sabers.clear()
	for bolt: Dictionary in _own_bolts:
		(bolt["node"] as Node).queue_free()
	_own_bolts.clear()
	if _pickups != null:
		_pickups.clear()
	if _effects != null:
		_effects.clear()
	if _audio != null:
		_audio.clear()
	_hurt_vo_cd.clear()
	_prev_pickups.clear()
	_prev_health = -1.0
	_prev_weapon = -1
	_battlefield = _client.get_battlefield()
	var bake := _game_path(_client.get_bake())
	# Each server numbers its people's looks its own way: the models loaded
	# for the last one's looks aren't this one's.
	_drop_people_loading()
	for person: Variant in _people.values():
		if person != null and is_instance_valid(person):
			(person as Node).free()
	_people.clear()
	_people_colors.clear()
	if bake != _world_bake and not _build_world(bake):
		printerr("cannot draw ", bake)
	_hub_ui.on_world_arrived()
	_battle_ui.on_world_arrived(_battlefield)
	# A hub's battle goes on to the next at the end; this key goes back instead.
	var interact_key := Settings.binding_name(_settings.bindings["interact"]) if _settings.bindings.has("interact") else "E"
	_battle_ui.return_hint = ("Press %s to return to the terminal" % interact_key) \
			if _from_hub and not _battlefield.is_empty() else ""
	_battle_ui.set_world_context(_world_bake, _map_meta, _battlefield)
	_battle_ui.add_posts()
	_fleet.build(_world, _battlefield, _game_path)  # Orbital Assault's capital ships (before their droids are bound)
	_bind_powerups()
	_vehicles.setup(_world, _vehicle_classes(), _effects, _audio)
	_vehicles.ground_height = _terrain_height
	_vehicles.looks = _action_looks
	_vehicles.space = bool(_battlefield.get("is_space", false))
	_vehicles.shake = add_shake  # (a vehicle's explosion's, admin report 358)
	_clear_pads()
	_was_alive = false
	_reset_zoom()  # (another world: unzoomed)
	print("transferred to ", "the battle on " + str(_battlefield["name"]) if not _battlefield.is_empty() else "the hub")


func _lock_spawn_fire() -> void:
	_fire_lockout = SPAWN_FIRE_LOCKOUT
	_wait_fire_release = true


func _bind_powerups() -> void:
	for entry: Dictionary in _powerup_nodes:
		var wreck: Variant = entry.get("wreck")
		if wreck != null and is_instance_valid(wreck):
			(wreck as Node).queue_free()
	_powerup_nodes.clear()
	if _battlefield.is_empty():
		return
	var defs: Array = _battlefield.get("powerups", [])
	if defs.is_empty():
		return
	for node: Node3D in get_tree().get_nodes_in_group(Bf2Map.POWERUPS):
		var best := -1
		var best_d2 := 1.0
		for i in defs.size():
			var d2 := node.global_position.distance_squared_to(defs[i]["position"])  # (a capital ship's droids are moved)
			if d2 < best_d2:
				best_d2 = d2
				best = i
		if best >= 0:
			var spec: Dictionary = node.get_meta("powerup")
			_powerup_nodes.append({"node": node, "index": best, "kind": str(spec.get("kind", "health")),
					"wreck": null, "spark_cd": 0.0})


func _update_powerups(game: Dictionary, delta: float) -> void:
	if _powerup_nodes.is_empty() or game.is_empty():
		return
	var states: Array = game.get("powerups", [])
	if states.is_empty():
		return
	for entry: Dictionary in _powerup_nodes:
		var idx: int = entry["index"]
		if idx < 0 or idx >= states.size():
			continue
		var st: Dictionary = states[idx]
		var alive: bool = bool(st.get("alive", true))
		var node: Node3D = entry["node"]
		if not is_instance_valid(node):
			continue
		node.visible = alive
		var wreck: Node3D = entry["wreck"]
		if alive:
			if wreck != null and is_instance_valid(wreck):
				wreck.visible = false
			var hp := float(st.get("health", 1.0))
			var max_hp := maxf(1.0, float(st.get("max_health", 1.0)))
			if hp < max_hp * 0.5 and _effects != null:
				entry["spark_cd"] = float(entry["spark_cd"]) - delta
				if float(entry["spark_cd"]) <= 0.0:
					entry["spark_cd"] = 1.1 + randf() * 0.8
					_effects.spawn_burst("com_sfx_ord_exp", node.global_position + Vector3.UP * 0.9, Vector3.UP)
		else:
			if (wreck == null or not is_instance_valid(wreck)) and _effects != null:
				var model_name := "com_item_healthrecharge_dst" if str(entry["kind"]) == "health" \
						else "com_item_weaponrecharge_dst"
				wreck = _effects.make_model(model_name)
				if wreck != null:
					wreck.position = node.position
					wreck.basis = node.get_meta("placed", node.basis)
					_world.add_child(wreck)
					entry["wreck"] = wreck
			if wreck != null and is_instance_valid(wreck):
				wreck.visible = true


func _request_spawn() -> void:
	if _battle_ui.spawn_post >= 0:
		_lock_spawn_fire()
		_client.request_spawn(_battle_ui.spawn_loadout, _battle_ui.spawn_request_post(_client, _battle_ui.spawn_post))
		_battle_ui.spawn_requested_flag = true


func _choose_spawn(game: Dictionary, own: Dictionary) -> void:
	var owned := _battle_ui.owned_posts(game, int(own["team"]), _client)
	if not owned.has(_battle_ui.spawn_post):
		_battle_ui.spawn_post = owned[0] if not owned.is_empty() else -1
		_battle_ui.spawn_requested_flag = false  # (the post asked for lost meanwhile: pick again)
	if _bot != "" and _bot != "conquest" and not _battle_ui.spawn_requested_flag:
		_request_spawn()
	if _battle_ui.spawn_post >= 0:
		var target := _battle_ui.spawn_post_position(_client, _battle_ui.spawn_post)
		var view := target + Basis(Vector3.UP, _yaw) * Vector3(0, 28, 38)
		_camera.global_position = _camera.global_position.lerp(view, 0.1)
		_camera.look_at(target, Vector3.UP)


func _resolve_spawn(meta: Dictionary) -> Vector2:
	var sp: Variant = _config.get("spawn", null)
	if sp is Vector2:
		return sp
	var hub_path := str(_config.get("hub", ""))
	if hub_path != "":
		var full := _os_path(hub_path)
		if FileAccess.file_exists(full):
			for line: String in FileAccess.get_file_as_string(full).split("\n"):
				var trimmed := line.strip_edges()
				if trimmed.begins_with("Spawn") and trimmed.contains("="):
					var parts := trimmed.split("=", false, 1)[1].strip_edges().split(" ", false)
					if parts.size() >= 2:
						return Vector2(float(parts[0]), float(parts[1]))
		if hub_path.contains("mos_eisley"):
			return Vector2(3500.0, -4800.0)
	var half: float = (int(meta["samples"]) - 1) * float(meta["spacing"]) / 2.0
	return Vector2(float(meta["origin_x"]) + half, float(meta["origin_z"]) + half)


func _os_path(path: String) -> String:
	return path if path.is_absolute_path() else ProjectSettings.globalize_path("res://" + path)


func _game_path(path: String) -> String:
	return ProjectSettings.localize_path(path).trim_prefix("res://")


# How often the townspeople and creatures we're sent are animated (admin
# report 258: each one's AnimationPlayer ran every frame for everyone within
# 240 m, behind us or 200 m off as much as in front of us): every frame
# within ANIM_NEAR m or on screen within ANIM_STRIDES' first distance; every
# second, third or fourth frame further off on screen; every
# ANIM_OFF_SCREEN-th frame off it (from ANIM_NEAR out). Each catches up on
# the time it missed, so none falls behind. The dead and the dying, and
# soldiers (an AnimationTree, and their skeletons' modifiers), are left to
# play every frame.
# People past SHADOW_FAR m cast no sun shadow (again inside SHADOW_NEAR).
const ANIM_NEAR := 12.0
const ANIM_STRIDES := [[30.0, 1], [60.0, 2], [110.0, 3]]  # [m, frames]; ANIM_FAR_STRIDE past the last
const ANIM_FAR_STRIDE := 4
const ANIM_OFF_SCREEN := 8
const ANIM_RETHINK := 4  # frames between looks at where each is (staggered)
const SHADOW_FAR := 120.0
const SHADOW_NEAR := 110.0
const ANIM_LOD := &"anim_lod"        # a person's: [its AnimationPlayer, frames between advances]
const ANIM_OWED := &"anim_owed"      # s it hasn't been advanced by
const SHADOW_OFF := &"shadow_off"    # its meshes' shadows turned off here
var _anim_frame := 0


func _animate_people(delta: float) -> void:
	if _camera == null or not is_instance_valid(_camera):
		return
	_anim_frame += 1
	var eye := _camera.global_position
	var forward := -_camera.global_basis.z
	var aspect := 16.0 / 9.0
	var view := get_viewport().get_visible_rect().size
	if view.y > 0.0:
		aspect = view.x / view.y
	# Half the view's diagonal angle (the camera's fov is its height's).
	var half_view := atan(tan(deg_to_rad(_camera.fov) * 0.5) * sqrt(1.0 + aspect * aspect))
	for id: int in _remotes:
		var person: Dictionary = _remotes[id]
		var held: Variant = person.get(ANIM_LOD)
		if posmod(_anim_frame + id, ANIM_RETHINK) == 0:
			held = _rethink_anim(person, eye, forward, half_view)
		elif held != null and not _anim_lod_allowed(person):
			_end_anim_lod(person)
			held = null
		if held == null:
			continue  # (playing every frame on its own)
		var player: Variant = held[0]
		if not is_instance_valid(player):
			person.erase(ANIM_LOD)  # (its body's gone: a new one plays on its own)
			continue
		var stride := int(held[1])
		var owed := float(person.get(ANIM_OWED, 0.0)) + delta
		if stride <= 1 or posmod(_anim_frame + id, stride) == 0:
			(player as AnimationPlayer).advance(owed)
			owed = 0.0
		person[ANIM_OWED] = owed


# Whether a person may be animated less often: a townsperson's or a
# creature's player while it stands (not lying dead: _lay_dead's).
func _anim_lod_allowed(person: Dictionary) -> bool:
	if person.get("soldier") != null:
		return false
	var player: Variant = person.get("player")
	return PerfSwitches.people_anim and is_instance_valid(player) and player is AnimationPlayer \
			and not person.has("dead_s")


# Where a person is from the camera: its shadow (_shade_person), and how
# often it's animated (on manual, ANIM_LOD), or not at all here (null).
func _rethink_anim(person: Dictionary, eye: Vector3, forward: Vector3, half_view: float) -> Variant:
	var model: Variant = person.get("model")
	if not (model is Node3D) or not is_instance_valid(model):
		return null
	var body := model as Node3D
	var top := maxf(float(person.get("top", 1.8)), 1.0)
	var to := body.global_position + Vector3.UP * (top * 0.5) - eye
	var distance := to.length()
	_shade_person(person, body, distance)
	if not _anim_lod_allowed(person):
		if person.has(ANIM_LOD):
			_end_anim_lod(person)
		return null
	var stride := 1
	if distance > ANIM_NEAR:
		var seen := forward.dot(to / distance) >= cos(minf(PI, half_view + atan2(top, distance)))
		if not seen:
			stride = ANIM_OFF_SCREEN
		else:
			stride = ANIM_FAR_STRIDE
			for step: Array in ANIM_STRIDES:
				if distance < float(step[0]):
					stride = int(step[1])
					break
	var player := person.get("player") as AnimationPlayer
	var held: Variant = person.get(ANIM_LOD)
	if held != null and not is_same((held as Array)[0], player):
		person.erase(ANIM_LOD)  # (a new body: its old one's on its way out)
		held = null
	if held == null:
		player.callback_mode_process = AnimationMixer.ANIMATION_CALLBACK_MODE_PROCESS_MANUAL
		held = [player, stride]
		person[ANIM_LOD] = held
		person[ANIM_OWED] = 0.0
	else:
		(held as Array)[1] = stride
	return held


# Back to playing every frame on its own (the switch off, or it died).
func _end_anim_lod(person: Dictionary) -> void:
	var held: Array = person[ANIM_LOD]
	person.erase(ANIM_LOD)
	var player: Variant = held[0]
	var owed := float(person.get(ANIM_OWED, 0.0))
	person.erase(ANIM_OWED)
	if is_instance_valid(player) and player is AnimationPlayer:
		if owed > 0.0:
			(player as AnimationPlayer).advance(owed)
		(player as AnimationPlayer).callback_mode_process = AnimationMixer.ANIMATION_CALLBACK_MODE_PROCESS_IDLE


# A person's sun shadow off past SHADOW_FAR m (PerfSwitches.people_shadow),
# on again inside SHADOW_NEAR, both times the View Distance. A ghost's
# meshes (set_ghost_look's, its own shadow kept in their meta) are left to it.
func _shade_person(person: Dictionary, body: Node3D, distance: float) -> void:
	var off := bool(person.get(SHADOW_OFF, false))
	var want := off
	if not PerfSwitches.people_shadow:
		want = false
	elif off and distance < ViewDistance.of(SHADOW_NEAR):
		want = false
	elif not off and distance > ViewDistance.of(SHADOW_FAR):
		want = true
	if want == off:
		return
	person[SHADOW_OFF] = want
	for found: Node in body.find_children("*", "GeometryInstance3D", true, false):
		var mesh := found as GeometryInstance3D
		if mesh.has_meta("ghost_shadow"):
			continue
		if want and mesh.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_ON:
			mesh.set_meta(SHADOW_OFF, true)
			mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		elif not want and mesh.has_meta(SHADOW_OFF):
			mesh.remove_meta(SHADOW_OFF)
			mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON
