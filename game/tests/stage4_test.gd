# Headless verification for Stage 4 Milestone A & Hoth team tags fix:
# 1. Hoth (hot1) BattleUI.add_posts() initializes TeamTags instead of falling back to text labels
# 2. SwbfoCharacterStore: load_catalog, ensure_starter_kit, list_items, list_loadouts, buy_item, add_rewards, persistence
extends SceneTree

const BattleUI = preload("res://scenes/battle_ui.gd")
const Bf2Audio = preload("res://audio/bf2_audio.gd")
const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")
const ItemTooltip = preload("res://ui/item_tooltip.gd")
const ItemGrade = preload("res://ui/item_grade.gd")
const QuartermasterScreen = preload("res://ui/quartermaster_screen.gd")
const WarTerminalScreen = preload("res://ui/war_terminal_screen.gd")
const HubHud = preload("res://ui/hub_hud.gd")
const GameSession = preload("res://scenes/game_session.gd")

var _session: GameSession
var _e2e_db := ""
var _step := 0
var _started_at := 0  # ms: when the e2e session was started
var _spawned_at := 0  # ms: when Stage4Hero spawned
var _saved_at := 0  # ms: when the e2e step saved its loadout
var _saw_starting := false  # its hosted server seen still on its first pass

# How long each e2e wait may take, timed rather than counted in frames: the
# hosted solo server populates all its planets before it lets anyone in (11 of
# them, several seconds each), and a frame count ran out with 2 done.
const SPAWN_WAIT_MS := 240000
const SYNC_WAIT_MS := 30000


func _initialize() -> void:
	# 1. Hoth TeamTags check
	var world_root := Node3D.new()
	root.add_child(world_root)
	var layer := CanvasLayer.new()
	root.add_child(layer)
	var bui := BattleUI.new()
	root.add_child(bui)
	bui.setup(layer, world_root, null, "res://imported_assets/hud")
	var meta: Variant = JSON.parse_string(FileAccess.get_file_as_string("res://imported_assets/maps/hot1/hot1.json"))
	assert(meta is Dictionary, "missing hot1.json")
	var map_meta: Dictionary = (meta as Dictionary).duplicate()
	map_meta["dir"] = "imported_assets/maps/hot1"
	map_meta["bake"] = "imported_assets/maps/hot1/hot1"
	# (As SwbfoClient.get_battlefield gives it: add_posts names each side's
	# insignia for the flags from its teams.)
	var bf := {
		"name": "Hoth",
		"teams": [{"name": "Rebellion"}, {"name": "Empire"}],
		"posts": [
			{"name": "CP3", "position": Vector3(213.0, -4.7, 192.0), "radius": 10.0},
			{"name": "CP4", "position": Vector3(326.0, -0.8, -52.2), "radius": 10.0},
		],
	}
	bui.set_world_context("imported_assets/maps/hot1", map_meta, bf)
	bui.add_posts()
	assert(bui._team_tags != null and bui._team_tags.available(), "Hoth TeamTags failed to initialize")
	bui.clear_posts()
	bui.free()
	layer.free()
	world_root.free()
	print("Hoth TeamTags: OK")

	# 2. Catalog, starter kit, economy, and SQLite v3 persistence
	var db_path := ProjectSettings.globalize_path("res://stage4_test_temp.sqlite")
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(db_path + suffix):
			DirAccess.remove_absolute(db_path + suffix)

	var store: SwbfoCharacterStore = ClassDB.instantiate("SwbfoCharacterStore")
	assert(store.open(db_path) == OK)
	var cat_err: int = store.load_catalog(
			ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items"))
	assert(cat_err == OK, "load_catalog failed: " + store.get_last_error())
	var catalog: Array = store.get_catalog()
	assert(catalog.size() >= 40, "expected >= 40 catalog items, got %d" % catalog.size())

	var ch: Dictionary = store.create_character("LukeTest", "human", "male", "{}", "Mos Eisley", Vector3.ZERO, 0.0)
	assert(not ch.is_empty())
	var cid := int(ch["id"])
	assert(store.ensure_starter_kit(cid) == OK)
	var items: Array = store.list_items(cid)
	assert(items.size() >= 7, "expected starter kit items, got %d" % items.size())
	var loadouts: Array = store.list_loadouts(cid)
	assert(loadouts.size() == 1 and int(loadouts[0]["primary_id"]) > 0)

	# Earn FP & Credits; buy the Alliance Flight Jacket (its quartermaster's, 2,500 Cr
	# since 2026-12-28) and wp_rifle_dlt20a with Credits
	var rewarded: Dictionary = store.add_rewards(cid, 250, 200, 3000)
	assert(int(rewarded["faction_points"]) == 300 and int(rewarded["credits"]) == 3500)
	var bought_jacket: Dictionary = store.buy_item(cid, "cloth_jacket_rebel", false)
	assert(not bought_jacket.is_empty() and str(bought_jacket["def_id"]) == "cloth_jacket_rebel")
	var bought_cr: Dictionary = store.buy_item(cid, "wp_rifle_dlt20a", false)
	assert(not bought_cr.is_empty() and str(bought_cr["def_id"]) == "wp_rifle_dlt20a")
	store.close()

	var store2: SwbfoCharacterStore = ClassDB.instantiate("SwbfoCharacterStore")
	assert(store2.open(db_path) == OK)
	var chars2: Array = store2.list_characters()
	assert(chars2.size() == 1 and int(chars2[0]["faction_points"]) == 300 and int(chars2[0]["credits"]) == 500)
	assert(store2.list_items(cid).size() == items.size() + 2)
	var computed: Dictionary = store.compute_loadout_stats("wookiee", loadouts[0], items)
	assert(float(computed.get("max_health", 0.0)) > 400.0, "expected Wookiee trait health bonus")
	store2.close()
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(db_path + suffix):
			DirAccess.remove_absolute(db_path + suffix)
	print("Catalog & SQLite v3: OK")

	# 3. UI screen instantiation & paint smoke check
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var inv_scr := InventoryScreen.new(art)
	inv_scr.catalog = catalog
	inv_scr.store = store
	inv_scr.inventory = items
	inv_scr.loadouts = loadouts
	inv_scr.open_screen()
	# Ammo equips like gear (double-click), into its slot, and says what its hits do.
	var burning := {"id": 990001, "def_id": "ammo_tibanna_burning", "grade": 1, "quantity": 100}
	inv_scr.inventory = items + [burning]
	var saved: Array = []
	inv_scr.loadout_saved.connect(func(_slot: int, lo: Dictionary) -> void: saved.append(lo))
	inv_scr._quick_equip(burning)
	assert(saved.size() == 1 and int((saved[0]["gear_ids"] as Dictionary).get("ammo_standard", 0)) == 990001,
			"burning ammo didn't equip into the ammo slot")
	var burning_def: Dictionary = {}
	for d: Dictionary in catalog:
		if str(d.get("id", "")) == "ammo_tibanna_burning":
			burning_def = d
	var tip := ItemTooltip.build_lines(burning_def, burning, store)
	assert(tip.any(func(l: Dictionary) -> bool: return str(l["text"]).begins_with("On hit: Burning")),
			"burning ammo's tooltip doesn't name its effect")
	# A marked copy: its name and tooltip say its Mk and the level it asks for,
	# and it hits harder (Mk IV: x1.4).
	var e11_def: Dictionary = {}
	for d: Dictionary in catalog:
		if str(d.get("id", "")) == "wp_rifle_e11":
			e11_def = d
	var mk4 := {"id": 990002, "def_id": "wp_rifle_e11", "grade": 2, "mark": 4}
	assert(ItemTooltip.item_name(e11_def, mk4) == str(e11_def["name"]) + " Mk IV", "no Mk in the name")
	assert(store.item_display_name("wp_rifle_e11", 4) == ItemTooltip.item_name(e11_def, mk4), "names disagree")
	var mk_tip := ItemTooltip.build_lines(e11_def, mk4, store)
	var says_level := func(l: Dictionary) -> bool: return str(l["text"]).begins_with("Mk IV: requires") and str(l["text"]).ends_with("level 40")
	assert(mk_tip.any(says_level), "a marked item's tooltip doesn't say its level")
	var dmg0 := float(store.resolve_item_stats("wp_rifle_e11")["damage"])
	var dmg4 := float(store.resolve_item_stats("wp_rifle_e11", 1, 4)["damage"])
	assert(absf(dmg4 - dmg0 * 1.4) < 0.01, "Mk IV doesn't hit 1.4x as hard")
	# Grades: Exceptional hits 16% harder; its tooltip says its grade, in its color; ammo has none.
	var dmg_ex := float(store.resolve_item_stats("wp_rifle_e11", 3)["damage"])
	assert(absf(dmg_ex - dmg0 * 1.16) < 0.01, "Exceptional doesn't hit 1.16x as hard")
	assert(mk_tip.any(func(l: Dictionary) -> bool: return str(l["text"]) == "Fine" and l["color"] == ItemGrade.COLORS[2]),
			"a Fine item's tooltip doesn't say Fine in blue")
	assert(ItemTooltip.name_color(e11_def, mk4) == ItemGrade.COLORS[2], "a Fine name isn't blue")
	assert(ItemTooltip.name_color(burning_def, burning) == ItemGrade.WHITE and ItemGrade.label(burning_def, burning) == "",
			"ammo isn't ungraded white")
	# The bowcaster is a Wookiee's: its tooltip says so.
	var bow_def: Dictionary = {}
	for d: Dictionary in catalog:
		if str(d.get("id", "")) == "wp_rifle_bowcaster":
			bow_def = d
	assert((bow_def["species"] as PackedStringArray).has("wookiee"), "the bowcaster isn't a Wookiee's")
	var bow_tip := ItemTooltip.build_lines(bow_def, {}, store)
	assert(bow_tip.any(func(l: Dictionary) -> bool: return str(l["text"]) == "Wookiee only"), "no species line")
	# Armor's Mk health is on its Max Health line, rising at every Mk (bug report
	# 204: docs/GEAR_SCALING.md); no "(with a full kit)" line.
	var mk_hp := func(def_id: String, grade: int, mark: int) -> float:
		var hp := 0.0
		for m: Dictionary in store.resolve_item_stats(def_id, grade, mark)["modifiers"]:
			if str(m["stat_name"]) == "max_health":
				hp += float(m["add"])
		return hp
	var chest_hp0: float = mk_hp.call("armor_stormtrooper_chest", 1, 0)
	var chest_hp10: float = mk_hp.call("armor_stormtrooper_chest", 1, 10)
	assert(absf(chest_hp10 - chest_hp0 - 75.0) < 0.01, "a Mk X medium chest doesn't add 0.15 x 500 health")
	for mk in range(1, 11):
		assert(mk_hp.call("armor_stormtrooper_chest", 1, mk) > mk_hp.call("armor_stormtrooper_chest", 1, mk - 1),
				"the chest's health doesn't rise at Mk %d" % mk)
	assert(mk_hp.call("armor_stormtrooper_chest", 3, 3) > mk_hp.call("armor_stormtrooper_chest", 1, 3),
			"grade doesn't grow the Mk health")
	assert(not store.mark_requirement("armor_stormtrooper_chest", 10).has("health"), "mark_requirement still has health")
	var chest_def: Dictionary = {}
	for d: Dictionary in catalog:
		if str(d.get("id", "")) == "armor_stormtrooper_chest":
			chest_def = d
	var chest_tip := ItemTooltip.build_lines(chest_def, {"id": 990003, "def_id": "armor_stormtrooper_chest",
			"grade": 1, "mark": 3}, store)
	assert(not chest_tip.any(func(l: Dictionary) -> bool: return str(l["text"]).contains("full kit")),
			"the tooltip still has the full kit line")
	# Sell value: SellValue x Mk x grade (a medium belt, the Raider Marauder
	# Double Bandolier: 80 credits, sells for 20).
	assert(int(store.item_sell_value("armor_marauder_raider_belt", 1, 0)) == 20, "a medium belt doesn't sell for 20")
	assert(int(store.item_sell_value("armor_marauder_raider_belt", 1, 1)) == 22, "a Mk I medium belt doesn't sell for 22")
	assert(int(store.item_sell_value("armor_marauder_raider_belt", 3, 3)) == 30, "a Mk III Exceptional belt doesn't sell for 30")
	var belt_def: Dictionary = {}
	for d: Dictionary in catalog:
		if str(d.get("id", "")) == "armor_marauder_raider_belt":
			belt_def = d
	var belt_tip := ItemTooltip.build_lines(belt_def, {"id": 990004, "def_id": "armor_marauder_raider_belt", "grade": 3,
			"mark": 3}, store)
	assert(belt_tip.any(func(l: Dictionary) -> bool: return str(l["text"]) == "Sell Value: 30 Credits"),
			"the belt's tooltip doesn't sell at its Mk and grade")
	assert(belt_tip.any(func(l: Dictionary) -> bool: return str(l["text"]) == "Max Health: +21"),
			"the Mk III Exceptional belt's tooltip doesn't show +21 health: %s" % str(belt_tip))
	inv_scr.close_screen()
	inv_scr.free()
	var qm_scr := QuartermasterScreen.new(art)
	qm_scr.catalog = catalog
	qm_scr.store = store
	# A city quartermaster's stock, and the gear vendor's basics (docs/CRAFTING.md).
	var anchorhead := catalog.filter(func(d: Dictionary) -> bool:
		return str(d.get("town", "")) == "anchorhead" and not str(d.get("teaches", "")).begins_with("dye:"))
	assert(anchorhead.size() == 5, "Anchorhead's quartermaster should sell 5 blueprints (its weapons and the Prospector's Sunguard; generic decor is learned; and a Dye Formula): %d" % anchorhead.size())
	for d: Dictionary in catalog:
		if str(d.get("id", "")) == "wp_rifle_tusken":
			assert(not bool(d["vendor_sells"]) and not bool(d["basic"]), "the Tusken rifle isn't a basic")
		elif str(d.get("id", "")) == "wp_pistol_cdef":
			# (The CDEF since 1ae44d98; the D-18 went to Kor Vella's quartermaster.)
			assert(bool(d["vendor_sells"]) and bool(d["basic"]), "the CDEF is the basic pistol")
	# Its category tabs file a blueprint by what it teaches, an offer by itself.
	qm_scr.town = "anchorhead"
	for d: Dictionary in qm_scr._town_wares():
		var cat := qm_scr._ware_category(d)
		var teaches := str(d.get("teaches", ""))
		if teaches.begins_with("sch_wp_"):
			assert(cat == "weapon", "Anchorhead's %s isn't under Weapons (%s)" % [d["id"], cat])
		elif teaches.begins_with("sch_decor_"):
			assert(cat == "decor", "Anchorhead's %s isn't under Decor (%s)" % [d["id"], cat])
		elif str(d["id"]) == "suit_nat_tusken":
			assert(cat == "bodysuit", "the Tusken bodysuit isn't under Bodysuits (%s)" % cat)
	# It sells the finished weapons its blueprints teach too (docs/CRAFTING.md,
	# Finished gear): Standard, at the buyer's Mk, at the blueprint's standing.
	var town_gear := qm_scr._town_wares().filter(func(d: Dictionary) -> bool:
		return str(d.get("sold_with_blueprint", "")) != "")
	assert(town_gear.size() == 4, "Anchorhead should sell its 4 blueprints' weapons finished: %d" % town_gear.size())
	var knife: Dictionary = store.quartermaster_gear("wp_melee_survival_knife", [])
	# (1,000 Cr: a quarter of the Neutral blueprint's 4,000, five times what it was until 2026-12-28.)
	assert(int(knife["mark"]) == 0 and not bool(knife["fp"]) and int(knife["cost"]) == 1000, "a Neutral knife at Mk 0: %s" % [knife])
	assert(store.quartermaster_gear("wp_pistol_cdef", []).is_empty(), "a basic isn't a quartermaster's")
	# Listed from the lowest standing up, a blueprint just ahead of what it teaches.
	qm_scr._build_wares()
	var listed: Array = qm_scr._filter_wares(0)
	for i in range(1, listed.size()):
		assert(int(listed[i - 1]["_rep"]) <= int(listed[i]["_rep"]), "Anchorhead's list isn't by standing")
	var bp_at := listed.find_custom(func(w: Dictionary) -> bool: return str(w["id"]) == "bp_wp_melee_survival_knife")
	assert(bp_at >= 0 and str(listed[bp_at + 1]["id"]) == "wp_melee_survival_knife", "the knife doesn't follow its blueprint")
	# The Imperial quartermaster's: its weapons and trooper pieces finished, for
	# credits (Faction Points until 2026-12-28), filtered by kind and class.
	qm_scr.town = ""
	qm_scr.faction = "empire"
	qm_scr._build_wares()
	var imperial: Array = qm_scr._filter_wares(0)
	var has_id := func(arr: Array, id: String) -> bool: return arr.any(func(w: Dictionary) -> bool: return str(w["id"]) == id)
	assert(has_id.call(imperial, "armor_stormtrooper_chest") and has_id.call(imperial, "bp_armor_stormtrooper"),
			"the Imperial quartermaster doesn't sell the stormtrooper chest finished")
	assert(not imperial.any(func(w: Dictionary) -> bool: return str(w["id"]).begins_with("armor_rebel_")),
			"the Imperial quartermaster sells Rebel armor")
	for i in range(1, imperial.size()):
		assert(int(imperial[i - 1]["_rep"]) <= int(imperial[i]["_rep"]), "the Imperial list isn't by standing")
	qm_scr._category = "armor"
	qm_scr._form = "gear"
	var armor_gear: Array = qm_scr._filter_wares(0)
	assert(not armor_gear.is_empty() and armor_gear.all(func(w: Dictionary) -> bool:
		return w["_cat"] == "armor" and w["_form"] != "blueprint" and not bool(w["_fp"])), "Armor > Gear isn't armor pieces for credits")
	var trooper_chest: Dictionary = store.quartermaster_gear("armor_stormtrooper_chest", [])
	assert(not bool(trooper_chest["fp"]) and int(trooper_chest["cost"]) == 9500, "a stormtrooper chest at Mk 0: %s" % [trooper_chest])
	qm_scr._category = "weapon"
	qm_scr._form = "all"
	qm_scr._sub = "rifles"
	var rifles: Array = qm_scr._filter_wares(0)
	assert(has_id.call(rifles, "wp_bf2_imp_sniper_rifle") and rifles.all(func(w: Dictionary) -> bool: return w["_sub"] == "rifles"),
			"Weapons > Rifles doesn't hold the Imperial sniper rifle alone with rifles")
	qm_scr._hide_locked = true
	assert(qm_scr._filter_wares(0).all(func(w: Dictionary) -> bool: return int(w["_rep"]) <= 0), "Hide Locked shows locked wares")
	qm_scr.free()
	var wt_scr := WarTerminalScreen.new(art)
	# An outpost's terminal doing both: Space Assault is one more mode.
	wt_scr.kind = "both"
	wt_scr.sides = [{"name": "Rebellion"}, {"name": "Empire"}]
	assert(wt_scr._modes().size() == WarTerminalScreen.GROUND_MODES.size() + 1, "a both terminal offers space")
	var picked: Array = []
	var picks: Array = []
	wt_scr.side_chosen.connect(func(_side: int, mode: String, battlefield: String) -> void:
		picked.append(mode)
		picks.append(battlefield))
	wt_scr._on_click("mode:assault", Vector2.ZERO)
	wt_scr._on_click("side:0", Vector2.ZERO)
	wt_scr.kind = "ground"
	assert(wt_scr._modes().size() == WarTerminalScreen.GROUND_MODES.size(), "a ground terminal doesn't")
	assert(picked == ["assault"], "queued for space from a both terminal: %s" % [picked])
	assert(picks == [""], "no pick without an admin's list")
	# An admin picks the battlefield: those of the era, ground or space, and mode shown, then the hub's choice again.
	wt_scr.battles = [
		{"id": "endor", "name": "Endor", "era": 0, "space": false, "modes": PackedStringArray(["conquest", "ctf"])},
		{"id": "hoth", "name": "Hoth", "era": 0, "space": false, "modes": PackedStringArray(["conquest"])},
		{"id": "yavin", "name": "Yavin", "era": 0, "space": false, "modes": PackedStringArray(["1flag"])},
		{"id": "kashyyyk_cw", "name": "Kashyyyk", "era": 1, "space": false, "modes": PackedStringArray(["conquest"])},
		{"id": "space_yavin", "name": "Yavin", "era": 0, "space": true, "modes": PackedStringArray(["assault"])}]
	assert(not WarTerminalScreen.GROUND_MODES.any(func(m: Array) -> bool: return m[0] == "1flag"),
			"1-Flag shares Capture the Flag's queue: no button of its own")
	wt_scr._on_click("mode:ctf", Vector2.ZERO)
	assert(wt_scr._pick_choices().size() == 2, "ctf: Endor and (1-flag) Yavin")
	wt_scr._on_click("mode:conquest", Vector2.ZERO)
	wt_scr._on_click("pick:1", Vector2.ZERO)
	wt_scr._on_click("pick:1", Vector2.ZERO)
	assert(wt_scr._pick == "hoth", "cycled to Hoth: %s" % wt_scr._pick)
	wt_scr._on_click("pick:1", Vector2.ZERO)
	assert(wt_scr._pick == "", "then the hub's choice")
	wt_scr._on_click("pick:-1", Vector2.ZERO)
	wt_scr._on_click("side:1", Vector2.ZERO)
	assert(picks.back() == "hoth", "the pick goes with the side: %s" % [picks])
	wt_scr.free()
	var hhud := HubHud.new(art)
	hhud.free()
	print("Stage 4 UI screens: OK")

	# 4. Live GameSession Mos Eisley Stage 4 e2e
	_e2e_db = ProjectSettings.globalize_path("res://stage4_e2e_temp.sqlite")
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(_e2e_db + suffix):
			DirAccess.remove_absolute(_e2e_db + suffix)
	var gs_packed := load("res://scenes/game_session.tscn") as PackedScene
	assert(gs_packed != null)
	GameSession.pending_config = {
		"bake": "imported_assets/terrain/tatooine" if FileAccess.file_exists("res://imported_assets/terrain/tatooine.json") else "imported_assets/terrain/tatooine_mos_eisley",
		"host": 0,
		"db": _e2e_db,
		"hub": "hubs/mos_eisley.ini",
		"name": "Stage4Hero",
		"species": "human",
		"gender": "male",
		"appearance": "{}",
		"solo": true,
	}
	_session = gs_packed.instantiate() as GameSession
	root.add_child(_session)
	_started_at = Time.get_ticks_msec()


func _process(_delta: float) -> bool:
	if _session == null:
		# (A failed assert stopped _initialize before the session started.)
		printerr("FAIL: stage4_test's setup failed (see the error above)")
		quit(1)
		return true
	if Time.get_ticks_msec() - _started_at > SPAWN_WAIT_MS + 2 * SYNC_WAIT_MS:
		# (A failed assert below stops its frame short, and the next tries again.)
		printerr("FAIL: stage4_test's e2e didn't finish (step %d)" % _step)
		_cleanup_fail()
		return true
	var client: Object = _session.get_client()
	var server: Object = _session._server
	if server != null and not server.is_ready():
		_saw_starting = true
		# (Its client waits unupdated meanwhile: it neither says Hello nor times out.)
		assert(client == null or str(client.get_status()) == "connecting",
				"the client went on while its server started: %s" % client.get_status())
	if client == null or not client.is_spawned():
		# (Given up on: no use waiting the rest out. A hosted solo client that
		# finishes loading its world over 5 s before the server's planets are
		# populated times out, unanswered, while connecting.)
		var given_up := client != null and str(client.get_status()) in ["timed_out", "disconnected", "refused"]
		if given_up or Time.get_ticks_msec() - _started_at > SPAWN_WAIT_MS:
			printerr("FAIL: Stage4Hero did not spawn (after %.1f s, status=%s refusal=%s)" % [
					(Time.get_ticks_msec() - _started_at) / 1000.0,
					client.get_status() if client != null else "null",
					client.get_refusal() if client != null else ""])
			_cleanup_fail()
			return true
		return false
	if _spawned_at == 0:
		_spawned_at = Time.get_ticks_msec()
		print("Stage4Hero spawned after %.1f s (its server seen starting: %s)" % [
				(_spawned_at - _started_at) / 1000.0, _saw_starting])
		# In, so its hosted server's first pass is done (SwbfoServer.is_ready).
		assert(server != null and server.is_ready(), "spawned before its hosted server was ready")

	if _step == 0:
		if client.get_inventory().size() < 7:
			if Time.get_ticks_msec() - _spawned_at > SYNC_WAIT_MS:
				printerr("FAIL: inventory did not sync")
				_cleanup_fail()
				return true
			return false
		assert(client.get_quartermasters().filter(func(q: Dictionary) -> bool: return str(q.get("town", "")) == "").size() == 4, "expected 4 faction quartermasters in Mos Eisley")
		assert(client.get_quartermasters().filter(func(q: Dictionary) -> bool: return str(q.get("town", "")) != "" and not str(q["town"]).begins_with("group:") and not str(q["town"]).begins_with("tokens:")).size() == 7, "expected a city quartermaster in each of Tatooine's 7 towns (guilds' and token vendors' apart)")
		assert(client.get_factions().size() == 4, "expected 4 factions in Mos Eisley")
		assert(client.get_targets().size() == 4, "expected 4 range targets in Mos Eisley")
		# Every slot (max_character_loadouts): the starter kit's, then empty ones.
		assert(client.get_character_loadouts().size() == 5, "expected all 5 loadout slots")
		# Save Loadout 4 (5th slot)
		var inv: Array = client.get_inventory()
		var lo1 := {
			"slot_index": 4,
			"name": "Recon",
			"primary_id": int(inv[0]["id"]),
			"sidearm_id": int(inv[1]["id"]),
			"secondary_id": int(inv[2]["id"]),
			"gear_ids": {},
			"appearance_ids": {},
		}
		client.save_loadout(4, lo1)
		_saved_at = Time.get_ticks_msec()
		_step = 1
		return false

	if _step == 1:
		# Slot 4 comes back as saved (timed from the save).
		if not client.get_character_loadouts().any(func(lo: Dictionary) -> bool:
				return int(lo["slot_index"]) == 4 and str(lo["name"]) == "Recon"):
			if Time.get_ticks_msec() - _saved_at > SYNC_WAIT_MS:
				printerr("FAIL: loadout 1 save did not sync: %s" % [client.get_character_loadouts().map(
						func(lo: Dictionary) -> String: return "%d %s" % [int(lo["slot_index"]), lo["name"]])])
				_cleanup_fail()
				return true
			return false
		print("Stage 4 GameSession e2e: OK")
		_session.leave_session()
		_session.queue_free()
		_session = null
		for suffix in ["", "-wal", "-shm"]:
			if FileAccess.file_exists(_e2e_db + suffix):
				DirAccess.remove_absolute(_e2e_db + suffix)
		print("stage4_test: all passed")
		quit(0)
		return true
	return false


func _cleanup_fail() -> void:
	if _session != null:
		_session.leave_session()
		_session.queue_free()
		_session = null
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(_e2e_db + suffix):
			DirAccess.remove_absolute(_e2e_db + suffix)
	quit(1)
