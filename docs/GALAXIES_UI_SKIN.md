# Galaxies UI skin

**Status: in progress (2026-12-22): the owner took all four recommendations (Decisions, at the end); Tier 1 first.** The owner's request: a UI switch from Battlefront II's look to Galaxies' look, for players who miss Galaxies. It's a skin, not a redesign. Layouts, screens, flow and behaviour stay exactly as they are (BF2-forward). Only the chrome changes: frames, buttons, fonts, colours, cursor, bars, and probably sounds. We'd have to extract much more of Galaxies' UI than we have now. This doc says what that takes and how big the job is.

**Verdict: medium.** The menus and screens alone (Tier 1) take about **2 to 3 weeks of focused work**. Adding the HUD (Tier 2) brings it to **about 4 to 5 weeks**. The UI is already built in a way that makes this practical: almost every screen paints through one art object and one base class. The extraction part is easy because Galaxies' UI files are plain text. The work goes into three things: hard-coded colours, text that no longer fits once the font changes, and the HUD, which reads BF2's own layout file.

## Part 1: how the UI is built today

### One art object, one base screen

- `game/ui/bf2_art.gd` (`Bf2Art`) loads BF2's exported UI (`imported_assets/hud/hud.json` plus about 500 textures). It provides `draw_text` (BF2 bitmap fonts), `draw_frame` (9-slice panels), `draw_button`, `draw_pill`, `draw_scrollbar`, `draw_icon`, `texture(name)` and the mouse cursor.
- `game/ui/bf2_screen.gd` is the base class for **43 screens** (inventory, workbench, quests, datapad, Sabacc, bazaar, trainer, travel, war terminals, pause, options, spawn, scores, and the others). Screens call its helpers rather than `Bf2Art` directly:

| Helper | Calls across `game/ui` + `game/scenes` |
|---|---|
| `text(...)` | 632 |
| `button(...)` | 262 |
| `frame(...)` | 86 (`border_3_pieces` 23, `border_popup` 13, one custom) |
| `scrollbar(...)` | 32 |
| `confirm_popup`, `carousel_row`, `wrapped_text` | 11 |

- Fonts: everything uses five BF2 bitmap fonts (`gamefont_tiny` 495 uses, `_small` 382, `_medium` 87, `_large` 47, `_super_tiny` 6).

So most of a skin swap happens in two files. Changing what `frame`, `button`, `text` and `scrollbar` draw re-skins most of every screen at once.

### What doesn't go through the helpers

- **Colours.** `bf2_screen.gd` has three constants, `TEXT`, `DIM` and `ACCENT`, used **833 times**. Separately there are **526 `Color(...)` literals** in `game/ui`, concentrated in `sabacc_screen` (42), `roulette_screen` (35), `world_map_screen` (34), `hub_ui` (32), `slot_machine_screen` (28), `game_session` (27), `hub_hud` (25) and `workbench_screen` (22). Some carry meaning (victory blue, defeat red, item grade colours, faction colours) and should stay the same in both skins. The rest are BF2 tints and need to follow the skin's palette.
- **Raw drawing.** There are 232 `draw_rect` calls, plus `draw_circle`, `draw_line` and textured rects. These are bar fills, highlights, backdrops and dividers. Worst files: `workbench_screen` and `sabacc_screen` (17 each), `ability_bar` (14), `quest_screen` (13), `hub_hud` (10).
- **Godot Control nodes.** 15 files use real `Label`, `Button`, `LineEdit`, `RichTextLabel` nodes or theme overrides: chat panel, settings, pause menu parts, bazaar/vendor stall search boxes, character load, `battle_ui`, `hub_ui`, `main_menu`. These need a Godot `Theme` built from the skin, not the painter helpers.
- **The HUD.** `game/ui/bf2_hud.gd` (1243 lines) is an interpreter for BF2's own `1playerhud` layout. BF2's layout file decides the bars, reticle, minimap, ammo panels and message list, and the code adds the shield, force and stat panels. Skinning it is a different kind of work from the screens (Part 4).

## Part 2: what Galaxies has

The install we extract from (`E:\swg_te\extracted\Star_Wars_files`, the 2005 Total Experience client) holds Galaxies' complete UI. **This is the pre-NGE, Combat Upgrade-era look**: teal-green "rebel" chrome, HAM bars, the round radar. The NGE UI isn't in this client. Most nostalgic players probably mean this era anyway.

All of it is in plain text. `swgtool extract-list` already pulls these files (we use it for `ui_gambling`, the ability icons and the buff glyphs: `game/ui/swg_ui_files.txt`, 6 textures today).

| What | Files | Notes |
|---|---|---|
| Styles | `ui/ui_styles.inc` (1.4 MB) | 6333 `ImageStyle` (texture + `SourceRect`), 993 `RectangleStyle` (9-slice: `nw n ne w c e sw s se`), 205 `ButtonStyle` (text colour, margin, font and sound per state; a rect style per state), 22 sliders, 9 checkboxes, 12 lists, 3 tab panes, tooltip, radial menu, 34 cursors, **15 palettes** (each defined twice) |
| Fonts | `ui/font/*.inc` (40) + `texture/font/*.dds` (120 pages) | Verdana 9 to 34, Verdana Bold 9 to 34, Lucida Console 10 to 18, Aurebesh 12/18/24. Bitmap glyph tables (`Code`, `Advance`, `AdvancePre`, `SourceRect` on a page), the same kind of font `Bf2Art.draw_text` already draws |
| Chrome textures | `ui_rebel_final` (2226 style references, the main window art), `ui_rebel_new_style`, `ui_rebel_buttons`, `ui_rebel_hud`, `ui_rebel_icons(_add, b)`, `ui_rebel_radial*`, `ui_rebel_chat_bubbles` | |
| HUD textures | `ui_ham` (health/action/mind bars), `ui_radar_2`, `ui_radar_mask`, `ui_radar_cuts`, `ui_space_hud`, `ui_space_radar*`, `ui_target_aim`, `ui_target_lead` | |
| HUD layouts | `ui/ui_ground_hud_*.inc` (toolbar, `mfd_status` = self/target boxes, radar, group, chat window, combat queue, buttonbar) | Read for reference (sizes, which pieces go together), not run |
| Screen layouts | `ui_pda_inventory`, `ui_craft_*`, `ui_planet_map`, `ui_auction`, `ui_skill`, `ui_mission`, about 120 more | Not needed, since layouts stay BF2's. Reference for colours and how pieces combine |
| Cursors | 34 `ui_cursor_*` textures (default, attack, talk, loot, use, pickup, drag, resize, and others) | |
| Other art | `ui_map_*` (planet maps), `ui_res_*` (resource icons), mission type icons, `ui_paperdoll`, planet select images, loading logos | Optional extras for specific screens |
| Sounds | `ButtonStyle` names its sounds (`ui_rollover`, `ui_deselect`, `ui_button_arrow_forward`, and others) | We already extract Galaxies audio (`game/audio/swg_audio_files.txt`) |

The 15 palettes are Galaxies' own colour schemes. Galaxies let players pick a UI colour scheme, so we could offer the same choice for very little extra cost.

## Part 3: Tier 1, the menus and screens (2 to 3 weeks)

Every `Bf2Screen` screen, the Control-node UIs, the cursor and the fonts. The HUD stays BF2's.

| # | Work | Estimate |
|---|---|---|
| 1 | **Extraction.** New `swgtool export-ui-skin <swg> <out>`: parse `ui_styles.inc`, `ui_fonts.inc`, `ui/font/*.inc` and the palettes. Write `imported_assets/ui/swg_skin/skin.json` (in `hud.json`'s shape: fonts, frame/button/scrollbar/slider/checkbox styles, palettes, cursors) plus the PNG cut-outs. Add a step to `tools/assets/rebuild_imported_assets.py`. The format is simple, nested `<Tag Key='value'>` with a `Source` and a `SourceRect` on every image piece. | 2 to 3 days |
| 2 | **Choosing the pieces.** Pick which Galaxies style stands in for each BF2 piece: `border_3_pieces` → main window frame, `border_popup` → dialog frame, button states, scrollbar, slider, radio/check, tooltip. Map the five `gamefont_*` fonts to Verdana / Verdana Bold sizes. This is a judgement pass done by eye, with screenshots. | 2 days |
| 3 | **A skin interface.** `Bf2Art` gets a Galaxies counterpart with the same methods (`draw_frame`, `draw_button`, `draw_text`, `draw_scrollbar`, `draw_icon`, `texture`, cursor). `Bf2Screen` holds whichever one is active. BF2 texture names that screens ask for directly (`slider_bg`, `small_arrow`, `tooltipsborder`, `bf2_radiobutton_on`: about 10) go through a substitution table. | 2 days |
| 4 | **Palette.** `TEXT`, `DIM` and `ACCENT` stop being constants and come from the skin, which updates all 833 uses at once. Then sort the 526 literals: keep the ones with meaning, and send BF2 tints through named palette roles (`panel_back`, `highlight`, `bar_fill`, ...). The bulk is in 8 files. | 3 to 4 days |
| 5 | **Control-node UIs.** Build a Godot `Theme` from the skin (StyleBoxTexture from the 9-slices, the bitmap fonts as `FontFile`s) and apply it to the 15 files. | 2 days |
| 6 | **The switch.** An Interface option, *UI skin: Battlefront II / Galaxies* (plus *Galaxies colour scheme* if we offer the palettes), in `settings.gd` and `options_view.gd`. Switching takes effect immediately: reload the art, redraw every open screen, apply the theme. Option: Galaxies' UI sounds follow the skin (`UiSounds`). | 1 day |
| 7 | **Fit pass.** Verdana's widths and line heights differ from BF2's gamefonts, so labels sized for BF2 overflow or leave gaps. Go through all 43 screens and the Control UIs at 16:9, 4:3 and ultrawide, fixing with `fit_text` and widths. Add both skins to the screen tests (`game/tests/*_screen_test.gd`). | 4 to 5 days |

Total: about 16 to 19 working days.

## Part 4: Tier 2, the HUD (about 2 more weeks)

Design stays BF2-forward, so pieces stay where they are and only their look changes:

- **Health / shield / stamina bars** → Galaxies' HAM bar art (`ui_ham`) and the `mfd_status` box around them. The target box gets the same treatment.
- **Minimap** → Galaxies' round radar (`ui_radar_2` with its mask and cut lines). Blips and objective icons stay as they are, maybe recoloured.
- **Ability bar** → Galaxies' toolbar slots. The icons are already Galaxies' (`ui_new_icons_temp*`).
- **Buff/debuff row, group HUD, chat bubbles** → Galaxies' frames (`ui_rebel_icons` is already used for the glyphs).
- **Reticle, ammo panels, capture display, kill feed** stay BF2's. Galaxies had nothing like them on the ground.

The difficulty is `bf2_hud.gd`. BF2's layout file decides what it draws, so this tier can't simply swap a texture name. It needs a substitution layer: per element, a Galaxies replacement texture with its own rect and 9-slice, which is easy for bitmaps and bars and harder for the 3D frame models around the bars. Alternatively, it could draw a small Galaxies set of the same pieces in the same positions. The first is less code but fiddly to tune. The second gives a cleaner result but needs code to feed both HUDs the same data. Estimate either way: **8 to 10 days**, including `hub_hud`, `group_hud`, `ability_bar` and `city_battle_hud`.

## Part 5: Tier 3, what Tier 2 left and the extras

Added 2026-12-23, after Tier 2 shipped. First, the open world's last Battlefront-looking pieces that Galaxies had a counterpart for:

- **The target readout** (the name and health bar at the top when you aim at someone) → Galaxies' target box: a small status plate behind the name, the health a HAM bar.
- **Chat bubbles** → Galaxies' own (`ui_rebel_chat_bubbles`): white bubbles with dark text and a spout.
- **The ally mark** (an ally ability's target) → Galaxies' current-action brackets and a HAM bar.

Then the extras from Part 2's "Other art", each optional and each its own step: the open world's space HUD (`ui_space_hud`, `ui_space_radar*`), Galaxies' radar blips (`images.blips.*`: dots, rings, waypoint, structure and corpse marks, in place of Battlefront's marker shapes), and Galaxies' planet maps (`ui_map_*`) on the world map screen. (Part 4's radar "cut lines" aren't an extra: Galaxies' ground radar layout never uses `ui_radar_cuts`.) Name tags over heads are 3D holograms in the world, not UI, and stay as they are.

## Out of scope

- Galaxies' screen layouts (its inventory window, draggable/resizable windows, the radial menu, the PDA). That would be a second UI, not a skin, and every new feature would have to be built twice. It contradicts "design stays BF2-forward".
- The NGE look. It isn't in our client, and adding it means another install and another extraction.
- Anything on the server or in the protocol. The switch is client-only and stored in the local settings.

## Risks and ongoing cost

- **Every new screen costs a little more from now on.** Each one has to look right in both skins. This stays cheap only if screens keep using the helpers and palette roles rather than raw `Color(...)` values. A test that renders every screen in both skins enforces that. Expect roughly 10% extra on UI work afterwards.
- **Bitmap fonts at high resolutions.** Galaxies' fonts are fixed pixel sizes (9 to 34). At 1440p and 4K the nearest size gets scaled up and looks soft. BF2's gamefonts already have the same problem, so it isn't new, but Verdana at small sizes shows it more.
- **Game tables (Sabacc, roulette, slots)** paint their own table art with many literals. Recommendation: skin their frames and buttons only and leave the tables as they are.
- **Assets** follow the existing rules: extracted from the owner's install into `game/imported_assets/`, never committed, the same as the BF2 UI and the six Galaxies textures we already use.

## Decisions (the owner, 2026-12-22: "go with your recommendations")

1. **In battles, which HUD?** Recommendation: the skin applies to menus everywhere and to the open-world HUD, while queued BF2 battles keep BF2's HUD regardless. Or should it be the skin everywhere?
2. **Ship Tier 1 alone first?** Recommendation: yes. Menus are most of what people see and remember, and the HUD can follow once the skin interface has settled.
3. **UI sounds follow the skin?** Recommendation: yes. It's cheap, and the click sounds are a big part of how the old UI felt.
4. **Offer Galaxies' colour schemes** (its 15 palettes) as a second option? Recommendation: offer the 3 or 4 that look good, not all 15.

## Progress

- **Export (done):** `swgtool export-ui-skin <swg> <out>` (`tools/swg/ui_skin.cpp`) writes `imported_assets/ui/swg_skin/skin.json` (7604 styles, 15 palettes, 22 fonts) and 114 textures; the asset rebuild's step "swg ui skin". Fonts are Verdana and Verdana Bold 12 to 24, Lucida Console 12 and 14 and Aurebesh: the client's other sizes were emptied by a patch.
- **Skin interface, Settings and sounds (done):** `game/ui/swg_skin.gd` (SwgSkin) draws Galaxies' rectangle styles, fonts, check boxes, sliders and pointer, and turns Battlefront's text, dim and accent colours into the scheme's. `Bf2Art.ui_skin` is the skin in use; `Bf2Art.ui_view()` is a skinnable view of the HUD's art (sharing its textures and fonts) that every screen gets, while the HUD keeps the art itself, always Battlefront's. Settings > General > Interface has *UI Skin* (Battlefront II / Galaxies) and *Colours* (Galaxies, Destroyer, Rebel, Hutt: four of the 15 palettes, picked by eye), saved under `[interface]`, applied at once (every screen in the `ui_skinned` group redraws). With Galaxies on, the menus' hover, click, open, close and error sounds are Galaxies' (`UiSounds.GALAXIES_CUES`). Frames: `border_3_pieces` is a dark `whitebox_palW` under a `whiteOutline_palW` outline, `border_popup` adds `fullFrameGlow`; buttons are `buttons.hud` (hover, selected and disabled each their own); header buttons `newInFrame3`; scroll bars `vHud4`.
- **Text:** each Battlefront font maps to Verdana (tiny, small) or Verdana Bold (medium, large), drawn at 0.84 to 0.92 of Battlefront's line in the same line box, from the tallest bitmap size no taller (never drawn smaller than its own size: Verdana's one-pixel l, i and ' vanished), on whole pixels. Widths come out within 0.8 to 1.15 of Battlefront's, and text is never wider than in Battlefront's font: Verdana runs wider by up to 5% on half the game's strings at 720p (9% on 99 in 100, 14 to 15% on short codes like DS-10-9), so a string that would is narrowed to Battlefront's width (`SwgSkin.squeeze`, never past 0.85), and every layout built for Battlefront's text holds, whatever it shows (`game/tests/ui_skin_test.gd`). `game/tests/skin_text_fit_test.gd` paints every screen and page in both looks at 1280x720 and 1024x768 and fails where the skin's text runs past a button's caps, out of its frame, or into other text where Battlefront's didn't (`Bf2Art.text_trace` records what's painted). Labels and entry fields (search boxes, the bug report) take Galaxies' font unnarrowed: their text scrolls or wraps.
- **Preview:** `godot --path game --script res://tools/preview_ui.gd -- <prefix> --skin galaxies[:<scheme>]`.
- **Screens' own fills:** what screens draw themselves (panel backdrops, rows, hover and selection, bars, separators, the gambling tables) passes through `Bf2Screen.ui(color)`, as text does through the art: Battlefront's text, dim and accent colours become the scheme's, and its steel blues (hue 195 to 235 degrees, saturation 0.05 to 0.6) take the scheme's window hue (its `back5`), keeping their brightness, saturation and alpha. Greys and blacks, vivid colours (team blues), status reds, greens and golds, and colours a screen works out (item, dye and map marker colours) stay as they are. Galaxies tinted its own gambling windows by palette too.
- **Tier 2, the open-world HUD** (`battle_ui` hands `Bf2Hud.skin` the skin outside battles only; queued battles keep Battlefront's HUD):
  - **The bars** sit in Galaxies' status box (`ui_ground_hud_mfd_status`): its plate (`window.mfd.mfd_back`, notch and all) with the corner ornament, behind the bars in Battlefront's places. Each bar is Galaxies' rounded HAM body (`ham_new.bar`) dark, then again in the bar's colour as far as it's full, with the status bars' glossy strip over it. Health takes the scheme's `health`, stamina its `stamina` (Galaxies' Action), the Deflector Shield its `mind` (in Mind's place) and the Force a violet (the Jedi box's fourth bar). `ham_new.bar`'s left end is its right end mirrored (a right-to-left source rect); the skin flips such pieces into a texture of their own, which the menus' styles get too.
  - **The radar** wears Galaxies' compass ring (`ui_ground_hud_radar`: `ui_radar_2`, cut 31,37 to 206,212) in the scheme's `radar` colour, lightened, in place of Battlefront's backdrop: its inner edge (72 of the cut's 87.5-pixel half-width) just over the map's disc, turned with the map so its north mark points north (Battlefront's north pointer, in the same place, is left off). Only HUD layouts use `ui_radar_2`, not a style, so the export takes it by name (`swgtool export-ui-skin` 2 in the recipe's versions). The map, its blocks, blips and markers stay as they are.
  - **The ability bar's slots** are Galaxies' toolbar slots (`ui_ground_hud_toolbar`: `Icon.neutral`'s background and rim) in place of the dark square and popup frame; an ally ability's target in reach gets Galaxies' current-action brackets (`UIv2.toolbar.action.rs_current`) in its green, and a cooldown's shade sits inside the rounded rim. Icons, keys and the companion and channel frames are as before (the frames were already the skin's).
  - **Buffs and debuffs** are pills with the toolbar slot's background and rounded rim in their green or red (`SwgSkin.draw_effect_pill`: the styles' own palette colour set aside, `draw_style`'s `own_color`).
  - **The group** (`group_hud`): each member on a small status plate (Galaxies' group window is small status boxes: `mfd_back` without the ornament), their health a HAM bar in the scheme's health colour.
  - The status panel, quest tracker, prompts, companion and channel frames, city battle panel and chat already took the skin's frames, text and fills (Tier 1: they're screens on the skinned art).
- **Tier 3, the leftovers:**
  - **The target readout** sits on Galaxies' target box: a status plate (`mfd_back` without the ornament) behind the target's name and its bar, drawn behind everything (`Bf2Hud._add_target_box`), and its health a HAM bar in the scheme's health colour where Battlefront's bar back was, as tall as Battlefront's fill. Battlefront's fill isn't drawn.
  - **Chat bubbles** are Galaxies' (`SwgSkin.draw_chat_bubble`): what's said is its plain rounded bubble (`chatbubbles.rect.default`), a yell its spiky scream (`chatbubbles.rect.scream`; its "shout" is a cog), each with its spout down to the speaker from just over the bubble's rim, the text dark on their white (a yell's a dark orange). The room round the text is each bubble's own margin.
  - **The ally mark** (`AbilityBar._paint_ally_mark`): Galaxies' current-action brackets in its green, the ally's health a HAM bar.
- **Tier 3, the extras:**
  - **Radar blips** are Galaxies' (`ui_ground_hud_radar`'s own `images.blips`, cut from `ui_rebel_final`; `SwgSkin.radar_blip`), in the markers' colours on a dark copy: people its dot, quest givers its ring, places (terminals, shops, services, workbenches, battle terminals) its structure square, a waypoint its triangle, a friend its group brackets. They're drawn at 0.6 of Galaxies' size: a town's radar here has a hundred places, and at Galaxies' size they crowded it. Command posts and markers with icons of their own (the tracked quest's, droids') stay Battlefront's, and so does your own arrow.
  - **The world map's whole planet** is Galaxies' planetary map of it (`ui_map_<planet>`, its planetary map screen's picture, 1024 pixels; `SwgSkin.planet_map`, by the planet at the end of the map's title) for the ten ground planets, 16384 m across round the planet's middle. Checked against our terrain: their edges line up unturned, unscaled and centred on Tatooine, Endor, Corellia and Talus. The 3 and 6 km views keep our terrain's preview: zoomed in on Galaxies' map, its compression shows. `swgtool export-ui-skin` exports the ten by name (3 in the recipe's versions, so players' launchers export the skin again).
  - **The space HUD:** nothing to do. A ship flown in the open world already has the skinned status box (its hull as health, its Shield part's shield), radar ring and blips; its reticle and lock-on stay Battlefront's by design. Galaxies' space HUD (`ui_space_hud`, its front-and-back radar) is for space, and here space is queued battles, which keep Battlefront's HUD (decision 1). Its radar would also work differently, which is more than a skin.
- **Still Battlefront's in the Galaxies skin, by design:** the reticle, ammo panels, capture display and kill feed stay Battlefront's (Galaxies had nothing like them).
