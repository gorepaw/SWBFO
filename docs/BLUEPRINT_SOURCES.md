# Blueprint sources

Where blueprints, Dye Formulas and other collectibles come from, and how rare the open world's finds are. The owner's calls of 2026-12-21:

- Fewer schematics known by default, so a beginner's workbench isn't buried under cosmetic variants. They move to drops and city quartermasters.
- Every item has one source.
- Blues and purples are rarer. Weapon, armor and decor blueprints and the finer Sabacc cards are extremely rare drops.

`core/tests/sources_test.cpp` holds the rules. `sources_test --report` prints the full audit as markdown: schematics by profession, every blueprint's seller and drops, every quartermaster's ware count, the open world's rare lines, and every collectible's sources.

## One source per item

**Sources** (`sources_test`):

- **Drops:** the open world's and the dungeons' loot tables (`game/hubs/**/*_loot.ini` `Rare` lines), plus the hub's own rolls for finer Sabacc cards, instruments, jewelry and Force garb blueprints. All drops count as one source, so a card that drops in the open world and in a dungeon is fine.
- **Each quartermaster:** a town's, a guild's, a war faction's, and Heroism tokens. Each one counts as a separate source.
- **Quests:** quest rewards.
- **Gear vendors** and the bazaar's general store (`gear_vendor_sells`).
- **What everyone knows:** a schematic that needs no blueprint.

**Not sources:**

- Crafting an item from its blueprint. Only the blueprint counts.
- Gear a foe carries in its gear pool (a crafter's goods).
- Getting Started's gifts (the fighter chassis you pick, the starter side deck, the Slitherhorn from the performer quest). A new player gets them once and can't ask again, so the item's only other seller stays as a backup.

**What the rule covers:** blueprints, Dye Formulas, Sabacc cards, instruments, jewelry, bodysuits, ship chassis, and decor or deeds with no schematic.

**`sources_test` fails when:**

- one of those items has two sources;
- a blueprint schematic isn't taught by exactly one blueprint, or a schematic everyone knows is taught by one;
- a quartermaster sells finished gear whose blueprint it doesn't sell.

**How each duplicate was resolved.** Before: 187 items had two or more sources. After: none.

| Items | Was | Now |
|---|---|---|
| 117 blueprints | quartermaster and drop | **20 drop only:** the city ones at Revered or Exalted (16 and 4). **97 quartermaster only:** every city one at Neutral to Honored, every guild and war-faction one, and a town's last reward at Honored or higher (the Lightning Beam, Sith Sword, Adventurer Rifle and Beam Rifle). Their drop lines are gone, the dungeons' included. |
| 24 Dye Formulas | quartermaster(s) and drop | **7 neutral shades drop only:** white, ash, charcoal, black, sand, brown and umber. **17 colors from one quartermaster each** (10 cities, 8 war factions; olive is the Rebellion's). Swamp Teal is Moenia's only, Violet the Dathomir Trade Outpost's only. 11 town offers removed. |
| 27 Sabacc cards | two or three quartermasters each | One quartermaster each (27 sellers, one card each). The graded copies only drop, as before. |
| 4 bodysuits (Alliance Pilot, Fleet Trooper, Imperial Pilot, AT-AT Driver) | faction quartermaster and themepark quest | Quest only (`CostFactionPoints = 0`). |
| 10 Kashyyyk trophies | gear vendor and drop | Drop only. Gear vendors no longer sell decor: 248 pieces left their lists (`gear_vendor_sells`). |
| 4 fighter chassis, the Slitherhorn | faction quartermaster or gear vendor, and a Getting Started gift | Unchanged: the gift isn't a source (above). |

A quartermaster sells finished, Standard gear only beside a blueprint it sells (`ItemDef::sold_with_blueprint`). A blueprint that only drops (`Drop = yes`, `ItemDef::drop_only`) has no seller for its gear either. Quartermasters sell 310 pieces of finished gear, down from 349. The other 39 are now only crafted, from blueprints that only drop.

**Quartermaster wares** (blueprints, offers and finished gear, from `--report`):

| Quartermaster | Before | After |
|---|---|---|
| Coronet | 31 | 30 |
| Theed | 30 | 21 |
| Endor Smuggler Outpost | 33 | 24 |
| Dathomir Trade Outpost | 29 | 25 |
| Mos Eisley | 23 | 19 |
| Dantooine Agro Outpost | 20 | 18 |
| Empire | 98 | 96 |
| Rebellion | 105 | 103 |

The new style sets (below) added one or two blueprints to nine towns. Every town still sells something (`hub_test`).

## Fewer schematics known by default

Known at level 1, and learned by level, without a blueprint:

| Profession | Before | After | Blueprints, before → after |
|---|---|---|---|
| Architect | 72 + 203 | 27 + 108 | 170 → 310 |
| Tailor | 66 + 108 | 17 + 25 | 135 → 267 |
| Armorsmith | 24 + 3 | 24 + 3 | 118 |
| Weaponsmith | 11 + 8 | 11 + 8 | 239 |
| Shipwright | 9 + 8 | 9 + 8 | 4 |
| Droid Engineer | 4 + 11 | 4 + 11 | 4 |
| Bio-Engineer | 1 + 6 | 1 + 6 | 4 |
| Chef | 1 + 3 | 1 + 3 | 4 |
| Doctor | 2 + 4 | 2 + 4 | 0 |

**Architect's furniture:** 224 known → 84. The Architect keeps:

- the plain set and the toolchests;
- one of each kind of lamp and one data terminal;
- the metal chairs, one rug, two streetlamps, one art piece and one technical console;
- the microphone and the tanning hide;
- every piece with a distinct name of its own, the fountains and statues;
- the network and vendor terminals (the core industry).

Houses, guild halls, tents, harvesters, generators and camp kits are unchanged.

**Tailor's everyday clothing:** 167 known → 35. The Tailor keeps:

- the starter clothes, the species starters included;
- one plain piece per slot: shirt, trousers, skirt, shoes, gloves, belt, bandolier, hat, jacket, vest, dress and backpack, plus the tribal backpack and the Rebel jacket;
- all 14 pieces of trade garb.

Medical Garb, modules and Force garb are unchanged.

**What moved:** the Style 2s, colors and patterns of the same furniture and clothing became style sets: one blueprint per themed set (`Grandfather = yes`):

| Style set | Pieces | Source |
|---|---|---|
| Elegant Furnishings | 9 | Theed, Friendly |
| Modern Furnishings | 23 | Coronet, Friendly |
| Technical Furnishings | 8 | Kor Vella, Friendly |
| Woven Rugs | 15 | Mos Entha, Friendly |
| Streetlamp Colours | 15 | Tyrena, Friendly |
| Formal Wear | 22 | Theed, Friendly |
| Workwear | 17 | Kor Vella, Friendly |
| Desert Wear | 11 | Bestine, Friendly |
| Cold Weather Wear | 8 | Deeja Peak, Friendly |
| Military Surplus | 15 | Rori Rebel Outpost, Friendly |
| Spacer Fashions | 13 | Lok Scrapyard Landing, Friendly |
| Rustic Furniture | 9 | drop |
| Lamp Styles | 25 | drop |
| Household Furniture Styles | 23 | drop |
| Terminal Styles | 8 | drop |
| Art Pieces | 5 | drop |
| Casual Wear | 18 | drop |
| Outlaw's Leathers | 22 | drop |
| Traveller's Robes | 4 | drop |
| Expedition Packs | 2 | drop |

Each drop set is in 10 humanoid open-world tables at 0.01% a kill (`game/items/blueprint_drops.ini`). Any schematic a catalog blueprint teaches is hidden until learned, whether or not its family says `BlueprintMatch` (`CraftingBook::parse_schematics`).

**Players keep what they could make:**

- A learned blueprint is never taken away: the server loads every id in `character_extras` "blueprints" as it is.
- On a character's first login after this change, they learn every schematic of a `Grandfather = yes` blueprint for a profession they have experience in, up to their level in it (`grandfathered_schematics`, crafting.h). A level-40 Tailor keeps the moved clothing up to level 40; someone with no Architect experience gets no furniture.
- This happens once, marked by the character extra `blueprints_grandfathered_20261221`.

**The opposite problem (too few defaults):**

- **Bio-Engineer:** its five mounts were all level 40. They are now spread out: eopie 10, bantha 20, dewback 30, the other mounts 40, karthas cliff jumper 50 (`schematics.ini`).
- **Chef** (4 meals) and **Doctor** (6 medicines, no blueprints) are thin. Filling them out needs new items, so they're left as they are.
- **Droid Engineer** and **Shipwright** have a short list that grows by level. That's fine.

## Rarer drops

Odds are a kill's chance in the open world: the mean over the 254 open-world tables, from the tables' own rolls (`sources_test --report`). Dungeon tables, dungeon guaranteed rewards, group loot and quest rewards are unchanged.

| What | Before | After |
|---|---|---|
| A blue item (Fine) | 2.794% | 1.101% |
| A purple item (Exceptional) | 0.282% | 0.069% |
| Any weapon blueprint | 1.016% (482 lines, 0.1–1.2% each) | 0.0020% (26 lines, 0.007–0.027% each) |
| Any armor blueprint | 0.061% (39 lines, 0.2–0.8%) | 0.0003% (3 lines, 0.013–0.027%) |
| Any decor blueprint | 0.025% (38 lines, 0.15–0.3%) | 0.0020% (51 lines, 0.01–0.02%) |
| Silvered Sabacc card (table lines) | 0.27% (0.5–1% a line) | 0.027% (0.05–0.1%) |
| Gilded Sabacc card (table lines) | 0.054% (0.1–0.2%) | 0.0054% (0.01–0.02%) |
| Prismatic Sabacc card (table lines) | 0.010% (0.03–0.06%) | 0.0010% (0.003–0.006%) |
| Finer Sabacc card (hub roll, a humanoid at level 10 / 50 / 90) | 3.6% / 6.5% / 9.3% | 0.17% / 0.27% / 0.38% |
| Instrument (hub roll, the same) | 0.50% / 0.94% / 1.39% | 0.18% / 0.32% / 0.47% |
| Any Dye Formula | 2.39% | 0.46% |
| Finished decor (tanning hides, trophies) | 0.113% | 0.028% |

**How:**

- **Gear grades:** every open-world table's `GearGrades` keeps 0.4 of its Fine weight and a quarter of its Exceptional weight. The rest goes to Standard: `30 55 15 0` is now `30 64 6 0`, the Desert Demons' `10 65 20 5` is now `10 80.75 8 1.25`.
- **Blueprints:** a drop-only blueprint's open-world lines are a fifteenth of what they were.
- **Graded Sabacc cards:** table lines are a tenth of what they were. The hub's roll (`sabacc_drop_chance`) is 0.15% at level 1 to 0.4% at the top (was 3% to 10%). The Gilded and Prismatic shares are unchanged.
- **Instruments:** `instrument_drop_chance` is 0.15% to 0.5% (was 0.4% to 1.5%).
- **Neutral Dye Formulas:** lines are a quarter of what they were. The colors' lines are gone (one quartermaster each).
- **Finished decor:** lines are a quarter of what they were.
- **Unchanged:** Force garb blueprints (about 2% a Force user's kill, the owner's earlier decision) and jewelry.

`sources_test` holds the ceilings:

- an open-world blueprint line 0.04% at most, and only a drop-only or Force garb blueprint;
- a graded card line 0.1% at most;
- mean blue under 1.5% and purple under 0.1%;
- the hub's finer card roll at most 0.2% at level 1 and 0.5% at the top;
- an instrument at most 0.5%.

ASSUMPTION: every rate and set here is a starting point, to tune in play.
