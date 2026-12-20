# Planet control on the maps (docs/PLANET_CONTROL.md; bug report 127):
# who holds each planet (the last side to win a city battle there) and the
# buff that gives its side's players across the galaxy. The world map's
# Galaxy page lists them all (paint_list); its title and the starports'
# destinations name a planet's holder (holder_text).
#
#   var control: Array = client.get_specialist().get("planet_control", [])
#   # [{planet, side (-1: no one), buff, detail}], galaxy.ini's order
#   GalaxyControl.find(control, "Yavin4")   # by name, spaces and case aside; {} none
extends RefCounted

const CityBattleHud = preload("res://ui/city_battle_hud.gd")

const FOOTNOTE := "The last side to win a city battle on a planet holds it until another side wins one there. " \
		+ "Its buff goes to that side's players everywhere: those flagged for it, or Friendly or better " \
		+ "with it (with no side higher)."


static func _key(name: String) -> String:
	return name.to_lower().replace(" ", "")


static func find(control: Array, planet: String) -> Dictionary:
	var want := _key(planet)
	for p: Dictionary in control:
		if _key(str(p.get("planet", ""))) == want:
			return p
	return {}


# The planet a map title ("Mos Eisley, Tatooine") is on, in `control`; {} none.
static func of_title(control: Array, title: String) -> Dictionary:
	var t := _key(title)
	for p: Dictionary in control:
		if t.ends_with(_key(str(p.get("planet", "")))):
			return p
	return {}


# The planets whose buff the player has now (their effects' "planet:<name>"
# ids), as paint_list's `buffed` takes them.
static func buffed(spec: Dictionary) -> Array:
	var out: Array = []
	for e: Dictionary in spec.get("effects", []):
		var id := str(e.get("id", ""))
		if id.begins_with("planet:"):
			out.append(_key(id.trim_prefix("planet:")))
	return out


# "Held by the Empire: Dune Racers (+5% vehicle speed)", or "Held by no one".
static func holder_text(entry: Dictionary, with_buff := true) -> String:
	var side := int(entry.get("side", -1))
	if side < 0:
		return "Held by no one"
	var out := "Held by the %s" % CityBattleHud.side_name(side)
	if with_buff and str(entry.get("buff", "")) != "":
		out += ": %s (%s)" % [str(entry["buff"]), str(entry.get("detail", ""))]
	return out


# Every planet in `rect` of `screen` (a bf2_screen): its holder in its side's
# color and its buff, two lines a planet, the one you're on (`here`) bright,
# those whose buff you have now (`buffed`: planet names) ticked; then how it
# works. `own_side`: the player's flag (side colors to them).
static func paint_list(screen: Control, rect: Rect2, control: Array, here: Dictionary, buffed: Array,
		own_side: int) -> void:
	var u: float = screen.u
	screen.text("gamefont_small", "Galactic Control", rect.position, "Left", screen.ACCENT)
	var y := rect.position.y + 22 * u
	var row := 31.0 * u
	for p: Dictionary in control:
		if y + row > rect.end.y - 62 * u:
			break
		var side := int(p.get("side", -1))
		var color: Color = CityBattleHud.side_color(side, own_side)
		var name := str(p.get("planet", ""))
		var mine := buffed.has(_key(name))
		screen.draw_circle(Vector2(rect.position.x + 5 * u, y + 7 * u), 4.5 * u, Color(0, 0, 0, 0.8))
		screen.draw_circle(Vector2(rect.position.x + 5 * u, y + 7 * u), 3.4 * u, color)
		screen.text("gamefont_tiny", name + ("  (here)" if p == here else ""), Vector2(rect.position.x + 14 * u, y),
				"Left", screen.ACCENT if p == here else screen.TEXT)
		screen.text("gamefont_tiny", CityBattleHud.side_name(side) if side >= 0 else "No one",
				Vector2(rect.end.x, y), "Right", color if side >= 0 else screen.DIM)
		var buff := "%s: %s" % [str(p.get("buff", "")), str(p.get("detail", ""))]
		if mine:
			buff = "Yours: " + buff
		screen.text("gamefont_tiny", screen.fit_text("gamefont_tiny", buff, rect.size.x - 14 * u, 0.8),
				Vector2(rect.position.x + 14 * u, y + 13 * u), "Left",
				Color(0.4, 0.85, 0.55) if mine else screen.DIM, 0.8)
		y += row
	screen.wrapped_text("gamefont_tiny", FOOTNOTE, Vector2(rect.position.x, maxf(y + 4 * u, rect.end.y - 58 * u)),
			rect.size.x, screen.DIM)
