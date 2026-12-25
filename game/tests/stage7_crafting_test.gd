# Headless checks for Stage 7's gathering, Material Vault, Multi-Scanner, and Unified Workbench:
# 1. Crafting data loads through SwbfoCharacterStore (16 resources, the schematics),
#    scan_terrain / auto_fill_schematic / preview_craft work, and WorkbenchScreen renders.
# 2. Live solo Mos Eisley session: workbenches arrive, a trainer teaches Surveying's licence,
#    the Multi-Scanner extracts into the Material Vault,
#    Recipe Presets save & sync, and Unified Workbench opens with synced materials & presets.
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const WorkbenchScreen = preload("res://ui/workbench_screen.gd")
const GameSession = preload("res://scenes/game_session.gd")

var _session: GameSession
var _screen: WorkbenchScreen
var _db := ""
var _desert_hub := ""
var _spawn_id := ""  # the resource extracted: a spawn
var _frames := 0
var _phase := "screen"
var _phase_frames := 0
var _phase_sec := 0.0


# How long each wait may take, timed rather than counted in frames: the hosted
# solo server populates all 11 planets before it lets the client in, which can
# take a minute, and a frame count ran out first.
const SPAWN_WAIT_MS := 240000
const SYNC_WAIT_MS := 30000
var _started_at := 0  # ms: when the first frame ran
var _phase_at := 0  # ms: when the current phase began


func _initialize() -> void:
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var art := Bf2Art.load_from("res://imported_assets/hud")
	assert(art != null, "missing hud art")
	var store: Object = ClassDB.instantiate("SwbfoCharacterStore")
	assert(store.load_professions(ProjectSettings.globalize_path("res://professions/professions.ini")) == OK)
	assert(store.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) == OK)
	assert(store.load_crafting(ProjectSettings.globalize_path("res://crafting/resources.ini"),
			ProjectSettings.globalize_path("res://crafting/schematics.ini")) == OK, "crafting failed to load")

	var res: Array = store.get_resources()
	var sch: Array = store.get_schematics()
	assert(res.size() == 16, "expected 16 resources, got %d" % res.size())
	assert(sch.size() >= 26, "expected at least 26 schematics, got %d" % sch.size())

	var scan: Dictionary = store.scan_terrain("mineral", -3520.0, -4790.0, 60.0, 17)
	assert(not scan.is_empty() and str(scan.get("resource_id", "")) != "", "scan_terrain failed: %s" % scan)
	assert((scan.get("grid", PackedFloat32Array()) as PackedFloat32Array).size() == 17 * 17)

	# A D-18: 3 metal, 1 reactive gas, a power handler and a barrel (docs/MATERIALS.md);
	# components are batches by quality, cmp_<id>_q<quality>.
	var vault := [{"resource_id": "min_tatooine_durasteel", "amount": 25}, {"resource_id": "gas_inert_argon", "amount": 25},
			{"resource_id": "gas_tibanna_pocket", "amount": 25}, {"resource_id": "cmp_blaster_power_handler_q500", "amount": 25},
			{"resource_id": "cmp_blaster_barrel_q500", "amount": 25}]
	var filled: PackedStringArray = store.auto_fill_schematic("sch_wp_pistol_d18", vault, "best_stat")
	assert(filled.size() == 4 and filled[0] == "min_tatooine_durasteel" and filled[1] == "gas_tibanna_pocket"
			and filled[2] == "cmp_blaster_power_handler_q500" and filled[3] == "cmp_blaster_barrel_q500", "auto_fill: %s" % [filled])
	assert("gas_reactive" in store.resource_types({"id": "gas_tibanna_pocket", "category": "gas"}), "tibanna is a reactive gas")
	var prev: Dictionary = store.preview_craft("sch_wp_pistol_d18", filled, 1, 20, 70)
	assert(float(prev.get("material_score", 0.0)) > 0.0, "preview: %s" % prev)
	var odds_sum := 0.0
	for k: String in ["flawed", "standard", "fine", "exceptional"]:
		odds_sum += float(prev.get(k, 0.0))
	assert(absf(odds_sum - 1.0) < 1e-6, "grade odds: %s" % prev)
	assert(absf(float(prev.get("material_mult", 0.0)) - 7.3) < 1e-6, "focus 70%%: x7.3 materials: %s" % prev)
	assert(SwbfoCharacterStore.craft_material_amount(4, 0, 100) == 40 and SwbfoCharacterStore.grade_name(3) == "Exceptional",
			"focus cost / grade names")
	assert(WorkbenchScreen._craft_amount(4, 2, 50) == SwbfoCharacterStore.craft_material_amount(4, 2, 50),
			"the workbench's amounts disagree with the server's")

	_screen = WorkbenchScreen.new(art)
	_screen.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(_screen)
	_screen.store = store
	_screen.catalog = store.get_catalog()
	_screen.resources = res
	_screen.schematics = sch
	_screen.materials = vault
	_screen.open_screen()
	_screen.queue_redraw()
	# docs/CRAFTING.md: the families' schematics, with their groups and Mk
	# tiers; amounts at a mark; the group picker; the Dye tab (drawn below).
	var bone: Dictionary = {}
	for s: Dictionary in sch:
		if str(s["id"]) == "sch_armor_bone_chest":
			bone = s
	assert(str(bone.get("group", "")) == "Medium Armor" and bool(bone.get("marks", false)), "bone: %s" % bone)
	assert(store.auto_fill_schematic("sch_wp_pistol_d18", vault, "best_stat", 10)[0] != "", "Mk X fits 25 durasteel")
	assert(store.auto_fill_schematic("sch_wp_pistol_d18", [{"resource_id": "min_tatooine_durasteel", "amount": 4},
			{"resource_id": "gas_tibanna_pocket", "amount": 5}], "best_stat", 2)[0] == "", "Mk II takes 5 metal")
	_screen._on_click("group:+1", Vector2.ZERO)
	assert(_screen._group != "" and not _screen._filtered_schematics().is_empty(), "group picker")
	_screen.inventory = [{"id": 7, "def_id": "cloth_shirt_s04", "grade": 1, "color_json": "{\"dye\":\"index_color_1=5\"}"}]
	_screen._on_click("tab:dye", Vector2.ZERO)
	_screen._on_click("dyeitem:7", Vector2.ZERO)
	assert(int(_screen._dye_choice.get("index_color_1", -1)) == 5, "dye read back: %s" % _screen._dye_choice)
	assert(not _screen._dye_variables(_screen._dye_entry()["def"]).is_empty(), "the shirt's colors")
	_screen._on_click("tab:workbench", Vector2.ZERO)
	print("Stage 7 crafting store & workbench screen: OK")


func _process(delta: float) -> bool:
	_frames += 1
	if _started_at == 0:
		_started_at = Time.get_ticks_msec()
		_phase_at = _started_at
	_phase_frames += 1
	_phase_sec += delta
	match _phase:
		"screen":
			if _screen == null:
				quit(1)
				return true
			if _phase_frames == 2:  # (each tab drawn: the workbench, then the dyes)
				_screen._on_click("tab:dye", Vector2.ZERO)
			if _phase_frames < 4:
				return false
			_screen.queue_free()
			_start_session()
			_next("join")
		"join":
			var client: Object = _session.get_client()
			if client == null or not client.is_spawned() or client.get_workbenches().is_empty():
				if _gave_up(client) or Time.get_ticks_msec() - _phase_at > SPAWN_WAIT_MS:
					printerr("FAIL: client did not spawn with workbenches" + _status_note(client))
					_cleanup(1)
				return false
			var hub_ui: Node = _session.get("_hub_ui")
			assert(hub_ui.toggle_scanner(), "scanner did not turn on")
			assert(hub_ui.extract_scanner(client), "scanner extract failed")
			_next("city_blocked")
		"city_blocked":
			var client: Object = _session.get_client()
			var notice := str(client.get_player_status().get("notice", ""))
			if not notice.contains("Cannot extract"):
				# (A request sent as she spawns can reach the server before she's alive there: again.)
				if _phase_frames % 60 == 0:
					(_session.get("_hub_ui") as Object).extract_scanner(client)
				if Time.get_ticks_msec() - _phase_at > SYNC_WAIT_MS:
					printerr("FAIL: expected city extraction block notice, got '%s'" % notice)
					_cleanup(1)
				return false
			# The scanner's grid shows the same: too near buildings where she stands.
			var p: Vector3 = client.get_presented()["position"]
			var t0 := Time.get_ticks_usec()
			var blocked: PackedByteArray = client.no_extract_grid(p.x - 48.0, p.z - 48.0, 6.0, 17)
			var took := Time.get_ticks_usec() - t0
			if blocked.size() != 17 * 17 or blocked[8 * 17 + 8] == 0:
				printerr("FAIL: the scanner's no-extract grid doesn't block the city where she stands")
				_cleanup(1)
				return false
			print("Stage 7: no-extract grid in Mos Eisley: %d of 289 points blocked, %d us" % [blocked.count(1), took])
			_session.leave_session()
			_session.queue_free()
			_session = null
			_write_desert_hub()
			_start_session("hubs/stage7_desert_temp.ini")
			_next("desert_join")
		"desert_join":
			var client: Object = _session.get_client()
			if client == null or not client.is_spawned():
				if _gave_up(client) or Time.get_ticks_msec() - _phase_at > SPAWN_WAIT_MS:
					printerr("FAIL: client did not spawn in desert hub" + _status_note(client))
					_cleanup(1)
				return false
			# Extracting takes Surveying's licence (docs/PERKS.md): a level-1 perk, free.
			client.service(8, "survey_prospectors_scanner", 0, 0)
			_next("licensed")
		"licensed":
			var client: Object = _session.get_client()
			var licensed := false
			for p: Dictionary in client.get_professions():
				if str(p["id"]) == "surveying":
					licensed = "survey_prospectors_scanner" in (p.get("perks", []) as Array)
			if not licensed:
				if _phase_sec > 5.0:
					printerr("FAIL: the Survey Trainer didn't teach the licence")
					_cleanup(1)
				return false
			var hub_ui: Node = _session.get("_hub_ui")
			# Out in the desert the scanner's grid finds no buildings where she stands.
			var p: Vector3 = client.get_presented()["position"]
			var t0 := Time.get_ticks_usec()
			var blocked: PackedByteArray = client.no_extract_grid(p.x - 48.0, p.z - 48.0, 6.0, 17)
			var took := Time.get_ticks_usec() - t0
			if blocked.size() != 17 * 17 or blocked[8 * 17 + 8] != 0:
				printerr("FAIL: the scanner's no-extract grid blocks the open desert")
				_cleanup(1)
				return false
			print("Stage 7: no-extract grid in the desert: %d of 289 points blocked, %d us" % [blocked.count(1), took])
			assert(hub_ui.toggle_scanner(), "desert scanner did not turn on")
			assert(hub_ui.extract_scanner(client), "desert scanner extract failed")
			_next("extracted")
		"extracted":
			var client: Object = _session.get_client()
			var mats: Array = client.get_materials()
			if mats.is_empty():
				if _phase_sec > 10.0:
					printerr("FAIL: no materials arrived after extraction")
					_cleanup(1)
				return false
			var rid := str(mats[0]["resource_id"])
			# A spawn's class, its material (docs/HOUSING.md, Part 3), told to the client.
			var spawn := {}
			for r: Dictionary in client.get_known_resources():
				if str(r.get("id", "")) == rid:
					spawn = r
			if spawn.is_empty() or str(spawn.get("class_name", "")) == "":
				if _phase_sec > 10.0:
					printerr("FAIL: the extracted %s isn't a material the client knows" % rid)
					_cleanup(1)
				return false
			print("Stage 7: extracted %s (%s)" % [spawn["name"], spawn["category_label"]])
			_spawn_id = rid
			client.save_recipe_preset("Solo Preset", "sch_wp_pistol_d18", PackedStringArray([rid]), PackedStringArray(), 65)
			_next("preset")
		"preset":
			var client: Object = _session.get_client()
			var presets: Array = client.get_presets()
			if presets.is_empty():
				if _phase_sec > 5.0:
					printerr("FAIL: recipe preset did not sync")
					_cleanup(1)
				return false
			var hub_ui: Node = _session.get("_hub_ui")
			# The Material Vault: the inventory's second page (the B screen's gone).
			assert(hub_ui.toggle_inventory(client), "inventory did not open")
			(hub_ui.get("_inv_screen") as Object).emit_signal("vault_requested")
			var wb: Object = hub_ui.get("_workbench_screen")
			assert(wb.visible and (wb.materials as Array).size() >= 1 and (wb.presets as Array).size() >= 1)
			assert((wb.resources as Array).any(func(r: Dictionary) -> bool: return str(r.get("id", "")) == _spawn_id),
					"the workbench doesn't know the spawn")
			print("Stage 7 Mos Eisley crafting: OK (%d materials, %d presets)" % [
					client.get_materials().size(), presets.size()])
			_cleanup(0)
			return true
	return false


func _next(phase: String) -> void:
	_phase = phase
	_phase_frames = 0
	_phase_at = Time.get_ticks_msec()
	_phase_sec = 0.0


func _write_desert_hub() -> void:
	_desert_hub = ProjectSettings.globalize_path("res://hubs/stage7_desert_temp.ini")
	var f := FileAccess.open(_desert_hub, FileAccess.WRITE)
	f.store_string("[hub]\nName = Dune Camp\nSpawn = 3500 -5200\nSides = Rebellion, Empire\nBattlefield = ../battlefields/coruscant.ini\nResources = ../crafting/resources.ini\nSchematics = ../crafting/schematics.ini\n\n[recruiter]\nName = Desert Terminal\nPosition = 3500 -5300\nRadius = 4\n\n[workbench]\nName = Desert Workbench\nPosition = 3500 -5200\nRadius = 4\n\n[service]\nName = Survey Trainer\nType = trainer\nProfession = surveying\nPosition = 3500 -5200\nRadius = 6\n")
	f.close()


func _start_session(hub_path := "hubs/mos_eisley.ini") -> void:
	_db = ProjectSettings.globalize_path("res://stage7_crafting_temp.sqlite")
	_remove_db()
	GameSession.pending_config = {
		"bake": "imported_assets/terrain/tatooine" if FileAccess.file_exists("res://imported_assets/terrain/tatooine.json")
				else "imported_assets/terrain/tatooine_mos_eisley",
		"host": 0,
		"db": _db,
		"hub": hub_path,
		"name": "Stage7Crafter",
		"species": "human",
		"gender": "male",
		"appearance": "{}",
		"solo": true,
	}
	_session = (load("res://scenes/game_session.tscn") as PackedScene).instantiate() as GameSession
	root.add_child(_session)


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
	if _desert_hub != "" and FileAccess.file_exists(_desert_hub):
		DirAccess.remove_absolute(_desert_hub)
	quit(code)


# A client that has given up (timed out, disconnected or refused) won't spawn:
# no use waiting the rest out.
func _gave_up(client: Object) -> bool:
	return client != null and str(client.get_status()) in ["timed_out", "disconnected", "refused"]


func _status_note(client: Object) -> String:
	return " (after %.1f s, status=%s)" % [(Time.get_ticks_msec() - _started_at) / 1000.0,
			client.get_status() if client != null else "null"]
