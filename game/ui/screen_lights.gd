# The three screen lights in the HUD's status panel (request 295, the owner,
# 2026-12-25): Inventory (green), Datapad (blue) and Professions (red), each
# BF2's loading-screen light. Two parts:
#
#   - What each light shows: a small registry of reasons per screen, each in
#     one of four modes (the owner's approved rules, hub_ui.gd's triggers):
#       blink(screen, id, n)            n quick blinks, then off
#       blink(screen, id, n, true)      n quick blinks, then lit until the screen is opened
#       slow(screen, id)                a slow blink until the screen is opened (or cleared)
#       lit_until_opened(screen, id)    lit until the screen is opened
#       set_while(screen, id, on)       lit while a condition holds
#     state(screen, now) is the strongest: a running quick blink, then a slow
#     blink, then lit, then idle. A blink's off phase shows what's under it
#     (lit if a reason holds it lit, else idle). opened(screen) clears the
#     until-opened reasons (and any quick blink still running).
#   - The jewels: BF2's red light (loadscreens/textures/loading.png, as the
#     loading screen draws it), and green and blue copies made by swapping its
#     colour channels, so the metal bezel stays grey; the blue one brighter,
#     so a lit P reads as bright as the others. Made once and kept.
extends RefCounted

const SCREENS := ["inventory", "datapad", "professions"]
const LIGHT_PATH := "res://imported_assets/loadscreens/textures/loading.png"
const BLINK_ON := 0.28     # s a quick blink is bright
const BLINK_PERIOD := 0.56 # s one quick blink takes, bright then off
const SLOW_PERIOD := 1.6   # s one slow blink takes, half of it bright
const BLUE_LIFT := 1.3     # the blue jewel's brightening (by eye: a lit P as bright as I and K)

enum Mode { BLINKS, SLOW, LIT_UNTIL_OPENED, LIT_WHILE }

# screen -> {reason id -> {mode, times, then_lit, started}}
var _reasons := {}

static var _jewels := {}  # colour -> Texture2D (null if the export isn't there)


func _init() -> void:
	for s: String in SCREENS:
		_reasons[s] = {}


func blink(screen: String, id: String, times: int, then_lit := false, now := -1.0) -> void:
	_add(screen, id, {"mode": Mode.BLINKS, "times": maxi(1, times), "then_lit": then_lit, "started": _now(now)})


func slow(screen: String, id: String, now := -1.0) -> void:
	var had: Dictionary = (_reasons.get(screen, {}) as Dictionary).get(id, {})
	if int(had.get("mode", -1)) == Mode.SLOW:
		return  # (already blinking: its phase kept)
	_add(screen, id, {"mode": Mode.SLOW, "started": _now(now)})


func lit_until_opened(screen: String, id: String) -> void:
	_add(screen, id, {"mode": Mode.LIT_UNTIL_OPENED})


func set_while(screen: String, id: String, on: bool) -> void:
	if on:
		_add(screen, id, {"mode": Mode.LIT_WHILE})
	else:
		clear(screen, id)


func clear(screen: String, id: String) -> void:
	if _reasons.has(screen):
		(_reasons[screen] as Dictionary).erase(id)


func has(screen: String, id: String) -> bool:
	return (_reasons.get(screen, {}) as Dictionary).has(id)


# The screen was opened: what waited for that is done.
func opened(screen: String) -> void:
	if not _reasons.has(screen):
		return
	var kept := {}
	var list: Dictionary = _reasons[screen]
	for id: String in list:
		if int(list[id]["mode"]) == Mode.LIT_WHILE:
			kept[id] = list[id]
	_reasons[screen] = kept


func clear_all() -> void:
	for s: String in SCREENS:
		_reasons[s] = {}


# "idle", "lit" or "bright" (a blink's bright phase).
func state(screen: String, now := -1.0) -> String:
	var t := _now(now)
	var list: Dictionary = _reasons.get(screen, {})
	var burst := false
	var burst_on := false
	var slow_on := -1  # -1: no slow blink; else 1 bright, 0 its off phase
	var lit := false
	for id: String in list.keys():
		var r: Dictionary = list[id]
		match int(r["mode"]):
			Mode.BLINKS:
				var age := t - float(r["started"])
				if age < int(r["times"]) * BLINK_PERIOD:
					burst = true
					burst_on = burst_on or fmod(maxf(age, 0.0), BLINK_PERIOD) < BLINK_ON
				elif bool(r["then_lit"]):
					list[id] = {"mode": Mode.LIT_UNTIL_OPENED}
					lit = true
				else:
					list.erase(id)
			Mode.SLOW:
				var on := fmod(maxf(t - float(r["started"]), 0.0), SLOW_PERIOD) < SLOW_PERIOD * 0.5
				slow_on = maxi(slow_on, 1 if on else 0)
			Mode.LIT_UNTIL_OPENED, Mode.LIT_WHILE:
				lit = true
	if burst:
		return "bright" if burst_on else ("lit" if lit else "idle")
	if slow_on >= 0:
		return "bright" if slow_on == 1 else ("lit" if lit else "idle")
	return "lit" if lit else "idle"


# Every light's state: {screen: state}.
func states(now := -1.0) -> Dictionary:
	var out := {}
	for s: String in SCREENS:
		out[s] = state(s, now)
	return out


# Whether any light is blinking (it needs redrawing while so).
func blinking(now := -1.0) -> bool:
	var t := _now(now)
	for s: String in SCREENS:
		for r: Dictionary in (_reasons[s] as Dictionary).values():
			var mode := int(r["mode"])
			if mode == Mode.SLOW or (mode == Mode.BLINKS and t - float(r["started"]) < int(r["times"]) * BLINK_PERIOD):
				return true
	return false


func _add(screen: String, id: String, reason: Dictionary) -> void:
	if _reasons.has(screen):
		_reasons[screen][id] = reason


static func _now(now: float) -> float:
	return now if now >= 0.0 else Time.get_ticks_msec() / 1000.0


# A light's jewel: "red" (BF2's own), "green" or "blue"; null without the export.
static func jewel(colour: String) -> Texture2D:
	if _jewels.has(colour):
		return _jewels[colour]
	var path := ProjectSettings.globalize_path(LIGHT_PATH)
	var image := Image.load_from_file(path) if FileAccess.file_exists(LIGHT_PATH) else null
	if image != null and colour != "red":
		image = recolored(image, colour)
	_jewels[colour] = ImageTexture.create_from_image(image) if image != null else null
	return _jewels[colour]


# The red light as green (red and green swapped) or blue (red and blue
# swapped, the jewel lifted by BLUE_LIFT): the grey bezel, whose channels are
# about equal, stays grey.
static func recolored(source: Image, colour: String) -> Image:
	var image := source.duplicate() as Image
	if image.is_compressed():
		image.decompress()
	image.convert(Image.FORMAT_RGBA8)
	for y in image.get_height():
		for x in image.get_width():
			var c := image.get_pixel(x, y)
			if colour == "green":
				image.set_pixel(x, y, Color(c.g, c.r, c.b, c.a))
			else:
				var b := Color(c.b, c.g, c.r, c.a)
				# How much of it is the jewel (blue well over the others), lifted that much.
				var jewel_share := clampf((b.b - maxf(b.r, b.g)) * 4.0, 0.0, 1.0)
				var lift := lerpf(1.0, BLUE_LIFT, jewel_share)
				image.set_pixel(x, y, Color(minf(b.r * lift, 1.0), minf(b.g * lift, 1.0), minf(b.b * lift, 1.0), b.a))
	return image
