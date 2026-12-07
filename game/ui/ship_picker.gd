# The summon picker (docs/SHIPS.md, Part 4): standing on a summon pad in a
# space battle's hangar, the Mount key lists your ship loadouts; pick one
# (click, or its number) and it's on the pad with you in the cockpit. Ships
# that fly for the other side are shown, dimmed. The server checks it all.
extends "res://ui/bf2_screen.gd"

signal picked(slot: int)
signal closed

const ROLES := {"fighter": "Fighter", "interceptor": "Interceptor", "bomber": "Bomber", "transport": "Transport"}

# [{slot, name, chassis, role, faction, ok}]: ok, it flies for our side.
var choices: Array = []
var side := ""  # our side's name, as the battlefield has it


func _paint() -> void:
	var rows := maxi(1, choices.size())
	var box := centered(420, 96 + rows * 40, Vector2(0, -40))
	frame(box)
	var x := box.position.x + 16 * u
	var y := box.position.y + 12 * u
	text("gamefont_medium", "SUMMON A SHIP", Vector2(box.get_center().x, y), "Center", ACCENT)
	y += 30 * u
	if choices.is_empty():
		text("gamefont_tiny", "No ship loadouts yet: fit a chassis in Gear & Loadouts (Ships).",
				Vector2(box.get_center().x, y + 8 * u), "Center", DIM)
	for i in choices.size():
		var c: Dictionary = choices[i]
		var r := Rect2(x, y + i * 40 * u, box.size.x - 32 * u, 34 * u)
		var ok := bool(c.get("ok", false))
		button(r, "", "ship:%d" % int(c.get("slot", 0)), false, false, ok)
		text("gamefont_small", "%d  %s" % [int(c.get("slot", 0)) + 1, fit_text("gamefont_small", str(c.get("name", "")),
				r.size.x * 0.5)], r.position + Vector2(8, 4) * u, "Left", TEXT if ok else DIM)
		var sub := "%s  |  %s" % [str(c.get("chassis", "")), ROLES.get(str(c.get("role", "")), "Ship")]
		if not ok:
			sub += "  |  flies for the %s" % str(c.get("faction", "")).capitalize()
		text("gamefont_tiny", fit_text("gamefont_tiny", sub, r.size.x - 16 * u), r.position + Vector2(8, 19) * u, "Left",
				DIM)
	text("gamefont_tiny", "Its number or a click to summon  |  Esc to close", Vector2(box.get_center().x, box.end.y - 22 * u),
			"Center", DIM)


func _on_click(id: String, _at: Vector2) -> void:
	if id.begins_with("ship:"):
		picked.emit(int(id.substr(5)))


func _gui_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo:
		var key := (event as InputEventKey).physical_keycode
		if key == KEY_ESCAPE:
			closed.emit()
			accept_event()
			return
		if key >= KEY_1 and key <= KEY_5:
			var slot := int(key - KEY_1)
			for c: Dictionary in choices:
				if int(c.get("slot", -1)) == slot and bool(c.get("ok", false)):
					picked.emit(slot)
			accept_event()
			return
	super._gui_input(event)
