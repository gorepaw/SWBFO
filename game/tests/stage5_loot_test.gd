# Headless verification for Stage 5 Milestone 3 (Loot, Credits & Vendors):
# 1. Catalog has Tatooine junk items (sell_value) & supplies (heal_amount, cost_credits)
# 2. LootScreen & VendorScreen UI smoke check
# 3. Live Mos Eisley GameSession replicates both Junk Dealer & Gear/Supplies Vendors
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const LootScreen = preload("res://ui/loot_screen.gd")
const VendorScreen = preload("res://ui/vendor_screen.gd")
const GameSession = preload("res://scenes/game_session.gd")

var _session: GameSession
var _e2e_db := ""
var _frames := 0
var _set_up := false  # _initialize ran to its end


# How long each wait may take, timed rather than counted in frames: the hosted
# solo server populates all 11 planets before it lets the client in, which can
# take a minute, and a frame count ran out first.
const SPAWN_WAIT_MS := 240000
var _started_at := 0  # ms: when the first frame ran


func _initialize() -> void:
	# 1. Catalog check
	var store: SwbfoCharacterStore = ClassDB.instantiate("SwbfoCharacterStore")
	var cat_err: int = store.load_catalog(
			ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items"))
	assert(cat_err == OK, "load_catalog failed: " + store.get_last_error())
	var catalog: Array = store.get_catalog()
	var junk_count := 0
	var supply_count := 0
	for def: Dictionary in catalog:
		var k := str(def.get("kind", ""))
		if k == "junk":
			junk_count += 1
			assert(int(def.get("sell_value", 0)) > 0, "junk missing sell_value: " + str(def.get("id", "")))
		elif k == "supply":
			supply_count += 1
			# Tatooine's healing supplies heal and sell (later supplies, like a
			# creature egg or a droid, needn't do either).
			if str(def.get("id", "")) in ["supply_field_rations", "supply_spiced_tea", "supply_bantha_steak"]:
				assert(float(def.get("heal_amount", 0.0)) > 0.0, "supply missing heal_amount: " + str(def["id"]))
				assert(int(def.get("cost_credits", 0)) > 0, "supply missing cost_credits: " + str(def["id"]))
	assert(junk_count >= 14, "expected >= 14 junk items, got %d" % junk_count)
	assert(supply_count >= 3, "expected >= 3 supply items, got %d" % supply_count)
	print("Stage 5 Milestone 3 catalog: OK (%d junk, %d supplies)" % [junk_count, supply_count])

	# 2. Loot & Vendor UI smoke check
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var loot_scr := LootScreen.new(art)
	loot_scr.catalog = catalog
	loot_scr.store = store
	loot_scr.corpse = {"entity_id": 99, "name": "Lesser Womp Rat", "items": [{"slot": 0, "def_id": "junk_womp_rat_hide", "grade": 1}]}
	loot_scr.free()

	var vend_scr := VendorScreen.new(art)
	vend_scr.catalog = catalog
	vend_scr.store = store
	vend_scr.open_vendor("Mos Eisley Junk Dealer", "junk_dealer")
	vend_scr.open_vendor("Mos Eisley Gear & Supplies", "gear_vendor")
	vend_scr.free()
	print("Stage 5 Milestone 3 UI screens: OK")

	# 3. Live Mos Eisley hub session vendor replication check
	_e2e_db = ProjectSettings.globalize_path("res://stage5_loot_temp.sqlite")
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
		"name": "Stage5Looter",
		"species": "human",
		"gender": "male",
		"appearance": "{}",
		"solo": true,
	}
	_session = gs_packed.instantiate() as GameSession
	root.add_child(_session)
	_set_up = true


# A failed assert stops _initialize short of its end, or _frame short of its
# return (it comes back null): the test ends there, failed, rather than
# waiting on nothing or checking again every frame.
func _process(delta: float) -> bool:
	if not _set_up:
		printerr("FAIL: stage5_loot_test's setup failed (see the error above)")
		quit(1)
		return true
	var done: Variant = _frame(delta)
	if done == null:
		printerr("FAIL: stage5_loot_test stopped by the error above")
		_cleanup(1)
		return true
	return done


func _frame(_delta: float):
	if _session == null:
		return false
	_frames += 1
	if _started_at == 0:
		_started_at = Time.get_ticks_msec()
	var client: Object = _session.get_client()
	if client == null or not client.is_spawned():
		if _gave_up(client) or Time.get_ticks_msec() - _started_at > SPAWN_WAIT_MS:
			printerr("FAIL: Stage5Looter did not spawn" + _status_note(client))
			_cleanup(1)
			return true
		return false

	var vendors: Array = client.get_vendors()
	assert(vendors.size() >= 2, "expected at least 2 vendors in Mos Eisley, got %d" % vendors.size())
	var kinds: Array = []
	for v: Dictionary in vendors:
		kinds.append(str(v.get("kind", "")))
	assert(kinds.has("junk_dealer") and kinds.has("gear_vendor"), "missing junk_dealer or gear_vendor")
	assert(client.get_quartermasters().filter(func(q: Dictionary) -> bool: return str(q.get("town", "")) == "").size() == 4, "expected 4 faction quartermasters")
	var towns: Array = client.get_quartermasters().filter(func(q: Dictionary) -> bool:
		return str(q.get("town", "")) != "" and not str(q["town"]).begins_with("group:") and not str(q["town"]).begins_with("tokens:"))
	assert(towns.size() == 7, "expected a city quartermaster in each of Tatooine's 7 towns (guilds' and token vendors' apart), got %d" % towns.size())
	# (And the guilds' own: Jabba's and the swoop racers'.)
	assert(client.get_quartermasters().any(func(q: Dictionary) -> bool: return str(q.get("town", "")).begins_with("group:")),
			"expected a guild quartermaster on Tatooine")
	print("Stage 5 Milestone 3 Mos Eisley vendors: OK")
	_cleanup(0)
	return true


func _cleanup(code: int) -> void:
	if _session != null:
		_session.leave_session()
		_session.queue_free()
		_session = null
	for suffix in ["", "-wal", "-shm"]:
		if FileAccess.file_exists(_e2e_db + suffix):
			DirAccess.remove_absolute(_e2e_db + suffix)
	quit(code)


# A client that has given up (timed out, disconnected or refused) won't spawn:
# no use waiting the rest out.
func _gave_up(client: Object) -> bool:
	return client != null and str(client.get_status()) in ["timed_out", "disconnected", "refused"]


func _status_note(client: Object) -> String:
	return " (after %.1f s, status=%s)" % [(Time.get_ticks_msec() - _started_at) / 1000.0,
			client.get_status() if client != null else "null"]
