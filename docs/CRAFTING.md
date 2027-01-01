# Crafting

What crafters make, and how, next to the equipment in the item catalog. The
gathering and one-step crafting loop (resources, the Material Vault, presets,
batches, artisan terminal orders, salvage) is in [PROFESSIONS.md](PROFESSIONS.md); this
covers what gets made: schematics for the whole catalog, Mk tiers, modules
and dyes.

## Who makes what ✅

| Equipment | Crafter | Station | From |
|---|---|---|---|
| Weapons: pistols, carbines, rifles, scatterguns, sniper rifles, melee, two-handed melee, beams and flamers, heavy weapons | Weaponsmith | Weapon & Droid | every neutral weapon |
| Grenades, mines and utility shots | Weaponsmith | Weapon & Droid | the auto laser trap waits for the scout rework |
| Ammunition, weapon modules | Weaponsmith | Weapon & Droid | hand-written schematics |
| Armor | Armorsmith | Armor & Clothing | the sets armorsmiths make in Galaxies (below) |
| Deflector Shields, armor and shield modules | Armorsmith | Armor & Clothing | every neutral shield |
| Clothing | Tailor | Armor & Clothing | Galaxies' clothing (below) |
| Speeders, ship parts | Shipwright | Structure & Machinery | bikes and swoops (1), landspeeders (25), the BARC (50); ship parts at any Mk up to the crafter's (1), their variants (50) |
| Mounts, bio modules | Bio-Engineer | Food & Chemical | every mount |
| Creature eggs | Bio-Engineer | Food & Chemical (its Gene Lab tab) | the DNA samples carried; hatched at the Gene Lab (admin report 250), from the datapad's Lab or with the egg's Use button |
| Droids and droid modules | Droid Engineer | Weapon & Droid | a schematic for every chassis and module (Droids, below); registered from the datapad's Lab |
| Food, medicine, camp kits, droid parts | Chef, Doctor, Architect, Droid Engineer | their own | hand-written schematics |

Not crafted:

- **Faction issue:** the marine set and its Rebel chest plate; faction shields. These come from their quartermasters. Faction weapons and armor sets are the exception. A faction quartermaster sells every faction weapon's blueprint, Galaxies' and Battlefront II's ([WEAPONS.md](WEAPONS.md), Battlefront II's weapons), and weaponsmiths make them (it sells each finished too, Standard: City quartermasters, Finished gear); every weapon family's schematics are made for all five factions. Likewise the Imperial quartermaster sells the blueprints of the Empire's three trooper sets (Stormtrooper, Scout Trooper, Shock Trooper), the Rebel quartermaster those of the Rebels' two (Battle, Assault), not their pieces, and armorsmiths make them (below).
- **The Katarn:** quartermasters sell it in their paint ([ARMOR.md](ARMOR.md), Paint).
- **Bodysuits:** cosmetic only, from quartermasters.
- **Species looks:** not items at all.

**Crafted armor sets:**

| Class | Sets |
|---|---|
| Light | Padded (basic), Tantel (Mos Espa), Mabari Armorweave (Keren), Ubese (Coronet), Nomad Marauder (Endor Smuggler Outpost), Scout Trooper (Empire QM), Rebel Marine (Rebellion QM) |
| Medium | Bone (basic), Katarn (Dearic), R.I.S. (Dantooine Agro Outpost), Raider Marauder (Endor Research Outpost), Stormtrooper (Empire QM), Rebel Battle (Rebellion QM) |
| Heavy | Chitin (basic), Bounty Hunter (Jabba QM), Warlord Marauder (Endor drop), Shock Trooper (Empire QM), Rebel Assault (Rebellion QM), Mandalorian (Endor DWB Forges/drops), Composite (endgame drop: [ARMOR.md](ARMOR.md)) |

## Schematics ✅

`game/crafting/schematics.ini` has two kinds of entries.

**Hand-written `[schematic]`s** cover:

- ammunition, among it **Standard Tibanna Cells** (`sch_ammo_tibanna_standard`): any Weaponsmith from level 1, 2 gas and 1 mineral for 200 rounds (Ammo Press doubles it), 224 experience (bug report 190's halved 28, x8 since the Pace went into the numbers), no modules; conductivity (60%) and quality (40%) weigh the grade. Bought instead, they're 25 credits for 100 from gear vendors and the bazaar's General Store, so a craft's 200 rounds are worth 50 credits. Without standard rounds equipped, standard guns fall back to infinite backup power at 80% damage; BF2 ammo droids grant +50 Standard Tibanna Cells per recharge up to 200 held (in addition to tactical recharge);
- modules;
- food, medicine, camp kits and droid parts;
- the first few weapons, whose ids tests and presets use.

**`[family]` sections** make the rest. Each family makes one schematic for every catalog item it matches:

- **Matching:**
  - `Kind`, then any of `Archetype`, `ArmorClass` or `ItemSlot`.
  - ids that match `Match` globs and not `Exclude` globs.
  - `Faction`: `neutral` unless the family says otherwise.
- **Precedence:** an item that a `[schematic]` (or an earlier family) already makes keeps that schematic.
- **The schematic it makes:**
  - id `sch_<item id>`, named after the item, filed under the family's `Group`;
  - the family's level, materials, weights, XP and module slots.
- **Armor costs:** with `ScaleBySlot = yes`, a piece costs its slot's share of a chest's materials, the same share as its stats (gloves cost a quarter of a chest).

The families need the catalog, which the file names in `[catalog] Path`. So a new catalog item that fits a family is craftable with no schematic written for it.

Levels:

| Group | Level |
|---|---|
| Every weapon, armor class and Deflector Shield | 1 |
| Shirts, trousers and skirts | 1 |
| Footwear, gloves, belts and hats | 5 |
| Jackets and vests | 10 |
| Speeder bikes and swoops | 1 |
| Landspeeders | 25 |
| Robes | 30 |
| Mounts | 10 to 50: eopie 10, bantha 20, dewback 30, karthas cliff jumper 50, the rest 40 |
| The BARC speeder | 50 |

Weapons and armor aren't gated by level (playnotes, 2026-11-26): what a crafter can make grows with the blueprints they buy from city quartermasters (below), not with their level. A new weaponsmith or armorsmith makes only the basics. Ammunition, modules, food, medicine and camp kits keep their levels.

ASSUMPTION: a starting point, to tune in play.

**The Workbench tab** lists the schematics you know that the station makes, those above your level dimmed. Chips filter it by profession and by type. A search box under the list's group name (2026-12-21) narrows it to the names that contain what's typed, in any case, within those chips. Escape leaves the box, and opening a station again clears it.

## Blueprints ✅

A schematic can be hidden until learned:

- **Marking:** `Blueprint = yes` on a `[schematic]` or a `[family]` (all of its schematics), or `BlueprintMatch = <id globs>` on a family (only the matching items: the exotic ones).
- **Learning:** a blueprint is a supply with `Teaches = <schematic id>, ...`. Using it from the inventory teaches them for good and spends it (an armor set's blueprint teaches every piece). Known blueprints are kept per character (`character_extras` "blueprints") and sent in `CraftingSync`.
- **Effect:** a blueprint schematic you don't know isn't listed at the workbench, and the server refuses to make it. Crafting orders never ask for one.
- **What's marked:** every weapon, armor and Deflector Shield family (and the hand-written EE-3 and Energy Deflector) is `Blueprint = yes`, but a basic item's schematic never is (below). So are the Architect's and Tailor's cosmetic variants (2026-12-21, [BLUEPRINT_SOURCES.md](BLUEPRINT_SOURCES.md): their style sets). Any schematic a catalog blueprint teaches is hidden, whatever its family says. Everything else (ammunition, modules, plain clothing, consumables, speeders, mounts, the jump pack) is open as before.
- **Where blueprints come from:** each from one place ([BLUEPRINT_SOURCES.md](BLUEPRINT_SOURCES.md)): a quartermaster (below), a quest, or drops. A `Drop = yes` `[blueprint]` (`game/items/blueprint_drops.ini`, Force garb's in `tailor_garb.ini`) has no seller and drops extremely rarely.

### The basics

One item in each crafting group stays craftable from level 1 by anyone holding the licence. They're listed in `game/items/city_quartermasters.ini` (`[basic] Items = <id globs>`, `ItemDef::basic`):

| Group | Basic |
|---|---|
| Pistols | CDEF Pistol (swapped from D-18 on 2026-12-27) |
| Carbines | Laser Carbine |
| Rifles | Light Laser Rifle |
| Scatterguns | Underslung Scattergun (swapped from Spraystick on 2026-12-27) |
| Sniper Rifles | DLT-20A Longblaster |
| Melee Weapons | Vibroblade |
| Two-Handed Melee | Metal Staff |
| Beams & Flamers | Flame Thrower |
| Heavy Weapons | Rocket Launcher (the PLX-1 is the Republic's, from 2026-12-24) |
| Grenades & Mines | C-22 Frag Detonator |
| Light Armor | Padded |
| Medium Armor | Bone |
| Heavy Armor | Chitin |
| Deflector Shields | Personal Shield Generator |
| Ammunition | Standard Tibanna Cells (bug report 189: needed again, so the General Store sells them; never a blueprint) |

Where they're bought:

- **Gear vendors** sell the basics, and no weapon, armor or shield a city blueprint teaches (those are crafters'). What no crafter makes, like the Katarn, they still sell, and supplies, ammunition and modules as before (`gear_vendor_sells`). No decor (2026-12-21): the Kashyyyk trophies only drop.
- **The bazaar's general store:** every bazaar terminal always lists the basics, sold by "Galactic Supply" at their vendor price. It never sells out and pays nobody, and its sales aren't counted in price trends. Its listings aren't saved; their ids start at `general_store_listing_base`. A player listing one for less sells first. It's a stopgap until there are enough players posting goods.

ASSUMPTION: the picks are the plainest, cheapest generic item of each group (the starter schematics where one existed). Change them in that one file.

## City quartermasters ✅

Every town has a reputation and a quartermaster: the 10 planet hubs and their 34 towns, Ewok villages and outposts included.

**Reputation:**

- Kept with the factions' (`faction_reputation`), keyed `town:<id>`. A town's id is its hub or town file's stem (`anchorhead`, `lok_imperial_outpost`).
- Same seven standings as the factions (Hated to Exalted, Friendly at 3000).
- Nothing lowers it yet.
- The quest log's Standing tab lists it under City Reputation, after the guild factions (bug report 235). It shows every town you have any standing with, plus the town you're standing in even at 0, grouped by planet and sorted by planet, then town. The tab scrolls. The client reads town names and planets from `game/hubs` (`ui/city_towns.gd`, the same files `load_hub` reads). The values come with the rest of the standing in the inventory sync, so no protocol change was needed.

**How it's earned:**

| Source | Town | Amount |
|---|---|---|
| A quest | the town nearest its giver | 150 + 50 x its level |
| A mission | the town nearest its target (its lair or camp) | 75 + 15 x its level |
| A profession terminal's job | the town of the terminal that offered it | 60 |
| Faction Points given to its quartermaster | the quartermaster's town | 100 a 100 FP |

The server knows each planet's towns (`GameServer::set_towns`, `town_at`: the nearest by its edge).

ASSUMPTION: the amounts are a starting point, to tune in play. A town's quest chain earns most of Friendly; missions do the rest.

**The quartermaster:**

- A `[quartermaster]` with no `Faction` in a town's file is that town's (`Quartermaster::town`, `town_name`).
- It sells only the town's blueprints, for credits, each at a standing with the town (`buy_city_blueprint`), and the town's `[offer]`s: the same, for something else (Town or Group, Rank, Items, Cost: by default the item's credits, else a look's at that standing, `city_offer_cost`: what a blueprint cost before 2026-12-28, 800 to 20,000). Four towns sell Battlefront's natives' bodysuits so ([ARMOR.md](ARMOR.md), Bodysuits); `[sabacc_offer]` is the Sabacc cards' kind of it. No town sells finished decor or deeds ([HOUSING.md](HOUSING.md), Architect sourcing rework): Architects learn generic furniture and the core industry (harvesters, generators, terminals) by level, and a town sells Architect blueprints only for what belongs to it (furniture named for it, its planet's house styles, a themed set, a factory and its station).
- A faction quartermaster (`Faction = empire`) sells, besides its faction's gear, the `[blueprint]`s with that `Faction`, for Faction Points at a standing with the faction (its Requisitions screen has a Blueprints tab). The Imperial quartermaster's are the three trooper sets', whole, at Honored: Stormtrooper Armor 1,500 FP, Scout Trooper and Shock Trooper Armor 1,300 FP. The Rebel quartermaster's are Rebel Marine (light), Rebel Battle (medium) and Rebel Assault (heavy), at Honored, 1,200 FP each. The Republic's and the Separatists' have none: Katarn's blueprint is sold at Dearic on Talus. Their finished Standard pieces are sold beside the blueprints.
- Weapons: every faction weapon's blueprint is at its faction's quartermaster (`game/items/bf2_weapons.ini`): standard issue at Friendly or Honored (200 to 700 FP), Battlefront II's award weapons at Revered (1,200 FP) and its heroes' at Exalted (2,000 FP). The Galaxies faction weapons (the E-11, DC-15, E-5, DL-44 and the rest) left the vendors for these. Gadgets (detpacks, turrets, droids, dispensers, repair tools, the cloak) are made from Grenades & Mines.
- Guild factions have quartermasters too (Jabba's, the swoop racers', the RSF's: [LEGACY.md](LEGACY.md), Guild factions). A `[quartermaster]` with `Group =` sells the `[blueprint]`s with that `Group` (not a `Town`), for standing with the group (`group:<id>`); six blueprints moved to them from Tatooine's towns and Theed.
- Each stands 3 m to the right of the town's quest giver (or its bazaar terminal, where it has no quest giver), dressed like the town's crowd. Lok's Pirate Outpost and Endor's Research Outpost already had quartermasters (Jessa Tarn, Dessa Rook), so those NPCs are the city quartermasters there.
- **Finished gear** (2026-12-11): every quartermaster (a town's, a guild's, a war faction's) also sells, finished, each weapon, armor piece and Deflector Shield its blueprints teach (`ItemDef::sold_with_blueprint`, `buy_quartermaster_gear`). Not clothing (a Tailor's) or decor ([HOUSING.md](HOUSING.md)). Nobody sells what a drop-only blueprint teaches: crafters make it.
  - Always Standard (green), at the highest Mk the buyer can use, as loot drops: their level in the item's profession (a weapon's, an armor class's; a shield's: their highest), Mk V from level 50 to 59 (`quartermaster_gear_mark`). Separate Mks aren't separate items.
  - At the blueprint's standing, for credits at every quartermaster: a quarter of the blueprint's price, a set's pieces a quarter of half the set's, times `mark_scale` (Mk X twice Mk 0), to the nearest 10 (`quartermaster_gear_cost`). A war faction's blueprint is priced in Faction Points, so its gear is that figure times 50 credits (`credits_per_faction_point`). A Neutral city weapon is 1,000 Cr at Mk 0, 2,000 at Mk X; an Exalted one 25,000 to 50,000; a stormtrooper piece 9,500 Cr at Mk 0. A war faction's gear runs about 1,000 to 7,500 Cr at Friendly, 5,000 to 20,000 at Honored, 8,000 to 30,000 at Revered and 25,000 to 50,000 at Exalted (Mk 0 to Mk X). The Merchant's Haggler takes its 10% off.
  - **Faction Points or credits (the owner, 2026-12-28):** what you learn or wear as a look costs Faction Points (a war faction's blueprints, bodysuits and Dye Formulas, and standing bought with them); what you own and use costs credits. Until then a war faction's finished gear, its Sabacc emblems and the Alliance Flight Jacket cost Faction Points, and the ship chassis was a player's first big credit bill. The emblems and the jacket are now their quartermaster's own wares (`Quartermaster = yes`, `ItemDef::quartermaster_ware`): for credits, 50 a point they used to cost, and no vendor sells them. A ship chassis still costs both (SHIPS.md, Part 1), for fewer credits than before.
  - ASSUMPTION: the prices are a starting point, to tune in play. A crafter still has the better grades (Fine, Exceptional) and modules to sell.
- Its screen (both kinds of quartermaster) lists its wares from the lowest standing up (Neutral to Exalted), then by kind, each blueprint just ahead of the gear it teaches; or by name or price. Tabs by what a ware is (a blueprint's: what it teaches): Weapons, Armor, Shields, Clothing, Bodysuits and the rest, only those stocked. Under them: Both, Gear or Blueprints; a weapon's type (Pistols, Carbines, Rifles, Heavy, Melee, Grenades) or an armor's class; Hide Locked; and a search by name. Finished gear shows its name at the buyer's Mk, in green, and its tooltip its stats at that Mk. Hovering a blueprint shows what it makes. A blueprint you know is marked Learned.
- **Faction Points for standing:** every war faction's and city's quartermaster (guild factions' too) takes Faction Points in hundreds, 100 FP for 100 standing with its side or town (`ServiceRequest::donate_faction_points`, `net::fp_donation_step`). A side's standing so earned takes half off its enemy's, as all standing with a side does. Only what reaches the cap (42,999) is taken. Its screen's header has the giver: - and + step 100 (shift: 1,000), Give sends it. A neutral quartermaster (no side, no town) takes none.

**The blueprints** (`game/items/city_quartermasters.ini`):

- Each `[blueprint]` (Town, Group or Faction; Rank, optional `RequiredQuest`, Items = id globs, Name, Cost) makes an item `bp_<item id>` (a set's: `bp_armor_ubese`), named "Blueprint: <Name>" ("Blueprint: Ubese Armor"), and every screen shows it by that name. A Faction's Cost is in Faction Points, and required. When `RequiredQuest` is set (e.g. `bp_armor_bounty_hunter`, `bp_armor_katarn`, `bp_armor_ris`), buying either the blueprint or the finished gear sold beside it requires completing that quest in addition to the standing rank.
- They and the drop-only ones teach every weapon, armor set and shield that isn't a basic, each exactly once (`crafting_test` checks this). Every town sells at least one (`hub_test`).
- **One source (2026-12-21, [BLUEPRINT_SOURCES.md](BLUEPRINT_SOURCES.md)):** foes no longer drop what a quartermaster sells. The 20 city blueprints that were Revered or Exalted rewards and also dropped now only drop (`blueprint_drops.ini`): the Nightsister lance, the Mandalorian and marauder warlord sets, the Massassi lance and ink rifle, the DXR-6 and others. A town keeps its last reward at Honored or higher. Eleven style sets (themed furniture and clothing, Friendly) were added to nine towns.
- Stock is themed by place: Tusken rifles at Anchorhead, Jawa ion guns at Mos Taike, CorSec at Coronet, Trandoshan gear at Lok's Pirate Outpost, Massassi blades and the Sith sword on Yavin 4, Ewok crossbows in the Ewok villages, the marauder sets at Endor's Smuggler Outpost, Wookiee goods at Dathomir's Trade Outpost, the Nightsister lance at the Imperial Prison.
- **Cost by standing** (`city_blueprint_cost`; an armor set's is twice). Five times what it was until 2026-12-28 (800, 1,500, 4,000, 9,000 and 20,000), so a city's gear no longer undercuts a war faction's tenfold; every `[blueprint]` with its own Cost went up five times too (the guilds' gear, the Architect's deeds). The `[offer]`s (Dye Formulas, natives' bodysuits, the Meatlump pieces) didn't:

  | Standing | Credits |
  |---|---|
  | Neutral | 4,000 |
  | Friendly | 7,500 |
  | Honored | 20,000 |
  | Revered | 45,000 |
  | Exalted | 100,000 |

  A blueprint's standing follows its item's price and how exotic it is. Most towns have one at Neutral or Friendly; the frontier outposts (Yavin 4, Dathomir's Science Outpost and Imperial Prison, Dantooine's Imperial Outpost, and a few others) start at Honored or higher.

ASSUMPTION: the standings, prices and which town sells what are a starting point, to tune in play.

## Mk tiers ✅

A crafted weapon, armor piece, Deflector Shield or ship part can be made at any Mk up to its crafter's level's:

- **Ladder:** Mk I at 10 up to Mk X at 100 (`craft_max_mark`), the same tiers loot and vendors have ([DESIGN.md](DESIGN.md), Power curve).
- **Materials:** each mark costs a quarter more (`mark_material_amount`; Mk X is 3.5 times Mk 0), 15% with Efficient Tooling (`mark_cost`). Ahead of the Curve crafts one Mk past the level's (`mark_above`).
- **XP:** each mark gives 15% more (`mark_craft_xp`).
- **Workbench:** offers the highest tier first, and lowers it for a lower-level buyer.
- **No tiers:** clothing, speeders, mounts and consumables have none (`item_takes_marks`).

## Grades ✅

A crafted weapon, armor piece, Deflector Shield or piece of clothing rolls its grade ([DESIGN.md](DESIGN.md), Grades): Flawed, Standard, Fine or Exceptional. A craft never makes a Legendary item. Clothing's grade is only ever a Tailor's: worn, a piece brings stamina back 2% faster a grade above Standard, 2% slower when Flawed (`clothing_stamina_mult`); clothing that drops is Standard. A meal's is only ever a Chef's: it sets how long its Well Fed lasts (`food_grade_duration`, [Perks](PERKS.md#chef)); food that drops is Standard (`crafted_grade_only`). A structure kit's is only ever an Architect's: it scales the structure's heal and how long it stands ([Perks](PERKS.md#architect)).

- **Odds:** `CraftingBook::grade_odds` places the roll's center from Flawed (0) to Exceptional (3), and spreads it as a bell (0.75 wide). The center starts at 0.3 and goes up with:
  - **materials:** +1.2 × their score, 0 to 1 (their stats, as the schematic weighs them)
  - **crafter level:** +0.6 from level 1 to 100, and +0.15 for each Experimentation perk ([Perks](PERKS.md#gathering-and-crafting)); a Masterwork perk doubles the Exceptional odds, and an Armorsmith's Shield Specialist moves a Deflector Shield's odds a grade up (`raise_grade_odds`)
  - **modules:** +0.2 each, up to 2 (`module_grade_step`), on what still takes them (not gear: Augments, below)
  - **Experimentation Focus:** +0.8 at 100%

  A level-1 crafter on average materials makes mostly Standard (about 26% Flawed, 54% Standard, 19% Fine, 1% Exceptional). The workbench shows the four odds.
- **Gear (2026-12-22, [AUGMENTS.md](AUGMENTS.md)):** a weapon, armor piece or Deflector Shield rolls Exceptional on its own first: (0.4% + 1.2% × q) × Masterwork's 2 × √(focus's materials multiplier), at most 50%, where q = 0.7 × materials + 0.3 × level + the perks' and station's grade bonus (`gear_exceptional_base`, `gear_exceptional_step`). That's 0.8% for a new crafter to 3.5% for a master on the best materials with Masterwork, at no focus; x3.2 at full focus. Flawed, Standard and Fine share the rest on the bell above over three grades, its center stopped at 1.8 (`gear_center_cap`), so Fine tops out near 59%. Shield Specialist's grade up moves Standard and Fine up together and leaves Exceptional alone. Before, a master made 45 to 61% Exceptional at no focus and all of it at full focus.
- **Components count double (2026-12-31):** a component slot counts twice its amount in the materials' score (`component_slot_weight`), so good components show: a rifle's are 27% of its materials and 43% of its score.
- **Decor (2026-12-31):** furniture has a grade and a quality, on gear's odds ([HOUSING.md](HOUSING.md), Quality).
- **Remedies (2026-12-31):** a Performance Stim lasts, and a Droid Repair Kit mends, x0.75 / 1 / 1.25 / 1.5 by grade, as a meal lasts. A Bio Antidote leaves 25% effect resistance for 5 seconds a grade above Flawed. Bought or found, they're Standard.
- **Ammunition has no grade (2026-12-31):** its materials set how many rounds a craft makes, 20% fewer with the worst to 20% more with the best (`ammo_yield`), so every round of a kind stacks.
- **Experimentation Focus costs materials:** 0 to 100% in steps of 10, multiplying every slot's amount by up to 10 (`focus_material_mult`: 1 + 9 × focus; half the extra with Focused Experimentation, `focus_cost`), on top of the mark's (`craft_material_amount`). It starts at 0. It does nothing, and costs nothing, on an output without a grade. On gear it buys Exceptional x√m and the socket odds (Augments, below): plain crafts are the quickest way to a plain purple, full focus the cheapest way to 3 sockets. A craft's experience is multiplied by the materials it takes over the same craft at no focus, counted after rounding up and after the perks' discounts (`craft_xp_material_mult`, since 2027-01-01): one craft at 100% focus takes 10x the materials and pays 10x a plain craft's experience, so experience per material is exactly a plain craft's at the same Mk ([XP balance](XP_BALANCE.md), Crafting). The workbench's "+N XP" shows it for the Mk and focus chosen, before the level gap.
- **Batches:** each item rolls its own grade. The notice lists them ("Crafted 3x ... (1 Exceptional, 2 Fine)"), and the gear that rolled sockets ("; 1 with 2 sockets").
- **Its maker:** a crafted item carries its crafter's character id (`"crafter"` in its `color_json`); ammunition, which stacks with any of its kind, doesn't. Only your own crafts count toward your crafting orders and supply runs, and breaking down your own craft pays the 10% floor of Salvaging experience ([XP balance](XP_BALANCE.md), Part 6). What a vendor or quartermaster sells carries `"bought"`, and breaking it down pays the floor too.
- **Several at once:** a schematic's `OutputCount` (and Repair Bay's and Field Kits' droid repair kits) makes that many items, each its own with its crafter; only ammunition comes out as one stack.

## Augments and modules ✅

**Augments** (2026-12-22, [AUGMENTS.md](AUGMENTS.md)) go in gear's sockets. A crafted weapon, armor piece or Deflector Shield rolls 0 to 3 sockets apart from its grade: with m = 1 + 9 × focus, at least 1 = 16% × m^0.5, at least 2 = 6% × m^0.85, at least 3 = 1% × m^1.3 (`socket_odds`). That's 10 / 5 / 1% for 1 / 2 / 3 at no focus and 8 / 22.5 / 20% at full. The odds follow the focus percentage, not the materials paid, and not level or materials. Socket Craft (Weaponsmith, Armorsmith 45) gives a 15% chance of one more. Loot drops roll at half the no-focus odds (`loot_socket_share`); quartermasters' gear and quest rewards have none. A factory's gear rolls at its preset's focus. The item keeps its count in `color_json` (`"sockets"`).

- **Fitting** (`CraftRequest::fit_augment`): from the inventory, out of combat, anywhere, by anyone. An augment that doesn't fit is refused. Fitting over a filled socket destroys the augment that was there.
- **Worth:** each keeps its tradeoff, and each filled socket adds 2.5% to what the item's grade scales (`augment_socket_bonus`: damage and healing; health, resistances, shield capacity and recharge). Three filled are almost a grade (7.5% against 8%).
- **Duplicates fit:** three Heat Sinks, say.
- **Gear crafted before** keeps its modules as filled sockets (its socket count is how many it has, `item_sockets`).

**Modules** are crafted into everything else at the workbench: up to its schematic's module slots. Each betters the grade odds (Grades, above). Gear schematics have none. The owned copy lists its augments or modules in its `color_json` (`"mods"`, in socket order), and `ItemCatalog::tuned` applies them wherever its stats are worked out (loadouts, tooltips).

| Augment or module | Fits | Tuning | Crafter |
|---|---|---|---|
| Precision Barrel | ranged weapons | spread x0.85, rate of fire x0.94 | Weaponsmith |
| Heat Sink | ranged weapons | a 25% bigger clip, or on heat net heat a shot x0.8 (25% more shots before it overheats), within the 1.5x cap (WEAPONS.md, Clips and reloads; Heat), damage x0.935 | Weaponsmith |
| Extended Power Cell | ranged weapons | clip x1.3 (a gun on heat: 30% more shots before it overheats, within the 1.5x cap), reload x1.15 (a gun on heat: an overheat takes 15% longer to clear, WEAPONS.md, Heat), damage x0.98 | Weaponsmith |
| Tactical Stabilizer | ranged weapons | swap time x0.80, aim speed x1.15, damage x0.98 | Weaponsmith (25) |
| Targeting Optics | ranged weapons | headshots x1.15, rate of fire x0.96 | Weaponsmith (35, Coronet Honored) |
| Armor-Piercing Core | ranged weapons | vs armor x1.25, damage x0.96 | Weaponsmith (40, Lok Imp Honored) |
| Weighted Blade | melee weapons | damage x1.05, swings x0.95 | Weaponsmith |
| Balanced Hilt | melee weapons | swings x1.05, damage x0.95 | Weaponsmith (15) |
| Honed Edge | melee weapons | critical chance +8 points, damage x0.96 | Weaponsmith (25) |
| Vibro-Serrated Core | melee weapons | vs armor x1.25, damage x0.96 | Weaponsmith (25) |
| Disruptor Coil | melee weapons | vs shields x1.25, damage x0.96 | Weaponsmith (30) |
| Reinforced Armor Plating | armor | a quarter of the typed resistance to ballistic and melee | Armorsmith |
| Blast Padding | armor | a quarter to explosive | Armorsmith |
| Ballistic Armor-Weave Lining | armor | a quarter to laser and electro | Tailor |
| Organic Armor Tissue | armor | a quarter to bio | Bio-Engineer (25) |
| Capacitor Bank | Deflector Shields | capacity x1.15, recharge x0.85 | Armorsmith |
| Rapid Regulator | Deflector Shields | recharge x1.15, capacity x0.87 | Armorsmith (30) |
| Quick-Start Emitter | Deflector Shields | recharge delay x0.8, capacity x0.9 | Armorsmith (35) |
| Overcharge Matrix | Deflector Shields | shield overcharge +10%, recharge x0.92 | Armorsmith (40, Dantooine Mining Honored) |
| Blast Deflector Node | Deflector Shields | blast shield +10%, capacity x0.93 | Armorsmith (40, Restuss Honored) |
| Stim Additive | anything (medicine and food) | nothing but its pull on the grade | Bio-Engineer |

**Budget:**

- **Weapons:** weapon augments never raise a weapon's sidegrade score ([WEAPONS.md](WEAPONS.md), Balance), one, two or three, the same one again too (the socket bonus is on top, as a grade's is). `crafting_test` checks every weapon against every three.
- **Armor:** an armor augment moves a quarter of the typed resistance but leaves the class budget whole (`module_resist_share`; three move three quarters).

A module that doesn't fit the schematic's output is refused, not wasted.

## Droids ✅

A Droid Engineer crafts droids at a Weapon & Droid station the way everything else is crafted: from schematics, in the Workbench tab (2026-12-09, the user's call; the station's old Droids tab is gone).

- **Droid modules** are items (`dmod_*` in the catalog, `Kind = enhancement`, `ModuleFor = droid`), each crafted from its own schematic (`sch_dmod_*`, group Droid Modules) at the module's level. What a module does to a droid stays in `specialists.ini`'s `[droid_module]` of the same id.
- **Droids:** each chassis has a schematic (`sch_droid_*`, group Droids; `Droid = <chassis>`, `Output = companion_droid`). Its level is the chassis's `BuildLevel`, its material slots are the chassis's materials, and it has one enhancement slot, its bay: its primary function (Light Blaster, Repeating Blaster, Stun / EMP Emitter or Bacta Sprayer), the droid module items and nothing else (`check_droid_modules`: one, none above the engineer's level). The core and utility modules became companion augments (2026-12-23, [COMPANIONS.md](COMPANIONS.md), 4): Armor Plating, Servo Motors, Scanner / Jammer and Reinforced Chassis go into a droid's sockets from the datapad, with four new droid augments, and a droid saved with them has them in filled sockets. `specialist_test` holds every chassis and module to its schematic.
- **A grade (2026-12-22, [COMPANIONS.md](COMPANIONS.md)):** a droid has a grade and 0 to 3 enhancement slots, as gear does, and no quality. Both are gear's rule ([AUGMENTS.md](AUGMENTS.md), 3): its materials' score as the schematic weighs them (quality 60%, conductivity 40%), its engineer's level, Experimentation Focus (which costs materials as gear's does and buys Exceptional and enhancement slot odds), Precision Assembly's grade bonus and Masterwork Droids' Exceptional x2. The workbench shows the odds. Its lean (Balanced, Sturdy, Fierce or Swift) is rolled. A new droid starts at Mk 0 and earns its Mks in the field.
- **The generic crafting rules apply:** a materials perk (Salvage Engineer, Heavy Industry) and a Manufacturing Center city take materials off droids and modules alike, and presets save a droid's materials and modules. A droid is crafted one at a time (each takes its own modules), and a factory doesn't run droid schematics: it would have no record to give the droid (`craft_droid`).
- **Refit** (a perk): with a droid schematic selected, Make picks a carried droid of that chassis. Its bay then shows its primary function. A module item put in the bay is fitted, changing what the droid is; the one taken out comes back as an item. No materials are spent, and its grade and sockets stay its own. Experience: 440 for the refit and 220 for each module fitted (800 and 400 until crafting's experience went x0.55, 2026-12-22), in full only for a module that droid hasn't had before (what it was built with counts as had); otherwise a tenth, so refitting back and forth isn't a loop ([XP balance](XP_BALANCE.md)).

ASSUMPTION: the module schematics' XP (240: 30 before the Pace went into the numbers; bug report 150 doubled it to 60 and bug report 190 halved crafting experience back) and the droids' material weights are a starting point, to tune in play.

## Dyes ✅

**Who:** a Tailor dyes clothing (and a bodysuit) and an Armorsmith dyes armor, at an Armor & Clothing station; each takes its profession's licence. A Tailor's Master Dyer dyes for nothing. Decor takes no dye: none of Galaxies' 329 furniture templates has a palette to color.

**What a dye is:**

- The colors come from the piece's own model palettes: the Dye tab offers each of its customization variables, with the palette's first 96 entries.
- A dye costs two units of a chemical and gives a little XP: 160, a Master Dyer's free dye 80 (`dye_xp`, `dye_master_xp`; 20 and 10 at the Pace until 2026-12-22, 40 and 80 until 2026-12-21, halved as crafting's experience was; the Master Dyer's was twice a paid dye's until 2026-12-22). Only a dye that changes the piece's colors teaches, and each piece once an hour (`dye_xp_every`, docs/XP_BALANCE.md): dyeing for nothing over and over was a free loop.

**How it's stored:** the owned copy keeps its dye in its `color_json` (`"dye"`, a query string like a paint's). `resolve_worn_models` writes it after the piece's paint, so a dye wins over a paint scheme. Removing the dye restores the piece's own colors (or its paint).

**Dye colors are learned** (2026-12-07, the user's choice):

- `game/items/dyes.ini` has 27 colors (`[dye]`: Id, Name, a reference Color). 10 are neutrals (whites, greys, black, the browns, olive) and 17 are colors.
- Every palette entry counts as one of them. `tools/assets/dye_palettes.py` writes `game/items/dye_palettes.ini` with each palette's colors and each dyeable item's variables. It classifies by hue and lightness rather than nearest color, because Galaxies' palettes are tinted greys. The file holds only ids and indices.
- A dyer may use an entry only once they know its color. The piece's own default colors are always allowed (`dye_allowed`). Bone and Slate (`Known = yes`) every dyer knows from the start.
- **Dye Formulas:** the catalog makes one for each color: `dye_<id>`, "Dye Formula: <Name>", a supply that teaches `dye:<id>`. Using it adds the color to the character's learned list, the same list blueprints use (`client.blueprints`, synced as blueprints are).
  - The Dye tab crosses out and dims the swatches you don't know and won't let you pick them. The server refuses them as well ("You don't know how to dye with …").
- **Where formulas come from:**
  - **Faction quartermasters:** a `[dye]` with a Faction is sold there for Faction Points. Empire sells Navy and Crimson, Rebellion Olive and Flight Orange, Republic Clone Yellow and Legion Blue, Separatists Rust and Plum. These are the factions' own colors, at Neutral (300 FP) or Friendly (750 FP).
  - **City quartermasters:** 10 `[offer]`s in `city_quartermasters.ini`, one per color, each suited to its town: Theed Rose and Royal Gold, Coronet Corellian Red, Moenia Swamp Teal, Endor's Panshee village Forest Green, and others. The quartermaster screen lists them under a Dyes tab. No blueprint left a quartermaster for these.
  - **Drops:** the seven neutral shades nobody sells (white, ash, charcoal, black, sand, brown, umber) drop from many tables, at 0.2 to 0.3% a kill. A color a quartermaster sells doesn't drop (2026-12-21: one source each, [BLUEPRINT_SOURCES.md](BLUEPRINT_SOURCES.md)). `loot_test` checks both.

ASSUMPTION: the color set, the prices and the sources are a starting point, to tune in play.

## The Tailor's clothing ✅

The Tailor has 152 pieces of Galaxies' clothing to make, in addition to the original four:

- **What's included:** every shirt, jacket, vest, apron, pair of trousers or skirt, robe, pair of boots or shoes, pair of gloves, belt, bandolier and hat whose model both genders have.
- **What's left out:** quest, faction, Jedi and species pieces, and female-only models (gowns and most skirts). The exception is Wookiee and Ithorian clothing ([ARMOR.md](ARMOR.md), Species clothing), which only its species can wear. Any Tailor makes their starter clothes. The other 112 pieces are blueprints (their own `[family]` sections in `schematics.ini`, with `Blueprint = yes`, placed before the open ones), sold by these city quartermasters:

| Blueprint | Pieces | Town | Standing |
|---|---|---|---|
| Wookiee Waist Wraps | 3 | Dathomir Trade Outpost | Friendly |
| Wookiee Shirts | 3 | Dathomir Trade Outpost | Honored |
| Wookiee Life Day Robe | 1 | Dathomir Trade Outpost | Revered |
| Wookiee Gloves | 4 | Dearic | Friendly |
| Wookiee Hoods (and the Traveller's Helm) | 4 | Endor Smuggler Outpost | Honored |
| Ithorian Belts & Bandoliers | 24 | Mos Eisley | Friendly |
| Ithorian Shirts | 13 | Keren | Friendly |
| Ithorian Chef's Whites | 3 | Theed | Friendly |
| Ithorian Jackets & Vests | 17 | Moenia | Honored |
| Ithorian Skirts | 3 | Lake Retreat | Friendly |
| Ithorian Robes & Dresses | 5 | Lake Retreat | Honored |
| Ithorian Trousers | 20 | Dantooine Agro Outpost | Friendly |
| Ithorian Hats & Gloves | 6 | Dantooine Agro Outpost | Friendly |
| Ithorian Bodysuits | 6 | Coronet | Honored |

Wookiee goods sell where the smugglers bring them (Dathomir's Trade Outpost already had their weapons), the hoods in Endor's forest, and the gloves at Dearic, whose Rebels count a Wookiee among them. Ithorians are gardeners and farmers, so most of theirs sell on green Naboo and at Dantooine's Agro Outpost. Their belts sell at Mos Eisley, a nod to Momaw Nadon's garden, and their sport and technical suits at Coronet. ASSUMPTION: the towns and standings are a starting point, to tune in play.
- **Selling:** none of them is sold at a vendor (`CostCredits = 0`), so only Tailors make them.
- **Robes:** Galaxies' robes and cloaks are worn over trousers, like a coat. Its long robes on the dress pattern take the trousers' slots, so they cover the legs (`Covers = leggings`): what's worn on the legs isn't drawn under one. Its stats still count, so a robe in the cosmetic override can go over armor.
- **Fewer known & progression (2026-12-26):** any Tailor knows the starter clothes, one plain piece per slot, Cargo Vest, Workman's Gloves, Orderly's Slacks, Clinic Shoes and the Travel Pack. The other everyday pieces live in 10 style sets (6 town quartermasters, 4 drop-only) with Unarmored signature pieces; the other 12 Trade Garb pieces, Field Surgeon's Kit (Coronet), Field Medic's Pack (Dathomir Science Outpost), and Tribal Waist Pack (Dathomir Trade Outpost) sit on fitting town quartermasters (`Grandfather = yes`: Tailors who could make them before keep them).
- **Three lines (2026-12-17):** besides everyday clothing, 14 pieces are trade garb (a non-combat effect each, no Mk), and the Medical Garb and Force Garb families make Doctor's and Force garb, which take a Mk ([TAILORING.md](TAILORING.md)). Force Garb is `Blueprint = yes`; its blueprints (`Drop = yes` `[blueprint]` sections in `tailor_garb.ini`) drop only from Force-using foes.

## Drops ✅

The loot pass of 2026-12-07 matched every foe's loot to its raised level and gave each one something rare to hunt for. The data is in the planets' `game/hubs/<planet>_loot.ini` (each hub reads only its own planet's file).

- **Mk by level:** gear that drops takes the Mk of the level of what dropped it (`loot_mark_for_level`, `WorldPopulation::mob_level`). A table with `GearMarkMin`/`GearMarkMax` keeps those marks.
  - `settle_loot` drops the mark from anything that takes none, so only weapons, armor, shields and clothing carry one.
  - It sets an ungraded or crafted-only item to Standard, and a Sabacc card to its own grade.
- **Gear pools by theme:** creatures drop by kind (critter, beast, predator, chitin) and humanoids by who they are: Imperial and Rebel troops, pirates, cultists, gangs, droids and so on, plus regional pieces.
- **Rare lines:** `Rare = <item> <chance>` (0 < chance ≤ 1, each rolled on its own). They include:
  - Blueprints that only drop (since 2026-12-21: no quartermaster sells a blueprint that drops): the former Revered and Exalted city rewards, a fifteenth of their old odds (0.007 to 0.027% a kill), and the style sets, 0.01% each in 10 humanoid tables. Until then a table had up to three city blueprints at 0.1 to 0.6% each, which a quartermaster sold too.
  - Sabacc cards above Flawed: silvered 0.05%, gilded 0.01 to 0.02%, prismatic 0.003 to 0.006% in the open world (a tenth of what they were on 2026-12-21).
  - Tanning hides, Kashyyyk trophies (Trandoshans and corsairs), decor blueprints, and Dye Formulas (Dyes, above).
- **Jewelry:** `JewelryChance` rolls one piece of jewelry for the foe's level (`roll_jewelry_piece`). It is 0.2 to 0.5% from creatures, 0.4 to 0.8% from humanoids and 1.5% from bosses, on top of the bosses' existing jewelry roll.
- **Sabacc base odds:** 0.15% to 0.4% by level (`0.0015 + 0.0025 × t`; 3% to 10% until 2026-12-21).
- **Every foe has a table:** the spawn files had 72 foes with no `LootTable` or a table missing on their planet. They now have one, several of them new tables (Corellia's engineered creatures and syndicate, Talus' droids and arachne queen, Rori's gangs, Lok's gunmen and the faction troops' Imperial and Rebel tables on every planet). `loot_test` checks that every foe on every hub resolves to a table and that every table has gear, a rare and jewelry.

- **Credits:** only humanoids drop them. Creature and droid tables have `CreditsMin = CreditsMax = 0`, and `loot_test` fails if a creature's table drops any. A humanoid table's range is its old one times (24 + 6 × L) / 84, mission pay's curve, where L is the median level of the foes that use it. Nothing went down: the old ranges were tuned for Tatooine's level-10 foes, so a level-50 table pays about 3.9 times what it did and a level-80 one 6 times (a Nightsister initiate 195 to 365, a Lok outlaw boss 790 to 1,380). The faction troopers fight at each planet's level ([PROFESSIONS.md](PROFESSIONS.md), Faction terminals), so each planet's `loot_faction_*` tables pay for its troopers: 25 to 55 on Tatooine up to 150 to 330 on Dathomir (officers 60 to 120 up to 370 to 735). These figures are from before the next point halved them.
- **Fewer drops (bug report 150, 2026-12-20):** the open world's tables (each planet's `<planet>_loot.ini`) pay half the credits they did, (12 + 3 × L) / 84 times the old ranges. They roll one junk item (`JunkMin = JunkMax = 1`) and say `MostItems = 2`: a kill drops at most two items in all, counting its junk, gear and rares and the hub's Sabacc cards, instruments, jewelry and Force garb blueprints. Over that, the last rolled are kept (`cap_loot`): rare finds before gear, gear before junk, so a rare find is lost only beside two others. Rare items drop a little less often as a result. The dungeons' tables keep theirs: the instances' (`hubs/dungeons/*_loot.ini`), the Death Watch Bunker's `loot_dwb_*` and the Geonosian Bio-Lab's `loot_geo_*`. `loot_test` checks every open-world table says it.
- **Fewer blues and purples (bug report 162, 2026-12-20):** the same tables' `GearGrades` have half the Fine and Exceptional weight they had, moved to Standard (`30 40 30 0` is `30 55 15 0`), and their Gilded and Prismatic Sabacc cards' `Rare` chances are halved. From the tables' own rolls a kill's chance of a blue item fell from 5.4% to 2.7% on average over the 254 tables, and of a purple from 0.56% to 0.28% (the Desert Demons: blue 9.0% to 4.5%, purple 2.2% to 1.1%). The hub's own Sabacc card roll (`sabacc_drop_finish_odds`: 3-10% a humanoid kill, Gilded 10-45% of those, Prismatic up to 30%) keeps its chance, but out in the open world its Gilded and Prismatic shares are half (`open_world_card_finer`, 0.5: Gilded 5-22.5%, Prismatic up to 15%, the rest Silvered). Counting it, a kill's chance of a blue fell from 6.7% to 3.35% on average and of a purple from 1.27% to 0.63% (the Desert Demons: blue 9.7% to 4.8%, purple 2.26% to 1.13%). The dungeons are as they were: the instances, and the Death Watch Bunker's and Geonosian Bio-Lab's tables, marked `Dungeon = yes` so the card roll keeps its full shares there.

- **One source and rarer finds (2026-12-21, [BLUEPRINT_SOURCES.md](BLUEPRINT_SOURCES.md)):** the open world's `GearGrades` keep 0.4 of their Fine weight and a quarter of their Exceptional weight, the rest moved to Standard (`30 55 15 0` is `30 64 6 0`). From the tables' own rolls a kill's chance of a blue fell from 2.79% to 1.10% on average, and of a purple from 0.28% to 0.07%. Any weapon blueprint fell from 1.0% a kill to 0.002%, armor from 0.06% to 0.0003%, decor from 0.025% to 0.002%. Neutral Dye Formulas and finished decor lines are a quarter of what they were, instruments 0.15 to 0.5%. `sources_test` holds the ceilings. The dungeons, group loot and quest rewards are unchanged.

ASSUMPTION: every rate here is a starting point, to tune in play.

## Open

- City quartermasters' spots are 3 m off each town's quest giver (or bazaar terminal), a measured offset rather than a placement checked in the city; some may stand in a wall or off an Ewok platform. Check each in play and move it.
- City reputation from more sources (supplying the quartermaster, hunting nearby).
- Female-only clothing (gowns, skirts) wants a gender rule for items.
- Tuning: levels, material amounts and the module trade-offs, in play.
