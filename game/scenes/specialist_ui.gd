# Stage 12: the specialist and companion professions on the client. Owns the
# ability bar (HUD), the datapad (P), the bazaar (E at a bazaar terminal) and
# the field effects in the world, and turns keys into requests:
#
#   ability_1..10  use the active loadout's abilities, aimed with the crosshair
#                  (an ally, an enemy, a creature, or the ground it points at)
#   companion_command  one-key context ping: on an enemy, attack; on the
#                  ground, guard there; twice quickly, follow / recall
#   companion_summon   field the equipped companion (the datapad's Equip: the
#                  loadout's Companion Slot), else the first you can field; or store it
#   beacon_spawn   in a match, waiting to spawn: at your side's squad beacon
#   cancel_action  stops a performance or a channel (sampling)
#
#   var ui := SpecialistUI.new(); add_child(ui); ui.setup(layer, world, art, settings)
#   ui.update(client, camera, catalog, delta)          # every frame
#   if ui.handle_input(event, client, camera, spawn_loadout): return
class_name SpecialistUI
extends Node

const AbilityBar = preload("res://ui/ability_bar.gd")
const ClientLists = preload("res://scenes/client_lists.gd")  # the client's lists, built once a frame
const UiSounds = preload("res://audio/ui_sounds.gd")
const DatapadScreen = preload("res://ui/datapad_screen.gd")
const BazaarScreen = preload("res://ui/bazaar_screen.gd")
const FieldEffectsScript = preload("res://rendering/field_effects.gd")

const USE_ABILITY := 0
const SUMMON := 1
const DISMISS := 2
const COMMAND := 3
const CANCEL_ACTION := 26
const MODE_NAMES := ["Following", "Attacking", "Guarding"]
# Salvaging's and harvesting's channels (salvage_channel in specialist.h):
# their progress bar's label (wreck_channel, droid_channel, creature_channel).
const HELD_CHANNELS := {"salvage_site": "Salvaging the wreck", "salvage_body": "Salvaging", "harvest_body": "Harvesting"}
const ABILITY_KEYS := 10
const DOUBLE_TAP := 0.35
const READY_TICK_MIN := 3.0  # s: an ability cooling down this long ticks when it's ready (UiSounds)
const TOUCH_RANGE := 3.0  # an ability with no Range reaches this far (server_specialists.cpp's touch_range)
# How far an ally ability looks along the crosshair for an ally (_aim's reach:
# 25 m past it), whatever its range: one aimed at past its range is "too
# far", not passed over for the user, so the bar shows what a key will do.
const ALLY_REACH := 40.0
# The ally an ally ability is aimed at stays aimed at while the crosshair is
# within this wider cone of them (off-axis: at least STICK_MIN m, or STICK_SLOPE
# of the distance), not only the narrow one that picks them, so one strafing
# past doesn't slip out from under a heal. Off the wide cone too: the user again.
const ALLY_STICK_MIN := 2.5
const ALLY_STICK_SLOPE := 0.18
const BOOK_PATH := "professions/specialists.ini"
# Profession levels from experience come from professions.ini's [curve], through
# a SwbfoCharacterStore that has loaded it (game_session sets it). A copy of the
# curve kept here went stale when the curve was lengthened 8x and showed level 25
# as about 77; with no store (tools, tests) every profession reads level 1.
var professions_store: Object = null

signal screen_opened
signal datapad_opened  # (the status panel's Datapad light: what waited for it is put out)
signal screen_closed
signal waypoint_requested(position: Vector3, name: String)  # a vendor found through the bazaar (H9)
signal city_page_requested(hall: int, city: String)  # a Civic Office robe's (docs/TAILORING.md)

const BLINDED := 1 << 8  # effect_flag::blinded
var _blind: ColorRect
var _bar: AbilityBar
var covered := false  # a full screen is open over the game (inventory, a terminal, the menu): no bar under it
var prompt_up := false  # the hub's "Press E to ..." bar is showing: "Performing" goes above it
# The resource scanner is out (bug report 149): no slots, the companion's
# frame small at the left; `scanner_top`, where its panels begin (pixels; 0:
# not drawn), the hints going over them. AbilityBar.scanning.
var scanning := false
var scanner_top := 0.0
# The player's status stack at the bottom left (BattleUI.status_stack: pixels; empty: none): the
# companions' frames stand over it (bug report 256).
var status_stack := Rect2()
# What the buffs' rows stay right of and left of (AbilityBar.keep_left/right).
var keep_left: Array[Rect2] = []
var keep_right: Array[Rect2] = []
var _datapad: DatapadScreen
var _bazaar: BazaarScreen
var _field: FieldEffectsScript
var _settings: RefCounted
var _client: Object
var _book := {}
var _spec := {}
var _cooling := {}  # ability id -> true while it cools down (for its ready tick)
var _revision := -1
var _synced_at := 0.0     # when the last sync arrived (cooldowns count down from it)
var _channel_seen := ""    # the channel under way when last drawn
var _channel_total := 1.0  # ...and how long it was when it began (a wreck's has no ability)
var _channel_left := 0.0    # ...and its time left when last drawn (a jump back up: the same one begun again)
var _clock := 0.0
var _last_command := -10.0
var _hint := ""
var _told_equip := false  # the summon key's "no companion equipped" said once (bug report 302)
var _hint_time := 0.0
var _ally_lock := 0  # the ally an ally ability is aimed at (_aim's sticky pick), 0 none
var _catalog: Array = []


func setup(layer: CanvasLayer, world_root: Node3D, art: RefCounted, settings: RefCounted) -> void:
	_settings = settings
	_field = FieldEffectsScript.new(world_root)
	if art == null:
		return
	var objective: Texture2D = art.texture("hud_objective_icon")
	if objective != null:
		var chevron := AtlasTexture.new()
		chevron.atlas = objective
		chevron.region = Rect2(8, 1, 48, 22)  # its top chevron (as hub_ui's over creatures)
		_field.chevron = chevron
	_field.font = art.godot_font("gamefont_small")
	_bar = AbilityBar.new(art)
	layer.add_child(_bar)
	_datapad = DatapadScreen.new(art)
	_datapad.visible = false
	_datapad.request.connect(_on_request)
	_datapad.bar_edit.connect(_on_bar_edit)
	_datapad.closed.connect(close_screens)
	_datapad.city_page_requested.connect(func(hall: int, city: String) -> void:
		close_screens()
		city_page_requested.emit(hall, city))
	layer.add_child(_datapad)
	_bazaar = BazaarScreen.new(art)
	_bazaar.visible = false
	_bazaar.request.connect(_on_request)
	_bazaar.waypoint.connect(func(at: Vector3, name: String) -> void: waypoint_requested.emit(at, name))
	_bazaar.closed.connect(close_screens)
	layer.add_child(_bazaar)


# Which ability is on each of the bar's ten keys. `layout` is the player's
# choice per key: an ability's id, "" (the key fills itself) or "-" (left
# empty). A key whose ability isn't in the kit (another loadout's) fills
# itself too. The keys that fill themselves take the kit's abilities that are
# neither placed nor in `off` (taken off the bar), in the kit's order. Returns
# ten ids, "" for an empty key.
static func resolve_bar(layout: Array, kit_ids: Array, off: Array) -> Array:
	var bar := []
	var placed := {}
	for i in ABILITY_KEYS:
		var id := str(layout[i]) if i < layout.size() else ""
		if id != "" and id != "-" and kit_ids.has(id) and not placed.has(id):
			placed[id] = true
			bar.append(id)
		else:
			bar.append("-" if id == "-" else "")
	var next := 0
	for i in ABILITY_KEYS:
		if bar[i] != "":
			if bar[i] == "-":
				bar[i] = ""
			continue
		while next < kit_ids.size() and (placed.has(kit_ids[next]) or off.has(kit_ids[next])):
			next += 1
		if next < kit_ids.size():
			bar[i] = kit_ids[next]
			placed[kit_ids[next]] = true
	return bar


# The layout after the player puts `ability` on key `slot` (0..9), or takes it
# off the bar (slot -1), or (ability "") sets the whole bar back to filling
# itself. Returns {"layout": [...], "off": [...]}.
static func edit_bar(layout: Array, off: Array, kit_ids: Array, ability: String, slot: int) -> Dictionary:
	if ability == "":
		return {"layout": [], "off": []}
	var now := resolve_bar(layout, kit_ids, off)
	# Start from what the bar shows, so what the player didn't touch stays put
	# (a key that filled itself becomes theirs once they rearrange the bar).
	var out := []
	for i in ABILITY_KEYS:
		out.append(now[i] if now[i] != "" else ("-" if layout.size() > i and str(layout[i]) == "-" else ""))
	var kept_off := off.duplicate()
	for i in ABILITY_KEYS:
		if out[i] == ability:
			out[i] = "-"
	if slot >= 0 and slot < ABILITY_KEYS:
		out[slot] = ability
		kept_off.erase(ability)
	elif not kept_off.has(ability):
		kept_off.append(ability)
	return {"layout": out, "off": kept_off}


func _kit_ids() -> Array:
	var ids := []
	for e: Dictionary in _spec.get("abilities", []):
		ids.append(str(e["id"]))
	return ids


# The ten keys' abilities now (resolve_bar with the player's layout).
func bar_ids() -> Array:
	var layout: Array = _settings.bar_layout if _settings != null and "bar_layout" in _settings else []
	var off: Array = _settings.bar_off if _settings != null and "bar_off" in _settings else []
	return resolve_bar(layout, _kit_ids(), off)


func _on_bar_edit(ability: String, slot: int) -> void:
	if _settings == null or not "bar_layout" in _settings:
		return
	var edited := edit_bar(_settings.bar_layout, _settings.bar_off, _kit_ids(), ability, slot)
	_settings.bar_layout = edited["layout"]
	_settings.bar_off = edited["off"]
	_settings.save_file()
	if _datapad != null:
		_datapad.bar_ids = bar_ids()


# Whether the active loadout's worn gear gives a trade garb effect
# (docs/TAILORING.md; the item def's "garb").
func _wears_garb(client: Object, garb: String) -> bool:
	var active := int(client.get_player_status().get("active_loadout", 0))
	var worn := {}
	for lo: Dictionary in client.get_character_loadouts():
		if int(lo.get("slot_index", -1)) == active:
			for v: Variant in (lo.get("gear_ids", {}) as Dictionary).values():
				worn[int(v)] = true
	var defs := {}
	for inst: Dictionary in client.get_inventory():
		if worn.has(int(inst.get("id", 0))):
			defs[str(inst.get("def_id", ""))] = true
	if defs.is_empty():
		return false
	for d: Dictionary in _catalog:
		if defs.has(str(d.get("id", ""))) and str(d.get("garb", "")) == garb:
			return true
	return false


# How near a Musician's song is (FieldEffects.song_nearness): 0..1.
func song_nearness(at: Vector3) -> float:
	return _field.song_nearness(at) if _field != null else 0.0


func has_ui() -> bool:
	return (_datapad != null and _datapad.visible) or (_bazaar != null and _bazaar.visible)


func close_screens() -> void:
	var was := has_ui()
	if _datapad != null:
		_datapad.visible = false
	if _bazaar != null:
		_bazaar.visible = false
	if was:
		screen_closed.emit()


# The Galactic Bazaar's screen closed if it's open (a city battle has put
# its terminal away: hub_ui.close_war_screens). True if it was.
func close_bazaar() -> bool:
	if _bazaar == null or not _bazaar.visible:
		return false
	_bazaar.visible = false
	if not has_ui():
		screen_closed.emit()
	return true


func _on_request(action: int, id: String, target: int, position: Vector3, amount: int, item_id: int, text: String) -> void:
	if _client != null:
		_client.specialist(action, id, target, position, amount, item_id, text)


func _say(text: String) -> void:
	_hint = text
	_hint_time = 3.0


func _level_for(xp: int) -> int:
	if professions_store == null:
		return 1
	return int(professions_store.profession_level(xp).get("level", 1))


func _levels(client: Object) -> Dictionary:
	var out := {}
	for p: Dictionary in client.get_professions():
		out[str(p["id"])] = _level_for(int(p.get("xp", 0)))
	return out


func _perks(client: Object) -> Array:
	var out: Array = []
	for p: Dictionary in client.get_professions():
		out.append_array(p.get("perks", []))
	return out


func _own(client: Object) -> Dictionary:
	return client.get_presented() if client.is_spawned() else {}


func _positions(client: Object) -> Dictionary:
	var out := {}
	var own := _own(client)
	if not own.is_empty():
		out[client.get_entity_id()] = own["position"]
	for r: Dictionary in ClientLists.of(client, &"get_remotes"):
		out[int(r["id"])] = r["position"]
	return out


func _cooldown_left(entry: Dictionary) -> float:
	return maxf(0.0, float(entry.get("cooldown", 0.0)) - (_clock - _synced_at))


func update(client: Object, camera: Camera3D, catalog: Array, delta: float) -> void:
	_client = client
	_catalog = catalog
	_clock += delta
	_hint_time = maxf(0.0, _hint_time - delta)
	if client == null or not client.has_method("get_specialist"):
		return
	if _book.is_empty():
		var path := ProjectSettings.globalize_path("res://" + BOOK_PATH)
		if FileAccess.file_exists("res://" + BOOK_PATH):
			_book = client.get_specialist_book(path)
	_spec = client.get_specialist()
	if int(_spec.get("revision", -1)) != _revision:
		_revision = int(_spec.get("revision", -1))
		_synced_at = _clock
	var abilities: Dictionary = _book.get("abilities", {})
	var spawned: bool = client.is_spawned()
	if _field != null:
		_field.update(client.get_field() if spawned else {}, _positions(client), client.get_entity_id(), delta)
	if _bar == null:
		return
	# The bar: the player's ten keys (empty ones drawn as empty slots, up to
	# the last one in use), with their keys and cooldowns.
	var slots: Array = []
	var chosen := bar_ids()
	var last := -1
	var ally_ability := false
	for i in ABILITY_KEYS:
		if chosen[i] != "":
			last = i
			ally_ability = ally_ability or str((abilities.get(str(chosen[i]), {}) as Dictionary).get("target", "")) == "ally"
	# With an ally ability on the bar, whom the crosshair is on (as _use picks):
	# each such slot says whom its key reaches, and the ally is marked.
	var ally_aim := {}
	if ally_ability and spawned and camera != null and str(client.get_presented().get("life", "")) == "alive":
		ally_aim = _aim(client, camera, "ally", ALLY_REACH, false)
	else:
		_ally_lock = 0
	_bar.ally_mark = {}
	var aimed: Dictionary = ally_aim.get("remote", {})
	if not aimed.is_empty():
		var chest: Vector3 = (aimed["position"] as Vector3) + Vector3(0, 1.0, 0)
		if not camera.is_position_behind(chest):
			_bar.ally_mark = {"at": camera.unproject_position(chest), "name": str(aimed.get("name", "")),
					"health": float(aimed.get("health", 1.0)) / maxf(1.0, float(aimed.get("max_health", 1.0))),
					"down": not bool(aimed.get("alive", true))}
	for i in last + 1:
		var key := _key_name("ability_%d" % (i + 1))
		var entry := _kit_entry(str(chosen[i]))
		if entry.is_empty():
			slots.append({"key": key, "name": "", "cooldown": 0.0, "total": 1.0})
			continue
		var a: Dictionary = abilities.get(str(entry["id"]), {})
		var slot := {"key": key, "id": str(entry["id"]), "name": str(a.get("name", entry["id"])),
				"cooldown": _cooldown_left(entry), "total": float(a.get("cooldown", 1.0))}
		# A long cooldown running out ticks (a short one would tick all fight).
		if float(slot["cooldown"]) > 0.05:
			_cooling[slot["id"]] = true
		elif _cooling.erase(slot["id"]) and float(slot["total"]) >= READY_TICK_MIN:
			UiSounds.play(&"ability_ready")
		if str(a.get("target", "")) == "ally" and not ally_aim.is_empty():
			slot["aim"] = _ally_target(client, a, ally_aim)
		slots.append(slot)
	_bar.slots = slots
	var effects: Array = []
	for e: Dictionary in _spec.get("effects", []):
		var left := float(e.get("remaining", 0.0)) - (_clock - _synced_at)
		if left > 0:
			# (All of it: the bar shows what it does, bug report 127.)
			var shown := e.duplicate()
			shown["remaining"] = left
			shown["debuff"] = (int(e.get("flags", 0)) & 1) != 0
			effects.append(shown)
	_bar.effects = effects
	# A flashbang: the screen white, fading out over its last second.
	var blind := 0.0
	for e: Dictionary in _spec.get("effects", []):
		if int(e.get("flags", 0)) & BLINDED:
			blind = maxf(blind, float(e.get("remaining", 0.0)) - (_clock - _synced_at))
	_blind_overlay().color = Color(1, 1, 1, clampf(blind, 0.0, 1.0))
	_bar.performing = bool(_spec.get("performing", false))
	_bar.prompt_up = prompt_up
	_bar.scanning = scanning
	_bar.cover_top = scanner_top
	_bar.status_stack = status_stack
	_bar.keep_left = keep_left
	_bar.keep_right = keep_right
	# The fielded companions (two with The Pack or a Droid Commander): each's health from the snapshot.
	var companion := {}
	var companion2 := {}
	var pet := int(_spec.get("companion_entity", 0))
	if pet != 0:
		companion = _pet_frame(client, pet, int(_spec.get("active_companion", 0)))
		var second := int(_spec.get("second_entity", 0))
		if second != 0:
			companion2 = _pet_frame(client, second, int(_spec.get("second_companion", 0)))
		if companion.is_empty():
			companion = companion2
			companion2 = {}
	elif float(_spec.get("companion_cooldown", 0.0)) > 0:
		# (Bug report 66: only while time is left. The last snapshot's wait runs
		# out here before the next one comes, and an empty frame was left.)
		var left := float(_spec["companion_cooldown"]) - (_clock - _synced_at)
		if left > 0.0:
			companion = {"name": "", "cooldown": left}
	_bar.companion = companion
	_bar.companion2 = companion2
	var channel := str(_spec.get("channel", ""))
	if channel != "":
		var left := maxf(0.0, float(_spec.get("channel_remaining", 0.0)) - (_clock - _synced_at))
		# As long as it was when it began (a perk's shorter channel, a wreck
		# mission's): measured against the ability's own time, a shortened
		# one started part full. The same one again (a second sample) starts
		# over when its time left jumps back up.
		if channel != _channel_seen or left > _channel_left + 0.25:
			_channel_seen = channel
			_channel_total = maxf(0.1, float(_spec.get("channel_remaining", 1.0)))
		_channel_left = left
		# Every channel holds you still (held_channel in specialist.h): its
		# name and the key that stops it (channel_label).
		var label := channel_label(channel, abilities, _key_name("cancel_action"))
		_bar.channel = {"name": label, "progress": 1.0 - left / _channel_total, "left": left}
	else:
		_channel_seen = ""
		_channel_left = 0.0
		_bar.channel = {}
	var hint := _hint if _hint_time > 0 else ""
	if hint == "" and _beacon_ready(client):
		hint = "Press %s to spawn at your squad's beacon" % _key_name("beacon_spawn")
	_bar.hint = hint
	_bar.visible = spawned and not covered \
			and (not slots.is_empty() or not companion.is_empty() or not effects.is_empty() or hint != "" \
				or not (_bar.channel as Dictionary).is_empty())
	_bar.queue_redraw()
	if _datapad.visible:
		_fill_datapad(client)
		_datapad.step_structures(client, delta)
		_datapad.queue_redraw()
	if _bazaar.visible:
		_fill_bazaar(client)
		_bazaar.queue_redraw()


# The companion's frame on screen as last drawn (pixels), for the scanner's
# panels to keep clear of (bug report 149); empty when none is shown.
func pet_rect() -> Rect2:
	if _bar == null or not _bar.is_visible_in_tree() or _bar.companion.is_empty():
		return Rect2()
	return _bar.pet_rect


# How far down the buffs reach into the top middle (pixels; 0: they don't), for
# Battlefront's target readout to go under.
func effects_cover() -> float:
	return _bar.effects_cover if _bar != null and _bar.is_visible_in_tree() else 0.0


# A companion's frame: its name, health and what it's doing, from the remotes (`entity`) and its
# record (`record`, for its given name); empty when it isn't in the snapshot.
func _pet_frame(client: Object, entity: int, record: int) -> Dictionary:
	for r: Dictionary in ClientLists.of(client, &"get_remotes"):
		if int(r["id"]) != entity:
			continue
		var name := ""
		for c: Dictionary in _spec.get("companions", []):
			if int(c["id"]) == record:
				name = str(c.get("name", ""))
		return {"name": name if name != "" else str(r.get("name", "Companion")),
				"health": float(r.get("health", 0.0)), "max_health": float(r.get("max_health", 1.0)),
				"mode": "%s  (%s: command, %s: store)" % [MODE_NAMES[clampi(int(_spec.get("companion_mode", 0)), 0, 2)],
						_key_name("companion_command"), _key_name("companion_summon")]}
	return {}


# Which companion the companion_summon key fields (bug report 302): the
# active loadout's equipped one (its Companion Slot, the datapad's Equip),
# else, out of a match, the first one your levels can field (its kind's level
# and its Mk's, as summon_companion checks). In a match, 0: the server sends
# the loadout's. {id, name, fallback (none equipped), blocked (none equipped
# and none can be fielded: why the first can't, e.g. "a Kreetle needs Creature
# Handler 1"; id the first's, for the server to say yes or no)}.
static func summon_choice(spec: Dictionary, book: Dictionary, levels: Dictionary, in_match: bool) -> Dictionary:
	var out := {"id": int(spec.get("companion_slot", 0)), "name": "", "fallback": false, "blocked": ""}
	var list: Array = spec.get("companions", [])
	if int(out["id"]) != 0 or in_match or list.is_empty():
		return out
	out["fallback"] = true
	var templates: Dictionary = book.get("companions", {})
	var first_why := ""
	for c: Dictionary in list:
		var tpl: Dictionary = templates.get(str(c.get("template", "")), {})
		var droid := str(tpl.get("kind", "")) == "droid"
		var skill := "Droid Operations" if droid else "Creature Handler"
		var level := int(levels.get("droid_operations" if droid else "creature_handler", 0))
		var given := str(c.get("name", ""))
		var why := ""
		if level < int(tpl.get("level", 0)):
			why = "a %s needs %s %d" % [str(tpl.get("name", c.get("template", "companion"))), skill, int(tpl.get("level", 0))]
		elif level < clampi(int(c.get("mark", 0)), 0, 10) * 10:
			why = "%s (Mk %d) needs %s %d" % [given, int(c.get("mark", 0)), skill, clampi(int(c.get("mark", 0)), 0, 10) * 10]
		if why == "":
			out["id"] = int(c["id"])
			out["name"] = given if given != "" else str(tpl.get("name", "your companion"))
			return out
		if first_why == "":
			first_why = why
	out["id"] = int((list[0] as Dictionary)["id"])
	out["blocked"] = first_why
	return out


func _key_name(action: String) -> String:
	if _settings == null:
		return ""
	var bound: Variant = (_settings.get("bindings") as Dictionary).get(action, null)
	if bound is int:
		return OS.get_keycode_string(int(bound))
	return str(bound) if bound != null else ""


# A channel's progress bar label (admin request 259): every channel holds
# you still, so each says the key that stops it. Salvaging and harvesting
# are named here (HELD_CHANNELS); an ability's by its ChannelName
# ("Scouting"), else its Name.
static func channel_label(channel: String, abilities: Dictionary, stop_key: String) -> String:
	var title := str(HELD_CHANNELS.get(channel, ""))
	if title == "":
		var ability: Dictionary = abilities.get(channel, {})
		title = str(ability.get("channel_name", ""))
		if title == "":
			title = str(ability.get("name", channel))
	return "%s (%s to stop)" % [title, stop_key] if stop_key != "" else title


func _at_artisan_terminal(client: Object) -> bool:
	if not client.is_spawned() or not client.has_method("get_mission_terminals"):
		return false
	var own: Vector3 = client.get_presented()["position"]
	for t: Dictionary in client.get_mission_terminals():
		var at: Vector3 = t["position"]
		if str(t.get("kind", "")) == "artisan" and Vector2(own.x - at.x, own.z - at.z).length() <= float(t["radius"]) + 1.5:
			return true
	return false


func _beacon_ready(client: Object) -> bool:
	if client.get_match().is_empty() or not client.is_spawned():
		return false
	if str(client.get_presented().get("life", "")) != "waiting":
		return false
	for d: Dictionary in client.get_field().get("deployables", []):
		if str(d["kind"]) == "spawn_beacon" and bool(d.get("friendly", false)):
			return true
	return false


func _equipped(client: Object) -> Dictionary:
	var out := {}
	for lo: Dictionary in client.get_character_loadouts():
		for key in ["primary_id", "sidearm_id", "secondary_id"]:
			out[int(lo.get(key, 0))] = true
		for id: Variant in (lo.get("gear_ids", {}) as Dictionary).values():
			out[int(id)] = true
		for id: Variant in (lo.get("appearance_ids", {}) as Dictionary).values():
			out[int(id)] = true
	out.erase(0)
	return out


# A full-screen white over everything (the HUD too), for a flashbang.
func _blind_overlay() -> ColorRect:
	if _blind == null:
		var layer := CanvasLayer.new()
		layer.layer = 90
		add_child(layer)
		_blind = ColorRect.new()
		_blind.set_anchors_preset(Control.PRESET_FULL_RECT)
		_blind.mouse_filter = Control.MOUSE_FILTER_IGNORE
		_blind.color = Color(1, 1, 1, 0)
		layer.add_child(_blind)
	return _blind


func _fill_datapad(client: Object) -> void:
	var own := _own(client)
	_datapad.spec = _spec
	_datapad.book = _book
	_datapad.items = client.get_inventory()
	_datapad.catalog = _catalog
	_datapad.levels = _levels(client)
	_datapad.perks = _perks(client)
	_datapad.bar_ids = bar_ids()
	_datapad.key_names = {}
	for i in ABILITY_KEYS:
		_datapad.key_names["ability_%d" % (i + 1)] = _key_name("ability_%d" % (i + 1))
	_datapad.key_names["companion_summon"] = _key_name("companion_summon")
	_datapad.civic_hall = 0
	if own.is_empty():
		return
	var at: Vector3 = own["position"]
	# A Civic Office robe: the hall of the city you stand in (a hall stands
	# at its city's middle).
	if _wears_garb(client, "civic_office"):
		for c: Dictionary in client.get_cities():
			var mid: Vector3 = c["position"]
			if Vector2(at.x - mid.x, at.z - mid.z).length() > float(c["radius"]):
				continue
			for s: Dictionary in client.get_structures():
				var p: Vector3 = s["position"]
				if Vector2(p.x - mid.x, p.z - mid.z).length() < 1.0:
					_datapad.civic_hall = int(s["id"])
					_datapad.civic_city = str(c["name"])
			if _datapad.civic_hall > 0:
				break
	# Players within 10 m, to ask a slice of.
	var nearby: Array = []
	for r: Dictionary in client.get_remotes():
		if int(r.get("actor_kind", 0)) == 0 and int(r.get("look", 0)) == 0 and str(r.get("name", "")) != "" \
				and (r["position"] as Vector3).distance_to(at) <= 10.0:
			nearby.append(str(r["name"]))
	_datapad.nearby = nearby


func _fill_bazaar(client: Object) -> void:
	_bazaar.spec = _spec
	_bazaar.items = client.get_inventory()
	_bazaar.catalog = _catalog
	_bazaar.store = professions_store  # (a listing's sockets and tooltip: docs/AUGMENTS.md)
	_bazaar.equipped = _equipped(client)
	var status: Dictionary = client.get_player_status()
	_bazaar.credits = int(status.get("credits", 0))
	_bazaar.admin = bool(status.get("admin", false))  # (docs/GM.md)
	_bazaar.gm = bool(status.get("gm", false))
	_bazaar.merchant_level = int(_levels(client).get("merchant", 0))
	_bazaar.merchant_perks = []
	for p: Dictionary in client.get_professions():
		if str(p.get("id", "")) == "merchant":
			_bazaar.merchant_perks = p.get("perks", [])


# What the crosshair points at: the nearest fitting entity along it (within
# `reach`; `remote`, its entry in the client's list), and the ground it meets
# (with_ground false: not looked for, ZERO).
func _aim(client: Object, camera: Camera3D, target: String, reach: float, with_ground := true) -> Dictionary:
	var from := camera.global_position
	var dir := -camera.global_basis.z
	var ground := Vector3.ZERO
	if with_ground:
		var far := from + dir * maxf(reach + 30.0, 60.0)
		var t := float(client.raycast(from, far))
		ground = from.lerp(far, t) if t >= 0 else far
	var own := _own(client)
	var own_team := int(own.get("team", -1))
	var in_match: bool = not client.get_match().is_empty()
	var own_side := -1 if in_match else int(client.get_player_status().get("pvp_side", -1))
	var best_id := 0
	var best_along := INF
	var best := {}
	var locked := {}  # the sticky ally, still in the wide cone
	# (A fallen ally: only for one who brings them back, a Doctor's Defibrillator.)
	var revives := target == "ally" and _perks(client).has("doc_perk_defibrillator")
	for r: Dictionary in ClientLists.of(client, &"get_remotes"):
		if not bool(r.get("alive", true)) and not revives:
			continue
		var kind := int(r.get("actor_kind", 0))
		var team := int(r.get("team", -1))
		var fits := false
		match target:
			"ally":
				fits = kind == 0 and (team == own_team if in_match else not _pvp_foe(own_side, r))
			"enemy":
				fits = (in_match and kind == 0 and team != own_team) or (not in_match and (kind == 2 or kind == 3)) \
						or (not in_match and kind == 0)
			"creature":
				fits = kind == 2
		if not fits:
			continue
		var p: Vector3 = (r["position"] as Vector3) + Vector3(0, 1.0, 0)
		var along := (p - from).dot(dir)
		if along <= 0 or along > reach + 25.0:
			continue
		var off := (from + dir * along).distance_to(p)
		if target == "ally" and int(r["id"]) == _ally_lock and off <= maxf(ALLY_STICK_MIN, along * ALLY_STICK_SLOPE):
			locked = r
		if off <= maxf(1.0, along * 0.06) and along < best_along:
			best_along = along
			best_id = int(r["id"])
			best = r
	if target == "ally":
		# The locked ally wins over anyone else the crosshair crosses: switching
		# takes looking off them first.
		if not locked.is_empty():
			best = locked
			best_id = int(locked["id"])
		_ally_lock = best_id
	return {"entity": best_id, "ground": ground, "remote": best}


# The open world: whether remote `r` is one we may fight (both flagged for
# PvP, for other sides: a city battle's, docs/CITY_BATTLES.md), so no ally
# (the server refuses to heal or buff them).
static func _pvp_foe(own_side: int, r: Dictionary) -> bool:
	var side := int(r.get("pvp_side", -1))
	return own_side >= 0 and side >= 0 and side != own_side


# Whom an ally ability (book entry `a`) would reach, from `aim` (_aim's for
# "ally"): {label, tone} for its slot. No one aimed at: the user ("self");
# one beyond its reach (the server's: its Range, or touch range, and half a
# meter): "far".
func _ally_target(client: Object, a: Dictionary, aim: Dictionary) -> Dictionary:
	var r: Dictionary = aim.get("remote", {})
	if r.is_empty():
		return {"label": "You", "tone": "self"}
	var own := _own(client)
	var reach := float(a.get("range", 0.0))
	if reach <= 0.0:
		reach = TOUCH_RANGE
	var at: Vector3 = r["position"]
	var from: Vector3 = own.get("position", at)
	if Vector2(at.x - from.x, at.z - from.z).length() > reach + 0.5:
		return {"label": "Too far", "tone": "far", "reach": reach}
	return {"label": str(r.get("name", "Ally")), "tone": "ally"}


func _kit_entry(id: String) -> Dictionary:
	if id == "":
		return {}
	for e: Dictionary in _spec.get("abilities", []):
		if str(e["id"]) == id:
			return e
	return {}


func _use(client: Object, camera: Camera3D, index: int) -> void:
	if not _try_use(client, camera, index):
		UiSounds.play(&"refused")


# Sends the ability on key `index` if it can go; false (and says why) if not.
func _try_use(client: Object, camera: Camera3D, index: int) -> bool:
	var entry := _kit_entry(str(bar_ids()[index]))
	if entry.is_empty():
		_say("Nothing on that key: choose abilities in the datapad (%s)" % _key_name("datapad"))
		return false
	var a: Dictionary = (_book.get("abilities", {}) as Dictionary).get(str(entry["id"]), {})
	if _cooldown_left(entry) > 0.05:
		_say("%s: %ds" % [str(a.get("name", entry["id"])), ceili(_cooldown_left(entry))])
		return false
	# A Force power without the Force for it (docs/JEDI.md, J5: its cost, the pool's own bar).
	var cost := float(a.get("force", 0.0))
	if cost > 0.0 and float(_own(client).get("force", 0.0)) + 0.001 < cost:
		_say("%s: not enough Force" % str(a.get("name", entry["id"])))
		return false
	var target := str(a.get("target", "self"))
	var reach := maxf(3.0, float(a.get("range", 0.0)))
	if target == "ally":
		reach = maxf(reach, ALLY_REACH)
	var aim := _aim(client, camera, target, reach) if camera != null else {"entity": 0, "ground": Vector3.ZERO}
	if (target == "enemy" or target == "creature") and int(aim["entity"]) == 0:
		_say("%s: aim at %s" % [str(a.get("name", "")), "an enemy" if target == "enemy" else "a creature"])
		return false
	if target == "ally":
		# (The crosshair on an ally beyond its reach: said, not sent. Off
		# everyone, it's the user's.)
		var whom := _ally_target(client, a, aim)
		if str(whom["tone"]) == "far":
			_say("%s: %s is too far (%d m)" % [str(a.get("name", "")), str((aim["remote"] as Dictionary).get("name", "Ally")),
					roundi(float(whom["reach"]))])
			return false
	client.specialist(USE_ABILITY, str(entry["id"]), int(aim["entity"]), aim["ground"], 0, 0, "")
	return true


func _command(client: Object, camera: Camera3D) -> void:
	if int(_spec.get("companion_entity", 0)) == 0:
		_say("No companion fielded (%s)" % _key_name("companion_summon"))
		return
	if _clock - _last_command < DOUBLE_TAP:
		client.specialist(COMMAND, "", 0, Vector3.ZERO, 0, 0, "")  # follow / recall
		_say("Companion: follow")
		_last_command = -10.0
		return
	_last_command = _clock
	var aim := _aim(client, camera, "enemy", 80.0)
	if int(aim["entity"]) != 0:
		client.specialist(COMMAND, "", int(aim["entity"]), Vector3.ZERO, 1, 0, "")
		_say("Companion: attack")
	else:
		client.specialist(COMMAND, "", 0, aim["ground"], 2, 0, "")
		_say("Companion: guard there (twice quickly: follow)")


func handle_input(event: InputEvent, client: Object, camera: Camera3D, spawn_loadout := 0) -> bool:
	if client == null or not client.has_method("get_specialist"):
		return false
	var pressed := func(action: String) -> bool:
		return InputMap.has_action(action) and event.is_action_pressed(action) and not event.is_echo()
	var escape: bool = event is InputEventKey and event.pressed and not event.echo \
			and (event as InputEventKey).physical_keycode == KEY_ESCAPE
	if has_ui():
		if escape or pressed.call("datapad") or (_bazaar.visible and pressed.call("interact")):
			close_screens()
			return true
		# The screens have the mouse and keyboard (their LineEdits too); the
		# game mustn't take a click on them as "capture the mouse".
		return true
	if pressed.call("datapad"):
		if _datapad != null:
			_fill_datapad(client)
			# At an artisan terminal (a Harvester Network terminal): its Structures tab.
			_datapad.open_datapad(_datapad.STRUCTURES_TAB if _at_artisan_terminal(client) else -1)
			if client.has_method("report_screen_opened"):
				client.report_screen_opened("datapad")
			datapad_opened.emit()
			screen_opened.emit()
		return true
	if pressed.call("beacon_spawn") and _beacon_ready(client):
		client.request_spawn(spawn_loadout, 255)
		return true
	if not client.is_spawned() or str(client.get_presented().get("life", "")) != "alive":
		return false
	for i in ABILITY_KEYS:
		if pressed.call("ability_%d" % (i + 1)):
			_use(client, camera, i)
			return true
		# A held Force power (docs/JEDI.md, J5b: Choke, Lightning): its key let go ends it.
		var key := "ability_%d" % (i + 1)
		if InputMap.has_action(key) and event.is_action_released(key):
			var id := str(bar_ids()[i]) if i < bar_ids().size() else ""
			if bool(((_book.get("abilities", {}) as Dictionary).get(id, {}) as Dictionary).get("hold", false)):
				client.specialist(CANCEL_ACTION, "", 0, Vector3.ZERO, 0, 0, "")
				return true
	if pressed.call("cancel_action"):
		if bool(_spec.get("performing", false)) or str(_spec.get("channel", "")) != "":
			client.specialist(CANCEL_ACTION, "", 0, Vector3.ZERO, 0, 0, "")
			return true
		return false
	if pressed.call("companion_command"):
		_command(client, camera)
		return true
	if pressed.call("companion_summon"):
		if int(_spec.get("active_companion", 0)) != 0:
			client.specialist(DISMISS, "", 0, Vector3.ZERO, 0, 0, "")
		else:
			var list: Array = _spec.get("companions", [])
			var pick := summon_choice(_spec, _book, _levels(client), not client.get_match().is_empty())
			var id := int(pick["id"])
			if str(pick["blocked"]) != "":
				# (None equipped and none you can field: say how to equip one,
				# not just the first one's level, bug report 302. The server
				# still has the last word on the first.)
				_say("No companion equipped, and %s. Equip one: %s, Companions, Equip" % [str(pick["blocked"]), _key_name("datapad")])
			elif bool(pick["fallback"]) and not _told_equip:
				_told_equip = true
				_say("No companion equipped: fielding %s. Equip one: %s, Companions, Equip" % [str(pick["name"]), _key_name("datapad")])
			if id == 0 and list.is_empty():
				# (A match has the one its loadout brought: none fit for a battle,
				# or none trained for, with the datapad's left behind.)
				_say("No companion that can go into battle: a small creature or a droid (%s: datapad)" % _key_name("datapad")
						if not client.get_match().is_empty()
						else "No companions: hatch an egg or register a droid (%s: datapad)" % _key_name("datapad"))
				return true
			client.specialist(SUMMON, "", 0, Vector3.ZERO, id, 0, "")
		return true
	return false


# The Galactic Bazaar, from a bazaar terminal the interact key used (hub_ui's
# try_open_terminal, through its bazaar_opener: the one aimed at). Bug report
# 119: this took the key itself within 5 m of any bazaar terminal, before
# hub_ui looked at what was aimed at, so a trainer beside one (Councilor
# Dresh) opened the bazaar instead.
func open_bazaar(client: Object, title: String) -> bool:
	if _bazaar == null or not client.get_match().is_empty():
		return false
	_fill_bazaar(client)
	_bazaar.open_bazaar(title)
	if client.has_method("report_screen_opened"):
		client.report_screen_opened("bazaar")
	screen_opened.emit()
	return true


func clear() -> void:
	if _field != null:
		_field.clear()
	close_screens()
