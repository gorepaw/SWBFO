# The pixels an arcade game draws: W x H of them, each lit or dark and
# nothing between (one byte each, 255 or 0). The cabinet's picture tube
# (arcade_crt.gdshader) gives them their colour, glow and scan lines, so a
# game can't ask for a second colour or a shade.
#
# Everything is drawn with Image's native fills, not pixel by pixel in
# script. What seldom changes (a score, a wall of bricks) is best drawn once
# to a field of its own and copied in with copy_from().
extends RefCounted

const W := 160
const H := 120
const GLYPH_H := 5

# The lettering: 5 rows, as wide as the letter needs.
const GLYPHS := {
	"A": ["###", "#.#", "###", "#.#", "#.#"], "B": ["##.", "#.#", "##.", "#.#", "##."],
	"C": ["###", "#..", "#..", "#..", "###"], "D": ["##.", "#.#", "#.#", "#.#", "##."],
	"E": ["###", "#..", "##.", "#..", "###"], "F": ["###", "#..", "##.", "#..", "#.."],
	"G": ["###", "#..", "#.#", "#.#", "###"], "H": ["#.#", "#.#", "###", "#.#", "#.#"],
	"I": ["#", "#", "#", "#", "#"], "J": ["..#", "..#", "..#", "#.#", "###"],
	"K": ["#.#", "#.#", "##.", "#.#", "#.#"], "L": ["#..", "#..", "#..", "#..", "###"],
	"M": ["#...#", "##.##", "#.#.#", "#...#", "#...#"], "N": ["#..#", "##.#", "#.##", "#..#", "#..#"],
	"O": ["###", "#.#", "#.#", "#.#", "###"], "P": ["###", "#.#", "###", "#..", "#.."],
	"Q": ["####", "#..#", "#..#", "#.##", "####"], "R": ["##.", "#.#", "##.", "#.#", "#.#"],
	"S": ["###", "#..", "###", "..#", "###"], "T": ["###", ".#.", ".#.", ".#.", ".#."],
	"U": ["#.#", "#.#", "#.#", "#.#", "###"], "V": ["#.#", "#.#", "#.#", "#.#", ".#."],
	"W": ["#...#", "#...#", "#.#.#", "##.##", "#...#"], "X": ["#.#", "#.#", ".#.", "#.#", "#.#"],
	"Y": ["#.#", "#.#", ".#.", ".#.", ".#."], "Z": ["###", "..#", ".#.", "#..", "###"],
	"0": ["###", "#.#", "#.#", "#.#", "###"], "1": [".#.", "##.", ".#.", ".#.", "###"],
	"2": ["###", "..#", "###", "#..", "###"], "3": ["###", "..#", "###", "..#", "###"],
	"4": ["#.#", "#.#", "###", "..#", "..#"], "5": ["###", "#..", "###", "..#", "###"],
	"6": ["###", "#..", "###", "#.#", "###"], "7": ["###", "..#", "..#", "..#", "..#"],
	"8": ["###", "#.#", "###", "#.#", "###"], "9": ["###", "#.#", "###", "..#", "###"],
	"+": ["...", ".#.", "###", ".#.", "..."], "-": ["...", "...", "###", "...", "..."],
	"!": ["#", "#", "#", ".", "#"], ".": [".", ".", ".", ".", "#"], ":": [".", "#", ".", "#", "."],
	"'": ["#", "#", ".", ".", "."], " ": ["..", "..", "..", "..", ".."],
}

var image := Image.create_empty(W, H, false, Image.FORMAT_L8)


func clear() -> void:
	image.fill(Color.BLACK)


func copy_from(other: RefCounted) -> void:
	image.blit_rect(other.image, Rect2i(0, 0, W, H), Vector2i.ZERO)


# A filled box of pixels, lit or dark; what's off the field is cut.
func box(x: int, y: int, w: int, h: int, lit := true) -> void:
	var r := Rect2i(x, y, w, h).intersection(Rect2i(0, 0, W, H))
	if r.has_area():
		image.fill_rect(r, Color.WHITE if lit else Color.BLACK)


func outline(x: int, y: int, w: int, h: int) -> void:
	box(x, y, w, 1)
	box(x, y + h - 1, w, 1)
	box(x, y, 1, h)
	box(x + w - 1, y, 1, h)


# Rows of "#" (drawn) and anything else (left alone), each `scale` pixels.
func art(rows: Array, x: int, y: int, scale := 1, lit := true) -> void:
	for j in rows.size():
		var row: String = rows[j]
		var i := row.find("#")
		while i >= 0:
			var end := i
			while end < row.length() and row[end] == "#":
				end += 1
			box(x + i * scale, y + j * scale, (end - i) * scale, scale, lit)
			i = row.find("#", end)


# As much of `value` as fits in `width`.
static func fitted(value: String, width: int) -> String:
	while text_width(value) > width:
		value = value.left(value.length() - 1)
	return value


static func text_width(value: String, scale := 1) -> int:
	var w := 0
	for c in value.to_upper():
		w += (str(GLYPHS.get(c, GLYPHS[" "])[0]).length() + 1) * scale
	return maxi(0, w - scale)


# `align` -1: from x rightward; 0: centred on x; 1: ending at x.
func text(value: String, x: int, y: int, scale := 1, align := -1, lit := true) -> void:
	var at := x
	if align >= 0:
		var w := text_width(value, scale)
		at = x - w if align > 0 else x - w / 2
	for c in value.to_upper():
		var glyph: Array = GLYPHS.get(c, GLYPHS[" "])
		art(glyph, at, y, scale, lit)
		at += (str(glyph[0]).length() + 1) * scale


# Text on a dark patch of its own, so it reads over whatever is behind it.
func label(value: String, x: int, y: int, scale := 1) -> void:
	var w := text_width(value, scale)
	box(x - w / 2 - 3, y - 3, w + 6, GLYPH_H * scale + 6, false)
	text(value, x, y, scale, 0)
