# Battle & shared HUD/screens: Battlefront II HUD, SpawnScreen, ScoreScreen,
# ScopeOverlay, fallback text HUD, command post holograms/beams, team tags,
# and match music/VO triggers.
class_name BattleUI
extends Node

const CENTER_FONT := "gamefont_large"  # the middle of the screen's messages ("Eliminated")
const BANNER_FONT := "gamefont_tiny"   # the top of the screen's match banner (capital ships, flags)
const CityBattleHud = preload("res://ui/city_battle_hud.gd")
const Bf2Hud = preload("res://ui/bf2_hud.gd")
const LoadoutNames = preload("res://ui/loadout_names.gd")
const Bf2Art = preload("res://ui/bf2_art.gd")
const CaptureDisplay = preload("res://ui/capture_display.gd")  # Battlefront's capture display (bug report 42)
const ClientLists = preload("res://scenes/client_lists.gd")  # the client's lists, built once a frame
const Bf2Map = preload("res://rendering/bf2_map.gd")
const PerfSwitches = preload("res://rendering/perf_switches.gd")  # admin report 258's A/B
const PostHologram = preload("res://rendering/post_hologram.gd")  # a post's insignia and cone
const Bf2Audio = preload("res://audio/bf2_audio.gd")
const ScopeOverlay = preload("res://ui/scope_overlay.gd")
const SpawnScreen = preload("res://ui/spawn_screen.gd")
const ShipPicker = preload("res://ui/ship_picker.gd")
const ScoreScreen = preload("res://ui/score_screen.gd")
const TeamTags = preload("res://rendering/team_tags.gd")
const QuestScreen = preload("res://ui/quest_screen.gd")  # its level colors
const BattleFlags = preload("res://rendering/battle_flags.gd")  # Stage 11: flag modes

const TARGET_CONE := 0.035
const TARGET_RANGE := 150.0
const SHOT_TARGET_TIME := 3.0  # s the HUD keeps showing what you last hit
const SEEN_FIRING := 2.0
const PERK_FLASH := 1.5  # s a perk's name flashes when it fires
const FRIEND_COLOR := Color(0.35, 0.6, 1.0)
const ENEMY_COLOR := Color(1.0, 0.3, 0.25)
const NEUTRAL_COLOR := Color(0.9, 0.9, 0.9)
# Bug report 189: a gun's ammo shows as a count, and as Battlefront's
# infinity icon only with more than this many rounds left (or unlimited).
# 9,999 since 2026-12-27 (the owner): a stack holds at most 9,999 (the
# ammo_cap), so a real stack always shows its real count; at 999 a stack of
# 2,000 read as unlimited and a player thought he had ammo he didn't.
const AMMO_INFINITE_OVER := 9999
const HUB_MAP_RANGE := 250.0  # meters to the radar's edge in a hub's open world (ASSUMPTION: by eye)
# ...and inside a building, over its floor plan (admin report 374: FloorPlan;
# at 250 m a 4 m corridor was under 2 pixels).
const INDOOR_MAP_RANGE := 45.0
const STRUCTURE_CELL := 128.0  # m: the radar's structures are filed by cells this big
var _structure_cells := {}      # Vector2i -> [outline]
var _structures_cell := Vector2i(1 << 30, 0)  # the cell _structures_shown is for
var _structures_shown: Array = []
var _no_structures: Array = []  # (inside a building: the same empty list each frame, so the radar doesn't sort again)
const POST_BEAM_HEIGHT := 30.0
const POST_LABEL_PIXEL_SIZE := 0.0015  # a post's name over it, unzoomed (zoomed: update_posts)
const SHIP_TAG_SCALE := 1.5       # a ship's insignia, times a soldier's size at a distance (ASSUMPTION)
const SHIP_TAG_MAX_SIZE := 16.0   # m, before SHIP_TAG_SCALE (24 m drawn): it holds its size on screen to about 900 m (ASSUMPTION)
# What the reticle's on (or was shot lately) that isn't anyone (bug report
# 25): a capital ship's system or a barricade wears its side's insignia over
# it, filled with its health and ringed with the shield over it, as a
# soldier's does. One at a time, under this id among the team tags (theirs
# are entities' and vehicles', never negative).
const PART_TAG_ID := -7
const PART_TAG_OVER := 1.0        # m over its bounds' top
# Battlefront's names for a map's destructibles are its own ("woodl"): what
# players see them called, by how the name starts; none: no name.
const PART_NAMES := {"wood": "Barricade", "gatepanel": "Gate Panel", "libcase": "Archive Case",
		"comp": "Computer", "panel": "Control Panel", "grate": "Grate", "turbineconsole": "Turbine Console",
		"nab_prop_fireworks": "Fireworks"}
# Battlefront's target readout (its name and health bar) stands at the top
# of the screen, where a match's banner is: moved down under it.
const TARGET_READOUT := "player1targetnamegroup"
const TARGET_READOUT_TOP := 0.014  # its name's top, in screen heights (Battlefront's: its group's -0.051 and the name's 0.065 in it)
# ...and its health bar (bug report 112): under the name, so it went under a
# city battle's panel with it; a match's banner goes under it instead.
const TARGET_BAR := "player1targethealthbar"
const TARGET_BAR_TOP := 0.036  # its back's top, in screen heights (its group's -0.012, its back's 0.058 there less half its 0.021)
const TARGET_BAR_TALL := 0.021
const TARGET_BAR_AT_TOP := 0.006  # where its back's top goes over a match's banner
const BANNER_TOP := 8.0  # px: a match's banner's top, with no bar over it
# A soldier's or player's name is read this far (bug report 124: a sniper's
# scope saw a city battle's bots well past TARGET_RANGE), on foot.
const COMBATANT_RANGE := 400.0

signal ship_picked(slot: int)  # a ship loadout to summon (docs/SHIPS.md)
signal ship_picker_toggled(open: bool)
signal spawn_requested(loadout: int, post: int)
signal loadout_selected(idx: int)
signal post_selected(idx: int)

var _world_root: Node3D
var _audio: Bf2Audio
var music: Node  # the music player (audio/music_player.gd), the session's: a match's cues go to it
var _bf2_hud: Bf2Hud
var _scope: ScopeOverlay
var _spawn_screen: SpawnScreen
var _ship_picker: Control  # the summon picker (ship_picker.gd)
var _score_screen: ScoreScreen
var return_hint := ""  # on the results: how to go back to the terminal (a hub's battle)

var _hud: Label
var _crosshair: Label
var _feed: Label
var _center: Label
var _match_label: RichTextLabel
var _feed_lines: PackedStringArray = []

var _posts: Array = []
var _flag_view := BattleFlags.new()
var _team_tags: TeamTags
var _fired := {}
var _perk_flash := {}       # a triggered perk's index -> seconds its name still flashes
var _perk_was_active := {}  # ...and whether it was active last frame (a roll's, an overheat's: seen here)
var _hit_flash := 0.0
var _shield_flash := 0.0       # a capital ship's shield took our shot
var _shield_notice := 0.0      # until we're told again
var _aimed := {}            # what the reticle is on this frame (an aim candidate; {} nothing)
var _part_key := ""         # the part wearing the part hologram (PART_TAG_ID; "": none)
var _part_anchor: Node3D    # where it stands
var _part_tags: TeamTags    # whose holograms it's among: the match's, or in the world the hub's (bug report 79)
var _shot_target := ""      # what you last hit (its candidate key), shown for SHOT_TARGET_TIME
var _shot_time := 0.0
var _aim_held_by: Array = []  # [vehicle, seat] the aim above was taken in ([] not alive)
# The open world's tactical refill (status tactical_next: whole seconds to
# the next charge): counted down here between the server's seconds
# (tactical_countdown).
const TACTICAL_RECHARGE_SECONDS := 20.0  # core tactical_recharge_seconds
var _tactical_left := 0.0
var _tactical_next := 0  # the tactical_next it's following (0: none)

var _prev_post_owners: Array[int] = []
var _prev_phase := ""
var _start_tickets := [0.0, 0.0]
var _vo_enemy_low := false
var _vo_us_low := false
var _outside := 0.0
var _was_choosing := false
var _was_results := false

var _map_meta: Dictionary = {}
var top_cover := 0.0        # screen heights the open world's HUD covers at the top (a city battle's panel), set before each update
var buff_cover := 0.0       # ... and the buffs' rows, where they reach the top middle
var hub_ui_ref: Object      # the hub's UI, for its practice targets' readouts (null in a match)
var remotes_ref: Dictionary = {}  # game_session's drawn people and creatures by id ({model, body: its AABB})
var own_ref: Dictionary = {}      # game_session's drawn self ({model, ...}), set before each update
var own_id := 0                   # our soldier's id, set with own_ref
var hub_markers: Array = []  # a hub's radar markers (HubUI.radar_markers), set before each update
var floor_plan := {}         # inside a building: the session's FloorPlan.view, set before each update ({} outdoors)
var driving := {}            # the vehicle we drive ({label, health, max_health, ...}), set before each update
var pilot_aim := Vector2.INF  # the look (yaw, pitch) last sent: a pilot's guns fire its way, within their limits
var vehicles_ref: Object = null  # game_session's Vehicles (its classes: class_of), set before each update
var _flyer_depth := 0.0      # 1 / how far along a pilot's guns the reticle is drawn, eased (0: not yet)
# A pilot's guns' ray (from their muzzle, their way: _flyer_aim_point), what
# the reticle names and marks is on (the Dearic report: "The aiming reticle
# and the hostile reticle are in different places"); INF when not piloting.
var _gun_from := Vector3.INF
var _gun_dir := Vector3.ZERO
var _lock_spin := 0.0        # radians the torpedoes' lock circle has turned while locking
var _world_bake := ""
var _battlefield: Dictionary = {}
var _display_names: Dictionary = {}

var spawn_loadout := 0
var spawn_post := -1
# A city battle's fighter's loadout asked for while up (bug report 209: the
# open world's switch refused in the battle): the spawn screen's pick when
# it next opens; -1: none (the loadout worn).
var next_spawn_loadout := -1
# The character loadouts' looks for the spawn carousel, resolved in the hub:
# [{name, species, gender, appearance, worn, weapon}] (carousel_stage.gd).
var loadout_looks: Array = []
var spawn_requested_flag := false


func set_catalog_names(catalog: Array) -> void:
	_display_names.clear()
	for def: Dictionary in catalog:
		_display_names[str(def.get("id", ""))] = str(def.get("name", ""))


func setup(layer: CanvasLayer, world_root: Node3D, audio: Bf2Audio, hud_dir: String) -> void:
	_world_root = world_root
	_audio = audio
	_bf2_hud = Bf2Hud.new()
	if _bf2_hud.load_layout(hud_dir):
		_scope = ScopeOverlay.new(_bf2_hud.art)
		_scope.visible = false
		layer.add_child(_scope)
		layer.add_child(_bf2_hud)
		# The screens follow the UI skin; the HUD and the scope stay Battlefront's.
		_spawn_screen = SpawnScreen.new(_bf2_hud.art.ui_view())
		_spawn_screen.visible = false
		_spawn_screen.click_cue = &"select_unit"  # (Battlefront's own, picking a unit or a post)
		_spawn_screen.loadout_chosen.connect(func(i: int) -> void:
			spawn_loadout = i
			loadout_selected.emit(i))
		_spawn_screen.post_chosen.connect(func(i: int) -> void:
			spawn_post = i
			post_selected.emit(i))
		_spawn_screen.spawn_requested.connect(func() -> void: spawn_requested.emit(spawn_loadout, spawn_post))
		_score_screen = ScoreScreen.new(_bf2_hud.art.ui_view())
		_score_screen.visible = false
		# The summon picker (docs/SHIPS.md): the Mount key on a space hangar's pad.
		_ship_picker = ShipPicker.new(_bf2_hud.art.ui_view())
		_ship_picker.visible = false
		_ship_picker.picked.connect(func(slot: int) -> void:
			close_ship_picker()
			ship_picked.emit(slot))
		_ship_picker.closed.connect(close_ship_picker)
		layer.add_child(_ship_picker)
	else:
		_bf2_hud = null

	_hud = Label.new()
	_hud.set_anchors_and_offsets_preset(Control.PRESET_BOTTOM_LEFT)
	_hud.grow_vertical = Control.GROW_DIRECTION_BEGIN
	_hud.offset_left = 12
	_hud.offset_bottom = -8
	_hud.add_theme_color_override("font_outline_color", Color.BLACK)
	_hud.add_theme_constant_override("outline_size", 4)
	layer.add_child(_hud)
	_crosshair = Label.new()
	_crosshair.text = "+"
	_crosshair.add_theme_font_size_override("font_size", 28)
	_crosshair.add_theme_color_override("font_outline_color", Color.BLACK)
	_crosshair.add_theme_constant_override("outline_size", 4)
	_crosshair.set_anchors_and_offsets_preset(Control.PRESET_CENTER)
	_crosshair.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_crosshair.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	layer.add_child(_crosshair)
	_feed = Label.new()
	_feed.set_anchors_and_offsets_preset(Control.PRESET_TOP_RIGHT)
	_feed.position = Vector2(-320, 8)
	_feed.size = Vector2(310, 140)
	_feed.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	_feed.add_theme_color_override("font_outline_color", Color.BLACK)
	_feed.add_theme_constant_override("outline_size", 4)
	layer.add_child(_feed)
	_center = Label.new()
	_center.set_anchors_and_offsets_preset(Control.PRESET_CENTER)
	_center.grow_horizontal = Control.GROW_DIRECTION_BOTH
	_center.grow_vertical = Control.GROW_DIRECTION_BOTH
	_center.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_center.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	_center.add_theme_font_size_override("font_size", 20)
	_center.add_theme_color_override("font_outline_color", Color.BLACK)
	_center.add_theme_constant_override("outline_size", 6)
	# In Battlefront's own large font where there's one, with its drop shadow
	# (sized with the screen in _update_match_hud).
	if _bf2_hud != null and _bf2_hud.art != null and _bf2_hud.art.godot_font(CENTER_FONT) != null:
		_center.add_theme_font_override("font", _bf2_hud.art.godot_font(CENTER_FONT))
		_center.add_theme_constant_override("outline_size", 0)
		_center.add_theme_color_override("font_shadow_color", Color(0, 0, 0, 0.8))
		_center.add_theme_constant_override("shadow_offset_x", 2)
		_center.add_theme_constant_override("shadow_offset_y", 2)
	layer.add_child(_center)
	_match_label = RichTextLabel.new()
	_match_label.bbcode_enabled = true
	_match_label.fit_content = true
	_match_label.scroll_active = false
	_match_label.set_anchors_and_offsets_preset(Control.PRESET_CENTER_TOP)
	_match_label.position = Vector2(-450, 8)
	_match_label.size = Vector2(900, 90)
	_match_label.add_theme_color_override("font_outline_color", Color.BLACK)
	_match_label.add_theme_constant_override("outline_size", 4)
	# In Battlefront's font too where there's one (sized in _update_match_hud).
	if _bf2_hud != null and _bf2_hud.art != null and _bf2_hud.art.godot_font(BANNER_FONT) != null:
		_match_label.add_theme_font_override("normal_font", _bf2_hud.art.godot_font(BANNER_FONT))
		_match_label.add_theme_constant_override("outline_size", 0)
		_match_label.add_theme_color_override("font_shadow_color", Color(0, 0, 0, 0.8))
		_match_label.add_theme_constant_override("shadow_offset_x", 2)
		_match_label.add_theme_constant_override("shadow_offset_y", 2)
	layer.add_child(_match_label)
	for screen: Control in [_spawn_screen, _score_screen]:
		if screen != null:
			layer.add_child(screen)


func has_bf2_hud() -> bool:
	return _bf2_hud != null


# A match's team counts at the top middle (Battlefront's player1teams, scaled
# from the top middle by the UI Scale), for the buffs to keep right of; empty
# outside a match.
func team_counts_rect() -> Rect2:
	if _bf2_hud == null or _battlefield.is_empty():
		return Rect2()
	var screen := _match_label.get_viewport_rect().size
	var f := Bf2Art.ui_factor_at(screen.y)
	var half := screen.x * 0.22 * f
	return Rect2(screen.x * 0.5 - half, 0.0, half * 2.0, screen.y * 0.15 * f)


# The results or the spawn screen is up: nothing of the HUD's under it (the ability bar).
func is_screen_up() -> bool:
	return (_score_screen != null and _score_screen.visible) or (_spawn_screen != null and _spawn_screen.visible) \
			or is_ship_picker_open()


# The spawn screen is up: the pointer is its own (bug report 174).
func is_spawn_screen_up() -> bool:
	return _spawn_screen != null and _spawn_screen.visible


# A match's end results are up: the pointer is theirs (a click doesn't take the mouse back).
func is_results_up() -> bool:
	return _was_results


# The spawn carousel's model for our `index`th loadout, named `name`: its
# look as the hub resolved it (loadout_looks; a battle's client has no
# inventory), matched by name when the order differs. {} if none.
func _loadout_look(index: int, name: String) -> Dictionary:
	if index < loadout_looks.size() and str((loadout_looks[index] as Dictionary).get("name", "")) == name:
		return loadout_looks[index]
	for look: Dictionary in loadout_looks:
		if str(look.get("name", "")) == name:
			return look
	return {}


# The summon picker: `choices` as ship_picker.gd has them.
func open_ship_picker(choices: Array) -> void:
	if _ship_picker == null:
		return
	_ship_picker.set_choices(choices)
	_ship_picker.visible = true
	_ship_picker.grab_focus()
	_ship_picker.queue_redraw()
	ship_picker_toggled.emit(true)


func close_ship_picker() -> void:
	if _ship_picker != null and _ship_picker.visible:
		_ship_picker.visible = false
		ship_picker_toggled.emit(false)


func is_ship_picker_open() -> bool:
	return _ship_picker != null and _ship_picker.visible


# The art the screens paint with: the HUD's, following the UI skin
# (Bf2Art.ui_view, docs/GALAXIES_UI_SKIN.md).
func art() -> RefCounted:
	return _bf2_hud.art.ui_view() if _bf2_hud != null and _bf2_hud.art != null else null


# The HUD's own art: always Battlefront's.
func hud_art() -> RefCounted:
	return _bf2_hud.art if _bf2_hud != null else null


func center_label() -> Label:
	return _center


# The radar's picture of the map ({texture, left_x, top_z, right_x, bottom_z}; {} none).
func minimap() -> Dictionary:
	return _bf2_hud.minimap if _bf2_hud != null else {}


func match_label() -> RichTextLabel:
	return _match_label


func set_world_context(bake: String, meta: Dictionary, battlefield: Dictionary) -> void:
	_world_bake = bake
	_map_meta = meta
	_battlefield = battlefield


func clear_posts() -> void:
	_forget_part_tag()
	_team_tags = null
	_part_key = ""
	if _part_anchor != null and is_instance_valid(_part_anchor):
		_part_anchor.queue_free()
	_part_anchor = null
	_flag_view.clear()
	for post: Dictionary in _posts:
		var nodes: Array = post.get("nodes", [])
		if post.has("hologram"):
			nodes = [post["hologram"]["pivot"], post["hologram"]["light"], post["hologram"]["cone"],
					post.get("base")]
		for node: Node in nodes:
			if is_instance_valid(node):
				node.queue_free()
	_posts.clear()


func on_world_arrived(battlefield: Dictionary) -> void:
	clear_posts()
	_places_until = 0  # (another world's places)
	_battlefield = battlefield
	_prev_post_owners.clear()
	_prev_phase = ""
	_start_tickets = [0.0, 0.0]
	_vo_enemy_low = false
	_vo_us_low = false
	spawn_requested_flag = false


# What players see post i called: its battlefield's PostName, or its map's id.
func _post_label(i: int) -> String:
	var post: Dictionary = _battlefield["posts"][i]
	return str(post.get("label", post["name"]))


func add_posts() -> void:
	if _battlefield.is_empty():
		return
	var holograms := _post_models()
	for entry: Dictionary in holograms.values():
		var spec: Dictionary = entry["hologram"]
		if not (spec.get("images", {}) as Dictionary).is_empty():
			var tags := TeamTags.new("res://" + str(_map_meta["dir"]), spec)
			if tags.available():
				_team_tags = tags
				break
	# A space map without a post hologram to copy still has its ships'
	# insignia (show_ship_tag): the four sides' models from another map.
	if _team_tags == null and bool(_battlefield.get("is_space", false)):
		var insignia := _insignia_elsewhere()
		if not insignia.is_empty():
			_team_tags = TeamTags.new("res://" + str(_map_meta["dir"]), {"images": insignia})
	var any_hologram := {}  # (one to copy for a post the map's objects don't have)
	for entry: Dictionary in holograms.values():
		if not (entry["hologram"].get("images", {}) as Dictionary).is_empty():
			any_hologram = entry["hologram"]
			break
	for post: Dictionary in _battlefield["posts"]:
		var model := _post_model(holograms, post)
		if not model.is_empty() and not ((model["hologram"] as Dictionary).get("images", {}) as Dictionary).is_empty():
			_posts.append({"hologram": _add_hologram(model)})
			continue
		# A post of the mode's own (a flag mode's, which Battlefront keeps in
		# the mode's layer, not the conquest one the map's objects come
		# from): Battlefront's post there, its console and hologram, as the
		# map's others (bug report 101: it was a beam, a ring and its name).
		if not any_hologram.is_empty() and not bool(_battlefield.get("is_space", false)) \
				and not bool(post.get("aboard", false)):
			var at: Vector3 = post.get("console", post["position"])
			var base := _post_console()
			if base != null:
				base.position = at
				_world_root.add_child(base)
			_posts.append({"hologram": _add_hologram({"position": at, "hologram": any_hologram}), "base": base})
			continue
		var material := StandardMaterial3D.new()
		material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		material.albedo_color = NEUTRAL_COLOR
		# A space map's hangars, and Orbital Assault's up in its capital ships
		# (bug report 26): no marker at all (Battlefront marks none); the
		# entry keeps _posts in step with the match's posts.
		if bool(_battlefield.get("is_space", false)) or bool(post.get("aboard", false)):
			_posts.append({"material": material, "label": null, "nodes": []})
			continue
		var position: Vector3 = post["position"]
		var beam := MeshInstance3D.new()
		var cylinder := CylinderMesh.new()
		cylinder.top_radius = 0.25
		cylinder.bottom_radius = 0.25
		cylinder.height = POST_BEAM_HEIGHT
		beam.mesh = cylinder
		beam.material_override = material
		beam.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		beam.position = position + Vector3.UP * POST_BEAM_HEIGHT / 2
		_world_root.add_child(beam)
		var ring := MeshInstance3D.new()
		var torus := TorusMesh.new()
		torus.outer_radius = float(post["radius"])
		torus.inner_radius = float(post["radius"]) - 0.3
		ring.mesh = torus
		ring.material_override = material
		ring.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		ring.position = position + Vector3.UP * 0.15
		_world_root.add_child(ring)
		var label := Label3D.new()
		label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
		label.fixed_size = true
		label.pixel_size = POST_LABEL_PIXEL_SIZE
		label.font_size = 28
		label.outline_size = 8
		label.no_depth_test = true
		label.position = position + Vector3.UP * 6
		label.layers = TeamTags.LAYER  # (over the world: F10 hides it)
		_world_root.add_child(label)
		_posts.append({"material": material, "label": label, "nodes": [beam, ring, label]})
	_flag_view.build(_world_root, _battlefield, [_side_code(0), _side_code(1)])


func show_team_tag(id: int, model: Node3D, team: int, own_team: int, alive: bool, friend := false,
		height := TeamTags.HEIGHT) -> bool:
	if _team_tags == null or own_team < 0 or team < 0:
		return false
	# A native (team 2) shows a side's insignia too, as Battlefront gives its
	# locals one (Kashyyyk's Wookiees the Rebels'): yours when it's your
	# friend (Jawas, your side's Ewoks or Geonosians), the other side's when
	# it isn't (Gamorrean guards; the other side's natives).
	var side := _holo_side((own_team if friend else 1 - own_team) if team > 1 else team)
	if side == "":
		return false
	_team_tags.show(id, model, side, friend or team == own_team, alive, height)
	return true


# A manned starfighter's insignia in a space battle: its side's, as a
# soldier's on the ground, `height` over it. Pilots fly their own ships of
# any side's chassis for theirs (docs/SHIPS.md), so the ship's look doesn't
# say whose it is: this does.
# Any other vehicle (`far` false: bug report 126) wears one as a soldier's.
func show_ship_tag(id: int, ship: Node3D, team: int, own_team: int, friend: bool, height: float, far := true) -> bool:
	if _team_tags == null or own_team < 0 or team < 0 or team > 1 or ship == null:
		return false
	var side := _holo_side(team)
	if side == "":
		return false
	_team_tags.show_upright(id, ship, side, friend or team == own_team, true, height,
			SHIP_TAG_SCALE if far else 1.0, SHIP_TAG_MAX_SIZE if far else TeamTags.MAX_SIZE)
	return true


# The part hologram (PART_TAG_ID) over `target` if it's a ship's system or
# a barricade with a side; else none. In the world (a city battle's capital
# ships, bug report 79) among the hub's holograms, in its side's color.
func _update_part_tag(target: Dictionary) -> void:
	var team := int(target.get("team", -1))
	var side := str(target["insignia"]) if target.has("insignia") \
			else (_holo_side(team) if team == 0 or team == 1 else "")
	var tags: TeamTags = _team_tags
	if tags == null and target.has("insignia") and hub_ui_ref != null:
		tags = hub_ui_ref.call("_world_holograms")
	if tags == null or _world_root == null or not bool(target.get("part", false)) or side == "":
		_forget_part_tag()
		return
	var key := str(target["key"])
	if key != _part_key or tags != _part_tags:
		_forget_part_tag()
		_part_key = key
		_part_tags = tags
	if _part_anchor == null or not is_instance_valid(_part_anchor):
		_part_anchor = Node3D.new()
		_world_root.add_child(_part_anchor)
	_part_anchor.global_position = target["center"]
	var half: Vector3 = (target["half"] as Vector3).abs()
	# A capital ship's system (a match's "s", a city battle's "c") is fought
	# from hundreds of meters, as its ships are.
	var far := key.begins_with("s") or key.begins_with("c")
	tags.show_upright(PART_TAG_ID, _part_anchor, side, bool(target["friend"]), true, half.y + PART_TAG_OVER,
			SHIP_TAG_SCALE if far else 1.0, SHIP_TAG_MAX_SIZE if far else TeamTags.MAX_SIZE,
			target.get("tint", Color(0, 0, 0, 0)))
	if far:
		tags.see_through(PART_TAG_ID)  # (aimed at through its own hull: bug report 79)
	var most := float(target.get("max_health", 0.0))
	tags.set_vitals(PART_TAG_ID, clampf(float(target["health"]) / most, 0.0, 1.0) if most > 0.0 else -1.0,
			float(target.get("shield", -1.0)))


func _forget_part_tag() -> void:
	if _part_key != "" and _part_tags != null:
		_part_tags.forget(PART_TAG_ID)
	_part_key = ""
	_part_tags = null


static func _part_name(name: String) -> String:
	var lower := name.to_lower()
	for start: String in PART_NAMES:
		if lower.begins_with(start):
			return PART_NAMES[start]
	return ""


# Battlefront's target readout moved down under the match's banner (bug
# report 27: in Orbital Assault the shields' lines covered it) or a city
# battle's panel (top_cover), back up with neither.
#
# Its health bar (bug report 112): over a match's banner at the very top (the
# banner a bar's height lower: it covered the capital ships' lines), and
# under a city battle's panel with the name, under the name as ever.
func _place_target_readout() -> void:
	if _bf2_hud == null:
		return
	var screen_h := maxf(1.0, _match_label.get_viewport_rect().size.y)
	# The HUD's top-middle elements are scaled down from the top by the UI
	# Scale (Bf2Hud): their places (and nudges) are in screen heights before it.
	var f := Bf2Art.ui_factor_at(screen_h)
	var banner := _match_label.text != ""
	_match_label.position.y = (TARGET_BAR_AT_TOP + TARGET_BAR_TALL) * f * screen_h + 4.0 if banner else BANNER_TOP
	var bottom := (_match_label.position.y + _match_label.get_content_height() + 6.0) / screen_h \
			if banner else 0.0
	bottom = maxf(maxf(bottom, top_cover), buff_cover) / f  # under a city battle's panel too (bug report 79)
	var cover := maxf(top_cover, buff_cover) / f
	if bottom > TARGET_READOUT_TOP:
		_bf2_hud.nudges[TARGET_READOUT] = Vector2(0.0, bottom - TARGET_READOUT_TOP)
	else:
		_bf2_hud.nudges.erase(TARGET_READOUT)
	if banner:
		_bf2_hud.nudges[TARGET_BAR] = Vector2(0.0, TARGET_BAR_AT_TOP - TARGET_BAR_TOP)
	elif cover > TARGET_READOUT_TOP:
		_bf2_hud.nudges[TARGET_BAR] = Vector2(0.0, cover - TARGET_READOUT_TOP)
	else:
		_bf2_hud.nudges.erase(TARGET_BAR)


# Health and shield left (0..1; < 0: not shown) on `id`'s insignia: its
# color drains with the health, a ring runs round it for the shield, as a
# PvP flag's in the world (bug report 26). After show_team_tag/show_ship_tag.
func set_team_tag_vitals(id: int, health: float, shield: float) -> void:
	if _team_tags != null:
		_team_tags.set_vitals(id, health, shield)


# How clearly `id`'s insignia is seen, 0..1 (TeamTags.seen_of); 1 with none.
func team_tag_seen(id: int) -> float:
	return _team_tags.seen_of(id) if _team_tags != null else 1.0


func forget_team_tag(id: int) -> void:
	if _team_tags != null:
		_team_tags.forget(id)


func update_team_tags(camera: Camera3D, delta: float, raycast: Callable) -> void:
	if _team_tags != null:
		_team_tags.update(camera, delta, raycast)


# A triggered perk the server fired (its index in the loadout's), flashed on
# the HUD (docs/PERKS.md).
func note_perk_fired(index: int) -> void:
	_perk_flash[index] = PERK_FLASH


# The HUD's perk lines: those active (a held one's name, a timed one's
# seconds left), and any that just fired, flashed for a moment. A roll's or
# an overheat's the client sees at once; the server's come as events.
func _perk_lines(client: Object, delta: float) -> Array:
	var out: Array = []
	var perks: Array = client.get_perks()
	for i in perks.size():
		var p: Dictionary = perks[i]
		var active := bool(p["active"])
		if str(p["where"]) == "simulation" and active and not bool(_perk_was_active.get(i, false)):
			_perk_flash[i] = PERK_FLASH
		_perk_was_active[i] = active
		var flash := float(_perk_flash.get(i, 0.0))
		_perk_flash[i] = maxf(0.0, flash - delta)
		if not active and flash <= 0.0:
			continue
		var held := str(p["where"]) == "stance" or str(p["trigger"]) in ["unhit", "low_health"]
		var time := float(p["time"]) if active and not held and not bool(p["cooldown"]) else -1.0
		out.append({"name": str(p["name"]), "time": time, "flash": flash / PERK_FLASH})
	return out


# Our death, respawn, getting into or out of a vehicle (or changing seats):
# what the reticle was on and what we last hit are forgotten, so the target
# readout never carries over (admin report 404: "that targeting ... persisted
# through death and stuck"). `own` is get_presented's; {} not spawned.
func _keep_target(own: Dictionary) -> void:
	var alive := bool(own.get("alive", false)) and str(own.get("life", "alive")) == "alive"
	var held: Array = [int(own.get("vehicle", -1)), int(own.get("seat", 0))] if alive else []
	if held == _aim_held_by:
		return
	_aim_held_by = held
	_aimed = {}
	_shot_target = ""
	_shot_time = 0.0
	_gun_from = Vector3.INF
	_flyer_depth = 0.0
	_forget_part_tag()


func note_fired(entity_id: int) -> void:
	_fired[entity_id] = 0.0


# Whether the reticle is on one of the world's townsfolk (shots are held while it is).
func aiming_at_peaceful() -> bool:
	return bool(_aimed.get("peaceful", false))


# A shot of ours a capital ship's shield took: the reticle's target marker
# flashes blue, and now and then the feed says so.
func note_shielded() -> void:
	_shield_flash = 0.15
	if _shield_notice <= 0.0:
		add_feed_line("Shield absorbing fire: keep at it, or destroy its shield generator")
		_shield_notice = 6.0


func note_hit() -> void:
	_hit_flash = 0.15
	if not _aimed.is_empty():
		_shot_target = str(_aimed["key"])
		_shot_time = SHOT_TARGET_TIME


func add_feed_line(line: String) -> void:
	_feed_lines.append(line)
	if _feed_lines.size() > 5:
		_feed_lines.remove_at(0)


# The player's status stack at the bottom left as drawn (Bf2Hud.stat_stack), pixels; empty without
# one: where the companions' frames stand over it (bug report 256).
func status_stack() -> Rect2:
	return _bf2_hud.stat_stack() if _bf2_hud != null and _bf2_hud.visible else Rect2()


func set_scope_visible(vis: bool, weapon_name: String, range_m := -1.0) -> void:
	if _scope != null:
		_scope.visible = vis
		_scope.side = weapon_name.substr(0, 3)
		_scope.range_m = range_m


func is_choosing_spawn(client: Object) -> bool:
	if client == null or not client.is_spawned() or client.get_presented()["life"] != "waiting":
		return false
	return not _battlefield.is_empty() or not city_spawn(client).is_empty()


# A city battle's spawn screen (bug report 48), queued battles' own: a
# fighter of a side still in a live battle, waiting to deploy (just joined
# it, or dead), picks a post their side holds (not contested), their side's
# staging point (after the posts) or, with their side's capital ship up, its
# hangar (last), and one of their character's loadouts. city_spawn: {battle
# (the client's get_city_battle), side, ship (their side's, {} for none)},
# {} when there's no such choice; worked out once a frame.
const CITY_HANGAR := 254  # request_spawn's post for a side's hangar (city_ships.h)
var _city := {}
var _city_frame := -1


func city_spawn(client: Object) -> Dictionary:
	var frame := Engine.get_process_frames()
	if frame == _city_frame:
		return _city
	_city_frame = frame
	_city = {}
	if client == null or not _battlefield.is_empty() or not client.has_method("get_city_battle") \
			or not client.is_spawned() or not client.get_match().is_empty():
		return _city
	var battle: Dictionary = ClientLists.dict(client, &"get_city_battle")
	var side := int(client.get_player_status().get("pvp_side", -1))
	var tickets: Array = battle.get("tickets", [])
	if battle.is_empty() or str(battle.get("phase", "")) != "live" or side < 0 or side >= tickets.size() \
			or float(tickets[side]) <= 0.0:
		return _city
	var ship := {}
	for s: Dictionary in battle.get("ships", []):
		if int(s.get("side", -1)) == side and not bool(s.get("lost", false)):
			ship = s
	_city = {"battle": battle, "side": side, "ship": ship}
	return _city


# The city spawn screen's choices, in its order: {name, position, post
# (request_spawn's), held (one to spawn at), owner, aboard}.
func _city_choices(city: Dictionary) -> Array:
	var out: Array = []
	var battle: Dictionary = city["battle"]
	var side: int = city["side"]
	for p: Dictionary in battle.get("posts", []):
		out.append({"name": str(p["name"]), "position": p["position"], "post": out.size(), "owner": int(p["owner"]),
				"held": int(p["owner"]) == side and not bool(p.get("contested", false))})
	var staging: Array = battle.get("staging", [])
	out.append({"name": "Staging point", "position": staging[side] if side < staging.size() else Vector3.ZERO,
			"post": out.size(), "owner": side, "held": true})
	var ship: Dictionary = city["ship"]
	if not ship.is_empty():
		out.append({"name": "%s hangar" % CityBattleHud.SHIPS[side], "position": ship["hangar"], "post": CITY_HANGAR,
				"owner": side, "held": true, "aboard": true})
	return out


# What request_spawn is sent for the spawn screen's choice `index`: a
# queued battle's, the same; a city battle's hangar, CITY_HANGAR.
func spawn_request_post(client: Object, index: int) -> int:
	var city := city_spawn(client)
	if city.is_empty():
		return index
	var choices := _city_choices(city)
	return int(choices[index]["post"]) if index >= 0 and index < choices.size() else -1


# How many loadouts the spawn screen offers: the character's, else a queued
# battle's side's (a city battle with none: the gear worn, one).
func spawn_loadout_count(client: Object) -> int:
	var custom: Array = client.get_custom_loadouts()
	if not custom.is_empty() or _battlefield.is_empty():
		return maxi(1, custom.size())
	return (_battlefield["teams"][int(client.get_presented()["team"])]["loadouts"] as Array).size()


func mobile_spawns(client: Object, team: int) -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	if client == null or _battlefield.is_empty():
		return out
	var classes: Array = _battlefield.get("vehicles", [])
	for v: Dictionary in ClientLists.of(client, &"get_vehicles"):
		if not bool(v.get("alive", false)) or not bool(v.get("mobile_spawn", false)) or int(v.get("team", -1)) != team:
			continue
		var cls_idx := int(v.get("vehicle", -1))
		var label := "Transport"
		if cls_idx >= 0 and cls_idx < classes.size():
			label = str((classes[cls_idx] as Dictionary).get("label", label))
		out.append({"vehicle": v, "label": label + " (Mobile)", "position": v["position"]})
	return out


func owned_posts(game: Dictionary, team: int, client: Object = null) -> Array[int]:
	var owned: Array[int] = []
	var city := city_spawn(client) if client != null else {}
	if not city.is_empty():  # (a city battle's choices it may spawn at: bug report 48)
		var choices := _city_choices(city)
		for i in choices.size():
			if bool(choices[i]["held"]):
				owned.append(i)
		return owned
	var posts: Array = game.get("posts", [])
	for i in posts.size():
		if int(posts[i]["owner"]) == team:
			owned.append(i)
	if client != null and game.get("phase", "") != "ended":
		var mobiles := mobile_spawns(client, team)
		for m in mobiles.size():
			owned.append(posts.size() + m)
	return owned


func cycle_post(client: Object, step: int) -> void:
	var owned := owned_posts(client.get_match(), int(client.get_presented()["team"]), client)
	if owned.is_empty():
		return
	var at := owned.find(spawn_post)
	spawn_post = owned[posmod(at + step, owned.size())]


func spawn_post_position(client: Object, post_index: int) -> Vector3:
	var city := city_spawn(client) if client != null else {}
	if not city.is_empty():
		var choices := _city_choices(city)
		return choices[post_index]["position"] if post_index >= 0 and post_index < choices.size() else Vector3.ZERO
	var posts: Array = _battlefield.get("posts", [])
	if post_index >= 0 and post_index < posts.size():
		return posts[post_index]["position"]
	if client != null and post_index >= posts.size():
		var own: Dictionary = client.get_presented()
		var mobiles := mobile_spawns(client, int(own.get("team", -1)))
		var m_idx := post_index - posts.size()
		if m_idx >= 0 and m_idx < mobiles.size():
			return mobiles[m_idx]["position"]
	return Vector3.ZERO


func update_posts(game: Dictionary, own_team: int, elapsed: float) -> void:
	if game.is_empty():
		return
	_flag_view.update(game, own_team, elapsed, _drawn_model)
	# A post's name the same size on screen through a scope as without one
	# (a fixed-size label isn't made smaller as the view narrows: bug report 184).
	var zoom := TeamTags.zoom_of(_world_root.get_viewport().get_camera_3d()
			if _world_root != null and _world_root.is_inside_tree() else null)
	for i in mini(_posts.size(), (game["posts"] as Array).size()):
		var state: Dictionary = game["posts"][i]
		if _posts[i].has("hologram"):
			_update_hologram(_posts[i]["hologram"], state, own_team, elapsed)
			continue
		var color := _post_color(int(state["owner"]), own_team)
		var material: StandardMaterial3D = _posts[i]["material"]
		material.albedo_color = Color(color, 0.75)
		var label: Label3D = _posts[i]["label"]
		if label == null:
			continue
		var text: String = _post_label(i)
		if bool(state["contested"]):
			text += " (contested)"
		elif float(state["charge"]) < 1.0 and int(state["holder"]) >= 0:
			text += " %d%%" % roundi(float(state["charge"]) * 100)
		label.text = text
		label.modulate = color
		label.pixel_size = POST_LABEL_PIXEL_SIZE / zoom


func update_hud(client: Object, weapons: Array, remotes_count: int, max_health: float,
		show_stats: bool, delta: float, pause_visible: bool, terminal_open: bool,
		hub_ui: Node, generation: int, bot_mode: String, camera: Camera3D,
		yaw: float, capture_mouse_cb: Callable, who_cb: Callable) -> void:
	if _bf2_hud != null:
		# The Galaxies UI skin's HUD in the open world only (queued battles
		# keep Battlefront's: docs/GALAXIES_UI_SKIN.md).
		_bf2_hud.skin = Bf2Art.ui_skin if _battlefield.is_empty() else null
	var stats: Dictionary = client.get_stats()
	var lines := PackedStringArray()
	lines.append("%s | character %d | %d other player(s) | rtt %.0f ms | corrections %d (max %.2f m)" % [
			client.get_status(), client.get_character_id(), remotes_count, stats.get("rtt_ms", 0.0),
			stats.get("corrections", 0), stats.get("max_correction", 0.0)])
	if client.is_spawned():
		var own: Dictionary = client.get_presented()
		var slot: int = own["weapon"]
		var weapon: Dictionary = weapons[slot] if slot < weapons.size() else {}
		var ammo := ""
		if int(weapon.get("rounds_per_clip", 0)) > 0:
			var carried := "" if int(own["reserve"]) < 0 else " (+%d)" % own["reserve"]
			ammo = "%d / %d%s%s" % [own["rounds"], weapon["rounds_per_clip"], carried, "  reloading" if own["reloading"] else ""]
		else:
			ammo = "heat %d%%%s" % [roundi(float(own["heat"]) * 100), "  OVERHEATED" if own["overheated"] else ""]
		var secondary: Dictionary = client.get_secondary()
		var grenades := "" if secondary.is_empty() else " | %s x%d" % [secondary["name"], own["grenades"]]
		lines.append("health %d / %d | %s: %s%s | energy %d" % [roundi(own["health"]), roundi(max_health),
				weapon.get("name", "?"), ammo, grenades, roundi(own["energy"])])
	if _bf2_hud != null:
		lines.resize(1 if show_stats else 0)
		_update_bf2_hud(client, weapons, max_health, delta, camera, yaw)
		_update_screens(client, pause_visible, terminal_open, bot_mode, capture_mouse_cb, who_cb)
	_hud.text = "\n".join(lines)
	_update_match_hud(client, delta, hub_ui, generation, who_cb)
	_hit_flash = maxf(0.0, _hit_flash - delta)
	_shield_flash = maxf(0.0, _shield_flash - delta)
	_shield_notice = maxf(0.0, _shield_notice - delta)
	_shot_time = maxf(0.0, _shot_time - delta)
	_crosshair.visible = _bf2_hud == null
	_feed.visible = _bf2_hud == null
	_crosshair.text = "x" if _hit_flash > 0 else "+"
	_crosshair.modulate = Color(1, 0.3, 0.3) if _hit_flash > 0 else Color.WHITE
	_feed.text = "\n".join(_feed_lines)


func update_match_audio(game: Dictionary, own: Dictionary) -> void:
	if _audio == null:
		return
	if game.is_empty():
		if _prev_phase != "":
			_stop_music()
			_prev_phase = ""
		return
	var posts: Array = game.get("posts", [])
	_prev_post_owners.resize(posts.size())
	for i in posts.size():
		_prev_post_owners[i] = int(posts[i]["owner"])
	var own_team := int(own.get("team", -1))
	var side := _side_code(own_team)
	if side == "":
		return
	var planet := _map_code()
	var phase := str(game.get("phase", ""))
	var tickets: Array = game.get("tickets", [0.0, 0.0])
	if phase != _prev_phase:
		if phase == "warmup" or phase == "live":
			_start_tickets = [maxf(1.0, float(tickets[0])), maxf(1.0, float(tickets[1]))]
			_vo_enemy_low = false
			_vo_us_low = false
		elif phase == "ended":
			var winner := int(game.get("winner", -1))
			if winner == own_team:
				_audio.queue_vo(side + "_off_victory_im", true)
				_play_music_cue(side, planet, "victory", false)
			elif winner >= 0:
				_audio.queue_vo(side + "_off_defeat_im", true)
				_play_music_cue(side, planet, "defeat", false)
	_prev_phase = phase
	if phase == "warmup":
		_play_music_cue(side, planet, "start", true)
	elif phase == "live":
		var enemy := 1 - own_team
		var own_ratio := float(tickets[own_team]) / maxf(1.0, float(_start_tickets[own_team]))
		var enemy_ratio := float(tickets[enemy]) / maxf(1.0, float(_start_tickets[enemy]))
		if not _vo_enemy_low and enemy_ratio <= 0.35:
			_vo_enemy_low = true
			_audio.queue_vo(side + "_off_com_report_enemy_losing")
		if not _vo_us_low and own_ratio <= 0.35:
			_vo_us_low = true
			_audio.queue_vo(side + "_off_com_report_us_overwhelmed")
		var min_ratio := minf(own_ratio, enemy_ratio)
		var cue := "start" if min_ratio > 0.70 else ("middle" if min_ratio > 0.35 else "end")
		if int(game.get("dominant", -1)) >= 0:
			cue = "end"
		_play_music_cue(side, planet, cue, true)


func handle_capture_event(event: Dictionary, own_team: int) -> void:
	if _battlefield.is_empty():
		return
	var post_idx := int(event["victim"])
	var att_team := int(event["attacker"])
	if _audio != null and own_team >= 0:
		var oside := _side_code(own_team)
		if event["kind"] == "captured":
			if att_team == own_team:
				_audio.play_2d("com_blg_commandpost_capture")
				if oside != "":
					_audio.queue_vo(oside + "_off_com_report_captured_commandpost")
			else:
				_audio.play_2d("com_blg_commandpost_lost")
		elif event["kind"] == "neutralized":
			var prev_owner := _prev_post_owners[post_idx] if post_idx < _prev_post_owners.size() else -1
			if prev_owner == own_team:
				_audio.play_2d("com_blg_commandpost_lost")
				if oside != "":
					_audio.queue_vo(oside + "_off_com_report_lost_commandpost")
	add_feed_line("%s %s %s" % [_team_name(att_team), event["kind"], _post_label(post_idx)])


# Stage 11: a flag taken, dropped, returned or captured (attacker: the
# soldier, victim: the flag, damage: the soldier's team).
func handle_flag_event(event: Dictionary, own_team: int, who: Callable) -> void:
	var team := int(event["damage"])
	var soldier := int(event["attacker"])
	var by := str(who.call(soldier)) if soldier != 0 else _team_name(team)
	var ours := team == own_team
	match str(event["kind"]):
		"flag_taken":
			add_feed_line("%s took the flag" % by)
			if _audio != null:
				_audio.play_2d("com_blg_commandpost_capture" if ours else "com_blg_commandpost_lost")
		"flag_dropped":
			add_feed_line("%s dropped the flag" % by)
		"flag_returned":
			add_feed_line("The flag went home" if soldier == 0 else "%s returned their flag" % by)
		"flag_captured":
			add_feed_line("%s captured the flag!" % by)
			if _audio != null:
				_audio.play_2d("com_blg_commandpost_capture" if ours else "com_blg_commandpost_lost")


func push_hud_message(event: Dictionary, client: Object) -> void:
	if _bf2_hud == null or _feed_lines.is_empty() or not (event["kind"] in ["kill", "captured", "neutralized",
			"flag_taken", "flag_dropped", "flag_returned", "flag_captured"]):
		return
	_bf2_hud.messages.append({"text": _feed_lines[-1], "age": 0.0, "color": _message_color(event, client)})
	if _bf2_hud.messages.size() > 16:
		_bf2_hud.messages.remove_at(0)


func side_code(team: int) -> String:
	return _side_code(team)


# One frame of the tactical refill's countdown: the seconds shown last frame
# (left) run down by delta, kept to what the server's whole seconds allow.
# tactical_next is the wait rounded up as the server had it half a round
# trip and up to a snapshot ago, so the real wait is never above it and is
# about a second under it at most. A new wait (first seen, or the next
# charge's begun: its seconds went up from those followed) starts it again:
# from the middle of its second when first seen, from its top when it's
# just begun. Otherwise it only ever goes down: above the server's seconds
# it's brought down to them, and run ahead of them it holds at the second
# under theirs until theirs catch up. (Bug report 220: it was put back to
# the middle of the server's second whenever it strayed 0.75 s from it, so
# running ahead of the snapshots' late seconds it jumped back up a second,
# now and then, every second.)
static func tactical_countdown(left: float, followed: int, next: int, delta: float) -> float:
	if next <= 0:
		return 0.0
	if next > followed:
		return float(next) - (0.5 if followed <= 0 else 0.0)
	var ran := minf(maxf(0.0, left - delta), float(next))
	return maxf(ran, minf(left, float(next) - 1.0))


func _update_bf2_hud(client: Object, weapons: Array, max_health: float, delta: float,
		camera: Camera3D, yaw: float) -> void:
	for id: int in _fired.keys():
		_fired[id] = float(_fired[id]) + delta
	var b := _bf2_hud.bindings
	b.clear()
	_bf2_hud.capture = {}
	_bf2_hud.map_markers.clear()
	_bf2_hud.locked_target = {}
	_bf2_hud.map_player = {}
	if not client.is_spawned():
		_keep_target({})
		_forget_part_tag()
		_bf2_hud.queue_redraw()
		return
	var own: Dictionary = client.get_presented()
	var team := int(own["team"])
	var game: Dictionary = client.get_match()
	var alive := bool(own["alive"]) and str(own.get("life", "alive")) == "alive"
	_bf2_hud.perks = _perk_lines(client, delta) if alive else []
	if not alive:
		_note_reticle_death()
	_keep_target(own)
	if alive:
		b["player1.weaponsEnable"] = true
		b["player1.weapon1.reticule.position"] = true
		# Flying: the reticle where the guns really point (the nose, turned
		# toward the look within the guns' limits), not the screen's middle
		# the look leads it to while the ship turns.
		var aim_at := _flyer_aim_point(own, camera, client, delta)
		if aim_at != Vector2(-1, -1):
			b["player1.weapon1.reticule.position"] = aim_at
		_note_reticle(aim_at if aim_at != Vector2(-1, -1) else Vector2(0.5, 0.5), own, delta)
		b["player1.health"] = true
		b["player1.healthFraction"] = clampf(float(own["health"]) / maxf(1.0, max_health), 0.0, 1.0)
		if not driving.is_empty():
			# Driving: the vehicle's health.
			b["player1.healthFraction"] = clampf(float(driving["health"]) / maxf(1.0, float(driving["max_health"])),
					0.0, 1.0)
		b["player1.energyFraction"] = clampf(float(own["energy"]) / 100.0, 0.0, 1.0)
		# The Force pool, once the Force is open (docs/JEDI.md, J4).
		var max_force := float(own.get("max_force", 0.0))
		_bf2_hud.force_fraction = clampf(float(own.get("force", 0.0)) / max_force, 0.0, 1.0) \
				if max_force > 0.0 and driving.is_empty() else -1.0
		var max_shield := maxf(float(own.get("max_shield", 0.0)), float(client.get_max_shield()))
		_bf2_hud.shield_fraction = clampf(float(own.get("shield", 0.0)) / max_shield, 0.0, 1.0) \
				if max_shield > 0.0 and driving.is_empty() else -1.0
		# Flying a ship with a Shield part (docs/SHIPS.md): its shield, over its hull.
		if not driving.is_empty() and float(driving.get("max_shield", 0.0)) > 0.0:
			_bf2_hud.shield_fraction = clampf(float(driving.get("shield", 0.0)) / float(driving["max_shield"]), 0.0, 1.0)
		var next := int(client.get_player_status().get("tactical_next", 0))
		var jet_fuel := float(own.get("jet_fuel", -1.0))
		if jet_fuel >= 0.0 and driving.is_empty():
			# A jetpack in the tactical slot: its tank in the ring.
			_tactical_left = 0.0
			_tactical_next = 0
			_bf2_hud.tactical_recharge = clampf(jet_fuel, 0.0, 1.0)
			_bf2_hud.tactical_seconds = 0
		elif next > 0 and client.get_match().is_empty() and driving.is_empty():
			_tactical_left = tactical_countdown(_tactical_left, _tactical_next, next, delta)
			_tactical_next = next
			_bf2_hud.tactical_recharge = clampf(1.0 - _tactical_left / TACTICAL_RECHARGE_SECONDS, 0.0, 1.0)
			_bf2_hud.tactical_seconds = ceili(_tactical_left)
		else:
			_tactical_left = 0.0
			_tactical_next = 0
			_bf2_hud.tactical_recharge = -1.0
		var candidates := _aim_candidates(client, team, camera)
		var target := _aimed_at(client, camera, candidates, _gun_from, _gun_dir)
		_aimed = target
		if target.is_empty() and _shot_time > 0.0:
			for c: Dictionary in candidates:
				if str(c["key"]) == _shot_target:
					target = c
					break
		# A starfighter's aim assist (wherever it flies): the craft the guns
		# hold is what the reticle is on (red over it, as Battlefront's, and
		# its readout).
		var assist_key := "v%d" % int(client.get_player_status().get("assist_target", 0))
		if assist_key != "v0":
			for c: Dictionary in candidates:
				if str(c["key"]) == assist_key:
					target = c
					break
		_update_part_tag(target)
		var tint := Color8(220, 220, 220)
		if not target.is_empty():
			tint = FRIEND_COLOR if bool(target["friend"]) else (ENEMY_COLOR if bool(target["hostile"]) else tint)
			# Battlefront's target readout: the name under the reticle, and the
			# health of what you fight (aimed at, or hit in the last few seconds).
			if str(target["name"]) != "":
				b["player1.weapon1.target.className"] = str(target["name"])
				# Its combat level after it, colored against yours (as quests' are).
				var level := int(target.get("level", 0))
				if level > 0:
					var mine := int(client.get_player_status().get("combat_level", 1))
					# (A miniboss's, admin report 387: marked Elite.)
					var elite := "  Elite" if bool(target.get("elite", false)) else ""
					b["player1.weapon1.target.className.suffix"] = "  [Lv %d]%s" % [level, elite]
					b["player1.weapon1.target.className.suffixColor"] = QuestScreen.level_color(level, mine)
			if (bool(target["hostile"]) or bool(target.get("part", false)) or bool(target.get("vitals", false))) \
					and float(target["max_health"]) > 0.0:
				b["player1.weapon1.target.healthFraction"] = maxf(0.001,
						clampf(float(target["health"]) / float(target["max_health"]), 0.0, 1.0))
		b["player1.weapon1.target.teamColor"] = tint
		b["player1.weapon1.target.teamColorBright"] = tint.lightened(0.3)
		if _hit_flash > 0:
			b["player1.weapon1.target.hit"] = true
			b["player1.weapon1.target.hitColor"] = Color8(223, 60, 60)
		elif _shield_flash > 0:
			b["player1.weapon1.target.hit"] = true
			b["player1.weapon1.target.hitColor"] = Color8(80, 170, 255)
		var slot: int = own["weapon"]
		var weapon: Dictionary = weapons[slot] if slot < weapons.size() else {}
		if not weapon.is_empty():
			b["player1.weapon1.name"] = _display_name(str(weapon["name"]))
			b["player1.weapon1.change"] = true
			# Its own model, where it has one (Battlefront's weapons' HUD meshes otherwise).
			b["player1.weapon1.mesh"] = str(weapon.get("held_model", "")) if str(weapon.get("held_model", "")) != "" \
					else str(weapon["name"])
			# Its count, or the infinity icon (ammo_readout: unlimited, or more
			# than 9,999 in the Std Ammo slot's stack, bug report 189).
			var readout := ammo_readout(weapon, int(own["rounds"]), int(own.get("reserve", -1)))
			if int(weapon.get("rounds_per_clip", 0)) > 0:
				b["player1.weapon1.totalClipFraction"] = clip_fraction(weapon, int(own["rounds"]))
			elif not driving.is_empty():
				var own_slots: Array = own.get("slots", [])
				var held: Dictionary = own_slots[slot] if slot < own_slots.size() else {}
				b["player1.weapon1.heat"] = refire_or_heat(weapon, float(own["heat"]), float(held.get("cooldown", 0.0)))
			elif str(weapon.get("projectile", "")) != "melee":
				b["player1.weapon1.heat"] = clampf(float(own["heat"]), 0.0, 1.0)
			if driving.is_empty():
				b["player1.weapon1.refire"] = refire_dots(weapon, float(own.get("reload", 0.0)),
						float((own.get("slots", [{}]) as Array)[slot].get("cooldown", 0.0)) if slot < (own.get("slots", []) as Array).size() else 0.0)
			if str(readout) == "":
				b["player1.weapon1.ammoInfinite"] = true  # (a blade's: no "MELEE" over it, the icon says it)
			else:
				b["player1.weapon1.totalAmmoBullets"] = readout
		# Driving something with two weapons (a starfighter's cannons and
		# torpedoes): both always on the HUD, each its own panel, not one
		# swapping into the other while the secondary's button is held.
		var slots: Array = own.get("slots", [])
		if not driving.is_empty() and weapons.size() >= 2 and not (weapons[1] as Dictionary).is_empty() \
				and slots.size() >= 2:
			_vehicle_weapon_bindings(b, "player1.weapon1", weapons[0], slots[0])
			_vehicle_weapon_bindings(b, "player1.weapon2", weapons[1], slots[1])
		_targeting_bindings(b, client, camera, own, delta)
		var secondary: Dictionary = client.get_secondary() if driving.is_empty() else {}
		if not secondary.is_empty():
			b["player1.weapon2.name"] = _display_name(str(secondary["name"]))
			b["player1.weapon2.change"] = true
			b["player1.weapon2.mesh"] = str(secondary.get("held_model", "")) if str(secondary.get("held_model", "")) != "" \
					else str(secondary["name"])
			b["player1.weapon2.totalAmmoBullets"] = str(own["grenades"])
		var position: Vector3 = own["position"]
		_bf2_hud.map_player = {"position": Vector2(position.x, position.z), "yaw": yaw}
	else:
		_bf2_hud.shield_fraction = -1.0
		_bf2_hud.force_fraction = -1.0
		_forget_part_tag()
	if not game.is_empty() and team >= 0:
		var score_limit := int(game.get("score_limit", 0))
		var scores: Array = game.get("scores", [0, 0])
		for side in 2:
			var slot := "player1.team%d" % (1 if side == team else 2)
			b[slot + ".texture"] = _team_icon(side)
			b[slot + ".reinforcements"] = int(scores[side]) if score_limit > 0 else ceili(game["tickets"][side])
		var dominant := int(game.get("dominant", -1))
		if game["phase"] == "live" and dominant >= 0:
			b["victorytimer" if dominant == team else "defeattimer"] = ceili(game["victory_left"])
	if alive and not game.is_empty():
		_update_capture_ring(own, team, game)
	_update_minimap(client, team, game)
	_bf2_hud.apply_tables()
	_bf2_hud.queue_redraw()


func _update_screens(client: Object, pause_visible: bool, terminal_open: bool, bot_mode: String,
		capture_mouse_cb: Callable, who_cb: Callable) -> void:
	var game: Dictionary = client.get_match() if client.is_spawned() else {}
	var own: Dictionary = client.get_presented() if client.is_spawned() else {}
	var team := int(own.get("team", -1))
	var choosing: bool = is_choosing_spawn(client) and not game.is_empty() and game["phase"] != "ended"
	var city := city_spawn(client) if is_choosing_spawn(client) else {}
	choosing = choosing or not city.is_empty()
	if choosing and not _was_choosing and not city.is_empty():
		spawn_loadout = int(own.get("loadout", 0))  # (a city battle's: the loadout worn, to begin with)
		if next_spawn_loadout >= 0:  # (or the one asked for while up: bug report 209)
			spawn_loadout = mini(next_spawn_loadout, spawn_loadout_count(client) - 1)
		next_spawn_loadout = -1
		spawn_requested_flag = false
	elif city.is_empty() and next_spawn_loadout >= 0 \
			and not (client.is_spawned() and bool(client.get_player_status().get("city_fighter", false))):
		next_spawn_loadout = -1  # (out of the battle: the open world's switch again)
	_spawn_screen.visible = choosing and not pause_visible
	if choosing and not _was_choosing and bot_mode == "":
		capture_mouse_cb.call(false)
	elif not choosing and _was_choosing and bot_mode == "" and not pause_visible:
		capture_mouse_cb.call(true)
	_was_choosing = choosing
	if _spawn_screen.visible and not city.is_empty():
		_fill_city_spawn_screen(client, city)
	elif _spawn_screen.visible:
		var custom_lo: Array = client.get_custom_loadouts()
		var raw_loadouts: Array = custom_lo if not custom_lo.is_empty() else _battlefield["teams"][team]["loadouts"]
		var loadouts: Array = []
		var shown := _shown_loadout_names(custom_lo)
		for entry: Dictionary in raw_loadouts:
			var weapons: Array = []
			for weapon: String in entry["weapons"] + ([entry["secondary"]] if entry["secondary"] != "" else []):
				weapons.append(_display_name(weapon))
			loadouts.append({"name": str(shown[loadouts.size()]) if not custom_lo.is_empty() else _unit_name(str(entry["name"])),
					"weapons": weapons, "max_health": entry["max_health"],
					"look": _loadout_look(loadouts.size(), str(entry["name"])) if not custom_lo.is_empty() else {}})
		var posts: Array = []
		var owned := owned_posts(game, team, client)
		var map_posts: Array = game["posts"]
		for i in map_posts.size():
			var at: Vector3 = _battlefield["posts"][i]["position"]
			posts.append({"name": _post_label(i), "position": Vector2(at.x, at.z),
					"color": _post_color(int(map_posts[i]["owner"]), team), "ours": owned.has(i),
					"aboard": bool(_battlefield["posts"][i].get("aboard", false))})
		var mobiles := mobile_spawns(client, team)
		for m in mobiles.size():
			var mat: Vector3 = mobiles[m]["position"]
			posts.append({"name": mobiles[m]["label"], "position": Vector2(mat.x, mat.z),
					"color": FRIEND_COLOR, "ours": true, "mobile": true})
		_spawn_screen.title = str(_battlefield["name"])
		_spawn_screen.side = {"name": _team_name(team), "icon": _team_icon(team), "color": FRIEND_COLOR}
		_spawn_screen.loadouts = loadouts
		_spawn_screen.loadout = spawn_loadout
		_spawn_screen.posts = posts
		_spawn_screen.markers = _flag_view.map_markers(game, team, _battlefield,
				func(id: int) -> int: return _soldier_team(client, id))
		_spawn_screen.post = spawn_post
		_spawn_screen.minimap = _bf2_hud.minimap
		_spawn_screen.waiting = spawn_requested_flag
		var score_limit := int(game.get("score_limit", 0))
		_spawn_screen.notice = "No reinforcements left" \
				if game["phase"] == "live" and score_limit <= 0 and ceili(game["tickets"][team]) <= 0 else ""
		_spawn_screen.queue_redraw()
	var ended: bool = not game.is_empty() and game["phase"] == "ended"
	# The results at a match's end: the pointer free over them (to scroll a
	# side's soldiers, drag its bar), and the mouse held again after unless
	# the spawn screen took over.
	var results := ended and team >= 0
	if results and not _was_results and bot_mode == "":
		capture_mouse_cb.call(false)
	elif not results and _was_results and bot_mode == "" and not pause_visible and not choosing:
		capture_mouse_cb.call(true)
	_was_results = results
	_score_screen.visible = not game.is_empty() and team >= 0 and not pause_visible \
			and (ended or (Input.is_action_pressed("scores") and bot_mode == ""))
	# Clicks of its own only at the end (its bars); held Tab mid-match, the game's.
	_score_screen.mouse_filter = Control.MOUSE_FILTER_STOP if results else Control.MOUSE_FILTER_IGNORE
	_bf2_hud.visible = not (pause_visible or _spawn_screen.visible or _score_screen.visible or terminal_open)
	if _score_screen.visible:
		var everyone: Array = client.get_remotes()
		var me := own.duplicate()
		me["id"] = client.get_entity_id()
		everyone.append(me)
		var score_limit := int(game.get("score_limit", 0))
		var scores: Array = game.get("scores", [0, 0])
		var sides: Array = []
		for side in 2:
			var players: Array = []
			for p: Dictionary in everyone:
				if int(p["team"]) == side:
					var pname: String = who_cb.call(p["id"])
					players.append({"name": pname.capitalize() if int(p["id"]) == client.get_entity_id() else pname,
							"kills": p["kills"], "deaths": p["deaths"], "captures": p["captures"],
							"you": int(p["id"]) == client.get_entity_id()})
			sides.append({"name": _team_name(side), "icon": _team_icon(side),
					"color": FRIEND_COLOR if side == team else ENEMY_COLOR, "tickets": game["tickets"][side],
					"score": int(scores[side]), "score_limit": score_limit, "players": players})
		_score_screen.sides = sides
		_score_screen.own_team = team
		_score_screen.ended = ended
		_score_screen.winner = int(game.get("winner", -1))
		_score_screen.next_in = float(game.get("time_left", 0.0))
		_score_screen.leave_hint = return_hint
		_score_screen.queue_redraw()


# The character's loadouts' names on the spawn carousel, {index: name} (admin
# report 292: no slot numbers; LoadoutNames): what the player typed, else the
# primary weapon's ("Empty Loadout" with none). A battle's client has no
# inventory, so the weapon is the first of the loadout's own (not fists).
func _shown_loadout_names(custom_lo: Array) -> Dictionary:
	var entries: Array = []
	for i in custom_lo.size():
		var entry: Dictionary = custom_lo[i]
		var weapon := ""
		for raw: String in entry["weapons"]:
			if raw != "swg_unarmed":
				weapon = _display_name(raw)
				break
		entries.append({"slot_index": i, "name": str(entry["name"]), "weapon": weapon})
	return LoadoutNames.names(entries)


# A city battle's spawn screen (bug report 48): queued battles' own, with
# the battle's posts (those your side holds yours to pick), your side's
# staging point and its ship's hangar, and your character's loadouts.
func _fill_city_spawn_screen(client: Object, city: Dictionary) -> void:
	var side: int = city["side"]
	var loadouts: Array = []
	var custom_lo: Array = client.get_custom_loadouts()
	var shown := _shown_loadout_names(custom_lo)
	for entry: Dictionary in custom_lo:
		var weapons: Array = []
		for weapon: String in entry["weapons"] + ([entry["secondary"]] if entry["secondary"] != "" else []):
			weapons.append(_display_name(weapon))
		loadouts.append({"name": str(shown[loadouts.size()]), "weapons": weapons, "max_health": entry["max_health"],
				"look": _loadout_look(loadouts.size(), str(entry["name"]))})
	var posts: Array = []
	var battle: Dictionary = city["battle"]
	var center: Vector3 = battle.get("center", Vector3.ZERO)
	var staging: Array = battle.get("staging", [])
	for choice: Dictionary in _city_choices(city):
		var at: Vector3 = choice["position"]
		if bool(choice.get("aboard", false)) and side < staging.size():
			# The hangar, high off over its side's staging point: drawn just past it.
			at = center + ((staging[side] as Vector3) - center) * 1.2
		posts.append({"name": choice["name"], "position": Vector2(at.x, at.z),
				# (A city battle's posts in their holders' colors, the score banner's.)
				"color": CityBattleHud.side_color(int(choice["owner"]), side), "ours": bool(choice["held"]),
				"aboard": bool(choice.get("aboard", false))})
	_spawn_screen.title = str(battle.get("town", ""))
	_spawn_screen.side = {"name": CityBattleHud.side_name(side),
			"icon": ["all_icon", "imp_icon", "rep_icon", "cis_icon"][side], "color": CityBattleHud.side_color(side, side)}
	_spawn_screen.loadouts = loadouts
	_spawn_screen.loadout = spawn_loadout
	_spawn_screen.posts = posts
	_spawn_screen.post = spawn_post
	_spawn_screen.minimap = {}  # (no battle map: the posts on the panel)
	_spawn_screen.waiting = spawn_requested_flag
	_spawn_screen.notice = ""
	_spawn_screen.queue_redraw()


# Battlefront's capture display (bug report 42: ui/capture_display.gd, its
# CaptureDisplay), standing in a post's region on foot (riders don't capture).
func _update_capture_ring(own: Dictionary, team: int, game: Dictionary) -> void:
	if game["phase"] == "ended" or int(own.get("vehicle", -1)) >= 0:
		return
	var at: Vector3 = own["position"]
	for i in (game["posts"] as Array).size():
		var post: Dictionary = _battlefield["posts"][i]
		var center: Vector3 = post["position"]
		var radius := float(post["radius"])
		if Vector2(at.x - center.x, at.z - center.z).length_squared() > radius * radius:
			continue
		var state: Dictionary = game["posts"][i]
		var holder := int(state["holder"])
		# Contested: the other side in it (ours, if another holds the charge).
		var other := team if holder != team else 1 - team
		var color_of := func(side: int) -> Color:
			return CaptureDisplay.NEUTRAL if side < 0 else (CaptureDisplay.FRIEND if side == team else CaptureDisplay.ENEMY)
		_bf2_hud.capture = CaptureDisplay.state(int(state["owner"]), holder, float(state["charge"]),
				bool(state["contested"]), team, other, color_of, Time.get_ticks_msec() / 1000.0)
		return


# A hub's radar: the planet's terrain (its bake's ground preview, north up)
# under the quests' places, their givers and the mission terminals.
func _update_hub_minimap(client: Object) -> void:
	var bake := str(_map_meta.get("bake", ""))
	if bake == "" or _bf2_hud.map_player.is_empty():
		return
	# Inside a building (the session's FloorPlan.view): its floor's plan, closer
	# in, and no footprints over it.
	_bf2_hud.map_plan = floor_plan
	_bf2_hud.map_structures = _no_structures if not floor_plan.is_empty() \
			else _structures_near(_bf2_hud.map_player["position"])
	# Players' cities, ringed (after H9).
	_bf2_hud.map_cities = ClientLists.of(client, &"get_cities") if client != null and client.has_method("get_cities") else []
	var file := bake + "_ground_preview.png"
	if _bf2_hud.minimap.get("file", "") != file:
		var path := ProjectSettings.globalize_path(file if file.begins_with("res://") else "res://" + file)
		var image := Image.load_from_file(path) if FileAccess.file_exists(path) else null
		if image == null:
			return
		var origin_x := float(_map_meta.get("origin_x", 0))
		var origin_z := float(_map_meta.get("origin_z", 0))
		var extent := (float(_map_meta.get("samples", 1)) - 1) * float(_map_meta.get("spacing", 1))
		# The bake's columns run along Galaxies' +x (origin_x is in Galaxies'
		# x) and the game's x is its negative, so the picture's left edge
		# (west) is the game's largest x: left_x > right_x (bug report 45: it
		# was taken as game x and drew the ground mirrored).
		_bf2_hud.minimap = {"file": file, "texture": ImageTexture.create_from_image(image), "left_x": -origin_x,
				"top_z": origin_z + extent, "right_x": -(origin_x + extent), "bottom_z": origin_z}
	_bf2_hud.map_range = INDOOR_MAP_RANGE if not floor_plan.is_empty() else HUB_MAP_RANGE
	_bf2_hud.bindings["player1.map.enable"] = true
	_bf2_hud.map_markers.append_array(hub_markers)
	# A city battle's posts (docs/CITY_BATTLES.md), in their owners' colors.
	var city: Dictionary = ClientLists.dict(client, &"get_city_battle") if client != null and client.has_method("get_city_battle") else {}
	for p: Dictionary in city.get("posts", []):
		var at: Vector3 = p["position"]
		_bf2_hud.map_markers.append({"position": Vector2(at.x, at.z), "kind": "post",
				"color": CityBattleHud.side_color(int(p.get("owner", -1)), int(client.get_player_status().get("pvp_side", -1)))})


# The world's structures' outlines (SwgCity's footprints) for the radar,
# filed by STRUCTURE_CELL so only those near are looked at.
func set_structures(outlines: Array) -> void:
	_structure_cells.clear()
	_structures_cell = Vector2i(1 << 30, 0)
	for outline: PackedVector2Array in outlines:
		var center := Vector2.ZERO
		for p in outline:
			center += p / outline.size()
		var cell := Vector2i(floori(center.x / STRUCTURE_CELL), floori(center.y / STRUCTURE_CELL))
		if not _structure_cells.has(cell):
			_structure_cells[cell] = []
		(_structure_cells[cell] as Array).append(outline)


func _structures_near(at: Vector2) -> Array:
	var cell := Vector2i(floori(at.x / STRUCTURE_CELL), floori(at.y / STRUCTURE_CELL))
	if cell != _structures_cell:
		_structures_cell = cell
		_structures_shown = []
		var reach := ceili(HUB_MAP_RANGE * 1.5 / STRUCTURE_CELL)
		for dx in range(-reach, reach + 1):
			for dz in range(-reach, reach + 1):
				_structures_shown.append_array(_structure_cells.get(cell + Vector2i(dx, dz), []))
	return _structures_shown


func _update_minimap(client: Object, team: int, game: Dictionary) -> void:
	if _battlefield.is_empty():
		_update_hub_minimap(client)
		return
	_bf2_hud.map_structures = []
	_bf2_hud.map_cities = []
	_bf2_hud.map_plan = {}
	_bf2_hud.map_range = Bf2Hud.MAP_RANGE
	var file := str(_map_meta.get("minimap", ""))
	if _bf2_hud.minimap.get("file", "") != file and file != "":
		var image := Image.load_from_file(ProjectSettings.globalize_path("res://" + str(_map_meta["dir"]).path_join(file)))
		var edges: Array = _battlefield.get("minimap", [0, 0, 0, 0])
		if image == null:
			return
		if edges.is_empty() or (float(edges[0]) == 0 and float(edges[2]) == 0):
			edges = [_battlefield["min_x"], _battlefield["min_z"], _battlefield["max_x"], _battlefield["max_z"]]
		_bf2_hud.minimap = {"file": file, "texture": ImageTexture.create_from_image(image), "left_x": edges[0],
				"top_z": edges[1], "right_x": edges[2], "bottom_z": edges[3]}
	if _bf2_hud.map_player.is_empty():
		return
	_bf2_hud.bindings["player1.map.enable"] = true
	if not game.is_empty():
		for i in (game["posts"] as Array).size():
			var post: Dictionary = _battlefield["posts"][i]
			var at: Vector3 = post["position"]
			_bf2_hud.map_markers.append({"position": Vector2(at.x, at.z), "kind": "post",
					"color": _post_color(int(game["posts"][i]["owner"]), team)})
		# A flag mode's flags, and where yours scores while your side carries one.
		_bf2_hud.map_markers.append_array(_flag_view.map_markers(game, team, _battlefield,
				func(id: int) -> int: return _soldier_team(client, id)))
		var dest_health: PackedFloat32Array = game.get("destructibles", PackedFloat32Array())
		for sys: Dictionary in _battlefield.get("space_systems", []):
			var d_idx := int(sys.get("destructible", -1))
			if d_idx < 0 or d_idx >= dest_health.size() or dest_health[d_idx] <= 0.0:
				continue
			var pos: Vector3 = sys["position"]
			var steam := int(sys.get("owner_team", -1))
			_bf2_hud.map_markers.append({"position": Vector2(pos.x, pos.z), "kind": "waypoint",
					"color": FRIEND_COLOR if steam == team else ENEMY_COLOR})
	for m: Dictionary in mobile_spawns(client, team):
		var mat: Vector3 = m["position"]
		_bf2_hud.map_markers.append({"position": Vector2(mat.x, mat.z), "kind": "waypoint",
				"color": FRIEND_COLOR})
	for droid: Node3D in get_tree().get_nodes_in_group(Bf2Map.POWERUPS):
		if not droid.visible:
			continue
		var at := droid.global_position
		_bf2_hud.map_markers.append({"position": Vector2(at.x, at.z), "kind": "droid", "color": Color.WHITE,
				"icon": str((droid.get_meta("powerup") as Dictionary).get("map_texture", ""))})
	for remote: Dictionary in ClientLists.of(client, &"get_remotes"):
		if not bool(remote["alive"]):
			continue
		var friend: bool = team >= 0 and client.is_allied(team, int(remote["team"]))
		if not friend and float(_fired.get(int(remote["id"]), 1e9)) > SEEN_FIRING:
			continue
		var at: Vector3 = remote["position"]
		_bf2_hud.map_markers.append({"position": Vector2(at.x, at.z), "kind": "soldier",
				"color": FRIEND_COLOR if friend else ENEMY_COLOR})


# Where a ray (from `origin`, unit `dir`) enters an axis-aligned box: its
# distance, 0 if it starts inside, -1 if it misses.
static func _ray_box(origin: Vector3, dir: Vector3, center: Vector3, half: Vector3) -> float:
	var t_near := -INF
	var t_far := INF
	for axis in 3:
		var o := origin[axis] - center[axis]
		var d := dir[axis]
		if absf(d) < 1e-6:
			if absf(o) > half[axis]:
				return -1.0
			continue
		var t1 := (-half[axis] - o) / d
		var t2 := (half[axis] - o) / d
		t_near = maxf(t_near, minf(t1, t2))
		t_far = minf(t_far, maxf(t1, t2))
	if t_near > t_far or t_far < 0.0:
		return -1.0
	return maxf(t_near, 0.0)


# Where a ray (from `origin`, unit `dir`) enters a drawn body (`box`, in
# `model`'s own space, turned and scaled as the model is drawn): its distance
# in the world, -1 if it misses or starts inside it.
static func _ray_body(origin: Vector3, dir: Vector3, model: Node3D, box: AABB) -> float:
	var to_local := model.global_transform.affine_inverse()
	# (The local ray isn't unit length, so its distances stay the world's.)
	var t := _ray_box(to_local * origin, to_local.basis * dir, box.get_center(), box.size * 0.5)
	return t if t > 0.0 else -1.0


# The entity the reticle's on (a character: player, NPC, creature), else 0.
func aimed_entity() -> int:
	var key := str(_aimed.get("key", ""))
	return int(key.substr(1)) if key.begins_with("e") else 0


# What the reticle can name: {key, name, at (where to aim), team, friend,
# hostile, health, max_health}. Soldiers and players always; in the world
# also its people (citizens, creatures, bandits), the practice targets, and
# the workbenches and terminals.
#
# Only those the reticle could be on (_can_aim: as _aimed_at will take them),
# and who we last hit, wherever they've got to: a planet's every person and
# place was listed here each frame, to be thrown out there.
func _aim_candidates(client: Object, team: int, camera: Camera3D) -> Array:
	var out: Array = []
	var in_world: bool = client.get_match().is_empty()
	var own_side := int(client.get_player_status().get("pvp_side", -1)) if in_world else -1
	var from := camera.global_position
	var forward := -camera.global_basis.z
	# A player's companion (bug reports 131, 132): an ally's, its health bar
	# blue; red only if its owner may fight us.
	var field: Dictionary = client.get_field() if in_world and client.has_method("get_field") else {}
	var companions: Dictionary = field.get("companions", {})
	var hostile_companions: PackedInt64Array = field.get("hostile_companions", PackedInt64Array())
	# The world's vehicles (bug report 126: aimed at one, its driver's health
	# showed, never the vehicle's): named and read as the vehicle, its driver
	# not. From a starfighter, only craft in the air (what its guns' assist
	# and lock may hold, as in a space battle: the owner, 2026-12-29).
	var on_foot := driving.is_empty()
	var vehicles: Array = ClientLists.of(client, &"get_vehicles") if in_world else []
	var drivers := {}
	for v: Dictionary in vehicles:
		if bool(v.get("alive", false)) and int(v.get("driver", 0)) != 0:
			drivers[int(v["driver"])] = true
	for remote: Dictionary in ClientLists.of(client, &"get_remotes"):
		if not bool(remote["alive"]) or drivers.has(int(remote["id"])):
			continue
		var person := int(remote.get("look", 0)) > 0
		if person and (not in_world or str(remote.get("name", "")) == ""):
			continue  # (a shop's keeper is named by their shop, below)
		var kind := int(remote.get("actor_kind", 0))
		# A soldier or player is named further off on foot (bug report 124).
		var reach := COMBATANT_RANGE if on_foot and kind == 0 and not person else TARGET_RANGE
		# Its drawn body, in the world (a creature's whole length, not a point by its legs).
		var drawn: Dictionary = remotes_ref.get(int(remote["id"]), {}) if in_world else {}
		var model: Node3D = drawn.get("model") if drawn.has("body") else null
		if model != null and not is_instance_valid(model):
			model = null
		if not _can_aim(from, forward, (remote["position"] as Vector3) + Vector3.UP * (0.7 if kind == 2 else 1.1), in_world,
						reach) \
				and not (_shot_time > 0.0 and _shot_target == "e%d" % int(remote["id"])) \
				and not (model != null and from.distance_to(remote["position"]) < reach + 10.0 \
						and _ray_body(from, forward, model, drawn["body"]) >= 0.0):
			continue
		var friend: bool = not person and team >= 0 and client.is_allied(team, int(remote["team"]))
		# The open world's players and bots are all of one team: flagged for
		# PvP, both (a city battle's, docs/CITY_BATTLES.md), the side says.
		var their_side := int(remote.get("pvp_side", -1))
		var foe := false
		if in_world and not person and own_side >= 0 and their_side >= 0:
			friend = their_side == own_side
			foe = not friend
		var hostile := kind >= 2 or foe or (not person and not friend)
		var companion := companions.has(int(remote["id"]))
		if companion:
			hostile = hostile_companions.has(int(remote["id"]))
			friend = not hostile
		# A creature's, bandit's or lair's combat level, shown by its name (the open world's).
		var level := int(remote.get("level", 0)) if in_world and kind in [2, 3, 5] else 0
		var entry := {"key": "e%d" % int(remote["id"]), "name": str(remote.get("name", "")), "level": level,
				"elite": bool(remote.get("elite", false)),
				"at": (remote["position"] as Vector3) + Vector3.UP * (0.7 if kind == 2 else 1.1),
				"team": int(remote["team"]), "friend": friend,
				"hostile": hostile, "peaceful": person and kind < 2, "vitals": companion,
				"health": float(remote.get("health", 0.0)), "max_health": float(remote.get("max_health", 0.0))}
		if reach != TARGET_RANGE:
			entry["range"] = reach
		if model != null:
			entry["body_model"] = model
			entry["body"] = drawn["body"]
		out.append(entry)
	if not vehicles.is_empty():
		_world_vehicle_candidates(client, vehicles, own_side, from, forward, out)
	if not in_world:
		var classes: Array = _battlefield.get("vehicles", [])
		var own_id := int(client.get_entity_id())
		for v: Dictionary in ClientLists.of(client, &"get_vehicles"):
			if not bool(v.get("alive", false)) or int(v.get("driver", 0)) == own_id:
				continue
			var vteam := int(v.get("team", -1))
			if vteam < 0:
				continue
			var cls_idx := int(v.get("vehicle", -1))
			var vlabel := "Vehicle"
			if cls_idx >= 0 and cls_idx < classes.size():
				vlabel = str((classes[cls_idx] as Dictionary).get("label", vlabel))
			var friend: bool = team >= 0 and client.is_allied(team, vteam)
			out.append({"key": "v%d" % int(v["id"]), "name": vlabel, "at": v["position"], "team": vteam,
					"friend": friend, "hostile": not friend, "peaceful": false,
					"health": float(v.get("health", 0.0)), "max_health": float(v.get("max_health", 0.0)),
					"range": 1000.0, "margin": 8.0})
		var game: Dictionary = client.get_match()
		var dest_health: PackedFloat32Array = game.get("destructibles", PackedFloat32Array())
		for sys: Dictionary in _battlefield.get("space_systems", []):
			var d_idx := int(sys.get("destructible", -1))
			if d_idx < 0 or d_idx >= dest_health.size() or dest_health[d_idx] <= 0.0:
				continue
			var steam := int(sys.get("owner_team", -1))
			var friend: bool = team >= 0 and steam >= 0 and client.is_allied(team, steam)
			# Behind its ship's shield: how much of that is left (every hit
			# on any of the ship's systems or its hull wears it down).
			var ctrl := int(sys.get("shield_controller", -1))
			var link := int(sys.get("shield_link", -1))
			var pools: PackedFloat32Array = game.get("shields", PackedFloat32Array())
			var left := pools[link] if link >= 0 and link < pools.size() else 0.0
			var shielded := ctrl >= 0 and ctrl < dest_health.size() and dest_health[ctrl] > 0.0 and left > 0.0
			var sname := str(sys.get("label", "System"))
			if float(sys.get("tickets", 0.0)) > 0.0:  # Orbital Assault: what it costs its side
				sname += "  (-%d reinforcements)" % roundi(float(sys["tickets"]))
			if shielded:
				sname += " [SHIELD %d%%]" % ceili(100.0 * left / maxf(1.0, float(sys.get("max_shield", 1.0))))
			out.append({"key": "s%d" % d_idx, "name": sname, "at": sys["position"], "team": steam,
					"friend": friend, "hostile": not friend, "peaceful": false,
					"health": float(dest_health[d_idx]), "max_health": float(sys.get("max_health", 0.0)),
					"range": 1400.0, "margin": 65.0, "box": sys.get("half_size", Vector3.ZERO),
					"part": true, "center": sys["position"], "half": sys.get("half_size", Vector3.ZERO),
					"shield": clampf(left / maxf(1.0, float(sys.get("max_shield", 1.0))), 0.0, 1.0) if shielded else -1.0})
		# The rest that can be destroyed (a barricade, a gate panel, a computer):
		# whose they are, the side that doesn't want them gone.
		for part: Dictionary in _battlefield.get("destructible_parts", []):
			var p_idx := int(part["destructible"])
			if p_idx < 0 or p_idx >= dest_health.size() or dest_health[p_idx] <= 0.0:
				continue
			var attackers: PackedInt32Array = part.get("attackers", PackedInt32Array())
			var pteam := 1 - attackers[0] if attackers.size() == 1 else -1
			var pfriend: bool = team >= 0 and pteam >= 0 and client.is_allied(team, pteam)
			out.append({"key": "d%d" % p_idx, "name": _part_name(str(part.get("name", ""))), "at": part["position"],
					"team": pteam, "friend": pfriend, "hostile": attackers.has(team), "peaceful": false,
					"health": float(dest_health[p_idx]), "max_health": float(part.get("max_health", 0.0)),
					"range": 400.0, "margin": 2.0, "box": part.get("half_size", Vector3.ZERO),
					"part": true, "center": part["position"], "half": part.get("half_size", Vector3.ZERO), "shield": -1.0})
	if in_world:
		_city_ship_candidates(client, own_side, out)
	if in_world and hub_ui_ref != null:
		for t: Dictionary in client.get_targets():
			if not bool(t["alive"]):
				continue
			var dps := float(hub_ui_ref.call("target_dps", int(t["id"])))
			out.append({"key": "t%d" % int(t["id"]),
					"name": str(t["name"]) + ("  -  %d DPS" % roundi(dps) if dps > 0.5 else ""),
					"at": (t["position"] as Vector3) + Vector3.UP * 1.0, "team": -1, "friend": false, "hostile": true,
					"health": float(t["health"]), "max_health": float(t["max_health"])})
		for place: Dictionary in _places_in_range(client, from):
			if _can_aim(from, forward, place["at"], true):
				out.append({"key": place["key"], "name": place["name"], "at": place["at"], "team": -1, "friend": false,
						"hostile": false, "health": 0.0, "max_health": 0.0})
	return out


# The world's vehicles (bug report 126), but ours: a city battle's tanks and
# speeders, a player's speeder. Named by their class (and who drives), their
# health the vehicle's, whose they are their driver's PvP side.
func _world_vehicle_candidates(client: Object, vehicles: Array, own_side: int, from: Vector3, forward: Vector3,
		out: Array) -> void:
	var own_id := int(client.get_entity_id())
	# Their classes' labels only (PerfSwitches.vehicle_labels: every class's
	# every field was built for them, each frame).
	var labels := PackedStringArray()
	if PerfSwitches.vehicle_labels and client.has_method("get_vehicle_labels"):
		labels = client.get_vehicle_labels()
	elif client.has_method("get_vehicle_classes"):
		for cls: Dictionary in client.get_vehicle_classes():
			labels.append(str(cls.get("label", "Vehicle")))
	var people := {}
	for remote: Dictionary in ClientLists.of(client, &"get_remotes"):
		people[int(remote["id"])] = remote
	var flying := str(driving.get("kind", "")) == "flyer"
	for v: Dictionary in vehicles:
		var driver := int(v.get("driver", 0))
		if not bool(v.get("alive", false)) or driver == own_id or (v.get("gunners", []) as Array).has(own_id):
			continue
		var at: Vector3 = v["position"]
		if flying:
			# (A craft in the air, near or far, as a space battle's ships.)
			if not airborne_craft(v):
				continue
		elif not _can_aim(from, forward, at, true, COMBATANT_RANGE if driving.is_empty() else TARGET_RANGE) \
				and not (_shot_time > 0.0 and _shot_target == "v%d" % int(v["id"])):
			continue
		var cls_idx := int(v.get("vehicle", -1))
		var label := "Vehicle"
		if cls_idx >= 0 and cls_idx < labels.size():
			label = labels[cls_idx]
		var who: Dictionary = people.get(driver, {})
		if str(who.get("name", "")) != "":
			label += "  (%s)" % str(who["name"])
		var side := int(who.get("pvp_side", -1))
		var friend := own_side >= 0 and side == own_side
		out.append({"key": "v%d" % int(v["id"]), "name": label, "at": at, "team": side,
				"friend": friend, "hostile": own_side >= 0 and side >= 0 and not friend, "peaceful": false,
				"health": float(v.get("health", 0.0)), "max_health": float(v.get("max_health", 0.0)),
				"range": 1000.0 if flying else COMBATANT_RANGE if driving.is_empty() else TARGET_RANGE,
				"margin": 8.0 if flying else 4.0})


# A vehicle (get_vehicles' dict) a starfighter's assist and lock may hold: a
# flyer in the air (core airborne_craft), not a landed one nor anything on
# the ground. (Its class known by vehicles_ref.)
func airborne_craft(v: Dictionary) -> bool:
	if bool(v.get("grounded", true)) or vehicles_ref == null:
		return false
	return str(vehicles_ref.call("class_of", int(v.get("vehicle", -1))).get("kind", "")) == "flyer"


# A city battle's capital ships' systems (bug report 79: their state was a
# match's only), as Orbital Assault's: aimed into one's bounds, Battlefront's
# readout names it (the shield over it, what it costs its side) with its
# health, and it wears its side's insignia in its color, filled with its
# health and ringed with the shield left (_update_part_tag).
func _city_ship_candidates(client: Object, own_side: int, out: Array) -> void:
	if not client.has_method("get_city_battle"):
		return
	var battle: Dictionary = ClientLists.dict(client, &"get_city_battle")
	var systems: Array = battle.get("systems", [])
	var health: PackedFloat32Array = battle.get("destructibles", PackedFloat32Array())
	for sys: Dictionary in systems:
		var d_idx := int(sys.get("destructible", -1))
		if d_idx < 0 or d_idx >= health.size() or health[d_idx] <= 0.0:
			continue
		var side := int(sys.get("side", -1))
		var friend := own_side >= 0 and side == own_side
		var shield := float(sys.get("shield", -1.0))
		var sname := str(sys.get("label", "System"))
		if float(sys.get("tickets", 0.0)) > 0.0:
			sname += "  (-%d reinforcements)" % roundi(float(sys["tickets"]))
		if shield > 0.0:
			sname += " [SHIELD %d%%]" % ceili(100.0 * shield)
		var half: Vector3 = sys.get("half_size", Vector3.ZERO)
		out.append({"key": "c%d" % d_idx, "name": sname, "at": sys["position"], "team": side,
				"friend": friend, "hostile": not friend, "peaceful": false,
				"health": float(health[d_idx]), "max_health": float(sys.get("max_health", 0.0)),
				"range": 1400.0, "margin": 65.0, "box": half,
				"part": true, "center": sys["position"], "half": half, "shield": shield,
				"insignia": CityBattleHud.insignia(side), "tint": CityBattleHud.side_color(side, own_side)})


# The world's places the reticle can name (shops, quartermasters, quest
# givers, workbenches, terminals: {key, name, at}): of a planet's hundreds,
# those within its range of `from` and PLACES_MOVE m more, picked again once
# the camera has moved that far or PLACES_SECONDS have gone by.
const PLACES_MOVE := 20.0
const PLACES_SECONDS := 1.0
var _places: Array = []
var _places_at := Vector3.INF
var _places_until := 0  # ms (Time.get_ticks_msec)


func _places_in_range(client: Object, from: Vector3) -> Array:
	var now := Time.get_ticks_msec()
	if now < _places_until and from.distance_squared_to(_places_at) <= PLACES_MOVE * PLACES_MOVE:
		return _places
	_places = []
	_places_at = from
	_places_until = now + int(PLACES_SECONDS * 1000.0)
	var reach := (TARGET_RANGE + PLACES_MOVE + 1.0) * (TARGET_RANGE + PLACES_MOVE + 1.0)
	for getter: StringName in [&"get_vendors", &"get_quartermasters", &"get_quest_npcs", &"get_workbenches",
			&"get_recruiters", &"get_mission_terminals"]:
		for place: Dictionary in ClientLists.of(client, getter):
			var at := (place["position"] as Vector3) + Vector3.UP * 1.0
			if at.distance_squared_to(from) > reach:
				continue
			if getter == &"get_quest_npcs" and not bool(place.get("giver", false)):
				continue  # (of the quests' people, their givers)
			if str(place.get("kind", "")) == "travel_offworld":
				continue  # another planet's starport (Stage 13)
			_places.append({"key": "p" + str(place["name"]) + str(place["position"]), "name": str(place["name"]), "at": at})
	return _places


# Whether _aimed_at could take something at `at` with no range or margin of
# its own (a person, a place): in TARGET_RANGE of the camera, and, in the
# world, not so far off the reticle that nothing lets it in (there the widest
# cone is a candidate's at half a meter, 1.2 radians, and one is taken within
# its own cone, 0.6 / its distance, of the best so far; in a match a
# vehicle's margin opens it all the way round).
func _can_aim(from: Vector3, forward: Vector3, at: Vector3, in_world: bool, reach := TARGET_RANGE) -> bool:
	var to := at - from
	var distance := to.length()
	if distance > reach or distance < 0.5:
		return false
	return not in_world or forward.angle_to(to) < 1.2 + 0.6 / distance


const PART_RAY_REACH := 1400.0  # m: the farthest a part is named from (a capital ship's system's)


# The candidate nearest the reticle, within its cone (wider up close), and
# not behind the map.
func _aimed_at(client: Object, camera: Camera3D, candidates: Array, ray_from := Vector3.INF,
		ray_dir := Vector3.ZERO) -> Dictionary:
	# Down the reticle's ray: the camera's middle, or a pilot's guns'
	# (_gun_from, _gun_dir), where their reticle is drawn.
	var from := camera.global_position
	var forward := -camera.global_basis.z
	if ray_from.is_finite() and ray_dir.length_squared() > 0.5:
		from = ray_from
		forward = ray_dir.normalized()
	var best := {}
	var best_angle := TARGET_CONE
	# A big target (a ship's system, a frigate: hundreds of meters across) is
	# aimed at when the reticle's ray goes into its bounds, the nearest such;
	# what's precisely under the reticle (a fighter in front of it) wins. A
	# part of a ship or a map (a system, a barricade) only where the ray meets
	# its own shape first, as the shot down it would (admin report 356: "the
	# lasers justs seem to pass through", a Sensors' box, three times its dish,
	# named while the bolts went through its empty corners or over it).
	var box_hit := {}
	var box_t := INF
	var struck := {}
	var struck_asked := false
	for c: Dictionary in candidates:
		var half: Vector3 = c.get("box", Vector3.ZERO)
		if half == Vector3.ZERO:
			continue
		var t := _ray_box(from, forward, c["at"], half.abs())
		if t >= 0.0 and t < box_t and t <= float(c.get("range", TARGET_RANGE)):
			var at := from + forward * maxf(t, 0.5)
			var key := str(c.get("key", ""))
			if bool(c.get("part", false)) and key.length() > 1 and client != null and client.has_method("raycast_part"):
				if not struck_asked:
					struck_asked = true
					struck = client.raycast_part(from, from + forward * PART_RAY_REACH)
					if not struck.is_empty():
						struck["at"] = from + forward * (float(struck["t"]) * PART_RAY_REACH)
				if struck.is_empty() or int(struck["part"]) != int(key.substr(1)):
					continue
				at = struck["at"]
				t = from.distance_to(at)
				if t > float(c.get("range", TARGET_RANGE)):
					continue
			box_t = t
			box_hit = c.duplicate()
			box_hit["at"] = at
			box_hit["margin"] = 6.0
	if not box_hit.is_empty():
		best = box_hit
		best_angle = TARGET_CONE * 0.5
	# A person or creature whose drawn body the reticle's ray goes into, the
	# nearest such, is aimed at wherever on it (an eopie by its head as by
	# its legs); only something nearer, under the reticle within its own
	# cone, wins over it.
	var body_t := INF
	var body_key := ""
	for c: Dictionary in candidates:
		var model: Node3D = c.get("body_model")
		if model == null or not is_instance_valid(model):
			continue
		var t := _ray_body(from, forward, model, c["body"])
		if t >= 0.0 and t < body_t and t <= float(c.get("range", TARGET_RANGE)) and (box_hit.is_empty() or t < box_t):
			body_t = t
			body_key = str(c["key"])
			best = c.duplicate()
			best["at"] = from + forward * maxf(t, 0.5)
			best_angle = 0.0
	for c: Dictionary in candidates:
		if c.has("box") and c["box"] != Vector3.ZERO:
			continue
		if body_key != "" and str(c["key"]) == body_key:
			continue
		var to: Vector3 = (c["at"] as Vector3) - from
		var distance := to.length()
		if distance >= body_t:
			continue  # behind the body the reticle's on
		var max_range := float(c.get("range", TARGET_RANGE))
		if distance > max_range or distance < 0.5:
			continue
		var angle := forward.angle_to(to)
		var pad := float(c.get("margin", 1.0))
		if angle < maxf(best_angle, 0.6 * pad / distance) and angle < best_angle + 0.6 * pad / distance:
			best = c
			best_angle = angle
	if not best.is_empty():
		# A wall between (more than a margin short of it: its own collision doesn't count).
		var along := float(client.raycast(from, best["at"]))
		var distance := from.distance_to(best["at"])
		var margin := float(best.get("margin", 1.0))
		if along >= 0.0 and along * distance < distance - margin:
			return {}
	return best


func _update_match_hud(client: Object, delta: float, hub_ui: Node, generation: int, who_cb: Callable) -> void:
	_center.text = ""
	if _center.has_theme_font_override("font"):
		# Battlefront's fonts are drawn for a 600-pixel-high screen.
		var font_size := roundi(float(_bf2_hud.art.line_height(CENTER_FONT)) * Bf2Art.unit(_center.get_viewport_rect().size.y))
		if _center.get_theme_font_size("font_size") != font_size:
			_center.add_theme_font_size_override("font_size", font_size)
	if _match_label.has_theme_font_override("normal_font"):
		var banner_size := roundi(float(_bf2_hud.art.line_height(BANNER_FONT)) * Bf2Art.unit(_match_label.get_viewport_rect().size.y))
		if _match_label.get_theme_font_size("normal_font_size") != banner_size:
			_match_label.add_theme_font_size_override("normal_font_size", banner_size)
	var game: Dictionary = client.get_match()
	if game.is_empty() or not client.is_spawned():
		_match_label.text = ""
		_place_target_readout()
		var own_state: Dictionary = client.get_presented() if client.is_spawned() else {}
		if client.get_status() in ["transferring", "connecting"] and generation > 0:
			_center.text = "Traveling..."
		elif _spawn_screen != null and _spawn_screen.visible:
			pass  # (a city battle's spawn screen, bug report 48: it says it all)
		elif not own_state.is_empty() and not own_state["alive"]:
			_center.text = "Eliminated. Respawning..."
		elif hub_ui != null and hub_ui.notice_time() > 0 and hub_ui.notice_text() != "" and not hub_ui.has_ui():
			_center.text = hub_ui.notice_text()
		return
	var own: Dictionary = client.get_presented()
	var team := int(own["team"])
	var score_limit := int(game.get("score_limit", 0))
	var scores: Array = game.get("scores", [0, 0])
	var text := "[center][color=#%s]%s %d[/color]     [color=#%s]%s %d[/color]\n" % [
			_post_color(0, team).to_html(false), _team_name(0), int(scores[0]) if score_limit > 0 else ceili(game["tickets"][0]),
			_post_color(1, team).to_html(false), _team_name(1), int(scores[1]) if score_limit > 0 else ceili(game["tickets"][1])]
	match game["phase"]:
		"warmup":
			text += "Warmup: the match starts in %d s\n" % ceili(game["time_left"])
		"live":
			if score_limit > 0:
				text += "Goal: %d pts\n" % score_limit
			elif int(game["dominant"]) >= 0:
				text += "%s holds every command post: victory in %d s\n" % [_team_name(int(game["dominant"])),
						ceili(game["victory_left"])]
			else:
				text += "\n"
	var names := PackedStringArray()
	for i in (game["posts"] as Array).size():
		names.append("[color=#%s]%s[/color]" % [_post_color(int(game["posts"][i]["owner"]), team).to_html(false),
				_post_label(i)])
	_match_label.text = text + "  ".join(names) + "[/center]"
	if _bf2_hud != null:
		var warmup: bool = game["phase"] == "warmup"
		if warmup:
			_match_label.text = "[center]\n\n\n\n\nWarmup: the match starts in %d s[/center]" % ceili(game["time_left"])
		elif str(game.get("mode", "")) in ["ctf", "1flag", "deathmatch"]:
			_match_label.text = _mode_banner(game, team, score_limit)
		elif str(game.get("mode", "")) == "orbital":
			_match_label.text = _orbital_banner(game, team)
		elif score_limit > 0:
			_match_label.text = _space_systems_banner(game, team, score_limit)
		else:
			_match_label.text = ""
	_place_target_readout()

	var position: Vector3 = own["position"]
	var inside: bool = client.in_battlefield(position)
	_outside = 0.0 if inside or not own["alive"] else _outside + delta

	if _spawn_screen != null and (game["phase"] == "ended" or own["life"] == "waiting"):
		pass
	elif game["phase"] == "ended":
		_center.text = _results(client, game, team, who_cb)
	elif own["life"] == "waiting":
		_center.text = _spawn_menu(game, team)
	elif own["life"] == "dead":
		_center.text = "Eliminated"
	elif _outside > 0:
		_center.text = "Return to the battlefield!"


# Stage 11: the flag modes' and Deathmatch's banner: the score to reach, the time
# left, and where the flags are.
func _mode_banner(game: Dictionary, team: int, score_limit: int) -> String:
	var ally := team if team >= 0 and team < 2 else 0
	var scores: Array = game.get("scores", [0, 0])
	var mode := str(game.get("mode", ""))
	var goal := "%d captures" % score_limit if mode != "deathmatch" else "%d kills" % score_limit
	var secs := maxi(0, ceili(float(game.get("time_left", 0.0))))
	var line := "[center][color=#%s]%s %d[/color]  |  %s %s  |  %d:%02d  |  [color=#%s]%d %s[/color]" % [
			FRIEND_COLOR.to_html(false), _team_name(ally), int(scores[ally]),
			str(_battlefield.get("mode_name", mode)), goal, secs / 60, secs % 60,
			ENEMY_COLOR.to_html(false), int(scores[1 - ally]), _team_name(1 - ally)]
	var flags: Array = game.get("flags", [])
	var defs: Array = _battlefield.get("flags", [])
	var notes := PackedStringArray()
	for i in mini(flags.size(), defs.size()):
		var owner := int(defs[i]["owner"])
		var whose := "The flag" if owner < 0 else ("Your flag" if owner == ally else "Their flag")
		var state: Dictionary = flags[i]
		if int(state.get("carrier", 0)) != 0:
			notes.append("%s is carried" % whose)
		elif not bool(state.get("home", true)):
			notes.append("%s lies dropped (%ds)" % [whose, maxi(0, 30 - int(float(state.get("dropped_for", 0.0))))])
		else:
			notes.append("%s is home" % whose)
	if not notes.is_empty():
		line += "\n" + "   ".join(notes)
	return line + "[/center]"


# Driving a flyer: where its guns point, on screen (0..1 of its size), as core
# vehicle_aim reckons it (the camera's look standing in for the pilot's);
# (-1, -1) when not flying or it's off screen.
#
# The reticle is a point on the guns' line, from their muzzle (vehicle_muzzle:
# where the server fires them), as far along it as what they're on
# (_flyer_reach). The camera rides over the guns, so that distance moves the
# reticle up and down the screen: it was last frame's aim candidate's,
# whatever was nearest the screen's middle, the people, creatures and shops
# on the ground under a city battle's starfighter too, each a jump of up to
# a tenth of the screen down and back as one came and went (the owner,
# 2026-12-29: "sometimes the reticle like moves down and then snaps back",
# and a player's Dearic report: "The aiming reticle and the hostile reticle
# are in different places"). Now only what the guns may hold sets it, and it
# eases there (FLYER_DEPTH_RATE, in 1 / distance: the screen's own measure),
# never jumping.
# Admin report 360 ("just before i died the reticle went waaay off"): where
# the reticle was (shares of the screen), for a bug report's context
# (aim_trail): every RETICLE_SAMPLE s over the last RETICLE_SAMPLES of them,
# kept as they were when we last died, and its last RETICLE_JUMPS jumps of
# RETICLE_JUMP of the screen or more in a frame, each with what we rode and
# what the reticle was on.
const RETICLE_SAMPLE := 0.5
const RETICLE_SAMPLES := 10
const RETICLE_JUMP := 0.05
const RETICLE_JUMPS := 8
var _reticle_was := Vector2(-1, -1)
var _reticle_wait := 0.0
var _reticle_samples: Array[Dictionary] = []
var _reticle_jumps: Array[Dictionary] = []
var _reticle_at_death: Array[Dictionary] = []
var _reticle_death_ms := -1


func _note_reticle(at: Vector2, own: Dictionary, delta: float) -> void:
	var now := Time.get_ticks_msec()
	if _reticle_was.x >= 0.0 and at.distance_to(_reticle_was) >= RETICLE_JUMP:
		_reticle_jumps.append({"ms": now, "from": _reticle_was, "at": at, "what": _reticle_state(own)})
		if _reticle_jumps.size() > RETICLE_JUMPS:
			_reticle_jumps.remove_at(0)
	_reticle_was = at
	_reticle_wait -= delta
	if _reticle_wait <= 0.0:
		_reticle_wait = RETICLE_SAMPLE
		_reticle_samples.append({"ms": now, "at": at, "what": _reticle_state(own)})
		if _reticle_samples.size() > RETICLE_SAMPLES:
			_reticle_samples.remove_at(0)


func _note_reticle_death() -> void:
	if _reticle_was.x < 0.0:
		return
	_reticle_was = Vector2(-1, -1)
	_reticle_at_death = _reticle_samples.duplicate()
	_reticle_death_ms = Time.get_ticks_msec()
	_reticle_samples.clear()


func _reticle_state(own: Dictionary) -> String:
	if driving.is_empty():
		return "on foot"
	var s := "%s seat %d" % [str(driving.get("label", "vehicle")), int(own.get("seat", 0))]
	if _flyer_depth > 0.0:
		s += ", reach %.0f m" % (1.0 / _flyer_depth)
	if str(_aimed.get("key", "")) != "":
		s += ", on " + str(_aimed["key"])
	return s


# The reticle's recent history (_note_reticle) as a line of a bug report's
# context.
func aim_trail() -> String:
	var now := Time.get_ticks_msec()
	var line := func(entries: Array[Dictionary]) -> String:
		var parts := PackedStringArray()
		for e: Dictionary in entries:
			var at: Vector2 = e["at"]
			var text := "%.1fs ago " % (float(now - int(e["ms"])) / 1000.0)
			if e.has("from"):
				var from: Vector2 = e["from"]
				text += "(%.2f, %.2f) -> " % [from.x, from.y]
			parts.append(text + "(%.2f, %.2f) %s" % [at.x, at.y, str(e["what"])])
		return ", ".join(parts) if not parts.is_empty() else "none"
	var out := "reticle now %s; jumps: %s" % [
			("(%.2f, %.2f)" % [_reticle_was.x, _reticle_was.y]) if _reticle_was.x >= 0.0 else "not shown",
			line.call(_reticle_jumps)]
	if _reticle_death_ms >= 0:
		out += "; up to our death %.1fs ago: %s" % [float(now - _reticle_death_ms) / 1000.0, line.call(_reticle_at_death)]
	return out + "; last %ss: %s" % [str(RETICLE_SAMPLE * RETICLE_SAMPLES), line.call(_reticle_samples)]


const FLYER_RETICLE_FAR := 600.0  # m: the reticle's distance with nothing held
const FLYER_DEPTH_RATE := 12.0    # 1/s: how fast that eases to a new one


func _flyer_aim_point(own: Dictionary, camera: Camera3D, client: Object = null, delta := 0.0) -> Vector2:
	if driving.is_empty() or str(driving.get("kind", "")) != "flyer" or int(own.get("seat", 0)) != 0 or camera == null:
		_flyer_depth = 0.0
		_gun_from = Vector3.INF
		return Vector2(-1, -1)
	# Where the guns fire: the look sent (bug report 27: from the cockpit the
	# camera's the nose, and the reticle sat there while the shots went the
	# look's way, as much as 5 degrees over it), held round the nose as the
	# server holds it (vehicle_aim).
	var forward := -camera.global_basis.z
	var look_yaw := atan2(-forward.x, -forward.z)
	var look_pitch := asin(clampf(forward.y, -1.0, 1.0))
	if pilot_aim.is_finite():
		look_yaw = pilot_aim.x
		look_pitch = pilot_aim.y
	var nose_yaw := float(own.get("yaw", 0.0))
	var nose_pitch := float(own.get("pitch", 0.0))
	var yaw := nose_yaw + clampf(wrapf(look_yaw - nose_yaw, -PI, PI), float(driving.get("yaw_min", -0.26)),
			float(driving.get("yaw_max", 0.26)))
	var pitch := nose_pitch + clampf(look_pitch - nose_pitch, float(driving.get("pitch_min", -0.09)),
			float(driving.get("pitch_max", 0.09)))
	var dir := Vector3(-sin(yaw) * cos(pitch), sin(pitch), -cos(yaw) * cos(pitch))
	# (From its muzzle: its eye point, turned with its heading, as core's.)
	var muzzle: Vector3 = (own["position"] as Vector3) \
			+ Basis(Vector3.UP, nose_yaw + PI) * (driving.get("eye", Vector3.ZERO) as Vector3)
	_gun_from = muzzle
	_gun_dir = dir
	var wanted := 1.0 / _flyer_reach(client, muzzle, dir)
	if _flyer_depth <= 0.0 or delta <= 0.0:
		_flyer_depth = wanted
	else:
		_flyer_depth = lerpf(_flyer_depth, wanted, 1.0 - exp(-FLYER_DEPTH_RATE * delta))
	var at: Vector3 = muzzle + dir / _flyer_depth
	if camera.is_position_behind(at):
		return Vector2(-1, -1)
	var screen := camera.unproject_position(at)
	var view := camera.get_viewport().get_visible_rect().size
	if view.x <= 0.0 or view.y <= 0.0:
		return Vector2(-1, -1)
	return Vector2(clampf(screen.x / view.x, 0.02, 0.98), clampf(screen.y / view.y, 0.02, 0.98))


# How far along a pilot's guns (from `muzzle`, way `dir`) the reticle goes:
# as far as the craft their aim assist holds (the one the reticle's red
# over), else what last frame's reticle was on if it's a ship or a capital
# ship's system (a space battle's or a city battle's: as before, the shots
# under the reticle at its range), else FLYER_RETICLE_FAR. Never anyone or
# anything on the ground under it: they came and went from the screen's
# middle, and the guns' assist and lock never hold them.
func _flyer_reach(client: Object, muzzle: Vector3, dir: Vector3) -> float:
	var at := Vector3.INF
	var held := int(client.get_player_status().get("assist_target", 0)) if client != null else 0
	if held != 0:
		for v: Dictionary in ClientLists.of(client, &"get_vehicles"):
			if int(v.get("id", 0)) == held:
				at = v["position"]
				if vehicles_ref != null:
					var cls: Dictionary = vehicles_ref.call("class_of", int(v.get("vehicle", -1)))
					var bmin: Vector3 = cls.get("bounds_min", Vector3.ZERO)
					var bmax: Vector3 = cls.get("bounds_max", Vector3.ZERO)
					at.y += (bmin.y + bmax.y) * 0.5  # (its middle: core vehicle_middle)
				break
	if not at.is_finite() and not _aimed.is_empty() and _aimed.has("at") \
			and str(_aimed.get("key", "")).left(1) in ["v", "s", "c"]:
		at = _aimed["at"]
	if not at.is_finite():
		return FLYER_RETICLE_FAR
	return clampf((at - muzzle).dot(dir), 30.0, 2000.0)


# Targeting (core/src/server_targeting.cpp). Anyone in a vehicle a missile
# homes on (a ground battle's too): Battlefront's "Incoming Missile!" and how
# far off it is. A starfighter's pilot (wherever it flies): the locked ship's brackets (an arrow at the
# screen's edge when it's off it) and its panel (Battlefront's lock-on info:
# its type, pilot, health, distance and which way it is); and over the ship
# the torpedoes are locking on, their lock circle (Battlefront's rocket
# lock-on): shrinking and turning as the lock builds, red once locked.
# ASSUMPTIONS: how the circle shrinks and turns (Battlefront's chargeScale,
# chargeRotate are fed by its engine); the panel's arrow (lockOnDirection)
# points the way to the ship as seen from behind you, ahead up.
const LOCKED_COLOR := Color8(255, 50, 50)
const LOCK_SPIN := 4.0       # radians a second
const MARKER_INSET := 0.06   # of the screen: how far in from its edge the arrow sits


func _targeting_bindings(b: Dictionary, client: Object, camera: Camera3D, own: Dictionary, delta: float) -> void:
	if driving.is_empty() or camera == null:
		return
	var status: Dictionary = client.get_player_status()
	var incoming := float(status.get("incoming_missile", -1.0))
	if incoming >= 0.0:
		b["player1.missileLock"] = true
		b["player1.missileLockDistance"] = roundi(incoming)
	if str(driving.get("kind", "")) != "flyer" or int(own.get("seat", 0)) != 0:
		return
	var locked := int(status.get("target", 0))
	var tracking := int(status.get("missile_target", 0))
	if locked == 0 and tracking == 0:
		return
	var view := camera.get_viewport().get_visible_rect().size
	if view.x <= 0.0 or view.y <= 0.0:
		return
	for v: Dictionary in ClientLists.of(client, &"get_vehicles"):
		var id := int(v.get("id", 0))
		if id == 0 or (id != locked and id != tracking):
			continue
		var at: Vector3 = (v["position"] as Vector3) + Vector3.UP  # (where the server's lock aims)
		if id == locked:
			var radius := 5.0
			var cls := _vehicle_class(int(v.get("vehicle", -1)))
			if not cls.is_empty():
				var bmin: Vector3 = cls.get("bounds_min", Vector3(-2, -1, -3))
				var bmax: Vector3 = cls.get("bounds_max", Vector3(2, 1, 3))
				radius = maxf(1.0, (bmax - bmin).length() * 0.5)
			_bf2_hud.locked_target = _locked_marker(camera, at, radius, view)
			_lock_on_info(b, client, camera, v, at)
		if id == tracking and not camera.is_position_behind(at):
			var p := camera.unproject_position(at)
			var lock := clampf(float(status.get("missile_lock", 0.0)), 0.0, 1.0)
			_lock_spin = 0.0 if lock >= 1.0 else _lock_spin + LOCK_SPIN * delta
			b["player1.weapon2.lockOnPosition"] = Vector2(p.x / view.x, p.y / view.y)
			b["player1.weapon2.chargeScale"] = lerpf(2.0, 1.0, lock)
			b["player1.weapon2.chargeRotate"] = _lock_spin
			b["player1.weapon2.chargeColor"] = LOCKED_COLOR if lock >= 1.0 else Color.WHITE


# Battlefront's lock-on info panel for the locked ship `v` (at `at`).
func _lock_on_info(b: Dictionary, client: Object, camera: Camera3D, v: Dictionary, at: Vector3) -> void:
	b["player1.lockOnClassName"] = str(_vehicle_class(int(v.get("vehicle", -1))).get("label", "Vehicle"))
	var driver := int(v.get("driver", 0))
	if driver != 0:
		for remote: Dictionary in ClientLists.of(client, &"get_remotes"):
			if int(remote["id"]) == driver:
				if str(remote.get("name", "")) != "":
					b["player1.lockOnName"] = str(remote["name"])
				break
	if float(v.get("max_health", 0.0)) > 0.0:
		b["player1.lockOnHealthFraction"] = maxf(0.001,
				clampf(float(v.get("health", 0.0)) / float(v["max_health"]), 0.0, 1.0))
	b["player1.lockOnTeamColor"] = ENEMY_COLOR
	var to := at - camera.global_position
	b["player1.lockOnDistance"] = roundi(to.length())
	var forward := -camera.global_basis.z
	b["player1.lockOnDirection"] = atan2(to.dot(camera.global_basis.x), to.dot(forward))


# A vehicle class by its index: a match's (its battlefield's), else the
# world's (a city battle's ships: vehicles_ref's); {} unknown.
func _vehicle_class(index: int) -> Dictionary:
	var classes: Array = _battlefield.get("vehicles", [])
	if index >= 0 and index < classes.size():
		return classes[index]
	if vehicles_ref != null and index >= 0:
		return vehicles_ref.call("class_of", index)
	return {}


# Bf2Hud.locked_target for a ship at `at` (`radius` m round): brackets round
# it on the screen, else an arrow by the edge pointing its way.
static func _locked_marker(camera: Camera3D, at: Vector3, radius: float, view: Vector2) -> Dictionary:
	var middle := view * 0.5
	var behind := camera.is_position_behind(at)
	var p := camera.unproject_position(at)
	if not behind and Rect2(Vector2.ZERO, view).has_point(p):
		var side := camera.unproject_position(at + camera.global_basis.x * radius)
		var r := clampf(p.distance_to(side), 10.0, view.y * 0.4)
		return {"on_screen": true, "rect": Rect2(p - Vector2(r, r), Vector2(r, r) * 2.0)}
	var way := p - middle
	if behind:
		way = -way  # (projected through the camera: the other way round)
	if way.length() < 1e-3:
		way = Vector2(0, 1)
	way = way.normalized()
	var half := middle * (1.0 - 2.0 * MARKER_INSET)
	var reach := minf(half.x / maxf(absf(way.x), 1e-4), half.y / maxf(absf(way.y), 1e-4))
	return {"on_screen": false, "at": middle + way * reach, "angle": atan2(way.x, -way.y)}


# A held gun's ammo as its HUD panel shows it (bug report 189): "" for the
# infinity icon (a blade; a gun on heat with unlimited rounds; or more than
# AMMO_INFINITE_OVER left, clip and spare together), else the count: a gun on
# heat its rounds left ("412", "0"), one with clips its total, clip and spare
# together ("200"): the clip on its own is only the ticks round the reticle,
# as in Battlefront II (the owner, 2027-01-01: "total ammo (spare + whats in
# the clip)"), and unlimited spare is the infinity icon. A standard gun run
# dry is on backup power (on_backup_power): the infinity icon, not 0 (the
# owner, 2026-12-28, report 342).
static func ammo_readout(weapon: Dictionary, rounds: int, reserve: int) -> String:
	if str(weapon.get("projectile", "")) == "melee" or on_backup_power(weapon, rounds, reserve):
		return ""
	if int(weapon.get("rounds_per_clip", 0)) > 0:
		return "" if reserve < 0 or rounds + reserve > AMMO_INFINITE_OVER else str(maxi(rounds, 0) + reserve)
	return "" if reserve < 0 or reserve > AMMO_INFINITE_OVER else str(reserve)


# Whether a held gun fires on backup power (core: step_weapons'
# has_backup_power, 80% damage, no rounds spent): a counted standard gun
# (reserve 0, not -1) with its clip and spare, or its rounds on heat, all gone.
# Heavy weapons have no backup: theirs still reads 0 and clicks empty.
static func on_backup_power(weapon: Dictionary, rounds: int, reserve: int) -> bool:
	if weapon.is_empty() or str(weapon.get("projectile", "")) == "melee" \
			or str(weapon.get("ammo_class", "none")) != "standard" or reserve != 0:
		return false
	return int(weapon.get("rounds_per_clip", 0)) <= 0 or rounds <= 0


# How full a gun's clip is (the ticks round the reticle). Under 0 rounds is a
# clip of backup power, that many left.
static func clip_fraction(weapon: Dictionary, rounds: int) -> float:
	return clampf(absf(rounds) / maxf(1.0, float(weapon.get("rounds_per_clip", 1))), 0.0, 1.0)


# Battlefront's red dots at the bottom of the reticle ("Reload/Recharge time",
# its manual): how much of a reload is left, or of the wait between a slow
# gun's shots (a sniper rifle's, a shotgun's); none once it's ready.
const REFIRE_DOTS_DELAY := 0.5


static func refire_dots(weapon: Dictionary, reload: float, cooldown: float) -> float:
	if reload > 0.0:
		return clampf(reload / maxf(0.01, float(weapon.get("reload_time", 1.5))), 0.0, 1.0)
	var delay := float(weapon.get("shot_delay", 0.0))
	if delay < REFIRE_DOTS_DELAY or str(weapon.get("projectile", "")) == "melee":
		return 0.0
	return clampf(cooldown / delay, 0.0, 1.0)


# A vehicle weapon's bar with no clip: its heat, or, with no heat and a
# refire of a second or more (the spider droid's beam, the fighter tanks'
# missiles, the space maps' ship turrets), how much of its own wait is left
# (each of a vehicle's weapons has its own refire timer), full just fired.
const REFIRE_BAR_DELAY := 1.0


static func refire_or_heat(weapon: Dictionary, heat: float, cooldown: float) -> float:
	var delay := float(weapon.get("shot_delay", 0.0))
	if float(weapon.get("heat_per_shot", 0.0)) <= 0.0 and delay >= REFIRE_BAR_DELAY:
		return clampf(cooldown / delay, 0.0, 1.0)
	return clampf(heat, 0.0, 1.0)


# A vehicle weapon's HUD panel (weapon1 or weapon2): its name, model, and
# its own ammo or heat, whichever slot is the active one.
func _vehicle_weapon_bindings(b: Dictionary, prefix: String, weapon: Dictionary, state: Dictionary) -> void:
	if weapon.is_empty():
		return
	b[prefix + ".name"] = _display_name(str(weapon["name"]))
	b[prefix + ".change"] = true
	var model := str(weapon.get("held_model", ""))
	b[prefix + ".mesh"] = model if model != "" else str(weapon["name"])
	b.erase(prefix + ".totalClipFraction")
	b.erase(prefix + ".heat")
	b.erase(prefix + ".ammoInfinite")
	if int(weapon.get("rounds_per_clip", 0)) > 0:
		var rounds := int(state.get("rounds", 0))
		var reserve := int(state.get("reserve", -1))
		b[prefix + ".totalClipFraction"] = clip_fraction(weapon, rounds)
		b[prefix + ".totalAmmoBullets"] = str(rounds) if reserve < 0 else "%d/%d" % [rounds, reserve]
	else:
		b[prefix + ".heat"] = refire_or_heat(weapon, float(state.get("heat", 0.0)), float(state.get("cooldown", 0.0)))
		b[prefix + ".ammoInfinite"] = true
		b.erase(prefix + ".totalAmmoBullets")


func _space_systems_banner(game: Dictionary, team: int, score_limit: int) -> String:
	var dest_health: PackedFloat32Array = game.get("destructibles", PackedFloat32Array())
	var pools: PackedFloat32Array = game.get("shields", PackedFloat32Array())
	var counts := [[0, 0], [0, 0]]
	var shields := ["OFF", "OFF"]
	for sys: Dictionary in _battlefield.get("space_systems", []):
		var steam := int(sys.get("owner_team", -1))
		var d_idx := int(sys.get("destructible", -1))
		if steam < 0 or steam > 1 or d_idx < 0 or d_idx >= dest_health.size():
			continue
		counts[steam][1] += 1
		if dest_health[d_idx] > 0.0:
			counts[steam][0] += 1
		# A system behind a standing shield: that shield's pool, as a percent.
		var link := int(sys.get("shield_link", -1))
		var ctrl := int(sys.get("shield_controller", -1))
		if link >= 0 and link < pools.size() and ctrl >= 0 and ctrl < dest_health.size() and dest_health[ctrl] > 0.0 \
				and pools[link] > 0.0:
			shields[steam] = "%d%%" % ceili(100.0 * pools[link] / maxf(1.0, float(sys.get("max_shield", 1.0))))
	var ally := team if team >= 0 and team < 2 else 0
	var enemy := 1 - ally
	return "[center][color=#%s]Allied Shields %s (%d/%d)[/color]\n[color=#%s]Enemy Shields %s (%d/%d)[/color]\nGoal %d[/center]" % [
			FRIEND_COLOR.to_html(false), shields[ally], counts[ally][0], counts[ally][1],
			ENEMY_COLOR.to_html(false), shields[enemy], counts[enemy][0], counts[enemy][1],
			score_limit]


# Orbital Assault (docs/ORBITAL_ASSAULT.md): each side's capital ship, its
# shield and its scored systems standing (each costs its side reinforcements),
# or lost.
func _orbital_banner(game: Dictionary, team: int) -> String:
	var dest_health: PackedFloat32Array = game.get("destructibles", PackedFloat32Array())
	var pools: PackedFloat32Array = game.get("shields", PackedFloat32Array())
	var counts := [[0, 0], [0, 0]]
	var shields := ["OFF", "OFF"]
	for sys: Dictionary in _battlefield.get("space_systems", []):
		var steam := int(sys.get("owner_team", -1))
		var d_idx := int(sys.get("destructible", -1))
		if steam < 0 or steam > 1 or d_idx < 0 or d_idx >= dest_health.size():
			continue
		if float(sys.get("tickets", 0.0)) > 0.0:
			counts[steam][1] += 1
			if dest_health[d_idx] > 0.0:
				counts[steam][0] += 1
		var link := int(sys.get("shield_link", -1))
		var ctrl := int(sys.get("shield_controller", -1))
		if link >= 0 and link < pools.size() and ctrl >= 0 and ctrl < dest_health.size() and dest_health[ctrl] > 0.0 \
				and pools[link] > 0.0:
			shields[steam] = "%d%%" % ceili(100.0 * pools[link] / maxf(1.0, float(sys.get("max_shield", 1.0))))
	var ally := team if team >= 0 and team < 2 else 0
	var said := func(side: int) -> String:
		if counts[side][1] > 0 and counts[side][0] == 0:
			return "Capital Ship LOST"
		return "Capital Ship: Shields %s, Systems %d/%d" % [shields[side], counts[side][0], counts[side][1]]
	return "[center][color=#%s]Allied %s[/color]\n[color=#%s]Enemy %s[/color][/center]" % [
			FRIEND_COLOR.to_html(false), said.call(ally), ENEMY_COLOR.to_html(false), said.call(1 - ally)]


func _spawn_menu(game: Dictionary, team: int) -> String:
	var lines := PackedStringArray()
	lines.append("%s: you fight for the %s" % [_battlefield["name"], _team_name(team)])
	lines.append("")
	var loadouts: Array = _battlefield["teams"][team]["loadouts"]
	spawn_loadout = mini(spawn_loadout, loadouts.size() - 1)
	for i in loadouts.size():
		var loadout: Dictionary = loadouts[i]
		lines.append("%s %d  %s  (%s, %d health)" % [">" if i == spawn_loadout else "  ", i + 1, loadout["name"],
				", ".join(loadout["weapons"] + ([loadout["secondary"]] if loadout["secondary"] != "" else [])),
				roundi(loadout["max_health"])])
	lines.append("")
	var post_count := (_battlefield.get("posts", []) as Array).size()
	if spawn_post < 0:
		lines.append("Your team holds no command posts")
	elif spawn_post < post_count:
		lines.append("Command post (Q / E):  < %s >" % _post_label(spawn_post))
		lines.append("")
		lines.append("Spawning..." if spawn_requested_flag else "Space or click to spawn")
	else:
		lines.append("Command post (Q / E):  < Mobile Transport >")
		lines.append("")
		lines.append("Spawning..." if spawn_requested_flag else "Space or click to spawn")
	if game["phase"] == "live" and int(game.get("score_limit", 0)) <= 0 and ceili(game["tickets"][team]) <= 0:
		lines.append("No reinforcements left")
	return "\n".join(lines)


func _results(client: Object, game: Dictionary, team: int, who_cb: Callable) -> String:
	var winner := int(game["winner"])
	var lines := PackedStringArray()
	lines.append("Draw" if winner < 0 else ("Victory! " if winner == team else "Defeat. ") + "%s wins" % _team_name(winner))
	lines.append("")
	var everyone: Array = client.get_remotes()
	var own: Dictionary = client.get_presented().duplicate()
	own["id"] = client.get_entity_id()
	everyone.append(own)
	for side in 2:
		lines.append(_team_name(side))
		var players := everyone.filter(func(p: Dictionary) -> bool: return int(p["team"]) == side)
		players.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["kills"]) > int(b["kills"]))
		for p: Dictionary in players:
			lines.append("%-12s %3d kills %3d deaths %3d captures" % [
					who_cb.call(p["id"]), p["kills"], p["deaths"], p["captures"]])
		lines.append("")
	lines.append("Next match in %d s" % ceili(game["time_left"]))
	return "\n".join(lines)


func _post_models() -> Dictionary:
	var out := {}
	var path := "res://" + str(_map_meta.get("bake", "")) + ".objects.json"
	if _map_meta.get("bake", "") == "" or not FileAccess.file_exists(path):
		return out
	var data: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	if not data is Dictionary:
		return out
	var insignia := {}
	for object: Dictionary in data.get("objects", []):
		if object.has("hologram"):
			var at: Array = object["position"]
			var hologram: Dictionary = object["hologram"]
			# A space map's posts show com_icon_swap for every side: one model
			# Battlefront retextures for the side holding it. Drawn as it is,
			# it's no side's insignia; each side's own, from a map that has them.
			var images: Dictionary = hologram.get("images", {})
			if images.values().any(func(f: Variant) -> bool: return str(f).contains("com_icon_swap")):
				if insignia.is_empty():
					insignia = _insignia_elsewhere()
				if not insignia.is_empty():
					hologram = hologram.duplicate()
					hologram["images"] = insignia
			out[str(object["name"]).to_lower()] = {"position": Vector3(at[0], at[1], at[2]), "hologram": hologram}
	# A post with a projector but no insignia of its own (Hoth's shield
	# generator: its HoloOdf names no HoloImageGeometry) shows the ones the
	# map's other posts do, as Battlefront projects its holder's over it,
	# rather than falling back to a plain ring and beam.
	var borrowed := {}
	for entry: Dictionary in out.values():
		var images: Dictionary = entry["hologram"].get("images", {})
		if not images.is_empty():
			borrowed = images
			break
	if borrowed.is_empty():
		borrowed = _insignia_elsewhere()
	if not borrowed.is_empty():
		for entry: Dictionary in out.values():
			if (entry["hologram"].get("images", {}) as Dictionary).is_empty():
				entry["hologram"] = (entry["hologram"] as Dictionary).duplicate()
				entry["hologram"]["images"] = borrowed
	return out


# Post `post`'s console and hologram among the map's (_post_models): the
# one of its name where it stands, else the one standing at its console (a
# mode's post may be a conquest one under another name: Kamino 1-flag's cp22
# is conquest's cp2); {} if none.
func _post_model(holograms: Dictionary, post: Dictionary) -> Dictionary:
	var at: Vector3 = post.get("console", post["position"])
	var flat := Vector2(at.x, at.z)
	var named: Dictionary = holograms.get(str(post["name"]).to_lower(), {})
	if not named.is_empty() and flat.distance_to(Vector2(named["position"].x, named["position"].z)) < 40.0:
		return named
	var best := {}
	var best_d := 4.0
	for entry: Dictionary in holograms.values():
		var d := flat.distance_to(Vector2(entry["position"].x, entry["position"].z))
		if d < best_d:
			best = entry
			best_d = d
	return best


# Battlefront's post console (com_bldg_controlzone, as the map's posts are
# drawn), new; null if the map's export hasn't it.
func _post_console() -> Node3D:
	var file := ProjectSettings.globalize_path("res://" + str(_map_meta["dir"]).path_join(
			"models/com_bldg_controlzone.gltf"))
	if not FileAccess.file_exists(file):
		return null
	var document := GLTFDocument.new()
	var state := GLTFState.new()
	if document.append_from_file(file, state) != OK:
		return null
	return document.generate_scene(state) as Node3D


# Each side's insignia model from an exported map that has all four (as a
# post hologram's images: relative to this map's folder).
func _insignia_elsewhere() -> Dictionary:
	var files := {"alliance": "com_icon_alliance", "empire": "com_icon_imperial", "republic": "com_icon_republic",
			"cis": "com_icon_cis"}
	var maps := DirAccess.open("res://imported_assets/maps")
	if maps == null:
		return {}
	for map_name: String in maps.get_directories():
		var found := {}
		for side: String in files:
			var rel := "%s/models/%s.gltf" % [map_name, files[side]]
			if FileAccess.file_exists("res://imported_assets/maps/" + rel):
				found[side] = "../" + rel
		if found.size() == files.size():
			return found
	return {}


func _add_hologram(model: Dictionary) -> Dictionary:
	return PostHologram.make(_world_root, model["position"], model["hologram"], str(_map_meta["dir"]))


func _update_hologram(holo: Dictionary, state: Dictionary, own_team: int, elapsed: float) -> void:
	var owner := int(state["owner"])
	var shown := owner if owner >= 0 else int(state["holder"])
	var color := _post_color(owner, own_team)
	if bool(state["contested"]):
		color = NEUTRAL_COLOR
	PostHologram.update(holo, _holo_side(shown) if shown >= 0 else "", color, elapsed)


func _post_color(owner: int, own_team: int) -> Color:
	if owner < 0:
		return NEUTRAL_COLOR
	return FRIEND_COLOR if owner == own_team else ENEMY_COLOR


func _team_name(team: int) -> String:
	if _battlefield.is_empty() or team < 0 or team > 1:
		return "nobody"
	return str(_battlefield["teams"][team]["name"])


func _team_icon(team: int) -> String:
	if team < 0 or team > 1:
		return ""  # a battlefield's natives (team 2): no side's icon
	var tname := str(_battlefield["teams"][team]["name"]).to_lower() if not _battlefield.is_empty() else ""
	if tname.contains("rebel"):
		return "all_icon"
	if tname.contains("empire") or tname.contains("imperial"):
		return "imp_icon"
	if tname.contains("republic"):
		return "rep_icon"
	if tname.contains("separatist") or tname.contains("cis"):
		return "cis_icon"
	return "all_icon" if team == 0 else "imp_icon"


# A soldier's drawn model by their id (ours too), or null.
func _drawn_model(id: int) -> Node3D:
	var drawn: Dictionary = own_ref if id == own_id and own_id != 0 else remotes_ref.get(id, {})
	var model: Variant = drawn.get("model")
	return model as Node3D if is_instance_valid(model) and model is Node3D else null


# A soldier's team by their id (ours too), or -1.
func _soldier_team(client: Object, id: int) -> int:
	if id == client.get_entity_id():
		return int(client.get_presented().get("team", -1))
	for remote: Dictionary in ClientLists.of(client, &"get_remotes"):
		if int(remote["id"]) == id:
			return int(remote["team"])
	return -1


func _side_code(team: int) -> String:
	if team < 0 or _battlefield.is_empty():
		return ""
	match _team_icon(team):
		"all_icon": return "all"
		"imp_icon": return "imp"
		"rep_icon": return "rep"
		"cis_icon": return "cis"
	return ""


func _holo_side(team: int) -> String:
	match _team_icon(team):
		"all_icon": return "alliance"
		"imp_icon": return "empire"
		"rep_icon": return "republic"
		"cis_icon": return "cis"
	return ""


func _map_code() -> String:
	var stem := _world_bake.get_file().get_basename().to_lower()
	if stem.length() >= 3:
		return stem.substr(0, 3)
	return "dag"


# A match's music: to the music player (game/audio/music_player.gd), which
# fades it in from whatever played; Bf2Audio's own without one (tools). A
# sting (victory, defeat) plays once, then the map's opening music again.
func _play_music_cue(side: String, planet: String, cue: String, loop: bool) -> void:
	var cue_name := _music_cue_name(side, planet, cue)
	if cue_name == "":
		return
	if music != null:
		music.set_match_cue(cue_name, loop, "" if loop else _music_cue_name(side, planet, "start"))
	else:
		_audio.set_music(cue_name, loop)


func _stop_music() -> void:
	if music != null:
		music.clear_match_cue()
	else:
		_audio.stop_music()


# The cue for a side on a map, or the nearest there is: the other side of the
# same war's on that map (Battlefront has no Rebel space music: the Empire's),
# then the side's own on Dagobah or Geonosis. A victory or defeat sting is
# always the side's own.
func _music_cue_name(side: String, planet: String, cue: String) -> String:
	var other := {"all": "imp", "imp": "all", "rep": "cis", "cis": "rep"}
	var home := "dag" if side in ["all", "imp"] else "geo"
	var names := ["%s_%s_amb_%s" % [side, planet, cue]]
	if cue != "victory" and cue != "defeat":
		names.append("%s_%s_amb_%s" % [other.get(side, side), planet, cue])
	names.append("%s_%s_amb_%s" % [side, home, cue])
	for n: String in names:
		if _audio.has_sound(n):
			return n
	return ""


func _message_color(event: Dictionary, client: Object) -> Color:
	var own_team := int(client.get_presented().get("team", -1)) if client.is_spawned() else -1
	var scorer := -1
	if event["kind"] == "kill":
		var attacker := int(event["attacker"])
		if attacker == client.get_entity_id():
			scorer = own_team
		else:
			for remote: Dictionary in ClientLists.of(client, &"get_remotes"):
				if int(remote["id"]) == attacker:
					scorer = int(remote["team"])
	else:
		scorer = int(event["attacker"])
	if scorer < 0 or own_team < 0:
		return Color8(223, 223, 223)
	return Color8(80, 140, 255) if scorer == own_team else Color8(223, 60, 60)


static func _unit_name(loadout: String) -> String:
	var at := loadout.find("_inf_")
	return (loadout.substr(at + 5) if at >= 0 else loadout).replace("_", " ").capitalize()


# A vehicle gun's name by how its class ends, first match wins (bug report 221:
# the troop transport's guns read "Fly Trooptrans Ptorpedo"). A class has the
# form <faction>_weap_<kind>_<vehicle>_<gun>, as imp_weap_fly_trooptrans_ptorpedo.
const VEHICLE_GUN_NAMES := [
	["ptorpedo", "Proton Torpedoes"], ["torpedo", "Torpedoes"], ["guided_rocket", "Guided Rockets"],
	["recoilless", "Recoilless Cannon"], ["recoilless_rifle", "Recoilless Cannon"],
	["recoilless_kas", "Recoilless Cannon"], ["missile", "Missiles"], ["bomb", "Bombs"],
	["reargun", "Rear Gun"], ["rear_gun", "Rear Gun"], ["cannon_chin", "Chin Cannon"],
	["cannon_head", "Head Cannon"], ["turret_cannon", "Turret Cannon"], ["cannon1", "Auxiliary Cannons"],
	["cannon", "Laser Cannons"], ["launcher", "Missile Launcher"], ["lasermortar_laser", "Laser Mortar"],
	["mortar", "Mortar"], ["chaingun", "Chaingun"], ["beam", "Beam Cannon"],
	["laser_auto", "Laser Cannon"], ["laser", "Laser Cannon"], ["turret", "Turret Gun"],
	["ball", "Ball Turret"], ["wing", "Wing Guns"],
]
const VEHICLE_GUN_KINDS := ["fly_", "hover_", "walk_", "tread_", "bldg_", "moncal_"]


# "" when `weapon_class` isn't a vehicle's gun or none of those names fit.
static func vehicle_gun_name(weapon_class: String) -> String:
	var at := weapon_class.find("_weap_")
	if at < 0:
		return ""
	var tail := weapon_class.substr(at + 6)
	var maker := weapon_class.substr(0, at)
	var vehicle := maker == "tur" or maker == "spa1"
	for kind: String in VEHICLE_GUN_KINDS:
		vehicle = vehicle or tail.begins_with(kind)
	if not vehicle:
		return ""
	for entry: Array in VEHICLE_GUN_NAMES:
		if tail.ends_with(str(entry[0])):
			return str(entry[1])
	return ""


func _display_name(weapon_class: String) -> String:
	if _display_names.has(weapon_class):
		return str(_display_names[weapon_class])
	var gun := vehicle_gun_name(weapon_class)
	if gun != "":
		return gun
	var wname := weapon_class
	for prefix in ["_weap_inf_", "_weap_"]:
		var at := wname.find(prefix)
		if at >= 0:
			wname = wname.substr(at + prefix.length())
			break
	return wname.replace("thermaldetonator", "thermal_detonator").replace("_", " ").capitalize()
