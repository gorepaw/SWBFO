# Lighting, fog and weather: the enhancement plan

Status: all four phases implemented (2026-12-05). The tonemapper is AgX,
chosen by the user on comparison screenshots (see Phase 3).

## Where it stands (before)

- **Renderer.** Godot 4.7.2 Forward+, with no rendering settings in
  `project.godot`: the default directional shadow atlas (4096), the lowest
  soft-shadow filter, no MSAA, SSAO, SSIL or volumetric fog, and the Linear
  tonemapper.
- **One sun, set up in four places.** `game_session.gd _build_world`,
  `main_menu.gd _setup_3d`, `Bf2Map.setup_environment` and the tools each build
  their own `Environment` and `DirectionalLight3D`. The session's sun casts
  shadows with every default: shadows end at 100 m, with a hard edge between
  cascades.
- **Galaxies' open world** (Tatooine, Naboo, Corellia, ... and their towns): a
  sky shader (`tatooine_sky.gdshader`) with per-planet colors
  (`hubs/<planet>_look.ini`), ambient light from the sky at 0.75, and depth fog
  from 220 m to 10.5 km on a 1.4 curve. That fog is so weak the far hills look
  pasted on. The second sun of a two-sun planet is painted in the sky but casts
  no light.
- **Interiors**: `swg_cell.gdshader` is unshaded and lights each cell with its
  own Galaxies lights, worked out in sRGB as the original did. Characters
  inside were lit by the sun and sky (only `walk_building.gd` gave them the
  cells' lights).
- **Battlefront II maps**: the terrain is unshaded, with the map's baked light
  map (Endor's sunlit variant adds Godot's sun). Fog comes from the map's
  FogRange or near-scene range, and the sky is a dome of unshaded meshes. Only
  characters, vehicles and props take Godot's lights.
- **Weather** (`weather.gd`): particles in a 46 m box round the camera, a
  stronger exponential fog, a dimmer sun, and lightning that flickers the
  *sun* (so a strike lights the scene from the sun's side and moves its
  shadows) along with the ambient light.

What the before shots show: flat, evenly lit buildings and foliage. Nothing
darkens where walls meet the ground or under trees, and shadows stop a short
way off. Distant terrain is as saturated as the foreground, and the haze
doesn't respond to the sun at all.

## Constraints

- **Faithful looks stay faithful.** Battlefront's baked light maps and
  Galaxies' cell lighting are unshaded content with their colors already
  worked out. Anything that changes every pixel (a filmic or AgX tonemapper,
  color grading) changes those too. So every gain here comes from effects
  that only touch lit materials (shadows, SSAO, SSIL, wetness), or from the
  air and the sky. The tonemapper was the one exception, and the user
  chose AgX after comparing a tonemapped set with Linear.
- **Performance.** A Low / Medium / High *Lighting* setting (Settings, under
  View), so slow machines keep today's cost. Low is about what we draw now.
- **One place.** Every lighting value lives in `rendering/lighting.gd`. The
  session and the menu call it and stop building lights themselves, and the
  weather calls it for its volumetrics.
- **Looks only.** Nothing here touches play, the server or the core.

## Phase 1: the lighting module and the open world (implemented)

1. **`rendering/lighting.gd`**: quality tiers, the sun, the environment and
   the atmosphere, in one file. `Lighting.set_quality()` applies the global
   renderer settings: the soft-shadow filter, SSAO, SSIL and the volumetric
   fog's resolution. It also re-tunes the current world's environment and
   sun live, so a change in the options menu shows at once.
2. **Sun shadows** (all worlds):
   | | Low | Medium | High |
   |---|---|---|---|
   | reach | 120 m | 220 m | 320 m |
   | cascades | 2 | 4 | 4, blended |
   | filter | very low | low | medium |
   | penumbra (`light_angular_distance`) | 0 | 0 | 0.5° (the sun's own size: soft, contact-hardening) |
   Split distances are tightened toward the camera so the near cascade stays
   sharp across the longer reach.
3. **Ambient occlusion** (SSAO, Medium and High): contact darkening where
   walls meet the ground, under trees and eaves, and round characters'
   feet. It only affects lit materials, so the baked and cell-lit content is
   untouched. On Battlefront maps it is weaker, because their props already
   carry some baked occlusion.
4. **Indirect light** (SSIL, High, Galaxies' open world): sunlit sandstone
   and grass bounce their color into the shade nearby.
5. **Galaxies' haze**: the depth fog becomes exponential fog (density per
   planet, `haze` in `_look.ini`). Aerial perspective takes the fog's color
   from the sky, and sun scatter warms the haze toward the sun. Far hills
   fade into the horizon instead of ending against it.
6. **The second sun**: on a two-sun planet (Tatooine), a weak, warm,
   shadowless second light from where the sky shader draws Tatoo II
   (`sky_mode` light-only, so the sky's first light stays Tatoo I).
7. **The main menu** uses the same module, so its backdrop matches the game.

## Phase 2: fog and weather (implemented)

1. **Volumetric storm haze** (Medium and High, weather planets): Kamino's
   rain, Hoth's and Mygeeto's snow, Mustafar's ash and Felucia's pollen get
   volumetric fog in their weather's color. It is lit by the sun, shadowed
   by what stands in it, and scatters forward, so there are light shafts
   when looking toward the sun. When it is on, the flat exponential fog
   thins to match, so the total haze stays about the same.
2. **Ground mist**: a fog volume, densest at the ground and thinning
   upward, that follows the camera at ground height. It is used for
   Felucia's and Kamino's low murk and for blowing snow on Hoth.
3. **Mustafar's glow**: its haze emits a dim lava red from below, so the
   smoke looks lit by the lava.
4. **Lightning from the sky**: a strike is its own light, shadowless and
   blue-white, from a random bearing high in the sky. It lights the
   volumetric haze and the fog as well as the ground and the ambient light.
   The sun no longer flickers, so shadows don't jump.
5. **Rolling fog**: in a storm, the gusting wind that already drives the
   wind sound also swells and thins the fog's density, slowly.
6. On Low, the weather looks as it does today (particles and flat fog).

## Phase 3: weather on Galaxies, wet surfaces, interiors (implemented)

- **Tonemapper: AgX** (decided 2026-12-05 on a Linear vs AgX screenshot
  set), always on, at an exposure that keeps a sunlit scene's mean
  brightness within 1% of Linear's (1.1). `SWBFO_TONEMAP=linear` (or
  `filmic`, exposure 0.6) switches it for comparisons; `SWBFO_EXPOSURE`
  overrides the exposure.

- **Weather on Galaxies' planets**: spells of weather that come and go, 18
  real minutes each and easing over 3, from the wall clock and a hash of
  the planet. Every player on a planet sees the same weather, with nothing
  sent over the network. Naboo, Rori (with lightning) and Corellia have
  rain; Talus, Endor and Yavin 4 have forest mist; Lok, Dathomir (red) and
  Dantooine have dust. Each planet has its own chance of weather (20-40% of
  the time). Tatooine has none, as before. Strength scales the particles,
  the sound, the fog, the volumetric haze, the mist, the sun's dimming and
  the sky's **overcast** (`tatooine_sky.gdshader` greys over). Battlefront
  maps' weather is always on at full strength, as before.
- **Wet surfaces**: rain soaks the ground over about a minute and it dries
  over about three. Galaxies' terrain and characters read a global shader
  parameter, `wetness` (`project.godot [shader_globals]`): darker and
  shinier. The world's own lit, opaque materials (buildings, platforms)
  darken and lose roughness with it, and are restored when the weather
  goes.
- **Terrain specular**: Galaxies' ground roughness drops from 0.95 to 0.88,
  so it catches the sky at grazing angles.
- **Interiors**: in a building's room (`SwgBuilding.update_exteriors` now
  reports it), the weather's fog, haze, mist and particles go, and its
  sound drops to a muffled level. The rooms keep their own lights.
- **Roofs** (bug report 84): no rain, snow, ash, dust or pollen falls under
  a roof anywhere. A height field of what's overhead
  (`GPUParticlesCollisionHeightField3D`, 256 x 256, drawn on the GPU round
  the camera when it moves 4 m and every 2 s) hides each particle under
  the first thing over it: Battlefront's halls, Galaxies' porches, caves,
  overhangs, bridges and trees, and the ground. Galaxies' drifting forest
  mist isn't culled (it shows only out of rooms). A Battlefront map's own
  rain shadows (its `rainshadow` regions: Kamino's stations, Hoth's
  hangars, Mygeeto's and Mustafar's buildings; exported with its weather)
  count as a room for the air and the sound.
- **Moving lights in rooms** (`swg_cell_lights.gdshader`,
  `RoomLights.light_rooms`): laser fire, muzzle flashes, lightsabers,
  explosions and performers light a Galaxies building's walls, floors and
  furniture. The cell shader is unshaded, so they did nothing there. Each
  such light is in the group `RoomLights.MOVING`; while one reaches a room,
  that room's surfaces are drawn a second time, adding only those lights. A
  room none reaches is drawn once, and looks as Galaxies lit it to the pixel.
  (A lit cell shader in one pass would have darkened every corner with SSAO,
  or lost the scorch marks.) Rooms are on render layer 8, which the sun,
  moon and street lamps skip. The lights cast no shadows, so one can show
  through a thin wall, as it does on people.
- **Battlefront's baked colors on every surface**
  (`Bf2Map.show_baked_colors`): Godot's glTF loader draws a mesh with its
  vertices' colors only from its second such surface on, so the first of each
  of the maps' models, and its vehicles' and turrets', was drawn without its
  baked light, too bright. A new loader of Battlefront's models calls it too.
- **Moving lights on Battlefront's maps** (`baked_lights.gd`): the same
  lights on what Battlefront baked the light of, its ground
  (`bf2_terrain_lights.gdshader`) and the buildings, props and capital ships
  whose lighting is in their vertices' colors (`bf2_prop_lights.gdshaderinc`).
  They were unshaded too, so a bolt lit the soldiers it passed and not the
  floor. What a light reaches (the renderer's own index says what's in its
  box, for 8 lights a frame, in turn) is drawn a second time, adding only
  those lights, and once again a second after the last. Glowing parts, water
  and what Godot already lights are left alone. The map's fog thins the
  light. The lights cast no shadows here either.
- **No stop at the first shot**: a shader is compiled the first time it's
  drawn, a quarter of a second or more each. `BakedLights.warm` draws a speck
  of each of these passes' shaders, the rooms' too, under the first loading
  screen. A new pass for moving lights belongs in its list.
- **A performer's pool of light** (`field_effects.gd`, `POOL_*`): an
  Entertainer's effects are sprites and light nothing, so a soft spot shines
  down on them, about 5 m across the floor each way, in the effects' colors.
  Performers together share it out, and a flourish pulses it. The rest of a
  cantina stays dim.
- **Dim rooms** (`room_mood.gd`, `game/cantinas/lighting.ini`; admin report
  401: "its really bright in here for a cantina"): Galaxies lit every room
  with an ambient and three parallel lights that reach every wall alike, so
  a cantina's far corners were as bright as its bar. A building named in
  lighting.ini (first Galaxies' three cantinas, which share one layout) has that
  fill and ambient turned down, its own point lights made to end (a
  quadratic falloff added), its glowing parts glow (the bar canopy's bulbs
  and ceiling panels: the texture's alpha, as Galaxies' emissive shaders had
  it, added past white), and each fitting found by its material (the round
  lamps on the walls, the alcoves' red and blue lights) given a point light
  before it and a halo (Galaxies' `light_blink_glow_add`, one MultiMesh a
  building, `swg_fixture_halo.gdshader`). The bar's three lights are made
  four times as bright and light the main room, the alcoves' and back
  rooms' lamps are turned down a little, the stage gets a lamp over the
  band, and the entrance stays lighter. It all goes into the
  cells' own light lists before the rooms are lit, so the walls take it in
  their shader (no Godot lights) and RoomLights lights the people by the
  same list, with more ambient on them than on the walls (`people_ambient`)
  so a face turned from the lamps isn't black. A cell's shader takes up to
  16 point lights now. Other buildings are lit as Galaxies lit them. `SWBFO_ROOM_MOOD=0` turns it off
  for comparison shots. The hotels, the Lucky Despot and the military
  outposts' mess have sections too. Lamps the crowd's scenery brings (the
  lanterns on tables, the hotels' standing and bar lamps:
  `game/cantinas/plans/`) have their light here, as `[<section>.lamp*]` at the
  same places, and each Despot strip and mess ceiling panel is a fitting. `game/tests/room_mood_test.gd`.
  Jabba's palace has one for its throne room alone (by `cells`; the rooms it
  opens on are about half as bright as before).
- **People in rooms** (`room_lights.gd`): anyone standing in a room (us,
  players, NPCs, creatures, and what they carry) is lit by that room's
  Galaxies lights, as its walls are, not by the sun and sky. Before this
  they were lit by the roof-shadowed sun and the sky's ambient and stood
  near black in bright rooms. Each one is moved onto one of 8 room layers
  (render layers 13-20), which the sun, moon, second sun and street lamps
  skip. The room's lights are made on that layer only: its ambient as a
  reflection probe's ambient color, each parallel light as a spot from 60 m
  off, and each point light as an omni fitted to Galaxies' falloff. They
  are scaled up so a body comes out about as bright as Galaxies' sRGB sum
  had it. One room per layer, so one room's lights never reach into the
  next room. The 8 occupied rooms nearest the camera are lit this way;
  people in any others are lit as if outdoors.
- **Inside capital ships** (`ship_lights.gd`, bug report 224): a city
  battle's or Orbital Assault's ships are Battlefront's baked lighting
  inside (unlit), so vehicles, people and the unbaked props (doors,
  terminals) in a hangar were lit by the planet's sun, shut out by the
  hull, and its ambient: TIE fighters stood near black in a lit hangar at
  night. Whatever is inside a ship (in its box, with its decks within
  100 m above and below, so not a fighter passing the hull) is moved onto
  one of 4 ship layers (render layers 9-12), which the sun, moon, street
  lamps, lightning and a Battlefront map's back light skip. The ship's
  space map's light is made on that layer: its ambient as a reflection
  probe's over the ship's box and its back light as a shadowless
  directional light turned with the ship (not its sun, which is outside
  the hull), scaled so a typically lit surface is as bright as the ships'
  baked insides (0.38, their vertex lighting's mean).

## Phase 4: day and night (implemented, looks only)

- **The clock**: on Galaxies' planets the time of day comes from the wall
  clock (UTC). A day lasts 90 real minutes, with 05:00-19:00 taking 75% of
  that, so most play is in daylight. Each planet is offset by a hash of its
  name. Nothing is sent and nothing in play depends on it. Battlefront maps
  keep their own baked time of day.
- **The sun** rises at 06:00 and sets at 18:00, reaching 48 degrees at noon
  and turning 15 degrees an hour. At 15:00 it stands exactly where the old
  fixed sun did. It warms toward dusk, and its light fades out at the
  horizon. Tatooine's second sun follows it.
- **The sky**: a warm dusk glow along the horizon, strongest toward the sun;
  a dark night gradient; stars.
- **Night**: a moon (a dim blue light from high over the far side, which
  casts shadows only once the sun is down), a cool night ambient light, a
  darkened fog.
- **Street lamps**: every outdoor `*streetlamp*` model in a town gets a warm,
  shadowless light and a soft glow at its head. They are lit as the
  daylight falls below 40% (`Lighting.LAMP_GROUP`), and are only drawn
  within about 100 m.
- **Holding the time and weather** (screenshots, tests): `SWBFO_TIME=<hour>`
  and `SWBFO_WEATHER=<0..1>` in the environment. `SWBFO_TIME=15
  SWBFO_WEATHER=0` reproduces the old sun and a clear sky.

## Phase 5: Ultra, for strong machines (implemented 2026-12-24)

The art is from 2003-05: no normal or roughness maps, low-poly models. So
Ultra adds light, air, reflections and reach, not detail. It costs GPU
time, and the towns are bound by scripts on the CPU, so a strong graphics
card mostly has the time free. The Graphics page's **Ultra** preset sets
all of it, with SMAA, 4x MSAA, 8192 shadow maps and 16x filtering. A
settings file saved on the old Ultra (from before these keys) moves to
the new Ultra when it loads (`Settings._carry_preset`).

1. **Ultra lighting** (`Lighting.ULTRA`, the fourth Lighting step):
   | | High | Ultra |
   |---|---|---|
   | sun shadow reach | 320 m | 640 m (nearest cascade 24 m) |
   | sun shadow filter | soft medium | soft high |
   | lamps' and rooms' shadow filter | soft low | soft medium |
   | SSAO | medium, half size, fades 60-320 m | high, full size, 100-500 m |
   | SSIL | low, half size, Galaxies only | medium, full size, Battlefront too (0.45 strength: its props are baked, so only soldiers and vehicles take it) |
   | volumetric haze | 96 x 64 froxels, 96 m | 128 x 96, 128 m |
2. **Reflections** (`Settings.reflections`, `Lighting.reflections`: Godot's
   screen-space reflections, on in Ultra). They show only on lit, opaque,
   smooth surfaces. Here that means wet ground and walls in the rain
   (Galaxies' storms, Kamino's platforms, anything Weather wets) and
   anything polished. Water is drawn see-through and doesn't reflect. Off,
   they cost nothing.
3. **View Distance** (`Settings.view_distance`, 75-200%, `rendering/view_distance.gd`;
   Low 75%, Ultra 150%): times every reach below, from the next world loaded.
   | | at 100% |
   |---|---|
   | town buildings, props, shuttles (`SwgCity._draw_distance`) | 3000 m, 1200 m |
   | creatures, smoke and fires (and where they stop animating) | 500 m, 350 m |
   | trees, bushes, grass, far forest cards (`SwgFlora.REACH`) | 260, 70, 32, 700 m |
   | terrain detail bands (`SwgTerrainStreamer._bands`; the last stays at 14.5 km) | 750, 1800, 4000, 8500 m |
   | people's sun shadows (game_session `SHADOW_FAR`) | 120 m |
   Rooms' insides keep 150 m: they're only seen from close by.

4. **Blaster bolts** (`rendering/bf2_effects.gd` `style_bolt`, every quality
   level). They used to be two crossed flat strips, which show as a thin "X"
   seen from behind, and that's how a player sees their own shots. Now:
   - **Beam and glow** (`bolt_beam.gdshader`): one strip each, turned about
     the bolt's axis to face the camera, on Battlefront's bolt texture as
     before (with none, a soft glow). It fades when seen end-on.
   - **Head** (`bolt_head.gdshader`): a round glow with a white-hot middle at
     the bolt's front. It's faint from the side (25%) and full seen down the
     axis, so a shot flying away from the gun is a bright ball.
   - **Trail**: a fainter strip behind the bolt that grows from the gun to
     8 m and fades out behind it (bolts only: grenades and beams have none).
   - **Ultra**: the core and head 1.5x brighter, into the bloom.
   - A city battle spectator's (ghost) bolts fade through an instance
     uniform (`fade`): a GeometryInstance3D's `transparency` doesn't reach
     these shaders.
5. **Bolt Lights** (`Settings.bolt_lights`, `Lighting.bolt_lights`; on in
   High and Ultra, off in Low and Medium). The 24 bolts nearest the camera
   each carry a light of their colour (5 m, no shadow), moved to them each
   frame (`Bf2Effects._light_bolts`). Lit materials take them as they are;
   rooms, and Battlefront's baked ground and buildings, by their second
   passes (above).
   Spectators' bolts and beams carry none.

`game/tools/perf_probe.gd` measures each Lighting step, reflections and
Bolt Lights on and off. View Distance needs two runs, because it's set when
a world loads. `game/tests/bolt_look_test.gd` checks the bolt parts, the
trail's growth, the light choice and the ghost fade.

## How it is verified

The screenshot suite in `E:/shots_2026_12` (Theed, Keren, Naboo's
countryside, a Kamino battle, ...) is the before set. The same suite, run
after this change with the same cameras and the default (High) quality, is
the after set, in `E:/shots_2026_12_after` under the same file names, with
`SWBFO_TIME=15 SWBFO_WEATHER=0` so the sun and sky match. A few extra shots
of the same spots at dusk, at night and in rain show the new phases.
`game/tests/lighting_smoke.gd` renders the sky and a test scene at several
hours and weathers without a world.
