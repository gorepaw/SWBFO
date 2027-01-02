# The flat symbols floating over the world's places, for the ones Battlefront
# has no picture of: an exclamation mark (a quest giver), a stack of coins
# (somewhere to sell, the bank), a chest (a shop), chance cubes (gambling and
# the arcade), a star (a data terminal), a trainer's own smaller, sharper star (with a long chevron
# pointing up over it while they've a perk you could learn), a cross (a clinic), a ringed cross (a cloning facility), a wrench (crafting:
# Battlefront's own, hud_active_repair_icon, is too small to stay sharp), a
# shuttle (travel), a starfighter (a space battle terminal) and a holoprojector
# broadcasting (NewsNet, the HoloNet). Drawn here in
# white (the hologram tints them): a translucent body with a bright outline,
# as its own hologram icons are.
#
#   var texture := PlaceSymbols.texture("coins")   # null for a name it hasn't
#   var ring := PlaceSymbols.outline("quest")      # a ring round it alone (null: none)
extends RefCounted

const SIZE := 96
const NAMES := ["quest", "coins", "chest", "dice", "star", "trainer", "trainer_perk", "cross", "clone", "wrench", "shuttle",
		"fighter", "news"]
const BODY := 0.32      # how solid a symbol's inside is (its outline is 1.0)
const STROKE := 4.5     # outline width, pixels
const OUTLINE_GAP := 1.0    # pixels between a symbol and its separate outline (outline())
const OUTLINE_WIDTH := 4.0  # (the quest mark's reaches 4 px from the image's top edge)

static var _cache := {}


static func texture(name: String) -> Texture2D:
	if _cache.has(name):
		return _cache[name]
	if not NAMES.has(name):
		return null
	var image := Image.create(SIZE, SIZE, false, Image.FORMAT_RGBA8)
	image.fill(Color(1, 1, 1, 0))
	match name:
		"quest":
			_quest(image)
		"coins":
			_coins(image)
		"chest":
			_chest(image)
		"dice":
			_dice(image)
		"star":
			_star(image)
		"trainer":
			_trainer_star(image)
		"trainer_perk":
			_trainer_star(image)
			_perk_chevron(image)
		"cross":
			_cross(image)
		"clone":
			_clone(image)
		"wrench":
			_wrench(image)
		"shuttle":
			_shuttle(image)
		"fighter":
			_fighter(image)
		"news":
			_news(image)
	image.generate_mipmaps()
	var made := ImageTexture.create_from_image(image)
	_cache[name] = made
	return made


# --- signed distances (negative inside), in pixels ---

static func _box(p: Vector2, center: Vector2, half: Vector2, round_by := 0.0) -> float:
	var q := (p - center).abs() - half + Vector2.ONE * round_by
	return Vector2(maxf(q.x, 0.0), maxf(q.y, 0.0)).length() + minf(maxf(q.x, q.y), 0.0) - round_by


static func _circle(p: Vector2, center: Vector2, radius: float) -> float:
	return p.distance_to(center) - radius


# Near enough: an ellipse's distance, by scaling space.
static func _ellipse(p: Vector2, center: Vector2, radii: Vector2) -> float:
	return (((p - center) / radii).length() - 1.0) * minf(radii.x, radii.y)


static func _segment(p: Vector2, a: Vector2, b: Vector2) -> float:
	var ab := b - a
	var t := clampf((p - a).dot(ab) / maxf(ab.length_squared(), 0.0001), 0.0, 1.0)
	return p.distance_to(a + ab * t)


# A closed polygon: the nearest edge's distance, negative inside (even-odd).
static func _polygon(p: Vector2, points: PackedVector2Array) -> float:
	var d := INF
	var inside := false
	for i in points.size():
		var a := points[i]
		var b := points[(i + 1) % points.size()]
		d = minf(d, _segment(p, a, b))
		if (a.y > p.y) != (b.y > p.y) and p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x:
			inside = not inside
	return -d if inside else d


# Paints a shape over what's there: its body (`BODY` opaque; an `inside` of 1
# for a solid mark), then its outline (`stroke` px wide) when `outline` is
# set. Painting in order covers what's behind, so stacked shapes (coins) show
# their edges.
static func _paint(image: Image, shape: Callable, outline := true, inside := BODY, stroke := STROKE) -> void:
	for y in SIZE:
		for x in SIZE:
			var d: float = shape.call(Vector2(x + 0.5, y + 0.5))
			var cover := clampf(0.5 - d, 0.0, 1.0)
			if cover <= 0.0 and (not outline or d > stroke * 0.5 + 0.5):
				continue
			var alpha := image.get_pixel(x, y).a
			if cover > 0.0:
				alpha = lerpf(alpha, inside, cover)
			if outline:
				alpha = maxf(alpha, clampf(stroke * 0.5 + 0.5 - absf(d), 0.0, 1.0))
			image.set_pixel(x, y, Color(1, 1, 1, alpha))


# A line, outline-bright.
static func _line(image: Image, a: Vector2, b: Vector2, width := STROKE) -> void:
	_paint(image, func(p: Vector2) -> float: return _segment(p, a, b) - width * 0.5, false, 1.0)


static func _quest(image: Image) -> void:
	_paint(image, func(p: Vector2) -> float: return _quest_shape(p), false, 1.0)


# The bar tapers down to the dot: a rounded box over a circle.
static func _quest_shape(p: Vector2) -> float:
	return minf(_box(p, Vector2(48, 36), Vector2(11, 27), 9.0), _circle(p, Vector2(48, 79), 10.5))


# A symbol's outline alone: a ring round its shape, OUTLINE_GAP out and
# OUTLINE_WIDTH wide, drawn over the symbol in another color (too-easy work's
# grey mark, ringed in the color it would have). null for a symbol without
# one (only the quest mark has one so far).
static func outline(name: String) -> Texture2D:
	var key := "outline:" + name
	if _cache.has(key):
		return _cache[key]
	var shape: Callable
	match name:
		"quest":
			shape = func(p: Vector2) -> float: return _quest_shape(p)
		_:
			return null
	var image := Image.create(SIZE, SIZE, false, Image.FORMAT_RGBA8)
	image.fill(Color(1, 1, 1, 0))
	_paint(image, func(p: Vector2) -> float:
		return absf(float(shape.call(p)) - OUTLINE_GAP - OUTLINE_WIDTH * 0.5) - OUTLINE_WIDTH * 0.5, false, 1.0)
	image.generate_mipmaps()
	var made := ImageTexture.create_from_image(image)
	_cache[key] = made
	return made


static func _coins(image: Image) -> void:
	# Three coins stacked, seen from a little above: each an ellipse over its edge.
	var rx := 36.0
	var ry := 12.0
	var thick := 11.0
	for i in 3:
		var y := 72.0 - i * 20.0
		var top := Vector2(48, y)
		_paint(image, func(p: Vector2) -> float:
			return minf(minf(_ellipse(p, top, Vector2(rx, ry)), _ellipse(p, top + Vector2(0, thick), Vector2(rx, ry))),
					_box(p, top + Vector2(0, thick * 0.5), Vector2(rx, thick * 0.5))))
	# The top coin's rim.
	var face := Vector2(48, 32)
	_paint(image, func(p: Vector2) -> float: return _ellipse(p, face, Vector2(rx - 12.0, ry - 5.0)), true, 0.0)


static func _star(image: Image) -> void:
	# Five points, the lines between them straight: its radius by how far round the point it is.
	var center := Vector2(48, 52)
	_paint(image, func(p: Vector2) -> float:
		var d := p - center
		var a := fposmod(atan2(d.y, d.x) + PI * 0.5, TAU / 5.0) / (TAU / 5.0)  # 0 at a point, 0.5 at a valley
		var t := minf(a, 1.0 - a) * 2.0
		return d.length() - lerpf(42.0, 18.0, t))


# A trainer's: a five-pointed star smaller and sharper than the plain one
# (points out at the classic 0.38 ratio, its edges true straight lines, a
# brighter body and a finer outline), low in the image to leave room for
# the perk chevron over it, so it stands in the same place with or without.
const TRAINER_STAR_AT := Vector2(48, 61)
const TRAINER_STAR_OUTER := 30.0
const TRAINER_STAR_INNER := 11.5


static func _trainer_star(image: Image) -> void:
	var corners := PackedVector2Array()
	for i in 10:
		var r := TRAINER_STAR_OUTER if i % 2 == 0 else TRAINER_STAR_INNER
		var a := -PI * 0.5 + i * PI / 5.0
		corners.append(TRAINER_STAR_AT + Vector2(cos(a), sin(a)) * r)
	_paint(image, func(p: Vector2) -> float:
		var edge := INF
		for i in 10:
			edge = minf(edge, _segment(p, corners[i], corners[(i + 1) % 10]))
		# Inside by how far round a point it is: a star is all in sight of its middle.
		var d := p - TRAINER_STAR_AT
		var k := fposmod(atan2(d.y, d.x) + PI * 0.5, TAU / 5.0) / (TAU / 5.0)
		var t := minf(k, 1.0 - k) * 2.0  # 0 at a point, 1 at a valley
		# (The edge's radius there, a straight line between point and valley.)
		var half := PI / 5.0
		var ang := t * half
		var rim := TRAINER_STAR_OUTER * TRAINER_STAR_INNER * sin(half) / (TRAINER_STAR_OUTER * sin(ang)
				+ TRAINER_STAR_INNER * sin(half - ang))
		return -edge if d.length() < rim else edge, true, 0.5, 3.0)


# A perk to learn: one long, plain chevron pointing up over the trainer's
# star (not Battlefront's objective chevrons, which mark who a step wants).
static func _perk_chevron(image: Image) -> void:
	_line(image, Vector2(13, 30), Vector2(48, 13), 6.0)
	_line(image, Vector2(48, 13), Vector2(83, 30), 6.0)


static func _cross(image: Image) -> void:
	_paint(image, func(p: Vector2) -> float:
		return minf(_box(p, Vector2(48, 48), Vector2(11, 34), 4.0), _box(p, Vector2(48, 48), Vector2(34, 11), 4.0)))


# A cloning facility's: a bright ring round a cross, larger than a clinic's.
static func _clone(image: Image) -> void:
	_paint(image, func(p: Vector2) -> float: return absf(_circle(p, Vector2(48, 48), 41.0)) - 3.0, false, 1.0)
	_paint(image, func(p: Vector2) -> float:
		return minf(_box(p, Vector2(48, 48), Vector2(9, 27), 3.0), _box(p, Vector2(48, 48), Vector2(27, 9), 3.0)))
	_paint(image, func(p: Vector2) -> float: return _circle(p, Vector2(48, 48), 6.0), false, 1.0)


# An open-ended wrench, on the diagonal: its jaw up and right, a ring at its foot.
static func _wrench(image: Image) -> void:
	var turn := Transform2D(-PI / 4.0, Vector2.ZERO)
	_paint(image, func(p: Vector2) -> float:
		var q := turn * (p - Vector2(48, 48)) + Vector2(48, 48)  # the wrench upright
		var handle := _box(q, Vector2(48, 52), Vector2(7, 24), 3.0)
		var head := _circle(q, Vector2(48, 22), 17.0)
		var foot := _circle(q, Vector2(48, 78), 11.0)
		var jaw := _box(q, Vector2(48, 9), Vector2(6.5, 13), 1.0)
		var eye := _circle(q, Vector2(48, 78), 4.5)
		return maxf(maxf(minf(minf(handle, head), foot), -jaw), -eye))


# A shuttle head-on: its tall middle fin, its body and two wings swept down.
static func _shuttle(image: Image) -> void:
	_paint(image, func(p: Vector2) -> float:
		var fin := _segment(p, Vector2(48, 9), Vector2(48, 48)) - 6.5
		var body := _box(p, Vector2(48, 58), Vector2(21, 14), 7.0)
		var left := _segment(p, Vector2(32, 66), Vector2(11, 90)) - 5.0
		var right := _segment(p, Vector2(64, 66), Vector2(85, 90)) - 5.0
		return minf(minf(fin, body), minf(left, right)))
	_paint(image, func(p: Vector2) -> float: return _box(p, Vector2(48, 56), Vector2(10, 4), 2.0), false, 1.0)  # its window


# A starfighter head-on: its round hull, four wings spread, a cannon at each tip.
static func _fighter(image: Image) -> void:
	var tips := [Vector2(14, 22), Vector2(82, 22), Vector2(14, 74), Vector2(82, 74)]
	_paint(image, func(p: Vector2) -> float:
		var d := _circle(p, Vector2(48, 48), 14.0)
		for tip: Vector2 in tips:
			d = minf(d, _segment(p, Vector2(48, 48), tip) - 5.0)
			d = minf(d, _box(p, tip, Vector2(4, 12), 2.0))
		return d)
	_paint(image, func(p: Vector2) -> float: return _circle(p, Vector2(48, 48), 6.0), false, 1.0)  # its nose


# NewsNet, the HoloNet: a holoprojector on its stand, broadcasting (three
# arcs rising from its emitter).
static func _news(image: Image) -> void:
	var emitter := Vector2(48, 60)
	_paint(image, func(p: Vector2) -> float:
		var base := _ellipse(p, Vector2(48, 86), Vector2(24, 6))
		var stem := _segment(p, Vector2(48, 64), Vector2(48, 84)) - 4.0
		return minf(base, stem))
	_paint(image, func(p: Vector2) -> float: return _circle(p, emitter, 9.0), true, 1.0)
	for r: float in [22.0, 35.0, 48.0]:
		_paint(image, func(p: Vector2) -> float:
			var q := p - emitter
			var off_up := absf(atan2(q.x, -q.y)) - 0.8  # radians past the arc's ends
			return maxf(absf(q.length() - r) - 3.2, off_up * q.length()), false, 1.0)


# Chance cubes (the owner's pick, 2027-01-01, over a Sabacc fan and a credit
# chip, for "a new overhead symbol for the games. the flower is lame"): two
# dice seen corner-on, the smaller behind, each face's pips solid.
static func _dice(image: Image) -> void:
	_die(image, Vector2(62, 36), 27.0, [Vector2.ZERO], [Vector2(-0.6, -0.6), Vector2(0.6, 0.6)],
			[Vector2(-0.7, -0.5), Vector2.ZERO, Vector2(0.7, 0.5)])
	_die(image, Vector2(36, 60), 30.0, [Vector2(-0.9, 0), Vector2(0.9, 0), Vector2(0, -0.5), Vector2(0, 0.5)],
			[Vector2.ZERO], [Vector2(-0.7, -0.5), Vector2(0.7, 0.5)])


# One die: a hexagon (its outline), the three edges meeting at its near
# corner, and each face's pips (offsets from the face's middle, in fifths of
# the radius).
static func _die(image: Image, center: Vector2, r: float, top: Array, left: Array, right: Array) -> void:
	var v := PackedVector2Array()
	for k in 6:
		var t := deg_to_rad(90.0 + 60.0 * k)
		v.append(center + Vector2(cos(t), -sin(t)) * r)
	_paint(image, func(p: Vector2) -> float: return _polygon(p, v))
	for corner: int in [3, 1, 5]:
		_line(image, center, v[corner], 3.2)
	var faces := [[(v[0] + v[1] + v[5] + center) / 4.0, top], [(v[1] + v[2] + v[3] + center) / 4.0, left],
			[(v[3] + v[4] + v[5] + center) / 4.0, right]]
	for face: Array in faces:
		var middle: Vector2 = face[0]
		for offset: Vector2 in face[1]:
			var at := middle + offset * r * 0.2
			_paint(image, func(p: Vector2) -> float: return _circle(p, at, r * 0.085), false, 1.0)


static func _chest(image: Image) -> void:
	# A body with a domed lid, a seam where they meet, two straps and a latch.
	var seam := 48.0
	_paint(image, func(p: Vector2) -> float:
		var body := _box(p, Vector2(48, 66), Vector2(36, 20), 3.0)
		var lid := maxf(_ellipse(p, Vector2(48, seam), Vector2(36, 26)), p.y - seam)
		return minf(body, lid))
	_line(image, Vector2(12, seam), Vector2(84, seam))
	_line(image, Vector2(30, 24), Vector2(30, 86))
	_line(image, Vector2(66, 24), Vector2(66, 86))
	_paint(image, func(p: Vector2) -> float: return _box(p, Vector2(48, seam + 5.0), Vector2(8, 10), 2.0), false, 1.0)
