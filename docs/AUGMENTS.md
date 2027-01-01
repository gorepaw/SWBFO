# Augments and sockets

**Status: built (2026-12-22), with the owner's four picks (Decisions, at the end).** The owner's request: gear crafts with a random number of augment slots, up to 3, like WoW's gem sockets, as a second layer of crafting luck (10/5/1% for 1/2/3), so the best gear is a real grind without random stats. Experimentation Focus (more materials a craft) should be the efficient way to 3 sockets, while spamming plain crafts stays the quickest way to a plain purple. The XP balance work (docs/XP_BALANCE.md) is coordinated: see Focus, below.

The numbers here come from `CraftingBook::grade_odds` and `focus_material_mult` (`core/src/crafting.cpp`) and the schematics in `game/crafting/schematics.ini`.

## Part 1: today

### Exceptional is common, not 1-4%

`grade_odds` centers a bell on 0.3 + 1.2 × materials + 0.6 × level + 0.2 a module (two at most) + 0.8 × focus + perks (Experimentation +0.15), and Masterwork doubles the Exceptional share. Flawed / Standard / Fine / Exceptional, at no focus:

| Crafter | No modules | Two modules |
|---|---|---|
| Level 1, average materials | 26.5 / 53.9 / 18.6 / **1.1** | 11.9 / 49.4 / 34.6 / **4.1** |
| Level 50, average materials | 10.7 / 48.0 / 36.6 / **4.7** | 3.6 / 32.6 / 50.6 / **13.3** |
| Level 50, good materials (0.8) | 4.0 / 34.3 / 49.6 / **12.1** | 1.1 / 18.3 / 53.9 / **26.8** |
| Level 100, good materials, Masterwork | 1.1 / 15.4 / 38.3 / **45.2** | 0.1 / 2.8 / 14.2 / **82.8** |
| Level 100, best materials (0.95), Masterwork | 0.4 / 8.7 / 29.7 / **61.2** | **100** |

1-4% holds only for a new crafter. A master with two modules makes Exceptional 83-100% of the time, and 100% at full focus. That's why the best gear is easy to make.

### Focus doesn't pay

- Focus multiplies every material by 1 + 9 × focus (10x at 100%; 5.5x with Focused Experimentation).
- Per material spent, focus is worse for Exceptional than plain crafts: level 25 at 100% focus gets 0.74x as many purples per material, a master 0.13 to 0.34x. Only a new crafter breaks even.
- Craft experience ignores focus (BaseXP × Mk), so a 100% focus craft pays a tenth of the experience per material.

### Modules make gear samey

Modules (10 items: 4 for weapons, 4 for armor, 1 for shields, the Stim Additive) are crafted in, at most 2 by the schematic, and each adds +0.2 to the grade roll. A module either tunes the item (a sidegrade within its budget) or, with no `ModuleFor` (the Stim Additive), only buys grade. Every crafted E-11 Mk X Exceptional with two Heat Sinks is the same item.

## Part 2: the design

### 1. Sockets

A crafted weapon, armor piece or Deflector Shield rolls 0 to 3 sockets, separately from its grade. Focus raises the odds, 3 sockets fastest:

| Focus | Materials | 0 / 1 / 2 / 3 sockets | 3 sockets per material | 2+ per material |
|---|---|---|---|---|
| 0% | x1 | 84 / **10 / 5 / 1** | 1x | 1x |
| 10% | x1.9 | 77.9 / 11.7 / 8.1 / 2.3 | 1.21x | 0.91x |
| 30% | x3.7 | 69.2 / 12.5 / 12.8 / 5.5 | 1.48x | 0.82x |
| 50% | x5.5 | 62.5 / 12.0 / 16.4 / 9.2 | 1.67x | 0.77x |
| 100% | x10 | 49.4 / 8.1 / 22.5 / **20.0** | **2.0x** | 0.71x |

- **Formula:** with m = 1 + 9 × focus, at least 1 socket = 16% × m^0.5, at least 2 = 6% × m^0.85, at least 3 = 1% × m^1.3. The odds follow the focus percentage, not the materials paid, so Focused Experimentation makes them cheaper (3 sockets 3.6x per material at full focus).
- **Not by level or materials:** sockets are focus and luck only. Level already gates the Mk, and materials already move the grade.
- **On the item:** `color_json` "sockets" (1-3). The tooltip always gives the count, filled over total ("Augment Sockets: 2/3"), then each fitted augment on its own line; none for an item with no sockets. Inventory rows and worn gear slots show a small diamond per socket (solid: fitted, outline: empty), as the datapad does for a companion's Enhancement Slots (bug report 271).
- **The workbench** shows the socket odds under the grade odds, for the focus set.

### 2. Augments

The modules become augments. They're no longer crafted in. They're fitted into an item's sockets afterwards.

- **The 9 that tune an item** (`ModuleFor` ranged, melee, armor, shield) are augments, with the same effects. Their makers don't change: Weaponsmith, Armorsmith, Tailor (Armor-Weave Lining), Bio-Engineer (Organic Armor Tissue).
- **Fitting:** from the inventory, out of combat: pick the augment, then the item and a socket. Anyone can fit one, with no station and no profession. Fitting over a filled socket destroys the augment that was there, as in WoW. That keeps augment crafters in demand.
- **Duplicates allowed:** three Heat Sinks fit. `crafting_test`'s budget check goes from every pair to every triple (a weapon's sidegrade score; armor's class budget, three quarters of the typed resistance moved at most). Heat stays under the 1.5x cap (WEAPONS.md, Heat).
- **More choices:** melee and shields have one augment each, so a 3-socket sword would hold three Weighted Blades. Two more each, as sidegrades within their budgets:
  - melee: **Balanced Hilt** (swings x1.05, damage x0.95) and **Honed Edge** (critical chance +8 points, damage x0.96), from the existing knobs (`RateMult`, `DamageMult`, `CritChance`);
  - shields: **Rapid Regulator** (recharge x1.15, capacity x0.87) and **Quick-Start Emitter** (recharge starts after x0.8 the delay, capacity x0.9). A typed resistance share was dropped: a shield takes no typed resistance today.

  Weaponsmith makes the melee two (levels 15 and 25), Armorsmith the shield two (30 and 35). Numbers to tune.
- **Expanded roster & crafter-only sourcing (2026-12-27):** all gear augments are now crafter-made or salvaged (`CostCredits = 0`, pulled off generic gear vendors). Seven additional sidegrade augments expand socket builds: **Tactical Stabilizer** (ranged, lvl 25), **Vibro-Serrated Core** (melee, lvl 25), and **Disruptor Coil** (melee, lvl 30) are level-learned; four specialist augments are gated behind Honored city quartermaster blueprints (**Targeting Optics** at Coronet, **Armor-Piercing Core** at Lok Imperial Outpost, **Overcharge Matrix** at Dantooine Mining Outpost, and **Blast Deflector Node** at Restuss).
- **What an augment is worth:** decision A, below.

### 3. Grades for gear

For weapons, armor and Deflector Shields:

- **Exceptional is its own roll, taken first:** (0.4% + 1.2% × q) × Masterwork's 2 × √m, where q = 0.7 × materials + 0.3 × level + the perks' and station's grade bonus. That's 0.8% for a new crafter up to 3.5% for a master on the best materials with Masterwork, at no focus.
- **Flawed, Standard and Fine** share the rest on today's bell over three grades. Its center keeps today's formula without modules, but stops at 1.8, so Fine tops out near 59%.
- **Modules no longer move the grade** (they aren't crafted in).

| Crafter | Today, no modules | Proposed, no focus | Proposed, 100% focus |
|---|---|---|---|
| Level 1, average materials | 26.5 / 53.9 / 18.6 / 1.1 | 26.5 / 54.0 / 18.6 / **0.8** | 4.5 / 38.3 / 54.6 / **2.6** |
| Level 50, average materials | 10.7 / 48.0 / 36.6 / 4.7 | 11.1 / 49.8 / 38.0 / **1.2** | 3.4 / 34.3 / 58.5 / **3.7** |
| Level 50, good materials | 4.0 / 34.3 / 49.6 / 12.1 | 4.5 / 38.5 / 55.6 / **1.4** | 3.4 / 34.1 / 58.0 / **4.5** |
| Level 100, good, Masterwork | 1.1 / 15.4 / 38.3 / 45.2 | 3.4 / 34.5 / 58.8 / **3.2** | 3.2 / 32.0 / 54.6 / **10.2** |
| Level 100, best, Masterwork | 0.4 / 8.7 / 29.7 / 61.2 | 3.4 / 34.4 / 58.7 / **3.5** | 3.1 / 31.7 / 54.1 / **11.0** |

Everything else keeps today's curve and its craft-time modules: clothing and garb, food, medicine, deeds, furniture, speeders, ship parts and droids. The Stim Additive stays their catalyst. The perks built on Exceptional food, clothing and structures (Signature Dish, Couturier, an Exceptional station) are untouched.

### 4. Focus

- **Cost:** as today (x10 at 100%, x5.5 with Focused Experimentation).
- **What it buys:** Exceptional x√m (x3.2 at 100%: fewer purples per material than plain crafts), and the socket odds above (more 3-socket items per material).
- **Experience:** craft experience x the materials multiplier the craft actually used (after Focused Experimentation's discount), so experience per material is the same at any focus. The XP balance session agreed (2026-12-22): it's that work's own "experience per material" rule, and the 150-hour crafting target is counted per material gathered. It goes into `craft_xp` as its own factor. Since 2027-01-01 the factor is the materials the craft takes over the same craft at no focus, counted after rounding (`craft_xp_material_mult`), so it's exact: see [XP balance](XP_BALANCE.md), Crafting.

**What a chase costs** (a master on the best materials with Masterwork, average crafts and units):

| Item | Way | Units a craft | Plain purple | 3 sockets | Purple with 3 sockets |
|---|---|---|---|---|---|
| Mk X rifle | no focus | 40 | **29 crafts, 1,150 units** | 100 crafts, 4,000 | 2,877 crafts, 115,000 |
| Mk X rifle | 100% focus | 400 | 9 crafts, 3,640 | **5 crafts, 2,000** | **46 crafts, 18,200** |
| Mk X rifle | 100% + Focused Experimentation | 221 | 9 crafts, 2,010 | 5 crafts, 1,110 | 46 crafts, 10,100 |
| Mk X heavy chest | no focus | 67 | **29 crafts, 1,930** | 100 crafts, 6,700 | 2,877 crafts, 193,000 |
| Mk X heavy chest | 100% focus | 670 | 9 crafts, 6,100 | **5 crafts, 3,360** | **46 crafts, 30,500** |

A level-50 surveyor at 70% concentration extracts about 20 units every 6 seconds, so 18,000 units is about 2 to 4 hours of gathering, from spawns good enough to keep the material score high. A whole kit with 3 sockets and Exceptional grade on every piece (a weapon, nine armor pieces and a shield) is about 140,000 units, roughly 20 to 25 hours of gathering. The 1% base and the m^1.3 exponent are the knobs if that's too quick or too slow.

### 5. Perks

| Perk | Today | Proposed |
|---|---|---|
| Gunsmith's Modules (Weaponsmith 45), Armorer's Modules (Armorsmith 45) | each module counts twice toward the grade | **Socket Craft** (same perk ids, so who has it keeps it): a craft that rolls at least one socket has a 15% chance of one more, up to 3 (3 sockets 1.7% at no focus, 23.3% at full) |
| Masterwork (85) | Exceptional x2 | unchanged, inside the new formula |
| Tinkerer (Salvaging 1) | breaking an item down returns its modules | returns its fitted augments |
| Treasure in the Trash (Salvaging 85) | a module in 1 salvage in 10 | an augment |
| Pharmacologist, Lining Specialist | | unchanged (medicine and linings aren't sockets) |

### 6. Gear from elsewhere

Quartermasters' finished gear and quest rewards have no sockets. Loot: decision C, below. The loot window shows a drop's sockets on its row ("Weapon | Fine | 2 sockets") and in its tooltip ("Augments: empty, empty"), and a group's Need/Greed prompt shows them too. In the bazaar each listing's row shows its sockets and how many are filled ("Standard, 2 sockets, 1 filled"), and hovering a listing shows its whole tooltip, augments included; your own listings and what you carry to list show their sockets too.

### 7. Items that exist

Gear crafted before keeps its modules as filled sockets: its socket count is the number of modules in it (0 to 2), and nothing re-rolls. Its grade stays.

### 8. Factories, presets, orders

- A factory's run of gear rolls sockets at its preset's focus. A preset's modules are ignored for gear.
- Crafting orders don't ask for sockets.

### 9. Wire and data

- A new request fits an augment (item, socket, augment), with a protocol bump.
- `ItemCatalog::tuned` reads the fitted augments as it reads "mods" today. The key is kept, so old items work unchanged.
- Gear schematics' `Enhancements` are 0 (the loader zeroes them for any socketed output too). Other schematics keep theirs.
- Built: `item_sockets`, `socket_odds`, `roll_sockets` (items.h); `grade_odds(..., gear)` (crafting.h); `CraftRequest::fit_augment` and `GameServer::fit_augment`, protocol 150; a socket byte in loot entries and group loot rolls. A crafted item also carries `"crafter"` (its maker's character id), for the XP balance work.

## Decisions for the owner

The owner picked the recommended option of all four (2026-12-22): A1, B destroyed, C half odds, D these numbers.


- **A. What a filled socket is worth.**
  1. *(recommended)* Each augment keeps its tradeoff, and each filled socket also adds 2.5% to the item's flat stats (damage; health, resistances, shield capacity and recharge). Three filled sockets are worth almost one grade (7.5% against 8%), so a 3-socket purple is the best version, and the augments pick its flavor.
  2. Pure sidegrades, as today. Sockets only add choice, never power, so a 3-socket item is wanted for builds, not strength.
- **B. Fitting over a filled socket:** destroys the old augment *(recommended, WoW's rule and a sink for augments)*, or returns it.
- **C. Loot:** dropped gear rolls sockets at half the no-focus odds (5 / 2.5 / 0.5%) *(recommended)*; at the same odds as plain crafts; or never (crafters own sockets).
- **D. The numbers:** 10/5/1% at no focus and 20% for 3 sockets at full focus; Exceptional 0.8 to 3.5% at no focus, 3.2x at full; Fine up to about 59%.
