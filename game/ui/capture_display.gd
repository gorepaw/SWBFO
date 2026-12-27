# Battlefront II's capture display: what it shows while you stand in a
# command post's capture region (bug report 42). Not a HUD layout element
# (the one-player layout has none; the split-screen layouts' segmented ring,
# player%dcpstatus, is another thing): the game draws it itself, its
# CaptureDisplay class (swbf2decomp, src/Battlefront2/Source/CaptureDisplay.cpp):
#
#   - The command post icon, hud_flag_timer (64 x 64, white on clear), at the
#     right of the screen, its top 30 px over the middle (64 and 30 px of a
#     480-high screen), with a drop shadow. Bug report 54: it stands a HUD
#     margin in from the edge (EDGE_GAP), not flush against it.
#   - Cut across at a height: the part above in one color, the part below in
#     another. A neutral post being captured: the capturer's color fills it
#     from the bottom as the charge grows, neutral above (its top flashing,
#     every half second, in the color of another side in it, while one is).
#     Another side's post being neutralized: its owner's color below, the
#     neutral color growing down from the top as it drains.
#   - Nothing at a post of your own side's, while dead, or once it's over.
#   - Colors: your side Battlefront's friend blue (1, 86, 213), another its
#     red (223, 32, 32), neutral its light grey (192, 192, 192) (Team.cpp).
#     A city battle's four sides take their own colors (CityBattleHud.side_color).
#
# One painter for both queued battles (ui/bf2_hud.gd) and city battles
# (ui/city_battle_hud.gd).
extends RefCounted

const Bf2Art = preload("res://ui/bf2_art.gd")
const TEXTURE := "hud_flag_timer"
const SIZE := 64.0             # px of a 480-high screen
const RAISE := 30.0            # px its top sits over the screen's middle
const REFERENCE_HEIGHT := 480.0
const EDGE_GAP := 24.0 / 600.0 # its gap from the screen's right edge, in screen heights (the HUD's 600-high units; bug report 54)
const FRIEND :=Color8(1, 86, 213)
const ENEMY := Color8(223, 32, 32)
const NEUTRAL := Color8(192, 192, 192)
const FLASH_RATE := 2.0        # halves of a second: the contested flash


# What it shows for the post you stand in: {split (0..1: the cut, from the
# top), top: Color, bottom: Color}, or {} for nothing. `owner` and `holder`
# as the post states have them (-1: none), `charge` 0..1 (the holder's, or
# the owner's hold on it), `own_side` the viewer's (-1: none), `other` a side
# also in it while contested (-1: unknown), `color_of` a side's color to the
# viewer (-1: neutral), `time` seconds (for the flash).
static func state(owner: int, holder: int, charge: float, contested: bool, own_side: int, other: int,
		color_of: Callable, time: float) -> Dictionary:
	if owner >= 0 and owner == own_side:
		return {}
	var neutral: Color = color_of.call(-1)
	var ratio := clampf(charge, 0.0, 1.0)
	if owner >= 0:
		# Being neutralized: the owner's hold drains down from the top.
		return {"split": 1.0 - ratio, "top": neutral, "bottom": color_of.call(owner)}
	var top := neutral
	if contested and other >= 0 and int(floor(time * FLASH_RATE)) % 2 == 0:
		top = color_of.call(other)
	var bias := holder
	if bias < 0:
		ratio = 0.0
	return {"split": 1.0 - ratio, "top": top, "bottom": color_of.call(bias) if bias >= 0 else neutral}


# Draws it on `canvas` (a full-screen control of `screen` size), with `art`'s
# texture. Nothing for an empty state or with no texture.
static func paint(canvas: CanvasItem, art: RefCounted, screen: Vector2, shown: Dictionary) -> void:
	if shown.is_empty() or art == null:
		return
	var texture: Texture2D = art.texture(TEXTURE)
	if texture == null:
		return
	var f := Bf2Art.ui_factor_at(screen.y)  # (the UI Scale)
	var px := screen.y / REFERENCE_HEIGHT * f
	var side := SIZE * px
	var origin := Vector2(screen.x - side - EDGE_GAP * screen.y * f, screen.y * 0.5 - RAISE * px)
	var split := clampf(float(shown.get("split", 1.0)), 0.0, 1.0)
	var tex := texture.get_size()
	var shadow := Vector2(1, 1) * maxf(1.0, px)
	for pass_index in 2:
		var offset := shadow if pass_index == 0 else Vector2.ZERO
		var shade := Color(0, 0, 0, 0.8)
		# The part above the cut, then the part below it.
		if split > 0.0:
			canvas.draw_texture_rect_region(texture, Rect2(origin + offset, Vector2(side, side * split)),
					Rect2(Vector2.ZERO, Vector2(tex.x, tex.y * split)),
					shade if pass_index == 0 else (shown["top"] as Color))
		if split < 1.0:
			canvas.draw_texture_rect_region(texture,
					Rect2(origin + offset + Vector2(0, side * split), Vector2(side, side * (1.0 - split))),
					Rect2(Vector2(0, tex.y * split), Vector2(tex.x, tex.y * (1.0 - split))),
					shade if pass_index == 0 else (shown["bottom"] as Color))
