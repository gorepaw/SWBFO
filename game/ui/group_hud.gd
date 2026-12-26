# Groups on the HUD (core groups.h; docs/DESIGN.md, Groups), in Battlefront
# II's style. At the left, your group: each member's name (the leader's
# marked), their health if they're here, else where they are. Over the
# bottom middle, a loot roll's frame for each piece of green-or-better gear
# waiting on your Need, Greed or Pass (its seconds running down), a trip
# you're asked on (a group mate off to an instance: docs/DUNGEONS.md, E1)
# and an invite waiting on your answer. The roll keys (Settings: roll_need,
# roll_greed, roll_pass) answer the oldest roll still waiting on you, else
# the trip, else the invite. Draws only, and takes no clicks: the game keeps
# the mouse.
extends "res://ui/bf2_screen.gd"

const ItemGrade = preload("res://ui/item_grade.gd")
const ItemTooltip = preload("res://ui/item_tooltip.gd")
const Settings = preload("res://ui/settings.gd")
const ClientLists = preload("res://scenes/client_lists.gd")

const ROW := 22.0         # units, a member's row
const COLUMN := 150.0     # ... and its width
const PER_COLUMN := 10    # rows before a second column
const ROLL_W := 340.0
const ROLL_H := 46.0
const ROLLS_SHOWN := 3
const ROLL_SECONDS := 60.0  # (core GameServer::loot_roll_seconds)
const HEALTH := Color(0.35, 0.9, 0.4)
const AWAY := Color(0.5, 0.55, 0.65)
const NEED := Color(1.0, 0.82, 0.3)
const GREED := Color(0.55, 0.85, 1.0)
const RAIL_CLEAR := 24.0  # units from the left rail's end to the first row (its "GROUP" header 18 over the row)

var settings: Settings
var catalog: Array = []
var covered := false      # a screen's up: nothing shown
# Where the left rail (the status panel, comm window and notices: hub_hud)
# ends, pixels, set by the game each frame (0: none): the list starts under it
# (request 295: a commander's transmission and two notices ran into it).
var rail_bottom := 0.0

var _group: Dictionary = {}
var _health: Dictionary = {}  # member entity -> share of health (0..1); dead: -1
var _def_by_id: Dictionary = {}
var _own_id := 0


func _init(shared_art: RefCounted = null) -> void:
	super._init(shared_art)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	focus_mode = Control.FOCUS_NONE


func update(client: Object) -> void:
	_group = client.get_group() if client != null and client.has_method("get_group") else {}
	_health.clear()
	if client == null or not client.is_spawned():
		visible = false
		return
	_own_id = int(client.get_entity_id())
	var members: Array = _group.get("members", [])
	var wanted := {}
	for m: Dictionary in members:
		if int(m.get("entity", 0)) != 0:
			wanted[int(m["entity"])] = true
	if not wanted.is_empty():
		for r: Dictionary in ClientLists.of(client, &"get_remotes"):
			var id := int(r.get("id", 0))
			if wanted.has(id):
				_health[id] = clampf(float(r.get("health", 0.0)) / maxf(1.0, float(r.get("max_health", 1.0))), 0.0, 1.0) \
						if bool(r.get("alive", true)) else -1.0
		var own: Dictionary = client.get_presented()
		if wanted.has(_own_id):
			_health[_own_id] = clampf(float(own.get("health", 0.0)) / maxf(1.0, float(client.get_max_health())), 0.0, 1.0) \
					if bool(own.get("alive", true)) else -1.0
	visible = not covered and (not members.is_empty() or _waiting_count() > 0)
	if visible:
		queue_redraw()


# Rolls still waiting on you, a trip and an invite.
func _waiting_count() -> int:
	var n := 0
	for r: Dictionary in _group.get("rolls", []):
		if str(r.get("choice", "")) == "":
			n += 1
	n += 1 if str(_group.get("trip", "")) != "" else 0
	return n + (1 if str(_group.get("invite_from", "")) != "" else 0)


# A roll key pressed: answers the oldest roll waiting on you, else the
# trip, else the invite. True if it answered something.
func handle_input(event: InputEvent, client: Object) -> bool:
	if client == null or not client.has_method("get_group") or event.is_echo():
		return false
	var choice := ""
	for pair: Array in [["roll_need", "need"], ["roll_greed", "greed"], ["roll_pass", "pass"]]:
		if InputMap.has_action(pair[0]) and event.is_action_pressed(pair[0]):
			choice = pair[1]
	if choice == "":
		return false
	_group = client.get_group()
	var oldest: Dictionary = {}
	for r: Dictionary in _group.get("rolls", []):
		if str(r.get("choice", "")) == "" and (oldest.is_empty() or int(r["id"]) < int(oldest["id"])):
			oldest = r
	if not oldest.is_empty():
		client.loot_roll(int(oldest["id"]), choice)
		return true
	if str(_group.get("trip", "")) != "" and choice != "greed":
		client.trip_answer(choice == "need")
		return true
	if str(_group.get("invite_from", "")) != "" and choice != "greed":
		client.group_answer(choice == "need")
		return true
	return false


func _key(action: String) -> String:
	return Settings.binding_name(settings.bindings[action]) if settings != null and settings.bindings.has(action) else action


func _def(def_id: String) -> Dictionary:
	if _def_by_id.size() != catalog.size():
		_def_by_id.clear()
		for d: Dictionary in catalog:
			_def_by_id[str(d.get("id", ""))] = d
	return _def_by_id.get(def_id, {})


func _paint() -> void:
	_paint_members()
	_paint_prompts()


# The first member's row's top, pixels: 30% down the screen, or under the
# left rail where that ends lower.
func members_top() -> float:
	return maxf(size.y * 0.3, rail_bottom + RAIL_CLEAR * u if rail_bottom > 0.0 else 0.0)


func _paint_members() -> void:
	var members: Array = _group.get("members", [])
	if members.is_empty():
		return
	var x0 := 14.0 * u
	var y0 := members_top()
	text("gamefont_tiny", "GROUP (%d)" % members.size(), Vector2(x0, y0 - 18 * u), "Left", ACCENT, 0.9)
	var skin: Variant = art.skin() if art != null else null  # (the Galaxies UI skin: its group window's status plates)
	for i in members.size():
		var m: Dictionary = members[i]
		var col := i / PER_COLUMN
		var row := i % PER_COLUMN
		var box := Rect2(x0 + col * (COLUMN + 8) * u, y0 + row * ROW * u, COLUMN * u, (ROW - 3) * u)
		if skin != null:
			skin.draw_ham_plate(self, box, false)
		else:
			draw_rect(box, ui(Color(0.06, 0.08, 0.12, 0.7)))
		var name := str(m.get("name", ""))
		var label := ("* " if bool(m.get("leader", false)) else "") + name
		var entity := int(m.get("entity", 0))
		var where := str(m.get("where", ""))
		var color := TEXT if entity != _own_id else ACCENT
		if entity == 0:
			color = AWAY
		text("gamefont_tiny", fit_text("gamefont_tiny", label, box.size.x - 12 * u, 0.85),
				Vector2(box.position.x + 5 * u, box.position.y + 1 * u), "Left", color, 0.85)
		var bar := Rect2(box.position.x + 5 * u, box.end.y - 5 * u, box.size.x - 10 * u, 3 * u)
		if entity != 0 and _health.has(entity):
			var hp: float = _health[entity]
			if skin != null:
				skin.draw_ham_bar(self, bar, "health", maxf(hp, 0.0))
			else:
				draw_rect(bar, ui(Color(0.2, 0.05, 0.05, 0.9)))
				if hp >= 0.0:
					draw_rect(Rect2(bar.position, Vector2(bar.size.x * hp, bar.size.y)), ui(HEALTH))
			if hp < 0.0:
				text("gamefont_tiny", "Dead", Vector2(box.end.x - 5 * u, box.position.y + 1 * u), "Right", DIM, 0.75)
		elif entity == 0:
			text("gamefont_tiny", where if where != "" else "Offline",
					Vector2(box.end.x - 5 * u, box.position.y + 1 * u), "Right", AWAY, 0.75)


func _paint_prompts() -> void:
	var prompts: Array = []
	var rolls: Array = (_group.get("rolls", []) as Array).duplicate()
	rolls.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["id"]) < int(b["id"]))
	# From the bottom up: the rolls still waiting on you (the keys answer the
	# oldest, at the bottom), then a trip and an invite (the keys' after
	# them, in that order), then the rolls you've answered.
	for r: Dictionary in rolls:
		if str(r.get("choice", "")) == "":
			prompts.append(r)
	var trip := str(_group.get("trip", ""))
	if trip != "":
		prompts.append({"trip": trip, "trip_from": str(_group.get("trip_from", ""))})
	var invite := str(_group.get("invite_from", ""))
	if invite != "":
		prompts.append({"invite": invite})
	for r: Dictionary in rolls:
		if str(r.get("choice", "")) != "":
			prompts.append(r)
	if prompts.is_empty():
		return
	var bottom := size.y * 0.8  # (clear of the ability bar's hints, the crosshair above)
	var shown := mini(prompts.size(), ROLLS_SHOWN)
	for i in shown:
		var p: Dictionary = prompts[i]
		var box := Rect2((size.x - ROLL_W * u) * 0.5, bottom - (i + 1) * (ROLL_H + 6) * u, ROLL_W * u, ROLL_H * u)
		frame(box, "border_3_pieces")  # the loadout box's translucent grey, not "border_popup"'s black (bug report 253)
		var x := box.position.x + 10 * u
		if p.has("trip"):
			text("gamefont_small", fit_text("gamefont_small", "%s is going to the %s" % [p["trip_from"], p["trip"]],
					box.size.x - 20 * u), Vector2(x, box.position.y + 7 * u), "Left", TEXT)
			text("gamefont_tiny", "[%s] Go along    [%s] Stay" % [_key("roll_need"), _key("roll_pass")],
					Vector2(x, box.position.y + 24 * u), "Left", ACCENT, 0.9)
			continue
		if p.has("invite"):
			text("gamefont_small", "%s invites you to a group" % p["invite"], Vector2(x, box.position.y + 7 * u), "Left", TEXT)
			text("gamefont_tiny", "[%s] Accept    [%s] Decline" % [_key("roll_need"), _key("roll_pass")],
					Vector2(x, box.position.y + 24 * u), "Left", ACCENT, 0.9)
			continue
		var def := _def(str(p.get("def_id", "")))
		var inst := {"def_id": str(p.get("def_id", "")), "grade": int(p.get("grade", 1)), "mark": int(p.get("mark", 0))}
		var title := ItemTooltip.item_name(def, inst)
		text("gamefont_small", fit_text("gamefont_small", title, box.size.x - 120 * u), Vector2(x, box.position.y + 6 * u),
				"Left", ItemTooltip.name_color(def, inst))
		text("gamefont_tiny", fit_text("gamefont_tiny", str(p.get("from", "")), 100 * u, 0.8),
				Vector2(box.end.x - 10 * u, box.position.y + 8 * u), "Right", DIM, 0.8)
		var chosen := str(p.get("choice", ""))
		if chosen == "":
			text("gamefont_tiny", "[%s] Need    [%s] Greed    [%s] Pass" % [_key("roll_need"), _key("roll_greed"), _key("roll_pass")],
					Vector2(x, box.position.y + 24 * u), "Left", ACCENT, 0.9)
		else:
			var tone: Color = NEED if chosen == "need" else (GREED if chosen == "greed" else DIM)
			text("gamefont_tiny", "You chose %s: waiting on the others" % chosen.capitalize(),
					Vector2(x, box.position.y + 24 * u), "Left", tone, 0.9)
		# Its augment sockets, if it dropped with any (docs/AUGMENTS.md).
		var sockets_text := ItemTooltip.socket_count_text(int(p.get("sockets", 0)), str(def.get("kind", "")))
		if sockets_text != "":
			text("gamefont_tiny", sockets_text, Vector2(box.end.x - 10 * u, box.position.y + 24 * u), "Right", ACCENT, 0.9)
		var left := clampf(float(p.get("seconds_left", 0.0)) / ROLL_SECONDS, 0.0, 1.0)
		var bar := Rect2(box.position.x + 6 * u, box.end.y - 7 * u, box.size.x - 12 * u, 3 * u)
		draw_rect(bar, ui(BAR_TRACK))
		draw_rect(Rect2(bar.position, Vector2(bar.size.x * left, bar.size.y)), ui(ACCENT if left > 0.25 else Color(1.0, 0.4, 0.3)))
	if prompts.size() > shown:
		text("gamefont_tiny", "+%d more" % (prompts.size() - shown),
				Vector2(size.x * 0.5, bottom - shown * (ROLL_H + 6) * u - 18 * u), "Center", DIM, 0.85)
