# Headless checks for Stage 5's quests:
# 1. The quest screen draws offers and the log (with progress, waypoints and
#    rewards), and accepting, tracking and abandoning emit.
# 2. A live Mos Eisley session: the hub's quest givers (and the people quests
#    send players to) and its mission terminals reach the client, the journal
#    syncs, the hub HUD's tracker and objective marker draw, and the radar
#    has the hub's map.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const QuestScreen = preload("res://ui/quest_screen.gd")
const RewardChoiceScreen = preload("res://ui/reward_choice_screen.gd")
const HubHud = preload("res://ui/hub_hud.gd")
const GameSession = preload("res://scenes/game_session.gd")
const HubUi = preload("res://scenes/hub_ui.gd")

var _session: GameSession
var _db := ""
var _frames := 0


# How long each wait may take, timed rather than counted in frames: the hosted
# solo server populates all 11 planets before it lets the client in, which can
# take a minute, and a frame count ran out first.
const SPAWN_WAIT_MS := 240000
const SYNC_WAIT_MS := 30000
var _started_at := 0  # ms: when the first frame ran
var _spawned_at := 0  # ms: when the client spawned


func _initialize() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var quest := {"id": "q", "title": "Pests at the Gate", "giver": "Corporal Dask",
			"summary": "Worrts and kreetles have been chewing through the moisture lines outside the city.",
			"steps": ["Kill lesser desert worrts", "Kill kreetles"], "step": 1, "count": 2, "needed": 5,
			"waypoint": Vector3(-3600, 0, -4800), "credits": 300, "experience": 150, "faction_points": 25,
			"items": ["supply_bacta_stim"], "mission": false}
	var screen := QuestScreen.new(art)
	root.add_child(screen)
	var accepted := []
	var abandoned := []
	screen.quest_accepted.connect(func(id: String) -> void: accepted.append(id))
	screen.quest_abandoned.connect(func(id: String) -> void: abandoned.append(id))
	screen.open_offers("Corporal Dask")
	assert(screen.waiting)
	screen.waiting = false
	screen.offers = [quest]
	screen._on_click("accept:q", Vector2.ZERO)
	assert(accepted == ["q"], "accept didn't emit")
	screen.active = [quest]
	screen.completed = ["A Stranger in Mos Eisley"]
	screen.open_log()
	screen._on_click("abandon:q", Vector2.ZERO)
	assert(abandoned.is_empty(), "abandon needs confirming")
	screen._on_click("abandon:q", Vector2.ZERO)
	assert(abandoned == ["q"], "abandon didn't emit")
	screen.queue_redraw()  # drawn with the frames below, in the log
	# Legacy 1c: a quest waiting on a reward choice: the log's Choose Reward
	# asks for its popup, which shows each choice and claims the one shown.
	var requested := []
	screen.choice_requested.connect(func(id: String) -> void: requested.append(id))
	var done_quest := quest.duplicate()
	done_quest["id"] = "r"
	done_quest["choosing"] = true
	done_quest["choices"] = PackedStringArray(["supply_bacta_stim", "junk_data_disk"])
	screen.active = [quest, done_quest]
	screen.open_choice()
	assert(screen._selected == 1, "the log didn't open on the quest waiting on a choice")
	screen._on_click("choose:r", Vector2.ZERO)
	assert(requested == ["r"], "Choose Reward didn't ask for the popup")
	var popup := RewardChoiceScreen.new(art)
	root.add_child(popup)
	var chosen := []
	popup.chosen.connect(func(id: String, index: int) -> void: chosen.append([id, index]))
	popup.catalog = [{"id": "supply_bacta_stim", "name": "Bacta Stim", "kind": "supply", "description": "Heals."}]
	popup.open_for(done_quest)
	assert(popup.visible and popup.choices.size() == 2, "the popup didn't open on the choices")
	assert(str(popup.choices[0]["name"]) == "Bacta Stim" and str(popup.choices[0]["kind"]) == "Supply", "a choice's look")
	assert(popup.besides.contains("300 Credits") and popup.besides.contains("Bacta Stim"), "what comes with it")
	popup._on_click("pick:next", Vector2.ZERO)
	popup._on_click("claim", Vector2.ZERO)
	assert(chosen == [["r", 1]], "the reward choice didn't emit")
	popup.queue_redraw()
	# Legacy 1d: a battle step's Skip Battle, confirmed.
	var skipped := []
	screen.quest_skipped.connect(func(id: String) -> void: skipped.append(id))
	var battle_quest := quest.duplicate()
	battle_quest["id"] = "b"
	battle_quest["can_skip"] = true
	battle_quest["skip_to"] = "Runaways (ground)"
	screen.active = [battle_quest]
	screen.open_log()
	screen._on_click("skip:b", Vector2.ZERO)
	assert(skipped.is_empty(), "skipped without confirming")
	screen._on_click("skip:b", Vector2.ZERO)
	assert(skipped == ["b"], "Skip Battle didn't emit")
	screen.queue_redraw()
	# Questlines: the log filters by line, and completed quests keep theirs.
	var legacy_quest := quest.duplicate()
	legacy_quest["id"] = "l"
	legacy_quest["line"] = "legacy"
	var starter_quest := quest.duplicate()
	starter_quest["id"] = "s"
	starter_quest["line"] = "starter"
	screen.active = [quest, legacy_quest, starter_quest]
	screen.completed = ["A Stranger in Mos Eisley", "Raiders on the Ridge"]
	screen.completed_lines = PackedStringArray(["starter", ""])
	screen.open_log()
	assert(screen._list().size() == 3, "All shows every line")
	screen._on_click("filter:legacy", Vector2.ZERO)
	assert(screen._list().size() == 1 and str(screen._list()[0]["id"]) == "l", "the Legacy filter")
	screen._on_click("filter:other", Vector2.ZERO)
	assert(screen._list().size() == 1 and str(screen._list()[0]["id"]) == "q", "the Other filter")
	screen._on_click("tab:completed", Vector2.ZERO)
	assert(screen._list().size() == 1 and str(screen._list()[0]["title"]) == "Raiders on the Ridge", "completed, Other")
	screen._on_click("filter:starter", Vector2.ZERO)
	assert(screen._list().size() == 1 and str(screen._list()[0]["line"]) == "starter", "completed, Getting Started")
	screen._on_click("tab:active", Vector2.ZERO)
	assert(screen._list().size() == 1 and str(screen._list()[0]["id"]) == "s", "active, Getting Started")
	screen.queue_redraw()
	# (Legacy phase 1e: the guild factions' Standing tab.)
	screen.groups = [{"id": "rsf", "name": "Royal Security Forces", "description": "Naboo's security forces.",
			"ranks": PackedStringArray(["Private", "Corporal"])}]
	screen.reputation = {"group:rsf": 4200, "rank:rsf": 2}
	screen._on_click("tab:standing", Vector2.ZERO)
	assert(screen._tab == "standing", "no Standing tab")
	var standing: Dictionary = QuestScreen.standing_of(4200)
	assert(standing["tier"] == "Friendly" and int(standing["next_v"]) == 9000, "standing tier")
	screen.queue_redraw()
	# (Themeparks T6: the Collections tab, the badges first, then by category, open ones first.)
	screen.collections = [
		{"id": "col_b", "title": "Locked", "giver": "Nym's Stronghold", "open": false, "done": false,
			"steps": ["A"], "counts": PackedInt32Array([0]), "needs": PackedInt32Array([1])},
		{"id": "col_a", "title": "Weeds", "giver": "Nym's Stronghold", "open": true, "done": false,
			"summary": "Ten weeds.", "steps": ["Weed I", "Weed II"], "counts": PackedInt32Array([1, 0]),
			"needs": PackedInt32Array([1, 1]), "experience": 4000, "standing": PackedStringArray(["Badge: Weedy"])},
		{"id": "col_m", "title": "Rank", "giver": "Meatlump", "open": true, "done": true,
			"steps": ["Dunder"], "counts": PackedInt32Array([1]), "needs": PackedInt32Array([1])}]
	screen.badges = PackedStringArray(["Weedy"])
	screen._on_click("tab:collections", Vector2.ZERO)
	var shown: Array = screen._list()
	assert(shown.size() == 4 and bool(shown[0].get("badges", false)), "badges row first")
	assert(str(shown[1]["id"]) == "col_m" and str(shown[2]["id"]) == "col_a" and str(shown[3]["id"]) == "col_b",
			"collections by category, open first")
	screen._on_click("row:2", Vector2.ZERO)
	screen.queue_redraw()  # (drawn with the frames the live session runs)
	# Bug report 183: a lair or camp mission's step says where the place is from
	# where you stand now (+z north, -x east), not from where it was offered,
	# and an older server's baked "(470 m south-east)" is taken out.
	var lair := {"id": "mission:lair:3", "steps": ["Destroy the lair"], "step": 0, "waypoint": Vector3(-400, 0, -400)}
	assert(QuestScreen.step_label(lair, 0, Vector3.ZERO) == "Destroy the lair (570 m south-east)",
			"a lair step's live direction: %s" % QuestScreen.step_label(lair, 0, Vector3.ZERO))
	assert(QuestScreen.step_label(lair, 0, Vector3(-400, 0, 1600)) == "Destroy the lair (2.0 km south)",
			"a lair step's direction didn't follow the player")
	var old_camp := {"id": "mission:camp:1", "steps": ["Break up the camp (470 m south-east): kill Thugs"], "step": 0,
			"waypoint": Vector3(0, 0, 300)}
	assert(QuestScreen.step_label(old_camp, 0, Vector3.ZERO) == "Break up the camp: kill Thugs (300 m north)",
			"an old baked direction stayed: %s" % QuestScreen.step_label(old_camp, 0, Vector3.ZERO))
	assert(QuestScreen.strip_direction("Destroy the lair (1.5 km north-west)") == "Destroy the lair", "strip")
	assert(QuestScreen.step_label(quest, 1, Vector3.ZERO) == "Kill kreetles", "a hub quest's step got a direction")
	var chose := lair.duplicate()
	chose["choosing"] = true
	assert(QuestScreen.step_label(chose, 0, Vector3.ZERO) == "Destroy the lair", "a finished step got a direction")
	var two := {"id": "mission:camp:2", "steps": ["Destroy the lair (900 m east)", "Then"], "step": 1,
			"waypoint": Vector3(0, 0, 50)}
	assert(QuestScreen.step_label(two, 0, Vector3.ZERO) == "Destroy the lair", "a done step got a direction")
	assert(QuestScreen.step_label(two, 1, Vector3.ZERO) == "Then (50 m north)", "the current step's direction")
	assert(QuestScreen.step_label({"steps": []}, -1, Vector3.ZERO) == "", "no steps")
	screen.player_position = Vector3.ZERO
	screen.active = [lair, quest]
	screen.open_log()
	screen.queue_redraw()

	var hud := HubHud.new(art)
	root.add_child(hud)
	# (Legacy phase 1e: a step against the clock shows what's left.)
	hud.tracker = {"title": "Pests at the Gate", "step": "Kill kreetles", "progress": "2/5", "distance": "120 m",
			"log_key": "L", "timer": {"text": HubUi.clock_text(74.2), "urgent": false}}
	assert(HubUi.clock_text(74.2) == "1:15" and HubUi.clock_text(0.0) == "0:00", "clock text")
	var gate := HubUi._make_race_gate(12.0)
	assert(gate is MeshInstance3D and is_equal_approx((gate.mesh as CylinderMesh).top_radius, 12.0), "race gate")
	gate.free()
	hud.waypoint = {"at": Vector2(1200, 60), "onscreen": false, "angle": -0.3, "distance": "120 m"}
	# Legacy phase 1b's comm window.
	hud.comm = {"from": "Han Solo", "text": "Hey kid, I hear you're looking for work. Meet me at the cantina.",
			"alpha": 1.0, "waiting": 1}
	hud.queue_redraw()
	# A quest object's look finds its model however the template is written.
	assert(HubUi._template_key("object/tangible/terminal/shared_terminal_mission.iff")
			== HubUi._template_key("Object/Tangible/Terminal/terminal_mission.iff"), "template keys differ")
	print("Stage 5 quest screens: OK")

	_db = ProjectSettings.globalize_path("res://stage5_quest_temp.sqlite")
	_remove_db()
	GameSession.pending_config = {
		"bake": "imported_assets/terrain/tatooine" if FileAccess.file_exists("res://imported_assets/terrain/tatooine.json")
				else "imported_assets/terrain/tatooine_mos_eisley",
		"host": 0,
		"db": _db,
		"hub": "hubs/mos_eisley.ini",
		"name": "Stage5Quester",
		"species": "human",
		"gender": "male",
		"appearance": "{}",
		"solo": true,
	}
	_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
	root.add_child(_session)


func _process(_delta: float) -> bool:
	if _session == null:
		return false
	_frames += 1
	if _started_at == 0:
		_started_at = Time.get_ticks_msec()
	var client: Object = _session.get_client()
	if client == null or not client.is_spawned():
		if _gave_up(client) or Time.get_ticks_msec() - _started_at > SPAWN_WAIT_MS:
			printerr("FAIL: no quest journal arrived (not spawned" + _status_note(client) + ")")
			_cleanup(1)
		return false
	if _spawned_at == 0:
		_spawned_at = Time.get_ticks_msec()
	if int(client.get_quests().get("revision", 0)) == 0:
		if Time.get_ticks_msec() - _spawned_at > SYNC_WAIT_MS:
			printerr("FAIL: no quest journal arrived")
			_cleanup(1)
		return false
	if _frames < 30:
		return false  # a few frames for the HUD
	var npcs: Array = client.get_quest_npcs()
	var names := []
	var givers := 0
	for npc: Dictionary in npcs:
		names.append(str(npc["name"]))
		givers += 1 if bool(npc["giver"]) else 0
		var at: Vector3 = npc["position"]
		print("  quest person %s%s at (%.1f, %.1f, %.1f)" % [npc["name"], " (gives quests)" if npc["giver"] else "",
				at.x, at.y, at.z])
	assert(givers >= 4, "expected at least 4 quest givers, got %d" % givers)
	assert(names.has("Mos Eisley Junk Dealer"), "the junk dealer (a talk_to step) isn't a quest person")
	assert(client.get_mission_terminals().size() >= 10, "expected at least 10 mission terminals")
	var quests: Dictionary = client.get_quests()
	# A new character starts with the two breadcrumb quests (NewCharacter = yes,
	# GameServer::offer_starting_quests) and nothing completed.
	var active_ids := []
	for q: Dictionary in quests["active"]:
		active_ids.append(str(q["id"]))
	active_ids.sort()
	assert(active_ids == ["gs_meet_ilsa", "legacy_0_meet_trehla"], "new character's quests: %s" % [active_ids])
	assert((quests["completed"] as Array).is_empty())
	var hub_ui: Node = _session.get("_hub_ui")
	assert(hub_ui != null and hub_ui.radar_markers(client).size() >= 14, "radar: 4 givers and >= 10 terminals")
	var battle_ui: Node = _session.get("_battle_ui")
	var bf2_hud: Object = battle_ui.get("_bf2_hud")
	assert(not (bf2_hud.get("minimap") as Dictionary).is_empty(), "the hub has no radar map")
	print("Stage 5 Mos Eisley quests: OK (%d quest people, %d terminals)" % [npcs.size(),
			client.get_mission_terminals().size()])
	_cleanup(0)
	return true


func _remove_db() -> void:
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(_db + suffix):
			DirAccess.remove_absolute(_db + suffix)


func _cleanup(code: int) -> void:
	if _session != null:
		_session.leave_session()
		_session.queue_free()
		_session = null
	_remove_db()
	quit(code)


# A client that has given up (timed out, disconnected or refused) won't spawn:
# no use waiting the rest out.
func _gave_up(client: Object) -> bool:
	return client != null and str(client.get_status()) in ["timed_out", "disconnected", "refused"]


func _status_note(client: Object) -> String:
	return " (after %.1f s, status=%s)" % [(Time.get_ticks_msec() - _started_at) / 1000.0,
			client.get_status() if client != null else "null"]
