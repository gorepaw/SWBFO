# Professions

Stage 7 brings Star Wars Galaxies' profession breadth into a Battlefront-paced shooter-MMO without the 4×4 box maze, nested crafting sub-components, or modal inventory clutter. See [Design](DESIGN.md) and [Roadmap](ROADMAP.md#stage-7-professions).

---

## Goal & Core Rules

- **1–100 per profession:** Every profession levels from **1 to 100**, replacing SWG's 4×4 skill-box grid and ~30 fragmented XP pools.
- **Direct XP:** Each profession earns XP by doing its activity (fighting with that weapon, mitigating hits in that armor, harvesting, filling artisan terminal orders, healing, scouting, performing, commanding companions) plus mission and match XP routed to the professions active in your loadout (a profession terminal's job pays its own profession's).
- **Perks ([Perks](PERKS.md)):** Professions offer two perks at each of **5 / 25 / 45 / 65 / 85** (or **1** / 25 / 45 / 65 / 85 where the first is a licence), of which a character knows one: weapons and armor sidegrades in handling, stamina and resistances, never raw damage or health; advanced professions abilities and switches; gathering and crafting yields, grades, materials and pay. A level-1 perk is a licence, without which you can't do what it's about (gather, craft, tame, perform, rally) or earn its experience.
- **Gear counts in matches:** There is one queue, and gear (its level and grade) counts in it, within the flat power curve in [Design](DESIGN.md): maxed level-100 gear is about twice a fresh character's. Bots' gear balances the sides.
- **Combat level:** the average of the levels of the loadout's weapon profession (the primary's, else the sidearm's) and armor profession, rounded, halves up (`combat_level`); it changes with the loadout. Quests and missions have levels against it, and in the open world (never in a match) it scales damage: for each combat level an attacker is above its victim, the victim takes 5% more from it, and 5% less for each level below, never under 10% (`level_damage_factor`). It goes both ways for players, NPCs and PvP alike. A companion fights at its owner's level. A creature or bandit type's `Level` in its spawn file is its level: the Level of the quest that sends players after it (its planet's own quests for the planets' base wildlife and gangs, any quest for the Legacy's foes), else `tier_level` (tier 1 level 1, tier 4 level 10). What a mission spawns (bounty marks, hunts, faction squads, a wreck's guards, pirates at a drop) fights at the mission's level, the taker's combat level when it was offered; a lair's or camp's mission suits its members' levels.
- **Uncapped leveling, capped learning:** One character can level every profession to 100, but knows at most **10 combat** and **10 non-combat** perks at once ([Perks](PERKS.md)). Learning costs credits the first time; giving one up at its trainer is free, and so is learning it again. What's known applies to every loadout: there are no slots. Each loadout holds weapons, armor, the universal **Deflector Shield** and **1 Companion Slot**.
- **Universal Deflector Shield slot:** Every character has a **Personal Shield Generator (PSG)** equipment slot regardless of armor class. Shields provide a recharging buffer absorbed before health, with sidegrade profiles (capacity, recharge rate, recharge delay, resistance) and built-in counterplay: `electro` drains/overloads shields, and `melee` pierces or disrupts them.

---

## Streamlined Gathering & Crafting (Anti-Clutter Tweaks)

SWG's resource-stat economy and experimentation stay intact, while the repetitive UI and bag management are stripped out:

### Gathering
1. **Unified Multi-Scanner:** One scanner gadget/key switches between Mineral, Chemical, Gas, Flora, Water and Energy (scroll wheel or tabs), and lists the planet's resource spawns of its mode ([Housing](HOUSING.md), Part 3). Instead of opening a modal survey window every 50 m, it projects **3D holographic contour lines and directional pings** onto the terrain in-world. While it's out, the mode's Galaxies survey tool is in the hand in place of the weapon, held out as a pistol is (seen in first person too), and the weapon can't fire, throw, reload or block: the input carries the scanner's mode (`MoveInput::scanner`) and the server holds fire as it does for a stowed weapon. Changing the mode changes the tool; the Stow / Draw key or a weapon's key puts the scanner away and draws the weapon. Everyone sees the tool ([held_props.ini](../game/items/held_props.ini)).
2. **Active Field Extraction:** Manual gathering uses quick, physical interactions on visible nodes, vents, wrecks, and corpses (laser cutter, core sampler, field skinning) with skill-based yield bonuses—no AFK kneeling macros.
3. **Harvester Network (Stage 14, [plan](HOUSING.md)):** Automated harvesters are still placed physically in the open world (never attacked), but fueling, maintenance, and hopper collection can be managed from a **centralized Harvester Network terminal** instead of visiting every hopper across multiple planets.
4. **Dedicated Material Vault:** Harvested resources go into a separate **Material Vault / Resource Bin** rather than gear inventory. Resources are grouped by class and sortable by plain-English stat names (e.g., *Conductivity*, *Quality*, *Decay Resistance*) instead of cryptic two-letter codes.

### Crafting
1. **Single-Screen Unified Workbench:** Replaces SWG's 5-step crafting wizard with one screen:
   - **Left:** searchable, pinnable schematics.
   - **Center:** material slots with one-click **"Auto-Fill Best for [Stat]"** and **"Auto-Fill Cheapest"** pulling directly from the Material Vault (with manual override).
   - **Right:** live stat preview showing exact stat contribution weights, **visible experimentation odds**, and experimentation sliders.
2. **1-Step Base Crafting + Optional Enhancement Slots:** Base items craft in a single step from raw or refined materials—eliminating SWG's multi-layer sub-component crafting pyramids. Cross-profession depth lives in **1–2 optional Enhancement/Module Slots** per schematic (e.g., a Bio-Engineered tissue, a Weaponsmith precision barrel, a Droid targeting chip, or rare creature loot).
3. **Recipe Presets & Batch Crafting:** Save a configured schematic (materials + experimentation split) as a reusable **Recipe Preset**, then craft 1 or *N* items in a single action.
4. **Work Orders & Salvage (No Grind-Trash):** Leveling comes from **artisan terminal missions** (crafting orders, survey, harvest and salvage missions, supply runs: for credits, XP and city reputation), player orders, and **Salvaging** failed prototypes or unwanted loot back into partial materials—never crafting hundreds of throwaway junk items just to destroy them.

---

## Complete Profession Roster (31 Professions, 1–100)

Professions are grouped into three implementation waves. SWG's six starter professions (*Artisan, Marksman, Brawler, Scout, Medic, Entertainer*) dissolve into these 1–100 lines rather than acting as throwaway prerequisite gates.

### Wave 7A — Foundation (19 Professions)

#### Decoupled Armor Professions (4)
Armor proficiency is completely decoupled from weapon and advanced professions. What a loadout looks like is up to its cosmetic override: any armor or clothing slotted there shows in place of its gear, without its statistics ([Armor](ARMOR.md)).

| Profession | Role & Stat Profile | Baseline SWG Sets | Key 1–100 Unlocks |
|---|---|---|---|
| **Unarmored** | Clothing only; fastest movement, roll/stamina efficiency | Civilian clothing | Roll distance/recovery, sprint efficiency, clothing-weave utility, evasion timing |
| **Light / Recon Armor** | High mobility, fast stamina regen, strong `electro` / `bio` mitigation, low general mitigation | `ubese`, `tantel`, `scout_trooper`, `chitin`, `bone`, `zam`, `nightsister`, `singing_mountain_clan`, `kashyyykian_hunting`, `ithorian_sentinel` | Reduced scanner/minimap signature, sprint/roll efficiency, mantle/mobility perks, extra utility pouches |
| **Medium / Battle Armor** | Balanced general + `laser` / `ballistic` mitigation, standard soldier movement | `padded`, `marine`, `rebel_battle`, `stormtrooper`, `clone_trooper`, `bounty_hunter`, `marauder`, `kashyyykian_ceremonial`, `ithorian_guardian` | Negates medium movement/acceleration drag, balanced resistance tuning, extra secondary/grenade bandolier capacity |
| **Heavy / Assault Armor** | High general + `explosive` / `melee` / `ballistic` mitigation, slower sprint | `composite`, `rebel_assault`, `assault_trooper`, `ris`, `mandalorian`, `kashyyykian_black_mtn`, `ithorian_defender` | Reduces speed/stamina penalties, **explosion knockback (`explosion_push`) resistance**, braced firing stability |

#### Weapon Professions (6)
- **Pistols:** Fast draw/swap, low movement penalty while firing, tight hipfire, sidearm utility, stun/disruptor bolts.
- **Carbines:** Run-and-gun CQB, burst/scatter/automatic carbines, fast reload on the move, close-range breaching.
- **Rifles:** Precision mid-to-long range (automatic, battle, and sniper rifles), crouch/scope steadiness, bloom recovery, range-drop discipline.
- **Heavy Weapons:** Launchers, beam cannons and flamethrowers; splash control, anti-vehicle/anti-destructible punch, recoil bracing.
- **Tactician:** Grenades, mines, traps, utility shots and gadgets (not medpacks or jump packs). Levels by their kills, whatever's in hand when they go off, and by using the gadgets that harm nobody. Perks: Quick Hands or Wide Burst, Lingering Charge or Bandolier, Sapper or Blast Discipline, Shaped Charge or Dug In, Chain Reaction or Slip Away ([Perks](PERKS.md#tactician-grenade-placed-utility-gadget)). The Heavy Weapons trainers teach it.
- **Melee:** Consolidated 1H, 2H, polearm, and unarmed/Teräs Käsi styles; lunge, block/parry, stagger, and deflector-shield piercing/disruption.

#### Gathering Professions (3)
- **Surveying & Mining:** Minerals, ores, gases, chemicals, energy, and water; scanner contour depth, yield, rare node detection. A licence at 1: Prospector's Scanner (15% more) or Quick Extraction (4 s). Perks: Rich Veins or Close Spacing, Twin Seams or Survey Missions, Core Sample or Seasoned Prospector, Mother Lode or Rare Finds ([Perks](PERKS.md#surveying)). Artisan terminals offer survey missions: a resource kind at a minimum concentration, extracted 300 m or more out.
- **Foraging & Harvesting:** Flora/wood plus field-harvesting hides, meat, bone, and rare organic components from Stage 5 wildlife. A licence at 1: Field Skinning (15% more) or Quick Hands (flora in 4 s). Perks: Big Game or Full Carcass, Bountiful Harvest or Harvest Missions, Lush Patches or Seasoned Forager, Field Dresser (kills harvested where they fall) or Plentiful Land ([Perks](PERKS.md#foraging)). Artisan terminals offer flora surveys and harvest missions (only what's harvested after taking one counts).
- **Salvaging:** Recovering alloys, electronics, power cells, and weapon/droid components from defeated droids, bandits, wrecks, and unwanted gear. Every humanoid enemy's body is Salvaging's (creatures' are Foraging's). An item salvaged gives back what it's made of, about half its crafting cost (`salvage_parts`, more with level, up to x1.75 at 100): a creature part 1 hide, bone or meat, scrap junk 1-2 alloy or a circuit, food 1-2 meat, a weapon 2-4 alloy, a shield a circuit and a power cell. Paper, drinks, medicine, blueprints, deeds, decor, ammo, Sabacc cards and the rescue beacon have nothing in them and can't be salvaged. A licence at 1: Scrapper (15% more) or Tinkerer (crafted-in modules back). Perks: Reclaimer (Mk and grade count) or Circuit Recovery, Spare Parts or Wreck Missions, Wreck Diver or Seasoned Salvager, Battlefield Scavenger (humanoids salvaged where they fall) or Treasure in the Trash ([Perks](PERKS.md#salvaging)). Artisan terminals offer guarded wreck missions.

#### Core Crafting Professions (6)
- **Weaponsmith:** Ranged and melee weapons, weapon enhancement modules (barrels, scopes, cooling cores), grenades and ammunition. A licence at 1: Weapon Experimentation (better grades) or Thrifty Gunsmith (fewer materials). Perks: Ammo Press or Contract Gunsmith, Gunsmith's Modules or Efficient Tooling, Focused Experimentation or Production Line, Masterwork Weapons or Ahead of the Curve ([Perks](PERKS.md#weaponsmith)). Artisan terminals take its crafting orders (some at a Mk or grade) and offer supply runs.
- **Shipwright:** What you ride that isn't alive: speeder bikes and swoops at 1, landspeeders at 25, the BARC at 50; and ship parts for a starship chassis at any Mk up to your level's, the variants from 50 (docs/SHIPS.md; a part's Mk needs that Pilot level to fly). A speeder's grade is its hull. A licence at 1: Speeder Experimentation or Thrifty Mechanic. Perks: Speeder Mechanic or Shipwright's Notes, Focused Experimentation or Reinforced Hulls, Production Line or Heavy Industry, Masterwork Hulls or Test Pilot ([Perks](PERKS.md#shipwright)). Built at the Structure & Machinery Crafting Station. Its own trainers teach it, a Shipwright beside each Droidsmith (Shipwright Dervo in Mos Eisley).
- **Armorsmith:** Light/Medium/Heavy armor pieces, universal **Deflector Shields (PSGs)**, the jump pack, armor and shield modules. A licence at 1: Armor Experimentation (better grades) or Thrifty Plating (fewer materials). Perks: Shield Specialist (shields a grade better) or Contract Armorer, Armorer's Modules or Efficient Forging, Focused Experimentation or Production Line, Masterwork Armor or Ahead of the Curve ([Perks](PERKS.md#armorsmith)). Artisan terminals take its crafting orders and offer its supply runs.
- **Tailor:** Clothing (worn like armor, for the unarmored), armor-weave linings, and dyeing. Crafted clothing rolls a grade: the better the piece, the faster stamina comes back. A licence at 1 (crafting and dyeing take it): Fine Stitching or Thrifty Patterns. Perks: Lining Specialist or Contract Tailor, Master Dyer or Production Line, Focused Experimentation or Seasoned Tailor, Masterwork Clothing or Couturier ([Perks](PERKS.md#tailor)). Artisan terminals take its crafting orders and offer its supply runs.
- **Chef:** Food and drink: the open world's out-of-combat healing, and a clean, readable timed buff with each meal (Well Fed: more stamina, faster stamina, more health, more profession experience; one at a time), without SWG's 50-item stacking clutter. Cooked food rolls a grade: the better the dish, the longer Well Fed lasts. A licence at 1: Fine Cooking or Thrifty Pantry. Perks: Hearty Portions (two a recipe) or Contract Chef, Slow Simmer or Production Line, Focused Experimentation or Seasoned Chef, Masterwork Cuisine or Signature Dish ([Perks](PERKS.md#chef)). Artisan terminals take its crafting orders and offer its supply runs.
- **Architect:** Deeds for every house, guild hall, merchant tent, harvester, generator and factory, and furniture: storage, private crafting stations and decor ([Housing](HOUSING.md#part-5-the-architect-overhaul)). The generic small houses, personal harvesters and plain furniture are the basics; the rest are blueprints at city quartermasters. Graded: a better deed's structure costs less upkeep, holds more decor or harvests faster. Also field kits: rest spots, field barricades (your side takes less damage there) and field camps, graded (the better the kit, the longer it stands and the more it heals). A licence at 1: Structural Experimentation or Thrifty Builder. Perks: Efficient Design or Contract Builder, Deep Bore or Production Line, Focused Experimentation or Seasoned Architect, Masterwork Structures or Master Planner ([Perks](PERKS.md#architect)). Artisan terminals take its crafting orders and offer its supply runs.

### Wave 7B — Specialist Combat, Support, Social & Economy (8 Professions)

*Live since Stage 12: each ability, its perk's level and its numbers are in [`game/professions/specialists.ini`](../game/professions/specialists.ini); what's done and what's still open is in the [Roadmap](ROADMAP.md#stage-12-remaining-professions-waves-7b--7c--creature-mounts).*

- **Bounty Hunter:** a hunter of people (Ranger hunts creatures; slows and snares are a scout's). Bounty terminals offer marks of their own: taking one spawns a named outlaw and his gang 300 to 1,500 m out in the wilds, tougher with the hunter's level (a tier every 25 levels), gone again once the job ends; kill only, no capture. Opted-in players are marks too, paying 1,000 cr plus whatever other players have posted on them. Perks: a probe or HVT Spotting, a toxin dart or Marked for Death (its two buttons; wrist rockets are quartermaster weapons), then Bloodhound or Relentless, Big Game or Twin Charges, Collector or Clean Getaway ([Perks](PERKS.md#bounty-hunter)).
- **Smuggler:** a runner and slicer (Bounty Hunter hunts, Ranger scouts and slows, Merchant trades in the open), two buttons at most: Smoke Screen or a Flashbang that only blinds (the screen white, no HUD, no slow), and an EMP Disruptor or a Getaway (faster, and marks on you dropped). Contraband runs from bounty terminals (the underworld's work): one package at a time, pirates waiting near the drop (spawned like bounty marks), the package lost if you fall. Slicing weapons and armor from Smuggler 50: your own for 250 cr of parts, or another player's when they ask you from their datapad (500 cr to you). Perks: Post Slicer or Smooth Talker, Master Slicer or Hidden Compartments, Lucky or Black Market ([Perks](PERKS.md#smuggler)).
- **Squad Leader:** Battlefront Officer role, two buttons at most: an order for those around you (Rally or Steady Rally, carrying Shields Up or Press On when learned) and a supply drop or orbital strike; Squad Cohesion, Field Commander or Second Wind, and Spotter (whoever you shoot shows to your side) or Squad Spawn Point (your side spawns on you in battles). No special missions; orders work in the open world and in matches.
- **Doctor:** Healing and removing debuffs, in combat and out, two buttons at most: a healing dart or field dressing, and a bio cleanse or purge. What a heal does besides comes from perks: Splash or Lingering Bacta, the Defibrillator (a heal on the just-fallen revives) or Pharmacologist, Field Triage (everyone near) or Rapid Response. Plus pharmaceutical crafting (medpacks, antidotes, stims) and artisan crafting orders.
- **Ranger:** the wilderness scout, two buttons at most: Tracking (creatures on the map; a motion sensor in battle) or Camouflage, and a Snare Trap or Bolas; slows and snares are a Ranger's. Scout terminals offer hunts: taking one spawns a named beast ("Old Scar the Kreetle") somewhere within 100 m of the waypoint, tougher with the Ranger's level; the kill pays. Perks: Pathfinder or Keen Senses (enemies within 15 m show through cloak and smoke), Trapper or Hamstring (hits slow 10%), Survivalist or Scout Leader ([Perks](PERKS.md#ranger)). The Forward Camp is now the Architect's Tactical Field Camp kit.
- **Entertainer:** Unifies SWG *Musician* and *Dancer*—a **non-combat** profession (a performance won't start in a fight, and stops if the performer is hurt or fires). Its audience builds **Inspiration**, one long buff of their choosing from the performer's menu (`[inspiration]` in `specialists.ini`): combat ones perk sized (Second Wind, Endurance, Fleet-Footed, Steadfast, Composure) or progression ones (Studious: `xp_gain`, Renown: `faction_gain`). Every 5 s watched adds a minute (5 minutes for an hour), more with a band and a Flourish, up to an hour (a Virtuoso's hour and a half); a novice's is 60% as strong. It's kept with the character and counts down only while they play; it goes into queued matches with the loadout, where a death doesn't end it (one in the open world does). Holo-emitters record a performance anywhere (half speed); gigs take three minutes of performing by their venue, an audience or not. A performance left untouched pays less as it runs (`performance_xp`): a pulse's experience starts at a quarter of its old rate (6 + 6 per listener up to 8 + 3 per bandmate), eases down to a twentieth over the first hour, then to 1 a pulse over the next; an empty room's tips stop after an hour. Pressing Perform again while performing starts that clock over without restarting the dance; moving or the Cancel Action key (J) stops it. What they perform is the performer's choice, as in Galaxies (`core/performance.h`): `/startdance` (or `/changedance`) picks one of 7 Galaxies dances, each drawn with its own loop, and `/startmusic` (or `/changemusic`, `/song`) one of the 13 Galaxies songs, heard from the musician as the part recorded for their instrument (`instruments.ini`'s `Part`: the band's parts make up the song), at the wall clock's place in it so a band and its audience hear the same bar. Bare, each lists the choices. *Not done: the choice isn't saved with the character.*
- **Merchant:** the trader, no buttons and no licence (tiers from 5). Anyone sells on the bazaar: 10 listings, more with Merchant levels (30 at 100), a 6% fee falling to 2% at 100. Merchant experience comes from bazaar sales (the seller's), from buying from vendors, quartermasters and the bazaar's general store, and from selling junk to junk dealers (the only vendors who buy, and only junk). Perks: Shopkeeper (+5 listings) or Trader (fees 2 points lower), Shop Sign or Haggler (vendors 10% cheaper), Market Analytics or Appraiser (vendors pay 15% more), Bazaar Network (the bazaar from anywhere) or Merchant's Ledger, Tycoon (fees halved) or Trade Empire (+15 listings) ([Perks](PERKS.md#merchant)). Faction supply contracts are gone; player vendors wait for housing and cities.
- **Pilot:** the driver and flier, two buttons at most and no licence (tiers from 5: anyone drives). Pilot experience comes from time riding on the move (battle vehicles, speeders and mounts: 6 a minute), kills from a vehicle in battle, and its buttons. Perks: Hotshot (vehicles you drive 10% faster, your speeders and mounts too) or Gunnery (vehicle guns 10% harder), Field Repair or Evasive Maneuvers (buttons), Reactor Tuning (10% less vehicle damage) or Ejection Seat (thrown clear alive when it blows up, not in space), Afterburner (boost on no energy for 5 s) or Flares (explosives do nothing for 3 s; the game has no missile locks to break), Ace (a kill from your vehicle patches 10% of its health) or Armored Hull (15% less vehicle damage) ([Perks](PERKS.md#pilot)). Emergency Power is gone.

#### Instruments

A Musician plays an **instrument** (`Kind = instrument`, `game/items/instruments.ini`): the one in the loadout's **Instrument** gear slot, else the first one they carry. Without one, Perform refuses ("You need an instrument to play"), and a song stops if its instrument is put away mid-performance. A Dancer needs none. Everyone sees it played: Galaxies' own model in the right hand (its `hold_r`), or set down on the floor in front of the player (`Placed = yes`: the Ommni Box and the Nalargon), with Galaxies' musician loop for its shape (`Perform`: guitar, sax, bandfill, organ, ommni_box; every wind instrument uses the sax loop, as Galaxies has no looping horn clip). These are equipment, not looks: each rare one adds a little to a performance: **Audience Reach** (m over the Musician's 20), **Inspiration Built** (the audience's gain a pulse) or **Tips**.

| Instrument | Clip | Bonus | Drops from level |
|---|---|---|---|
| Slitherhorn | sax | none (the basic one) | never: The Show Must Go On hands it over; gear vendors sell a replacement |
| Fizz | sax | Tips +10% | 1 |
| Fanfar | sax | Reach +4 m | 8 |
| Kloo Horn | sax | Inspiration +8% | 8 |
| Chidinkalu Horn | sax | Tips +20% | 8 |
| Ommni Box (placed) | ommni_box | Reach +6 m | 12 |
| Mandoviol | guitar | Inspiration +8%, Tips +10% | 20 |
| Traz | sax | Reach +3 m, Inspiration +6% | 20 |
| Bandfill | bandfill | Reach +3 m, Tips +15% | 20 |
| Nalargon (placed) | organ | Reach +5 m, Inspiration +12% | 35 |

Every instrument but the Slitherhorn drops only from the open world's humanoid foes (outlaws, troopers), as the finer Sabacc cards do (`loot.h` `roll_instrument_drop`): 0.4% a kill at level 1 rising to 1.5% at level 100, one whose drop level the foe has reached, the dearer ones (SellValue) rarer. Galaxies' own Musician order (`performance.iff`'s skill per instrument) sets the drop levels. *ASSUMPTION: bonuses, odds and drop levels are a starting point, to tune in play.* Galaxies' Figrin D'an organ (`rebos_organ`) is missing from the 2005 client data, and its Max Rebo organs reuse the Nalargon's model, so none of those is an item. *Not done: the instruments' own songs (performance.iff names each one's sound files).*

- **Politician:** founds and runs player cities ([Housing](HOUSING.md), Part 6). No buttons; a licence at 1, Civic Planner (a city's civic structures 15% cheaper to keep) or Campaigner (48 hours, not 24, for a new city's first citizens), then the city specializations a mayor's city may take ([Perks](PERKS.md#politician)). Its own trainers teach it: a Councilor beside the Trader in each of the 20 towns that have one. Experience comes from running a city: citizens moving in, its founding and its ranks (H8a), and civic structures, weeks in office and taxes spent as those come.

*Parked:* **Jedi / Force** remains parked/undecided per [Design](DESIGN.md#open-questions).

### Wave 7C — Companions & Bio/Robotics Ecosystem (4 Professions)

*Live since Stage 12: companion templates (127 creatures: every species the planets and the Legacy spawn but droids and one-of-a-kind bosses; 6 droid chassis), droid modules and mounts are in `specialists.ini` too.*

- **Bio-Engineer:** DNA from wildlife becomes engineered **creature eggs** (at a Food & Chemical station's Gene Lab, from the licence; the sample case holds 100 and shows in the datapad's Lab, where eggs are hatched); organic armor tissues and stim additives are crafted at a workbench from resources (the Lab no longer grows them). A licence at 1, one button at most: DNA Sampling (the button) or Field Harvester (no button: half the creatures you kill give a sample, 10% lower). Perks: Hybrid Vigor (spliced eggs +10% health and damage) or Twin Clutch (one egg in five comes as two), Gene Splicer (a two-sample egg takes the better quality) or Tissue Culture (crafted tissues and additives two at a time), Mutation (one egg in seven +15% to a trait) or Geneticist's Notes, Master Geneticist (eggs +10%, samples +5%) or Tactical Strain (hatched creatures bred small: tactical-sized, even in battles) ([Perks](PERKS.md#bio-engineer)).
- **Creature Handler:** wild creatures as companions, two buttons at most. A licence at 1: Beast Tamer (the Tame button) or Breeder (no taming; hatched creatures 10% stronger). The tier you can tame and mounts (50) are levels, not perks; commands (attack, guard, follow) are free keys. Perks: Frenzy or Mend Companion (buttons, for every creature fielded), Pack Leader (+15% health) or Fierce Bond (+15% damage), Steady Hand (Tame drugs the creature as it begins and bonds in 3 s: the tranquilizer dart folded in) or Quick Recovery (half the wait after one falls), Beast Master (taming 15% likelier, tamed 10% better) or The Pack (two companions out at once in the open world; a battle loadout still has one Companion Slot) ([Perks](PERKS.md#creature-handler)).
- **Droid Engineer:** Modular droids, crafted at a Weapon & Droid station like any schematic: a chassis's schematic with plug-in Core, Primary Function, and Utility modules (crafted first, as items) in its bays ([CRAFTING.md](CRAFTING.md#droids)), and repair kits (speeders went to the Shipwright). A licence at 1, no buttons; the chassis and modules you can build stay levels. Perks: Precision Assembly (droids 5% better) or Salvage Engineer (20% fewer materials), Extra Bay (a droid you build has one more module bay) or Repair Bay (advanced kits, four at a time, 60%), Hardened Circuits (half the extra ion damage) or Engineer's Notes, Refit (change a carried droid's modules: module items fitted, those taken out given back) or Field Kits (repair kits two at a time), Masterwork Droids or Heavy Industry. Extra Bay and Hardened Circuits stay with a droid when it's sold ([Perks](PERKS.md#droid-engineer)).
- **Droid Operations:** fielding droids, mirroring Creature Handler so pure crafters sell combat droids to frontline operators. A licence at 1, two buttons at most: Remote Repair (the button) or Self-Repair Routines (droids mend out of a fight). The chassis you can field stay levels. Perks: Overcharge or Self-Destruct (buttons), Reinforced Frame (+15% health) or Targeting Uplink (+15% damage), Sensor Link (recon and support reach further) or Quick Reboot (half the wait), Combat Programming (attacks 25% faster, Overcharge twice as long) or Droid Commander (two droids out at once in the open world, or a droid beside a creature) ([Perks](PERKS.md#droid-operations)).

### Support Scopes

Combat Medic is retired so the support professions don't step on each other. Each owns one job:

| Profession | Owns | Doesn't |
|---|---|---|
| **Doctor** | Healing and removing debuffs, in combat and out (abilities), and the pharmaceuticals others carry | Buffs, damage |
| **Chef** | Out-of-combat healing in the open world (food and drink); some dishes add a buff | In-combat healing |
| **Squad Leader** | Short in-combat buffs, plus the captain's kit (marks, spawn beacon, supply drops, strikes) | Long buffs |
| **Entertainer** | Inspiration: one long buff (combat or progression) that takes a long sitting to build, carried into matches; non-combat | Anything in a fight |

- **Medpacks vs food:** a medpack is tactical gear (the Tactical slot, `secondary` in data, kept like a grenade, `Archetype = medpack`) that heals its user in a fight, at once (Bacta Stimpack, Trauma Medpac) or over time (Bacta Infusion Pack), a few times a life; its grade and Mk move its heal. The vendors' and loot's Bacta Stimpack and Advanced Medpac are medpacks too (ids `supply_bacta_stim`, `supply_medpac_adv`, kept for saved characters), not food. Food, and any other supply that heals, can't be used within 10 s of being hurt or landing a hit (`out_of_combat_delay`). A Doctor *can* heal out of combat, but food is what that's for, which keeps Doctor's scope narrower than it looks.
- **Crafting orders:** artisan mission terminals offer orders for crafted items (a `craft_order` job): take one, come back to the terminal holding the items (not in a loadout), and they're handed in for credits and the profession's experience. Every crafting profession's schematics (`artisan_order_professions`; a terminal offers those of the ones you're trained in). A weapon's or armor's order sometimes asks a Mk (up to the crafter's top), and it, clothing, a meal or a structure kit Fine or better, for more pay; only what meets it counts. Artisan terminals also offer **survey missions** (Surveying: a resource kind at a minimum concentration, 300 m or more out); harvest, flora surveys and harvest missions come with Foraging, guarded wreck missions with Salvaging; **supply runs** with the crafters (a few of an item carried to another town's terminal on the planet, paid by the distance; weapons, armor and shields perhaps to a faction terminal).
- **Terminal jobs are quests:** everything a profession's mission terminal offers (bounty marks and contraband runs, hunts, gigs, crafting orders, supply runs, survey, harvest and wreck missions, faction orders) is offered, taken and tracked as a mission in the quest journal, with a general terminal's lairs and camps: the same offer list, the quest log and tracker, waypoints and target markers, Abandon, and the same five-mission limit (`max_active_missions`). The server keeps each one's state (`core::Job`, its quest id `mission:job:<n>`) and plays its kind's rules; they aren't saved, and end when their character leaves. A job takes its profession trained (level 1) to accept. A wreck is its mission's quest object, used with the interact key.
- **Faction terminals** (Imperial and Rebel mission terminals): for anyone the side doesn't hate (`RepTier::hated`), as hard as their combat level (a tier every 25). **Destroy:** a squad of the other side's troopers at a site out in the wilds, every one down (they come from `game/hubs/faction_troops.ini`, four of each side's tiers, spawned only by these missions through the population, `on_spawn_squad`). Each planet brings them up to its outlaws (`scale_troops_to_planet`, 2026-12-07): a tier-t trooper fights at the planet's lowest outlaw level + t - 1 (Dathomir's 79 to 82, Tatooine's as written), its health and XP grown as the outlaws' are, and its planet's copy of `loot_faction_*` pays credits for that level. **Recon:** hold a site for 10 s. **Dispatch:** carry orders to the same side's terminal in another town, 300 m or more off. Each pays credits, faction points and standing with the side (40 a tier; half that off the other side's, as a battle's rewards), city reputation with the terminal's town, and experience to the loadout's professions, as a quest's does. The troopers' models are exported with each city (`export_people`), so a city exported before them needs exporting again.
- **Bio damage** stays in players' hands: Bounty Hunter's toxin dart now, and Doctor-crafted bio ordnance for Heavy Weapons later (light armor's bio resistance depends on it).
- **Posted bounties:** at a bounty terminal (a player mark's offer, Post) anyone may put credits (at least 500) on an opted-in player; they're held, paid to the hunter who collects on top of the base 1,000, and given back if the mark opts out or nobody collects within 24 hours (`posted_bounties`, saved with the world).
- **Tolerated overlaps for now:** Squad Leader's supply drop (health and ammo) and Ranger's forward camp (heals). Cut them if they prove too strong.

### SWG Profession Crosswalk

| Classic SWG Profession | Destination in Stage 7 |
|---|---|
| Artisan, Marksman, Brawler, Scout, Medic | Dissolved into Wave 7A/7B 1–100 professions (no throwaway starter gates) |
| Pistoleer, Carbineer, Rifleman, Commando | **Pistols**, **Carbines**, **Rifles**, **Heavy Weapons** + **Tactician** |
| Fencer, Swordsman, Pikeman, Teräs Käsi Artist | **Melee** (consolidated) |
| Weaponsmith, Armorsmith, Tailor, Chef, Architect, Shipwright | **Weaponsmith**, **Armorsmith**, **Tailor**, **Chef**, **Architect**, **Shipwright** (speeders now, ships later) |
| Bounty Hunter, Smuggler, Squad Leader, Ranger | **Bounty Hunter**, **Smuggler**, **Squad Leader**, **Ranger** |
| Doctor, Combat Medic | **Doctor** (Combat Medic retired: its healing to Doctor, its toxin dart to Bounty Hunter) |
| Musician, Dancer | **Entertainer** (unified) |
| Merchant | **Merchant** |
| Image Designer | Not a profession: an NPC service one day |
| Bio-Engineer, Creature Handler, Droid Engineer | **Bio-Engineer**, **Creature Handler**, **Droid Engineer** + **Droid Operations** |
| Pilot (JTL) | **Pilot** (Stages 6 & 8) |
| Politician | **Politician** (player cities: [Housing](HOUSING.md), Part 6) |
| Jedi | Parked / Undecided ([Design](DESIGN.md#open-questions)) |
| *(New)* | **Unarmored**, **Light/Medium/Heavy Armor** (4), **Surveying & Mining**, **Foraging & Harvesting**, **Salvaging**, **Droid Operations** |

---

## Special Attention: Animal Taming

Animal taming bridges open-world Tatooine exploration and instanced Battlefront matches without breaking corridor pathing or flooding the screen with pets.

1. **Bio-Engineer → Creature Handler Pipeline:**
   - **Bio-Engineer** samples DNA from Stage 5 creatures and crafts customized **creature eggs** (inheriting traits, resistances, and colorations), alongside organic armor tissues and stim additives.
   - **Creature Handler** tames wild creatures via an active loop—approach calmly, use bait or tranquilizer darts, and complete a short bonding sequence (profession level gates max creature tier/ferocity)—or hatches Bio-Engineered eggs.
   - Tamed creatures live in a **Datapad / Stables roster** and can be swapped out of combat.
2. **Context Ping UX (No `/tellpet` Macros):**
   - A single pet-command key uses Battlefront-style context pings: ping an enemy = *Attack / Harass*; ping ground = *Hold / Guard*; double-tap = *Follow / Recall*.
   - Leveling 1–100 unlocks **behavior modules** (Flank, Sniff Stealth/Mines, Fetch Loot, Interception/Stagger) and **Creature Mounts** (connecting to Stage 6).
3. **Open World vs. 32v32 Match Rules:**
   - **One active companion at a time** (pet *or* combat droid—never multi-pet swarms).
   - **Open World:** Full roster allowed, including mounts (dewback, bantha, kaadu) and large predators (rancor, kimogila, etc.) for hunting, lairs, and open-world GCW.
   - **Instanced 32v32 Matches:** Deployable pets are restricted to **tactical-sized beasts** (humanoid-or-smaller footprint such as vornskr, sand panther, gurreck, nexu) so they path cleanly through doors and corridors on `core::NavGrid` without body-blocking teammates. Match pets have clear team silhouettes, readable HP, and a respawn cooldown on death.

---

## Special Attention: Combat Robots

Combat and support droids run directly on the existing `core::Bot` + `core::NavGrid` simulation and fit Battlefront's sandbox naturally.

1. **Modular Droid Crafting (Droid Engineer, 1–100):**
   - **Chassis** (from SWG droid models): compact recon (MSE-6, Probe), support (R2/R4, Gonk, Surgical), light combat (Probot, Battle Droid), and heavy combat (Droideka / Heavy Combat Chassis).
   - **Plug-in Bays** (bay count scales with chassis tier, keeping assembly to 1 step + modules):
     - *Core / Armor:* HP, movement speed, damage-type mitigation.
     - *Primary Function:* light blaster, repeater, stun/EMP emitter, repair beam, bacta spray, ammo dispenser, or scanner/jammer.
     - *Utility / World:* portable workbench, mobile salvage/storage, survey assist, or detpack carrier.
2. **Crafting vs. Field Command (Droid Operations, 1–100):**
   - **Droid Engineer** builds and upgrades chassis and modules.
   - **Droid Operations** certifies fielding higher-tier combat chassis, remote repair, tactical overcharges, and battlefield positioning—ensuring a real market between engineers and frontline players.
3. **Open World vs. 32v32 Match Rules:**
   - Shares the **1 active companion limit** and **cooldown on destruction** with tamed pets.
   - Uses the same **single-button context ping** (*Attack*, *Guard Point*, *Follow*, *Recall/Repair*).
   - **Clear Battlefield Roles & Counterplay:**
     - *Recon / Probe:* spots enemies on minimap, light harassing fire, low HP.
     - *Support:* mobile mini health/ammo/repair unit (weaker than fixed map droids, destructible).
     - *Combat:* sustained fire or point defense. All droids take bonus **`DamageType::electro` (EMP/ion)** damage so anti-droid counterplay works natively through Stage 1/4 damage types.

---

## Architecture & Persistence Hooks

- **Data-driven definitions (`core/`):** Profession trees and their perks, schematics, resource classes, and companion templates live in data files and simulate in C++ `core/` (see [Architecture](ARCHITECTURE.md#persistence)).
- **Persistence (`core::CharacterStore`):** Character profession levels/XP, Material Vault contents, Recipe Presets, and stabled pets/droids persist through the persistence interface (SQLite now, Postgres later). Since Stage 12, datapads (companions), DNA samples and the bounty opt-in are per-character extras, and the bazaar is world extras (`get_extra(0, ...)`).
- **Specialist rules (`core/specialist.h`, Stage 12):** abilities and their effects, timed buffs and debuffs as loadout gear (so clients predict with them), companions, taming, eggs, droid modules, terminal jobs, bazaar fees and price trends, and slicing. A `core::Loadout` carries its abilities, specialist levels and Companion Slot companion into matches.
- **What others see (`net::FieldAction`):** using an ability, surveying, foraging, harvesting or salvaging a body, salvaging an item or a wreck, crafting and dyeing are shown to everyone within 120 m (cloaked enemies excepted), as Galaxies showed them. The server reports what each character is doing: the action, its target or aim, a count that tells a repeat apart, and whether it's under way (a channel or a survey, shown while it lasts; anything else for 2 s). [action_looks.ini](../game/professions/action_looks.ini) gives each action a Galaxies animation, which the body plays once or over and over while the action is under way, and a Galaxies client effect (`.cef`: particles and sounds) played on the user, on the target or where it's aimed. A clip that holds something has it in the hand while it plays: `all_b_int_use_datapad` a datapad, in the left hand ([held_props.ini](../game/items/held_props.ini)). `swgtool export-species --clips-from` exports its animations with every species, and `bf2tool export-character --clips-from` with every bodysuit. `swgtool export-effects` exports its client effects into `imported_assets/effects/swg_actions/`. A new action needs a line in the ini and a re-export.
- **Loadouts (`core/loadout.h`):** Extends Stage 4 loadouts with the universal **Deflector Shield** slot and **1 Companion Slot**. What a character has learned (`ProfessionProgress`: perks, and what's been paid for) applies to all of them (`apply_profession_perks`).
- **Item compatibility:** Crafted weapons, armor, shields, and enhancement modules remain standard Stage 4 item instances with rolled/experimented stat values inside their sidegrade band.
