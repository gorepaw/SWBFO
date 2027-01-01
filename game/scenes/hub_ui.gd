# Hub UI & world markers: War Terminal screen, Quartermaster shop,
# Inventory & Loadouts screen, queue HUD, shooting range target visuals/DPS,
# battle outcome notices, and quests (givers' offers, mission terminals, the
# quest log, the tracker, objective markers on screen and on the radar).
class_name HubUI
extends Node

const Settings = preload("res://ui/settings.gd")
const LoadoutNames = preload("res://ui/loadout_names.gd")
const PerfSwitches = preload("res://rendering/perf_switches.gd")  # admin report 258's A/B
const ClientLists = preload("res://scenes/client_lists.gd")  # the client's lists, built once a frame
# A new character's Getting Started lead (game/hubs/starter/mos_eisley.ini,
# NewCharacter = yes): tracked first, over the Legacy's lead beside it.
const FIRST_TRACKED := "gs_meet_ilsa"
const UiSounds = preload("res://audio/ui_sounds.gd")
const WarTerminalScreen = preload("res://ui/war_terminal_screen.gd")
const QuartermasterScreen = preload("res://ui/quartermaster_screen.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")
const LootScreen = preload("res://ui/loot_screen.gd")
const VendorScreen = preload("res://ui/vendor_screen.gd")
const HubHud = preload("res://ui/hub_hud.gd")
const Bf2Art = preload("res://ui/bf2_art.gd")
const QuestScreen = preload("res://ui/quest_screen.gd")
const RewardChoiceScreen = preload("res://ui/reward_choice_screen.gd")
const QuestLines = preload("res://ui/quest_lines.gd")
const ProfessionScreen = preload("res://ui/profession_screen.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")
const WorldMapScreen = preload("res://ui/world_map_screen.gd")
const TrainerScreen = preload("res://ui/trainer_screen.gd")
const BankScreen = preload("res://ui/bank_screen.gd")
const KeypadScreen = preload("res://ui/keypad_screen.gd")
const InfoTerminalScreen = preload("res://ui/info_terminal_screen.gd")
const WelcomeScreen = preload("res://ui/welcome_screen.gd")
const ConfirmScreen = preload("res://ui/confirm_screen.gd")
const SlotMachineScreen = preload("res://ui/slot_machine_screen.gd")
const ArcadeScreen = preload("res://ui/arcade_screen.gd")
const RouletteScreen = preload("res://ui/roulette_screen.gd")
const SabaccScreen = preload("res://ui/sabacc_screen.gd")
const TravelScreen = preload("res://ui/travel_screen.gd")
const StructureScreen = preload("res://ui/structure_screen.gd")
const InstallationPanel = preload("res://ui/installation_panel.gd")
const ContainerScreen = preload("res://ui/container_screen.gd")
const VendorStallScreen = preload("res://ui/vendor_stall_screen.gd")
const CityQuestScreen = preload("res://ui/city_quest_screen.gd")
const MultiScanner3D = preload("res://rendering/multi_scanner.gd")
const OverheadStack = preload("res://rendering/overhead_stack.gd")
const TeamTags = preload("res://rendering/team_tags.gd")
const SwgCity = preload("res://rendering/swg_city.gd")
const ItemGrade = preload("res://ui/item_grade.gd")
const ScreenLights = preload("res://ui/screen_lights.gd")
const LOOT_BEAM_HEIGHT := 40.0  # m: a corpse's loot beam
const LOOT_BEAM_REACH := 0.5   # m: the ground a corpse's beam is set on is found from this far over its spot
const LOOT_BEAM_FALL := 60.0   # m: past this far under its spot a floor isn't its ground
const LOOT_BEAM_GROW_FROM := 35.0  # m: past this its beam widens with distance, so it stays a few pixels wide

const TALK_REACH := 4.5     # meters from a quest NPC to talk to them (the server allows 6)
const CITY_SHIP_BOARD_REACH := 3.5  # m from where you came aboard a city ship to leave it (the server allows 4)
const CITY_SHIP_BOARD := 47  # net::StructureRequest::city_ship_board
const OFFER_REACH := 8.0    # an offer closes when you walk further than this from it
const PROSPECT_RADIUS := 250.0  # m: a Prospector's Eye survey's reach (docs/TAILORING.md)
const GIVER_COLOR := Color(1.0, 0.8, 0.35)
const GIVER_TURNIN_COLOR := Color(1.0, 0.52, 0.12)
const GIVER_WAITING_COLOR := Color(0.6, 0.65, 0.75, 1.0)  # a giver whose work isn't open to you yet
const GIVER_DONE := 0
const GIVER_WAITING := 1
const GIVER_READY := 2
const GIVER_TURNIN := 3
const GIVER_EASY := 4  # work open to you, all of it too easy: grey, outlined in its line's color
const FACTION_LINE := "faction"  # a giver's line when all their work is faction work (core faction_giver_line)
const MARKER_RANGE := 160.0  # m a creature's or bandit's chevron shows from
# A creature's or bandit's chevron stands with its point this far over the
# top of its model (bug report 184: centered there, at range it covered them).
const MARKER_CLEARANCE := 0.3
const RACE_GATE_RANGE := 600.0  # m a race checkpoint's ring shows from
const RACE_GATE_HEIGHT := 5.0  # m: its ring of light
const WHITE_CHEVRON := Color(0.95, 0.95, 0.95)
const RED_CHEVRON := Color(1.0, 0.3, 0.25)
const ALLY_CHEVRON := Color(0.45, 1.0, 0.55)  # over a companion
const TERMINAL_COLOR := Color(0.45, 0.85, 1.0)
const SHOP_COLOR := Color(0.35, 0.92, 0.55)
const CRAFT_COLOR := Color(0.75, 0.5, 1.0)
const HOLO_HEIGHT := 2.6   # m over a place's ground, its hologram
const STATION_HOLO_HEIGHT := 3.7  # over a crafting station's (they stand up to 2.9 m)
const TERMINAL_CHEVRON_HEIGHT := 2.9  # over a mission terminal's (2.1 m)
# Where the city has the terminal's or station's model, its symbol is this
# far over its top (measured: SwgCity.prop_top); the heights above where not.
const HOLO_OVER_PROP := 0.9
const CHEVRON_OVER_PROP := 0.55
const BARE_TERMINAL_HOLO_HEIGHT := 1.9  # a battle terminal with nothing drawn: about a terminal's height
const HOLO_STACK_REACH := 1.5  # m: icons this close share a spot, one stacked over the next
const PERSON_REACH := 3.0  # m: a shop's, trainer's or quartermaster's keeper this near it wears its hologram on their head
const PLACE_HOLO_SCALE := 2.5  # a place's hologram, as big as a soldier's this many times (ASSUMPTION, by eye)
const TRAINER_HOLO_SCALE := 1.6  # a trainer's (their star, and its perk chevron): smaller, so a hall of them doesn't crowd
const CLONING_HOLO_SCALE := 3.6  # a cloning facility's, larger: it has no terminal of its own to see
const CLONING_INDOOR_REACH := 22.0  # m: under a roof this near a cloning facility, you're in it
const TARGET_HOLO_ID := 1 << 40  # practice targets' hologram ids, past any entity's

# Stage 11: `mode` is the game mode id wanted ("conquest", "ctf", "1flag",
# "deathmatch", "any", or "assault" for a space battle); "" when leaving.
signal queue_requested(side: int, mode: String, battlefield: String)
signal item_bought(def_id: String, use_fp: bool)
signal loadout_saved(slot_index: int, loadout: Dictionary)
signal ship_loadout_saved(loadout: Dictionary)  # docs/SHIPS.md
signal loadout_activated(slot_index: int)
signal loadout_copied(from_slot: int, to_slot: int)  # bug report 187
signal item_destroyed(item_id: int)
signal item_used(item_id: int)
signal deed_used(item_id: int, structure: String)
signal decor_used(item_id: int, def_id: String)  # decor from the inventory, to place (docs/HOUSING.md, Part 2)
signal decorate_requested(structure: int)  # a structure's terminal's Decorate
signal move_requested(structure: int)  # its Move (docs/HOUSING.md, Placement overhaul)
signal loot_taken(corpse_entity: int, slot: int)
signal item_sold(item_id: int)
signal all_junk_sold
signal terminal_closed
signal screen_popped  # a screen opened on its own (a quest's reward choice): the mouse is freed
signal quest_accepted(id: String)
signal quest_abandoned(id: String)
signal reward_chosen(id: String, index: int)
signal quest_skipped(id: String)
signal bounty_posted(target: String, amount: int)
signal corpse_harvested(corpse_entity: int)
signal craft_requested(schematic_id: String, resource_ids: PackedStringArray, enhancement_ids: PackedInt64Array, exp_quality_pct: int, batch_count: int, mark: int)
signal dye_requested(item_id: int, dye: String)
signal preset_saved(name: String, schematic_id: String, resource_ids: PackedStringArray, enhancement_defs: PackedStringArray, exp_quality_pct: int, mark: int)
signal preset_deleted(name: String)
signal item_salvaged(item_id: int)
signal junk_salvaged(item_ids: PackedInt64Array)  # the Salvage tab's "Salvage All Junk"
signal augment_fit_requested(item_id: int, augment_id: int, socket: int)  # docs/AUGMENTS.md
# A screen's light in the status panel clicked: its key's action ("inventory",
# "datapad", "professions"), for the game to run as if the key were pressed.
signal screen_light_clicked(action: String)
# A station's Gene Lab egg, or a droid refitted (net::SpecialistRequest).
signal specialist_requested(action: int, id: String, amount: int, item_id: int, text: String)
signal service_requested(action: int, id: String, amount: int, item_id: int)
# Opens the Galactic Bazaar's screen (SpecialistUI.open_bazaar): (client,
# title) -> whether it opened. Unset, a bazaar terminal shows its stub.
var bazaar_opener := Callable()
const SERVICE_LIFT := 11  # ServiceRequest::lift (amount: 1 up, -1 down)
const SERVICE_DONATE_FP := 27  # ServiceRequest::donate_faction_points (amount: FP, in hundreds)
const SERVICE_PVP_FLAG := 28    # ServiceRequest::pvp_flag (at a faction's quartermaster: its side)
const SERVICE_PVP_UNFLAG := 29  # ServiceRequest::pvp_unflag
const SERVICE_BEACON_BIND := 32  # ServiceRequest::beacon_bind (admin report 275: the starport you stand in)
const SPECIALIST_BOOK := "professions/specialists.ini"  # (as SpecialistUI's BOOK_PATH)

var _hub_hud: HubHud
var _feed_hud: HubHud  # the notice feed, over everything (screens included)
var _terminal_screen: WarTerminalScreen
var _qm_screen: QuartermasterScreen
var _inv_screen: InventoryScreen
var _loot_screen: LootScreen
var _vendor_screen: VendorScreen
var _quest_screen: QuestScreen
var _reward_screen: RewardChoiceScreen  # a finished quest's choice of rewards
var _profession_screen: ProfessionScreen
var _workbench_screen: WorkbenchScreen
var _map_screen: WorldMapScreen
var _trainer_screen: TrainerScreen
var _bank_screen: BankScreen
var _keypad_screen: KeypadScreen  # a dungeon door's keypad (docs/DUNGEONS.md, D2)
var _keypad_client: Object  # ...and the client it sends the number through
var _info_screen: InfoTerminalScreen
# A new character's welcome (once a character: _maybe_welcome), and its name
# (game_session sets it), and how long it's been in the world this time.
var _welcome_screen: WelcomeScreen
# A yes-or-no question (open_confirm): what Yes does, while it's up.
var _confirm_screen: ConfirmScreen
var _on_confirm := Callable()
var character_name := ""
var panel_name := ""  # (the status panel's name line: set for every session, where character_name is only for a welcome)
var _welcome_wait := 0.0
const WELCOMED_FILE := "user://welcomed.cfg"
var _arcade_screen: ArcadeScreen  # an arcade game (an "Arcade ..." gambling service)
var _slot_screen: SlotMachineScreen  # the Lugjack (a "Slot Machine" gambling service)
var _roulette_screen: RouletteScreen  # the Jubilee Wheel (a "Roulette Wheel" gambling service)
var _sabacc_screen: SabaccScreen  # Sabacc (a "Sabacc Table" gambling service)
var _travel_screen: TravelScreen
var _structure_screen: StructureScreen  # a player structure's terminal (docs/HOUSING.md)
var _container_screen: ContainerScreen  # a storage container placed in a structure
var _stall_screen: VendorStallScreen  # a player's vendor placed in a structure (H9)
var _city_quest_screen: CityQuestScreen  # a City Quest Terminal in a player city (H12)
var _own_waypoint := {}  # a waypoint set from the bazaar's search (H9): {position, name}
var _structure_door := Vector3.INF      # where its terminal was opened (walk off: it closes)
var _professions: Array = []       # the professions' defs (set_professions), for the trainers
var _trained_by := ""              # the trainer (their name) whose screen is open
var map_title := "Map"         # the map's title (the session sets it: the planet and the town)
var map_planet := {}           # the radar's picture of the planet, for the map's widest view
var map_floor_plan := {}       # inside a building: the session's FloorPlan.view, the map's picture (admin report 374)
var _scanner: MultiScanner3D
var _settings: Settings
var _world_root: Node3D
const CITY_WAR_TERMINAL_REACH := 3.0  # m: core city_war_terminal_reach
const CITY_MISSION_TERMINAL_REACH := 3.0  # m: core city_mission_terminal_reach
var _recruiter_nodes: Array = []
var _bare_recruiters: Array = []  # every War Terminal (drawn or not): a hologram stands over each
var _recruiters_added := false
var _corpse_nodes: Dictionary = {}  # corpse_entity -> {icon (its loot beam), color}
var _catalog_by_id: Dictionary = {}  # item id -> catalog entry (for loot beams' colors)
var _holograms: TeamTags      # holograms over the world's people and places (null: no insignia exported)
# (id) -> float: how tall a creature's or bandit's model is drawn (0: not known); set by the game.
var model_top: Callable
var _inv_client: Object  # the client the inventory last opened for (its vault page syncs from it)
var _trainer_client: Object  # ...and the trainer screen (its Quests button opens the offers)
var _trainer_entity := -1    # the trainer's person (-1: none): the Quests button talks to them again
var _holograms_looked := false
# A city battle's area (docs/CITY_BATTLES.md): {"center": Vector3, "radius":
# float}, or empty. The town's terminals and people are gone while it's on,
# so the places inside wear no hologram (game_session sets it each frame).
var war_zone := {}
var _holo_anchors := {}       # place key -> Node3D standing where it is
var _over_roofs := {}         # place key -> its hologram's height over a building's roof (cloning)
var _over_props := {}         # place key -> its hologram's height over its terminal's or station's top
var _holo_stack := {}         # Vector2i cell -> [{at, looks}]: the spots placed this frame, each its icons bottom up
var _waypoint_ground := {}    # quest waypoint (x, z) -> where it is on the floor
var _target_nodes: Dictionary = {}  # target_id -> {root, body, label, hits: Array[{t, dmg}], last_dmg, flash}
var _notice_id := 0
var _notice := ""        # a battle's outcome ("Victory at ..."): the big headline in the middle
var _notice_time := 0.0
var _notice_lines: PackedStringArray = []
# Refusals worth a popup in the middle (over any screen), by how the
# server's notice begins: [title, what it says (empty: the notice itself),
# and seconds shown if not POPUP_SECONDS].
const POPUP_NOTICES := {
	"Leave your vehicle before calling for rescue": ["RESCUE BEACON",
			"Your rescue beacon can't be used while you're riding a vehicle or mount. Dismount, then use it again."],
	"Your rescue beacon is recharging": ["RESCUE BEACON", ""],
	"No ship answers your beacon": ["RESCUE BEACON", ""],
	"Stand in a starport to bind your rescue beacon": ["RESCUE BEACON", ""],
	# A city battle's side out, and its players' spectating (bug report 43).
	"Out of the battle for ": ["KNOCKED OUT", "", 9.0],
	"Spectating the battle for ": ["SPECTATING", "", 8.0],
	"No longer spectating": ["SPECTATING", ""],
}
const POPUP_SECONDS := 5.0
var _popup := {}         # {title, text}: shown POPUP_SECONDS
var _popup_time := 0.0
# The rest of the notices: a stack of boxes at the left, under the comm
# window, each kept FEED_SECONDS (newest last; FEED_MOST at once).
const FEED_SECONDS := 8.0
const FEED_MOST := 4
var _feed: Array = []               # [{text, time (s left)}]
# What you earn, floating up by the crosshair: each profession's experience
# and your credits, gathered a moment (GAIN_GATHER s) so a stream of small
# gains (a performance's pulses, armor hit by hit) reads as one.
const GAIN_GATHER := 0.6
const GAIN_SECONDS := 2.2
var _prof_xp := {}                  # profession id -> last seen experience
var _last_credits := -1
var _gains := {}                    # key ("xp:<id>", "credits") -> {amount, quiet (s since it last grew), age}
var _floaters: Array = []           # [{text, color, age}]
var _prof_levels := {}              # profession id -> last seen level (for level-up banner)
var _level_up_queue: Array = []     # [{title, detail}]
var _level_up_active: Dictionary = {}
var _level_up_time := 0.0
var top_cover := 0.0  # screen heights a city battle's panel covers at the top (game_session sets it each frame)
var _catalog: Array = []
var _store: Object = null
var _crafting_store: Object = null
var _lo_names := {}          # the character loadouts' shown names, {slot: name} (LoadoutNames)
var _lo_names_key := ""      # what they were made from (the loadouts)
var _lo_names_at := -10000   # when (ticks ms): the inventory's weapons are read again each second
var _static_resources: Array = []  # the store's (resources.ini), with the spawns the server tells of
var _resources_version := -1
var _tracked := ""                 # the tracked quest's id
var _known_quests := {}            # active quest ids last seen (a new one is tracked)
var _choices_shown := {}           # quests whose reward choice has popped up (once each; then from the log)
var _offer_serial := -1            # the offer serial when we asked; -1: not waiting
var _offers_from_person := false   # the offers are a person's (taking one ends the talk), not a terminal's
var _offer_at := Vector3.ZERO      # where the offer was asked for
var _marker_nodes: Dictionary = {}  # key -> Sprite3D: the objective chevrons over people and mobs
# Where this frame's world chevrons over quest people and objects stand: the
# tracked waypoint's HUD chevron gives way to one there (two looked doubled).
var _objective_spots: Array[Vector3] = []
# The person we last talked to (or whose shop or service we used): game_session
# turns them to face us while a screen is open, and for TALK_FACE_SECONDS after
# a plain word; then back. {"entity" (-1: whoever stands at "at"), "at", "time"}.
var _talk_face := {}
const TALK_FACE_SECONDS := 4.0
# Quests' objects to use (a use step's: a terminal, a datapad, a crate).
var _quest_object_nodes := {}       # "quest id:index" -> Node3D standing there
var _quest_object_floors := {}      # "quest id:index" -> where it stands (one without a height: on the floor)
var _quest_object_yaws := {}        # "quest id:index" -> its turn (its back to the wall it stands against)
var _race_gates := {}               # "x,z" -> a race checkpoint's ring of light (MeshInstance3D)
var _race_gate_floors := {}         # "x,z" -> the ground under that checkpoint
var _look_models := {}              # an object template (no "shared_") -> its model in the planet's city export
var _look_models_prefix := ""       # the bake they were read from
var _look_scenes := {}              # model file -> its loaded scene (null: it failed), copied for each object
var _look_bounds := {}              # model file -> its box (model_bounds), for quest_object_scale
# Comm messages (a quest step's Comm), shown one at a time.
var _comm_queue: Array = []
var _comm_active := {}
var _comm_time := 0.0
var _single_chevron: AtlasTexture   # one of the objective icon's chevrons
var _marker_camera: Camera3D        # this frame's camera, for the chevrons (_place_marker)


func setup(layer: CanvasLayer, world_root: Node3D, art: RefCounted, settings: Settings) -> void:
	_world_root = world_root
	_settings = settings
	if art == null:
		return
	_hub_hud = HubHud.new(art)
	layer.add_child(_hub_hud)
	# The status panel's clicks, while the cursor is free (request 295): a
	# loadout's box as its key, a light as its screen's key.
	_hub_hud.loadout_clicked.connect(func(index: int) -> void: loadout_activated.emit(index))
	_hub_hud.light_clicked.connect(func(action: String) -> void: screen_light_clicked.emit(action))
	_feed_hud = HubHud.new(art)
	_feed_hud.feed_only = true
	_feed_hud.z_index = 100  # over the screens added after it, and the datapad's
	layer.add_child(_feed_hud)
	_terminal_screen = WarTerminalScreen.new(art)
	_terminal_screen.visible = false
	_terminal_screen.side_chosen.connect(func(side: int, mode: String, battlefield: String) -> void:
		queue_requested.emit(side, mode, battlefield))
	_terminal_screen.leave_requested.connect(func() -> void: queue_requested.emit(-1, "", ""))
	_terminal_screen.closed.connect(close_terminal)
	layer.add_child(_terminal_screen)

	_qm_screen = QuartermasterScreen.new(art)
	_qm_screen.visible = false
	_qm_screen.item_bought.connect(func(def_id: String, use_fp: bool) -> void: item_bought.emit(def_id, use_fp))
	_qm_screen.fp_donated.connect(func(amount: int) -> void: service_requested.emit(SERVICE_DONATE_FP, "", amount, 0))
	_qm_screen.pvp_requested.connect(func(flag: bool) -> void:
		service_requested.emit(SERVICE_PVP_FLAG if flag else SERVICE_PVP_UNFLAG, "", 0, 0))
	_qm_screen.closed.connect(close_all_screens)
	layer.add_child(_qm_screen)

	_inv_screen = InventoryScreen.new(art)
	_inv_screen.visible = false
	_inv_screen.loadout_saved.connect(func(slot: int, lo: Dictionary) -> void: loadout_saved.emit(slot, lo))
	_inv_screen.ship_loadout_saved.connect(func(lo: Dictionary) -> void: ship_loadout_saved.emit(lo))
	_inv_screen.loadout_copied.connect(func(from_slot: int, to_slot: int) -> void: loadout_copied.emit(from_slot, to_slot))
	_inv_screen.loadout_activated.connect(func(slot: int) -> void:
		loadout_activated.emit(slot)
		close_all_screens())
	_inv_screen.item_destroyed.connect(func(iid: int) -> void: item_destroyed.emit(iid))
	_inv_screen.item_salvaged.connect(func(iid: int) -> void: item_salvaged.emit(iid))  # (bug report 191)
	_inv_screen.augment_fit_requested.connect(func(iid: int, aid: int, socket: int) -> void:
		augment_fit_requested.emit(iid, aid, socket))
	_inv_screen.item_used.connect(func(iid: int) -> void: item_used.emit(iid))
	_inv_screen.deed_used.connect(func(iid: int, structure: String) -> void:
		close_all_screens()
		deed_used.emit(iid, structure))
	_inv_screen.decor_used.connect(func(iid: int, def_id: String) -> void:
		close_all_screens()
		decor_used.emit(iid, def_id))
	_inv_screen.beacon_bind_requested.connect(func() -> void: service_requested.emit(SERVICE_BEACON_BIND, "", 0, 0))
	_inv_screen.closed.connect(close_all_screens)
	_inv_screen.vault_requested.connect(func() -> void:
		if _inv_client != null:
			_hide_all_screens()
			_sync_screen_data(_inv_client)
			# A Field Workshop belt: a workbench wherever you stand (the
			# server refuses droids, and anything in a fight).
			if _inv_screen.field_workshop:
				_workbench_screen.open_screen("general", "Field Workshop")
			else:
				_workbench_screen.open_vault())
	layer.add_child(_inv_screen)

	_loot_screen = LootScreen.new(art)
	_loot_screen.visible = false
	_loot_screen.loot_taken.connect(func(cid: int, slot: int) -> void: loot_taken.emit(cid, slot))
	_loot_screen.corpse_harvested.connect(func(cid: int) -> void: corpse_harvested.emit(cid))
	_loot_screen.closed.connect(close_all_screens)
	layer.add_child(_loot_screen)

	_vendor_screen = VendorScreen.new(art)
	_vendor_screen.visible = false
	_vendor_screen.item_bought.connect(func(did: String, use_fp: bool) -> void: item_bought.emit(did, use_fp))
	_vendor_screen.item_sold.connect(func(iid: int) -> void: item_sold.emit(iid))
	_vendor_screen.all_junk_sold.connect(func() -> void: all_junk_sold.emit())
	_vendor_screen.closed.connect(close_all_screens)
	layer.add_child(_vendor_screen)

	_quest_screen = QuestScreen.new(art)
	_quest_screen.visible = false
	_quest_screen.quest_accepted.connect(func(id: String) -> void:
		_tracked = id
		quest_accepted.emit(id)
		# A person's quest taken, the talk's done (one of theirs at a time);
		# a terminal's list stays for more missions.
		if _offers_from_person:
			close_all_screens())
	_quest_screen.quest_abandoned.connect(func(id: String) -> void: quest_abandoned.emit(id))
	_quest_screen.choice_requested.connect(func(id: String) -> void: _open_reward_choice(id))
	_quest_screen.quest_skipped.connect(func(id: String) -> void: quest_skipped.emit(id))
	_quest_screen.bounty_posted.connect(func(target: String, amount: int) -> void: bounty_posted.emit(target, amount))
	_quest_screen.quest_tracked.connect(func(id: String) -> void:
		_tracked = id
		_quest_screen.tracked = id
		_quest_screen.queue_redraw())
	_quest_screen.closed.connect(close_all_screens)
	layer.add_child(_quest_screen)

	_reward_screen = RewardChoiceScreen.new(art)
	_reward_screen.visible = false
	_reward_screen.chosen.connect(func(id: String, index: int) -> void:
		reward_chosen.emit(id, index)
		close_all_screens())
	_reward_screen.closed.connect(close_all_screens)
	layer.add_child(_reward_screen)

	_profession_screen = ProfessionScreen.new(art)
	_profession_screen.visible = false
	_profession_screen.closed.connect(close_all_screens)
	layer.add_child(_profession_screen)

	_workbench_screen = WorkbenchScreen.new(art)
	_workbench_screen.visible = false
	_workbench_screen.craft_requested.connect(func(sid: String, rids: PackedStringArray, eids: PackedInt64Array, qpct: int, cnt: int, mark: int) -> void:
		craft_requested.emit(sid, rids, eids, qpct, cnt, mark))
	_workbench_screen.dye_requested.connect(func(iid: int, dye: String) -> void: dye_requested.emit(iid, dye))
	_workbench_screen.preset_saved.connect(func(pname: String, sid: String, rids: PackedStringArray, edefs: PackedStringArray, qpct: int, mark: int) -> void:
		preset_saved.emit(pname, sid, rids, edefs, qpct, mark))
	_workbench_screen.preset_deleted.connect(func(pname: String) -> void: preset_deleted.emit(pname))
	_workbench_screen.item_salvaged.connect(func(iid: int) -> void: item_salvaged.emit(iid))
	_workbench_screen.junk_salvaged.connect(func(ids: PackedInt64Array) -> void: junk_salvaged.emit(ids))
	_workbench_screen.specialist_requested.connect(func(action: int, id: String, amount: int, iid: int, text: String) -> void:
			specialist_requested.emit(action, id, amount, iid, text))
	_workbench_screen.closed.connect(close_all_screens)
	_workbench_screen.inventory_requested.connect(func() -> void:
		if _inv_client != null:
			_hide_all_screens()
			_sync_screen_data(_inv_client)
			_inv_screen.open_screen())
	layer.add_child(_workbench_screen)

	_map_screen = WorldMapScreen.new(art)
	_map_screen.visible = false
	_map_screen.closed.connect(close_all_screens)
	_map_screen.own_waypoint_changed.connect(func(wp: Dictionary) -> void: _own_waypoint = wp)  # (bug report 23)
	layer.add_child(_map_screen)

	_trainer_screen = TrainerScreen.new(art)
	_trainer_screen.visible = false
	_trainer_screen.service_requested.connect(func(action: int, id: String, amount: int) -> void:
		service_requested.emit(action, id, amount, 0))
	_trainer_screen.closed.connect(close_all_screens)
	_trainer_screen.quests_requested.connect(_open_trainer_quests)
	_trainer_screen.shop_requested.connect(_open_trainer_shop)
	layer.add_child(_trainer_screen)

	_bank_screen = BankScreen.new(art)
	_bank_screen.visible = false
	_bank_screen.service_requested.connect(func(action: int, id: String, amount: int, item_id: int) -> void:
		service_requested.emit(action, id, amount, item_id))
	_bank_screen.closed.connect(close_all_screens)
	layer.add_child(_bank_screen)
	_keypad_screen = KeypadScreen.new(art)
	_keypad_screen.visible = false
	_keypad_screen.entered.connect(func(quest_id: String, code: int) -> void:
		if _keypad_client != null:
			_keypad_client.use_quest_object(quest_id, code))
	_keypad_screen.closed.connect(close_all_screens)
	layer.add_child(_keypad_screen)

	_info_screen = InfoTerminalScreen.new(art)
	_info_screen.visible = false
	_info_screen.closed.connect(close_all_screens)
	layer.add_child(_info_screen)

	_welcome_screen = WelcomeScreen.new(art)
	_welcome_screen.visible = false
	_welcome_screen.closed.connect(close_all_screens)
	layer.add_child(_welcome_screen)

	_confirm_screen = ConfirmScreen.new(art)
	_confirm_screen.visible = false
	_confirm_screen.confirmed.connect(func() -> void:
		var then := _on_confirm
		_on_confirm = Callable()
		if then.is_valid():
			then.call())
	_confirm_screen.closed.connect(close_all_screens)
	layer.add_child(_confirm_screen)

	_slot_screen = SlotMachineScreen.new(art)
	_slot_screen.visible = false
	_slot_screen.service_requested.connect(func(action: int, id: String, amount: int, item_id: int) -> void:
		service_requested.emit(action, id, amount, item_id))
	_slot_screen.closed.connect(close_all_screens)
	layer.add_child(_slot_screen)

	_arcade_screen = ArcadeScreen.new(art)
	_arcade_screen.visible = false
	_arcade_screen.closed.connect(close_all_screens)
	_arcade_screen.service_requested.connect(func(action: int, id: String, amount: int, item_id: int) -> void:
		service_requested.emit(action, id, amount, item_id))
	layer.add_child(_arcade_screen)

	_roulette_screen = RouletteScreen.new(art)
	_roulette_screen.visible = false
	_roulette_screen.service_requested.connect(func(action: int, id: String, amount: int, item_id: int) -> void:
		service_requested.emit(action, id, amount, item_id))
	_roulette_screen.closed.connect(close_all_screens)
	layer.add_child(_roulette_screen)

	_sabacc_screen = SabaccScreen.new(art)
	_sabacc_screen.visible = false
	_sabacc_screen.service_requested.connect(func(action: int, id: String, amount: int, item_id: int) -> void:
		service_requested.emit(action, id, amount, item_id))
	_sabacc_screen.closed.connect(close_all_screens)
	layer.add_child(_sabacc_screen)

	_travel_screen = TravelScreen.new(art)
	_travel_screen.visible = false
	_travel_screen.service_requested.connect(func(action: int, id: String, amount: int, item_id: int) -> void:
		service_requested.emit(action, id, amount, item_id))
	_travel_screen.closed.connect(close_all_screens)
	layer.add_child(_travel_screen)

	_structure_screen = StructureScreen.new(art)
	_structure_screen.visible = false
	_structure_screen.closed.connect(close_all_screens)
	_structure_screen.decorate_requested.connect(func(structure: int) -> void:
		close_all_screens()
		decorate_requested.emit(structure))
	_structure_screen.move_requested.connect(func(structure: int) -> void:
		close_all_screens()
		move_requested.emit(structure))
	layer.add_child(_structure_screen)
	_container_screen = ContainerScreen.new(art)
	_container_screen.visible = false
	_container_screen.closed.connect(close_all_screens)
	layer.add_child(_container_screen)
	_stall_screen = VendorStallScreen.new(art)
	_stall_screen.visible = false
	_stall_screen.closed.connect(close_all_screens)
	layer.add_child(_stall_screen)
	_city_quest_screen = CityQuestScreen.new(art)
	_city_quest_screen.visible = false
	_city_quest_screen.closed.connect(close_all_screens)
	_city_quest_screen.waypoint_requested.connect(set_waypoint)
	layer.add_child(_city_quest_screen)

	if world_root != null:
		_scanner = MultiScanner3D.new()
		world_root.add_child(_scanner)


# Battlefront II's sounds (Bf2Audio), for the screens that make any (the slot machine's).
func set_audio(audio: RefCounted) -> void:
	if _slot_screen != null:
		_slot_screen.audio = audio
	if _roulette_screen != null:
		_roulette_screen.audio = audio
	if _sabacc_screen != null:
		_sabacc_screen.audio = audio


func set_crafting(store: Object) -> void:
	_crafting_store = store
	if store != null:
		InstallationPanel.set_books([], store.get_schematics())  # (a factory's presets and what they make)
		InstallationPanel.type_store = store  # (what recipes take a spawn as)
	if _workbench_screen != null:
		_workbench_screen.store = store
		if store != null:
			_static_resources = store.get_resources()
			_workbench_screen.resources = _static_resources
			_resources_version = -1
			_workbench_screen.schematics = store.get_schematics()


func set_catalog(catalog: Array, store: Object, species: String, gender: String, appearance: String) -> void:
	_catalog = catalog
	_store = store
	InstallationPanel.set_books(catalog, [])
	if _qm_screen != null:
		_qm_screen.catalog = catalog
		_qm_screen.store = store
	if _inv_screen != null:
		_inv_screen.catalog = catalog
		_inv_screen.store = store
		_inv_screen.species = species
		_inv_screen.gender = gender
	if _workbench_screen != null:
		_workbench_screen.catalog = catalog
		if store != null and store.has_method("get_dyes"):
			_workbench_screen.dyes = store.get_dyes()
		_inv_screen.appearance_json = appearance
	if _container_screen != null:
		_container_screen.catalog = catalog
	if _stall_screen != null:
		_stall_screen.catalog = catalog
	if _city_quest_screen != null:
		_city_quest_screen.catalog = catalog
	if _loot_screen != null:
		_loot_screen.catalog = catalog
		_loot_screen.store = store
	if _vendor_screen != null:
		_vendor_screen.catalog = catalog
		_vendor_screen.store = store
	if _reward_screen != null:
		_reward_screen.catalog = catalog
	if _quest_screen != null:
		_quest_screen.catalog = catalog
		if store != null and store.has_method("get_reputation_groups"):
			_quest_screen.groups = store.get_reputation_groups()


# The profession roster (SwbfoCharacterStore.get_professions()) and the store
# that knows its level curve.
func set_professions(professions: Array, store: Object) -> void:
	_professions = professions
	if _profession_screen != null:
		_profession_screen.professions = professions
		_profession_screen.store = store
		_profession_screen.cap = int(store.get_perk_cap())
	if _trainer_screen != null:
		_trainer_screen.cap = int(store.get_perk_cap())


func has_ui() -> bool:
	return _terminal_screen != null


# A slot machine, roulette wheel, Sabacc table or arcade game is open (the chat docks
# beside it, and Enter talks).
func is_gambling_open() -> bool:
	return (_slot_screen != null and _slot_screen.visible) \
			or (_arcade_screen != null and _arcade_screen.visible) \
			or (_roulette_screen != null and _roulette_screen.visible) \
			or (_sabacc_screen != null and _sabacc_screen.visible)


# A key for the open Sabacc table (ui/sabacc_screen.gd handle_key): true if it's the
# table's, so the session consumes it (Enter then isn't the chat's, nor Space or 1-4
# a jump or a hotbar's).
func gambling_key(event: InputEvent) -> bool:
	return _sabacc_screen != null and _sabacc_screen.visible and _sabacc_screen.handle_key(event)


func set_gambling_docked(docked: bool) -> void:
	for screen: Control in [_slot_screen, _arcade_screen, _roulette_screen, _sabacc_screen]:
		if screen != null and screen.get("dock_left") != docked:
			screen.set("dock_left", docked)
			screen.queue_redraw()


func is_terminal_open() -> bool:
	return is_any_screen_open()


# The battle UI's spawn or results screen is up: the quest tracker stays off it.
func set_tracker_hidden(hidden: bool) -> void:
	if _hub_hud != null:
		_hub_hud.tracker_hidden = hidden
		_hub_hud.tracker_off = _settings != null and _settings.quest_tracker_hidden


# The notices to stack under the minimap (bug reports 71, 72, 207): [{text,
# color, after}] (ui/hub_hud.gd's status_lines).
func set_status_lines(lines: Array) -> void:
	if _hub_hud != null:
		_hub_hud.status_lines = lines


# The "Press E to ..." bar is up at the bottom middle (the ability bar's
# "Performing" moves up over it).
func is_prompt_up() -> bool:
	return _hub_hud != null and _hub_hud.is_visible_in_tree() and _hub_hud.tooltip != ""


# Who should face the player this frame (see _talk_face): {"entity", "at"},
# or {} once the talk is over (no screen open, its seconds gone) or the
# player has walked off.
func talk_face(delta: float, own: Vector3) -> Dictionary:
	if _talk_face.is_empty():
		return {}
	var at: Vector3 = _talk_face["at"]
	if Vector2(at.x - own.x, at.z - own.z).length() > TALK_REACH * 2.0:
		_talk_face = {}
		return {}
	if is_any_screen_open():
		_talk_face["time"] = maxf(float(_talk_face["time"]), 1.0)
	else:
		_talk_face["time"] = float(_talk_face["time"]) - delta
		if float(_talk_face["time"]) <= 0.0:
			_talk_face = {}
			return {}
	return _talk_face


# Who watches the player perform (bug reports 114 and 115): while they
# perform within an Entertainer gig's area (a terminal gig: its targets name
# who it's for; its waypoint is where they stand), that person: a quest
# person of the name there, else the townsperson standing on the waypoint (a
# trainer's or a shopkeeper's: the town's people go unnamed). {"entity",
# "at"}, or {} when there's none.
const GIG_STANDS := 1.0  # m: how near the gig's waypoint its person stands
func gig_audience(client: Object, performing: bool) -> Dictionary:
	if not performing or client == null or not client.is_spawned():
		return {}
	var own: Vector3 = client.get_presented()["position"]
	for q: Dictionary in ClientLists.dict(client, &"get_quests").get("active", []):
		var names: PackedStringArray = q.get("targets", PackedStringArray())
		var area := float(q.get("area_radius", 0.0))
		if not bool(q.get("mission", false)) or names.is_empty() or area <= 0.0 or not q.has("waypoint"):
			continue
		var center: Vector3 = q["waypoint"]
		if Vector2(own.x - center.x, own.z - center.z).length() > area:
			continue
		for npc: Dictionary in ClientLists.of(client, &"get_quest_npcs"):
			var at: Vector3 = npc["position"]
			if names.has(str(npc["name"])) and Vector2(at.x - center.x, at.z - center.z).length() <= area:
				return {"entity": int(npc["entity"]), "at": at}
		var best := {}
		var best_d := GIG_STANDS
		for r: Dictionary in ClientLists.of(client, &"get_remotes"):
			var at: Vector3 = r["position"]
			var d := Vector2(at.x - center.x, at.z - center.z).length()
			if int(r.get("actor_kind", 0)) == 1 and d <= best_d:
				best = {"entity": int(r["id"]), "at": at}
				best_d = d
		if not best.is_empty():
			return best
	return {}


func is_any_screen_open() -> bool:
	return (_terminal_screen != null and _terminal_screen.visible) \
			or (_qm_screen != null and _qm_screen.visible) \
			or (_inv_screen != null and _inv_screen.visible) \
			or (_loot_screen != null and _loot_screen.visible) \
			or (_vendor_screen != null and _vendor_screen.visible) \
			or (_quest_screen != null and _quest_screen.visible) \
			or (_reward_screen != null and _reward_screen.visible) \
			or (_profession_screen != null and _profession_screen.visible) \
			or (_workbench_screen != null and _workbench_screen.visible) \
			or (_trainer_screen != null and _trainer_screen.visible) \
			or (_bank_screen != null and _bank_screen.visible) \
			or (_keypad_screen != null and _keypad_screen.visible) \
			or (_info_screen != null and _info_screen.visible) \
			or (_welcome_screen != null and _welcome_screen.visible) \
			or (_confirm_screen != null and _confirm_screen.visible) \
			or (_slot_screen != null and _slot_screen.visible) \
			or (_arcade_screen != null and _arcade_screen.visible) \
			or (_roulette_screen != null and _roulette_screen.visible) \
			or (_sabacc_screen != null and _sabacc_screen.visible) \
			or (_travel_screen != null and _travel_screen.visible) \
			or (_structure_screen != null and _structure_screen.visible) \
			or (_container_screen != null and _container_screen.visible) 			or (_stall_screen != null and _stall_screen.visible) \
			or (_city_quest_screen != null and _city_quest_screen.visible) \
			or (_map_screen != null and _map_screen.visible)


func try_open_terminal(client: Object) -> bool:
	if client == null or not client.is_spawned() or not bool(client.get_presented()["alive"]):
		return false  # (the dead use nothing)
	# Of what's in reach, what you're looking at (docs/notes.md: two things
	# side by side, the one you point at).
	var picks := _interact_picks(client)
	var aimed := _aim_pick(client, picks)
	var opened := _use_aimed(client, picks, aimed)
	var cue := _interact_cue(picks, aimed, opened)
	if cue != &"":
		UiSounds.play(cue)
	return opened


# What using `aimed` sounds like (UiSounds): a terminal's, a shop's, a box's,
# or talking to someone; nothing for a quest object or a lift (their notice or
# the ride is the answer).
static func _interact_cue(picks: Dictionary, aimed: String, opened: bool) -> StringName:
	match aimed:
		"recruiter", "terminal", "wb", "cityquest":
			return &"terminal"
		"qm", "vendor", "stall":
			return &"shop"
		"corpse", "container":
			return &"container"
		"service":
			match str((picks["service"] as Dictionary).get("kind", "")):
				"trainer":
					return &"shop" if opened else &"npc"
				"":
					return &""
			return &"terminal"
		"npc":
			return &"npc"
	return &""


func _use_aimed(client: Object, picks: Dictionary, aimed: String) -> bool:
	var quest_object: Dictionary = picks["quest_object"] if aimed == "quest_object" else {}
	if not quest_object.is_empty():
		# A keypad's door asks for its number first (docs/DUNGEONS.md, D2).
		if bool(quest_object.get("keypad", false)) and _keypad_screen != null:
			_keypad_client = client
			_hide_all_screens()
			_keypad_screen.open_keypad(str(quest_object["quest_id"]), str(quest_object.get("name", "Keypad")))
			return true
		client.use_quest_object(str(quest_object["quest_id"]), int(quest_object["index"]))
		return false  # what it did comes back as a notice
	# A quest's item, used on the one it's for (the override chip on the
	# load lifter): instead of talking to them.
	var apply: Dictionary = picks["apply"] if aimed == "apply" else {}
	if not apply.is_empty():
		client.apply_quest_item(str(apply["quest_id"]), int(apply["entity"]))
		return false
	# A lift: up a floor, or down (crouching, or from its top floor).
	var lift: Dictionary = picks["lift"] if aimed == "lift" else {}
	if not lift.is_empty():
		var down := bool(lift["down"]) and (Input.is_action_pressed("crouch") or not bool(lift["up"]))
		if down or bool(lift["up"]):
			service_requested.emit(SERVICE_LIFT, "", -1 if down else 1, 0)
		return false
	# A city ship: aboard from under it, down from where you came aboard
	# (what happened comes back as a notice).
	var ship: Dictionary = picks.get("ship", {}) if aimed == "ship" else {}
	if not ship.is_empty():
		client.structure_request(int(ship["id"]), CITY_SHIP_BOARD, "", 1 if bool(ship["up"]) else 0)
		return false
	# Talking to someone a quest names counts, whatever else they do (the
	# junk dealer buys junk too).
	# (Or the one whose shop or service you're aiming at: the junk dealer.)
	var person: Dictionary = picks["npc"] if aimed == "npc" or _same_spot(picks["npc"], picks.get(aimed, {})) else {}
	# Whoever stands there turns to face us while we talk (talk_face).
	if not person.is_empty():
		_talk_face = {"entity": int(person["entity"]), "at": person["position"], "time": TALK_FACE_SECONDS}
	elif aimed in ["qm", "vendor", "service"] and (picks[aimed] as Dictionary).has("position"):
		_talk_face = {"entity": -1, "at": (picks[aimed] as Dictionary)["position"], "time": TALK_FACE_SECONDS}
	if not person.is_empty():
		# A turn-in waiting with them: this press hands it in, and that's all
		# (talking to them, their offers or shop, takes another press).
		var turning_in := _giver_state(ClientLists.dict(client, &"get_quests"), str(person["name"])) == GIVER_TURNIN
		client.talk_to(int(person["entity"]))
		if turning_in:
			return false
	if _terminal_screen != null and aimed == "recruiter":
		_terminal_screen.visible = true
		_report_opened(client, "war_terminal")
		return true
	var qm: Dictionary = picks["qm"] if aimed == "qm" else {}
	if _qm_screen != null and not qm.is_empty():
		_qm_screen.title = str(qm.get("name", "Quartermaster"))
		_qm_screen.faction = str(qm.get("faction", "neutral"))
		_qm_screen.town = str(qm.get("town", ""))
		_qm_screen.town_name = str(qm.get("town_name", ""))
		_qm_screen.reset_view()
		_qm_screen.visible = true
		_qm_screen.queue_redraw()
		return true
	var service: Dictionary = picks["service"] if aimed == "service" else {}
	if not service.is_empty():
		match str(service["kind"]):
			"trainer":
				# A trainer with Getting Started work for you offers it first;
				# the next press, the training (as a turn-in comes first above).
				if _quest_screen != null and not person.is_empty() \
						and _giver_state(ClientLists.dict(client, &"get_quests"), str(service["name"])) == GIVER_READY:
					_await_offers(client, str(service["name"]))
					return true
				if _trainer_screen != null:
					_sync_screen_data(client)
					_trained_by = str(service["name"])
					_trainer_screen.trainer_name = _trained_by
					_trainer_screen.professions = _professions_of(str(service.get("detail", "")))
					_trainer_client = client
					_trainer_entity = int(person["entity"]) if not person.is_empty() else -1
					var gives := not person.is_empty() and (bool(person.get("giver", false)) \
							or _giver_state(ClientLists.dict(client, &"get_quests"), _trained_by) != GIVER_DONE)
					_trainer_screen.quests = "Quests" if gives else ""
					_trainer_shop = _shop_with(client, service)
					_trainer_screen.shop = "Starships" if not _trainer_shop.is_empty() else ""
					_trainer_screen.open_trainer()
					return true
			"bank":
				if _bank_screen != null:
					_sync_screen_data(client)
					_bank_screen.open_bank(str(service["name"]))
					return true
			"bazaar", "newsnet", "gambling", "data_terminal":
				if str(service["kind"]) == "bazaar" and bazaar_opener.is_valid() and bool(bazaar_opener.call(client,
						str(service.get("detail", service.get("name", "Galactic Bazaar"))))):
					return true
				# A slot machine plays (the Lugjack), a roulette wheel (the
				# Jubilee Wheel) and a Sabacc table.
				if str(service["kind"]) == "gambling" and str(service["name"]).contains("Slot") \
						and _slot_screen != null and client.has_method("get_slot_machine"):
					_slot_screen.credits = int(client.get_player_status().get("credits", 0))
					_slot_screen.open_machine(str(service["name"]), str(service.get("detail", "")),
							client.get_slot_machine(), client.get_slot_spin())
					return true
				if str(service["kind"]) == "gambling" and str(service["name"]).contains("Arcade") \
						and _arcade_screen != null and client.has_method("get_arcade"):
					_arcade_screen.credits = int(client.get_player_status().get("credits", 0))
					_arcade_screen.state = client.get_arcade()
					_arcade_screen.open_cabinet(str(service["name"]), str(service.get("detail", "")))
					return true
				if str(service["kind"]) == "gambling" and str(service["name"]).contains("Roulette") \
						and _roulette_screen != null and client.has_method("get_roulette_wheel"):
					_roulette_screen.credits = int(client.get_player_status().get("credits", 0))
					_roulette_screen.open_wheel(str(service["name"]), str(service.get("detail", "")),
							client.get_roulette_wheel(), client.get_roulette_spin())
					return true
				if str(service["kind"]) == "gambling" and str(service["name"]).contains("Sabacc") \
						and _sabacc_screen != null and client.has_method("get_sabacc"):
					_sabacc_screen.catalog = _catalog
					_sabacc_screen.inventory = client.get_inventory()
					_sabacc_screen.state = client.get_sabacc()
					_sabacc_screen.open_table(str(service["name"]))
					return true
				if _info_screen != null:
					_info_screen.open_terminal(str(service["kind"]), str(service["name"]), str(service.get("detail", "")))
					_report_opened(client, str(service["kind"]))
					return true
			"travel", "starport", "camp_travel":
				if _travel_screen != null:
					# The planet's shuttleports and starports; from a starport,
					# other planets' too (Stage 13). A zone's camp flights go
					# only among themselves (T9, the Quarantine Zone).
					var points: Array = []
					var camps := str(service["kind"]) == "camp_travel"
					for v: Dictionary in client.get_vendors():
						var kind := str(v["kind"])
						if camps:
							if kind == "camp_travel":
								points.append(v)
						elif kind == "travel" or kind == "starport":
							points.append(v)
						elif kind == "travel_offworld" and str(service["kind"]) == "starport":
							points.append(v)
					var status: Dictionary = client.get_player_status()
					_travel_screen.planet_control = client.get_specialist().get("planet_control", [])  # (bug report 127)
					_travel_screen.open_travel(str(service["name"]), points, int(status.get("credits", 0)))
					return true
			"structure":
				if _structure_screen != null:
					_structure_door = service["position"]
					_structure_screen.open_structure(client, int(service["structure"]), str(service["name"]))
					return true
			"clinic":
				service_requested.emit(5, "", 0, 0)
			"cloning":
				service_requested.emit(6, "", 0, 0)
		return false  # (a clinic and a cloning terminal answer with a notice)
	var vendor: Dictionary = picks["vendor"] if aimed == "vendor" else {}
	if _vendor_screen != null and not vendor.is_empty():
		_sync_screen_data(client)
		_vendor_screen.open_vendor(str(vendor.get("name", "Vendor")), str(vendor.get("kind", "gear_vendor")))
		return true
	var box: Dictionary = picks["container"] if aimed == "container" else {}
	if _container_screen != null and not box.is_empty():
		_container_screen.open_container(client, int(box["structure"]), int(box["piece"]), str(box["name"]))
		return true
	var stall: Dictionary = picks["stall"] if aimed == "stall" else {}
	if _stall_screen != null and not stall.is_empty():
		_stall_screen.open_vendor(client, int(stall["structure"]), int(stall["piece"]), str(stall["name"]))
		return true
	var city_quests: Dictionary = picks.get("cityquest", {}) if aimed == "cityquest" else {}
	if _city_quest_screen != null and not city_quests.is_empty():
		_city_quest_screen.waypoint = _own_waypoint.duplicate()
		_city_quest_screen.open_terminal(client, int(city_quests["structure"]), int(city_quests["piece"]),
				str(city_quests["name"]))
		return true
	var wb: Dictionary = picks["wb"] if aimed == "wb" else {}
	if _workbench_screen != null and not wb.is_empty():
		_sync_screen_data(client)
		_workbench_screen.open_screen(str(wb.get("kind", "general")), str(wb.get("name", "Workbench")))
		return true
	if _quest_screen != null and not person.is_empty() and bool(person.get("giver", false)):
		_await_offers(client, str(person["name"]))
		_offers_from_person = true
		return true
	var mission_terminal: Dictionary = picks["terminal"] if aimed == "terminal" else {}
	if _quest_screen != null and not mission_terminal.is_empty():
		# Its missions: a general terminal's lairs and camps, a profession
		# terminal's jobs (bounties, hunts, gigs, orders, faction orders).
		if int(mission_terminal.get("piece", 0)) != 0:  # (a player city's)
			client.use_city_mission_terminal(int(mission_terminal["structure"]), int(mission_terminal["piece"]))
		else:
			client.use_mission_terminal(int(mission_terminal["index"]))
		_await_offers(client, str(mission_terminal["name"]))
		_offers_from_person = false
		return true
	if not person.is_empty():
		return false  # talked: what it did comes back as a notice
	var corpse: Dictionary = picks["corpse"] if aimed == "corpse" else {}
	if _loot_screen != null and not corpse.is_empty():
		_loot_screen.corpse = corpse
		_loot_screen.feedback = ""
		_loot_screen.visible = true
		_loot_screen.queue_redraw()
		return true
	return false


func is_loot_open() -> bool:
	return _loot_screen != null and _loot_screen.visible


func loot_all_and_harvest(_client: Object) -> void:
	if _loot_screen == null or not _loot_screen.visible:
		return
	var cid := int(_loot_screen.corpse.get("entity_id", 0))
	if cid > 0:
		if not (_loot_screen.corpse.get("items", []) as Array).is_empty():
			loot_taken.emit(cid, -1)
		# (A humanoid leaves nothing to harvest: its gear's the salvage.)
		if int(_loot_screen.corpse.get("remains", 0)) != 0:
			corpse_harvested.emit(cid)
	close_all_screens()


func show_local_notice(msg: String) -> void:
	_push_feed(msg)


# Shows `msg` as a popup if it's one of POPUP_NOTICES. Returns whether it was.
func _popup_for(msg: String) -> bool:
	# (Several notices in one tick share a line, "  |  " between them: the
	# popup's own, the rest to the feed.)
	var parts := msg.split("  |  ")
	for i in parts.size():
		for start: String in POPUP_NOTICES:
			if parts[i].begins_with(start):
				var what: Array = POPUP_NOTICES[start]
				_popup = {"title": what[0], "text": what[1] if str(what[1]) != "" else parts[i]}
				_popup_time = float(what[2]) if what.size() > 2 else POPUP_SECONDS  # (a long one: longer)
				var rest := parts.duplicate()
				rest.remove_at(i)
				if not rest.is_empty():
					_push_feed("  |  ".join(rest))
				return true
	return false


func _push_feed(msg: String) -> void:
	UiSounds.play(UiSounds.for_notice(msg, &"feed"))
	_feed.append({"text": msg, "time": FEED_SECONDS})
	while _feed.size() > FEED_MOST:
		_feed.pop_front()


# A battle's outcome keeps the big headline; everything else goes in the feed.
static func _is_outcome(msg: String) -> bool:
	for outcome in ["Victory ", "Defeat ", "Draw "]:
		if msg.begins_with(outcome):
			return true
	return false


# Profession experience and credits gained since last seen, gathered into
# floaters (see _gains).
func _watch_gains(client: Object, delta: float) -> void:
	var names := {}
	for d: Dictionary in _professions:
		names[str(d.get("id", ""))] = str(d.get("name", d.get("id", "")))
	for p: Dictionary in client.get_professions():
		var id := str(p.get("id", ""))
		var xp := int(p.get("xp", 0))
		if _prof_xp.has(id) and xp > int(_prof_xp[id]):
			_gain("xp:" + id, xp - int(_prof_xp[id]))
		_prof_xp[id] = xp
	var credits := int(client.get_player_status().get("credits", 0))
	# (At a slot machine, a roulette wheel or a Sabacc table the game tells
	# what it paid, when it's over: a floater would tell it first.)
	var at_slots := _slot_screen != null and _slot_screen.visible \
			or _roulette_screen != null and _roulette_screen.visible \
			or _sabacc_screen != null and _sabacc_screen.visible
	if _last_credits >= 0 and credits > _last_credits and not at_slots:
		_gain("credits", credits - _last_credits)
	_last_credits = credits
	for key: String in _gains.keys():
		var g: Dictionary = _gains[key]
		g["quiet"] = float(g["quiet"]) + delta
		g["age"] = float(g["age"]) + delta
		if float(g["quiet"]) >= GAIN_GATHER or float(g["age"]) >= GAIN_GATHER * 3.0:
			if key == "credits":
				_floaters.append({"text": "+%d Cr" % int(g["amount"]), "color": Color(1.0, 0.85, 0.35), "age": 0.0})
			else:
				var id := key.substr(3)
				_floaters.append({"text": "+%d %s XP" % [int(g["amount"]), str(names.get(id, id.capitalize()))],
						"color": Color(0.55, 0.85, 1.0), "age": 0.0})
			_gains.erase(key)
	for f: Dictionary in _floaters:
		f["age"] = float(f["age"]) + delta
	_floaters = _floaters.filter(func(f: Dictionary) -> bool: return float(f["age"]) < GAIN_SECONDS)


func _gain(key: String, amount: int) -> void:
	var g: Dictionary = _gains.get(key, {"amount": 0, "quiet": 0.0, "age": 0.0})
	g["amount"] = int(g["amount"]) + amount
	g["quiet"] = 0.0
	_gains[key] = g


# A new character's welcome (welcome_screen.gd): a few seconds into its first
# time in Mos Eisley with no quest taken or done yet, once a character on
# this machine (WELCOMED_FILE remembers whom), and never over another screen.
func _maybe_welcome(client: Object, delta: float) -> void:
	if _welcome_screen == null or character_name == "" or _welcome_wait < 0.0:
		return
	_welcome_wait += delta
	if _welcome_wait < 3.0 or is_any_screen_open():
		return
	_welcome_wait = -1.0  # (decided, for this session)
	var seen := ConfigFile.new()
	seen.load(WELCOMED_FILE)
	if seen.has_section_key("welcomed", character_name):
		return
	var quests: Dictionary = ClientLists.dict(client, &"get_quests")
	var fresh: bool = (quests.get("active", []) as Array).is_empty() and (quests.get("completed", []) as Array).is_empty()
	var near_ilsa := false
	for npc: Dictionary in ClientLists.of(client, &"get_quest_npcs"):
		near_ilsa = near_ilsa or str(npc["name"]) == "Ilsa Marn"
	if not fresh or not near_ilsa:
		return  # (a veteran, or somewhere other than Mos Eisley)
	seen.set_value("welcomed", character_name, true)
	seen.save(WELCOMED_FILE)
	_hide_all_screens()
	_welcome_screen.open_welcome()


# A yes-or-no question over everything else (ConfirmScreen); `on_yes` is
# called if Yes is picked. The caller frees the mouse.
func open_confirm(title: String, message: String, yes_label: String, on_yes: Callable) -> void:
	_hide_all_screens()
	_on_confirm = on_yes
	_confirm_screen.open_confirm(title, message, yes_label)


# The professions a player sees (the planner's): not one with an Unlock
# quest (the Force, docs/JEDI.md) till it's open to them, so a new player
# isn't shown it (the user's rule, 2026-12-16). Open: its pool is there
# (the Force is the only one with an Unlock).
func _shown_professions(client: Object) -> Array:
	var open := float((client.get_presented() as Dictionary).get("max_force", 0.0)) > 0.0
	var out: Array = []
	for p: Dictionary in _professions:
		if open or str(p.get("unlock", "")) == "":
			out.append(p)
	return out


# The professions' defs for a trainer's `detail` (their ids, comma-separated).
func _professions_of(ids: String) -> Array:
	var wanted := ids.split(",", false)
	var out: Array = []
	for id: String in wanted:
		for p: Dictionary in _professions:
			if str(p.get("id", "")) == id.strip_edges():
				out.append(p)
	return out


# The trainer screen's Quests button: the trainer's quests, as talking to a
# giver who isn't a trainer opens them. It talks to them again: the press
# that opened the trainer screen was answered while it was open, and the
# offers wait for a new answer (else "Asking..." for ever).
# A trainer's own shop, where one stands with them (a flight instructor's
# starships, a ship_dealer: docs/SHIPS.md Part 7), opened from their screen.
var _trainer_shop := {}


func _shop_with(client: Object, service: Dictionary) -> Dictionary:
	var at: Vector3 = service["position"]
	for v: Dictionary in _near_list(client, &"get_vendors"):
		var p: Vector3 = v["position"]
		if str(v["kind"]) == "ship_dealer" and Vector2(p.x - at.x, p.z - at.z).length() < 1.0:
			return v
	return {}


func _open_trainer_shop() -> void:
	if _trainer_client != null and _vendor_screen != null and not _trainer_shop.is_empty():
		_hide_all_screens()
		_sync_screen_data(_trainer_client)
		_vendor_screen.open_vendor(str(_trainer_shop.get("name", "Starships")), "ship_dealer")


func _open_trainer_quests() -> void:
	if _trainer_client != null and _quest_screen != null:
		if _trainer_entity >= 0:
			_trainer_client.talk_to(_trainer_entity)
		_await_offers(_trainer_client, _trained_by)
		_offers_from_person = true


func _await_offers(client: Object, from: String) -> void:
	_hide_all_screens()
	_offer_serial = int(ClientLists.dict(client, &"get_quests").get("offer_serial", 0))
	_offer_at = client.get_presented()["position"]
	_quest_screen.player_position = _offer_at
	_quest_screen.open_offers(from)


# Tells the server a screen was opened, for Getting Started's "open the
# map" steps (it counts only the screens it knows); a screen with a light in
# the status panel puts out what waited for it to be opened.
func _report_opened(client: Object, screen: String) -> void:
	screen_opened(screen)
	if client != null and client.has_method("report_screen_opened"):
		client.report_screen_opened(screen)


# Shift+L: hides or shows the quest tracker's panel (the markers in the world
# and the arrow stay), kept in the settings; says which in the feed. True if
# the tracker is shown now.
func toggle_quest_tracker() -> bool:
	if _settings == null:
		return true
	_settings.quest_tracker_hidden = not _settings.quest_tracker_hidden
	_settings.save_file()
	if _hub_hud != null:
		_hub_hud.tracker_off = _settings.quest_tracker_hidden
		_hub_hud.queue_redraw()
	var key := _key_name("quest_tracker")
	show_local_notice(("Quest tracker hidden (%s to show it)" if _settings.quest_tracker_hidden
			else "Quest tracker shown (%s to hide it)") % key)
	return not _settings.quest_tracker_hidden


# Opens or closes the quest log; true if it's open now.
func toggle_quest_log(client: Object) -> bool:
	if _quest_screen == null or client == null or not client.is_spawned():
		return false
	if _quest_screen.visible and _quest_screen.mode == "log":
		close_all_screens()
		return false
	close_all_screens()
	_sync_quests(client)
	_sync_statistics(client)
	_quest_screen.open_log()
	UiSounds.play(&"open")
	_report_opened(client, "log")
	return true


# Opens or closes the profession planner; true if it's open now.
func toggle_professions(client: Object) -> bool:
	if _profession_screen == null or client == null or not client.is_spawned():
		return false
	if _profession_screen.visible:
		close_all_screens()
		return false
	close_all_screens()
	_sync_screen_data(client)
	_profession_screen.professions = _shown_professions(client)
	_profession_screen.open_screen()
	UiSounds.play(&"open")
	_report_opened(client, "professions")
	return true


func toggle_inventory(client: Object) -> bool:
	if _inv_screen == null or client == null or not client.is_spawned():
		return false
	if _inv_screen.visible:
		close_all_screens()
		return false
	close_all_screens()
	_inv_client = client
	_sync_screen_data(client)
	_inv_screen.open_screen()
	UiSounds.play(&"container")
	_report_opened(client, "inventory")
	return true


# Opens or closes the map; true if it's open now.
func toggle_map(client: Object) -> bool:
	if _map_screen == null or client == null or not client.is_spawned():
		return false
	if _map_screen.visible:
		close_all_screens()
		return false
	close_all_screens()
	var own: Dictionary = client.get_presented()
	_map_screen.title = map_title
	_map_screen.planet = map_planet
	_map_screen.floor_plan = map_floor_plan
	_map_screen.player_position = own["position"]
	_map_screen.player_yaw = float(own.get("yaw", 0.0))
	var cities: Array = map_cities(client)
	_map_screen.cities = cities
	_map_screen.towns = map_towns(client, cities)
	_map_screen.places = map_places(client, Vector2.ZERO, 0.0, true, cities)
	# Your friends here (docs/SOCIAL.md: friends both ways), marked and named.
	_map_screen.places.append_array(map_friends(client))
	# The open world's city battle (docs/CITY_BATTLES.md): ringed on the map,
	# and listed with the battle terminals.
	var city: Dictionary = client.get_city_battle() if client.has_method("get_city_battle") else {}
	_map_screen.city_battle = city
	_map_screen.own_side = int(client.get_player_status().get("pvp_side", -1))
	# Who holds each planet, and whose buffs you have (bug report 127).
	var spec: Dictionary = client.get_specialist() if client.has_method("get_specialist") else {}
	_map_screen.planet_control = spec.get("planet_control", [])
	_map_screen.planet_buffed = WorldMapScreen.GalaxyControl.buffed(spec)
	if not city.is_empty():
		_map_screen.places.append({"position": city["center"], "name": WorldMapScreen.battle_label(city),
				"kind": "battle", "color": WorldMapScreen.BATTLE, "always": true})
	# None on: where and when the next one is (bug report 24).
	var next: Dictionary = client.get_next_city_battle() \
			if city.is_empty() and client.has_method("get_next_city_battle") else {}
	_map_screen.next_city_battle = next
	if not next.is_empty():
		_map_screen.places.append({"position": next["center"], "name": WorldMapScreen.next_battle_label(next),
				"kind": "battle", "color": WorldMapScreen.BATTLE, "always": true})
	var quest := tracked_quest(client)
	_map_screen.waypoint = {"position": quest["waypoint"], "name": str(quest.get("title", ""))} \
			if quest.has("waypoint") else {}
	_map_screen.own_waypoint = _own_waypoint.duplicate()
	_map_screen.open_map()
	UiSounds.play(&"open")
	_report_opened(client, "map")
	return true


# The hub's places for the map: shops (vendors, quartermasters), quest
# givers (bright when they've work for you) and terminals (missions, the war
# terminal), and workbenches. With a `reach`, only those within it (m) of
# `near` (game x z); without `quests_too`, no quest givers or mission
# terminals (the radar lists its own).
# (With `cities`, map_cities': an unregistered city's service points
# aren't on the planetary map, H8g.)
# While a city battle's on, the town's people and terminals in its area are
# gone (in_war_zone; docs/CITY_BATTLES.md: the server hides them, the client
# the terminal props and the quest givers' chevrons), and so are their
# places: they aren't on the map or the radar until it's over (admin report
# 374: "the npcs and terminals that dissapear for the battle remain in the
# minimap").
func map_places(client: Object, near := Vector2.ZERO, reach := 0.0, quests_too := true, cities: Array = []) -> Array:
	var out: Array = []
	var far := func(at: Vector3) -> bool:
		return (reach > 0.0 and Vector2(at.x, at.z).distance_squared_to(near) > reach * reach) or in_war_zone(at)
	for v: Dictionary in ClientLists.of(client, &"get_vendors"):
		if str(v["kind"]) == "travel_offworld" or str(v["kind"]) == "ship_dealer" or far.call(v["position"]):
			continue  # another planet's starport (Stage 13), out of reach, or a trainer's shop (theirs on the map)
		if _in_unregistered_city(v["position"], cities):
			continue
		if is_shop(str(v["kind"])):
			out.append({"position": v["position"], "name": str(v["name"]), "kind": "shop", "color": WorldMapScreen.SHOP})
		else:
			out.append({"position": v["position"], "name": str(v["name"]), "kind": "service", "color": WorldMapScreen.TERMINAL})
	for q: Dictionary in ClientLists.of(client, &"get_quartermasters"):
		if not far.call(q["position"]):
			out.append({"position": q["position"], "name": str(q["name"]), "kind": "shop", "color": WorldMapScreen.SHOP})
	var quests: Dictionary = ClientLists.dict(client, &"get_quests") if quests_too else {}
	for npc: Dictionary in ClientLists.of(client, &"get_quest_npcs") if quests_too else []:
		if bool(npc.get("giver", false)) and not far.call(npc["position"]):
			var state := _giver_state(quests, str(npc["name"]))
			if state != GIVER_DONE:
				var c := _giver_color(quests, str(npc["name"]), state, WorldMapScreen.QUEST)
				out.append({"position": npc["position"], "name": str(npc["name"]), "kind": "quest", "color": c})
	for wb: Dictionary in ClientLists.of(client, &"get_workbenches"):
		if not far.call(wb["position"]):
			out.append({"position": wb["position"], "name": str(wb["name"]), "kind": "craft", "color": WorldMapScreen.CRAFT})
	for r: Dictionary in ClientLists.of(client, &"get_recruiters"):
		if not far.call(r["position"]):
			out.append({"position": r["position"], "name": str(r["name"]), "kind": "battle", "color": WorldMapScreen.BATTLE})
	for t: Dictionary in ClientLists.of(client, &"get_mission_terminals") if quests_too else []:
		if not far.call(t["position"]):
			out.append({"position": t["position"], "name": str(t["name"]), "kind": "terminal", "color": _mission_terminal_color(str(t.get("kind", "general")))})
	return out


# Your friends on this planet's map (docs/SOCIAL.md; SwbfoClient.get_social):
# those the server shows you (friends both ways, here, not cloaked, not
# someone you could fight just now), as the map's places, listed first.
# With a `reach`, only those within it (m) of `near` (game x z).
func map_friends(client: Object, near := Vector2.ZERO, reach := 0.0) -> Array:
	var out: Array = []
	var social: Dictionary = client.get_social() if client != null and client.has_method("get_social") else {}
	for f: Dictionary in social.get("friends", []):
		if not bool(f.get("shown", false)) or not f.has("position"):
			continue
		var at: Vector3 = f["position"]
		if reach > 0.0 and Vector2(at.x, at.z).distance_squared_to(near) > reach * reach:
			continue
		out.append({"position": at, "name": str(f.get("name", "")), "kind": "friend",
				"color": WorldMapScreen.FRIEND, "always": true})
	return out


# The planet's players' cities (H8g; SwbfoClient.get_cities), for the map.
func map_cities(client: Object) -> Array:
	return client.get_cities() if client != null and client.has_method("get_cities") else []


# Whether a point is within the limits of a city that isn't registered.
static func _in_unregistered_city(at: Vector3, cities: Array) -> bool:
	for c: Dictionary in cities:
		if bool(c.get("registered", false)):
			continue
		var p: Vector3 = c["position"]
		var r := float(c.get("radius", 0.0))
		if Vector2(at.x - p.x, at.z - p.z).length_squared() <= r * r:
			return true
	return false


# The planet's towns for the map: each named by its travel points (a
# shuttleport's or starport's Detail is its town), at their middle. (A
# city's shuttleport names its city: cities are named on their own, H8g.)
func map_towns(client: Object, cities: Array = []) -> Array:
	var city_names := {}
	for c: Dictionary in cities:
		city_names[str(c.get("name", ""))] = true
	var sums := {}  # name -> [position sum, count]
	for v: Dictionary in client.get_vendors():
		var kind := str(v.get("kind", ""))
		var name := str(v.get("detail", ""))
		if (kind != "travel" and kind != "starport") or name == "" or city_names.has(name):
			continue
		if not sums.has(name):
			sums[name] = [Vector3.ZERO, 0]
		sums[name][0] += v["position"]
		sums[name][1] += 1
	var out: Array = []
	for name: String in sums:
		out.append({"name": name, "position": sums[name][0] / float(sums[name][1])})
	return out


func toggle_scanner() -> bool:
	if _scanner == null:
		return false
	var on := _scanner.toggle()
	if not on and _hub_hud != null:
		_hub_hud.scanner = {}
	return on


# Whether `at` (viewport pixels) is over the scanner's spawn list while the
# cursor is free: the list takes the mouse there (it scrolls).
func over_scanner_list(at: Vector2) -> bool:
	return _hub_hud != null and _hub_hud.is_visible_in_tree() and _hub_hud.over_spawn_list(at - _hub_hud.global_position)


# Whether `at` (viewport pixels) is over what the world's HUD takes clicks on
# while the cursor is free: the scanner's spawn list, the status panel's
# loadout boxes and lights (a click there isn't one that takes the mouse back).
func over_hud_controls(at: Vector2) -> bool:
	return _hub_hud != null and _hub_hud.is_visible_in_tree() and _hub_hud._has_point(at - _hub_hud.global_position)


# Where the left rail (the status panel, the comm window, the notices) ends
# on screen, pixels (0: nothing of it drawn): the group list starts under it.
func rail_bottom() -> float:
	var end := 0.0
	for hud: HubHud in [_hub_hud, _feed_hud]:
		if hud != null and hud.is_visible_in_tree():
			end = maxf(end, hud.rail_end)
	return end


# What the buffs' rows at the top keep clear of (HubHud.keep_clear, both HUDs').
func keep_clear() -> Dictionary:
	var left: Array[Rect2] = []
	var right: Array[Rect2] = []
	for hud: HubHud in [_hub_hud, _feed_hud]:
		if hud != null:
			var kept: Dictionary = hud.keep_clear()
			left.append_array(kept["left"])
			right.append_array(kept["right"])
	return {"left": left, "right": right}


func is_scanner_active() -> bool:
	return _scanner != null and _scanner.active


# What's at the bottom that the scanner's panels keep clear of (the
# companion's frame, the chat: Rect2s in pixels), and where those panels
# began when last drawn (pixels; 0: not shown). Bug report 149.
func set_scanner_covers(covers: Array) -> void:
	if _hub_hud != null:
		_hub_hud.scanner_covers = covers


func scanner_cover_top() -> float:
	if _hub_hud == null or not _hub_hud.is_visible_in_tree() or _hub_hud.scanner.is_empty():
		return 0.0
	return _hub_hud.scanner_top


# The scanner as the input sends it (MoveInput::scanner): 0 away, else 1 +
# its mode (MultiScanner3D.MODES), held in the hand instead of the weapon.
func scanner_code() -> int:
	if not is_scanner_active():
		return 0
	return posmod(_scanner.mode_index, MultiScanner3D.MODES.size()) + 1


func cycle_scanner(step: int) -> void:
	if _scanner != null and _scanner.active:
		_scanner.cycle(step)


# The Pin Resource key: the scanner's mode's next resource pinned (or none).
func pin_scanner(client: Object) -> void:
	if _scanner == null or not _scanner.active or client == null:
		return
	var r: Dictionary = _scanner.cycle_pin(client)
	if r.is_empty():
		show_local_notice("Scanner: unpinned, reading the best %s here." % _scanner.current_mode_label().to_lower())
	elif bool(r.get("generator", false)):
		show_local_notice("Scanner pinned: %s (generators harvest it: find a spot for one)." % str(r.get("name", "")))
	else:
		# (What recipes take it as: "Copper / Non-Ferrous Metal / Metal", docs/MATERIALS.md.)
		var types := _scanner.type_line(_crafting_store, r)
		show_local_notice("Scanner pinned: %s%s." % [str(r.get("name", "")), (" (%s)" % types) if types != "" else ""])
	# A Prospector's Eye hat (docs/TAILORING.md): a wide survey, its
	# richest spot a waypoint.
	if not bool(r.get("generator", false)) and _wears_garb(client, "prospector_eye"):
		var at: Vector3 = client.get_presented()["position"]
		var wide: Dictionary = client.scan_terrain(_scanner.current_mode(), at.x, at.z, PROSPECT_RADIUS, 33,
				_scanner.pinned_id())
		if not wide.is_empty() and wide.has("peak_x"):
			var peak := Vector3(float(wide["peak_x"]), at.y, float(wide["peak_z"]))
			var what := str(wide.get("resource_name", _scanner.current_mode_label()))
			set_waypoint(peak, "Richest %s" % what)
			show_local_notice("Prospector's Eye: the richest %s within %d m is %d m off: waypoint set." %
					[what, int(PROSPECT_RADIUS), roundi(Vector2(at.x, at.z).distance_to(Vector2(peak.x, peak.z)))])


# Whether the active loadout's worn gear gives a trade garb effect.
func _wears_garb(client: Object, garb: String) -> bool:
	var active := int(client.get_player_status().get("active_loadout", 0))
	for lo: Dictionary in client.get_character_loadouts():
		if int(lo.get("slot_index", -1)) == active:
			return _garb_worn(client.get_inventory(), lo).has(garb)
	return false


func extract_scanner(client: Object) -> bool:
	if _scanner == null or not _scanner.active or client == null or not client.is_spawned():
		return false
	if _scanner.extract_cooldown > 0.0:
		return false
	client.gather_extract(_scanner.current_mode(), _scanner.pinned_id())
	_scanner.extract_cooldown = 0.4  # (the server takes its own time: it is a few seconds, standing still)
	return true


func close_terminal() -> void:
	# The inventory's Copy From chooser or Salvage question, or the
	# workbench's Salvage question, goes first, then the screen.
	if _inv_screen != null and _inv_screen.visible and _inv_screen.close_popup():
		return
	if _workbench_screen != null and _workbench_screen.visible and _workbench_screen.close_popup():
		return
	close_all_screens()


# A Civic Office robe's City page (docs/TAILORING.md): the hall's screen,
# opened from the datapad anywhere in its city (no door to walk off from).
func open_city_page(client: Object, hall: int, city: String) -> void:
	if _structure_screen == null or client == null:
		return
	_hide_all_screens()
	_structure_door = Vector3.INF
	_structure_screen.open_structure(client, hall, "%s City Hall" % city)


func close_all_screens() -> void:
	var inventory := _inv_screen != null and _inv_screen.visible
	if _hide_all_screens():
		UiSounds.play(&"container_close" if inventory else &"close")
		terminal_closed.emit()


# One screen swapped for another (the trainer's Quests, the inventory's
# vault): the mouse stays free, so no terminal_closed (it would capture it
# under the screen that opens next). True if one was open.
func _hide_all_screens() -> bool:
	var was_open := is_any_screen_open()
	if _terminal_screen != null:
		_terminal_screen.visible = false
	if _qm_screen != null:
		_qm_screen.visible = false
	if _inv_screen != null and _inv_screen.visible:
		_inv_screen.close_screen()
	if _loot_screen != null:
		_loot_screen.visible = false
	if _vendor_screen != null:
		_vendor_screen.visible = false
	if _quest_screen != null:
		_quest_screen.visible = false
	if _reward_screen != null:
		_reward_screen.visible = false
	if _profession_screen != null:
		_profession_screen.visible = false
	if _workbench_screen != null:
		_workbench_screen.visible = false
	if _map_screen != null and _map_screen.visible:
		_map_screen.close_map()
	if _trainer_screen != null:
		_trainer_screen.visible = false
	if _bank_screen != null:
		_bank_screen.visible = false
	if _keypad_screen != null:
		_keypad_screen.visible = false
	if _info_screen != null:
		_info_screen.visible = false
	if _welcome_screen != null:
		_welcome_screen.visible = false
	if _confirm_screen != null:
		_confirm_screen.visible = false
	if _slot_screen != null:
		_slot_screen.visible = false
	if _arcade_screen != null:
		_arcade_screen.visible = false
	if _roulette_screen != null:
		_roulette_screen.visible = false
	if _sabacc_screen != null and _sabacc_screen.visible:
		_sabacc_screen.close_table()  # (gets up from the table)
		_sabacc_screen.visible = false
	if _travel_screen != null:
		_travel_screen.visible = false
	if _structure_screen != null and _structure_screen.visible:
		_structure_screen.close_screen()
	if _container_screen != null and _container_screen.visible:
		_container_screen.close_screen()
	if _stall_screen != null and _stall_screen.visible:
		_stall_screen.close_screen()
	if _city_quest_screen != null and _city_quest_screen.visible:
		_city_quest_screen.close_screen()
	_offer_serial = -1
	return was_open


func clear_recruiters() -> void:
	for key: String in _holo_anchors.keys():
		if _holograms != null:
			_holograms.forget(key.hash())
		if is_instance_valid(_holo_anchors[key]):
			(_holo_anchors[key] as Node).queue_free()
	_holo_anchors.clear()
	_over_roofs.clear()
	_over_props.clear()
	_waypoint_ground.clear()
	for node: Node in _recruiter_nodes:
		if is_instance_valid(node):
			node.queue_free()
	_recruiter_nodes.clear()
	_bare_recruiters.clear()
	_recruiters_added = false
	for entry: Dictionary in _corpse_nodes.values():
		for k in ["icon", "label"]:
			var n: Variant = entry.get(k)
			if n is Node and is_instance_valid(n):
				(n as Node).queue_free()
	_corpse_nodes.clear()
	for node: Node in _marker_nodes.values():
		if is_instance_valid(node):
			node.queue_free()
	_marker_nodes.clear()
	for node: Node in _quest_object_nodes.values():
		if is_instance_valid(node):
			node.queue_free()
	_quest_object_nodes.clear()
	_quest_object_floors.clear()
	_quest_object_yaws.clear()
	for entry: Dictionary in _target_nodes.values():
		var r: Variant = entry.get("root")
		if r is Node and is_instance_valid(r):
			(r as Node).queue_free()
	_target_nodes.clear()
	# (Another world's places: what was near, on the radar and wearing a
	# hologram is looked through again at once.)
	_near.clear()
	_near_until = 0
	_radar = []
	_radar_until = 0
	_holo_wait = 0.0


func on_world_arrived() -> void:
	clear_recruiters()
	close_all_screens()
	_notice_id = 0
	_inv_counts = {}  # (what's carried read afresh: no light for the new world's first look)
	_inv_rev = -1
	_mat_seen = false
	_mat_rev = -1


# The War Terminals: each gets a hologram, as the world's other places do (a
# starfighter for space battles, the Republic's and Empire's insignia spliced
# for the rest), over the Galaxies terminal the city draws for most, or about
# a terminal's height where it draws none.
func add_recruiters(client: Object, world: Node3D) -> void:
	if _recruiters_added or client == null or world == null:
		return
	var recruiters: Array = client.get_recruiters()
	if recruiters.is_empty():
		return
	_recruiters_added = true
	_bare_recruiters.append_array(recruiters)


# Keys 1 and 2 at an open battle terminal: a side of the era it shows.
func terminal_pick(n: int) -> void:
	if _terminal_screen != null and _terminal_screen.visible:
		_terminal_screen.pick(n)


# What's in reach to use, by kind (each kind's own pick, the one aimed at).
func _interact_picks(client: Object) -> Dictionary:
	var picks := {"quest_object": at_quest_object(client), "apply": at_apply_target(client), "lift": at_lift(client),
			"ship": at_city_ship(client),
			"recruiter": at_recruiter(client), "qm": at_quartermaster(client), "service": at_service(client),
			"vendor": at_vendor(client), "wb": at_workbench(client), "npc": at_quest_npc(client),
			"terminal": at_mission_terminal(client), "corpse": at_lootable_corpse(client),
			"container": at_container(client), "stall": at_player_vendor(client),
			"cityquest": at_city_quest_terminal(client)}
	# A city battle's town has put its terminals and people away (war_zone):
	# none of them answers until it's over (players' own buildings still do).
	for kind: String in ["recruiter", "qm", "service", "vendor", "wb", "npc", "terminal"]:
		picks[kind] = _unless_war(picks[kind])
	return picks


# A town's terminal or person to use, or {} while a city battle has put it
# away (in_war_zone; a player's building isn't the town's).
func _unless_war(pick: Dictionary) -> Dictionary:
	if not pick.is_empty() and pick.has("position") and str(pick.get("kind", "")) != "structure" \
			and in_war_zone(pick["position"]):
		_war_closed = true
		return {}
	return pick


# Whether _unless_war put away something in reach (the prompt says why).
var _war_closed := false


# A city battle's town has put its terminals and people away (war_zone): a
# screen of theirs still open in its area closes (the server says which was
# closed: GameServer::close_town_services). The quest log, the inventory and
# a player's own structure, stall or container stay open. True if one closed.
func close_war_screens(own: Vector3) -> bool:
	if war_zone.is_empty() or not in_war_zone(own):
		return false
	var screens: Array = [_terminal_screen, _qm_screen, _vendor_screen, _workbench_screen, _trainer_screen,
			_bank_screen, _info_screen, _slot_screen, _arcade_screen, _roulette_screen,
			_travel_screen]
	if _quest_screen != null and _quest_screen.mode != "log":
		screens.append(_quest_screen)  # (a person's or a terminal's offers)
	var closed := false
	for screen: Variant in screens:
		if screen != null and (screen as CanvasItem).visible:
			(screen as CanvasItem).visible = false
			closed = true
	if _sabacc_screen != null and _sabacc_screen.visible:
		_sabacc_screen.close_table()  # (up from the table: the server has called the match off)
		_sabacc_screen.visible = false
		closed = true
	if closed:
		_offer_serial = -1
		UiSounds.play(&"close")
		if not is_any_screen_open():
			terminal_closed.emit()
	return closed


# Inside a city battle's area (war_zone), where the town's terminals and
# people are put away while it's on.
func in_war_zone(at: Vector3) -> bool:
	if war_zone.is_empty():
		return false
	var c: Vector3 = war_zone["center"]
	return Vector2(at.x - c.x, at.z - c.z).length() <= float(war_zone["radius"])


# Which kind's pick the interact key uses: the one most nearly where you're
# looking (a lift, where you stand, only when there's nothing else). Where
# you came aboard a city ship, leaving it comes first: its own terminal can
# stand a few steps off, and a step away from the spot frees the key.
func _aim_pick(client: Object, picks: Dictionary) -> String:
	var leave: Dictionary = picks.get("ship", {})
	if not leave.is_empty() and not bool(leave["up"]):
		return "ship"
	var best := ""
	var best_cost := INF
	for kind: String in picks:
		var pick: Dictionary = picks[kind]
		if pick.is_empty() or kind == "lift" or not pick.has("position"):
			continue
		var cost := _aim_cost(client, pick["position"])
		if cost < best_cost:
			best_cost = cost
			best = kind
	if best == "" and not (picks.get("lift", {}) as Dictionary).is_empty():
		best = "lift"
	elif best == "" and not (picks.get("ship", {}) as Dictionary).is_empty():
		best = "ship"  # (a city ship's, where you stand too)
	return best


# How far off your aim something is (radians, across the ground), and a
# little for how far away: the least is what the interact key uses. Without
# a camera, just the distance.
func _aim_cost(client: Object, at: Vector3) -> float:
	var own: Vector3 = client.get_presented()["position"]
	var to := Vector2(at.x - own.x, at.z - own.z)
	var d := to.length()
	var camera := _world_root.get_viewport().get_camera_3d() if _world_root != null else null
	if camera == null:
		return d
	var look := -camera.global_basis.z
	var ahead := Vector2(look.x, look.z)
	if d < 0.75 or ahead.length() < 0.01:
		return d * 0.05  # (on top of it: whichever way you look)
	return acos(clampf(ahead.normalized().dot(to / d), -1.0, 1.0)) + d * 0.05


# Whether two picks stand together (a quest's person and their shop).
static func _same_spot(a: Dictionary, b: Dictionary) -> bool:
	if a.is_empty() or b.is_empty() or not a.has("position") or not b.has("position"):
		return false
	var pa: Vector3 = a["position"]
	var pb: Vector3 = b["position"]
	return Vector2(pa.x - pb.x, pa.z - pb.z).length() < 1.5


# What of one of the client's lists of places stands near enough to be in
# reach (a planet's has every town's, hundreds; what's used is a few meters
# off): within NEAR_REACH m of us and its own radius, picked again once we've
# moved NEAR_MOVE m or NEAR_SECONDS have gone by. Read, not changed.
const NEAR_REACH := 60.0
const NEAR_MOVE := 10.0
const NEAR_SECONDS := 0.5
var _near := {}              # the getter's name -> its list's entries near _near_at
var _near_at := Vector3.INF
var _near_until := 0         # ms (Time.get_ticks_msec)


func _near_list(client: Object, getter: StringName) -> Array:
	var own: Vector3 = client.get_presented()["position"]
	var now := Time.get_ticks_msec()
	if now >= _near_until or own.distance_squared_to(_near_at) > NEAR_MOVE * NEAR_MOVE:
		_near.clear()
		_near_at = own
		_near_until = now + int(NEAR_SECONDS * 1000.0)
	var near: Variant = _near.get(getter)
	if near == null:
		var found: Array = []
		for entry: Dictionary in ClientLists.of(client, getter):
			var at: Vector3 = entry["position"]
			var reach := NEAR_REACH + float(entry.get("radius", 0.0))
			if Vector2(at.x - _near_at.x, at.z - _near_at.z).length_squared() <= reach * reach:
				found.append(entry)
		_near[getter] = found
		near = found
	return near


func at_recruiter(client: Object) -> Dictionary:
	if client == null or not client.is_spawned():
		return {}
	var position: Vector3 = client.get_presented()["position"]
	var best := {}
	var best_cost := INF
	for recruiter: Dictionary in _near_list(client, &"get_recruiters"):
		var at: Vector3 = recruiter["position"]
		if Vector2(position.x - at.x, position.z - at.z).length() <= float(recruiter["radius"]):
			var cost := _aim_cost(client, at)
			if cost < best_cost:
				best_cost = cost
				best = recruiter
	# A player city's War Terminal (decor, Terminal = war: docs/HOUSING.md,
	# Civic structures), a town's in all but where it stands. (The server
	# says so if its city isn't a Township yet.)
	if client.has_method("get_decor"):
		for s: Dictionary in ClientLists.of(client, &"get_decor"):
			for piece: Dictionary in s["pieces"]:
				var def := _item_def(str(piece["def_id"]))
				if str(def.get("terminal", "")) != "war":
					continue
				var at: Vector3 = piece["position"]
				if Vector2(position.x - at.x, position.z - at.z).length() > CITY_WAR_TERMINAL_REACH \
						or absf(position.y - at.y) > 2.5:
					continue
				var cost := _aim_cost(client, at)
				if cost < best_cost:
					best_cost = cost
					best = {"name": str(def.get("name", "War Terminal")), "position": at,
							"radius": CITY_WAR_TERMINAL_REACH, "kind": "both", "city": true}
	return best


func at_quartermaster(client: Object) -> Dictionary:
	if client == null or not client.is_spawned():
		return {}
	var position: Vector3 = client.get_presented()["position"]
	var best := {}
	var best_cost := INF
	for qm: Dictionary in _near_list(client, &"get_quartermasters"):
		var at: Vector3 = qm["position"]
		if Vector2(position.x - at.x, position.z - at.z).length() <= float(qm["radius"]):
			var cost := _aim_cost(client, at)
			if cost < best_cost:
				best_cost = cost
				best = qm
	return best


func at_vendor(client: Object) -> Dictionary:
	if client == null or not client.is_spawned():
		return {}
	var position: Vector3 = client.get_presented()["position"]
	var best: Dictionary = {}
	var best_d := INF
	for v: Dictionary in _near_list(client, &"get_vendors"):
		if not is_shop(str(v["kind"])):
			continue
		var at: Vector3 = v["position"]
		var d := Vector2(position.x - at.x, position.z - at.z).length()
		if d <= float(v["radius"]) and _aim_cost(client, at) < best_d:  # the one aimed at, where they stand together
			best = v
			best_d = _aim_cost(client, at)
	return best


# Shops (junk dealer, gear vendor, garage) trade; service points (trainer,
# bank, clinic, cloning terminal) do something else.
static func is_shop(kind: String) -> bool:
	return kind == "junk_dealer" or kind == "gear_vendor" or kind == "garage"


# The service point you stand at (kinds: trainer, bank, clinic, cloning).
func at_service(client: Object) -> Dictionary:
	if client == null or not client.is_spawned():
		return {}
	var position: Vector3 = client.get_presented()["position"]
	var best: Dictionary = {}
	var best_d := INF
	for v: Dictionary in _near_list(client, &"get_vendors"):
		if is_shop(str(v["kind"])) or str(v["kind"]) == "travel_offworld" or str(v["kind"]) == "ship_dealer":
			continue  # (another planet's starport: not here; a trainer's shop: from their screen)
		var at: Vector3 = v["position"]
		var d := Vector2(position.x - at.x, position.z - at.z).length()
		if d <= float(v["radius"]) and _aim_cost(client, at) < best_d:  # the one aimed at (trainers stand side by side)
			best = v
			best_d = _aim_cost(client, at)
	# A player structure's terminal: at its doors (an installation, with
	# none, all round it). Not while it's going up, and not a town's own (a
	# town's shuttleport: its ticket terminal is its service above; its
	# structure terminal answered all round it with nothing to do, a second,
	# dead prompt: bug reports 57 and 58).
	for s: Dictionary in _near_list(client, &"get_structures"):
		if str(s["state"]) == "building" or int(s["id"]) >= TOWN_STRUCTURE_IDS:
			continue
		var spots: Array = s.get("doors", [])
		var reach := STRUCTURE_REACH
		if spots.is_empty():
			spots = [s["position"]]
			reach = _structure_extent(client, str(s["type"])) + STRUCTURE_REACH
		for at: Vector3 in spots:
			var d := Vector2(position.x - at.x, position.z - at.z).length()
			if d <= reach and absf(position.y - at.y) < 4.0 and _aim_cost(client, at) < best_d:
				var sign := str(s["name"]) if str(s["name"]) != "" else str(s["type_name"])
				best = {"kind": "structure", "name": sign, "position": at, "structure": int(s["id"]),
						"radius": reach}
				best_d = _aim_cost(client, at)
	return best


# A town's own structures' ids start here (GameServer::town_structure_ids,
# core/server.h): put up by the hub at each start, no one's to manage.
const TOWN_STRUCTURE_IDS := 1 << 48

# How far a structure type's ground reaches from its middle (its terminal
# answers that far out, plus STRUCTURE_REACH, when it has no doors).
const STRUCTURE_REACH := 3.5
var _structure_extents := {}
func _structure_extent(client: Object, type_id: String) -> float:
	if not _structure_extents.has(type_id):
		var t: Dictionary = client.get_structure_type(type_id) if client.has_method("get_structure_type") else {}
		var extent := 0.0
		for key: String in ["min_x", "max_x", "min_z", "max_z"]:
			extent = maxf(extent, absf(float(t.get(key, 0.0))))
		_structure_extents[type_id] = extent
	return float(_structure_extents[type_id])


func at_workbench(client: Object) -> Dictionary:
	if client == null or not client.is_spawned():
		return {}
	var position: Vector3 = client.get_presented()["position"]
	var best: Dictionary = {}
	var best_d := INF
	for wb: Dictionary in _near_list(client, &"get_workbenches") + placed_stations(client):
		var at: Vector3 = wb["position"]
		var d := Vector2(position.x - at.x, position.z - at.z).length()
		if d <= float(wb["radius"]) and _aim_cost(client, at) < best_d:  # the one aimed at, where stations stand together
			best = wb
			best_d = _aim_cost(client, at)
	return best


# Private crafting stations placed in structures near you that aren't
# locked to you (docs/HOUSING.md, Part 2), as get_workbenches' entries: the
# server counts them as it does the world's.
const PLACED_STATION_REACH := 3.0
func placed_stations(client: Object) -> Array:
	var out: Array = []
	if not client.has_method("get_decor"):
		return out
	var locked := {}
	for s: Dictionary in ClientLists.of(client, &"get_structures"):
		if bool(s.get("locked", false)) or str(s.get("state", "")) != "standing":
			locked[int(s["id"])] = true
	for s: Dictionary in ClientLists.of(client, &"get_decor"):
		if locked.has(int(s["structure"])):
			continue
		for piece: Dictionary in s["pieces"]:
			var def := _item_def(str(piece["def_id"]))
			if str(def.get("station", "")) == "":
				continue
			out.append({"name": str(def.get("name", "Crafting Station")), "kind": str(def["station"]),
					"position": piece["position"], "radius": PLACED_STATION_REACH})
	return out


# A storage container placed in a structure, in reach: the one aimed at
# ({position, structure, piece, name}; {} if none).
const CONTAINER_REACH := 2.5
func at_container(client: Object) -> Dictionary:
	if client == null or not client.is_spawned() or not client.has_method("get_decor"):
		return {}
	var position: Vector3 = client.get_presented()["position"]
	var best := {}
	var best_cost := INF
	for s: Dictionary in ClientLists.of(client, &"get_decor"):
		for piece: Dictionary in s["pieces"]:
			var def := _item_def(str(piece["def_id"]))
			if int(def.get("container", 0)) <= 0:
				continue
			var at: Vector3 = piece["position"]
			if Vector2(position.x - at.x, position.z - at.z).length() > CONTAINER_REACH or absf(position.y - at.y) > 2.5:
				continue
			var cost := _aim_cost(client, at)
			if cost < best_cost:
				best_cost = cost
				var name := str(piece.get("name", ""))
				best = {"position": at, "structure": int(s["structure"]), "piece": int(piece["id"]),
						"name": name if name != "" else str(def.get("name", "Storage"))}
	return best


# A player's vendor placed in a structure (H9), in reach: the one aimed at
# ({position, structure, piece, name}; {} if none).
const STALL_REACH := 3.0
func at_player_vendor(client: Object) -> Dictionary:
	if client == null or not client.is_spawned() or not client.has_method("get_decor"):
		return {}
	var position: Vector3 = client.get_presented()["position"]
	var best := {}
	var best_cost := INF
	for s: Dictionary in ClientLists.of(client, &"get_decor"):
		for piece: Dictionary in s["pieces"]:
			var def := _item_def(str(piece["def_id"]))
			if str(def.get("terminal", "")) != "vendor":
				continue
			var at: Vector3 = piece["position"]
			if Vector2(position.x - at.x, position.z - at.z).length() > STALL_REACH or absf(position.y - at.y) > 2.5:
				continue
			var cost := _aim_cost(client, at)
			if cost < best_cost:
				best_cost = cost
				var name := str(piece.get("name", ""))
				best = {"position": at, "structure": int(s["structure"]), "piece": int(piece["id"]),
						"name": name if name != "" else str(def.get("name", "Vendor"))}
	return best


# A City Quest Terminal placed in a player city's building (H12), in reach:
# the one aimed at ({position, structure, piece, name}; {} if none).
func at_city_quest_terminal(client: Object) -> Dictionary:
	if client == null or not client.is_spawned() or not client.has_method("get_decor"):
		return {}
	var position: Vector3 = client.get_presented()["position"]
	var best := {}
	var best_cost := INF
	for s: Dictionary in ClientLists.of(client, &"get_decor"):
		for piece: Dictionary in s["pieces"]:
			var def := _item_def(str(piece["def_id"]))
			if str(def.get("terminal", "")) != "city_quests":
				continue
			var at: Vector3 = piece["position"]
			if Vector2(position.x - at.x, position.z - at.z).length() > STALL_REACH or absf(position.y - at.y) > 2.5:
				continue
			var cost := _aim_cost(client, at)
			if cost < best_cost:
				best_cost = cost
				best = {"position": at, "structure": int(s["structure"]), "piece": int(piece["id"]),
						"name": str(def.get("name", "City Quest Terminal"))}
	return best


# A waypoint of your own (H9: a vendor found through the bazaar's search),
# shown while no quest is tracked, and on the planetary map; cleared once
# you're there, or by setting another.
func set_waypoint(position: Vector3, name: String) -> void:
	_own_waypoint = {"position": position, "name": name}


# The trade garb effects (docs/TAILORING.md) a loadout's worn gear gives.
func _garb_worn(inv: Array, lo: Dictionary) -> PackedStringArray:
	var out := PackedStringArray()
	var ids := {}
	for v: Variant in (lo.get("gear_ids", {}) as Dictionary).values():
		ids[int(v)] = true
	for inst: Dictionary in inv:
		if ids.has(int(inst.get("id", 0))):
			var g := str(_item_def(str(inst.get("def_id", ""))).get("garb", ""))
			if g != "" and not out.has(g):
				out.append(g)
	return out


func _item_def(def_id: String) -> Dictionary:
	return _catalog_lookup().get(def_id, {})


# The catalog's entries by id (_catalog_by_id), built again only for another
# catalog (admin report 258: item_lookup). It was built again whenever its
# size wasn't the catalog's, and a catalog with an id twice never matches:
# the whole catalog, thousands of items, went into it on every call, twice
# a sync (_garb_worn).
var _catalog_by_id_of: Array = []
var _catalog_by_id_size := -1


func _catalog_lookup() -> Dictionary:
	if PerfSwitches.item_lookup:
		if is_same(_catalog, _catalog_by_id_of) and _catalog.size() == _catalog_by_id_size:
			return _catalog_by_id
	elif _catalog_by_id.size() == _catalog.size():
		return _catalog_by_id
	_catalog_by_id_of = _catalog
	_catalog_by_id_size = _catalog.size()
	_catalog_by_id.clear()
	for d: Dictionary in _catalog:
		_catalog_by_id[str(d.get("id", ""))] = d
	return _catalog_by_id


# The nearest of the people quests name, within talking reach.
func at_quest_npc(client: Object) -> Dictionary:
	if client == null or not client.is_spawned():
		return {}
	var position: Vector3 = client.get_presented()["position"]
	var best := {}
	var best_cost := INF
	for npc: Dictionary in _near_list(client, &"get_quest_npcs"):
		var at: Vector3 = npc["position"]
		var d := Vector2(position.x - at.x, position.z - at.z).length()
		if d <= TALK_REACH and _aim_cost(client, at) < best_cost:
			best_cost = _aim_cost(client, at)
			best = npc
	return best


# What can be used where it stands: our quests' objects (a use step's, with
# the quest's id and the object's index; a wreck mission's wreck is one).
# Each with a key, a name, a look (or looks, ;-separated, the first the
# planet's export has), a position, whether that has a height, and the reach.
func _usable_objects(client: Object) -> Array:
	var out: Array = []
	var quests: Dictionary = ClientLists.dict(client, &"get_quests")
	# (A collection's slot on a use step has its objects in the world too.)
	for q: Dictionary in quests.get("active", []) + quests.get("collection_objects", []):
		for o: Dictionary in q.get("objects", []):
			var entry := o.duplicate()
			entry["quest_id"] = q["id"]
			# (Its spot too: each step's first object is index 0, and a step's
			# object kept the last one's model and floor when they were near.)
			var spot: Vector3 = o["position"]
			entry["key"] = "%s:%d@%.0f,%.0f" % [str(q["id"]), int(o["index"]), spot.x, spot.z]
			out.append(entry)
	# A dungeon's gate panels (docs/DUNGEONS.md, E4), used as quest objects are.
	if client.has_method("get_gate_panels"):
		for o: Dictionary in client.get_gate_panels():
			var entry := o.duplicate()
			entry["key"] = str(o["quest_id"])
			out.append(entry)
	return out


# The lift the player stands in (World::lift_at): {"up", "down", "floors"};
# empty if none.
func at_lift(client: Object) -> Dictionary:
	if client == null or not client.is_spawned():
		return {}
	return client.lift_at(client.get_presented()["position"])


# A city ship (docs/CITY_BATTLES.md Part 8) to board or leave, as the server's
# city_ship_board allows: standing under one, {id, name, up: true}; where
# you came aboard one, {id, name, up: false}; else {}. Used where you stand,
# as a lift is.
func at_city_ship(client: Object) -> Dictionary:
	if client == null or not client.is_spawned() or not client.has_method("get_structure_type"):
		return {}
	var own: Vector3 = client.get_presented()["position"]
	for s: Dictionary in ClientLists.of(client, &"get_structures"):
		if str(s.get("state", "standing")) != "standing":
			continue
		var type: Dictionary = client.get_structure_type(str(s["type"]))
		if float(type.get("float_height", 0.0)) <= 0.0 or not type.has("board"):
			continue
		var at: Vector3 = s["position"]
		var turn := Basis(Vector3.UP, float(s["yaw"]))
		var name := str(s.get("name", ""))
		if name == "":
			name = str(s.get("type_name", "the ship"))
		var local := turn.inverse() * (own - at)
		if local.x >= float(type["min_x"]) and local.x <= float(type["max_x"]) \
				and local.z >= float(type["min_z"]) and local.z <= float(type["max_z"]) \
				and own.y < at.y + float(type["bottom"]):
			return {"id": int(s["id"]), "name": name, "up": true}
		var aboard: Vector3 = at + turn * (type["board"] as Vector3)
		if Vector2(own.x - aboard.x, own.z - aboard.z).length() <= CITY_SHIP_BOARD_REACH \
				and absf(own.y - aboard.y) <= 2.5:
			return {"id": int(s["id"]), "name": name, "up": false}
	return {}


# Who our quests' items are for (an apply step's: its person, or the
# creatures or bandits it names, alive, in its area if it has one), the
# nearest in talking reach: {quest_id, entity, item, name}; empty if none.
func at_apply_target(client: Object) -> Dictionary:
	if client == null or not client.is_spawned():
		return {}
	var own: Vector3 = client.get_presented()["position"]
	var remotes: Array = ClientLists.of(client, &"get_remotes")
	var prey: PackedInt64Array = client.get_field().get("quest_prey", PackedInt64Array())  # (admin report 370)
	var best := {}
	var best_d := INF  # (the least aim cost, in talking reach)
	for q: Dictionary in ClientLists.dict(client, &"get_quests").get("active", []):
		var item := str(q.get("apply_item", ""))
		if item == "":
			continue
		var person := str(q.get("step_npc", ""))
		var names: PackedStringArray = q.get("targets", PackedStringArray())
		var candidates: Array = []  # [entity, name, position]
		if person != "":
			for npc: Dictionary in ClientLists.of(client, &"get_quest_npcs"):
				if str(npc["name"]) != person:
					continue
				var at: Vector3 = npc["position"]
				for r: Dictionary in remotes:  # where they've walked to
					if int(r["id"]) == int(npc["entity"]):
						at = r["position"]
						break
				candidates.append([int(npc["entity"]), person, at])
		else:
			var center: Vector3 = q.get("waypoint", Vector3.ZERO)
			var area := float(q.get("area_radius", 0.0))
			for r: Dictionary in remotes:
				var at: Vector3 = r["position"]
				if not bool(r.get("alive", true)) or not names.has(str(r["name"])):
					continue
				# A creature or outlaw: the kind the step names, not one of its name.
				if int(r.get("actor_kind", 0)) >= 2 and not bool(q.get("mission", false)) and not prey.has(int(r["id"])):
					continue
				if area > 0.0 and Vector2(at.x - center.x, at.z - center.z).length() > area:
					continue
				candidates.append([int(r["id"]), str(r["name"]), at])
		for c: Array in candidates:
			var at: Vector3 = c[2]
			var d := Vector2(own.x - at.x, own.z - at.z).length()
			if d <= TALK_REACH and _aim_cost(client, at) < best_d:
				best_d = _aim_cost(client, at)
				best = {"quest_id": str(q["id"]), "entity": c[0], "item": item, "name": c[1], "position": at}
	return best


# The nearest usable object in reach (_usable_objects'); a little short of
# the server's reach, which measures from where it has us.
func at_quest_object(client: Object) -> Dictionary:
	if client == null or not client.is_spawned():
		return {}
	var position: Vector3 = client.get_presented()["position"]
	var best := {}
	var best_d := INF
	for o: Dictionary in _usable_objects(client):
		var at: Vector3 = o["position"]
		var d := Vector2(position.x - at.x, position.z - at.z).length()
		if d > float(o.get("reach", 3.0)) - 0.3 or _aim_cost(client, at) >= best_d:
			continue
		if bool(o.get("has_height", false)) and absf(position.y - at.y) > 2.8:
			continue
		best_d = _aim_cost(client, at)
		best = o
	return best


func at_mission_terminal(client: Object) -> Dictionary:
	if client == null or not client.is_spawned():
		return {}
	var position: Vector3 = client.get_presented()["position"]
	var best := {}
	var best_cost := INF
	for t: Dictionary in _near_list(client, &"get_mission_terminals"):
		var at: Vector3 = t["position"]
		if Vector2(position.x - at.x, position.z - at.z).length() <= float(t["radius"]):
			var cost := _aim_cost(client, at)
			if cost < best_cost:
				best_cost = cost
				best = t
	# A player city's (decor, Terminal = mission or mission_<kind>: docs/
	# HOUSING.md, Civic structures): the nearest town's terminal of its
	# kind's work, from where it stands.
	if client.has_method("get_decor"):
		for s: Dictionary in ClientLists.of(client, &"get_decor"):
			for piece: Dictionary in s["pieces"]:
				var def := _item_def(str(piece["def_id"]))
				var terminal := str(def.get("terminal", ""))
				if terminal != "mission" and not terminal.begins_with("mission_"):
					continue
				var at: Vector3 = piece["position"]
				if Vector2(position.x - at.x, position.z - at.z).length() > CITY_MISSION_TERMINAL_REACH \
						or absf(position.y - at.y) > 2.5:
					continue
				var cost := _aim_cost(client, at)
				if cost < best_cost:
					best_cost = cost
					best = {"name": str(def.get("name", "Mission Terminal")), "position": at,
							"radius": CITY_MISSION_TERMINAL_REACH, "index": -1,
							"kind": "general" if terminal == "mission" else terminal.substr(8),
							"structure": int(s["structure"]), "piece": int(piece["id"])}
	return best


# Your career and character's figures into the quest log's Statistics tab
# (twice a second at most while it's open: the inventory is counted).
var _statistics_at := -1000000
func _sync_statistics(client: Object) -> void:
	var now := Time.get_ticks_msec()
	if _quest_screen == null or (_quest_screen.visible and now - _statistics_at < 500):
		return
	_statistics_at = now
	_quest_screen.career = client.get_career()
	var status: Dictionary = client.get_player_status()
	var profession_xp := 0
	var professions: Array = client.get_professions()
	for p: Dictionary in professions:
		profession_xp += int(p.get("xp", 0))
	_quest_screen.character_stats = {
		"combat_level": int(status.get("combat_level", 1)), "npc_bonus": float(status.get("npc_bonus", 1.0)),
		"experience": int(status.get("experience", 0)),
		"credits": int(status.get("credits", 0)), "faction_points": int(status.get("faction_points", 0)),
		"bank": int(client.get_bank().get("credits", 0)), "items": client.get_inventory().size(),
		"professions": professions.size(), "profession_xp": profession_xp,
	}


# The quest to track when the tracked one is gone (completed, abandoned,
# failed) or none was yet (on joining): the one whose step's place is nearest
# us (flat distance to the waypoint the tracker reads its distance from; a step
# on another planet has none), then those without a place, each in log order
# (bug report 171). Only ever the automatic pick: a quest chosen with Track
# stays tracked while it's active. "" when there are none.
func _nearest_quest(active: Array, own: Vector3) -> String:
	var best := ""
	var best_distance := INF
	for q: Dictionary in active:
		if not q.has("waypoint"):
			continue
		var at: Vector3 = q["waypoint"]
		var d := Vector2(at.x - own.x, at.z - own.z).length_squared()
		if d < best_distance:
			best_distance = d
			best = str(q["id"])
	if best != "":
		return best
	return str(active[0]["id"]) if not active.is_empty() else ""


# The quest journal into the quest screen; tracks a quest that's new, or
# the nearest one when the tracked one is gone.
func _sync_quests(client: Object) -> Dictionary:
	var quests: Dictionary = ClientLists.dict(client, &"get_quests")
	var active: Array = quests.get("active", [])
	var ids := {}
	for q: Dictionary in active:
		var id := str(q["id"])
		ids[id] = true
		if not _known_quests.is_empty() and not _known_quests.has(id):
			_tracked = id
	# However the journal arrives (with the Legacy's lead, or after an empty first sync).
	if ids.has(FIRST_TRACKED) and not _known_quests.has(FIRST_TRACKED):
		_tracked = FIRST_TRACKED
	if not ids.has(_tracked):
		_tracked = _nearest_quest(active, client.get_presented()["position"])
	_known_quests = ids if not ids.is_empty() else {"": true}
	if _quest_screen != null:
		_quest_screen.active = active
		_quest_screen.completed = quests.get("completed", [])
		_quest_screen.completed_lines = quests.get("completed_lines", PackedStringArray())
		_quest_screen.collections = quests.get("collections", [])
		_quest_screen.badges = quests.get("badges", PackedStringArray())
		_quest_screen.reputation = client.get_reputation()
		_quest_screen.planet_bake = str(client.get_bake())
		_quest_screen.tracked = _tracked
		_quest_screen.player_position = client.get_presented()["position"]
		_quest_screen.combat_level = int(client.get_player_status().get("combat_level", 1))
		if _quest_screen.visible and _quest_screen.mode == "log":
			_sync_statistics(client)
		if _quest_screen.visible and _quest_screen.mode == "offers":
			if _quest_screen.waiting and int(quests.get("offer_serial", 0)) != _offer_serial:
				_quest_screen.waiting = false
				_offer_serial = -1
			if not _quest_screen.waiting:
				var note := str(quests.get("offer_note", ""))
				var offers: Array = quests.get("offers", [])
				if offers.is_empty() and note == "__completed__":
					close_all_screens()
					return quests
				_quest_screen.offers = offers
				_quest_screen.offer_note = note
				_quest_screen.source = str(quests.get("offer_source", _quest_screen.source))
		if _quest_screen.visible:
			_quest_screen.queue_redraw()
	return quests


func tracked_quest(client: Object) -> Dictionary:
	for q: Dictionary in ClientLists.dict(client, &"get_quests").get("active", []):
		if str(q["id"]) == _tracked:
			return q
	return {}


# What the radar shows for quests: the tracked step's place (on the rim when
# it's further than the radar reaches), the other quests' dimmer, and the
# quest givers, mission terminals and the map's other places near by.
#
# Only what's within RADAR_REACH of us (the radar's own reach and a margin:
# it draws nothing further but the waypoints, and a planet has hundreds of
# places), listed again once we've moved RADAR_MOVE m or RADAR_SECONDS have
# gone by, not every frame. Read, not changed.
const RADAR_REACH := 320.0   # m (BattleUI.HUB_MAP_RANGE is 250)
const RADAR_MOVE := 15.0
const RADAR_SECONDS := 0.25
var _radar: Array = []
var _radar_at := Vector3.INF
var _radar_until := 0        # ms (Time.get_ticks_msec)


func radar_markers(client: Object) -> Array:
	if client == null or not client.is_spawned() or ClientLists.of(client, &"get_recruiters").is_empty():
		return []
	var own: Vector3 = client.get_presented()["position"]
	var now := Time.get_ticks_msec()
	if now < _radar_until and own.distance_squared_to(_radar_at) <= RADAR_MOVE * RADAR_MOVE:
		return _radar
	_radar_at = own
	_radar_until = now + int(RADAR_SECONDS * 1000.0)
	_radar = _radar_markers_near(client, Vector2(own.x, own.z))
	return _radar


func _radar_markers_near(client: Object, own: Vector2) -> Array:
	var out: Array = []
	var reach := RADAR_REACH * RADAR_REACH
	for q: Dictionary in ClientLists.dict(client, &"get_quests").get("active", []):
		if not q.has("waypoint"):
			continue
		var at: Vector3 = q["waypoint"]
		var tracked := str(q["id"]) == _tracked
		out.append({"position": Vector2(at.x, at.z), "kind": "waypoint", "icon": "hud_objective_icon",
				"color": Color(GIVER_COLOR, 1.0 if tracked else 0.45)})
	var quests: Dictionary = ClientLists.dict(client, &"get_quests")
	# (Gone for a city battle: in_war_zone, as map_places leaves them out.)
	for npc: Dictionary in ClientLists.of(client, &"get_quest_npcs"):
		var at: Vector3 = npc["position"]
		if not bool(npc.get("giver", false)) or Vector2(at.x, at.z).distance_squared_to(own) > reach \
				or in_war_zone(at):
			continue
		var state := _giver_state(quests, str(npc["name"]))
		if state != GIVER_DONE:
			var c := _giver_color(quests, str(npc["name"]), state, GIVER_COLOR)
			out.append({"position": Vector2(at.x, at.z), "kind": "giver", "color": c})
	for t: Dictionary in ClientLists.of(client, &"get_mission_terminals"):
		var at: Vector3 = t["position"]
		if Vector2(at.x, at.z).distance_squared_to(own) > reach or in_war_zone(at):
			continue
		out.append({"position": Vector2(at.x, at.z), "kind": "terminal", "color": _mission_terminal_color(str(t.get("kind", "general")))})
	# The rest of the map's places (shops, services, workbenches, battle
	# terminals), in the map's colors, so the radar shows every dot it does.
	for place: Dictionary in map_places(client, own, RADAR_REACH, false):
		var at: Vector3 = place["position"]
		out.append({"position": Vector2(at.x, at.z), "kind": str(place["kind"]), "color": place["color"]})
	# Friends near (docs/SOCIAL.md), in the map's pink.
	for place: Dictionary in map_friends(client, own, RADAR_REACH):
		var at: Vector3 = place["position"]
		out.append({"position": Vector2(at.x, at.z), "kind": "friend", "color": place["color"]})
	return out


func _update_quest_hud(client: Object) -> void:
	var quests := _sync_quests(client)
	_pop_reward_choice(quests.get("active", []))
	if _quest_screen.visible and _quest_screen.mode == "offers":
		var here: Vector3 = client.get_presented()["position"]
		if Vector2(here.x - _offer_at.x, here.z - _offer_at.z).length() > OFFER_REACH:
			close_all_screens()
	_update_objective_markers(client)
	var quest := tracked_quest(client)
	# Your own waypoint (set on the map, or to a vendor from the bazaar) goes
	# before the tracked quest's until you're there or clear it (bug report 23).
	if _show_own_waypoint(client):
		return
	if quest.is_empty():
		_hub_hud.tracker = {}
		_hub_hud.waypoint = {}
		return
	var steps: Array = quest.get("steps", [])
	var progress := ""
	if int(quest.get("needed", 0)) > 1:
		progress = "%d/%d" % [int(quest.get("count", 0)), int(quest["needed"])]
	var own: Vector3 = client.get_presented()["position"]
	var distance := ""
	var waypoint := {}
	# (A lair or camp mission's step says where it is from you now: bug report 183.)
	var step_text := QuestScreen.step_label(quest, steps.size() - 1, own)
	if bool(quest.get("choosing", false)):
		step_text = "Done: choose your reward (in the quest log)"
	elif bool(quest.get("can_skip", false)):
		step_text += " (or skip it in the quest log)"
	if quest.has("waypoint"):
		var at: Vector3 = quest["waypoint"]
		var meters := Vector2(at.x - own.x, at.z - own.z).length()
		distance = "%d m" % roundi(meters) if meters < 1000 else "%.1f km" % (meters / 1000.0)
		var camera := _world_root.get_viewport().get_camera_3d() if _world_root != null else null
		if camera != null and meters > 3.0:
			waypoint = _screen_marker(camera, _waypoint_marker(client, at, own), distance)
			# A world chevron already over the person or object there: just the
			# distance, under it, not a second chevron by it.
			if bool(waypoint.get("onscreen", false)):
				for spot in _objective_spots:
					if Vector2(spot.x - at.x, spot.z - at.z).length() < 4.0 and not camera.is_position_behind(spot):
						waypoint = {"at": camera.unproject_position(spot), "onscreen": true, "distance": distance,
								"icon": false}
						break
	# Against the clock: what's left (a race's limit, before its start).
	var timer := {}
	if quest.has("time_left"):
		timer = {"text": clock_text(float(quest["time_left"])), "urgent": float(quest["time_left"]) < 30.0}
	elif float(quest.get("time_limit", 0.0)) > 0.0:
		timer = {"text": "%s limit" % clock_text(float(quest["time_limit"])), "urgent": false}
	_hub_hud.tracker = {"title": str(quest.get("title", "")), "step": step_text, "line": str(quest.get("line", "")),
			"progress": progress, "distance": distance, "log_key": _key_name("quest_log"), "timer": timer}
	_hub_hud.waypoint = waypoint


# A quest whose steps were just done and that offers a choice of rewards:
# its popup, once (Later puts it away; the log's Choose Reward brings it back).
func _pop_reward_choice(active: Array) -> void:
	if _reward_screen == null or _reward_screen.visible:
		return
	for quest: Dictionary in active:
		var id := str(quest.get("id", ""))
		if bool(quest.get("choosing", false)) and not _choices_shown.has(id):
			_open_reward_choice(id)
			screen_popped.emit()
			return


# The reward choice's popup for the active quest `id`, in place of any screen.
func _open_reward_choice(id: String) -> void:
	for quest: Dictionary in _quest_screen.active:
		if str(quest.get("id", "")) == id and bool(quest.get("choosing", false)):
			_choices_shown[id] = true
			_hide_all_screens()
			_reward_screen.open_for(quest)
			return


# Your own waypoint (set_waypoint, or the map's right-click) on the HUD, before
# any tracked quest's: its marker, and a line naming it; gone once you're
# within a few meters. Whether it's shown.
func _show_own_waypoint(client: Object) -> bool:
	if _own_waypoint.is_empty():
		return false
	var own: Vector3 = client.get_presented()["position"]
	var at: Vector3 = _own_waypoint["position"]
	var meters := Vector2(at.x - own.x, at.z - own.z).length()
	if meters < 4.0:
		_own_waypoint = {}
		return false
	var distance := "%d m" % roundi(meters) if meters < 1000 else "%.1f km" % (meters / 1000.0)
	_hub_hud.tracker = {"title": "Waypoint", "step": str(_own_waypoint["name"]), "line": "", "progress": "",
			"distance": distance, "log_key": _key_name("quest_log"), "timer": {}}
	var camera := _world_root.get_viewport().get_camera_3d() if _world_root != null else null
	if camera != null:
		_hub_hud.waypoint = _screen_marker(camera, _waypoint_marker(client, at, own), distance)
	return true


# "4:05", "0:09": a quest's clock.
static func clock_text(seconds: float) -> String:
	var s := ceili(maxf(seconds, 0.0))
	return "%d:%02d" % [s / 60, s % 60]


# Where a place is on screen, or the edge it lies past.
func _screen_marker(camera: Camera3D, at: Vector3, distance: String) -> Dictionary:
	var view := _hub_hud.size
	var center := view * 0.5
	var behind := camera.is_position_behind(at)
	var point := camera.unproject_position(at)
	var margin := 48.0 * view.y / 600.0 * Bf2Art.ui_factor_at(view.y)  # (at the UI Scale)
	var inside := Rect2(Vector2(margin, margin), view - Vector2(margin, margin) * 2)
	if not behind and inside.has_point(point):
		return {"at": point, "onscreen": true, "distance": distance}
	var direction := (point - center) if not behind else (center - point)
	if direction.length() < 0.001:
		direction = Vector2(0, 1)
	var angle := direction.angle()
	# Out along that way to the margin's edge.
	var half := inside.size * 0.5
	var scale := minf(half.x / maxf(absf(direction.x), 0.001), half.y / maxf(absf(direction.y), 0.001))
	return {"at": center + direction * scale, "onscreen": false, "angle": angle, "distance": distance}


# Battlefront's objective chevrons, for quests' objectives only: over the
# person a quest wants you to talk to (the chevrons as they are), and over
# what it wants killed (smaller, and red if it will fight you). Every other
# creature and bandit wears one chevron: red if it will fight you, white if
# it leaves you be.
func _update_objective_markers(client: Object) -> void:
	if _world_root == null or _hub_hud == null:
		return
	var full: Texture2D = _hub_hud.art.texture("hud_objective_icon")
	if full == null:
		return
	if _single_chevron == null:
		_single_chevron = AtlasTexture.new()
		_single_chevron.atlas = full
		_single_chevron.region = Rect2(8, 1, 48, 22)  # the icon's top chevron
	_marker_camera = _world_root.get_viewport().get_camera_3d() if _world_root.is_inside_tree() else null
	var people := {}
	# What a quest wants killed: the server names them (the field's quest_prey,
	# by the test that counts them: admin report 370, the planet's level 4
	# Valarian Thugs wore the chevrons of Reelo Baruk's compound thugs, of the
	# same name). Only a mission's, whose foes are its own, go by name here.
	var wanted: Array = []
	for q: Dictionary in ClientLists.dict(client, &"get_quests").get("active", []):
		if str(q.get("step_npc", "")) != "":
			people[str(q["step_npc"])] = true
		var names: PackedStringArray = q.get("targets", PackedStringArray())
		if not names.is_empty() and bool(q.get("mission", false)):
			wanted.append({"names": names, "at": q.get("waypoint", Vector3.ZERO), "radius": float(q.get("area_radius", 0.0))})
	# Every chevron shrinks at range past TeamTags.CROWD_WIDTH wide (bug report
	# 232: crowded neighbours' don't meet) but the tracked quest's target's:
	# the one you're heading for stays as big on screen as ever, to be found.
	var tracked := tracked_quest(client)
	var tracked_npc := str(tracked.get("step_npc", ""))
	var tracked_wanted: Array = []
	if not (tracked.get("targets", PackedStringArray()) as PackedStringArray).is_empty():
		tracked_wanted.append({"names": tracked["targets"], "at": tracked.get("waypoint", Vector3.ZERO),
				"radius": float(tracked.get("area_radius", 0.0))})
	var own: Vector3 = client.get_presented()["position"]
	# Those with a field mark (tracked, spotted, a bounty) wear its chevron
	# instead (FieldEffects), not one of these as well.
	var field: Dictionary = client.get_field()
	var field_marked := {}
	for m: Dictionary in field.get("marks", []):
		field_marked[int(m["entity"])] = true
	var companions: Dictionary = field.get("companions", {})  # companion entity -> owner
	var hostile_companions: PackedInt64Array = field.get("hostile_companions", PackedInt64Array())
	var prey := {}
	for e: int in field.get("quest_prey", PackedInt64Array()):
		prey[e] = true
	var seen := {}
	_objective_spots.clear()
	for npc: Dictionary in ClientLists.of(client, &"get_quest_npcs"):
		if people.has(str(npc["name"])) and not in_war_zone(npc["position"]):
			var key := "n%d" % int(npc["entity"])
			seen[key] = true
			# (Over their head, on their hologram if they wear one: OverheadStack.
			# `over` only while nothing's drawn there.)
			var over := (npc["position"] as Vector3) + Vector3.UP * (HOLO_HEIGHT + 0.85)
			var chevrons := _place_marker(key, full, 0.0012, GIVER_COLOR, over, false,
					OverheadStack.body_of(int(npc["entity"])),
					0.0 if str(npc["name"]) == tracked_npc else TeamTags.CROWD_WIDTH)
			_objective_spots.append(OverheadStack.center_of(chevrons, over))
	for r: Dictionary in ClientLists.of(client, &"get_remotes"):
		var kind := int(r.get("actor_kind", 0))
		if kind < 2 or not bool(r["alive"]) or (r["position"] as Vector3).distance_to(own) > MARKER_RANGE:
			continue
		var at: Vector3 = r["position"]
		# Over its drawn model's top (the game's measure of it), else a guess
		# by its health (an eopie's chevron was down in its body).
		var top := float(model_top.call(int(r["id"]))) if model_top.is_valid() else 0.0
		var height := top + MARKER_CLEARANCE if top > 0.3 else 1.0 + float(r.get("max_health", 100.0)) / 400.0 + (0.9 if kind == 3 else 0.0)
		if field_marked.has(int(r["id"])):
			continue
		var key := "m%d" % int(r["id"])
		seen[key] = true
		var fights := kind == 3 or not bool(r.get("passive", false))
		# (On its head, over its hologram if it wears one: OverheadStack; the
		# height above only while nothing's drawn there to measure.)
		var body := OverheadStack.body_of(int(r["id"]))
		if companions.has(int(r["id"])):
			# A player's companion: an ally's green chevron, red if its owner may
			# fight us (PvP: a bounty hunt's hunter or mark).
			_place_marker(key, _single_chevron, 0.0012,
					RED_CHEVRON if hostile_companions.has(int(r["id"])) else ALLY_CHEVRON, at + Vector3.UP * height, true,
					body)
		elif prey.has(int(r["id"])) or _is_quest_prey(str(r["name"]), at, wanted):
			# The objective's chevrons, red still if it will fight you.
			_place_marker(key, full, 0.0009, RED_CHEVRON if fights else GIVER_COLOR, at + Vector3.UP * height, true,
					body, 0.0 if _is_quest_prey(str(r["name"]), at, tracked_wanted) else TeamTags.CROWD_WIDTH)
		else:
			_place_marker(key, _single_chevron, 0.0012, RED_CHEVRON if fights else WHITE_CHEVRON, at + Vector3.UP * height,
					true, body)
	for t: Dictionary in ClientLists.of(client, &"get_mission_terminals"):
		var at: Vector3 = t["position"]
		if at.distance_to(own) <= MARKER_RANGE and not in_war_zone(at):
			var key := "mt%d" % int(t["index"])
			seen[key] = true
			_place_marker(key, _single_chevron, 0.0012, _mission_terminal_color(str(t.get("kind", "general"))),
					at + Vector3.UP * _height_over_prop(key, at, CHEVRON_OVER_PROP, TERMINAL_CHEVRON_HEIGHT))
	_update_quest_objects(client, own, full, seen)
	_update_race_gates(client, own)
	for key: String in _marker_nodes.keys():
		if not seen.has(key):
			if is_instance_valid(_marker_nodes[key]):
				(_marker_nodes[key] as Node).queue_free()
			_marker_nodes.erase(key)


# Our quests' objects (a use step's, not used yet): each stands in the world
# (its template's model if the planet's city export has one, else a marker)
# with a quest chevron over it. One without a height is put on the ground or
# a floor a little over it, as the hub stands its people; one with a height
# on the floor at or below it (core::quest_object_floor).
func _update_quest_objects(client: Object, own: Vector3, chevron: Texture2D, seen: Dictionary) -> void:
	var wanted := {}
	for o: Dictionary in _usable_objects(client):
		var key := str(o["key"])
		var at: Vector3 = o["position"]
		if Vector2(at.x - own.x, at.z - own.z).length() > MARKER_RANGE:
			continue
		if not _quest_object_floors.has(key):
			# Its floor (core::quest_object_floor), wherever we are: cast
			# from over the player, from a dune top the Shock Rods' drum
			# stood on the Sarlacc pit's unseen rim, 21 m up (admin report 390).
			var floor_at: Vector3 = client.quest_object_floor(at, bool(o.get("has_height", false)))
			if is_nan(floor_at.y):
				continue  # (no world yet)
			_quest_object_floors[key] = floor_at
			var placed := against_wall(client, _quest_object_floors[key])
			_quest_object_floors[key] = placed[0]
			_quest_object_yaws[key] = placed[1]
		var floor_at: Vector3 = _quest_object_floors[key]
		wanted[key] = true
		var node: Node3D = _quest_object_nodes.get(key)
		if node == null or not is_instance_valid(node):
			node = _quest_object_model(client, str(o.get("look", "")), float(o.get("reach", 3.0)))
			_world_root.add_child(node)
			_quest_object_nodes[key] = node
		node.position = floor_at
		node.rotation.y = float(_quest_object_yaws.get(key, 0.0))
		seen["qo" + key] = true
		_place_marker("qo" + key, chevron, 0.0009, GIVER_COLOR, floor_at + Vector3.UP * 1.6, false, null,
				0.0 if str(o.get("quest_id", "")) == _tracked else TeamTags.CROWD_WIDTH)  # (the tracked quest's: its size)
		_objective_spots.append(floor_at + Vector3.UP * 1.6)
	for key: String in _quest_object_nodes.keys():
		if not wanted.has(key):
			if is_instance_valid(_quest_object_nodes[key]):
				(_quest_object_nodes[key] as Node).queue_free()
			_quest_object_nodes.erase(key)
			_quest_object_floors.erase(key)
			_quest_object_yaws.erase(key)


# A quest object standing at `floor_at` (admin report 283, the owner, of the
# Darklighter cave's terminals: "make sure these are all more up against a
# wall"): its back to the nearest wall within WALL_REACH, set back against
# it (WALL_GAP off, at the least of its knee, waist and head height, across
# its width), facing out. Galaxies' terminals are made that way: the model's
# back is its origin and its screen faces +Z. In the open, as it was.
# Returns [where it stands, its rotation.y].
const WALL_REACH := 1.5
const WALL_GAP := 0.05
const WALL_HALF_WIDTH := 0.5
static func against_wall(client: Object, floor_at: Vector3) -> Array:
	var nearest := WALL_REACH
	var toward := Vector3.ZERO
	for k in 32:
		var way := Vector3(cos(k * TAU / 32.0), 0.0, sin(k * TAU / 32.0))
		var from := floor_at + Vector3.UP * 0.9
		var t := float(client.raycast(from, from + way * WALL_REACH))
		if t >= 0.0 and t * WALL_REACH < nearest:
			nearest = t * WALL_REACH
			toward = way
	if toward == Vector3.ZERO:
		return [floor_at, 0.0]
	# How far back it can go: the least room behind it at three heights,
	# its middle and both sides.
	var side := Vector3(-toward.z, 0.0, toward.x) * WALL_HALF_WIDTH
	var room := WALL_REACH
	for h: float in [0.3, 0.9, 1.5]:
		for across: Vector3 in [Vector3.ZERO, side, -side]:
			var from := floor_at + Vector3.UP * h + across
			var t := float(client.raycast(from, from + toward * WALL_REACH))
			room = minf(room, t * WALL_REACH if t >= 0.0 else WALL_REACH)
	var back := clampf(room - WALL_GAP, 0.0, WALL_REACH)
	var at := floor_at + toward * back
	# The floor there (a cave's rises to its walls).
	var top := at + Vector3.UP * 1.0
	var t := float(client.raycast(top, top + Vector3.DOWN * 2.0))
	if t >= 0.0:
		at = top + Vector3.DOWN * 2.0 * t
	else:
		at = floor_at  # (no floor under it there: where it was)
	return [at, atan2(-toward.x, -toward.z)]


# The tracked race's next two checkpoints: rings of light as wide as the
# checkpoint, the next bright and the one after it dim.
func _update_race_gates(client: Object, own: Vector3) -> void:
	var wanted := {}
	var quest := tracked_quest(client)
	var course: Array = quest.get("course", [])
	var radius := maxf(float(quest.get("area_radius", 12.0)), 2.0)
	for i in mini(course.size(), 2):
		var at: Vector3 = course[i]
		if Vector2(at.x - own.x, at.z - own.z).length() > RACE_GATE_RANGE:
			continue
		var key := "%.1f,%.1f" % [at.x, at.z]
		if not _race_gate_floors.has(key):
			var from := Vector3(at.x, own.y + 60.0, at.z)
			var to := Vector3(at.x, own.y - 120.0, at.z)
			var t := float(client.raycast(from, to))
			if t < 0.0:
				continue  # (not loaded there yet)
			_race_gate_floors[key] = from.lerp(to, t)
		wanted[key] = true
		var gate: MeshInstance3D = _race_gates.get(key)
		if gate == null or not is_instance_valid(gate):
			gate = _make_race_gate(radius)
			_world_root.add_child(gate)
			_race_gates[key] = gate
		gate.position = (_race_gate_floors[key] as Vector3) + Vector3.UP * RACE_GATE_HEIGHT * 0.5
		(gate.material_override as StandardMaterial3D).albedo_color = Color(GIVER_COLOR, 0.8 if i == 0 else 0.3)
	for key: String in _race_gates.keys():
		if not wanted.has(key):
			if is_instance_valid(_race_gates[key]):
				(_race_gates[key] as Node).queue_free()
			_race_gates.erase(key)
			_race_gate_floors.erase(key)


static func _make_race_gate(radius: float) -> MeshInstance3D:
	var mesh := CylinderMesh.new()
	mesh.top_radius = radius
	mesh.bottom_radius = radius
	mesh.height = RACE_GATE_HEIGHT
	mesh.radial_segments = 48
	mesh.rings = 1
	mesh.cap_top = false
	mesh.cap_bottom = false
	var fade := Gradient.new()
	fade.set_color(0, Color(1, 1, 1, 0))  # the top (the mesh's v = 0)
	fade.set_color(1, Color(1, 1, 1, 1))
	var tex := GradientTexture2D.new()
	tex.gradient = fade
	tex.fill_from = Vector2(0, 0)
	tex.fill_to = Vector2(0, 1)
	tex.width = 4
	tex.height = 64
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	mat.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	mat.cull_mode = BaseMaterial3D.CULL_DISABLED
	mat.albedo_texture = tex
	var gate := MeshInstance3D.new()
	gate.mesh = mesh
	gate.material_override = mat
	gate.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	return gate


# A quest object's look: its template's model, as the planet's city export
# has it (most terminals, crates and datapads stand somewhere in a town),
# else a small hologram. Drawn at a sane size for a quest object, used from
# `reach` m (quest_object_scale): as modeled, unless its model is building-
# sized, lost in the grass or so wide its user stands inside it.
func _quest_object_model(client: Object, look: String, reach := 3.0) -> Node3D:
	# (Several looks, ;-separated: the first the planet's export has.)
	for one in look.split(";", false):
		var file := _look_model_file(client, one.strip_edges())
		if file != "":
			if not _look_scenes.has(file):
				_look_scenes[file] = SwgCity._load_model(file)
				if _look_scenes[file] != null:
					_look_bounds[file] = model_bounds(_look_scenes[file] as Node3D)
			if _look_scenes[file] != null:
				var model := (_look_scenes[file] as Node3D).duplicate() as Node3D
				model.scale = Vector3.ONE * quest_object_scale(_look_bounds[file], reach)
				return model
	var holo := MeshInstance3D.new()
	var mesh := CylinderMesh.new()
	mesh.top_radius = 0.22
	mesh.bottom_radius = 0.3
	mesh.height = 0.9
	holo.mesh = mesh
	holo.position = Vector3.UP * 0.45
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(GIVER_COLOR, 0.55)
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.emission_enabled = true
	material.emission = GIVER_COLOR
	material.emission_energy_multiplier = 1.5
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	holo.material_override = material
	var root := Node3D.new()
	root.add_child(holo)
	return root


# A sane size for a quest object (admin reports 345-347, the owner: Pod
# Retrieval's droid motivator was drawn as a 29 m Lucky Despot engine, the
# player inside it), as core's quest_looks.h has it: no more than
# QUEST_OBJECT_MOST any way, no less than QUEST_OBJECT_LEAST its largest way,
# and its nearest side within its reach less a body's radius. swbfo_hub_audit
# --objects lists the quest objects whose models aren't (they're fixed in the
# quest files); this is the guard for one that slips through.
const QUEST_OBJECT_MOST := 10.0
const QUEST_OBJECT_LEAST := 0.15
const QUEST_OBJECT_BODY := 0.4


# The scale that draws a model of box `box` (its own frame, its origin where
# it stands) at a sane quest object's size, used from `reach` m: 1 if it is one.
static func quest_object_scale(box: AABB, reach: float) -> float:
	var largest := maxf(box.size.x, maxf(box.size.y, box.size.z))
	if largest <= 0.0:
		return 1.0
	if largest < QUEST_OBJECT_LEAST:
		return QUEST_OBJECT_LEAST / largest
	var fit := minf(1.0, QUEST_OBJECT_MOST / largest)
	var side := minf(minf(-box.position.x, box.end.x), minf(-box.position.z, box.end.z))
	if side > 0.0:
		fit = minf(fit, maxf(reach - QUEST_OBJECT_BODY, 0.5) / side)
	return fit


# A model's box in its own frame: its meshes', through their nodes under it
# (not its own transform).
static func model_bounds(root: Node3D) -> AABB:
	var box := AABB()
	var any := false
	var todo: Array = [[root, Transform3D.IDENTITY]]
	while not todo.is_empty():
		var top: Array = todo.pop_back()
		var node: Node = top[0]
		var frame: Transform3D = top[1]
		if node != root and node is Node3D:
			frame = frame * (node as Node3D).transform
		if node is MeshInstance3D and (node as MeshInstance3D).mesh != null:
			var part: AABB = frame * (node as MeshInstance3D).mesh.get_aabb()
			box = box.merge(part) if any else part
			any = true
		for child: Node in node.get_children():
			todo.append([child, frame])
	return box


static func _template_key(template: String) -> String:
	var file := template.get_file().to_lower().trim_prefix("shared_")
	return template.get_base_dir().to_lower().path_join(file)


func _look_model_file(client: Object, look: String) -> String:
	var prefix := "res://" + ProjectSettings.localize_path(str(client.get_bake())).trim_prefix("res://")
	if prefix != _look_models_prefix:
		_look_models_prefix = prefix
		_look_models.clear()
		var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(prefix + ".objects.json"))
		if parsed is Dictionary:
			var dir := prefix.get_base_dir()
			for object: Dictionary in parsed.get("objects", []):
				if object.get("building", false) or object.get("particles", false) or object.get("creature", false):
					continue
				var key := _template_key(str(object.get("template", "")))
				if not _look_models.has(key) and str(object.get("model", "")) != "":
					_look_models[key] = dir.path_join(str(object["model"]))
			# Quest objects' looks no town places: exported for the quests alone.
			for listed: Dictionary in parsed.get("looks", []):
				var key := _template_key(str(listed.get("template", "")))
				if not _look_models.has(key) and str(listed.get("model", "")) != "":
					_look_models[key] = dir.path_join(str(listed["model"]))
	return str(_look_models.get(_template_key(look), ""))


# Whether a quest wants this one killed: by name, in the step's area if it has one.
func _is_quest_prey(entity_name: String, at: Vector3, wanted: Array) -> bool:
	for w: Dictionary in wanted:
		if not (w["names"] as PackedStringArray).has(entity_name):
			continue
		var center: Vector3 = w["at"]
		if float(w["radius"]) <= 0.0 or Vector2(at.x - center.x, at.z - center.z).length() <= float(w["radius"]):
			return true
	return false


# A chevron over a person, a creature or a place, the same size on screen at
# any distance and any zoom (TeamTags.fit_marker: bug report 184).
# `over_body`: it marks a body under it, and stands with its point at `at`,
# not its middle, so it never covers them.
# `body` (a person's or creature's drawn model): it goes in that body's
# OverheadStack (bug report 232), its bottom on whatever's under it over
# their head (their hologram), not at `at`, which is only where it stands
# while nothing's drawn there to measure.
# `max_width` (m; 0: none): drawn no wider than this in the world, so past
# where it would be it shrinks on screen with distance (TeamTags.
# cap_marker_width; every chevron but the tracked quest's target's).
func _place_marker(key: String, texture: Texture2D, pixel_size: float, color: Color, at: Vector3,
		over_body := false, body: Node3D = null, max_width := TeamTags.CROWD_WIDTH) -> Sprite3D:
	var sprite: Sprite3D = _marker_nodes.get(key)
	var made := false
	if sprite == null or not is_instance_valid(sprite):
		sprite = Sprite3D.new()
		sprite.billboard = BaseMaterial3D.BILLBOARD_ENABLED
		sprite.fixed_size = true
		sprite.layers = TeamTags.LAYER
		_world_root.add_child(sprite)
		_marker_nodes[key] = sprite
		made = true
	sprite.texture = texture
	if body != null and body.is_inside_tree():
		OverheadStack.hold(body, sprite, OverheadStack.SLOT_CHEVRON, at.y - body.global_position.y)
		if made:
			sprite.position = at  # (till the stack's first layout)
	else:
		OverheadStack.release(sprite)
		sprite.position = at
	TeamTags.fit_marker(sprite, _marker_camera, pixel_size, color,
			sprite.global_position if sprite.is_inside_tree() else at, over_body)
	TeamTags.cap_marker_width(sprite, _marker_camera, max_width)
	return sprite


# The world's holograms (Battlefront's insignia, as over soldiers in a match):
# the Rebels', the Empire's, and Battlefront's command post icon for
# everyone else; from whichever exported map has them. null if none does.
func _world_holograms() -> TeamTags:
	if _holograms != null or _holograms_looked:
		return _holograms
	_holograms_looked = true
	var maps := DirAccess.open("res://imported_assets/maps")
	if maps == null:
		return null
	for map_name: String in maps.get_directories():
		var models := "maps/%s/models/" % map_name
		if FileAccess.file_exists("res://imported_assets/" + models + "com_icon_alliance.gltf") \
				and FileAccess.file_exists("res://imported_assets/" + models + "com_icon_imperial.gltf"):
			# (The clone-war sides' too: the Republic's and Separatists' quartermasters wear them.)
			var tags := TeamTags.new("res://imported_assets", {"images": {
					"alliance": models + "com_icon_alliance.gltf", "empire": models + "com_icon_imperial.gltf",
					"republic": models + "com_icon_republic.gltf", "cis": models + "com_icon_cis.gltf",
					# (A War Terminal's: the Republic's left half, the Empire's right.)
					"war": "splice:%scom_icon_republic.gltf|%scom_icon_imperial.gltf" % [models, models],
					"neutral": "hud/textures/hud_flag_icon.png", "quest": "gen:quest", "coins": "gen:coins",
					"chest": "gen:chest", "star": "gen:star", "trainer": "gen:trainer", "trainer_perk": "gen:trainer_perk",
					"cross": "gen:cross", "clone": "gen:clone",
					"wrench": "gen:wrench", "shuttle": "gen:shuttle", "fighter": "gen:fighter", "news": "gen:news"}})
			if tags.available():
				tags.max_distance = HOLO_MAX_DISTANCE
				_holograms = tags
			break
	return _holograms


# Whose side a Galaxies character is on, by their template. ASSUMPTION:
# troopers and Imperials are the Empire's, rebels the Rebellion's, and
# everyone else neutral.
static func side_of_template(template: String) -> String:
	var t := template.to_lower()
	for imperial: String in ["stormtrooper", "imperial", "scout_trooper", "dark_trooper", "_imp_", "storm_commando"]:
		if t.contains(imperial):
			return "empire"
	return "alliance" if t.contains("rebel") else "neutral"


# A soldier, bandit or player's hologram in the world (red or blue, as in a
# match); false if there are no holograms.
# `tint` (alpha 0: none): its color in place of friend's and enemy's (a city
# battle side's, CityBattleHud.side_color).
# `crowd`: no wider than TeamTags.CROWD_WIDTH, so a bandit pack's shrink at
# range rather than meet (bug report 232); false for a city battle's or a
# PvP flag's, which grow as a match's do, friend told from foe at range
# (the owner's call).
func show_combat_hologram(id: int, model: Node3D, side: String, friend: bool, alive: bool,
		height := TeamTags.HEIGHT, tint := Color(0, 0, 0, 0), crowd := true) -> bool:
	if _world_holograms() == null:
		return false
	_holograms.show(id, model, side, friend, alive, height, tint, 1.0, 0, Color(0, 0, 0, 0),
			TeamTags.CROWD_WIDTH if crowd else 0.0)
	return true


# A manned vehicle's (bug report 126): its driver's, `height` straight up
# over it, a starfighter's (`far`) drawn as big as a space battle's ships'.
func show_vehicle_hologram(id: int, vehicle: Node3D, side: String, friend: bool, height: float, far: bool,
		tint := Color(0, 0, 0, 0)) -> bool:
	if vehicle == null or _world_holograms() == null:
		return false
	_holograms.show_upright(id, vehicle, side, friend, true, height, VEHICLE_HOLO_FAR_SCALE if far else 1.0,
			VEHICLE_HOLO_FAR_SIZE if far else TeamTags.MAX_SIZE, tint)
	return true


const VEHICLE_HOLO_FAR_SCALE := 1.5  # (battle_ui's SHIP_TAG_SCALE and SHIP_TAG_MAX_SIZE)
const VEHICLE_HOLO_FAR_SIZE := 16.0


# Health and shield left (0..1; < 0: not shown) on `id`'s hologram (PvP's).
func set_hologram_vitals(id: int, health: float, shield: float) -> void:
	if _holograms != null:
		_holograms.set_vitals(id, health, shield)


# How clearly `id`'s hologram is seen, 0..1 (TeamTags.seen_of); 1 with none.
func hologram_seen(id: int) -> float:
	return _holograms.seen_of(id) if _holograms != null else 1.0


func forget_hologram(id: int) -> void:
	if _holograms != null:
		_holograms.forget(id)


# Over each shop (vendors, quartermasters: green), quest giver (yellow) and
# workbench (purple), a hologram: its keeper's faction's insignia if they
# have one, else what the place is: an exclamation mark for a quest giver, a
# stack of coins for somewhere to sell, a chest for a shop, a wrench for
# crafting. A quest giver with work waiting for you later is grey; with work
# open but all too easy for you, a grey mark outlined in the color it would
# have; with none left, they wear none. Then all the world's holograms
# turned, sized and faded for the camera.
#
# Which places wear which (a planet's hundreds of them) is gone through
# every HOLO_REFRESH s, not every frame: a place stays where it is, and a
# giver's state changing shows a moment later. Turning, sizing and fading
# them for the camera is each frame's.
const HOLO_REFRESH := 0.25
# m past which none is drawn: a place's, 3.5 m across at its largest, is a
# pixel or so wide by then (another town's, kilometers off, were dots).
const HOLO_MAX_DISTANCE := 2500.0
var _holo_wait := 0.0


func _update_place_holograms(client: Object, delta: float) -> void:
	if _world_holograms() == null or _world_root == null:
		return
	_holo_wait -= delta
	if _holo_wait <= 0.0:
		_holo_wait = HOLO_REFRESH
		_place_holograms(client)
	var camera := _world_root.get_viewport().get_camera_3d()
	if camera != null:
		_holograms.update(camera, delta, client.raycast)


func _place_holograms(client: Object) -> void:
	var looks: PackedStringArray = client.get_looks()
	var by_name := {}
	var by_entity := {}
	var people := {}  # name -> the ids of the world's people by that name (a place's keeper: _keeper)
	for r: Dictionary in ClientLists.of(client, &"get_remotes"):
		var look := int(r.get("look", 0))
		if look > 0:
			if not people.has(str(r["name"])):
				people[str(r["name"])] = []
			(people[str(r["name"])] as Array).append(int(r["id"]))
		if look > 0 and look <= looks.size():
			by_name[str(r["name"])] = looks[look - 1]
			by_entity[int(r["id"])] = looks[look - 1]
	var seen := {}
	_holo_stack.clear()
	# Whether the camera is under a roof (a cloning facility's hologram comes inside).
	var eye_camera := _world_root.get_viewport().get_camera_3d()
	var eye: Vector3 = eye_camera.global_position if eye_camera != null else Vector3.ZERO
	var indoors := eye_camera != null and float(client.raycast(eye, eye + Vector3.UP * 30.0)) >= 0.0
	# (None past where they're drawn: most of a planet's are in its other towns.)
	var far := HOLO_MAX_DISTANCE * HOLO_MAX_DISTANCE if eye_camera != null else INF
	var vendors: Array = ClientLists.of(client, &"get_vendors")
	var mine := {}  # (the character's professions, for the trainers' perk chevrons: read once)
	for vi in vendors.size():
		var v: Dictionary = vendors[vi]
		var kind := str(v.get("kind", ""))
		if kind == "travel_offworld" or (v["position"] as Vector3).distance_squared_to(eye) > far:
			continue  # another planet's starport (Stage 13), or too far to see
		if not is_shop(kind):
			# A service point: a star (gambling, data_terminal; a trainer's smaller and sharper, with a
			# chevron over it while they've a perk you could learn), a holoprojector (newsnet), coins (the
			# bank, bazaar), a shuttle (travel), a cross (clinics) or a ringed one, larger (cloning), in the
			# terminals' blue.
			var symbol: String = {"trainer": "trainer", "bank": "coins", "bazaar": "coins", "newsnet": "news",
					"gambling": "star", "data_terminal": "star", "travel": "shuttle", "starport": "shuttle",
					"camp_travel": "shuttle", "cloning": "clone"}.get(kind, "cross")
			if kind == "trainer" and _perk_waiting(client, str(v.get("detail", "")), mine):
				symbol = "trainer_perk"
			var key := "service:%d" % vi
			var height := HOLO_HEIGHT
			if kind != "cloning" and kind != "trainer":
				# a terminal (only a trainer is someone): over its top
				height = _height_over_prop(key, v["position"], HOLO_OVER_PROP, HOLO_HEIGHT)
			var scale := TRAINER_HOLO_SCALE if kind == "trainer" else PLACE_HOLO_SCALE
			if kind == "cloning":
				# A cloning facility is the building itself (its middle): its
				# hologram stands over its roof, to be seen from the street;
				# from inside (the camera under a roof, near), in its room,
				# where the roof doesn't hide it.
				if not _over_roofs.has(key):
					_over_roofs[key] = _height_over_roof(client, v["position"])
				height = _over_roofs[key]
				scale = CLONING_HOLO_SCALE
				if indoors and Vector2(eye.x - v["position"].x, eye.z - v["position"].z).length() < CLONING_INDOOR_REACH:
					height = HOLO_HEIGHT
					scale = PLACE_HOLO_SCALE
			_place_hologram(key, v["position"], symbol, TERMINAL_COLOR, seen, height, scale, Color(0, 0, 0, 0),
					null if kind == "cloning" else _keeper(people, v), 0.0 if kind == "cloning" else TeamTags.CROWD_WIDTH)
			continue
		var side := side_of_template(str(by_name.get(str(v["name"]), "")))
		var plain := "coins" if kind == "junk_dealer" else "chest"
		_place_hologram("vendor:%d" % vi, v["position"], side if side != "neutral" else plain, SHOP_COLOR, seen,
				HOLO_HEIGHT, PLACE_HOLO_SCALE, Color(0, 0, 0, 0), _keeper(people, v))
	var qms: Array = ClientLists.of(client, &"get_quartermasters")
	for qi in qms.size():
		var q: Dictionary = qms[qi]
		if (q["position"] as Vector3).distance_squared_to(eye) > far:
			continue
		var faction := str(q.get("faction", ""))
		var sym := "chest"
		match faction:
			"rebellion": sym = "alliance"
			"empire": sym = "empire"
			"republic": sym = "republic"
			"separatists": sym = "cis"
		_place_hologram("qm:%d" % qi, q["position"], sym, SHOP_COLOR, seen, HOLO_HEIGHT, PLACE_HOLO_SCALE,
				Color(0, 0, 0, 0), _keeper(people, q))
	for ri in _bare_recruiters.size():
		var r: Dictionary = _bare_recruiters[ri]
		if (r["position"] as Vector3).distance_squared_to(eye) > far:
			continue
		var rkey := "recruiter:%d" % ri
		_place_hologram(rkey, r["position"], "fighter" if str(r.get("kind", "")) == "space" else "war",
				TERMINAL_COLOR, seen, _height_over_prop(rkey, r["position"], HOLO_OVER_PROP, BARE_TERMINAL_HOLO_HEIGHT))
	var wbs: Array = ClientLists.of(client, &"get_workbenches")
	for wbi in wbs.size():
		var wb: Dictionary = wbs[wbi]
		if (wb["position"] as Vector3).distance_squared_to(eye) > far:
			continue
		var wkey := "workbench:%d" % wbi
		_place_hologram(wkey, wb["position"], "wrench", CRAFT_COLOR, seen,
				_height_over_prop(wkey, wb["position"], HOLO_OVER_PROP, STATION_HOLO_HEIGHT))
	var quests: Dictionary = ClientLists.dict(client, &"get_quests")
	for npc: Dictionary in ClientLists.of(client, &"get_quest_npcs"):
		if bool(npc.get("giver", false)) and (npc["position"] as Vector3).distance_squared_to(eye) <= far:
			var state := _giver_state(quests, str(npc["name"]))
			if state == GIVER_DONE:
				continue
			var template := str(by_entity.get(int(npc["entity"]), by_name.get(str(npc["name"]), "")))
			# (A turn-in's, and too-easy work's, the mark itself: an outline goes round only that.)
			var icon := giver_icon(quests, str(npc["name"]), state, template)
			var color := _giver_color(quests, str(npc["name"]), state, GIVER_COLOR)
			_place_hologram("giver:" + str(npc["name"]), npc["position"], icon, color, seen,
					HOLO_HEIGHT, PLACE_HOLO_SCALE, _giver_outline(quests, str(npc["name"]), state),
					OverheadStack.body_of(int(npc["entity"])))
	for key: String in _holo_anchors.keys():
		if not seen.has(key):
			_holograms.forget(key.hash())
			(_holo_anchors[key] as Node).queue_free()
			_holo_anchors.erase(key)


# Whether a trainer teaching `detail` (profession ids, comma-separated) has
# a perk you could learn now, as their screen would offer it: one of a
# level's pair at a level you've reached, neither of the two known, in a
# pool that isn't full (credits aside). Perks that don't work yet don't
# count. `mine` holds the character's professions for one pass, and what
# each trainer's answer was.
func _perk_waiting(client: Object, detail: String, mine: Dictionary) -> bool:
	if mine.is_empty():
		var levels := {}
		var known := {}
		for p: Dictionary in ClientLists.of(client, &"get_professions"):
			levels[str(p["id"])] = int(_store.profession_level(int(p["xp"]))["level"]) if _store != null else 1
			known[str(p["id"])] = p.get("perks", [])
		mine["levels"] = levels
		mine["known"] = known
		mine["counts"] = _known_count(client)
		mine["cap"] = int(_store.get_perk_cap()) if _store != null else 10
		mine["trainers"] = {}
	var answers: Dictionary = mine["trainers"]
	if answers.has(detail):
		return answers[detail]
	var waiting := false
	for def: Dictionary in _professions_of(detail):
		if int((mine["counts"] as Dictionary).get(str(def.get("pool", "combat")), 0)) >= int(mine["cap"]):
			continue
		var id := str(def.get("id", ""))
		var level := int((mine["levels"] as Dictionary).get(id, 1))
		var known: Array = (mine["known"] as Dictionary).get(id, [])
		var perks: Array = def.get("perks", [])
		var at := 0
		while not waiting and at + 1 < perks.size():
			var pair: Array = [perks[at], perks[at + 1]]
			at += 2
			if str(pair[0].get("id", "")) in known or str(pair[1].get("id", "")) in known:
				continue
			for perk: Dictionary in pair:
				if int(perk.get("level", 0)) <= level and str(perk.get("needs", "")) == "":
					waiting = true
		if waiting:
			break
	answers[detail] = waiting
	return waiting


# A quest giver's hologram (bug report 257): their faction's emblem if
# they wear its uniform (`template`) and all they have for you is faction
# work (the server's "faction" line: a war's or a themepark's); else the
# quest mark, its color their work's line's (_giver_color: Getting
# Started's blue). A turn-in's and too-easy work's, the mark always.
static func giver_icon(quests: Dictionary, giver: String, state: int, template: String) -> String:
	if state == GIVER_TURNIN or state == GIVER_EASY:
		return "quest"
	var side := side_of_template(template)
	var line := str((quests.get("giver_lines", {}) as Dictionary).get(giver, ""))
	return side if side != "neutral" and line == FACTION_LINE else "quest"


# Whether a quest giver has a turn-in ready (GIVER_TURNIN), work for you now
# (GIVER_READY), open but all too easy for you (GIVER_EASY), later or under
# way (GIVER_WAITING), or none left (GIVER_DONE).
func _giver_state(quests: Dictionary, giver: String) -> int:
	for q: Dictionary in quests.get("active", []):
		if str(q.get("step_npc", "")) == giver:
			var needed := int(q.get("needed", 0))
			if needed <= 0 or int(q.get("count", 0)) >= needed:
				return GIVER_TURNIN
	if (quests.get("ready_givers", PackedStringArray()) as PackedStringArray).has(giver):
		return GIVER_READY
	if (quests.get("easy_givers", PackedStringArray()) as PackedStringArray).has(giver):
		return GIVER_EASY
	if (quests.get("waiting_givers", PackedStringArray()) as PackedStringArray).has(giver):
		return GIVER_WAITING
	return GIVER_DONE


# A giver's marker color for its state: a turn-in's orange; work for you in
# `ready` (a Getting Started giver's in its line's cyan); work later grey,
# the same grey for every giver.
func _giver_color(quests: Dictionary, giver: String, state: int, ready: Color) -> Color:
	if state == GIVER_TURNIN:
		return GIVER_TURNIN_COLOR
	if state != GIVER_READY:
		return GIVER_WAITING_COLOR
	var line := str((quests.get("giver_lines", {}) as Dictionary).get(giver, ""))
	return QuestLines.tint_of(line) if line == "starter" else ready


# The outline round a giver's hologram (none: alpha 0): too-easy work's (its
# mark grey) in the color its work would have, yellow, or a Getting Started
# giver's cyan.
func _giver_outline(quests: Dictionary, giver: String, state: int) -> Color:
	if state != GIVER_EASY:
		return Color(0, 0, 0, 0)
	return _giver_color(quests, giver, GIVER_READY, GIVER_COLOR)


# A hologram's height over `at` to stand `margin` m over the top of the
# terminal or station there (its model in the city, measured: they're from
# a knee-high console to a crafting station 2.9 m tall, and `at` is the
# floor's height round it, so not always its foot); `fallback` where the city
# has none there. Measured once per place.
func _height_over_prop(key: String, at: Vector3, margin: float, fallback: float) -> float:
	if _over_props.has(key):
		return _over_props[key]
	var world: Node = _world_root.get("_world") if _world_root != null else null
	if world == null or not world.has_meta(SwgCity.PROPS):
		return fallback  # (not loaded yet: not cached)
	var top := SwgCity.prop_top(world, at)
	if is_nan(top):  # (the server's spot a floor off: a house's cellar under it)
		top = SwgCity.prop_top(world, at, 1.2, 15.0, 15.0)
	var height := fallback if is_nan(top) else top - at.y + margin
	_over_props[key] = height
	return height


# Where a quest's waypoint marker stands: over its terminal or station if
# one is there, else over the place (2.2 m). A step's Position is known only
# across (y 0): it's put on the floor there first (from the player's height,
# 30 m up, down), once it can be.
func _waypoint_marker(client: Object, at: Vector3, own: Vector3) -> Vector3:
	var key := "%.1f,%.1f" % [at.x, at.z]
	if absf(at.y) >= 0.001:
		return at + Vector3.UP * 2.2  # a person (where they stand)
	if _waypoint_ground.has(key):
		at = _waypoint_ground[key]
	else:
		# From over the terrain there too: a hilltop more than 30 m over you
		# (the swoop gang's in Respect) put the start inside the hill and the
		# marker far under it. (A step's place without a height is outdoors.)
		var terrain := float(client.get_ground_height(at.x, at.z, -1e9))
		var from := Vector3(at.x, maxf(own.y + 30.0, terrain + 3.0), at.z)
		var to := Vector3(at.x, minf(own.y - 30.0, terrain - 3.0), at.z)
		var t := float(client.raycast(from, to))
		if t < 0.0:
			return Vector3(at.x, own.y + 2.2, at.z)  # (not loaded there yet)
		at = from.lerp(to, t)
		_waypoint_ground[key] = at
	return at + Vector3.UP * _height_over_prop("waypoint:" + key, at, CHEVRON_OVER_PROP, 2.2)


# The person keeping a place (a shop's vendor, a trainer, a quartermaster):
# one of the world's people by its name (`people`: name -> ids) drawn within
# PERSON_REACH of it, whose head its hologram stands on; null if none is.
func _keeper(people: Dictionary, place: Dictionary) -> Node3D:
	var at: Vector3 = place["position"]
	for id: int in people.get(str(place.get("name", "")), []):
		var body := OverheadStack.body_of(id)
		if body != null and body.is_inside_tree() \
				and Vector2(body.global_position.x - at.x, body.global_position.z - at.z).length() <= PERSON_REACH:
			return body
	return null


# A hologram's height over `at` to stand over whatever roof is over it (none:
# HOLO_HEIGHT).
func _height_over_roof(client: Object, at: Vector3) -> float:
	var from := at + Vector3.UP * 40.0
	var to := at + Vector3.UP * 0.5
	var t := float(client.raycast(from, to))
	if t < 0.0:
		return HOLO_HEIGHT
	return maxf(HOLO_HEIGHT, from.lerp(to, t).y - at.y + 2.4)


# `body`: the person keeping it (_keeper, a giver's own), whose head the
# spot's holograms stand on (OverheadStack: bug report 232); null for a
# terminal's or a station's, or one not drawn yet: over the spot, `height` up.
# `max_width` (TeamTags.show's): TeamTags.CROWD_WIDTH wide at most,
# shrinking at range (bug report 232); 0, no cap (the cloning facility's: a
# landmark over its roof, seen across the town).
func _place_hologram(key: String, at: Vector3, side: String, color: Color, seen: Dictionary,
		height := HOLO_HEIGHT, scale := PLACE_HOLO_SCALE, outline := Color(0, 0, 0, 0), body: Node3D = null,
		max_width := TeamTags.CROWD_WIDTH) -> void:
	if not war_zone.is_empty():
		var c: Vector3 = war_zone["center"]
		if Vector2(at.x - c.x, at.z - c.z).length() <= float(war_zone["radius"]):
			return  # (not seen: forgotten, for the battle)
	# Several at one spot (a trainer of two professions who gives quests
	# too) stand one over another, not all in one place; the same icon there
	# twice is shown once.
	var flat := Vector2(at.x, at.z)
	var cell := Vector2i(floori(at.x / HOLO_STACK_REACH), floori(at.z / HOLO_STACK_REACH))
	var spot: Dictionary = {}
	for dx in range(-1, 2):
		for dz in range(-1, 2):
			for other: Dictionary in _holo_stack.get(cell + Vector2i(dx, dz), []):
				if spot.is_empty() and (other["at"] as Vector2).distance_to(flat) <= HOLO_STACK_REACH:
					spot = other
	if spot.is_empty():
		spot = {"at": flat, "looks": [], "anchors": [], "body": null}
		if not _holo_stack.has(cell):
			_holo_stack[cell] = []
		(_holo_stack[cell] as Array).append(spot)
	var here: Array = spot["looks"]
	var look := "%s %s %s" % [side, color.to_html(), outline.to_html()]
	if here.has(look):
		return
	var stack := here.size()
	here.append(look)
	seen[key] = true
	var anchor: Node3D = _holo_anchors.get(key)
	if anchor == null:
		anchor = Node3D.new()
		_world_root.add_child(anchor)
		_holo_anchors[key] = anchor
	anchor.position = at
	# One stack per spot: on its keeper's head once one's drawn, else over
	# the spot's first place, at its height.
	if spot["body"] == null and body != null:
		spot["body"] = body
		for earlier: Node3D in spot["anchors"]:
			OverheadStack.set_body(earlier, body)
	(spot["anchors"] as Array).append(anchor)
	OverheadStack.set_body(anchor, spot["body"] if spot["body"] != null else spot["anchors"][0])
	_holograms.show(key.hash(), anchor, side, true, true, height, color, scale, stack, outline, max_width)


# A practice target's damage per second over the last few seconds (0 when
# it's not been hit), for the aim's readout.
func target_dps(id: int) -> float:
	return float((_target_nodes.get(id, {}) as Dictionary).get("dps", 0.0))


func at_lootable_corpse(client: Object) -> Dictionary:
	if client == null or not client.is_spawned():
		return {}
	var position: Vector3 = client.get_presented()["position"]
	var best: Dictionary = {}
	var best_d := INF
	for c: Dictionary in client.get_corpses():
		var items: Array = c.get("items", [])
		if items.is_empty():
			continue
		var at: Vector3 = c["position"]
		var d := Vector2(position.x - at.x, position.z - at.z).length()
		if d <= 5.5 and _aim_cost(client, at) < best_d:
			best_d = _aim_cost(client, at)
			best = c
	return best


func record_target_event(event: Dictionary) -> void:
	var vid := int(event.get("victim", 0))
	if not _target_nodes.has(vid):
		return
	var entry: Dictionary = _target_nodes[vid]
	if event.get("kind", "") == "hit":
		var dmg := float(event.get("damage", 0.0))
		entry["last_dmg"] = dmg
		entry["flash"] = 0.15
		var hits: Array = entry["hits"]
		hits.append({"t": Time.get_ticks_msec() / 1000.0, "dmg": dmg})


func take_notice_lines() -> PackedStringArray:
	var out := _notice_lines.duplicate()
	_notice_lines.clear()
	return out


func notice_text() -> String:
	return _notice


func notice_time() -> float:
	return _notice_time


# (Admin report 258: with none of them open, what's gathered here for the
# screens, a dozen of the client's lists, isn't wanted each frame.)
const SCREEN_SYNC_IDLE_MS := 250
var _screen_sync_until := 0


# The character loadouts' names as shown (admin report 292: no slot numbers;
# LoadoutNames): made again when a loadout changes, and each second for its
# weapons (the inventory is not copied every frame).
func _loadout_names(client: Object, los: Array) -> Dictionary:
	var key := ""
	for lo: Dictionary in los:
		key += "%d|%s|%d|%d;" % [int(lo.get("slot_index", 0)), str(lo.get("name", "")), int(lo.get("primary_id", 0)),
				int(lo.get("sidearm_id", 0))]
	var now := Time.get_ticks_msec()
	if key != _lo_names_key or now - _lo_names_at > 1000:
		_lo_names_key = key
		_lo_names_at = now
		var store := _crafting_store
		var item_name := func(def_id: String) -> String:
			return str(store.item_display_name(def_id, 0)) if store != null and store.has_method("item_display_name") else def_id
		_lo_names = LoadoutNames.character_names(los, client.get_inventory(), item_name)
	return _lo_names


# `each_frame`: update_hub's call, put off while no screen is open.
func _sync_screen_data(client: Object, each_frame := false) -> void:
	if each_frame and PerfSwitches.screen_sync and not is_any_screen_open():
		var now := Time.get_ticks_msec()
		if now < _screen_sync_until:
			return
		_screen_sync_until = now + SCREEN_SYNC_IDLE_MS
	var status: Dictionary = client.get_player_status()
	if _slot_screen != null and _slot_screen.visible and client.has_method("get_slot_spin"):
		_slot_screen.credits = int(status.get("credits", 0))
		_slot_screen.last_spin = client.get_slot_spin()
	if _arcade_screen != null and _arcade_screen.visible and client.has_method("get_arcade"):
		_arcade_screen.credits = int(status.get("credits", 0))
		_arcade_screen.state = client.get_arcade()
	if _arcade_screen != null and _arcade_screen.playing_now() != 0:
		var steps: PackedInt32Array = _arcade_screen.take_steps()
		if not steps.is_empty():
			client.arcade_steps(_arcade_screen.playing_now(), steps)
	if _sabacc_screen != null and _sabacc_screen.visible and client.has_method("get_sabacc"):
		_sabacc_screen.state = client.get_sabacc()
		_sabacc_screen.inventory = client.get_inventory()
	if _roulette_screen != null and _roulette_screen.visible and client.has_method("get_roulette_spin"):
		_roulette_screen.credits = int(status.get("credits", 0))
		_roulette_screen.last_spin = client.get_roulette_spin()
	var inv: Array = client.get_inventory()
	var los: Array = client.get_character_loadouts()
	var active := int(status.get("active_loadout", 0))
	if _inv_screen != null:
		_inv_screen.credits = int(status.get("credits", 0))
		_inv_screen.faction_points = int(status.get("faction_points", 0))
		_inv_screen.active_loadout_idx = active
		_inv_screen.inventory = inv
		_inv_screen.loadouts = los
		var worn_lo: Dictionary = {}
		for lo: Dictionary in los:
			if int(lo.get("slot_index", -1)) == active:
				worn_lo = lo
				break
		_inv_screen.field_workshop = _garb_worn(inv, worn_lo).has("field_workshop")
		# Within reach of a crafting station (the workbench's own check, any
		# kind): the Salvage button. Only worked out while the screen's up.
		_inv_screen.at_bench = _inv_screen.visible and not at_workbench(client).is_empty()
		if client.has_method("get_ship_loadouts"):
			_inv_screen.ship_loadouts = client.get_ship_loadouts()
		if client.has_method("get_beacon"):
			_inv_screen.beacon = client.get_beacon()  # (admin report 275)
		if client.has_method("get_specialist") and (_inv_screen.visible or not each_frame):
			# The datapad's companions: its Companions tab and Companion slot (bug report 309).
			_inv_screen.companions = client.get_specialist().get("companions", [])
			if _inv_screen.companion_book.is_empty() and FileAccess.file_exists("res://" + SPECIALIST_BOOK):
				_inv_screen.companion_book = client.get_specialist_book(ProjectSettings.globalize_path("res://" + SPECIALIST_BOOK))
		_inv_screen.refresh_data()
	if _qm_screen != null:
		_qm_screen.credits = int(status.get("credits", 0))
		_qm_screen.gm = bool(status.get("gm", false))  # (docs/GM.md)
		_qm_screen.faction_points = int(status.get("faction_points", 0))
		_qm_screen.pvp = {"side": int(status.get("pvp_side", -1)), "kind": int(status.get("pvp_kind", 0)),
				"unflag_in": int(status.get("unflag_in", 0))}
		_qm_screen.reputation = client.get_reputation()
		if client.has_method("get_blueprints"):
			_qm_screen.known = client.get_blueprints()
		_qm_screen.professions = client.get_professions()  # (the Mk its gear is sold at)
		_qm_screen.inventory = inv
		var cur_lo: Dictionary = {}
		for lo: Dictionary in los:
			if int(lo.get("slot_index", -1)) == active:
				cur_lo = lo
				break
		_qm_screen.active_loadout = cur_lo
		if _qm_screen.visible:
			_qm_screen.queue_redraw()
	if _vendor_screen != null:
		_vendor_screen.credits = int(status.get("credits", 0))
		_vendor_screen.gm = bool(status.get("gm", false))
		_vendor_screen.inventory = inv
		var cur_lo: Dictionary = {}
		for lo: Dictionary in los:
			if int(lo.get("slot_index", -1)) == active:
				cur_lo = lo
				break
		_vendor_screen.active_loadout = cur_lo
		_vendor_screen.fixer = _garb_worn(inv, cur_lo).has("fixers_suit")
		if _vendor_screen.visible:
			_vendor_screen.queue_redraw()
	if _profession_screen != null:
		var progress := {}
		var known := {}
		for p: Dictionary in client.get_professions():
			progress[str(p["id"])] = int(p["xp"])
			known[str(p["id"])] = p.get("perks", [])
		_profession_screen.progress = progress
		_profession_screen.known = known
		if _profession_screen.visible:
			_profession_screen.queue_redraw()
	if _trainer_screen != null:
		var learned := {}
		for p: Dictionary in client.get_professions():
			var xp := int(p["xp"])
			var level := int(_store.profession_level(xp)["level"]) if _store != null else 1
			learned[str(p["id"])] = {"xp": xp, "level": level, "trained": int(p.get("trained", 0)),
					"paid": int(p.get("paid", 0)), "perks": p.get("perks", []), "paid_perks": p.get("paid_perks", [])}
		_trainer_screen.progress = learned
		_trainer_screen.known_counts = _known_count(client)
		_trainer_screen.credits = int(status.get("credits", 0))
		if _trainer_screen.visible:
			_trainer_screen.professions = _professions_of(_trainer_detail(client))
			_trainer_screen.queue_redraw()
	if _bank_screen != null:
		var bank: Dictionary = client.get_bank()
		_bank_screen.credits = int(status.get("credits", 0))
		_bank_screen.bank_credits = int(bank.get("credits", 0))
		_bank_screen.inventory = inv
		_bank_screen.bank_items = bank.get("items", [])
		_bank_screen.catalog = _catalog
		if _bank_screen.visible:
			_bank_screen.queue_redraw()
	if _workbench_screen != null:
		# Spawns' names and stats (docs/HOUSING.md, Part 3), as the server tells of them.
		var version := int(client.get_resources_version())
		if version != _resources_version:
			_resources_version = version
			_workbench_screen.resources = _static_resources + client.get_known_resources()
		_workbench_screen.materials = client.get_materials()
		_workbench_screen.presets = client.get_presets()
		if client.has_method("get_blueprints"):
			_workbench_screen.blueprints = client.get_blueprints()
		_workbench_screen.inventory = inv
		_workbench_screen.loadouts = los
		var prof_xp := {}
		var prof_perks := {}
		for p: Dictionary in client.get_professions():
			prof_xp[str(p["id"])] = int(p["xp"])
			prof_perks[str(p["id"])] = PackedStringArray(p.get("perks", []))
		_workbench_screen.professions = prof_xp
		_workbench_screen.perks = prof_perks
		# The Gene Lab's samples, and the droid chassis and modules (specialists.ini).
		if _workbench_screen.visible and client.has_method("get_specialist"):
			_workbench_screen.spec = client.get_specialist()
			if _workbench_screen.book.is_empty() and FileAccess.file_exists("res://" + SPECIALIST_BOOK):
				_workbench_screen.book = client.get_specialist_book(ProjectSettings.globalize_path("res://" + SPECIALIST_BOOK))
		if _workbench_screen.visible:
			_workbench_screen.queue_redraw()


# How many perks the character knows in each pool, combat
# and noncombat (docs/PERKS.md: at most the store's perk cap in each).
func _known_count(client: Object) -> Dictionary:
	var counts := {"combat": 0, "noncombat": 0}
	for p: Dictionary in client.get_professions():
		var id := str(p["id"])
		for def: Dictionary in _professions:
			if str(def.get("id", "")) != id:
				continue
			var pool := str(def.get("pool", "combat"))
			var count := (p.get("perks", []) as Array).size()
			counts[pool] = int(counts.get(pool, 0)) + count
	return counts


# What the trainer whose screen is open teaches (their `detail`).
func _trainer_detail(client: Object) -> String:
	for v: Dictionary in client.get_vendors():
		if str(v["name"]) == _trained_by and str(v["kind"]) == "trainer":
			return str(v.get("detail", ""))
	return ""


# The shooting range's targets are practice droids: Galaxies' battle droid
# (exported with the town's people, as droid companions are), standing idle
# and facing you; a box and ball if the export hasn't it.
const TARGET_MODEL := "battle_droid"
var _target_model: Node3D = null
var _target_model_tried := ""


func _target_droid(client: Object) -> Node3D:
	var path := "res://" + ProjectSettings.localize_path(str(client.get_bake())).trim_prefix("res://") \
			+ "_city/people/" + TARGET_MODEL + ".gltf"
	if path != _target_model_tried:
		_target_model_tried = path
		if _target_model != null:
			_target_model.free()
		_target_model = null
		var document := GLTFDocument.new()
		var state := GLTFState.new()
		if FileAccess.file_exists(path) and document.append_from_file(path, state) == OK:
			_target_model = document.generate_scene(state) as Node3D
	if _target_model == null:
		return null
	var model := _target_model.duplicate() as Node3D
	var player: AnimationPlayer = null
	for node: Node in model.find_children("*", "AnimationPlayer", true, false):
		player = node as AnimationPlayer
		break
	if player != null and not player.get_animation_list().is_empty():
		var clip := player.get_animation_list()[0]
		for name: String in player.get_animation_list():
			if name.to_lower().contains("idle"):
				clip = name
				break
		var anim := player.get_animation(clip)
		if anim != null:
			anim.loop_mode = Animation.LOOP_LINEAR
		player.play(clip)
	return model

# What this keeps out of the tree to copy (the practice droid, the quest
# objects' looks) goes with it: nodes left at exit crash the release build's
# shutdown (rendering/model_templates.gd).
func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE:
		if _target_model != null and is_instance_valid(_target_model):
			_target_model.free()
		for scene: Variant in _look_scenes.values():
			if scene != null and is_instance_valid(scene):
				(scene as Node).free()


func _update_targets(client: Object, delta: float) -> void:
	var targets: Array = client.get_targets()
	var seen := {}
	var now_s := Time.get_ticks_msec() / 1000.0
	var own: Vector3 = client.get_presented()["position"] if client.is_spawned() else Vector3.ZERO
	for t: Dictionary in targets:
		var id := int(t["id"])
		seen[id] = true
		if not _target_nodes.has(id):
			var root := Node3D.new()
			var body := Node3D.new()
			root.add_child(body)
			var mat := StandardMaterial3D.new()
			mat.albedo_color = Color(0.85, 0.28, 0.22)
			var droid := _target_droid(client)
			if droid != null:
				# Hit: a flash over its own colors.
				var flash := StandardMaterial3D.new()
				flash.albedo_color = Color(1.0, 0.85, 0.3, 0.0)
				flash.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
				flash.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
				for m: Node in droid.find_children("*", "MeshInstance3D", true, false):
					(m as MeshInstance3D).material_overlay = flash
				body.add_child(droid)
				_world_root.add_child(root)
				_target_nodes[id] = {"root": root, "body": body, "mat": flash, "droid": true,
						"hits": [], "last_dmg": 0.0, "flash": 0.0}
				continue
			var torso := MeshInstance3D.new()
			var tmesh := BoxMesh.new()
			tmesh.size = Vector3(0.55, 1.15, 0.25)
			torso.mesh = tmesh
			torso.material_override = mat
			torso.position = Vector3.UP * 0.85
			body.add_child(torso)
			var head := MeshInstance3D.new()
			var hmesh := SphereMesh.new()
			hmesh.radius = 0.18
			hmesh.height = 0.36
			head.mesh = hmesh
			head.material_override = mat
			head.position = Vector3.UP * 1.62
			body.add_child(head)
			_world_root.add_child(root)
			_target_nodes[id] = {"root": root, "body": body, "mat": mat,
					"hits": [], "last_dmg": 0.0, "flash": 0.0}

		var entry: Dictionary = _target_nodes[id]
		var root: Node3D = entry["root"]
		root.position = t["position"]
		var body: Node3D = entry["body"]
		var alive := bool(t["alive"])
		body.rotation.x = lerpf(body.rotation.x, 0.0 if alive else -PI * 0.48, minf(1.0, 12.0 * delta))
		entry["flash"] = maxf(0.0, float(entry["flash"]) - delta)
		if entry.get("droid", false):
			(entry["mat"] as StandardMaterial3D).albedo_color.a = 0.55 if float(entry["flash"]) > 0.0 else 0.0
			# Facing whoever's shooting at it (you).
			var to := Vector2(own.x - root.position.x, own.z - root.position.z)
			if alive and to.length() > 0.5:
				root.rotation.y = lerp_angle(root.rotation.y, atan2(to.x, to.y), minf(1.0, 4.0 * delta))
		else:
			(entry["mat"] as StandardMaterial3D).albedo_color = Color(1.0, 0.85, 0.3) if float(entry["flash"]) > 0.0 else Color(0.85, 0.28, 0.22)
		var hits: Array = entry["hits"]
		while not hits.is_empty() and now_s - float(hits[0]["t"]) > 5.0:
			hits.pop_front()
		var total := 0.0
		for h: Dictionary in hits:
			total += float(h["dmg"])
		var span := maxf(1.0, now_s - float(hits[0]["t"])) if hits.size() > 1 else 1.0
		var dps := total / span if not hits.is_empty() else 0.0
		entry["dps"] = dps
		if _world_holograms() != null:
			_holograms.show(TARGET_HOLO_ID + id, root, "neutral", false, alive)

	for id: int in _target_nodes.keys():
		if not seen.has(id):
			var r: Node = _target_nodes[id]["root"]
			if is_instance_valid(r):
				r.queue_free()
			_target_nodes.erase(id)
			forget_hologram(TARGET_HOLO_ID + id)


func update_hub(client: Object, world: Node3D, delta: float, pause_visible: bool,
		center_label: Label, match_label: RichTextLabel) -> void:
	_notice_time = maxf(0.0, _notice_time - delta)
	_popup_time = maxf(0.0, _popup_time - delta)
	for f: Dictionary in _feed:
		f["time"] = float(f["time"]) - delta
	_feed = _feed.filter(func(f: Dictionary) -> bool: return float(f["time"]) > 0.0)
	_level_up_time = maxf(0.0, _level_up_time - delta)
	if _level_up_time <= 0.0:
		if not _level_up_queue.is_empty():
			_level_up_active = _level_up_queue.pop_front()
			_level_up_time = 5.0
			UiSounds.play(&"level_up")
		else:
			_level_up_active = {}
	if client == null or not client.is_spawned():
		if _feed_hud != null:
			_feed_hud.visible = false
		return
	add_recruiters(client, world)
	if _container_screen != null and _container_screen.visible:
		_container_screen.step(client, delta)
	if _stall_screen != null and _stall_screen.visible:
		_stall_screen.step(client, delta)
	if _city_quest_screen != null and _city_quest_screen.visible:
		_city_quest_screen.waypoint = _own_waypoint
		_city_quest_screen.step(client, delta)
	if _structure_screen != null and _structure_screen.visible:
		_structure_screen.step(client, delta)
		var own: Vector3 = client.get_presented()["position"]
		if _structure_door != Vector3.INF and own.distance_to(_structure_door) > 8.0:
			close_all_screens()  # (walked away from its door)
	var in_hub: bool = client.is_spawned() and not ClientLists.of(client, &"get_recruiters").is_empty() and client.get_match().is_empty()
	if in_hub:
		_update_targets(client, delta)
		_update_corpse_markers(client)
		_update_place_holograms(client, delta)
		if _quest_screen != null and _hub_hud != null:
			_update_quest_hud(client)
	_check_profession_level_ups(client)
	# A queued battle pays as it's earned (bug report 76): its gains float up
	# there too, as in the world.
	var in_match: bool = not client.get_match().is_empty()
	if in_hub or in_match:
		_watch_gains(client, delta)
	if in_hub:
		_maybe_welcome(client, delta)
	var status: Dictionary = client.get_player_status()
	if in_hub:
		_update_lights(client, status, delta)
	if int(status.get("notice_id", 0)) != _notice_id:
		_notice_id = int(status["notice_id"])
		var incoming := str(status.get("notice", ""))
		var rest := _take_level_ups(incoming)
		if rest == "":
			pass
		elif _is_outcome(rest):
			_notice = rest
			_notice_time = 10.0
			UiSounds.play(&"notice")
		elif _popup_for(rest):
			UiSounds.play(&"notice")
		else:
			_push_feed(rest)
		if incoming != "":
			print("notice: ", incoming)
			_notice_lines.append(incoming)
			if _qm_screen != null and _qm_screen.visible:
				_qm_screen.feedback = incoming
			if _vendor_screen != null and _vendor_screen.visible:
				_vendor_screen.feedback = incoming
			if _workbench_screen != null and _workbench_screen.visible:
				_workbench_screen.feedback = incoming
			if _trainer_screen != null and _trainer_screen.visible:
				_trainer_screen.feedback = incoming
			if _bank_screen != null and _bank_screen.visible:
				_bank_screen.feedback = incoming
			if _loot_screen != null and _loot_screen.visible:
				_loot_screen.feedback = incoming

	# Comms, one at a time, each long enough to read; and in the log.
	for comm: Dictionary in client.take_comms():
		_comm_queue.append(comm)
		var from := str(comm.get("from", ""))
		_notice_lines.append(("%s (comm): %s" % [from, comm["text"]]) if from != "" else "Comm: " + str(comm["text"]))
	_comm_time = maxf(0.0, _comm_time - delta)
	if _comm_time <= 0.0:
		_comm_active = {}
		if not _comm_queue.is_empty():
			_comm_active = _comm_queue.pop_front()
		if not _comm_active.is_empty():
			_comm_time = clampf(4.0 + str(_comm_active["text"]).length() / 14.0, 7.0, 18.0)
			UiSounds.play(&"comm")

	_sync_screen_data(client, true)

	if _hub_hud == null or _terminal_screen == null:
		if not ClientLists.of(client, &"get_recruiters").is_empty() and client.get_match().is_empty():
			_update_hub_text_hud(client, center_label, match_label)
		return

	# (The dead reach nothing: what was open closes, and nothing opens.)
	var reach: bool = in_hub and bool(client.get_presented()["alive"])
	# (A city battle's town answers with none of its terminals or people: in_war_zone.)
	_war_closed = false
	var terminal: Dictionary = _unless_war(at_recruiter(client)) if reach else {}
	var qm: Dictionary = _unless_war(at_quartermaster(client)) if reach else {}
	var vendor: Dictionary = _unless_war(at_vendor(client)) if reach else {}
	var service: Dictionary = _unless_war(at_service(client)) if reach else {}
	var wb: Dictionary = _unless_war(at_workbench(client)) if reach else {}
	var box: Dictionary = at_container(client) if reach else {}
	var stall: Dictionary = at_player_vendor(client) if reach else {}
	var city_quests: Dictionary = at_city_quest_terminal(client) if reach else {}
	var corpse: Dictionary = at_lootable_corpse(client) if reach else {}
	var quest_npc: Dictionary = _unless_war(at_quest_npc(client)) if reach else {}
	var mission_terminal: Dictionary = _unless_war(at_mission_terminal(client)) if reach else {}
	var quest_object: Dictionary = at_quest_object(client) if reach else {}
	var lift: Dictionary = at_lift(client) if reach else {}
	var ship: Dictionary = at_city_ship(client) if reach else {}
	var apply: Dictionary = at_apply_target(client) if reach else {}
	if _terminal_screen.visible and terminal.is_empty():
		close_all_screens()
	if _qm_screen != null and _qm_screen.visible and qm.is_empty():
		close_all_screens()
	if _vendor_screen != null and _vendor_screen.visible and vendor.is_empty():
		close_all_screens()
	if (_trainer_screen != null and _trainer_screen.visible or _bank_screen != null and _bank_screen.visible or _info_screen != null and _info_screen.visible \
			or _slot_screen != null and _slot_screen.visible or _roulette_screen != null and _roulette_screen.visible \
			or _arcade_screen != null and _arcade_screen.visible \
			or _sabacc_screen != null and _sabacc_screen.visible) \
			and service.is_empty():
		close_all_screens()
	if _loot_screen != null and _loot_screen.visible and not reach:
		close_all_screens()
	if _loot_screen != null and _loot_screen.visible:
		var cid := int(_loot_screen.corpse.get("entity_id", 0))
		var found_corpse: Dictionary = {}
		for c: Dictionary in client.get_corpses():
			if int(c.get("entity_id", 0)) == cid and not (c.get("items", []) as Array).is_empty():
				found_corpse = c
				break
		if found_corpse.is_empty():
			close_all_screens()
		else:
			var own_pos: Vector3 = client.get_presented()["position"]
			var cpos: Vector3 = found_corpse["position"]
			if Vector2(own_pos.x - cpos.x, own_pos.z - cpos.z).length() > 7.0:
				close_all_screens()
			else:
				_loot_screen.corpse = found_corpse
				_loot_screen.queue_redraw()
	var factions: PackedStringArray = client.get_factions()
	var queued: int = int(status.get("team", -1)) if status.get("queue", "none") == "queued" else -1
	var sides: Array = []
	for i in factions.size():
		sides.append({"name": factions[i], "icon": _side_icon(factions[i], i)})
	if _terminal_screen.visible:
		_terminal_screen.title = str(terminal["name"])
		_terminal_screen.kind = str(terminal.get("kind", "ground"))
		_terminal_screen.sides = sides
		_terminal_screen.queued = queued
		_terminal_screen.battlefield = str(status.get("battlefield", ""))
		_terminal_screen.starts_in = float(status.get("starts_in", 0))
		_terminal_screen.in_queue = int(status.get("in_queue", 0))
		_terminal_screen.keys = {"leave": _key_name("leave_queue"), "close": "Esc"}
		_terminal_screen.battles = client.get_battle_choices()  # an admin's: picking the battlefield
		_terminal_screen.queue_redraw()
	_hub_hud.visible = in_hub and not (pause_visible or is_any_screen_open())
	# The prompt is for what the interact key would use: the one aimed at.
	var aimed := _aim_pick(client, {"quest_object": quest_object, "apply": apply, "lift": lift, "ship": ship,
			"recruiter": terminal, "qm": qm, "service": service, "vendor": vendor, "wb": wb, "npc": quest_npc,
			"terminal": mission_terminal, "corpse": corpse, "container": box, "stall": stall,
			"cityquest": city_quests}) if reach else ""
	if aimed != "quest_object": quest_object = {}
	if aimed != "apply": apply = {}
	if aimed != "lift": lift = {}
	if aimed != "ship": ship = {}
	if aimed != "recruiter": terminal = {}
	if aimed != "qm": qm = {}
	if aimed != "vendor": vendor = {}
	if aimed != "service": service = {}
	if aimed != "wb": wb = {}
	if aimed != "container": box = {}
	if aimed != "stall": stall = {}
	if aimed != "cityquest": city_quests = {}
	if aimed != "npc": quest_npc = {}
	if aimed != "terminal": mission_terminal = {}
	if aimed != "corpse": corpse = {}
	var tip := ""
	if not quest_object.is_empty():
		tip = "Press %s to use the %s" % [_key_name("interact"), quest_object["name"]]
	elif not apply.is_empty():
		tip = "Press %s to use the %s on %s" % [_key_name("interact"), apply["item"], apply["name"]]
	elif not lift.is_empty():
		if bool(lift["up"]) and bool(lift["down"]):
			tip = "Press %s to ride the lift up (%s and %s: down)" % [_key_name("interact"), _key_name("crouch"),
					_key_name("interact")]
		elif bool(lift["up"]) or bool(lift["down"]):
			tip = "Press %s to ride the lift %s" % [_key_name("interact"), "up" if bool(lift["up"]) else "down"]
	elif not ship.is_empty():
		tip = "Press %s to %s %s" % [_key_name("interact"), "board" if bool(ship["up"]) else "leave", ship["name"]]
	elif not terminal.is_empty() and queued < 0:
		tip = "Press %s to use the %s" % [_key_name("interact"), terminal["name"]]
	elif not qm.is_empty():
		tip = "Press %s to talk to %s" % [_key_name("interact"), qm["name"]]
	elif not vendor.is_empty():
		tip = "Press %s to trade with %s" % [_key_name("interact"), vendor["name"]]
	elif not service.is_empty():
		var verb := {"trainer": "talk to", "bank": "use the", "clinic": "get patched up at the", "cloning": "keep your clone at the", "travel": "buy a shuttle ticket at the", "starport": "buy passage at the", "camp_travel": "take a flight with the", "structure": "use the terminal of"}
		tip = "Press %s to %s %s" % [_key_name("interact"), verb.get(str(service["kind"]), "use"), service["name"]]
	elif not wb.is_empty():
		tip = "Press %s to use %s" % [_key_name("interact"), wb["name"]]
	elif not box.is_empty():
		tip = "Press %s to open %s" % [_key_name("interact"), box["name"]]
	elif not stall.is_empty():
		tip = "Press %s to shop at %s" % [_key_name("interact"), stall["name"]]
	elif not city_quests.is_empty():
		tip = "Press %s to use the %s" % [_key_name("interact"), city_quests["name"]]
	elif not quest_npc.is_empty():
		tip = "Press %s to talk to %s" % [_key_name("interact"), quest_npc["name"]]
	elif not mission_terminal.is_empty():
		tip = "Press %s to use the %s" % [_key_name("interact"), mission_terminal["name"]]
		if str(mission_terminal.get("kind", "")) == "artisan":
			# (A Harvester Network terminal too: the datapad's Structures tab collects here.)
			tip += "; %s for the Harvester Network (Structures)" % _key_name("datapad")
	elif not corpse.is_empty():
		var n_items := (corpse.get("items", []) as Array).size()
		tip = "Press %s to loot %s (%d %s)" % [_key_name("interact"), corpse["name"], n_items, "item" if n_items == 1 else "items"]
	elif _war_closed:
		# A terminal in reach that the battle has closed (a town's shuttleport
		# during its city battle: bug report 57), said rather than silent.
		tip = "The town's services are closed during the battle"
	# Riding, the key gets us off and nothing else (game_session._press_interact).
	if reach and int(client.get_presented().get("vehicle", -1)) >= 0:
		tip = ""
	_hub_hud.tooltip = tip
	_hub_hud.queue = {} if queued < 0 or queued >= sides.size() else {"side": sides[queued]["name"],
			"icon": sides[queued]["icon"], "battlefield": str(status.get("battlefield", "")),
			"starts_in": float(status.get("starts_in", 0)), "in_queue": int(status.get("in_queue", 0)),
			"leave_key": _key_name("leave_queue")}
	var los: Array = client.get_character_loadouts()
	var active_idx := int(status.get("active_loadout", 0))
	var lo_name := "Standard Issue"
	var shown := _loadout_names(client, los)
	if active_idx >= 0 and active_idx < los.size():
		lo_name = str(shown.get(int((los[active_idx] as Dictionary).get("slot_index", active_idx)), lo_name))
	var lo_names: Array = []
	var lo_keys: Array = []
	for i in 5:
		lo_names.append(str(shown.get(i, LoadoutNames.EMPTY)))
		lo_keys.append(_key_name("loadout_%d" % (i + 1)))
	_hub_hud.info = {
		"name": panel_name,
		"credits": int(status.get("credits", 0)),
		"fp": int(status.get("faction_points", 0)),
		"level": int(status.get("combat_level", 1)),
		"loadout_name": lo_name,
		# The five loadouts (request 295): the worn one's slot (as the 1-5
		# keys and the inventory count them), each one's name and key.
		"loadout_index": active_idx,
		"loadout_names": lo_names,
		"loadout_keys": lo_keys,
		# The screens' lights: each one's key (rebindable) and what it shows.
		"keys": {"inventory": _key_name("inventory"), "datapad": _key_name("datapad"),
				"professions": _key_name("professions")},
		"lights": _lights.states(),
		# PvP flag (docs/CITY_BATTLES.md): the side's insignia and, if it runs
		# out, the battle flag's (or a pending unflag's) seconds left.
		"pvp_side": int(status.get("pvp_side", -1)),
		"pvp_seconds": int(status.get("battle_flag_in", 0)) if int(status.get("pvp_kind", 0)) == 2
				else int(status.get("unflag_in", 0)),
	}
	var sw_slot := int(status.get("switching_loadout", -1))
	if sw_slot >= 0:
		var sw_name := str(shown.get(sw_slot, "Loadout"))
		_hub_hud.switching = {"name": sw_name, "progress": float(status.get("switch_progress", 0.0))}
	else:
		_hub_hud.switching = {}
	_hub_hud.notice = _notice
	_hub_hud.notice_alpha = clampf(_notice_time, 0.0, 1.0)
	var feed: Array = []
	for f: Dictionary in _feed:
		feed.append({"text": str(f["text"]), "alpha": clampf(float(f["time"]), 0.0, 1.0)})
	# The feed is drawn by its own HUD, over any screen open.
	_hub_hud.feed = []
	_feed_hud.feed = feed
	_feed_hud.popup = {} if _popup_time <= 0.0 else {"title": str(_popup.get("title", "")),
			"text": str(_popup.get("text", "")), "alpha": clampf(_popup_time, 0.0, 1.0)}
	_feed_hud.visible = in_hub and not pause_visible and (not feed.is_empty() or not _feed_hud.popup.is_empty())
	var floaters: Array = []
	for f: Dictionary in _floaters:
		floaters.append({"text": str(f["text"]), "color": f["color"], "t": float(f["age"]) / GAIN_SECONDS})
	_hub_hud.floaters = floaters
	_hub_hud.comm = {} if _comm_active.is_empty() else {"from": str(_comm_active.get("from", "")),
			"text": str(_comm_active.get("text", "")), "alpha": clampf(_comm_time, 0.0, 1.0),
			"waiting": _comm_queue.size()}
	_hub_hud.level_up = {} if _level_up_active.is_empty() else {
		"title": _level_up_active.get("title", "PROFESSION LEVEL UP"),
		"detail": _level_up_active.get("detail", ""),
		"alpha": clampf(_level_up_time, 0.0, 1.0),
	}
	_hub_hud.top_cover = top_cover  # (under a city battle's panel: bug report 122)
	_feed_hud.top_cover = top_cover
	if _scanner != null and _hub_hud != null:
		if in_hub and _scanner.active:
			var scan: Dictionary = _scanner.update_scanner(client, _crafting_store, client.get_presented()["position"], delta, status)
			if not scan.is_empty():
				scan["extract_progress"] = float(status.get("extract_progress", -1.0))
				scan["keys"] = {"pin": _key_name("scanner_pin"), "off": _key_name("scanner")}
			_hub_hud.scanner = scan
		else:
			if _scanner.active:
				_scanner.active = false
				_scanner.visible = false
			_hub_hud.scanner = {}
	_hub_hud.queue_redraw()
	# Under the comm window where it's shown; at its place when it isn't.
	_feed_hud.comm = _hub_hud.comm if _hub_hud.visible else {}
	# What's in the middle (the queue, a notice, a level-up banner), which it
	# doesn't draw but keeps its width short of: without them its notices ran
	# 340 wide into the banner.
	_feed_hud.queue = _hub_hud.queue if _hub_hud.visible else {}
	_feed_hud.notice = _hub_hud.notice if _hub_hud.visible else ""
	_feed_hud.notice_alpha = _hub_hud.notice_alpha
	_feed_hud.scanner_rect = _hub_hud.scanner_rect if _hub_hud.visible else Rect2()  # (notices beside it wrap short of it)
	_feed_hud.level_up = _hub_hud.level_up if _hub_hud.visible else {}
	# A queued battle (bug report 76): the world's HUD is down there, so the
	# feed HUD shows what's earned alone (the battle has its own feed).
	_feed_hud.draws_gains = in_match and not in_hub
	if _feed_hud.draws_gains:
		_feed_hud.feed = []
		_feed_hud.popup = {}
		_feed_hud.floaters = floaters
		_feed_hud.level_up = _hub_hud.level_up
		_feed_hud.visible = not pause_visible and (not floaters.is_empty() or not _hub_hud.level_up.is_empty())
	_feed_hud.queue_redraw()


# The grade color of a corpse's best item (white if it holds nothing graded).
func _corpse_loot_color(c: Dictionary) -> Color:
	var by_id := _catalog_lookup()
	var best := -1
	for item: Dictionary in c.get("items", []):
		best = maxi(best, ItemGrade.shown(by_id.get(str(item.get("def_id", "")), {}), item))
	return ItemGrade.color_of(best)


# Where a corpse's beam starts: its corpse's spot, or the ground under it when
# the spot's in the air (a body in flight, or one that died on a jump); never
# under it, and only the surface under it within LOOT_BEAM_FALL (not a pit's
# floor far below, or no floor: NaN).
static func loot_beam_base(pos: Vector3, floor_y: float) -> Vector3:
	if is_nan(floor_y) or floor_y > pos.y + LOOT_BEAM_REACH or pos.y - floor_y > LOOT_BEAM_FALL:
		return pos
	return Vector3(pos.x, minf(pos.y, floor_y), pos.z)


# A beam of light, in its loot's color, standing out of a corpse: brightest at
# the ground, fading out some 40 m up. Unfogged, so weather doesn't hide it.
static func _make_loot_beam(color: Color) -> MeshInstance3D:
	var mesh := CylinderMesh.new()
	mesh.top_radius = 0.07
	mesh.bottom_radius = 0.14
	mesh.height = LOOT_BEAM_HEIGHT
	mesh.radial_segments = 12
	mesh.rings = 1
	mesh.cap_top = false
	mesh.cap_bottom = false
	var fade := Gradient.new()
	fade.set_color(0, Color(1, 1, 1, 0))  # the top (the mesh's v = 0)
	fade.set_color(1, Color(1, 1, 1, 1))
	var tex := GradientTexture2D.new()
	tex.gradient = fade
	tex.fill_from = Vector2(0, 0)
	tex.fill_to = Vector2(0, 1)
	tex.width = 4
	tex.height = 64
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	mat.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	mat.cull_mode = BaseMaterial3D.CULL_DISABLED
	mat.no_depth_test = false
	mat.disable_fog = true
	mat.albedo_texture = tex
	mat.albedo_color = Color(color.r, color.g, color.b, 0.75)
	var beam := MeshInstance3D.new()
	beam.mesh = mesh
	beam.material_override = mat
	beam.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	return beam


# A lootable corpse: a beam of light in its best loot's grade color (white for
# anything ungraded). No text: the beam says it. The server sends a corpse only
# to whoever has the right to loot it, so only they see its beam.
func _update_corpse_markers(client: Object) -> void:
	if _world_root == null:
		return
	var camera := _world_root.get_viewport().get_camera_3d() if _world_root.is_inside_tree() else null
	var seen := {}
	for c: Dictionary in client.get_corpses():
		var cid := int(c.get("entity_id", 0))
		if (c.get("items", []) as Array).is_empty():
			continue
		seen[cid] = true
		var color := _corpse_loot_color(c)
		if _corpse_nodes.has(cid):
			# Taking its best item turns the beam to the next best's color.
			var entry: Dictionary = _corpse_nodes[cid]
			if entry.get("color", color) != color:
				entry["color"] = color
				var beam_node: Variant = entry.get("icon")
				if beam_node is MeshInstance3D and is_instance_valid(beam_node):
					var mat := (beam_node as MeshInstance3D).material_override as StandardMaterial3D
					mat.albedo_color = Color(color.r, color.g, color.b, 0.75)
		if not _corpse_nodes.has(cid):
			var icon := _make_loot_beam(color)
			_world_root.add_child(icon)
			_corpse_nodes[cid] = {"icon": icon, "color": color}
		var beam: Variant = (_corpse_nodes[cid] as Dictionary).get("icon")
		# Its base follows its corpse's spot every update (bug report 230: a
		# body thrown by a blast was sent in mid-air at first, its beam begun
		# there and left standing up in the air once the body landed), set on
		# the ground under it.
		if beam is MeshInstance3D and is_instance_valid(beam):
			var pos: Vector3 = c["position"]
			var floor_y := float(client.get_ground_height(pos.x, pos.z, pos.y + LOOT_BEAM_REACH))
			(beam as MeshInstance3D).position = loot_beam_base(pos, floor_y) + Vector3.UP * (LOOT_BEAM_HEIGHT * 0.5)
		# Wider the further off, so a far one is still a line, not a flicker.
		if camera != null and beam is MeshInstance3D and is_instance_valid(beam):
			var b := beam as MeshInstance3D
			var at: Vector3 = b.global_position
			var d := Vector2(camera.global_position.x - at.x, camera.global_position.z - at.z).length()
			var w := maxf(1.0, d / LOOT_BEAM_GROW_FROM)
			b.scale = Vector3(w, 1.0, w)
	for cid: int in _corpse_nodes.keys():
		if not seen.has(cid):
			var entry: Dictionary = _corpse_nodes[cid]
			for k in ["icon"]:
				var n: Variant = entry.get(k)
				if n is Node and is_instance_valid(n):
					(n as Node).queue_free()
			_corpse_nodes.erase(cid)


func _update_hub_text_hud(client: Object, center_label: Label, match_label: RichTextLabel) -> void:
	var factions: PackedStringArray = client.get_factions()
	var status: Dictionary = client.get_player_status()
	if status.get("queue", "none") == "queued" and factions.size() >= 2:
		var where := str(status.get("battlefield", ""))
		var tidx := int(status["team"])
		var tname := str(factions[tidx]) if tidx >= 0 and tidx < factions.size() else ""
		match_label.text = "[center]Queued for the %s: %d in the queue, the battle%s starts in %d s\n[X] leave the queue[/center]" % [
				tname, status["in_queue"], " on " + where if where != "" else "",
				ceili(status["starts_in"])]
		return
	match_label.text = ""
	var terminal := _unless_war(at_recruiter(client))
	if not terminal.is_empty() and factions.size() >= 2 and center_label.text == "":
		var opts: PackedStringArray = []
		for i in mini(factions.size(), 4):
			opts.append("[%d] %s" % [i + 1, str(factions[i])])
		center_label.text = "%s\n%s" % [terminal["name"], "   ".join(opts)]


func _mission_terminal_color(kind: String) -> Color:
	match kind:
		"artisan":
			return CRAFT_COLOR
		"bounty":
			return Color(1.0, 0.58, 0.2)
		"entertainer":
			return Color(0.95, 0.55, 0.9)
		"scout":
			return Color(0.45, 0.92, 0.5)
		"imperial":
			return Color(1.0, 0.35, 0.3)
		"rebel":
			return Color(0.35, 0.65, 1.0)
		"republic":
			return Color(1.0, 0.82, 0.3)
		"separatist":
			return Color(0.72, 0.5, 1.0)
	return TERMINAL_COLOR


func _side_icon(side: String, index: int) -> String:
	var sname := side.to_lower()
	if sname.contains("rebel"):
		return "all_icon"
	if sname.contains("empire") or sname.contains("imperial"):
		return "imp_icon"
	if sname.contains("republic"):
		return "rep_icon"
	if sname.contains("separatist") or sname.contains("cis"):
		return "cis_icon"
	return "all_icon" if index == 0 else "imp_icon"


func _key_name(action: String) -> String:
	return Settings.binding_name(_settings.bindings[action]) if _settings != null and _settings.bindings.has(action) else action


func _queue_level_up(title: String, detail: String) -> void:
	# The same level up twice (our own count's, then the server's notice, which
	# adds a perk tier's line): one banner, the fuller one (bug report 39).
	for queued: Dictionary in _level_up_queue:
		var had := str(queued.get("detail", ""))
		if _same_level_up(had, detail):
			if detail.length() > had.length():
				queued["detail"] = detail
			return
	var showing := str(_level_up_active.get("detail", ""))
	if _level_up_time > 0.0 and _same_level_up(showing, detail):
		if detail.length() > showing.length():
			_level_up_active["detail"] = detail
		return
	if _level_up_active.is_empty():
		_level_up_active = {"title": title, "detail": detail}
		_level_up_time = 5.0
		UiSounds.play(&"level_up")
	else:
		_level_up_queue.append({"title": title, "detail": detail})


# A notice's level ups to the banner, each alone (bug report 118: several
# notices in one tick share a line, "  |  " between them, and a level up's
# with a heal's or a reward's was a second banner after our own count's);
# what's left of it, "" for none.
func _take_level_ups(msg: String) -> String:
	var rest := PackedStringArray()
	for part: String in msg.split("  |  ", false):
		if part.contains(" reached level "):
			_queue_level_up("PROFESSION LEVEL UP", part)
		else:
			rest.append(part)
	return "  |  ".join(rest)


# One level up's banner text and another's: the same, or one of them the
# other with more after a colon ("Rifleman reached level 25: a trainer...").
func _same_level_up(a: String, b: String) -> bool:
	if a == "" or b == "":
		return false
	return a == b or a.begins_with(b + ":") or b.begins_with(a + ":")


func _check_profession_level_ups(client: Object) -> void:
	if _store == null:
		return
	var profs: Array = client.get_professions()
	if profs.is_empty():
		return
	var initial := _prof_levels.is_empty()
	var names := {}
	for d: Dictionary in _professions:
		names[str(d.get("id", ""))] = str(d.get("name", d.get("id", "")))
	for p: Dictionary in profs:
		var id := str(p.get("id", ""))
		var lv := int(_store.profession_level(int(p.get("xp", 0))).get("level", 1))
		if not initial and _prof_levels.has(id) and lv > int(_prof_levels[id]):
			var pname := str(names.get(id, id.capitalize()))
			_queue_level_up("PROFESSION LEVEL UP", "%s reached level %d" % [pname, lv])
			_light_blinks("professions", "level_up", 3)
		_prof_levels[id] = lv


# --- The status panel's screen lights (request 295; the owner's rules,
# 2026-12-25). ScreenLights keeps each light's reasons; these find them in
# what the client already has:
#   Inventory    something new carried (looted, bought, crafted, a quest's or
#                mission's reward), or materials gained into the vault
#                (extracted, harvested, salvaged, collected): 2 blinks.
#                (Inventory space is unlimited: no "full".)
#   Professions  a profession's level up: 3 blinks. A new perk tier reached,
#                or a perk choice open (a tier reached with none of its perks
#                known, room in its pool): a slow blink until it's opened (an
#                open choice's also ends when none is left).
#   Datapad      a companion's Mk perk pick waiting: a slow blink until it's
#                opened (or none waits); a companion fallen: lit until one is
#                fielded again or it's opened; a structure wanting attention
#                (a full hopper, a factory's run done, under a day's upkeep
#                left): 3 blinks, then lit until it's opened; one condemned: a
#                slow blink until it's opened; an egg or droid made (the Lab's)
#                or a slice asked of you: 3 blinks, then lit until it's opened.
# A light's own screen open when its reason comes: nothing (it's being looked at).

const LIGHTS_LOOK := 1.0          # s between looks at the professions and companions
const STRUCTURES_LOOK := 60.0     # s between asks after your structures (the Structures tab's own request)
const STRUCTURES_FIRST := 5.0     # s into the world before the first
const STRUCTURES_WAIT := 10.0     # s an ask's answer is waited for
const UPKEEP_LOW_HOURS := 24.0    # a structure's pool under this many hours' upkeep (the Structures tab's warning)
const LAB_RESULTS := ["bio_creature_egg", "companion_droid"]

var _lights := ScreenLights.new()
# A datapad or bazaar screen is up (game_session sets it): the structure
# answers are its own then.
var specialist_open := false
var _inv_rev := -1
var _inv_counts := {}        # def id -> how many carried, last look ({}: none yet)
var _lab_items := {}         # eggs' and droids' item ids carried, last look
var _mat_rev := -1
var _mat_amounts := {}       # resource id -> how much the vault holds, last look
var _mat_seen := false       # a first look taken (the vault may well be empty)
var _lights_look := 0.0
var _tiers_reached := {}     # profession id -> its perk tiers reached, last look ({}: none yet)
var _open_choices := {}      # "<profession>:<tier>" perk choices open, last look
var _choices_seen := false
var _companion_picks := {}   # companion ids with a Mk perk pick waiting, last look
var _companion_cooldown := -1.0  # its death wait, last look (-1: none yet)
var _companion_down := false
var _slice_jobs := {}        # slice jobs asked of you, last look
var _structures_look := STRUCTURES_FIRST
var _structures_asked := -1.0  # s since the ask (-1: none out)
var _structure_alerts := {}  # "<id>:<what>" last answer's


# A screen with a light was opened (its key, a click on its light; the
# datapad's from SpecialistUI): what waited for that is put out.
func screen_opened(screen: String) -> void:
	_lights.opened(screen)
	if screen == "datapad":
		_companion_down = false
		_lights.clear("datapad", "companion_down")


# The lights' registry (tests, and what the HUD shows).
func screen_lights() -> ScreenLights:
	return _lights


func _screen_showing(screen: String) -> bool:
	match screen:
		"inventory": return _inv_screen != null and _inv_screen.visible
		"professions": return _profession_screen != null and _profession_screen.visible
		"datapad": return specialist_open
	return false


func _light_blinks(screen: String, id: String, times: int, then_lit := false) -> void:
	if not _screen_showing(screen):
		_lights.blink(screen, id, times, then_lit)


func _light_slow(screen: String, id: String) -> void:
	if not _screen_showing(screen):
		_lights.slow(screen, id)


func _update_lights(client: Object, status: Dictionary, delta: float) -> void:
	_watch_carried(client, status)
	_watch_materials(client)
	_lights_look -= delta
	if _lights_look <= 0.0:
		_lights_look = LIGHTS_LOOK
		_watch_perk_choices(client)
		if client.has_method("get_specialist"):
			_watch_datapad(client.get_specialist())
	_watch_structures(client, delta)


# Inventory: more of a resource in the vault than at the last look (gathered
# materials go there, not into what's carried). Same rules as _watch_carried.
func _watch_materials(client: Object) -> void:
	if not client.has_method("get_materials_revision"):
		return
	var rev := int(client.get_materials_revision())
	if rev <= 0 or rev == _mat_rev:  # (0: not sent yet)
		return
	_mat_rev = rev
	var amounts := {}
	for stack: Dictionary in client.get_materials():
		var id := str(stack.get("resource_id", ""))
		amounts[id] = float(amounts.get(id, 0.0)) + float(stack.get("amount", 0.0))
	var moving := (_bank_screen != null and _bank_screen.visible) or (_container_screen != null and _container_screen.visible)
	if _mat_seen and not moving:
		for id: String in amounts:
			if float(amounts[id]) > float(_mat_amounts.get(id, 0.0)) + 0.001:
				_light_blinks("inventory", "new_item", 2)
				break
	_mat_amounts = amounts
	_mat_seen = true


# Inventory: something new carried (a def's count up); the Lab: an egg or
# droid item that wasn't there. Not while moving things in from a bank or a
# container (nothing new there), and not on the first look.
func _watch_carried(client: Object, status: Dictionary) -> void:
	var rev := int(status.get("inventory_rev", 0))
	if rev == _inv_rev:
		return
	_inv_rev = rev
	var counts := {}
	var lab := {}
	for inst: Dictionary in client.get_inventory():
		var def := str(inst.get("def_id", ""))
		counts[def] = int(counts.get(def, 0)) + maxi(1, int(inst.get("quantity", 1)))
		if def in LAB_RESULTS:
			lab[int(inst.get("id", 0))] = true
	if counts.is_empty():
		_inv_counts = {}  # (not read yet, or between worlds)
		return
	var moving := (_bank_screen != null and _bank_screen.visible) or (_container_screen != null and _container_screen.visible)
	if not _inv_counts.is_empty() and not moving:
		for def: String in counts:
			if int(counts[def]) > int(_inv_counts.get(def, 0)):
				_light_blinks("inventory", "new_item", 2)
				break
		for id: int in lab:
			if not _lab_items.has(id):
				_light_blinks("datapad", "lab", 3, true)
				break
	_inv_counts = counts
	_lab_items = lab


# Professions: a perk tier newly reached, and perk choices open (a tier
# reached with neither of its perks known, while its pool has room).
func _watch_perk_choices(client: Object) -> void:
	if _store == null or _professions.is_empty():
		return
	var known := {}
	var xp := {}
	for p: Dictionary in client.get_professions():
		known[str(p.get("id", ""))] = p.get("perks", [])
		xp[str(p.get("id", ""))] = int(p.get("xp", 0))
	if xp.is_empty():
		return
	var cap := int(_store.get_perk_cap()) if _store.has_method("get_perk_cap") else 10
	var defs := _shown_professions(client)
	var in_pool := {}
	for d: Dictionary in defs:
		var mine: Array = known.get(str(d.get("id", "")), [])
		for perk: Dictionary in d.get("perks", []):
			if str(perk.get("id", "")) in mine:
				var pool := str(d.get("pool", "combat"))
				in_pool[pool] = int(in_pool.get(pool, 0)) + 1
	var tiers := {}
	var open := {}
	for d: Dictionary in defs:
		var id := str(d.get("id", ""))
		var mine: Array = known.get(id, [])
		var level := int(_store.profession_level(int(xp.get(id, 0))).get("level", 1))
		var learned_at := {}  # tier level -> one of its perks known
		for perk: Dictionary in d.get("perks", []):
			var at := int(perk.get("level", 0))
			learned_at[at] = bool(learned_at.get(at, false)) or str(perk.get("id", "")) in mine
		var reached := 0
		for at: int in learned_at:
			if at > level:
				continue
			reached += 1
			if not learned_at[at] and int(in_pool.get(str(d.get("pool", "combat")), 0)) < cap:
				open["%s:%d" % [id, at]] = true
		tiers[id] = reached
	if not _tiers_reached.is_empty():
		for id: String in tiers:
			if int(tiers[id]) > int(_tiers_reached.get(id, 0)):
				_light_slow("professions", "tier")
	_tiers_reached = tiers
	for key: String in open:
		if not _open_choices.has(key) or not _choices_seen:
			_light_slow("professions", "perk_choice")
			break
	if open.is_empty():
		_lights.clear("professions", "perk_choice")
	_open_choices = open
	_choices_seen = true


# The datapad: companions' Mk perk picks waiting, a companion fallen (its
# death wait jumps up: core companion_death_wait), slices asked of you.
func _watch_datapad(spec: Dictionary) -> void:
	if spec.is_empty():
		return
	var picks := {}
	for c: Dictionary in spec.get("companions", []):
		var chosen: Variant = c.get("perks", PackedInt32Array())
		for t in int(c.get("mark", 0)):
			if t >= chosen.size() or int(chosen[t]) == 0:
				picks[int(c.get("id", 0))] = true
				break
	for id: int in picks:
		if not _companion_picks.has(id):
			_light_slow("datapad", "companion_perk")
			break
	if picks.is_empty():
		_lights.clear("datapad", "companion_perk")
	_companion_picks = picks
	var wait := float(spec.get("companion_cooldown", 0.0))
	if _companion_cooldown >= 0.0 and wait > _companion_cooldown + 1.0:
		_companion_down = true
	_companion_cooldown = wait
	if _companion_down and int(spec.get("active_companion", 0)) != 0 and wait <= 0.0:
		_companion_down = false  # (another fielded)
	_lights.set_while("datapad", "companion_down", _companion_down)
	var jobs := {}
	for j: Dictionary in spec.get("slice_jobs", []):
		jobs[int(j.get("id", 0))] = true
	for id: int in jobs:
		if not _slice_jobs.has(id):
			_light_blinks("datapad", "slice", 3, true)
			break
	_slice_jobs = jobs


# Your structures, asked after now and then the way the datapad's Structures
# tab asks (StructureRequest mine), while no screen that asks itself is up:
# what wants attention.
func _watch_structures(client: Object, delta: float) -> void:
	if not client.has_method("structure_request"):
		return
	var free := _hub_hud != null and _hub_hud.visible and not specialist_open
	if not free:
		_structures_asked = -1.0  # (a screen's up: an answer now is its own)
		return
	if _structures_asked >= 0.0:
		_structures_asked += delta
		var reply: Dictionary = client.take_structure_reply()
		if not reply.is_empty():
			_structures_asked = -1.0
			_read_structure_alerts(reply.get("structures", []))
		elif _structures_asked > STRUCTURES_WAIT:
			_structures_asked = -1.0
		return
	_structures_look -= delta
	if _structures_look <= 0.0:
		_structures_look = STRUCTURES_LOOK
		if client.structure_request(0, 1):  # (net::StructureRequest::mine)
			_structures_asked = 0.0


func _read_structure_alerts(structures: Array) -> void:
	var alerts := structure_alerts(structures)
	for key: String in alerts:
		if _structure_alerts.has(key):
			continue
		if key.ends_with(":condemned"):
			_light_slow("datapad", "condemned")
		else:
			_light_blinks("datapad", "structure", 3, true)
	_structure_alerts = alerts


# What wants attention among `structures` (take_structure_reply's):
# {"<id>:condemned" | "<id>:upkeep" | "<id>:hopper" | "<id>:factory": true}.
static func structure_alerts(structures: Array) -> Dictionary:
	var out := {}
	for s: Dictionary in structures:
		var id := int(s.get("id", 0))
		if str(s.get("state", "")) == "condemned":
			out["%d:condemned" % id] = true
		var rate := float(s.get("maintenance", 0.0))
		if rate > 0.0 and float(s.get("pool", 0.0)) < rate * UPKEEP_LOW_HOURS:
			out["%d:upkeep" % id] = true
		if bool(s.get("factory", false)):
			if str(s.get("factory_schematic", "")) != "" and int(s.get("factory_count", 0)) > 0 \
					and int(s.get("factory_made", 0)) >= int(s.get("factory_count", 0)):
				out["%d:factory" % id] = true
		elif bool(s.get("installation", false)):
			var held := 0.0
			for h: Dictionary in s.get("hopper", []):
				held += float(h.get("amount", 0.0))
			var room := float(s.get("hopper_capacity", 0.0))
			if room > 0.0 and held >= room:
				out["%d:hopper" % id] = true
	return out
