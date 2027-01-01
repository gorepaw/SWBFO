# What every arcade game is, to the cabinet that runs it (ui/arcade_screen.gd).
# To add a game: extend this, draw only through ArcadeField, and list it in
# arcade_screen.gd's GAMES. A "gambling" service named "Arcade: <the game>"
# opens it.
#
# The rules all arcade games keep:
# - one field of ArcadeField.W x H pixels, each lit or dark;
# - one phosphor colour, the game's own, picked to suit it;
# - simple tones for sound (arcade_sounds.gd);
# - a fixed step (STEP), so a game plays the same at any frame rate.
extends RefCounted

const ArcadeField = preload("res://ui/arcade/arcade_field.gd")
const STEP := 1.0 / 120.0

var rng := RandomNumberGenerator.new()
var cues: Array[StringName] = []  # the sounds asked for since the cabinet last played them
var jolt := 0.0                   # a knock to the picture (0..1); the cabinet takes it and sets 0
var score := 0
var paused := false


func title() -> String:
	return ""


# The colour its lit pixels glow.
func phosphor() -> Color:
	return Color.WHITE


# The cabinet's side panel: [key, what it does] rows.
func controls() -> Array:
	return []


# A game is being played (not the title, and not over).
func playing() -> bool:
	return false


# Space, or a click on the picture: start, launch, whatever comes next.
func press() -> void:
	pass


# One STEP. `move`: -1..1 from the keys. `pointer`: where the mouse has moved
# to across the field in pixels, or negative if it hasn't moved.
func step(_move: float, _pointer: float) -> void:
	pass


func paint(_field: ArcadeField) -> void:
	pass
