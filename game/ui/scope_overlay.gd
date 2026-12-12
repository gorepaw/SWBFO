# Battlefront II's weapon scope over the whole screen while a scoped weapon
# (ZoomFirstPerson: the sniper rifles) is zoomed in. Its textures are one
# quarter of the overlay (the top-left), mirrored into the other three.
#
#   var scope := ScopeOverlay.new(art)   # Bf2Art: the HUD's textures
#   scope.side = "imp"                   # whose scope: imp, all, rep, cis
#   scope.visible = true
#
# ASSUMPTION: which side's scope is which of weapon_scope .. weapon_scope4
# (the HUD export lists them, not who uses them).
extends Control

const TEXTURES := {"imp": "weapon_scope", "all": "weapon_scope2", "rep": "weapon_scope3", "cis": "weapon_scope4"}

var side := "imp":
	set(value):
		side = value
		queue_redraw()
# Metres to what's under the crosshair (< 0: nothing in reach), shown under
# it: the bolt drops on a long shot (Battlefront's ordnance Gravity 1.0).
var range_m := -1.0:
	set(value):
		if roundi(value) != roundi(range_m):
			range_m = value
			queue_redraw()
var _art: RefCounted
var _edge_cache := {}  # Texture2D -> its corner colour


func _init(art: RefCounted) -> void:
	_art = art
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_IGNORE


func _draw() -> void:
	var texture: Texture2D = _art.texture(TEXTURES.get(side, "weapon_scope")) if _art != null else null
	if texture == null:
		return
	# Drawn for a 4:3 screen: a 4:3 area the screen's height, in the middle.
	var half := Vector2(size.y * 4.0 / 3.0, size.y) / 2
	# A wider screen's strips left and right of it get the art's own outer
	# colour (its corner pixel), so the darkening reaches the screen's edges.
	# They end exactly where the art starts: the colour is translucent, so any
	# overlap draws twice and shows as a dark line down each side.
	var margin := size.x / 2 - half.x
	if margin > 0.0:
		var edge := _edge_colour(texture)
		draw_rect(Rect2(0, 0, margin, size.y), edge)
		draw_rect(Rect2(size.x - margin, 0, margin, size.y), edge)
	# Each quarter faces its corner: mirrored across the middle.
	for corner: Vector2 in [Vector2(1, 1), Vector2(-1, 1), Vector2(1, -1), Vector2(-1, -1)]:
		draw_set_transform(size / 2, 0.0, corner)
		draw_texture_rect(texture, Rect2(-half, half), false)
	draw_set_transform(Vector2.ZERO)
	if _art != null:
		var label := "%d m" % roundi(range_m) if range_m >= 0.0 else "--- m"
		var scale := size.y / 600.0
		_art.draw_text(self, "gamefont_small", label, size / 2 + Vector2(0, size.y * 0.09), scale, "Center",
				Color(0.75, 0.95, 0.8, 0.95))


# The colour of the texture's outer corner (cached per texture).
func _edge_colour(texture: Texture2D) -> Color:
	if _edge_cache.has(texture):
		return _edge_cache[texture]
	var colour := Color.BLACK
	var image := texture.get_image()
	if image != null and not image.is_empty():
		if image.is_compressed():
			image.decompress()
		colour = image.get_pixel(0, 0)
	_edge_cache[texture] = colour
	return colour
