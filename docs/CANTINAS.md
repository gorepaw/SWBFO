# Cantinas

An audit of every cantina, casino and hotel bar in the towns, and a plan to make them feel alive. The audit (section 1) was written 2026-12-31, before anything was built; section 4 says what is built. How the files work: `game/cantinas/README.md`.

## 1. What the audit found

- 47 venues: 17 cantinas, 3 military cantina sheds, 2 Lucky Despots, 23 hotels, Jabba's Palace and Nym's Stronghold hall.
- Of the 17 cantinas, 10 are bare (nobody inside, no service) and 7 are thin. None is fine. 16 have no game at all; Wayfar's lacks only Sabacc.
- No cantina has anyone drinking, dancing or playing. The one NPC called "Dancer" (Mos Eisley) stands idle.
- The 23 hotels have games (one Brickbreaker each among them) and no people, except Nym's, which is a trainers' hall. 20 have no Sabacc table.
- 19 of the 44 towns have no venue: Anchorhead, Mos Taike, Rori's Rebel Outpost, Dantooine's Mining and Agro Outposts, Lok's Imperial, Scrapyard and Pirate Outposts, Yavin 4's Mining and Labor Outposts, all six Endor towns, all three Dathomir towns.
- All 17 cantinas are one layout in three skins (Tatooine, Naboo, Corellia): the same 15 rooms with the same bounds. Anything authored once in the building's own coordinates fills all 17.
- The iconic Galaxies cantina NPCs are in the archives and no hub uses them: Wuher, Figrin D'an, Max Rebo, Sy Snootles, Droopy McCool, the robot bartender, cantina patrons, dancer and musician trainers.

### How the tables were made

Buildings and furniture come from `game/imported_assets/terrain/<planet>.objects.json`. NPCs, vendors and services are every hub file `galaxy.ini` reaches, placed against each building's room floors (the `<room>_floor` meshes of its exported model). "Placed furniture" is only what Galaxies placed as separate objects. Of the fittings, only the bar counter and its tanks are part of the cantina's room meshes (looked at in Mos Eisley's, 2027-01-01): a cantina with no placed furniture has no tables, chairs or booths.

"Crowd outside" is the count of a `[crowd]` whose circle covers the building. Crowds never come indoors: they only walk ground within about a metre of the terrain (`Hub::ground_point`).

Rating: **bare** = nobody inside and no game; **thin** = some people or games, no life; **fine** = patrons and something going on.

Rooms of the cantina layout: foyer1, foyer2, cantina (the main room, 46 x 33 m), alcove1 to alcove5, stage, office_hallway, office, private_room, private_room2, back_hallway, back_entrance.

Missing: Sab = Sabacc, Rou = roulette, Slot = slot machine. Arcade = a Brickbreaker cabinet (added 2026-12-31).

### Cantinas and military cantina sheds

| Planet, town | Building (at, ini x z) | Inside: NPCs, vendors, trainers | Games | Missing | Placed furniture | Crowd outside | Rating |
|---|---|---|---|---|---|---|---|
| Tatooine, Bestine | Cantina (Tatooine style) (-1404 -3669) | nobody | none | all three | - | - | bare |
| Tatooine, Mos Eisley | Cantina (Tatooine style) (3432 -4818) | Patron, Dancer, Sivarra Mecheaux (vendor), Dravis (trainer) | none | all three | 5 seats, 1 tables | 30 | thin |
| Tatooine, Mos Espa | Cantina (Tatooine style) (-3001 2172) | Commander Da'la Socuna (trainer) | none | all three | - | 24 | thin |
| Tatooine, Wayfar | Cantina (Tatooine style) (-5172 -6572) | Nessa Dray, Yondalla | Arcade Rou Slot | Sab | 5 seats, 2 tables, 18 drinkware, 1 bar pieces, 4 slot models, 3 wheel models | 8 | thin |
| Lok, Nym's Stronghold | Cantina (Tatooine style) (500 5065) | 5: 1 trainers, 0 vendors, 4 others | none | all three | 20 seats, 6 tables, 3 drinkware | 26 | thin |
| Naboo, Kaadara | Cantina (Naboo) (4980 6710) | nobody | none | all three | 2 drinkware | - | bare |
| Naboo, Keren | Cantina (Naboo) (2098 2526) | nobody | none | all three | 2 drinkware | - | bare |
| Naboo, Moenia | Cantina (Naboo) (4873 -4622) | Borvo's Guard, Borvo the Hutt | none | all three | - | - | thin |
| Naboo, Theed | Cantina (Naboo) (-5190 4258) | Sergeant Bragg | none | all three | - | - | thin |
| Corellia, Bela Vistal | Cantina (Corellia) (6719 -5757) | nobody | none | all three | 14 seats, 7 tables, 47 drinkware, 2 bar pieces, 5 mics/speakers | - | bare |
| Corellia, Coronet | Cantina (Corellia) (-343 -4495) | Jonset | none | all three | 7 seats, 3 tables, 12 drinkware, 2 bar pieces | - | thin |
| Corellia, Doaba Guerfel | Cantina (Corellia) (3245 5327) | nobody | none | all three | 7 seats, 1 tables | - | bare |
| Corellia, Kor Vella | Cantina (Corellia) (-3480 3087) | nobody | none | all three | 9 seats, 4 tables, 3 drinkware, 10 mics/speakers | - | bare |
| Corellia, Tyrena | Cantina (Corellia) (-5237 -2539) | nobody | none | all three | 10 seats, 2 tables, 13 drinkware, 2 bar pieces, 5 mics/speakers | - | bare |
| Corellia, Vreni Island | Cantina (Corellia) (-5212 -6414) | nobody | none | all three | 7 seats, 4 tables, 2 drinkware | - | bare |
| Talus, Dearic | Cantina (Corellia) (440 -2930) | nobody | none | all three | 2 seats, 3 tables, 17 drinkware, 5 mics/speakers | - | bare |
| Talus, Nashal | Cantina (Corellia) (4285 5318) | nobody | none | all three | - | 22 | bare |
| Talus, Imperial Outpost | Military cantina shed (-2163 2277) | nobody | none | all three | 8 drinkware | 14 | bare |
| Dantooine, Imperial Outpost | Military cantina shed (-4207 -2430) | Maestro Harrowgate (trainer), Broker Oldric (trainer), Hunter Sabric (trainer) | none | all three | 6 drinkware | 14 | thin |
| Yavin 4, Imperial Outpost | Military cantina shed (3998 -6201) | Maestro Wickham (trainer), Imperial Outpost Junk Dealer (vendor) | none | all three | - | - | thin |

### Casinos and the two halls

| Planet, town | Building (at, ini x z) | Inside: NPCs, vendors, trainers | Games | Missing | Placed furniture | Crowd outside | Rating |
|---|---|---|---|---|---|---|---|
| Tatooine, Mos Eisley | Lucky Despot (3383 -4595) | Vekk Lohran, Lady Valarian | Arcade Rou Sab Slot | - | 52 seats, 24 tables, 42 drinkware, 2 bar pieces, 7 slot models, 4 wheel models, 4 game tables | - | thin |
| Tatooine, Mos Entha | Lucky Despot (1704 3022) | nobody | Arcade Rou Sab Slot | - | 68 seats, 29 tables, 40 drinkware, 3 mics/speakers, 7 slot models, 6 wheel models, 4 game tables | - | thin |
| Tatooine, Wayfar | Jabba's Palace (-5985 -6301) | 13: 0 trainers, 1 vendors, 12 others | none | all three | - | - | thin |
| Lok, Nym's Stronghold | Nym's Stronghold hall (475 4790) | 25: 16 trainers, 0 vendors, 9 others | none | all three | - | - | thin |

### Hotels

| Planet, town | Building (at, ini x z) | Inside: NPCs, vendors, trainers | Games | Missing | Placed furniture | Crowd outside | Rating |
|---|---|---|---|---|---|---|---|
| Tatooine, Bestine | Hotel (Tatooine) (-1198 -3671) | nobody | Arcade Rou Sab Slot 2 | - | 37 seats, 18 tables, 18 drinkware, 13 mics/speakers, 6 slot models, 1 wheel models, 2 game tables | 18 | thin |
| Tatooine, Mos Entha | Hotel (Tatooine) (1537 3374) | nobody | Arcade Rou Sab Slot 2 | - | 37 seats, 18 tables, 18 drinkware, 21 mics/speakers, 6 slot models, 1 wheel models, 2 game tables | - | thin |
| Tatooine, Mos Espa | Hotel (Tatooine) (-3085 2213) | nobody | Arcade Rou Sab Slot 2 | - | 26 seats, 19 tables, 31 drinkware, 4 mics/speakers, 6 slot models, 1 wheel models, 2 game tables | - | thin |
| Lok, Nym's Stronghold | Hotel (Tatooine) (420 5107) | 15: 13 trainers, 2 vendors, 0 others | Arcade Rou Slot 2 | Sab | 45 seats, 22 tables, 20 drinkware, 28 mics/speakers, 7 slot models, 4 wheel models | 26 | thin |
| Naboo, Deeja Peak | Hotel (Naboo) (5145 -1431) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |
| Naboo, Kaadara | Hotel (Naboo) (5211 6812) | nobody | Arcade Rou 2 Slot 2 | Sab | 2 drinkware, 7 slot models, 4 wheel models | - | thin |
| Naboo, Keren | Hotel (Naboo) (1787 2673) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | 22 | thin |
| Naboo, Lake Retreat | Hotel (Naboo) (-5527 -34) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | 6 | thin |
| Naboo, Moenia | Hotel (Naboo) (4656 -4894) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |
| Naboo, Theed | Hotel (Naboo) (-5708 4232) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |
| Naboo, Theed | Hotel (Naboo) (-5064 4102) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | 32 | thin |
| Rori, Narmle | Hotel (Naboo) (-5130 -2371) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |
| Rori, Narmle | Hotel (Naboo) (-5286 -2301) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |
| Rori, Restuss | Hotel (Naboo) (5150 5653) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |
| Corellia, Bela Vistal | Hotel (Corellia) (6938 -5588) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |
| Corellia, Coronet | Hotel (Corellia) (-462 -4673) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |
| Corellia, Doaba Guerfel | Hotel (Corellia) (3078 5205) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |
| Corellia, Kor Vella | Hotel (Corellia) (-3241 3097) | Kor Vella Bank (vendor) | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |
| Corellia, Tyrena | Hotel (Corellia) (-5517 -2569) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |
| Corellia, Tyrena | Hotel (Corellia) (-5148 -2518) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |
| Corellia, Vreni Island | Hotel (Corellia) (-5516 -6150) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | 10 | thin |
| Talus, Dearic | Hotel (Corellia) (660 -3000) | nobody | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | 34 | thin |
| Talus, Nashal | Hotel (Corellia) (4329 5164) | Nashal Bank (vendor) | Arcade Rou Slot 2 | Sab | 7 slot models, 4 wheel models | - | thin |

Notes on the tables:

- Lucky Despot rooms: Mos Eisley's has Vekk Lohran (lounge) and Lady Valarian (her room); the cafe's 33 seats and 20 tables are empty. Mos Entha's has every game and nobody.
- Hotels have 6 or 7 slot machine models; 2 are wired to slots and 1 to the arcade, so 3 or 4 stay idle. The Tatooine hotels' room r9 holds 4 to 27 microphones and speakers and is an unused music room.
- Jabba's Palace has named quest people and no dancer or band.
- Guild theaters hold only their trainer (some also a terminal) and association halls nothing. They are not bars and are left out of the plan.
- Player city cantinas get a Sabacc table and a gig stage (`core/src/cities.cpp`, docs/HOUSING.md) and no people. Towns come first.

## 2. What NPCs can do today

| Behaviour | Placed NPC (`[npc]`) | Notes |
|---|---|---|
| Stand idle | Yes | One idle clip, started at a different point for each. |
| Sit on a chair | Yes | `Pose = sit` (Galaxies' `all_b_idl_sitting_chair_idle`). Used three times in all the hubs. |
| Lie dead | Yes | `Pose = dead`. |
| Walk a path | Yes | `Route = x z; x z`. The crowd walks too. Indoor routes are untested. |
| Face someone | Partly | Turns to you while you talk to it, and watches your gig (`_talk_facing`). Nothing makes one NPC face another except its `Yaw`. |
| Speak, bubbles | No | Bubbles exist (`ui/chat_bubbles.gd`) but only players' /say and /yell feed them. Quest dialogue is a window. |
| Emote | Only applause | `rendering/gig_audience.gd` borrows applause for the one person a gig is played to. |
| Dance, play an instrument | No | Players do (`rendering/soldier.gd`). Town people's models carry only walk, idle, sit and dead. |
| React to a player performing | No | Except the gig person above. |
| Indoor crowd | No | See above. |

### What exists elsewhere that this can reuse

- Disco balls and beams in the three cantina models (`rendering/cantina_lights.gd`).
- Music: inside one of those cantinas, automatic music already switches to the Figrin D'an and Max Rebo pieces. Hotels and the Lucky Despots don't.
- `amb_cantina_medium_lp.wav` is exported and listed, and nothing plays it.
- Song parts per instrument (`audio/swg/songNN_<part>_main_lp.wav`), 13 songs.
- Runtime clip borrowing: `rendering/emote_clips.gd` gives a town person clips from a species file, loaded off the main thread.
- Performers are already known to every client (the field's `performers`: entity, dance or music, reach).
- Quests have `talk_to` and emote steps.

### Animations

Checked in the exported files:

- Each species file has the 7 dance loops and the bandfill, guitar, sax, ommni box and organ musician loops.
- Each `<species>_emotes.gltf` has about 155 emotes, including laugh, belly_laugh, nod, shake_head_no, shrug_hands, point_accusingly, shakefist, whisper, yawn, applause_polite and applause_excited.

Checked in the Galaxies archives (Total Experience set) but not exported:

- Drinking: `all_b_idl_drink`, `all_b_idl_drink_ambient_01..03`, `all_b_int_drink`.
- Eating: `all_b_int_eat_sitting`, `all_b_int_eat_standing`.
- Sitting: `sitting_chair_idle1/2`, `sitting_table1_idle1`, `sitting_table3_idle1`, `sitting_ground_idle`.
- Drunk: `all_b_loc_walk_drunken1/2`.
- Talk and gesture: `all_b_emt_gesticulate_wildy` (Galaxies' spelling), the `idl_happy`, `idl_angry`, `idl_sad` and `idl_bored` sets.
- Band: flourishes (`_sp_1..8`), horn and gong loops.
- Own skeletons: Max Rebo's organ clip, the robot bartender's hover idle.

There is no cheer or toast clip. Applause and the drink clips have to cover it.

### What it costs

- A server NPC is simulated when a player is within 350 m and sent to clients within 240 m (`server.h`). Twenty patrons in each of 40 venues would be 800 more entities on the planets' servers.
- On the client every NPC goes through `_update_person`. Still ones are skipped and distant ones animate less often (`_animate_people`). Nothing hides people by room, so patrons behind a cantina's walls still cost (no room culling found in the code).
- The open world is script-bound on the client, so new per-frame GDScript is the thing to avoid.

So the rule for this plan:

- **Scenery is client-only.** Patrons, dancers, bands, barks and ambience are built by the client from a layout file. No server entity, no packet. They have no collision, name tag or target, and quests can't count them.
- **Anyone you deal with is a server `[npc]`.** Bartenders, vendors, quest givers.
- Scenery exists only while you are near the building (`_near_rooms`), is hidden when the building isn't drawn, is capped at 20 a venue, and runs its state on a timer of about 2 Hz, with no `_process` per person. Engine-side `AnimationPlayer`s do the motion, at the existing reduced rates beyond 20 m or so.

Patrons differ between players in nothing that matters: the layout is fixed and any timed change is seeded from the wall clock, as the songs already are.

## 3. Plan

Sizes: S = up to about 150 lines or a data-only change, M = 150 to 500, L = more.

### Phase 1: fill the missing games (S, data only)

- A Sabacc table wherever there is none: all 17 cantinas, the 3 military sheds and the 20 hotels. The service needs no model of its own; each one needs a spot picked beside a table in the room (that every one of these rooms has a table in its mesh is unchecked).
- Names decide who can play whom (read in `server_sabacc.cpp`): a player waiting at a table can be taken on by anyone on the planet at a table of the same name, however far apart. Tatooine's five tables are all "Sabacc Table", so they are one pool today. Default: keep the shared name, so that few players online still find each other. A name per town would make an opponent always someone in the room (decision 9).
- Slots and roulette wherever there is none: a machine or wheel where Galaxies put one, else one of ours (section 4).
- Files: the town inis in `game/hubs`. Wait for the sessions that have these files dirty.
- Test: `swbfo_hub_audit --planet <name>`; walk up to each table in a hosted solo game.

### Phase 2: seated and standing patrons, and the room's sound (M)

The cheapest large win: one layout file fills all 17 cantinas.

- New `game/rendering/cantina_life.gd` and `game/cantinas/cantina.ini`: spots in the building's own coordinates (seat or stand, facing), and per skin a list of looks already used in those towns. Models come from the planet's `_city/people`, loaded on a worker as people are now.
- Play `amb_cantina_medium_lp.wav` while inside (`audio/world_audio.gd` or from `cantina_life.gd`).
- Pairs and groups face each other and now and then laugh, nod, shrug or gesture, using the emotes already exported. An argument is two facing patrons trading point_accusingly, shake_head_no and shakefist.
- A small dev tool turns a spot you stand on into building coordinates.
- Files: the two new ones, `scenes/game_session.gd` (one hook), `rendering/swg_city.gd` if the hook goes there.
- Test: a headless `game/tests/cantina_life_test.gd` (spawns on entering, frees on leaving, cap, every look has a model); `game/tools/perf_probe.gd` inside Mos Eisley before and after; screenshots on the second monitor.

### Phase 3: drinking and the dance floor (M)

- `swgtool export-species --social`: one `<species>_social.gltf` per species with the drink, eat, table-sitting, drunk and dance clips above, borrowed as the emotes are. A file of its own keeps the species files small and avoids re-exporting every town.
- Patrons drink at tables and the bar.
- NPC dancers on the floor before the stage, changing dance every half minute or so. In the Mos Eisley cantina that is about `3421 -4821`, height 4.1.
- A player performing in the room: nearby patrons turn to watch and applaud now and then (`GigAudience`'s clips); for a Dancer, one or two NPCs join the floor. Client-only, read from the field's `performers`. NPCs give no Inspiration, tips or gig listeners.
- Files: `tools/swgtool/main.cpp`, `tools/swg/body_clips.{h,cpp}`, `tools/assets/rebuild_imported_assets.py`, `cantina_life.gd`, the layout.
- Test: the exporter's unit test; a headless test that feeds a fake performer; in game with a second client dancing.

### Phase 4: house bands (M)

- Musicians on the stage, playing while the cantina music plays, each with its instrument loop. The music player already knows the piece, so no new audio.
- Holding an instrument on a town person's model is new: `_show_instrument` lives in `soldier.gd` and has to be shared. Whether the people exports have the hold point is unchecked.
- Mos Eisley: Figrin D'an's Biths. Jabba's Palace: Max Rebo, Sy Snootles, Droopy McCool, with dancers before the throne (their own skeletons; that `export-people` draws them is unchecked).
- Elsewhere: a different band of two to four per planet. A town without a band keeps a quiet room.
- A player Musician in the room: the house band stops and listens.
- Files: `cantina_life.gd`, `soldier.gd`, layouts, `tools/swgtool` if a model needs it.
- Test: headless (band on with cantina context, off with a player playing); by ear in game.

### Phase 5: bartenders and small vendors (S to M)

These are server `[npc]`s, so they can be clicked.

- One bartender per cantina behind the bar, with a wiping or idle motion and barks. Wuher at Mos Eisley, the robot bartender in one or two cantinas, local looks elsewhere.
- What they sell: nothing new. Food and drink are the Chef's trade, vendors sell basics only, and each thing has one source. A bartender may be a `junk_dealer` (buying only, as far as this audit read it), which gives a reason to walk in without adding a source.
- No curio or decor stall (decor is not sold), and no cosmetics.
- Small "unique vendors" are better as a service in a new spot than as new stock: a junk dealer in a back room, a Sabacc regular who plays the house game with a line of his own.
- Barks: client-only lines in the layout file keyed by the NPC's name, shown with the existing chat bubbles, not in the chat log. At most one bubble in a room every 15 seconds or so.
- Files: town inis, layout file, `cantina_life.gd`, `chat_bubbles.gd`.
- Test: hub audit; bark timing in the headless test.

### Phase 6: odd regulars and tiny quests (M, data and writing)

- One or two recurring characters per planet, in the same alcove every time, each with two or three lines. Some travel: the same gambler turns up at a cantina on the next planet and says so.
- Tiny quests with existing step kinds (talk, emote at, deliver, go): buy peace between two arguing patrons, /applaud a nervous musician, take a message to the next town's bartender.
- Found by written breadcrumbs from the bartender; never auto-started.
- Reward: small credits, experience and town reputation, once per character. No items.
- Files: `<planet>_quests.ini`, town inis.
- Test: `swbfo_hub_audit --quests`; play each chain once.

### Phase 7: hotels, Despots, sheds and player cities (M)

- A casino layout for each of the three hotel models and the Despot: players at idle slot machines (leaving the wired ones free), card players, a lounge act in the Tatooine hotels' music room. The wired games stay clear of scenery.
- Military sheds: a few off-duty troopers, quiet, no band.
- Player city cantinas: their own layout for the placed structure; more patrons while a player performs.
- Towns with no venue get nothing here. New buildings there are a separate question.
- Files: layouts, `cantina_life.gd`.
- Test: as phase 2.

### Personality

The layout is shared, so the difference comes from the cast, the band, the lines and how full it is.

| Where | Flavour | Cast and extras |
|---|---|---|
| Mos Eisley | Crowded, rough | Wuher, the Biths, Aqualish and Rodians, a Jawa underfoot, arguments |
| Wayfar, Mos Espa | Caravan and racing crowd | Drovers, pit crews, talk of the road and the races |
| Bestine | Official town, subdued | Imperial clerks off shift, few aliens, hushed lines |
| Theed, Kaadara | Genteel | Nobles and artists, seated, a small quiet band, no fights |
| Keren, Moenia | Traders; swamp edge and underworld | Bothans and traders; Borvo's people keep to themselves in Moenia |
| Coronet, Tyrena | Busy port, CorSec in the corner | Smugglers, dockers, a loud floor |
| Kor Vella, Doaba Guerfel, Bela Vistal, Vreni Island | Country locals, half full | Regulars who greet each other; Vreni is sleepy |
| Dearic, Nashal | Frontier mining | Miners, drinking more than dancing |
| Nym's Stronghold | Pirates' den | Loud, armed, cards, brawls in words |
| Military sheds | Mess hall | Troopers in the town's faction looks |
| Jabba's Palace | Court | Band, dancers, hangers-on |

Each town needs its own species mix, band and about six lines of talk.

## 4. Pilot: Mos Eisley cantina

It is the first cantina most characters see, the most recognisable, already has a crowd of 30 outside, a vendor and a trainer inside, and its layout carries to the other 16.

Building: `tatooine.objects.json` object 1311. Room centres in ini coordinates (height 4.1): main room `3437 -4821`, stage `3415 -4827` (12 x 10 m), floor before the stage `3421 -4821`.

Pilot content: phase 1's table, about 16 patrons (seats in the alcoves, a few at the bar), two talking pairs, one argument, two dancers, the ambient loop, then the Biths and Wuher. Move or drop the present idle "Dancer". Judge it in game before writing layouts for anything else.

*First part done (2027-01-01).* `game/rendering/cantina_life.gd` builds the patrons on each client from `game/cantinas/cantina.ini` (now `mos_eisley_cantina.ini`; spots in the building's own space, which the three cantina skins share): 9 sitting at 4 tables, two at the bar, a pair talking, a pair arguing, two dancers, one who joins in when a player dances, and the room's ambience. Those standing turn to a player performing near them and clap. You walk through them and can't click them. They're built within 45 m of the building and drawn only from inside it: about 2.5 ms a frame in the debug editor. The south alcove has a Sabacc table and the idle "Dancer" is gone. The dances are bowie, `tatooine_jazz` and jazz1. `game/tests/cantina_life_test.gd`.

*Second part done (2027-01-01).* Figrin D'an and three Biths play on the stage while the cantina's music plays, and stop for a player who performs. Wuher tends the bar. Some patrons, sitting and standing, hold a glass and sip from it: Galaxies' own drinking clips, exported as `<species>_social.gltf` (`swgtool export-species --social`). Spots moved so that more people are in sight of the way in; 20 are built at most, all of them still scenery. Cost measured at 1.8 to 2.5 ms a frame in the debug editor. The main room is dim because of its own lights, which are as dark on players and the server's people. The owner wants it dim, as in Episode IV. To judge before the other cantinas: the sound by ear.

*Third part done (2027-01-01).* A performer has a pool of colored light on the floor round them, and fights light the rooms too: see "Moving lights in rooms" and "A performer's pool of light" in docs/LIGHTING.md.

*Dimmer (2027-01-01, admin report 401).* In game the main room was lit flat and bright: Galaxies' own even fill. The three cantinas are dim now, lit by the bar's lights under its canopy, the round lamps on the walls (each with a halo and a pool of light) and the alcoves' lamps and small wall lights; corners far from any of them are dark. The stage has a lamp over the band. Set in `game/cantinas/lighting.ini` (see "Dim rooms" in docs/LIGHTING.md); another building takes a section there.

### The other venues

*Done 2027-01-01 (the owner: "now bring the other cantinas to life too").* 45 venues have people, 660 in all, 5 to 20 each: the 17 cantinas, 23 hotels, both Lucky Despots and the 3 military messes. (Jabba's Palace followed: below.) Player cities' cantinas don't yet.

- A file a venue, its people chosen for its town (the table in section 3), with a barman and a band (the messes have neither), and lines of its own: about one every 13 to 22 seconds near you, in a chat bubble over whoever says it, never in the chat log. Groups talk in turns.
- Places are named once a kind of building (`plans/`): cantina, hotel, mess. The hotels Galaxies furnished (Tatooine's three, Nym's) and the Despots use its own chairs and couches.
- New: people at the gaming machines, and droids and waiters that walk a route.
- Four tables always stand in a cantina and seven in an unfurnished hotel, each with a lantern and its light.
- Hotels, Despots and messes are dim as the cantinas are. The hotels had no light fittings, so lamps of Galaxies' stand on the bar and by the walls.
- The cantinas' music plays in any venue with a band.
- A Sabacc table in every one of the 45 that had none (39), all in the planet's pool as decided (decisions 1 and 9).

*Jabba's court and the robot bartender, done 2027-01-01 (the owner: "do: Jabba's Palace with Max Rebo's band, the robot bartender").*

- The throne room (`game/cantinas/jabbas_palace.ini`): Max Rebo at his organ, Sy Snootles and Droopy McCool at the top of the steps, Oola on the grate, Greeata and a Twi'lek dancing, Salacious Crumb on the dais, two Gamorreans, hangers-on with lines, a drinks astromech and a B'omarr monk pacing behind the arches. 20 people.
- Jabba lay on the floor before his dais: he's on it now, Bib Fortuna beside it (`game/hubs/wayfar.ini`).
- Only the throne room is dim (docs/LIGHTING.md, "Dim rooms").
- The robot bartender tends the bar in the hotels of Coronet, Nashal, Theed (east) and Bestine, and in Mos Entha's Lucky Despot. It sells nothing, like the other barmen.
- `swgtool export-people` 10: a body whose skeleton has no clips of its own moves by the table its appearance names. Ephant Mon, the Gungans, IG-88, the Dark Troopers and the LE repair droids stood in their bind pose before. Probe droids and the bartender idle.

*Every game in every venue, done 2027-01-01 (the owner: "did we only add sabacc tables to cantinas, as in we missed roulette, slots, and arcade?").* Decision 2's default had left them to the hotels.

- The 16 cantinas that had only Sabacc have a roulette wheel, a slot machine and a Brickbreaker cabinet in the fifth alcove, which was empty in all of them, with one or more regulars at most. The machines are Galaxies' own models, the ones in its hotels (`[machines]` in `game/cantinas/plans/cantina.ini`); you walk through them, as through the scenery's tables.
- The 3 messes have a slot machine and a cabinet beside their Sabacc table. A wheel is 1.8 m across and fits none of their rooms without standing in a doorway.
- Jabba's Palace has all four: the machines along the wall behind the arches, Sabacc at the table by them.
- Chat bubbles are drawn under the HUD and the screens: the people at a wheel talked over the game being played.

*The regulars, done 2027-01-01 (the owner: "do the Mos Eisley regulars and the Mos Espa pair").* Galaxies' own bodies, their colours fixed (`colors`), in place of unnamed patrons, since both cantinas were at 20 people.

- Mos Eisley: Brea and Senni Tonnika talking by the bar, BoShek at it, and Muftak the Talz at a table, looking for Kabe.
- Mos Espa: Kitster Banai at the bar. Wald was in the game already, a quest giver in Watto's shop drawn as an unnamed Rodian; he has his own body there now (`game/hubs/mos_espa.ini`, `people_looks.ini`), and Kitster sends you to him.

*The rest of them, done 2027-01-01 (the owner: "ok do all the rest").* Talon Karrde, a Gotal and an Arcona are in Mos Eisley's, a Nautolan in Kaadara's. Kaadara's hotel has Galaxies' nine murder mystery guests, at a dinner party that has lost its host. 4-LOM, the RA-7 droids, Maul's probe droid and the Life Day Wookiees are the server's people, clickable ([THEMEPARKS.md](THEMEPARKS.md), T11).

Left: player cities' cantinas, small quests.

## 5. Decisions for the owner

| # | Question | Recommended default |
|---|---|---|
| 1 | Sabacc in every cantina, shed and hotel without it? | Yes. It adds places to earn town reputation through emblems; the daily taper limits it. |
| 2 | Slots and roulette in cantinas that have no machine models, by placing props? | Yes (the owner, 2027-01-01). Done; see section 4. |
| 3 | Scenery patrons that you can walk through and can't click? | Yes. It costs the server nothing. |
| 4 | Do bartenders sell anything? | Nothing new. Junk buying only. |
| 5 | Should NPC listeners count toward an Entertainer's Inspiration, tips or gig pay? | No. Only players. |
| 6 | Film characters where? | Figrin D'an in Mos Eisley only, Max Rebo's band at Jabba's Palace, unnamed bands elsewhere. |
| 7 | Tiny quest rewards? | Small credits, experience and reputation, once. No items. |
| 8 | Towns with no venue? | Leave them for now. Endor and Dathomir have nowhere Galaxies put a cantina. |
| 9 | Sabacc opponents from the whole planet, or only the same room? | The whole planet, as Tatooine is now. |

## 6. Not checked

- Indoor NPC routes, and props placed indoors.
- That `export-people` draws the named Galaxies NPCs, and that borrowed social clips fit the non-human town models (`GigAudience` already skips bodies they don't fit).
- The bytes a patron would add to a snapshot, and the frame cost of 20 scenery patrons.
