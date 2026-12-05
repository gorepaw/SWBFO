# The questlines' emblems (a quest's "line", QuestDef::line): the Legacy
# Questline's is Battlefront II's holocron in gold, Getting Started's (the
# tutorial) its waypoint diamond in cyan. Other quests and missions have none.
# The quest log, the offers, the tracker and the givers' markers draw them.
extends RefCounted

const NAMES := {"legacy": "Legacy", "starter": "Getting Started"}
const ICONS := {"legacy": "cor1_prop_holocron", "starter": "hud_dest_icon"}
const TINTS := {"legacy": Color(1.0, 0.82, 0.4), "starter": Color(0.4, 0.9, 1.0)}

# The log's filters, in order: id, label.
const FILTERS := [["all", "All"], ["starter", "Getting Started"], ["legacy", "Legacy"], ["other", "Other"]]


static func has_emblem(line: String) -> bool:
	return ICONS.has(line)


static func name_of(line: String) -> String:
	return str(NAMES.get(line, ""))


static func tint_of(line: String, fallback := Color.WHITE) -> Color:
	return TINTS.get(line, fallback)


# Draws `line`'s emblem in `rect` (nothing for a quest of no line).
static func draw(art: RefCounted, canvas: CanvasItem, line: String, rect: Rect2) -> void:
	if not has_emblem(line):
		return
	art.draw_icon(canvas, str(ICONS[line]), rect, TINTS[line])


# Whether a quest of `line` passes the log's filter.
static func passes(line: String, filter: String) -> bool:
	match filter:
		"all":
			return true
		"other":
			return not has_emblem(line)
	return line == filter
