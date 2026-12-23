# A new character's welcome, the first time they stand in Mos Eisley: what
# the symbols over people and terminals mean, the kinds of terminals, and
# who to see first (Ilsa Marn, or any quest giver). Shown once a character
# (hub_ui.gd, _maybe_welcome); Close or Esc puts it away.
extends "res://ui/bf2_screen.gd"

const PlaceSymbols = preload("res://rendering/place_symbols.gd")

signal closed

# The world's colors for them (hub_ui.gd's GIVER_COLOR, SHOP_COLOR,
# CRAFT_COLOR, TERMINAL_COLOR, GIVER_TURNIN_COLOR, GIVER_WAITING_COLOR).
const QUEST := Color(1.0, 0.8, 0.35)
const TURNIN := Color(1.0, 0.52, 0.12)
const WAITING := Color(0.6, 0.65, 0.75)
const SHOP := Color(0.35, 0.92, 0.55)
const CRAFT := Color(0.75, 0.5, 1.0)
const TERMINAL := Color(0.45, 0.85, 1.0)
const STARTER := Color(0.4, 0.9, 1.0)

# [symbol (PlaceSymbols, or "" for Battlefront's chevron), color, name, what it means]
const OVERHEAD := [
	["quest", QUEST, "Quest giver", "Has work for you. Talk to them (E)."],
	["quest", TURNIN, "Quest done", "Orange: go back and hand it in."],
	["quest", WAITING, "Not yet", "Grey: their work opens up later."],
	["trainer", TERMINAL, "Trainer", "Teaches a trade. A chevron over the star: a perk you can learn now."],
	["chest", SHOP, "Shop", "Vendors and quartermasters (faction ones show their side's insignia)."],
	["wrench", CRAFT, "Crafting station", "Turn what you gather into weapons, armor and more."],
	["", TERMINAL, "Mission terminal", "A chevron over it: jobs for credits (bounties, hunts, deliveries)."],
	["", QUEST, "Objective", "Your tracked quest's target. A red chevron will fight you."],
]
const TERMINALS := [
	["War Terminal", "The red and blue insignia. Queue for Battlefront ground and space battles."],
	["shuttle", "Travel: shuttles around the planet; starports go off-world too."],
	["coins", "Bank and Bazaar: keep credits and items safe, buy and sell with players."],
	["clone", "Cloning: have your clone kept here. You wake at the last one when you fall."],
	["news", "NewsNet and data terminals: what's going on."],
]


func open_welcome() -> void:
	visible = true
	queue_redraw()


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	var box := centered(760, 520, Vector2(0, 10))
	text("gamefont_large", "WELCOME TO MOS EISLEY", Vector2(size.x * 0.5, box.position.y - 40 * u), "Center", ACCENT)
	frame(box)
	var x := box.position.x + 22 * u
	var y := box.position.y + 16 * u
	var width := box.size.x - 44 * u
	text("gamefont_small", "Look for these symbols over people and terminals:", Vector2(x, y), "Left", TEXT)
	y += 24 * u
	var col_w := width * 0.5
	for i in OVERHEAD.size():
		var entry: Array = OVERHEAD[i]
		var at := Vector2(x + (i % 2) * col_w, y + (i / 2) * 44 * u)
		_symbol(str(entry[0]), entry[1], Rect2(at, Vector2(30, 30) * u))
		text("gamefont_small", str(entry[2]), at + Vector2(38 * u, 0), "Left", entry[1])
		_wrapped("gamefont_tiny", str(entry[3]), at + Vector2(38 * u, 16 * u), col_w - 46 * u, DIM)
	y += ceili(OVERHEAD.size() / 2.0) * 44 * u + 8 * u
	text("gamefont_small", "Terminals you'll use:", Vector2(x, y), "Left", TEXT)
	y += 22 * u
	for entry: Array in TERMINALS:
		var symbol := str(entry[0])
		var label := "War Terminal" if symbol == "War Terminal" else ""
		if label == "":
			_symbol(symbol, TERMINAL, Rect2(Vector2(x, y - 2 * u), Vector2(20, 20) * u))
		else:
			# (Its hologram is the Republic's and Empire's insignia, joined: red and blue.)
			draw_rect(Rect2(Vector2(x, y), Vector2(9, 16) * u), ui(Color(0.35, 0.6, 1.0, 0.9)))
			draw_rect(Rect2(Vector2(x + 10 * u, y), Vector2(9, 16) * u), ui(Color(1.0, 0.3, 0.25, 0.9)))
		text("gamefont_tiny", str(entry[1]), Vector2(x + 30 * u, y), "Left", DIM)
		y += 20 * u
	y += 10 * u
	_wrapped("gamefont_small", "Start with Ilsa Marn in the plaza: she'll show you around the city. Any quest giver " \
			+ "has work for a newcomer too, and the map (M) shows where everyone is.", Vector2(x, y), width, STARTER)
	button(Rect2(box.get_center().x - 80 * u, box.end.y - 48 * u, 160 * u, 32 * u), "Got It", "close")


# A symbol in its color: PlaceSymbols' by name, or Battlefront's objective chevron.
func _symbol(name: String, color: Color, rect: Rect2) -> void:
	var texture: Texture2D = PlaceSymbols.texture(name) if name != "" else art.texture("hud_objective_icon")
	if texture != null:
		draw_texture_rect(texture, rect, false, color)


func _wrapped(font: String, value: String, at: Vector2, width: float, color: Color) -> void:
	var line_h: float = art.line_height(font, u) + 1 * u
	for line in wrap_lines(font, value, width):
		text(font, line, at, "Left", color)
		at.y += line_h


func _on_click(id: String, _at: Vector2) -> void:
	if id == "close":
		visible = false
		closed.emit()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and (event as InputEventKey).physical_keycode == KEY_ESCAPE:
		visible = false
		closed.emit()
		accept_event()
		return
	super._gui_input(event)
