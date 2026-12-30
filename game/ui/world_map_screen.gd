# The world's map (M), as Galaxies' planetary map was: the town around you
# seen from overhead (rendered once from the loaded world when it opens, a
# picture about a meter a pixel), north up, with its places marked: where to
# shop, who gives quests, where to craft, the terminals, your quest's
# waypoint and you. A list beside it names them (nearest first in each kind),
# and hovering one rings it on the map; hovering a marker on the map names it
# in a tooltip. The mouse wheel zooms, a step a notch (bug report 107: there
# were four): 150 m to 1.6 km across of the town, then wider views of the
# planet's ground preview (the radar's), then the whole planet.
# In Battlefront II's frames and fonts.
#
#   map.places = [{position, name, kind: "friend" | "battle" | "quest" | "shop" | "craft" | "service" | "terminal", color}]
#                                    # (always: true: listed first, however far: the city battles, friends)
#                                    # a friend's (docs/SOCIAL.md): a diamond, named on the map
#   map.player_position = ...; map.player_yaw = ...; map.waypoint = {position, name}   # the tracked quest's
#   map.own_waypoint = {position, name}   # your own: right-click the map (or a place, on it or
#                                    # in the list) to set it, right-click it to clear it;
#                                    # own_waypoint_changed tells the HUD
#   map.planet = {texture, left_x, top_z, right_x, bottom_z}   # the radar's minimap
#   map.towns = [{name, position}]   # the planet's towns, named on the map zoomed out
#   map.cities = [{name, position, radius, rank, registered}]   # players' cities (H8g): their
#                                    # limits ringed; a registered one's named
#   map.floor_plan = FloorPlan.view   # inside a building (admin report 374): its floor's plan
#                                    # in place of the overhead picture, closer in (INDOOR_ZOOMS),
#                                    # the room you're in outlined, the shortest walk out drawn,
#                                    # and its ways out listed and marked first
#   map.city_battle = client.get_city_battle()   # the open world's battle (docs/CITY_BATTLES.md):
#                                    # its area ringed and named, its posts in their owners' colors
#   map.next_city_battle = client.get_next_city_battle()   # none on: the next one's town
#                                    # ringed faintly, named with its local start time (bug report 24)
#   map.open_map()
extends "res://ui/bf2_screen.gd"

const CityBattleHud = preload("res://ui/city_battle_hud.gd")
const GalaxyControl = preload("res://ui/galaxy_control.gd")
const SwgSkin = preload("res://ui/swg_skin.gd")
const FloorPlan = preload("res://ui/floor_plan.gd")

signal closed
signal own_waypoint_changed(waypoint: Dictionary)  # {position, name}, or {} when cleared

const ZOOMS := [150.0, 220.0, 300.0, 450.0, 700.0, 1000.0, 1600.0]  # meters across, rendered from overhead
const PLANET_ZOOMS := [3000.0, 6000.0]  # ...then of the planet's preview, those narrower than it; then all of it
# Inside a building, its floor plan's first, nearer in (the town's after it
# show the plan too: the overhead picture is of its roof).
const INDOOR_ZOOMS := [40.0, 70.0, 110.0]
const INDOOR_ZOOM := 1  # (70 m: where the map opens inside)
const OUTDOOR_ZOOM := 2  # (300 m: where it opens outside, as it did)
const RENDER_SIZE := 1024
# How far over you the overhead camera stands. What's placed is drawn only
# within its draw distance of the camera (SwgCity: props, walls and gates
# 1200 m times the View Distance, 900 m at its least), and from 1500 m up a
# town's walls were past it, so the map showed its buildings with no walls
# (admin report 374). From 500 m they're in reach to the corners of the 1 km
# view at the least View Distance (866 m), and of 1.6 km but its corners.
const RENDER_HEIGHT := 500.0
# The render layer (its bit) of what's drawn over the world for the player
# (names, holograms, markers): the overhead picture leaves it out.
const WORLD_UI_LAYER := 2
const SHOP := Color(0.35, 0.92, 0.55)
const QUEST := Color(1.0, 0.8, 0.35)
const CRAFT := Color(0.75, 0.5, 1.0)
const TERMINAL := Color(0.55, 0.85, 1.0)
const BATTLE := Color(1.0, 0.45, 0.4)
const CITY := Color(0.45, 0.85, 1.0)  # a player city's limits (H8g)
const OWN_WAYPOINT := Color(0.55, 0.8, 1.0)  # your own waypoint (the quest's is QUEST's gold)
const FRIEND := Color(1.0, 0.55, 0.85)  # a friend here, friends both ways (docs/SOCIAL.md)
const KINDS := [["exit", "Ways Out"], ["friend", "Friends"], ["battle", "Battle Terminals"], ["quest", "Quests"], ["shop", "Shops"], ["craft", "Crafting"],
		["service", "Services"], ["terminal", "Terminals"]]
# How far from you the list reaches (the slider by Close): its stops, in
# meters, the last everything. 1 km keeps it to the town you're in.
const LIST_RANGES := [100.0, 200.0, 300.0, 500.0, 750.0, 1000.0, 1500.0, 2000.0, 3000.0, 5000.0, 10000.0, INF]
const LIST_RANGE_DEFAULT := 5
const SCROLLBAR_ROOM := 14.0  # the list's scroll bar and the gap before it

var list_range := LIST_RANGE_DEFAULT  # an index into LIST_RANGES (kept while the game runs)

var title := "Map"
var places: Array = []
var player_position := Vector3.ZERO
var player_yaw := 0.0
var waypoint := {}
var own_waypoint := {}
var planet := {}
var floor_plan := {}
var towns: Array = []
var cities: Array = []
var city_battle := {}
var next_city_battle := {}
var own_side := -1  # the side the player is flagged for (its posts' colors: CityBattleHud.side_color)
# Planet control (bug report 127): every planet's holder and buff (the
# client's get_specialist().planet_control), and the planets whose buff you
# have now; Galaxy (by Close) shows them all in place of the list.
var planet_control: Array = []
var planet_buffed: Array = []
var _galaxy := false

var _zoom := OUTDOOR_ZOOM  # an index into _zooms(): 300 m, where the map opened before there were more
var _opened_indoors := false  # whether it was opened inside a building last (each opens at its own zoom)
var _list_scroll := 0      # the list's first line shown (it scrolls with the wheel)
var _list_rect := Rect2()  # where the list is, this frame
var _mouse := Vector2.ZERO
var _picture: Texture2D
var _picture_center := Vector3.ZERO
var _picture_extent := 0.0
var _rendering: SubViewport
var _render_center := Vector3.ZERO
var _render_extent := 0.0
var _render_frames := 0
# Dragged with the left button (the town's views, not the planet's): the
# view's middle this far (game x, z) from you, and the drag going on.
var _pan := Vector2.ZERO
var _panning := false
var _map_rect := Rect2()   # where the map is, this frame
var _clock_text := ""      # this computer's time of day, to the minute, as the battle times show it (bug report 270)
var _clock_minute := -1
var _clock_wait := 0.0     # seconds to the next look at the clock (it only looks while the map is open)


func open_map() -> void:
	visible = true
	_list_scroll = 0
	if _indoors() != _opened_indoors:
		_opened_indoors = _indoors()
		_zoom = INDOOR_ZOOM if _opened_indoors else OUTDOOR_ZOOM
	if _indoors():
		# The building's ways out, listed first and marked (the shortest walk's named so).
		var way: PackedVector2Array = floor_plan.get("route", PackedVector2Array())
		var goal: Vector2 = way[way.size() - 1] if not way.is_empty() else Vector2.INF
		for exit: Vector2 in floor_plan.get("exits", PackedVector2Array()):
			var shortest := goal.is_finite() and exit.distance_squared_to(goal) < 0.01
			places.append({"position": Vector3(exit.x, player_position.y, exit.y),
					"name": "Way out (shortest walk)" if shortest else "Way out", "kind": "exit",
					"color": FloorPlan.EXIT, "always": true})
	_pan = Vector2.ZERO
	_panning = false
	_request_picture()
	_refresh_clock()
	_clock_wait = 1.0
	queue_redraw()


func close_map() -> void:
	visible = false
	_free_render()


# The clock in the screen's corner, to compare with the battle times: rebuilt
# (and the screen repainted) only when the minute turns, looked at once a
# second while the map is open.
func _tick_clock() -> void:
	if _clock_minute != floori(Time.get_unix_time_from_system() / 60.0):
		_refresh_clock()
		queue_redraw()


func _refresh_clock() -> void:
	var now := Time.get_unix_time_from_system()
	_clock_minute = floori(now / 60.0)
	_clock_text = clock_string(_clock_minute * 60)


func _process(delta: float) -> void:
	if visible:
		_clock_wait -= delta
		if _clock_wait <= 0.0:
			_clock_wait = 1.0
			_tick_clock()
	if _rendering == null:
		return
	_render_frames += 1
	if _render_frames < 3:
		return
	var image := _rendering.get_texture().get_image()
	if image != null:
		_picture = ImageTexture.create_from_image(image)
		_picture_center = _render_center
		_picture_extent = _render_extent
	_free_render()
	queue_redraw()


# The view's middle in the town's views: you, moved by the drag.
func _pan_center() -> Vector3:
	return Vector3(player_position.x + _pan.x, player_position.y, player_position.z + _pan.y)


# The town from overhead, `ZOOMS[_zoom]` across around the view's middle: an
# orthographic camera high over the loaded world, north (+z) up, in light
# without fog.
func _request_picture() -> void:
	if _indoors() or _zoom >= ZOOMS.size() or not is_inside_tree():
		return  # (inside, its floor plan is the picture)
	var extent: float = ZOOMS[_zoom]
	var center := _pan_center()
	if _picture != null and is_equal_approx(_picture_extent, extent) \
			and Vector2(center.x - _picture_center.x, center.z - _picture_center.z).length() < extent * 0.15:
		return
	_free_render()
	var viewport := SubViewport.new()
	viewport.size = Vector2i(RENDER_SIZE, RENDER_SIZE)
	viewport.world_3d = get_viewport().world_3d
	viewport.render_target_update_mode = SubViewport.UPDATE_ONCE
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = extent
	camera.near = 1.0
	camera.far = 4000.0
	camera.cull_mask = 0xFFFFF & ~WORLD_UI_LAYER
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.08, 0.08, 0.09)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.5, 0.5, 0.5)
	camera.environment = environment
	viewport.add_child(camera)
	add_child(viewport)
	camera.transform = Transform3D(Basis.looking_at(Vector3.DOWN, Vector3.BACK), center + Vector3.UP * RENDER_HEIGHT)
	camera.current = true
	_rendering = viewport
	_render_center = center
	_render_extent = extent
	_render_frames = 0


func _free_render() -> void:
	if _rendering != null and is_instance_valid(_rendering):
		_rendering.queue_free()
	_rendering = null


# Inside a building (its floor plan's picture): it is, as long as the map's open.
func _indoors() -> bool:
	return not floor_plan.is_empty() and floor_plan.get("texture") != null


# The town's zooms: inside a building, its plan's nearer ones first.
func _town_zooms() -> Array:
	return INDOOR_ZOOMS + ZOOMS if _indoors() else ZOOMS


# Every zoom's meters across, nearest first: the town's, then the planet's.
func _zooms() -> Array:
	if planet.is_empty():
		return _town_zooms()
	var out: Array = _town_zooms().duplicate()
	var whole := _planet_extent()
	for extent: float in PLANET_ZOOMS:
		if extent < whole * 0.8:
			out.append(extent)
	out.append(whole)
	return out


func _planet_extent() -> float:
	return absf(float(planet["right_x"]) - float(planet["left_x"]))


func _planet_center() -> Vector2:
	return Vector2((float(planet["left_x"]) + float(planet["right_x"])) * 0.5,
			(float(planet["top_z"]) + float(planet["bottom_z"])) * 0.5)


# Whether the view is all of the planet (nothing to drag).
func _whole_planet() -> bool:
	return not planet.is_empty() and _zoom >= _zooms().size() - 1


# What's shown: its middle (game x, z) and how many meters across.
func _view() -> Dictionary:
	if _whole_planet():
		return {"center": _planet_center(), "extent": _planet_extent()}
	var center := _pan_center()
	var zooms := _zooms()
	return {"center": Vector2(center.x, center.z), "extent": float(zooms[mini(_zoom, zooms.size() - 1)])}


# A game position on the map: north (+z) up, east (Galaxies' +x, the game's
# -x) right.
func _to_map(at: Vector3, view: Dictionary, rect: Rect2) -> Vector2:
	var center: Vector2 = view["center"]
	var per_meter := rect.size.x / float(view["extent"])
	return rect.get_center() + Vector2(-(at.x - center.x), -(at.z - center.y)) * per_meter


func _paint() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), ui(Color(0, 0, 0, 0.55)))
	# This computer's time of day in the screen's top left corner, in the title's font: the battle times'
	# clock, so a start time reads against it (bug report 270). Above the window's frame, which it clears.
	if _clock_text == "":
		_refresh_clock()
	var clock_at := Vector2(10, 3) * u
	text("gamefont_medium", _clock_text, clock_at)
	text("gamefont_tiny", "local time", clock_at + Vector2(art.text_width("gamefont_medium", _clock_text, u) / u + 6, 6) * u,
			"Left", DIM, 0.8)
	var box := centered(820, 560)
	frame(box)
	text("gamefont_medium", title, box.position + Vector2(18, 12) * u)
	button(Rect2(box.end.x - 110 * u, box.position.y + 10 * u, 92 * u, 28 * u), "Close", "close", false, true)
	button(Rect2(box.end.x - 210 * u, box.position.y + 10 * u, 92 * u, 28 * u), "Places" if _galaxy else "Galaxy",
			"galaxy", false, true)
	if not _galaxy:
		_paint_range_slider(Vector2(box.end.x - 510 * u, box.position.y + 14 * u))
	# Who holds this planet, and its buff (bug report 127).
	var held := GalaxyControl.of_title(planet_control, title)
	if not held.is_empty():
		text("gamefont_tiny", fit_text("gamefont_tiny", GalaxyControl.holder_text(held), 290 * u, 0.8),
				box.position + Vector2(18, 33) * u, "Left", CityBattleHud.side_color(int(held.get("side", -1)), own_side), 0.8)

	var map_rect := Rect2(box.position + Vector2(18, 48) * u, Vector2(490, 490) * u)
	_map_rect = map_rect
	draw_rect(map_rect, ui(Color(0.05, 0.06, 0.08)))
	var view := _view()
	var planet_view := _zoom >= _town_zooms().size() and not planet.is_empty()
	if planet_view:
		# The planet's ground preview: north up, its columns run west to east
		# (Galaxies' +x), so as it is puts east on the right. Zoomed in on it,
		# the part in view.
		# In the Galaxies skin, all of the planet is Galaxies' own planetary
		# map of it (centred on the planet's middle), where there's one. Not
		# zoomed in on it: its 1024 pixels' compression shows at 3 km.
		var skin: Variant = art.skin()
		var galaxies_map: Texture2D = skin.planet_map(title) if skin != null and _whole_planet() else null
		if galaxies_map != null:
			_draw_part(galaxies_map, Vector3.ZERO, SwgSkin.PLANET_MAP_EXTENT, view, map_rect)
		else:
			var center := _planet_center()
			_draw_part(planet["texture"], Vector3(center.x, 0.0, center.y), _planet_extent(), view, map_rect)
	elif _indoors():
		# Inside a building: its floor's plan (FloorPlan), the room you're in
		# outlined and the shortest walk out from you (its ways out are places).
		_draw_part(floor_plan["texture"], floor_plan["center"], float(floor_plan["extent"]), view, map_rect)
		var drawn := FloorPlan.overlay(floor_plan, Vector2(player_position.x, player_position.z),
				func(p: Vector2) -> Vector2: return _to_map(Vector3(p.x, 0.0, p.y), view, map_rect),
				func(a: Vector2, b: Vector2) -> PackedVector2Array: return FloorPlan.clip_to_rect(a, b, map_rect),
				func(_at: Vector2) -> bool: return false,
				func(at: Vector2) -> Vector2: return at)
		var line := maxf(1.5, 2.0 * u)
		if (drawn["outline"] as PackedVector2Array).size() >= 2:
			draw_multiline(drawn["outline"], FloorPlan.CURRENT, line)
		if (drawn["route"] as PackedVector2Array).size() >= 2:
			draw_multiline(drawn["route"], Color(0, 0, 0, 0.6), line * 2.2)
			draw_multiline(drawn["route"], FloorPlan.ROUTE, line)
	elif _picture != null:
		# Where the picture's ground falls in the view (dragged, or rendered at
		# another zoom), the part inside the map drawn (a new one's on its way).
		_draw_part(_picture, _picture_center, _picture_extent, view, map_rect)
		if _rendering != null:
			text("gamefont_tiny", "Surveying...", map_rect.position + Vector2(8, 6) * u, "Left", DIM)
	else:
		text("gamefont_small", "Surveying...", map_rect.get_center() - Vector2(0, 8) * u, "Center", DIM)
	draw_rect(map_rect, ui(Color(0.55, 0.62, 0.75, 0.6)), false, maxf(1.0, u))

	# Players' cities (H8g): every one's limits ringed; a registered one's
	# name as a town's, zoomed out.
	var per_meter := map_rect.size.x / float(view["extent"])
	for city: Dictionary in cities:
		var at := _to_map(city["position"], view, map_rect)
		var r := float(city.get("radius", 0.0)) * per_meter
		if not map_rect.grow(r).has_point(at):
			continue
		var registered := bool(city.get("registered", false))
		var ring := Color(CITY, 0.85 if registered else 0.45)
		_clipped_ring(at, maxf(r, 3.0 * u), ring, map_rect)
		if registered and (planet_view or _zoom >= _town_zooms().size() - 1) and map_rect.grow(-12 * u).has_point(at):
			_town_label(at, str(city.get("name", "")), planet_view)

	# A city battle on: its area ringed in the battle color (at least a
	# marker's size, on the planet), named with its phase; zoomed in enough,
	# its posts in their owners' colors.
	if not city_battle.is_empty():
		var center: Vector3 = city_battle["center"]
		var at := _to_map(center, view, map_rect)
		var r := float(city_battle.get("area_radius", 0.0)) * per_meter
		if map_rect.grow(r).has_point(at):
			_clipped_ring(at, maxf(r, 7.0 * u), BATTLE, map_rect)
			if r > 30.0 * u:
				for p: Dictionary in city_battle.get("posts", []):
					var post := _to_map(p["position"], view, map_rect)
					if map_rect.grow(-4 * u).has_point(post):
						draw_circle(post, 4.5 * u, ui(Color(0, 0, 0, 0.8)))
						draw_circle(post, 3.4 * u, CityBattleHud.side_color(int(p.get("owner", -1)), own_side))
			var label_at := at - Vector2(0, maxf(r, 7.0 * u) - 6.0 * u)
			if map_rect.grow(-12 * u).has_point(label_at):
				_town_label(label_at, battle_label(city_battle), false)
	elif not next_city_battle.is_empty():
		# None on: where and when the next is, its area ringed faintly.
		var at := _to_map(next_city_battle["center"], view, map_rect)
		var r := float(next_city_battle.get("area_radius", 0.0)) * per_meter
		if map_rect.grow(r).has_point(at):
			_clipped_ring(at, maxf(r, 7.0 * u), Color(BATTLE, 0.55), map_rect)
			var label_at := at - Vector2(0, maxf(r, 7.0 * u) - 6.0 * u)
			if map_rect.grow(-12 * u).has_point(label_at):
				_town_label(label_at, next_battle_label(next_city_battle), false)

	# The towns' names, zoomed out (the planet, or 1.6 km across), under the markers.
	if planet_view or _zoom >= _town_zooms().size() - 1:
		for town: Dictionary in towns:
			var at := _to_map(town["position"], view, map_rect)
			if map_rect.grow(-12 * u).has_point(at):
				_town_label(at, str(town.get("name", "")), planet_view)

	# Its places, then your waypoint and you.
	var hovered := int(_hover.trim_prefix("place:")) if _hover.begins_with("place:") else -1
	for i in places.size():
		var place: Dictionary = places[i]
		var at := _to_map(place["position"], view, map_rect)
		if not map_rect.grow(-4 * u).has_point(at):
			continue
		_marker(at, place, i == hovered)
		region(Rect2(at - Vector2(8, 8) * u, Vector2(16, 16) * u), "place:%d" % i)
	if not waypoint.is_empty():
		var at := _to_map(waypoint["position"], view, map_rect)
		if map_rect.has_point(at):
			var icon: Texture2D = art.texture("hud_objective_icon")
			var s := 16.0 * u
			if icon != null:
				draw_texture_rect(icon, Rect2(at - Vector2(s, s) * 0.5, Vector2(s, s)), false, QUEST)
	if not own_waypoint.is_empty():
		var at := _to_map(own_waypoint["position"], view, map_rect)
		if map_rect.has_point(at):
			var icon: Texture2D = art.texture("hud_objective_icon")
			var s := 18.0 * u
			if icon != null:
				draw_texture_rect(icon, Rect2(at - Vector2(s, s) * 0.5 + Vector2(1, 1) * u, Vector2(s, s)), false,
						Color(0, 0, 0, 0.8))
				draw_texture_rect(icon, Rect2(at - Vector2(s, s) * 0.5, Vector2(s, s)), false, OWN_WAYPOINT)
	var you := _to_map(player_position, view, map_rect)
	if map_rect.has_point(you):
		var icon: Texture2D = art.texture("player_icon")
		var s := 14.0 * u
		draw_set_transform(you, -player_yaw + PI, Vector2.ONE)  # up the map is north: you face -z at yaw 0
		if icon != null:
			draw_texture_rect(icon, Rect2(-Vector2(s, s) * 0.72, Vector2(s, s) * 1.44), false, Color(0, 0, 0, 0.8))
			draw_texture_rect(icon, Rect2(-Vector2(s, s) * 0.5, Vector2(s, s)), false, Color(1.0, 0.92, 0.45))
		draw_set_transform(Vector2.ZERO, 0.0, Vector2.ONE)

	# The list beside it, nearest first in each kind: every kind, scrolled
	# with the wheel when it's longer than the map.
	var x := map_rect.end.x + 16 * u
	var width := box.end.x - 18 * u - x
	var row := 14.0 * u
	var lines: Array = []  # [kind header label] or place index
	for kind: Array in ([] if _galaxy else KINDS):  # (the Galaxy page: none)
		var mine: Array = []
		for i in places.size():
			if str(places[i].get("kind", "")) == kind[0] \
					and (_distance(places[i]) <= LIST_RANGES[list_range] or bool(places[i].get("always", false))):
				mine.append(i)
		if mine.is_empty():
			continue
		mine.sort_custom(func(a: int, b: int) -> bool:
			var first_a := bool(places[a].get("always", false))
			if first_a != bool(places[b].get("always", false)):
				return first_a
			return _distance(places[a]) < _distance(places[b]))
		if not lines.is_empty():
			lines.append("")  # a gap between kinds
		lines.append([str(kind[1]), mine.size()])
		lines.append_array(mine)
	_list_rect = Rect2(x - 4 * u, map_rect.position.y, width + 8 * u, map_rect.size.y)
	# Each line's height; the furthest it scrolls shows the last line at the bottom.
	var heights: Array[float] = []
	for entry: Variant in lines:
		heights.append(row * 0.5 if entry is String else (row + 3 * u if entry is Array else row))
	var last_top := lines.size() - 1
	var below := 0.0
	while last_top >= 0 and below + heights[last_top] <= map_rect.size.y:
		below += heights[last_top]
		last_top -= 1
	_list_scroll = clampi(_list_scroll, 0, maxi(0, last_top + 1))
	# Longer than the map: a scroll bar down its right (bug report 133), the
	# distances moved in from it. (As many lines shown as fit at its end, so
	# the bar's end is the list's.)
	if last_top >= 0:
		width -= SCROLLBAR_ROOM * u
		scrollbar(Rect2(x + width + (SCROLLBAR_ROOM - 8.0) * u, map_rect.position.y, 8.0 * u, map_rect.size.y),
				"_list_scroll", lines.size() - (last_top + 1), lines.size())
	var y := map_rect.position.y
	var shown_to := _list_scroll
	for n in range(_list_scroll, lines.size()):
		if y + heights[n] > map_rect.end.y + 0.5:
			break
		shown_to = n + 1
		var entry: Variant = lines[n]
		if entry is String:
			y += row * 0.5
			continue
		if entry is Array:
			text("gamefont_small", "%s (%d)" % [entry[0], entry[1]], Vector2(x, y), "Left", ACCENT)
			y += row + 3 * u
			continue
		var i: int = entry
		var place: Dictionary = places[i]
		var line := Rect2(x - 4 * u, y - 1 * u, width + 4 * u, row)
		if i == hovered:
			draw_rect(line, ui(Color(1, 1, 1, 0.08)))
		draw_circle(Vector2(x + 4 * u, y + row * 0.45), 3.5 * u, place.get("color", TEXT))
		var name := str(place.get("name", ""))
		var meters := _distance(place)
		var distance := "%d m" % roundi(meters) if meters < 1000 else "%.1f km" % (meters / 1000.0)
		text("gamefont_tiny", _fit(name, width - 60 * u), Vector2(x + 12 * u, y), "Left",
				TEXT if i == hovered else DIM)
		text("gamefont_tiny", distance, Vector2(x + width, y), "Right", DIM)
		region(line, "place:%d" % i)
		y += row
	if _list_scroll > 0 or shown_to < lines.size():
		text("gamefont_tiny", "%d-%d of %d  (wheel)" % [_list_scroll + 1, shown_to, lines.size()],
				Vector2(x + width, map_rect.end.y + 4 * u), "Right", DIM)

	if _galaxy:
		GalaxyControl.paint_list(self, Rect2(x, map_rect.position.y, width, map_rect.size.y), planet_control,
				GalaxyControl.of_title(planet_control, title), planet_buffed, own_side)

	var span := float(view["extent"])
	var scale := "%d m across" % roundi(span) if span < 1000 else "%.1f km across" % (span / 1000.0)
	text("gamefont_tiny", ("The planet" if _whole_planet() else scale + "    Drag: move") +
			"    Wheel: zoom    Right-click: waypoint    M / Esc: close",
			Vector2(map_rect.position.x, map_rect.end.y + 4 * u), "Left", DIM)

	# What the cursor is over, named beside it.
	if hovered >= 0 and hovered < places.size() and map_rect.has_point(_mouse):
		var place: Dictionary = places[hovered]
		var meters := _distance(place)
		var kind_label := ""
		for kind: Array in KINDS:
			if kind[0] == str(place.get("kind", "")):
				kind_label = str(kind[1])
		if str(place.get("kind", "")) == "friend":
			kind_label = "Friend"
		elif str(place.get("kind", "")) == "exit":
			kind_label = "Doorway to the outside"
		_tooltip(str(place.get("name", "")), "%s  -  %s" % [kind_label,
				"%d m" % roundi(meters) if meters < 1000 else "%.1f km" % (meters / 1000.0)], place.get("color", TEXT))


# `texture`, `extent` m across round `center`, where its ground falls in the
# view: the part inside the map.
func _draw_part(texture: Texture2D, center: Vector3, extent: float, view: Dictionary, map_rect: Rect2) -> void:
	var shown := map_rect.size.x * extent / float(view["extent"])
	var picture_rect := Rect2(_to_map(center, view, map_rect) - Vector2(shown, shown) * 0.5, Vector2(shown, shown))
	var inside := picture_rect.intersection(map_rect)
	if inside.has_area():
		var texels := texture.get_size() / picture_rect.size
		draw_texture_rect_region(texture, inside,
				Rect2((inside.position - picture_rect.position) * texels, inside.size * texels))


# A city battle's name on the map and in its list: the town and its phase.
static func battle_label(battle: Dictionary) -> String:
	var phase := str(battle.get("phase", ""))
	var when := " (soon)" if phase == "forming" else (" (over)" if phase == "ended" else "")
	return "Battle for %s%s" % [str(battle.get("town", "")), when]


# The next battle's name on the map and in its list: the town and when it
# starts, on this computer's clock (bug report 63: back to back, it's under
# a minute off, "starting").
static func next_battle_label(next: Dictionary) -> String:
	if float(next.get("starts_in", 0)) < 60.0:
		return "Next battle: %s, starting" % str(next.get("town", ""))
	# (To the nearest minute, as the slots are: seconds lost on the way don't make 21:00 20:59.)
	var at := roundi((Time.get_unix_time_from_system() + float(next.get("starts_in", 0))) / 60.0) * 60
	return "Next battle: %s, %s" % [str(next.get("town", "")), clock_string(at)]


# A time of day (`unix`, seconds since 1970 UTC) on this computer's clock, 24
# hours, to the minute: the battle times and the screen's own clock, one format.
static func clock_string(unix: int) -> String:
	var when := Time.get_datetime_dict_from_unix_time(unix + int(Time.get_time_zone_from_system().get("bias", 0)) * 60)
	return "%d:%02d" % [int(when["hour"]), int(when["minute"])]


# A ring round `at`, drawn only where it's inside `clip` (its points outside skipped).
func _clipped_ring(at: Vector2, radius: float, color: Color, clip: Rect2) -> void:
	var steps := 72
	var last := at + Vector2(radius, 0)
	for i in range(1, steps + 1):
		var a := TAU * float(i) / float(steps)
		var next := at + Vector2(cos(a), sin(a)) * radius
		if clip.has_point(last) and clip.has_point(next):
			draw_line(last, next, color, maxf(1.5, 1.5 * u))
		last = next


# A town's name, in white over a dark shadow; on the planet a dot marks it.
func _town_label(at: Vector2, name: String, with_dot: bool) -> void:
	var font := "gamefont_small"
	if with_dot:
		draw_circle(at, 3.5 * u, ui(Color(0, 0, 0, 0.85)))
		draw_circle(at, 2.5 * u, ui(Color(1, 1, 1)))
	var y := at.y - (20.0 if with_dot else 9.0) * u
	for offset: Vector2 in [Vector2(-1, 0), Vector2(1, 0), Vector2(0, -1), Vector2(0, 1)]:
		text(font, name, Vector2(at.x, y) + offset * maxf(1.0, u), "Center", Color(0, 0, 0, 0.85))
	text(font, name, Vector2(at.x, y), "Center", Color(1, 1, 1))


# A place's marker: a dot in its kind's color, outlined; a quest giver's is
# Battlefront's objective chevron. Hovered (in the list), ringed.
func _marker(at: Vector2, place: Dictionary, hovered: bool) -> void:
	var color: Color = place.get("color", TEXT)
	if hovered:
		draw_arc(at, 11 * u, 0, TAU, 24, ui(Color(1, 1, 1, 0.9)), maxf(1.5, 1.5 * u))
	if str(place.get("kind", "")) == "friend":
		_friend_marker(at, str(place.get("name", "")), color)
		return
	var icon: Texture2D = art.texture("hud_objective_icon") if str(place.get("kind", "")) == "quest" else null
	if icon != null:
		var s := 14.0 * u
		draw_texture_rect(icon, Rect2(at - Vector2(s, s) * 0.5 + Vector2(1, 1), Vector2(s, s)), false, Color(0, 0, 0, 0.7))
		draw_texture_rect(icon, Rect2(at - Vector2(s, s) * 0.5, Vector2(s, s)), false, color)
		return
	draw_circle(at, 5.0 * u, ui(Color(0, 0, 0, 0.75)))
	draw_circle(at, 3.8 * u, color)


# A friend's marker (docs/SOCIAL.md): a diamond in FRIEND's pink, outlined,
# their name over it (in the town labels' shadowed font, smaller).
func _friend_marker(at: Vector2, name: String, color: Color) -> void:
	var r := 6.5 * u
	var outline := PackedVector2Array([at + Vector2(0, -r - 1.5 * u), at + Vector2(r + 1.5 * u, 0),
			at + Vector2(0, r + 1.5 * u), at + Vector2(-r - 1.5 * u, 0)])
	draw_colored_polygon(outline, ui(Color(0, 0, 0, 0.85)))
	draw_colored_polygon(PackedVector2Array([at + Vector2(0, -r), at + Vector2(r, 0), at + Vector2(0, r),
			at + Vector2(-r, 0)]), color)
	var y := at.y - r - 15.0 * u
	for offset: Vector2 in [Vector2(-1, 0), Vector2(1, 0), Vector2(0, -1), Vector2(0, 1)]:
		text("gamefont_tiny", name, Vector2(at.x, y) + offset * maxf(1.0, u), "Center", Color(0, 0, 0, 0.85))
	text("gamefont_tiny", name, Vector2(at.x, y), "Center", color)


# A tooltip by the cursor, in Battlefront's frame: a name, and under it a line of detail.
func _tooltip(name: String, detail: String, color: Color) -> void:
	var width := maxf(art.text_width("gamefont_small", name, u), art.text_width("gamefont_tiny", detail, u)) + 24 * u
	var box := Rect2(_mouse + Vector2(16, 14) * u, Vector2(width, 40 * u))
	if box.end.x > size.x:
		box.position.x = _mouse.x - 16 * u - box.size.x
	if box.end.y > size.y:
		box.position.y = _mouse.y - 14 * u - box.size.y
	draw_rect(box, ui(Color(0.04, 0.05, 0.07, 0.92)))
	frame(box)
	text("gamefont_small", name, box.position + Vector2(12, 5) * u, "Left", color)
	text("gamefont_tiny", detail, box.position + Vector2(12, 23) * u, "Left", DIM)


# "List within [----o---] 1 km": Battlefront's slider, as the options'.
func _paint_range_slider(at: Vector2) -> void:
	text("gamefont_tiny", "List within", at + Vector2(0, 4) * u, "Left", DIM)
	var track := Rect2(at + Vector2(70, 6) * u, Vector2(130, 9) * u)
	var fill := float(list_range) / float(LIST_RANGES.size() - 1)
	draw_rect(track, ui(Color(0.02, 0.03, 0.06, 0.9)))
	var bar: Texture2D = art.texture("slider_bg")
	if bar != null:
		# Only the bar's opaque middle band (its sides are clear), so the fill
		# runs right up to the knob.
		draw_texture_rect_region(bar, Rect2(track.position, Vector2(track.size.x * fill, track.size.y)),
				Rect2(bar.get_width() * 0.375, 0, bar.get_width() * 0.25, bar.get_height()), Color(0.75, 0.85, 1.0))
	draw_rect(track, ui(Color(0.55, 0.6, 0.7)), false, maxf(1.0, u))
	var knob := Vector2(track.position.x + fill * track.size.x, track.get_center().y)
	draw_rect(Rect2(knob - Vector2(6, 10) * u, Vector2(12, 20) * u), ui(Color(0.05, 0.05, 0.08)))
	art.draw_icon(self, "slider_fg", Rect2(knob - Vector2(5, 9) * u, Vector2(10, 18) * u))
	text("gamefont_tiny", _range_label(LIST_RANGES[list_range]), at + Vector2(210, 4) * u, "Left", TEXT)
	region(Rect2(track.position - Vector2(6, 8) * u, track.size + Vector2(12, 16) * u), "range")


static func _range_label(meters: float) -> String:
	if is_inf(meters):
		return "All"
	return "%d m" % roundi(meters) if meters < 1000.0 else ("%.1f km" % (meters / 1000.0)).replace(".0 km", " km")


func _set_range_from(at: Vector2) -> void:
	for r: Dictionary in _regions:
		if r["id"] == "range":
			var area: Rect2 = r["rect"]
			var fraction := clampf((at.x - area.position.x - 6 * u) / (area.size.x - 12 * u), 0.0, 1.0)
			var stop := roundi(fraction * float(LIST_RANGES.size() - 1))
			if stop != list_range:
				list_range = stop
				_list_scroll = 0
				queue_redraw()


func _on_drag(id: String, at: Vector2) -> void:
	if id == "range":
		_set_range_from(at)


func _distance(place: Dictionary) -> float:
	var at: Vector3 = place["position"]
	return Vector2(at.x - player_position.x, at.z - player_position.z).length()


func _fit(value: String, width: float) -> String:
	if art.text_width("gamefont_tiny", value, u) <= width:
		return value
	while value.length() > 3 and art.text_width("gamefont_tiny", value + "...", u) > width:
		value = value.substr(0, value.length() - 1)
	return value + "..."


# A right-click (bug report 23): on your waypoint, it's cleared; on a place
# (its marker, or its line in the list), the waypoint goes there, named for
# it; elsewhere on the map, there. Whether the click was one of these.
func _right_click_waypoint(at: Vector2) -> bool:
	var view := _view()
	if not own_waypoint.is_empty() and _map_rect.has_point(at) \
			and _to_map(own_waypoint["position"], view, _map_rect).distance_to(at) <= 10 * u:
		_set_own_waypoint({})
		return true
	if _hover.begins_with("place:"):
		var i := int(_hover.trim_prefix("place:"))
		if i >= 0 and i < places.size():
			var place: Dictionary = places[i]
			var p: Vector3 = place["position"]
			_set_own_waypoint({"position": Vector3(p.x, 0.0, p.z), "name": str(place.get("name", "Waypoint"))})
			return true
	if not _map_rect.has_point(at):
		return false
	_set_own_waypoint({"position": _to_world(at, view, _map_rect), "name": "Marked on the map"})
	return true


# _to_map's other way: the game position (x, z; y 0, put on the ground where
# it's shown) under a point on the map.
func _to_world(at: Vector2, view: Dictionary, rect: Rect2) -> Vector3:
	var center: Vector2 = view["center"]
	var per_meter := rect.size.x / float(view["extent"])
	var d := (at - rect.get_center()) / per_meter
	return Vector3(center.x - d.x, 0.0, center.y - d.y)


func _set_own_waypoint(wp: Dictionary) -> void:
	own_waypoint = wp
	own_waypoint_changed.emit(wp.duplicate())
	UiSounds.play(&"click")
	queue_redraw()


func _on_click(id: String, at: Vector2) -> void:
	if id == "close":
		closed.emit()
	elif id == "galaxy":
		_galaxy = not _galaxy
		UiSounds.play(&"click")
	elif id == "range":
		_set_range_from(at)


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseMotion:
		_mouse = (event as InputEventMouseMotion).position
	# Dragging the map moves it (all of the planet shows it all already).
	var town_view := not _whole_planet()
	if event is InputEventMouseButton and (event as InputEventMouseButton).button_index == MOUSE_BUTTON_LEFT:
		var press := event as InputEventMouseButton
		if press.pressed and town_view and _map_rect.has_point(press.position):
			_panning = true
			accept_event()
			return
		if not press.pressed and _panning:
			_panning = false
			_request_picture()
			queue_redraw()
			accept_event()
			return
	if event is InputEventMouseButton and event.pressed \
			and (event as InputEventMouseButton).button_index == MOUSE_BUTTON_RIGHT:
		var at := (event as InputEventMouseButton).position
		if _right_click_waypoint(at):
			accept_event()
			return
	if event is InputEventMouseMotion and _panning:
		var per_meter := _map_rect.size.x / float(_view()["extent"])
		# (Right on the map is east, the game's -x; up is north, +z.)
		_pan += (event as InputEventMouseMotion).relative / per_meter
		if _rendering == null:
			_request_picture()  # (one at a time: a new one each motion would never finish)
		queue_redraw()
		accept_event()
		return
	if event is InputEventMouseButton and event.pressed \
			and (event as InputEventMouseButton).button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN] \
			and _list_rect.has_point((event as InputEventMouseButton).position):
		# Over the list: it scrolls (three lines a notch).
		var notch := -3 if (event as InputEventMouseButton).button_index == MOUSE_BUTTON_WHEEL_UP else 3
		_list_scroll = maxi(0, _list_scroll + notch)
		queue_redraw()
		accept_event()
		return
	if event is InputEventMouseButton and event.pressed \
			and (event as InputEventMouseButton).button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_DOWN]:
		var last := _zooms().size() - 1
		var step := -1 if (event as InputEventMouseButton).button_index == MOUSE_BUTTON_WHEEL_UP else 1
		var was_planet := _zoom >= _town_zooms().size()
		_zoom = clampi(_zoom + step, 0, last)
		if was_planet and _zoom < _town_zooms().size():
			_pan = Vector2.ZERO  # (back on the town round you: only the world near you is drawn)
		_request_picture()
		queue_redraw()
		accept_event()
		return
	super._gui_input(event)
	if event is InputEventMouseMotion and _hover.begins_with("place:"):
		queue_redraw()  # (the tooltip follows the cursor)
