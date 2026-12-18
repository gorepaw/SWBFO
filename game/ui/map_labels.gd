# Where a map's post names go (bug report 78: on the spawn screen's map,
# posts close together had their names run into one another). Battlefront's
# place for a name is under its post; where that's taken, the name moves
# above it, beside it or off a corner, and failing all of those a step
# further out with a thin line back to its post, and only then is it cut
# short. A name never covers another name or a post (nor the ring round one
# chosen, its own included), stays inside the map,
# and sits nearer its own post than any other (one further out has its line).
# The most crowded posts are placed first (then, a few times over, those left
# worst off); which post is chosen doesn't move anything, so the names stay
# put while the player cycles through them.
extends RefCounted

const RINGS := 3         # 0: against the post; 1, 2: a step and two out, with a line
const CUTS := [1.0, 0.7, 0.5]  # widths a name is cut to (".."), as a last resort
const SLIDES := [0.5, 0.3, 0.7, 0.15, 0.85, 0.0, 1.0]  # a name above or below: how far left of its post
const HALO := 1.85       # the chosen post's ring (spawn_screen.gd's flash), in icon radii


# The names' places: for each anchor (a post's middle, pixels) {text (maybe
# cut short), rect (the text's box: drawn left-aligned from its top left),
# cut (bool), leader (bool: a line from the post's edge, leader_from, to the
# box, leader_to)}. `r` is a post icon's radius, `bounds` the map,
# `width_of` a Callable(String) -> float (the text's pixels), `cut_to` a
# Callable(String, float) -> String (the text cut to fit that many), `line_h`
# a line's height, `u` pixels per unit.
static func layout(anchors: Array, names: Array, r: float, bounds: Rect2, width_of: Callable, cut_to: Callable,
		line_h: float, u: float) -> Array:
	var n := anchors.size()
	var order: Array = range(n)
	var crowd: Array = []
	for i in n:
		var count := 0
		for j in n:
			if i != j and (anchors[i] as Vector2).distance_to(anchors[j]) < 90.0 * u:
				count += 1
		crowd.append(count)
	order.sort_custom(func(a: int, b: int) -> bool: return crowd[a] > crowd[b] or (crowd[a] == crowd[b] and a < b))
	# A name left cut short, overlapping or off with a line gets first pick
	# next time round, a few times; the best of the layouts tried is kept.
	var best := {}
	for attempt in 4:
		var tried := _place(order, anchors, names, r, bounds, width_of, cut_to, line_h, u)
		if best.is_empty() or float(tried["cost"]) < float(best["cost"]):
			best = tried
		var worse: Array = tried["worse"]
		if worse.is_empty():
			break
		var next: Array = worse.duplicate()
		for i: int in order:
			if not next.has(i):
				next.append(i)
		if next == order:
			break
		order = next
	return best["out"]


# One layout, placing the names in `order`: {out (layout's), cost (higher
# worse), worse (the names overlapping, cut short or off with a line, worst
# first)}.
static func _place(order: Array, anchors: Array, names: Array, r: float, bounds: Rect2, width_of: Callable,
		cut_to: Callable, line_h: float, u: float) -> Dictionary:
	var out: Array = []
	out.resize(anchors.size())
	var placed: Array[Rect2] = []
	var lines: Array = []  # the leader lines drawn: [from, to]
	var gap := 2.0 * u  # kept clear round each name
	var cost := 0.0
	var worse: Array = []  # [[how bad, index]]
	for i: int in order:
		var a: Vector2 = anchors[i]
		var name := str(names[i])
		var best := {}
		var best_score := INF
		for cut: float in CUTS:
			var text := name if cut == 1.0 else str(cut_to.call(name, width_of.call(name) * cut))
			var size := Vector2(width_of.call(text), line_h)
			for ring in RINGS:
				for rect: Rect2 in _candidates(a, size, r, ring, line_h, u):
					var score := _score(rect, i, anchors, placed, lines, r, bounds, gap)
					if ring > 0:
						score += _line_score(_leader(a, rect, r, u), i, anchors, placed, lines, r)
					# Against its post, it must be nearer it than any other
					# (else it reads as theirs); further out, its line says whose.
					if ring == 0 and score == 0.0 and not _nearest_is(rect, i, anchors):
						score = 0.5
					# A cut or a line is worse than a little overlap only
					# when there's no clean place.
					if score < best_score:
						best_score = score
						best = {"text": text, "rect": rect, "cut": cut < 1.0, "ring": ring}
					if score == 0.0:
						break
				if best_score == 0.0:
					break
			if best_score == 0.0:
				break
		var rect: Rect2 = best["rect"]
		placed.append(rect)
		var entry := {"text": best["text"], "rect": rect, "cut": best["cut"], "leader": false}
		if int(best["ring"]) > 0 and a.distance_to(_nearest_point(rect, a)) > r + 3.0 * u:
			var line := _leader(a, rect, r, u)
			lines.append(line)
			entry["leader"] = true
			entry["leader_from"] = line[0]
			entry["leader_to"] = line[1]
		out[i] = entry
		var bad := best_score * 1000.0 + (100.0 if best["cut"] else 0.0) + 10.0 * int(best["ring"])
		cost += bad
		if bad > 0.0:
			worse.append([bad, i])
	worse.sort_custom(func(x: Array, y: Array) -> bool: return x[0] > y[0])
	return {"out": out, "cost": cost, "worse": worse.map(func(w: Array) -> int: return w[1])}


# Where a name of `size` may go round a post at `a`, in the order wanted:
# under it (Battlefront's), slid a little to either side under it, as far
# as flush with its edge, the same above it, to its right and left, off its corners;
# `ring` steps further out.
static func _candidates(a: Vector2, size: Vector2, r: float, ring: int, line_h: float, u: float) -> Array[Rect2]:
	var w := size.x
	var h := size.y
	var e := ring * (line_h + 4.0 * u)
	var g := 2.0 * u
	var ring_r := r * HALO  # (clear of its own ring too, when it's chosen)
	var d := ring_r * 0.75 + e * 0.7  # off a corner
	var out: Array[Rect2] = []
	var below := a.y + ring_r + g + e
	var above := a.y - ring_r - g - h - e
	for y in [below, above]:
		# Centered, then slid along: at the ends, from its left edge (one at
		# the map's left) or to its right edge.
		for t: float in SLIDES:
			out.append(Rect2(a.x - r - t * (w - 2.0 * r), y, w, h) if w > 2.0 * r else Rect2(a.x - w * 0.5, y, w, h))
	out.append(Rect2(a.x + ring_r + 3.0 * u + e, a.y - h * 0.5, w, h))
	out.append(Rect2(a.x - ring_r - 3.0 * u - w - e, a.y - h * 0.5, w, h))
	out.append(Rect2(a.x + d, a.y + d, w, h))
	out.append(Rect2(a.x - d - w, a.y + d, w, h))
	out.append(Rect2(a.x + d, a.y - d - h, w, h))
	out.append(Rect2(a.x - d - w, a.y - d - h, w, h))
	return out


# A name's line back to its post at `a`: from the post's edge to the
# nearest point of its box.
static func _leader(a: Vector2, rect: Rect2, r: float, u: float) -> Array:
	var to := _nearest_point(rect, a)
	return [a + (to - a).normalized() * (r + 1.0 * u), to]


# 0 for a clean place; else how much it covers of names placed, their
# lines, posts and the map's edge.
static func _score(rect: Rect2, own: int, anchors: Array, placed: Array[Rect2], lines: Array, r: float,
		bounds: Rect2, gap: float) -> float:
	var score := 0.0
	# (Wider at the ends: two names a few pixels apart on a line read as one.)
	var room := rect.grow_individual(gap * 4.0, gap, gap * 4.0, gap)
	for other: Rect2 in placed:
		var cover := room.intersection(other)
		if cover.has_area():
			score += 1.0 + cover.get_area()
	for line: Array in lines:
		if _crosses(line[0], line[1], room):
			score += 50.0
	for j in anchors.size():
		var a: Vector2 = anchors[j]
		var dist := a.distance_to(_nearest_point(rect, a))
		var clear := r * HALO  # (clear of its ring, its own or another's, were it chosen)
		if dist < clear:
			score += 1.0 + (clear - dist) * r * 2.0
	if not bounds.encloses(rect):
		var inside := bounds.intersection(rect)
		score += 1.0 + rect.get_area() - (inside.get_area() if inside.has_area() else 0.0)
	return score


# 0 for a line clear of the other posts, names and lines; else how much in
# the way it is.
static func _line_score(line: Array, own: int, anchors: Array, placed: Array[Rect2], lines: Array, r: float) -> float:
	var score := 0.0
	for other: Rect2 in placed:
		if _crosses(line[0], line[1], other):
			score += 50.0
	for other: Array in lines:
		if Geometry2D.segment_intersects_segment(line[0], line[1], other[0], other[1]) != null:
			score += 50.0
	for j in anchors.size():
		if j != own:
			var p: Vector2 = anchors[j]
			if p.distance_to(Geometry2D.get_closest_point_to_segment(p, line[0], line[1])) < r:
				score += 50.0
	return score


# Whether the segment from `a` to `b` runs through `rect`.
static func _crosses(a: Vector2, b: Vector2, rect: Rect2) -> bool:
	if rect.has_point(a) or rect.has_point(b):
		return true
	var corners := [rect.position, Vector2(rect.end.x, rect.position.y), rect.end, Vector2(rect.position.x, rect.end.y)]
	for k in 4:
		if Geometry2D.segment_intersects_segment(a, b, corners[k], corners[(k + 1) % 4]) != null:
			return true
	return false


static func _nearest_is(rect: Rect2, own: int, anchors: Array) -> bool:
	var mine := (anchors[own] as Vector2).distance_to(_nearest_point(rect, anchors[own]))
	for j in anchors.size():
		if j != own and (anchors[j] as Vector2).distance_to(_nearest_point(rect, anchors[j])) < mine:
			return false
	return true


static func _nearest_point(rect: Rect2, p: Vector2) -> Vector2:
	return Vector2(clampf(p.x, rect.position.x, rect.end.x), clampf(p.y, rect.position.y, rect.end.y))


# The pairs of names (or a name and a post) still overlapping in a layout,
# for the checks: [[i, j or -1 - post], ...].
static func overlaps(layout_out: Array, anchors: Array, r: float, bounds: Rect2) -> Array:
	var found: Array = []
	for i in layout_out.size():
		var a: Rect2 = layout_out[i]["rect"]
		if not bounds.encloses(a):
			found.append([i, "edge"])
		for j in range(i + 1, layout_out.size()):
			if a.intersects(layout_out[j]["rect"]):
				found.append([i, j])
		for k in anchors.size():
			var p: Vector2 = anchors[k]
			if p.distance_to(_nearest_point(a, p)) < r * HALO * 0.95:  # (its ring, were it chosen)
				found.append([i, "post %d" % k])
	return found
