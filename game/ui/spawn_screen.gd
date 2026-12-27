# Choosing how and where to spawn in a match, in Battlefront II's style (its
# PC spawn screen): the side's loadouts as a carousel on the left (the
# chosen one turning in 3D, as Battlefront's unit select showed the unit),
# the battlefield's map on the right with the command posts (click one your
# side holds), and a Spawn button. Keys still work: 1-9 pick a loadout, A / D
# turn the carousel, Q / E cycle posts, Space spawns; the wheel over the
# carousel turns it, and a drag spins the model.
extends "res://ui/bf2_screen.gd"

const CarouselStage = preload("res://ui/carousel_stage.gd")
const MapLabels = preload("res://ui/map_labels.gd")

signal spawn_requested
signal loadout_chosen(index: int)
signal post_chosen(index: int)

# Set by the game before each redraw:
var title := ""            # e.g. "Dagobah"
var side := {}             # {name, icon, color}
var loadouts: Array = []   # [{name, weapons: [String], max_health, look: {} (carousel_stage.gd show_character)}]
var loadout := 0
var posts: Array = []      # [{name, position: Vector2 (game x, z), color, ours}]
var post := -1             # chosen, or -1 if the side holds none
var minimap := {}          # {texture, left_x, top_z, right_x, bottom_z}; empty: posts on a plain panel
var markers: Array = []    # [{position: Vector2 (game x, z), color, icon}]: a flag mode's flags and capture regions
var waiting := false       # asked to spawn, not spawned yet
var notice := ""           # e.g. "No reinforcements left"

var _stage: CarouselStage
var _view := Rect2()       # where the model was drawn
var _spin_from := 0.0      # the drag's last x


func _ready() -> void:
	_stage = CarouselStage.new()
	add_child(_stage)
	_stage.set_active(is_visible_in_tree())


func _notification(what: int) -> void:
	if what == NOTIFICATION_VISIBILITY_CHANGED and _stage != null:
		_stage.set_active(is_visible_in_tree())


# The next or previous loadout, round the carousel.
func cycle(step: int) -> void:
	if loadouts.size() > 1:
		loadout_chosen.emit(posmod(loadout + step, loadouts.size()))


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.5)))
	fit_width(800)  # (the units and the map, 400 units either side of the middle)
	var panel_h := 470.0
	fit_height(2.0 * (panel_h * 0.5 - 10 + 44))  # (the panels 10 units under the middle, the title 44 over them)
	var top := (size.y / u - panel_h) * 0.5 + 10
	var units := Rect2(Vector2(size.x * 0.5 - 400 * u, top * u), Vector2(300, panel_h) * u)
	text("gamefont_large", title, Vector2(size.x * 0.5, (top - 44) * u), "Center", ACCENT)
	_paint_units(units)
	_paint_map(map_box())


# The map's frame on the screen.
func map_box() -> Rect2:
	var panel_h := 470.0
	var top := (size.y / u - panel_h) * 0.5 + 10
	return Rect2(Vector2(size.x * 0.5 - 85 * u, top * u), Vector2(485, panel_h) * u)


# The carousel's label for a loadout: its name alone, no slot number (admin
# report 292; the number keys still pick by position).
static func unit_label(chosen: Dictionary) -> String:
	return str(chosen.get("name", ""))


func _paint_units(box: Rect2) -> void:
	frame(box)
	var x := box.position.x + 16 * u
	var y := box.position.y + 12 * u
	var w := box.size.x - 32 * u
	art.draw_icon(self, str(side.get("icon", "")), Rect2(Vector2(x, y), Vector2(30, 30) * u), side.get("color", Color.WHITE))
	text("gamefont_medium", str(side.get("name", "")), Vector2(x + 40 * u, y + 5 * u), "Left", side.get("color", TEXT))
	y += 42 * u
	var chosen: Dictionary = loadouts[loadout] if loadout >= 0 and loadout < loadouts.size() else {}
	carousel_row(Rect2(x, y, w, 28 * u), unit_label(chosen),
			"unit", loadouts.size())
	y += 34 * u
	_view = Rect2(x, y, w, 190 * u)
	_paint_model(_view, chosen)
	region(_view, "unit:view")
	y += _view.size.y + 8 * u
	carousel_pips(Vector2(box.get_center().x, y), "unit", loadouts.size(), loadout)
	y += 14 * u
	if not chosen.is_empty():
		for weapon: String in chosen["weapons"]:
			text("gamefont_small", fit_text("gamefont_small", weapon, w - 12 * u), Vector2(x + 6 * u, y), "Left", DIM)
			y += 18 * u
		text("gamefont_small", "Health %d" % roundi(float(chosen["max_health"])), Vector2(x + 6 * u, y), "Left", DIM)
	var spawn_rect := Rect2(Vector2(x, box.end.y - 52 * u), Vector2(w, 38 * u))
	if notice != "":
		text("gamefont_small", notice, Vector2(box.get_center().x, spawn_rect.position.y - 26 * u), "Center", Color(1, 0.4, 0.35))
	button(spawn_rect, "Spawning..." if waiting else "Spawn", "spawn", false, true, post >= 0 and not waiting)


# The chosen loadout on the turntable; a Battlefront test loadout (no look),
# the side's emblem in its place.
func _paint_model(view: Rect2, chosen: Dictionary) -> void:
	draw_rect(view, ui(Color(0, 0, 0, 0.35)))
	var look: Dictionary = chosen.get("look", {})
	if _stage == null or look.is_empty():
		var s := minf(view.size.x, view.size.y) * 0.55
		art.draw_icon(self, str(side.get("icon", "")), Rect2(view.get_center() - Vector2(s, s) * 0.5, Vector2(s, s)),
				Color(side.get("color", Color.WHITE), 0.35))
		return
	var want := Vector2i(maxi(64, int(view.size.x)), maxi(64, int(view.size.y)))
	if _stage.size != want:
		_stage.size = want
	_stage.show_character(look)
	draw_texture_rect(_stage.texture(), view, false)


func _paint_map(box: Rect2) -> void:
	frame(box)
	var layout := map_layout(box)
	var view: Rect2 = layout["view"]
	var r: float = layout["r"]
	if not minimap.is_empty():
		draw_texture_rect(minimap["texture"], view, false, Color(1, 1, 1, 0.92))
	var anchors: Array = layout["anchors"]
	var labels: Array = layout["labels"]
	var to_view: Callable = layout["to_view"]
	for marker: Dictionary in markers:
		var spot := _pin_inside(view, to_view.call(marker["position"]), r)
		var mark: Texture2D = art.texture(str(marker.get("icon", "")))
		if mark != null:
			draw_texture_rect(mark, Rect2(spot - Vector2(r, r) * 1.3, Vector2(r, r) * 2.6), false, Color(0, 0, 0, 0.6))
			draw_texture_rect(mark, Rect2(spot - Vector2(r, r), Vector2(r, r) * 2), false, marker["color"])
		else:
			draw_circle(spot, r * 0.6, marker["color"])
	var flash: Texture2D = art.texture("hud_icon_flash")
	for i in posts.size():
		var p: Dictionary = posts[i]
		var at: Vector2 = anchors[i]
		if i == post and flash != null:
			draw_texture_rect(flash, Rect2(at - Vector2(r, r) * 1.9, Vector2(r, r) * 3.8), false, Color(1, 1, 1, 0.9))
		var icon: Texture2D = art.texture("hud_flag_icon")  # the posts' map icon
		if p.get("mobile", false):
			draw_circle(at, r * 0.95, ui(Color(0, 0, 0, 0.6)))
			draw_rect(Rect2(at - Vector2(r, r) * 0.65, Vector2(r, r) * 1.3), p["color"])
		elif icon != null:
			draw_circle(at, r * 0.9, ui(Color(0, 0, 0, 0.5)))
			draw_texture_rect(icon, Rect2(at - Vector2(r, r), Vector2(r, r) * 2), false, p["color"])
		else:
			draw_circle(at, r, p["color"])
		if p.get("ours", false):
			region(Rect2(at - Vector2(r, r) * 1.6, Vector2(r, r) * 3.2), "post:%d" % i)
	# The names (bug report 78: laid out so none runs into another), each
	# with its line back to its post if it had to go further out; one cut
	# short shown whole while its post is chosen or pointed at.
	var area: Rect2 = layout["area"]
	var full := -1
	for i in labels.size():
		var label: Dictionary = labels[i]
		if label["leader"]:
			draw_line(label["leader_from"], label["leader_to"], ui(Color(TEXT, 0.55)), maxf(1.0, u))
		if label["cut"] and (i == post or _hover == "post:%d" % i):
			full = i
			continue
		text("gamefont_tiny", label["text"], (label["rect"] as Rect2).position, "Left", TEXT)
	if full >= 0:
		var name := map_name(str(posts[full]["name"]))
		var w: float = art.text_width("gamefont_tiny", name, u)
		var at: Rect2 = labels[full]["rect"]
		var x := clampf(at.get_center().x - w * 0.5, area.position.x, maxf(area.position.x, area.end.x - w))
		var back := Rect2(Vector2(x, at.position.y), Vector2(w, at.size.y)).grow(2 * u)
		draw_rect(back, ui(Color(0, 0, 0, 0.75)))
		text("gamefont_tiny", name, Vector2(x, at.position.y), "Left", TEXT)


# A post's name on the map: without the battle's own name before it, the
# screen's title ("Mos Eisley West" in Mos Eisley: "West").
func map_name(name: String) -> String:
	var prefix := title + " "
	return name.substr(prefix.length()) if title != "" and name.length() > prefix.length() \
			and name.begins_with(prefix) else name


# The map's layout in `box`: {area (inside its frame), view (the map's
# square), r (a post icon's radius), anchors (each post's middle), labels
# (MapLabels.layout's, for each post)}. Worked out again only when the posts,
# their names or the screen change.
var _layout_key := 0
var _layout := {}


func map_layout(box: Rect2) -> Dictionary:
	var area := Rect2(box.position + Vector2(14, 14) * u, box.size - Vector2(28, 28) * u)
	var square := minf(area.size.x, area.size.y)
	var view := Rect2(area.get_center() - Vector2(square, square) * 0.5, Vector2(square, square))
	var r := 11.0 * u
	var to_view := func(p: Vector2) -> Vector2: return view.get_center()
	if not minimap.is_empty():
		var left := float(minimap["left_x"])
		var top := float(minimap["top_z"])
		var span := Vector2(float(minimap["right_x"]) - left, float(minimap["bottom_z"]) - top)
		to_view = func(p: Vector2) -> Vector2:
			return view.position + Vector2((p.x - left) / span.x, (p.y - top) / span.y) * view.size
	elif not posts.is_empty():
		# No map image: fit the posts into the panel.
		var bounds := Rect2(posts[0]["position"], Vector2.ZERO)
		for p: Dictionary in posts:
			bounds = bounds.expand(p["position"])
		bounds = bounds.grow(maxf(bounds.size.x, bounds.size.y) * 0.15 + 10)
		var extent := maxf(bounds.size.x, bounds.size.y)
		to_view = func(p: Vector2) -> Vector2:
			return view.position + (p - bounds.get_center() + Vector2(extent, extent) * 0.5) / extent * view.size
	var anchors: Array = []
	var names: Array = []
	for p: Dictionary in posts:
		var at: Vector2 = to_view.call(p["position"])
		if p.get("aboard", false):  # a capital ship's hangar, off the map: at its edge, toward the ship
			at = _pin_inside(view, at, r)
		anchors.append(at)
		names.append(map_name(str(p["name"])))
	var key := [anchors, names, area].hash()  # (the names say the title too)
	if key != _layout_key or _layout.is_empty():
		_layout_key = key
		var width_of := func(value: String) -> float: return art.text_width("gamefont_tiny", value, u)
		var cut_to := func(value: String, width: float) -> String: return fit_text("gamefont_tiny", value, width)
		_layout = {"area": area, "view": view, "r": r, "anchors": anchors,
				"labels": MapLabels.layout(anchors, names, r, area, width_of, cut_to,
						art.line_height("gamefont_tiny", u), u)}
	_layout["to_view"] = to_view  # (game x, z -> the screen: for markers)
	return _layout


# `at` drawn within the map: on the line from its center toward `at`, kept in
# far enough that the icon and its label below it fit.
func _pin_inside(view: Rect2, at: Vector2, r: float) -> Vector2:
	var center := view.get_center()
	var half := view.size * 0.5 - Vector2(r * 1.6, r * 2.6)
	var d := at - center
	var t := 1.0
	if absf(d.x) > half.x:
		t = minf(t, half.x / absf(d.x))
	if absf(d.y) > half.y:
		t = minf(t, half.y / absf(d.y))
	return center + d * t


func _on_click(id: String, at: Vector2) -> void:
	if id == "unit:prev":
		cycle(-1)
	elif id == "unit:next":
		cycle(1)
	elif id.begins_with("unit:pip:"):
		loadout_chosen.emit(int(id.substr(9)))
	elif id == "unit:view":
		_spin_from = at.x
		if _stage != null:
			_stage.turning = false
	elif id.begins_with("post:"):
		post_chosen.emit(int(id.substr(5)))
	elif id == "spawn":
		spawn_requested.emit()


func _on_drag(id: String, at: Vector2) -> void:
	if id == "unit:view" and _stage != null:
		_stage.rotate_by((at.x - _spin_from) * 0.012)
		_spin_from = at.x


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton:
		var mb := event as InputEventMouseButton
		if mb.pressed and mb.button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN] \
				and _view.grow(30 * u).has_point(mb.position):
			cycle(-1 if mb.button_index == MOUSE_BUTTON_WHEEL_UP else 1)
			accept_event()
			return
		if mb.button_index == MOUSE_BUTTON_LEFT and not mb.pressed and _stage != null:
			_stage.turning = true
	super._gui_input(event)
