# Controller Support

**Status: proposal (2026-12-21), from bug report 201. Part 0 is built: the keymapper takes gamepad and joystick inputs, a stick moves you at analog speed, and the right stick turns the view. The rest is a roadmap for the owner to review. The [decisions](#decisions-for-the-owner) at the end are open.**

The goal is a game that plays fully on a gamepad, with no mouse or keyboard needed from the main menu to logging out, and that switches between controller and mouse the moment you touch either. Joysticks and HOTAS setups should work for flying and space as an option. Nothing here changes how the game plays on mouse and keyboard. Aim feel there stays locked, as decided on 2026-12-17.

---

## Part 0: done

| What | How | Where |
|---|---|---|
| A controller binding beside each keyboard one | The Keybinds page lists one action to a row: its Keyboard / Mouse binding, then its Controller / Joystick binding. Click either one and press a key, a mouse button, a controller button, or push a stick or trigger. The input goes to its own column. Esc cancels. Backspace clears the binding you clicked. | `game/ui/options_view.gd` |
| Readable names | Gamepads: "A / Cross", "Right Bumper / R1", "Left Stick Up", "Right Trigger", "D-Pad Down". A joystick or HOTAS that Godot has no gamepad layout for is named by number, counted from 1 as Windows' Game Controllers panel counts: "Joystick Button 5", "Axis 3+". Nothing bound: "Unbound". | `Settings.pad_name` |
| Saved with the rest | `[controls_pad]` in `user://settings.cfg`, as `pad:b0`, `pad:a5+`, `joy:b4`, `joy:a2-`, or `""`. An older file with no such section keeps its keys and gets the default controller layout. A value that doesn't parse is ignored. | `game/ui/settings.gd` |
| Sensible capture | A stick or trigger binds only when pushed past 0.6, and 0.6 from where it sat when you clicked. A throttle resting at one end doesn't bind itself. Releasing a button and small pushes are ignored. | `Settings.pad_binding_from` |
| Deadzone | Every action has a 0.25 deadzone. Past it, the action's strength runs from 0 to 1. | `Settings.PAD_DEADZONE` |
| Analog movement | Movement already read action strengths, and the core already carries forward/right as -127..127. A half-pushed stick walks at half speed, on foot and in ground vehicles. | `game_session.gd` `_controls`, `core/src/movement.cpp` |
| Stick look | New actions Look Up / Down / Left / Right, with no key by default and the right stick on a controller. They turn at a rate (3 rad/s at full push, squared for fine aim near the centre) scaled by Sensitivity, Invert Mouse and the zoom, as the mouse is. Flyers steer by it too, since they steer by the view. | `game_session.gd` `_stick_look` |
| Into play from a controller | Pressing a controller button with the pointer free and no screen open captures the pointer, as a click does. | `game_session.gd` `_input` |
| A default layout | See [On foot](#on-foot) below. | `Settings.PAD_DEFAULTS` |
| Test | Binding a button, a trigger and a moved axis on the page; cancel and clear; an input through the window reaching the screen; analog strength and deadzone; save, load, an older file. | `game/tests/controller_bindings_test.gd` |

All bindings match their input on any controller attached (device -1).

---

## Survey: what assumes a mouse or keyboard

Sizes: **S** is a day or two, **M** is up to a week, **L** is more.

### Aim and camera

- Mouse look is `InputEventMouseMotion.relative` times `MOUSE_SENSITIVITY` (0.003) times Sensitivity, divided by the zoom (`game_session.gd` `_input`). Stick look now runs beside it (Part 0). What's missing: its own sensitivity and invert settings, a radial deadzone (today each stick direction is its own action with its own deadzone, so the deadzone is square), a response curve choice, and turn acceleration for big turns. **S**
- Aim assist exists only in space: a starfighter's lasers lead the ship they're near (`core/src/aim_assist.cpp`, `Client::aim_assist`, `is_space()` only). On the ground, shooting a moving target with a stick needs help: slowdown over a target ("friction") and a little pull. It must only act on stick input, so mouse aim stays as it is. This needs a server-side check, since the server judges hits. **M**
- Scopes and zoom: Zoom is a press that steps through the weapon's zoom levels (`_zoom_step`). That works on a trigger as it is. Holding the trigger to zoom and releasing it to unzoom is the controller habit. That would be an option, "Hold to Zoom". **S**
- Aim Assist and Auto Target are toggles on the Settings page, and both are space-only today.

### Movement

- Analog speed: done (Part 0).
- Sprint is a held key or a toggle (Toggle Sprint, bug report 98). On a stick click, toggle is the usual default, with sprint ending when the stick comes back. Toggle Sprint already does this. **S** (a default only)
- Crouch / Roll and Jump are fine on buttons.

### Vehicles, flying, space

- Ground vehicles: forward/right are analog in the core (`simulate_vehicle`). Steering is by the view, so stick look steers. Works now.
- Flyers: steer toward the view (`_aim` returns yaw/pitch for a pilot). Stick look works, but steering at a turn rate feels different from steering at a point. The rate may want its own sensitivity per vehicle kind. **S**
- Throttle is three-state in the core (`simulate_flyer`): forward over 0.1 goes to top speed, under -0.1 to minimum, otherwise it holds speed. A HOTAS throttle lever, or a trigger used as a throttle, wants a proportional target speed. That's a core change, as an "absolute axis" binding type and a throttle input in `MoveInput`. **M**
- There's no roll input. Bank is visual, from the turn and from strafe. HOTAS twist or a stick's X as roll would be new flight model work. Leave it out unless the owner wants it. **L**
- Lock Target is a tap or a hold (Battlefront's), so it's fine on a button.
- The ship picker (summon pads) uses A/D, arrow keys, Enter, Space and clicks (`ship_picker.gd`). It needs the menu layer. **S**
- Placement and decorating use literal keys (R, T, Y, G, F, X), the wheel and right-click (`_placement_input`, `_decorate_input`). They need actions and controller defaults. **S**

### UI screens

The main finding: **all 40 screens are custom-drawn.** Every screen extends `Bf2Screen` (`game/ui/bf2_screen.gd`). It paints itself and registers clickable regions (`region(rect, id)`) each frame. There isn't a single Godot `Button` or container in the game's UI. Godot's focus system (`focus_neighbor`, `ui_up`/`ui_accept`) has nothing to work with.

That's also the way in. Every screen already lists its clickable regions, with ids and rectangles, every frame. A **region focus layer** in `Bf2Screen` can move a highlight between those regions by position with the D-pad or left stick, press the focused one with A (the same `_on_click(id, centre)` a click calls), and send B as Escape. That covers most buttons, lists and tabs on every screen in one place. What it can't cover is per screen:

| Screen(s) | Mouse-only today | Size |
|---|---|---|
| Inventory and loadouts (`inventory_screen.gd`) | Drag to equip, double-click, right-click, wheel scroll, hover tooltips, the search box | M |
| Workbench, crafting, salvage (`workbench_screen.gd`) | Wheel, hover tooltips, sliders, the Salvage question | M |
| Vendors, quartermaster, bank, bazaar, vendor stall, loot, containers | Hover tooltips, wheel lists, quantity and price fields (text) | M (shared) |
| Quest log, professions, trainer, datapad, travel, war terminal, info terminal, structure, reward choice | Wheel lists, clicks | S each, mostly covered by the layer |
| World map (`world_map_screen.gd`) | Drag to pan, wheel to zoom, right-click for a waypoint, hover | M |
| Character creator (`character_creator_screen.gd`) | Sliders dragged, the turntable dragged, the name field | M |
| Spawn screen, score screen, loading, welcome, confirm, keypad | Clicks, A/D and number keys on the spawn screen (`game_session.gd`), keypad digits | S |
| Sabacc, slot machine, roulette | Clicks, Space to play, Enter to chat | S each |
| Arcade (`arcade_screen.gd`) | Mouse, A/D or the arrows to move (read each frame, not through actions), Space to pay for a play, launch and pause | S |
| Main menu, load character | Login and server fields (text), clicks | S plus text entry |
| Pause menu, Settings, Keybinds | Clicks, sliders dragged, wheel; bug report and report-player text boxes | S |
| Chat (`chat_panel.gd`) | Enter to open, typing | see text entry |

Other things the layer has to handle:
- **Hover:** 25 files react to the pointer hovering, and ten screens show item tooltips on hover (`item_tooltip.gd`). With focus, the tooltip follows the focused region instead. **S** in the layer, plus a check per screen.
- **Scroll lists:** 24 files scroll on the wheel, and lists use `scrollbar()`. The right stick or triggers should scroll, and focus moving past the last visible row should scroll the list. **M**, mostly in the layer.
- **Drag and drop:** inventory equip, world map pan, character creator sliders and turntable, the settings sliders, and scroll bar thumbs. On a controller, sliders take Left/Right while focused, and dragging an item becomes "A to pick up, move, A to drop". **M**
- **Escape:** 15 files check `KEY_ESCAPE` themselves. B and Start need to reach the same code, through one "ui_back" path. **S**
- **Literal keys:** besides Escape, about 25 places check physical keys directly instead of actions. Examples: Enter to chat, 1-4 at a war terminal, F/G at a recruiter, F12 stats, the spawn screen's keys, keypad digits, Space at the gambling tables. These won't answer a controller until they go through actions. **S**

### Radial and quick menus

There are none today. Every panel has its own key: I inventory, L quests, M map, K professions, P datapad, G scanner, H mount, T and Y companion, N beacon, J cancel. A controller has no spare buttons for twelve panel keys. A **quick menu** (a radial on a held button) is the usual answer. **M**

### Hotbar and ability buttons

The specialist bar has ten slots on 1..0 (`ability_bar.gd`, `specialist_ui.gd`), aimed with the crosshair. A profession adds at most two buttons (Force three), but the bar holds ten. Options: a chord (hold LB, then a face button, for abilities 1-4; hold RB for 5-8), or a radial on a held button, or the D-pad. Part 0 leaves abilities unbound on the controller. **M**

### Text entry

Ten screens have text boxes (`LineEdit` and `TextEdit`): chat, login, server address, character name, inventory search and loadout names, bazaar, vendor stall prices, quartermaster, structure names, the bug report and report-player forms. On Windows, Godot has no system on-screen keyboard (`DisplayServer.virtual_keyboard_show` does nothing there). Steam's keyboard needs Steamworks, and the game isn't on Steam. So we need our own on-screen keyboard, a `Bf2Screen` that edits the focused text box. Chat also wants quick phrases. **M**

### HUD prompts and glyphs

Prompts name keys through `Settings.binding_name(bindings[action])`: 8 places in `game_session.gd`, `hub_ui.gd` `_key_name`, `group_hud.gd`, and the ability bar's slot labels. About 90 strings also say "Press", "Click", "Right-click", "drag", "wheel", "Esc" or "Enter" in so many words (17 in `hub_ui.gd`, 12 in `game_session.gd`, 9 in `structure_screen.gd`, 8 in `roulette_screen.gd`...). The work: one `Settings.prompt(action)` that returns the key's name or a controller glyph, depending on the last device used; glyph art; and rewording the strings that name mouse actions. **M**

### Focus navigation

Covered under UI screens. Godot's focus system can't be used, because nothing is a focusable Control except the text boxes. The region focus layer replaces it. **L** in total: the layer itself is **M**, plus a pass over every screen.

### Vibration

None today. Godot has `Input.start_joy_vibration(device, weak, strong, seconds)` on Windows (XInput) and through SDL. Useful moments: firing (light), taking hits, explosions near you, a vehicle hit, a lightsaber clash, a Sabacc win. It needs an on/off option and a strength setting. **S**

### Several controllers, Steam Input, hot-switching

- **Several controllers:** bindings answer any controller (device -1), so a second pad also drives the one player. That's fine for a one-player client.
- **HOTAS:** a stick and a throttle are separate devices to Godot, and their button and axis numbers overlap. Button 1 on the stick and button 1 on the throttle are the same binding today. A HOTAS layout needs bindings tied to a device, by its GUID (`Input.get_joy_guid`), with a fallback when it's unplugged. **M**
- **Godot raw-joystick quirk:** for a device with no gamepad layout, Godot reports a POV hat as its D-pad buttons, numbers 11-14. Those are also the numbers of raw buttons 11-14, which the Keybinds page shows as "Joystick Button 12" to "15". On such a device, the hat and those buttons can't be told apart. Risk only.
- **Steam Input:** the game ships through its own launcher, not Steam. If a player adds it to Steam as a non-Steam game, Steam Input either shows Godot a virtual XInput pad, which works, or sends keys and mouse, which works with the keyboard bindings. Nothing to build unless the game goes on Steam. Then GodotSteam would give Steam's keyboard and glyphs.
- **Hot-switching:** nothing tracks which device was used last. The pointer stays where it was. We need a small input-mode tracker, set by the last meaningful input (mouse motion past a few pixels, a key, a controller button, or a stick past the deadzone). It would hide the pointer and show focus in controller mode, swap prompts, and let aim assist act only on stick aim. **S**
- **Disconnects:** nothing reacts to `Input.joy_connection_changed`. Unplugging mid-fight should pause, or at least warn. **S**

---

## Phases

In order. Each phase is playable on its own.

| Phase | Delivers | Size |
|---|---|---|
| **C0** (done) | Controller bindings in the keymapper, saved and loaded; analog movement; stick look; default layout; test. | done |
| **C1: In the world** | Start opens the pause menu and B backs out of it. Literal keys become actions (Enter/chat, spawn screen keys, recruiter F/G, war terminal 1-4, placement and decorating keys), with controller defaults. Stick settings (look sensitivity, invert, radial deadzone, response curve). Hold to Zoom option. Input-mode tracker and pointer hiding. Disconnect warning. After C1 you can play a match from the spawn screen on, but not use menus. | M |
| **C2: Menu navigation** | The region focus layer in `Bf2Screen`: D-pad/left stick focus, A press, B back, LB/RB tabs, right stick/triggers scroll, tooltips on focus, sliders by Left/Right. Then a pass over every screen for drag and drop (inventory, world map, character creator), lists and odd keys. Tests per screen with synthesized events. | L |
| **C3: Prompts and glyphs** | Glyph art (per the glyph decision), `Settings.prompt(action)`, HUD and screen strings reworded so they name the right input for the device in use. Keybinds page shows glyphs. | M |
| **C4: Abilities and quick menu** | The ability scheme picked below, plus a quick menu radial for the panel keys (inventory, quests, map, professions, datapad, scanner, mount, companion, beacon, cancel). | M |
| **C5: Text entry** | On-screen keyboard for every text box, chat quick phrases. With this, nothing needs a keyboard. | M |
| **C6: Ground aim assist** | Slowdown and light pull on stick aim only, judged on the server as space aim assist is. Strength per the decision, tested with `swbfo_balance` bots against mouse aim. | M |
| **C7: Flight, space and HOTAS** | Separate controller layouts for vehicles, flyers and space (if decided). A proportional throttle in the core. Device-specific bindings for HOTAS. Per-vehicle-kind look rates. | M to L |
| **C8: Vibration and polish** | Rumble events and option; a controller page in Settings (deadzone, sensitivities, vibration, aim assist strength); a final full play-through on a pad. | S |

C1 to C3 make the game playable on a controller. C4 and C5 make it seamless. C6 to C8 make it good.

---

## Default layouts

### On foot

Built in C0 (`Settings.PAD_DEFAULTS`), using Xbox names, with PlayStation in the binding names:

| Input | Action |
|---|---|
| Left stick | Move (analog) |
| Right stick | Look |
| Right trigger | Fire |
| Left trigger | Zoom; Block / Parry with a melee weapon out (it has no zoom) |
| Right bumper | Use Tactical (with any weapon out, melee too: bug report 331) |
| Left bumper | Swap Primary / Sidearm |
| A | Jump |
| B | Crouch / Roll |
| X | Reload |
| Y | Use (terminals, vehicles, doors) |
| Left stick click | Sprint |
| Right stick click | First / Third Person |
| D-pad Up | Lock Target |
| D-pad Down | Swap Ammo |
| D-pad Left | Stow / Draw Weapon |
| D-pad Right | Mount / Speeder |
| Back / Share | Show Scores |
| Start | (C1) Pause menu |

Unbound on a controller until C4: abilities 1-10, loadouts 1-5, inventory, quests, map, professions, datapad, scanner, companion, beacon, cancel action, loot rolls, Leave Queue, and the admin and screenshot keys.

### Ground vehicles

The same actions, with nothing changed in C0:

| Input | Action |
|---|---|
| Left stick | Drive (analog) and strafe where the vehicle can |
| Right stick | Aim and steer |
| Right trigger | Primary weapon |
| Right bumper | Secondary weapon |
| Left stick click | Boost |
| Y | Get out |
| Right stick click | First / Third Person |

### Flying

Proposal (C7). Today it's the on-foot layout:

| Input | Action |
|---|---|
| Right stick | Steer (pitch and yaw) |
| Left stick up / down | Throttle up / down (proportional after C7) |
| Left stick left / right | Strafe-bank |
| Right trigger | Primary weapon |
| Right bumper | Secondary weapon |
| Left trigger | Brake to minimum speed (instead of Zoom; flyers have no zoom) |
| Left stick click | Boost |
| A | Take off |
| B | Land |
| D-pad Up | Lock Target (tap: next; hold: clear) |
| Y | Get out (landed) |

### Space

As flying, plus:

| Input | Action |
|---|---|
| D-pad Up | Lock Target |
| D-pad Down | Swap ammo / ordnance |
| Left bumper | Auto Target toggle (proposal) |

### HOTAS (proposal, C7)

No default bindings, because every HOTAS differs. The Keybinds page binds them by number. C7 adds a throttle axis and per-device bindings. A suggested starting point: stick X/Y steer, the throttle axis is throttle, the trigger is primary, the thumb button is secondary, the hat steps targets, and the pinkie button is boost.

### Menus (proposal, C2)

| Input | Action |
|---|---|
| D-pad / left stick | Move focus |
| A | Press the focused button, pick up or drop an item |
| B | Back, close the screen (Escape) |
| X | The screen's main extra action (Salvage, Equip, Buy max) |
| Y | The screen's second action (Destroy, Sort, Filter) |
| LB / RB | Previous / next tab |
| LT / RT | Page up / down |
| Right stick | Scroll; on the world map, zoom; in the character creator, turn the model |
| Left stick click | Open the item's tooltip in full |
| Start | Close all panels |
| Back | Chat quick phrases (C5) |

---

## Decisions for the owner

1. **Glyph style.** Xbox letters only, or Xbox and PlayStation (picked from the pad's name, `Input.get_joy_name`), or generic shapes styled after Battlefront II's console HUD. Recommendation: Xbox and PlayStation, drawn in Battlefront II's HUD style. The art is ours either way, not first-party glyphs.
2. **Ground aim assist on controller.** None, light (slowdown only), or Battlefront-console strength (slowdown and pull). Whether it applies in PvP against mouse players. Recommendation: slowdown and light pull, on in PvE, halved in PvP, never on mouse input.
3. **Abilities on a controller.** A chord (hold LB or RB with a face button: 8 abilities), a radial on a held button (all 10), or the D-pad (4, then the D-pad's current actions move to the quick menu). Recommendation: the chord, since a profession adds at most two buttons, so most players use a few slots.
4. **Quick menu design.** One radial on a held Back or D-pad button with all the panel keys, or two radials (panels, and companion/mount/beacon). Recommendation: one radial of up to 8 slices on hold-Back, with Back tapped still showing scores.
5. **Dedicated layouts for flying and space.** Either keep one layout, where the actions mean what they do now, or give vehicles, flyers and space their own controller bindings, swapped when you get in. Recommendation: their own bindings, controller only (keyboard stays as it is).
6. **HOTAS.** Whether to support it beyond binding by number: a proportional throttle in the core (C7) and per-device bindings. Roll is a bigger flight model change. Recommendation: throttle and per-device bindings, no roll.
7. **Toggle Sprint default on a controller.** Recommendation: on, when the last input was a controller.
8. **Vibration default.** Recommendation: on, at medium strength.

---

## Risks

- **Custom-drawn UI.** Forty screens paint themselves, so there's no free focus navigation. The region focus layer turns that around, but each screen's drag, slider and text cases are hand work. Every new screen will need a controller check, which C2 adds to the screen tests.
- **Mouse aim stays locked.** Anything added for sticks (aim assist, turn acceleration) must only act on stick input. The input-mode tracker gates it, and a test checks that mouse aim is unchanged.
- **Fairness.** Aim assist in PvP against mouse players will be argued over. Decision 2 settles it. `swbfo_balance` can measure hit rates.
- **No hardware in tests.** Tests synthesize `InputEventJoypad*` events. A real pass on Xbox and PlayStation pads, and on one HOTAS, is needed before calling a phase done.
- **Joystick numbering.** Raw joysticks report different button and axis numbers on different OSes and drivers. A POV hat shares numbers 11-14 with D-pad buttons. A HOTAS's devices share numbers. Bindings by number are fine for one device. C7's per-device bindings fix the rest.
- **Text entry.** An on-screen keyboard is slow for chat. Quick phrases help. Players who chat a lot will keep a keyboard.
