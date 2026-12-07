# An installation's part of a structure's terminal and the datapad's
# Structures tab (docs/HOUSING.md, Part 4): what it harvests and how well,
# the spawns it could harvest instead, starting and stopping it, its hopper
# (collected at a Harvester Network terminal or by it) and a harvester's
# power. Painted into a bf2_screen's rect, in two pages: "harvest" and
# "hopper".
#
#   panel.learn(reply)                         # each take_structure_reply(): the resources it names
#   panel.paint(screen, rect, detail, page, may_collect)
#   var ask := panel.click(id, detail)        # an "inst:" button: [action, text, amount], or []
extends RefCounted

# net::StructureRequest's actions.
const COLLECT := 15
const DEPOSIT_POWER := 16
const RETARGET := 17
const START := 18
const STOP := 19

const HOPPER_ROWS := 6
const CHOICE_ROWS := 6
const DEPOSIT_STEP := 200
const GOOD := Color(0.55, 0.95, 0.55)
const WARN := Color(1.0, 0.6, 0.35)

var resources := {}       # id -> resource dict (SwbfoClient's resource_to_dict)
var vault: Array = []     # get_materials(): our Material Vault, for depositing power


func learn(reply: Dictionary) -> void:
	var named: Dictionary = reply.get("resources", {})
	for id in named:
		resources[str(id)] = named[id]


func name_of(id: String) -> String:
	if resources.has(id):
		return str(resources[id].get("name", id))
	return id


func category_of(id: String) -> String:
	if resources.has(id):
		return str(resources[id].get("category", ""))
	return ""


static func duration(seconds: int) -> String:
	if seconds < 0:
		return ""
	var hours := seconds / 3600
	if hours >= 24:
		return "%dd %dh" % [hours / 24, hours % 24]
	return "%dh %dm" % [hours, (seconds % 3600) / 60]


# Our vault's energy stacks, most first (what a harvester's power is deposited from).
func energy_stacks(client: Object) -> Array:
	var out := []
	if client != null and client.has_method("get_known_resources"):
		for r: Dictionary in client.get_known_resources():
			if not resources.has(str(r["id"])):
				resources[str(r["id"])] = r
	for m: Dictionary in vault:
		var id := str(m["resource_id"])
		if category_of(id) == "energy" and int(m["amount"]) > 0:
			out.append(m)
	out.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return int(a["amount"]) > int(b["amount"]))
	return out


func paint(s: Object, rect: Rect2, d: Dictionary, page: String, may_collect: bool, client: Object = null) -> void:
	var u: float = s.u
	var x := rect.position.x
	var y := rect.position.y
	var w := rect.size.x
	var generator := str(d.get("kind", "")) == "generator"
	var manage := bool(d.get("can_manage", false))
	if page == "harvest":
		var status := str(d.get("status", ""))
		s.text("gamefont_small", "Working" if status == "" else status, Vector2(x, y), "Left",
				GOOD if status == "" else WARN)
		if manage:
			var running := bool(d.get("running", false))
			s.button(Rect2(rect.end.x - 90 * u, y - 4 * u, 90 * u, 24 * u), "Stop" if running else "Start",
					"inst:stop" if running else "inst:start", false, false, running or str(d.get("resource", "")) != "")
		y += 26 * u
		var res := str(d.get("resource", ""))
		if res == "":
			s.text("gamefont_small", "No spawn chosen: pick one below.", Vector2(x, y), "Left", s.DIM)
			y += 22 * u
		else:
			var r: Dictionary = resources.get(res, {})
			s.text("gamefont_small", s.fit_text("gamefont_small", "%s  (%s)" % [name_of(res), str(r.get("class_name", r.get("category_label", "")))], w),
					Vector2(x, y), "Left", s.TEXT)
			y += 20 * u
			var ends := int(d.get("spawn_ends_in", -1))
			s.text("gamefont_tiny", "%d%% here   %.1f %s an hour%s" % [
					int(round(float(d.get("concentration", 0.0)) * 100.0)), float(d.get("rate", 0.0)),
					"power" if generator else "units", ("   ends in " + duration(ends)) if ends >= 0 else ""],
					Vector2(x, y), "Left", s.DIM)
			y += 22 * u
		if manage:
			var grid_line := "Grid here: %.1f power made, %.1f drawn an hour" % [float(d.get("grid_supply", 0.0)), float(d.get("grid_demand", 0.0))]
			s.text("gamefont_tiny", grid_line, Vector2(x, y), "Left",
					s.DIM if float(d.get("grid_supply", 0.0)) >= float(d.get("grid_demand", 0.0)) else WARN)
			y += 26 * u
			var choices: Array = d.get("choices", [])
			s.text("gamefont_small", "Spawns it can harvest here" if not choices.is_empty() else "No spawn it can harvest on this planet now.",
					Vector2(x, y), "Left", s.ACCENT if not choices.is_empty() else s.DIM)
			y += 24 * u
			for i in mini(choices.size(), CHOICE_ROWS):
				var c: Dictionary = choices[i]
				var id := str(c["resource"])
				var row := Rect2(x, y, w, 24 * u)
				s.draw_rect(row, Color(0.1, 0.13, 0.18, 0.4))
				var rr: Dictionary = resources.get(id, {})
				var secs := int(rr.get("seconds_left", -1))
				s.text("gamefont_tiny", s.fit_text("gamefont_tiny", "%s  %d%%  %s" % [name_of(id), int(round(float(c["concentration"]) * 100.0)),
						(duration(secs) + " left") if secs >= 0 else ""], w - 96 * u),
						Vector2(x + 6 * u, y + 5 * u), "Left", s.TEXT)
				if id == res:
					s.text("gamefont_tiny", "Harvesting", Vector2(row.end.x - 8 * u, y + 5 * u), "Right", GOOD)
				else:
					s.button(Rect2(row.end.x - 84 * u, y + 2 * u, 82 * u, 20 * u), "Harvest", "inst:retarget:" + id)
				y += 26 * u
		return
	# The hopper (and a harvester's power).
	var cap := float(d.get("hopper_capacity", 0.0))
	var hopper: Array = d.get("hopper", [])
	var total := 0.0
	for h: Dictionary in hopper:
		total += float(h["amount"])
	if not bool(d.get("can_collect", false)):
		s.text("gamefont_small", "Only its owner, admins and Collectors see its hopper.", Vector2(x, y), "Left", s.DIM)
		return
	s.text("gamefont_small", "Hopper: %d of %d" % [int(total), int(cap)], Vector2(x, y), "Left",
			WARN if cap > 0.0 and total >= cap - 0.5 else s.TEXT)
	s.button(Rect2(rect.end.x - 110 * u, y - 4 * u, 110 * u, 24 * u), "Collect all", "inst:collect_all", false, false,
			may_collect and total >= 1.0)
	y += 22 * u
	var bar := Rect2(x, y, w, 6 * u)
	s.draw_rect(bar, Color(0.1, 0.13, 0.18, 0.8))
	if cap > 0.0:
		s.draw_rect(Rect2(bar.position, Vector2(bar.size.x * clampf(total / cap, 0.0, 1.0), bar.size.y)), s.ACCENT)
	y += 14 * u
	if hopper.is_empty():
		s.text("gamefont_tiny", "Empty.", Vector2(x, y), "Left", s.DIM)
		y += 22 * u
	for i in mini(hopper.size(), HOPPER_ROWS):
		var h: Dictionary = hopper[i]
		var row := Rect2(x, y, w, 24 * u)
		s.draw_rect(row, Color(0.1, 0.13, 0.18, 0.4))
		s.text("gamefont_tiny", s.fit_text("gamefont_tiny", "%s   %d" % [name_of(str(h["resource"])), int(float(h["amount"]))], w - 96 * u),
				Vector2(x + 6 * u, y + 5 * u), "Left", s.TEXT)
		s.button(Rect2(row.end.x - 84 * u, y + 2 * u, 82 * u, 20 * u), "Collect", "inst:collect:" + str(h["resource"]),
				false, false, may_collect and float(h["amount"]) >= 1.0)
		y += 26 * u
	if not may_collect:
		s.text("gamefont_tiny", "Collect at a Harvester Network terminal (a town's artisan terminal) or by it.",
				Vector2(x, y), "Left", s.DIM)
		y += 20 * u
	if generator:
		y += 6 * u
		s.text("gamefont_tiny", "Its power runs your harvesters on this planet; what they don't draw fills its hopper.",
				Vector2(x, y), "Left", s.DIM)
		return
	y += 10 * u
	var power := float(d.get("power", 0.0))
	var draw_rate := float(d.get("power_draw", 0.0))
	var line := "Power: %d" % int(power)
	if draw_rate > 0.0:
		line += "  (%d hours at %d an hour)" % [int(power / draw_rate), int(draw_rate)]
	var powered := float(d.get("powered", 1.0))
	if powered < 0.999:
		line += "   powered %d%%" % int(round(powered * 100.0))
	s.text("gamefont_small", line, Vector2(x, y), "Left", s.TEXT if powered >= 0.999 else WARN)
	y += 24 * u
	var stacks := energy_stacks(client)
	if stacks.is_empty():
		s.text("gamefont_tiny", "No energy in your Material Vault to deposit.", Vector2(x, y), "Left", s.DIM)
	for i in mini(stacks.size(), 2):
		var m: Dictionary = stacks[i]
		var n := mini(int(m["amount"]), DEPOSIT_STEP)
		s.button(Rect2(x, y, w, 22 * u), s.fit_text("gamefont_tiny", "Deposit %d %s (of %d)" % [n, name_of(str(m["resource_id"])), int(m["amount"])], w - 12 * u),
				"inst:deposit:%s:%d" % [str(m["resource_id"]), n])
		y += 26 * u


# An "inst:" button's request: [action, text, amount], or [].
func click(id: String, _d: Dictionary) -> Array:
	if id == "inst:start":
		return [START, "", 0]
	if id == "inst:stop":
		return [STOP, "", 0]
	if id == "inst:collect_all":
		return [COLLECT, "", 0]
	if id.begins_with("inst:collect:"):
		return [COLLECT, id.substr(13), 0]
	if id.begins_with("inst:retarget:"):
		return [RETARGET, id.substr(14), 0]
	if id.begins_with("inst:deposit:"):
		var parts := id.substr(13).split(":")
		if parts.size() == 2:
			return [DEPOSIT_POWER, parts[0], int(parts[1])]
	return []
