# Design

## Premise

Battlefront's combat never had a persistent world behind it. Galaxies' world never had good combat. This project joins the two: Battlefront II-style third-person shooting on Galaxies' full-size planets, inside a persistent world with deep customization, crafting, housing, and a player economy.

## Pillars

1. **The world is the map.** Conquest command posts sit on real planet terrain: faction bases, player cities, outposts. The Galactic Civil War becomes literal Battlefront matches over territory players built.
2. **Gear matters, within a flat curve.** Professions widen your options (weapons, gadgets, vehicles, abilities), and gear makes you stronger, but only so far: a player in maxed level-100 gear is about twice a fresh level-1 character (double the health, double the damage), not the hundredfold gap of a classic MMO. Aim still decides most fights.
3. **Galaxies depth, transparently.** Skill trees, spawning resources with stats, crafting experimentation, and a player economy, with the numbers visible: resource stat tooltips, shown experimentation odds, a skill planner in the game.
4. **Housing and cities matter.** Placed structures are real geography. In faction zones they can be defended or contested.
5. **Original assets, modern light.** Meshes and textures stay as shipped. Lighting, atmosphere, and rendering are modern.

## Combat

- Third-person shooter controls and feel, based on Battlefront II: sprint, roll, crouch, zoom, grenades, vehicles.
- Server-authoritative hit detection with lag compensation.
- **No character classes.** Nobody is locked into a role. What a player can do in a fight comes from the gear they bring: a primary weapon, a sidearm, a secondary (throwables and gadgets), and armor. Battlefront's classes survive only as play styles that gear (and, later, profession skills) make possible. Examples of where those styles lead:

  | Battlefront style | Profession direction |
  |---|---|
  | Soldier | Rifleman / Marksman |
  | Heavy | Commando |
  | Sniper | Marksman → Rifleman specialization |
  | Engineer | Combat Engineer (repair, turrets, mines) |
  | Pilot | Pilot / Vehicle operator |
  | Officer / Marine | Squad Leader |
  | Special classes | Bounty Hunter, Smuggler, etc. |

- **Falls hurt a little (bug report 216, 2026-12-22; until then no fall hurt).** Landing on foot from up to 10 m does nothing, which covers jumping off rooftops into streets, rocks, ramps and Battlefront II's ledges. Higher falls take more, up to 30% of most health from 35 m up: 15 m takes 6%, 20 m 12%, 30 m 24%. The damage goes straight to health, past shields, armor and perks, so a fall can kill only someone already under 30%, never anyone at full health. A fall that kills is a death nobody dealt, like a death region's: it costs what any death costs, and in a match whoever hurt them lately still gets their assist. The height is worked out on the server from how fast they were falling when they landed, from wherever they started dropping (the top of a jump, or a blast's throw). No damage for landing in water, a jump pack's hop, getting out of a vehicle, the fall that follows a spawn, respawn or move, or going down through the ground onto a cave floor. Someone fallen out of the world is still brought back unhurt with nothing lost. Force Jump (1.8 times as high) makes both heights 1.8 times as high too. The server's own people and creatures take no fall damage. Bots in battles do: they're players to the server. The numbers are in `core/include/swbfo/core/fall_damage.h`.
- **Open-world combat:** PvE (creatures, NPC factions) and opt-in faction PvP.
- **Conquest battles:** command-post battles fought in the world over contested territory, plus instanced battles (for example 32v32) launched from the world, whose results feed back into it.
- **Bots:** AI soldiers fill battles, as in Battlefront. They make solo play and testing possible and keep matches full when few players are online. Their AI always plays at Hard; **gear is the lever on their strength**. Matchmaking evens sides by gear: a team facing a player in level-100 gear gets a bot in level-100 gear.

## Battles and hubs

- **Hubs:** players queue for battles from Galaxies cities, at faction recruiters or war terminals. Mos Eisley is the first hub. Later, player cities can host their own war terminals.
- **Queued matches are played on Battlefront II's maps**, imported from the player's install.
- **Progression of the battlefield:** instanced matches on Battlefront's maps → much later, command-post battles built from Galaxies assets, and live conquest zones in the open world.

## Weapons and loadouts

Galaxies has hundreds of weapons and dozens of armor sets. Battlefront has about five weapons per class. The goal is Galaxies' variety, with gear that matters but never decides a fight on its own.

- **Models from Galaxies, feel from Battlefront:** every weapon is a Galaxies model. Battlefront II defines how it handles, plus its effects and sounds.
- **Archetypes:** each weapon maps to a Battlefront handling type (automatic blaster, burst rifle, sniper, scatter, launcher, etc.). The archetype decides how it feels: fire mode, projectile, overheating.
- **Sidegrades:** at the same level, weapons within an archetype trade off rate of fire, damage, heat, accuracy, and range. Different, not strictly better: a sidegrade budget formula holds every weapon to the same total ([Weapons](WEAPONS.md#balance-the-sidegrade-budget)).
- **Power curve:** gear has level requirements, and higher-level gear is stronger, but the whole range from level 1 to level 100 spans about 2x in each stat (health, damage and so on). An item's grade (below) moves its stats a little within its level, from -8% to +16%.
- **Mk tiers:** every item exists at every level without its own catalog entry. The plain E-11 is level 1; an E-11 Mk I needs level 10, up to Mk X at level 100. Each mark adds 10% of the item's base power: a weapon's damage; a Deflector Shield's capacity and recharge; and, for armor and the Deflector Shield, flat health on the piece's own Max Health line: its slot's weight x 10% a mark x its class's health before marks (light 460, medium 500, heavy 540; a shield's is the armor worn with it), times its grade. The weights are the Deflector Shield 0.30, chest 0.15, leggings 0.11, helmet 0.08, boots 0.06, and gloves, biceps, bracers and belt 0.075 each, so every piece's health rises at every mark (at least +3.5) and a full Standard Mk X kit doubles health ([GEAR_SCALING.md](GEAR_SCALING.md), bug report 204). An item's sell value is its SellValue x `mark_scale` x its grade. A mark needs the level of the item's own profession (Rifles for a rifle, Light Armor for light armor, Pilot for a ship part, whose marks add to its guns' damage, hull and shield: [SHIPS.md](SHIPS.md), Part 2), or the character's highest level for a Deflector Shield. Sidegrade stats (rate of fire, spread, mitigation) don't change with the mark. Gear that drops is the Mk of the level of what dropped it (`loot_mark_for_level`: level / 10, so a level 50 to 59 foe drops Mk V), unless its loot table pins the marks (`GearMarkMin`, `GearMarkMax`); anything but weapons, armor, shields, clothing and ship parts drops without a mark ([CRAFTING.md](CRAFTING.md), Drops).
- **Grades:** every weapon, armor piece and Deflector Shield has a grade, which scales its flat stats (damage; health, resistances, shield capacity and recharge) and shows as its color:

  | Grade | Stats | Color | From |
  |---|---|---|---|
  | Flawed | -8% | white | a crafting roll, loot |
  | Standard | base | green | vendors, quartermasters, quests; crafting, loot |
  | Fine | +8% | blue | crafting, loot |
  | Exceptional | +16% | purple | crafting, the best loot |
  | Legendary | not decided (+16% until then) | orange | never crafted: endgame and horizontal-progression items later (an item's `Grade = legendary`) |

  Every other item (junk, supplies, ammo, modules, clothing, vehicles) has no grade and shows white. Loot tables weigh the grades they drop (`GearGrades = 30 55 15 0`: Flawed, Standard, Fine, Exceptional; Fine and Exceptional halved in the open world by bug report 162). A lootable corpse shows a beam of light in its best item's color, some 40 m tall, from up to 200 m off and through weather. A corpse's loot is its killer's (the killing blow), or in a group whoever's turn it is (Groups, below): no one else is sent it, so no one else sees its beam or can take from it.
- **Augment sockets:** gear also rolls 0 to 3 sockets apart from its grade (10 / 5 / 1% for 1 / 2 / 3 on a plain craft, more with Experimentation Focus; half that on loot). An augment fitted into a socket trades one stat for another and adds 2.5% to what the grade scales, so a purple with three filled sockets is the best version of an item ([AUGMENTS.md](AUGMENTS.md)).
- **Matches count gear:** there is one queue, and gear counts in it. Bots' gear balances the sides (see Bots).
- **Open-world PvE widens the gap:** in the open world, a silent level-based modifier scales damage and toughness by the difference in level between a player and the creatures and NPCs they fight, so a level-1 character can't take on endgame content, even with good aim. It never applies between players: open-world PvP uses the same 2x curve as matches.
- **Five loadouts:** each character keeps up to five, each a full kit. In a match they're the classes you choose from when you spawn. In the world, switching between them takes several seconds.
- **Overheating** from Battlefront stays.
- **Damage types:** ballistic, laser, electro, bio, explosive and melee.
- **Gear slots, not classes:** a loadout is a primary weapon, a sidearm, a secondary (throwables and gadgets, used with their own button), armor, a universal **Deflector Shield (PSG)**, and an optional companion slot, filled from the player's inventory and roster. What the character has learned from trainers applies to every loadout.
- **Any gear can change any character statistic.** Armor mostly sets general damage mitigation, mitigation per damage type, movement speed and health; a heavy weapon could slow its carrier too. Gear can also change healing received, ability cooldowns, and resistance to debuffs.
- **What a weapon can vary:** damage and type, rate of fire, heat, spread, range and falloff, clip and reload, bolt speed, headshot multiplier, critical hit chance and multiplier, damage to vehicles and to Deflector Shields, swap time, recoil, aim-down-sights speed, and an on-hit effect. The keys are listed in `core/include/swbfo/core/items.h`.
- **Ammo carries effects:** burning (damage over time), chilled (slowed) and ionized (no shield recharge) come from the ammo equipped in a loadout's ammo slot; every gun firing that ammo applies its effect. An effect refreshes rather than stacks, and debuff resistance shortens it. Later, a weapon or profession ability could treat standard ammo as an effect ammo.
- **Standard ammo is spent (bug report 189):** a player's standard gun (blasters, slugthrowers, bows, flamers: every `ammo_class = standard` weapon) fires from the stack in the loadout's Std Ammo slot, one round a shot (a pellet a round for a scatter gun), in the open world and in queued battles alike. An empty Std Ammo slot is no rounds: the gun fires on infinite backup power at 80% damage (`backup_standard_ammo_damage`, 0ac6777e), with no empty click; the HUD shows the infinity sign in place of 0, and the first shot on backup power says so once, with where rounds come from (report 342, 2026-12-28). Heavy weapons have no backup: theirs read 0 and click empty. The HUD shows the count up to 9,999, a full stack, and the infinity sign above that, for an uncounted gun or on backup power (999 until 2026-12-27, when a 2,000-round stack showing as unlimited misled a player). Standard Tibanna Cells (`ammo_tibanna_standard`, a stack holds 9,999, `max_standard_ammo`: rounds added past a full stack start a new one, and a stack saved bigger, grown under the old "+10% ammunition carried" bonuses, is split on join, `split_oversized_ammo_stacks`, report 343) are crafted by any Weaponsmith (200 a craft), sold by gear vendors and the bazaar's General Store (25 credits for 100) and given at the start: a new character has 2,000 equipped in its starting loadout, and every existing character was given 2,000 once (`standard_ammo_189`), put in every saved loadout whose Std Ammo slot was empty. A new plain stack (bought, crafted, an ammo droid's) goes into empty Std Ammo slots too. The special cells (burning, cryo, ion, the sidegrades) go in the same slot, and the Swap Ammo key (U, rebindable) changes the slot between the plain cells and each special kind carried, out in the world (a loadout can't change during a queued battle). The 99 free rounds on (re)spawning in a queued or city battle were retired in 0ac6777e: ammo droids give plain cells instead, +50 a visit up to 200 held (never special cells). Plain heavy warheads (Standard Heavy Warheads, or an empty Heavy Ammo slot) still aren't managed: a launcher carries its Battlefront load, and a special heavy stack run dry falls back to plain. Bots and NPCs carry Battlefront's own loads and never spend items. Vehicle and turret guns never run dry. Grenades, mines and medpacks keep their counts.
- **Ammo savings, not more carried (2026-12-27):** nothing raises the ammunition carried; gear, perks and buffs that did save ammo instead, "-10% ammo use" being exactly every tenth shot or throw free, adding up to at most -50% ([Weapons](WEAPONS.md#ammo-use)).
- **Getting gear before crafting exists:** faction quartermasters sell standard-issue gear for faction points earned in battle. Crafted gear supplements it later.
- **Shooting range:** every hub has one for trying weapons before committing to them.

## Professions and skills

- **1–100 per profession:** Every profession levels 1–100 instead of SWG's 4×4 box grids and fragmented XP pools. Weapon and armor professions offer a choice of two perks at 5 / 25 / 45 / 65 / 85; the rest teach milestones at 1 / 25 / 50 / 75 / 100. See [Professions](PROFESSIONS.md) and [Perks](PERKS.md).
- **Uncapped leveling, capped learning:** One character can level every profession to 100, but knows at most 10 perks and milestones at once, across every profession, like mastering two trees in Galaxies. Giving one up at its trainer is free, and so is learning it again; the trips between trainers keep rebuilds slow.
- **Decoupled armor:** Four armor professions (Unarmored, Light/Recon, Medium/Battle, Heavy/Assault) are completely separate from weapons and specialist professions, while everyone shares a universal Deflector Shield slot.
- Combat, crafting, gathering, companion, social/entertainment, and economy professions are all first-class.
- **Less opaque than the original:** every milestone shows exactly what it grants, and an in-game planner shows full loadout builds before you commit.

## Crafting and economy

- **Spawning resources:** each resource has rated stats (e.g. overall quality, conductivity, decay resistance), spawns in specific areas for a limited time, then depletes.
- **Streamlined UX:** one Unified Multi-Scanner with 3D terrain contours, a dedicated Material Vault with plain-English stat sorting, and a single-screen workbench (auto-fill, 1-step base crafting + optional enhancement slots, visible experimentation odds, Recipe Presets, and artisan terminal orders/salvage instead of grind-trash).
- Items are mostly player-crafted. Loot supplements crafting instead of replacing it.
- Humanoid NPCs drop credits, more the higher their level (2026-12-07); creatures and droids drop none. All of them drop junk to sell to junk dealers (as in Galaxies), and now and then gear: one or two items a kill out in the world (2026-12-20). Junk dealers buy only junk, and no other vendor buys anything: gear goes on the bazaar.
- Every character carries a Rescue Beacon (never used up, sold or listed): used, it takes them to their bound starport, from any planet, once every 10 minutes. It's Mos Eisley's starport until they press Bind Here (beside the beacon's Teleport button) standing in another starport, any planet's: inside the starport building's footprint, which the server works out from the world snapshot (core `starports.h`). The bind is kept per character (the `beacon_starport` extra). Death still goes to the clone bay.
- Item decay and repair keep demand alive.
- Vendors and player-run shops.

## Housing and cities

- Place Galaxies structures (houses, shops, guild halls, factories, harvesters) directly on the planet terrain.
- Full interior decoration with free placement.
- Player cities form from clusters of structures, with civic buildings and governance.
- Cities in faction zones can contain command posts and be contested.

## Character customization

- **Every character is a Galaxies model.** Players and AI soldiers alike use Galaxies species bodies and armor, animated with Battlefront II's shooter animations.
- Galaxies-style character creation: species, body shape sliders (blend shapes), hue/palette choices for skin, hair, and markings. See Character creation, below.
- All ten of Galaxies' playable species. Every species wears every armor slot for its statistics, so gearing is the same for all. Where a body can't show some armor, as in Galaxies (Wookiees, Trandoshans, Ithorians), that only affects what shows. Each species has small built-in traits.
- **Species weapons** (bowcasters, Wookiee and Trandoshan weapons) are locked to their species and are a little stronger than common weapons in return. See [Weapons](WEAPONS.md).
- Armor and clothing appearance as a separate layer from stats (wear what you like).

## World

- Galaxies planets at full scale (16 × 16 km each), starting with Tatooine.
- Day/night cycle, weather, creatures, NPC settlements.
- Battlefront props, vehicles, and structures appear across the planets as battle sites and landmarks where they make sense.

## Chat

- **One chat for the whole galaxy.** Every planet and its battles share it (`core/include/swbfo/core/chat.h`). Plain text goes to everyone, and that stays the default.
- **Spatial chat, as in Galaxies.** `/say` (`/s`) reaches players within 50 m and `/yell` (`/y`, `/shout`) within 100 m, in capitals. These are Galaxies' own ranges (`chat/spatial_chat_types.iff`). Both appear in the chat window and as a bubble over the speaker's head for a few seconds.
- **Whispers.** `/whisper` (`/w`, `/tell`) `<name> <text>` goes to one player on any planet. `/reply` (`/r`) answers whoever whispered you last.
- **Emotes.** `/me <text>` describes an action. All 382 of Galaxies' socials work as commands (`/bow`, `/wave`, `/cheer`…). Each can be done alone, at yourself, at a name, or at whoever is under the reticle, and every viewer reads their own line: "You bow to Leia.", "Han bows to you.", "Han bows to Leia." The text comes from Galaxies' `string/en/socials.stf` through `swgtool export-socials`, so it is never in the repo. `/emotes [start]` lists them and `/help` lists the commands.
- **Group chat.** `/g` (`/group`, `/p`, `/party`) `<text>` reaches your group wherever its members are (Groups, below).
- **Friends and ignores.** `/friend <name>` and `/ignore <name>` (with `/unfriend`, `/unignore`, `/friends`, `/ignores`), 100 of each, saved with the character. Ignoring someone hides what they say, whisper and emote and refuses their invites; friends both ways see each other on the map and radar on the same planet ([Friends and ignores](SOCIAL.md)).
- **Emotes are seen, too.** Those near see the body play the social's Galaxies animation (`all_b_emt_*`) for its case: alone, at yourself, or at someone. The species export carries the 162 that are body clips (`swgtool export-species --emotes`); Galaxies' facial ones aren't.

## Groups

Groups loot as World of Warcraft's group loot does (`core/include/swbfo/core/groups.h`, `core/src/server_groups.cpp`).

- **Up to 20 players**, one of them the leader. A group holds across planets and battles (one roster for the process, as the chat is), but not across a server restart.
- **Commands:** `/invite <name>` (or `/invite` aiming at them), `/join` or `/decline` (the invite lasts 60 s; the loot roll keys answer it too), `/leave`, `/kick <name>`, `/leader <name>`, and `/g <text>` (`/group`, `/p`) to the group. Only the leader invites, kicks and passes the lead. If the leader is nowhere (offline, or between servers), the next member who invites or kicks takes the lead. When a leader leaves, the longest-standing member leads. A group left with one member breaks up.
- **A kill is shared** by the killer and their group's members on the same server within 100 m of it. Its experience and credits split evenly between them (the killer keeps what doesn't divide), and each of them gets credit for it on their quests. A player outside the group who hurt it enough (a tenth of its health, the last of it within 15 s) gets an assist: half a member's share of the experience, no credits or quest credit ([Professions](PROFESSIONS.md), Kills and assists).
- **Corpses go in turn** (round robin) among the members at the kill. A corpse's beam and loot are only for the member whose turn it is.
- **Green or better gear is rolled for.** Each weapon, armor piece or shield of Standard grade or better on a group's kill comes off the corpse into a roll among the members at the kill. Each picks **Need**, **Greed** or **Pass** within 60 s (no choice counts as Pass). Anyone may Need anything. Need beats Greed; among the highest choice each rolls 1–100, and ties roll again. The winner gets the item straight into their inventory, and everyone in the roll reads the result in chat. If everyone passes, the item goes back on the corpse for the member whose turn it was. Junk, supplies and Flawed (white) gear stay on the corpse.
- **On the HUD:** the group at the left (health for those near, the planet for those elsewhere), and a frame for each roll or invite waiting over the bottom middle. The roll keys, 9 (Need, or accept an invite), 0 (Greed) and - (Pass, or decline), answer the oldest roll waiting on you, then the invite. Rebind them in the options.

## Open questions

- Space: settled. Battlefront II's space battles are queued battles (Space Assault, from a War Terminal), [Orbital Assault](ORBITAL_ASSAULT.md) puts space over the large ground maps, and in the open world your own ship flies anywhere over a planet, from the starports' pads up to a 1,500 m ceiling ([City Battles](CITY_BATTLES.md)). Flight is planetary: starships carry you between planets.
- Jedi / Force users: planned in [Player Jedi](JEDI.md) (2026-12-15): a Force profession opened by any two professions at 100 and a quest, Battlefront II's heroes' animations.
- Death and penalties: cloning, item decay on death, PvP loss rules.
- Population target per planet and per server.

## Character creation

The creator (`game/ui/character_creator_screen.gd`) has two steps, named at its top.

1. **Appearance:** species and gender, then the Body, Face, Colors, Hair and Traits tabs.
2. **Starting Gear** (2026-12-24): a primary weapon (carbine, rifle, scattergun, sniper rifle, rocket launcher or two-handed melee), an armor weight (unarmored, light, medium or heavy) and a sidearm (pistol or vibroblade). Each choice shows its item's name and a line on what it's for. A boxed notice says none of it is permanent and it only picks the gear you start with. The left panel lists everything the character will have.

| Choice | Gives |
|---|---|
| Carbine / Rifle / Scattergun / Sniper Rifle | E-11 Blaster Carbine / Light Laser Rifle / SG-82 Sonic Scattergun / DLT-20A Longblaster |
| Rocket Launcher / Melee | Rocket Launcher (the basic) / Vibrolance |
| Unarmored | Plain clothes and +750 credits |
| Light / Medium / Heavy | The basic set of that weight: Padded, Bone or Chitin, worn over the plain clothes |
| Pistol / Vibroblade | DH-17 Blaster Pistol / Vibroblade |

The creator offers carbine, medium and pistol first.

Every character also gets a C-22 Frag Detonator, a Personal Shield Generator, 2,000 standard rounds, 500 credits and 100 Faction Points, and plain clothes carried if armored. A Wookiee or Ithorian in armor shows their species' own set of that weight.

The stage wears what's picked, holding the weapon last picked, as the world would dress it (`CharacterLooks.starter_look`, through core `resolve_worn_models`). The Outfit button cycles Starting Gear, Clothes and None. The helmet comes off on the Face, Colors and Hair tabs and in the face view, and so does what another piece carries on the head (a Wookiee's chest plates: Black Mountain's helmet, Hunting's hood and feathers, Ceremonial's headdress; `CharacterStage.set_worn_models`' bare_head). The stage stands on Character Select's plinth under its lights, against a dark blue room, its soles on the plinth's top (its feet as posed: the idle clips drop the hips further than the legs bend). The camera frames the whole body and plinth, or in the face view the head as it stands now (its head bone, after species and Height), in the open middle between the side panels, the top buttons and the Name bar, at any window shape.

**How it travels:** the choice rides in the appearance JSON as `"starter":"primary,armor,sidearm"`, so there's no protocol change. On the join that makes the character, the server takes it out of the look (`take_starter_choice`) and keeps it as the `starter_kit` character extra. `ensure_starter_kit` gives the kit from that extra (core `starter_primaries`, `starter_armors`, `starter_sidearms`). A character made before the choice, or by a client that doesn't send one, gets the carbine, the pistol and plain clothes. Load Character dresses a never-played character in the gear they picked.

**Breadcrumbs:** a new character starts with two short quests that lead to the questlines' first givers, steps away from where they land. Playtesting showed people stood in front of the givers without knowing what to do. "Meet Ilsa Marn" (`gs_meet_ilsa`, then Getting Started) is tracked from the start. "The Legacy: Meet Trehla Keelo" (`legacy_0_meet_trehla`, then A Speeder for Me) waits in the log. A quest with `NewCharacter = yes` is given on the join that makes the character (`GameServer::offer_starting_quests`), never again. The hub tracks `gs_meet_ilsa` the first time it appears.
