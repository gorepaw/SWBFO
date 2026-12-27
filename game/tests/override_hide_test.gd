# Checks the Cosmetic Override's Hide toggle (bug report 318, game/ui/
# inventory_screen.gd): "we need a hide slot option in cosmetic override,
# like so i can hide my helm and other pieces of gear".
# 1. Every override slot has a Hide toggle, inside its slot, clear of its
#    [x] and of the slot's name, its label inside it, at UI Scale 50% to
#    125% in 1920x1080, 1366x768 and 1024x768; the gear panel has none.
# 2. A loadout from before (no appearance_hidden) hides nothing: the preview
#    (what core resolve_worn_models gives, through the store) shows the
#    Stormtrooper helmet.
# 3. Hide on the Helmet slot saves the loadout with it hidden; the slot
#    reads "(Hidden)" with its [x]; the preview draws no helmet, but still
#    the chestplate. Hide again shows it again.
# 4. Hiding wins over an override item (which stays in the slot); [x], or a
#    right-click, clears the slot to Empty, shown again.
# 5. A hidden Bodysuit: the bodysuit isn't drawn, the pieces are.
#
#   godot --headless --path game --script res://tests/override_hide_test.gd
extends SceneTree

const Bf2Art = preload("res://ui/bf2_art.gd")
const InventoryScreen = preload("res://ui/inventory_screen.gd")

const SIZES := [Vector2(1920, 1080), Vector2(1366, 768), Vector2(1024, 768)]
const SCALES := [0.5, 0.75, 1.0, 1.25]


# The screen's store: the real worn models (core resolve_worn_models, the
# catalog's items), and a fixed stats line.
class PreviewStore extends RefCounted:
	var real: Object

	func worn_models(species: String, gender: String, lo: Dictionary, items: Array) -> String:
		return str(real.worn_models(species, gender, lo, items))

	func compute_loadout_stats(_species: String, _lo: Dictionary, _inv: Array) -> Dictionary:
		return {"max_health": 420.0, "run_speed": 6.5, "max_energy": 100.0, "armor_class": "medium",
				"mitigation": 0.1, "mitigation_laser": 0.1, "mitigation_ballistic": 0.0, "mitigation_explosive": 0.0}


var _screen: InventoryScreen
var _failures: Array[String] = []
var _saved: Array = []  # [slot, loadout] as loadout_saved sent them


func _expect(ok: bool, what: String) -> void:
	if not ok:
		_failures.append(what)


func _initialize() -> void:
	_run.call_deferred()


# Paints once (tracing what's drawn) and returns the trace.
func _paint() -> Array:
	Bf2Art.text_trace = []
	_screen.queue_redraw()
	await process_frame
	await process_frame
	var trace: Array = Bf2Art.text_trace
	Bf2Art.text_trace = null
	return trace


func _region(id: String) -> Rect2:
	for reg: Dictionary in _screen._regions:
		if str(reg["id"]) == id:
			return reg["rect"]
	return Rect2()


func _slot_rect(slot: String) -> Rect2:
	for sr: Dictionary in _screen._slot_rects:
		if str(sr["slot"]) == slot:
			return sr["rect"]
	return Rect2()


# What the server would send back: the saved loadout, as the screen's list.
func _accept_save() -> void:
	if _saved.is_empty():
		return
	var lo: Dictionary = (_saved.back() as Array)[1]
	_screen.loadouts = [lo.duplicate(true)]


func _run() -> void:
	var art := Bf2Art.load_from("res://imported_assets/hud")
	if art == null:
		push_error("override_hide_test: missing hud art")
		quit(1)
		return
	var real: Object = ClassDB.instantiate("SwbfoCharacterStore")
	if real == null or real.load_catalog(ProjectSettings.globalize_path("res://items/swg_catalog.ini"),
			ProjectSettings.globalize_path("res://imported_assets/items")) != OK:
		push_error("override_hide_test: the catalog doesn't load")
		quit(1)
		return
	var store := PreviewStore.new()
	store.real = real

	_screen = InventoryScreen.new(art)
	_screen.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_screen.position = Vector2.ZERO
	root.add_child(_screen)
	_screen.store = store
	_screen.species = "human"
	_screen.gender = "male"
	_screen.catalog = real.get_catalog()
	_screen.inventory = [
		{"id": 1, "def_id": "armor_stormtrooper_helmet", "grade": 1, "mark": 0, "quantity": 1},
		{"id": 2, "def_id": "armor_stormtrooper_chest", "grade": 1, "mark": 0, "quantity": 1},
		{"id": 3, "def_id": "suit_rep_clone_p1", "grade": 1, "mark": 0, "quantity": 1},
		{"id": 4, "def_id": "armor_stormtrooper_helmet", "grade": 1, "mark": 0, "quantity": 1},
	]
	# (As a loadout from before hidden slots: no appearance_hidden at all.)
	_screen.loadouts = [{"slot_index": 0, "name": "Trooper", "primary_id": 0, "sidearm_id": 0, "secondary_id": 0,
			"gear_ids": {"helmet": 1, "chest": 2}, "appearance_ids": {}}]
	_screen.loadout_saved.connect(func(slot: int, lo: Dictionary) -> void: _saved.append([slot, lo.duplicate(true)]))
	_screen.size = SIZES[0]
	_screen.open_screen()

	# 1. The toggles' layout.
	for f: float in SCALES:
		Bf2Art.ui_factor = f
		for s: Vector2 in SIZES:
			_screen.size = s
			_screen._paperdoll_mode = "appearance"
			var trace := await _paint()
			var label := "%dx%d at %d%%" % [int(s.x), int(s.y), roundi(f * 100)]
			_expect(_screen._slot_rects.size() == InventoryScreen.APPEARANCE_SLOTS.size(),
					"%s: %d override slots drawn" % [label, _screen._slot_rects.size()])
			for pair: Array in InventoryScreen.APPEARANCE_SLOTS:
				var slot: String = pair[0]
				var hide := _region("apphide:" + slot)
				var r := _slot_rect(slot)
				_expect(hide != Rect2(), "%s: no Hide toggle on %s" % [label, slot])
				_expect(r.encloses(hide), "%s: %s's Hide toggle %s leaves its slot %s" % [label, slot, hide, r])
				var x := _region("unequip:app:" + slot)
				_expect(x == Rect2() or not x.intersects(hide), "%s: %s's Hide toggle covers its [x]" % [label, slot])
				for t: Dictionary in trace:
					var tr: Rect2 = t["rect"]
					if t["kind"] == "button" and str(t["text"]) == "Hide" and tr == hide:
						# (Inside the pill's caps, each half its height.)
						_expect(float(t["width"]) <= tr.size.x - tr.size.y,
								"%s: %s's \"Hide\" (%.1f px) is wider than its toggle %s" % [label, slot, t["width"], tr])
					elif t["kind"] == "text" and r.has_point(tr.get_center()) and tr.intersects(hide) \
							and absf(tr.get_center().y - hide.get_center().y) < hide.size.y * 0.5:
						# (The slot's name, on the toggle's line.)
						_expect(false, "%s: \"%s\" runs under %s's Hide toggle" % [label, t["text"], slot])
			_screen._paperdoll_mode = "gear"
			await _paint()
			for reg: Dictionary in _screen._regions:
				_expect(not str(reg["id"]).begins_with("apphide:"), "%s: a Hide toggle in the gear panel" % label)
	Bf2Art.ui_factor = 1.0
	_screen.size = SIZES[0]
	_screen._paperdoll_mode = "appearance"

	# 2. Nothing hidden in a loadout from before.
	_expect(InventoryScreen.hidden_looks(_screen._current_loadout()).is_empty(), "2. an old loadout hides nothing")
	var worn := _screen.preview_worn_csv()
	_expect(worn.contains("stormtrooper/helmet_m.gltf") and worn.contains("stormtrooper/chest_m.gltf"),
			"2. the preview shows the helmet and chestplate: %s" % worn)

	# 3. Hide the helmet.
	_screen._on_click("apphide:helmet", Vector2.ZERO)
	_expect(_saved.size() == 1 and int(_saved[0][0]) == 0, "3. Hide saves the loadout (%d saves)" % _saved.size())
	if _saved.size() == 1:
		var lo: Dictionary = _saved[0][1]
		_expect(InventoryScreen.hidden_looks(lo) == ["helmet"], "3. saved hidden: %s" % [lo.get("appearance_hidden")])
		_expect(lo.get("gear_ids") == {"helmet": 1, "chest": 2}, "3. the gear's unchanged: %s" % [lo.get("gear_ids")])
	worn = _screen.preview_worn_csv()  # (shown at once, before the server's copy comes back)
	_expect(not worn.contains("helmet") and worn.contains("stormtrooper/chest_m.gltf"),
			"3. the preview draws no helmet, still the chestplate: %s" % worn)
	_accept_save()
	var trace := await _paint()
	_expect(trace.any(func(t: Dictionary) -> bool: return t["kind"] == "text" and str(t["text"]) == "(Hidden)"),
			"3. the slot reads (Hidden)")
	_expect(_region("unequip:app:helmet") != Rect2(), "3. a hidden slot has its [x]")
	_expect(not _screen.preview_worn_csv().contains("helmet"), "3. still no helmet after the server's copy")
	_screen._on_click("apphide:helmet", Vector2.ZERO)
	_accept_save()
	_expect(InventoryScreen.hidden_looks(_screen._current_loadout()).is_empty() and
			_screen.preview_worn_csv().contains("stormtrooper/helmet_m.gltf"), "3. Hide again shows the helmet again")

	# 4. Hiding wins over an override item; [x] clears to Empty, shown again.
	_screen._try_equip_into(_screen.inventory[3], "helmet", true)
	_accept_save()
	_screen._on_click("apphide:helmet", Vector2.ZERO)
	_accept_save()
	var lo4 := _screen._current_loadout()
	_expect(int((lo4.get("appearance_ids", {}) as Dictionary).get("helmet", 0)) == 4 and
			InventoryScreen.hidden_looks(lo4) == ["helmet"], "4. hidden, the override item stays: %s" % [lo4])
	_expect(not _screen.preview_worn_csv().contains("helmet"), "4. hiding wins over the override's helmet")
	_screen._on_click("unequip:app:helmet", Vector2.ZERO)
	_accept_save()
	var lo4b := _screen._current_loadout()
	_expect((lo4b.get("appearance_ids", {}) as Dictionary).is_empty() and InventoryScreen.hidden_looks(lo4b).is_empty(),
			"4. [x] clears to Empty: %s" % [lo4b])
	_expect(_screen.preview_worn_csv().contains("stormtrooper/helmet_m.gltf"), "4. the gear's helmet shows again")
	_screen._on_click("apphide:back", Vector2.ZERO)
	_accept_save()
	_screen._unequip_slot("back", true)  # (what a right-click on the slot does, as [x])
	_accept_save()
	_expect(InventoryScreen.hidden_looks(_screen._current_loadout()).is_empty(), "4. right-click clears a hidden slot")

	# 5. A hidden bodysuit: the pieces show.
	_screen._try_equip_into(_screen.inventory[2], "full_body", true)
	_accept_save()
	_expect(_screen.preview_worn_csv().begins_with("override:"), "5. the bodysuit shows: %s" % _screen.preview_worn_csv())
	_screen._on_click("apphide:full_body", Vector2.ZERO)
	_accept_save()
	worn = _screen.preview_worn_csv()
	_expect(not worn.begins_with("override:") and worn.contains("stormtrooper/helmet_m.gltf"),
			"5. hidden, the pieces show instead: %s" % worn)

	if _failures.is_empty():
		print("override_hide_test: all passed")
		quit(0)
	else:
		for f: String in _failures:
			push_error("override_hide_test: " + f)
		print("override_hide_test: %d FAILED" % _failures.size())
		quit(1)
