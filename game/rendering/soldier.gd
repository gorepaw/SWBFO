# A soldier model (swgtool export-character with Battlefront II animations)
# animated from its networked state: legs run, walk or stand from its
# velocity, while the upper body raises the rifle and fires, reloads or throws
# on top (Battlefront's *_full clips, upper-body bones only). The spine bends
# with the aim pitch, and when strafing the legs turn toward where it's going
# while the chest keeps facing the aim, as in Battlefront.
#
#   var soldier := Soldier.new(model)     # the glTF scene, already in the tree
#   soldier.pose(state, delta)            # each frame; state from SwbfoClient
#   soldier.fire() / throw() / flinch()   # on its shots and hits
#   soldier.throw("placed") / throw("utility", model)  # a mine set down low; a tactical pistol drawn and fired
#   soldier.muzzle()                      # where its bolts leave the barrel
#   soldier.first_person = true           # own soldier seen from its eyes: no head, rifle up
#   soldier.eye()                         # where a first-person camera sits
#
# Its weapon stowed (state "stowed") it moves empty-handed, on Galaxies' own
# clips. With the resource scanner out (state "scanner": 1 + its mode) it
# holds the mode's survey tool instead, its weapon put away, out before it
# as a pistol's held (seen in first person too), or, one built as a datapad
# (held_props.ini, Hold = both), in both hands before its eyes, its screen
# turned to them (FrontHold); playing an
# action's clip that holds something (a datapad's) it holds that meanwhile
# (game/items/held_props.ini). A Galaxies melee weapon (one whose catalog Template is a melee one)
# is held and swung on Galaxies' own melee clips for its kind.
#
# In first person the upper body is steadied (see Aimer): the chest rides on
# the hips' average over the run cycle, not their every bob and turn; steps
# up and down are smoothed; the recoil and flinch clips give way to a small
# kick, bob and sway of the arms; reloads and throws move only the arms.
extends RefCounted

const EmoteClips = preload("res://rendering/emote_clips.gd")
const SaberBlades = preload("res://rendering/saber_blades.gd")
const MultiScanner = preload("res://rendering/multi_scanner.gd")
const MeleeSounds = preload("res://audio/melee_sounds.gd")
const BareHands = preload("res://rendering/bare_hands.gd")
const ModelTemplates = preload("res://rendering/model_templates.gd")
const PROPS_PATH := "res://items/held_props.ini"
const IDLE := &"human_rifle_stand_idle_emote_full"
const RUN := &"human_rifle_stand_runforward"
const RUN_BACK := &"human_rifle_stand_runbackward"
const SHOOT := &"human_rifle_stand_shoot_full"
const RELOAD := &"human_rifle_stand_reload_full"
const THROW := &"human_rifle_stand_shoot_secondary_full"
const HIT := &"human_rifle_stand_hitfront"
const DEATHS: Array[StringName] = [&"human_rifle_stand_death_forward", &"human_rifle_stand_death_backward"]
const CROUCH_IDLE := &"human_rifle_crouch_idle_emote_full"
const CROUCH_WALK := &"human_rifle_crouch_walkforward"
const CROUCH_BACK := &"human_rifle_crouch_walkbackward"
const CROUCH_SHOOT := &"human_rifle_crouch_shoot_full"
const CROUCH_RELOAD := &"human_rifle_crouch_reload_full"
const ROLL := &"human_rifle_diveforward"  # Battlefront's roll (human_1)
# Battlefront's other animation sets, by the rifle clip each stands in for
# (human_3's pistol, human_2's bazooka); a clip a set doesn't have (the
# pistol's idle, its run backward) is the rifle's, as Battlefront falls back.
const ANIM_SETS := {
	"pistol": {
		RUN: &"human_pistol_stand_runforward",
		SHOOT: &"human_pistol_stand_shoot",
		RELOAD: &"human_pistol_stand_reload",
		CROUCH_WALK: &"human_pistol_crouch_walkforward",
		CROUCH_SHOOT: &"human_pistol_crouch_shoot",
		CROUCH_RELOAD: &"human_pistol_crouch_reload",
	},
	"bazooka": {
		IDLE: &"human_bazooka_stand_idle_emote",
		RUN: &"human_bazooka_stand_runforward",
		RUN_BACK: &"human_bazooka_stand_runbackward",
		SHOOT: &"human_bazooka_stand_shoot_full",
		RELOAD: &"human_bazooka_stand_reload_full",
		CROUCH_IDLE: &"human_bazooka_crouch_idle_emote",
		CROUCH_WALK: &"human_bazooka_crouch_walkforward",
		CROUCH_BACK: &"human_bazooka_crouch_walkbackward",
		CROUCH_SHOOT: &"human_bazooka_crouch_shoot",
		CROUCH_RELOAD: &"human_bazooka_crouch_reload",
	},
}
# m/s the crouch walk plays at its own pace, on a Battlefront body: its
# dummyroot carries the body 1.94 m over its 0.9 s, and the planted foot goes
# back at 2.15 m/s, forward and back alike (the clips' data). A Galaxies
# species' copy (tools/retarget, shorter legs) steps 1.91 m/s. Both were 3.5
# by eye, so at a crouch's 4.9 m/s (core MoveParams: 7 x 0.70) the legs
# stepped 3.0 m/s and the body slid ahead of its feet (bug report 159).
const CROUCH_WALK_SPEED := 2.15
const SPECIES_CROUCH_WALK_SPEED := 1.91
# The crouch walk sped up to this at most (a crouch's 4.9 m/s plays it 2.3 to
# 2.6 times over, as Battlefront matched its clips to the move): the run's 1.5
# held it at 3.2 m/s of steps.
const CROUCH_MAX_RATE := 2.8
# Swimming (deep water: state "swimming"): Galaxies' own clips, which
# swgtool export-species adds to each species (Battlefront's soldiers don't
# swim): stroking along, and treading water in place.
const SWIM := &"all_b_loc_swim"
const TREAD := &"all_b_idl_tread_water"
const SWIM_SPEED := 3.5  # m/s the stroke plays at its own pace (core swim_factor x run speed)
# Performing (state "performing": "dance" or "music", an Entertainer's):
# Galaxies' own loops, which swgtool export-species adds too, and bf2tool
# export-character --swg retargets onto Battlefront's bodies (the bodysuits:
# so are the swimming, empty-handed, melee and action clips here).
const DANCE := &"all_b_dnc_bowie_loop"
# A Dancer's loop by the dance they chose (state "perform_choice", /startdance:
# core/performance.h's ids); the basic one's if the export lacks it.
const DANCE_CLIPS := {
	"basic": DANCE,
	"jazz": &"all_b_dnc_jazz1_loop",
	"tatooine": &"all_b_dnc_tatooine_jazz_loop",
	"breakdance": &"all_b_dnc_break_pos1_loop",
	"tumble": &"all_b_dnc_tumble_loop",
	"pei_yi": &"all_b_dnc_pei_yi_loop",
	"goofy": &"all_b_dnc_goofy_base_loop",
}
const MUSIC := &"all_b_dnc_musician_bandfill_loop"
# A Musician's loop by their instrument (state "instrument", its item id; its
# catalog Perform, game/items/instruments.ini); the bandfill's if the export
# lacks it.
const MUSIC_CLIPS := {
	"bandfill": MUSIC,
	"guitar": &"all_b_dnc_musician_guitar_loop",
	"sax": &"all_b_dnc_musician_sax_loop",
	"ommni_box": &"all_b_dnc_musician_ommni_box_loop",
	"organ": &"all_b_dnc_musician_organ_loop",
}
# A held instrument's turn on the hold point, by its clip: as modeled it sat
# a quarter turn off what the loops' hands make of it (the bell pointed out,
# the Mandoviol stood upright). By eye (tools/pose_instruments.gd): a quarter
# turn about X lays a horn mouthpiece-up at the lips and the Bandfill against
# the chest; the guitar loop's hand, turned another way, takes the other.
const HELD_TURNS := {
	"sax": Basis(Vector3.RIGHT, PI / 2),
	"bandfill": Basis(Vector3.RIGHT, PI / 2),
	"guitar": Basis(Vector3.RIGHT, -PI / 2),
}
# Empty-handed (its weapon stowed): Galaxies' own standing, running, walking
# back and crouched clips (swgtool export-species adds them), by the
# Battlefront clip each stands in for, legs and all. The run is Galaxies'
# jog (both forearms up, both swinging): its plain all_b_loc_run carries a
# weapon, the right arm hung stiff and out from the side while only the left
# swung (and Battlefront's run is the rifle's).
const STOWED_SET := {
	IDLE: &"all_b_idl_breathe_normally",
	RUN: &"all_b_loc_jog",
	RUN_BACK: &"all_b_loc_walk_backwards",
	CROUCH_IDLE: &"all_b_idl_crouched_idle1",
	CROUCH_WALK: &"all_b_loc_crouched_walk",
	CROUCH_BACK: &"all_b_loc_crouched_step_backward",
	SHOOT: &"all_b_idl_breathe_normally",
	CROUCH_SHOOT: &"all_b_idl_crouched_idle1",
}
# The empty-handed runs, first the body has first, with the pace each plays
# at its own speed (m/s: see GALAXIES_BACK_SPEED): the jog's planted foot
# 2.51 m/s, so 2x (GALAXIES_MAX_RATE) at a full run's 7; bodies exported
# before it have run_a1 (3.16 m/s) or, before that, the plain run (2.78).
const STOWED_RUNS := {&"all_b_loc_jog": 3.5, &"all_b_loc_run_a1": 4.0, &"all_b_loc_run": 3.6}
# Galaxies' melee, by the weapon's kind (its catalog Template's folder,
# MELEE_FOLDERS): its ready stance (standing still), its swings (taken in
# turn), its block (held at BLOCK_HOLD of the clip), and how long a swing
# plays (s: Galaxies' clips run 1-2 s with the recovery, sped up to this).
# Always seen from behind (wants_third_person), as Battlefront's melee
# heroes are: its stances hold the weapon low and to the side, out of a
# first-person view, and two-handed swings pass through the eyes.
const MELEE_KINDS := {
	"sword_1h": {
		"ready": &"all_b_cbt_sword_1h_standing_ready_idle_1",
		"swings": [&"all_b_cbt_sword_1h_standing_ready_hrz_slash_middle_r",
				&"all_b_cbt_sword_1h_standing_ready_hrz_slash_middle_l",
				&"all_b_cbt_sword_1h_standing_ready_thrust_middle",
				&"all_b_cbt_sword_1h_standing_ready_vrt_slash"],
		"block": &"all_b_cbt_sword_1h_standing_ready_block_middle_r",
		"swing_time": 0.7,
	},
	"sword_2h": {
		"ready": &"all_b_cbt_sword_2h_standing_ready_idle_1",
		"swings": [&"all_b_cbt_sword_2h_standing_ready_hrz_slash_middle_r",
				&"all_b_cbt_sword_2h_standing_ready_hrz_slash_middle_l",
				&"all_b_cbt_sword_2h_standing_ready_vrt_slash",
				&"all_b_cbt_sword_2h_standing_ready_thrust_middle"],
		"block": &"all_b_cbt_sword_2h_standing_ready_block_middle_r",
		"swing_time": 0.95,
	},
	"pole": {
		"ready": &"all_b_cbt_pole_standing_ready_idle_1",
		"swings": [&"all_b_cbt_pole_standing_ready_hrz_slash_middle_r",
				&"all_b_cbt_pole_standing_ready_thrust_high",
				&"all_b_cbt_pole_standing_ready_hrz_slash_middle_l",
				&"all_b_cbt_pole_standing_ready_lunge_middle"],
		"block": &"all_b_cbt_pole_standing_ready_block_middle_r",
		"swing_time": 0.95,
	},
	"unarmed": {
		"ready": &"all_b_cbt_unarmed_standing_ready_idle_1",
		"swings": [&"all_b_cbt_unarmed_standing_ready_jab",
				&"all_b_cbt_unarmed_standing_ready_rear_handhook",
				&"all_b_cbt_unarmed_standing_ready_punch",
				&"all_b_cbt_unarmed_standing_ready_lead_uppercut"],
		"block": &"all_b_cbt_unarmed_standing_ready_block_high_one_han",
		"swing_time": 0.55,
	},
}
# Battlefront II's melee, preferred where the body has it (swgtool
# export-species --bf2-melee: its melee heroes' human_sabre bank): the
# hero's stance, its three-swing combo taken in turn, its guard. Galaxies'
# own clips were stiff; these are what Battlefront's sword fighters move
# on. Battlefront has no unarmed fighting, so fists keep Galaxies' clips,
# as does a body exported without these.
const BF2_MELEE_KINDS := {
	"sword_1h": {
		"ready": &"human_sabre_stand_idle_emote_full",
		"swings": [&"human_sabre_stand_attack1a_full", &"human_sabre_stand_attack1b_full",
				&"human_sabre_stand_attack1c_full"],
		"block": &"human_sabre_stand_block_idle_full",
		"swing_time": 0.5,
		"bf2": true,
	},
	"sword_2h": {
		"ready": &"human_sabre_stand_idle_emote_full",
		"swings": [&"human_sabre_stand_attack1a_full", &"human_sabre_stand_attack1b_full",
				&"human_sabre_stand_attack1c_full"],
		"block": &"human_sabre_stand_block_idle_full",
		"swing_time": 0.75,
		"bf2": true,
	},
	"pole": {
		"ready": &"human_sabre_stand_idle_emote_full",
		"swings": [&"human_sabre_stand_attack1b_full", &"human_sabre_stand_attack1a_full",
				&"human_sabre_stand_dashattack_full"],
		"block": &"human_sabre_stand_block_idle_full",
		"swing_time": 0.75,
		"bf2": true,
	},
}
# Battlefront II's saber locomotion (the body's melee file's: EmoteClips'
# "melee"), what a body moves on empty-handed (both arms swinging: BareHands)
# or with a melee weapon (the blade carried, as Battlefront's melee heroes
# and its Gamorrean axeman run), where the body has it, in place of
# Galaxies' jog and walks: those ran sped past their own pace and slid
# backing up (bug report 73). The crouched ones move only the arms, over the
# rifle's crouched legs.
const BF2_MOVES := {
	RUN: &"human_sabre_stand_runforward_full",
	RUN_BACK: &"human_sabre_stand_runbackward_full",
	CROUCH_IDLE: &"human_sabre_crouch_idle_emote",
	CROUCH_WALK: &"human_sabre_crouch_walkforward",
	CROUCH_BACK: &"human_sabre_crouch_walkbackward",
}
const BF2_MOVE_LEGS := [RUN, RUN_BACK]  # (the rest, the rifle's legs)
const BARE := "bare_"  # a BF2_MOVES clip with both arms swinging, by this prefix
# A melee Template's folder (object/weapon/melee/<folder>/) -> its kind.
const MELEE_FOLDERS := {"sword": "sword_1h", "knife": "sword_1h", "baton": "sword_1h", "2h_sword": "sword_2h",
		"axe": "sword_2h", "polearm": "pole", "special": "unarmed"}
const BLOCK_HOLD := 0.4   # of the block clip: where its guard is up
const COMBO_PROBE := &"vader_sabre_stand_attack1a_full"  # only in a species' melee file: it has the combos' clips
const SABER_HUM := "com_inf_saber_ambient"
const SABER_ON := "com_inf_saber_on"
const SABER_OFF := "com_inf_saber_off"
const SABER_BLOCK := "imp_weap_lightsabre_block"  # a combo's guard (its DEFLECT states)
const COMBO_SNAP := 0.1   # s a combo clip may run ahead of or behind the snapshots' time
const BLOCK_BLEND := 10.0  # per second, the guard going up or down
# m/s Galaxies' walk back and crouch walk play at their own pace (the run's:
# STOWED_RUNS)
# (measured from the planted foot, with the same allowance as RUN_SPEED's
# by-eye tuning); sped up to at most GALAXIES_MAX_RATE.
const GALAXIES_BACK_SPEED := 2.0
const GALAXIES_CROUCH_SPEED := 2.6
const GALAXIES_MAX_RATE := 2.0
const PERFORM_BLEND := 3.0  # per second, into a performance or out
const SWIM_BLEND := 4.0  # per second, into the water or out
const CROUCH_BLEND := 6.0       # per second, getting down or up
const ROLL_TIME := 0.75         # s a roll lasts (core MoveParams::roll_time)
const RUN_SPEED := 6.0       # m/s the run cycle plays at its own pace (faster, faster; tuned by eye: 4.5 looked hurried)
const AIM_HOLD := 1.2        # seconds the rifle stays raised after a shot
const AIM_BLEND := 8.0       # per second, raising and lowering it
const MAX_LEG_TURN := deg_to_rad(70)
const CORPSE_TIME := 4.0     # seconds a body stays after dying

# Driven by the upper-body layers; the legs and hips keep the locomotion.
const UPPER_BODY := ["spine1", "spine2", "spine3", "neck", "Head",
		"lClav", "lArm", "lForeArm", "lUlna", "lWrist", "lThumb01", "lThumb02", "lIndex01", "lIndex02",
		"lRing01", "lRing02", "hold_l",
		"rClav", "rArm", "rForeArm", "rUlna", "rWrist", "rThumb01", "rThumb02", "rIndex01", "rIndex02",
		"rRing01", "rRing02", "hold_r"]
const SPINE := ["spine1", "spine2", "spine3"]
# First person: one-shot clips (reload, throw) leave these to the steadied chest.
const STEADY := ["spine1", "spine2", "spine3", "neck", "Head"]
const KICK_DECAY := 14.0         # per second, the first-person recoil settling
const KICK_BACK := 0.025         # m a shot pushes the arms back
const KICK_UP := deg_to_rad(2.5) # and turns the muzzle up
# m sideways and up at a full run: a quarter of the 7 and 5 mm it was (bug
# report 200: the owner asked for less bob; a little is kept so the gun
# isn't nailed to the view).
const BOB := Vector2(0.0018, 0.0012)
const STRIDE := 2.27             # m a full run cycle (two steps) covers, as RUN_SPEED plays it
const SWAY := 0.012              # radians of lag per radian a second of turning
const SWAY_LIMIT := 0.05
const STEP_SNAP := 0.06          # m: a height change in one frame this big is a step
const STEP_SETTLE := 12.0        # per second, a step smoothed out
const VIEW_OFFSET := Vector3(-0.015, -0.015, 0.0)  # m the arms sit lower and to the right in first person
# (3 cm higher than they were, so the left hand on the fore-grip shows at
# the bottom of the view rather than just below it: bug report 140.)
# ... and a Battlefront body's (a bodysuit's) lower again, and nearer: its
# clips hold the rifle 6 cm closer under the eyes than a Galaxies body's
# copies of them do, where it and the forearm filled the lower view.
const VIEW_OFFSET_BATTLEFRONT := Vector3(0.0, -0.06, -0.04)
# ... and further out holding a prop in both hands before the eyes
# (FrontHold), which the arms couldn't reach far enough from the shoulders to
# keep it from filling the view.
const HOLD_PUSH := Vector3(0.0, 0.0, 0.10)
const FIRST_PERSON_FORWARD := 0.12  # m the first-person camera sits ahead of the head's joint (view_point)
const DIP_SPEED := 5.0           # per second, the gun dipping for a first-person reload or throw
const DIP_TURN := Vector2(deg_to_rad(16), deg_to_rad(10))  # its muzzle down, and rolled
const DIP_DROP := 0.05           # m it drops
const DIP_PIVOT := Vector3(-0.12, -0.2, 0.35)  # about where the hands are, from the eyes (+X left, +Z forward)
const THROW_DIP := 0.45         # s the gun stays dipped for a first-person throw
const SWING_TIME := 0.28        # s a one-handed melee swing takes
const SWING_TIME_2H := 0.42     # s a two-handed one: a heavier, slower chop (ASSUMPTION, by eye)
const PLACE_TIME := 0.7         # s bending low to set a mine down
const QUICK_SHOT := 0.6         # s a tactical pistol (flare, tangle) is out, drawn and fired
const GRIP_2H := 0.3            # m up the haft the left hand holds a two-handed melee weapon

var model: Node3D
var first_person := false:
	set(value):
		if value != first_person and _tree != null:
			for layer: StringName in [&"reload", &"throw"]:
				var node: AnimationNode = (_tree.tree_root as AnimationNodeBlendTree).get_node(layer)
				for path in _steady_paths:
					node.set_filter_path(path, not value)
		first_person = value
		if _aimer != null:
			_aimer.first_person = value
		if value and _neck_shrink == null and _aimer != null:
			_shrink_neck_too()
		if _neck_shrink != null:
			_neck_shrink.first_person = value
var _player: AnimationPlayer
var _skeleton: Skeleton3D
var _head := -1
var _body_meshes: Array[Node] = []  # the body's own meshes (not what's worn)
var _neck_shrink: BoneShrink  # (a head skinned to its neck: _shrink_neck_too)
var _neck_checked := false
var _tree: AnimationTree
var _aimer: Aimer
var _front: FrontHold  # a prop held in both hands (held_props.ini, Hold = both)
var _grounder: Grounder
var _view_pin: ViewPin
var _muzzle: Node3D
var _clip_nodes: Array[Dictionary] = []  # {node, role (the rifle clip), fallback}: what set_anim_set changes
var _anim_set := "rifle"
var _aim := 0.0             # 0 relaxed .. 1 rifle raised
var _since_shot := 1e9
var _reloading := false
var _alive := true
var _dead_time := 0.0
var _leg_yaw := 0.0
var _steady_paths: Array[NodePath] = []  # the STEADY bones' track paths
var _kick := 0.0             # first person: 1 just after a shot, settling to 0
var _bob_phase := 0.0
var _sway := 0.0
var _last_yaw := 0.0
var _last_y := 0.0
var _step := 0.0             # m the chest still lags a step up or down
var _crouch := 0.0           # 0 standing .. 1 crouched
var crouched := false        # crouched as last posed (its shots' eyes: GameSession.shot_eye_height)
var _swim := 0.0             # 0 on foot .. 1 swimming
var _can_swim := false       # the export has the swimming clips
var _perform := 0.0          # 0 not .. 1 performing
var _stowed := false         # its weapon put away (performing, swimming): none in its hands
# Its lightsaber thrown (docs/JEDI.md, J5c; thrown_sabers.gd draws it in
# flight): none in its hand till it's caught.
var saber_thrown := false:
	set(value):
		if value != saber_thrown:
			saber_thrown = value
			_apply_stow()
var _can_perform := false    # the export has the performing clips
var _perform_clip: AnimationNodeAnimation
var _instrument_id := ""     # the instrument it's shown playing ("": none)
var _instrument: Node3D      # its model: in the right hand, or set down before it
var _prop_id := ""           # the held prop it shows (held_props.ini's Id; "": none)
var _prop: Node3D            # its model, in its hand
var _holding_tool := false   # the scanner's tool shown: held as a pistol is, whatever weapon's away
# An action's Galaxies clip (state "action_clip", "action_serial",
# "action_ongoing": game/rendering/action_looks.gd's), over everything: once,
# or again and again while it's under way.
var _action_clip: AnimationNodeAnimation
var _action_key := ""         # "<clip>:<serial>" played last
var _shot_key := ""           # "<model>:<serial>" an action's pistol last fired for
var _throw_key := ""          # "<kind>:<serial>" an action last threw for
var _action_ongoing := false
var _acting := 0.0            # 0 not .. 1 playing an action's clip
var _rolling := false
var _ride_clip := &""         # riding: the pose it holds (its first frame)
var _dip := 0.0              # first person: 0 .. 1 the gun dipped to reload or throw
var _throwing := 0.0         # s left of a first-person throw's dip
var _swing := 0.0            # s left of a melee swing
var _placing := 0.0          # s left of bending to set a mine down
var _quick := 0.0            # s left of a tactical pistol out in hand (its model shown, held as a pistol)
var _wanted_weapon := "<baked>"  # what set_weapon / set_anim_set last asked for (shown again after a quick shot)
var _wanted_set := "rifle"
var _style := ""             # Galaxies' clips in play: "" (Battlefront's), "stowed", or a MELEE_KINDS key
var _kind := {}              # the melee kind's clips in play (BF2_MELEE_KINDS' or MELEE_KINDS'), with a melee style
var _melee_kind := ""        # the held weapon's Galaxies melee kind, if any
var _stowed_set: Dictionary = STOWED_SET  # its empty-handed clips (an older run on an older export)
var _stowed_run_pace: float = STOWED_RUNS[STOWED_SET[RUN]]
var _melee_forward := 0      # how its model was laid forward (ModelForward: +1, -1, 0), undone for Galaxies' clips
var _leg_nodes: Array[Dictionary] = []  # {node, role}: the legs' clips (the rifle's, or Galaxies' whole-body ones)
var _swing_clip: AnimationNodeAnimation
var _swing_index := 0
var _block := 0.0            # 0 .. 1 Galaxies' guard up
var _combo_clip: AnimationNodeAnimation  # a Battlefront II melee combo's state's clip (docs/JEDI.md)
var _combo_key := ""         # "<state>|<clip>" it plays
var _combo_t := 0.0          # s into it, smoothed between snapshots
var _combo_w := 0.0          # 0 .. 1 its clip over the rest
var _combo_on := false       # its melee weapon fights by a combo whose clips it has: they swing, not fire()'s
var _combo_split := false
var _saber := SaberBlades.new()  # a lightsaber's blades on the held hilt (docs/JEDI.md, J3)
var _hum: AudioStreamPlayer3D    # ... its hum, while its blade's out
var _combo_sound_key := ""       # the combo state whose sound it played last
# The game's sounds (game_session's Bf2Audio), for lightsabers' hum, on and
# off, and each combo state's own; null: silent (tests, tools).
static var audio: Object = null
# The game's effects (game_session's Bf2Effects), for a jetpack's flame;
# null: none (tests, tools).
static var effects: Object = null
# A jetpack burning (state "jetting": core step_jetpack): Battlefront II's jet
# trooper's flame (JetEffect) on its back, its engine (EngineSound) while it
# burns, and its TurnOnSound and TurnOffSound.
const JET_EFFECT := "rep_sfx_jetpack"
const JET_ENGINE := "rep_inf_jetpack_engine_parameterized"
const JET_ON := "rep_weap_jetpack_turnon"
const JET_OFF := "rep_weap_jetpack_turnoff"
const JET_AT := Vector3(0.0, 1.15, -0.22)  # on its back (the model faces +Z)
var _jetting := false
var _jet_flames: Array[Node3D] = []
var _jet_engine := {}
# A city battle's spectator (bug report 56; game_session draws it a ghost):
# its lightsaber's sounds quiet too.
var ghost := false
const GHOST_VOLUME := 0.2
var _wants_stowed := false
var _moves := false          # BF2_MOVES in play (with a style: _restyle)
var _moves_wait := false     # its melee file loading for them


# Bends the spine with the aim pitch and turns the legs, after the animation.
# In first person it also steadies the upper body: the chest is carried on
# the hips' average pose (over about a third of a second) rather than their
# every bob and turn through the run cycle, raised or lowered by `step` (a
# step being smoothed out), and the arms move by `arms` about the chest.
# Skeleton space: the model faces +Z, up is +Y.
# Keeps the feet out of the ground (bug report 69): after the animation (and
# the Aimer), if the lowest foot joint is under where it stands at rest, the
# hips go up by that much. Galaxies' own clips (melee swings, dances, some
# actions) lower the hips further than their legs bend, on every body: a
# one-handed vertical slash stood 16 cm in the ground all through, Tatooine
# jazz 26 cm, the bowie 53 cm. Off while swimming (the legs hang) and riding.
#
# `plant` (0..1) also brings the hips down that far toward putting the lowest
# foot on the floor: a crouch on a body whose crouch clips lack the hips' drop
# (Soldier._crouch_floats). The eyes (the Aimer's eye_local, first person's
# camera) go with the hips.
#
# `lying` (dead): a foot under the floor is raised by turning its leg up at
# the hip instead, and the body is left lying where its clip puts it (bug
# report 185: corpses floated). Battlefront's forward fall, retargeted onto a
# Galaxies body (a Valarian thug's), ends with its left foot 14 cm under the
# floor; lifting the hips for it held the whole body up, its chest and head
# 12 to 15 cm over the ground with only that foot touching. Turned up about
# 11 degrees at the hip, the leg's out, and the body lies with its chest on
# the ground as its own Galaxies death pose does.
class Grounder extends SkeletonModifier3D:
	const SLACK := 0.02  # m a foot may go under its rest height (a heel rolled onto its toe)
	var plant := 0.0
	var lying := false
	var aimer: Aimer = null
	var _root := -1
	var _feet: Array[int] = []
	var _legs: Array = []  # [its thigh, [its ankle, its toe]] a leg
	var _floor := 0.0

	func setup(skeleton: Skeleton3D) -> void:
		_root = skeleton.find_bone("root")
		for bone_name: String in ["lAnkle", "rAnkle", "lToe", "rToe"]:
			var bone := skeleton.find_bone(bone_name)
			if bone >= 0:
				_feet.append(bone)
		_floor = INF
		for bone in _feet:
			_floor = minf(_floor, skeleton.get_bone_global_rest(bone).origin.y)
		for side: String in ["l", "r"]:
			var thigh := skeleton.find_bone(side + "Thigh")
			var ends: Array[int] = []
			for part: String in ["Ankle", "Toe"]:
				var bone := skeleton.find_bone(side + part)
				if bone >= 0:
					ends.append(bone)
			if thigh >= 0 and not ends.is_empty():
				_legs.append([thigh, ends])

	func _process_modification_with_delta(_delta: float) -> void:
		var skeleton := get_skeleton()
		if skeleton == null or _root < 0 or _feet.is_empty():
			return
		if lying:
			_raise_legs(skeleton)
			return
		var low := INF
		for bone in _feet:
			low = minf(low, skeleton.get_bone_global_pose(bone).origin.y)
		var sink := _floor - SLACK - low
		if sink <= 0.0:
			# Down only while planting (a B1's crouch): otherwise a body whose
			# feet are both off the floor (a run's stride in the air, or
			# standing within SLACK of it) is left where its clip has it, not
			# pulled down onto its lowest foot (bug report 200).
			sink = minf(0.0, _floor - low) * plant
		if sink != 0.0:
			var hips := skeleton.get_bone_global_pose(_root)
			Aimer._set_global(skeleton, _root, Transform3D(hips.basis, hips.origin + Vector3.UP * sink))
			if aimer != null and aimer.eye_local != Vector3.ZERO:
				aimer.eye_local.y += sink

	# Each leg whose lowest foot joint is under the floor turned up about its
	# hip, in the upright plane through the hip and that joint, just far
	# enough to bring the joint to the floor (the hips stay put).
	func _raise_legs(skeleton: Skeleton3D) -> void:
		for leg: Array in _legs:
			var thigh: int = leg[0]
			var foot := Vector3(0.0, INF, 0.0)
			for bone: int in leg[1]:
				var at := skeleton.get_bone_global_pose(bone).origin
				if at.y < foot.y:
					foot = at
			var rise := _floor - SLACK - foot.y
			if rise <= 0.0:
				continue
			var hip := skeleton.get_bone_global_pose(thigh)
			var reach := foot - hip.origin
			var flat := Vector3(reach.x, 0.0, reach.z)
			var length := reach.length()
			if flat.length() < 0.01 or length < 0.01:
				continue  # (straight down from the hip: no way to turn it up)
			var turn := asin(clampf((reach.y + rise) / length, -1.0, 1.0)) - atan2(reach.y, flat.length())
			var axis := flat.normalized().cross(Vector3.UP)  # (turning by +turn tips `flat` toward up)
			Aimer._set_global(skeleton, thigh, Transform3D(Basis(axis, turn) * hip.basis, hip.origin))


# First person: the arms (and the gun in them) drawn about the eyes where the
# camera has them. game_session puts the camera at Soldier.eye() during the
# frame, before the skeleton works out the frame's pose, so the camera is at
# the eyes as drawn the frame before; the gun, drawn this frame, moved
# across the view by however far the eyes had gone since (bug report 200).
# Last of the modifiers, this moves both arms by that much, back to where
# they are from the eyes the camera is at. The head isn't drawn in first
# person, and the arms move only by the eyes' last frame of travel (a few
# millimetres), so the body looks as it did.
class ViewPin extends SkeletonModifier3D:
	const MAX_SHIFT := 0.1  # m: a bigger jump (a teleport, a change of body) isn't followed
	var aimer: Aimer = null
	var _camera := Vector3.ZERO  # the eyes where the camera has them (as last drawn)

	func _process_modification_with_delta(_delta: float) -> void:
		var skeleton := get_skeleton()
		if skeleton == null or aimer == null:
			return
		var eyes := aimer.eye_local
		if not aimer.first_person or eyes == Vector3.ZERO:
			_camera = Vector3.ZERO
			return
		var shift := _camera - eyes
		if _camera != Vector3.ZERO and shift.length() < MAX_SHIFT:
			for bone in aimer.clavicles:
				var pose := skeleton.get_bone_global_pose(bone)
				Aimer._set_global(skeleton, bone, Transform3D(pose.basis, pose.origin + shift))
		_camera = eyes


# An astromech's charge arm (R2-D2's), out while it fires, over whatever its
# legs are doing: its extend clip's arm joints, played forward to put it out
# and back to put it in, after the clip the body plays.
class AstromechArm extends SkeletonModifier3D:
	const BONES := ["am_powercharge_arm01", "am_powercharge_arm02"]
	const RATE := 2.0  # its extend clip, quickened
	var out := false   # whether it's wanted out
	var _clip: Animation
	var _tracks: Array[Vector3i] = []  # (track, bone, type)
	var _at := 0.0     # s into the extend clip

	func setup(skeleton: Skeleton3D, extend: Animation) -> void:
		_clip = extend
		for track in extend.get_track_count():
			var path := extend.track_get_path(track)
			if path.get_subname_count() == 0 or not BONES.has(str(path.get_subname(0))):
				continue
			var kind := extend.track_get_type(track)
			if kind in [Animation.TYPE_POSITION_3D, Animation.TYPE_ROTATION_3D]:
				_tracks.append(Vector3i(track, skeleton.find_bone(str(path.get_subname(0))), kind))

	func _process_modification_with_delta(delta: float) -> void:
		var skeleton := get_skeleton()
		if skeleton == null or _clip == null:
			return
		_at = move_toward(_at, _clip.length if out else 0.0, delta * RATE)
		if _at <= 0.0:
			return  # (in: as the body's clip has it)
		for entry in _tracks:
			if entry.z == Animation.TYPE_POSITION_3D:
				skeleton.set_bone_pose_position(entry.y, _clip.position_track_interpolate(entry.x, _at))
			else:
				skeleton.set_bone_pose_rotation(entry.y, _clip.rotation_track_interpolate(entry.x, _at))


# The upper body after the animation: the aim, first person's steady chest
# and arms, the left hand on the fore-grip, the fingers, melee swings and
# blocks. The per-frame steps are SwbfoBoneAimer's (godot/src/swbfo_pose.cpp,
# C++ since they were the interpreter's time); this finds the bones. Its
# properties (all SwbfoBoneAimer's):
#   pitch: radians, aim up positive. leg_yaw: radians the legs turn from the
#   aim, left positive. first_person: the camera is in the head (shrink it,
#   steady the chest; setting it restarts the hips' average). step: m the
#   chest is carried over (+) or under the hips. arms: first person's kick,
#   bob and sway, about the chest. eye_local: the head as last drawn
#   (skeleton space). eye_rise: m the eyes sit over the head's joint
#   (Soldier.view_point). look_down_lean: m the head leans out over the
#   chest looking straight down (ASSUMPTION, by bug report 268's tall
#   Wookiee). grip: the left hand on the weapon's fore-grip, this point in
#   the right hand's hold point's space (+Z along the barrel), or null (a
#   pistol's, a launcher's set holds it its own way). melee_swing,
#   melee_block, two_handed (the chest swings it, both hands on it), place
#   (0..1 bent low, setting a mine down), right_curl and left_curl (how far
#   the fingers close: Battlefront's animations don't move Galaxies' finger
#   bones). Per second, each of the two stages of the hips' average follows
#   them at 6 (bug report 200); in first person the spine takes 0.3 of the
#   aim's pitch.
class Aimer extends SwbfoBoneAimer:
	# How far out toward the mirrored hold point the palm is: a weapon's hold
	# point sits out where the fingers close round its grip (a B1's at the
	# tip of its claw), while a fore-grip rests across the middle of the hand
	# (bug report 113: on the whole way, only the claw's tip touched the gun).
	const PALM_SHARE := 0.5

	func setup(skeleton: Skeleton3D) -> void:
		var spine := PackedInt32Array()
		for bone_name: String in SPINE:
			var bone := skeleton.find_bone(bone_name)
			if bone >= 0:
				spine.append(bone)
		self.spine = spine
		root_bone = skeleton.find_bone("root")
		head_bone = skeleton.find_bone("Head")
		eye_rise = _eye_rise(skeleton, head_bone)
		if eye_rise == 0.0:
			eye_rise = _battlefront_eye_rise(skeleton, head_bone)
		var arms_moved := PackedInt32Array()
		for bone_name: String in ["rClav", "lClav"]:
			var bone := skeleton.find_bone(bone_name)
			if bone >= 0:
				arms_moved.append(bone)
		# A droid's body (Galaxies' battle droid, its protocol droid) has no
		# clavicles: its upper arms carry the arms' motion in first person
		# instead, or its gun would stay level as it looked up or down.
		if arms_moved.is_empty():
			for bone_name: String in ["rArm", "lArm"]:
				var bone := skeleton.find_bone(bone_name)
				if bone >= 0 and SPINE.has(skeleton.get_bone_name(skeleton.get_bone_parent(bone))):
					arms_moved.append(bone)
		clavicles = arms_moved
		left_arm = skeleton.find_bone("lArm")
		left_forearm = skeleton.find_bone("lForeArm")
		left_wrist = skeleton.find_bone("lWrist")
		right_arm = skeleton.find_bone("rArm")
		right_forearm = skeleton.find_bone("rForeArm")
		hold_left = skeleton.find_bone("hold_l")
		hold_right = skeleton.find_bone("hold_r")
		# Where the left palm grips, in the left wrist's frame, for a body with
		# no hold_l (Battlefront's bodies, Galaxies' droids): the right hand's
		# hold point mirrored. Without it the wrist joint went onto the
		# fore-grip and the hand past it, the rifle lying across the forearm
		# (bug report 67).
		var right_wrist := skeleton.find_bone("rWrist")
		if hold_left < 0 and left_wrist >= 0 and right_wrist >= 0 and hold_right >= 0:
			var mirror := Transform3D(Basis.from_scale(Vector3(-1, 1, 1)))
			var palm := mirror * skeleton.get_bone_global_rest(hold_right).origin
			# Only as far from the wrist as the right one is (a mirror off a
			# body not quite symmetric at rest would put it elsewhere).
			var reach := (skeleton.get_bone_global_rest(hold_right).origin
					- skeleton.get_bone_global_rest(right_wrist).origin).length()
			var wrist_rest := skeleton.get_bone_global_rest(left_wrist)
			var local := wrist_rest.affine_inverse() * palm
			if local.length() > 1e-4:
				palm_left = local.normalized() * reach * PALM_SHARE
		# The thumb closes less than the fingers (ASSUMPTION: by eye).
		clear_fingers()
		for side: String in ["r", "l"]:
			for finger: Array in [["Index", 1.0], ["Ring", 1.0], ["Thumb", 0.45]]:
				var knuckle := skeleton.find_bone("%s%s01" % [side, finger[0]])
				var middle := skeleton.find_bone("%s%s02" % [side, finger[0]])
				if knuckle >= 0 and middle >= 0:
					add_finger(side == "r", knuckle, middle, finger[1])

	# How far (skeleton space, at rest) the eyes sit over the head's joint, at
	# the foot of the skull: Galaxies' eye joints (lEye, rEye; a Bothan's reye,
	# a Mon Calamari's ltopEye), else an Ithorian's face_focus, else a little
	# under the brows (a Rodian's); 0 if none (a Battlefront body).
	static func _eye_rise(skeleton: Skeleton3D, head: int) -> float:
		if head < 0:
			return 0.0
		var base := skeleton.get_bone_global_rest(head).origin.y
		var eyes: Array[float] = []
		var focus: Array[float] = []
		var brows: Array[float] = []
		for bone in skeleton.get_bone_count():
			var bone_name := skeleton.get_bone_name(bone).to_lower()
			var y := skeleton.get_bone_global_rest(bone).origin.y - base
			if bone_name.ends_with("eye"):
				eyes.append(y)
			elif bone_name == "face_focus":
				focus.append(y)
			elif bone_name.contains("brow"):
				brows.append(y - 0.02)  # (eyes sit about 2 cm under a human's brow joints)
		for found: Array[float] in [eyes, focus, brows]:
			if not found.is_empty():
				var sum := 0.0
				for y in found:
					sum += y
				return clampf(sum / found.size(), 0.0, 0.2)
		return 0.0

	# A Battlefront body's (no eye joints: on a human body its eyes are its
	# head's joint, 0.131 m over its neck's): as far over its neck's joint as
	# a human's, times its size (its legs' length over a human's). Its clips
	# keep its own proportions (bf2tool export-character), its head's joint
	# where its own model has it: a Wookiee's sits 5 cm over its neck, deep in
	# its fur, and looking down it looked out through its own chest; a B2's
	# up in the box on top of its chest, and looking down the camera was on
	# the box. Their heads' joints were where a human's sits on its neck while
	# they played the human's bone lengths: their eyes stay there (scaled), a
	# B1's and a B2's camera where it was; 0 for a human's. Nothing without a
	# neck (General Grievous: his own skeleton).
	const HUMAN_HEAD_OVER_NECK := 0.131  # m
	const HUMAN_THIGH_HEIGHT := 1.054    # m (Soldier.HUMAN_THIGH)
	static func _battlefront_eye_rise(skeleton: Skeleton3D, head: int) -> float:
		if head < 0 or skeleton.find_bone("dummyroot") < 0 or skeleton.find_bone("lThigh") < 0:
			return 0.0
		var neck := skeleton.get_bone_parent(head)
		if neck < 0 or skeleton.get_bone_name(neck) != "neck":
			return 0.0
		var size := skeleton.get_bone_global_rest(skeleton.find_bone("lThigh")).origin.y / HUMAN_THIGH_HEIGHT
		var rise := HUMAN_HEAD_OVER_NECK * size - skeleton.get_bone_rest(head).origin.length()
		return clampf(rise, -0.2, 0.2) if absf(rise) >= 0.01 else 0.0

	# (For the other modifiers: SwbfoBoneAimer's own, as the script had them.)
	static func _local(skeleton: Skeleton3D, bone: int) -> Transform3D:
		return Transform3D(Basis(skeleton.get_bone_pose_rotation(bone)).scaled(skeleton.get_bone_pose_scale(bone)),
				skeleton.get_bone_pose_position(bone))

	# Poses a bone so its skeleton-space transform is `target` (its scale kept).
	static func _set_global(skeleton: Skeleton3D, bone: int, target: Transform3D) -> void:
		var parent := skeleton.get_bone_parent(bone)
		var parent_pose := skeleton.get_bone_global_pose(parent) if parent >= 0 else Transform3D()
		var local := parent_pose.affine_inverse() * target
		skeleton.set_bone_pose_position(bone, local.origin)
		skeleton.set_bone_pose_rotation(bone, local.basis.get_rotation_quaternion())

	# Rotates a bone by `turn` in skeleton space, about its own origin.
	static func _rotate_global(skeleton: Skeleton3D, bone: int, turn: Basis) -> void:
		var parent := skeleton.get_bone_parent(bone)
		var parent_basis := skeleton.get_bone_global_pose(parent).basis if parent >= 0 else Basis()
		var local := Basis(skeleton.get_bone_pose_rotation(bone))
		var rotated := parent_basis.inverse() * turn * parent_basis * local
		skeleton.set_bone_pose_rotation(bone, rotated.get_rotation_quaternion())


# A held prop in both hands, raised before the eyes and looked at
# (held_props.ini, Hold = both: the survey tools built as a datapad, bug
# report 301: "hes supposed to hold one handle with each hand and look at it,
# not point it like a scanner gun"). Before the Aimer, so its steadied chest,
# its aim's bend and first person's arms carry both arms, and the prop, as
# they carry a rifle: each arm reaches by two-bone IK for its handle, the
# elbow down and out to the side, the hand turned to close round it. The
# prop (`turn` puts the model in its frame: +X its right, +Y up, +Z its
# screen) sits with its handles' middle ahead of and under the head's joint,
# its right to the body's right and its screen turned to the eyes; higher and
# further out in first person, so it shows in the view's lower half.
# The right hand holds the prop (Soldier._show_prop: on its hold point,
# hold_frame's inverse); the left hand's handle is the Aimer's grip, which
# keeps it there and closes its fingers.
class FrontHold extends SkeletonModifier3D:
	# m from the head's joint to the handles' middle (+Y up, +Z ahead), on a
	# body whose arm is HUMAN_ARM long (ASSUMPTION: by eye, game/tools/pose_props.gd).
	const AT := Vector3(0.0, -0.30, 0.30)
	const AT_FIRST_PERSON := Vector3(0.015, -0.195, 0.40)  # (and HOLD_PUSH: 0.38 ahead of the camera, 0.21 under)
	const HUMAN_ARM := 0.54
	const INWARD := deg_to_rad(40)  # the forearms' turn in toward the middle
	const ELBOW := Vector3(0.6, -1.0, -0.3)  # where an elbow points (right arm; +X out to that side)
	var aimer: Aimer = null
	var right_grip := Vector3.ZERO  # the handles, in the prop's frame
	var left_grip := Vector3.ZERO
	var _head := -1
	var _arms := [[-1, -1, -1, -1], [-1, -1, -1, -1]]  # right, left: [arm, forearm, wrist, hold]
	var _scale := 1.0

	func setup(skeleton: Skeleton3D) -> void:
		_head = skeleton.find_bone("Head")
		for side in 2:
			var s := "r" if side == 0 else "l"
			_arms[side] = [skeleton.find_bone(s + "Arm"), skeleton.find_bone(s + "ForeArm"),
					skeleton.find_bone(s + "Wrist"), skeleton.find_bone("hold_" + s)]
		var right: Array = _arms[0]
		if right[0] >= 0 and right[1] >= 0 and right[2] >= 0:
			var a := skeleton.get_bone_global_rest(right[0]).origin
			var b := skeleton.get_bone_global_rest(right[1]).origin
			var c := skeleton.get_bone_global_rest(right[2]).origin
			_scale = clampf(((b - a).length() + (c - b).length()) / HUMAN_ARM, 0.5, 2.0)

	# Whether the body has what it takes: a head, both arms and a right hold point.
	func can_hold() -> bool:
		return _head >= 0 and not (_arms[0] as Array).slice(0, 4).has(-1) and not (_arms[1] as Array).slice(0, 3).has(-1)

	# Where a hand's hold point goes, in the prop's frame: on its handle, the
	# fist closed round the prop's up (its +Y: Galaxies' hold points grip
	# along theirs), the forearm (the hold point's +Z) in toward the middle
	# and away from the screen; the left the right's mirror image.
	func hold_frame(left: bool) -> Transform3D:
		var along := Vector3(-sin(INWARD), 0.0, -cos(INWARD))  # the right forearm, in and away
		var up := Vector3.UP
		var right_hold := Transform3D(Basis(up.cross(along), up, along), right_grip)
		if not left:
			return right_hold
		var mirror := Basis.from_scale(Vector3(-1, 1, 1))
		return Transform3D(mirror * right_hold.basis * mirror, left_grip)

	# The prop's frame in skeleton space.
	func prop_frame(skeleton: Skeleton3D) -> Transform3D:
		var head := skeleton.get_bone_global_pose(_head).origin
		var at := (AT_FIRST_PERSON if aimer != null and aimer.first_person else AT) * _scale
		var center := head + at
		# (First person: the Aimer carries the arms up by the eyes' rise, as the camera.)
		var rise := 0.0 if aimer == null or aimer.first_person else aimer.eye_rise
		var eyes := head + Vector3(0.0, rise, FIRST_PERSON_FORWARD)
		var right := Vector3.LEFT  # (the model faces +Z: its right is -X)
		var face := eyes - center
		face = (face - right * face.dot(right)).normalized()
		var basis := Basis(right, face.cross(right), face)
		return Transform3D(basis, center - basis * ((right_grip + left_grip) * 0.5))

	func _process_modification_with_delta(_delta: float) -> void:
		var skeleton := get_skeleton()
		if skeleton == null or not can_hold():
			return
		var prop := prop_frame(skeleton)
		for side in 2:
			var elbow := ELBOW * Vector3(-1 if side == 0 else 1, 1, 1)
			_reach(skeleton, _arms[side], prop * hold_frame(side == 1), elbow)

	# Two-bone IK: the arm's hold point onto `target` (skeleton space), the
	# elbow swung toward `elbow`. Without a hold point (a left hand of
	# Battlefront's bodies) the Aimer's palm goes there, the hand as it was.
	func _reach(skeleton: Skeleton3D, bones: Array, target: Transform3D, elbow: Vector3) -> void:
		var arm: int = bones[0]
		var forearm: int = bones[1]
		var wrist: int = bones[2]
		var hold: int = bones[3]
		var wrist_pose := skeleton.get_bone_global_pose(wrist)
		var goal: Transform3D
		if hold >= 0:
			goal = target * (wrist_pose.affine_inverse() * skeleton.get_bone_global_pose(hold)).affine_inverse()
		else:
			var palm: Variant = aimer.palm_left if aimer != null else null
			var offset := wrist_pose.basis * (palm as Vector3) if palm is Vector3 else Vector3.ZERO
			goal = Transform3D(wrist_pose.basis, target.origin - offset)
		var a := skeleton.get_bone_global_pose(arm).origin
		var b := skeleton.get_bone_global_pose(forearm).origin
		var c := wrist_pose.origin
		var upper := (b - a).length()
		var lower := (c - b).length()
		if upper < 1e-4 or lower < 1e-4:
			return
		var to := goal.origin - a
		var reach := clampf(to.length(), absf(upper - lower) + 1e-3, upper + lower - 1e-3)
		# The elbow opened or closed to the reach.
		var normal := (a - b).cross(c - b)
		if normal.length() < 1e-6:
			normal = to.cross(elbow)
		if normal.length() > 1e-6:
			var wanted := acos(clampf((upper * upper + lower * lower - reach * reach) / (2.0 * upper * lower), -1.0, 1.0))
			Aimer._rotate_global(skeleton, forearm, Basis(normal.normalized(), wanted - (a - b).angle_to(c - b)))
		# The arm pointed at it.
		var toward := to.normalized()
		var from := (skeleton.get_bone_global_pose(wrist).origin - a).normalized()
		if from.cross(toward).length() > 1e-6:
			Aimer._rotate_global(skeleton, arm, Basis(Quaternion(from, toward)))
		# Turned about that line, the elbow toward `elbow`.
		var bent := skeleton.get_bone_global_pose(forearm).origin - a
		bent -= toward * bent.dot(toward)
		var swing := elbow - toward * elbow.dot(toward)
		if bent.length() > 1e-4 and swing.length() > 1e-4:
			Aimer._rotate_global(skeleton, arm, Basis(toward, bent.signed_angle_to(swing, toward)))
		Aimer._set_global(skeleton, wrist, Transform3D(goal.basis, skeleton.get_bone_global_pose(wrist).origin))


func _init(scene: Node3D) -> void:
	model = scene
	_player = model.find_child("AnimationPlayer", true, false) as AnimationPlayer
	_muzzle = model.find_child("hp_muzzle", true, false) as Node3D
	var skeleton := model.find_child("Skeleton3D", true, false) as Skeleton3D
	_skeleton = skeleton
	if _player != null and skeleton != null and _player.has_animation(DROIDEKA_ROLL):
		_setup_droideka()
		return
	if _player != null and skeleton != null and _player.has_animation(R2_STAND):
		_setup_astromech()
		return
	if skeleton != null:
		_head = skeleton.find_bone("Head")
		_hold_offset = hold_offset(skeleton)
		_front = FrontHold.new()
		_front.setup(skeleton)
		_front.active = false
		skeleton.add_child(_front)  # (before the Aimer: FrontHold)
		_aimer = Aimer.new()
		_aimer.setup(skeleton)
		skeleton.add_child(_aimer)
		_front.aimer = _aimer
		_grounder = Grounder.new()
		_grounder.setup(skeleton)
		_grounder.aimer = _aimer
		skeleton.add_child(_grounder)
		_view_pin = ViewPin.new()
		_view_pin.aimer = _aimer
		skeleton.add_child(_view_pin)
	_crouch_floats = _crouch_lacks_hips()
	_hold_body_still()
	_leg_scale = _legs_scale()
	_body_meshes = model.find_children("*", "MeshInstance3D", true, false)
	if _player == null or not _player.has_animation(SHOOT):
		return  # an older export without the firing clips: run and idle only
	for run: StringName in STOWED_RUNS:
		if _player.has_animation(run):
			if run != STOWED_SET[RUN]:
				_stowed_set = STOWED_SET.duplicate()
				_stowed_set[RUN] = run
			_stowed_run_pace = STOWED_RUNS[run]
			break
	_can_swim = _player.has_animation(SWIM) and _player.has_animation(TREAD)
	_can_perform = _player.has_animation(DANCE) and _player.has_animation(MUSIC)
	for clip: StringName in DANCE_CLIPS.values() + MUSIC_CLIPS.values():
		if _player.has_animation(clip):
			_player.get_animation(clip).loop_mode = Animation.LOOP_LINEAR
	var looping_clips: Array = [IDLE, RUN, RUN_BACK, CROUCH_IDLE, CROUCH_WALK, CROUCH_BACK, SWIM, TREAD]
	looping_clips.append_array(_stowed_set.values())
	for kind: Dictionary in MELEE_KINDS.values() + BF2_MELEE_KINDS.values():
		looping_clips.append(kind["ready"])
	for looping: StringName in looping_clips:
		if _player.has_animation(looping):
			_player.get_animation(looping).loop_mode = Animation.LOOP_LINEAR
	_tree = AnimationTree.new()
	_player.get_parent().add_child(_tree)
	_tree.anim_player = _tree.get_path_to(_player)
	var upper := _upper_body_paths()
	for path in upper:
		if STEADY.has(str(path.get_subname(0))):
			_steady_paths.append(path)
	_tree.tree_root = _build_tree(upper)
	_tree.active = true


# Legs: idle <-> run (back or forward) scaled by speed, standing or
# crouched (blended by "posture"), always the rifle set's: Battlefront's
# pistol and bazooka runs and walks move only the upper body (their legs
# stand still: with a sidearm out a soldier slid along unwalking), so theirs
# go over the rifle's legs ("set_upper"). Upper body on top: the raised-rifle firing
# clip (restarted per shot; the crouched one crouched), then reload, throw and
# flinch as one-shots, and the roll over everything.
func _build_tree(upper: Array[NodePath]) -> AnimationNodeBlendTree:
	var root := AnimationNodeBlendTree.new()
	# The rifle's legs (not swapped by an animation set).
	var legs_move := AnimationNodeBlendSpace1D.new()
	legs_move.add_blend_point(_fixed(RUN_BACK if _player.has_animation(RUN_BACK) else RUN, IDLE, RUN_BACK), -1.0, -1, &"back")
	legs_move.add_blend_point(_fixed(IDLE), 0.0, -1, &"idle")
	legs_move.add_blend_point(_fixed(RUN), 1.0, -1, &"run")
	root.add_node(&"legs_move", legs_move)
	root.add_node(&"legs_move_speed", AnimationNodeTimeScale.new())
	root.connect_node(&"legs_move_speed", 0, &"legs_move")
	var legs_crouch := AnimationNodeBlendSpace1D.new()
	legs_crouch.add_blend_point(_fixed(CROUCH_BACK, CROUCH_IDLE), -1.0, -1, &"back")
	legs_crouch.add_blend_point(_fixed(CROUCH_IDLE), 0.0, -1, &"idle")
	legs_crouch.add_blend_point(_fixed(CROUCH_WALK, CROUCH_IDLE), 1.0, -1, &"walk")
	root.add_node(&"legs_crouch_move", legs_crouch)
	root.add_node(&"legs_crouch_speed", AnimationNodeTimeScale.new())
	root.connect_node(&"legs_crouch_speed", 0, &"legs_crouch_move")
	root.add_node(&"legs_posture", AnimationNodeBlend2.new())
	root.connect_node(&"legs_posture", 0, &"legs_move_speed")
	root.connect_node(&"legs_posture", 1, &"legs_crouch_speed")
	# The animation set's (its upper body over those legs).
	var move := AnimationNodeBlendSpace1D.new()
	move.add_blend_point(_clip(RUN_BACK if _player.has_animation(RUN_BACK) else RUN), -1.0, -1, &"back")
	move.add_blend_point(_clip(IDLE), 0.0, -1, &"idle")
	move.add_blend_point(_clip(RUN), 1.0, -1, &"run")
	root.add_node(&"move", move)
	root.add_node(&"move_speed", AnimationNodeTimeScale.new())
	root.connect_node(&"move_speed", 0, &"move")
	var crouch_move := AnimationNodeBlendSpace1D.new()
	crouch_move.add_blend_point(_clip(CROUCH_BACK, CROUCH_IDLE), -1.0, -1, &"back")
	crouch_move.add_blend_point(_clip(CROUCH_IDLE), 0.0, -1, &"idle")
	crouch_move.add_blend_point(_clip(CROUCH_WALK, CROUCH_IDLE), 1.0, -1, &"walk")
	root.add_node(&"crouch_move", crouch_move)
	root.add_node(&"crouch_speed", AnimationNodeTimeScale.new())
	root.connect_node(&"crouch_speed", 0, &"crouch_move")
	root.add_node(&"posture", AnimationNodeBlend2.new())
	root.connect_node(&"posture", 0, &"move_speed")
	root.connect_node(&"posture", 1, &"crouch_speed")
	var set_upper := AnimationNodeBlend2.new()
	_filter(set_upper, upper)
	root.add_node(&"set_upper", set_upper)
	root.connect_node(&"set_upper", 0, &"legs_posture")
	root.connect_node(&"set_upper", 1, &"posture")

	root.add_node(&"shoot", _clip(SHOOT))
	root.add_node(&"crouch_shoot", _clip(CROUCH_SHOOT, SHOOT))
	root.add_node(&"shoot_posture", AnimationNodeBlend2.new())
	root.connect_node(&"shoot_posture", 0, &"shoot")
	root.connect_node(&"shoot_posture", 1, &"crouch_shoot")
	root.add_node(&"shoot_seek", AnimationNodeTimeSeek.new())
	root.connect_node(&"shoot_seek", 0, &"shoot_posture")
	var aim := AnimationNodeBlend2.new()
	_filter(aim, upper)
	root.add_node(&"aim", aim)
	root.connect_node(&"aim", 0, &"set_upper")
	root.connect_node(&"aim", 1, &"shoot_seek")
	# Galaxies' melee: the guard held up (its block clip stopped at
	# BLOCK_HOLD), and a swing over it (its clip set per swing, sped up).
	var block_clip := AnimationNodeAnimation.new()
	block_clip.animation = IDLE
	root.add_node(&"block_clip", block_clip)
	root.add_node(&"block_seek", AnimationNodeTimeSeek.new())
	root.connect_node(&"block_seek", 0, &"block_clip")
	var block := AnimationNodeBlend2.new()
	_filter(block, upper)
	root.add_node(&"block", block)
	root.connect_node(&"block", 0, &"aim")
	root.connect_node(&"block", 1, &"block_seek")
	_swing_clip = AnimationNodeAnimation.new()
	_swing_clip.animation = IDLE
	root.add_node(&"swing_clip", _swing_clip)
	root.add_node(&"swing_rate", AnimationNodeTimeScale.new())
	root.connect_node(&"swing_rate", 0, &"swing_clip")
	var swing := AnimationNodeOneShot.new()
	swing.fadein_time = 0.06
	swing.fadeout_time = 0.25
	_filter(swing, upper)
	root.add_node(&"swing", swing)
	root.connect_node(&"swing", 0, &"block")
	root.connect_node(&"swing", 1, &"swing_rate")
	# A Battlefront II combo's state (core melee_combo.h, as the server steps
	# it): its clip at the time it's at, the whole body, or only the arms for
	# an _upper/_lower state (the filter, on then).
	_combo_clip = AnimationNodeAnimation.new()
	_combo_clip.animation = IDLE
	root.add_node(&"combo_clip", _combo_clip)
	root.add_node(&"combo_seek", AnimationNodeTimeSeek.new())
	root.connect_node(&"combo_seek", 0, &"combo_clip")
	var combo := AnimationNodeBlend2.new()
	_filter(combo, upper)
	combo.filter_enabled = false
	root.add_node(&"combo", combo)
	root.connect_node(&"combo", 0, &"swing")
	root.connect_node(&"combo", 1, &"combo_seek")

	root.add_node(&"reload_stand", _clip(RELOAD))
	root.add_node(&"reload_crouch", _clip(CROUCH_RELOAD, RELOAD))
	root.add_node(&"reload_clip", AnimationNodeBlend2.new())
	root.connect_node(&"reload_clip", 0, &"reload_stand")
	root.connect_node(&"reload_clip", 1, &"reload_crouch")
	root.add_node(&"throw_clip", _clip(THROW))
	root.add_node(&"flinch_clip", _clip(HIT))
	var last := &"combo"
	for layer: StringName in [&"reload", &"throw", &"flinch"]:
		var shot := AnimationNodeOneShot.new()
		shot.fadein_time = 0.12
		shot.fadeout_time = 0.2
		_filter(shot, upper)
		root.add_node(layer, shot)
		root.connect_node(layer, 0, last)
		root.connect_node(layer, 1, StringName(str(layer) + "_clip"))
		last = layer
	# The roll: the whole body, played to last as long as the roll does.
	var roll := AnimationNodeOneShot.new()
	roll.fadein_time = 0.08
	roll.fadeout_time = 0.15
	root.add_node(&"roll", roll)
	root.add_node(&"roll_clip", _clip(ROLL))
	root.add_node(&"roll_rate", AnimationNodeTimeScale.new())
	root.connect_node(&"roll_rate", 0, &"roll_clip")
	root.connect_node(&"roll", 0, last)
	root.connect_node(&"roll", 1, &"roll_rate")
	var top := &"roll"
	if not _can_swim:
		return _with_performing(root, top)
	# Swimming: the whole body, treading water to stroking by speed.
	var swim_move := AnimationNodeBlendSpace1D.new()
	var tread := AnimationNodeAnimation.new()
	tread.animation = TREAD
	var stroke := AnimationNodeAnimation.new()
	stroke.animation = SWIM
	swim_move.add_blend_point(tread, 0.0, -1, &"tread")
	swim_move.add_blend_point(stroke, 1.0, -1, &"stroke")
	root.add_node(&"swim_move", swim_move)
	root.add_node(&"swim_speed", AnimationNodeTimeScale.new())
	root.connect_node(&"swim_speed", 0, &"swim_move")
	root.add_node(&"swimming", AnimationNodeBlend2.new())
	root.connect_node(&"swimming", 0, &"roll")
	root.connect_node(&"swimming", 1, &"swim_speed")
	return _with_performing(root, &"swimming")


# Performing over everything else: the whole body, its loop (dance or music).
func _with_performing(root: AnimationNodeBlendTree, below: StringName) -> AnimationNodeBlendTree:
	if not _can_perform:
		return _with_action(root, below)
	_perform_clip = AnimationNodeAnimation.new()
	_perform_clip.animation = DANCE
	root.add_node(&"perform_clip", _perform_clip)
	root.add_node(&"performing", AnimationNodeBlend2.new())
	root.connect_node(&"performing", 0, below)
	root.connect_node(&"performing", 1, &"perform_clip")
	return _with_action(root, &"performing")


# An action's clip over that: the whole body, fired once (again while it's
# under way).
func _with_action(root: AnimationNodeBlendTree, below: StringName) -> AnimationNodeBlendTree:
	_action_clip = AnimationNodeAnimation.new()
	_action_clip.animation = IDLE
	root.add_node(&"action_clip", _action_clip)
	var shot := AnimationNodeOneShot.new()
	shot.fadein_time = 0.2
	shot.fadeout_time = 0.3
	root.add_node(&"action", shot)
	root.connect_node(&"action", 0, below)
	root.connect_node(&"action", 1, &"action_clip")
	root.connect_node(&"output", 0, &"action")
	return root


# Fires the action's clip when there's a new one (or it's under way and
# its last play is over); fades it out when one under way stops.
func _pose_action(state: Dictionary, delta: float) -> void:
	# An action that fires (a Healing Dart): its pistol drawn and fired once,
	# as a tactical pistol is, whether or not seen from its eyes.
	var shot := str(state.get("action_shot", ""))
	if shot != "":
		var shot_key := "%s:%d" % [shot, int(state.get("action_serial", 0))]
		if shot_key != _shot_key:
			_shot_key = shot_key
			throw("utility", shot)
	else:
		_shot_key = ""
	# One that's thrown (a grenadier's detonator): thrown once, as a grenade is.
	var thrown := str(state.get("action_throw", ""))
	if thrown != "":
		var throw_key := "%s:%d" % [thrown, int(state.get("action_serial", 0))]
		if throw_key != _throw_key:
			_throw_key = throw_key
			throw(thrown)
	else:
		_throw_key = ""
	var clip := StringName(str(state.get("action_clip", "")))
	var ongoing := bool(state.get("action_ongoing", false))
	var active := bool(_tree.get("parameters/action/active"))
	# An emote's clip: its species' emotes file, loaded the first time (it
	# plays once it's in, if the emote's still showing).
	if clip != &"" and not _player.has_animation(clip) and EmoteClips.is_emote(clip):
		EmoteClips.give(_player, model, clip)
	# A Battlefront II saber clip (a Force power's: action_looks.ini): its
	# species' melee file, the same way.
	elif clip != &"" and not _player.has_animation(clip) and str(clip).contains("_sabre_"):
		EmoteClips.give(_player, model, clip, "melee")
	# (Not your own body seen from its eyes, nor swimming.)
	if clip != &"" and _player.has_animation(clip) and not first_person and _swim < 0.5:
		var key := "%s:%d" % [clip, int(state.get("action_serial", 0))]
		if key != _action_key or (ongoing and not active):
			_action_key = key
			_action_clip.animation = clip
			_tree.set(&"parameters/action/request", AnimationNodeOneShot.ONE_SHOT_REQUEST_FIRE)
			active = true
		_action_ongoing = ongoing
	elif _action_key != "":
		_action_key = ""
		if _action_ongoing and active:
			_tree.set(&"parameters/action/request", AnimationNodeOneShot.ONE_SHOT_REQUEST_FADE_OUT)
		_action_ongoing = false
	_acting = move_toward(_acting, 1.0 if active else 0.0, 5.0 * delta)
	if _acting > 0.0:
		_leg_yaw = 0.0


# A legs' clip node: the rifle's (no Battlefront animation set swaps it), or
# Galaxies' whole-body clip for its `role` (stowed, melee); `fallback` (or
# idle) if the export doesn't have it.
func _fixed(animation: StringName, fallback: StringName = IDLE, role: StringName = &"") -> AnimationNodeAnimation:
	var node := AnimationNodeAnimation.new()
	node.animation = animation if _player.has_animation(animation) else fallback
	_leg_nodes.append({"node": node, "role": animation if role == &"" else role, "rifle": node.animation})
	return node


# A clip node; `fallback` (or idle) if the export doesn't have it.
func _clip(animation: StringName, fallback: StringName = IDLE) -> AnimationNodeAnimation:
	var node := AnimationNodeAnimation.new()
	node.animation = animation if _player.has_animation(animation) else fallback
	_clip_nodes.append({"node": node, "role": animation, "fallback": fallback})
	return node


# Holds its weapon as Battlefront's animation set for its kind says
# ("rifle", "pistol", "bazooka"; a WeaponDef's anim_set): its clips where the
# export has them, the rifle's otherwise. A pistol is held raised (its set
# has no idle of its own).
# Whether its model has a clip (a ride pose: bodies exported before the
# riders' poses were added lack them).
func has_clip(clip: String) -> bool:
	return _player != null and clip != "" and _player.has_animation(StringName(clip))


# Whether it should be seen from behind, not from its eyes: a Galaxies melee
# weapon in its hands (see MELEE_KINDS); a droideka curled into its ball,
# spinning as it rolls, until it has unfolded again (bug report 333).
func wants_third_person() -> bool:
	if _droideka:
		return _folded or (_player.is_playing() and _player.current_animation == DROIDEKA_UNFOLD)
	return MELEE_KINDS.has(_style)


func set_anim_set(anim_set: String) -> void:
	_wanted_set = anim_set
	if _quick <= 0.0 and not _holding_tool:
		_show_anim_set(anim_set)


func _show_anim_set(anim_set: String) -> void:
	if anim_set == _anim_set or _tree == null:
		return
	_anim_set = anim_set
	_restyle()


# Which clips it moves on: Galaxies' empty-handed ones with its weapon
# stowed; Galaxies' melee for a Galaxies melee weapon (its kind's); else
# Battlefront's animation set (melee: the pistol's, swung by the Aimer).
func _wanted_style() -> String:
	if _wants_stowed and _player.has_animation(_stowed_set[IDLE]) and _player.has_animation(_stowed_set[RUN]):
		return "stowed"
	if _anim_set in ["melee", "melee_2h"] and not _melee_clips(_melee_kind).is_empty() \
			and _player.has_animation(_stowed_set[RUN]):
		return _melee_kind
	return ""


# A melee kind's clips: Battlefront's where the body has them, else
# Galaxies'; none if it has neither.
func _melee_clips(kind: String) -> Dictionary:
	for table: Dictionary in [BF2_MELEE_KINDS, MELEE_KINDS]:
		if table.has(kind) and _player.has_animation(table[kind]["ready"]):
			return table[kind]
	return {}


func _restyle() -> void:
	if _tree == null:
		return
	_style = _wanted_style()
	_kind = _melee_clips(_style) if MELEE_KINDS.has(_style) else {}
	if _aimer != null:
		_aimer.two_handed = _anim_set == "melee_2h" and _style == ""
		# Galaxies' clips close the fingers themselves; Battlefront's don't.
		_aimer.right_curl = 1.0 if _battlefront_hold() else 0.0
	_orient_weapon()  # (first: the fore-grip is found on the weapon where it sits)
	_set_grip()
	var clips: Dictionary = ANIM_SETS.get("pistol" if _anim_set == "melee" else _anim_set, {})
	if _style == "stowed":
		clips = _stowed_set
	elif _style != "":
		var kind: Dictionary = _kind
		clips = _stowed_set.duplicate()
		clips[IDLE] = kind["ready"]
		clips[SHOOT] = kind["ready"]
		clips[CROUCH_SHOOT] = kind["ready"]
		(_tree.tree_root as AnimationNodeBlendTree).get_node(&"block_clip").animation = kind["block"]
	# Battlefront's runs in place of Galaxies' (BF2_MOVES); the legs' too
	# where they move them.
	var legs := clips
	_moves = _style != "" and _has_moves()
	if _moves:
		var bare := _style in ["stowed", "unarmed"]
		clips = clips.duplicate()
		legs = clips.duplicate()
		for role: StringName in BF2_MOVES:
			var clip: StringName = StringName(BARE + BF2_MOVES[role]) if bare else BF2_MOVES[role]
			clips[role] = clip
			legs[role] = clip if role in BF2_MOVE_LEGS else &""
	# Its upper body over the rifle's legs (the rifle's own: all of it);
	# Galaxies' clips move the legs too.
	_tree.set(&"parameters/set_upper/blend_amount", 0.0 if clips.is_empty() else 1.0)
	for entry: Dictionary in _clip_nodes:
		var role: StringName = entry["role"]
		var wanted: StringName = clips.get(role, role)
		if not _player.has_animation(wanted):
			wanted = role if _player.has_animation(role) else entry["fallback"]
		(entry["node"] as AnimationNodeAnimation).animation = wanted
		if role in [IDLE, RUN, RUN_BACK, CROUCH_IDLE, CROUCH_WALK, CROUCH_BACK] and _player.has_animation(wanted):
			_player.get_animation(wanted).loop_mode = Animation.LOOP_LINEAR
	for entry: Dictionary in _leg_nodes:
		var wanted: StringName = legs.get(entry["role"], &"") if _style != "" else &""
		(entry["node"] as AnimationNodeAnimation).animation = \
				wanted if wanted != &"" and _player.has_animation(wanted) else entry["rifle"]


# Whether it has BF2_MOVES (and their empty-handed BARE ones), asking for its
# melee file if not (_moves_wait while it loads: pose() asks again).
func _has_moves() -> bool:
	_moves_wait = false
	if not _player.has_animation(BF2_MOVES[RUN]):
		var file := EmoteClips.file_for(model, "melee")
		if file == "" or not FileAccess.file_exists(file):
			return false
		if not EmoteClips.give(_player, model, BF2_MOVES[RUN], "melee"):
			_moves_wait = true
			return false
	var library := _player.get_animation_library(&"")
	var root := _player.get_node_or_null(_player.root_node)
	for clip: StringName in BF2_MOVES.values():
		if not _player.has_animation(clip):
			continue
		_player.get_animation(clip).loop_mode = Animation.LOOP_LINEAR
		var bare := StringName(BARE + clip)
		if not library.has_animation(bare) and root != null:
			library.add_animation(bare, BareHands.bake(_player.get_animation(clip), _skeleton,
					str(root.get_path_to(_skeleton))))
	return true


static func _filter(node: AnimationNode, paths: Array[NodePath]) -> void:
	node.filter_enabled = true
	for path in paths:
		node.set_filter_path(path, true)


# The upper-body bones' track paths, as the clips name them.
func _upper_body_paths() -> Array[NodePath]:
	var out: Array[NodePath] = []
	var animation := _player.get_animation(IDLE)
	for track in animation.get_track_count():
		var path := animation.track_get_path(track)
		if path.get_subname_count() > 0 and UPPER_BODY.has(str(path.get_subname(0))) and not out.has(path):
			out.append(NodePath(str(path.get_concatenated_names()) + ":" + str(path.get_subname(0))))
	return out


# The movement blends' parameters, the whole body's and the legs' alone:
# [move blend, move speed, crouch move blend, crouch speed]. Set every frame
# for every soldier, so StringNames made once.
const MOVE_PARAMS := [
	[&"parameters/move/blend_position", &"parameters/move_speed/scale",
		&"parameters/crouch_move/blend_position", &"parameters/crouch_speed/scale"],
	[&"parameters/legs_move/blend_position", &"parameters/legs_move_speed/scale",
		&"parameters/legs_crouch_move/blend_position", &"parameters/legs_crouch_speed/scale"],
]
const POSTURE_PARAMS: Array[StringName] = [&"parameters/posture/blend_amount",
		&"parameters/legs_posture/blend_amount", &"parameters/shoot_posture/blend_amount",
		&"parameters/reload_clip/blend_amount"]


# state: position, velocity, yaw, pitch, alive, reloading (SwbfoClient).
func pose(state: Dictionary, delta: float) -> void:
	crouched = bool(state.get("crouched", false))
	_jetpack(state)
	var alive := bool(state.get("alive", true))
	if _grounder != null:
		_grounder.plant = 0.0  # (crouched only: set with the posture below)
		_grounder.lying = not alive  # (dead: a sunk leg's raised, not the whole body)
	if alive != _alive:
		_alive = alive
		_dead_time = 0.0
		if not alive:
			_die(state)
		elif _tree != null:
			_player.stop()  # the death clip; the tree drives it again
			_tree.active = true
	if not alive:
		_dead_time += delta
		model.visible = _dead_time < CORPSE_TIME
		# Where the server has the body: thrown by what killed it, it flies
		# and lands (bug report 80: it stayed where it died).
		if state.has("position"):
			model.position = state["position"]
		if _astromech:
			_r2_tip()
		return
	model.visible = true
	model.position = state["position"]
	var yaw := float(state["yaw"])
	var tilt: Variant = state.get("tilt")  # riding a speeder drawn tilted with the ground (Vehicles.ground_tilt)
	if tilt is Quaternion:
		model.quaternion = (tilt as Quaternion) * Quaternion(Vector3.UP, yaw + PI)
	else:
		model.rotation = Vector3(0.0, yaw + PI, 0.0)  # the model faces +Z; yaw 0 faces -Z
	var ride := StringName(str(state.get("ride_clip", "")))
	if ride != _ride_clip:
		_set_ride(ride)
	if _ride_clip != &"":
		_hold_dummyroot()
		_seat_hips()
		return
	if _droideka:
		_pose_droideka(state, delta)
		return
	if _astromech:
		_pose_astromech(state, delta)
		return
	var rolling := float(state.get("roll", 0.0)) > 0.0
	if rolling and not first_person:
		model.rotation.y = float(state.get("roll_yaw", yaw)) + PI  # it rolls the way it goes
	if _tree == null:
		_pose_simple(state)
		return

	var velocity: Vector3 = state["velocity"]
	var flat := Vector2(velocity.x, velocity.z)
	var speed := flat.length()
	var facing := Vector2(-sin(yaw), -cos(yaw))
	var forward := flat.dot(facing)
	var blend := 0.0
	var leg_yaw := 0.0
	if speed > 0.5:
		var backward := forward < -0.25 * speed
		blend = -1.0 if backward else 1.0
		# The legs turn toward the movement (or away, running backward).
		var heading := -flat if backward else flat
		leg_yaw = clampf(_signed_angle(facing, heading), -MAX_LEG_TURN, MAX_LEG_TURN)
		blend *= clampf(speed / 2.0, 0.0, 1.0)
	_leg_yaw = lerp_angle(_leg_yaw, leg_yaw, minf(1.0, 10.0 * delta))
	# Galaxies' clips (stowed, melee) play at their own paces.
	var galaxies := _style != "" and not _moves
	# (A body with legs of its own length steps that much farther or shorter,
	# and quicker: _leg_scale.)
	var run_pace := ((GALAXIES_BACK_SPEED if blend < 0.0 else _stowed_run_pace) if galaxies else RUN_SPEED) * _leg_scale
	# (A body drawn bigger or smaller steps that much farther or shorter.)
	var crouch_pace := (GALAXIES_CROUCH_SPEED if galaxies
			else CROUCH_WALK_SPEED if _battlefront_body else SPECIES_CROUCH_WALK_SPEED) * maxf(0.25, model.scale.y) \
			* _leg_scale
	var top_rate := (GALAXIES_MAX_RATE if galaxies else 1.5) / minf(1.0, _leg_scale)
	var crouch_top := (GALAXIES_MAX_RATE if galaxies else CROUCH_MAX_RATE) / minf(1.0, _leg_scale)
	var move_scale := clampf(speed / run_pace, 0.6, top_rate) if speed > 0.5 else 1.0
	var crouch_scale := clampf(speed / crouch_pace, 0.6, crouch_top) if speed > 0.5 else 1.0
	for params: Array in MOVE_PARAMS:
		_tree.set(params[0], blend)
		_tree.set(params[1], move_scale)
		_tree.set(params[2], blend)
		_tree.set(params[3], crouch_scale)
	_crouch = move_toward(_crouch, 1.0 if bool(state.get("crouched", false)) else 0.0, CROUCH_BLEND * delta)
	# A slide (a perk's): down at once, gliding on a crouch, legs still and
	# turned the way it goes (no crouch walk).
	if float(state.get("slide", 0.0)) > 0.0:
		_crouch = 1.0
		for params: Array in MOVE_PARAMS:
			_tree.set(params[2], 0.0)
			_tree.set(params[3], 1.0)
		if speed > 0.5:
			_leg_yaw = clampf(_signed_angle(facing, flat), -MAX_LEG_TURN, MAX_LEG_TURN)
	for param: StringName in POSTURE_PARAMS:
		_tree.set(param, _crouch)
	# A B1's crouch, its hips down to its feet (not while it rolls, dances or
	# plays an action's clip, which put its legs where they want them).
	if _grounder != null and _crouch_floats and not rolling:
		_grounder.plant = _crouch * (1.0 - _perform) * (1.0 - _acting)
	if _can_perform:
		var style := str(state.get("performing", ""))
		if style != "" and _perform_clip != null:
			var want := _music_clip(str(state.get("instrument", ""))) if style == "music" \
					else _dance_clip(str(state.get("perform_choice", "")))
			if _perform_clip.animation != want:
				_perform_clip.animation = want
		# (Not your own body seen from its eyes: the camera's in its head.)
		_perform = move_toward(_perform, 1.0 if style != "" and not first_person else 0.0, PERFORM_BLEND * delta)
		_tree.set(&"parameters/performing/blend_amount", _perform)
		if _perform > 0.0:
			_leg_yaw = 0.0
		# The arms the dance's own: no aim, no hand on a grip, no fingers
		# closed round one.
		if _aimer != null:
			_aimer.influence = 1.0 - _perform
		# A Musician's instrument, out while they play (as their weapon's away).
		_show_instrument(str(state.get("instrument", "")) if style == "music" and _perform > 0.25 else "")
	if _action_clip != null:
		_pose_action(state, delta)
		# (Its arms the clip's, as a dance's are.)
		if _aimer != null:
			_aimer.influence = (1.0 - _perform) * (1.0 - _acting)
	if _can_swim:
		_swim = move_toward(_swim, 1.0 if bool(state.get("swimming", false)) and not first_person else 0.0,
				SWIM_BLEND * delta)
		_tree.set(&"parameters/swimming/blend_amount", _swim)
		_tree.set(&"parameters/swim_move/blend_position", clampf(speed / 1.5, 0.0, 1.0))
		_tree.set(&"parameters/swim_speed/scale", clampf(speed / SWIM_SPEED, 0.6, 1.5) if speed > 0.5 else 1.0)
		if _swim > 0.0:
			_leg_yaw = 0.0
			# Swimming the way it goes, whichever way it looks.
			if speed > 0.5 and _swim > 0.5:
				model.rotation.y = atan2(-flat.x, -flat.y) + PI
	if _grounder != null:
		_grounder.active = _swim <= 0.0  # (a swimmer's legs hang below)
	# A prop in the hand: the one an action's clip holds while it plays, else
	# the scanner's tool for its mode while it's out (not while it plays
	# music or swims).
	var prop := clip_prop(str(_action_clip.animation)) if _action_clip != null and _acting > 0.25 else ""
	var tool := prop == ""
	if tool:
		prop = scanner_prop(int(state.get("scanner", 0)))
	_show_prop(prop if _perform <= 0.25 and _swim <= 0.5 else "")
	tool = tool and _prop != null
	if tool != _holding_tool:
		_holding_tool = tool
		if _quick <= 0.0:
			_show_anim_set("pistol" if tool else _wanted_set)
	# (Its tool held as a pistol is, not empty-handed; without its model,
	# empty-handed.)
	var stowed := (bool(state.get("stowed", false)) or int(state.get("scanner", 0)) != 0) and not _holding_tool
	if stowed != _wants_stowed:
		_wants_stowed = stowed
		_restyle()
	_stow(_perform > 0.25 or _swim > 0.5 or stowed or _acting > 0.25 or _prop != null)

	# A roll: Battlefront's dive roll in third person; in first person, the
	# gun dips (the clip would tumble the camera).
	if rolling and not _rolling:
		if first_person:
			_throwing = maxf(_throwing, ROLL_TIME)
		elif _player.has_animation(ROLL):
			_tree.set(&"parameters/roll_rate/scale", _player.get_animation(ROLL).length / ROLL_TIME)
			_tree.set(&"parameters/roll/request", AnimationNodeOneShot.ONE_SHOT_REQUEST_FIRE)
	_rolling = rolling
	if rolling:
		_leg_yaw = 0.0
	_pose_combo(state, delta)
	if _moves_wait and EmoteClips.give(_player, model, BF2_MOVES[RUN], "melee"):
		_restyle()
	# A lightsaber's blades, on the hilt in its hand (state's saber: its colour).
	_saber.attach(_weapon, str(state.get("saber", "")) if _weapon != null else "")
	_saber.update(delta)
	_saber_sounds(state)

	_since_shot += delta
	_swing = maxf(0.0, _swing - delta)
	if first_person:
		_tree.set(&"parameters/shoot_seek/seek_request", 0.0)  # the raised pose, without the recoil clip
		_first_person_motion(state, speed, delta)
	_placing = maxf(0.0, _placing - delta)
	if _quick > 0.0:
		_quick -= delta
		if _quick <= 0.0:
			_show_weapon(_wanted_weapon)
			_show_anim_set("pistol" if _holding_tool else _wanted_set)
	var target := 1.0 if _since_shot < AIM_HOLD or first_person or _anim_set in ["pistol", "melee", "melee_2h"] else 0.0
	if _style != "":
		target = 1.0 if first_person else 0.0  # Galaxies' clips: the ready stance's arms in first person only
	var guard := _style != "" and _style != "stowed" and bool(state.get("blocking", false))
	_block = move_toward(_block, 1.0 if guard else 0.0, BLOCK_BLEND * delta)
	_tree.set(&"parameters/block/blend_amount", _block)
	if _block > 0.0:
		var block_node: AnimationNodeAnimation = (_tree.tree_root as AnimationNodeBlendTree).get_node(&"block_clip")
		if _player.has_animation(block_node.animation):
			_tree.set(&"parameters/block_seek/seek_request", _player.get_animation(block_node.animation).length * BLOCK_HOLD)
	_aim = move_toward(_aim, target, AIM_BLEND * delta)
	_tree.set(&"parameters/aim/blend_amount", _aim)

	var reloading := bool(state.get("reloading", false))
	if reloading and not _reloading and not first_person:  # first person dips the gun instead
		_tree.set(&"parameters/reload/request", AnimationNodeOneShot.ONE_SHOT_REQUEST_FIRE)
	_reloading = reloading

	if _aimer != null:
		# Relaxed, the rifle points down; raised, the whole aim shows.
		_aimer.pitch = float(state.get("pitch", 0.0)) * lerpf(0.5, 1.0, _aim)
		_aimer.leg_yaw = _leg_yaw
		var procedural := _style == "" and _anim_set in ["melee", "melee_2h"]  # Galaxies' clips swing and block themselves
		_aimer.melee_block = bool(state.get("blocking", false)) and procedural
		_aimer.melee_swing = clampf(_swing / _swing_time(), 0.0, 1.0) if procedural and not _combo_on else 0.0
		if _combo_w > 0.0:
			_aimer.influence *= 1.0 - _combo_w  # (its arms the combo clip's)
		_aimer.place = 1.0 - _placing / PLACE_TIME if _placing > 0.0 and not first_person else 0.0


# First person: the arms kick on a shot, bob with the stride and lag behind a
# turn; steps up and down are smoothed out of the chest's height.
func _first_person_motion(state: Dictionary, speed: float, delta: float) -> void:
	var yaw := float(state["yaw"])
	var y: float = (state["position"] as Vector3).y
	if absf(y - _last_y) > STEP_SNAP:
		_step = clampf(_step - (y - _last_y), -0.5, 0.5)
	_last_y = y
	_step *= exp(-STEP_SETTLE * delta)
	_kick *= exp(-KICK_DECAY * delta)
	_throwing = maxf(0.0, _throwing - delta)
	var dipped := bool(state.get("reloading", false)) or _throwing > 0.0
	_dip = move_toward(_dip, 1.0 if dipped else 0.0, DIP_SPEED * delta)
	var dip := smoothstep(0.0, 1.0, _dip)
	var run := clampf(speed / RUN_SPEED, 0.0, 1.0)
	_bob_phase = fmod(_bob_phase + speed * delta / STRIDE * TAU, TAU)
	var turn_rate := angle_difference(_last_yaw, yaw) / maxf(delta, 1e-4)
	_last_yaw = yaw
	_sway = lerpf(_sway, clampf(-turn_rate * SWAY, -SWAY_LIMIT, SWAY_LIMIT), minf(1.0, 10.0 * delta))
	if _aimer == null:
		return
	_aimer.step = _step
	# The chest's frame: +Z forward, +Y up, +X the soldier's left.
	var body_offset := VIEW_OFFSET_BATTLEFRONT if _battlefront_body else Vector3.ZERO
	if _front != null and _front.active:
		body_offset += HOLD_PUSH
	var offset := VIEW_OFFSET + body_offset + Vector3(BOB.x * sin(_bob_phase) * run,
			BOB.y * sin(2.0 * _bob_phase) * run - DIP_DROP * dip, -KICK_BACK * _kick)
	var turn := Basis(Vector3.UP, _sway) * Basis(Vector3.RIGHT, -KICK_UP * _kick)
	# The dip turns the gun about the hands, not the eyes.
	var tilt := Basis(Vector3.RIGHT, DIP_TURN.x * dip) * Basis(Vector3.BACK, DIP_TURN.y * dip)
	var dip_about := Transform3D(Basis(), DIP_PIVOT) * Transform3D(tilt) * Transform3D(Basis(), -DIP_PIVOT)
	_aimer.arms = Transform3D(turn, offset) * dip_about


# Riding: Battlefront's rider pose (a vehicle's Pilot9Pose or PilotAnimation),
# held at its first frame instead of the legs and arms' tree. Its clip lifts
# the hips from where it's put (the vehicle's hardpoint) to the seat. An
# unknown clip (an older export) leaves it crouched.
func _set_ride(clip: StringName) -> void:
	if _grounder != null:
		_grounder.active = clip == &""  # (a rider's legs go where the seat puts them)
	if clip != &"" and _player != null and _player.has_animation(clip):
		if _tree != null:
			_tree.active = false
		_player.play(clip)
		_player.seek(0.0, true)
		_player.pause()
		_ride_clip = clip
		if _aimer != null:
			_aimer.pitch = 0.0
			_aimer.leg_yaw = 0.0
			_aimer.melee_block = false
			_aimer.melee_swing = 0.0
			_aimer.place = 0.0
		return
	if _ride_clip != &"":
		_player.stop()
		if _tree != null:
			_tree.active = true
	_ride_clip = &""


# A Battlefront body (a bot's soldier suit, or a player's: the "override:"
# bodies) keeps Battlefront's whole-body bone, "dummyroot", and its run and
# walk clips carry that bone along with the stride: 4 m forward over a run
# cycle, then back where it began as the clip loops. Battlefront read a
# soldier's speed off it and drew the body where the game had it; played as
# written, everyone in such a body slid metres ahead of where they were and
# snapped back, every stride (every bot of a battle; and from its own eyes,
# the camera in its head with it). The game says where a body is: no clip
# moves that bone. (Galaxies bodies' copies of the clips haven't one.)
func _hold_body_still() -> void:
	if _player == null or _skeleton == null or _skeleton.find_bone("dummyroot") < 0:
		return
	_battlefront_body = true
	for clip_name: StringName in _player.get_animation_list():
		var clip := _player.get_animation(clip_name)
		for track in range(clip.get_track_count() - 1, -1, -1):
			var path := clip.track_get_path(track)
			var whole_body := path.get_subname_count() > 0 and str(path.get_subname(0)) == "dummyroot"
			if whole_body and clip.track_get_type(track) == Animation.TYPE_POSITION_3D:
				clip.remove_track(track)


# A bone shrunk away while `first_person` (after the Aimer, which shrinks the
# head itself and reads the eyes off it first).
class BoneShrink extends SkeletonModifier3D:
	var bone := -1
	var first_person := false

	func _process_modification_with_delta(_delta: float) -> void:
		var skeleton := get_skeleton()
		if skeleton != null and bone >= 0:
			skeleton.set_bone_pose_scale(bone, Vector3.ONE * (0.001 if first_person else 1.0))


# A body whose head is skinned to its neck, nothing to its head bone (the
# Gamorrean guard's): in first person the Aimer's shrunk head took nothing
# with it, and the camera looked out through its own snout and tusks (bug
# report 333's check of the other bodies). Its neck is shrunk away too.
# (Checked the first time it's seen from its eyes: only one's own body is.)
func _shrink_neck_too() -> void:
	if _neck_checked or _skeleton == null or _head < 0:
		return
	_neck_checked = true
	var neck := _skeleton.get_bone_parent(_head)
	if neck < 0 or _skeleton.get_bone_name(neck) != "neck":
		return
	var on_neck := false
	for node: Node in _body_meshes:
		var mi := node as MeshInstance3D
		if mi == null or not is_instance_valid(mi) or mi.mesh == null or mi.skin == null:
			continue
		var head_binds := {}
		var neck_binds := {}
		for i in mi.skin.get_bind_count():
			var bind_name := mi.skin.get_bind_name(i)
			var bone := _skeleton.find_bone(bind_name) if bind_name != "" else mi.skin.get_bind_bone(i)
			if bone == _head:
				head_binds[i] = true
			elif bone == neck:
				neck_binds[i] = true
		if head_binds.is_empty() and neck_binds.is_empty():
			continue
		for surface in mi.mesh.get_surface_count():
			var arrays := mi.mesh.surface_get_arrays(surface)
			if arrays[Mesh.ARRAY_BONES] == null or arrays[Mesh.ARRAY_WEIGHTS] == null:
				continue
			var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
			var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
			for k in bones.size():
				if weights[k] < 0.5:
					continue
				if head_binds.has(bones[k]):
					return  # (its head is skinned to its head)
				if neck_binds.has(bones[k]):
					on_neck = true
	if not on_neck:
		return
	_neck_shrink = BoneShrink.new()
	_neck_shrink.bone = neck
	_skeleton.add_child(_neck_shrink)


# The B1 battle droid's bodies (cis_inf_bdroid and its recolours: the
# engineer, marine, pilot, rocketeer and sniper droids; the MagnaGuard's and
# the Imperial officer's too) were exported with crouch clips that have no
# track for the hips ("root"), so crouched the hips stayed at their rest
# height, 1.16 m, where Battlefront's crouch puts them at 0.67 m still and
# 0.90 m walking: the body hung with its feet 0.5 m off the ground crouched
# still and 0.3 m crouch-walking, bobbing between the two as it started and
# stopped, and rose when it crouched (bug report 159). Such a body's crouch
# plants its lowest foot on the floor instead (Grounder.plant).
func _crouch_lacks_hips() -> bool:
	if _player == null or _skeleton == null or _skeleton.find_bone("root") < 0:
		return false
	for clip_name: StringName in [CROUCH_IDLE, CROUCH_WALK]:
		if not _player.has_animation(clip_name):
			return false
		var clip := _player.get_animation(clip_name)
		for track in clip.get_track_count():
			var path := clip.track_get_path(track)
			if clip.track_get_type(track) == Animation.TYPE_POSITION_3D and path.get_subname_count() > 0 \
					and str(path.get_subname(0)) == "root":
				return false
	return true


# A Battlefront body's legs' length over a human's (Yoda's 0.34, a Wookiee's
# 1.23; 1 for any other body): its thighs' rest height over a human
# Battlefront body's, HUMAN_THIGH. Its clips keep its own proportions
# (bf2tool export-character), so its stride is that much shorter or longer,
# and its runs and crouch walks play that much faster or slower to keep its
# feet from sliding (Yoda's run turns over three times as fast).
const HUMAN_THIGH := 1.054  # m: a human Battlefront body's thighs' rest height
func _legs_scale() -> float:
	if not _battlefront_body or _skeleton == null or _skeleton.find_bone("lThigh") < 0 or _droideka:
		return 1.0
	var height := _skeleton.get_bone_global_rest(_skeleton.find_bone("lThigh")).origin.y
	return clampf(height / HUMAN_THIGH, 0.25, 2.0) if height > 0.0 else 1.0


# A Battlefront body's own ride poses (a bot's soldier suit: the "override:"
# bodies) also move its dummyroot, the whole body, from where the game put
# it on the vehicle: Hoth's dish cannon's 1.34 m, the minigun's 0.87 m. The
# hardpoint is already where the gunner stands, so a bot posed a metre off
# its dish; Galaxies bodies' copies of the poses have no dummyroot and sat
# right. Held at its rest, it sits where they do.
#
# Their hips ("root") are moved too, back along the vehicle: the BARC pose's
# 0.80 m, the speeder bike's 0.20 m. Galaxies bodies' copies keep only the
# hips' lift (tools/retarget), and every RiderSeat is set where they sit, so a
# Battlefront body rode most of a metre behind its seat (behind the X-34's
# cockpit). Its hips keep the pose's lift, over the rest of the ground plan.
func _hold_dummyroot() -> void:
	if _skeleton == null:
		return
	var bone := _skeleton.find_bone("dummyroot")
	if bone >= 0:
		_skeleton.set_bone_pose_position(bone, _skeleton.get_bone_rest(bone).origin)
	var hips := _skeleton.find_bone("root") if _battlefront_body else -1
	if hips >= 0:
		var rest := _skeleton.get_bone_rest(hips).origin
		var posed := _skeleton.get_bone_pose_position(hips)
		_skeleton.set_bone_pose_position(hips, Vector3(rest.x, posed.y, rest.z))


# The ride pose's lift of the hips to the seat is in the model's own size,
# so a body drawn smaller (a short character: model.scale under 1) sat that
# much lower, into its saddle, and a taller one over it. A smaller one is
# raised by the difference, its hips where the pose puts a full-sized body's.
# A taller one keeps its feet where a full-sized body's are instead (its
# lowest bone): lowered to the hips, a Wookiee's longer legs came out
# through the bottom of a landspeeder; it sits a little higher instead.
func _seat_hips() -> void:
	if _skeleton == null or is_equal_approx(model.scale.y, 1.0):
		return
	var to_model := model.global_transform.affine_inverse() * _skeleton.global_transform
	var bone := -1
	if model.scale.y < 1.0:
		bone = _skeleton.find_bone("root")
		if bone < 0:
			bone = _skeleton.find_bone("bone_pelvis")
	else:
		var lowest := INF
		for b in _skeleton.get_bone_count():
			var y := (to_model * _skeleton.get_bone_global_pose(b).origin).y
			if y < lowest:
				lowest = y
				bone = b
	if bone < 0:
		return
	var in_model := to_model * _skeleton.get_bone_global_pose(bone).origin
	model.position.y += in_model.y * (1.0 - model.scale.y)


# A droideka's body (bf2tool export-character's walker body: its own
# skeleton and Battlefront's clips for it, droideka_*): no soldier's clips
# fit it. Slow, it walks on its three legs, guns forward; faster, it folds
# into its ball and rolls the way it goes, spun as it rolls (Battlefront
# spins the ball in code too: its roll clip only slides it along); slowing
# again, it unfolds. Its bolts leave its right arm's gun (hp_gun_1).
# In first person (DroidekaView) its head, the whole curved shell over its
# back and the plate over its face, isn't drawn, the camera is at the front
# of its face, and its arms come up and in so its guns show in the bottom
# corners of the view, pointing where it looks (bug report 333: from its
# head's joint, under the shell, the shell filled the view). Rolling, it's
# seen from behind (wants_third_person).
const DROIDEKA_IDLE := &"droideka_idle"
const DROIDEKA_FOLD := &"droideka_fold"
const DROIDEKA_UNFOLD := &"droideka_unfold"
const DROIDEKA_ROLL := &"droideka_roll"
const DROIDEKA_STEPS: Array[StringName] = [&"droideka_52054ecb", &"droideka_92cfb678"]  # its walk: a step a leg
const DROIDEKA_STEP_PACE := 1.2      # m/s its steps carry it at their own pace (0.64 m in 0.53 s)
const DROIDEKA_ROLL_SPEED := 3.0     # m/s: faster than this it rolls (and is hit as its ball: core ball_speed)
const DROIDEKA_FOLD_RATE := 2.0      # its 1 s fold, quickened
const DROIDEKA_UNFOLD_RATE := 3.0    # its 3.3 s unfold, quickened
# Its eye, at the front of its face (just inside the front edge of its face
# plate, where its sensors are), in its skeleton's space at rest; it moves
# with the head. (Standing idle: 1.64 m up, 0.8 m ahead of its middle.)
const DROIDEKA_EYE := Vector3(0.0, 1.735, 0.95)
var _droideka := false
var _dk_view: DroidekaView
var _folded := false
var _dk_step := 0
var _spin := 0.0
var _ball_center := Vector3(0.0, 0.6, 0.0)  # in the skeleton's space: what it spins about, folded
var _ball_radius := 0.6
var _skeleton_rest := Transform3D.IDENTITY


func _setup_droideka() -> void:
	_droideka = true
	_battlefront_body = true
	_skeleton_rest = _skeleton.transform
	for looping: StringName in [DROIDEKA_IDLE]:
		_player.get_animation(looping).loop_mode = Animation.LOOP_LINEAR
	# Its clips step it forward (its dummyroot): the game moves it.
	for clip_name: StringName in _player.get_animation_list():
		var clip := _player.get_animation(clip_name)
		for track in range(clip.get_track_count() - 1, -1, -1):
			var path := clip.track_get_path(track)
			if path.get_subname_count() > 0 and str(path.get_subname(0)) == "dummyroot" \
					and clip.track_get_type(track) == Animation.TYPE_POSITION_3D:
				clip.remove_track(track)
	# The ball, folded: its middle and size, from the fold's last pose.
	_player.play(DROIDEKA_FOLD)
	_player.seek(_player.get_animation(DROIDEKA_FOLD).length, true)
	var lo := Vector3.INF
	var hi := -Vector3.INF
	for bone in _skeleton.get_bone_count():
		var at := _skeleton.get_bone_global_pose(bone).origin
		lo = lo.min(at)
		hi = hi.max(at)
	if lo.is_finite() and hi.is_finite():
		_ball_center = (lo + hi) * 0.5
		_ball_radius = maxf(0.3, (hi.y - lo.y) * 0.5)
	_player.play(DROIDEKA_IDLE)
	_muzzle = _hold_point("hp_gun_1")
	_head = _skeleton.find_bone("Head")
	_dk_view = DroidekaView.new()
	_dk_view.head = _head
	for side: String in ["r", "l"]:
		var bone := _skeleton.find_bone("bone_%s_shoulder2" % side)
		if bone >= 0:
			_dk_view.shoulders.append(bone)
			_dk_view.guns.append(_skeleton.find_bone("bone_%s_gun" % side))
	if _head >= 0:
		_dk_view.eye_offset = _skeleton.get_bone_global_rest(_head).affine_inverse() * DROIDEKA_EYE
	_skeleton.add_child(_dk_view)


func _pose_droideka(state: Dictionary, delta: float) -> void:
	if _dk_view != null:
		_dk_view.first_person = first_person
		_dk_view.pitch = float(state.get("pitch", 0.0))
	var velocity: Vector3 = state["velocity"]
	var flat := Vector2(velocity.x, velocity.z)
	var speed := flat.length()
	if speed > DROIDEKA_ROLL_SPEED:
		model.rotation.y = atan2(-flat.x, -flat.y) + PI  # it rolls the way it goes
		if not _folded:
			_folded = true
			_player.play(DROIDEKA_FOLD, 0.1)
			_player.speed_scale = DROIDEKA_FOLD_RATE
		if not (_player.is_playing() and _player.current_animation == DROIDEKA_FOLD):
			_spin = fmod(_spin + speed * delta / _ball_radius, TAU)
			_spin_ball(_spin)
		return
	if _folded:
		_folded = false
		_spin = 0.0
		_spin_ball(0.0)
		_player.play(DROIDEKA_UNFOLD, 0.1)
		_player.speed_scale = DROIDEKA_UNFOLD_RATE
		return
	if _player.is_playing() and _player.current_animation == DROIDEKA_UNFOLD:
		return
	if speed > 0.5:
		if not (_player.is_playing() and DROIDEKA_STEPS.has(StringName(_player.current_animation))):
			_dk_step = 1 - _dk_step
			_player.play(DROIDEKA_STEPS[_dk_step], 0.05)
		_player.speed_scale = clampf(speed / DROIDEKA_STEP_PACE, 0.6, 3.0)
	elif _player.current_animation != DROIDEKA_IDLE or not _player.is_playing():
		_player.play(DROIDEKA_IDLE, 0.2)
		_player.speed_scale = 1.0


# A droideka seen from its eyes (first person), after its clip: its head
# shrunk away; its arms (each from its outer shoulder joint) raised by RAISE
# and PITCH_SHARE of the aim's pitch and turned in by INWARD, so its guns
# come up into the bottom corners of the view, and the guns turned back
# level, then to the aim's pitch, so they point where it looks; eye_local:
# its eye as last drawn (skeleton space).
class DroidekaView extends SkeletonModifier3D:
	const RAISE := deg_to_rad(65.0)
	const PITCH_SHARE := 0.5
	const INWARD := deg_to_rad(10.0)
	var first_person := false
	var pitch := 0.0
	var head := -1
	var shoulders := PackedInt32Array()
	var guns := PackedInt32Array()  # (each on its shoulder's arm)
	var eye_offset := Vector3.ZERO  # in the head's frame
	var eye_local := Vector3.ZERO

	func _process_modification_with_delta(_delta: float) -> void:
		var skeleton := get_skeleton()
		if skeleton == null:
			return
		if head >= 0:
			skeleton.set_bone_pose_scale(head, Vector3.ONE * (0.001 if first_person else 1.0))
			eye_local = skeleton.get_bone_global_pose(head).orthonormalized() * eye_offset
		if not first_person:
			return
		var raise := RAISE + PITCH_SHARE * pitch
		for i in shoulders.size():
			var side := signf(skeleton.get_bone_global_pose(shoulders[i]).origin.x)  # (+X its left)
			var turn := Basis(Vector3.UP, -side * INWARD) * Basis(Vector3.RIGHT, -raise)
			Aimer._rotate_global(skeleton, shoulders[i], turn)
			if i < guns.size() and guns[i] >= 0:
				Aimer._rotate_global(skeleton, guns[i], Basis(Vector3.RIGHT, -pitch) * turn.inverse())


# The folded ball turned `angle` about its middle, forward over its top.
func _spin_ball(angle: float) -> void:
	var turn := Basis(Vector3.RIGHT, angle)
	_skeleton.transform = _skeleton_rest * Transform3D(turn, _ball_center - turn * _ball_center)


# Galaxies' R2-D2 (the rebuild's GALAXIES_DROIDS: an astromech's skeleton,
# three legs and a dome, which no soldier's clips fit) plays its own clips
# (swgtool --swg-anim: astromech_<clip>). Still, it stands on its two legs;
# moving, it drops its third and rolls on all three, tilted back, faster
# clip past a walk's pace; crouched, it stays tilted on three (lower, and
# the way Galaxies' astromechs brace). It holds no weapon: aiming, it puts
# out its charge arm (the power arm) and its bolts leave the arm's tip
# ("muzzle"); the arm goes back in once it has stopped firing. Hit, it
# rocks; killed, it powers down, its dome dropping and it tipping over onto
# its side. Its first-person eye is its dome's front sensor (am_fsensor, at
# the dome's front: from the dome's middle, looking down, its own body's top
# filled the lower view; bug report 333's check of the other bodies). Its
# hitbox is a player's, as every bodysuit's (the server's).
const R2_STAND := &"astromech_idl_2_wheels"
const R2_TILTED := &"astromech_idl_3_wheels"
const R2_DOWN := &"astromech_std_2_to_3_wheels"     # its third leg down
const R2_UP := &"astromech_std_3_to_2_wheels"       # and up again
const R2_ROLL := &"astromech_loc_move_slow_3_wheels"
const R2_ROLL_FAST := &"astromech_loc_move_fast_3_wheels"
const R2_ARM_OUT := &"astromech_std_powerarm_extend"
const R2_HIT := &"astromech_rea_stand_combat_get_hit_light"
const R2_POWER_DOWN := &"astromech_std_power_down"
const R2_POWERED_DOWN := &"astromech_std_power_down_idle"
const R2_ROLL_PACE := 1.6     # m/s its slow roll's pace (ASSUMPTION, by eye)
const R2_FAST_PACE := 4.0     # m/s its fast roll's
const R2_FAST_FROM := 3.0     # m/s: faster than this it rolls fast
const R2_LEG_RATE := 2.5      # its third leg's 1 s drop and raise, quickened
const R2_FLINCH_TIME := 0.4   # s a hit's rock holds before the rest goes on
const R2_TIP := deg_to_rad(80.0)  # how far over it tips, killed
const R2_TIP_TIME := 0.5      # s the tip takes, once powered down
const R2_EYE_RISE := Vector3(0, 0.14, 0)  # m its eye sits above its dome's joint (its holo-projector's height)
var _astromech := false
var _r2_eye := R2_EYE_RISE    # its eye in its dome's frame: its front sensor (_setup_astromech), else R2_EYE_RISE
var _r2_three := false        # its third leg's down
var _r2_arm: AstromechArm     # its charge arm, out while it fires
var _r2_flinch := 0.0


func _setup_astromech() -> void:
	_astromech = true
	_skeleton_rest = _skeleton.transform
	for looping: StringName in [R2_STAND, R2_TILTED, R2_ROLL, R2_ROLL_FAST, R2_POWERED_DOWN]:
		if _player.has_animation(looping):
			_player.get_animation(looping).loop_mode = Animation.LOOP_LINEAR
	# Its clips' root goes along the ground in some (the game moves it): kept
	# only up and down.
	for clip_name: StringName in _player.get_animation_list():
		var clip := _player.get_animation(clip_name)
		for track in clip.get_track_count():
			var path := clip.track_get_path(track)
			if path.get_subname_count() > 0 and str(path.get_subname(0)) == "root" \
					and clip.track_get_type(track) == Animation.TYPE_POSITION_3D:
				for key in clip.track_get_key_count(track):
					var at: Vector3 = clip.track_get_key_value(track, key)
					var rest := _skeleton.get_bone_rest(_skeleton.find_bone("root")).origin
					clip.track_set_key_value(track, key, Vector3(rest.x, at.y, rest.z))
	_player.play(R2_STAND)
	if _player.has_animation(R2_ARM_OUT):
		_r2_arm = AstromechArm.new()
		_r2_arm.setup(_skeleton, _player.get_animation(R2_ARM_OUT))
		_skeleton.add_child(_r2_arm)
	_muzzle = _hold_point("muzzle")
	_head = _skeleton.find_bone("am_head")
	var sensor := _skeleton.find_bone("am_fsensor")
	if _head >= 0 and sensor >= 0:
		var dome := _skeleton.get_bone_global_rest(_head)
		var at := _skeleton.get_bone_global_rest(sensor).origin
		_r2_eye = dome.affine_inverse() * Vector3(dome.origin.x, at.y, at.z)  # (on its middle line)


func _pose_astromech(state: Dictionary, delta: float) -> void:
	_skeleton.transform = _skeleton_rest
	# Seen from its eyes, its dome isn't drawn (the camera's in it).
	if _head >= 0:
		_skeleton.set_bone_pose_scale(_head, Vector3.ONE * (0.001 if first_person else 1.0))
	_since_shot += delta
	_r2_flinch = maxf(0.0, _r2_flinch - delta)
	if _r2_flinch > 0.0:
		return
	var velocity: Vector3 = state["velocity"]
	var speed := Vector2(velocity.x, velocity.z).length()
	if _r2_arm != null:
		_r2_arm.out = _since_shot < AIM_HOLD
	var want_three := speed > 0.5 or bool(state.get("crouched", false))
	var current := StringName(_player.current_animation) if _player.is_playing() else &""
	if current in [R2_DOWN, R2_UP]:
		return  # (each plays out)
	if want_three != _r2_three:
		_r2_three = want_three
		_player.play(R2_DOWN if want_three else R2_UP, 0.1)
		_player.speed_scale = R2_LEG_RATE
		return
	var clip := R2_STAND
	var rate := 1.0
	if speed > 0.5:
		var fast := speed > R2_FAST_FROM
		clip = R2_ROLL_FAST if fast else R2_ROLL
		rate = clampf(speed / (R2_FAST_PACE if fast else R2_ROLL_PACE), 0.6, 2.0)
	elif _r2_three:
		clip = R2_TILTED
	if current != clip:
		_player.play(clip, 0.2)
	_player.speed_scale = rate


# Over onto its side, once it has powered down, about its foot on that side.
func _r2_tip() -> void:
	var down := _player.get_animation(R2_POWER_DOWN).length if _player.has_animation(R2_POWER_DOWN) else 1.0
	var t := clampf((_dead_time - down * 0.6) / R2_TIP_TIME, 0.0, 1.0)
	var angle := R2_TIP * t * t  # (falling: slow, then fast)
	var pivot := Vector3(0.25, 0.0, 0.0)
	var turn := Basis(Vector3.FORWARD, angle)
	_skeleton.transform = Transform3D(turn, pivot - turn * pivot) * _skeleton_rest


# Killed: it powers down (its dome drops), then tips over onto its side.
func _r2_die() -> void:
	if _r2_arm != null:
		_r2_arm.out = false
	_r2_three = false
	_player.play(R2_POWER_DOWN, 0.1)
	_player.speed_scale = 1.0
	_player.queue(R2_POWERED_DOWN)


func _pose_simple(state: Dictionary) -> void:
	if _player == null:
		return
	var velocity: Vector3 = state["velocity"]
	var speed := Vector2(velocity.x, velocity.z).length()
	var animation := RUN if speed > 0.5 else IDLE
	if _player.current_animation != animation and _player.has_animation(animation):
		_player.play(animation, 0.15)
	_player.speed_scale = clampf(speed / RUN_SPEED, 0.6, 1.5) if speed > 0.5 else 1.0


# A shot: raise the rifle (if it isn't) and play the recoil from the start.
func fire() -> void:
	_since_shot = 0.0
	_kick = 1.0
	if _anim_set in ["melee", "melee_2h"] and not _combo_on:
		_swing = _swing_time()
	if _tree != null and MELEE_KINDS.has(_style) and not _combo_on:
		_galaxies_swing()
	if _tree != null:
		_tree.set(&"parameters/shoot_seek/seek_request", 0.0)
		# Firing out of a roll (a perk's: Roll Shot, Teras Kasi Master): the
		# roll gives way to the shot, crouched, for the rest of it.
		if _rolling and bool(_tree.get("parameters/roll/active")):
			_tree.set(&"parameters/roll/request", AnimationNodeOneShot.ONE_SHOT_REQUEST_FADE_OUT)


# A melee combo's state, as state's combo_* say (SwbfoClient describe_combo):
# its clip, from its species' melee file (loaded the first time it holds a
# combo's weapon), sought to where the combo is, eased between snapshots.
func _pose_combo(state: Dictionary, delta: float) -> void:
	var combo := str(state.get("combo", ""))
	var melee := combo != "" and _anim_set in ["melee", "melee_2h"]
	# (Once they're in, its melee stance is Battlefront's too: _melee_clips.)
	if melee and not _player.has_animation(COMBO_PROBE) and EmoteClips.give(_player, model, COMBO_PROBE, "melee"):
		_restyle()
	_combo_on = melee and _player.has_animation(COMBO_PROBE)
	var clip := StringName(str(state.get("combo_clip", "")))
	var active := _combo_on and clip != &"" and _player.has_animation(clip) and _swim < 0.5
	var blend := 0.15
	if active:
		var t := float(state.get("combo_time", 0.0))
		var key := "%s|%s" % [state.get("combo_state", ""), clip]
		_combo_t = t if key != _combo_key else clampf(_combo_t + delta, t - COMBO_SNAP, t + COMBO_SNAP)
		_combo_key = key
		if _combo_clip.animation != clip:
			_combo_clip.animation = clip
		var length := _player.get_animation(clip).length
		var at := fposmod(_combo_t, length) if bool(state.get("combo_loop", false)) and length > 0.0 \
				else minf(_combo_t, length)
		_tree.set(&"parameters/combo_seek/seek_request", at)
		var split := bool(state.get("combo_split", false))
		if split != _combo_split:
			_combo_split = split
			((_tree.tree_root as AnimationNodeBlendTree).get_node(&"combo") as AnimationNodeBlend2).filter_enabled = split
		blend = float(state.get("combo_blend_in", 0.15))
	else:
		_combo_key = ""
		blend = float(state.get("combo_blend_out", 0.15))
	_combo_w = move_toward(_combo_w, 1.0 if active else 0.0, delta / maxf(0.05, blend))
	_tree.set(&"parameters/combo/blend_amount", _combo_w)
	if _combo_w > 0.5 and not _combo_split:
		_leg_yaw = 0.0  # the whole body the clip's, turned as it faces


# A lightsaber's sounds (docs/JEDI.md, J3): its hum while the blade's out,
# its on and off as the blade comes and goes, and each combo state's own
# (a swing, a guard) as the state begins.
func _saber_sounds(state: Dictionary) -> void:
	if audio == null:
		return
	if _hum != null and not is_instance_valid(_hum):
		_hum = null  # (gone with the hilt it was on)
	var out := _saber.has_blades() and _weapon != null and _weapon.is_visible_in_tree()
	if out and _hum == null:
		_hum = audio.start_loop(SABER_HUM, _weapon, GHOST_VOLUME if ghost else 1.0)
		_sound_here(SABER_ON)
	elif not out and _hum != null:
		_hum.queue_free()
		_hum = null
		_sound_here(SABER_OFF)
	if _combo_key != _combo_sound_key:
		_combo_sound_key = _combo_key
		var sound := str(state.get("combo_sound", ""))
		if sound != "" and _combo_key != "":
			if str(state.get("saber", "")) != "":
				_sound_here(sound)
			elif sound != SABER_BLOCK:
				# Any other blade (a vibroblade, a sword, an axe; bug report 70):
				# Galaxies' swing of its weapon, not the saber's; its guard silent.
				_file_here(MeleeSounds.swing_path(MeleeSounds.kind_of(_wanted_weapon, _anim_set)))



# A jetpack's flame, engine and sounds as it lights and goes out (its
# engine's pitch with its speed).
func _jetpack(state: Dictionary) -> void:
	var on := bool(state.get("jetting", false)) and bool(state.get("alive", true))
	if on and not _jet_engine.is_empty() and audio != null:
		var v: Vector3 = state.get("velocity", Vector3.ZERO)
		audio.update_engine(_jet_engine, {"speed": clampf(v.length() / 10.0, 0.0, 1.0), "acceleration": 1.0})
	if on == _jetting:
		return
	_jetting = on
	if on:
		if audio != null:
			_sound_here(JET_ON)
			_jet_engine = audio.start_engine(JET_ENGINE, model)
		if effects != null:
			# Its back prop's jets (a Mandalorian jetpack's), else a point on its back.
			var anchors: Array[Node3D] = []
			for jet: Node in model.find_children("JetFlame*", "Node3D", true, false):
				anchors.append(jet as Node3D)
			if anchors.is_empty():
				var anchor := model.get_node_or_null(^"Jetpack") as Node3D
				if anchor == null:
					anchor = Node3D.new()
					anchor.name = "Jetpack"
					anchor.position = JET_AT
					anchor.rotation = Vector3(PI, 0.0, 0.0)  # (its emitters' up: down, behind it)
					model.add_child(anchor)
				anchors.append(anchor)
			for anchor: Node3D in anchors:
				if ghost:
					anchor.set_meta("ghost", true)
				var flame: Node3D = effects.attach_trail(anchor, JET_EFFECT)
				if flame != null:
					_jet_flames.append(flame)
	else:
		if audio != null:
			_sound_here(JET_OFF)
			if not _jet_engine.is_empty():
				audio.stop_engine(_jet_engine)
		_jet_engine = {}
		for flame: Node3D in _jet_flames:
			if effects != null and is_instance_valid(flame):
				effects.detach_trail(flame)
		_jet_flames.clear()


func _sound_here(sound: String) -> void:
	var camera := model.get_viewport().get_camera_3d() if model.is_inside_tree() else null
	if camera != null:
		audio.play_3d(sound, model.global_position + Vector3(0, 1.2, 0), camera.global_position,
				GHOST_VOLUME if ghost else 1.0)


# A Galaxies sample (res:// path) played where it stands ("" none).
func _file_here(path: String) -> void:
	var camera := model.get_viewport().get_camera_3d() if model.is_inside_tree() else null
	if camera != null and path != "":
		audio.play_file_3d(path, model.global_position + Vector3(0, 1.2, 0), camera.global_position,
				linear_to_db(GHOST_VOLUME) if ghost else 0.0)


func _swing_time() -> float:
	return SWING_TIME_2H if _anim_set == "melee_2h" else SWING_TIME


# A Galaxies melee swing: its kind's next, sped up to the kind's swing time,
# over whatever it was doing.
func _galaxies_swing() -> void:
	var kind: Dictionary = _kind
	var swings: Array = kind["swings"]
	var clip: StringName = &""
	for i in swings.size():
		var tried: StringName = swings[(_swing_index + i) % swings.size()]
		if _player.has_animation(tried):
			clip = tried
			break
	_swing_index += 1
	if clip == &"":
		return
	_swing_clip.animation = clip
	_tree.set(&"parameters/swing_rate/scale", _player.get_animation(clip).length / float(kind["swing_time"]))
	_tree.set(&"parameters/swing/request", AnimationNodeOneShot.ONE_SHOT_REQUEST_FIRE)


# A throw from the tactical slot, as its kind (an item's archetype) is: a
# grenade thrown; a mine or trap ("placed") set down low, bending to it; a
# tactical pistol ("utility": the flare, the tangle) drawn and fired, its
# model (`held_model`) in hand a moment instead of the held weapon.
func throw(kind: String = "", held_model: String = "") -> void:
	if kind == "utility":
		_quick = QUICK_SHOT
		_show_weapon(held_model)
		_show_anim_set("pistol")
		fire()
		return
	if kind == "placed":
		_placing = PLACE_TIME
	_since_shot = AIM_HOLD  # lowers the rifle
	if first_person:
		_throwing = THROW_DIP  # the gun dips instead: the clip swings the arm behind the camera
	elif _tree != null:
		_tree.set(&"parameters/throw/request", AnimationNodeOneShot.ONE_SHOT_REQUEST_FIRE)


func flinch() -> void:
	if _astromech and not first_person:
		_r2_flinch = R2_FLINCH_TIME
		_player.play(R2_HIT, 0.05)
		_player.speed_scale = 1.0
	elif _tree != null and not first_person:
		_tree.set(&"parameters/flinch/request", AnimationNodeOneShot.ONE_SHOT_REQUEST_FIRE)


func _die(state: Dictionary = {}) -> void:
	if _astromech:
		_r2_die()
		return
	if _tree == null or _player == null:
		return
	_tree.active = false
	if _aimer != null:
		_aimer.pitch = 0.0
		_aimer.leg_yaw = 0.0
	var death: StringName = DEATHS[randi() % DEATHS.size()]
	# Thrown (a blast's, a knockback's), it falls the way it flies: on its
	# back thrown backward, on its face thrown forward.
	var velocity: Vector3 = state.get("velocity", Vector3.ZERO)
	var flat := Vector2(velocity.x, velocity.z)
	if flat.length() > 2.0:
		var yaw := float(state.get("yaw", 0.0))
		var ahead := flat.dot(Vector2(-sin(yaw), -cos(yaw))) >= 0.0
		death = DEATHS[0] if ahead else DEATHS[1]
	if _player.has_animation(death):
		_player.play(death, 0.1)
		_player.speed_scale = 1.0


# The head's position (world space), as last drawn (bent with the aim and,
# in first person, steadied) but where the model is now; a little above the
# waist if the skeleton has no head.
func eye() -> Vector3:
	if _skeleton == null or _head < 0:
		return model.global_position + Vector3.UP * 1.6
	if _aimer != null and _aimer.eye_local != Vector3.ZERO:
		return _skeleton.global_transform * _aimer.eye_local
	if _dk_view != null and _dk_view.eye_local != Vector3.ZERO:
		return _skeleton.global_transform * _dk_view.eye_local
	if _astromech:  # (its dome's joint is at the dome's foot: its eye is up in it, at the front)
		return _skeleton.global_transform * (_skeleton.get_bone_global_pose(_head).orthonormalized() * _r2_eye)
	return _skeleton.global_transform * _skeleton.get_bone_global_pose(_head).origin


# Where a first-person camera looking along `look` (world space) sits: at the
# eyes, which turn with the look about the head's joint (eye(), at the foot
# of the skull), as a neck turns them: the eyes' height over the joint
# (Aimer.view_rise; the head leans out a little more looking down) and
# FIRST_PERSON_FORWARD ahead of it. Bug report 268: the camera was at the
# joint plus the 12 cm ahead, with nothing up, so looking down put it 12 cm
# under the joint, in the throat, and a tall Wookiee's Kashyyykian Hunting
# chest plate filled a third of the view from 4 cm away. The arms are carried
# up by as much (Aimer), so the gun sits in the view as it did.
func view_point(look: Basis) -> Vector3:
	var rise := 0.0
	if _aimer != null and _skeleton != null:
		var pitch := asin(clampf(-look.z.y, -1.0, 1.0))
		rise = _aimer.view_rise(pitch) * _skeleton.global_basis.get_scale().y
	return eye() + look * Vector3(0.0, rise, -FIRST_PERSON_FORWARD)


# Where bolts leave the barrel (world space); the chest if the weapon has no
# muzzle point.
static var _weapon_models := {}  # model path -> template (null: none there)
var _bare := false  # its weapon has no model (Model = none): its hands are empty
var _battlefront_body := false  # one of Battlefront's own bodies (a bodysuit), not a Galaxies species'
var _crouch_floats := false     # its crouch clips don't lower its hips (_crouch_lacks_hips)
var _leg_scale := 1.0           # its legs' length over a human's (_legs_scale)
var _weapon_path := "<baked>"    # what it holds: "" or "<baked>" the model's own (the E-11 it was exported with)
var _weapon: Node3D              # the weapon it holds in place of that, if any


# Holds the weapon whose model is `path` (game/imported_assets/-relative, as
# a WeaponDef's): on the right hand's hold point, where the model's own (the
# E-11 every character was exported holding) was, hidden for it. "" (or a
# model not exported): that one.
func set_weapon(path: String) -> void:
	_wanted_weapon = path
	if _quick <= 0.0:
		_show_weapon(path)


# Galaxies' melee weapons in the catalog, by model path: [kind, ModelForward].
static var _melee_models := {}


static func melee_kind_of(path: String) -> Array:
	if _melee_models.is_empty():
		_melee_models[""] = ["", 0]
		# Nothing in the hands (core unarmed_weapon): fists, when it's swung
		# (the wrist weapons' "none" isn't melee, so this goes unused for them).
		_melee_models["none"] = ["unarmed", 0]
		var file := FileAccess.open("res://items/swg_catalog.ini", FileAccess.READ)
		if file != null:
			var item := {}
			var lines := file.get_as_text().split("\n")
			lines.append("[end]")
			for raw: String in lines:
				var line := raw.strip_edges()
				if line.begins_with("["):
					var template := str(item.get("Template", ""))
					if template.begins_with("object/weapon/melee/") and item.has("Id"):
						var folder := template.get_slice("/", 3)
						var model := str(item.get("Model", "weapons/%s/%s.gltf" % [item["Id"], item["Id"]]))
						var forward := str(item.get("ModelForward", ""))
						_melee_models[model] = [MELEE_FOLDERS.get(folder, ""),
								1 if forward == "+y" else (-1 if forward == "-y" else 0)]
					item = {}
				elif line.contains("="):
					item[line.get_slice("=", 0).strip_edges()] = line.get_slice("=", 1).strip_edges()
	return _melee_models.get(path, ["", 0])


# The standing clip a body idles in with `weapon_path` in its hands, chosen as
# the soldier chooses it (_restyle: a melee weapon's kind takes Battlefront's
# stance where the body has it, else Galaxies'; any other weapon the rifle
# idle, or its anim set's own where it has one: the bazooka's shouldered
# launcher): for the loadout and inventory previews (rendering/character_stage.gd,
# bug reports 74 and 176). `anim_set` is the weapon's (an item's "anim_set").
# `has_clip` is a Callable(StringName) -> bool.
static func idle_clip_for(weapon_path: String, has_clip: Callable, anim_set := "rifle") -> StringName:
	var kind := str(melee_kind_of(weapon_path)[0])
	for table: Dictionary in [BF2_MELEE_KINDS, MELEE_KINDS]:
		if table.has(kind) and has_clip.call(table[kind]["ready"]):
			return table[kind]["ready"]
	var own: StringName = ANIM_SETS.get(anim_set, {}).get(IDLE, IDLE)
	return own if has_clip.call(own) else IDLE


func _show_weapon(path: String) -> void:
	if path == _weapon_path:
		return
	_weapon_path = path
	if _droideka or _astromech:
		return  # its guns are its arms: nothing held, its bolts from hp_gun_1 (R2's, its charge arm)
	var melee := melee_kind_of(path)
	_melee_kind = melee[0]
	_melee_forward = melee[1]
	var baked := _baked_weapon()
	if _weapon != null:
		_weapon.queue_free()
		_weapon = null
	var template: Node3D = null
	# "none": worn on the wrist (Jango's and Boba's flamethrowers and rockets), nothing in the hands.
	_bare = path == "none"
	if path != "" and not _bare:
		var full := "res://imported_assets/" + path
		if not _weapon_models.has(full):
			_weapon_models[full] = null
			if FileAccess.file_exists(full):
				var document := GLTFDocument.new()
				var state := GLTFState.new()
				if document.append_from_file(ProjectSettings.globalize_path(full), state) == OK:
					_weapon_models[full] = ModelTemplates.keep(document.generate_scene(state))
		template = _weapon_models[full]
	# Where it goes: where the model's own was, or (a body exported
	# empty-handed: most of Battlefront's) the right hand's hold point.
	var hold: Node3D = null
	if template != null:
		hold = baked.get_parent() as Node3D if baked != null else _hold_point()
	if template == null or hold == null:
		if baked != null:
			baked.visible = not _bare
		_muzzle = null if _bare else model.find_child("hp_muzzle", true, false) as Node3D
	else:
		if baked != null:
			baked.visible = false
		_weapon = template.duplicate() as Node3D
		hold.add_child(_weapon)
		_muzzle = _weapon.find_child("hp_muzzle", true, false) as Node3D
		_orient_weapon()
	_restyle()
	_set_grip()
	_apply_stow()


# Galaxies' melee clips hold a weapon as Galaxies modeled it: the quarter
# turn that laid it forward for Battlefront's holds (swgtool export-items,
# ModelForward) is undone. On Battlefront's holds it sits where the body's
# fingers close (_hold_offset); Galaxies' own clips close the hand round the
# hold point itself.
func _orient_weapon() -> void:
	if _weapon == null:
		return
	var native: bool = MELEE_KINDS.has(_style) and not bool(_kind.get("bf2", false)) and _melee_forward != 0
	_weapon.transform = Transform3D(Basis(Vector3.RIGHT, -_melee_forward * PI / 2) if native else Basis(),
			_hold_offset if _battlefront_hold() else Vector3.ZERO)


# Whether it holds its weapon on Battlefront's clips (the rifle's, pistol's
# or launcher's set, or a Battlefront melee stance), whose hands the Aimer
# closes, rather than on Galaxies' own (stowed, a Galaxies melee kind).
func _battlefront_hold() -> bool:
	return _style == "" or bool(_kind.get("bf2", false))


# Where a weapon sits from the right hand's hold point (+Z along it, +Y up)
# on Battlefront's holds: the hold point itself on a hand built as a human's
# is, which is every species' but the Ithorian's. An Ithorian's hand is half
# as big again, and Galaxies put its hold point about where a human's is
# from the wrist: from the hold point its knuckles are 2.8 cm further out
# along the gun than a human's, and its thumb 2.5 cm higher. Held at the
# hold point, its palm and fingers (and
# an Ithorian armor's gauntlet) closed round the gun's slide and barrel, and
# from the eyes a pistol hardly showed (bug report 212: "the gun is inside
# his hand"). So the gun goes as much further out as the knuckles are and as
# much higher as the thumb is, the grip in the fingers and the slide above
# the hand, as on a human's. Measured on the skeleton at rest; none for a
# body without Galaxies' finger joints (Battlefront's, the droids').
const HUMAN_KNUCKLES_Z := 0.0137  # m out along the gun: rIndex01's and rRing01's mean (Galaxies' human hand, at rest)
const HUMAN_THUMB_Y := 0.0308     # m up: rThumb01's and rThumb02's mean
var _hold_offset := Vector3.ZERO


static func hold_offset(skeleton: Skeleton3D) -> Vector3:
	var hold := skeleton.find_bone("hold_r")
	if hold < 0:
		return Vector3.ZERO
	var to_hold := skeleton.get_bone_global_rest(hold).affine_inverse()
	var at: Array[Vector3] = []
	for bone_name: String in ["rIndex01", "rRing01", "rThumb01", "rThumb02"]:
		var bone := skeleton.find_bone(bone_name)
		if bone < 0:
			return Vector3.ZERO
		at.append(to_hold * skeleton.get_bone_global_rest(bone).origin)
	var offset := Vector3(0.0, (at[2].y + at[3].y) * 0.5 - HUMAN_THUMB_Y, (at[0].z + at[1].z) * 0.5 - HUMAN_KNUCKLES_Z)
	return offset if offset.length() > 0.005 else Vector3.ZERO  # (a human-built hand: none)


# Puts its weapon away (whichever it holds) or takes it out again.
func _stow(stowed: bool) -> void:
	if stowed != _stowed:
		_stowed = stowed
		_apply_stow()


func _apply_stow() -> void:
	var baked := _baked_weapon()
	if _weapon != null:
		_weapon.visible = not _stowed and not saber_thrown
	if baked != null:
		baked.visible = _weapon == null and not _stowed and not _bare


# Where the left hand holds a rifle: along the barrel, from the grip (the
# weapon's origin, in the right hand) part way to the muzzle, a little under
# it (ASSUMPTION: 55% of the way, 12 to 42 cm out, at 60% of the muzzle's height, by eye: the E-11's falls
# where Battlefront's rifle clips put the hand). None for a pistol's or a
# launcher's set.
func _set_grip() -> void:
	if _aimer == null:
		return
	if _front != null and _front.active:
		# A prop in both hands (FrontHold): the left hand on its left handle,
		# closed round it.
		_aimer.grip = _front.hold_frame(false).affine_inverse() * _front.left_grip
		_aimer.left_curl = 1.0
		return
	if _style != "":
		_aimer.grip = null  # Galaxies' clips put both hands where they go
		_aimer.left_curl = 0.0
		return
	# (Where the weapon sits from the hold point: _hold_offset.)
	var at: Vector3 = _weapon.position if _weapon != null else Vector3.ZERO
	if _anim_set == "melee_2h":
		_aimer.grip = at + Vector3(0.0, 0.0, GRIP_2H)  # up the haft (melee models lie along +Z from the hand)
		_aimer.left_curl = 1.0
		return
	if _anim_set != "rifle" or _muzzle == null:
		_aimer.grip = null
		return
	var reach := clampf(_muzzle.position.z * 0.55, 0.12, 0.42)
	# The palm goes against the gun's underside there, the gun resting on
	# it, rather than up at 60% of the muzzle's height, which held a B1's
	# claw beside the gun and a hand under a slim barrel a few cm below it
	# (bug reports 113 and 140).
	var height := _underside(at.z + reach)
	if height == INF:
		height = at.y + _muzzle.position.y * 0.6
	_aimer.grip = Vector3(at.x, height, at.z + reach)
	# The left hand under the barrel: cupped, not closed round it.
	_aimer.left_curl = 0.6


# The underside of the weapon in hand, `z` along it (its hold point's frame,
# where it sits there): the lowest point of its model where it crosses there and
# 2 cm either way along the barrel, within 5 cm of its middle; INF if none.
static var _undersides := {}  # "<model path>@<z>@<its position>" -> height


func _underside(z: float) -> float:
	var weapon: Node3D = _weapon if _weapon != null else _baked_weapon()
	if weapon == null or weapon.get_parent() == null:
		return INF
	# (A body's own weapon, the one it was exported holding: by its mesh.)
	var model_key: String = _weapon_path if _weapon != null else \
			"baked %d" % ((weapon as MeshInstance3D).mesh.get_instance_id() if weapon is MeshInstance3D and (weapon as MeshInstance3D).mesh != null else weapon.get_instance_id())
	var key := "%s@%.3f@%s" % [model_key, z, weapon.position]  # (where it sits from the hold point too)
	if _undersides.has(key):
		return _undersides[key]
	var lowest := INF
	var frame := weapon.get_parent()
	var meshes: Array[Node] = weapon.find_children("*", "MeshInstance3D", true, false)
	if weapon is MeshInstance3D:
		meshes.append(weapon)
	for node: Node in meshes:
		var mesh := (node as MeshInstance3D).mesh
		if mesh == null:
			continue
		var to_frame := Transform3D()
		var up: Node = node
		while up != frame and up is Node3D:
			to_frame = (up as Node3D).transform * to_frame
			up = up.get_parent()
		for surface in mesh.get_surface_count():
			if mesh.surface_get_primitive_type(surface) != Mesh.PRIMITIVE_TRIANGLES:
				continue
			var arrays := mesh.surface_get_arrays(surface)
			var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
			var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX] if arrays[Mesh.ARRAY_INDEX] != null else PackedInt32Array()
			var count := indices.size() if not indices.is_empty() else vertices.size()
			# Where each triangle's edges cross the three planes across the
			# barrel (a long barrel's sides have no vertices along it).
			for i in range(0, count - 2, 3):
				var corners: Array[Vector3] = []
				for k in 3:
					corners.append(to_frame * vertices[indices[i + k] if not indices.is_empty() else i + k])
				for k in 3:
					var p := corners[k]
					var q := corners[(k + 1) % 3]
					for plane: float in [z - 0.02, z, z + 0.02]:
						if (p.z - plane) * (q.z - plane) > 0.0 or is_equal_approx(p.z, q.z):
							continue
						var at := p.lerp(q, (plane - p.z) / (q.z - p.z))
						if absf(at.x) < 0.05:
							lowest = minf(lowest, at.y)
	_undersides[key] = lowest
	return lowest


# The catalog's instruments (game/items/instruments.ini), by item id: [model
# path, Perform, Placed, Part (the song part it plays: field_effects.gd)].
static var _instruments := {}


static func instrument_of(id: String) -> Array:
	if _instruments.is_empty():
		_instruments[""] = ["", "", false, ""]
		var file := FileAccess.open("res://items/instruments.ini", FileAccess.READ)
		if file != null:
			var item := {}
			var lines := file.get_as_text().split("\n")
			lines.append("[end]")
			for raw: String in lines:
				var line := raw.strip_edges()
				if line.begins_with("["):
					if item.has("Id"):
						var iid := str(item["Id"])
						_instruments[iid] = [str(item.get("Model", "instruments/%s/%s.gltf" % [iid, iid])),
								str(item.get("Perform", "bandfill")), str(item.get("Placed", "no")) == "yes",
								str(item.get("Part", "shorn"))]
					item = {}
				elif line.contains("=") and not line.begins_with(";"):
					item[line.get_slice("=", 0).strip_edges()] = line.get_slice("=", 1).strip_edges()
	return _instruments.get(id, ["", "", false, ""])


# The loop a dance is danced with (if the export has it; else the basic one).
func _dance_clip(dance: String) -> StringName:
	var clip: StringName = DANCE_CLIPS.get(dance, DANCE)
	return clip if _player.has_animation(clip) else DANCE


# The loop an instrument's played with (its Perform's, if the export has it).
func _music_clip(instrument: String) -> StringName:
	var clip: StringName = MUSIC_CLIPS.get(instrument_of(instrument)[1], MUSIC)
	return clip if _player.has_animation(clip) else MUSIC


# Shows an instrument played (its item id; "" puts it away): Galaxies' model
# on the right hand's hold point, as a weapon is held (Galaxies' hold_r), or
# a placed one (the Ommni Box, the Nalargon) at its player's feet, turned as
# they are: Galaxies built those round a player standing at their origin,
# facing +Z.
func _show_instrument(id: String) -> void:
	if id == _instrument_id:
		return
	_instrument_id = id
	if _instrument != null:
		_instrument.queue_free()
		_instrument = null
	if id == "":
		return
	var info := instrument_of(id)
	if str(info[0]) == "":
		return
	var template := _model_template("res://imported_assets/" + str(info[0]))
	var parent: Node3D = model if bool(info[2]) else _hold_point()
	if template == null or parent == null:
		return
	_instrument = template.duplicate() as Node3D
	parent.add_child(_instrument)
	if not bool(info[2]):
		_instrument.transform.basis = HELD_TURNS.get(str(info[1]), HELD_TURNS["sax"])


# A glTF model's scene, loaded the first time (null: not exported), kept to
# duplicate.
static func _model_template(full: String) -> Node3D:
	if not _weapon_models.has(full):
		_weapon_models[full] = null
		if FileAccess.file_exists(full):
			var document := GLTFDocument.new()
			var state := GLTFState.new()
			if document.append_from_file(ProjectSettings.globalize_path(full), state) == OK:
				_weapon_models[full] = ModelTemplates.keep(document.generate_scene(state))
	return _weapon_models[full]


# The held props (held_props.ini): Id -> {"path", "turn": Basis, "bone", "scanner", "clip"}; a
# back prop's (Bone) also "worn": true, "offset": Vector3 and "flames": its jets' points; one
# held in both hands (Hold = both) "both": true and its handles, "right" and "left" (Vector3s).
static var _props := {}


static func props() -> Dictionary:
	if _props.is_empty():
		var current := {}
		for raw: String in FileAccess.get_file_as_string(PROPS_PATH).split("\n"):
			var line := raw.strip_edges()
			if line == "[prop]":
				current = {}
			elif line.contains("=") and not line.begins_with(";"):
				var key := line.get_slice("=", 0).strip_edges()
				var value := line.get_slice("=", 1).strip_edges()
				if key == "Id":
					current["path"] = "res://imported_assets/props/%s/%s.gltf" % [value, value]
					current["turn"] = Basis()
					current["bone"] = "hold_r"
					_props[value] = current
				elif key == "Scanner":
					current["scanner"] = value
				elif key == "Clip":
					current["clip"] = value
				elif key == "Hand":
					current["bone"] = "hold_l" if value == "left" else "hold_r"
				elif key == "Hold":
					current["both"] = value == "both"
				elif key in ["Right", "Left"]:
					var g := value.split_floats(" ", false)
					if g.size() == 3:
						current[key.to_lower()] = Vector3(g[0], g[1], g[2])
				elif key == "Bone":
					current["bone"] = value
					current["worn"] = true
				elif key == "Offset":
					var o := value.split_floats(" ", false)
					if o.size() == 3:
						current["offset"] = Vector3(o[0], o[1], o[2])
				elif key == "Flame":
					var flames: Array = []
					for point: String in value.split("|", false):
						var f := point.split_floats(" ", false)
						if f.size() == 3:
							flames.append(Vector3(f[0], f[1], f[2]))
					current["flames"] = flames
				elif key == "Turn":
					var d := value.split_floats(" ", false)
					if d.size() == 3:
						current["turn"] = Basis.from_euler(Vector3(deg_to_rad(d[0]), deg_to_rad(d[1]),
								deg_to_rad(d[2])))
	return _props


# A back prop (held_props.ini, Bone: a jetpack's model) on `skeleton`, under
# `holder` (freed with it), on its bone, turned by its Turn and moved by its
# Offset (in its own space, after the Turn), with a
# "JetFlame" node at each of its Flame points (the jetpack flame's, its
# emitters' up turned down the pack). Null if there's no such prop, model or
# bone.
static func attach_back_prop(id: String, skeleton: Skeleton3D, holder: Node3D) -> Node3D:
	var info: Dictionary = props().get(id, {})
	if info.is_empty() or not bool(info.get("worn", false)) or skeleton == null:
		return null
	var template := _model_template(str(info["path"]))
	if template == null or skeleton.find_bone(str(info["bone"])) < 0:
		return null
	var attachment := BoneAttachment3D.new()
	attachment.name = "Back_" + id
	holder.add_child(attachment)
	attachment.use_external_skeleton = true
	attachment.external_skeleton = attachment.get_path_to(skeleton)
	attachment.bone_name = str(info["bone"])
	var prop := template.duplicate() as Node3D
	prop.name = id
	attachment.add_child(prop)
	prop.transform = Transform3D(info["turn"], (info["turn"] as Basis) * (info.get("offset", Vector3.ZERO) as Vector3))
	for point: Vector3 in info.get("flames", []):
		var flame := Node3D.new()
		flame.name = "JetFlame"
		flame.position = point
		flame.rotation = Vector3(PI, 0.0, 0.0)  # (its emitters' up: down the pack)
		prop.add_child(flame, true)
	return attachment


# The prop held for the scanner's state (0: away; else 1 + its mode,
# MultiScanner.MODES): the survey tool for that mode ("" if none).
static func scanner_prop(scanner: int) -> String:
	if scanner <= 0 or scanner > MultiScanner.MODES.size():
		return ""
	var mode: String = MultiScanner.MODES[scanner - 1]
	var all := props()
	for id: String in all:
		if str((all[id] as Dictionary).get("scanner", "")) == mode:
			return id
	return ""


# The prop held while a Galaxies clip plays ("" if none holds one).
static func clip_prop(clip: String) -> String:
	var all := props()
	for id: String in all:
		if clip != "" and str((all[id] as Dictionary).get("clip", "")) == clip:
			return id
	return ""


# Shows a held prop (held_props.ini's Id; "" puts it away) on its hand's
# hold point (the right's, as an instrument is held, or the left's).
func _show_prop(id: String) -> void:
	if id == _prop_id:
		return
	_prop_id = id
	if _prop != null:
		_prop.queue_free()
		_prop = null
	_show_prop_model(id)
	if _front != null:
		_front.active = _prop != null and _two_handed_prop()
	_set_grip()


func _show_prop_model(id: String) -> void:
	var info: Dictionary = props().get(id, {})
	if info.is_empty():
		return
	var template := _model_template(str(info["path"]))
	var hold := _hold_point(str(info["bone"]))
	if template == null or hold == null:
		return
	_prop = template.duplicate() as Node3D
	hold.add_child(_prop)
	_prop.transform.basis = info["turn"]
	# In both hands (FrontHold): the right hand's hold point on its right
	# handle, the left hand on the other.
	if _two_handed_prop() and str(info["bone"]) == "hold_r":
		var turn: Basis = info["turn"]
		_front.right_grip = turn * (info.get("right", Vector3.ZERO) as Vector3)
		_front.left_grip = turn * (info.get("left", Vector3.ZERO) as Vector3)
		_prop.transform = _front.hold_frame(false).affine_inverse() * Transform3D(turn)


# Whether the prop shown is one held in both hands, raised and looked at
# (held_props.ini, Hold = both), on a body that can (FrontHold.can_hold).
func _two_handed_prop() -> bool:
	return _prop_id != "" and bool((props().get(_prop_id, {}) as Dictionary).get("both", false)) \
			and _front != null and _front.can_hold()


# The model's own weapon: the mesh on its right hand's hold point.
func _baked_weapon() -> Node3D:
	for attachment: Node in model.find_children("*", "BoneAttachment3D", true, false):
		if (attachment as BoneAttachment3D).bone_name == "hold_r":
			for child: Node in attachment.get_children():
				if child is MeshInstance3D and str(child.name).begins_with("wp_"):
					return child as Node3D
	return null


# The right hand's hold point (or `bone`'s: hold_l, the left's): its
# attachment (the import makes one only where something hangs on the bone),
# or one made on the skeleton's bone; null if the skeleton has none.
func _hold_point(bone: String = "hold_r") -> Node3D:
	for attachment: Node in model.find_children("*", "BoneAttachment3D", true, false):
		if (attachment as BoneAttachment3D).bone_name == bone:
			return attachment as Node3D
	for skeleton: Node in model.find_children("*", "Skeleton3D", true, false):
		if (skeleton as Skeleton3D).find_bone(bone) >= 0:
			var attachment := BoneAttachment3D.new()
			attachment.name = bone
			attachment.bone_name = bone
			skeleton.add_child(attachment)
			return attachment
	return null


# Whether its melee weapon swings by a Battlefront II combo it draws: each
# of the combo's states then sounds its swing (_saber_sounds), not its shots.
func swings_by_combo() -> bool:
	return _combo_on


# Whether a lit lightsaber is in hand (saber_blades.gd).
func has_saber() -> bool:
	return _saber.has_blades()


# Its lightsaber's blade colour ("" none), and a copy of its hilt to throw
# (J5c: without the blades on the one in hand), or null.
func saber_colour() -> String:
	return _saber._colour


func saber_copy() -> Node3D:
	if _weapon == null:
		return null
	var copy := _weapon.duplicate() as Node3D
	var doomed: Array[Node] = []
	for node in copy.find_children("Saber*", "", true, false):
		doomed.append(node)
	for node in doomed:
		node.get_parent().remove_child(node)
		node.free()
	copy.visible = true
	return copy


func muzzle() -> Vector3:
	if _muzzle != null and model.visible:
		return _muzzle.global_position
	return model.global_position + Vector3.UP * 1.4


# Where its muzzle flash is drawn (world space; owner report 344: "id like
# it if everyone's muzzle flach was visible and in the right place"): only
# the look, not where its shots go or where its bolts are drawn from
# (muzzle()). Its weapon's muzzle where it has one (muzzle()'s point); a
# weapon worn on the wrist (Model = none: a B2's blaster, Jango's and
# Boba's), the right forearm's gun end (_wrist_flash); a held weapon whose
# model has no muzzle hardpoint (Battlefront's Republic launcher), its
# model's front end. Drawn there with the body hidden this frame too
# (scoped, or the camera pulled in to the head: still posed); the chest
# (muzzle()) only with none of those.
func flash_point() -> Vector3:
	var node := flash_node()
	return node.global_position if node != null else muzzle()


# Where its bolts are drawn leaving (world space; owner report 344, his
# go-ahead: from the flash): muzzle(), but a gun with no muzzle hardpoint
# (a wrist gun, a model without one) from its flash_point(), not its
# chest. Only where they're drawn from: where the server fires them, their
# path and hits are unchanged.
func bolt_point() -> Vector3:
	if (_muzzle == null or not is_instance_valid(_muzzle)) and model.visible:
		var node := flash_node()
		if node != null:
			return node.global_position
	return muzzle()


# The node flash_point() is at (it moves with the hand), or null.
func flash_node() -> Node3D:
	if _muzzle != null and is_instance_valid(_muzzle):
		return _muzzle
	if _bare:
		if _wrist_flash == null or not is_instance_valid(_wrist_flash):
			_wrist_flash = _make_wrist_flash()
		return _wrist_flash
	var held := _weapon if _weapon != null else _baked_weapon()
	if held == null or _droideka or _astromech:
		return null
	var front := held.get_node_or_null(^"FlashPoint") as Node3D
	if front == null:
		front = Node3D.new()
		front.name = "FlashPoint"
		front.position = _front_of(held)
		held.add_child(front)
	return front


var _wrist_flash: Node3D

# Where a wrist-worn gun's flash sits from the right wrist joint (at rest):
# [along, front, side] m: on past the joint along the forearm; off the
# forearm's line on its front (the side facing forward with the arms at
# rest: up, held out to aim, on most bodies); and to its side (the forearm
# times its front: a B2's arm turns that up to aim). Battlefront's B2
# (cis_inf_sbdroid) has its blaster's barrel along the top of its right
# forearm, its muzzle over the wrist (measured on its model, posed aiming,
# by eye); the others wear nothing there, so it's the back of the wrist,
# where a gauntlet's gun would be.
const WRIST_FLASH := {"": [0.04, 0.05, 0.0], "cis_inf_sbdroid": [0.03, 0.05, 0.06]}


func _make_wrist_flash() -> Node3D:
	if _skeleton == null:
		return null
	var wrist := _skeleton.find_bone("rWrist")
	if wrist < 0:
		return _hold_point() if _skeleton.find_bone("hold_r") >= 0 else null
	var fore := _skeleton.find_bone("rForeArm")
	if fore < 0:
		fore = _skeleton.get_bone_parent(wrist)
	var at := _skeleton.get_bone_global_rest(wrist)
	var axis := Vector3.DOWN
	if fore >= 0:
		var from := _skeleton.get_bone_global_rest(fore).origin
		if at.origin.distance_to(from) > 0.01:
			axis = (at.origin - from).normalized()
	# Forward (+Z: the model's facing) square to the forearm.
	var front := Vector3.BACK - axis * Vector3.BACK.dot(axis)
	front = front.normalized() if front.length() > 0.1 else Vector3.BACK
	var key := str(model.get_meta(&"swbfo_gltf", model.name)).get_file().get_basename()
	var reach: Array = WRIST_FLASH.get(key, WRIST_FLASH[""])
	var point := at.origin + axis * float(reach[0]) + front * float(reach[1]) + axis.cross(front) * float(reach[2])
	var attachment := _hold_point("rWrist")
	if attachment == null:
		return null
	var flash := Node3D.new()
	flash.name = "WristFlash"
	flash.position = at.affine_inverse() * point
	attachment.add_child(flash)
	return flash


# The front end of a held weapon's model (its own space: +Z along it), the
# middle of the frontmost 3 cm of it: as swgtool's ModelMuzzle = front puts
# a muzzle on a Galaxies model that lacks one. Kept by its mesh.
static var _fronts := {}


static func _front_of(held: Node3D) -> Vector3:
	var meshes: Array[Node] = held.find_children("*", "MeshInstance3D", true, false)
	if held is MeshInstance3D:
		meshes.append(held)
	var key := ""
	for node: Node in meshes:
		var mi := node as MeshInstance3D
		if mi.mesh != null:
			key += str(mi.mesh.get_instance_id()) + ","
	if _fronts.has(key):
		return _fronts[key]
	var front := -INF
	var points := PackedVector3Array()
	for node: Node in meshes:
		var mi := node as MeshInstance3D
		if mi.mesh == null:
			continue
		var xf := Transform3D.IDENTITY  # (its place in the weapon's own space)
		var up: Node = mi
		while up != held and up is Node3D:
			xf = (up as Node3D).transform * xf
			up = up.get_parent()
		for surface in mi.mesh.get_surface_count():
			var arrays := mi.mesh.surface_get_arrays(surface)
			for v: Vector3 in (arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array):
				var p := xf * v
				points.append(p)
				front = maxf(front, p.z)
	var sum := Vector3.ZERO
	var count := 0
	for p: Vector3 in points:
		if p.z >= front - 0.03:
			sum += p
			count += 1
	var out := sum / count if count > 0 else Vector3.ZERO
	_fronts[key] = out
	return out


# The left hand (world space), where the Force leaves it (BF2's useforce
# clips reach out with the left); the chest if the skeleton has no wrist.
func left_hand() -> Vector3:
	if _skeleton != null and model.visible:
		var wrist := _skeleton.find_bone("lWrist")
		if wrist >= 0:
			return _skeleton.global_transform * _skeleton.get_bone_global_pose(wrist).origin
	return model.global_position + Vector3.UP * 1.3


static func _signed_angle(from: Vector2, to: Vector2) -> float:
	# Positive turns left (counterclockwise seen from above, as Godot's yaw).
	return -from.angle_to(to)
