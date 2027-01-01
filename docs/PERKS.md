# Trainer Perks

The rework of what professions teach. It replaces milestones at 1 / 25 / 50 / 75 / 100 ([Professions](PROFESSIONS.md)) with two perks to choose between at each tier. Weapons and armor were first; then Squad Leader, Doctor and Entertainer, gathering and crafting, Bounty Hunter, Smuggler, Ranger, Merchant, Pilot, Bio-Engineer, Creature Handler, Droid Engineer and Droid Operations (2026-11-27). Every profession teaches perks now; the milestone code is gone (`learn_milestone`, `[milestone]`, ranks).

Status: **built** (see Order of work): the rules, the cap, trainers, licences, and all 90 perks. The tags say what each needed: nothing new, a trigger (**T**), or a new mechanic (**N**; [Mechanics](#mechanics)).

## Why

The old milestones were a fixed chain of small multipliers that every character eventually owned. Some were straight upgrades nobody would skip (reload ×0.95 on your main gun, training away your armor's drag). Others were too small to feel (strafe ×1.03, jump ×1.05). None of them were a choice.

## Rules

- **Perk levels: 5, 25, 45, 65, 85.** They fall between the Mk gear levels (10, 20 … 100), so every five levels brings either new gear or a new perk.
- **Choose A or B.** Each perk level offers two perks, and a character can know one of them. That's at most five perks per profession.
- **No chain.** A perk needs only its profession's level. Dropping one never takes others with it, so a Melee 85 perk can be learned alone. That's why the 85 perks are the most defining, not the strongest.
- **Ten combat perks and ten non-combat perks per character** (2026-11-27; it was ten in all), across all three loadouts. Combat: weapons, armor, Bounty Hunter, Smuggler, Squad Leader, Doctor, Ranger, Pilot, Creature Handler, Droid Operations. Non-combat: gathering, crafting, Entertainer, Merchant, Bio-Engineer, Droid Engineer (`Pool =` in professions.ini). Licence perks count too. A fighter no longer gives up gathering or crafting to fight well, but within a pool nothing is free.
- **Advanced trees.** An advanced profession's perks are abilities (`Ability =`), switches the server looks for (`Grants =`), or stat changes. Its tiers are 5 / 25 / 45 / 65 / 85, or **1** / 25 / 45 / 65 / 85 (`FirstPerk = 1`) when you can't do it at all without its first perk: then either level-1 perk is its licence, and it's free (Squad Leader: two kinds of rally; Doctor: a healing dart or field dressing, which also licenses medicine; Entertainer: Musician or Dancer). Tiers from 5 (`FirstPerk = 5`, the default) are for a profession you can practise without a perk; none does now.
- **Two buttons at most.** No profession adds more than two abilities to a character's bar: two of its tiers are a pair of buttons (one of each pair learned), the rest passives. The Force is the one exception (the user's choice, 2026-12-15): three, at 5, 45 and 85 (docs/JEDI.md). Using a profession's abilities earns its experience. A perk's switches travel with a loadout into a match (`Loadout::grants`), so they work there too. Squad Leader's Shields Up and Press On ride on its orders; Doctor's Splash, Lingering Bacta, Defibrillator and Field Triage are what its heal does besides; Spotter and Squad Spawn Point replace Mark Target and the beacon.
- **The level-1 perk is the licence.** A non-combat or specialist profession's level-1 perk (`FirstPerk = 1`) is what lets you do its activity at all: survey and harvest, craft its schematics, heal, hatch, perform. Without it you can't, and you earn none of its experience. To level a profession you hold its level-1 perk while you do it; give it up later and you keep the level, and learning it again is free.
- **No slots.** Active Specialization Slots are gone. What a character has learned works everywhere: a weapon perk whenever you fight with that profession's weapons, an armor perk whenever your armor is that class, a specialist's abilities in every loadout. The cap does the limiting the slots did. Levelling stays uncapped: every profession can reach 100.
- **Trainers.**
  - Learning a perk the first time costs credits (`perk_cost` at the perk's level: 500, 500, 2,500, 7,500, 20,000).
  - Learning a perk you've paid for before is free.
  - Giving a perk up is free.
  - Both learning and giving up happen at that profession's trainer, so trying things costs nothing, but rebuilding a whole character means a trip around the trainers.
- **No more ranks** (`RankEvery`) and no level-1 certifications for weapon and armor professions. Mk gear is the reward for levelling.
- **Perks change how you play, or trade one thing for another.** None adds flat damage or health ([Design](DESIGN.md): gear spans about 2×).
- **Tacticals aren't Heavy Weapons.** Grenades, mines, traps, utility shots and gadgets (`grenade`, `placed`, `utility`, `gadget`; not medpacks or jump packs) are the **Tactician's** (2026-12-05). A kill is credited to the weapon that dealt it, not the one in hand (`GameServer::credit_profession`, set by `explode`), so a grenade's kill levels Tactician though a rifle's out by the time it bursts. A gadget that harms nobody (a dispenser, a repair tool, a stealth field) earns 80 experience a use, at most once every 5 s (`tactician_use_xp`). Their marks need Tactician's level, as any weapon's need its profession's.

## The perks

Tags:
- No tag: today's stat and weapon fields are enough, so it's an ini entry.
- **T**: works on a trigger (below).
- **N**: a new mechanic (below).

### Pistols (`pistol`, `scatter_pistol`)

| Level | A | B |
|---|---|---|
| 5 | **Quick Draw**: swap to and from pistols 40% faster | **Cool Holster**: pistol heat drains twice as fast while holstered, and a pistol with a clip reloads itself there (N) |
| 25 | **Snap Shot**: the first shot after a 1 s pause is perfectly accurate (T) | **Stun Rounds**: 15% chance on a hit to slow the target 20% for 1.5 s (T: `Chance`) |
| 45 | **Fan the Hammer**: after a roll, pistols fire 30% faster for 3 s (T) | **Dead Man's Draw**: when your shield breaks, for 2.5 s the swap to your pistol is instant and it builds no heat, or uses none of its clip (T) |
| 65 | **Roll Shot**: pistols fire while you roll (N) | **Execution**: pistol hits on a target under 25% health always crit (T) |
| 85 | **Deadeye**: a pistol headshot kill clears its heat (or fills its clip) and gives back a roll's stamina (T) | **Ricochet**: pistol bolts bounce once off walls (N) |

### Carbines (`carbine_burst`, `scatter`)

| Level | A | B |
|---|---|---|
| 5 | **Burst Control**: spread grows 35% slower as you keep firing (`bloom`) | **Tight Choke**: scatter guns' spread 15% tighter (its own `Archetypes`) |
| 25 | **Combat Reload**: sprinting doesn't hold up a reload (N; without it, sprinting pauses one) | **Adrenaline**: a kill gives back 40 stamina (T) |
| 45 | **Breacher**: 30% more damage to Deflector Shields (`shield`) | **Suppressing Burst**: hits slow the target's sprint 20% for 1 s (T) |
| 65 | **Close Quarters**: a hit within 12 m makes spread settle 40% faster for 1.5 s (T) | **Flanker**: 15% more damage on hits from behind (N) |
| 85 | **Overclock**: once every 20 s, an emptied clip is reloaded at once; on heat, an overheat vents (T) | **Chain Breach**: each kill within 5 s of the last restores 15% shield (T) |

### Rifles (`rifle_auto`, `sniper`, `beam`)

| Level | A | B |
|---|---|---|
| 5 | **Long Barrel**: full damage carries 20% further (`range`) | **High Velocity**: bolts fly 40% faster, as far (`velocity`) |
| 25 | **Braced**: crouching's accuracy bonus 1.8× instead of 1.4× (T) | **Suppression**: automatic-rifle hits stop the target's stamina coming back for 1.5 s (T) |
| 45 | **Spotter**: hits while zoomed mark the target for your side for 4 s (T: `Aimed`, `Mark`) | **Rhythm**: each hit on the same target within 1.5 s of the last puts a shot back in the clip from the spare rounds; a beam loses heat (T; an overheated gun still cools to its threshold before it fires again) |
| 65 | **Headhunter**: headshots ×1.25, body shots ×0.9 (N) | **Overwatch**: after 2 s crouched and still, 3 of every 10 shots come from the spare rounds, not the clip (a beam: 30% less heat), and no bloom (T) |
| 85 | **One Shot**: a sniper kill reloads the rifle at once (T) | **Piercing Round**: sniper bolts go through the first body (N) |

### Heavy Weapons (`heavy_launcher`, `beam_cannon`, `flamer`)

| Level | A | B |
|---|---|---|
| 5 | **Quick Loader**: launchers reload 20% faster | **Heavy Lifter**: a heavy weapon's run-speed penalty halved (N) |
| 25 | **Cool Running**: heavy weapons build 20% less heat | **Braced Launch**: crouched, 40% less launcher spread (T) |
| 45 | **Tank Buster**: 25% more damage to vehicles and turrets (`vehicle`) | **Proximity Fuse**: rockets burst when they pass within 1.5 m of an enemy (N) |
| 65 | **Shaped Charge**: 20% wider blasts, 10% less damage at their center (N) | **Pyro**: burns (and other hit effects) from your weapons last 50% longer (N) |
| 85 | **Bombardment**: a kill with a heavy weapon reloads it at once (T) | **Danger Close**: 60% less damage from your own blasts, enough to rocket-jump (N) |

### Melee (`melee`, `melee_2h`)

Block and parry already work against melee.

| Level | A | B |
|---|---|---|
| 5 | **Swift Strikes**: attack 8% faster (`speed`) | **Long Reach**: 15% more reach (`reach`) |
| 25 | **Lunge**: 30% longer lunge (`lunge`) | **Iron Guard**: blocking costs half the stamina, and a block lets 30% through instead of 45% (N) |
| 45 | **Deflect**: a block turns aside blaster bolts from the front, for 10 stamina each (N) | **Shield Breaker**: Deflector Shield disruption ×1.5 (`disrupt`) |
| 65 | **Riposte**: a 60% longer parry window, and your next hit within 1.5 s of a parry crits (N) | **Bloodrush**: a kill restores 25% shield and stamina (T) |
| 85 | **Teräs Käsi Master**: attack out of a roll, and the third hit in a row on one target staggers twice as long (N) | **Sweeping Blows**: two-handed hits knock back and go through a block, not a parry (N) |

### Tactician (`grenade`, `placed`, `utility`, `gadget`)

SWG's Commando taught demolitions; here it's its own line, taught by the Heavy Weapons trainers. Its stat perks (Bandolier, Blast Discipline) work while a tactical is carried.

| Level | A | B |
|---|---|---|
| 5 | **Quick Hands**: tacticals ready again 25% sooner (`speed`) | **Wide Burst**: blasts 15% wider, 10% softer at their center (N) |
| 25 | **Lingering Charge**: hit effects from your tacticals last 40% longer (`effect`) | **Bandolier**: -20% ammo use, every fifth grenade, mine or shot free (`ammo_saving`) |
| 45 | **Sapper**: 25% more damage to vehicles and turrets (`vehicle`) | **Blast Discipline**: half the damage from your own blasts (`self_blast`) |
| 65 | **Shaped Charge**: blasts 20% tighter, 15% harder at their center (N) | **Dug In**: crouched, tacticals ready 30% sooner (T) |
| 85 | **Chain Reaction**: a tactical kill, then 6 s of tacticals twice as quick (T) | **Slip Away**: a tactical kill, then 15% faster on foot for 4 s (T) |

### Unarmored

| Level | A | B |
|---|---|---|
| 5 | **Light on Your Feet**: run 4% faster | **Tumbler**: rolls cost 40% less stamina (`roll_cost`) |
| 25 | **Second Wind**: stamina comes back 15% faster | **Slide**: crouch out of a sprint to slide for 0.8 s instead of rolling, still shooting (N) |
| 45 | **Evasion**: 30% less damage while rolling (T) | **Double Roll**: roll again in the second half of a roll (N) |
| 65 | **Acrobat**: jump 15% higher | **Untouchable**: after 4 s without a hit, run 8% faster until you're hit (T) |
| 85 | **Ghost Step**: when your shield breaks, 2 s of sprinting 25% faster for no stamina (T) | **Featherweight**: sprint 6% faster for 15% less stamina |

### Light / Recon Armor

| Level | A | B |
|---|---|---|
| 5 | **Insulated Weave**: 5% more electro and bio resistance | **Scout's Pace**: sprinting drains 10% less stamina |
| 25 | **Low Profile**: your shots don't show you on enemy radar (N; everyone is off it unless firing) | **Quick Recharge**: your shield starts recharging 25% sooner (`shield_delay`) |
| 45 | **Antitoxin**: burns, poisons and slows last 40% less (`effect_resistance`) | **Quiet Step**: creatures and outlaws notice you from 40% closer (N; there are no footstep sounds to silence yet) |
| 65 | **Fleet**: sprint 6% faster, 15% less shield capacity | **Overcharge**: your shield recharges to 120%, and the extra drains away over 6 s (N) |
| 85 | **Pathfinder**: run 20% faster for 2 s after a roll (T) | **Vanish**: when your shield breaks, cloak for 1.5 s, once a minute (T) |

### Medium / Battle Armor

| Level | A | B |
|---|---|---|
| 5 | **Battle Drill**: medium armor's run penalty halved | **Conditioning**: 15 more stamina (`max_energy`) |
| 25 | **Adaptive Plating**: hit by a damage type, 10% more resistance to it for 6 s (T) | **Shield Harmonics**: your shield recharges 25% faster (`shield_recharge`) |
| 45 | **Field Dressing**: 20% more healing received (`healing_received`) | **Ammo Webbing**: -25% ammo use, every fourth shot or throw free (N) |
| 65 | **Rally**: a kill starts your shield recharging at once (T) | **Steady Stance**: half the stagger and knockback (N: a stagger stat) |
| 85 | **Second Chance**: once a life, a killing hit leaves you at 1 health with 1 s of half damage (T) | **Tactical Swap**: swap weapons twice as fast, and the holstered one reloads itself (N) |

### Heavy / Assault Armor

| Level | A | B |
|---|---|---|
| 5 | **Braced Frame**: 35% more blast knockback resistance (`explosion_push_resist`) | **Assault Stride**: heavy armor's run penalty halved |
| 25 | **Anchor**: crouched, 10% more mitigation and no knockback (T) | **Bulwark**: 20% more shield capacity, recharging 15% slower |
| 45 | **Blast Padding**: 8% more explosive resistance | **Shoulder Charge**: sprint into an enemy to stagger them for 0.8 s, every 4 s at most (N) |
| 65 | **Reactive Plating**: 25% of the explosive damage you take refills your shield (N) | **Ablative**: the first hit within 5 s of your shield breaking does half damage (T) |
| 85 | **Juggernaut**: immune to snares and stagger (N) | **Last Stand**: under 25% health, 20% more mitigation and faster reloads; a gun on heat clears an overheat in 0.8 of the time (T) |

### Gathering and crafting

Every one starts at **1**: either level-1 perk is its licence (gather, or craft its schematics and fill its artisan terminal orders) and is free. Each is being given perks of its own, one at a time (gathering first, 2026-11-28); until its turn, its perks are numbers the server sums by name (`Bonus = <key> <value>`), the same five per kind, named for each profession. A workbench's work orders are gone: crafting orders are the artisan terminals' ([Professions](PROFESSIONS.md)).

#### Surveying

A licence at 1; no buttons. Survey missions come from artisan terminals (`JobKind::survey`): a resource kind at a concentration that climbs with the surveyor's level (45% at tier 1 up to 85%), extracted 300 m or more from the terminal (`survey_mission_distance`).

| Level | A | B |
|---|---|---|
| 1 | **Prospector's Scanner**: 15% more per extraction (`yield`) | **Quick Extraction**: extracting takes 4 s, not 6 (`extract_time_for`) |
| 25 | **Rich Veins**: 30% more at 60% concentration or richer | **Close Spacing**: ground worked out for 10 m, not 25 |
| 45 | **Twin Seams**: 15% chance of a double haul | **Survey Missions**: survey missions pay 50% more (`order_pay`) |
| 65 | **Core Sample**: a quarter as much again of the richest other resource there | **Seasoned Prospector**: 25% more Surveying experience |
| 85 | **Mother Lode**: double at 80% concentration or richer | **Rare Finds**: one extraction in 20 turns up a few of the finest-quality resource of its kind on the planet |

#### Foraging

A licence at 1; no buttons. Artisan terminals offer a flora survey (as Surveying's) and a harvest mission (`JobKind::harvest`): so many units of one organic, counted only as they're harvested after taking it (`harvest_remains`), handed in from the vault at the terminal.

| Level | A | B |
|---|---|---|
| 1 | **Field Skinning**: 15% more per harvest and flora extraction (`yield`) | **Quick Hands**: flora extraction 4 s, flora ground worked out for 10 m |
| 25 | **Big Game**: twice from a body of 1,000 health or more (`big_game_health`) | **Full Carcass**: half as much again from every body, split over its hide, meat and bone like any harvest (until 2026-12-29, when every harvest began giving all of them: hide, meat and bone from every body, half of each) |
| 45 | **Bountiful Harvest**: 15% chance of a double haul | **Harvest Missions**: harvest and flora survey missions pay 50% more (`order_pay`) |
| 65 | **Lush Patches**: 30% more flora at 60% concentration or richer | **Seasoned Forager**: 25% more Foraging experience |
| 85 | **Field Dresser**: creatures you kill harvested where they fall (no channel) | **Plentiful Land**: double the flora at 80% concentration or richer |

#### Salvaging

A licence at 1; no buttons. A droid's remains (or a walker's: `mechanical_look` on the NPC's template, creature or bandit alike) are Salvaging's, a creature's Foraging's; a humanoid's body leaves nothing (`net::Remains::none`): the gear it drops is its salvage, looted and broken down. Salvaging a droid's remains is a 4 s channel (`droid_channel`), a wreck's 10 s; harvesting a creature's remains (Foraging's) is the same 4 s channel (`creature_channel`, `corpse_channel_time`, bug report 157): out in the world a salvage or a harvest holds you still (`salvage_channel`: no moving, firing or using) behind a progress bar, until it's done or Cancel Action stops it (the remains left to take again). Breaking an item down stays flat for everyone (6 alloy, 3 from junk); breaking down your own craft, or what a vendor or quartermaster sold, pays the 10% floor of its experience ([XP balance](XP_BALANCE.md)). Artisan terminals offer wreck missions (`JobKind::salvage_site`): a wreck out in the wilds, a named gang guarding it; with them down, 10 s salvaging at it (`SpecialistRequest::salvage_site`, a channel) gives a large haul. The wreck is a usable object like a quest's (`_usable_objects` in hub_ui.gd): the first of `WRECK_LOOKS` the planet's city export has, used with the interact key.

| Level | A | B |
|---|---|---|
| 1 | **Scrapper**: 15% more per salvage (`yield`) | **Tinkerer**: breaking an item down gives back the modules crafted into it and the augments fitted in it |
| 25 | **Reclaimer**: breaking down, +15% a Mk, Fine ×1.5, Exceptional ×2 | **Circuit Recovery**: weapons, shields and droid parts give electronics too |
| 45 | **Spare Parts**: 15% chance of a double haul | **Wreck Missions**: wreck missions pay 50% more (`order_pay`) |
| 65 | **Wreck Diver**: a wreck in 5 s, 30% more from it | **Seasoned Salvager**: 25% more Salvaging experience |
| 85 | **Battlefield Scavenger**: droids you kill salvaged where they fall, no channel | **Treasure in the Trash**: one salvage in 10 turns up a crafting module or augment |

#### Weaponsmith

A licence at 1; no buttons. Artisan terminals take Weaponsmith crafting orders (a weapon's sometimes at a Mk, up to the crafter's own top, or Fine or better, for more pay) and offer supply runs (`JobKind::supply_run`): a few of an item made and carried to another town's artisan terminal on the planet, or a weapon to a faction terminal whose side doesn't hate you, paid by the distance and handed over on arrival. Orders and supply runs take only items you crafted yourself (ammunition excepted). The crafting keys below are generic (in `perk_bonus`), for the other crafters to share.

| Level | A | B |
|---|---|---|
| 1 | **Weapon Experimentation**: better grades (`grade` 0.15) | **Thrifty Gunsmith**: 20% fewer materials (`materials`) |
| 25 | **Ammo Press**: ammunition and grenades come out doubled (`ammo_batch`) | **Contract Gunsmith**: orders and supply runs pay 50% more (`order_pay`) |
| 45 | **Socket Craft** (was Gunsmith's Modules, 2026-12-22): a craft that rolls augment sockets has a 15% chance of one more, up to 3 (`socket_extra`, [AUGMENTS.md](AUGMENTS.md)) | **Efficient Tooling**: each Mk takes 15% more materials, not 25% (`mark_cost` 0.1) |
| 65 | **Focused Experimentation**: focus at half the extra, 5.5× at full (`focus_cost` 0.5) | **Production Line**: 25% chance of one more (`extra_item`) |
| 85 | **Masterwork Weapons**: Exceptional twice as likely (`exceptional`) | **Ahead of the Curve**: one Mk above your level, Mk X from 90 (`mark_above`) |

A grenade is gear, not a consumable: Ammo Press's second one is worth its sale price or an order.

#### Shipwright

A licence at 1; no buttons (2026-12-05). Speeders, moved from the Droid Engineer: bikes and swoops at 1, landspeeders at 25, the BARC at 50; starships when space flight builds them, and mechanical mounts if any come. A speeder (and a mount) takes a grade now (`item_takes_grade`): its hull, the damage it takes times `vehicle_hull_factor` (Flawed ×1.09 ... Exceptional ×0.86). Bought ones are Standard. Taught by the Droid Engineer trainers; no artisan orders yet.

| Level | A | B |
|---|---|---|
| 1 | **Vehicle Experimentation** (was Speeder Experimentation): better grades (`grade` 0.15) | **Thrifty Mechanic**: 20% fewer materials (`materials`) |
| 25 | **Vehicle Mechanic** (was Speeder Mechanic): speeders and ship parts +0.15 grade odds, 25% fewer materials (`speeder_mechanic`) | **Shipwright's Notes**: 25% more Shipwright experience (`xp`) |
| 45 | **Focused Experimentation**: focus at half the extra (`focus_cost` 0.5) | **Reinforced Hulls**: speeders you build take 10% less damage, and Hull Plating ship parts give 10% more hull, kept when sold (`reinforced_hulls`, the item's `hull` field) |
| 65 | **Production Line**: 25% chance of one more (`extra_item`) | **Heavy Industry**: 35% fewer materials (`materials`) |
| 85 | **Masterwork Hulls**: Exceptional twice as likely (`exceptional`) | **Test Pilot**: speeders and ship parts come out a grade better (`hull_grade`, `raise_grade_odds`) |

#### Armorsmith

A licence at 1; no buttons. The same crafting keys as the Weaponsmith's from 45 on, under its own names; its own at 25 is Shield Specialist. Artisan terminals take its crafting orders (armor and shields sometimes at a Mk or Fine or better) and offer its supply runs, armor and shields perhaps to a faction terminal.

| Level | A | B |
|---|---|---|
| 1 | **Armor Experimentation**: better grades (`grade` 0.15) | **Thrifty Plating**: 20% fewer materials (`materials`) |
| 25 | **Shield Specialist**: Deflector Shields come out a grade better, never Legendary (`shield_grade`, `raise_grade_odds`) | **Contract Armorer**: orders and supply runs pay 50% more (`order_pay`) |
| 45 | **Socket Craft** (was Armorer's Modules, 2026-12-22): a craft that rolls augment sockets has a 15% chance of one more, up to 3 (`socket_extra`, [AUGMENTS.md](AUGMENTS.md)) | **Efficient Forging**: each Mk takes 15% more materials, not 25% (`mark_cost` 0.1) |
| 65 | **Focused Experimentation**: focus at half the extra, 5.5× at full (`focus_cost` 0.5) | **Production Line**: 25% chance of one more (`extra_item`) |
| 85 | **Masterwork Armor**: Exceptional twice as likely (`exceptional`) | **Ahead of the Curve**: one Mk above your level, Mk X from 90 (`mark_above`) |

#### Tailor

A licence at 1 (crafting clothing and dyeing it take it); no buttons. Clothing a Tailor crafts rolls a grade, and worn, each piece brings stamina back 2% faster a grade above Standard (Fine 2%, Exceptional 4%), 2% slower when Flawed (`clothing_stamina_mult`); clothing that drops or is sold is Standard. Three lines of clothing ([TAILORING.md](TAILORING.md)): everyday clothing; 14 pieces of **trade garb**, each with a non-combat effect (Field Workshop, Courier, Beast Friend...) and no Mk; and **Doctor's and Force garb**, which take a Mk (the wearer's Doctor or Force level caps it) and give that line's stats, shielding and one narrow resistance (bio, electro), never health or armor. Force garb's blueprints drop only from Force-using foes. The perks below that move a grade (Fine Stitching, Masterwork Clothing, Couturier) count on all three lines. Artisan terminals take its crafting orders (clothing sometimes Fine or better) and offer its supply runs, to artisan terminals only.

| Level | A | B |
|---|---|---|
| 1 | **Fine Stitching**: better grades (`grade` 0.15) | **Thrifty Patterns**: 20% fewer materials (`materials`) |
| 25 | **Lining Specialist**: Armor-Weave Linings from level 25, not 50, two a craft (`lining`) | **Contract Tailor**: orders and supply runs pay 50% more (`order_pay`) |
| 45 | **Master Dyer**: dyeing costs no Chemical, at half a paid dye's experience (`dye_master`) | **Production Line**: 25% chance of one more (`extra_item`) |
| 65 | **Focused Experimentation**: focus at half the extra, 5.5× at full (`focus_cost` 0.5) | **Seasoned Tailor**: 25% more Tailor experience |
| 85 | **Masterwork Clothing**: Exceptional twice as likely (`exceptional`) | **Couturier**: Exceptional clothing you craft gives twice its bonus, 8% a piece (`couture`, the piece's `"couture"` json field) |

#### Chef

A licence at 1; no buttons. A meal heals and feeds, out of combat: Well Fed, a timed effect from its `Buff` lines for `BuffMinutes` (one meal's at a time, `meal_effect_id`). A Chef's cooking rolls a grade, and the grade sets how long it lasts (`food_grade_duration`: Flawed 0.75, Standard 1, Fine 1.25, Exceptional 1.5); food that drops or is sold is Standard.

| Meal | Level | Heals | Well Fed |
|---|---|---|---|
| Field Rations | 1 | 60 | 5% more stamina, 10 min |
| Spiced Desert Tea | 25 | 80 | stamina back 10% faster, 10 min |
| Seared Bantha Steak | 50 | 200 | 5% more health, 15 min |
| Artisan's Stew | 75 | 100 | 10% more profession experience, 20 min |

| Level | A | B |
|---|---|---|
| 1 | **Fine Cooking**: better grades (`grade` 0.15) | **Thrifty Pantry**: 20% fewer materials (`materials`) |
| 25 | **Hearty Portions**: each recipe makes two (`meal_batch`) | **Contract Chef**: orders and supply runs pay 50% more (`order_pay`) |
| 45 | **Slow Simmer**: Well Fed from what you cook lasts 50% longer (`simmer`, the meal's `"simmer"` json field) | **Production Line**: 25% chance of one more (`extra_item`) |
| 65 | **Focused Experimentation**: focus at half the extra, 5.5× at full (`focus_cost` 0.5) | **Seasoned Chef**: 25% more Chef experience |
| 85 | **Masterwork Cuisine**: Exceptional twice as likely (`exceptional`) | **Signature Dish**: Exceptional meals you cook feed 50% stronger (`signature`, `"signature"`) |

Artisan terminals take its crafting orders (meals sometimes Fine or better) and offer its supply runs, to artisan terminals only.

#### Architect

A licence at 1; no buttons. It makes the deeds for every house, guild hall, merchant tent, harvester and generator, and furniture: storage, private crafting stations, the Harvester Network terminal and decor ([Housing](HOUSING.md#part-5-the-architect-overhaul), H6). A deed, a container and a station roll a grade that sets the structure's stats: maintenance, decor limit, a harvester's or generator's rate and hopper, a container's capacity, a station's bonus to the grade odds of what's crafted at it (`station_grade_bonus`: Flawed -0.05, Fine +0.05, Exceptional +0.1).

Its field kits are structures too (the catalog's `Structure`, `StructureRadius`, `StructureMinutes`, `StructureHeal`, `StructureCover`): used, each places one where you stand, one of each kind per owner (`structure_of`). An Architect's build rolls a grade that scales its heal and how long it stands (`food_grade_duration`); kits that drop or are sold are Standard. Real cover, a barricade that stops shots, waits for placed collision. Since H6 the old Wide Perimeter and Long Encampment (x1.5 reach and time) and Fortified Camp (a camp's cover) are every kit's own numbers; kits made before carry those marks, which are no longer read.

| Kit | Level | Placed |
|---|---|---|
| Camp Seating Kit | 1 | A rest spot (`DeployKind::rest`): 3 health a second within 6 m, 4.5 min |
| Portable Barricade Kit | 25 | A field barricade (`DeployKind::barricade`): your side within 6 m takes 15% less damage (`structure_cover_effect`), 3 min |
| Tactical Field Camp | 50 | A field camp: 6 health a second within 12 m, 15% less damage taken and quick loadout swaps, 7.5 min |

A rest spot or field camp works from the moment it's placed: there's no wait. Its reach is measured flat, so standing on its crate counts. Anyone of your side inside it sees a "Rest Spot" or "Field Camp" entry in the buff strip, with its heal a second and the camp's time left (admin requests 247 and 248). The entry comes off when they step out (`structure_rest_status`, `effect_flag::shown_only`: the camp gives the heal, not the entry).

| Level | A | B |
|---|---|---|
| 1 | **Structural Experimentation**: better grades (`grade` 0.15) | **Thrifty Builder**: 20% fewer materials (`materials`) |
| 25 | **Efficient Design**: structures from deeds you make cost 15% less maintenance (`upkeep`; the deed's `"upkeep"` 0.85) | **Contract Builder**: orders and supply runs pay 50% more (`order_pay`) |
| 45 | **Deep Bore**: harvesters and generators from deeds you make extract 15% more (`extraction`; `"extraction"` 1.15) | **Production Line**: 25% chance of one more piece of furniture or kit, never a deed (`extra_item`) |
| 65 | **Focused Experimentation**: focus at half the extra, 5.5× at full (`focus_cost` 0.5) | **Seasoned Architect**: 25% more Architect experience |
| 85 | **Masterwork Structures**: Exceptional twice as likely (`exceptional`) | **Master Planner**: houses and guild halls from deeds you make hold 50% more decor (`planner`; `"decor"` 1.5); factories from them work 25% faster (`"factory"` 1.25) |

The rework (approved 2026-12-06) kept each perk's id (`arch_wide_perimeter` is Efficient Design, `arch_long_encampment` Deep Bore, `arch_fortified_camp` Master Planner), so characters keep their picks. "From deeds you make" means the deed carries its maker's name and those marks in its json, the structure keeps them (`PlacedStructure::marks`, `structure_mark`), and a redeed puts them back on the deed: a deed sold on the bazaar keeps its maker's perks.

Artisan terminals take its crafting orders (kits and deeds sometimes Fine or better; a deed's order is for one, paid for what goes into it) and offer its supply runs, to artisan terminals only.

Every gathering and crafting profession has its own perks now. Shared notes:

- A haul is an extraction, a corpse harvested or salvaged, or an item broken down.
- `grade` moves the grade roll's center up ([Crafting](CRAFTING.md)); `exceptional` multiplies the Exceptional odds and scales the rest to fit.
- Fewer materials apply each in turn (20%, 20% and 35% together leave 42%), and a slot never takes less than 1.
- An extra item has the same grade as the one rolled.
- `xp` works for any profession's perk.
- Old saves' gathering and crafting milestones are refunded, and a licence milestone becomes the A licence perk.

### Bounty Hunter

Tiers from 1 (taking bounties needs the licence).

| Level | A | B |
|---|---|---|
| 1 | **Seeker Probe** (button): your marks on the map for 30 s; in a battle, a recon probe spotting within 25 m | **HVT Spotting** (button): in a battle, the enemy's deadliest marked for your side 15 s; in the world, your marks for 60 s |
| 25 | **Toxin Dart** (button): 14 bio a second for 8 s, slower stamina | **Marked for Death** (button): a dart; 10 s of 20% more damage taken from everyone, heals halved, shown to your side (`damage_taken`, `healing_received`; outlaws and creatures take the extra damage too) |
| 45 | **Bloodhound**: marks within 150 m stay on your HUD; in a battle whoever shoots you shows to your side 5 s | **Relentless**: slows on you halved |
| 65 | **Big Game**: also a tier-harder mark with a bigger gang, double pay | **Twin Charges**: your level-25 button holds two charges |
| 85 | **Collector**: bounties pay half again, credits and experience | **Clean Getaway**: after a kill, 20% faster 4 s and the shield recharging at once |

Marked for Death took the 25B's place on 2026-12-07, when wrist rockets became long-grind quartermaster weapons; a saved Wrist Rocket pick (`bh_perk_wrist_rocket`) loads as it, learned and paid for.

### Smuggler

Tiers from 1 (contraband runs and slicing take the licence; slices themselves need Smuggler 50 / 75 / 100).

| Level | A | B |
|---|---|---|
| 1 | **Smoke Screen** (button): your side hidden inside it for 12 s | **Flashbang** (button): enemies within 6 m in its line blinded 3 s (players see white; bots, NPCs and creatures can't see to fight; bosses half as long), no slow |
| 25 | **EMP Disruptor** (button): 180 electro within 6 m | **Getaway** (button): 30% faster 4 s, marks on you dropped |
| 45 | **Post Slicer**: take command posts as fast as two | **Smooth Talker**: contraband pays half again |
| 65 | **Master Slicer**: your slices half again as strong, both ways (saved on the item, `slice_id:1.50`) | **Hidden Compartments**: two packages at once, no pirates at the drop |
| 85 | **Lucky**: once a life, a killing blow leaves 1 health | **Black Market**: vendors pay a quarter more |

### Ranger

Tiers from 1 (hunts take the licence).

| Level | A | B |
|---|---|---|
| 1 | **Tracking** (button): creatures within 250 m on your map 30 s; in a battle, a motion sensor spotting 20 m | **Camouflage** (button): hidden 8 s, or until you fire |
| 25 | **Snare Trap** (button): 80 damage, held 3 s | **Bolas** (button): half speed 4 s |
| 45 | **Pathfinder**: sprinting drains 25% less stamina | **Keen Senses**: enemies within 15 m show through cloak and smoke |
| 65 | **Trapper**: traps hold 5 s, two set at once | **Hamstring**: hits slow enemies 10% for 2 s |
| 85 | **Survivalist**: out of a fight, 3% health back a second | **Scout Leader**: tracking and sensor finds show to your side, twice as long |

### Merchant

Tiers from 5: anyone sells on the bazaar, so there's no licence. No buttons.

| Level | A | B |
|---|---|---|
| 5 | **Shopkeeper**: 5 more listings (`Bonus = listings`) | **Trader**: fees 2 points lower (`fee_cut`) |
| 25 | **Shop Sign**: your shop's name, first at an equal price | **Haggler**: vendors and quartermasters 10% cheaper |
| 45 | **Market Analytics**: price trends | **Appraiser**: vendors pay you 15% more |
| 65 | **Bazaar Network**: the bazaar from anywhere | **Merchant's Ledger**: 25% more Merchant experience |
| 85 | **Tycoon**: fees halved (`fee_halved`) | **Trade Empire**: 15 more listings |

### Politician

A licence at 1 (found a city, stand for mayor, manage one); no buttons. Its other perks are the specializations a city whose mayor knows them may take, from a Township ([Housing](HOUSING.md), Specializations; `game/structures/cities.ini`). They work since H8f; Improved Job Market since 2026-12-27, with the cities' mission terminals.

| Level | A | B |
|---|---|---|
| 1 | **Civic Planner** (licence): your city's civic structures cost its treasury 15% less (`civic_upkeep`) | **Campaigner** (licence): a city you found has 48 hours, not 24, for its first citizens (`campaigner`) |
| 25 | **Improved Job Market** | **Sample Rich** |
| 45 | **Medical Center** | **Entertainment District** |
| 65 | **Manufacturing Center** | **Research Center** |
| 85 | **Clone Lab** | **Stronghold** (replaced Farming Community, 2026-12-27) |

### Pilot

Tiers from 5: anyone drives, so there's no licence. Two buttons at most: one at 25, one at 65. Pilot experience comes from riding on the move (12 a minute: `GameServer::ride_xp`), kills from a vehicle in battle, and the buttons.

| Level | A | B |
|---|---|---|
| 5 | **Hotshot**: vehicles you drive 10% faster, speeders and mounts too (`Modifier = vehicle_speed * 1.1`, predicted: `simulate_vehicle`'s `speed`) | **Gunnery**: your vehicle's guns hit 10% harder (`gunnery`) |
| 25 | **Field Repair** *(button)*: a quarter of its health back, 45 s | **Evasive Maneuvers** *(button)*: half damage for 5 s, 30 s |
| 45 | **Reactor Tuning**: 10% less vehicle damage | **Ejection Seat**: thrown clear alive when it's destroyed, the blast kept off for 2 s (not in space) |
| 65 | **Afterburner** *(button)*: boost for 5 s on no energy (`vehicle_boost_drain * 0`), 30 s | **Flares** *(button)*: rockets, missiles and blasts do nothing to your vehicle for 3 s, 40 s |
| 85 | **Ace**: each kill from your vehicle gives back 10% of its health | **Armored Hull**: a further 15% less vehicle damage |

### Bio-Engineer

A licence at 1 (you can't do the profession without samples); one button at most. Eggs come with the licence (no level, no perk), and the sample case holds 100; tissues and additives are a workbench's schematics now (the Lab's were dropped).

| Level | A | B |
|---|---|---|
| 1 | **DNA Sampling** *(button)*: sample a creature, living or dead | **Field Harvester**: no button; half the creatures you kill give a sample, its quality the worse of two rolls (the best still possible, only rarer) |
| 25 | **Hybrid Vigor**: a spliced egg +10% health and damage | **Twin Clutch**: one egg in five comes as two |
| 45 | **Gene Splicer**: a two-sample egg takes the better sample quality (its grade and socket odds) | **Tissue Culture**: crafted tissues and additives two at a time |
| 65 | **Mutation**: one egg in seven rolls an enhancement slot more, up to 3 ([COMPANIONS.md](COMPANIONS.md)) | **Geneticist's Notes**: 25% more Bio-Engineer experience |
| 85 | **Master Geneticist**: eggs' Exceptional odds x2 (as gear's Masterwork), samples +5% quality | **Tactical Strain**: hatched creatures bred small (`CompanionRecord::tactical`; drawn at `EntityState::scale`), tactical-sized, so they go into battles |

### Creature Handler

A licence at 1 (no creature without it); one button at most (25). A creature's tier sets the level you field it at, and mounts (50) stay a level; commands are free keys.

**No taming (the owner, admin request 241, 2026-12-23: "no taming. get rid of taming. just eggs").** Creatures come only from Bio-Engineered eggs (and dungeon familiars). The Tame button, the Tranquilizer Dart's effect, taming's odds and experience, elite tames and capture-alive jobs are gone. The three taming perks were replaced; **Imprinting, Hardy Stock and the new Beast Master are pending the owner's OK.** A character who knew Beast Tamer or Steady Hand has Imprinting or Hardy Stock in its place, learned and paid for (`current_perk_id`); Beast Master keeps its id. Any of them can be given up for free at a trainer.

| Level | A | B |
|---|---|---|
| 1 | **Imprinting** *(pending)*: hatch eggs; your creatures earn their Mks half again as fast (`imprinting_mk_mult`, 1.5) | **Breeder**: hatch eggs; hatched creatures +10% health and damage |
| 25 | **Frenzy** *(button)*: your creatures hit half again as hard for 10 s | **Mend Companion** *(button)*: a third of their health back |
| 45 | **Pack Leader**: your creatures +15% health | **Fierce Bond**: your creatures +15% damage |
| 65 | **Hardy Stock** *(pending)*: your creatures take 10% less damage (`hardy_stock_taken`, in `companion_hit`) | **Quick Recovery**: half the wait after a companion falls (`companion_death_wait`) |
| 85 | **Beast Master** *(pending)*: what you hatch may come out a grade better, 1 in 4 (Exceptional at most), and with an enhancement slot more, 1 in 5 (3 at most) | **The Pack**: two companions out at once in the open world (`SpecialistSync::second_companion`; a third sends the first back) |

Breeder and Beast Master apply to an egg hatched for the first time (a Bio-Engineer's, or Yarsa's starter egg), never to a creature unpacked from a carrier.

### Droid Engineer

A licence at 1 (no assembling without it); no buttons. The chassis and modules you can build stay levels: their schematics' levels ([CRAFTING.md](CRAFTING.md#droids)). Droids, droid modules and kits are all Droid Engineer schematics, so the materials perks reach every one, and the grade perks the droids (a droid's grade and sockets are gear's); speeders are the Shipwright's (2026-12-05). Hardened Circuits is baked into the droid (`CompanionRecord::hardened`), so a buyer gets it; Extra Bay's socket is the droid's own once rolled.

| Level | A | B |
|---|---|---|
| 1 | **Precision Assembly**: better grades (`Bonus = grade 0.15`), droids included | **Salvage Engineer**: 20% fewer materials |
| 25 | **Extra Bay**: a droid you build that rolls an enhancement slot has a 15% chance of one more (`Bonus = socket_extra 0.15`, gear's Socket Craft; a droid has one bay since [COMPANIONS.md](COMPANIONS.md), 4) | **Repair Bay**: Advanced Droid Repair Kits (60%), four at a time |
| 45 | **Hardened Circuits**: droids you build take ×1.25 ion damage, not ×1.5 | **Engineer's Notes**: 25% more Droid Engineer experience |
| 65 | **Refit**: change a carried droid's primary function, fitting a module item carried; the one taken out comes back as an item (augments anyone fits, from the datapad) (`SpecialistRequest::refit_droid`, protocol 57; from the droid's schematic) | **Field Kits**: plain droid repair kits two at a time (`field_kits`; Speeder Mechanic went to the Shipwright) |
| 85 | **Masterwork Droids**: exceptional grades twice as likely, droids included | **Heavy Industry**: 35% fewer materials |

### Droid Operations

A licence at 1 (no registering or fielding droids without it); two buttons at most. The chassis you can field stay levels (droidekas at 100). Its last milestones and its rank (+0.2% ion resistance every 10 levels) are gone; an old save's milestones are refunded and become Remote Repair, as every converted profession's did.

| Level | A | B |
|---|---|---|
| 1 | **Remote Repair** *(button)*: 30% from up to 40 m | **Self-Repair Routines**: no button; droids mend 2% a second, 5 s clear of a fight |
| 25 | **Overcharge** *(button)*: 60% more damage (or healing) for 10 s | **Self-Destruct** *(button)*: droids explode for 300 within 5 m, then the wait as if destroyed |
| 45 | **Reinforced Frame**: droids +15% health | **Targeting Uplink**: droids +15% damage |
| 65 | **Sensor Link**: recon droids mark to 40 m, support droids heal within 12 m | **Quick Reboot**: half the wait after a droid is destroyed (`companion_death_wait(client, droid)`) |
| 85 | **Combat Programming**: droids attack 25% faster, Overcharge twice as long | **Droid Commander**: two droids out at once in the open world; with either it or The Pack, a droid and a creature |

## Triggers

Most of the perks that matter are conditional, so one general system builds them all: a `Trigger`, what it changes while active (the same `Modifier` / `Weapon` lines other perks use), and what it does at once.

| Trigger | Fires or holds | Where |
|---|---|---|
| `crouched`, `crouched_still` (`After`) | while crouched / after `After` s crouched without moving | simulation |
| `paused` (`After`) | the first shot after `After` s without firing | simulation |
| `planted` (`After`) | after `After` s without moving, crouched or not | simulation |
| `rolling` | while rolling | simulation |
| `roll` | when a roll begins | simulation |
| `overheat` | when the weapon overheats, or fires its clip's last round | simulation |
| `kill`, `headshot_kill` (`Chain`) | a kill with the perk's weapons (an armor perk: any); `Chain`: only within that many s of the last kill | server |
| `hit` (`Within`, `Chain`, `Headshot`, `Hits`) | a hit with the perk's weapons; `Within` m at most; `Chain`: only on the same target within that many s of the last hit; `Headshot`: only one to the head; `Hits`: only that many in one burst on the same target | server |
| `draw` | the first shot after the weapon is drawn (`Crit`) | server |
| `opening` (`After`, `Damage`) | the first hit on a target not fought for `After` s, and which hasn't hurt you for as long; it does `Damage` times as much | server |
| `vehicle_hit` | a direct hit on an enemy's ground vehicle; its `TargetModifier` is on the driver | server |
| `target_low_health` (`Below`) | a hit on a target under that share of health | server |
| `shield_broken` | when the Deflector Shield empties | server |
| `unhit` (`After`) | while not hurt for `After` s | server |
| `low_health` (`Below`) | while under that share of health | server |
| `lethal` | a killing blow | server |
| `hit_by` | a hit taken (`Resist` is for that hit's type) | server |

While active: `Modifier`, `Weapon` (in the simulation: spread, bloom, heat, reload, recovery, speed, swap; on a gun on heat, reload is how soon an overheat clears, [Weapons](WEAPONS.md), Heat), `DamageTaken` (damage taken times this), `Resist`. A stance is active while it holds; anything else for `Duration` s from its trigger, or, for `unhit` and `low_health`, while the condition holds. `OneHit` ends it with the next hit taken; `OncePerLife` lets it fire once a life. `Cooldown` (without `Duration`) is the least time between two triggers.

At once: `Stamina` (given back), `Shield` (a share of capacity), `Cool` (heat off the weapon; 1 is all; on a gun with a clip 1 fills it, less puts a shot back), `Reload`, `Recharge` (the shield starts recharging), `Cloak` (s), `Crit` (with `target_low_health`), `TargetModifier` + `TargetDuration` (a debuff on what's hit; a creature only feels slows), `Fuel` (a share of the jetpack's tank), `AllyModifier` + `AllyDuration` within `AllyRadius` m (you and your allies; out of a match, your group).

A weapon's **signature** ([Weapons](WEAPONS.md), Signatures) is one of these too, on the weapon and not trained: `apply_profession_perks` leaves it be.

**How it stays predicted.** A loadout carries its triggered perks (`Loadout::triggered`, sent to its own client in full precision), and each has a timer in the character's state (`MoveState::perk_time`), with how long it's been crouched and still (`MoveState::still`) and since it last fired (`CombatState::idle`). The shared simulation (`combat.cpp`) runs the stances, the roll and the overheat, so the client predicts them exactly. The server (`server_perks.cpp`) fires the rest and sets the timer, or the stamina, heat, clip or shield, in the state it sends back, and the client's reconciliation picks it up a round trip later.

## Mechanics

The **N** perks are ini lines too, on new fields ([`professions.ini`](../game/professions/professions.ini)'s header lists them):

| Perk | Lines | Where it works |
|---|---|---|
| Cool Holster | `Weapon = holster_cool * 2` | simulation: holstered weapons cool |
| Tactical Swap | `Weapon = holster_reload + 1` (an armor perk's Weapon lines are for every weapon) | simulation: a weapon swapped away with a part-empty clip reloads itself over its reload time, and finishes in the hand if it's brought back first (`WeaponState::reload`) |
| Combat Reload | `Weapon = sprint_reload + 1` | simulation: sprinting pauses a reload, unless |
| Roll Shot, Teräs Käsi Master | `Weapon = roll_fire + 1` (and `combo * 2`) | simulation: fire (swing) while rolling; the server counts hits in a row on one target within 1.5 s |
| Slide, Double Roll | `Modifier = slide_time + 0.8`, `roll_chain + 1` | simulation (`MoveState::slide`, `rolls`): a slide costs half a roll's stamina |
| Iron Guard, Riposte | `Weapon = block * 0.5`, `guard * 0.6667`; `parry * 1.6`, `riposte + 1` | simulation (the held weapon's block cost and parry window) and the server (what a block lets through, the riposte) |
| Headhunter, Flanker | `Weapon = body * 0.9`; `flank * 1.15` | server: from behind is within 60° of the target's back |
| Ricochet, Piercing Round | `Weapon = ricochet + 1`; `pierce + 1` | server: bolts mirror off the world, or go on through a body |
| Proximity Fuse | `Weapon = proximity + 1.5` | server: a missile bursts at its closest to an enemy within reach |
| Shaped Charge, Pyro | `Weapon = blast * 1.2`, `blast_damage * 0.9`; `effect * 1.5` | the weapon's radii and damage; its hit effect's time |
| Heavy Lifter | `Weapon = carry * 0.5` | its movement penalties (only those) halved |
| Deflect | `Weapon = deflect + 10` | server: blocking, a bolt from within 60° of the front is gone for 10 stamina |
| Sweeping Blows | `Weapon = knockback + 6`, `unblockable + 1` | server: thrown back (less knockback resistance), through a block but not a parry |
| Spotter, Stun Rounds | `Trigger = hit` with `Aimed` + `Mark`; `Chance` | server; aiming is the input's (`MoveInput::aiming`, the client's zoom) |
| Danger Close | `Modifier = self_blast * 0.4` | server: your own blasts |
| Steady Stance, Juggernaut | `stagger_resist + 0.5`, `explosion_push_resist + 0.5`; `stagger_resist + 1`, `slow_resist + 1` | server: staggers, knockback, and the slows on a debuff |
| Reactive Plating, Overcharge | `blast_shield + 0.25`; `shield_overcharge + 0.2` | server: the shield |
| Shoulder Charge | `Modifier = charge + 0.8` | server: sprinting, an enemy within 1.4 m ahead is staggered and shoved; then 4 s' rest |
| Low Profile, Quiet Step | `radar_quiet + 1`; `notice * 0.6` | snapshots say its shots don't ping radar (`EntityState::quiet`); creatures and outlaws scan for it at 60% of their range |
| Ammo Webbing, Bandolier | `ammo_saving + 0.25`; `ammo_saving + 0.2` | shared simulation: a quarter (a fifth) of the ammo charges its shots and throws spend aren't (every fourth, every fifth), counted exactly on the character's credit ([Weapons](WEAPONS.md#ammo-use)); what's carried is the base. Until 2026-12-27 they raised the ammunition carried (`ammo_capacity`), which nothing really capped |

**Feedback.** The HUD lists active perks above the health bar (a held one by name, a timed one with its seconds left) and flashes a perk's name when it fires: a roll's or an overheat's as the client sees it, the server's by a `CombatEvent::perk` (its character, its index). A slide draws as a crouch gliding without stepping; a shot out of a roll cuts the roll clip short for the shooting pose.

Everything a client predicts with travels in full precision (the weapons and stat modifiers of its resolved loadouts, protocol 45), so its simulation matches the server's exactly.

## Data

`professions.ini`: each profession's `[perk]`s (the `[milestone]` section is gone):

```ini
[perk]
Id = pistols_fan_the_hammer
Level = 45
Choice = A
Name = Fan the Hammer
Description = After a roll, pistols fire 30% faster for 3 s.
Trigger = roll
Duration = 3.75
Weapon = speed * 0.77
```

Each of the nine professions has ten perks, two at each level. The loader checks that each level has exactly one A and one B, and that a triggered perk makes sense (something to do, a `Duration` for what it changes). Other keys: `Needs = mechanic` for a perk that waits (learnable, but it applies nothing; none does now), and `Archetypes` for a perk that's for only some of its profession's weapons (its handling, and which weapons' hits and kills trigger it).

Persistence: per character extras for each profession: `perks:` and `paid_perks:` (comma-separated perk ids); `trained:` and `paid:` are an old save's milestones, read only to refund them. Old saves: the credits spent on milestones are refunded and those milestones dropped (a licence milestone becomes the first A perk) (ASSUMPTION: a clean start beats mapping old milestones onto new perks). An old save may know more than ten; it can't learn more until it's under the cap.

## Order of work

1. ✅ **Core and trainer.** `[perk]` loading, known and paid perks in persistence, learning, giving up and the cap at trainers, Active Specialization Slots removed (from loadouts, the protocol, saves and the loadout screen), tacticals out of Heavy Weapons, ranks and certifications gone. Untagged perks work from here. Tagged perks can be learned, and the trainer marks them as not working yet.
2. ✅ **Triggers,** which turn on every **T** perk.
3. ✅ **New mechanics** ([Mechanics](#mechanics)).

## Open questions

- **Harvesting needs a licence now** (corpses: Foraging, or Salvaging for droids; surveying: Surveying or Foraging for flora); looting stays open to everyone. Check this feels right in play.
- **Numbers:** every percentage above is an ASSUMPTION, to be tuned in play.
